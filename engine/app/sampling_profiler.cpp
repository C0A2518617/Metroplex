// Diagnostic in-process sampling profiler for the main (game) thread.
// Enabled only by METROPLEX_SAMPLE_PROFILE=<report path>; it needs no
// administrator rights, unlike ETW. A sampler thread suspends the main thread
// about once per millisecond, copies its registers and the top of its stack,
// and resumes it at once. Nothing is allocated or locked while the thread is
// suspended (that could deadlock on a heap or loader lock it holds); the stack
// is unwound afterwards from the copy. The report symbolizes with DbgHelp, so
// function and line names need a PDB (METROPLEX_PROFILE_SYMBOLS=ON build).
#include "engine/app/sampling_profiler.h"
#include "engine/core/log.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#pragma comment(lib, "dbghelp.lib")

namespace metroplex::app {
namespace {

class SamplingProfiler {
public:
    static SamplingProfiler& instance() { static SamplingProfiler profiler; return profiler; }

    // Starts once; later calls are ignored. Call from the thread to sample.
    void start() {
        if (running_.exchange(true)) return;
        char path[1024]{}; std::size_t size = 0;
        if (getenv_s(&size, path, "METROPLEX_SAMPLE_PROFILE") || !size) { running_ = false; return; }
        path_ = path;
        HANDLE target = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target,
                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            running_ = false; return;
        }
        target_ = target;
        NT_TIB* tib = reinterpret_cast<NT_TIB*>(NtCurrentTeb());
        stack_high_ = reinterpret_cast<std::uintptr_t>(tib->StackBase);
        frames_.assign(max_samples * max_depth, 0U);
        depths_.assign(max_samples, 0U);
        copy_.assign((stack_copy_bytes + stack_copy_padding) / sizeof(std::uint64_t), 0U);
        stop_ = false;
        sampler_ = std::thread([this] { run(); });
    }

    void stop_and_report() {
        if (!running_.load() || !sampler_.joinable()) return;
        stop_ = true;
        sampler_.join();
        report();
        CloseHandle(target_); target_ = nullptr;
    }

    ~SamplingProfiler() { stop_and_report(); }

private:
    static constexpr std::size_t max_samples = 120000U;
    static constexpr std::size_t max_depth = 48U;
    static constexpr std::size_t stack_copy_bytes = 256U * 1024U;
    static constexpr std::size_t stack_copy_padding = 256U * 1024U;

    void run() {
        timeBeginPeriodSafe(true);
        while (!stop_.load(std::memory_order_relaxed) && count_ < max_samples) {
            Sleep(1);
            CONTEXT context{}; context.ContextFlags = CONTEXT_FULL;
            if (SuspendThread(target_) == static_cast<DWORD>(-1)) continue;
            const bool got = GetThreadContext(target_, &context) != FALSE;
            std::size_t copied = 0;
            if (got && context.Rsp < stack_high_) {
                copied = std::min<std::size_t>(stack_copy_bytes, stack_high_ - context.Rsp);
                std::memcpy(copy_.data(), reinterpret_cast<const void*>(context.Rsp), copied);
            }
            ResumeThread(target_);
            if (!got) continue;
            if (!unwind_guarded(context, copied)) continue;
            depths_[count_] = static_cast<std::uint8_t>(last_depth_);
            ++count_;
        }
        timeBeginPeriodSafe(false);
    }

