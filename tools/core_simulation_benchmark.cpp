#include "engine/economy/aggregate_economy.h"
#include "engine/utilities/utility_system.h"
#include "engine/world/chunk_world.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace metroplex;
    const std::string workload = argc > 1 ? argv[1] : "utilities";
    const auto chunks = argc > 2 ? static_cast<std::uint32_t>(std::stoul(argv[2])) : 4096U;
    const auto population = argc > 3 ? std::stoull(argv[3]) : 10'000'000ULL;
    const auto ticks = argc > 4 ? static_cast<std::uint32_t>(std::stoul(argv[4])) : 32U;
    if (workload != "utilities" || chunks == 0U || ticks == 0U) { std::cerr << "usage: metroplex_core_benchmark utilities <chunks> <population> <ticks>\n"; return 2; }
    world::ChunkWorld world({population, chunks, 0xBEEFU});
    economy::AggregateEconomy economy(world);
    utilities::UtilitySystem system(chunks, {.update_period = 1U});
    std::uint64_t id = 1U;
    for (std::size_t kind = 0; kind < utilities::UtilityKindCount; ++kind) {
        if (!system.add_facility({id++, static_cast<utilities::UtilityKind>(kind), 0U, chunks, static_cast<double>(population) * 4.0,
            static_cast<double>(population) * 4.0, 1.0e6, 1000.0, 250.0, true})) return 3;
    }
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) system.tick(tick, world, economy, population / 2.0, 0.9);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "{\"workload\":\"utilities\",\"chunks\":" << chunks << ",\"population\":" << population
        << ",\"ticks\":" << ticks << ",\"elapsed_ms\":" << elapsed << ",\"memory_bytes\":" << system.metrics().memory_bytes
        << ",\"state_hash\":" << system.state_hash() << ",\"stable\":" << (system.metrics().stable ? "true" : "false") << "}\n";
    return system.metrics().stable ? 0 : 1;
}
