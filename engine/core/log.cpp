#include "engine/core/log.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace metroplex::core {
namespace {
std::mutex g_mutex;
std::ofstream g_file;
std::filesystem::path g_path;
LogRetentionPolicy g_retention{};
std::uintmax_t g_current_bytes = 0U;

#ifdef _WIN32
HANDLE g_process_mutex = nullptr;

std::uint64_t stable_path_hash(std::wstring_view value) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto character : value) {
        hash ^= static_cast<std::uint16_t>(character);
        hash *= 1099511628211ULL;
    }
    return hash;
}

class ProcessLogLock {
public:
    explicit ProcessLogLock(HANDLE mutex) : mutex_(mutex) {
        if (mutex_ != nullptr) {
            const auto result = WaitForSingleObject(mutex_, 5000U);
            locked_ = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        }
    }
    ~ProcessLogLock() { if (locked_) ReleaseMutex(mutex_); }
    [[nodiscard]] bool locked() const noexcept { return locked_; }
private:
    HANDLE mutex_ = nullptr;
    bool locked_ = false;
};

void flush_active_log() noexcept {
    if (g_path.empty()) return;
    ProcessLogLock process_lock(g_process_mutex);
    if (g_process_mutex != nullptr && !process_lock.locked()) return;
    const auto file = CreateFileW(g_path.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    FlushFileBuffers(file);
    CloseHandle(file);
}
#endif

std::filesystem::path archive_path(std::uint32_t generation) {
    return std::filesystem::path{g_path.string() + "." + std::to_string(generation)};
}

void open_active_log() noexcept {
#ifndef _WIN32
    g_file.clear();
    g_file.open(g_path, std::ios::out | std::ios::app);
#else
    const auto file = CreateFileW(g_path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
#endif
    std::error_code ec;
    g_current_bytes = std::filesystem::file_size(g_path, ec);
    if (ec) g_current_bytes = 0U;
}

bool rotate_logs() noexcept {
#ifndef _WIN32
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
#endif
    std::error_code ec;
    if (g_retention.retained_generations == 0U) {
        std::ofstream truncate(g_path, std::ios::out | std::ios::trunc);
        truncate.close();
        open_active_log();
#ifdef _WIN32
        return std::filesystem::exists(g_path, ec) && !ec;
#else
        return g_file.is_open();
#endif
    }
    std::filesystem::remove(archive_path(g_retention.retained_generations), ec);
    for (auto generation = g_retention.retained_generations; generation > 1U; --generation) {
        ec.clear();
        const auto previous = archive_path(generation - 1U);
        if (std::filesystem::exists(previous, ec) && !ec) {
            std::filesystem::rename(previous, archive_path(generation), ec);
            if (ec) { open_active_log(); return false; }
        }
    }
    ec.clear();
    if (std::filesystem::exists(g_path, ec) && !ec) {
        std::filesystem::rename(g_path, archive_path(1U), ec);
        if (ec) { open_active_log(); return false; }
    }
    open_active_log();
#ifdef _WIN32
    return std::filesystem::exists(g_path, ec) && !ec;
#else
    return g_file.is_open();
#endif
}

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

void initialize_logging(const std::filesystem::path& log_path, LogRetentionPolicy retention) {
    std::scoped_lock lock(g_mutex);
    if (g_file.is_open()) { g_file.flush(); g_file.close(); }
#ifdef _WIN32
    flush_active_log();
    if (g_process_mutex != nullptr) { CloseHandle(g_process_mutex); g_process_mutex = nullptr; }
#endif
    std::error_code error;
    if (log_path.has_parent_path()) {
        std::filesystem::create_directories(log_path.parent_path(), error);
    }
    g_path = log_path;
    g_retention.maximum_file_bytes = std::max<std::uintmax_t>(1U, retention.maximum_file_bytes);
    g_retention.retained_generations = std::min<std::uint32_t>(retention.retained_generations, 16U);
    g_retention.flush_every_message = retention.flush_every_message;
#ifdef _WIN32
    auto absolute_path = std::filesystem::absolute(g_path, error);
    if (error) absolute_path = g_path;
    const auto mutex_name = std::format(L"Local\\MetroplexLog_{:016X}", stable_path_hash(absolute_path.native()));
    g_process_mutex = CreateMutexW(nullptr, FALSE, mutex_name.c_str());
    ProcessLogLock process_lock(g_process_mutex);
#endif
    g_current_bytes = std::filesystem::file_size(g_path, error);
    if (error) g_current_bytes = 0U;
    if (g_current_bytes >= g_retention.maximum_file_bytes) rotate_logs();
    else open_active_log();
}

void shutdown_logging() {
    std::scoped_lock lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
#ifdef _WIN32
    flush_active_log();
    if (g_process_mutex != nullptr) { CloseHandle(g_process_mutex); g_process_mutex = nullptr; }
#endif
    g_path.clear();
    g_current_bytes = 0U;
}

void log(LogLevel level, std::string_view message) {
    const auto now = std::chrono::system_clock::now();
    const auto timestamp = std::format("{:%Y-%m-%d %H:%M:%S}", now);
    std::scoped_lock lock(g_mutex);
    const auto line = std::format("[{}] [{}] {}", timestamp, level_name(level), message);
    std::ostream& console = level == LogLevel::Error || level == LogLevel::Fatal ? std::cerr : std::cout;
    console << line << '\n';
    if (g_path.empty()) return;
#ifdef _WIN32
    ProcessLogLock process_lock(g_process_mutex);
    if (g_process_mutex != nullptr && !process_lock.locked()) return;
#endif
    std::error_code ec;
    const auto disk_size = std::filesystem::file_size(g_path, ec);
    if (!ec) g_current_bytes = disk_size;
    const auto bytes = static_cast<std::uintmax_t>(line.size() + 1U);
    if (g_current_bytes > 0U && g_current_bytes + bytes > g_retention.maximum_file_bytes)
        rotate_logs();
#ifdef _WIN32
    const auto file = CreateFileW(g_path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const auto output = line + '\n';
    DWORD written = 0U;
    const auto output_bytes = static_cast<DWORD>(output.size());
    const auto wrote = WriteFile(file, output.data(), output_bytes,
        &written, nullptr) != FALSE && written == output_bytes;
    // WriteFile keeps routine logs visible to other readers immediately.
    // Forcing storage completion for each informational line stalls the
    // caller (often the render thread) even with an otherwise idle GPU/CPU.
    if (g_retention.flush_every_message || level == LogLevel::Warning ||
        level == LogLevel::Error || level == LogLevel::Fatal) FlushFileBuffers(file);
    CloseHandle(file);
    if (wrote) g_current_bytes += bytes;
#else
    if (!g_file.is_open()) open_active_log();
    if (!g_file.is_open()) return;
    g_file << line << '\n';
    g_file.flush();
    if (g_file) g_current_bytes += bytes;
    else { g_file.clear(); g_file.close(); }
#endif
}
} // namespace metroplex::core