    // Unwind against the copied stack: RSP is rebased into the copy, so the
    // return addresses read below are those at the moment of the sample.
    // Structured-exception guard: a frame whose unwind data reaches outside
    // the copied window is dropped instead of crashing the game.
    bool unwind_guarded(const CONTEXT& context, std::size_t copied) {
        __try { unwind(context, copied); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void unwind(CONTEXT context, std::size_t copied) {
        auto* out = &frames_[count_ * max_depth];
        std::size_t depth = 0;
        const std::uintptr_t original = context.Rsp;
        const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(copy_.data());
        context.Rsp = base;
        while (depth < max_depth && context.Rip) {
            out[depth++] = context.Rip;
            DWORD64 image = 0;
            auto* function = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
            if (context.Rsp < base || context.Rsp + 8U > base + copied) break;
            if (!function) {
                context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                context.Rsp += 8U;
            } else {
                void* handler = nullptr; DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context,
                    &handler, &establisher, nullptr);
            }
            // A frame-pointer frame restores an original stack address; map it back.
            if (context.Rsp >= original && context.Rsp < original + copied)
                context.Rsp = base + (context.Rsp - original);
        }
        last_depth_ = depth;
    }

    static void timeBeginPeriodSafe(bool begin) {
        using Fn = UINT(WINAPI*)(UINT);
        static HMODULE winmm = LoadLibraryW(L"winmm.dll");
        if (!winmm) return;
        auto fn = reinterpret_cast<Fn>(GetProcAddress(winmm, begin ? "timeBeginPeriod" : "timeEndPeriod"));
        if (fn) fn(1);
    }

    struct Symbol { std::string function; std::string line; };

    void report() {
        HANDLE process = GetCurrentProcess();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        SymInitialize(process, nullptr, TRUE);
        std::unordered_map<std::uint64_t, Symbol> cache;
        const auto resolve = [&](std::uint64_t address) -> const Symbol& {
            auto found = cache.find(address);
            if (found != cache.end()) return found->second;
            Symbol symbol;
            alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512]{};
            auto* info = reinterpret_cast<SYMBOL_INFO*>(buffer);
            info->SizeOfStruct = sizeof(SYMBOL_INFO); info->MaxNameLen = 511;
            DWORD64 displacement = 0;
            if (SymFromAddr(process, address, &displacement, info)) symbol.function.assign(info->Name, info->NameLen);
            else {
                char module[MAX_PATH]{}; HMODULE handle = nullptr;
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCSTR>(address), &handle)) GetModuleFileNameA(handle, module, MAX_PATH);
                symbol.function = std::string("?") + (std::strrchr(module, '\\') ? std::strrchr(module, '\\') + 1 : module);
            }
            IMAGEHLP_LINE64 line{}; line.SizeOfStruct = sizeof(line); DWORD line_displacement = 0;
            if (SymGetLineFromAddr64(process, address, &line_displacement, &line) && line.FileName) {
                const char* file = line.FileName;
                if (const char* engine = std::strstr(file, "engine\\")) file = engine;
                symbol.line = std::string(file) + ":" + std::to_string(line.LineNumber);
            }
            return cache.emplace(address, std::move(symbol)).first->second;
        };
        std::unordered_map<std::string, std::size_t> self, inclusive, lines, waits, engine_self, leaf_sites, outer_sites;
        for (std::size_t sample = 0; sample < count_; ++sample) {
            const auto* frame = &frames_[sample * max_depth];
            std::unordered_set<std::string> seen_function, seen_line;
            bool waiting = false, attributed = false;
            std::string leaf;
            // Callers outside a hot shared helper: the first engine frame in a
            // different file than the first engine frame of the sample.
            {
                std::string first_file; bool found_first = false;
                for (std::size_t i = 0; i < depths_[sample]; ++i) {
                    const auto& symbol = resolve(i ? frame[i] - 1U : frame[i]);
                    if (symbol.line.find("engine\\") != 0) continue;
                    const auto file = symbol.line.substr(0, symbol.line.rfind(':'));
                    if (!found_first) { found_first = true; first_file = file; continue; }
                    if (file != first_file) { ++outer_sites[first_file + "  <-  " + symbol.line]; break; }
                }
            }
            for (std::size_t i = 0; i < depths_[sample]; ++i) {
                // Return addresses point after the call; step back into it.
                const auto& symbol = resolve(i ? frame[i] - 1U : frame[i]);
                if (i == 0) {
                    ++self[symbol.function];
                    leaf = symbol.function.substr(0, 60);
                    waiting = symbol.function.find("Wait") != std::string::npos ||
                        symbol.function.find("Delay") != std::string::npos;
                }
                if (!attributed && symbol.line.find("engine\\") == 0) {
                    attributed = true;
                    ++(waiting ? waits : engine_self)[symbol.line + "  [" + symbol.function.substr(0, 90) + "]"];
                    ++leaf_sites[leaf + "  <-  " + symbol.line];
                }
                if (seen_function.insert(symbol.function).second) ++inclusive[symbol.function];
                if (!symbol.line.empty() && symbol.line.find("engine\\") == 0 &&
                    seen_line.insert(symbol.line).second) ++lines[symbol.line];
            }
        }
        SymCleanup(process);
        std::ofstream out(path_);
        const auto dump = [&](const char* title, const auto& table, std::size_t limit) {
            std::vector<std::pair<std::size_t, std::string>> rows;
            for (const auto& [name, hits] : table) rows.emplace_back(hits, name);
            std::sort(rows.rbegin(), rows.rend());
            out << "== " << title << " (samples=" << count_ << ")\n";
            for (std::size_t i = 0; i < rows.size() && i < limit; ++i)
                out << rows[i].first * 100.0 / std::max<std::size_t>(1U, count_) << "%\t" << rows[i].second << "\n";
        };
        dump("waits by first engine line", waits, 60);
        dump("self by first engine line (includes system callees)", engine_self, 120);
        dump("leaf function by first engine line", leaf_sites, 120);
        dump("first engine file by caller in another file", outer_sites, 80);
        dump("inclusive by source line (engine)", lines, 250);
        dump("inclusive by function", inclusive, 150);
        dump("self by function", self, 80);
    }

    std::atomic<bool> running_{false}, stop_{false};
    std::string path_;
    HANDLE target_ = nullptr;
    std::uintptr_t stack_high_ = 0;
    std::thread sampler_;
    std::vector<std::uint64_t> frames_, copy_;
    std::vector<std::uint8_t> depths_;
    std::size_t count_ = 0, last_depth_ = 0;
};


