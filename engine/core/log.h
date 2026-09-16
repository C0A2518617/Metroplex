#pragma once

#include <filesystem>
#include <format>
#include <cstdint>
#include <utility>
#include <string_view>

namespace metroplex::core {

enum class LogLevel { Trace, Info, Warning, Error, Fatal };

struct LogRetentionPolicy {
    std::uintmax_t maximum_file_bytes = 4U * 1024U * 1024U;
    std::uint32_t retained_generations = 3U;
    // Windows: routine lines are immediately written to the OS, but only
    // Warning/Error/Fatal and shutdown force storage synchronization. Opt in
    // to the former per-line durability for diagnostic comparisons.
    bool flush_every_message = false;
};

void initialize_logging(const std::filesystem::path& log_path = "logs/metroplex.log",
    LogRetentionPolicy retention = {});
void shutdown_logging();
void log(LogLevel level, std::string_view message);

template <typename... Args>
void log_format(LogLevel level, std::format_string<Args...> format, Args&&... args) {
    log(level, std::format(format, std::forward<Args>(args)...));
}

} // namespace metroplex::core
