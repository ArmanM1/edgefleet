#include "edgefleet/replay.hpp"

#include "edgefleet/engine.hpp"
#include "edgefleet/event_log.hpp"
#include "edgefleet/planner.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace edgefleet {
namespace {

void write_report_file(const std::filesystem::path& path, const std::string& value) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    throw std::runtime_error("unable to write replay report: " + path.string());
  }
  output << value;
}

PlannerDecision decision_from_fields(const std::map<std::string, std::string>& fields) {
  const auto required = [&fields](const std::string& key) -> const std::string& {
    const auto found = fields.find(key);
    if (found == fields.end()) {
      throw std::runtime_error("decision record missing " + key);
    }
    return found->second;
  };
  PlannerDecision decision;
  decision.planner_version = required("planner");
  decision.vehicle_id = required("vehicle");
  decision.objective_id = required("objective");
  decision.start_node = std::stoi(required("start"));
  decision.goal_node = std::stoi(required("goal"));
  decision.capability_flags = static_cast<std::uint32_t>(std::stoul(required("caps")));
  decision.battery_percent = std::stod(required("battery"));
  decision.route.status = required("status");
  decision.route.total_cost = std::stod(required("cost"));
  decision.route.nodes = parse_nodes(required("path"));
  return decision;
}

}  // namespace

ReplayReport replay_run(const std::filesystem::path& run_directory,
                        bool write_report) {
  const auto manifest = load_manifest(run_directory / "run.manifest");
  bool complete = false;
  const auto records = EventLog::read_valid(run_directory / "events.log", &complete);
  FleetStateStore states;
  auto graph = make_grid_graph(manifest.grid_width, manifest.grid_height);
  const AStarPlanner planner(manifest.battery_reserve_percent);
  std::vector<std::string> actual_decisions;
  std::size_t replayed_decisions = 0;
  std::size_t decision_mismatches = 0;

  for (const auto& record : records) {
    if (record.type == "TELEMETRY_ACCEPTED") {
      const auto telemetry = parse_telemetry(record.payload);
      if (!telemetry || states.apply(*telemetry, record.index, manifest.grid_width,
                                     manifest.grid_height) != ValidationCode::accepted) {
        complete = false;
        break;
      }
    } else if (record.type == "MAP_CHANGE") {
      const auto fields = parse_fields(record.payload);
      try {
        if (fields.at("action") == "block") {
          graph.block_edge(std::stoi(fields.at("from")), std::stoi(fields.at("to")));
        }
      } catch (const std::exception&) {
        complete = false;
        break;
      }
    } else if (record.type == "DECISION") {
      try {
        const auto expected = decision_from_fields(parse_fields(record.payload));
        PlannerDecision actual = expected;
        actual.route = planner.plan(graph, actual.start_node, actual.goal_node,
                                    actual.capability_flags, actual.battery_percent);
        const auto expected_canonical = canonical_decision(expected);
        const auto actual_canonical = canonical_decision(actual);
        actual_decisions.push_back(actual_canonical);
        ++replayed_decisions;
        if (expected_canonical != actual_canonical) {
          ++decision_mismatches;
        }
      } catch (const std::exception&) {
        complete = false;
        ++decision_mismatches;
        break;
      }
    }
  }

  ReplayReport report;
  report.log_valid = complete && hash_file(run_directory / "events.log") == manifest.event_log_hash;
  report.recovered_events = records.size();
  report.replayed_decisions = replayed_decisions;
  report.decision_mismatches = decision_mismatches;
  report.expected_state_hash = manifest.final_state_hash;
  report.actual_state_hash = states.deterministic_hash();
  report.expected_decision_hash = manifest.decision_hash;
  report.actual_decision_hash = hash_sequence(actual_decisions);
  report.state_match = report.actual_state_hash == report.expected_state_hash;
  report.decision_match = decision_mismatches == 0 &&
                          report.actual_decision_hash == report.expected_decision_hash;
  if (write_report) {
    write_report_file(run_directory / "replay_report.json", replay_report_json(report));
  }
  return report;
}

std::string replay_report_json(const ReplayReport& report) {
  const auto boolean = [](bool value) { return value ? "true" : "false"; };
  std::ostringstream output;
  output << "{\n"
         << "  \"log_valid\": " << boolean(report.log_valid) << ",\n"
         << "  \"state_match\": " << boolean(report.state_match) << ",\n"
         << "  \"decision_match\": " << boolean(report.decision_match) << ",\n"
         << "  \"recovered_events\": " << report.recovered_events << ",\n"
         << "  \"replayed_decisions\": " << report.replayed_decisions << ",\n"
         << "  \"decision_mismatches\": " << report.decision_mismatches << ",\n"
         << "  \"state_hash\": {\"expected\": \"" << report.expected_state_hash
         << "\", \"actual\": \"" << report.actual_state_hash << "\"},\n"
         << "  \"decision_hash\": {\"expected\": \"" << report.expected_decision_hash
         << "\", \"actual\": \"" << report.actual_decision_hash << "\"}\n"
         << "}\n";
  return output.str();
}

std::string compare_runs(const std::filesystem::path& left,
                         const std::filesystem::path& right) {
  const auto left_manifest = load_manifest(left / "run.manifest");
  const auto right_manifest = load_manifest(right / "run.manifest");
  const bool same_state = left_manifest.final_state_hash == right_manifest.final_state_hash;
  const bool same_decisions = left_manifest.decision_hash == right_manifest.decision_hash;
  std::ostringstream output;
  output << "{\n"
         << "  \"left_run\": \"" << left_manifest.run_id << "\",\n"
         << "  \"right_run\": \"" << right_manifest.run_id << "\",\n"
         << "  \"same_state\": " << (same_state ? "true" : "false") << ",\n"
         << "  \"same_decisions\": " << (same_decisions ? "true" : "false") << ",\n"
         << "  \"state_hashes\": [\"" << left_manifest.final_state_hash << "\", \""
         << right_manifest.final_state_hash << "\"],\n"
         << "  \"decision_hashes\": [\"" << left_manifest.decision_hash << "\", \""
         << right_manifest.decision_hash << "\"]\n"
         << "}\n";
  return output.str();
}

}  // namespace edgefleet