// Stall watchdog (always on, one thread waking every 2 s). It reuses the
// sampler's rule of never allocating while the target is suspended: the
// registers and a stack copy go into preallocated buffers, and the unwind and
// the logging happen after the thread resumed.
class StallWatchdog {
public:
    static StallWatchdog& instance() { static StallWatchdog watchdog; return watchdog; }
    ~StallWatchdog() { stop(); }
    void start() {
        if (started_.exchange(true)) return;
        HANDLE stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_event) { started_.store(false); return; }
        HANDLE target = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target,
                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            CloseHandle(stop_event);
            started_.store(false);
            return;
        }
        stop_event_ = stop_event;
        target_ = target;
        stack_high_ = reinterpret_cast<std::uintptr_t>(reinterpret_cast<NT_TIB*>(NtCurrentTeb())->StackBase);
        copy_.assign((stack_bytes + 4096U) / sizeof(std::uint64_t), 0U);
        beat();
        thread_ = std::thread([this] { run(); });
    }
    void beat() { last_beat_ms_.store(GetTickCount64(), std::memory_order_release); }
    void stop() {
        if (!stop_event_) return;
        SetEvent(stop_event_);
        if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id())
            thread_.join();
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
        if (target_) {
            CloseHandle(target_);
            target_ = nullptr;
        }
    }

