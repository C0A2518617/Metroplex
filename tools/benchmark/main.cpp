#include "engine/core/profiling.h"
#include "engine/jobs/job_system.h"
#include "engine/simulation/population_lod.h"
#include "engine/world/chunk_coords.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <Windows.h>
#include <psapi.h>
#endif

namespace {

struct Result {
    std::string workload;
    std::uint64_t entity_count = 0;
    double elapsed_seconds = 0.0;
    double operations_per_second = 0.0;
    std::uint64_t approximate_memory_bytes = 0;
    std::size_t threads = 1;
};

Result run_simple_benchmark(std::string workload, std::uint64_t count, std::size_t requested_threads) {
    if (count > 100'000'000ULL) throw std::runtime_error("entity count is capped at 100,000,000 for a safe local run");
    const auto threads = requested_threads == 0 ? 1 : requested_threads;
    const auto start = std::chrono::steady_clock::now();
    std::uint64_t memory = 0;
    {
        metroplex::core::ScopedZone zone(workload);
        if (workload == "chunks") {
            std::vector<metroplex::world::ChunkCoord> data(static_cast<std::size_t>(count));
            for (std::uint64_t i = 0; i < count; ++i) data[static_cast<std::size_t>(i)] = {static_cast<std::int32_t>(i % 2048), static_cast<std::int32_t>(i / 2048)};
            memory = static_cast<std::uint64_t>(data.capacity() * sizeof(data[0]));
        } else {
            std::vector<std::uint64_t> data(static_cast<std::size_t>(count));
            const auto worker = [&data](std::size_t begin, std::size_t end) {
                for (std::size_t i = begin; i < end; ++i) data[i] = (static_cast<std::uint64_t>(i) * 2654435761ULL) ^ (static_cast<std::uint64_t>(i) >> 3U);
            };
            if (threads <= 1 || count < 4096) {
                worker(0, data.size());
            } else {
                metroplex::jobs::JobSystem jobs(threads);
                const auto chunk = (data.size() + threads - 1) / threads;
                for (std::size_t i = 0; i < threads; ++i) {
                    const auto begin = i * chunk;
                    const auto end = std::min(data.size(), begin + chunk);
                    if (begin < end) jobs.submit([&data, begin, end, worker] { worker(begin, end); });
                }
                jobs.wait_idle();
            }
            memory = static_cast<std::uint64_t>(data.capacity() * sizeof(data[0]));
        }
    }
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return {std::move(workload), count, elapsed, elapsed > 0.0 ? static_cast<double>(count) / elapsed : 0.0, memory, threads};
}

void print_result(const Result& result, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"{}\",\"entity_count\":{},\"elapsed_seconds\":{:.9f},\"operations_per_second\":{:.3f},\"approximate_memory_bytes\":{},\"threads\":{}}}\n",
            result.workload, result.entity_count, result.elapsed_seconds, result.operations_per_second, result.approximate_memory_bytes, result.threads);
    } else {
        std::cout << "workload: " << result.workload << '\n'
                  << "entity count: " << result.entity_count << '\n'
                  << "elapsed time: " << result.elapsed_seconds << " s\n"
                  << "operations/sec: " << result.operations_per_second << '\n'
                  << "approximate memory: " << result.approximate_memory_bytes << " bytes\n"
                  << "threads: " << result.threads << '\n';
    }
}

struct ScenarioMetrics {
    double hot_update_ms = 0.0;
    double warm_update_ms = 0.0;
    double cold_update_ms = 0.0;
    double world_tick_ms = 0.0;
    std::uint64_t detailed_records = 0;
    std::uint64_t aggregate_records = 0;
    std::uint64_t ticks = 0;
    metroplex::world::MemoryBreakdown memory{};
};

void accumulate(ScenarioMetrics& total, const metroplex::simulation::PopulationTickMetrics& tick) noexcept {
    total.hot_update_ms += tick.hot_update_ms;
    total.warm_update_ms += tick.warm_update_ms;
    total.cold_update_ms += tick.cold_update_ms;
    total.world_tick_ms += tick.world_tick_ms;
    total.detailed_records += tick.detailed_records_processed;
    total.aggregate_records += tick.aggregate_records_processed;
    ++total.ticks;
}

std::uint64_t process_working_set_bytes() noexcept {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != FALSE) {
        return static_cast<std::uint64_t>(counters.WorkingSetSize);
    }
#endif
    return 0;
}

