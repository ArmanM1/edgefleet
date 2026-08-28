#include "edgefleet/scenario.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace edgefleet {
namespace {

std::string trim(std::string value) {
  const auto not_space = [](unsigned char character) { return !std::isspace(character); };
  value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
  return value;
}

std::uint64_t unsigned_value(const std::string& key, const std::string& value) {
  std::size_t consumed = 0;
  try {
    const auto parsed = std::stoull(value, &consumed);
    if (consumed != value.size()) {
      throw std::invalid_argument("trailing characters");
    }
    return parsed;
  } catch (const std::exception&) {
    throw std::runtime_error("invalid unsigned value for " + key + ": " + value);
  }
}

int integer_value(const std::string& key, const std::string& value) {
  std::size_t consumed = 0;
  try {
    const auto parsed = std::stoi(value, &consumed);
    if (consumed != value.size()) {
      throw std::invalid_argument("trailing characters");
    }
    return parsed;
  } catch (const std::exception&) {
    throw std::runtime_error("invalid integer value for " + key + ": " + value);
  }
}

double floating_value(const std::string& key, const std::string& value) {
  std::size_t consumed = 0;
  try {
    const auto parsed = std::stod(value, &consumed);
    if (consumed != value.size()) {
      throw std::invalid_argument("trailing characters");
    }
    return parsed;
  } catch (const std::exception&) {
    throw std::runtime_error("invalid floating-point value for " + key + ": " + value);
  }
}

bool boolean_value(const std::string& key, const std::string& value) {
  if (value == "true") return true;
  if (value == "false") return false;
  throw std::runtime_error("invalid boolean value for " + key + ": " + value);
}

}  // namespace

ScenarioConfig load_scenario(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("unable to open scenario: " + path.string());
  }
  ScenarioConfig config;
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    line = trim(line);
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const auto separator = line.find('=');
    if (separator == std::string::npos) {
      throw std::runtime_error("scenario line " + std::to_string(line_number) +
                               " must use key=value syntax");
    }
    const auto key = trim(line.substr(0, separator));
    const auto value = trim(line.substr(separator + 1));
    if (key == "name") config.name = value;
    else if (key == "seed") config.seed = unsigned_value(key, value);
    else if (key == "vehicles") config.vehicle_count = unsigned_value(key, value);
    else if (key == "messages_per_vehicle") config.messages_per_vehicle = unsigned_value(key, value);
    else if (key == "telemetry_hz") config.telemetry_hz = unsigned_value(key, value);
    else if (key == "pace_realtime") config.pace_realtime = boolean_value(key, value);
    else if (key == "queue_capacity") config.queue_capacity = unsigned_value(key, value);
    else if (key == "workers") config.worker_count = unsigned_value(key, value);
    else if (key == "grid_width") config.grid_width = integer_value(key, value);
    else if (key == "grid_height") config.grid_height = integer_value(key, value);
    else if (key == "battery_reserve_percent") config.battery_reserve_percent = floating_value(key, value);
    else if (key == "fault.loss_every") config.loss_every = unsigned_value(key, value);
    else if (key == "fault.duplicate_every") config.duplicate_every = unsigned_value(key, value);
    else if (key == "fault.reorder_every") config.reorder_every = unsigned_value(key, value);
    else if (key == "fault.corrupt_every") config.corrupt_every = unsigned_value(key, value);
    else if (key == "fault.delay_ms") config.delay_ms = unsigned_value(key, value);
    else if (key == "fault.vehicle_failure_sequence") config.vehicle_failure_sequence = unsigned_value(key, value);
    else if (key == "map.change_after") config.map_change_after = unsigned_value(key, value);
    else if (key == "map.block_from") config.block_from = integer_value(key, value);
    else if (key == "map.block_to") config.block_to = integer_value(key, value);
    else if (key == "restart_after") config.restart_after = unsigned_value(key, value);
    else throw std::runtime_error("unknown scenario key on line " + std::to_string(line_number) + ": " + key);
  }
  validate_scenario(config);
  return config;
}

void validate_scenario(const ScenarioConfig& config) {
  if (config.name.empty() || config.name.find_first_of(";|\r\n") != std::string::npos) {
    throw std::invalid_argument("scenario name must be non-empty and delimiter-free");
  }
  if (config.vehicle_count == 0 || config.vehicle_count > 10000) {
    throw std::invalid_argument("vehicles must be in [1, 10000]");
  }
  if (config.messages_per_vehicle == 0 || config.messages_per_vehicle > 100000) {
    throw std::invalid_argument("messages_per_vehicle must be in [1, 100000]");
  }
  if (config.telemetry_hz == 0 || config.telemetry_hz > 1000) {
    throw std::invalid_argument("telemetry_hz must be in [1, 1000]");
  }
  if (config.queue_capacity == 0 || config.queue_capacity > 1000000) {
    throw std::invalid_argument("queue_capacity must be in [1, 1000000]");
  }
  if (config.worker_count == 0 || config.worker_count > 256) {
    throw std::invalid_argument("workers must be in [1, 256]");
  }
  if (config.grid_width < 2 || config.grid_height < 2 ||
      config.grid_width > 1000 || config.grid_height > 1000) {
    throw std::invalid_argument("grid dimensions must be in [2, 1000]");
  }
  if (config.battery_reserve_percent < 0.0 || config.battery_reserve_percent > 100.0) {
    throw std::invalid_argument("battery reserve must be in [0, 100]");
  }
  const int nodes = config.grid_width * config.grid_height;
  if ((config.block_from >= nodes || config.block_to >= nodes) ||
      ((config.block_from < 0) != (config.block_to < 0))) {
    throw std::invalid_argument("blocked edge endpoints must both identify grid nodes");
  }
  if (config.block_from >= 0) {
    const int difference = std::abs(config.block_from - config.block_to);
    const bool horizontal = difference == 1 &&
                            config.block_from / config.grid_width ==
                                config.block_to / config.grid_width;
    const bool vertical = difference == config.grid_width;
    if (!horizontal && !vertical) {
      throw std::invalid_argument("blocked edge endpoints must be adjacent grid nodes");
    }
  }
}

std::string canonical_scenario(const ScenarioConfig& config) {
  std::ostringstream output;
  output << "name=" << config.name << ";seed=" << config.seed
         << ";vehicles=" << config.vehicle_count
         << ";messages=" << config.messages_per_vehicle
         << ";hz=" << config.telemetry_hz
         << ";pace_realtime=" << (config.pace_realtime ? "true" : "false")
         << ";queue=" << config.queue_capacity
         << ";workers=" << config.worker_count
         << ";grid=" << config.grid_width << 'x' << config.grid_height
         << ";reserve=" << config.battery_reserve_percent
         << ";loss=" << config.loss_every
         << ";duplicate=" << config.duplicate_every
         << ";reorder=" << config.reorder_every
         << ";corrupt=" << config.corrupt_every
         << ";delay=" << config.delay_ms
         << ";failure_seq=" << config.vehicle_failure_sequence
         << ";map_after=" << config.map_change_after
         << ";block=" << config.block_from << ',' << config.block_to
         << ";restart=" << config.restart_after;
  return output.str();
}

}  // namespace edgefleet
