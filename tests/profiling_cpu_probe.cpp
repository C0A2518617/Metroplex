#include "engine/core/profiling.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {

std::uint64_t runWork() {
    METROPLEX_ZONE_SCOPED("Probe.Cpu.Work");
    METROPLEX_ZONE_SCOPED("Probe.Cpu.SameScope");
    std::uint64_t checksum = 0;
    for (std::uint64_t i = 0; i != 16; ++i) {
        METROPLEX_ZONE_SCOPED("Probe.Cpu.Step");
        // Exercise repeated zones on one line as well as one lexical scope.
        METROPLEX_ZONE_SCOPED("Probe.Cpu.PairA"); METROPLEX_ZONE_SCOPED("Probe.Cpu.PairB");
        checksum += (i + 1) * (i + 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return checksum;
}

} // namespace

int main(int argc, char** argv) {
    const bool waitForProfiler = argc == 2 && std::strcmp(argv[1], "--wait-for-profiler") == 0;
    if (argc > 1 && !waitForProfiler) {
        std::fputs("Usage: metroplex_profiling_cpu_probe [--wait-for-profiler]\n", stderr);
        return 2;
    }
    if (waitForProfiler) {
#if defined(METROPLEX_TRACY_AVAILABLE)
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!TracyIsConnected) {
            if (std::chrono::steady_clock::now() >= deadline) {
                std::fputs("Timed out waiting for Tracy profiler\n", stderr);
                return 3;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::puts("Tracy profiler connected");
#else
        std::fputs("Probe was built without Tracy\n", stderr);
        return 4;
#endif
    }
    const auto checksum = runWork();
    std::printf("CPU probe checksum: %llu; expected zones when connected: 50\n",
        static_cast<unsigned long long>(checksum));
    return checksum == 1496 ? 0 : 1;
}