private:
    static constexpr std::size_t stack_bytes = 128U * 1024U;
    static constexpr std::size_t max_depth = 32U;
    static constexpr ULONGLONG stall_ms = 15000U, repeat_ms = 30000U;

    static bool safe_copy_stack(void* dst, const void* src, std::size_t bytes) noexcept {
        __try {
            std::memcpy(dst, src, bytes);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    void run() {
        ULONGLONG last_report = 0;
        while (WaitForSingleObject(stop_event_, 2000) == WAIT_TIMEOUT) {
            const auto beat_ms = last_beat_ms_.load(std::memory_order_acquire);
            const auto now = GetTickCount64();
            const auto idle = now > beat_ms ? (now - beat_ms) : 0ULL;
            if (idle < stall_ms) { last_report = 0; continue; }
            if (last_report != 0 && now > last_report && now - last_report < repeat_ms) continue;
            last_report = now;
            report(idle);
        }
    }

    void report(ULONGLONG idle) {
        CONTEXT context{}; context.ContextFlags = CONTEXT_FULL;
        std::size_t copied = 0; bool got = false;
        if (SuspendThread(target_) != static_cast<DWORD>(-1)) {
            got = GetThreadContext(target_, &context) != FALSE;
            if (got && context.Rsp < stack_high_) {
                copied = std::min<std::size_t>(stack_bytes, stack_high_ - context.Rsp);
                if (!safe_copy_stack(copy_.data(), reinterpret_cast<const void*>(context.Rsp), copied))
                    copied = 0;
            }
            ResumeThread(target_);
        }
        if (!got) { core::log_format(core::LogLevel::Warning, "Stall watchdog: main thread idle {} s; context unavailable", idle / 1000U); return; }
        std::array<std::uint64_t, max_depth> frames{};
        const auto depth = unwind(context, copied, frames);
        std::string text;
        for (std::size_t i = 0; i < depth; ++i) {
            char module[MAX_PATH]{}; HMODULE handle = nullptr;
            const auto address = frames[i];
            std::string name = "?";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(address), &handle) && GetModuleFileNameA(handle, module, MAX_PATH)) {
                const char* base = std::strrchr(module, '\\');
                name = std::string(base ? base + 1 : module) + "+0x" + hex(address - reinterpret_cast<std::uintptr_t>(handle));
            } else name = "0x" + hex(address);
            text += (i ? " < " : "") + name;
        }
        core::log_format(core::LogLevel::Warning,
            "Stall watchdog: main thread has not advanced for {} s; stack: {}", idle / 1000U, text);
    }

    static std::string hex(std::uint64_t value) {
        char buffer[24]; std::snprintf(buffer, sizeof(buffer), "%llx", static_cast<unsigned long long>(value));
        return buffer;
    }

    std::size_t unwind(CONTEXT context, std::size_t copied, std::array<std::uint64_t, max_depth>& out) {
        std::size_t depth = 0;
        __try {
            const std::uintptr_t original = context.Rsp;
            const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(copy_.data());
            context.Rsp = base;
            while (depth < max_depth && context.Rip) {
                out[depth++] = context.Rip;
                DWORD64 image = 0;
                auto* function = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
                if (context.Rsp < base || context.Rsp + 8U > base + copied) break;
                if (!function) {
                    context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                    context.Rsp += 8U;
                } else {
                    void* handler = nullptr; DWORD64 establisher = 0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context,
                        &handler, &establisher, nullptr);
                }
                if (context.Rsp >= original && context.Rsp < original + copied)
                    context.Rsp = base + (context.Rsp - original);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return depth;
    }

    std::atomic<bool> started_{false};
    std::atomic<ULONGLONG> last_beat_ms_{0};
    HANDLE stop_event_ = nullptr;
    HANDLE target_ = nullptr;
    std::uintptr_t stack_high_ = 0;
    std::vector<std::uint64_t> copy_;
    std::thread thread_;
};

} // namespace

void sampling_profiler_start() { SamplingProfiler::instance().start(); }
void sampling_profiler_stop_and_report() { SamplingProfiler::instance().stop_and_report(); }
void stall_watchdog_start() { StallWatchdog::instance().start(); }
void stall_watchdog_beat() { StallWatchdog::instance().beat(); }
void stall_watchdog_stop() { StallWatchdog::instance().stop(); }

} // namespace metroplex::app
#else
namespace metroplex::app {
void sampling_profiler_start() {}
void sampling_profiler_stop_and_report() {}
void stall_watchdog_start() {}
void stall_watchdog_beat() {}
void stall_watchdog_stop() {}
}
#endif
