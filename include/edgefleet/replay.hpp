#pragma once

#include "edgefleet/types.hpp"

#include <filesystem>
#include <string>

namespace edgefleet {

ReplayReport replay_run(const std::filesystem::path& run_directory,
                        bool write_report = true);
std::string replay_report_json(const ReplayReport& report);
std::string compare_runs(const std::filesystem::path& left,
                         const std::filesystem::path& right);

}  // namespace edgefleet
