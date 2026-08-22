#include "edgefleet/engine.hpp"

#include "edgefleet/bounded_queue.hpp"
#include "edgefleet/event_log.hpp"
#include "edgefleet/scenario.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace edgefleet {
namespace {

using Clock = std::chrono::steady_clock;

struct Delivery {
  std::size_t ordinal{};
  TelemetryEvent event;
  bool transport_loss{};
  std::size_t pacing_tick{};
  Clock::time_point enqueued_at{};
};

struct ProcessedDelivery {
  Delivery delivery;
  ValidationCode stateless_code{ValidationCode::accepted};
};

std::uint64_t percentile(std::vector<std::uint64_t> values, double fraction) {
  if (values.empty()) {
    return 0;
  }
  std::sort(values.begin(), values.end());
  const auto raw = static_cast<double>(values.size() - 1) * fraction;
  const auto index = static_cast<std::size_t>(std::ceil(raw));
  return values.at(index);
}

std::string json_bool(bool value) {
  return value ? "true" : "false";
}

std::string make_vehicle_id(std::size_t index) {
  std::ostringstream output;
  output << "vehicle-" << std::setfill('0') << std::setw(4) << index;
  return output.str();
}

std::vector<Delivery> generate_deliveries(const ScenarioConfig& config,
                                          const std::string& run_id,
                                          std::map<std::string, std::uint64_t>* expected_faults) {
  std::vector<Delivery> deliveries;
  const auto original_count = config.vehicle_count * config.messages_per_vehicle;
  deliveries.reserve(original_count +
                     (config.duplicate_every == 0 ? 0 : original_count / config.duplicate_every));
  std::mt19937_64 random(config.seed);
  std::uniform_real_distribution<double> jitter(-0.02, 0.02);
  std::size_t source_ordinal = 0;
  const auto tick_ms = static_cast<std::uint64_t>(1000 / config.telemetry_hz);

  for (std::size_t sequence = 1; sequence <= config.messages_per_vehicle; ++sequence) {
    for (std::size_t vehicle = 0; vehicle < config.vehicle_count; ++vehicle) {
      ++source_ordinal;
      TelemetryEvent event;
      event.run_id = run_id;
      event.vehicle_id = make_vehicle_id(vehicle);
      event.sequence = sequence;
      event.source_time_ms = 1'000'000 + static_cast<std::uint64_t>(sequence) * tick_ms;
      event.receive_time_ms = event.source_time_ms + config.delay_ms;
      event.pose.x = static_cast<double>((vehicle + sequence) %
                                         static_cast<std::size_t>(config.grid_width));
      event.pose.y = static_cast<double>(((vehicle / static_cast<std::size_t>(config.grid_width)) +
                                          sequence / 2) %
                                         static_cast<std::size_t>(config.grid_height));
      event.velocity = {1.0 + jitter(random), jitter(random)};
      event.battery_percent = std::max(0.0, 100.0 - 0.15 * static_cast<double>(sequence));
      event.capability_flags = static_cast<std::uint32_t>(1U << (vehicle % 3));
      if (config.vehicle_failure_sequence != 0 && sequence >= config.vehicle_failure_sequence &&
          vehicle == 0) {
        event.health = Health::failed;
      } else if (event.battery_percent < 25.0) {
        event.health = Health::degraded;
      }
      event.checksum = telemetry_checksum(event);

      const bool lost = config.loss_every != 0 && source_ordinal % config.loss_every == 0;
      if (lost) {
        ++(*expected_faults)["packet_loss"];
        deliveries.push_back({0, event, true, sequence - 1, {}});
        continue;
      }
      if (config.corrupt_every != 0 && source_ordinal % config.corrupt_every == 0) {
        event.checksum ^= 0x5a5a5a5aULL;
        ++(*expected_faults)["corruption"];
      }
      deliveries.push_back({0, event, false, sequence - 1, {}});
      if (config.duplicate_every != 0 && source_ordinal % config.duplicate_every == 0) {
        deliveries.push_back({0, event, false, sequence - 1, {}});
        ++(*expected_faults)["duplication"];
      }
    }
  }

  if (config.reorder_every != 0) {
    for (std::size_t index = config.reorder_every - 1; index < deliveries.size();
         index += config.reorder_every) {
      std::size_t previous = index;
      while (previous > 0) {
        --previous;
        if (!deliveries[previous].transport_loss && !deliveries[index].transport_loss &&
            deliveries[previous].event.vehicle_id == deliveries[index].event.vehicle_id &&
            deliveries[previous].event.sequence < deliveries[index].event.sequence) {
          const auto earlier_tick = deliveries[previous].pacing_tick;
          const auto later_tick = deliveries[index].pacing_tick;
          std::swap(deliveries[previous], deliveries[index]);
          deliveries[previous].pacing_tick = earlier_tick;
          deliveries[index].pacing_tick = later_tick;
          ++(*expected_faults)["reordering"];
          break;
        }
      }
      if (deliveries.size() - index <= config.reorder_every) {
        break;
      }
    }
  }
  for (std::size_t index = 0; index < deliveries.size(); ++index) {
    deliveries[index].ordinal = index + 1;
  }
  return deliveries;
}

PlannerDecision make_decision(const VehicleState& state, const WeightedGraph& graph,
                              const AStarPlanner& planner, int width, int goal,
                              EventIndex event_index, Metrics* metrics) {
  const int x = std::clamp(static_cast<int>(state.latest.pose.x), 0, width - 1);
  const int y = std::max(0, static_cast<int>(state.latest.pose.y));
  PlannerDecision decision;
  decision.event_index = event_index;
  decision.vehicle_id = state.latest.vehicle_id;
  decision.objective_id = "reach-node-" + std::to_string(goal);
  decision.start_node = y * width + x;
  decision.goal_node = goal;
  decision.capability_flags = state.latest.capability_flags;
  decision.battery_percent = state.latest.battery_percent;
  const auto started = Clock::now();
  decision.route = planner.plan(graph, decision.start_node, goal,
                                decision.capability_flags, decision.battery_percent);
  decision.runtime_us = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count());
  ++metrics->planner_calls;
  metrics->planner_total_us += decision.runtime_us;
  return decision;
}

