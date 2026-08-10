#include "engine/core/profiling.h"
#include "engine/jobs/job_system.h"
#include "engine/world/chunk_coords.h"

#include <chrono>
#include <algorithm>
#include <cstdint>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
struct Result {
    std::string workload;
    std::uint64_t entity_count = 0;
    double elapsed_seconds = 0.0;
    double operations_per_second = 0.0;
    std::uint64_t approximate_memory_bytes = 0;
    std::size_t threads = 1;
};

Result run_benchmark(std::string workload, std::uint64_t count, std::size_t requested_threads) {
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
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage: metroplex_benchmark <population|buildings|roads|chunks|economy> <count> [--json] [--threads N]\n";
        return 2;
    }
    try {
        std::size_t count_end = 0;
        const auto count = std::stoull(argv[2], &count_end);
        if (count_end != std::string(argv[2]).size()) throw std::runtime_error("invalid count");
        bool json = false;
        std::size_t threads = 1;
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--json") json = true;
            else if (std::string(argv[i]) == "--threads" && i + 1 < argc) threads = std::stoull(argv[++i]);
            else throw std::runtime_error(std::string("unknown option: ") + argv[i]);
        }
        const std::string workload = argv[1];
        if (workload != "population" && workload != "buildings" && workload != "roads" && workload != "chunks" && workload != "economy") throw std::runtime_error("unknown workload");
        print_result(run_benchmark(workload, count, threads), json);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "benchmark error: " << error.what() << '\n';
        return 1;
    }
}
