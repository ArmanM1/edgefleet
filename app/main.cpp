#include "edgefleet/engine.hpp"
#include "edgefleet/event_log.hpp"
#include "edgefleet/replay.hpp"
#include "edgefleet/scenario.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void usage() {
  std::cout
      << "EdgeFleet deterministic mission planner and telemetry replay\n\n"
      << "Usage:\n"
      << "  edgefleet run <scenario> [--output <directory>]\n"
      << "  edgefleet demo [scenario] [--output <directory>]\n"
      << "  edgefleet benchmark <scenario> [--output <directory>]\n"
      << "  edgefleet replay <run-directory>\n"
      << "  edgefleet state <run-directory>\n"
      << "  edgefleet metrics <run-directory>\n"
      << "  edgefleet compare <left-run-directory> <right-run-directory>\n";
}

std::filesystem::path output_option(int argc, char** argv,
                                    std::filesystem::path fallback) {
  for (int index = 2; index < argc; ++index) {
    if (std::string(argv[index]) == "--output") {
      if (index + 1 >= argc) {
        throw std::invalid_argument("--output requires a directory");
      }
      return argv[index + 1];
    }
  }
  return fallback;
}

void print_file(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("unable to open " + path.string());
  }
  std::cout << input.rdbuf();
}

void print_state(const std::filesystem::path& directory) {
  const auto manifest = edgefleet::load_manifest(directory / "run.manifest");
  bool complete = false;
  const auto records = edgefleet::EventLog::read_valid(directory / "events.log", &complete);
  if (!complete) {
    throw std::runtime_error("event log is invalid; run replay for details");
  }
  edgefleet::FleetStateStore states;
  for (const auto& record : records) {
    if (record.type == "TELEMETRY_ACCEPTED") {
      const auto event = edgefleet::parse_telemetry(record.payload);
      if (event) {
        states.apply(*event, record.index, manifest.grid_width, manifest.grid_height);
      }
    }
  }
  std::cout << "vehicle_id sequence health battery pose freshness_ref\n";
  for (const auto& state : states.snapshot()) {
    std::cout << state.latest.vehicle_id << ' ' << state.latest.sequence << ' '
              << edgefleet::to_string(state.latest.health) << ' '
              << state.latest.battery_percent << ' ' << state.latest.pose.x << ','
              << state.latest.pose.y << ' ' << state.history_ref << '\n';
  }
  std::cout << "state_hash " << states.deterministic_hash() << '\n';
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2 || std::string(argv[1]) == "--help" ||
        std::string(argv[1]) == "help") {
      usage();
      return argc < 2 ? 1 : 0;
    }
    const std::string command = argv[1];
    if (command == "run" || command == "benchmark") {
      if (argc < 3) {
        throw std::invalid_argument(command + " requires a scenario path");
      }
      const auto config = edgefleet::load_scenario(argv[2]);
      const auto output = output_option(argc, argv, std::filesystem::path("artifacts") / config.name);
      const auto result = edgefleet::run_scenario(config, output, true);
      const auto replay = edgefleet::replay_run(output);
      std::cout << edgefleet::replay_report_json(replay);
      if (command == "benchmark") {
        print_file(output / "benchmark.json");
      }
      return replay.log_valid && replay.state_match && replay.decision_match ? 0 : 2;
    }
    if (command == "demo") {
      std::filesystem::path scenario = "scenarios/demo.scenario";
      if (argc >= 3 && std::string(argv[2]) != "--output") {
        scenario = argv[2];
      }
      const auto config = edgefleet::load_scenario(scenario);
      const auto output = output_option(argc, argv, "artifacts/demo");
      std::cout << "[1/4] running deterministic 100-vehicle incident\n";
      edgefleet::run_scenario(config, output, true);
      std::cout << "[2/4] replaying checksummed event log and planner decisions\n";
      const auto replay = edgefleet::replay_run(output);
      std::cout << edgefleet::replay_report_json(replay);
      std::cout << "[3/4] fleet sample\n";
      print_state(output);
      std::cout << "[4/4] benchmark summary\n";
      print_file(output / "benchmark.json");
      return replay.log_valid && replay.state_match && replay.decision_match ? 0 : 2;
    }
    if (command == "replay") {
      if (argc != 3) {
        throw std::invalid_argument("replay requires one run directory");
      }
      const auto report = edgefleet::replay_run(argv[2]);
      std::cout << edgefleet::replay_report_json(report);
      return report.log_valid && report.state_match && report.decision_match ? 0 : 2;
    }
    if (command == "state") {
      if (argc != 3) {
        throw std::invalid_argument("state requires one run directory");
      }
      print_state(argv[2]);
      return 0;
    }
    if (command == "metrics") {
      if (argc != 3) {
        throw std::invalid_argument("metrics requires one run directory");
      }
      print_file(std::filesystem::path(argv[2]) / "metrics.prom");
      return 0;
    }
    if (command == "compare") {
      if (argc != 4) {
        throw std::invalid_argument("compare requires two run directories");
      }
      std::cout << edgefleet::compare_runs(argv[2], argv[3]);
      return 0;
    }
    usage();
    throw std::invalid_argument("unknown command: " + command);
  } catch (const std::exception& error) {
    std::cerr << "edgefleet: " << error.what() << '\n';
    return 1;
  }
}