void write_text(const std::filesystem::path& path, const std::string& content) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    throw std::runtime_error("unable to write " + path.string());
  }
  output << content;
}

}  // namespace

bool stateless_validate(const TelemetryEvent& event, int map_width, int map_height,
                        ValidationCode* code) {
  const auto reject = [code](ValidationCode value) {
    if (code != nullptr) {
      *code = value;
    }
    return false;
  };
  if (event.schema_version != 1) {
    return reject(ValidationCode::invalid_schema);
  }
  if (event.vehicle_id.empty() || event.vehicle_id.size() > 64 ||
      !std::all_of(event.vehicle_id.begin(), event.vehicle_id.end(), [](unsigned char value) {
        return std::isalnum(value) || value == '-' || value == '_';
      })) {
    return reject(ValidationCode::invalid_vehicle);
  }
  if (event.sequence == 0 || event.source_time_ms == 0 ||
      event.receive_time_ms < event.source_time_ms) {
    return reject(ValidationCode::invalid_timestamp);
  }
  if (!std::isfinite(event.pose.x) || !std::isfinite(event.pose.y) ||
      !std::isfinite(event.velocity.x) || !std::isfinite(event.velocity.y) ||
      !std::isfinite(event.battery_percent) || event.pose.x < 0.0 || event.pose.y < 0.0 ||
      event.pose.x >= static_cast<double>(map_width) ||
      event.pose.y >= static_cast<double>(map_height) || event.battery_percent < 0.0 ||
      event.battery_percent > 100.0) {
    return reject(ValidationCode::invalid_bounds);
  }
  if (event.checksum != telemetry_checksum(event)) {
    return reject(ValidationCode::corrupted);
  }
  if (code != nullptr) {
    *code = ValidationCode::accepted;
  }
  return true;
}

ValidationCode FleetStateStore::apply(const TelemetryEvent& event, EventIndex event_index,
                                      int map_width, int map_height) {
  ValidationCode code = ValidationCode::accepted;
  if (!stateless_validate(event, map_width, map_height, &code)) {
    return code;
  }
  std::lock_guard lock(mutex_);
  const auto existing = states_.find(event.vehicle_id);
  if (existing != states_.end()) {
    if (event.sequence == existing->second.latest.sequence) {
      return ValidationCode::duplicate;
    }
    if (event.sequence < existing->second.latest.sequence) {
      return ValidationCode::out_of_order;
    }
    if (event.source_time_ms <= existing->second.latest.source_time_ms) {
      return ValidationCode::stale;
    }
  }
  auto& state = states_[event.vehicle_id];
  state.latest = event;
  state.accepted_event_index = event_index;
  ++state.accepted_count;
  state.history_ref = "event://" + std::to_string(event_index);
  return ValidationCode::accepted;
}

