#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgefleet {

using EventIndex = std::uint64_t;

enum class Health { nominal, degraded, failed };

enum class ValidationCode {
  accepted,
  invalid_schema,
  invalid_vehicle,
  invalid_timestamp,
  invalid_bounds,
  corrupted,
  duplicate,
  out_of_order,
  stale,
  queue_full,
  transport_loss,
};

struct Pose {
  double x{};
  double y{};
};

struct Velocity {
  double x{};
  double y{};
};

struct TelemetryEvent {
  std::uint32_t schema_version{1};
  std::string run_id;
  std::string vehicle_id;
  std::uint64_t sequence{};
  std::uint64_t source_time_ms{};
  std::uint64_t receive_time_ms{};
  Pose pose;
  Velocity velocity;
  Health health{Health::nominal};
  double battery_percent{100.0};
  std::uint32_t capability_flags{};
  std::uint64_t checksum{};
};

struct VehicleState {
  TelemetryEvent latest;
  EventIndex accepted_event_index{};
  std::uint64_t accepted_count{};
  std::string history_ref;
};

struct Route {
  std::vector<int> nodes;
  double total_cost{};
  std::string status{"no_route"};
  std::vector<std::string> constraints;
};

struct PlannerDecision {
  EventIndex event_index{};
  std::string planner_version{"astar-v1"};
  std::string vehicle_id;
  std::string objective_id;
  int start_node{};
  int goal_node{};
  std::uint32_t capability_flags{};
  double battery_percent{};
  Route route;
  std::uint64_t runtime_us{};
};

struct ScenarioConfig {
  std::string name{"normal"};
  std::uint64_t seed{42};
  std::size_t vehicle_count{10};
  std::size_t messages_per_vehicle{20};
  std::size_t telemetry_hz{10};
  bool pace_realtime{};
  std::size_t queue_capacity{256};
  std::size_t worker_count{4};
  int grid_width{8};
  int grid_height{8};
  double battery_reserve_percent{10.0};
  std::size_t loss_every{};
  std::size_t duplicate_every{};
  std::size_t reorder_every{};
  std::size_t corrupt_every{};
  std::uint64_t delay_ms{};
  std::size_t vehicle_failure_sequence{};
  std::size_t map_change_after{};
  int block_from{-1};
  int block_to{-1};
  std::size_t restart_after{};
};

struct RunManifest {
  std::string run_id;
  std::string scenario_name;
  std::uint64_t seed{};
  std::size_t vehicle_count{};
  std::size_t messages_per_vehicle{};
  int grid_width{};
  int grid_height{};
  double battery_reserve_percent{};
  std::string schema_version{"1"};
  std::string planner_version{"astar-v1"};
  std::string build_id;
  std::string config_hash;
  std::string event_log_hash;
  std::string final_state_hash;
  std::string decision_hash;
  std::uint64_t accepted{};
  std::uint64_t rejected{};
};

struct ReplayReport {
  bool log_valid{};
  bool state_match{};
  bool decision_match{};
  std::size_t recovered_events{};
  std::size_t replayed_decisions{};
  std::size_t decision_mismatches{};
  std::string expected_state_hash;
  std::string actual_state_hash;
  std::string expected_decision_hash;
  std::string actual_decision_hash;
};

std::string to_string(Health value);
std::optional<Health> health_from_string(std::string_view value);
std::string to_string(ValidationCode value);
std::uint64_t fnv1a64(std::string_view input);
std::string hex64(std::uint64_t value);
std::string canonical_telemetry(const TelemetryEvent& event, bool include_checksum = true);
std::optional<TelemetryEvent> parse_telemetry(std::string_view value);
std::uint64_t telemetry_checksum(const TelemetryEvent& event);
std::string canonical_decision(const PlannerDecision& decision);
std::map<std::string, std::string> parse_fields(std::string_view value);
std::string join_nodes(const std::vector<int>& nodes);
std::vector<int> parse_nodes(std::string_view value);
std::string hash_file(const std::filesystem::path& path);
std::string hash_sequence(const std::vector<std::string>& values);

}  // namespace edgefleet