ScenarioMetrics run_scenario(
    std::uint32_t chunk_count,
    std::uint64_t population,
    std::uint32_t hot_count,
    std::uint32_t warm_count,
    std::uint32_t ticks,
    std::size_t threads,
    bool all_hot) {
    metroplex::world::ChunkWorld world({population, chunk_count, 0x4D4554524F504C58ULL});
    if (all_hot) {
        for (const auto& chunk : world.chunks()) world.set_state(chunk.coord(), metroplex::world::ChunkState::Hot);
    } else {
        const auto chunks = world.chunks();
        const auto bounded_hot = std::min<std::uint32_t>(hot_count, chunk_count);
        const auto bounded_warm = std::min<std::uint32_t>(warm_count, chunk_count - bounded_hot);
        for (std::uint32_t index = 0; index < bounded_hot; ++index) world.set_state(chunks[index].coord(), metroplex::world::ChunkState::Hot);
        for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) world.set_state(chunks[index].coord(), metroplex::world::ChunkState::Warm);
    }
    if (!world.validate_invariants()) throw std::runtime_error("invalid chunk world before benchmark");

    metroplex::simulation::PopulationScheduler scheduler(world);
    ScenarioMetrics result{};
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        accumulate(result, scheduler.update(tick, threads > 1, threads));
    }
    result.memory = world.memory_breakdown();
    result.memory.working_set_bytes = process_working_set_bytes();
    return result;
}

struct ChunkBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t hot_chunks = 0;
    std::uint32_t warm_chunks = 0;
    std::uint32_t cold_chunks = 0;
    std::uint32_t ticks = 0;
    double all_hot_ms_per_tick = 0.0;
    double lod_ms_per_tick = 0.0;
    double reduction_percent = 0.0;
    double hot_update_ms = 0.0;
    double warm_update_ms = 0.0;
    double cold_update_ms = 0.0;
    std::uint64_t detailed_records_per_tick = 0;
    std::uint64_t aggregate_records_per_tick = 0;
    std::uint64_t all_hot_detailed_records_per_tick = 0;
    ScenarioMetrics lod{};
    ScenarioMetrics all_hot{};
};

ChunkBenchmarkResult run_chunk_benchmark(
    std::uint32_t chunk_count,
    std::uint64_t population,
    std::uint32_t hot_count,
    std::uint32_t warm_count,
    std::uint32_t ticks,
    std::size_t threads) {
    if (chunk_count == 0) throw std::invalid_argument("chunk count must be positive");
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (ticks == 0) throw std::invalid_argument("ticks must be positive");
    const auto bounded_hot = std::min(hot_count, chunk_count);
    const auto bounded_warm = std::min(warm_count, chunk_count - bounded_hot);
    const auto lod = run_scenario(chunk_count, population, bounded_hot, bounded_warm, ticks, threads, false);
    const auto all_hot = run_scenario(chunk_count, population, chunk_count, 0, ticks, threads, true);
    const auto all_hot_ms = all_hot.world_tick_ms / static_cast<double>(ticks);
    const auto lod_ms = lod.world_tick_ms / static_cast<double>(ticks);
    return {
        population,
        chunk_count,
        bounded_hot,
        bounded_warm,
        chunk_count - bounded_hot - bounded_warm,
        ticks,
        all_hot_ms,
        lod_ms,
        all_hot_ms > 0.0 ? (all_hot_ms - lod_ms) / all_hot_ms * 100.0 : 0.0,
        lod.hot_update_ms / ticks,
        lod.warm_update_ms / ticks,
        lod.cold_update_ms / ticks,
        lod.detailed_records / ticks,
        lod.aggregate_records / ticks,
        all_hot.detailed_records / ticks,
        lod,
        all_hot,
    };
}