void FleetStateStore::clear() {
  std::lock_guard lock(mutex_);
  states_.clear();
}

std::optional<VehicleState> FleetStateStore::get(std::string_view vehicle_id) const {
  std::lock_guard lock(mutex_);
  const auto found = states_.find(std::string(vehicle_id));
  if (found == states_.end()) {
    return std::nullopt;
  }
  return found->second;
}

std::vector<VehicleState> FleetStateStore::snapshot() const {
  std::lock_guard lock(mutex_);
  std::vector<VehicleState> result;
  result.reserve(states_.size());
  for (const auto& [vehicle_id, state] : states_) {
    static_cast<void>(vehicle_id);
    result.push_back(state);
  }
  return result;
}

std::string FleetStateStore::deterministic_hash() const {
  std::lock_guard lock(mutex_);
  std::vector<std::string> records;
  records.reserve(states_.size());
  for (const auto& [vehicle_id, state] : states_) {
    records.push_back(vehicle_id + ";accepted=" + std::to_string(state.accepted_count) + ";" +
                      canonical_telemetry(state.latest));
  }
  return hash_sequence(records);
}

std::string Metrics::prometheus() const {
  std::ostringstream output;
  output << "# HELP edgefleet_ingest_total Telemetry deliveries by validation outcome.\n"
         << "# TYPE edgefleet_ingest_total counter\n";
  for (const auto& [result, count] : validation_counts) {
    output << "edgefleet_ingest_total{result=\"" << result << "\"} " << count << '\n';
  }
  output << "# HELP edgefleet_ingest_latency_microseconds Ingest-to-state latency quantiles.\n"
         << "# TYPE edgefleet_ingest_latency_microseconds gauge\n"
         << "edgefleet_ingest_latency_microseconds{quantile=\"0.50\"} "
         << percentile(ingest_latency_us, 0.50) << '\n'
         << "edgefleet_ingest_latency_microseconds{quantile=\"0.95\"} "
         << percentile(ingest_latency_us, 0.95) << '\n'
         << "edgefleet_ingest_latency_microseconds{quantile=\"0.99\"} "
         << percentile(ingest_latency_us, 0.99) << '\n'
         << "edgefleet_queue_peak_depth{queue=\"input\"} " << peak_input_queue << '\n'
         << "edgefleet_queue_peak_depth{queue=\"result\"} " << peak_result_queue << '\n'
         << "edgefleet_planner_calls_total " << planner_calls << '\n'
         << "edgefleet_planner_runtime_microseconds_total " << planner_total_us << '\n'
         << "edgefleet_replans_total " << replans << '\n'
         << "edgefleet_replay_mismatches_total " << replay_mismatches << '\n';
  return output.str();
}

std::string Metrics::summary_json(const ScenarioConfig& config) const {
  std::uint64_t deliveries = 0;
  for (const auto& [name, count] : validation_counts) {
    static_cast<void>(name);
    deliveries += count;
  }
  const double seconds = wall_runtime_ms == 0 ? 0.001 : static_cast<double>(wall_runtime_ms) / 1000.0;
  std::ostringstream output;
  output << "{\n"
         << "  \"scenario\": \"" << config.name << "\",\n"
         << "  \"vehicles\": " << config.vehicle_count << ",\n"
         << "  \"messages_per_vehicle\": " << config.messages_per_vehicle << ",\n"
         << "  \"configured_input_rate_messages_per_second\": "
         << config.vehicle_count * config.telemetry_hz << ",\n"
         << "  \"pace_realtime\": " << (config.pace_realtime ? "true" : "false") << ",\n"
         << "  \"deliveries\": " << deliveries << ",\n"
         << "  \"wall_runtime_ms\": " << wall_runtime_ms << ",\n"
         << "  \"throughput_messages_per_second\": " << std::fixed << std::setprecision(2)
         << static_cast<double>(deliveries) / seconds << ",\n"
         << "  \"latency_us\": {\"p50\": " << percentile(ingest_latency_us, 0.50)
         << ", \"p95\": " << percentile(ingest_latency_us, 0.95)
         << ", \"p99\": " << percentile(ingest_latency_us, 0.99) << "},\n"
         << "  \"p95_under_50ms\": "
         << (percentile(ingest_latency_us, 0.95) < 50000 ? "true" : "false") << ",\n"
         << "  \"peak_queue_depth\": {\"input\": " << peak_input_queue
         << ", \"result\": " << peak_result_queue << "},\n"
         << "  \"planner_calls\": " << planner_calls << ",\n"
         << "  \"replans\": " << replans << "\n"
         << "}\n";
  return output.str();
}

