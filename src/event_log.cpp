#include "edgefleet/event_log.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace edgefleet {

std::string encode_log_line(EventIndex index, std::string_view type,
                            std::string_view payload) {
  if (type.find('|') != std::string_view::npos || payload.find('|') != std::string_view::npos ||
      type.find('\n') != std::string_view::npos || payload.find('\n') != std::string_view::npos) {
    throw std::invalid_argument("log type and payload cannot contain pipe or newline");
  }
  const std::string body = std::to_string(index) + "|" + std::string(type) + "|" +
                           std::string(payload);
  return body + "|" + hex64(fnv1a64(body));
}

std::optional<LogRecord> parse_log_line(std::string_view line) {
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  const auto first = line.find('|');
  const auto second = first == std::string_view::npos
                          ? std::string_view::npos
                          : line.find('|', first + 1);
  const auto third = second == std::string_view::npos
                         ? std::string_view::npos
                         : line.find('|', second + 1);
  if (first == std::string_view::npos || second == std::string_view::npos ||
      third == std::string_view::npos || line.find('|', third + 1) != std::string_view::npos) {
    return std::nullopt;
  }
  EventIndex index{};
  const auto index_text = line.substr(0, first);
  const auto parsed = std::from_chars(index_text.data(), index_text.data() + index_text.size(), index);
  if (parsed.ec != std::errc{} || parsed.ptr != index_text.data() + index_text.size()) {
    return std::nullopt;
  }
  const auto body = line.substr(0, third);
  const auto checksum = line.substr(third + 1);
  if (checksum != hex64(fnv1a64(body))) {
    return std::nullopt;
  }
  return LogRecord{index, std::string(line.substr(first + 1, second - first - 1)),
                   std::string(line.substr(second + 1, third - second - 1)),
                   std::string(checksum)};
}

std::vector<LogRecord> EventLog::read_valid(const std::filesystem::path& path,
                                            bool* complete) {
  std::vector<LogRecord> records;
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    if (complete != nullptr) {
      *complete = false;
    }
    return records;
  }
  bool valid = true;
  std::string line;
  EventIndex expected = 1;
  while (std::getline(input, line)) {
    const auto parsed = parse_log_line(line);
    if (!parsed || parsed->index != expected) {
      valid = false;
      break;
    }
    records.push_back(*parsed);
    ++expected;
  }
  if (input.bad()) {
    valid = false;
  }
  if (complete != nullptr) {
    *complete = valid;
  }
  return records;
}

std::size_t EventLog::recover_tail(const std::filesystem::path& path) {
  bool complete = false;
  const auto records = read_valid(path, &complete);
  if (complete) {
    return records.size();
  }
  const auto temporary = path.string() + ".recovering";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
      throw std::runtime_error("unable to create recovered event log");
    }
    for (const auto& record : records) {
      output << encode_log_line(record.index, record.type, record.payload) << '\n';
    }
  }
  std::filesystem::rename(temporary, path);
  return records.size();
}

EventLog::EventLog(std::filesystem::path path, bool truncate) : path_(std::move(path)) {
  if (path_.has_parent_path()) {
    std::filesystem::create_directories(path_.parent_path());
  }
  if (!truncate && std::filesystem::exists(path_)) {
    bool complete = false;
    const auto records = read_valid(path_, &complete);
    if (!complete) {
      recover_tail(path_);
    }
    next_index_ = static_cast<EventIndex>(records.size()) + 1;
  }
  const auto mode = std::ios::binary | std::ios::out |
                    (truncate ? std::ios::trunc : std::ios::app);
  output_.open(path_, mode);
  if (!output_) {
    throw std::runtime_error("unable to open event log: " + path_.string());
  }
}

EventLog::~EventLog() {
  flush();
}

EventIndex EventLog::append(std::string_view type, std::string_view payload) {
  std::lock_guard lock(mutex_);
  const EventIndex index = next_index_++;
  output_ << encode_log_line(index, type, payload) << '\n';
  if (!output_) {
    throw std::runtime_error("failed to append event log record");
  }
  return index;
}

void EventLog::flush() {
  std::lock_guard lock(mutex_);
  if (output_) {
    output_.flush();
  }
}

const std::filesystem::path& EventLog::path() const {
  return path_;
}

EventIndex EventLog::next_index() const {
  std::lock_guard lock(mutex_);
  return next_index_;
}

}  // namespace edgefleet
