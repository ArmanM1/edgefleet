#pragma once

#include "edgefleet/types.hpp"

#include <filesystem>
#include <string>

namespace edgefleet {

ScenarioConfig load_scenario(const std::filesystem::path& path);
void validate_scenario(const ScenarioConfig& config);
std::string canonical_scenario(const ScenarioConfig& config);

}  // namespace edgefleet
