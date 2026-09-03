#include "edgefleet/bounded_queue.hpp"
#include "edgefleet/engine.hpp"
#include "edgefleet/event_log.hpp"
#include "edgefleet/planner.hpp"
#include "edgefleet/replay.hpp"
#include "edgefleet/scenario.hpp"
#include "edgefleet/types.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

edgefleet::TelemetryEvent telemetry(std::uint64_t sequence = 1) {
  edgefleet::TelemetryEvent event;
  event.run_id = "test-run";
  event.vehicle_id = "vehicle-0001";
  event.sequence = sequence;
  event.source_time_ms = 1000 + sequence;
  event.receive_time_ms = 1001 + sequence;
  event.pose = {1.0, 1.0};
  event.velocity = {0.5, 0.0};
  event.battery_percent = 90.0;
  event.capability_flags = 1;
  event.checksum = edgefleet::telemetry_checksum(event);
  return event;
}

void test_telemetry_round_trip() {
  const auto event = telemetry();
  const auto encoded = edgefleet::canonical_telemetry(event);
  const auto decoded = edgefleet::parse_telemetry(encoded);
  require(decoded.has_value(), "canonical telemetry should parse");
  require(decoded->checksum == event.checksum, "checksum should round-trip");
  require(edgefleet::telemetry_checksum(*decoded) == decoded->checksum,
          "parsed telemetry checksum should validate");
  auto corrupted = *decoded;
  corrupted.pose.x = 2.0;
  edgefleet::ValidationCode code{};
  require(!edgefleet::stateless_validate(corrupted, 4, 4, &code),
          "mutated telemetry should fail validation");
  require(code == edgefleet::ValidationCode::corrupted,
          "mutated telemetry should be classified as corrupted");
}

void test_state_sequence_rules() {
  edgefleet::FleetStateStore store;
  require(store.apply(telemetry(1), 1, 4, 4) == edgefleet::ValidationCode::accepted,
          "first telemetry should be accepted");
  require(store.apply(telemetry(1), 2, 4, 4) == edgefleet::ValidationCode::duplicate,
          "same sequence should be duplicate");
  require(store.apply(telemetry(3), 3, 4, 4) == edgefleet::ValidationCode::accepted,
          "higher sequence should be accepted");
  require(store.apply(telemetry(2), 4, 4, 4) == edgefleet::ValidationCode::out_of_order,
          "lower sequence should be out of order");
  auto stale = telemetry(4);
  stale.source_time_ms = 1003;
  stale.receive_time_ms = 1005;
  stale.checksum = edgefleet::telemetry_checksum(stale);
  require(store.apply(stale, 5, 4, 4) == edgefleet::ValidationCode::stale,
          "non-increasing source time should be stale");
}

void test_astar_and_dynamic_block() {
  auto graph = edgefleet::make_grid_graph(3, 3);
  edgefleet::AStarPlanner planner(10.0);
  const auto baseline = planner.plan(graph, 0, 2, 0, 100.0);
  require(baseline.status == "ok", "baseline route should exist");
  require(baseline.nodes == std::vector<int>({0, 1, 2}),
          "A* tie-breaking should be deterministic");
  graph.block_edge(0, 1);
  const auto rerouted = planner.plan(graph, 0, 2, 0, 100.0);
  require(rerouted.status == "ok", "alternate route should exist");
  require(rerouted.total_cost == 4.0, "blocked edge should increase route cost");
  const auto low_battery = planner.plan(graph, 0, 2, 0, 12.0);
  require(low_battery.status == "battery_reserve_violation",
          "battery reserve should be enforced");
}

void test_bounded_queue() {
  edgefleet::BoundedQueue<int> queue(2);
  std::vector<int> consumed;
  std::thread consumer([&] {
    while (const auto value = queue.pop()) {
      consumed.push_back(*value);
    }
  });
  require(queue.push(1) && queue.push(2) && queue.push(3), "open queue should accept pushes");
  queue.close();
  consumer.join();
  require(consumed == std::vector<int>({1, 2, 3}), "queue should preserve FIFO order");
  require(queue.peak_depth() <= 2, "queue should never exceed its bound");
}

void test_log_tail_recovery(const std::filesystem::path& root) {
  const auto path = root / "recovery.log";
  {
    edgefleet::EventLog log(path, true);
    log.append("TEST", "value=one");
    log.append("TEST", "value=two");
  }
  {
    std::ofstream output(path, std::ios::binary | std::ios::app);
    output << "3|TEST|partial";
  }
  bool complete = true;
  const auto before = edgefleet::EventLog::read_valid(path, &complete);
  require(!complete && before.size() == 2, "partial log tail should be detected");
  require(edgefleet::EventLog::recover_tail(path) == 2, "two records should recover");
  const auto after = edgefleet::EventLog::read_valid(path, &complete);
  require(complete && after.size() == 2, "recovered log should be valid");
}

void test_deterministic_integration(const std::filesystem::path& root) {
  edgefleet::ScenarioConfig config;
  config.name = "integration";
  config.seed = 2027;
  config.vehicle_count = 12;
  config.messages_per_vehicle = 12;
  config.queue_capacity = 8;
  config.worker_count = 4;
  config.grid_width = 6;
  config.grid_height = 6;
  config.loss_every = 17;
  config.duplicate_every = 13;
  config.reorder_every = 11;
  config.corrupt_every = 19;
  config.delay_ms = 25;
  config.vehicle_failure_sequence = 8;
  config.map_change_after = 40;
  config.block_from = 0;
  config.block_to = 1;
  config.restart_after = 75;
  const auto first = edgefleet::run_scenario(config, root / "run-a");
  const auto second = edgefleet::run_scenario(config, root / "run-b");
  require(first.metrics.validation_counts.at("corrupted") > 0,
          "corruption injection should reach its classifier");
  require(first.metrics.validation_counts.at("duplicate") > 0,
          "duplication injection should reach its classifier");
  require(first.metrics.validation_counts.at("out_of_order") > 0,
          "reordering injection should reach its classifier");
  require(first.metrics.validation_counts.at("transport_loss") > 0,
          "loss injection should reach its classifier");
  require(first.manifest.final_state_hash == second.manifest.final_state_hash,
          "same seed should reproduce final state");
  require(first.manifest.decision_hash == second.manifest.decision_hash,
          "same seed should reproduce decisions");
  const auto replay = edgefleet::replay_run(root / "run-a");
  require(replay.log_valid, "replay log should validate");
  require(replay.state_match, "replay state should match manifest");
  require(replay.decision_match, "replayed planner decisions should match manifest");
}

}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() / "edgefleet-test-artifacts";
  std::error_code ignored;
  std::filesystem::remove_all(root, ignored);
  std::filesystem::create_directories(root);
  const std::vector<std::pair<std::string, std::function<void()>>> tests = {
      {"telemetry_round_trip", test_telemetry_round_trip},
      {"state_sequence_rules", test_state_sequence_rules},
      {"astar_and_dynamic_block", test_astar_and_dynamic_block},
      {"bounded_queue", test_bounded_queue},
      {"log_tail_recovery", [&] { test_log_tail_recovery(root); }},
      {"deterministic_integration", [&] { test_deterministic_integration(root); }},
  };
  std::size_t failures = 0;
  for (const auto& [name, test] : tests) {
    try {
      test();
      std::cout << "PASS " << name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
    }
  }
  std::filesystem::remove_all(root, ignored);
  std::cout << (tests.size() - failures) << '/' << tests.size() << " tests passed\n";
  return failures == 0 ? 0 : 1;
}
