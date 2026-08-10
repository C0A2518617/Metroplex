#include "engine/core/log.h"

#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <utility>

namespace metroplex::core {
namespace {
std::mutex g_mutex;
std::ofstream g_file;

std::string_view level_name(LogLevel level) {
    switch (level) {
    case LogLevel::Trace: return "Trace";
    case LogLevel::Info: return "Info";
    case LogLevel::Warning: return "Warning";
    case LogLevel::Error: return "Error";
    case LogLevel::Fatal: return "Fatal";
    }
    return "Unknown";
}
} // namespace

void initialize_logging(const std::filesystem::path& log_path) {
    std::scoped_lock lock(g_mutex);
    std::error_code error;
    if (log_path.has_parent_path()) {
        std::filesystem::create_directories(log_path.parent_path(), error);
    }
    g_file.open(log_path, std::ios::out | std::ios::app);
}

void shutdown_logging() {
    std::scoped_lock lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
}

void log(LogLevel level, std::string_view message) {
    const auto now = std::chrono::system_clock::now();
    const auto timestamp = std::format("{:%Y-%m-%d %H:%M:%S}", now);
    std::scoped_lock lock(g_mutex);
    const auto line = std::format("[{}] [{}] {}", timestamp, level_name(level), message);
    std::ostream& console = level == LogLevel::Error || level == LogLevel::Fatal ? std::cerr : std::cout;
    console << line << '\n';
    if (g_file.is_open()) {
        g_file << line << '\n';
        g_file.flush();
    }
}
} // namespace metroplex::core
