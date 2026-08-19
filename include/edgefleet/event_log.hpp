#pragma once

#include "edgefleet/types.hpp"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgefleet {

struct LogRecord {
  EventIndex index{};
  std::string type;
  std::string payload;
  std::string checksum;
};

class EventLog {
 public:
  explicit EventLog(std::filesystem::path path, bool truncate = false);
  ~EventLog();

  EventLog(const EventLog&) = delete;
  EventLog& operator=(const EventLog&) = delete;

  EventIndex append(std::string_view type, std::string_view payload);
  void flush();
  [[nodiscard]] const std::filesystem::path& path() const;
  [[nodiscard]] EventIndex next_index() const;

  static std::vector<LogRecord> read_valid(const std::filesystem::path& path,
                                           bool* complete = nullptr);
  static std::size_t recover_tail(const std::filesystem::path& path);

 private:
  std::filesystem::path path_;
  std::ofstream output_;
  mutable std::mutex mutex_;
  EventIndex next_index_{1};
};

std::string encode_log_line(EventIndex index, std::string_view type,
                            std::string_view payload);
std::optional<LogRecord> parse_log_line(std::string_view line);

}  // namespace edgefleet
