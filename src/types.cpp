#include "edgefleet/types.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace edgefleet {
namespace {

std::vector<std::string_view> split(std::string_view input, char delimiter) {
  std::vector<std::string_view> values;
  std::size_t begin = 0;
  while (begin <= input.size()) {
    const auto end = input.find(delimiter, begin);
    if (end == std::string_view::npos) {
      values.push_back(input.substr(begin));
      break;
    }
    values.push_back(input.substr(begin, end - begin));
    begin = end + 1;
  }
  return values;
}

template <typename T>
std::optional<T> parse_integer(std::string_view value) {
  T output{};
  const auto result = std::from_chars(value.data(), value.data() + value.size(), output);
  if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
    return std::nullopt;
  }
  return output;
}

std::optional<double> parse_double(std::string_view value) {
  std::string owned(value);
  std::size_t consumed = 0;
  try {
    const double result = std::stod(owned, &consumed);
    if (consumed != owned.size() || !std::isfinite(result)) {
      return std::nullopt;
    }
    return result;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::string format_double(double value) {
  std::ostringstream output;
  output << std::fixed << std::setprecision(3) << value;
  return output.str();
}

}  // namespace

std::string to_string(Health value) {
  switch (value) {
    case Health::nominal:
      return "nominal";
    case Health::degraded:
      return "degraded";
    case Health::failed:
      return "failed";
  }
  return "unknown";
}

std::optional<Health> health_from_string(std::string_view value) {
  if (value == "nominal") {
    return Health::nominal;
  }
  if (value == "degraded") {
    return Health::degraded;
  }
  if (value == "failed") {
    return Health::failed;
  }
  return std::nullopt;
}

std::string to_string(ValidationCode value) {
  switch (value) {
    case ValidationCode::accepted:
      return "accepted";
    case ValidationCode::invalid_schema:
      return "invalid_schema";
    case ValidationCode::invalid_vehicle:
      return "invalid_vehicle";
    case ValidationCode::invalid_timestamp:
      return "invalid_timestamp";
    case ValidationCode::invalid_bounds:
      return "invalid_bounds";
    case ValidationCode::corrupted:
      return "corrupted";
    case ValidationCode::duplicate:
      return "duplicate";
    case ValidationCode::out_of_order:
      return "out_of_order";
    case ValidationCode::stale:
      return "stale";
    case ValidationCode::queue_full:
      return "queue_full";
    case ValidationCode::transport_loss:
      return "transport_loss";
  }
  return "unknown";
}

std::uint64_t fnv1a64(std::string_view input) {
  std::uint64_t hash = 14695981039346656037ULL;
  for (const unsigned char value : input) {
    hash ^= static_cast<std::uint64_t>(value);
    hash *= 1099511628211ULL;
  }
  return hash;
}

std::string hex64(std::uint64_t value) {
  std::ostringstream output;
  output << std::hex << std::setfill('0') << std::setw(16) << value;
  return output.str();
}

std::string canonical_telemetry(const TelemetryEvent& event, bool include_checksum) {
  std::ostringstream output;
  output << "schema=" << event.schema_version << ";run=" << event.run_id
         << ";vehicle=" << event.vehicle_id << ";seq=" << event.sequence
         << ";source_ms=" << event.source_time_ms
         << ";receive_ms=" << event.receive_time_ms
         << ";x=" << format_double(event.pose.x)
         << ";y=" << format_double(event.pose.y)
         << ";vx=" << format_double(event.velocity.x)
         << ";vy=" << format_double(event.velocity.y)
         << ";health=" << to_string(event.health)
         << ";battery=" << format_double(event.battery_percent)
         << ";caps=" << event.capability_flags;
  if (include_checksum) {
    output << ";checksum=" << hex64(event.checksum);
  }
  return output.str();
}

std::map<std::string, std::string> parse_fields(std::string_view value) {
  std::map<std::string, std::string> output;
  for (const auto item : split(value, ';')) {
    const auto separator = item.find('=');
    if (separator == std::string_view::npos || separator == 0) {
      continue;
    }
    output.emplace(std::string(item.substr(0, separator)),
                   std::string(item.substr(separator + 1)));
  }
  return output;
}

std::optional<TelemetryEvent> parse_telemetry(std::string_view value) {
  const auto fields = parse_fields(value);
  const auto get = [&fields](const std::string& key) -> std::optional<std::string_view> {
    const auto found = fields.find(key);
    if (found == fields.end()) {
      return std::nullopt;
    }
    return found->second;
  };

  const auto schema = get("schema");
  const auto run = get("run");
  const auto vehicle = get("vehicle");
  const auto sequence = get("seq");
  const auto source = get("source_ms");
  const auto receive = get("receive_ms");
  const auto x = get("x");
  const auto y = get("y");
  const auto vx = get("vx");
  const auto vy = get("vy");
  const auto health_value = get("health");
  const auto battery = get("battery");
  const auto caps = get("caps");
  const auto checksum = get("checksum");
  if (!schema || !run || !vehicle || !sequence || !source || !receive || !x || !y ||
      !vx || !vy || !health_value || !battery || !caps || !checksum) {
    return std::nullopt;
  }

  const auto parsed_schema = parse_integer<std::uint32_t>(*schema);
  const auto parsed_sequence = parse_integer<std::uint64_t>(*sequence);
  const auto parsed_source = parse_integer<std::uint64_t>(*source);
  const auto parsed_receive = parse_integer<std::uint64_t>(*receive);
  const auto parsed_x = parse_double(*x);
  const auto parsed_y = parse_double(*y);
  const auto parsed_vx = parse_double(*vx);
  const auto parsed_vy = parse_double(*vy);
  const auto parsed_health = health_from_string(*health_value);
  const auto parsed_battery = parse_double(*battery);
  const auto parsed_caps = parse_integer<std::uint32_t>(*caps);
  std::uint64_t parsed_checksum{};
  const auto checksum_result = std::from_chars(
      checksum->data(), checksum->data() + checksum->size(), parsed_checksum, 16);
  if (!parsed_schema || !parsed_sequence || !parsed_source || !parsed_receive ||
      !parsed_x || !parsed_y || !parsed_vx || !parsed_vy || !parsed_health ||
      !parsed_battery || !parsed_caps || checksum_result.ec != std::errc{} ||
      checksum_result.ptr != checksum->data() + checksum->size()) {
    return std::nullopt;
  }

  TelemetryEvent event;
  event.schema_version = *parsed_schema;
  event.run_id = std::string(*run);
  event.vehicle_id = std::string(*vehicle);
  event.sequence = *parsed_sequence;
  event.source_time_ms = *parsed_source;
  event.receive_time_ms = *parsed_receive;
  event.pose = {*parsed_x, *parsed_y};
  event.velocity = {*parsed_vx, *parsed_vy};
  event.health = *parsed_health;
  event.battery_percent = *parsed_battery;
  event.capability_flags = *parsed_caps;
  event.checksum = parsed_checksum;
  return event;
}

std::uint64_t telemetry_checksum(const TelemetryEvent& event) {
  return fnv1a64(canonical_telemetry(event, false));
}

std::string join_nodes(const std::vector<int>& nodes) {
  std::ostringstream output;
  for (std::size_t index = 0; index < nodes.size(); ++index) {
    if (index != 0) {
      output << ',';
    }
    output << nodes[index];
  }
  return output.str();
}

std::vector<int> parse_nodes(std::string_view value) {
  std::vector<int> output;
  if (value.empty()) {
    return output;
  }
  for (const auto item : split(value, ',')) {
    const auto parsed = parse_integer<int>(item);
    if (!parsed) {
      return {};
    }
    output.push_back(*parsed);
  }
  return output;
}

std::string canonical_decision(const PlannerDecision& decision) {
  std::ostringstream output;
  output << "planner=" << decision.planner_version
         << ";vehicle=" << decision.vehicle_id
         << ";objective=" << decision.objective_id
         << ";start=" << decision.start_node << ";goal=" << decision.goal_node
         << ";caps=" << decision.capability_flags
         << ";battery=" << format_double(decision.battery_percent)
         << ";status=" << decision.route.status
         << ";cost=" << format_double(decision.route.total_cost)
         << ";path=" << join_nodes(decision.route.nodes);
  return output.str();
}

std::string hash_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("unable to open file for hashing: " + path.string());
  }
  std::uint64_t hash = 14695981039346656037ULL;
  char buffer[8192];
  while (input) {
    input.read(buffer, static_cast<std::streamsize>(sizeof(buffer)));
    const auto count = input.gcount();
    for (std::streamsize index = 0; index < count; ++index) {
      hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(buffer[index]));
      hash *= 1099511628211ULL;
    }
  }
  return hex64(hash);
}

std::string hash_sequence(const std::vector<std::string>& values) {
  std::string canonical;
  for (const auto& value : values) {
    canonical.append(value);
    canonical.push_back('\n');
  }
  return hex64(fnv1a64(canonical));
}

}  // namespace edgefleet