RunResult run_scenario(const ScenarioConfig& config,
                       const std::filesystem::path& output_directory,
                       bool print_progress) {
  validate_scenario(config);
  std::filesystem::create_directories(output_directory);
  const auto config_hash = hex64(fnv1a64(canonical_scenario(config)));
  const std::string run_id = config.name + "-" + config_hash.substr(0, 12);
  std::map<std::string, std::uint64_t> expected_faults;
  auto deliveries = generate_deliveries(config, run_id, &expected_faults);
  const auto wall_started = Clock::now();

  EventLog event_log(output_directory / "events.log", true);
  event_log.append("LIFECYCLE", "state=started;run=" + run_id);
  FleetStateStore states;
  auto graph = make_grid_graph(config.grid_width, config.grid_height);
  const AStarPlanner planner(config.battery_reserve_percent);
  const int goal = config.grid_width * config.grid_height - 1;
  Metrics metrics;
  std::vector<std::string> decision_trace;
  std::set<std::string> planned_vehicles;
  std::uint64_t accepted = 0;
  std::uint64_t rejected = 0;
  bool map_changed = false;
  bool restarted = false;

  BoundedQueue<Delivery> input(config.queue_capacity);
  BoundedQueue<ProcessedDelivery> output(config.queue_capacity);

  std::thread producer([&] {
    const auto producer_started = Clock::now();
    for (auto delivery : deliveries) {
      if (config.pace_realtime) {
        const auto target = producer_started + std::chrono::milliseconds(
            static_cast<std::uint64_t>(delivery.pacing_tick) * 1000 / config.telemetry_hz);
        std::this_thread::sleep_until(target);
      }
      delivery.enqueued_at = Clock::now();
      if (!input.push(std::move(delivery))) {
        break;
      }
    }
    input.close();
  });

  std::vector<std::thread> workers;
  workers.reserve(config.worker_count);
  for (std::size_t index = 0; index < config.worker_count; ++index) {
    workers.emplace_back([&] {
      while (auto delivery = input.pop()) {
        ProcessedDelivery processed;
        processed.delivery = std::move(*delivery);
        if (processed.delivery.transport_loss) {
          processed.stateless_code = ValidationCode::transport_loss;
        } else {
          stateless_validate(processed.delivery.event, config.grid_width, config.grid_height,
                             &processed.stateless_code);
        }
        output.push(std::move(processed));
      }
    });
  }

  const auto record_decision = [&](const VehicleState& state, bool is_replan) {
    const auto anticipated_index = event_log.next_index();
    auto decision = make_decision(state, graph, planner, config.grid_width, goal,
                                  anticipated_index, &metrics);
    const auto canonical = canonical_decision(decision);
    event_log.append("DECISION", canonical + ";runtime_us=" +
                                     std::to_string(decision.runtime_us));
    decision_trace.push_back(canonical);
    if (is_replan) {
      ++metrics.replans;
    }
  };

  const auto rebuild_state = [&] {
    event_log.flush();
    bool complete = false;
    const auto records = EventLog::read_valid(event_log.path(), &complete);
    if (!complete) {
      throw std::runtime_error("event log became invalid before restart recovery");
    }
    states.clear();
    std::size_t recovered = 0;
    for (const auto& record : records) {
      if (record.type != "TELEMETRY_ACCEPTED") {
        continue;
      }
      const auto telemetry = parse_telemetry(record.payload);
      if (!telemetry || states.apply(*telemetry, record.index, config.grid_width,
                                     config.grid_height) != ValidationCode::accepted) {
        throw std::runtime_error("acknowledged telemetry could not be recovered");
      }
      ++recovered;
    }
    return recovered;
  };

  std::map<std::size_t, ProcessedDelivery> pending;
  std::size_t next_ordinal = 1;
  std::size_t committed = 0;
  for (std::size_t received = 0; received < deliveries.size(); ++received) {
    auto result = output.pop();
    if (!result) {
      throw std::runtime_error("worker output closed before every delivery completed");
    }
    pending.emplace(result->delivery.ordinal, std::move(*result));
    while (true) {
      auto found = pending.find(next_ordinal);
      if (found == pending.end()) {
        break;
      }
      auto processed = std::move(found->second);
      pending.erase(found);
      ++next_ordinal;
      ++committed;

      ValidationCode code = processed.stateless_code;
      if (code == ValidationCode::accepted) {
        const auto anticipated_index = event_log.next_index();
        code = states.apply(processed.delivery.event, anticipated_index,
                            config.grid_width, config.grid_height);
      }
      ++metrics.validation_counts[to_string(code)];
      const auto latency = std::chrono::duration_cast<std::chrono::microseconds>(
          Clock::now() - processed.delivery.enqueued_at);
      metrics.ingest_latency_us.push_back(static_cast<std::uint64_t>(latency.count()));

      if (code == ValidationCode::transport_loss) {
        ++rejected;
        event_log.append("FAULT", "kind=packet_loss;vehicle=" +
                                      processed.delivery.event.vehicle_id + ";seq=" +
                                      std::to_string(processed.delivery.event.sequence));
      } else if (code != ValidationCode::accepted) {
        ++rejected;
        event_log.append("TELEMETRY_REJECTED", "reason=" + to_string(code) + ";" +
                                                   canonical_telemetry(processed.delivery.event));
      } else {
        ++accepted;
        event_log.append("TELEMETRY_ACCEPTED",
                         canonical_telemetry(processed.delivery.event));
        if (planned_vehicles.insert(processed.delivery.event.vehicle_id).second) {
          const auto state = states.get(processed.delivery.event.vehicle_id);
          if (state) {
            record_decision(*state, false);
          }
        }
      }

      if (!map_changed && config.map_change_after != 0 &&
          committed >= config.map_change_after) {
        map_changed = true;
        if (config.block_from >= 0 && config.block_to >= 0) {
          graph.block_edge(config.block_from, config.block_to);
          event_log.append("MAP_CHANGE", "action=block;from=" +
                                             std::to_string(config.block_from) + ";to=" +
                                             std::to_string(config.block_to));
          for (const auto& state : states.snapshot()) {
            record_decision(state, true);
          }
        }
      }

      if (!restarted && config.restart_after != 0 && committed >= config.restart_after) {
        restarted = true;
        event_log.append("LIFECYCLE", "state=stopping;acknowledged=" +
                                          std::to_string(accepted));
        const auto recovered = rebuild_state();
        event_log.append("LIFECYCLE", "state=started;recovered=" +
                                          std::to_string(recovered));
      }
    }
  }

  producer.join();
  for (auto& worker : workers) {
    worker.join();
  }
  input.close();
  output.close();
  metrics.peak_input_queue = input.peak_depth();
  metrics.peak_result_queue = output.peak_depth();
  event_log.append("LIFECYCLE", "state=stopped;accepted=" + std::to_string(accepted) +
                                    ";rejected=" + std::to_string(rejected));
  event_log.flush();
  metrics.wall_runtime_ms = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - wall_started).count());

  RunManifest manifest;
  manifest.run_id = run_id;
  manifest.scenario_name = config.name;
  manifest.seed = config.seed;
  manifest.vehicle_count = config.vehicle_count;
  manifest.messages_per_vehicle = config.messages_per_vehicle;
  manifest.grid_width = config.grid_width;
  manifest.grid_height = config.grid_height;
  manifest.battery_reserve_percent = config.battery_reserve_percent;
  manifest.build_id = "edgefleet-" EDGEFLEET_VERSION;
  manifest.config_hash = config_hash;
  manifest.event_log_hash = hash_file(event_log.path());
  manifest.final_state_hash = states.deterministic_hash();
  manifest.decision_hash = hash_sequence(decision_trace);
  manifest.accepted = accepted;
  manifest.rejected = rejected;
  write_manifest(manifest, output_directory / "run.manifest");
  write_text(output_directory / "metrics.prom", metrics.prometheus());
  write_text(output_directory / "benchmark.json", metrics.summary_json(config));

  std::ostringstream failure_report;
  failure_report << "{\n  \"scenario\": \"" << config.name << "\",\n"
                 << "  \"deterministic_seed\": " << config.seed << ",\n"
                 << "  \"expected\": {";
  bool first = true;
  for (const auto& [name, count] : expected_faults) {
    failure_report << (first ? "\n" : ",\n") << "    \"" << name << "\": " << count;
    first = false;
  }
  if (!first) failure_report << '\n';
  failure_report << "  },\n  \"observed_validation\": {";
  first = true;
  for (const auto& [name, count] : metrics.validation_counts) {
    failure_report << (first ? "\n" : ",\n") << "    \"" << name << "\": " << count;
    first = false;
  }
  if (!first) failure_report << '\n';
  failure_report << "  },\n  \"restart_executed\": " << json_bool(restarted)
                 << ",\n  \"map_change_executed\": " << json_bool(map_changed) << "\n}\n";
  write_text(output_directory / "failure_report.json", failure_report.str());

  if (print_progress) {
    std::cout << "run=" << run_id << " accepted=" << accepted << " rejected=" << rejected
              << " state_hash=" << manifest.final_state_hash
              << " decision_hash=" << manifest.decision_hash << '\n';
  }
  return {manifest, metrics, output_directory};
}

