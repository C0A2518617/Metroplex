#include "engine/core/log.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::string read(const std::filesystem::path& path) {
    std::ifstream input(path);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
struct CaptureConsole {
    std::streambuf* previous;
    explicit CaptureConsole(std::streambuf* target) : previous(std::cout.rdbuf(target)) {}
    ~CaptureConsole() { std::cout.rdbuf(previous); }
};
}

int main(int argc, char** argv) {
    using namespace metroplex::core;
    const auto root = std::filesystem::temp_directory_path() /
        ("metroplex_log_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        const auto path = root / "current.log";
        initialize_logging(path);
        log(LogLevel::Info, "visible-before-shutdown");
        require(read(path).find("visible-before-shutdown") != std::string::npos,
            "routine log was buffered only in process memory");
        log(LogLevel::Trace, "trace-before-shutdown");
        log(LogLevel::Warning, "warning-before-shutdown");
        log(LogLevel::Error, "error-before-shutdown");
        log(LogLevel::Fatal, "fatal-before-shutdown");
        const auto before = read(path);
        for (const auto* marker : {"trace-", "warning-", "error-", "fatal-"})
            require(before.find(marker) != std::string::npos, "missing log level");
        initialize_logging(root / "replacement.log");
        require(read(path) == before, "reinitialization changed existing log");
        log(LogLevel::Info, "replacement-written");
        shutdown_logging();
        require(read(root / "replacement.log").find("replacement-written") != std::string::npos,
            "shutdown lost a routine line");

        if (argc > 1 && std::string_view(argv[1]) == "--benchmark") {
            constexpr int rounds = 4, lines = 16;
            double forced_ms = 0.0, ordinary_ms = 0.0;
            // Same process, same file and messages; alternate ordering to avoid
            // attributing warm-up or background load to either policy.
            std::ostringstream console_capture;
            for (int round = 0; round < rounds; ++round) {
                for (int mode = 0; mode < 2; ++mode) {
                    const bool forced = (mode + round) % 2 == 0;
                    initialize_logging(root / "benchmark.log", {.flush_every_message = forced});
                    CaptureConsole capture(console_capture.rdbuf());
                    const auto started = std::chrono::steady_clock::now();
                    for (int line = 0; line < lines; ++line)
                        log(LogLevel::Info, "representative routine city runtime diagnostic message");
                    const auto elapsed = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started).count();
                    (forced ? forced_ms : ordinary_ms) += elapsed;
                    shutdown_logging();
                }
            }
            std::cout << "forced_ms_per_line=" << forced_ms / (rounds * lines)
                << " ordinary_ms_per_line=" << ordinary_ms / (rounds * lines) << '\n';
        }
        std::filesystem::remove_all(root);
        std::cout << "logging visibility tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        shutdown_logging();
        std::cerr << error.what() << " (evidence retained at " << root << ")\n";
        return 1;
    }
}
