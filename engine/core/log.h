#pragma once

#include <filesystem>
#include <format>
#include <utility>
#include <string_view>

namespace metroplex::core {

enum class LogLevel { Trace, Info, Warning, Error, Fatal };

void initialize_logging(const std::filesystem::path& log_path = "logs/metroplex.log");
void shutdown_logging();
void log(LogLevel level, std::string_view message);

template <typename... Args>
void log_format(LogLevel level, std::format_string<Args...> format, Args&&... args) {
    log(level, std::format(format, std::forward<Args>(args)...));
}

} // namespace metroplex::core