void print_chunk_result(const ChunkBenchmarkResult& result, bool json) {
    const auto& memory = result.lod.memory;
    const auto detailed_people = memory.population_detail_bytes / sizeof(metroplex::world::PopulationRecord);
    const auto cold_people = result.population - static_cast<std::uint64_t>(
        static_cast<double>(result.population) * static_cast<double>(result.hot_chunks + result.warm_chunks) / static_cast<double>(result.chunks));
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"chunks\",\"population\":{},\"chunks\":{},\"hot_chunks\":{},\"warm_chunks\":{},\"cold_chunks\":{},\"ticks\":{},\"all_hot_ms_per_tick\":{:.6f},\"lod_ms_per_tick\":{:.6f},\"reduction_percent\":{:.3f},\"hot_update_ms\":{:.6f},\"warm_update_ms\":{:.6f},\"cold_update_ms\":{:.6f},\"detailed_records_per_tick\":{},\"aggregate_records_per_tick\":{},\"all_hot_detailed_records_per_tick\":{},\"population_detail_bytes\":{},\"population_aggregate_bytes\":{},\"chunk_metadata_bytes\":{},\"world_manager_bytes\":{},\"working_set_bytes\":{},\"bytes_per_resident_detailed_person\":{:.3f},\"bytes_per_cold_population\":{:.6f},\"bytes_per_chunk\":{}}}\n",
            result.population, result.chunks, result.hot_chunks, result.warm_chunks, result.cold_chunks, result.ticks,
            result.all_hot_ms_per_tick, result.lod_ms_per_tick, result.reduction_percent,
            result.hot_update_ms, result.warm_update_ms, result.cold_update_ms,
            result.detailed_records_per_tick, result.aggregate_records_per_tick, result.all_hot_detailed_records_per_tick,
            memory.population_detail_bytes, memory.population_aggregate_bytes, memory.chunk_metadata_bytes,
            memory.world_manager_bytes, memory.working_set_bytes,
            memory.population_detail_bytes / static_cast<double>(detailed_people == 0 ? 1ULL : detailed_people),
            memory.population_aggregate_bytes / static_cast<double>(cold_people == 0 ? 1ULL : cold_people),
            memory.chunk_metadata_bytes / static_cast<double>(result.chunks));
    } else {
        std::cout << "workload: chunks\n"
                  << "population: " << result.population << '\n'
                  << "chunks: " << result.chunks << " (Hot " << result.hot_chunks << ", Warm " << result.warm_chunks << ", Cold " << result.cold_chunks << ")\n"
                  << "ticks: " << result.ticks << '\n'
                  << "All-Hot ms/tick: " << result.all_hot_ms_per_tick << '\n'
                  << "LOD ms/tick: " << result.lod_ms_per_tick << '\n'
                  << "reduction: " << result.reduction_percent << "%\n"
                  << "Hot update ms: " << result.hot_update_ms << '\n'
                  << "Warm update ms: " << result.warm_update_ms << '\n'
                  << "Cold update ms: " << result.cold_update_ms << '\n'
                  << "detailed records/tick: " << result.detailed_records_per_tick << '\n'
                  << "aggregate records/tick: " << result.aggregate_records_per_tick << '\n'
                  << "All-Hot detailed records/tick: " << result.all_hot_detailed_records_per_tick << '\n'
                  << "population detail: " << memory.population_detail_bytes << " bytes\n"
                  << "population aggregates: " << memory.population_aggregate_bytes << " bytes\n"
                  << "bytes/resident detailed person: " << memory.population_detail_bytes / static_cast<double>(detailed_people == 0 ? 1ULL : detailed_people) << '\n'
                  << "bytes/cold population: " << memory.population_aggregate_bytes / static_cast<double>(cold_people == 0 ? 1ULL : cold_people) << '\n'
                  << "chunk metadata: " << memory.chunk_metadata_bytes << " bytes\n"
                  << "world manager: " << memory.world_manager_bytes << " bytes\n"
                  << "working set: " << memory.working_set_bytes << " bytes\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage: metroplex_benchmark <population|buildings|roads|chunks|economy> <count> [--json] [--threads N]\n"
                     "       metroplex_benchmark chunks 1024 --population 10000000 [--ticks N] [--hot N] [--warm N]\n";
        return 2;
    }
    try {
        std::size_t count_end = 0;
        const auto count = std::stoull(argv[2], &count_end);
        if (count_end != std::string(argv[2]).size()) throw std::runtime_error("invalid count");
        bool json = false;
        std::size_t threads = 1;
        std::uint64_t population = 10'000'000ULL;
        std::uint32_t ticks = 16;
        std::uint32_t hot_count = count <= 1024 ? 1U : 9U;
        std::uint32_t warm_count = count <= 1024 ? 8U : 40U;
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--json") json = true;
            else if (std::string(argv[i]) == "--threads" && i + 1 < argc) threads = std::stoull(argv[++i]);
            else if (std::string(argv[i]) == "--population" && i + 1 < argc) population = std::stoull(argv[++i]);
            else if (std::string(argv[i]) == "--ticks" && i + 1 < argc) ticks = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--hot" && i + 1 < argc) hot_count = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--warm" && i + 1 < argc) warm_count = std::stoul(argv[++i]);
            else throw std::runtime_error(std::string("unknown option: ") + argv[i]);
        }
        const std::string workload = argv[1];
        if (workload != "population" && workload != "buildings" && workload != "roads" && workload != "chunks" && workload != "economy") throw std::runtime_error("unknown workload");
        if (workload == "chunks") {
            print_chunk_result(run_chunk_benchmark(static_cast<std::uint32_t>(count), population, hot_count, warm_count, ticks, threads), json);
        } else {
            print_result(run_simple_benchmark(workload, count, threads), json);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "benchmark error: " << error.what() << '\n';
        return 1;
    }
}