void write_manifest(const RunManifest& manifest, const std::filesystem::path& path) {
  std::ostringstream output;
  output << "run_id=" << manifest.run_id << '\n'
         << "scenario_name=" << manifest.scenario_name << '\n'
         << "seed=" << manifest.seed << '\n'
         << "vehicle_count=" << manifest.vehicle_count << '\n'
         << "messages_per_vehicle=" << manifest.messages_per_vehicle << '\n'
         << "grid_width=" << manifest.grid_width << '\n'
         << "grid_height=" << manifest.grid_height << '\n'
         << "battery_reserve_percent=" << manifest.battery_reserve_percent << '\n'
         << "schema_version=" << manifest.schema_version << '\n'
         << "planner_version=" << manifest.planner_version << '\n'
         << "build_id=" << manifest.build_id << '\n'
         << "config_hash=" << manifest.config_hash << '\n'
         << "event_log_hash=" << manifest.event_log_hash << '\n'
         << "final_state_hash=" << manifest.final_state_hash << '\n'
         << "decision_hash=" << manifest.decision_hash << '\n'
         << "accepted=" << manifest.accepted << '\n'
         << "rejected=" << manifest.rejected << '\n';
  write_text(path, output.str());
}

RunManifest load_manifest(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("unable to open manifest: " + path.string());
  }
  std::map<std::string, std::string> fields;
  std::string line;
  while (std::getline(input, line)) {
    const auto separator = line.find('=');
    if (separator != std::string::npos) {
      fields[line.substr(0, separator)] = line.substr(separator + 1);
    }
  }
  const auto required = [&fields](const std::string& key) -> const std::string& {
    const auto found = fields.find(key);
    if (found == fields.end()) {
      throw std::runtime_error("manifest is missing " + key);
    }
    return found->second;
  };
  RunManifest manifest;
  manifest.run_id = required("run_id");
  manifest.scenario_name = required("scenario_name");
  manifest.seed = std::stoull(required("seed"));
  manifest.vehicle_count = std::stoull(required("vehicle_count"));
  manifest.messages_per_vehicle = std::stoull(required("messages_per_vehicle"));
  manifest.grid_width = std::stoi(required("grid_width"));
  manifest.grid_height = std::stoi(required("grid_height"));
  manifest.battery_reserve_percent = std::stod(required("battery_reserve_percent"));
  manifest.schema_version = required("schema_version");
  manifest.planner_version = required("planner_version");
  manifest.build_id = required("build_id");
  manifest.config_hash = required("config_hash");
  manifest.event_log_hash = required("event_log_hash");
  manifest.final_state_hash = required("final_state_hash");
  manifest.decision_hash = required("decision_hash");
  manifest.accepted = std::stoull(required("accepted"));
  manifest.rejected = std::stoull(required("rejected"));
  return manifest;
}

}  // namespace edgefleet
