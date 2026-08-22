#pragma once

#include "edgefleet/planner.hpp"
#include "edgefleet/types.hpp"

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace edgefleet {

class FleetStateStore {
 public:
  ValidationCode apply(const TelemetryEvent& event, EventIndex event_index,
                       int map_width, int map_height);
  void clear();
  [[nodiscard]] std::optional<VehicleState> get(std::string_view vehicle_id) const;
  [[nodiscard]] std::vector<VehicleState> snapshot() const;
  [[nodiscard]] std::string deterministic_hash() const;

 private:
  mutable std::mutex mutex_;
  std::map<std::string, VehicleState> states_;
};

struct Metrics {
  std::map<std::string, std::uint64_t> validation_counts;
  std::vector<std::uint64_t> ingest_latency_us;
  std::uint64_t planner_calls{};
  std::uint64_t planner_total_us{};
  std::uint64_t replans{};
  std::uint64_t replay_mismatches{};
  std::size_t peak_input_queue{};
  std::size_t peak_result_queue{};
  std::uint64_t wall_runtime_ms{};

  [[nodiscard]] std::string prometheus() const;
  [[nodiscard]] std::string summary_json(const ScenarioConfig& config) const;
};

struct RunResult {
  RunManifest manifest;
  Metrics metrics;
  std::filesystem::path output_directory;
};

bool stateless_validate(const TelemetryEvent& event, int map_width, int map_height,
                        ValidationCode* code);
RunResult run_scenario(const ScenarioConfig& config,
                       const std::filesystem::path& output_directory,
                       bool print_progress = false);
RunManifest load_manifest(const std::filesystem::path& path);
void write_manifest(const RunManifest& manifest, const std::filesystem::path& path);

}  // namespace edgefleet
