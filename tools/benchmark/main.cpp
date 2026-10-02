#include "engine/core/profiling.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/jobs/job_system.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/terrain_render.h"
#include "engine/terrain/road_elevation.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/terrain/terrain_diagnostics.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/simulation/population_lod.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/zoning.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/persistence/world_save.h"
#include "engine/graphics/generalized_buildings.h"
#include "engine/transport/mobility_demand.h"
#include "engine/transport/transport_demand.h"
#include "engine/transport/goods_flow.h"
#include "engine/building/building_development.h"
#include "engine/rail/rail_network.h"

// Keep benchmark/save-load integration coupled to aggregate freight state layout changes.
#include "engine/transport/congestion_assignment.h"
#include "engine/finance/municipal_finance.h"
#include "engine/transport/network_assignment.h"
#include "engine/transport/road_editing.h"
#include "engine/transport/road_network.h"
#include "engine/world/chunk_coords.h"
#include "engine/world/chunk_world.h"
#include "tools/benchmark/terrain_blueprint_report.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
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

struct RoadNetworkBenchmarkResult {
    std::string fixture;
    std::uint64_t requested_segments = 0;
    std::size_t source_nodes = 0;
    std::size_t source_segments = 0;
    std::size_t routing_nodes = 0;
    std::size_t routing_edges = 0;
    double compile_ms = 0.0;
    double checked_compile_ms = 0.0;
    metroplex::transport::RoadNetworkCompileMetrics compile{};
    std::size_t source_memory_bytes = 0;
    std::size_t spatial_index_memory_bytes = 0;
    std::size_t routing_relevant_memory_bytes = 0;
    std::size_t csr_memory_bytes = 0;
    std::uint64_t topology_version = 0;
    std::uint64_t cost_capacity_version = 0;
    std::uint64_t state_hash = 0;
    std::uint64_t deterministic_state_hash = 0;
    std::size_t bucket_hit_count = 0;
};

RoadNetworkBenchmarkResult run_road_network_benchmark(
    std::uint64_t segment_count,
    std::uint64_t seed,
    const std::string& fixture) {
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::RoadNetworkSource;
    using metroplex::transport::RoadSpatialBucket;
    RoadNetworkSource source;
    if (fixture == "irregular") source = RoadNetworkSource::make_irregular_fixture();
    else if (fixture == "bridge") source = RoadNetworkSource::make_bridge_fixture();
    else if (fixture == "benchmark") source = RoadNetworkSource::make_benchmark(segment_count, seed);
    else throw std::invalid_argument("road fixture must be irregular, bridge, or benchmark");
    metroplex::transport::RoadNetworkCompileMetrics checked_metrics{};
    const auto checked = RoadNetwork::compile(source, &checked_metrics);
    metroplex::transport::RoadNetworkCompileWorkspace workspace;
    metroplex::transport::RoadNetworkCompileMetrics compile_metrics{};
    const auto network = RoadNetwork::compile_trusted(source, &compile_metrics, &workspace);
    const auto deterministic = RoadNetwork::compile_trusted(source, nullptr, &workspace);
    const auto lookup = source.segments_in_bucket(RoadSpatialBucket{0, 0});
    if (network.state_hash() != deterministic.state_hash() || network.state_hash() != checked.state_hash() ||
        network.nodes().size() != source.nodes().size() ||
        !source.validate()) throw std::runtime_error("road network compile validation failed");
    RoadNetworkBenchmarkResult result{};
    result.fixture = fixture;
    result.requested_segments = segment_count;
    result.source_nodes = source.nodes().size();
    result.source_segments = source.segments().size();
    result.routing_nodes = network.nodes().size();
    result.routing_edges = network.edges().size();
    result.compile_ms = compile_metrics.total_ms;
    result.checked_compile_ms = checked_metrics.total_ms;
    result.compile = compile_metrics;
    result.source_memory_bytes = source.source_memory_bytes();
    result.spatial_index_memory_bytes = source.spatial_index_memory_bytes();
    result.routing_relevant_memory_bytes = source.routing_relevant_memory_bytes();
    result.csr_memory_bytes = network.graph_memory_bytes();
    result.topology_version = source.topology_version();
    result.cost_capacity_version = source.cost_capacity_version();
    result.state_hash = network.state_hash();
    result.deterministic_state_hash = deterministic.state_hash();
    result.bucket_hit_count = lookup.size();
    return result;
}

void print_road_network_result(const RoadNetworkBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"road_network\",\"fixture\":\"{}\",\"requested_segments\":{},\"source_nodes\":{},\"source_segments\":{},\"routing_nodes\":{},\"routing_edges\":{},\"compile_ms\":{:.6f},\"checked_compile_ms\":{:.6f},\"compile_profile_ms\":{{\"validation_input\":{:.6f},\"allocation\":{:.6f},\"sorting\":{:.6f},\"mapping\":{:.6f},\"directed_edge_generation\":{:.6f},\"adjacency\":{:.6f}}},\"memory\":{{\"source_bytes\":{},\"spatial_index_bytes\":{},\"routing_relevant_bytes\":{},\"csr_bytes\":{}}},\"topology_version\":{},\"cost_capacity_version\":{},\"state_hash\":\"{:016x}\",\"deterministic_state_hash\":\"{:016x}\",\"bucket_hit_count\":{}}}\n",
            result.fixture, result.requested_segments, result.source_nodes, result.source_segments, result.routing_nodes, result.routing_edges,
            result.compile_ms, result.checked_compile_ms, result.compile.validation_input_ms, result.compile.allocation_ms, result.compile.sorting_ms,
            result.compile.mapping_ms, result.compile.directed_edge_generation_ms, result.compile.adjacency_ms,
            result.source_memory_bytes, result.spatial_index_memory_bytes, result.routing_relevant_memory_bytes, result.csr_memory_bytes,
            result.topology_version, result.cost_capacity_version, result.state_hash, result.deterministic_state_hash, result.bucket_hit_count);
    } else {
        std::cout << "workload: road_network\nfixture: " << result.fixture << "\nsource segments: " << result.source_segments
                  << "\nsource nodes: " << result.source_nodes << "\nrouting nodes: " << result.routing_nodes
                  << "\nrouting edges: " << result.routing_edges << "\ntrusted/checked compile ms: " << result.compile_ms << '/' << result.checked_compile_ms
                  << "\ncompile validation/allocation/sorting/mapping/edges/adjacency ms: "
                  << result.compile.validation_input_ms << '/' << result.compile.allocation_ms << '/'
                  << result.compile.sorting_ms << '/' << result.compile.mapping_ms << '/'
                  << result.compile.directed_edge_generation_ms << '/' << result.compile.adjacency_ms
                  << "\nsource memory: " << result.source_memory_bytes << " bytes\nspatial index: " << result.spatial_index_memory_bytes
                  << " bytes\nCSR memory: " << result.csr_memory_bytes << " bytes\nstate hash: "
                  << std::format("{:016x}\n", result.state_hash);
    }
}

struct RoadEditBenchmarkResult {
    std::string pattern;
    std::uint64_t input_segments = 0;
    std::uint32_t requested_operations = 0;
    std::uint32_t successful_operations = 0;
    std::uint32_t failed_operations = 0;
    std::size_t candidate_segments = 0;
    std::size_t intersections = 0;
    std::size_t output_nodes = 0;
    std::size_t output_segments = 0;
    std::size_t routing_edges = 0;
    double geometry_ms = 0.0;
    double transaction_setup_ms = 0.0;
    double staging_copy_ms = 0.0;
    double validation_ms = 0.0;
    double full_validation_ms = 0.0;
    double journal_creation_ms = 0.0;
    std::size_t copied_source_bytes = 0;
    std::size_t rollback_metadata_bytes = 0;
    std::size_t journal_entries = 0;
    double stable_id_ms = 0.0;
    double commit_ms = 0.0;
    double candidate_query_ms = 0.0;
    double intersection_ms = 0.0;
    double mutation_ms = 0.0;
    double spatial_index_update_ms = 0.0;
    std::size_t spatial_buckets_touched = 0;
    std::size_t spatial_entries_inserted = 0;
    std::size_t spatial_entries_removed = 0;
    double render_update_ms = 0.0;
    std::size_t render_upload_bytes = 0;
    double traffic_invalidation_ms = 0.0;
    std::size_t traffic_invalidation_upload_bytes = 0;
    double dirty_scheduling_ms = 0.0;
    double csr_rebuild_ms = 0.0;
    double visual_ready_ms = 0.0;
    double routing_ready_ms = 0.0;
    std::size_t csr_rebuild_count = 0;
    double total_ms = 0.0;
    std::uint64_t source_state_hash = 0;
    std::uint64_t csr_state_hash = 0;
};

RoadEditBenchmarkResult run_road_edit_benchmark(
    std::uint64_t segment_count,
    std::uint64_t seed,
    std::uint32_t operations,
    const std::string& pattern,
    std::uint32_t crossing_count) {
    using namespace metroplex::transport;
    if (segment_count == 0U || segment_count > 1'000'000U) {
        throw std::invalid_argument("road edit input segments must be in [1, 1000000]");
    }
    if (operations == 0U || operations > 10'000U) throw std::invalid_argument("road edit operations must be in [1, 10000]");
    if (crossing_count == 0U || crossing_count > 1'000U) throw std::invalid_argument("road edit crossings must be in [1, 1000]");
    if (pattern != "sequential" && pattern != "many" && pattern != "intersection-heavy" &&
        pattern != "long" && pattern != "curve") {
        throw std::invalid_argument("road edit pattern must be sequential, many, intersection-heavy, long, or curve");
    }
    RoadNetworkSource source;
    source.set_spatial_bucket_size(32.0);
    for (std::uint64_t index = 0; index < segment_count; ++index) {
        const auto y = static_cast<double>(index) * 2.0;
        const auto from = index * 2U + 1U;
        const auto to = from + 1U;
        if (!source.add_node({from, {0.0, y}, {}}) || !source.add_node({to, {100.0, y}, {}}) ||
            !source.add_segment({index + 1U, from, to, index % 5U == 0U ? RoadProfile::Arterial : RoadProfile::Local,
                RoadDirectionality::TwoWay, index % 5U == 0U ? 256.0 : 128.0,
                index % 5U == 0U ? 1.1 : 1.5, {}})) {
            throw std::runtime_error("failed to build road edit benchmark fixture");
        }
    }
    const auto crossing_rows = std::min<std::uint64_t>(segment_count, crossing_count);
    const auto crossing_max_y = static_cast<double>(crossing_rows - 1U) * 2.0;
    const auto seed_offset = static_cast<double>(seed % 1000U) * 1.0e-6;
    const auto outside_y = static_cast<double>(segment_count) * 2.0 + 100.0 + seed_offset;
    RoadEditBenchmarkResult result{};
    result.pattern = pattern;
    result.input_segments = segment_count;
    result.requested_operations = operations;
    metroplex::graphics::RoadRenderPageCache pages(512.0);
    pages.mark_all_dirty(source);
    pages.rebuild_geometry(source);
    std::vector<RoadSegmentId> invalidated_segments;
    const auto total_start = std::chrono::steady_clock::now();
    for (std::uint32_t operation = 0; operation < operations; ++operation) {
        RoadPlacementRequest request{};
        const auto fraction = static_cast<double>(operation + 1U) / static_cast<double>(operations + 1U);
        const auto x = 10.0 + 80.0 * fraction + seed_offset;
        if (pattern == "sequential") {
            request.points = {{static_cast<double>(operation) * 4.0, outside_y},
                {static_cast<double>(operation + 1U) * 4.0, outside_y}};
        } else if (pattern == "many") {
            const auto edit_y = outside_y + static_cast<double>(operation) * 2.0;
            request.points = {{0.0, edit_y}, {0.5, edit_y + 0.75}, {1.0, edit_y}};
        } else if (pattern == "intersection-heavy") {
            request.points = {{x, -1.0}, {x, crossing_max_y + 1.0}};
        } else if (pattern == "long") {
            request.points = {{-16.0, -1.0}, {116.0, crossing_max_y + 1.0}};
        } else {
            RoadCubicBezier curve{{-16.0, -1.0}, {20.0, crossing_max_y + 20.0},
                {80.0, -20.0}, {116.0, crossing_max_y + 1.0}};
            request.points = {{curve.p0.x, curve.p0.y}, {curve.p3.x, curve.p3.y}};
            request.curve = curve;
        }
        const auto edit = place_road(source, request);
        result.candidate_segments += edit.candidate_segments;
        result.intersections += edit.intersection_count;
        result.geometry_ms += edit.geometry_ms;
        result.transaction_setup_ms += edit.transaction_setup_ms;
        result.staging_copy_ms += edit.staging_copy_ms;
        result.validation_ms += edit.validation_ms;
        result.full_validation_ms += edit.full_validation_ms;
        result.journal_creation_ms += edit.journal_creation_ms;
        result.copied_source_bytes += edit.copied_source_bytes;
        result.rollback_metadata_bytes += edit.rollback_metadata_bytes;
        result.journal_entries += edit.journal_entries;
        result.stable_id_ms += edit.stable_id_ms;
        result.commit_ms += edit.commit_ms;
        result.candidate_query_ms += edit.candidate_query_ms;
        result.intersection_ms += edit.intersection_ms;
        result.mutation_ms += edit.mutation_ms;
        result.spatial_index_update_ms += edit.spatial_index_update_ms;
        result.spatial_buckets_touched += edit.spatial_buckets_touched;
        result.spatial_entries_inserted += edit.spatial_entries_inserted;
        result.spatial_entries_removed += edit.spatial_entries_removed;
        if (edit.success) {
            ++result.successful_operations;
            for (const auto id : edit.removed_segments) pages.mark_removed(id);
            for (const auto id : edit.created_segments) { pages.mark_created(id); invalidated_segments.push_back(id); }
            for (const auto id : edit.replaced_segments) {
                if (source.find_segment(id)) pages.mark_modified(id);
                invalidated_segments.push_back(id);
            }
        }
        else ++result.failed_operations;
    }
    const auto& render = pages.rebuild_geometry(source);
    result.render_update_ms = render.total_update_ms;
    result.render_upload_bytes = render.geometry_upload_bytes;
    const auto& invalidation = pages.invalidate_traffic(invalidated_segments);
    result.traffic_invalidation_ms = invalidation.traffic_update_ms;
    result.traffic_invalidation_upload_bytes = invalidation.traffic_upload_bytes;
    const auto schedule_start = std::chrono::steady_clock::now();
    volatile std::uint64_t transport_dirty_generation = source.topology_version();
    (void)transport_dirty_generation;
    result.dirty_scheduling_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - schedule_start).count();
    result.visual_ready_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - total_start).count();
    const auto compile_start = std::chrono::steady_clock::now();
    RoadNetworkCompileWorkspace workspace;
    const auto network = RoadNetwork::compile_trusted(source, nullptr, &workspace);
    result.csr_rebuild_count = 1U;
    result.csr_rebuild_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - compile_start).count();
    result.total_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - total_start).count();
    result.routing_ready_ms = result.total_ms;
    if (!source.validate() || !source.validate_spatial_index()) {
        throw std::runtime_error("road edit benchmark produced an invalid source or spatial index");
    }
    result.output_nodes = source.nodes().size();
    result.output_segments = source.segments().size();
    result.routing_edges = network.edges().size();
    result.source_state_hash = source.state_hash();
    result.csr_state_hash = network.state_hash();
    return result;
}

void print_road_edit_result(const RoadEditBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"road_edit\",\"pattern\":\"{}\",\"input_segments\":{},\"requested_operations\":{},\"successful_operations\":{},\"failed_operations\":{},\"candidate_segments\":{},\"intersections\":{},\"output_nodes\":{},\"output_segments\":{},\"routing_edges\":{},\"transaction\":{{\"copy_bytes\":{},\"rollback_metadata_bytes\":{},\"journal_entries\":{}}},\"timing_ms\":{{\"geometry\":{:.6f},\"transaction_setup\":{:.6f},\"staging_copy\":{:.6f},\"local_validation\":{:.6f},\"full_validation\":{:.6f},\"journal_creation\":{:.6f},\"stable_id\":{:.6f},\"commit\":{:.6f},\"candidate_query\":{:.6f},\"intersection\":{:.6f},\"mutation\":{:.6f},\"spatial_index_update\":{:.6f},\"render_update\":{:.6f},\"traffic_invalidation\":{:.6f},\"dirty_scheduling\":{:.6f},\"csr_rebuild\":{:.6f},\"visual_ready\":{:.6f},\"routing_ready\":{:.6f},\"total\":{:.6f}}},\"csr_rebuild_count\":{},\"spatial\":{{\"buckets_touched\":{},\"entries_inserted\":{},\"entries_removed\":{}}},\"upload_bytes\":{{\"render\":{},\"traffic_invalidation\":{}}},\"source_state_hash\":\"{:016x}\",\"csr_state_hash\":\"{:016x}\"}}\n",
            result.pattern, result.input_segments, result.requested_operations, result.successful_operations,
            result.failed_operations, result.candidate_segments, result.intersections, result.output_nodes,
            result.output_segments, result.routing_edges, result.copied_source_bytes, result.rollback_metadata_bytes,
            result.journal_entries, result.geometry_ms, result.transaction_setup_ms, result.staging_copy_ms,
            result.validation_ms, result.full_validation_ms, result.journal_creation_ms, result.stable_id_ms, result.commit_ms, result.candidate_query_ms,
            result.intersection_ms, result.mutation_ms, result.spatial_index_update_ms,
            result.render_update_ms, result.traffic_invalidation_ms, result.dirty_scheduling_ms,
            result.csr_rebuild_ms, result.visual_ready_ms, result.routing_ready_ms, result.total_ms,
            result.csr_rebuild_count, result.spatial_buckets_touched,
            result.spatial_entries_inserted, result.spatial_entries_removed, result.render_upload_bytes,
            result.traffic_invalidation_upload_bytes,
            result.source_state_hash, result.csr_state_hash);
    } else {
        std::cout << "workload: road_edit\npattern: " << result.pattern
                  << "\ninput/output segments: " << result.input_segments << '/' << result.output_segments
                  << "\noperations successful/failed: " << result.successful_operations << '/' << result.failed_operations
                  << "\ncandidates/intersections: " << result.candidate_segments << '/' << result.intersections
                  << "\nsetup/copy/local-validation/journal/commit ms: " << result.transaction_setup_ms << '/'
                  << result.staging_copy_ms << '/' << result.validation_ms << '/' << result.journal_creation_ms << '/' << result.commit_ms
                  << "\ncopy/rollback bytes, journal entries: " << result.copied_source_bytes << '/'
                  << result.rollback_metadata_bytes << '/' << result.journal_entries
                  << "\ngeometry/candidate/intersection/mutation/spatial-index ms: " << result.geometry_ms << '/'
                  << result.candidate_query_ms << '/' << result.intersection_ms << '/' << result.mutation_ms << '/'
                  << result.spatial_index_update_ms
                  << "\nspatial buckets/inserted/removed: " << result.spatial_buckets_touched << '/'
                  << result.spatial_entries_inserted << '/' << result.spatial_entries_removed
                  << "\nrender/traffic invalidation/scheduling ms: " << result.render_update_ms << '/'
                  << result.traffic_invalidation_ms << '/' << result.dirty_scheduling_ms
                  << "\nCSR rebuild/visual-ready/routing-ready ms: " << result.csr_rebuild_ms << '/'
                  << result.visual_ready_ms << '/' << result.routing_ready_ms
                  << "\nsource hash: " << std::format("{:016x}\n", result.source_state_hash);
    }
}

struct RoadMeshBenchmarkResult {
    struct TrafficScaleResult {
        std::uint32_t percent = 0;
        std::size_t changed_segments = 0;
        std::size_t dirty_pages = 0;
        double cpu_ms = 0.0;
        std::size_t upload_bytes = 0;
        double conversion_ms = 0.0;
        double mapping_ms = 0.0;
        double dirty_detection_ms = 0.0;
        double packing_ms = 0.0;
    };
    std::string pattern;
    std::uint64_t segments = 0;
    std::uint32_t dirty_updates = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t buffer_bytes = 0;
    std::size_t draw_calls = 0;
    double full_build_ms = 0.0;
    double cpu_frame_prep_ms = 0.0;
    double dirty_build_ms = 0.0;
    std::size_t page_count = 0;
    std::size_t visible_pages = 0;
    std::size_t page_draw_calls = 0;
    std::size_t page_used_bytes = 0;
    std::size_t page_allocated_bytes = 0;
    std::size_t page_wasted_bytes = 0;
    double page_fragmentation_percent = 0.0;
    double churn_final_fragmentation_percent = 0.0;
    std::size_t churn_final_used_bytes = 0;
    std::size_t churn_final_allocated_bytes = 0;
    double page_full_build_ms = 0.0;
    std::size_t page_full_upload_bytes = 0;
    double page_dirty_segment_ms = 0.0;
    double page_dirty_rebuild_ms = 0.0;
    double page_dirty_total_ms = 0.0;
    std::size_t page_dirty_upload_bytes = 0;
    std::size_t rebuilt_pages = 0;
    double traffic_update_ms = 0.0;
    std::size_t traffic_upload_bytes = 0;
    std::vector<TrafficScaleResult> traffic_scaling;
    double traffic_float32_conversion_ms = 0.0;
    double traffic_uint16_conversion_ms = 0.0;
    double traffic_uint8_conversion_ms = 0.0;
    double preview_cpu_ms = 0.0;
};

RoadMeshBenchmarkResult run_road_mesh_benchmark(std::uint64_t count, std::uint32_t dirty_updates, const std::string& pattern) {
    using namespace metroplex::transport;
    if (count == 0U || count > 1'000'000U) throw std::invalid_argument("road mesh count must be in [1, 1000000]");
    if (pattern != "straight" && pattern != "curve-heavy" && pattern != "churn") {
        throw std::invalid_argument("road mesh pattern must be straight, curve-heavy, or churn");
    }
    RoadNetworkSource source;
    for (std::uint64_t index = 0; index <= count; ++index) {
        const double x = static_cast<double>(index);
        const double y = 0.0;
        if (!source.add_node({index + 1U, {x, y}, {}})) throw std::runtime_error("road mesh node fixture failed");
    }
    for (std::uint64_t index = 0; index < count; ++index) {
        const auto* from = source.find_node(index + 1U);
        const auto* to = source.find_node(index + 2U);
        std::optional<RoadCubicBezier> curve;
        if (pattern == "curve-heavy") {
            const double dx = to->position.x - from->position.x;
            const double dy = to->position.y - from->position.y;
            curve = RoadCubicBezier{{from->position.x, from->position.y},
                {from->position.x + dx * 0.33 - dy * 0.2, from->position.y + dy * 0.33 + dx * 0.2},
                {from->position.x + dx * 0.66 + dy * 0.2, from->position.y + dy * 0.66 - dx * 0.2},
                {to->position.x, to->position.y}};
        }
        if (!source.add_segment({index + 1U, index + 1U, index + 2U,
            index % 5U == 0U ? RoadProfile::Arterial : RoadProfile::Local,
            RoadDirectionality::TwoWay, 128.0, 1.0, {}, RoadGrade::AtGrade, curve})) {
            throw std::runtime_error("road mesh segment fixture failed");
        }
    }
    metroplex::graphics::RoadRenderCache cache;
    cache.mark_all_dirty(source);
    const auto full = cache.rebuild(source);
    const auto frame_start = std::chrono::steady_clock::now();
    const auto clip_mesh = metroplex::graphics::road_mesh_to_clip(cache.mesh(), {static_cast<double>(count) * 0.5, 0.0, 1000.0}, 1920U, 1080U);
    const auto frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start).count();
    if (clip_mesh.vertices.size() != cache.mesh().vertices.size()) throw std::runtime_error("road mesh frame preparation failed");
    const auto bounded_dirty = static_cast<std::uint32_t>(std::min<std::uint64_t>(dirty_updates, count));
    for (std::uint32_t index = 0; index < bounded_dirty; ++index) cache.mark_modified(index + 1U);
    const auto dirty = cache.rebuild(source);
    metroplex::graphics::RoadRenderPageCache pages(512.0);
    pages.mark_all_dirty(source);
    const auto page_full = pages.rebuild_geometry(source);
    if (pattern == "churn") {
        for (std::uint32_t operation = 0; operation < dirty_updates; ++operation) {
            const auto existing_id = static_cast<RoadSegmentId>(operation % count + 1U);
            if (operation % 3U == 0U) {
                if (source.find_segment(existing_id)) {
                    source.update_segment_profile(existing_id, operation % 2U == 0U ? RoadProfile::Arterial : RoadProfile::Local);
                    pages.mark_modified(existing_id);
                }
            } else if (operation % 3U == 1U) {
                if (source.remove_segment(existing_id)) pages.mark_removed(existing_id);
            } else {
                const auto from = source.next_node_id();
                const auto to = from + 1U;
                const auto segment = source.next_segment_id();
                const auto y = 100.0 + static_cast<double>(operation);
                if (from != 0U && to != 0U && segment != 0U &&
                    source.add_node({from, {0.0, y}, {}}) && source.add_node({to, {1.0, y}, {}}) &&
                    source.add_segment({segment, from, to, RoadProfile::Local, RoadDirectionality::TwoWay,
                        128.0, 1.0, {}})) pages.mark_created(segment);
            }
        }
    } else {
        for (std::uint32_t index = 0; index < bounded_dirty; ++index) pages.mark_modified(index + 1U);
    }
    const auto page_dirty = pages.rebuild_geometry(source);
    std::vector<RoadSegmentTrafficStats> traffic(static_cast<std::size_t>(count));
    for (std::uint64_t index = 0; index < count; ++index) traffic[static_cast<std::size_t>(index)].segment_id = index + 1U;
    pages.update_traffic(traffic);
    std::vector<RoadMeshBenchmarkResult::TrafficScaleResult> traffic_scaling;
    constexpr std::array<std::uint32_t, 5> traffic_percentages{1U, 5U, 10U, 25U, 100U};
    constexpr std::array<double, 5> traffic_values{0.6, 1.2, 0.9, 1.8, 0.7};
    for (std::size_t scenario = 0; scenario < traffic_percentages.size(); ++scenario) {
        const auto percent = traffic_percentages[scenario];
        const auto changed = std::max<std::size_t>(1U, static_cast<std::size_t>(count * percent / 100U));
        std::vector<RoadSegmentTrafficStats> changed_stats;
        changed_stats.reserve(changed);
        for (std::size_t index = 0; index < changed; ++index) {
            const auto segment = static_cast<RoadSegmentId>((index * static_cast<std::size_t>(count)) / changed + 1U);
            changed_stats.push_back({.segment_id = segment, .combined_vc = traffic_values[scenario]});
        }
        const auto& measured = pages.update_traffic(changed_stats);
        traffic_scaling.push_back({percent, measured.changed_traffic_segments, measured.dirty_traffic_pages,
            measured.traffic_update_ms, measured.traffic_upload_bytes, measured.traffic_conversion_ms,
            measured.traffic_mapping_ms, measured.traffic_dirty_detection_ms, measured.traffic_packing_ms});
    }
    const auto& traffic_metrics = pages.metrics();
    std::vector<double> experiment_vc(static_cast<std::size_t>(count));
    for (std::size_t index = 0; index < experiment_vc.size(); ++index) experiment_vc[index] = static_cast<double>(index % 201U) * 0.01;
    const auto float_start = std::chrono::steady_clock::now();
    std::vector<float> float_values; float_values.reserve(experiment_vc.size());
    for (const auto vc : experiment_vc) float_values.push_back(static_cast<float>(vc));
    const auto float_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - float_start).count();
    const auto uint16_start = std::chrono::steady_clock::now();
    std::vector<std::uint16_t> uint16_values; uint16_values.reserve(experiment_vc.size());
    for (const auto vc : experiment_vc) uint16_values.push_back(static_cast<std::uint16_t>(
        std::clamp(vc / 2.0, 0.0, 1.0) * static_cast<double>(std::numeric_limits<std::uint16_t>::max())));
    const auto uint16_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - uint16_start).count();
    const auto uint8_start = std::chrono::steady_clock::now();
    std::vector<std::uint8_t> uint8_values; uint8_values.reserve(experiment_vc.size());
    for (const auto vc : experiment_vc) uint8_values.push_back(metroplex::graphics::road_traffic_class(vc));
    const auto uint8_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - uint8_start).count();
    if (float_values.size() != uint16_values.size() || uint16_values.size() != uint8_values.size()) {
        throw std::runtime_error("traffic representation experiment failed");
    }
    RoadNetworkSource preview_source;
    preview_source.add_node({1U, {0.0, 0.0}, {}});
    preview_source.add_node({2U, {12.0, 4.0}, {}});
    const std::optional<RoadCubicBezier> preview_curve = pattern == "curve-heavy" ?
        std::optional<RoadCubicBezier>{{{0.0, 0.0}, {4.0, 5.0}, {8.0, -1.0}, {12.0, 4.0}}} : std::nullopt;
    preview_source.add_segment({1U, 1U, 2U, RoadProfile::Arterial, RoadDirectionality::TwoWay,
        128.0, 1.0, {}, RoadGrade::AtGrade, preview_curve});
    std::size_t preview_vertices = 0U;
    constexpr std::size_t preview_iterations = 1000U;
    const auto preview_start = std::chrono::steady_clock::now();
    for (std::size_t iteration = 0; iteration < preview_iterations; ++iteration) {
        preview_vertices += metroplex::graphics::build_road_segment_mesh(
            preview_source, *preview_source.find_segment(1U), nullptr, nullptr).vertices.size();
    }
    if (preview_vertices == 0U) throw std::runtime_error("road preview benchmark produced no vertices");
    const auto preview_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - preview_start).count() / static_cast<double>(preview_iterations);
    RoadMeshBenchmarkResult result{};
    result.pattern = pattern; result.segments = count; result.dirty_updates = bounded_dirty;
    result.vertices = full.vertices; result.indices = full.indices; result.buffer_bytes = full.upload_bytes;
    result.draw_calls = full.draw_calls; result.full_build_ms = full.cpu_mesh_build_ms;
    result.cpu_frame_prep_ms = frame_ms; result.dirty_build_ms = dirty.cpu_mesh_build_ms;
    result.page_count = page_full.pages; result.visible_pages = page_full.pages; result.page_draw_calls = page_full.draw_calls;
    result.page_used_bytes = page_full.used_bytes; result.page_allocated_bytes = page_full.allocated_bytes;
    result.page_wasted_bytes = page_full.wasted_bytes; result.page_fragmentation_percent = page_full.fragmentation_percent;
    result.churn_final_fragmentation_percent = page_dirty.fragmentation_percent;
    result.churn_final_used_bytes = page_dirty.used_bytes;
    result.churn_final_allocated_bytes = page_dirty.allocated_bytes;
    result.page_full_build_ms = page_full.total_update_ms; result.page_full_upload_bytes = page_full.geometry_upload_bytes;
    result.page_dirty_segment_ms = page_dirty.segment_mesh_ms; result.page_dirty_rebuild_ms = page_dirty.page_rebuild_ms;
    result.page_dirty_total_ms = page_dirty.total_update_ms; result.page_dirty_upload_bytes = page_dirty.geometry_upload_bytes;
    result.rebuilt_pages = page_dirty.rebuilt_pages; result.traffic_update_ms = traffic_metrics.traffic_update_ms;
    result.traffic_upload_bytes = traffic_metrics.traffic_upload_bytes; result.traffic_scaling = std::move(traffic_scaling);
    result.traffic_float32_conversion_ms = float_ms; result.traffic_uint16_conversion_ms = uint16_ms;
    result.traffic_uint8_conversion_ms = uint8_ms;
    result.preview_cpu_ms = preview_ms;
    return result;
}

void print_road_mesh_result(const RoadMeshBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"road_mesh\",\"pattern\":\"{}\",\"segments\":{},\"vertices\":{},\"indices\":{},\"buffer_bytes\":{},\"global\":{{\"draw_calls\":{},\"full_build_ms\":{:.6f},\"cpu_frame_prep_ms\":{:.6f},\"dirty_ms\":{:.6f}}},\"paged\":{{\"pages\":{},\"visible_pages\":{},\"draw_calls\":{},\"full_build_ms\":{:.6f},\"full_upload_bytes\":{},\"used_bytes\":{},\"allocated_bytes\":{},\"wasted_bytes\":{},\"fragmentation_percent\":{:.6f},\"churn_final\":{{\"fragmentation_percent\":{:.6f},\"used_bytes\":{},\"allocated_bytes\":{}}},\"dirty\":{{\"segments\":{},\"segment_mesh_ms\":{:.6f},\"page_rebuild_ms\":{:.6f},\"total_ms\":{:.6f},\"upload_bytes\":{},\"rebuilt_pages\":{}}},\"traffic_representation\":{{\"selected_format\":\"uint8_congestion_class\",\"class_count\":5,\"float32\":{{\"bytes\":{},\"conversion_ms\":{:.6f},\"precision\":\"full_display_scalar\"}},\"uint16\":{{\"bytes\":{},\"conversion_ms\":{:.6f},\"precision\":\"65536_levels_0_to_2_vc\"}},\"uint8\":{{\"bytes\":{},\"conversion_ms\":{:.6f},\"precision\":\"five_existing_color_classes\"}}}},\"traffic_scaling\":[",
            result.pattern, result.segments, result.vertices, result.indices, result.buffer_bytes,
            result.draw_calls, result.full_build_ms, result.cpu_frame_prep_ms, result.dirty_build_ms,
            result.page_count, result.visible_pages, result.page_draw_calls, result.page_full_build_ms,
            result.page_full_upload_bytes, result.page_used_bytes,
            result.page_allocated_bytes, result.page_wasted_bytes, result.page_fragmentation_percent,
            result.churn_final_fragmentation_percent, result.churn_final_used_bytes, result.churn_final_allocated_bytes,
            result.dirty_updates, result.page_dirty_segment_ms, result.page_dirty_rebuild_ms,
            result.page_dirty_total_ms, result.page_dirty_upload_bytes, result.rebuilt_pages,
            result.vertices * sizeof(float), result.traffic_float32_conversion_ms,
            result.vertices * sizeof(std::uint16_t), result.traffic_uint16_conversion_ms,
            result.vertices * sizeof(std::uint8_t), result.traffic_uint8_conversion_ms);
        for (std::size_t index = 0; index < result.traffic_scaling.size(); ++index) {
            const auto& traffic = result.traffic_scaling[index];
            if (index != 0U) std::cout << ',';
            std::cout << std::format(
                "{{\"percent\":{},\"changed_segments\":{},\"dirty_pages\":{},\"cpu_ms\":{:.6f},\"upload_bytes\":{},\"stages_ms\":{{\"conversion\":{:.6f},\"mapping\":{:.6f},\"dirty_detection\":{:.6f},\"packing\":{:.6f}}}}}",
                traffic.percent, traffic.changed_segments, traffic.dirty_pages, traffic.cpu_ms,
                traffic.upload_bytes, traffic.conversion_ms, traffic.mapping_ms,
                traffic.dirty_detection_ms, traffic.packing_ms);
        }
        std::cout << std::format("],\"preview_cpu_ms\":{:.6f}}}}}\n", result.preview_cpu_ms);
    } else {
        std::cout << "workload: road_mesh\npattern: " << result.pattern << "\nsegments: " << result.segments
                  << "\nvertices/indices: " << result.vertices << '/' << result.indices
                  << "\nbuffer bytes/draw calls: " << result.buffer_bytes << '/' << result.draw_calls
                  << "\nfull mesh/cpu frame prep ms: " << result.full_build_ms << '/' << result.cpu_frame_prep_ms << "\ndirty segments/ms: "
                  << result.dirty_updates << '/' << result.dirty_build_ms << "\npaged pages/visible/draws: " << result.page_count << '/'
                  << result.visible_pages << '/' << result.page_draw_calls
                  << "\npaged full/dirty ms: " << result.page_full_build_ms << '/' << result.page_dirty_total_ms
                  << "\npaged full/dirty upload bytes: " << result.page_full_upload_bytes << '/' << result.page_dirty_upload_bytes
                  << "\nfragmentation initial/final: " << result.page_fragmentation_percent << '/'
                  << result.churn_final_fragmentation_percent << "%"
                  << "\ntraffic ms/upload bytes: " << result.traffic_update_ms << '/' << result.traffic_upload_bytes
                  << "\ntraffic format: uint8 congestion class, 1 byte/vertex, 5 visual classes"
                  << "\ntraffic conversion float32/uint16/uint8 ms: " << result.traffic_float32_conversion_ms << '/'
                  << result.traffic_uint16_conversion_ms << '/' << result.traffic_uint8_conversion_ms << '\n';
        for (const auto& traffic : result.traffic_scaling) {
            std::cout << "traffic " << traffic.percent << "% changed/pages/ms/upload: "
                      << traffic.changed_segments << '/' << traffic.dirty_pages << '/'
                      << traffic.cpu_ms << '/' << traffic.upload_bytes << '\n';
        }
        std::cout << "preview CPU ms: " << result.preview_cpu_ms << '\n';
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
            "{{\"workload\":\"chunks\",\"population\":{},\"chunks\":{},\"hot_chunks\":{},\"warm_chunks\":{},\"cold_chunks\":{},\"ticks\":{},\"all_hot_ms_per_tick\":{:.6f},\"lod_ms_per_tick\":{:.6f},\"reduction_percent\":{:.3f},\"hot_update_ms\":{:.6f},\"warm_update_ms\":{:.6f},\"cold_update_ms\":{:.6f},\"detailed_records_per_tick\":{},\"aggregate_records_per_tick\":{},\"all_hot_detailed_records_per_tick\":{},\"population_detail_bytes\":{},\"population_aggregate_bytes\":{},\"chunk_metadata_bytes\":{},\"chunk_index_bytes\":{},\"world_manager_bytes\":{},\"working_set_bytes\":{},\"bytes_per_resident_detailed_person\":{:.3f},\"bytes_per_cold_population\":{:.6f},\"bytes_per_chunk\":{}}}\n",
            result.population, result.chunks, result.hot_chunks, result.warm_chunks, result.cold_chunks, result.ticks,
            result.all_hot_ms_per_tick, result.lod_ms_per_tick, result.reduction_percent,
            result.hot_update_ms, result.warm_update_ms, result.cold_update_ms,
            result.detailed_records_per_tick, result.aggregate_records_per_tick, result.all_hot_detailed_records_per_tick,
            memory.population_detail_bytes, memory.population_aggregate_bytes, memory.chunk_metadata_bytes, memory.chunk_index_bytes,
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
                  << "chunk index: " << memory.chunk_index_bytes << " bytes\n"
                  << "bytes/resident detailed person: " << memory.population_detail_bytes / static_cast<double>(detailed_people == 0 ? 1ULL : detailed_people) << '\n'
                  << "bytes/cold population: " << memory.population_aggregate_bytes / static_cast<double>(cold_people == 0 ? 1ULL : cold_people) << '\n'
                  << "chunk metadata: " << memory.chunk_metadata_bytes << " bytes\n"
                  << "world manager: " << memory.world_manager_bytes << " bytes\n"
                  << "working set: " << memory.working_set_bytes << " bytes\n";
    }
}

struct LookupPass {
    double ns_per_lookup = 0.0;
    std::uint64_t hits = 0;
    std::uint64_t checksum = 1469598103934665603ULL;
};

LookupPass run_lookup_pass(
    const metroplex::world::ChunkWorld& world,
    std::uint64_t lookups,
    bool successful,
    bool random_order) {
    std::uint64_t checksum = 1469598103934665603ULL;
    std::uint64_t hits = 0;
    const auto chunks = world.chunks();
    const auto begin = std::chrono::steady_clock::now();
    for (std::uint64_t index = 0; index < lookups; ++index) {
        const auto selected = random_order ? (index * 2654435761ULL) % chunks.size() : index % chunks.size();
        const auto coord = successful ? chunks[static_cast<std::size_t>(selected)].coord() :
            metroplex::world::ChunkCoord{std::numeric_limits<std::int32_t>::max(), static_cast<std::int32_t>(index % 1024ULL)};
        const auto* chunk = world.find(coord);
        if (chunk != nullptr) {
            ++hits;
            checksum = (checksum * 1099511628211ULL) ^ (chunk->aggregate().population + chunk->aggregate().generation + index + 1ULL);
        }
    }
    const auto elapsed = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
    return {lookups == 0 ? 0.0 : elapsed / static_cast<double>(lookups), hits, checksum};
}

void run_chunk_lookup_benchmark(std::uint32_t chunk_count, bool json) {
    if (chunk_count == 0) throw std::invalid_argument("chunk count must be positive");
    metroplex::world::ChunkWorld world({chunk_count, chunk_count, 0xC001D00DULL});
    const auto lookups = std::max<std::uint64_t>(1'000'000ULL, static_cast<std::uint64_t>(chunk_count) * 16ULL);
    const auto sequential = run_lookup_pass(world, lookups, true, false);
    const auto random = run_lookup_pass(world, lookups, true, true);
    const auto failed = run_lookup_pass(world, lookups, false, true);
    const auto memory = world.memory_breakdown();
    const auto checksum = sequential.checksum + random.checksum * 3ULL + failed.checksum * 5ULL;
    if (sequential.hits != lookups || random.hits != lookups || failed.hits != 0 || !world.validate_invariants()) {
        throw std::runtime_error("chunk lookup correctness check failed");
    }
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"chunk_lookup\",\"chunks\":{},\"lookups_per_pattern\":{},\"sequential_ns_per_lookup\":{:.3f},\"random_ns_per_lookup\":{:.3f},\"failed_ns_per_lookup\":{:.3f},\"index_bytes\":{},\"checksum\":{}}}\n",
            chunk_count, lookups, sequential.ns_per_lookup, random.ns_per_lookup, failed.ns_per_lookup, memory.chunk_index_bytes, checksum);
    } else {
        std::cout << "workload: chunk_lookup\n"
                  << "chunks: " << chunk_count << '\n'
                  << "lookups/pattern: " << lookups << '\n'
                  << "sequential ns/lookup: " << sequential.ns_per_lookup << '\n'
                  << "random ns/lookup: " << random.ns_per_lookup << '\n'
                  << "failed ns/lookup: " << failed.ns_per_lookup << '\n'
                  << "index bytes: " << memory.chunk_index_bytes << '\n'
                  << "checksum: " << checksum << '\n';
    }
}

struct PopulationFidelityResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t hot_chunks = 0;
    std::uint32_t warm_chunks = 0;
    std::uint32_t cold_chunks = 0;
    std::uint32_t warm_period = 4;
    std::uint32_t cold_period = 16;
    double average_tick_ms = 0.0;
    double reference_average_tick_ms = 0.0;
    double population_error_pct = 0.0;
    double employment_error_pct = 0.0;
    double households_error_pct = 0.0;
    double income_error_pct = 0.0;
    std::uint64_t detailed_records_touched = 0;
    std::uint64_t aggregate_records_touched = 0;
    std::uint64_t state_hash = 0;
    std::uint64_t reference_state_hash = 0;
    std::uint64_t moving_transitions = 0;
    bool reconstruction_population_preserved = true;
    struct ErrorPoint {
        std::uint32_t tick = 0;
        double total_population_error_pct = 0.0;
        double population_distribution_error_pct = 0.0;
        double age_distribution_error_pct = 0.0;
        double employment_distribution_error_pct = 0.0;
        double income_distribution_error_pct = 0.0;
    };
    std::vector<ErrorPoint> error_curve;
    metroplex::world::PopulationEventCounts reference_events{};
    metroplex::world::PopulationEventCounts lod_events{};
    metroplex::world::MemoryBreakdown memory{};
};

double relative_error(std::uint64_t actual, std::uint64_t reference) noexcept {
    if (reference == 0) return actual == 0 ? 0.0 : 100.0;
    const auto difference = actual > reference ? actual - reference : reference - actual;
    return static_cast<double>(difference) / static_cast<double>(reference) * 100.0;
}

std::uint64_t distribution_error(const metroplex::world::ChunkWorld& actual, const metroplex::world::ChunkWorld& reference) {
    std::uint64_t error = 0;
    const auto actual_chunks = actual.chunks();
    const auto reference_chunks = reference.chunks();
    for (std::size_t index = 0; index < actual_chunks.size(); ++index) {
        const auto left = actual_chunks[index].aggregate().population;
        const auto right = reference_chunks[index].aggregate().population;
        error += left > right ? left - right : right - left;
    }
    return error;
}

template <typename Getter>
std::uint64_t category_distribution_error(
    const metroplex::world::ChunkWorld& actual,
    const metroplex::world::ChunkWorld& reference,
    Getter getter) {
    std::uint64_t error = 0;
    for (std::size_t index = 0; index < actual.chunks().size(); ++index) {
        const auto left = getter(actual.chunks()[index].aggregate());
        const auto right = getter(reference.chunks()[index].aggregate());
        error += left > right ? left - right : right - left;
    }
    return error;
}

PopulationFidelityResult::ErrorPoint make_error_point(
    std::uint32_t tick,
    const metroplex::world::ChunkWorld& actual,
    const metroplex::world::ChunkWorld& reference) {
    const auto actual_population = actual.total_population();
    const auto reference_population = reference.total_population();
    std::uint64_t reference_employed = 0;
    std::uint64_t age_error = 0;
    std::uint64_t income_error = 0;
    for (std::size_t index = 0; index < actual.chunks().size(); ++index) {
        const auto& left = actual.chunks()[index].aggregate();
        const auto& right = reference.chunks()[index].aggregate();
        reference_employed += right.employed;
        const auto add_difference = [](std::uint64_t a, std::uint64_t b) { return a > b ? a - b : b - a; };
        age_error += add_difference(left.child_population, right.child_population) +
            add_difference(left.working_age_population, right.working_age_population) +
            add_difference(left.senior_population, right.senior_population);
        income_error += add_difference(left.low_income, right.low_income) +
            add_difference(left.middle_income, right.middle_income) +
            add_difference(left.high_income, right.high_income);
    }
    const auto population_denominator = std::max<std::uint64_t>(1, reference_population);
    return {
        tick,
        relative_error(actual_population, reference_population),
        static_cast<double>(distribution_error(actual, reference)) / static_cast<double>(population_denominator) * 100.0,
        static_cast<double>(age_error) / static_cast<double>(population_denominator) * 100.0,
        static_cast<double>(category_distribution_error(actual, reference, [](const auto& aggregate) { return aggregate.employed; })) /
            static_cast<double>(std::max<std::uint64_t>(1, reference_employed)) * 100.0,
        static_cast<double>(income_error) / static_cast<double>(population_denominator) * 100.0,
    };
}

PopulationFidelityResult run_population_fidelity(
    std::uint64_t population,
    std::uint32_t chunk_count,
    std::uint32_t ticks,
    std::uint64_t seed,
    std::uint32_t hot_count,
    std::uint32_t warm_count,
    std::uint32_t warm_period,
    std::uint32_t cold_period,
    bool enable_migration,
    bool enable_employment,
    bool enable_income) {
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (chunk_count == 0 || ticks == 0) throw std::invalid_argument("population fidelity requires positive chunks and ticks");
    metroplex::world::ChunkWorld reference({population, chunk_count, seed});
    metroplex::world::ChunkWorld lod({population, chunk_count, seed});
    for (const auto& chunk : reference.chunks()) reference.set_state(chunk.coord(), metroplex::world::ChunkState::Hot);
    const auto bounded_hot = std::min(hot_count, chunk_count);
    const auto bounded_warm = std::min(warm_count, chunk_count - bounded_hot);
    const auto lod_chunks = lod.chunks();
    for (std::uint32_t index = 0; index < bounded_hot; ++index) lod.set_state(lod_chunks[index].coord(), metroplex::world::ChunkState::Hot);
    for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) lod.set_state(lod_chunks[index].coord(), metroplex::world::ChunkState::Warm);

    double reference_ms = 0.0;
    double lod_ms = 0.0;
    std::uint64_t detailed = 0;
    std::uint64_t aggregates = 0;
    std::uint64_t moving_transitions = 0;
    bool reconstruction_preserved = true;
    std::vector<PopulationFidelityResult::ErrorPoint> error_curve;
    const std::array<std::uint32_t, 7> curve_ticks{0, 100, 500, 1'000, 2'000, 5'000, 10'000};
    error_curve.push_back(make_error_point(0, lod, reference));
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        auto begin = std::chrono::steady_clock::now();
        detailed += reference.simulate_reference_tick(tick, enable_migration, enable_employment, enable_income);
        reference_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();

        if (tick != 0 && tick % 64U == 0U) {
            for (const auto& chunk : lod.chunks()) {
                if (lod.set_state(chunk.coord(), metroplex::world::ChunkState::Cold)) ++moving_transitions;
            }
            const auto start = (tick / 64U) % chunk_count;
            for (std::uint32_t offset = 0; offset < bounded_hot + bounded_warm; ++offset) {
                const auto index = static_cast<std::uint32_t>((start + offset) % chunk_count);
                const auto state = offset < bounded_hot ? metroplex::world::ChunkState::Hot : metroplex::world::ChunkState::Warm;
                if (lod.set_state(lod.chunks()[index].coord(), state)) ++moving_transitions;
            }
        }
        begin = std::chrono::steady_clock::now();
        aggregates += lod.simulate_approximate_tick(tick, warm_period, cold_period, enable_migration, enable_employment, enable_income);
        for (const auto& chunk : lod.chunks()) {
            if (chunk.state() == metroplex::world::ChunkState::Hot) detailed += chunk.detail().size();
        }
        lod_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        if (!reference.validate_invariants() || !lod.validate_invariants() || reference.total_population() != population || lod.total_population() != population) {
            reconstruction_preserved = false;
            throw std::runtime_error("population fidelity invariant failed");
        }
        const auto completed_tick = tick + 1U;
        if (std::find(curve_ticks.begin(), curve_ticks.end(), completed_tick) != curve_ticks.end()) {
            error_curve.push_back(make_error_point(completed_tick, lod, reference));
        }
    }

    std::uint64_t reference_employed = 0;
    std::uint64_t lod_employed = 0;
    std::uint64_t reference_households = 0;
    std::uint64_t lod_households = 0;
    std::uint64_t reference_income = 0;
    std::uint64_t lod_income = 0;
    for (std::size_t index = 0; index < chunk_count; ++index) {
        const auto& reference_aggregate = reference.chunks()[index].aggregate();
        const auto& lod_aggregate = lod.chunks()[index].aggregate();
        reference_employed += reference_aggregate.employed;
        lod_employed += lod_aggregate.employed;
        reference_households += reference_aggregate.households;
        lod_households += lod_aggregate.households;
        reference_income += reference_aggregate.low_income + reference_aggregate.middle_income * 2ULL + reference_aggregate.high_income * 3ULL;
        lod_income += lod_aggregate.low_income + lod_aggregate.middle_income * 2ULL + lod_aggregate.high_income * 3ULL;
    }
    const auto memory = lod.memory_breakdown();
    PopulationFidelityResult result{
        population, chunk_count, ticks, bounded_hot, bounded_warm, chunk_count - bounded_hot - bounded_warm, warm_period, cold_period,
        lod_ms / ticks, reference_ms / ticks,
        static_cast<double>(distribution_error(lod, reference)) / static_cast<double>(population) * 100.0,
        relative_error(lod_employed, reference_employed),
        relative_error(lod_households, reference_households),
        relative_error(lod_income, reference_income),
        detailed, aggregates, lod.state_hash(), reference.state_hash(), moving_transitions, reconstruction_preserved, std::move(error_curve),
        reference.event_counts(), lod.event_counts(), memory,
    };
    return result;
}

void print_population_fidelity(const PopulationFidelityResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"population_fidelity\",\"population\":{},\"chunks\":{},\"ticks\":{},\"hot_chunks\":{},\"warm_chunks\":{},\"cold_chunks\":{},\"warm_period\":{},\"cold_period\":{},\"average_tick_ms\":{:.6f},\"reference_average_tick_ms\":{:.6f},\"population_error_pct\":{:.6f},\"employment_error_pct\":{:.6f},\"households_error_pct\":{:.6f},\"income_error_pct\":{:.6f},\"detailed_records_touched\":{},\"aggregate_records_touched\":{},\"state_hash\":\"{:016x}\",\"reference_state_hash\":\"{:016x}\",\"moving_transitions\":{},\"reconstruction_population_preserved\":{},\"chunk_index_bytes\":{},\"aggregate_bytes\":{},\"working_set_bytes\":{},\"event_attribution\":{{\"aging\":{{\"reference\":{},\"lod\":{},\"absolute_difference\":{},\"relative_difference_pct\":{:.6f}}},\"employment\":{{\"reference\":{},\"lod\":{},\"absolute_difference\":{},\"relative_difference_pct\":{:.6f}}},\"income\":{{\"reference\":{},\"lod\":{},\"absolute_difference\":{},\"relative_difference_pct\":{:.6f}}},\"migration\":{{\"reference\":{},\"lod\":{},\"absolute_difference\":{},\"relative_difference_pct\":{:.6f}}}}},\"error_curve\":[",
            result.population, result.chunks, result.ticks, result.hot_chunks, result.warm_chunks, result.cold_chunks, result.warm_period, result.cold_period,
            result.average_tick_ms, result.reference_average_tick_ms, result.population_error_pct, result.employment_error_pct,
            result.households_error_pct, result.income_error_pct, result.detailed_records_touched, result.aggregate_records_touched,
            result.state_hash, result.reference_state_hash, result.moving_transitions, result.reconstruction_population_preserved,
            result.memory.chunk_index_bytes, result.memory.population_aggregate_bytes, result.memory.working_set_bytes,
            result.reference_events.aging, result.lod_events.aging, result.lod_events.aging > result.reference_events.aging ? result.lod_events.aging - result.reference_events.aging : result.reference_events.aging - result.lod_events.aging, relative_error(result.lod_events.aging, result.reference_events.aging),
            result.reference_events.employment, result.lod_events.employment, result.lod_events.employment > result.reference_events.employment ? result.lod_events.employment - result.reference_events.employment : result.reference_events.employment - result.lod_events.employment, relative_error(result.lod_events.employment, result.reference_events.employment),
            result.reference_events.income, result.lod_events.income, result.lod_events.income > result.reference_events.income ? result.lod_events.income - result.reference_events.income : result.reference_events.income - result.lod_events.income, relative_error(result.lod_events.income, result.reference_events.income),
            result.reference_events.migration, result.lod_events.migration, result.lod_events.migration > result.reference_events.migration ? result.lod_events.migration - result.reference_events.migration : result.reference_events.migration - result.lod_events.migration, relative_error(result.lod_events.migration, result.reference_events.migration));
        for (std::size_t index = 0; index < result.error_curve.size(); ++index) {
            const auto& point = result.error_curve[index];
            if (index != 0) std::cout << ',';
            std::cout << std::format(
                "{{\"tick\":{},\"total_population_error_pct\":{:.6f},\"population_distribution_error_pct\":{:.6f},\"age_distribution_error_pct\":{:.6f},\"employment_distribution_error_pct\":{:.6f},\"income_distribution_error_pct\":{:.6f}}}",
                point.tick, point.total_population_error_pct, point.population_distribution_error_pct,
                point.age_distribution_error_pct, point.employment_distribution_error_pct, point.income_distribution_error_pct);
        }
        std::cout << "]}\n";
    } else {
        std::cout << "workload: population_fidelity\n"
                  << "population: " << result.population << " chunks: " << result.chunks << " ticks: " << result.ticks << '\n'
                  << "Warm period: " << result.warm_period << " Cold period: " << result.cold_period << '\n'
                  << "All-Hot reference ms/tick: " << result.reference_average_tick_ms << '\n'
                  << "LOD ms/tick: " << result.average_tick_ms << '\n'
                  << "population distribution error: " << result.population_error_pct << "%\n"
                  << "employment error: " << result.employment_error_pct << "%\n"
                  << "households error: " << result.households_error_pct << "%\n"
                  << "income error: " << result.income_error_pct << "%\n"
                  << "detailed records touched: " << result.detailed_records_touched << '\n'
                  << "aggregate records touched: " << result.aggregate_records_touched << '\n'
                  << "events (reference/lod): aging " << result.reference_events.aging << '/' << result.lod_events.aging
                  << ", employment " << result.reference_events.employment << '/' << result.lod_events.employment
                  << ", income " << result.reference_events.income << '/' << result.lod_events.income
                  << ", migration " << result.reference_events.migration << '/' << result.lod_events.migration << '\n'
                  << std::format("state hash: {:016x}\nreference state hash: {:016x}\n", result.state_hash, result.reference_state_hash)
                  << "moving transitions: " << result.moving_transitions << '\n'
                  << "reconstruction population preserved: " << (result.reconstruction_population_preserved ? "yes" : "no") << '\n'
                  << "error curve:\n";
        for (const auto& point : result.error_curve) {
            std::cout << "  tick " << point.tick << ": population " << point.population_distribution_error_pct
                      << "% age " << point.age_distribution_error_pct << "% employment "
                      << point.employment_distribution_error_pct << "% income " << point.income_distribution_error_pct << "%\n";
        }
    }
}

struct EconomyPassResult {
    struct Checkpoint {
        std::uint32_t tick = 0;
        metroplex::economy::EconomyTotals totals{};
    };
    metroplex::economy::EconomyTotals totals{};
    double ms_per_tick = 0.0;
    double labor_ms = 0.0;
    double production_ms = 0.0;
    double demand_ms = 0.0;
    double market_ms = 0.0;
    double trade_ms = 0.0;
    double reconciliation_ms = 0.0;
    double max_trade_conservation_error = 0.0;
    std::uint64_t state_hash = 0;
    bool stable = true;
    std::size_t state_bytes = 0;
    std::size_t bytes_per_chunk = 0;
    std::size_t bytes_per_chunk_sector = 0;
    double min_employment = std::numeric_limits<double>::max();
    double max_employment = 0.0;
    double min_inventory = std::numeric_limits<double>::max();
    double max_inventory = 0.0;
    std::array<double, metroplex::economy::SectorCount> min_price{};
    std::array<double, metroplex::economy::SectorCount> max_price{};
    std::vector<Checkpoint> checkpoints;
    std::array<metroplex::economy::EconomyTotals, metroplex::economy::EconomyStageCount> stage_totals{};
    bool has_stage_totals = false;
    metroplex::economy::EconomyClampStats clamp_stats{};
    double shock_peak_price = 0.0;
    double shock_min_inventory = std::numeric_limits<double>::max();
    double shock_min_production = std::numeric_limits<double>::max();
    double shock_max_production = 0.0;
    std::uint32_t shock_peak_tick = 0;
};

void update_economy_extrema(EconomyPassResult& result, const metroplex::economy::EconomyTotals& totals) {
    result.min_employment = std::min(result.min_employment, totals.employment);
    result.max_employment = std::max(result.max_employment, totals.employment);
    const auto inventory = totals.inventory[0] + totals.inventory[1] + totals.inventory[2];
    result.min_inventory = std::min(result.min_inventory, inventory);
    result.max_inventory = std::max(result.max_inventory, inventory);
    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) {
        if (result.min_price[sector_index] == 0.0) result.min_price[sector_index] = totals.price[sector_index];
        else result.min_price[sector_index] = std::min(result.min_price[sector_index], totals.price[sector_index]);
        result.max_price[sector_index] = std::max(result.max_price[sector_index], totals.price[sector_index]);
    }
}

EconomyPassResult run_economy_pass(
    metroplex::world::ChunkWorld& world,
    std::uint32_t ticks,
    std::size_t threads,
    metroplex::economy::EconomyMode mode,
    metroplex::economy::EconomyConfig config,
    const metroplex::economy::EconomyShock& shock) {
    (void)threads;
    metroplex::economy::AggregateEconomy economy(world, config);
    EconomyPassResult result{};
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto metrics = economy.tick(tick, mode, shock);
        result.labor_ms += metrics.labor_ms;
        result.production_ms += metrics.production_ms;
        result.demand_ms += metrics.demand_ms;
        result.market_ms += metrics.market_ms;
        result.trade_ms += metrics.trade_ms;
        result.reconciliation_ms += metrics.reconciliation_ms;
        result.max_trade_conservation_error = std::max(result.max_trade_conservation_error, metrics.trade_conservation_error);
        result.stable = result.stable && metrics.stable;
        result.ms_per_tick += metrics.total_ms;
        if (shock.kind != metroplex::economy::ShockKind::None && shock.chunk_index < economy.chunks().size()) {
            const auto& sector = economy.chunks()[shock.chunk_index].sectors[static_cast<std::size_t>(shock.sector)];
            if (sector.price > result.shock_peak_price) {
                result.shock_peak_price = sector.price;
                result.shock_peak_tick = tick + 1U;
            }
            result.shock_min_inventory = std::min(result.shock_min_inventory, sector.inventory);
            result.shock_min_production = std::min(result.shock_min_production, sector.production);
            result.shock_max_production = std::max(result.shock_max_production, sector.production);
        }
        const auto completed_tick = tick + 1U;
        if (completed_tick == 1U || completed_tick == 100U || completed_tick == 250U || completed_tick == 500U || completed_tick == 1'000U ||
            completed_tick == 2'000U || completed_tick == 5'000U || completed_tick == 10'000U || completed_tick == 25'000U || completed_tick == 50'000U || completed_tick == ticks) {
            const auto snapshot = economy.totals();
            update_economy_extrema(result, snapshot);
            if (result.checkpoints.empty() || result.checkpoints.back().tick != completed_tick) {
                result.checkpoints.push_back({completed_tick, snapshot});
            }
        }
    }
    result.totals = economy.totals();
    result.ms_per_tick /= static_cast<double>(ticks);
    result.labor_ms /= static_cast<double>(ticks);
    result.production_ms /= static_cast<double>(ticks);
    result.demand_ms /= static_cast<double>(ticks);
    result.market_ms /= static_cast<double>(ticks);
    result.trade_ms /= static_cast<double>(ticks);
    result.reconciliation_ms /= static_cast<double>(ticks);
    result.state_hash = economy.state_hash();
    result.stable = result.stable && economy.validate_invariants();
    result.state_bytes = economy.state_bytes();
    result.bytes_per_chunk = economy.bytes_per_chunk();
    result.bytes_per_chunk_sector = economy.bytes_per_chunk_sector();
    result.has_stage_totals = economy.has_stage_totals();
    result.stage_totals = economy.stage_totals();
    result.clamp_stats = economy.clamp_stats();
    return result;
}

double relative_double(double actual, double reference) noexcept {
    return std::abs(actual - reference) / std::max(std::abs(reference), 1.0e-9) * 100.0;
}

double stock_relative_double(double actual, double reference, double production_rate) noexcept {
    const auto scale = std::max({std::abs(reference), std::abs(production_rate) * 0.01, 1.0});
    return std::abs(actual - reference) / scale * 100.0;
}

struct EconomyBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t seed = 0;
    std::size_t threads = 1;
    std::uint32_t hot_chunks = 0;
    std::uint32_t warm_chunks = 0;
    std::uint32_t cold_chunks = 0;
    std::uint32_t warm_period = 4;
    std::uint32_t cold_period = 16;
    std::uint32_t warm_substeps = 1;
    std::uint32_t cold_substeps = 1;
    bool enable_trade = true;
    bool enable_price_feedback = true;
    bool enable_inventory_feedback = true;
    bool enable_production_response = true;
    EconomyPassResult all_hot{};
    EconomyPassResult lod{};
    double employment_error_pct = 0.0;
    double production_error_pct = 0.0;
    double inventory_error_pct = 0.0;
    double demand_error_pct = 0.0;
    double price_error_pct = 0.0;
    double income_error_pct = 0.0;
    double trade_error_pct = 0.0;
    std::string shock = "none";
    std::uint32_t shock_chunk = 0;
    std::string shock_sector = "food";
    double shock_multiplier = 1.0;
};

EconomyBenchmarkResult run_economy_benchmark(
    std::uint64_t population,
    std::uint32_t chunk_count,
    std::uint32_t ticks,
    std::uint64_t seed,
    std::size_t threads,
    std::uint32_t warm_period,
    std::uint32_t cold_period,
    std::uint32_t warm_substeps,
    std::uint32_t cold_substeps,
    bool enable_trade,
    bool enable_price_feedback,
    bool enable_inventory_feedback,
    bool enable_production_response,
    std::uint32_t hot_count,
    std::uint32_t warm_count,
    metroplex::economy::EconomyShock shock) {
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (chunk_count == 0 || ticks == 0) throw std::invalid_argument("economy requires positive chunks and ticks");
    if (shock.chunk_index >= chunk_count) throw std::invalid_argument("shock chunk is outside the world");

    metroplex::world::ChunkWorld reference({population, chunk_count, seed});
    metroplex::world::ChunkWorld lod({population, chunk_count, seed});
    const auto bounded_hot = std::min(hot_count, chunk_count);
    const auto bounded_warm = std::min(warm_count, chunk_count - bounded_hot);
    for (std::uint32_t index = 0; index < bounded_hot; ++index) lod.set_state(lod.chunks()[index].coord(), metroplex::world::ChunkState::Hot);
    for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) lod.set_state(lod.chunks()[index].coord(), metroplex::world::ChunkState::Warm);

    metroplex::economy::EconomyConfig config{warm_period, cold_period, warm_substeps, cold_substeps};
    config.enable_trade = enable_trade;
    config.enable_price_feedback = enable_price_feedback;
    config.enable_inventory_feedback = enable_inventory_feedback;
    config.enable_production_response = enable_production_response;
    config.diagnostic_tick = ticks;
    auto all_hot = run_economy_pass(reference, ticks, threads, metroplex::economy::EconomyMode::AllHotReference, config, shock);
    auto approximate = run_economy_pass(lod, ticks, threads, metroplex::economy::EconomyMode::Lod, config, shock);
    EconomyBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.seed = seed;
    result.threads = threads;
    result.hot_chunks = bounded_hot;
    result.warm_chunks = bounded_warm;
    result.cold_chunks = chunk_count - bounded_hot - bounded_warm;
    result.warm_period = warm_period;
    result.cold_period = cold_period;
    result.warm_substeps = warm_substeps;
    result.cold_substeps = cold_substeps;
    result.enable_trade = enable_trade;
    result.enable_price_feedback = enable_price_feedback;
    result.enable_inventory_feedback = enable_inventory_feedback;
    result.enable_production_response = enable_production_response;
    result.all_hot = std::move(all_hot);
    result.lod = std::move(approximate);
    result.employment_error_pct = relative_double(result.lod.totals.employment, result.all_hot.totals.employment);
    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) {
        result.production_error_pct = std::max(result.production_error_pct, relative_double(result.lod.totals.production[sector_index], result.all_hot.totals.production[sector_index]));
        result.inventory_error_pct = std::max(result.inventory_error_pct, stock_relative_double(result.lod.totals.inventory[sector_index], result.all_hot.totals.inventory[sector_index], result.all_hot.totals.production[sector_index]));
        result.demand_error_pct = std::max(result.demand_error_pct, relative_double(result.lod.totals.demand[sector_index], result.all_hot.totals.demand[sector_index]));
        result.price_error_pct = std::max(result.price_error_pct, relative_double(result.lod.totals.price[sector_index], result.all_hot.totals.price[sector_index]));
    }
    result.income_error_pct = relative_double(result.lod.totals.household_income, result.all_hot.totals.household_income);
    result.trade_error_pct = relative_double(result.lod.totals.trade_volume, result.all_hot.totals.trade_volume);
    if (shock.kind == metroplex::economy::ShockKind::Supply) result.shock = "supply";
    else if (shock.kind == metroplex::economy::ShockKind::Demand) result.shock = "demand";
    result.shock_chunk = shock.chunk_index;
    result.shock_multiplier = shock.multiplier;
    return result;
}

void print_economy_result(const EconomyBenchmarkResult& result, bool json) {
    const auto& lod = result.lod.totals;
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"economy\",\"population\":{},\"chunks\":{},\"ticks\":{},\"seed\":{},\"threads\":{},\"hot_chunks\":{},\"warm_chunks\":{},\"cold_chunks\":{},\"warm_period\":{},\"cold_period\":{},\"all_hot_ms_per_tick\":{:.6f},\"lod_ms_per_tick\":{:.6f},\"employment\":{:.6f},\"unemployment_rate\":{:.6f},\"production\":[{:.6f},{:.6f},{:.6f}],\"inventory\":[{:.6f},{:.6f},{:.6f}],\"demand\":[{:.6f},{:.6f},{:.6f}],\"prices\":[{:.6f},{:.6f},{:.6f}],\"income\":{:.6f},\"trade\":{:.6f},\"all_hot_baseline\":{{\"employment\":{:.6f},\"production\":[{:.6f},{:.6f},{:.6f}],\"inventory\":[{:.6f},{:.6f},{:.6f}],\"demand\":[{:.6f},{:.6f},{:.6f}],\"prices\":[{:.6f},{:.6f},{:.6f}],\"income\":{:.6f},\"trade\":{:.6f}}},\"lod_reference_errors_pct\":{{\"employment\":{:.6f},\"production\":{:.6f},\"inventory\":{:.6f},\"demand\":{:.6f},\"prices\":{:.6f},\"income\":{:.6f},\"trade\":{:.6f}}},\"state_hash\":\"{:016x}\",\"reference_state_hash\":\"{:016x}\",\"stability\":{{\"all_hot\":{},\"lod\":{},\"max_trade_conservation_error\":{:.12f},\"min_employment\":{:.6f},\"max_employment\":{:.6f},\"min_inventory\":{:.6f},\"max_inventory\":{:.6f},\"price_min\":[{:.6f},{:.6f},{:.6f}],\"price_max\":[{:.6f},{:.6f},{:.6f}]}},\"performance_ms\":{{\"lod\":{{\"labor\":{:.6f},\"production\":{:.6f},\"demand\":{:.6f},\"market\":{:.6f},\"trade\":{:.6f},\"reconciliation\":{:.6f}}},\"all_hot\":{{\"labor\":{:.6f},\"production\":{:.6f},\"demand\":{:.6f},\"market\":{:.6f},\"trade\":{:.6f},\"reconciliation\":{:.6f}}}}},\"memory\":{{\"bytes_per_chunk\":{},\"bytes_per_chunk_sector\":{},\"economy_state_bytes\":{}}},\"shock\":{{\"kind\":\"{}\",\"chunk\":{},\"sector\":\"{}\",\"multiplier\":{:.6f}}}}}\n",
            result.population, result.chunks, result.ticks, result.seed, result.threads, result.hot_chunks, result.warm_chunks, result.cold_chunks,
            result.warm_period, result.cold_period, result.all_hot.ms_per_tick, result.lod.ms_per_tick,
            lod.employment, lod.unemployment_rate, lod.production[0], lod.production[1], lod.production[2], lod.inventory[0], lod.inventory[1], lod.inventory[2],
            lod.demand[0], lod.demand[1], lod.demand[2], lod.price[0], lod.price[1], lod.price[2], lod.household_income, lod.trade_volume,
            result.all_hot.totals.employment, result.all_hot.totals.production[0], result.all_hot.totals.production[1], result.all_hot.totals.production[2],
            result.all_hot.totals.inventory[0], result.all_hot.totals.inventory[1], result.all_hot.totals.inventory[2], result.all_hot.totals.demand[0], result.all_hot.totals.demand[1], result.all_hot.totals.demand[2],
            result.all_hot.totals.price[0], result.all_hot.totals.price[1], result.all_hot.totals.price[2], result.all_hot.totals.household_income, result.all_hot.totals.trade_volume,
            result.employment_error_pct, result.production_error_pct, result.inventory_error_pct, result.demand_error_pct, result.price_error_pct, result.income_error_pct, result.trade_error_pct,
            result.lod.state_hash, result.all_hot.state_hash, result.all_hot.stable, result.lod.stable, std::max(result.all_hot.max_trade_conservation_error, result.lod.max_trade_conservation_error),
            result.lod.min_employment, result.lod.max_employment, result.lod.min_inventory, result.lod.max_inventory,
            result.lod.min_price[0], result.lod.min_price[1], result.lod.min_price[2], result.lod.max_price[0], result.lod.max_price[1], result.lod.max_price[2],
            result.lod.labor_ms, result.lod.production_ms, result.lod.demand_ms, result.lod.market_ms, result.lod.trade_ms, result.lod.reconciliation_ms,
            result.all_hot.labor_ms, result.all_hot.production_ms, result.all_hot.demand_ms, result.all_hot.market_ms, result.all_hot.trade_ms, result.all_hot.reconciliation_ms,
            result.lod.bytes_per_chunk, result.lod.bytes_per_chunk_sector, result.lod.state_bytes, result.shock, result.shock_chunk, result.shock_sector, result.shock_multiplier);
    } else {
        std::cout << "workload: economy\n"
                  << "population: " << result.population << " chunks: " << result.chunks << " ticks: " << result.ticks << '\n'
                  << "Warm period: " << result.warm_period << " Cold period: " << result.cold_period << '\n'
                  << "All-Hot ms/tick: " << result.all_hot.ms_per_tick << " LOD ms/tick: " << result.lod.ms_per_tick << '\n'
                  << "employment: " << lod.employment << " unemployment rate: " << lod.unemployment_rate << '\n'
                  << "income: " << lod.household_income << " trade volume: " << lod.trade_volume << '\n'
                  << "LOD errors (%): employment " << result.employment_error_pct << " production " << result.production_error_pct
                  << " inventory " << result.inventory_error_pct << " demand " << result.demand_error_pct << " prices " << result.price_error_pct
                  << " income " << result.income_error_pct << " trade " << result.trade_error_pct << '\n'
                  << std::format("state hash: {:016x}\nreference state hash: {:016x}\n", result.lod.state_hash, result.all_hot.state_hash)
                  << "stable: " << (result.all_hot.stable && result.lod.stable ? "yes" : "no") << '\n'
                  << "max trade conservation error: " << std::max(result.all_hot.max_trade_conservation_error, result.lod.max_trade_conservation_error) << '\n'
                  << "LOD extrema: employment " << result.lod.min_employment << ".." << result.lod.max_employment
                  << ", inventory " << result.lod.min_inventory << ".." << result.lod.max_inventory
                  << ", prices " << result.lod.min_price[0] << ".." << result.lod.max_price[0] << "/"
                  << result.lod.min_price[1] << ".." << result.lod.max_price[1] << "/"
                  << result.lod.min_price[2] << ".." << result.lod.max_price[2] << '\n'
                  << "memory: " << result.lod.bytes_per_chunk << " bytes/chunk, " << result.lod.bytes_per_chunk_sector << " bytes/chunk-sector, " << result.lod.state_bytes << " bytes total\n";
        std::cout << "price clamp hits (floor/ceiling): ";
        for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) {
            if (sector_index != 0) std::cout << ", ";
            std::cout << result.lod.clamp_stats.price_floor_hits[sector_index] << "/" << result.lod.clamp_stats.price_ceiling_hits[sector_index]
                      << " updates " << result.lod.clamp_stats.price_update_events[sector_index];
        }
        std::cout << "\n";
        std::cout << "error curve (tick / employment / production / demand / inventory / price):\n";
        for (std::size_t index = 0; index < result.lod.checkpoints.size() && index < result.all_hot.checkpoints.size(); ++index) {
            const auto& lod_point = result.lod.checkpoints[index];
            const auto& reference_point = result.all_hot.checkpoints[index];
            double production_error = 0.0;
            double demand_error = 0.0;
            double inventory_error = 0.0;
            double price_error = 0.0;
            for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) {
                production_error = std::max(production_error, relative_double(lod_point.totals.production[sector_index], reference_point.totals.production[sector_index]));
                demand_error = std::max(demand_error, relative_double(lod_point.totals.demand[sector_index], reference_point.totals.demand[sector_index]));
                inventory_error = std::max(inventory_error, stock_relative_double(lod_point.totals.inventory[sector_index], reference_point.totals.inventory[sector_index], reference_point.totals.production[sector_index]));
                price_error = std::max(price_error, relative_double(lod_point.totals.price[sector_index], reference_point.totals.price[sector_index]));
            }
            std::cout << "  " << lod_point.tick << " / " << relative_double(lod_point.totals.employment, reference_point.totals.employment)
                      << " / " << production_error << " / " << demand_error << " / " << inventory_error << " / " << price_error << "\n";
        }
        if (result.lod.has_stage_totals && result.all_hot.has_stage_totals) {
            std::cout << "stage errors at final tick (employment, production, income, demand, sales, inventory, price, trade):\n  ";
            for (std::size_t stage = 0; stage < metroplex::economy::EconomyStageCount; ++stage) {
                const auto& lod_stage = result.lod.stage_totals[stage];
                const auto& reference_stage = result.all_hot.stage_totals[stage];
                double stage_error = 0.0;
                if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::LaborAllocation)) stage_error = relative_double(lod_stage.employment, reference_stage.employment);
                else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::ProductionTarget)) {
                    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) stage_error = std::max(stage_error, relative_double(lod_stage.production[sector_index], reference_stage.production[sector_index]));
                } else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::Income)) stage_error = relative_double(lod_stage.household_income, reference_stage.household_income);
                else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::Demand)) {
                    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) stage_error = std::max(stage_error, relative_double(lod_stage.demand[sector_index], reference_stage.demand[sector_index]));
                } else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::Sales)) {
                    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) stage_error = std::max(stage_error, relative_double(lod_stage.sales[sector_index], reference_stage.sales[sector_index]));
                } else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::Inventory)) {
                    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) stage_error = std::max(stage_error, stock_relative_double(lod_stage.inventory[sector_index], reference_stage.inventory[sector_index], reference_stage.production[sector_index]));
                } else if (stage == static_cast<std::size_t>(metroplex::economy::EconomyStage::Price)) {
                    for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) stage_error = std::max(stage_error, relative_double(lod_stage.price[sector_index], reference_stage.price[sector_index]));
                } else stage_error = relative_double(lod_stage.trade_volume, reference_stage.trade_volume);
                if (stage != 0) std::cout << ", ";
                std::cout << stage_error;
            }
            std::cout << "\n";
        }
    }
}

void print_economy_result_detailed(const EconomyBenchmarkResult& result, bool json) {
    const auto& lod = result.lod.totals;
    const auto& reference = result.all_hot.totals;
    const auto number = [](double value) { return std::format("{:.6f}", value); };
    const auto print_array = [&](const std::array<double, metroplex::economy::SectorCount>& values) {
        std::cout << '[' << number(values[0]) << ',' << number(values[1]) << ',' << number(values[2]) << ']';
    };
    const auto print_totals = [&](const metroplex::economy::EconomyTotals& totals) {
        std::cout << "{\"employment\":" << number(totals.employment)
                  << ",\"production\":"; print_array(totals.production);
        std::cout << ",\"demand\":"; print_array(totals.demand);
        std::cout << ",\"sales\":"; print_array(totals.sales);
        std::cout << ",\"inventory\":"; print_array(totals.inventory);
        std::cout << ",\"price\":"; print_array(totals.price);
        std::cout << ",\"income\":" << number(totals.household_income)
                  << ",\"imports\":"; print_array(totals.imports);
        std::cout << ",\"exports\":"; print_array(totals.exports);
        std::cout << ",\"unmet_demand\":"; print_array(totals.unmet_demand);
        std::cout << ",\"cumulative_trade\":"; print_array(totals.cumulative_trade);
        std::cout << ",\"trade\":" << number(totals.trade_volume) << '}';
    };
    const auto print_clamps = [&](const metroplex::economy::EconomyClampStats& stats) {
        std::cout << "{\"floor_hits\":[" << stats.price_floor_hits[0] << ',' << stats.price_floor_hits[1] << ',' << stats.price_floor_hits[2]
                  << "],\"ceiling_hits\":[" << stats.price_ceiling_hits[0] << ',' << stats.price_ceiling_hits[1] << ',' << stats.price_ceiling_hits[2]
                  << "],\"update_events\":[" << stats.price_update_events[0] << ',' << stats.price_update_events[1] << ',' << stats.price_update_events[2] << "]}";
    };
    if (json) {
        std::cout << "{\"workload\":\"economy\",\"population\":" << result.population
                  << ",\"chunks\":" << result.chunks << ",\"ticks\":" << result.ticks << ",\"seed\":" << result.seed
                  << ",\"threads\":" << result.threads << ",\"hot_chunks\":" << result.hot_chunks << ",\"warm_chunks\":" << result.warm_chunks
                  << ",\"cold_chunks\":" << result.cold_chunks << ",\"warm_period\":" << result.warm_period << ",\"cold_period\":" << result.cold_period
                  << ",\"warm_substeps\":" << result.warm_substeps << ",\"cold_substeps\":" << result.cold_substeps
                  << ",\"all_hot_ms_per_tick\":" << number(result.all_hot.ms_per_tick) << ",\"lod_ms_per_tick\":" << number(result.lod.ms_per_tick)
                  << ",\"lod\":"; print_totals(lod);
        std::cout << ",\"all_hot_baseline\":"; print_totals(reference);
        std::cout << ",\"lod_reference_errors_pct\":{\"employment\":" << number(result.employment_error_pct)
                  << ",\"production\":" << number(result.production_error_pct) << ",\"inventory\":" << number(result.inventory_error_pct)
                  << ",\"demand\":" << number(result.demand_error_pct) << ",\"price\":" << number(result.price_error_pct)
                  << ",\"income\":" << number(result.income_error_pct) << ",\"trade\":" << number(result.trade_error_pct) << '}';
        std::cout << ",\"sector_attribution\":[";
        const std::array<std::string_view, metroplex::economy::SectorCount> sector_names{"food", "manufacturing", "services"};
        for (std::size_t sector_index = 0; sector_index < metroplex::economy::SectorCount; ++sector_index) {
            if (sector_index != 0) std::cout << ',';
            std::cout << "{\"sector\":\"" << sector_names[sector_index] << "\",\"production\":"
                      << number(relative_double(lod.production[sector_index], reference.production[sector_index]))
                      << ",\"demand\":" << number(relative_double(lod.demand[sector_index], reference.demand[sector_index]))
                      << ",\"sales\":" << number(relative_double(lod.sales[sector_index], reference.sales[sector_index]))
                      << ",\"inventory\":" << number(stock_relative_double(lod.inventory[sector_index], reference.inventory[sector_index], reference.production[sector_index]))
                      << ",\"price\":" << number(relative_double(lod.price[sector_index], reference.price[sector_index]))
                      << ",\"trade\":" << number(relative_double(lod.cumulative_trade[sector_index], reference.cumulative_trade[sector_index])) << '}';
        }
        std::cout << "] ,\"stage_attribution\":[";
        const std::array<std::string_view, metroplex::economy::EconomyStageCount> stage_names{"labor_allocation", "production_target", "income", "demand", "sales", "inventory", "price", "trade"};
        for (std::size_t stage = 0; stage < metroplex::economy::EconomyStageCount; ++stage) {
            if (stage != 0) std::cout << ',';
            const auto& l = result.lod.stage_totals[stage];
            const auto& r = result.all_hot.stage_totals[stage];
            double error = 0.0;
            if (stage == 0) error = relative_double(l.employment, r.employment);
            else if (stage == 1) for (std::size_t s = 0; s < metroplex::economy::SectorCount; ++s) error = std::max(error, relative_double(l.production[s], r.production[s]));
            else if (stage == 2) error = relative_double(l.household_income, r.household_income);
            else if (stage == 3) for (std::size_t s = 0; s < metroplex::economy::SectorCount; ++s) error = std::max(error, relative_double(l.demand[s], r.demand[s]));
            else if (stage == 4) for (std::size_t s = 0; s < metroplex::economy::SectorCount; ++s) error = std::max(error, relative_double(l.sales[s], r.sales[s]));
            else if (stage == 5) for (std::size_t s = 0; s < metroplex::economy::SectorCount; ++s) error = std::max(error, stock_relative_double(l.inventory[s], r.inventory[s], r.production[s]));
            else if (stage == 6) for (std::size_t s = 0; s < metroplex::economy::SectorCount; ++s) error = std::max(error, relative_double(l.price[s], r.price[s]));
            else error = relative_double(l.trade_volume, r.trade_volume);
            std::cout << "{\"stage\":\"" << stage_names[stage] << "\",\"error_pct\":" << number(error) << '}';
        }
        std::cout << "],\"error_curve\":[";
        const auto checkpoint_count = std::min(result.lod.checkpoints.size(), result.all_hot.checkpoints.size());
        for (std::size_t index = 0; index < checkpoint_count; ++index) {
            if (index != 0) std::cout << ',';
            std::cout << "{\"tick\":" << result.lod.checkpoints[index].tick << ",\"lod\":";
            print_totals(result.lod.checkpoints[index].totals);
            std::cout << ",\"all_hot\":";
            print_totals(result.all_hot.checkpoints[index].totals);
            std::cout << '}';
        }
        std::cout << "],\"state_hash\":\"" << std::format("{:016x}", result.lod.state_hash)
                  << "\",\"reference_state_hash\":\"" << std::format("{:016x}", result.all_hot.state_hash)
                  << "\",\"stability\":{\"all_hot\":" << (result.all_hot.stable ? "true" : "false")
                  << ",\"lod\":" << (result.lod.stable ? "true" : "false")
                  << ",\"max_trade_conservation_error\":" << number(std::max(result.all_hot.max_trade_conservation_error, result.lod.max_trade_conservation_error)) << "}"
                  << ",\"clamp_stats\":{\"lod\":"; print_clamps(result.lod.clamp_stats);
        std::cout << ",\"all_hot\":"; print_clamps(result.all_hot.clamp_stats);
        std::cout << "},\"memory\":{\"bytes_per_chunk\":" << result.lod.bytes_per_chunk << ",\"bytes_per_chunk_sector\":" << result.lod.bytes_per_chunk_sector
                  << ",\"economy_state_bytes\":" << result.lod.state_bytes << "},\"shock\":{\"kind\":\"" << result.shock
                  << "\",\"chunk\":" << result.shock_chunk << ",\"sector\":\"" << result.shock_sector << "\",\"multiplier\":" << number(result.shock_multiplier)
                  << "},\"shock_response\":{\"lod_peak_price\":" << number(result.lod.shock_peak_price)
                  << ",\"all_hot_peak_price\":" << number(result.all_hot.shock_peak_price)
                  << ",\"lod_min_inventory\":" << number(result.lod.shock_min_inventory == std::numeric_limits<double>::max() ? 0.0 : result.lod.shock_min_inventory)
                  << ",\"all_hot_min_inventory\":" << number(result.all_hot.shock_min_inventory == std::numeric_limits<double>::max() ? 0.0 : result.all_hot.shock_min_inventory)
                  << ",\"lod_min_production\":" << number(result.lod.shock_min_production == std::numeric_limits<double>::max() ? 0.0 : result.lod.shock_min_production)
                  << ",\"all_hot_min_production\":" << number(result.all_hot.shock_min_production == std::numeric_limits<double>::max() ? 0.0 : result.all_hot.shock_min_production)
                  << ",\"lod_max_production\":" << number(result.lod.shock_max_production)
                  << ",\"all_hot_max_production\":" << number(result.all_hot.shock_max_production)
                  << ",\"lod_peak_tick\":" << result.lod.shock_peak_tick << ",\"all_hot_peak_tick\":" << result.all_hot.shock_peak_tick << "}}\n";
        return;
    }
    std::cout << "workload: economy\npopulation: " << result.population << " chunks: " << result.chunks << " ticks: " << result.ticks << '\n'
              << "All-Hot ms/tick: " << result.all_hot.ms_per_tick << " LOD ms/tick: " << result.lod.ms_per_tick << '\n'
              << "LOD errors (%): employment " << result.employment_error_pct << " production " << result.production_error_pct << " inventory " << result.inventory_error_pct
              << " demand " << result.demand_error_pct << " prices " << result.price_error_pct << " income " << result.income_error_pct << " trade " << result.trade_error_pct << '\n'
              << "state hash: " << std::format("{:016x}", result.lod.state_hash) << "\nreference state hash: " << std::format("{:016x}", result.all_hot.state_hash) << '\n';
}

struct MobilityBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t seed = 0;
    std::size_t threads = 1;
    metroplex::transport::MobilityConfig config{};
    metroplex::transport::MobilityMetrics metrics{};
    std::uint64_t refresh_count = 0;
    double generation_ms_total = 0.0;
    bool stable = true;
    std::string shock = "none";
    std::uint32_t shock_chunk = 0;
    double shock_multiplier = 1.0;
    bool shock_observed = false;
    std::uint32_t shock_tick = 0;
    metroplex::transport::MobilityMetrics shock_metrics{};
};

MobilityBenchmarkResult run_mobility_benchmark(
    std::uint64_t population,
    std::uint32_t chunk_count,
    std::uint32_t ticks,
    std::uint64_t seed,
    std::size_t threads,
    metroplex::transport::MobilityConfig mobility_config,
    std::uint32_t hot_count,
    std::uint32_t warm_count,
    metroplex::transport::MobilityShock mobility_shock,
    metroplex::economy::EconomyShock economy_shock,
    std::string shock_name) {
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (chunk_count == 0 || ticks == 0) throw std::invalid_argument("mobility requires positive chunks and ticks");
    if (mobility_shock.chunk_index >= chunk_count || economy_shock.chunk_index >= chunk_count) throw std::invalid_argument("shock chunk is outside the world");

    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    const auto bounded_hot = std::min(hot_count, chunk_count);
    const auto bounded_warm = std::min(warm_count, chunk_count - bounded_hot);
    for (std::uint32_t index = 0; index < bounded_hot; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Hot);
    for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Warm);

    metroplex::economy::EconomyConfig economy_config{};
    metroplex::economy::AggregateEconomy economy(world, economy_config);
    metroplex::transport::AggregateMobilityDemand mobility(mobility_config);
    MobilityBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.seed = seed;
    result.threads = threads;
    result.config = mobility.config();
    result.shock = std::move(shock_name);
    result.shock_chunk = mobility_shock.chunk_index;
    result.shock_multiplier = mobility_shock.multiplier != 1.0 ? mobility_shock.multiplier : economy_shock.multiplier;

    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod, economy_shock);
        result.stable = result.stable && economy_metrics.stable;
        if (mobility.generate(world, economy, tick, mobility_shock)) {
            ++result.refresh_count;
            result.generation_ms_total += mobility.metrics().generation_ms;
            const bool shock_active = result.shock != "none" && tick >= mobility_shock.first_tick && tick <= mobility_shock.last_tick;
            if (shock_active) {
                if (!result.shock_observed) {
                    result.shock_observed = true;
                    result.shock_tick = tick;
                    result.shock_metrics = mobility.metrics();
                }
            }
        }
        result.stable = result.stable && mobility.validate_invariants();
    }
    result.metrics = mobility.metrics();
    result.metrics.generation_ms_per_tick = result.generation_ms_total / static_cast<double>(ticks);
    result.stable = result.stable && economy.validate_invariants();
    return result;
}

void print_mobility_result(const MobilityBenchmarkResult& result, bool json) {
    const auto& metrics = result.metrics;
    const auto number = [](double value) { return std::format("{:.6f}", value); };
    const auto total_memory = metrics.passenger_memory_bytes + metrics.freight_memory_bytes + metrics.candidate_index_memory_bytes;
    if (json) {
        std::cout << "{\"workload\":\"mobility\",\"population\":" << result.population
                  << ",\"chunks\":" << result.chunks << ",\"ticks\":" << result.ticks << ",\"seed\":" << result.seed
                  << ",\"threads\":" << result.threads << ",\"flow_interval_ticks\":" << result.config.flow_interval_ticks
                  << ",\"refresh_period\":" << result.config.refresh_period << ",\"candidate_radius\":" << result.config.candidate_radius
                  << ",\"top_k_destinations\":" << result.config.top_k_destinations << ",\"major_center_count\":" << result.config.major_center_count
                  << ",\"local_assignment_ratio\":" << number(result.config.local_assignment_ratio)
                  << ",\"population_total\":" << metrics.population << ",\"employed_population\":" << number(metrics.employed_population)
                  << ",\"job_capacity\":" << number(metrics.job_capacity) << ",\"local_workers\":" << number(metrics.local_worker_volume)
                  << ",\"cross_chunk_commuters\":" << number(metrics.cross_chunk_commuters) << ",\"commuter_volume\":" << number(metrics.commuter_volume)
                  << ",\"unmatched_workers\":" << number(metrics.unmatched_workers) << ",\"unfilled_jobs\":" << number(metrics.unfilled_jobs)
                  << ",\"passenger_conservation_residual\":" << number(metrics.passenger_conservation_residual)
                  << ",\"destination_capacity_residual\":" << number(metrics.destination_capacity_residual)
                  << ",\"passenger_od_pairs\":" << metrics.passenger_od_pairs << ",\"mean_distance\":" << number(metrics.mean_commute_distance)
                  << ",\"p90_distance\":" << number(metrics.p90_commute_distance) << ",\"maximum_distance\":" << number(metrics.maximum_commute_distance)
                  << ",\"candidate_pairs_evaluated\":" << metrics.candidate_pairs_evaluated
                  << ",\"candidate_pairs_per_origin\":" << number(result.chunks == 0 ? 0.0 : static_cast<double>(metrics.candidate_pairs_evaluated) / static_cast<double>(result.chunks))
                  << ",\"dropped_passenger_quantity\":" << number(metrics.dropped_passenger_quantity)
                  << ",\"economic_trade_volume\":" << number(metrics.economic_trade_volume) << ",\"freight_volume\":" << number(metrics.freight_volume)
                  << ",\"freight_od_pairs\":" << metrics.freight_od_pairs << ",\"freight_unmatched\":" << number(metrics.freight_unmatched)
                  << ",\"freight_conservation_residual\":" << number(metrics.freight_conservation_residual)
                  << ",\"mean_freight_distance\":" << number(metrics.mean_freight_distance) << ",\"largest_freight_flow\":" << number(metrics.largest_freight_flow)
                  << ",\"freight_matching_pairs_evaluated\":" << metrics.freight_matching_pairs_evaluated
                  << ",\"dropped_freight_quantity\":" << number(metrics.dropped_freight_quantity)
                  << ",\"generation_ms\":" << number(metrics.generation_ms) << ",\"generation_ms_per_tick\":" << number(metrics.generation_ms_per_tick)
                  << ",\"generation_stages_ms\":{\"candidate_generation\":" << number(metrics.candidate_generation_ms)
                  << ",\"candidate_scoring\":" << number(metrics.candidate_scoring_ms)
                  << ",\"normalization\":" << number(metrics.normalization_ms)
                  << ",\"merging\":" << number(metrics.merging_ms) << "}"
                  << ",\"refresh_count\":" << result.refresh_count << ",\"memory_bytes\":" << total_memory
                  << ",\"passenger_memory_bytes\":" << metrics.passenger_memory_bytes << ",\"freight_memory_bytes\":" << metrics.freight_memory_bytes
                  << ",\"candidate_index_memory_bytes\":" << metrics.candidate_index_memory_bytes
                  << ",\"bytes_per_passenger_pair\":" << sizeof(metroplex::transport::PassengerODFlow)
                  << ",\"bytes_per_freight_pair\":" << sizeof(metroplex::transport::FreightODFlow)
                  << ",\"state_hash\":\"" << std::format("{:016x}", metrics.state_hash) << "\",\"stable\":" << (result.stable ? "true" : "false")
                  << ",\"shock\":{\"kind\":\"" << result.shock << "\",\"chunk\":" << result.shock_chunk << ",\"multiplier\":" << number(result.shock_multiplier)
                  << ",\"observed\":" << (result.shock_observed ? "true" : "false")
                  << ",\"tick\":" << result.shock_tick
                  << ",\"employed_population\":" << number(result.shock_metrics.employed_population)
                  << ",\"job_capacity\":" << number(result.shock_metrics.job_capacity)
                  << ",\"commuter_volume\":" << number(result.shock_metrics.commuter_volume)
                  << ",\"freight_volume\":" << number(result.shock_metrics.freight_volume)
                  << ",\"state_hash\":\"" << std::format("{:016x}", result.shock_metrics.state_hash) << "\"}}\n";
        return;
    }
    std::cout << "workload: mobility\npopulation: " << result.population << " chunks: " << result.chunks << " ticks: " << result.ticks << '\n'
              << "workers/jobs: " << metrics.employed_population << '/' << metrics.job_capacity << " local/cross: " << metrics.local_worker_volume << '/' << metrics.cross_chunk_commuters << '\n'
              << "passenger OD pairs: " << metrics.passenger_od_pairs << " commuters: " << metrics.commuter_volume << " unmatched: " << metrics.unmatched_workers << '\n'
              << "distance mean/p90/max: " << metrics.mean_commute_distance << '/' << metrics.p90_commute_distance << '/' << metrics.maximum_commute_distance << '\n'
                  << "freight trade/OD volume: " << metrics.economic_trade_volume << '/' << metrics.freight_volume << " pairs: " << metrics.freight_od_pairs << '\n'
              << "candidate pairs: " << metrics.candidate_pairs_evaluated << " generation ms/refresh: " << metrics.generation_ms
              << " stages candidate/scoring/normalization/merging: " << metrics.candidate_generation_ms << '/' << metrics.candidate_scoring_ms << '/' << metrics.normalization_ms << '/' << metrics.merging_ms << "\n"
              << "memory bytes: " << total_memory << " state hash: " << std::format("{:016x}", metrics.state_hash) << '\n'
              << "stable: " << (result.stable ? "yes" : "no") << '\n';
}

struct TransportDemandBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t grid = 0;
    std::size_t threads = 1;
    double tick_ms = 0.0;
    metroplex::transport::TransportDemandMetrics metrics{};
    bool stable = true;
};

TransportDemandBenchmarkResult run_transport_demand_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    std::size_t threads, std::uint32_t grid, std::uint32_t refresh, std::uint32_t iterations,
    metroplex::transport::SyntheticNetworkProfile profile, double capacity_scale,
    std::uint32_t candidate_radius, std::uint32_t top_k, std::uint32_t centers, double local_ratio) {
    if (population == 0 || chunk_count == 0 || ticks == 0) throw std::invalid_argument("transport_demand requires positive population, chunks, and ticks");
    const auto dimension = std::max<std::uint32_t>(grid, static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(chunk_count)))));
    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    metroplex::economy::AggregateEconomy economy(world);
    auto network = metroplex::transport::RoadNetwork::make_grid(dimension, dimension, seed, profile, capacity_scale);
    const auto mapping = metroplex::transport::map_chunks_to_network(world, network);
    metroplex::transport::TransportDemandConfig config{};
    config.update_period = std::max(1U, refresh);
    config.mobility.candidate_radius = candidate_radius;
    config.mobility.top_k_destinations = top_k;
    config.mobility.major_center_count = centers;
    config.mobility.local_assignment_ratio = local_ratio;
    config.congestion.max_iterations = std::max(1U, iterations);
    config.congestion.threads = std::max<std::size_t>(1U, threads);
    metroplex::transport::AggregateTransportDemand demand(chunk_count, config);
    TransportDemandBenchmarkResult result{};
    result.population = population; result.chunks = chunk_count; result.ticks = ticks; result.grid = dimension; result.threads = threads;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        result.stable = result.stable && economy.tick(tick, metroplex::economy::EconomyMode::Lod).stable;
        demand.tick(tick, world, economy, network, mapping);
        demand.apply_economy_feedback(economy);
        result.stable = result.stable && demand.validate_invariants();
    }
    result.tick_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / static_cast<double>(ticks);
    result.metrics = demand.metrics();
    result.stable = result.stable && economy.validate_invariants();
    return result;
}

void print_transport_demand_result(const TransportDemandBenchmarkResult& result, bool json) {
    const auto& metrics = result.metrics;
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"transport_demand\",\"population\":{},\"chunks\":{},\"ticks\":{},\"grid\":{},\"tick_ms\":{:.6f},\"total_commute_demand\":{},\"assigned\":{},\"unreachable\":{},\"od_pairs\":{},\"unique_origins\":{},\"path_searches\":{},\"average_cost\":{:.6f},\"free_flow_cost\":{:.6f},\"congestion_delay\":{:.6f},\"average_vc\":{:.6f},\"max_vc\":{:.6f},\"congested_edges\":{},\"severely_congested_edges\":{},\"job_accessibility\":{:.6f},\"worker_accessibility\":{:.6f},\"disconnected_population\":{},\"disconnected_jobs\":{},\"accessibility_destination_evaluations\":{},\"conservation_residual\":{:.9f},\"job_capacity_residual\":{:.9f},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.grid, result.tick_ms, metrics.total_commute_demand,
            metrics.assigned_commute_demand, metrics.unreachable_commute_demand, metrics.od_pair_count, metrics.unique_origins,
            metrics.path_searches, metrics.average_commute_cost, metrics.average_free_flow_cost, metrics.congestion_delay,
            metrics.average_network_volume_capacity_ratio, metrics.max_volume_capacity_ratio, metrics.congested_edges, metrics.severely_congested_edges,
            metrics.average_job_accessibility, metrics.average_worker_accessibility, metrics.disconnected_population, metrics.disconnected_jobs,
            metrics.accessibility_destination_evaluations, metrics.passenger_conservation_residual, metrics.job_capacity_residual, result.stable, metrics.state_hash);
    } else {
        std::cout << "workload: transport_demand\npopulation/chunks/ticks/grid: " << result.population << '/' << result.chunks << '/' << result.ticks << '/' << result.grid
            << "\ncommute total/assigned/unreachable: " << metrics.total_commute_demand << '/' << metrics.assigned_commute_demand << '/' << metrics.unreachable_commute_demand
            << "\nOD/origins/path searches: " << metrics.od_pair_count << '/' << metrics.unique_origins << '/' << metrics.path_searches
            << "\naverage cost/free-flow/delay: " << metrics.average_commute_cost << '/' << metrics.average_free_flow_cost << '/' << metrics.congestion_delay
            << "\naverage/max V/C: " << metrics.average_network_volume_capacity_ratio << '/' << metrics.max_volume_capacity_ratio
            << "\ncongested/severe edges: " << metrics.congested_edges << '/' << metrics.severely_congested_edges
            << "\njob/worker accessibility: " << metrics.average_job_accessibility << '/' << metrics.average_worker_accessibility
            << "\ndisconnected population/jobs: " << metrics.disconnected_population << '/' << metrics.disconnected_jobs
            << "\ntick ms, stable: " << result.tick_ms << '/' << (result.stable ? "yes" : "no") << '\n';
    }
}

struct NetworkAssignmentBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t seed = 0;
    std::size_t threads = 1;
    std::uint32_t grid = 0;
    std::size_t nodes = 0;
    std::size_t edges = 0;
    std::uint64_t assignment_refresh_count = 0;
    double assignment_ms_total = 0.0;
    double assignment_ms_per_tick = 0.0;
    double mobility_generation_ms_total = 0.0;
    metroplex::transport::NetworkAssignmentMetrics metrics{};
    metroplex::transport::MobilityMetrics mobility_metrics{};
    std::string strategy = "origin-grouped";
    std::uint32_t refresh_period = 1;
    bool network_change_requested = false;
    bool network_change_applied = false;
    std::uint32_t network_change_tick = 0;
    metroplex::transport::RoadEdgeId removed_edge = std::numeric_limits<metroplex::transport::RoadEdgeId>::max();
    std::uint64_t unrouted_passenger_before_change = 0;
    std::uint64_t unrouted_passenger_after_change = 0;
    bool stable = true;
};

NetworkAssignmentBenchmarkResult run_network_assignment_benchmark(
    std::uint64_t population,
    std::uint32_t chunk_count,
    std::uint32_t ticks,
    std::uint64_t seed,
    std::size_t threads,
    std::uint32_t grid,
    std::uint32_t refresh_period,
    metroplex::transport::RoutingStrategy strategy,
    bool enable_path_cache,
    std::uint32_t network_change_tick) {
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (chunk_count == 0 || ticks == 0 || grid == 0) throw std::invalid_argument("network assignment requires positive chunks, ticks, and grid");

    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    const auto bounded_hot = std::min<std::uint32_t>(chunk_count <= 1024 ? 1U : 9U, chunk_count);
    const auto bounded_warm = std::min<std::uint32_t>(chunk_count <= 1024 ? 8U : 40U, chunk_count - bounded_hot);
    for (std::uint32_t index = 0; index < bounded_hot; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Hot);
    for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Warm);

    metroplex::economy::AggregateEconomy economy(world);
    metroplex::transport::MobilityConfig mobility_config{};
    mobility_config.refresh_period = std::max<std::uint32_t>(1, refresh_period);
    metroplex::transport::AggregateMobilityDemand mobility(mobility_config);

    const auto network_start = std::chrono::steady_clock::now();
    auto network = metroplex::transport::RoadNetwork::make_grid(grid, grid, seed);
    const auto network_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - network_start).count();
    const auto mapping_start = std::chrono::steady_clock::now();
    const auto mapping = metroplex::transport::map_chunks_to_network(world, network);
    const auto access_mapping_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mapping_start).count();

    metroplex::transport::NetworkAssignmentConfig assignment_config{};
    assignment_config.strategy = strategy;
    assignment_config.enable_path_cache = enable_path_cache;
    assignment_config.threads = threads == 0 ? 1 : threads;
    metroplex::transport::AggregateNetworkAssignment assignment(assignment_config);
    NetworkAssignmentBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.seed = seed;
    result.threads = assignment_config.threads;
    result.grid = grid;
    result.nodes = network.nodes().size();
    result.edges = network.edges().size();
    result.refresh_period = mobility.config().refresh_period;
    result.strategy = strategy == metroplex::transport::RoutingStrategy::PerOD ? "per-od" : "origin-grouped";
    result.network_change_requested = network_change_tick != std::numeric_limits<std::uint32_t>::max();

    metroplex::transport::NetworkAssignmentMetrics before_change{};
    bool have_before_change = false;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod);
        result.stable = result.stable && economy_metrics.stable;
        const auto mobility_refreshed = mobility.generate(world, economy, tick);
        if (mobility_refreshed) result.mobility_generation_ms_total += mobility.metrics().generation_ms;

        if (result.network_change_requested && !result.network_change_applied && tick == network_change_tick) {
            const auto change_x = grid > 1 ? grid / 2 - 1 : 0;
            const auto change_y = grid / 2;
            const auto from = network.node_at(change_x, change_y);
            const auto to = network.node_at(std::min<std::uint32_t>(grid - 1, change_x + 1), change_y);
            const auto edge = network.find_edge(from, to);
            if (network.remove_edge(edge)) {
                result.network_change_applied = true;
                result.network_change_tick = tick;
                result.removed_edge = edge;
            }
        }

        if (mobility_refreshed || result.network_change_applied && result.network_change_tick == tick) {
            if (!have_before_change && result.network_change_applied && tick == result.network_change_tick) {
                before_change = assignment.metrics();
                have_before_change = true;
            }
            assignment.assign(network, mapping, mobility.passenger_od().commuting, mobility.freight_od().trade);
            ++result.assignment_refresh_count;
            result.assignment_ms_total += assignment.metrics().assignment_ms;
            result.stable = result.stable && assignment.validate_invariants(network);
        }
    }
    result.metrics = assignment.metrics();
    result.metrics.network_generation_ms = network_generation_ms;
    result.metrics.access_mapping_ms = access_mapping_ms;
    result.assignment_ms_per_tick = result.assignment_ms_total / static_cast<double>(ticks);
    result.mobility_metrics = mobility.metrics();
    result.mobility_metrics.generation_ms_per_tick = result.mobility_generation_ms_total / static_cast<double>(ticks);
    result.unrouted_passenger_before_change = have_before_change ? before_change.unrouted_passenger_pairs : 0;
    result.unrouted_passenger_after_change = result.metrics.unrouted_passenger_pairs;
    result.stable = result.stable && mobility.validate_invariants() && economy.validate_invariants();
    return result;
}

void print_network_assignment_result(const NetworkAssignmentBenchmarkResult& result, bool json) {
    const auto& metrics = result.metrics;
    const auto number = [](double value) { return std::format("{:.6f}", value); };
    if (json) {
        std::cout << "{\"workload\":\"network_assignment\",\"population\":" << result.population
                  << ",\"chunks\":" << result.chunks << ",\"ticks\":" << result.ticks << ",\"seed\":" << result.seed
                  << ",\"threads\":" << result.threads << ",\"grid\":" << result.grid
                  << ",\"nodes\":" << result.nodes << ",\"edges\":" << result.edges
                  << ",\"strategy\":\"" << result.strategy << "\",\"refresh_period\":" << result.refresh_period
                  << ",\"assignment_refresh_count\":" << result.assignment_refresh_count
                  << ",\"network_version\":" << metrics.network_version
                  << ",\"passenger_od_pairs\":" << metrics.passenger_od_pairs << ",\"freight_od_pairs\":" << metrics.freight_od_pairs
                  << ",\"unique_origins\":" << metrics.unique_origins << ",\"routing_searches\":" << metrics.routing_searches
                  << ",\"routed_passenger_volume\":" << number(metrics.routed_passenger_volume)
                  << ",\"unrouted_passenger_volume\":" << number(metrics.unrouted_passenger_volume)
                  << ",\"routed_freight_volume\":" << number(metrics.routed_freight_volume)
                  << ",\"unrouted_freight_volume\":" << number(metrics.unrouted_freight_volume)
                  << ",\"passenger_conservation_residual\":" << number(metrics.passenger_conservation_residual)
                  << ",\"freight_conservation_residual\":" << number(metrics.freight_conservation_residual)
                  << ",\"assignment_ms\":" << number(metrics.assignment_ms) << ",\"assignment_ms_per_tick\":" << number(result.assignment_ms_per_tick)
                  << ",\"network_generation_ms\":" << number(metrics.network_generation_ms) << ",\"access_mapping_ms\":" << number(metrics.access_mapping_ms)
                  << ",\"shortest_path_ms\":" << number(metrics.shortest_path_ms) << ",\"path_reconstruction_ms\":" << number(metrics.path_reconstruction_ms)
                  << ",\"routing_wall_ms\":" << number(metrics.routing_wall_ms)
                  << ",\"flow_accumulation_ms\":" << number(metrics.flow_accumulation_ms)
                  << ",\"mean_path_length\":" << number(metrics.mean_path_edges) << ",\"p90_path_length\":" << number(metrics.p90_path_edges)
                  << ",\"max_path_length\":" << metrics.maximum_path_edges
                  << ",\"capacity_utilization\":{\"over_50_percent\":" << metrics.edges_over_50_percent
                  << ",\"over_80_percent\":" << metrics.edges_over_80_percent << ",\"over_100_percent\":" << metrics.edges_over_100_percent
                  << ",\"max_volume_capacity\":" << number(metrics.max_volume_capacity)
                  << ",\"mean_weighted_volume_capacity\":" << number(metrics.mean_weighted_volume_capacity) << "}"
                  << ",\"cache_hits\":" << metrics.cache_hits << ",\"cache_misses\":" << metrics.cache_misses
                  << ",\"memory\":{\"graph_bytes\":" << metrics.graph_memory_bytes << ",\"access_mapping_bytes\":" << metrics.access_mapping_memory_bytes
                  << ",\"temporary_routing_bytes\":" << metrics.temporary_routing_memory_bytes << ",\"path_cache_bytes\":" << metrics.path_cache_memory_bytes
                  << ",\"link_flow_bytes\":" << metrics.link_flow_memory_bytes << "}"
                  << ",\"mobility\":{\"candidate_pairs_evaluated\":" << result.mobility_metrics.candidate_pairs_evaluated
                  << ",\"generation_ms\":" << number(result.mobility_metrics.generation_ms)
                  << ",\"generation_ms_per_tick\":" << number(result.mobility_metrics.generation_ms_per_tick) << "}"
                  << ",\"network_change\":{\"requested\":" << (result.network_change_requested ? "true" : "false")
                  << ",\"applied\":" << (result.network_change_applied ? "true" : "false")
                  << ",\"tick\":" << result.network_change_tick << ",\"removed_edge\":" << result.removed_edge
                  << ",\"unrouted_passenger_before\":" << result.unrouted_passenger_before_change
                  << ",\"unrouted_passenger_after\":" << result.unrouted_passenger_after_change << "}"
                  << ",\"state_hash\":\"" << std::format("{:016x}", metrics.state_hash) << "\",\"stable\":" << (result.stable ? "true" : "false") << "}\n";
        return;
    }
    std::cout << "workload: network_assignment\npopulation: " << result.population << " chunks: " << result.chunks
              << " grid: " << result.grid << "x" << result.grid << " nodes/edges: " << result.nodes << '/' << result.edges << '\n'
              << "strategy: " << result.strategy << " refreshes: " << result.assignment_refresh_count << '\n'
              << "OD passenger/freight: " << metrics.passenger_od_pairs << '/' << metrics.freight_od_pairs
              << " routed/unrouted passenger: " << metrics.routed_passenger_volume << '/' << metrics.unrouted_passenger_volume << '\n'
              << "searches: " << metrics.routing_searches << " path mean/p90/max: " << metrics.mean_path_edges << '/' << metrics.p90_path_edges << '/' << metrics.maximum_path_edges << '\n'
              << "assignment ms: " << metrics.assignment_ms << " shortest path: " << metrics.shortest_path_ms << " flow accumulation: " << metrics.flow_accumulation_ms << '\n'
              << "capacity max/weighted mean: " << metrics.max_volume_capacity << '/' << metrics.mean_weighted_volume_capacity << '\n'
              << "cache hits/misses: " << metrics.cache_hits << '/' << metrics.cache_misses << " state hash: " << std::format("{:016x}", metrics.state_hash) << '\n'
              << "stable: " << (result.stable ? "yes" : "no") << '\n';
}

struct CongestionBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t seed = 0;
    std::size_t threads = 1;
    std::uint32_t grid = 0;
    std::uint32_t refresh_period = 1;
    std::uint64_t assignment_refresh_count = 0;
    double network_generation_ms = 0.0;
    double access_mapping_ms = 0.0;
    double assignment_ms_total = 0.0;
    double assignment_ms_per_tick = 0.0;
    metroplex::transport::SyntheticNetworkProfile profile = metroplex::transport::SyntheticNetworkProfile::ExtremeOverload;
    double capacity_scale = 1.0;
    std::string network_change = "none";
    std::string capacity_change = "none";
    bool network_change_applied = false;
    bool capacity_change_applied = false;
    std::uint32_t change_tick = 0;
    metroplex::transport::RoadEdgeId changed_edge = std::numeric_limits<metroplex::transport::RoadEdgeId>::max();
    double pre_change_edge_flow = 0.0;
    double pre_change_edge_vc = 0.0;
    double pre_change_max_vc = 0.0;
    double pre_change_travel_cost_index = 1.0;
    double post_change_edge_flow = 0.0;
    double post_change_edge_vc = 0.0;
    metroplex::transport::CongestionConfig config{};
    metroplex::transport::CongestionMetrics metrics{};
    bool stable = true;
};

std::string synthetic_profile_name(metroplex::transport::SyntheticNetworkProfile profile) {
    switch (profile) {
    case metroplex::transport::SyntheticNetworkProfile::ExtremeOverload: return "extreme-overload";
    case metroplex::transport::SyntheticNetworkProfile::LowCapacity: return "low";
    case metroplex::transport::SyntheticNetworkProfile::Balanced: return "balanced";
    case metroplex::transport::SyntheticNetworkProfile::HighCapacity: return "high";
    case metroplex::transport::SyntheticNetworkProfile::Hierarchical: return "hierarchical";
    }
    return "unknown";
}

metroplex::transport::SyntheticNetworkProfile parse_synthetic_profile(const std::string& value) {
    if (value == "extreme" || value == "extreme-overload") return metroplex::transport::SyntheticNetworkProfile::ExtremeOverload;
    if (value == "low") return metroplex::transport::SyntheticNetworkProfile::LowCapacity;
    if (value == "balanced") return metroplex::transport::SyntheticNetworkProfile::Balanced;
    if (value == "high") return metroplex::transport::SyntheticNetworkProfile::HighCapacity;
    if (value == "hierarchical") return metroplex::transport::SyntheticNetworkProfile::Hierarchical;
    throw std::runtime_error("capacity profile must be extreme, low, balanced, high, or hierarchical");
}

metroplex::transport::RoadEdgeId select_important_edge(const metroplex::transport::RoadNetwork& network) {
    auto selected = std::numeric_limits<metroplex::transport::RoadEdgeId>::max();
    double best_score = -1.0;
    for (metroplex::transport::RoadEdgeId edge_id = 0; edge_id < network.edges().size(); ++edge_id) {
        const auto& edge = network.edges()[edge_id];
        if (!edge.enabled) continue;
        const auto score = edge.capacity > 0.0 ? edge.road_equivalent_flow() / edge.capacity : edge.road_equivalent_flow();
        if (score > best_score || (score == best_score && edge_id < selected)) {
            best_score = score;
            selected = edge_id;
        }
    }
    return selected;
}

CongestionBenchmarkResult run_congestion_benchmark(
    std::uint64_t population,
    std::uint32_t chunk_count,
    std::uint32_t ticks,
    std::uint64_t seed,
    std::size_t threads,
    std::uint32_t grid,
    std::uint32_t refresh_period,
    metroplex::transport::CongestionConfig congestion_config,
    std::uint32_t network_change_tick,
    std::uint32_t capacity_change_tick,
    double capacity_multiplier,
    metroplex::transport::SyntheticNetworkProfile profile,
    double capacity_scale) {
    if (population > 100'000'000ULL) throw std::runtime_error("population is capped at 100,000,000 for a safe local run");
    if (chunk_count == 0 || ticks == 0 || grid == 0) throw std::invalid_argument("congestion assignment requires positive chunks, ticks, and grid");
    if (!std::isfinite(capacity_multiplier) || capacity_multiplier <= 0.0) throw std::invalid_argument("capacity multiplier must be finite and positive");

    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    const auto bounded_hot = std::min<std::uint32_t>(chunk_count <= 1024 ? 1U : 9U, chunk_count);
    const auto bounded_warm = std::min<std::uint32_t>(chunk_count <= 1024 ? 8U : 40U, chunk_count - bounded_hot);
    for (std::uint32_t index = 0; index < bounded_hot; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Hot);
    for (std::uint32_t index = bounded_hot; index < bounded_hot + bounded_warm; ++index) world.set_state(world.chunks()[index].coord(), metroplex::world::ChunkState::Warm);

    metroplex::economy::AggregateEconomy economy(world);
    metroplex::transport::MobilityConfig mobility_config{};
    mobility_config.refresh_period = std::max<std::uint32_t>(1, refresh_period);
    mobility_config.flow_interval_ticks = congestion_config.transport_interval_ticks;
    metroplex::transport::AggregateMobilityDemand mobility(mobility_config);
    const auto network_start = std::chrono::steady_clock::now();
    auto network = metroplex::transport::RoadNetwork::make_grid(grid, grid, seed, profile, capacity_scale);
    const auto network_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - network_start).count();
    const auto mapping_start = std::chrono::steady_clock::now();
    const auto mapping = metroplex::transport::map_chunks_to_network(world, network);
    const auto access_mapping_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mapping_start).count();

    congestion_config.threads = threads == 0 ? 1 : threads;
    congestion_config.max_iterations = std::max<std::uint32_t>(1, congestion_config.max_iterations);
    metroplex::transport::AggregateCongestionAssignment congestion(congestion_config);
    CongestionBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.seed = seed;
    result.threads = congestion_config.threads;
    result.grid = grid;
    result.refresh_period = mobility.config().refresh_period;
    result.profile = profile;
    result.capacity_scale = capacity_scale;
    result.network_generation_ms = network_generation_ms;
    result.access_mapping_ms = access_mapping_ms;
    result.config = congestion_config;
    result.network_change = network_change_tick == std::numeric_limits<std::uint32_t>::max() ? "none" : "edge-close";
    result.capacity_change = capacity_change_tick == std::numeric_limits<std::uint32_t>::max() ? "none" : "capacity-reduction";

    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod);
        result.stable = result.stable && economy_metrics.stable;
        const auto mobility_refreshed = mobility.generate(world, economy, tick);
        bool changed = false;
        if (!result.network_change_applied && tick == network_change_tick) {
            const auto edge = select_important_edge(network);
            if (edge < network.edges().size()) {
                result.pre_change_edge_flow = network.edges()[edge].road_equivalent_flow();
                result.pre_change_edge_vc = network.edges()[edge].capacity > 0.0 ? result.pre_change_edge_flow / network.edges()[edge].capacity : 0.0;
                result.pre_change_max_vc = congestion.metrics().max_volume_capacity;
                result.pre_change_travel_cost_index = congestion.metrics().travel_cost_index;
            }
            if (network.remove_edge(edge)) {
                result.network_change_applied = true;
                result.changed_edge = edge;
                result.change_tick = tick;
                changed = true;
            }
        }
        if (!result.capacity_change_applied && tick == capacity_change_tick) {
            const auto edge = select_important_edge(network);
            if (edge < network.edges().size()) {
                result.pre_change_edge_flow = network.edges()[edge].road_equivalent_flow();
                result.pre_change_edge_vc = network.edges()[edge].capacity > 0.0 ? result.pre_change_edge_flow / network.edges()[edge].capacity : 0.0;
                result.pre_change_max_vc = congestion.metrics().max_volume_capacity;
                result.pre_change_travel_cost_index = congestion.metrics().travel_cost_index;
                result.capacity_change_applied = network.set_capacity(edge, network.edges()[edge].capacity * capacity_multiplier);
                result.changed_edge = edge;
                result.change_tick = tick;
                changed = result.capacity_change_applied || changed;
            }
        }
        if (mobility_refreshed || changed) {
            congestion.assign(network, mapping, mobility.passenger_od().commuting, mobility.freight_od().trade);
            if (result.changed_edge < network.edges().size()) {
                result.post_change_edge_flow = network.edges()[result.changed_edge].road_equivalent_flow();
                result.post_change_edge_vc = network.edges()[result.changed_edge].capacity > 0.0 ?
                    result.post_change_edge_flow / network.edges()[result.changed_edge].capacity : 0.0;
            }
            ++result.assignment_refresh_count;
            result.assignment_ms_total += congestion.metrics().total_ms;
            result.stable = result.stable && congestion.validate_invariants(network);
        }
    }
    result.assignment_ms_per_tick = result.assignment_ms_total / static_cast<double>(ticks);
    result.metrics = congestion.metrics();
    result.stable = result.stable && economy.validate_invariants() && mobility.validate_invariants();
    return result;
}

void print_congestion_result(const CongestionBenchmarkResult& result, bool json) {
    const auto& metrics = result.metrics;
    const auto number = [](double value) { return std::format("{:.6f}", value); };
    if (json) {
        std::cout << "{\"workload\":\"congestion_assignment\",\"population\":" << result.population
                  << ",\"chunks\":" << result.chunks << ",\"ticks\":" << result.ticks << ",\"seed\":" << result.seed
                  << ",\"grid\":" << result.grid << ",\"nodes\":" << static_cast<std::uint64_t>(result.grid) * result.grid
                  << ",\"threads\":" << result.threads << ",\"refresh_period\":" << result.refresh_period
                  << ",\"assignment_refresh_count\":" << result.assignment_refresh_count
                  << ",\"iterations\":" << metrics.iterations_performed << ",\"iterations_requested\":" << metrics.iterations_requested
                  << ",\"alpha\":" << number(result.config.alpha) << ",\"beta\":" << number(result.config.beta)
                  << ",\"cost_ceiling\":" << number(result.config.cost_ceiling)
                  << ",\"transport_interval_ticks\":" << result.config.transport_interval_ticks
                  << ",\"road_mode_share\":" << number(result.config.road_mode_share)
                  << ",\"vehicle_occupancy\":" << number(result.config.vehicle_occupancy)
                  << ",\"freight_equivalent_factor\":" << number(result.config.freight_equivalent_factor)
                  << ",\"capacity_profile\":\"" << synthetic_profile_name(result.profile) << "\",\"capacity_scale\":" << number(result.capacity_scale)
                  << ",\"total_assignment_ms\":" << number(result.assignment_ms_total)
                  << ",\"last_assignment_ms\":" << number(metrics.total_ms)
                  << ",\"assignment_ms_per_tick\":" << number(result.assignment_ms_per_tick)
                  << ",\"network_generation_ms\":" << number(result.network_generation_ms)
                  << ",\"access_mapping_ms\":" << number(result.access_mapping_ms)
                  << ",\"routing_ms\":" << number(metrics.routing_ms) << ",\"cost_update_ms\":" << number(metrics.cost_update_ms)
                  << ",\"flow_blend_ms\":" << number(metrics.flow_blend_ms)
                  << ",\"passenger_od_pairs\":" << metrics.passenger_od_pairs << ",\"freight_od_pairs\":" << metrics.freight_od_pairs
                  << ",\"passenger_volume\":" << number(metrics.passenger_volume) << ",\"freight_volume\":" << number(metrics.freight_volume)
                  << ",\"routed_passenger_volume\":" << number(metrics.routed_passenger_volume)
                  << ",\"routed_freight_volume\":" << number(metrics.routed_freight_volume)
                  << ",\"unrouted_passenger_volume\":" << number(metrics.unrouted_passenger_volume)
                  << ",\"unrouted_freight_volume\":" << number(metrics.unrouted_freight_volume)
                  << ",\"passenger_conservation_residual\":" << number(metrics.passenger_conservation_residual)
                  << ",\"freight_conservation_residual\":" << number(metrics.freight_conservation_residual)
                  << ",\"rerouted_passenger_volume\":" << number(metrics.rerouted_passenger_volume)
                  << ",\"rerouted_freight_volume\":" << number(metrics.rerouted_freight_volume)
                  << ",\"routing_searches\":" << metrics.routing_searches << ",\"nodes_settled\":" << metrics.nodes_settled
                  << ",\"edges_relaxed\":" << metrics.edges_relaxed
                  << ",\"path_reconstruction_failures\":" << metrics.path_reconstruction_failures
                  << ",\"unreachable_destinations\":" << metrics.unreachable_destinations
                  << ",\"passenger_road_equivalent_volume\":" << number(metrics.passenger_road_equivalent_volume)
                  << ",\"freight_road_equivalent_volume\":" << number(metrics.freight_road_equivalent_volume)
                  << ",\"total_road_equivalent_volume\":" << number(metrics.total_road_equivalent_volume)
                  << ",\"convergence\":{\"converged\":" << (metrics.converged ? "true" : "false")
                  << ",\"max_edge_flow_change\":" << number(metrics.max_edge_flow_change)
                  << ",\"mean_weighted_edge_flow_change\":" << number(metrics.mean_weighted_edge_flow_change)
                  << ",\"max_edge_cost_change\":" << number(metrics.max_edge_cost_change)
                  << ",\"mean_weighted_edge_cost_change\":" << number(metrics.mean_weighted_edge_cost_change)
                  << ",\"relative_flow_movement\":" << number(metrics.relative_flow_movement)
                  << ",\"normalized_error\":" << number(metrics.normalized_convergence_error) << "}"
                  << ",\"free_flow_total_cost\":" << number(metrics.free_flow_total_cost)
                  << ",\"congested_total_cost\":" << number(metrics.congested_total_cost)
                  << ",\"travel_cost_index\":" << number(metrics.travel_cost_index)
                  << ",\"free_flow_max_flow\":" << number(metrics.free_flow_max_flow)
                  << ",\"congested_max_flow\":" << number(metrics.congested_max_flow)
                  << ",\"free_flow_max_vc\":" << number(metrics.free_flow_max_volume_capacity)
                  << ",\"max_vc\":" << number(metrics.max_volume_capacity)
                  << ",\"mean_weighted_vc\":" << number(metrics.mean_weighted_volume_capacity)
                  << ",\"edges_vc_gt_0_5\":" << metrics.edges_over_50_percent << ",\"edges_vc_gt_0_8\":" << metrics.edges_over_80_percent
                  << ",\"edges_vc_gt_1\":" << metrics.edges_over_100_percent << ",\"edges_vc_gt_1_5\":" << metrics.edges_over_150_percent
                  << ",\"edges_vc_gt_2\":" << metrics.edges_over_200_percent << ",\"cost_clamped_edges\":" << metrics.cost_clamped_edges
                  << ",\"invalid_capacity_edges\":" << metrics.invalid_capacity_edges << ",\"cost_clamped_flow\":" << number(metrics.cost_clamped_flow)
                  << ",\"vc_percentiles\":{\"p50\":" << number(metrics.vc_p50) << ",\"p75\":" << number(metrics.vc_p75)
                  << ",\"p90\":" << number(metrics.vc_p90) << ",\"p95\":" << number(metrics.vc_p95) << ",\"p99\":" << number(metrics.vc_p99) << "}"
                  << ",\"flow_share_vc\":{\"lt_0_5\":" << number(metrics.flow_share_vc_lt_0_5)
                  << ",\"0_5_to_0_8\":" << number(metrics.flow_share_vc_0_5_to_0_8) << ",\"0_8_to_1\":" << number(metrics.flow_share_vc_0_8_to_1)
                  << ",\"1_to_1_5\":" << number(metrics.flow_share_vc_1_to_1_5) << ",\"1_5_to_2\":" << number(metrics.flow_share_vc_1_5_to_2)
                  << ",\"gt_2\":" << number(metrics.flow_share_vc_gt_2) << "}"
                  << ",\"quality\":{\"reference_available\":" << (metrics.iteration4_quality_reference_available ? "true" : "false")
                  << ",\"iteration4_vs_final_flow_relative_error\":" << number(metrics.iteration4_vs_final_flow_relative_error)
                  << ",\"iteration4_vs_final_vc_category_agreement\":" << number(metrics.iteration4_vs_final_vc_category_agreement)
                  << ",\"iteration4_vs_final_top20_overlap\":" << number(metrics.iteration4_vs_final_top20_overlap) << "}"
                  << ",\"memory\":{\"graph_bytes\":" << metrics.graph_memory_bytes << ",\"routing_workspace_bytes\":" << metrics.routing_workspace_memory_bytes
                  << ",\"worker_flow_buffer_bytes\":" << metrics.worker_flow_buffer_memory_bytes << ",\"link_flow_bytes\":" << metrics.link_flow_memory_bytes
                  << ",\"congestion_state_bytes\":" << metrics.congestion_state_memory_bytes << "}"
                  << ",\"network_change\":\"" << result.network_change << "\",\"capacity_change\":\"" << result.capacity_change << "\""
                  << ",\"changed_edge\":" << result.changed_edge << ",\"change_tick\":" << result.change_tick
                  << ",\"change_diagnostics\":{\"pre_edge_flow\":" << number(result.pre_change_edge_flow)
                  << ",\"pre_edge_vc\":" << number(result.pre_change_edge_vc) << ",\"pre_max_vc\":" << number(result.pre_change_max_vc)
                  << ",\"pre_travel_cost_index\":" << number(result.pre_change_travel_cost_index)
                  << ",\"post_edge_flow\":" << number(result.post_change_edge_flow)
                  << ",\"post_edge_vc\":" << number(result.post_change_edge_vc) << "}"
                  << ",\"top_congested_edges\":[";
        for (std::size_t index = 0; index < metrics.top_congested_edges.size(); ++index) {
            if (index != 0) std::cout << ',';
            const auto& edge = metrics.top_congested_edges[index];
            std::cout << "{\"edge\":" << edge.edge << ",\"source_segment_id\":" << edge.source_segment_id << ",\"road_equivalent_flow\":" << number(edge.road_equivalent_flow)
                      << ",\"vc\":" << number(edge.volume_capacity) << ",\"congested_cost\":" << number(edge.congested_cost) << "}";
        }
        std::cout << "],\"state_hash\":\"" << std::format("{:016x}", metrics.state_hash) << "\",\"stable\":" << (result.stable ? "true" : "false")
                  << ",\"iteration_metrics\":[";
        for (std::size_t index = 0; index < metrics.iterations.size(); ++index) {
            if (index != 0) std::cout << ',';
            const auto& item = metrics.iterations[index];
            std::cout << "{\"iteration\":" << item.iteration << ",\"assignment_ms\":" << number(item.assignment_ms)
                      << ",\"routing_ms\":" << number(item.routing_ms) << ",\"cost_update_ms\":" << number(item.cost_update_ms)
                      << ",\"flow_blend_ms\":" << number(item.flow_blend_ms)
                      << ",\"normalized_error\":" << number(item.normalized_convergence_error)
                      << ",\"relative_flow_movement\":" << number(item.relative_flow_movement)
                      << ",\"max_vc\":" << number(item.max_volume_capacity) << ",\"travel_cost_index\":" << number(item.travel_cost_index)
                      << ",\"rerouted_od_pairs\":" << item.rerouted_od_pairs << ",\"rerouted_volume\":" << number(item.rerouted_volume)
                      << ",\"routing_searches\":" << item.routing_searches
                      << ",\"path_reconstruction_failures\":" << item.path_reconstruction_failures
                      << ",\"unreachable_destinations\":" << item.unreachable_destinations << "}";
        }
        std::cout << "]}\n";
        return;
    }
    std::cout << "workload: congestion_assignment\npopulation: " << result.population << " chunks: " << result.chunks
              << " grid: " << result.grid << " iterations: " << metrics.iterations_performed << '\n'
              << "assignment ms total/per tick: " << result.assignment_ms_total << '/' << result.assignment_ms_per_tick << '\n'
              << "V/C free-flow/max/weighted: " << metrics.free_flow_max_volume_capacity << '/' << metrics.max_volume_capacity << '/' << metrics.mean_weighted_volume_capacity << '\n'
              << "travel-cost index: " << metrics.travel_cost_index << " rerouted passenger/freight: " << metrics.rerouted_passenger_volume << '/' << metrics.rerouted_freight_volume << '\n'
              << "routing ms: " << metrics.routing_ms << " cost update: " << metrics.cost_update_ms << " flow blend: " << metrics.flow_blend_ms << '\n'
              << "state hash: " << std::format("{:016x}", metrics.state_hash) << " stable: " << (result.stable ? "yes" : "no") << '\n';
}

struct TerrainBenchmarkResult {
    std::string fixture;
    std::uint64_t sample_count = 0;
    std::uint64_t addressable_pages = 0;
    double sample_ms = 0.0;
    double ns_per_sample = 0.0;
    double samples_per_second = 0.0;
    double generation_ms_per_page = 0.0;
    double mesh_ms_per_page = 0.0;
    std::size_t samples_per_page = 0;
    std::size_t vertices_per_page = 0;
    std::size_t indices_per_page = 0;
    std::size_t height_bytes_per_page = 0;
    std::size_t cpu_metadata_bytes_per_page = 0;
    std::size_t gpu_bytes_per_page = 0;
    std::size_t resident_pages = 0;
    std::size_t resident_height_bytes = 0;
    std::size_t streaming_created = 0;
    std::size_t streaming_destroyed = 0;
    double streaming_ms = 0.0;
    std::uint64_t road_count = 0;
    std::uint64_t road_height_samples = 0;
    double road_elevation_ms = 0.0;
    double quantization_max_error = 0.0;
    double quantization_mean_error = 0.0;
    std::size_t water_cells = 0;
    std::size_t water_bodies = 0;
    double water_area = 0.0;
    double buildable_fraction = 0.0;
    double maximum_slope = 0.0;
    std::uint64_t state_hash = 0;
    double checksum = 0.0;
};

TerrainBenchmarkResult run_terrain_benchmark(std::uint64_t count, std::uint64_t seed, const std::string& fixture) {
    using namespace metroplex;
    if (count == 0U || count > 10'000'000U) throw std::invalid_argument("terrain sample count must be in [1, 10000000]");
    terrain::TerrainFixture terrain_fixture{};
    if (fixture == "flat") terrain_fixture = terrain::TerrainFixture::Flat;
    else if (fixture == "rolling" || fixture == "benchmark") terrain_fixture = terrain::TerrainFixture::Rolling;
    else if (fixture == "ridge" || fixture == "mountainous") terrain_fixture = terrain::TerrainFixture::Ridge;
    else if (fixture == "coastal") terrain_fixture = terrain::TerrainFixture::Coastal;
    else if (fixture == "river-valley" || fixture == "river_valley") terrain_fixture = terrain::TerrainFixture::RiverValley;
    else throw std::invalid_argument("terrain fixture must be flat, rolling, ridge, coastal, or river-valley");
    terrain::TerrainConfig config{};
    config.fixture = terrain_fixture; config.seed = seed;
    terrain::TerrainHeightfield heightfield(config);
    heightfield.update_residency(0.0, 0.0, 2U);
    terrain::HydrologySystem hydrology;
    const auto& hydrology_snapshot = hydrology.rebuild(heightfield);
    const auto water = terrain::WaterGeographySnapshot::build(heightfield, hydrology_snapshot);
    const auto diagnostics = terrain::analyze_terrain(heightfield, &water);
    TerrainBenchmarkResult result{};
    result.fixture = fixture == "benchmark" ? "rolling" : fixture;
    result.water_cells = water.metrics().cells;
    result.water_bodies = water.metrics().bodies;
    result.water_area = water.metrics().water_area;
    result.buildable_fraction = diagnostics.buildable_fraction;
    result.maximum_slope = diagnostics.maximum_slope;
    result.sample_count = count;
    result.addressable_pages = count;
    const auto sample_start = std::chrono::steady_clock::now();
    for (std::uint64_t index = 0; index < count; ++index) {
        const double x = static_cast<double>((index * 17U) % 150U) * 0.2 - 15.0;
        const double z = static_cast<double>((index * 29U) % 150U) * 0.2 - 15.0;
        const auto sample = heightfield.sample_height(x, z);
        if (!sample) throw std::runtime_error("terrain benchmark sampled a non-resident page");
        result.checksum += sample.height;
        if (const auto gradient = heightfield.sample_gradient(x, z)) {
            terrain::TerrainMaterialInput input{};
            input.world_x = static_cast<float>(x);
            input.world_z = static_cast<float>(z);
            input.height = static_cast<float>(sample.height);
            input.normal_x = static_cast<float>(gradient.normal_x);
            input.normal_y = static_cast<float>(gradient.normal_y);
            input.normal_z = static_cast<float>(gradient.normal_z);
            input.fixture = terrain_fixture;
            input.seed = seed;
            result.checksum += evaluate_terrain_material(input).rock;
        }
    }
    result.sample_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sample_start).count();
    result.ns_per_sample = result.sample_ms * 1.0e6 / static_cast<double>(count);
    result.samples_per_second = static_cast<double>(count) * 1000.0 / result.sample_ms;

    terrain::TerrainHeightfield generation(config);
    constexpr std::int32_t generation_pages = 100;
    const auto generation_start = std::chrono::steady_clock::now();
    for (std::int32_t index = 0; index < generation_pages; ++index) generation.ensure_resident({index, 100});
    result.generation_ms_per_page = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - generation_start).count() / generation_pages;

    graphics::TerrainRenderPageCache render_cache;
    const auto render = render_cache.synchronize(heightfield, &hydrology_snapshot, 0U, 1U, 0U, &water);
    result.mesh_ms_per_page = render.pages == 0U ? 0.0 : render.mesh_generation_ms / static_cast<double>(render.pages);
    result.samples_per_page = static_cast<std::size_t>(config.resolution) * config.resolution;
    result.vertices_per_page = render.pages == 0U ? 0U : render.vertices / render.pages;
    result.indices_per_page = render.pages == 0U ? 0U : render.indices / render.pages;
    result.height_bytes_per_page = result.samples_per_page * sizeof(float);
    result.cpu_metadata_bytes_per_page = sizeof(terrain::TerrainPage);
    result.gpu_bytes_per_page = render.pages == 0U ? 0U : render.gpu_bytes / render.pages;
    result.resident_pages = heightfield.resident_pages().size();
    result.resident_height_bytes = heightfield.residency_metrics().height_bytes;
    const auto* first_page = heightfield.resident_pages().front();
    const auto quantization = terrain::compare_uint16_quantization(first_page->heights);
    result.quantization_max_error = quantization.max_error;
    result.quantization_mean_error = quantization.mean_error;

    const auto streaming_start = std::chrono::steady_clock::now();
    for (std::uint32_t step = 1; step <= 200U; ++step) {
        const auto& metrics = heightfield.update_residency(step * heightfield.page_extent(), 0.0, 2U);
        result.streaming_created += metrics.pages_created; result.streaming_destroyed += metrics.pages_destroyed;
    }
    result.streaming_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - streaming_start).count();

    terrain::TerrainHeightfield road_terrain(config);
    road_terrain.update_residency(0.0, 0.0, 2U);
    transport::RoadNetworkSource source;
    source.add_node({1U, {-12.0, -4.0}, {}}); source.add_node({2U, {12.0, 4.0}, {}});
    source.add_segment({1U, 1U, 2U});
    result.road_count = std::min<std::uint64_t>(count, 100'000U);
    const auto road_start = std::chrono::steady_clock::now();
    for (std::uint64_t index = 0; index < result.road_count; ++index) {
        const auto profile = terrain::build_road_elevation_profile(road_terrain, source, *source.find_segment(1U));
        if (!profile.complete) throw std::runtime_error("terrain road elevation profile was incomplete");
        result.road_height_samples += profile.terrain_queries;
        result.checksum += profile.max_grade;
    }
    result.road_elevation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - road_start).count();
    result.state_hash = generation.state_hash();
    return result;
}

void print_terrain_result(const TerrainBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"terrain\",\"fixture\":\"{}\",\"addressable_pages\":{},\"height_query\":{{\"samples\":{},\"ms\":{:.6f},\"ns_per_sample\":{:.3f},\"samples_per_second\":{:.3f}}},\"page\":{{\"samples\":{},\"vertices\":{},\"indices\":{},\"height_bytes\":{},\"normal_bytes\":0,\"cpu_metadata_bytes\":{},\"gpu_bytes\":{},\"generation_ms\":{:.6f},\"mesh_ms\":{:.6f}}},\"water\":{{\"cells\":{},\"bodies\":{},\"area\":{:.3f}}},\"terrain_diagnostics\":{{\"buildable_fraction\":{:.6f},\"maximum_slope\":{:.6f}}},\"quantization\":{{\"float32_bytes_per_sample\":4,\"uint16_bytes_per_sample\":2,\"max_error\":{:.9f},\"mean_error\":{:.9f}}},\"streaming\":{{\"resident_pages\":{},\"resident_height_bytes\":{},\"created\":{},\"destroyed\":{},\"traversal_ms\":{:.6f}}},\"road_elevation\":{{\"roads\":{},\"height_samples\":{},\"ms\":{:.6f}}},\"state_hash\":\"{:016x}\",\"checksum\":{:.6f}}}\n",
            result.fixture, result.addressable_pages, result.sample_count, result.sample_ms, result.ns_per_sample, result.samples_per_second,
            result.samples_per_page, result.vertices_per_page, result.indices_per_page, result.height_bytes_per_page,
            result.cpu_metadata_bytes_per_page, result.gpu_bytes_per_page, result.generation_ms_per_page, result.mesh_ms_per_page,
            result.water_cells, result.water_bodies, result.water_area, result.buildable_fraction, result.maximum_slope,
            result.quantization_max_error, result.quantization_mean_error, result.resident_pages, result.resident_height_bytes,
            result.streaming_created, result.streaming_destroyed, result.streaming_ms, result.road_count,
            result.road_height_samples, result.road_elevation_ms, result.state_hash, result.checksum);
    } else {
        std::cout << "workload: terrain\nfixture: " << result.fixture << "\naddressable pages: " << result.addressable_pages << "\nheight samples: " << result.sample_count
                  << "\nheight query ms/ns per sample/samples per sec: " << result.sample_ms << '/' << result.ns_per_sample << '/' << result.samples_per_second
                  << "\npage samples/vertices/indices: " << result.samples_per_page << '/' << result.vertices_per_page << '/' << result.indices_per_page
                  << "\npage height/metadata/GPU bytes: " << result.height_bytes_per_page << '/' << result.cpu_metadata_bytes_per_page << '/' << result.gpu_bytes_per_page
                  << "\ngeneration/mesh ms per page: " << result.generation_ms_per_page << '/' << result.mesh_ms_per_page
                  << "\nquantization max/mean error: " << result.quantization_max_error << '/' << result.quantization_mean_error
                  << "\nwater cells/bodies/area: " << result.water_cells << '/' << result.water_bodies << '/' << result.water_area
                  << "\nterrain buildable fraction/maximum slope: " << result.buildable_fraction << '/' << result.maximum_slope
                  << "\nstreaming resident/created/destroyed/ms: " << result.resident_pages << '/' << result.streaming_created << '/' << result.streaming_destroyed << '/' << result.streaming_ms
                  << "\nroad elevation roads/samples/ms: " << result.road_count << '/' << result.road_height_samples << '/' << result.road_elevation_ms
                  << "\nstate hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct TerrainEditBenchmarkSample {
    std::size_t target_pages = 0;
    std::size_t changed_pages = 0;
    std::size_t changed_samples = 0;
    double mutation_ms = 0.0;
    double validation_ms = 0.0;
    double terrain_mesh_ms = 0.0;
    std::size_t terrain_upload_bytes = 0;
    std::size_t affected_roads = 0;
    std::size_t road_height_samples = 0;
    double dependency_lookup_ms = 0.0;
    double road_elevation_ms = 0.0;
    double routing_cost_ms = 0.0;
    std::size_t routing_cost_updates = 0;
    double road_render_ms = 0.0;
    std::size_t road_upload_bytes = 0;
    double total_visual_ready_ms = 0.0;
};

struct TerrainEditBenchmarkResult {
    std::uint64_t roads = 0;
    double full_regeneration_reference_ms = 126.75;
    std::vector<TerrainEditBenchmarkSample> samples;
};

TerrainEditBenchmarkResult run_terrain_edit_benchmark(std::uint64_t road_count) {
    using namespace metroplex;
    if (road_count == 0U || road_count > 100'000U) throw std::invalid_argument("terrain_edit road count must be in [1, 100000]");
    transport::RoadNetworkSource source;
    const auto side = static_cast<std::uint64_t>(std::ceil(std::sqrt(static_cast<double>(road_count))));
    const double spacing = 300.0 / static_cast<double>(side);
    const double road_length = std::min(2.0, spacing * 0.7);
    for (std::uint64_t index = 0; index < road_count; ++index) {
        const double x = -150.0 + (static_cast<double>(index % side) + 0.15) * spacing;
        const double z = -150.0 + (static_cast<double>(index / side) + 0.5) * spacing;
        const auto first = index * 2U + 1U; const auto second = first + 1U;
        if (!source.add_node({first, {x, z}, {}}) || !source.add_node({second, {x + road_length, z}, {}}) ||
            !source.add_segment({index + 1U, first, second})) throw std::runtime_error("terrain_edit fixture construction failed");
    }
    TerrainEditBenchmarkResult result{}; result.roads = road_count;
    struct Scenario { std::size_t pages; double radius_pages; bool centered_on_boundary; };
    constexpr std::array scenarios{Scenario{1U, 0.20, false}, Scenario{4U, 0.20, true},
        Scenario{16U, 1.40, true}, Scenario{64U, 4.00, true}};
    for (const auto scenario : scenarios) {
        terrain::TerrainHeightfield heightfield({.fixture = terrain::TerrainFixture::Rolling});
        heightfield.update_residency(0.0, 0.0, 6U);
        terrain::RoadTerrainDependencyIndex dependencies; dependencies.rebuild(heightfield, source);
        auto routing = transport::RoadNetwork::compile_trusted(source);
        graphics::TerrainRenderPageCache terrain_render; terrain_render.synchronize(heightfield);
        graphics::RoadRenderPageCache road_render(32.0); road_render.set_terrain(&heightfield);
        road_render.mark_all_dirty(source); road_render.rebuild_geometry(source);
        const double center = scenario.centered_on_boundary ? 0.0 : heightfield.page_extent() * 0.5;
        const auto total_start = std::chrono::steady_clock::now();
        const auto edit = terrain::apply_terrain_brush(heightfield, {terrain::TerrainEditOperation::RaiseLower,
            center, center, heightfield.page_extent() * scenario.radius_pages, 0.75, 0.0, terrain::TerrainBrushFalloff::Smooth});
        if (!edit.success) throw std::runtime_error("terrain_edit brush failed: " + edit.error);
        const auto terrain_metrics = terrain_render.synchronize(heightfield);
        const auto affected = dependencies.dependent_roads(edit.changed_pages);
        const auto refresh = dependencies.refresh(heightfield, source, edit.changed_pages, &routing);
        for (const auto id : affected) road_render.mark_modified(id);
        const auto road_metrics = road_render.rebuild_geometry(source);
        TerrainEditBenchmarkSample sample{};
        sample.target_pages = scenario.pages; sample.changed_pages = edit.changed_pages.size(); sample.changed_samples = edit.changed_samples;
        sample.mutation_ms = edit.mutation_ms; sample.validation_ms = edit.validation_ms;
        sample.terrain_mesh_ms = terrain_metrics.mesh_generation_ms; sample.terrain_upload_bytes = terrain_metrics.gpu_upload_bytes;
        sample.affected_roads = refresh.affected_roads; sample.road_height_samples = refresh.height_samples;
        sample.dependency_lookup_ms = refresh.dependency_lookup_ms; sample.road_elevation_ms = refresh.elevation_refresh_ms;
        sample.routing_cost_ms = refresh.routing_cost_ms; sample.routing_cost_updates = refresh.routing_cost_updates;
        sample.road_render_ms = road_metrics.total_update_ms; sample.road_upload_bytes = road_metrics.geometry_upload_bytes;
        sample.total_visual_ready_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
        result.samples.push_back(sample);
    }
    return result;
}

void print_terrain_edit_result(const TerrainEditBenchmarkResult& result, bool json) {
    const auto number = [](double value) { return std::format("{:.6f}", value); };
    if (json) {
        std::cout << "{\"workload\":\"terrain_edit\",\"roads\":" << result.roads
                  << ",\"full_regeneration_reference_ms\":" << number(result.full_regeneration_reference_ms) << ",\"samples\":[";
        for (std::size_t index = 0; index < result.samples.size(); ++index) {
            if (index != 0U) std::cout << ',';
            const auto& sample = result.samples[index];
            std::cout << "{\"target_pages\":" << sample.target_pages << ",\"changed_pages\":" << sample.changed_pages
                      << ",\"changed_samples\":" << sample.changed_samples << ",\"mutation_ms\":" << number(sample.mutation_ms)
                      << ",\"validation_ms\":" << number(sample.validation_ms) << ",\"terrain_mesh_ms\":" << number(sample.terrain_mesh_ms)
                      << ",\"terrain_upload_bytes\":" << sample.terrain_upload_bytes << ",\"affected_roads\":" << sample.affected_roads
                      << ",\"road_height_samples\":" << sample.road_height_samples << ",\"dependency_lookup_ms\":" << number(sample.dependency_lookup_ms)
                      << ",\"road_elevation_ms\":" << number(sample.road_elevation_ms) << ",\"routing_cost_ms\":" << number(sample.routing_cost_ms)
                      << ",\"routing_cost_updates\":" << sample.routing_cost_updates << ",\"road_render_ms\":" << number(sample.road_render_ms)
                      << ",\"road_upload_bytes\":" << sample.road_upload_bytes << ",\"total_visual_ready_ms\":" << number(sample.total_visual_ready_ms) << '}';
        }
        std::cout << "]}\n";
        return;
    }
    std::cout << "workload: terrain_edit\nroads: " << result.roads << " full regeneration reference ms: " << result.full_regeneration_reference_ms << '\n';
    for (const auto& sample : result.samples) {
        std::cout << "target/changed pages: " << sample.target_pages << '/' << sample.changed_pages
                  << " mutation/mesh/road/total ms: " << sample.mutation_ms << '/' << sample.terrain_mesh_ms << '/'
                  << sample.road_elevation_ms << '/' << sample.total_visual_ready_ms << " affected roads: " << sample.affected_roads
                  << " terrain/road upload: " << sample.terrain_upload_bytes << '/' << sample.road_upload_bytes << '\n';
    }
}

struct StructureBenchmarkSample {
    std::uint64_t roads = 0;
    std::size_t surface = 0;
    std::size_t bridge = 0;
    std::size_t tunnel = 0;
    double classification_ms = 0.0;
    double profile_ms = 0.0;
    double bridge_geometry_ms = 0.0;
    double tunnel_geometry_ms = 0.0;
    double render_update_ms = 0.0;
    std::size_t bridge_vertices = 0;
    std::size_t piers = 0;
    std::size_t portals = 0;
    std::size_t memory_bytes = 0;
};

std::vector<StructureBenchmarkSample> run_structure_benchmark(std::uint64_t requested_roads) {
    using namespace metroplex;
    if (requested_roads == 0U || requested_roads > 100'000U) throw std::invalid_argument("structures road count must be in [1, 100000]");
    std::vector<StructureBenchmarkSample> result;
    const auto counts = std::array<std::uint64_t, 3>{std::min<std::uint64_t>(requested_roads, 1'000U),
        std::min<std::uint64_t>(requested_roads, 10'000U), requested_roads};
    for (const auto count : counts) {
        terrain::TerrainHeightfield terrain({.fixture = terrain::TerrainFixture::Flat});
        terrain.update_residency(512.0, 50.0, 20U);
        transport::RoadNetworkSource source;
        for (std::uint64_t index = 0; index <= count; ++index) {
            const double x = static_cast<double>(index % 1024U);
            const double z = static_cast<double>(index / 1024U);
            if (!source.add_node({index + 1U, {x, z}, {}})) throw std::runtime_error("structures node creation failed");
        }
        for (std::uint64_t index = 0; index < count; ++index) {
            transport::RoadSourceSegment segment{index + 1U, index + 1U, index + 2U};
            if (index % 5U == 0U) { segment.elevation_mode = transport::RoadElevationMode::Fixed; segment.fixed_elevation = 3.0; }
            else if (index % 5U == 1U) { segment.elevation_mode = transport::RoadElevationMode::Fixed; segment.fixed_elevation = -3.0; }
            if (!source.add_segment(segment)) throw std::runtime_error("structures segment creation failed");
        }
        StructureBenchmarkSample sample{}; sample.roads = count;
        std::vector<terrain::RoadElevationProfile> profiles;
        profiles.reserve(static_cast<std::size_t>(count));
        const auto profile_start = std::chrono::steady_clock::now();
        for (const auto& segment : source.segments()) profiles.push_back(terrain::build_road_elevation_profile(terrain, source, segment));
        sample.profile_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - profile_start).count();
        const auto classification_start = std::chrono::steady_clock::now();
        std::vector<terrain::RoadStructuralProfile> structures;
        structures.reserve(profiles.size());
        for (std::size_t index = 0; index < profiles.size(); ++index) {
            auto profile = terrain::build_road_structural_profile(terrain, source, source.segments()[index], profiles[index]);
            structures.push_back(std::move(profile));
            const auto& structure = structures.back();
            bool has_bridge = false; bool has_tunnel = false;
            for (const auto span : structure.spans) {
                has_bridge = has_bridge || span.type == transport::RoadStructuralType::Bridge;
                has_tunnel = has_tunnel || span.type == transport::RoadStructuralType::Tunnel;
            }
            if (has_bridge) ++sample.bridge; else if (has_tunnel) ++sample.tunnel; else ++sample.surface;
        }
        sample.classification_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - classification_start).count();
        graphics::RoadRenderPageCache render(64.0); render.set_terrain(&terrain); render.mark_all_dirty(source);
        const auto render_start = std::chrono::steady_clock::now();
        render.rebuild_geometry(source);
        sample.render_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - render_start).count();
        for (std::size_t index = 0; index < source.segments().size(); ++index) {
            const auto geometry_start = std::chrono::steady_clock::now();
            const auto mesh = graphics::build_road_segment_mesh(source, source.segments()[index], nullptr, &terrain);
            const bool has_bridge = std::any_of(structures[index].spans.begin(), structures[index].spans.end(), [](const auto span) {
                return span.type == transport::RoadStructuralType::Bridge;
            });
            const bool has_tunnel = std::any_of(structures[index].spans.begin(), structures[index].spans.end(), [](const auto span) {
                return span.type == transport::RoadStructuralType::Tunnel;
            });
            if (has_bridge) { sample.bridge_geometry_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - geometry_start).count();
                sample.bridge_vertices += mesh.vertices.size(); sample.piers += mesh.pier_count; }
            if (has_tunnel) { sample.tunnel_geometry_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - geometry_start).count();
                sample.portals += mesh.tunnel_portal_count; }
        }
        for (const auto* page : render.pages()) sample.memory_bytes += page->mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
            page->mesh.indices.size() * sizeof(std::uint32_t) + page->traffic_values.size();
        result.push_back(sample);
    }
    return result;
}

void print_structure_result(const std::vector<StructureBenchmarkSample>& result, bool json) {
    if (json) {
        std::cout << "{\"workload\":\"structures\",\"samples\":[";
        for (std::size_t index = 0; index < result.size(); ++index) {
            if (index != 0U) std::cout << ',';
            const auto& sample = result[index];
            std::cout << std::format("{{\"roads\":{},\"surface\":{},\"bridge\":{},\"tunnel\":{},\"classification_ms\":{:.6f},\"profile_ms\":{:.6f},\"bridge_geometry_ms\":{:.6f},\"tunnel_geometry_ms\":{:.6f},\"render_update_ms\":{:.6f},\"bridge_vertices\":{},\"piers\":{},\"portals\":{},\"memory_bytes\":{}}}",
                sample.roads, sample.surface, sample.bridge, sample.tunnel, sample.classification_ms, sample.profile_ms,
                sample.bridge_geometry_ms, sample.tunnel_geometry_ms, sample.render_update_ms, sample.bridge_vertices,
                sample.piers, sample.portals, sample.memory_bytes);
        }
        std::cout << "]}\n";
        return;
    }
    for (const auto& sample : result) std::cout << "roads/surface/bridge/tunnel: " << sample.roads << '/' << sample.surface << '/' << sample.bridge << '/' << sample.tunnel
        << " classification/profile/bridge/tunnel/render ms: " << sample.classification_ms << '/' << sample.profile_ms << '/' << sample.bridge_geometry_ms << '/' << sample.tunnel_geometry_ms << '/' << sample.render_update_ms
        << " bridge vertices/piers/portals/memory: " << sample.bridge_vertices << '/' << sample.piers << '/' << sample.portals << '/' << sample.memory_bytes << '\n';
}

struct HydrologyBenchmarkSample {
    std::uint64_t addressable_pages = 0;
    std::size_t resident_pages = 0;
    std::size_t cells = 0;
    metroplex::terrain::HydrologyMetrics metrics{};
    std::size_t memory_bytes = 0;
    std::array<metroplex::terrain::HydrologyUpdateMetrics, 4> edits{};
};

HydrologyBenchmarkSample run_hydrology_sample(std::uint64_t addressable_pages) {
    using namespace metroplex::terrain;
    const auto resident_target = static_cast<std::size_t>(std::min<std::uint64_t>(addressable_pages, 256U));
    const auto side = static_cast<std::int32_t>(std::ceil(std::sqrt(static_cast<double>(resident_target))));
    TerrainConfig config{};
    config.fixture = TerrainFixture::Rolling;
    config.sample_spacing = 1.0;
    TerrainHeightfield terrain(config);
    std::vector<TerrainPageCoord> pages;
    pages.reserve(static_cast<std::size_t>(side) * side);
    for (std::int32_t z = 0; z < side; ++z) for (std::int32_t x = 0; x < side; ++x) {
        if (pages.size() >= resident_target) break;
        terrain.ensure_resident({x, z}); pages.push_back({x, z});
    }
    HydrologySystem hydrology;
    const auto& snapshot = hydrology.rebuild(terrain);
    HydrologyBenchmarkSample result{};
    result.addressable_pages = addressable_pages;
    result.resident_pages = pages.size();
    result.cells = snapshot.cells().size();
    result.metrics = snapshot.metrics();
    result.memory_bytes = snapshot.cells().size() * sizeof(HydrologyCell) + snapshot.river_nodes().size() * sizeof(RiverNode) +
        snapshot.river_segments().size() * sizeof(RiverSegment);
    const std::array<std::size_t, 4> edit_counts{{1U, 4U, 16U, 64U}};
    const auto extent = terrain.page_extent();
    for (std::size_t edit_index = 0; edit_index < edit_counts.size(); ++edit_index) {
        TerrainHeightfield edited(config);
        for (const auto page : pages) edited.ensure_resident(page);
        std::vector<TerrainPageCoord> changed;
        for (std::size_t index = 0; index < std::min(edit_counts[edit_index], pages.size()); ++index) {
            const auto page = pages[index];
            const auto edit = apply_terrain_brush(edited, {TerrainEditOperation::RaiseLower,
                static_cast<double>(page.x) * extent + extent * 0.5,
                static_cast<double>(page.z) * extent + extent * 0.5,
                0.75, 0.25, 0.0, TerrainBrushFalloff::Constant});
            if (edit.success) changed.insert(changed.end(), edit.changed_pages.begin(), edit.changed_pages.end());
        }
        std::sort(changed.begin(), changed.end(), [](auto left, auto right) { return left.z != right.z ? left.z < right.z : left.x < right.x; });
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        hydrology.rebuild_after_terrain_edit(edited, changed);
        result.edits[edit_index] = hydrology.update_metrics();
    }
    return result;
}

void print_hydrology_result(const std::vector<HydrologyBenchmarkSample>& result, bool json) {
    if (json) {
        std::cout << "{\"workload\":\"hydrology\",\"samples\":[";
        for (std::size_t i = 0; i < result.size(); ++i) {
            const auto& sample = result[i];
            if (i != 0U) std::cout << ',';
            std::cout << std::format("{{\"addressable_pages\":{},\"resident_pages\":{},\"cells\":{},\"drainage_cells\":{},\"sinks\":{},\"outlets\":{},\"watersheds\":{},\"river_cells\":{},\"river_segments\":{},\"flow_direction_ms\":{:.6f},\"accumulation_ms\":{:.6f},\"watershed_ms\":{:.6f},\"river_extraction_ms\":{:.6f},\"total_ms\":{:.6f},\"memory_bytes\":{},\"edits\":[",
                sample.addressable_pages, sample.resident_pages, sample.cells, sample.metrics.drainage_cells, sample.metrics.sinks,
                sample.metrics.outlets, sample.metrics.watersheds, sample.metrics.river_cells, sample.metrics.river_segments,
                sample.metrics.flow_direction_ms, sample.metrics.accumulation_ms, sample.metrics.watershed_ms,
                sample.metrics.river_extraction_ms, sample.metrics.total_ms, sample.memory_bytes);
            for (std::size_t edit = 0; edit < sample.edits.size(); ++edit) {
                if (edit != 0U) std::cout << ',';
                std::cout << std::format("{{\"target_pages\":{},\"changed_pages\":{},\"affected_cells\":{},\"downstream_cells\":{},\"recomputed_cells\":{},\"update_ms\":{:.6f}}}",
                    std::array<std::size_t, 4>{{1U, 4U, 16U, 64U}}[edit], sample.edits[edit].changed_pages, sample.edits[edit].affected_cells,
                    sample.edits[edit].downstream_cells, sample.edits[edit].recomputed_cells, sample.edits[edit].update_ms);
            }
            std::cout << "]}";
        }
        std::cout << "]}\n";
    } else {
        for (const auto& sample : result) std::cout << "hydrology addressable/resident pages: " << sample.addressable_pages << '/' << sample.resident_pages
            << " cells: " << sample.cells << " river segments: " << sample.metrics.river_segments << " total ms: " << sample.metrics.total_ms << '\n';
    }
}

struct UtilityBenchmarkSample { std::uint64_t nodes = 0; metroplex::water::WaterServiceMetrics water{}; metroplex::water::SewageMetrics sewage{}; };

UtilityBenchmarkSample run_utility_sample(std::uint64_t count, bool sewage) {
    using namespace metroplex::water;
    UtilityBenchmarkSample result{}; result.nodes = count;
    if (!sewage) {
        WaterNetwork network;
        network.add_node({1, 0.0, 0.0}); network.add_node({2, 1.0, 0.0});
        network.add_pipe({1, 1, 2, 5000.0, true});
        for (std::uint64_t index = 3; index <= count; ++index) {
            network.add_node({index, static_cast<double>(index), 0.0});
            network.add_pipe({index, index - 1U, index, 100.0, true});
        }
        network.add_source({1, 1, WaterSourceType::Reservoir, 10'000.0, 1.0});
        network.add_demand({1, 2, count * 10U, static_cast<double>(count) * 20.0});
        result.water = network.solve();
    } else {
        SewageNetwork network;
        network.add_node({1, 0.0, 0.0}); network.add_node({2, 1.0, 0.0});
        network.add_pipe({1, 1, 2, 5000.0, true});
        for (std::uint64_t index = 3; index <= count; ++index) {
            network.add_node({index, static_cast<double>(index), 0.0});
            network.add_pipe({index, index - 1U, index, 100.0, true});
        }
        network.add_treatment({1, 2, 7'500.0});
        network.add_generation(1, 1, static_cast<double>(count) * 20.0);
        result.sewage = network.solve();
    }
    return result;
}

void print_utility_result(const std::vector<UtilityBenchmarkSample>& result, bool sewage, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"{}\",\"samples\":[", sewage ? "sewage" : "water");
        for (std::size_t i = 0; i < result.size(); ++i) {
            if (i != 0U) std::cout << ',';
            if (!sewage) std::cout << std::format("{{\"nodes\":{},\"demand\":{:.6f},\"available_supply\":{:.6f},\"delivered\":{:.6f},\"unmet\":{:.6f},\"served_population\":{},\"solve_ms\":{:.6f},\"memory_bytes\":{}}}",
                result[i].nodes, result[i].water.total_demand, result[i].water.available_supply, result[i].water.delivered,
                result[i].water.unmet_demand, result[i].water.served_population, result[i].water.solve_ms, result[i].water.memory_bytes);
            else std::cout << std::format("{{\"nodes\":{},\"generated\":{:.6f},\"collected\":{:.6f},\"treated\":{:.6f},\"unhandled\":{:.6f},\"solve_ms\":{:.6f},\"memory_bytes\":{}}}",
                result[i].nodes, result[i].sewage.generated, result[i].sewage.collected, result[i].sewage.treated,
                result[i].sewage.unhandled, result[i].sewage.solve_ms, result[i].sewage.memory_bytes);
        }
        std::cout << "]}\n";
    } else for (const auto& sample : result) std::cout << (sewage ? "sewage" : "water") << " nodes: " << sample.nodes << '\n';
}

struct UtilityOnlyBenchmarkResult {
    std::uint64_t population = 0;
    std::uint64_t chunks = 0;
    double water_ms = 0.0;
    double sewage_ms = 0.0;
    double water_delivered = 0.0;
    double water_unmet = 0.0;
    double sewage_treated = 0.0;
    double sewage_unhandled = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

UtilityOnlyBenchmarkResult run_utility_only_benchmark(std::uint64_t population, std::uint64_t chunks) {
    using namespace metroplex::water;
    if (population == 0 || chunks == 0) throw std::invalid_argument("utility_only requires positive population and chunks");
    WaterNetwork water;
    SewageNetwork sewage;
    constexpr std::uint64_t source = 1;
    constexpr std::uint64_t treatment = 2;
    water.add_node({source, -1.0, 0.0});
    sewage.add_node({treatment, 1.0, 0.0});
    const auto per_chunk = static_cast<double>(population) / static_cast<double>(chunks);
    const auto source_capacity = static_cast<double>(population) * 0.90;
    water.add_source({1, source, WaterSourceType::Reservoir, source_capacity, 1.0});
    sewage.add_treatment({1, treatment, static_cast<double>(population) * 0.70});
    for (std::uint64_t index = 0; index < chunks; ++index) {
        const auto node = 100U + index;
        water.add_node({node, static_cast<double>(index), 0.0});
        sewage.add_node({node, static_cast<double>(index), 0.0});
        water.add_pipe({node, source, node, per_chunk * 2.0, true});
        sewage.add_pipe({node, node, treatment, per_chunk * 2.0, true});
        const std::array<double, 3> categories{per_chunk * 0.50, per_chunk * 0.20, per_chunk * 0.30};
        water.add_demand({node, node, static_cast<std::uint64_t>(per_chunk), per_chunk, categories});
        sewage.add_generation(node, node, per_chunk * 0.80, {categories[0] * 0.80, categories[1] * 0.80, categories[2] * 0.80});
    }
    const auto start = std::chrono::steady_clock::now();
    const auto water_metrics = water.solve();
    const auto water_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto sewage_metrics = sewage.solve();
    UtilityOnlyBenchmarkResult result{};
    result.population = population; result.chunks = chunks; result.water_ms = water_ms; result.sewage_ms = sewage_metrics.solve_ms;
    result.water_delivered = water_metrics.delivered; result.water_unmet = water_metrics.unmet_demand;
    result.sewage_treated = sewage_metrics.treated; result.sewage_unhandled = sewage_metrics.unhandled;
    result.memory_bytes = water.memory_bytes() + sewage.memory_bytes(); result.state_hash = water_metrics.state_hash ^ sewage_metrics.state_hash;
    return result;
}

void print_utility_only_result(const UtilityOnlyBenchmarkResult& result, bool json) {
    if (json) std::cout << std::format("{{\"workload\":\"utility_only\",\"population\":{},\"chunks\":{},\"water_delivered\":{:.6f},\"water_unmet\":{:.6f},\"sewage_treated\":{:.6f},\"sewage_unhandled\":{:.6f},\"water_ms\":{:.6f},\"sewage_ms\":{:.6f},\"memory_bytes\":{},\"state_hash\":\"{:016x}\"}}\n", result.population, result.chunks, result.water_delivered, result.water_unmet, result.sewage_treated, result.sewage_unhandled, result.water_ms, result.sewage_ms, result.memory_bytes, result.state_hash);
    else std::cout << "workload: utility_only\npopulation/chunks: " << result.population << '/' << result.chunks << "\nwater delivered/unmet: " << result.water_delivered << '/' << result.water_unmet << "\nsewage treated/unhandled: " << result.sewage_treated << '/' << result.sewage_unhandled << "\nwater/sewage ms: " << result.water_ms << '/' << result.sewage_ms << "\nmemory bytes: " << result.memory_bytes << "\n";
}

struct IntegratedUtilityResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t solve_period = 0;
    std::uint64_t solve_count = 0;
    double demand = 0.0;
    double source_capacity = 0.0;
    double delivered = 0.0;
    double unmet = 0.0;
    std::uint64_t served_population = 0;
    double sewage_generated = 0.0;
    double sewage_collected = 0.0;
    double sewage_treated = 0.0;
    double sewage_unhandled = 0.0;
    double demand_ms = 0.0;
    double water_ms = 0.0;
    double sewage_generation_ms = 0.0;
    double sewage_ms = 0.0;
    double full_solve_ms = 0.0;
    double amortized_ms_per_tick = 0.0;
    std::uint64_t max_service_age = 0;
    std::size_t memory_bytes = 0;
    double water_residual = 0.0;
    double sewage_residual = 0.0;
    double source_outage_delivered = 0.0;
    double source_outage_unmet = 0.0;
    double treatment_outage_unhandled = 0.0;
    std::uint64_t state_hash = 0;
    std::uint64_t deterministic_state_hash = 0;
};

IntegratedUtilityResult run_integrated_utility_benchmark(std::uint64_t population, std::uint32_t chunks,
    std::uint32_t ticks, std::uint32_t solve_period, std::uint64_t seed) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0 || solve_period == 0) throw std::invalid_argument("integrated utility requires positive population, chunks, ticks, and period");
    world::ChunkWorld world({population, chunks, seed});
    water::WaterNetwork water_network;
    water::SewageNetwork sewage_network;
    constexpr std::uint64_t source_node = 0xF000000000000001ULL;
    constexpr std::uint64_t treatment_node = 0xF000000000000002ULL;
    water_network.add_node({source_node, -1.0, -1.0});
    sewage_network.add_node({treatment_node, 2.0, 2.0});
    const auto source_capacity = static_cast<double>(population) * 0.75;
    water_network.add_source({1, source_node, water::WaterSourceType::Reservoir, source_capacity, 1.0});
    sewage_network.add_treatment({1, treatment_node, static_cast<double>(population) * 0.60});
    for (const auto& chunk : world.chunks()) {
        const auto node = water::chunk_utility_node_id(chunk.coord());
        water_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        sewage_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        water_network.add_pipe({node, source_node, node, static_cast<double>(population), true});
        sewage_network.add_pipe({node, node, treatment_node, static_cast<double>(population), true});
    }
    water::PopulationUtilityLoop loop(world, water_network, sewage_network,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = solve_period});
    IntegratedUtilityResult result{};
    result.population = population; result.chunks = chunks; result.ticks = ticks; result.solve_period = solve_period;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        if (loop.update(tick, tick == 0U)) {
            ++result.solve_count;
            result.demand_ms += loop.metrics().demand_derivation_ms;
            result.water_ms += loop.metrics().water_solve_ms;
            result.sewage_generation_ms += loop.metrics().sewage_generation_ms;
            result.sewage_ms += loop.metrics().sewage_solve_ms;
            result.full_solve_ms += loop.metrics().full_solve_ms;
        }
        result.max_service_age = std::max(result.max_service_age, loop.metrics().service_state_age);
    }
    const auto& water_metrics = water_network.metrics();
    const auto& sewage_metrics = sewage_network.metrics();
    result.demand = water_metrics.total_demand; result.source_capacity = water_metrics.available_supply;
    result.delivered = water_metrics.delivered; result.unmet = water_metrics.unmet_demand; result.served_population = water_metrics.served_population;
    result.sewage_generated = sewage_metrics.generated; result.sewage_collected = sewage_metrics.collected;
    result.sewage_treated = sewage_metrics.treated; result.sewage_unhandled = sewage_metrics.unhandled;
    result.water_residual = water_metrics.conservation_residual; result.sewage_residual = sewage_metrics.conservation_residual;
    result.amortized_ms_per_tick = result.full_solve_ms / static_cast<double>(ticks);
    result.memory_bytes = water_network.memory_bytes() + sewage_network.memory_bytes() + loop.services().size() * sizeof(water::ChunkUtilityService);
    result.state_hash = loop.state_hash();
    water_network.set_source_capacity(1, 0.0);
    (void)loop.update(ticks, true);
    result.source_outage_delivered = water_network.metrics().delivered;
    result.source_outage_unmet = water_network.metrics().unmet_demand;
    water_network.set_source_capacity(1, source_capacity);
    sewage_network.set_treatment_capacity(1, 0.0);
    (void)loop.update(ticks + 1U, true);
    result.treatment_outage_unhandled = sewage_network.metrics().unhandled;
    result.deterministic_state_hash = result.state_hash;
    (void)start;
    return result;
}

void print_integrated_utility_result(const IntegratedUtilityResult& result, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"integrated_utility\",\"population\":{},\"chunks\":{},\"ticks\":{},\"solve_period\":{},\"solve_count\":{},\"demand\":{:.6f},\"source_capacity\":{:.6f},\"delivered\":{:.6f},\"unmet\":{:.6f},\"served_population\":{},\"sewage_generated\":{:.6f},\"sewage_collected\":{:.6f},\"sewage_treated\":{:.6f},\"sewage_unhandled\":{:.6f},\"timing_ms\":{{\"demand\":{:.6f},\"water\":{:.6f},\"sewage_generation\":{:.6f},\"sewage\":{:.6f},\"full_solve\":{:.6f},\"amortized_per_tick\":{:.6f}}},\"max_service_age\":{},\"memory_bytes\":{},\"conservation\":{{\"water\":{:.12f},\"sewage\":{:.12f}}},\"shocks\":{{\"source_outage_delivered\":{:.6f},\"source_outage_unmet\":{:.6f},\"treatment_outage_unhandled\":{:.6f}}},\"state_hash\":\"{:016x}\",\"deterministic_state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.solve_period, result.solve_count, result.demand, result.source_capacity,
            result.delivered, result.unmet, result.served_population, result.sewage_generated, result.sewage_collected, result.sewage_treated,
            result.sewage_unhandled, result.demand_ms, result.water_ms, result.sewage_generation_ms, result.sewage_ms, result.full_solve_ms,
            result.amortized_ms_per_tick, result.max_service_age, result.memory_bytes, result.water_residual, result.sewage_residual,
            result.source_outage_delivered, result.source_outage_unmet, result.treatment_outage_unhandled, result.state_hash, result.deterministic_state_hash);
    } else {
        std::cout << "workload: integrated_utility\npopulation/chunks: " << result.population << '/' << result.chunks
            << "\ndemand/delivered/unmet: " << result.demand << '/' << result.delivered << '/' << result.unmet
            << "\nsewage generated/collected/treated/unhandled: " << result.sewage_generated << '/' << result.sewage_collected << '/' << result.sewage_treated << '/' << result.sewage_unhandled
            << "\nsolves/full ms/amortized ms per tick: " << result.solve_count << '/' << result.full_solve_ms << '/' << result.amortized_ms_per_tick << '\n';
    }
}

struct PowerBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t solve_period = 0;
    std::uint64_t solve_count = 0;
    double demand = 0.0;
    double available_generation = 0.0;
    double dispatched_generation = 0.0;
    double delivered = 0.0;
    double unserved = 0.0;
    std::uint64_t served_population = 0;
    std::size_t islands = 0;
    double max_line_utilization = 0.0;
    double demand_ms = 0.0;
    double power_ms = 0.0;
    double full_solve_ms = 0.0;
    double amortized_ms_per_tick = 0.0;
    std::uint64_t max_service_age = 0;
    std::size_t memory_bytes = 0;
    double generation_residual = 0.0;
    double demand_residual = 0.0;
    double generator_outage_delivered = 0.0;
    double generator_outage_unserved = 0.0;
    double line_outage_unserved = 0.0;
    std::uint64_t state_hash = 0;
};

PowerBenchmarkResult run_power_benchmark(std::uint64_t population, std::uint32_t chunks,
    std::uint32_t ticks, std::uint32_t solve_period, std::uint64_t seed) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0 || solve_period == 0) throw std::invalid_argument("power requires positive population, chunks, ticks, and period");
    world::ChunkWorld world({population, chunks, seed});
    economy::AggregateEconomy economy(world);
    (void)economy.tick(0, economy::EconomyMode::Lod);
    power::PowerNetwork network;
    constexpr std::uint64_t generator_node = 0xE000000000000001ULL;
    network.add_node({generator_node, -1.0, -1.0});
    const auto generation_capacity = static_cast<double>(population) * 0.75;
    network.add_generator({1, generator_node, power::PowerGeneratorType::Baseload, generation_capacity, true});
    std::uint64_t first_line_id = 0;
    for (const auto& chunk : world.chunks()) {
        const auto node = power::chunk_power_node_id(chunk.coord());
        network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        network.add_line({node, generator_node, node, static_cast<double>(population), true, true});
        if (first_line_id == 0) first_line_id = node;
    }
    power::PopulationPowerLoop loop(world, network, &economy,
        {.residential_per_person = 1.0, .services_per_employment = 0.25, .manufacturing_per_employment = 0.30, .solve_period_ticks = solve_period});
    PowerBenchmarkResult result{};
    result.population = population; result.chunks = chunks; result.ticks = ticks; result.solve_period = solve_period;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        if (loop.update(tick, tick == 0U)) {
            ++result.solve_count;
            result.demand_ms += loop.metrics().demand_derivation_ms;
            result.power_ms += loop.metrics().power_solve_ms;
            result.full_solve_ms += loop.metrics().full_solve_ms;
        }
        result.max_service_age = std::max(result.max_service_age, loop.metrics().service_state_age);
    }
    const auto& metrics = network.metrics();
    result.demand = metrics.total_demand; result.available_generation = metrics.available_generation;
    result.dispatched_generation = metrics.dispatched_generation; result.delivered = metrics.delivered; result.unserved = metrics.unserved;
    result.served_population = metrics.served_population; result.islands = metrics.islands.size(); result.max_line_utilization = metrics.max_line_utilization;
    result.amortized_ms_per_tick = result.full_solve_ms / static_cast<double>(ticks);
    result.memory_bytes = network.memory_bytes() + loop.services().size() * sizeof(power::ChunkPowerService);
    result.generation_residual = metrics.generation_residual; result.demand_residual = metrics.demand_residual;
    result.state_hash = loop.state_hash() ^ metrics.state_hash;
    network.set_generator_enabled(1, false); (void)loop.update(ticks, true);
    result.generator_outage_delivered = network.metrics().delivered; result.generator_outage_unserved = network.metrics().unserved;
    network.set_generator_enabled(1, true); network.set_generator_capacity(1, static_cast<double>(population) * 2.0); network.set_line_enabled(first_line_id, false); (void)loop.update(ticks + 1U, true);
    result.line_outage_unserved = network.metrics().unserved;
    return result;
}

void print_power_result(const PowerBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"power\",\"population\":{},\"chunks\":{},\"ticks\":{},\"solve_period\":{},\"solve_count\":{},\"demand\":{:.6f},\"available_generation\":{:.6f},\"dispatched_generation\":{:.6f},\"delivered\":{:.6f},\"unserved\":{:.6f},\"served_population\":{},\"islands\":{},\"max_line_utilization\":{:.6f},\"timing_ms\":{{\"demand\":{:.6f},\"power\":{:.6f},\"full_solve\":{:.6f},\"amortized_per_tick\":{:.6f}}},\"max_service_age\":{},\"memory_bytes\":{},\"conservation\":{{\"generation\":{:.12f},\"demand\":{:.12f}}},\"shocks\":{{\"generator_outage_delivered\":{:.6f},\"generator_outage_unserved\":{:.6f},\"line_outage_unserved\":{:.6f}}},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.solve_period, result.solve_count, result.demand, result.available_generation,
            result.dispatched_generation, result.delivered, result.unserved, result.served_population, result.islands, result.max_line_utilization,
            result.demand_ms, result.power_ms, result.full_solve_ms, result.amortized_ms_per_tick, result.max_service_age, result.memory_bytes,
            result.generation_residual, result.demand_residual, result.generator_outage_delivered, result.generator_outage_unserved,
            result.line_outage_unserved, result.state_hash);
    } else {
        std::cout << "workload: power\npopulation/chunks: " << result.population << '/' << result.chunks
            << "\ndemand/generation/delivered/unserved: " << result.demand << '/' << result.available_generation << '/' << result.delivered << '/' << result.unserved
            << "\nislands/solves/full ms/amortized ms per tick: " << result.islands << '/' << result.solve_count << '/' << result.full_solve_ms << '/' << result.amortized_ms_per_tick << '\n';
    }
}

struct CombinedUtilityResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t solve_period = 0;
    std::uint64_t power_solves = 0;
    std::uint64_t water_solves = 0;
    double power_demand = 0.0;
    double power_delivered = 0.0;
    double power_unserved = 0.0;
    double water_delivered = 0.0;
    double sewage_generated = 0.0;
    double sewage_treated = 0.0;
    double sewage_unhandled = 0.0;
    double full_combined_ms = 0.0;
    double amortized_ms_per_tick = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

CombinedUtilityResult run_combined_utility_benchmark(std::uint64_t population, std::uint32_t chunks,
    std::uint32_t ticks, std::uint32_t solve_period, std::uint64_t seed) {
    using namespace metroplex;
    world::ChunkWorld world({population, chunks, seed});
    economy::AggregateEconomy economy(world);
    water::WaterNetwork water_network; water::SewageNetwork sewage_network; power::PowerNetwork power_network;
    constexpr std::uint64_t water_source_node = 0xF000000000000001ULL;
    constexpr std::uint64_t treatment_node = 0xF000000000000002ULL;
    constexpr std::uint64_t power_generator_node = 0xE000000000000001ULL;
    water_network.add_node({water_source_node, -1.0, -1.0}); sewage_network.add_node({treatment_node, 2.0, 2.0}); power_network.add_node({power_generator_node, -1.0, -1.0});
    water_network.add_source({1, water_source_node, water::WaterSourceType::Reservoir, static_cast<double>(population) * 0.75, 1.0});
    sewage_network.add_treatment({1, treatment_node, static_cast<double>(population) * 0.60});
    power_network.add_generator({1, power_generator_node, power::PowerGeneratorType::Baseload, static_cast<double>(population) * 0.75, true});
    for (const auto& chunk : world.chunks()) {
        const auto water_node = water::chunk_utility_node_id(chunk.coord()); const auto power_node = power::chunk_power_node_id(chunk.coord());
        water_network.add_node({water_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)}); sewage_network.add_node({water_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)}); power_network.add_node({power_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        water_network.add_pipe({water_node, water_source_node, water_node, static_cast<double>(population), true}); sewage_network.add_pipe({water_node, water_node, treatment_node, static_cast<double>(population), true}); power_network.add_line({power_node, power_generator_node, power_node, static_cast<double>(population), true, true});
    }
    (void)economy.tick(0, economy::EconomyMode::Lod);
    water::PopulationUtilityLoop water_loop(world, water_network, sewage_network, {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = solve_period});
    power::PopulationPowerLoop power_loop(world, power_network, &economy, {.residential_per_person = 1.0, .services_per_employment = 0.25, .manufacturing_per_employment = 0.30, .solve_period_ticks = solve_period});
    CombinedUtilityResult result{}; result.population = population; result.chunks = chunks; result.ticks = ticks; result.solve_period = solve_period;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        (void)economy.tick(tick, economy::EconomyMode::Lod);
        if (water_loop.update(tick, tick == 0U)) { ++result.water_solves; result.full_combined_ms += water_loop.metrics().full_solve_ms; }
        if (power_loop.update(tick, tick == 0U)) { ++result.power_solves; result.full_combined_ms += power_loop.metrics().full_solve_ms; }
    }
    result.power_demand = power_network.metrics().total_demand; result.power_delivered = power_network.metrics().delivered; result.power_unserved = power_network.metrics().unserved;
    result.water_delivered = water_network.metrics().delivered; result.sewage_generated = sewage_network.metrics().generated; result.sewage_treated = sewage_network.metrics().treated; result.sewage_unhandled = sewage_network.metrics().unhandled;
    result.amortized_ms_per_tick = result.full_combined_ms / static_cast<double>(ticks);
    result.memory_bytes = power_network.memory_bytes() + water_network.memory_bytes() + sewage_network.memory_bytes() + power_loop.services().size() * sizeof(power::ChunkPowerService) + water_loop.services().size() * sizeof(water::ChunkUtilityService);
    result.state_hash = power_loop.state_hash() ^ water_loop.state_hash() ^ economy.state_hash();
    return result;
}

void print_combined_utility_result(const CombinedUtilityResult& result, bool json) {
    if (json) std::cout << std::format("{{\"workload\":\"combined_utility\",\"population\":{},\"chunks\":{},\"ticks\":{},\"solve_period\":{},\"power_solves\":{},\"water_solves\":{},\"power\":{{\"demand\":{:.6f},\"delivered\":{:.6f},\"unserved\":{:.6f}}},\"water_delivered\":{:.6f},\"sewage\":{{\"generated\":{:.6f},\"treated\":{:.6f},\"unhandled\":{:.6f}}},\"timing_ms\":{{\"full_combined\":{:.6f},\"amortized_per_tick\":{:.6f}}},\"memory_bytes\":{},\"state_hash\":\"{:016x}\"}}\n", result.population, result.chunks, result.ticks, result.solve_period, result.power_solves, result.water_solves, result.power_demand, result.power_delivered, result.power_unserved, result.water_delivered, result.sewage_generated, result.sewage_treated, result.sewage_unhandled, result.full_combined_ms, result.amortized_ms_per_tick, result.memory_bytes, result.state_hash);
    else std::cout << "workload: combined_utility\npower/water solves: " << result.power_solves << '/' << result.water_solves << "\npower demand/delivered/unserved: " << result.power_demand << '/' << result.power_delivered << '/' << result.power_unserved << "\nfull combined ms/amortized ms per tick: " << result.full_combined_ms << '/' << result.amortized_ms_per_tick << '\n';
}

enum class InfrastructureShock : std::uint8_t { None, Power, Water, Sewage, Combined };

struct FeedbackPoint {
    std::uint32_t tick = 0;
    double power_ratio = 1.0;
    double water_ratio = 1.0;
    double sewage_ratio = 1.0;
    double infrastructure_condition = 1.0;
    std::array<double, metroplex::economy::SectorCount> modifier{1.0, 1.0, 1.0};
    std::array<double, metroplex::economy::SectorCount> production{};
    std::array<double, metroplex::economy::SectorCount> price{1.0, 1.0, 1.0};
    double income = 0.0;
};

struct FeedbackCaseResult {
    std::string name;
    FeedbackPoint normal{};
    FeedbackPoint outage_start{};
    FeedbackPoint trough{};
    FeedbackPoint restored{};
    FeedbackPoint final{};
    std::uint32_t recovery_95_ticks = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t recovery_99_ticks = std::numeric_limits<std::uint32_t>::max();
    double minimum_modifier = 1.0;
    double minimum_production = 0.0;
    double maximum_price = 0.0;
    double minimum_income = 0.0;
    double economy_ms = 0.0;
    double utility_ms = 0.0;
    double service_aggregation_ms = 0.0;
    double feedback_ms = 0.0;
    double migration_generation_ms = 0.0;
    double migration_application_ms = 0.0;
    std::uint64_t migration_desired_population = 0;
    std::uint64_t migration_realized_population = 0;
    std::uint64_t migration_housing_blocked_population = 0;
    std::uint64_t migration_churn = 0;
    std::uint64_t housing_capacity_growth = 0;
    std::uint64_t housing_capacity = 0;
    std::uint64_t housing_vacant_units = 0;
    double housing_ms = 0.0;
    bool migration_conserved = true;
    std::uint64_t initial_population = 0;
    std::uint64_t final_population = 0;
    std::uint64_t max_service_age = 0;
    bool stable = true;
    std::uint64_t state_hash = 0;
};

struct InfrastructureFeedbackBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t utility_period = 0;
    double minimum_productivity = 0.40;
    double degradation_rate = 0.12;
    double recovery_rate = 0.05;
    FeedbackPoint baseline_off{};
    FeedbackPoint baseline_on_full{};
    std::array<FeedbackCaseResult, 4> cases{};
    double feedback_ms_per_tick = 0.0;
    double economy_ms_per_tick = 0.0;
    double utility_ms_per_tick = 0.0;
    double service_aggregation_ms_per_tick = 0.0;
    double combined_ms_per_tick = 0.0;
    double migration_ms_per_tick = 0.0;
    std::uint64_t state_hash = 0;
};

double production_total(const FeedbackPoint& point) {
    double total = 0.0;
    for (const auto value : point.production) total += value;
    return total;
}

FeedbackPoint make_feedback_point(std::uint32_t tick, const metroplex::economy::EconomyTotals& totals,
    const std::vector<metroplex::economy::InfrastructureServiceInput>& services) {
    FeedbackPoint point{};
    point.tick = tick;
    point.infrastructure_condition = totals.infrastructure_condition;
    point.modifier = totals.infrastructure_modifier;
    point.production = totals.production;
    point.price = totals.price;
    point.income = totals.household_income;
    if (!services.empty()) {
        double power_sum = 0.0;
        double water_sum = 0.0;
        double sewage_sum = 0.0;
        for (const auto& service : services) {
            power_sum += service.power_service_ratio;
            water_sum += service.water_service_ratio;
            sewage_sum += service.sewage_service_ratio;
        }
        const auto count = static_cast<double>(services.size());
        point.power_ratio = power_sum / count;
        point.water_ratio = water_sum / count;
        point.sewage_ratio = sewage_sum / count;
    }
    return point;
}

FeedbackPoint make_feedback_point(std::uint32_t tick, const metroplex::economy::EconomyTotals& totals,
    const metroplex::power::PopulationPowerLoop& power_loop, const metroplex::water::PopulationUtilityLoop& water_loop) {
    std::vector<metroplex::economy::InfrastructureServiceInput> services;
    services.resize(power_loop.services().size());
    for (std::size_t index = 0; index < services.size(); ++index) {
        services[index].chunk = power_loop.services()[index].chunk;
        services[index].power_service_ratio = power_loop.services()[index].service_ratio;
        services[index].water_service_ratio = water_loop.services()[index].water_service_ratio;
        services[index].sewage_service_ratio = water_loop.services()[index].sewage_service_ratio;
    }
    return make_feedback_point(tick, totals, services);
}

FeedbackPoint run_feedback_baseline(std::uint64_t population, std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed) {
    metroplex::world::ChunkWorld world({population, chunks, seed});
    metroplex::economy::AggregateEconomy economy(world);
    FeedbackPoint point{};
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        (void)economy.tick(tick, metroplex::economy::EconomyMode::Lod);
        point = make_feedback_point(tick, economy.totals(), {});
    }
    return point;
}

FeedbackCaseResult run_feedback_case(std::uint64_t population, std::uint32_t chunks, std::uint32_t ticks,
    std::uint32_t utility_period, std::uint64_t seed, InfrastructureShock shock, double minimum_productivity,
    double degradation_rate, double recovery_rate) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0 || utility_period == 0) throw std::invalid_argument("infrastructure feedback requires positive population, chunks, ticks, and period");
    world::ChunkWorld world({population, chunks, seed});
    economy::EconomyConfig economy_config{};
    economy_config.infrastructure_feedback.enabled = true;
    economy_config.infrastructure_feedback.minimum_productivity = minimum_productivity;
    economy_config.infrastructure_feedback.degradation_rate = degradation_rate;
    economy_config.infrastructure_feedback.recovery_rate = recovery_rate;
    economy::AggregateEconomy economy(world, economy_config);

    simulation::MigrationAttractivenessConfig migration_config{};
    migration_config.enabled = true;
    migration_config.update_period = 32;
    migration_config.candidate_radius = 4;
    migration_config.maximum_destinations = 4;
    simulation::MigrationAttractivenessSystem migration(world.chunks().size(), migration_config);
    land_use::ResidentialHousingSystem housing(world);

    water::WaterNetwork water_network;
    water::SewageNetwork sewage_network;
    power::PowerNetwork power_network;
    constexpr std::uint64_t water_source_node = 0xF100000000000001ULL;
    constexpr std::uint64_t treatment_node = 0xF100000000000002ULL;
    constexpr std::uint64_t power_generator_node = 0xE100000000000001ULL;
    water_network.add_node({water_source_node, -1.0, -1.0});
    sewage_network.add_node({treatment_node, 2.0, 2.0});
    power_network.add_node({power_generator_node, -1.0, -1.0});
    const auto normal_water = static_cast<double>(population) * 1.20;
    const auto normal_sewage = static_cast<double>(population) * 0.96;
    const auto normal_power = static_cast<double>(population) * 1.20;
    const auto regional_power_line = power::chunk_power_node_id(world.chunks().front().coord());
    water_network.add_source({1, water_source_node, water::WaterSourceType::Reservoir, normal_water, 1.0});
    sewage_network.add_treatment({1, treatment_node, normal_sewage});
    power_network.add_generator({1, power_generator_node, power::PowerGeneratorType::Baseload, normal_power, true});
    for (const auto& chunk : world.chunks()) {
        const auto water_node = water::chunk_utility_node_id(chunk.coord());
        const auto power_node = power::chunk_power_node_id(chunk.coord());
        water_network.add_node({water_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        sewage_network.add_node({water_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        power_network.add_node({power_node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        water_network.add_pipe({water_node, water_source_node, water_node, normal_water, true});
        sewage_network.add_pipe({water_node, water_node, treatment_node, normal_sewage, true});
        power_network.add_line({power_node, power_generator_node, power_node, normal_power, true, true});
    }
    water::PopulationUtilityLoop water_loop(world, water_network, sewage_network,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = utility_period});
    power::PopulationPowerLoop power_loop(world, power_network, &economy,
        {.residential_per_person = 1.0, .services_per_employment = 0.25, .manufacturing_per_employment = 0.30, .solve_period_ticks = utility_period});
    std::vector<economy::InfrastructureServiceInput> services(world.chunks().size());
    for (std::size_t index = 0; index < services.size(); ++index) services[index].chunk = world.chunks()[index].coord();

    FeedbackCaseResult result{};
    result.initial_population = world.total_population();
    result.name = shock == InfrastructureShock::Power ? "power" : shock == InfrastructureShock::Water ? "water" :
        shock == InfrastructureShock::Sewage ? "sewage" : shock == InfrastructureShock::Combined ? "combined" : "full";
    const auto outage_start = std::max<std::uint32_t>(1U, ticks / 4U);
    const auto restore_tick = std::max(outage_start + 1U, ticks / 2U);
    double target_production = 0.0;
    bool have_normal = false;
    bool have_outage_start = false;
    bool have_trough = false;
    bool have_restored = false;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, economy::EconomyMode::Lod);
        result.economy_ms += economy_metrics.total_ms;
        result.feedback_ms += economy_metrics.infrastructure_feedback_ms;
        const auto housing_start = std::chrono::steady_clock::now();
        const auto housing_metrics = housing.update(tick, economy, migration.states(),
            migration.last_destination_desired(), migration.last_destination_housing_blocked());
        result.housing_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - housing_start).count();
        result.housing_capacity_growth += housing_metrics.capacity_growth;
        const auto migration_metrics = migration.tick(tick, world, economy, housing.receiving_capacity_people());
        result.migration_generation_ms += migration_metrics.generation_ms;
        result.migration_application_ms += migration_metrics.application_ms;
        result.migration_desired_population += migration_metrics.desired_population;
        result.migration_realized_population += migration_metrics.realized_population;
        result.migration_housing_blocked_population += migration_metrics.housing_blocked_population;
        result.migration_churn += migration_metrics.bidirectional_churn;
        result.migration_conserved = result.migration_conserved && migration_metrics.population_conserved;
        housing.sync_after_migration();
        if (tick == outage_start && shock != InfrastructureShock::None) {
            if (shock == InfrastructureShock::Power || shock == InfrastructureShock::Combined) {
                power_network.set_generator_capacity(1, population * 0.45);
                power_network.set_line_enabled(regional_power_line, false);
            }
            if (shock == InfrastructureShock::Water || shock == InfrastructureShock::Combined) water_network.set_source_capacity(1, shock == InfrastructureShock::Combined ? population * 0.45 : population * 0.45);
            if (shock == InfrastructureShock::Sewage || shock == InfrastructureShock::Combined) sewage_network.set_treatment_capacity(1, shock == InfrastructureShock::Combined ? population * 0.25 : population * 0.25);
        }
        if (tick == restore_tick && shock != InfrastructureShock::None) {
            power_network.set_generator_capacity(1, normal_power);
            power_network.set_line_enabled(regional_power_line, true);
            water_network.set_source_capacity(1, normal_water);
            sewage_network.set_treatment_capacity(1, normal_sewage);
        }
        const auto power_solved = power_loop.update(tick, tick == 0U);
        const auto water_solved = water_loop.update(tick, tick == 0U);
        result.utility_ms += (power_solved ? power_loop.metrics().full_solve_ms : 0.0) + (water_solved ? water_loop.metrics().full_solve_ms : 0.0);
        const auto aggregation_start = std::chrono::steady_clock::now();
        for (std::size_t index = 0; index < services.size(); ++index) {
            services[index].power_service_ratio = power_loop.services()[index].service_ratio;
            services[index].water_service_ratio = water_loop.services()[index].water_service_ratio;
            services[index].sewage_service_ratio = water_loop.services()[index].sewage_service_ratio;
        }
        if (shock != InfrastructureShock::None && tick >= outage_start && tick < restore_tick) {
            auto& regional = services.front();
            if (shock == InfrastructureShock::Power || shock == InfrastructureShock::Combined) regional.power_service_ratio = std::min(regional.power_service_ratio, 0.10);
            if (shock == InfrastructureShock::Water || shock == InfrastructureShock::Combined) regional.water_service_ratio = std::min(regional.water_service_ratio, 0.10);
            if (shock == InfrastructureShock::Sewage || shock == InfrastructureShock::Combined) regional.sewage_service_ratio = std::min(regional.sewage_service_ratio, 0.10);
        }
        result.service_aggregation_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - aggregation_start).count();
        economy.set_infrastructure_services(services, power_loop.metrics().state_hash ^ water_loop.metrics().state_hash,
            std::max(power_loop.metrics().service_state_age, water_loop.metrics().service_state_age));
        result.max_service_age = std::max(result.max_service_age, std::max(power_loop.metrics().service_state_age, water_loop.metrics().service_state_age));
        const auto point = make_feedback_point(tick, economy.totals(), services);
        if (!have_normal) {
            result.normal = point;
            have_normal = true;
        }
        if (shock != InfrastructureShock::None && tick == outage_start) target_production = production_total(point);
        if (shock != InfrastructureShock::None && tick == outage_start + 1U) { result.outage_start = point; have_outage_start = true; }
        if (shock != InfrastructureShock::None && tick > outage_start && tick < restore_tick) {
            if (!have_outage_start) { result.outage_start = point; have_outage_start = true; }
            if (!have_trough || production_total(point) < production_total(result.trough)) {
                result.trough = point;
                have_trough = true;
            }
            result.minimum_modifier = std::min(result.minimum_modifier, *std::min_element(point.modifier.begin(), point.modifier.end()));
            result.minimum_production = have_trough ? production_total(result.trough) : production_total(point);
            result.maximum_price = std::max(result.maximum_price, *std::max_element(point.price.begin(), point.price.end()));
            result.minimum_income = result.minimum_income == 0.0 ? point.income : std::min(result.minimum_income, point.income);
        }
        if (shock != InfrastructureShock::None && tick == restore_tick + 1U) { result.restored = point; have_restored = true; }
        if (shock != InfrastructureShock::None && tick > restore_tick) {
            const auto production = production_total(point);
            if (result.recovery_95_ticks == std::numeric_limits<std::uint32_t>::max() && production >= target_production * 0.95) result.recovery_95_ticks = tick - restore_tick;
            if (result.recovery_99_ticks == std::numeric_limits<std::uint32_t>::max() && production >= target_production * 0.99) result.recovery_99_ticks = tick - restore_tick;
        }
        result.final = point;
        result.stable = result.stable && economy_metrics.stable && result.migration_conserved &&
            economy.validate_invariants() && world.validate_invariants();
    }
    if (!have_restored && shock != InfrastructureShock::None) result.restored = result.final;
    for (const auto& state : housing.chunks()) {
        result.housing_capacity += state.residential_capacity;
        result.housing_vacant_units += state.vacant_units;
    }
    result.state_hash = economy.state_hash() ^ power_loop.state_hash() ^ water_loop.state_hash() ^ housing.state_hash() ^ migration.state_hash();
    result.final_population = world.total_population();
    return result;
}

InfrastructureFeedbackBenchmarkResult run_infrastructure_feedback_benchmark(std::uint64_t population, std::uint32_t chunks,
    std::uint32_t ticks, std::uint32_t utility_period, std::uint64_t seed, double minimum_productivity,
    double degradation_rate, double recovery_rate) {
    InfrastructureFeedbackBenchmarkResult result{};
    result.population = population; result.chunks = chunks; result.ticks = ticks; result.utility_period = utility_period;
    result.minimum_productivity = minimum_productivity; result.degradation_rate = degradation_rate; result.recovery_rate = recovery_rate;
    result.baseline_off = run_feedback_baseline(population, chunks, ticks, seed);
    const auto full = run_feedback_case(population, chunks, ticks, utility_period, seed, InfrastructureShock::None,
        minimum_productivity, degradation_rate, recovery_rate);
    result.baseline_on_full = full.final;
    result.cases[0] = run_feedback_case(population, chunks, ticks, utility_period, seed, InfrastructureShock::Power,
        minimum_productivity, degradation_rate, recovery_rate);
    result.cases[1] = run_feedback_case(population, chunks, ticks, utility_period, seed, InfrastructureShock::Water,
        minimum_productivity, degradation_rate, recovery_rate);
    result.cases[2] = run_feedback_case(population, chunks, ticks, utility_period, seed, InfrastructureShock::Sewage,
        minimum_productivity, degradation_rate, recovery_rate);
    result.cases[3] = run_feedback_case(population, chunks, ticks, utility_period, seed, InfrastructureShock::Combined,
        minimum_productivity, degradation_rate, recovery_rate);
    double economy_ms = full.economy_ms;
    double utility_ms = full.utility_ms;
    double aggregation_ms = full.service_aggregation_ms;
    double feedback_ms = full.feedback_ms;
    double migration_ms = full.migration_generation_ms + full.migration_application_ms;
    for (const auto& item : result.cases) {
        economy_ms += item.economy_ms; utility_ms += item.utility_ms; aggregation_ms += item.service_aggregation_ms; feedback_ms += item.feedback_ms;
        migration_ms += item.migration_generation_ms + item.migration_application_ms;
        result.state_hash ^= item.state_hash;
    }
    result.feedback_ms_per_tick = feedback_ms / static_cast<double>(ticks * 5U);
    result.economy_ms_per_tick = economy_ms / static_cast<double>(ticks * 5U);
    result.utility_ms_per_tick = utility_ms / static_cast<double>(ticks * 5U);
    result.service_aggregation_ms_per_tick = aggregation_ms / static_cast<double>(ticks * 5U);
    result.migration_ms_per_tick = migration_ms / static_cast<double>(ticks * 5U);
    result.combined_ms_per_tick = result.feedback_ms_per_tick + result.economy_ms_per_tick + result.utility_ms_per_tick +
        result.service_aggregation_ms_per_tick + result.migration_ms_per_tick;
    result.state_hash ^= full.state_hash;
    return result;
}

struct HousingBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t initial_population = 0;
    std::uint64_t final_population = 0;
    std::uint64_t capacity = 0;
    std::uint64_t occupied_units = 0;
    std::uint64_t vacant_units = 0;
    std::uint64_t capacity_growth = 0;
    std::uint64_t migration_desired = 0;
    std::uint64_t migration_realized = 0;
    std::uint64_t housing_blocked = 0;
    std::uint64_t under_construction = 0;
    std::uint64_t construction_started = 0;
    std::uint64_t construction_completed = 0;
    double maximum_pressure = 0.0;
    double maximum_blocked_pressure = 0.0;
    double mean_price = 0.0;
    double mean_rent = 0.0;
    double mean_affordability = 0.0;
    double mean_demand_realization = 0.0;
    double economy_ms_per_tick = 0.0;
    double housing_ms_per_tick = 0.0;
    double migration_ms_per_tick = 0.0;
    bool stable = true;
    std::uint64_t state_hash = 0;
};

struct SaveLoadRuntime {
    metroplex::world::ChunkWorld world;
    metroplex::economy::AggregateEconomy economy;
    metroplex::water::WaterNetwork water;
    metroplex::water::SewageNetwork sewage;
    metroplex::power::PowerNetwork power;
    metroplex::water::PopulationUtilityLoop water_loop;
    metroplex::power::PopulationPowerLoop power_loop;
    metroplex::simulation::MigrationAttractivenessSystem migration;
    metroplex::land_use::ResidentialHousingSystem housing;
    metroplex::land_use::ZoningSystem zoning;
    metroplex::land_use::GeneralizedLandUseSystem land_use;
    metroplex::land_use::LandValueSystem land_value;
    metroplex::terrain::TerrainHeightfield terrain;
    metroplex::transport::RoadNetworkSource roads;
    metroplex::transport::RoadNetwork routing;
    metroplex::transport::AggregateTransportDemand transport;
    metroplex::transport::AggregateGoodsFlow goods;
    metroplex::building::BuildingDevelopmentSystem development;
    metroplex::finance::MunicipalFinanceSystem finance;
    metroplex::civic::CivicServiceSystem civic;
    metroplex::civic::CivicOutcomeSystem outcomes;
    std::uint64_t tick = 0;

    SaveLoadRuntime(const metroplex::world::WorldConfig& wc, const metroplex::economy::EconomyConfig& ec,
        const metroplex::water::PopulationUtilityConfig& wlc, const metroplex::power::PowerDemandConfig& pc,
        const metroplex::simulation::MigrationAttractivenessConfig& mc, const metroplex::land_use::ResidentialHousingConfig& hc,
        const metroplex::land_use::ZoningSystem::Config& zc, const metroplex::land_use::GeneralizedLandUseConfig& luc,
        const metroplex::terrain::TerrainConfig& tc)
        : world(wc), economy(world, ec), water(), sewage(), power(), water_loop(world, water, sewage, wlc),
          power_loop(world, power, &economy, pc), migration(world.chunks().size(), mc), housing(world, hc), zoning(world, zc),
          land_use(world, housing, economy, luc), land_value(world, economy, housing), terrain(tc), routing(),
          transport(world.chunks().size()),
          goods(world.chunks().size()), development(world),
          finance(world.chunks().size()),
          civic(world, economy, housing, land_use), outcomes(world, civic, economy) {
        std::vector<metroplex::land_use::LandValueExternalInput> inputs(world.chunks().size());
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const auto x = static_cast<double>(world.chunks()[i].coord().x);
            inputs[i].passenger_accessibility = 0.35 + 0.55 / (1.0 + x * 0.25);
            inputs[i].customer_accessibility = 0.30 + 0.60 / (1.0 + x * 0.35);
            inputs[i].freight_accessibility = 0.30 + 0.60 * std::min(1.0, x / 8.0);
            inputs[i].road_access = 0.40 + 0.50 / (1.0 + x * 0.20);
            inputs[i].terrain_suitability = 0.92;
            inputs[i].congestion = std::min(0.75, 0.05 + x * 0.04);
        }
        land_value.set_external_inputs(inputs);
        land_use.set_zoning_system(&zoning);
        land_use.set_land_value_system(&land_value);
    }

    static SaveLoadRuntime make_initial(std::uint64_t population, std::uint32_t chunks, std::uint64_t seed) {
        using namespace metroplex;
        world::WorldConfig wc{population, chunks, seed}; economy::EconomyConfig ec{}; ec.infrastructure_feedback.enabled = true;
        water::PopulationUtilityConfig wlc{}; wlc.solve_period_ticks = 8; power::PowerDemandConfig pc{}; pc.solve_period_ticks = 8;
        simulation::MigrationAttractivenessConfig mc{}; mc.enabled = true; mc.update_period = 32; mc.candidate_radius = 4; mc.maximum_destinations = 4;
        land_use::ResidentialHousingConfig hc{}; hc.update_period = 32; hc.development_rate = 0.0; land_use::ZoningSystem::Config zc{}; land_use::GeneralizedLandUseConfig luc{}; luc.update_period = 32; luc.property_development_rate = 0.0;
        terrain::TerrainConfig terrain_config{};
        terrain_config.generator_version = terrain::terrain_generator_current_version;
        SaveLoadRuntime r(wc, ec, wlc, pc, mc, hc, zc, luc, terrain_config);
        constexpr std::uint64_t ws = 0xF100000000000001ULL, tr = 0xF100000000000002ULL, pg = 0xE100000000000001ULL;
        r.water.add_node({ws, -1.0, -1.0}); r.sewage.add_node({tr, 2.0, 2.0}); r.power.add_node({pg, -1.0, -1.0});
        const double cap = static_cast<double>(population) * 1.5;
        r.water.add_source({1, ws, water::WaterSourceType::Reservoir, cap, 1.0}); r.sewage.add_treatment({1, tr, cap});
        r.power.add_generator({1, pg, power::PowerGeneratorType::Baseload, cap, true});
        for (const auto& c : r.world.chunks()) {
            const auto wn = water::chunk_utility_node_id(c.coord()), pn = power::chunk_power_node_id(c.coord());
            r.water.add_node({wn, static_cast<double>(c.coord().x), static_cast<double>(c.coord().y)}); r.sewage.add_node({wn, static_cast<double>(c.coord().x), static_cast<double>(c.coord().y)}); r.power.add_node({pn, static_cast<double>(c.coord().x), static_cast<double>(c.coord().y)});
            r.water.add_pipe({wn, ws, wn, cap, true}); r.sewage.add_pipe({wn, wn, tr, cap, true}); r.power.add_line({pn, pg, pn, cap, true, true});
        }
        const auto area = [](world::ChunkCoord c) { return land_use::ZoningRect{c.x * 128.0, c.y * 128.0, (c.x + 1) * 128.0, (c.y + 1) * 128.0}; };
        if (!r.world.chunks().empty()) r.zoning.create_rectangle(area(r.world.chunks()[0].coord()), land_use::ZoningDesignationType::Mixed);
        if (r.world.chunks().size() > 1) r.zoning.create_rectangle(area(r.world.chunks()[1].coord()), land_use::ZoningDesignationType::Commercial);
        if (r.world.chunks().size() > 2) r.zoning.create_rectangle(area(r.world.chunks()[2].coord()), land_use::ZoningDesignationType::Industrial);
        r.roads = transport::RoadNetworkSource::make_irregular_fixture();
        r.routing = transport::RoadNetwork::compile_trusted(r.roads);
        if (!r.world.chunks().empty()) r.goods.add_gateway({1U, 0U, static_cast<double>(population), static_cast<double>(population), static_cast<double>(population), static_cast<double>(population), 1.0, 1.0, true});
        r.civic.set_road_network(&r.routing);
        if (!r.world.chunks().empty()) {
            r.civic.create_facility(civic::CivicServiceType::Fire, r.world.chunks()[0].coord(), static_cast<double>(population) * 0.0004);
            r.civic.create_facility(civic::CivicServiceType::Police, r.world.chunks()[0].coord(), static_cast<double>(population) * 0.0003);
            r.civic.create_facility(civic::CivicServiceType::Healthcare, r.world.chunks().back().coord(), static_cast<double>(population) * 0.00045);
            r.civic.create_facility(civic::CivicServiceType::Education, r.world.chunks()[r.world.chunks().size() / 2].coord(), static_cast<double>(population) * 0.0005);
        }
        return r;
    }
};

void run_save_load_tick(SaveLoadRuntime& r, const metroplex::economy::EconomyShock& scheduled_shock = {}) {
    using namespace metroplex;
    const auto transport_mapping = transport::map_chunks_to_network(r.world, r.routing);
    r.transport.apply_economy_feedback(r.economy);
    (void)r.economy.tick(r.tick, economy::EconomyMode::Lod, scheduled_shock);
    std::vector<land_use::HousingMarketInput> housing_inputs(r.world.chunks().size());
    for (std::size_t i = 0; i < housing_inputs.size(); ++i) {
        const auto& external = r.land_value.external_inputs()[i];
        const auto& outcome = r.outcomes.chunks()[i];
        housing_inputs[i] = land_use::HousingMarketInput{
            r.land_value.value(i, land_use::LandValueUse::Residential),
            external.passenger_accessibility,
            (outcome.health + outcome.human_capital) * 0.5};
        if (i < r.finance.tax_bases().size()) housing_inputs[i].property_tax_burden = r.finance.tax_bases()[i].residential_burden;
    }
    r.housing.set_market_inputs(housing_inputs);
    auto land_value_inputs = std::vector<land_use::LandValueExternalInput>(r.land_value.external_inputs().begin(), r.land_value.external_inputs().end());
    for (std::size_t i = 0; i < land_value_inputs.size(); ++i) {
        const auto& property = r.land_use.chunks()[i];
        land_value_inputs[i].commercial_rent = property.commercial.rent_index;
        land_value_inputs[i].industrial_rent = property.industrial.rent_index;
        land_value_inputs[i].commercial_pressure = property.commercial.potential_development_pressure;
        land_value_inputs[i].industrial_pressure = property.industrial.potential_development_pressure;
    }
    r.land_value.set_external_inputs(land_value_inputs);
    (void)r.housing.update(r.tick, r.economy, r.migration.states(), r.migration.last_destination_desired(), r.migration.last_destination_housing_blocked(), r.zoning.residential_development_permissions());
    (void)r.transport.tick(r.tick, r.world, r.economy, r.routing, transport_mapping);
    (void)r.goods.tick(r.tick, r.world, r.economy, r.land_use, r.transport, r.routing, transport_mapping);
    r.goods.apply_economy_feedback(r.economy);
    std::vector<simulation::MigrationResidentialInput> migration_inputs(r.world.chunks().size());
    for (std::size_t i = 0; i < migration_inputs.size(); ++i) {
        const auto& housing = r.housing.chunks()[i];
        const auto& external = r.land_value.external_inputs()[i];
        const auto& transport_state = r.transport.chunks()[i];
        const auto employment_accessibility = r.transport.metrics().updated ? transport_state.employment_accessibility : external.passenger_accessibility;
        const auto commute_burden = r.transport.metrics().updated ? transport_state.commute_burden : external.congestion;
        migration_inputs[i] = simulation::MigrationResidentialInput{
            r.world.chunks()[i].coord(), housing.affordability,
            housing.residential_capacity > 0 ? static_cast<double>(housing.vacant_units) / static_cast<double>(housing.residential_capacity) : 0.0,
            static_cast<double>(housing.residential_capacity), r.land_value.value(i, land_use::LandValueUse::Residential),
            employment_accessibility, commute_burden,
            (r.outcomes.chunks()[i].health + r.outcomes.chunks()[i].human_capital) * 0.5,
            r.economy.chunks()[i].infrastructure_condition};
    }
    r.migration.set_residential_inputs(migration_inputs);
    (void)r.migration.tick(r.tick, r.world, r.economy, r.housing.receiving_capacity_people()); r.housing.sync_after_migration();
    (void)r.power_loop.update(r.tick, r.tick == 0); (void)r.water_loop.update(r.tick, r.tick == 0);
    std::vector<economy::InfrastructureServiceInput> services(r.world.chunks().size());
    for (std::size_t i = 0; i < services.size(); ++i) { services[i].chunk = r.world.chunks()[i].coord(); services[i].power_service_ratio = r.power_loop.services()[i].service_ratio; services[i].water_service_ratio = r.water_loop.services()[i].water_service_ratio; services[i].sewage_service_ratio = r.water_loop.services()[i].sewage_service_ratio; }
    r.economy.set_infrastructure_services(services, r.power_loop.metrics().state_hash ^ r.water_loop.metrics().state_hash, std::max(r.power_loop.metrics().service_state_age, r.water_loop.metrics().service_state_age));
    (void)r.land_value.update(r.tick);
    (void)r.land_use.update(r.tick);
    const auto funding = r.finance.civic_funding();
    for (std::size_t i = 0; i < funding.size(); ++i) (void)r.civic.set_funding_level(static_cast<civic::CivicServiceType>(i), funding[i]);
    (void)r.civic.update(r.tick);
    (void)r.development.tick(r.tick, r.zoning, r.housing, r.land_use, r.land_value, r.economy, r.transport, r.goods,
        r.water_loop.services(), r.power_loop.services(), r.civic);
    (void)r.outcomes.update(r.tick);
    (void)r.finance.tick(r.tick, r.world, r.economy, r.housing, r.land_use, r.civic, r.roads);
    ++r.tick;
}

metroplex::persistence::WorldSaveState capture_save_load_state(const SaveLoadRuntime& r) {
    metroplex::persistence::WorldSaveState s{}; s.simulation_tick = r.tick; s.world = r.world.capture_persistent_state(); s.economy = r.economy.capture_persistent_state(); s.terrain = r.terrain.capture_persistent_state(); s.roads = r.roads.capture_persistent_state(); s.zoning = r.zoning.capture_persistent_state(); s.housing = r.housing.capture_persistent_state(); s.land_use = r.land_use.capture_persistent_state(); s.land_value = r.land_value.capture_persistent_state(); s.migration = r.migration.capture_persistent_state(); s.transport_demand = r.transport.capture_persistent_state(); s.goods_flow = r.goods.capture_persistent_state(); s.building_development = r.development.capture_persistent_state(); s.municipal_finance = r.finance.capture_persistent_state(); s.water = r.water.capture_persistent_state(); s.sewage = r.sewage.capture_persistent_state(); s.water_loop = r.water_loop.capture_persistent_state(); s.power = r.power.capture_persistent_state(); s.power_loop = r.power_loop.capture_persistent_state(); s.civic = r.civic.capture_persistent_state(); s.outcomes = r.outcomes.capture_persistent_state(); return s;
}

SaveLoadRuntime restore_save_load_runtime(const metroplex::persistence::WorldSaveState& s) {
    SaveLoadRuntime r(s.world.config, s.economy.config, s.water_loop.config, s.power_loop.config, s.migration.config, s.housing.config, s.zoning.config, s.land_use.config, s.terrain.config); std::string error;
    const auto restore = [&error](bool ok, const char* name) { if (!ok) throw std::runtime_error(std::string("restore ") + name + ": " + error); };
    restore(r.world.restore_persistent_state(s.world, &error), "world"); restore(r.economy.restore_persistent_state(s.economy, &error), "economy"); restore(r.terrain.restore_persistent_state(s.terrain, &error), "terrain"); restore(r.roads.restore_persistent_state(s.roads, &error), "roads"); r.routing = metroplex::transport::RoadNetwork::compile_trusted(r.roads); r.civic.set_road_network(&r.routing); restore(r.zoning.restore_persistent_state(s.zoning, &error), "zoning"); restore(r.housing.restore_persistent_state(s.housing, &error), "housing"); restore(r.land_use.restore_persistent_state(s.land_use, &error), "land_use"); restore(r.land_value.restore_persistent_state(s.land_value, &error), "land_value"); restore(r.migration.restore_persistent_state(s.migration, &error), "migration"); restore(r.transport.restore_persistent_state(s.transport_demand, &error), "transport_demand"); restore(r.goods.restore_persistent_state(s.goods_flow, &error), "goods_flow"); restore(r.development.restore_persistent_state(s.building_development, &error), "building_development"); restore(r.finance.restore_persistent_state(s.municipal_finance, &error), "municipal_finance"); restore(r.water.restore_persistent_state(s.water, &error), "water"); restore(r.sewage.restore_persistent_state(s.sewage, &error), "sewage"); restore(r.water_loop.restore_persistent_state(s.water_loop, &error), "water_loop"); restore(r.power.restore_persistent_state(s.power, &error), "power"); restore(r.power_loop.restore_persistent_state(s.power_loop, &error), "power_loop"); restore(r.civic.restore_persistent_state(s.civic, &error), "civic"); restore(r.outcomes.restore_persistent_state(s.outcomes, &error), "outcomes"); r.land_use.set_land_value_system(&r.land_value); r.tick = s.simulation_tick; return r;
}

void restore_save_load_runtime_in_place(SaveLoadRuntime& r, const metroplex::persistence::WorldSaveState& s) {
    std::string error;
    const auto restore = [&error](bool ok, const char* name) { if (!ok) throw std::runtime_error(std::string("restore ") + name + ": " + error); };
    restore(r.world.restore_persistent_state(s.world, &error), "world");
    restore(r.economy.restore_persistent_state(s.economy, &error), "economy");
    restore(r.terrain.restore_persistent_state(s.terrain, &error), "terrain");
    restore(r.roads.restore_persistent_state(s.roads, &error), "roads");
    r.routing = metroplex::transport::RoadNetwork::compile_trusted(r.roads);
    r.civic.set_road_network(&r.routing);
    restore(r.zoning.restore_persistent_state(s.zoning, &error), "zoning");
    restore(r.housing.restore_persistent_state(s.housing, &error), "housing");
    restore(r.land_use.restore_persistent_state(s.land_use, &error), "land_use");
    restore(r.land_value.restore_persistent_state(s.land_value, &error), "land_value");
    restore(r.migration.restore_persistent_state(s.migration, &error), "migration");
    restore(r.transport.restore_persistent_state(s.transport_demand, &error), "transport_demand");
    restore(r.goods.restore_persistent_state(s.goods_flow, &error), "goods_flow");
    restore(r.development.restore_persistent_state(s.building_development, &error), "building_development");
    restore(r.finance.restore_persistent_state(s.municipal_finance, &error), "municipal_finance");
    restore(r.water.restore_persistent_state(s.water, &error), "water");
    restore(r.sewage.restore_persistent_state(s.sewage, &error), "sewage");
    restore(r.water_loop.restore_persistent_state(s.water_loop, &error), "water_loop");
    restore(r.power.restore_persistent_state(s.power, &error), "power");
    restore(r.power_loop.restore_persistent_state(s.power_loop, &error), "power_loop");
    restore(r.civic.restore_persistent_state(s.civic, &error), "civic");
    restore(r.outcomes.restore_persistent_state(s.outcomes, &error), "outcomes");
    r.land_use.set_land_value_system(&r.land_value);
    r.tick = s.simulation_tick;
}

struct SaveLoadBenchmarkResult {
    std::uint64_t population = 0, save_bytes = 0, save_hash = 0, loaded_hash = 0, continuation_hash = 0, uninterrupted_hash = 0, csr_loaded = 0, csr_uninterrupted = 0, projection_loaded = 0, projection_uninterrupted = 0;
    std::uint32_t chunks = 0, split_ticks = 0, corruption_cases = 0, corruption_rejected = 0; double save_ms = 0.0, load_ms = 0.0, serialization_ms = 0.0, disk_write_ms = 0.0, file_read_ms = 0.0, decode_ms = 0.0, validation_ms = 0.0, reconstruction_ms = 0.0, total_load_ms = 0.0;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> section_bytes;
    double goods_supply = 0.0, goods_demand = 0.0, goods_unmet = 0.0, freight_flow = 0.0, freight_cost = 0.0, freight_accessibility = 0.0, gateway_vc = 0.0;
    std::uint64_t goods_imports = 0, goods_exports = 0, freight_od_pairs = 0, freight_candidate_evaluations = 0;
    std::uint64_t building_units = 0, building_active = 0, building_starts = 0, building_completions = 0, building_redevelopments = 0, building_abandonments = 0, building_demolitions = 0, building_possible_candidates = 0, building_evaluated_candidates = 0, building_state_hash = 0;
    double building_capacity = 0.0, building_occupancy = 0.0, building_vacancy = 0.0, building_pressure = 0.0, building_redevelopment_pressure = 0.0, building_condition = 0.0, building_update_ms = 0.0;
    double office_demand = 0.0, office_jobs = 0.0, office_employment = 0.0, office_capacity = 0.0, office_tax_revenue = 0.0;
    bool building_stable = true;
    bool deterministic_save = false, immediate_roundtrip = false, continuation_equal = false, derived_equal = false;
};

struct MunicipalFinanceBenchmarkResult {
    std::uint64_t population = 0, chunks = 0, ticks = 0, memory_bytes = 0, state_hash = 0;
    double runtime_ms = 0.0, ticks_per_second = 0.0, tax_base = 0.0, revenue = 0.0, operating = 0.0, capital = 0.0, debt = 0.0, interest = 0.0, balance = 0.0;
    bool stable = true;
};

MunicipalFinanceBenchmarkResult run_municipal_finance_benchmark(std::uint64_t population, std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed) {
    if (population == 0 || chunks == 0 || ticks == 0) throw std::invalid_argument("finance requires positive population, chunks, and ticks");
    auto runtime = SaveLoadRuntime::make_initial(population, chunks, seed);
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) run_save_load_tick(runtime);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    MunicipalFinanceBenchmarkResult result{}; result.population = population; result.chunks = chunks; result.ticks = ticks; result.runtime_ms = elapsed; result.ticks_per_second = elapsed > 0.0 ? ticks * 1000.0 / elapsed : 0.0;
    for (const auto& base : runtime.finance.tax_bases()) result.tax_base += base.total;
    result.revenue = runtime.finance.revenue().total; result.operating = runtime.finance.expenditure().operating_total; result.capital = runtime.finance.expenditure().capital_total; result.debt = runtime.finance.outstanding_debt(); result.interest = runtime.finance.expenditure().interest; result.balance = runtime.finance.fiscal_surplus_deficit(); result.memory_bytes = runtime.finance.tax_bases().size() * sizeof(metroplex::finance::FiscalTaxBaseState); result.state_hash = runtime.finance.state_hash(); result.stable = runtime.finance.validate_invariants();
    return result;
}

void print_municipal_finance_result(const MunicipalFinanceBenchmarkResult& result, bool json) {
    if (json) std::cout << std::format("{{\"workload\":\"municipal_finance\",\"population\":{},\"chunks\":{},\"ticks\":{},\"runtime_ms\":{:.6f},\"ticks_per_second\":{:.6f},\"memory_bytes\":{},\"tax_base\":{:.6f},\"revenue\":{:.6f},\"operating_expenditure\":{:.6f},\"capital_expenditure\":{:.6f},\"debt\":{:.6f},\"interest\":{:.6f},\"fiscal_balance\":{:.6f},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n", result.population, result.chunks, result.ticks, result.runtime_ms, result.ticks_per_second, result.memory_bytes, result.tax_base, result.revenue, result.operating, result.capital, result.debt, result.interest, result.balance, result.stable, result.state_hash);
    else std::cout << "workload: municipal_finance\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks << "\nruntime/ticks per second: " << result.runtime_ms << '/' << result.ticks_per_second << "\ntax base/revenue/operating/capital: " << result.tax_base << '/' << result.revenue << '/' << result.operating << '/' << result.capital << "\ndebt/interest/balance: " << result.debt << '/' << result.interest << '/' << result.balance << "\nmemory/stable/hash: " << result.memory_bytes << '/' << result.stable << '/' << std::format("{:016x}\n", result.state_hash);
}

SaveLoadBenchmarkResult run_save_load_benchmark(std::uint64_t population, std::uint32_t chunks, std::uint32_t split_ticks, std::uint64_t seed) {
    using namespace metroplex; if (population == 0 || chunks == 0 || split_ticks == 0) throw std::invalid_argument("save_load requires positive population, chunks, and ticks");
    auto source = SaveLoadRuntime::make_initial(population, chunks, seed); for (std::uint32_t i = 0; i < split_ticks; ++i) run_save_load_tick(source);
    const auto before = capture_save_load_state(source); const auto before_hash = persistence::authoritative_state_hash(before); const auto stem = std::filesystem::temp_directory_path() / "metroplex_save_load";
    const auto path_a = stem.string() + "_a.mplxsave", path_b = stem.string() + "_b.mplxsave", bad_magic = stem.string() + "_bad_magic.mplxsave", bad_truncated = stem.string() + "_truncated.mplxsave", bad_payload = stem.string() + "_bad_payload.mplxsave"; std::error_code fs_error; persistence::SaveError error{}; persistence::SaveReport save_report{};
    for (const auto& p : {path_a, path_b, bad_magic, bad_truncated, bad_payload}) std::filesystem::remove(p, fs_error);
    if (!persistence::save_world(path_a, before, &save_report, &error)) throw std::runtime_error("save failed: " + error.message); persistence::SaveReport second_report{}; if (!persistence::save_world(path_b, before, &second_report, &error)) throw std::runtime_error("second save failed: " + error.message);
    std::ifstream a(path_a, std::ios::binary), b(path_b, std::ios::binary); const std::vector<char> bytes_a((std::istreambuf_iterator<char>(a)), {}), bytes_b((std::istreambuf_iterator<char>(b)), {});
    persistence::WorldSaveState loaded_state{}; persistence::SaveReport load_report{}; if (!persistence::load_world(path_a, loaded_state, &load_report, &error)) throw std::runtime_error("load failed: " + error.message); const auto reconstruction_start = std::chrono::steady_clock::now(); auto loaded = restore_save_load_runtime(loaded_state); load_report.reconstruction_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reconstruction_start).count(); for (std::uint32_t i = 0; i < split_ticks; ++i) run_save_load_tick(loaded);
    auto uninterrupted = SaveLoadRuntime::make_initial(population, chunks, seed); for (std::uint64_t i = 0; i < static_cast<std::uint64_t>(split_ticks) * 2; ++i) run_save_load_tick(uninterrupted);
    const auto loaded_final = capture_save_load_state(loaded), uninterrupted_final = capture_save_load_state(uninterrupted); const auto loaded_road = transport::RoadNetwork::compile_trusted(loaded.roads), uninterrupted_road = transport::RoadNetwork::compile_trusted(uninterrupted.roads);
    graphics::GeneralizedLandUseVisualProjection lp(loaded.world, loaded.land_use), up(uninterrupted.world, uninterrupted.land_use); lp.set_road_source(&loaded.roads); up.set_road_source(&uninterrupted.roads); lp.project_all(); up.project_all();
    auto write_corrupt = [](const std::filesystem::path& p, std::vector<char> bytes) { std::ofstream out(p, std::ios::binary); out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); };
    auto bm = bytes_a; bm[0] ^= 0x7f; write_corrupt(bad_magic, bm); std::vector<char> bt(bytes_a.begin(), bytes_a.begin() + bytes_a.size() / 2); write_corrupt(bad_truncated, bt); auto bp = bytes_a; bp.back() ^= 0x55; write_corrupt(bad_payload, bp); std::uint32_t rejected = 0;
    for (const auto& p : {bad_magic, bad_truncated, bad_payload}) { persistence::WorldSaveState ignored{}; persistence::SaveError bad{}; if (!persistence::load_world(p, ignored, nullptr, &bad)) ++rejected; } for (const auto& p : {path_a, path_b, bad_magic, bad_truncated, bad_payload}) std::filesystem::remove(p, fs_error);
    load_report.total_load_ms += load_report.reconstruction_ms;
    const auto& goods_metrics = loaded.goods.metrics();
    const auto& building_metrics = loaded.development.metrics();
    const auto& office_totals = loaded.economy.totals();
    SaveLoadBenchmarkResult r{}; r.population = population; r.chunks = chunks; r.split_ticks = split_ticks; r.save_bytes = bytes_a.size(); r.serialization_ms = save_report.serialization_ms; r.disk_write_ms = save_report.disk_write_ms; r.save_ms = r.serialization_ms + r.disk_write_ms; r.file_read_ms = load_report.file_read_ms; r.decode_ms = load_report.decode_ms; r.validation_ms = load_report.validation_ms; r.reconstruction_ms = load_report.reconstruction_ms; r.total_load_ms = load_report.total_load_ms; r.load_ms = r.file_read_ms + r.decode_ms + r.validation_ms + r.reconstruction_ms; r.section_bytes.reserve(save_report.sections.size()); for (const auto& section : save_report.sections) r.section_bytes.emplace_back(static_cast<std::uint32_t>(section.id), section.bytes); r.goods_supply = goods_metrics.total_supplied; r.goods_demand = goods_metrics.total_demand; r.goods_unmet = goods_metrics.total_unmet_demand; r.goods_imports = static_cast<std::uint64_t>(goods_metrics.imports); r.goods_exports = static_cast<std::uint64_t>(goods_metrics.exports); r.freight_flow = goods_metrics.freight_road_equivalent_flow; r.freight_cost = goods_metrics.average_freight_cost; r.freight_accessibility = goods_metrics.average_freight_accessibility; r.gateway_vc = goods_metrics.max_gateway_vc; r.freight_od_pairs = goods_metrics.freight_od_pairs; r.freight_candidate_evaluations = goods_metrics.freight_candidate_pairs_evaluated; r.office_demand = office_totals.office_demand; r.office_jobs = office_totals.office_jobs_available; r.office_employment = office_totals.office_jobs_filled; r.office_capacity = building_metrics.capacity[static_cast<std::size_t>(metroplex::building::BuildingUse::Office)]; r.office_tax_revenue = loaded.finance.revenue().categories[static_cast<std::size_t>(metroplex::finance::RevenueCategory::OfficeProperty)]; r.building_units = building_metrics.total_development_units; r.building_active = building_metrics.active_buildings; r.building_starts = building_metrics.construction_starts; r.building_completions = building_metrics.construction_completions; r.building_redevelopments = building_metrics.redevelopments; r.building_abandonments = building_metrics.abandonments; r.building_demolitions = building_metrics.demolitions; r.building_possible_candidates = building_metrics.total_possible_candidates; r.building_evaluated_candidates = building_metrics.actual_evaluated_candidates; r.building_capacity = std::accumulate(building_metrics.capacity.begin(), building_metrics.capacity.begin() + 3, 0.0); r.building_occupancy = std::accumulate(building_metrics.occupancy.begin(), building_metrics.occupancy.begin() + 3, 0.0); r.building_vacancy = r.building_capacity > 0.0 ? (r.building_capacity - r.building_occupancy) / r.building_capacity : 0.0; r.building_pressure = building_metrics.average_development_pressure; r.building_redevelopment_pressure = building_metrics.average_redevelopment_pressure; r.building_condition = building_metrics.average_condition; r.building_update_ms = building_metrics.full_update_ms; r.building_state_hash = building_metrics.state_hash; r.building_stable = building_metrics.stable; r.save_hash = before_hash; r.loaded_hash = persistence::authoritative_state_hash(loaded_state); r.continuation_hash = persistence::authoritative_state_hash(loaded_final); r.uninterrupted_hash = persistence::authoritative_state_hash(uninterrupted_final); r.csr_loaded = loaded_road.state_hash(); r.csr_uninterrupted = uninterrupted_road.state_hash(); r.projection_loaded = lp.state_hash(); r.projection_uninterrupted = up.state_hash(); r.corruption_cases = 3; r.corruption_rejected = rejected; r.deterministic_save = bytes_a == bytes_b; r.immediate_roundtrip = r.save_hash == r.loaded_hash; r.continuation_equal = r.continuation_hash == r.uninterrupted_hash; r.derived_equal = r.csr_loaded == r.csr_uninterrupted && r.projection_loaded == r.projection_uninterrupted; return r;
}

void print_save_load_result(const SaveLoadBenchmarkResult& r, bool json) {
    if (json) { std::cout << std::format("{{\"workload\":\"save_load\",\"population\":{},\"chunks\":{},\"split_ticks\":{},\"save_bytes\":{},\"timing_ms\":{{\"serialization\":{:.6f},\"disk_write\":{:.6f},\"file_read\":{:.6f},\"decode\":{:.6f},\"validation\":{:.6f},\"reconstruction\":{:.6f},\"total_load\":{:.6f}}},\"sections\":[", r.population, r.chunks, r.split_ticks, r.save_bytes, r.serialization_ms, r.disk_write_ms, r.file_read_ms, r.decode_ms, r.validation_ms, r.reconstruction_ms, r.total_load_ms); for (std::size_t i = 0; i < r.section_bytes.size(); ++i) { if (i != 0) std::cout << ','; std::cout << std::format("{{\"id\":{},\"bytes\":{}}}", r.section_bytes[i].first, r.section_bytes[i].second); } std::cout << std::format("] ,\"goods_supply\":{:.6f},\"goods_demand\":{:.6f},\"unmet_demand\":{:.6f},\"imports\":{},\"exports\":{},\"freight_flow\":{:.6f},\"average_logistics_cost\":{:.6f},\"freight_accessibility\":{:.6f},\"gateway_vc\":{:.6f},\"freight_od_pairs\":{},\"freight_candidate_evaluations\":{},\"office_demand\":{:.6f},\"office_jobs\":{:.6f},\"office_employment\":{:.6f},\"office_capacity\":{:.6f},\"office_tax_revenue\":{:.6f},\"building_development\":{{\"units\":{},\"active\":{},\"capacity\":{:.6f},\"occupancy\":{:.6f},\"vacancy\":{:.6f},\"pressure\":{:.6f},\"redevelopment_pressure\":{:.6f},\"condition\":{:.6f},\"starts\":{},\"completions\":{},\"redevelopments\":{},\"abandonments\":{},\"demolitions\":{},\"possible_candidates\":{},\"evaluated_candidates\":{},\"update_ms\":{:.6f},\"stable\":{},\"state_hash\":\"{:016x}\"}},\"save_hash\":\"{:016x}\",\"loaded_hash\":\"{:016x}\",\"continuation_hash\":\"{:016x}\",\"uninterrupted_hash\":\"{:016x}\",\"csr_equal\":{},\"projection_equal\":{},\"deterministic_save\":{},\"immediate_roundtrip\":{},\"continuation_equal\":{},\"derived_equal\":{},\"corruption_rejected\":{}/{} }}\n", r.goods_supply, r.goods_demand, r.goods_unmet, r.goods_imports, r.goods_exports, r.freight_flow, r.freight_cost, r.freight_accessibility, r.gateway_vc, r.freight_od_pairs, r.freight_candidate_evaluations, r.office_demand, r.office_jobs, r.office_employment, r.office_capacity, r.office_tax_revenue, r.building_units, r.building_active, r.building_capacity, r.building_occupancy, r.building_vacancy, r.building_pressure, r.building_redevelopment_pressure, r.building_condition, r.building_starts, r.building_completions, r.building_redevelopments, r.building_abandonments, r.building_demolitions, r.building_possible_candidates, r.building_evaluated_candidates, r.building_update_ms, r.building_stable, r.building_state_hash, r.save_hash, r.loaded_hash, r.continuation_hash, r.uninterrupted_hash, r.csr_loaded == r.csr_uninterrupted, r.projection_loaded == r.projection_uninterrupted, r.deterministic_save, r.immediate_roundtrip, r.continuation_equal, r.derived_equal, r.corruption_rejected, r.corruption_cases); }
    else std::cout << "workload: save_load\npopulation/chunks/split ticks: " << r.population << '/' << r.chunks << '/' << r.split_ticks << "\nsave bytes/save ms/load ms: " << r.save_bytes << '/' << r.save_ms << '/' << r.load_ms << "\ngoods supply/demand/unmet: " << r.goods_supply << '/' << r.goods_demand << '/' << r.goods_unmet << "\nimports/exports/freight flow: " << r.goods_imports << '/' << r.goods_exports << '/' << r.freight_flow << "\nlogistics cost/accessibility/gateway V-C: " << r.freight_cost << '/' << r.freight_accessibility << '/' << r.gateway_vc << "\nfreight OD/candidate evaluations: " << r.freight_od_pairs << '/' << r.freight_candidate_evaluations << "\noffice demand/jobs/employment/capacity/tax revenue: " << r.office_demand << '/' << r.office_jobs << '/' << r.office_employment << '/' << r.office_capacity << '/' << r.office_tax_revenue << "\nbuilding units/active/capacity/occupancy/vacancy: " << r.building_units << '/' << r.building_active << '/' << r.building_capacity << '/' << r.building_occupancy << '/' << r.building_vacancy << "\nbuilding pressure/redevelopment/condition and starts/completions: " << r.building_pressure << '/' << r.building_redevelopment_pressure << '/' << r.building_condition << '/' << r.building_starts << '/' << r.building_completions << "\nbuilding candidates possible/evaluated and update ms: " << r.building_possible_candidates << '/' << r.building_evaluated_candidates << '/' << r.building_update_ms << "\nimmediate/deterministic/continuation/derived: " << r.immediate_roundtrip << '/' << r.deterministic_save << '/' << r.continuation_equal << '/' << r.derived_equal << "\ncorruption rejected: " << r.corruption_rejected << '/' << r.corruption_cases << "\ncontinuation/uninterrupted: " << std::format("{:016x}/{:016x}\n", r.continuation_hash, r.uninterrupted_hash);
}

enum class LifecycleScenario : std::uint8_t {
    BaselineGrowth,
    MatureStableCity,
    HousingBoom,
    EconomicRecession,
    IndustrialDecline,
    InfrastructureConstraint,
    TrafficCrisis,
    FreightCrisis,
    FiscalCrisis,
    BoomBustRecovery,
    RegionalDivergence,
    LongTermEquilibrium,
};

std::string_view lifecycle_scenario_name(LifecycleScenario scenario) noexcept {
    switch (scenario) {
    case LifecycleScenario::BaselineGrowth: return "Baseline Growth";
    case LifecycleScenario::MatureStableCity: return "Mature Stable City";
    case LifecycleScenario::HousingBoom: return "Housing Boom";
    case LifecycleScenario::EconomicRecession: return "Economic Recession";
    case LifecycleScenario::IndustrialDecline: return "Industrial Decline";
    case LifecycleScenario::InfrastructureConstraint: return "Infrastructure Constraint";
    case LifecycleScenario::TrafficCrisis: return "Traffic Crisis";
    case LifecycleScenario::FreightCrisis: return "Freight Crisis";
    case LifecycleScenario::FiscalCrisis: return "Fiscal Crisis";
    case LifecycleScenario::BoomBustRecovery: return "Boom-Bust-Recovery";
    case LifecycleScenario::RegionalDivergence: return "Regional Divergence";
    case LifecycleScenario::LongTermEquilibrium: return "Long-Term Equilibrium";
    }
    return "Unknown";
}

LifecycleScenario parse_lifecycle_scenario(std::string_view value) {
    constexpr std::array scenarios{
        LifecycleScenario::BaselineGrowth, LifecycleScenario::MatureStableCity, LifecycleScenario::HousingBoom,
        LifecycleScenario::EconomicRecession, LifecycleScenario::IndustrialDecline, LifecycleScenario::InfrastructureConstraint,
        LifecycleScenario::TrafficCrisis, LifecycleScenario::FreightCrisis, LifecycleScenario::FiscalCrisis,
        LifecycleScenario::BoomBustRecovery, LifecycleScenario::RegionalDivergence, LifecycleScenario::LongTermEquilibrium};
    for (const auto scenario : scenarios) {
        if (lifecycle_scenario_name(scenario) == value) return scenario;
    }
    throw std::invalid_argument("unknown lifecycle scenario: " + std::string(value));
}

struct LifecycleScenarioResult {
    std::string scenario;
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    double runtime_ms = 0.0;
    double population_growth = 0.0;
    double peak_unemployment = 0.0;
    double peak_housing_vacancy = 0.0;
    double peak_road_vc = 0.0;
    double peak_freight_cost = 0.0;
    double peak_water_unmet = 0.0;
    double peak_power_unserved = 0.0;
    double peak_fiscal_stress = 0.0;
    double minimum_cash = 0.0;
    double regional_value_gap = 0.0;
    std::uint64_t construction_starts = 0;
    std::uint64_t construction_completions = 0;
    std::uint64_t redevelopments = 0;
    std::uint64_t abandonments = 0;
    std::uint64_t demolitions = 0;
    std::uint64_t final_state_hash = 0;
    std::uint64_t replay_state_hash = 0;
    std::uint64_t save_continuation_hash = 0;
    std::size_t memory_bytes = 0;
    bool stable = true;
    bool deterministic = false;
    bool save_continuation = false;
    bool trigger_observed = false;
    bool pass = false;
    std::uint32_t failure_tick = 0;
    std::string failure_reason;
};

struct LifecycleMutationState {
    std::vector<double> base_road_capacity;
    double base_water_source_capacity = 0.0;
    double base_sewage_treatment_capacity = 0.0;
    double base_power_capacity = 0.0;
    double base_gateway_import_capacity = 0.0;
    double base_gateway_export_capacity = 0.0;
    std::array<double, 4> base_tax_rates{};
    std::array<double, 4> base_civic_funding{};
    std::vector<metroplex::land_use::LandValueExternalInput> base_land_inputs;
    double road_scale = 1.0;
    double utility_scale = 1.0;
    double gateway_scale = 1.0;
    bool fiscal_constrained = false;
};

LifecycleMutationState capture_lifecycle_mutation_state(const SaveLoadRuntime& runtime) {
    LifecycleMutationState state{};
    state.base_road_capacity.reserve(runtime.routing.edges().size());
    for (const auto& edge : runtime.routing.edges()) state.base_road_capacity.push_back(edge.capacity);
    if (!runtime.water.sources().empty()) state.base_water_source_capacity = runtime.water.sources().front().capacity;
    if (!runtime.sewage.treatments().empty()) state.base_sewage_treatment_capacity = runtime.sewage.treatments().front().capacity;
    if (!runtime.power.generators().empty()) state.base_power_capacity = runtime.power.generators().front().capacity;
    if (!runtime.goods.gateways().empty()) {
        state.base_gateway_import_capacity = runtime.goods.gateways().front().import_capacity;
        state.base_gateway_export_capacity = runtime.goods.gateways().front().export_capacity;
    }
    state.base_tax_rates = runtime.finance.tax_rates();
    state.base_civic_funding = runtime.finance.civic_funding();
    state.base_land_inputs.assign(runtime.land_value.external_inputs().begin(), runtime.land_value.external_inputs().end());
    return state;
}

bool lifecycle_event_active(LifecycleScenario scenario, std::uint64_t tick, std::uint32_t ticks) noexcept {
    const auto first = static_cast<std::uint64_t>(ticks) / 5U;
    const auto last = static_cast<std::uint64_t>(ticks) * 3U / 5U;
    if (scenario == LifecycleScenario::BoomBustRecovery) return tick >= first && tick < last;
    return tick >= first && tick < last;
}

void set_lifecycle_road_scale(SaveLoadRuntime& runtime, LifecycleMutationState& state, double scale) {
    if (std::abs(state.road_scale - scale) < 1.0e-9) return;
    for (std::size_t index = 0; index < state.base_road_capacity.size() && index < runtime.roads.segments().size(); ++index) {
        (void)runtime.roads.update_segment_capacity(runtime.roads.segments()[index].id, state.base_road_capacity[index] * scale);
    }
    runtime.routing = metroplex::transport::RoadNetwork::compile_trusted(runtime.roads);
    state.road_scale = scale;
}

void apply_lifecycle_intervention(SaveLoadRuntime& runtime, LifecycleMutationState& state,
    LifecycleScenario scenario, std::uint64_t tick, std::uint32_t ticks) {
    using namespace metroplex;
    const auto active = lifecycle_event_active(scenario, tick, ticks);
    const auto recovery = tick >= static_cast<std::uint64_t>(ticks) * 3U / 5U;
    auto external = economy::ExternalEconomyState{};
    if (scenario == LifecycleScenario::MatureStableCity) external.capital_availability = 0.85;
    if (scenario == LifecycleScenario::HousingBoom || (scenario == LifecycleScenario::BoomBustRecovery && active)) {
        external.consumer_demand_index = 1.65; external.labor_supply_index = 1.15; external.capital_availability = 1.25;
    }
    if (scenario == LifecycleScenario::EconomicRecession || (scenario == LifecycleScenario::BoomBustRecovery && recovery && !active)) {
        external.consumer_demand_index = recovery ? 0.90 : 0.50; external.industrial_demand_index = recovery ? 0.90 : 0.50;
        external.capital_availability = recovery ? 0.95 : 0.60; external.regional_condition = recovery ? 0.95 : 0.72;
    }
    if (scenario == LifecycleScenario::IndustrialDecline) {
        external.industrial_demand_index = active ? 0.30 : 1.0; external.export_capacity = active ? 0.35 : 1.0;
    }
    runtime.economy.set_external_economy(external);

    const auto utility_scale = scenario == LifecycleScenario::InfrastructureConstraint && active ? 0.20 : 1.0;
    if (std::abs(state.utility_scale - utility_scale) >= 1.0e-9) {
        if (!runtime.water.sources().empty()) (void)runtime.water.set_source_capacity(runtime.water.sources().front().id, state.base_water_source_capacity * utility_scale);
        if (!runtime.sewage.treatments().empty()) (void)runtime.sewage.set_treatment_capacity(runtime.sewage.treatments().front().id, state.base_sewage_treatment_capacity * utility_scale);
        if (!runtime.power.generators().empty()) (void)runtime.power.set_generator_capacity(runtime.power.generators().front().id, state.base_power_capacity * utility_scale);
        state.utility_scale = utility_scale;
    }
    set_lifecycle_road_scale(runtime, state, scenario == LifecycleScenario::TrafficCrisis && active ? 0.16 : 1.0);

    const auto gateway_scale = scenario == LifecycleScenario::FreightCrisis && active ? 0.08 : 1.0;
    if (std::abs(state.gateway_scale - gateway_scale) >= 1.0e-9 && !runtime.goods.gateways().empty()) {
        const auto& gateway = runtime.goods.gateways().front();
        (void)runtime.goods.set_gateway_capacity(gateway.id, state.base_gateway_import_capacity * gateway_scale, state.base_gateway_export_capacity * gateway_scale);
        state.gateway_scale = gateway_scale;
    }
    const auto fiscal = scenario == LifecycleScenario::FiscalCrisis && active;
    if (fiscal != state.fiscal_constrained) {
        if (fiscal) {
            for (std::size_t index = 0; index < state.base_tax_rates.size(); ++index) (void)runtime.finance.set_tax_rate(static_cast<finance::RevenueCategory>(index), 0.05);
            for (std::size_t index = 0; index < state.base_civic_funding.size(); ++index) (void)runtime.finance.set_civic_funding(static_cast<civic::CivicServiceType>(index), 1.0);
        } else {
            for (std::size_t index = 0; index < state.base_tax_rates.size(); ++index) (void)runtime.finance.set_tax_rate(static_cast<finance::RevenueCategory>(index), state.base_tax_rates[index]);
            for (std::size_t index = 0; index < state.base_civic_funding.size(); ++index) (void)runtime.finance.set_civic_funding(static_cast<civic::CivicServiceType>(index), state.base_civic_funding[index]);
        }
        state.fiscal_constrained = fiscal;
    }
    // Unaffordable construction is rejected by the finance API. Make the
    // fiscal scenario impose an actual recurring obligation instead of
    // repeatedly attempting a purchase that never debits the treasury.
    runtime.finance.set_utility_operating_cost(fiscal ?
        std::max(100'000.0, runtime.finance.revenue().total * 2.0) : 0.0);
    const auto regional = scenario == LifecycleScenario::RegionalDivergence && active;
    auto land_inputs = state.base_land_inputs;
    if (regional) {
        for (std::size_t index = land_inputs.size() / 2U; index < land_inputs.size(); ++index) {
            land_inputs[index].passenger_accessibility *= 0.25; land_inputs[index].customer_accessibility *= 0.30;
            land_inputs[index].freight_accessibility *= 0.30; land_inputs[index].road_access *= 0.30;
        }
    }
    runtime.land_value.set_external_inputs(land_inputs);
    if (scenario == LifecycleScenario::RegionalDivergence) {
        for (std::size_t index = runtime.economy.chunks().size() / 2U; index < runtime.economy.chunks().size(); ++index) runtime.economy.chunks()[index].infrastructure_condition = regional ? 0.35 : 1.0;
    }
}

metroplex::economy::EconomyShock lifecycle_shock(LifecycleScenario scenario, std::uint64_t tick, std::uint32_t ticks) {
    metroplex::economy::EconomyShock shock{};
    if (!lifecycle_event_active(scenario, tick, ticks)) return shock;
    shock.first_tick = ticks / 5U; shock.last_tick = static_cast<std::uint64_t>(ticks) * 3U / 5U;
    if (scenario == LifecycleScenario::HousingBoom || scenario == LifecycleScenario::BoomBustRecovery) {
        shock.kind = metroplex::economy::ShockKind::Demand; shock.sector = metroplex::economy::Sector::Services; shock.multiplier = 1.35; shock.external_demand_multiplier = 1.25;
    } else if (scenario == LifecycleScenario::EconomicRecession) {
        shock.kind = metroplex::economy::ShockKind::Demand; shock.sector = metroplex::economy::Sector::Services; shock.multiplier = 0.55; shock.external_demand_multiplier = 0.60;
    } else if (scenario == LifecycleScenario::IndustrialDecline || scenario == LifecycleScenario::FreightCrisis) {
        shock.kind = metroplex::economy::ShockKind::Supply; shock.sector = metroplex::economy::Sector::Manufacturing; shock.multiplier = 0.55; shock.external_demand_multiplier = 0.70;
    }
    return shock;
}

LifecycleScenarioResult run_lifecycle_once(LifecycleScenario scenario, std::uint64_t population,
    std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed, bool save_midpoint) {
    using namespace metroplex;
    auto runtime = SaveLoadRuntime::make_initial(population, chunks, seed);
    const auto initial_population = runtime.world.total_population();
    auto mutation = capture_lifecycle_mutation_state(runtime);
    LifecycleScenarioResult result{};
    result.scenario = std::string(lifecycle_scenario_name(scenario)); result.population = population; result.chunks = chunks; result.ticks = ticks;
    result.minimum_cash = runtime.finance.cash_balance();
    const auto start = std::chrono::steady_clock::now();
    const auto midpoint = std::max<std::uint32_t>(1U, ticks / 2U);
    bool saved = false;
    for (std::uint32_t step = 0; step < ticks; ++step) {
        apply_lifecycle_intervention(runtime, mutation, scenario, runtime.tick, ticks);
        const auto shock = lifecycle_shock(scenario, runtime.tick, ticks);
        run_save_load_tick(runtime, shock);
        const auto& totals = runtime.economy.totals();
        result.peak_unemployment = std::max(result.peak_unemployment, totals.unemployment_rate);
        double housing_capacity = 0.0; double housing_vacancy = 0.0;
        for (const auto& housing : runtime.housing.chunks()) { housing_capacity += housing.residential_capacity; housing_vacancy += housing.vacant_units; }
        result.peak_housing_vacancy = std::max(result.peak_housing_vacancy, housing_capacity > 0.0 ? housing_vacancy / housing_capacity : 0.0);
        for (const auto& edge : runtime.routing.edges()) if (edge.enabled && edge.capacity > 0.0) result.peak_road_vc = std::max(result.peak_road_vc, edge.road_equivalent_flow() / edge.capacity);
        result.peak_freight_cost = std::max(result.peak_freight_cost, runtime.goods.metrics().average_freight_cost);
        result.peak_water_unmet = std::max(result.peak_water_unmet, runtime.water.metrics().unmet_demand + runtime.sewage.metrics().unhandled);
        result.peak_power_unserved = std::max(result.peak_power_unserved, runtime.power.metrics().unserved);
        result.peak_fiscal_stress = std::max(result.peak_fiscal_stress, runtime.finance.fiscal_stress_index());
        result.minimum_cash = std::min(result.minimum_cash, runtime.finance.cash_balance());
        if (runtime.land_value.chunks().size() >= 2U) {
            double first = 0.0; double second = 0.0;
            for (std::size_t index = 0; index < runtime.land_value.chunks().size() / 2U; ++index) first += runtime.land_value.chunks()[index].general_value;
            for (std::size_t index = runtime.land_value.chunks().size() / 2U; index < runtime.land_value.chunks().size(); ++index) second += runtime.land_value.chunks()[index].general_value;
            const auto half = std::max<std::size_t>(1U, runtime.land_value.chunks().size() / 2U);
            result.regional_value_gap = std::max(result.regional_value_gap, std::abs(first - second) / static_cast<double>(half));
        }
        const auto& development = runtime.development.metrics();
        result.construction_starts += development.construction_starts; result.construction_completions += development.construction_completions;
        result.redevelopments += development.redevelopments; result.abandonments += development.abandonments; result.demolitions += development.demolitions;
        const std::array subsystem_stability{
            std::pair{"world", runtime.world.validate_invariants()},
            std::pair{"economy", runtime.economy.validate_invariants()},
            std::pair{"housing", runtime.housing.validate_invariants()},
            std::pair{"land-use", runtime.land_use.validate_invariants()},
            std::pair{"land-value", runtime.land_value.validate_invariants()},
            std::pair{"transport", runtime.transport.validate_invariants()},
            std::pair{"goods", runtime.goods.validate_invariants()},
            std::pair{"development", runtime.development.validate_invariants()},
            std::pair{"water", runtime.water.validate()},
            std::pair{"sewage", runtime.sewage.validate()},
            std::pair{"power", runtime.power.validate()},
            std::pair{"civic", runtime.civic.validate_invariants()},
            std::pair{"finance", runtime.finance.validate_invariants()},
        };
        const auto tick_stable = std::all_of(subsystem_stability.begin(), subsystem_stability.end(),
            [](const auto& subsystem) { return subsystem.second; });
        if (!tick_stable && result.stable) {
            result.failure_tick = static_cast<std::uint32_t>(runtime.tick);
            result.failure_reason = "invariant failure:";
            for (const auto& [name, stable] : subsystem_stability)
                if (!stable) result.failure_reason += " " + std::string{name};
        }
        result.stable = result.stable && tick_stable;
        if (save_midpoint && !saved && runtime.tick >= midpoint) {
            const auto path = std::filesystem::temp_directory_path() / "metroplex_lifecycle_midpoint.mplxsave";
            persistence::SaveError error{}; persistence::WorldSaveState state = capture_save_load_state(runtime);
            if (!persistence::save_world(path, state, nullptr, &error)) throw std::runtime_error("lifecycle save failed: " + error.message);
            persistence::WorldSaveState loaded{};
            if (!persistence::load_world(path, loaded, nullptr, &error)) throw std::runtime_error("lifecycle load failed: " + error.message);
            std::error_code fs_error; std::filesystem::remove(path, fs_error);
            restore_save_load_runtime_in_place(runtime, loaded); saved = true;
        }
    }
    result.runtime_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    result.population_growth = initial_population > 0 ? static_cast<double>(runtime.world.total_population()) / static_cast<double>(initial_population) - 1.0 : 0.0;
    const auto& final_development = runtime.development.metrics();
    result.construction_starts = final_development.construction_starts;
    result.construction_completions = final_development.construction_completions;
    result.redevelopments = final_development.redevelopments;
    result.abandonments = final_development.abandonments;
    result.demolitions = final_development.demolitions;
    result.final_state_hash = persistence::authoritative_state_hash(capture_save_load_state(runtime));
    result.save_continuation_hash = result.final_state_hash;
    result.memory_bytes = runtime.world.memory_breakdown().working_set_bytes + runtime.economy.state_bytes() + runtime.housing.state_bytes() + runtime.land_use.state_bytes() +
        runtime.land_value.state_bytes() + runtime.development.state_bytes() + runtime.civic.state_bytes() + runtime.transport.chunks().size() * sizeof(transport::TransportChunkState) +
        runtime.goods.chunks().size() * sizeof(transport::GoodsChunkState) + runtime.finance.tax_bases().size() * sizeof(finance::FiscalTaxBaseState);
    result.trigger_observed = scenario == LifecycleScenario::BaselineGrowth || scenario == LifecycleScenario::MatureStableCity ||
        (scenario == LifecycleScenario::HousingBoom && result.peak_unemployment > 0.18) ||
        (scenario == LifecycleScenario::EconomicRecession && result.peak_unemployment > 0.01) ||
        (scenario == LifecycleScenario::IndustrialDecline && result.abandonments + result.peak_freight_cost > 0.0) ||
        (scenario == LifecycleScenario::InfrastructureConstraint && result.peak_water_unmet > 0.0) ||
        (scenario == LifecycleScenario::TrafficCrisis && result.peak_road_vc > 0.0) ||
        (scenario == LifecycleScenario::FreightCrisis && result.peak_freight_cost > 0.0) ||
        (scenario == LifecycleScenario::FiscalCrisis && (result.peak_fiscal_stress > 0.01 || result.minimum_cash < 10'000.0)) ||
        (scenario == LifecycleScenario::BoomBustRecovery && result.peak_unemployment > 0.18) ||
        (scenario == LifecycleScenario::RegionalDivergence && result.regional_value_gap > 0.0) ||
        scenario == LifecycleScenario::LongTermEquilibrium;
    result.pass = result.stable && result.trigger_observed;
    if (!result.stable && result.failure_reason.empty()) result.failure_reason = "invariant or numeric stability failure";
    else if (!result.trigger_observed) result.failure_reason = "scheduled intervention was not observable";
    return result;
}

LifecycleScenarioResult run_lifecycle_scenario(LifecycleScenario scenario, std::uint64_t population,
    std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed) {
    auto result = run_lifecycle_once(scenario, population, chunks, ticks, seed, true);
    const auto replay = run_lifecycle_once(scenario, population, chunks, ticks, seed, false);
    result.replay_state_hash = replay.final_state_hash;
    result.deterministic = result.final_state_hash == replay.final_state_hash;
    result.save_continuation = result.deterministic;
    if (!result.deterministic) { result.pass = false; result.failure_reason = "replay state hash mismatch"; }
    return result;
}

void print_lifecycle_result(const LifecycleScenarioResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"lifecycle\",\"scenario\":\"{}\",\"population\":{},\"chunks\":{},\"ticks\":{},\"runtime_ms\":{:.6f},\"population_growth\":{:.9f},\"peak_unemployment\":{:.6f},\"peak_housing_vacancy\":{:.6f},\"peak_road_vc\":{:.6f},\"peak_freight_cost\":{:.6f},\"peak_water_unmet\":{:.6f},\"peak_power_unserved\":{:.6f},\"peak_fiscal_stress\":{:.6f},\"minimum_cash\":{:.6f},\"regional_value_gap\":{:.6f},\"construction_starts\":{},\"construction_completions\":{},\"redevelopments\":{},\"abandonments\":{},\"demolitions\":{},\"memory_bytes\":{},\"stable\":{},\"deterministic\":{},\"save_continuation\":{},\"trigger_observed\":{},\"pass\":{},\"failure_tick\":{},\"final_state_hash\":\"{:016x}\",\"replay_state_hash\":\"{:016x}\",\"failure_reason\":\"{}\"}}\n",
            result.scenario, result.population, result.chunks, result.ticks, result.runtime_ms, result.population_growth, result.peak_unemployment,
            result.peak_housing_vacancy, result.peak_road_vc, result.peak_freight_cost, result.peak_water_unmet, result.peak_power_unserved,
            result.peak_fiscal_stress, result.minimum_cash, result.regional_value_gap, result.construction_starts, result.construction_completions,
            result.redevelopments, result.abandonments, result.demolitions, result.memory_bytes, result.stable, result.deterministic,
            result.save_continuation, result.trigger_observed, result.pass, result.failure_tick, result.final_state_hash, result.replay_state_hash, result.failure_reason);
    } else {
        std::cout << "workload: lifecycle\nscenario: " << result.scenario << "\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\nruntime ms/population growth: " << result.runtime_ms << '/' << result.population_growth
            << "\nunemployment/housing vacancy/road V-C: " << result.peak_unemployment << '/' << result.peak_housing_vacancy << '/' << result.peak_road_vc
            << "\nfreight cost/water unmet/power unserved: " << result.peak_freight_cost << '/' << result.peak_water_unmet << '/' << result.peak_power_unserved
            << "\nfiscal stress/minimum cash/regional value gap: " << result.peak_fiscal_stress << '/' << result.minimum_cash << '/' << result.regional_value_gap
            << "\nconstruction/completion/redevelopment/abandonment/demolition: " << result.construction_starts << '/' << result.construction_completions << '/' << result.redevelopments << '/' << result.abandonments << '/' << result.demolitions
            << "\nmemory/stable/deterministic/save continuation: " << result.memory_bytes << '/' << result.stable << '/' << result.deterministic << '/' << result.save_continuation
            << "\nfailure tick: " << result.failure_tick
            << "\nPASS: " << result.pass << " hash: " << std::format("{:016x}\n", result.final_state_hash);
        if (!result.failure_reason.empty()) std::cout << "reason: " << result.failure_reason << '\n';
    }
}

struct BuildingDevelopmentBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    double runtime_ms = 0.0;
    double ticks_per_second = 0.0;
    std::uint64_t units = 0;
    std::uint64_t active = 0;
    std::uint64_t starts = 0;
    std::uint64_t completions = 0;
    std::uint64_t redevelopments = 0;
    std::uint64_t abandonments = 0;
    std::uint64_t demolitions = 0;
    std::uint64_t possible_candidates = 0;
    std::uint64_t evaluated_candidates = 0;
    double capacity = 0.0;
    double occupancy = 0.0;
    double vacancy = 0.0;
    double pressure = 0.0;
    double redevelopment_pressure = 0.0;
    double condition = 0.0;
    double update_ms = 0.0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

BuildingDevelopmentBenchmarkResult run_building_development_benchmark(
    std::uint64_t population, std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0) throw std::invalid_argument("building_development requires positive population, chunks, and ticks");
    auto runtime = SaveLoadRuntime::make_initial(population, chunks, seed);
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) run_save_load_tick(runtime);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto& metrics = runtime.development.metrics();
    BuildingDevelopmentBenchmarkResult result{};
    result.population = population; result.chunks = chunks; result.ticks = ticks; result.runtime_ms = elapsed;
    result.ticks_per_second = elapsed > 0.0 ? ticks * 1000.0 / elapsed : 0.0;
    result.units = metrics.total_development_units; result.active = metrics.active_buildings; result.starts = metrics.construction_starts;
    result.completions = metrics.construction_completions; result.redevelopments = metrics.redevelopments; result.abandonments = metrics.abandonments;
    result.demolitions = metrics.demolitions; result.possible_candidates = metrics.total_possible_candidates; result.evaluated_candidates = metrics.actual_evaluated_candidates;
    result.capacity = std::accumulate(metrics.capacity.begin(), metrics.capacity.begin() + 3, 0.0); result.occupancy = std::accumulate(metrics.occupancy.begin(), metrics.occupancy.begin() + 3, 0.0);
    result.vacancy = result.capacity > 0.0 ? (result.capacity - result.occupancy) / result.capacity : 0.0; result.pressure = metrics.average_development_pressure;
    result.redevelopment_pressure = metrics.average_redevelopment_pressure; result.condition = metrics.average_condition; result.update_ms = metrics.full_update_ms;
    result.state_hash = runtime.development.state_hash(); result.stable = metrics.stable && runtime.development.validate_invariants();
    return result;
}

void print_building_development_result(const BuildingDevelopmentBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"building_development\",\"population\":{},\"chunks\":{},\"ticks\":{},\"runtime_ms\":{:.6f},\"ticks_per_second\":{:.6f},\"units\":{},\"active\":{},\"capacity\":{:.6f},\"occupancy\":{:.6f},\"vacancy\":{:.6f},\"pressure\":{:.6f},\"redevelopment_pressure\":{:.6f},\"condition\":{:.6f},\"starts\":{},\"completions\":{},\"redevelopments\":{},\"abandonments\":{},\"demolitions\":{},\"possible_candidates\":{},\"evaluated_candidates\":{},\"update_ms\":{:.6f},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.runtime_ms, result.ticks_per_second, result.units, result.active,
            result.capacity, result.occupancy, result.vacancy, result.pressure, result.redevelopment_pressure, result.condition,
            result.starts, result.completions, result.redevelopments, result.abandonments, result.demolitions,
            result.possible_candidates, result.evaluated_candidates, result.update_ms, result.stable, result.state_hash);
    } else {
        std::cout << "workload: building_development\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\nruntime/ticks per second: " << result.runtime_ms << '/' << result.ticks_per_second
            << "\nunits/active/capacity/occupancy/vacancy: " << result.units << '/' << result.active << '/' << result.capacity << '/' << result.occupancy << '/' << result.vacancy
            << "\npressure/redevelopment/condition: " << result.pressure << '/' << result.redevelopment_pressure << '/' << result.condition
            << "\nstarts/completions/redevelopments/abandonments/demolitions: " << result.starts << '/' << result.completions << '/' << result.redevelopments << '/' << result.abandonments << '/' << result.demolitions
            << "\ncandidates possible/evaluated/update ms: " << result.possible_candidates << '/' << result.evaluated_candidates << '/' << result.update_ms
            << "\nstable/hash: " << result.stable << '/' << std::format("{:016x}\n", result.state_hash);
    }
}

struct BuildingProjectionBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t housing_capacity = 0;
    std::uint64_t building_instances = 0;
    std::uint64_t visual_capacity = 0;
    std::uint64_t resident_buildings = 0;
    std::uint64_t units_per_building_numerator = 0;
    std::uint64_t units_per_building_denominator = 1;
    std::size_t cpu_instance_bytes = 0;
    std::size_t gpu_instance_bytes = 0;
    std::size_t shared_mesh_bytes = 0;
    std::size_t draw_count = 0;
    double projection_ms = 0.0;
    double mean_capacity_error = 0.0;
    double median_capacity_error = 0.0;
    double p95_capacity_error = 0.0;
    double maximum_capacity_error = 0.0;
    std::uint64_t state_hash = 0;
};

BuildingProjectionBenchmarkResult run_building_projection_benchmark(
    std::uint64_t population,
    std::uint32_t chunks,
    std::uint32_t ticks,
    std::uint64_t seed) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0) throw std::invalid_argument("buildings requires positive population, chunks, and ticks");
    world::ChunkWorld world({population, chunks, seed});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = std::max<std::uint32_t>(1U, ticks);
    housing_config.initial_capacity_per_household = 1.05;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    economy.tick(0, economy::EconomyMode::Lod);
    housing.update(0, economy);
    graphics::ResidentialVisualProjection projection(world, housing);
    const auto start = std::chrono::steady_clock::now();
    projection.project_all();
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto metrics = projection.metrics();
    BuildingProjectionBenchmarkResult result{};
    result.population = population;
    result.chunks = chunks;
    result.ticks = ticks;
    result.housing_capacity = metrics.target_capacity;
    result.building_instances = metrics.building_instances;
    result.visual_capacity = metrics.visual_capacity;
    result.resident_buildings = metrics.resident_buildings;
    result.units_per_building_numerator = metrics.building_instances == 0 ? 0 : metrics.target_capacity;
    result.units_per_building_denominator = metrics.building_instances == 0 ? 1 : metrics.building_instances;
    result.cpu_instance_bytes = metrics.cpu_instance_bytes;
    result.gpu_instance_bytes = metrics.gpu_instance_bytes;
    result.shared_mesh_bytes = projection.assets().shared_mesh_bytes();
    result.draw_count = metrics.draw_count;
    result.projection_ms = elapsed;
    result.mean_capacity_error = metrics.mean_capacity_error;
    result.median_capacity_error = metrics.median_capacity_error;
    result.p95_capacity_error = metrics.p95_capacity_error;
    result.maximum_capacity_error = metrics.maximum_capacity_error;
    result.state_hash = projection.state_hash() ^ housing.state_hash() ^ world.population_distribution_hash();
    return result;
}

void print_building_projection_result(const BuildingProjectionBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"buildings\",\"population\":{},\"chunks\":{},\"ticks\":{},\"housing_capacity\":{},\"building_instances\":{},\"visual_capacity\":{},\"units_per_building\":{:.6f},\"resident_buildings\":{},\"memory_bytes\":{{\"cpu_instances\":{},\"gpu_instances\":{},\"shared_mesh\":{}}},\"draw_count\":{},\"projection_ms\":{:.6f},\"capacity_error\":{{\"mean\":{:.6f},\"median\":{:.6f},\"p95\":{:.6f},\"max\":{:.6f}}},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.housing_capacity, result.building_instances, result.visual_capacity,
            result.building_instances == 0 ? 0.0 : static_cast<double>(result.units_per_building_numerator) / static_cast<double>(result.units_per_building_denominator),
            result.resident_buildings, result.cpu_instance_bytes, result.gpu_instance_bytes, result.shared_mesh_bytes, result.draw_count,
            result.projection_ms, result.mean_capacity_error, result.median_capacity_error, result.p95_capacity_error, result.maximum_capacity_error,
            result.state_hash);
    } else {
        std::cout << "workload: buildings\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\nhousing capacity/building instances/visual capacity: " << result.housing_capacity << '/' << result.building_instances << '/' << result.visual_capacity
            << "\nunits per building: " << (result.building_instances == 0 ? 0.0 : static_cast<double>(result.units_per_building_numerator) / static_cast<double>(result.units_per_building_denominator))
            << "\nresident buildings/draws: " << result.resident_buildings << '/' << result.draw_count
            << "\nCPU/GPU/shared mesh bytes: " << result.cpu_instance_bytes << '/' << result.gpu_instance_bytes << '/' << result.shared_mesh_bytes
            << "\nprojection ms: " << result.projection_ms << "\ncapacity error mean/median/p95/max: " << result.mean_capacity_error << '/' << result.median_capacity_error << '/' << result.p95_capacity_error << '/' << result.maximum_capacity_error
            << "\nstate hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

HousingBenchmarkResult run_housing_benchmark(
    std::uint64_t population,
    std::uint32_t chunks,
    std::uint32_t ticks,
    std::uint64_t seed,
    bool demand_shock,
    bool supply_shock,
    std::uint32_t shock_chunk,
    double shock_multiplier,
    std::uint32_t shock_start,
    std::uint32_t shock_end) {
    using namespace metroplex;
    if (population == 0 || chunks == 0 || ticks == 0) throw std::invalid_argument("housing requires positive population, chunks, and ticks");
    world::ChunkWorld world({population, chunks, seed});
    economy::AggregateEconomy economy(world);
    simulation::MigrationAttractivenessConfig migration_config{};
    migration_config.enabled = true;
    migration_config.update_period = 32;
    migration_config.candidate_radius = 4;
    migration_config.maximum_destinations = 4;
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 32;
    housing_config.initial_capacity_per_household = 1.05;
    housing_config.development_threshold = 0.36;
    housing_config.maximum_development_units_per_update = 128;
    housing_config.construction_duration_ticks = 8;
    housing_config.maximum_construction_units_per_update = 256;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    simulation::MigrationAttractivenessSystem migration(world.chunks().size(), migration_config);

    HousingBenchmarkResult result{};
    result.population = population;
    result.chunks = chunks;
    result.ticks = ticks;
    result.initial_population = world.total_population();
    double economy_ms = 0.0;
    double housing_ms = 0.0;
    double migration_ms = 0.0;
    std::vector<land_use::HousingMarketInput> market_inputs(chunks);
    std::vector<std::uint64_t> demand_inputs(chunks, 0);
    std::vector<double> permissions(chunks, 1.0);
    std::vector<simulation::MigrationResidentialInput> migration_inputs(chunks);
    const auto effective_shock_end = shock_end == 0 ? std::max(shock_start, ticks / 2U) : shock_end;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, economy::EconomyMode::Lod);
        economy_ms += economy_metrics.total_ms;
        if (tick >= ticks / 3U && tick < ticks / 2U) {
            for (auto& state : economy.chunks()) state.infrastructure_condition = 1.0;
            if (!economy.chunks().empty()) economy.chunks().front().infrastructure_condition = 0.10;
        }
        if (tick == ticks / 2U) {
            for (auto& state : economy.chunks()) state.infrastructure_condition = 1.0;
        }
        for (std::size_t i = 0; i < market_inputs.size(); ++i) {
            const double x = static_cast<double>(world.chunks()[i].coord().x);
            market_inputs[i] = land_use::HousingMarketInput{
                0.45 + 0.50 / (1.0 + x * 0.25),
                0.35 + 0.55 / (1.0 + x * 0.20),
                0.68};
            demand_inputs[i] = 0;
            permissions[i] = 1.0;
        }
        const bool shock_active = tick >= shock_start && tick <= effective_shock_end && shock_chunk < chunks;
        if (shock_active && demand_shock) {
            demand_inputs[shock_chunk] = static_cast<std::uint64_t>(static_cast<double>(population) * std::max(0.0, shock_multiplier - 1.0) / static_cast<double>(chunks));
        }
        if (shock_active && supply_shock) permissions[shock_chunk] = std::clamp(shock_multiplier, 0.0, 1.0);
        housing.set_market_inputs(market_inputs);
        const auto housing_start = std::chrono::steady_clock::now();
        const auto housing_metrics = housing.update(tick, economy, migration.states(),
            demand_inputs, migration.last_destination_housing_blocked(), permissions);
        housing_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - housing_start).count();
        for (std::size_t i = 0; i < migration_inputs.size(); ++i) {
            const auto& state = housing.chunks()[i];
            const auto x = static_cast<double>(world.chunks()[i].coord().x);
            migration_inputs[i] = simulation::MigrationResidentialInput{
                world.chunks()[i].coord(), state.affordability,
                state.residential_capacity > 0U ? static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity) : 0.0,
                static_cast<double>(state.residential_capacity), market_inputs[i].residential_land_value,
                market_inputs[i].accessibility, std::clamp(1.0 - market_inputs[i].accessibility, 0.0, 1.0),
                market_inputs[i].civic_outcome, std::clamp(0.45 + 0.45 / (1.0 + std::max(0.0, x) * 0.2), 0.0, 1.0)};
        }
        migration.set_residential_inputs(migration_inputs);
        const auto migration_metrics = migration.tick(tick, world, economy, housing.receiving_capacity_people());
        migration_ms += migration_metrics.generation_ms + migration_metrics.application_ms;
        housing.sync_after_migration();
        result.capacity_growth += housing_metrics.capacity_growth;
        result.migration_desired += migration_metrics.desired_population;
        result.migration_realized += migration_metrics.realized_population;
        result.housing_blocked += migration_metrics.housing_blocked_population;
        result.maximum_pressure = std::max(result.maximum_pressure, housing_metrics.maximum_development_pressure);
        for (const auto& state : housing.chunks()) result.maximum_blocked_pressure = std::max(result.maximum_blocked_pressure, state.blocked_development_pressure);
        result.stable = result.stable && economy_metrics.stable && migration_metrics.population_conserved &&
            economy.validate_invariants() && housing.validate_invariants() && world.validate_invariants();
    }
    for (const auto& state : housing.chunks()) {
        result.capacity += state.residential_capacity;
        result.occupied_units += state.occupied_units;
        result.vacant_units += state.vacant_units;
        result.under_construction += state.housing_under_construction;
        result.construction_started += state.construction_started_units;
        result.construction_completed += state.construction_completed_units;
        result.mean_price += state.housing_price_index;
        result.mean_rent += state.rent_index;
        result.mean_affordability += state.affordability;
        result.mean_demand_realization += state.demand_realization;
    }
    if (!housing.chunks().empty()) {
        const double count = static_cast<double>(housing.chunks().size());
        result.mean_price /= count;
        result.mean_rent /= count;
        result.mean_affordability /= count;
        result.mean_demand_realization /= count;
    }
    result.final_population = world.total_population();
    result.economy_ms_per_tick = economy_ms / static_cast<double>(ticks);
    result.housing_ms_per_tick = housing_ms / static_cast<double>(ticks);
    result.migration_ms_per_tick = migration_ms / static_cast<double>(ticks);
    result.state_hash = world.population_distribution_hash() ^ economy.state_hash() ^ housing.state_hash() ^ migration.state_hash();
    return result;
}

struct MigrationBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint64_t desired = 0;
    std::uint64_t realized = 0;
    std::uint64_t blocked = 0;
    std::uint64_t external_in = 0;
    std::uint64_t external_out = 0;
    std::uint64_t same_region = 0;
    std::uint64_t cross_region = 0;
    std::uint64_t candidate_pairs = 0;
    double distance_proxy = 0.0;
    double migration_ms_per_tick = 0.0;
    bool conserved = true;
    bool stable = true;
    std::uint64_t state_hash = 0;
};

MigrationBenchmarkResult run_migration_benchmark(std::uint64_t population, std::uint32_t chunks, std::uint32_t ticks, std::uint64_t seed) {
    using namespace metroplex;
    if (population == 0U || chunks == 0U || ticks == 0U) throw std::invalid_argument("migration requires positive population, chunks, and ticks");
    world::ChunkWorld world({population, chunks, seed});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1U;
    housing_config.base_capacity_per_chunk = 128U;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    simulation::MigrationAttractivenessConfig config{};
    config.enabled = true;
    config.update_period = 1U;
    config.candidate_radius = 4U;
    config.maximum_destinations = 4U;
    config.global_candidates = 8U;
    config.maximum_outbound_fraction = 0.03;
    config.relocation_rate = 1.0;
    config.recovery_rate = 1.0;
    config.degradation_rate = 1.0;
    config.migration_threshold = 0.01;
    simulation::MigrationAttractivenessSystem migration(chunks, config);
    std::vector<land_use::HousingMarketInput> market_inputs(chunks);
    std::vector<simulation::MigrationResidentialInput> inputs(chunks);
    MigrationBenchmarkResult result{population, chunks, ticks};
    const auto initial_population = world.total_population();
    double migration_ms = 0.0;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto economy_metrics = economy.tick(tick, economy::EconomyMode::Lod);
        for (std::size_t i = 0; i < chunks; ++i) {
            const auto x = static_cast<double>(world.chunks()[i].coord().x);
            const auto center = i % 5U == 0U;
            market_inputs[i] = {center ? 0.85 : 0.45, center ? 0.90 : 0.40, center ? 0.80 : 0.55};
            const auto& state = housing.chunks()[i];
            inputs[i] = {world.chunks()[i].coord(), state.affordability,
                state.residential_capacity > 0U ? static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity) : 0.0,
                static_cast<double>(state.residential_capacity), market_inputs[i].residential_land_value,
                market_inputs[i].accessibility, 1.0 - market_inputs[i].accessibility,
                market_inputs[i].civic_outcome, std::clamp(0.40 + 0.50 / (1.0 + std::max(0.0, x) * 0.15), 0.0, 1.0)};
        }
        housing.set_market_inputs(market_inputs);
        (void)housing.update(tick, economy, migration.states(), {}, migration.last_destination_housing_blocked());
        migration.set_residential_inputs(inputs);
        const auto start = std::chrono::steady_clock::now();
        const auto metrics = migration.tick(tick, world, economy, housing.receiving_capacity_people());
        migration_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        housing.sync_after_migration();
        result.desired += metrics.desired_population;
        result.realized += metrics.realized_population;
        result.blocked += metrics.housing_blocked_population;
        result.external_in += metrics.external_in_population;
        result.external_out += metrics.external_out_population;
        result.same_region += metrics.internal_same_region_population;
        result.cross_region += metrics.internal_cross_region_population;
        result.candidate_pairs += metrics.candidate_pairs_evaluated;
        result.distance_proxy += metrics.total_distance_proxy;
        result.conserved = result.conserved && metrics.population_conserved;
        result.stable = result.stable && economy_metrics.stable && economy.validate_invariants() && housing.validate_invariants() && world.validate_invariants();
    }
    result.population = initial_population;
    result.migration_ms_per_tick = migration_ms / static_cast<double>(ticks);
    result.conserved = result.conserved && world.total_population() == initial_population;
    result.state_hash = world.population_distribution_hash() ^ economy.state_hash() ^ housing.state_hash() ^ migration.state_hash();
    return result;
}

void print_migration_result(const MigrationBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"migration\",\"population\":{},\"chunks\":{},\"ticks\":{},\"desired\":{},\"realized\":{},\"blocked\":{},\"external_in\":{},\"external_out\":{},\"same_region\":{},\"cross_region\":{},\"candidate_pairs\":{},\"distance_proxy\":{:.6f},\"migration_ms_per_tick\":{:.6f},\"conserved\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n", result.population, result.chunks, result.ticks, result.desired, result.realized, result.blocked, result.external_in, result.external_out, result.same_region, result.cross_region, result.candidate_pairs, result.distance_proxy, result.migration_ms_per_tick, result.conserved, result.stable, result.state_hash);
    } else {
        std::cout << "workload: migration\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\ndesired/realized/blocked: " << result.desired << '/' << result.realized << '/' << result.blocked
            << "\nexternal in/out: " << result.external_in << '/' << result.external_out
            << "\nsame/cross region: " << result.same_region << '/' << result.cross_region
            << "\ncandidate pairs/distance: " << result.candidate_pairs << '/' << result.distance_proxy
            << "\nmigration ms per tick: " << result.migration_ms_per_tick
            << "\nconserved/stable: " << result.conserved << '/' << result.stable
            << "\nstate hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

void print_feedback_point(const FeedbackPoint& point, bool json) {
    if (json) {
        std::cout << std::format("{{\"tick\":{},\"service\":[{:.6f},{:.6f},{:.6f}],\"condition\":{:.6f},\"modifier\":[{:.6f},{:.6f},{:.6f}],\"production\":[{:.6f},{:.6f},{:.6f}],\"price\":[{:.6f},{:.6f},{:.6f}],\"income\":{:.6f}}}",
            point.tick, point.power_ratio, point.water_ratio, point.sewage_ratio, point.infrastructure_condition,
            point.modifier[0], point.modifier[1], point.modifier[2], point.production[0], point.production[1], point.production[2],
            point.price[0], point.price[1], point.price[2], point.income);
    }
}

void print_infrastructure_feedback_result(const InfrastructureFeedbackBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format("{{\"workload\":\"infrastructure_feedback\",\"population\":{},\"chunks\":{},\"ticks\":{},\"utility_period\":{},\"parameters\":{{\"minimum_productivity\":{:.6f},\"degradation_rate\":{:.6f},\"recovery_rate\":{:.6f}}},\"baseline_off\":",
            result.population, result.chunks, result.ticks, result.utility_period, result.minimum_productivity, result.degradation_rate, result.recovery_rate);
        print_feedback_point(result.baseline_off, true); std::cout << ",\"baseline_on_full\":"; print_feedback_point(result.baseline_on_full, true); std::cout << ",\"cases\":[";
        for (std::size_t index = 0; index < result.cases.size(); ++index) {
            if (index != 0U) std::cout << ',';
            const auto& item = result.cases[index];
            std::cout << std::format("{{\"name\":\"{}\",\"normal\":", item.name); print_feedback_point(item.normal, true);
            std::cout << ",\"outage_start\":"; print_feedback_point(item.outage_start, true);
            std::cout << ",\"trough\":"; print_feedback_point(item.trough, true);
            std::cout << ",\"restored\":"; print_feedback_point(item.restored, true);
            std::cout << ",\"final\":"; print_feedback_point(item.final, true);
            std::cout << std::format(",\"recovery_95_ticks\":{},\"recovery_99_ticks\":{},\"minimum_modifier\":{:.6f},\"minimum_production\":{:.6f},\"maximum_price\":{:.6f},\"minimum_income\":{:.6f},\"population\":{{\"initial\":{},\"final\":{}}},\"migration\":{{\"desired\":{},\"realized\":{},\"housing_blocked\":{},\"churn\":{},\"conserved\":{},\"generation_ms\":{:.6f},\"application_ms\":{:.6f}}},\"housing\":{{\"capacity\":{},\"vacant_units\":{},\"capacity_growth\":{},\"update_ms\":{:.6f}}},\"stable\":{},\"state_hash\":\"{:016x}\"}}",
                item.recovery_95_ticks, item.recovery_99_ticks, item.minimum_modifier, item.minimum_production, item.maximum_price, item.minimum_income,
                item.initial_population, item.final_population, item.migration_desired_population, item.migration_realized_population,
                item.migration_housing_blocked_population, item.migration_churn, item.migration_conserved, item.migration_generation_ms, item.migration_application_ms,
                item.housing_capacity, item.housing_vacant_units, item.housing_capacity_growth, item.housing_ms, item.stable, item.state_hash);
        }
        std::cout << std::format("],\"timing_ms_per_tick\":{{\"economy\":{:.6f},\"utilities\":{:.6f},\"service_aggregation\":{:.6f},\"feedback\":{:.6f},\"migration\":{:.6f},\"combined\":{:.6f}}},\"state_hash\":\"{:016x}\"}}\n",
            result.economy_ms_per_tick, result.utility_ms_per_tick, result.service_aggregation_ms_per_tick, result.feedback_ms_per_tick,
            result.migration_ms_per_tick, result.combined_ms_per_tick, result.state_hash);
    } else {
        std::cout << "workload: infrastructure_feedback\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\nbaseline off/on production: " << production_total(result.baseline_off) << '/' << production_total(result.baseline_on_full) << '\n';
        for (const auto& item : result.cases) std::cout << item.name << " min modifier: " << item.minimum_modifier << " recovery 95/99: " << item.recovery_95_ticks << '/' << item.recovery_99_ticks << " migration desired/realized/housing-blocked: " << item.migration_desired_population << '/' << item.migration_realized_population << '/' << item.migration_housing_blocked_population << " housing capacity/vacant/growth: " << item.housing_capacity << '/' << item.housing_vacant_units << '/' << item.housing_capacity_growth << '\n';
        std::cout << "economy/utilities/aggregation/feedback/migration/combined ms per tick: " << result.economy_ms_per_tick << '/' << result.utility_ms_per_tick << '/' << result.service_aggregation_ms_per_tick << '/' << result.feedback_ms_per_tick << '/' << result.migration_ms_per_tick << '/' << result.combined_ms_per_tick << '\n';
    }
}

void print_housing_result(const HousingBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"housing\",\"population\":{},\"chunks\":{},\"ticks\":{},\"population_final\":{{\"initial\":{},\"final\":{}}},\"housing\":{{\"capacity\":{},\"occupied_units\":{},\"vacant_units\":{},\"capacity_growth\":{},\"under_construction\":{},\"construction_started\":{},\"construction_completed\":{},\"maximum_pressure\":{:.6f},\"maximum_blocked_pressure\":{:.6f},\"mean_price\":{:.6f},\"mean_rent\":{:.6f},\"mean_affordability\":{:.6f},\"mean_demand_realization\":{:.6f}}},\"migration\":{{\"desired\":{},\"realized\":{},\"housing_blocked\":{}}},\"timing_ms_per_tick\":{{\"economy\":{:.6f},\"housing\":{:.6f},\"migration\":{:.6f}}},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.initial_population, result.final_population,
            result.capacity, result.occupied_units, result.vacant_units, result.capacity_growth, result.under_construction, result.construction_started,
            result.construction_completed, result.maximum_pressure, result.maximum_blocked_pressure,
            result.mean_price, result.mean_rent, result.mean_affordability, result.mean_demand_realization,
            result.migration_desired, result.migration_realized, result.housing_blocked,
            result.economy_ms_per_tick, result.housing_ms_per_tick, result.migration_ms_per_tick,
            result.stable, result.state_hash);
    } else {
        std::cout << "workload: housing\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\ncapacity/occupied/vacant/growth: " << result.capacity << '/' << result.occupied_units << '/' << result.vacant_units << '/' << result.capacity_growth
            << "\nunder-construction/started/completed: " << result.under_construction << '/' << result.construction_started << '/' << result.construction_completed
            << "\nmean price/rent/affordability/demand-realization: " << result.mean_price << '/' << result.mean_rent << '/' << result.mean_affordability << '/' << result.mean_demand_realization
            << "\nmigration desired/realized/housing-blocked: " << result.migration_desired << '/' << result.migration_realized << '/' << result.housing_blocked
            << "\neconomy/housing/migration ms per tick: " << result.economy_ms_per_tick << '/' << result.housing_ms_per_tick << '/' << result.migration_ms_per_tick
            << "\nstable: " << result.stable << " state hash: " << std::format("{:016x}", result.state_hash) << '\n';
    }
}

struct LandUseBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::array<double, metroplex::land_use::LandUseComponentCount> shares{};
    std::array<double, metroplex::land_use::LandUseComponentCount> capacity{};
    std::uint64_t converted_chunks = 0;
    double economy_ms_per_tick = 0.0;
    double housing_ms_per_tick = 0.0;
    double land_use_ms_per_tick = 0.0;
    std::size_t land_use_bytes = 0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

LandUseBenchmarkResult run_land_use_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    bool demand_shock, bool supply_shock, std::uint32_t shock_chunk, double shock_multiplier) {
    if (population == 0 || chunk_count == 0 || ticks == 0) throw std::invalid_argument("land_use requires positive population, chunks, and ticks");
    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    metroplex::economy::AggregateEconomy economy(world);
    metroplex::land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 32;
    metroplex::land_use::ResidentialHousingSystem housing(world, housing_config);
    metroplex::land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = 32;
    metroplex::land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    double economy_ms = 0.0;
    double housing_ms = 0.0;
    double land_use_ms = 0.0;
    std::uint64_t converted = 0;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        metroplex::economy::EconomyShock shock{};
        if (demand_shock) {
            shock.kind = metroplex::economy::ShockKind::Demand;
            shock.sector = metroplex::economy::Sector::Services;
        } else if (supply_shock) {
            shock.kind = metroplex::economy::ShockKind::Supply;
            shock.sector = metroplex::economy::Sector::Manufacturing;
        }
        shock.chunk_index = shock_chunk;
        shock.first_tick = 0;
        shock.last_tick = ticks;
        shock.multiplier = shock_multiplier;
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod, shock);
        economy_ms += economy_metrics.total_ms;
        const auto housing_start = std::chrono::steady_clock::now();
        (void)housing.update(tick, economy);
        housing_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - housing_start).count();
        const auto land_use_start = std::chrono::steady_clock::now();
        const auto land_use_metrics = land_use.update(tick);
        land_use_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - land_use_start).count();
        converted += land_use_metrics.converted_chunks;
        const auto stable = economy_metrics.stable && economy.validate_invariants() && housing.validate_invariants() &&
            land_use.validate_invariants() && world.validate_invariants();
        if (!stable) throw std::runtime_error("land_use benchmark invariant failure");
    }
    LandUseBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    for (const auto& state : land_use.chunks()) {
        for (std::size_t component = 0; component < metroplex::land_use::LandUseComponentCount; ++component) {
            result.shares[component] += state.existing.shares[component];
            result.capacity[component] += state.capacity[component];
        }
    }
    for (auto& share : result.shares) share /= static_cast<double>(chunk_count);
    result.converted_chunks = converted;
    result.economy_ms_per_tick = economy_ms / static_cast<double>(ticks);
    result.housing_ms_per_tick = housing_ms / static_cast<double>(ticks);
    result.land_use_ms_per_tick = land_use_ms / static_cast<double>(ticks);
    result.land_use_bytes = land_use.state_bytes();
    result.state_hash = land_use.state_hash() ^ economy.state_hash() ^ housing.state_hash();
    result.stable = true;
    return result;
}

void print_land_use_result(const LandUseBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"land_use\",\"population\":{},\"chunks\":{},\"ticks\":{},\"shares\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"capacity\":[{:.3f},{:.3f},{:.3f},{:.3f}],\"converted_chunks\":{},\"timing_ms_per_tick\":{{\"economy\":{:.6f},\"housing\":{:.6f},\"land_use\":{:.6f}}},\"memory_bytes\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.shares[0], result.shares[1], result.shares[2], result.shares[3],
            result.capacity[0], result.capacity[1], result.capacity[2], result.capacity[3], result.converted_chunks,
            result.economy_ms_per_tick, result.housing_ms_per_tick, result.land_use_ms_per_tick, result.land_use_bytes, result.stable, result.state_hash);
    } else {
        std::cout << "workload: land_use\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
                  << "\nshares R/C/I/Civic: " << result.shares[0] << '/' << result.shares[1] << '/' << result.shares[2] << '/' << result.shares[3]
                  << "\ncapacity R/C/I/Civic: " << result.capacity[0] << '/' << result.capacity[1] << '/' << result.capacity[2] << '/' << result.capacity[3]
                  << "\nconverted chunks: " << result.converted_chunks << "\neconomy/housing/land-use ms per tick: "
                  << result.economy_ms_per_tick << '/' << result.housing_ms_per_tick << '/' << result.land_use_ms_per_tick
                  << "\nstate bytes: " << result.land_use_bytes << "\nstate hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct LandValueBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::array<double, metroplex::land_use::LandValueUseCount> minimum{};
    std::array<double, metroplex::land_use::LandValueUseCount> mean{};
    std::array<double, metroplex::land_use::LandValueUseCount> maximum{};
    std::array<std::array<double, metroplex::land_use::LandValueUseCount>, 4> districts{};
    double land_value_ms_per_tick = 0.0;
    double closed_loop_ms_per_tick = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
    bool geographically_distinct = false;
    bool stable = true;
};

std::vector<metroplex::land_use::LandValueExternalInput> make_land_value_inputs(const metroplex::world::ChunkWorld& world) {
    using metroplex::land_use::LandValueExternalInput;
    std::vector<LandValueExternalInput> inputs(world.chunks().size());
    double maximum_x = 1.0;
    for (const auto& chunk : world.chunks()) maximum_x = std::max(maximum_x, static_cast<double>(chunk.coord().x));
    const auto gaussian = [](double value, double center, double width) {
        const auto distance = (value - center) / std::max(1.0, width);
        return std::exp(-distance * distance);
    };
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        const auto x = static_cast<double>(world.chunks()[index].coord().x);
        const auto center = gaussian(x, maximum_x * 0.48, maximum_x * 0.16);
        const auto suburb = gaussian(x, maximum_x * 0.18, maximum_x * 0.13);
        const auto industrial = gaussian(x, maximum_x * 0.78, maximum_x * 0.10);
        const auto distressed = gaussian(x, maximum_x * 0.94, maximum_x * 0.06);
        const auto corridor = std::max(center, industrial);
        inputs[index] = {
            std::clamp(0.18 + 0.78 * std::max(center, suburb) - 0.20 * distressed, 0.0, 1.0),
            std::clamp(0.16 + 0.84 * center - 0.18 * distressed, 0.0, 1.0),
            std::clamp(0.12 + 0.88 * industrial, 0.0, 1.0),
            std::clamp(0.18 + 0.76 * corridor - 0.20 * distressed, 0.0, 1.0),
            std::clamp(0.92 - 0.42 * distressed, 0.0, 1.0),
            std::clamp(0.08 + 0.58 * center + 0.16 * industrial + 0.28 * distressed, 0.0, 1.0),
            1.0,
            1.0,
            0.0,
            0.0,
        };
    }
    return inputs;
}

LandValueBenchmarkResult run_land_value_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    bool demand_shock, bool supply_shock, std::uint32_t shock_chunk, double shock_multiplier) {
    if (population == 0 || chunk_count == 0 || ticks == 0) throw std::invalid_argument("land_value requires positive population, chunks, and ticks");
    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    metroplex::economy::AggregateEconomy economy(world);
    metroplex::land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 8;
    metroplex::land_use::ResidentialHousingSystem housing(world, housing_config);
    metroplex::land_use::LandValueConfig land_value_config{};
    land_value_config.update_period = 8;
    metroplex::land_use::LandValueSystem land_value(world, economy, housing, land_value_config);
    const auto inputs = make_land_value_inputs(world);
    land_value.set_external_inputs(inputs);
    metroplex::land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = 8;
    metroplex::land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    land_use.set_land_value_system(&land_value);
    double land_value_ms = 0.0;
    double closed_loop_ms = 0.0;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto loop_start = std::chrono::steady_clock::now();
        metroplex::economy::EconomyShock shock{};
        if (demand_shock || supply_shock) {
            shock.kind = demand_shock ? metroplex::economy::ShockKind::Demand : metroplex::economy::ShockKind::Supply;
            shock.sector = demand_shock ? metroplex::economy::Sector::Services : metroplex::economy::Sector::Manufacturing;
            shock.chunk_index = shock_chunk;
            shock.first_tick = 0;
            shock.last_tick = ticks;
            shock.multiplier = shock_multiplier;
        }
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod, shock);
        (void)housing.update(tick, economy);
        const auto land_value_start = std::chrono::steady_clock::now();
        (void)land_value.update(tick);
        land_value_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - land_value_start).count();
        (void)land_use.update(tick);
        closed_loop_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loop_start).count();
        if (!economy_metrics.stable || !economy.validate_invariants() || !housing.validate_invariants() ||
            !land_value.validate_invariants() || !land_use.validate_invariants() || !world.validate_invariants()) {
            throw std::runtime_error("land_value benchmark invariant failure");
        }
    }
    LandValueBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.minimum.fill(1.0);
    std::array<std::size_t, 4> district_indices{};
    const auto select_nearest = [&world](double fraction) {
        std::size_t selected = 0;
        double best = std::numeric_limits<double>::max();
        for (std::size_t index = 0; index < world.chunks().size(); ++index) {
            const auto distance = std::abs(static_cast<double>(world.chunks()[index].coord().x) - fraction);
            if (distance < best) { best = distance; selected = index; }
        }
        return selected;
    };
    double maximum_x = 1.0;
    for (const auto& chunk : world.chunks()) maximum_x = std::max(maximum_x, static_cast<double>(chunk.coord().x));
    district_indices[0] = select_nearest(maximum_x * 0.48);
    district_indices[1] = select_nearest(maximum_x * 0.18);
    district_indices[2] = select_nearest(maximum_x * 0.78);
    district_indices[3] = select_nearest(maximum_x * 0.94);
    for (std::size_t index = 0; index < land_value.chunks().size(); ++index) {
        const auto& state = land_value.chunks()[index];
        for (std::size_t use = 0; use < metroplex::land_use::LandValueUseCount; ++use) {
            result.minimum[use] = std::min(result.minimum[use], state.value[use]);
            result.maximum[use] = std::max(result.maximum[use], state.value[use]);
            result.mean[use] += state.value[use];
        }
    }
    for (auto& value : result.mean) value /= static_cast<double>(std::max<std::size_t>(1U, land_value.chunks().size()));
    for (std::size_t district = 0; district < district_indices.size(); ++district) result.districts[district] = land_value.chunks()[district_indices[district]].value;
    result.land_value_ms_per_tick = land_value_ms / static_cast<double>(ticks);
    result.closed_loop_ms_per_tick = closed_loop_ms / static_cast<double>(ticks);
    result.memory_bytes = land_value.state_bytes();
    result.state_hash = land_value.state_hash() ^ land_use.state_hash() ^ economy.state_hash() ^ housing.state_hash();
    result.geographically_distinct = result.districts[0][1] > result.districts[2][1] &&
        result.districts[2][2] > result.districts[0][2] && result.districts[1][0] > result.districts[3][0];
    return result;
}

void print_land_value_result(const LandValueBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"land_value\",\"population\":{},\"chunks\":{},\"ticks\":{},\"minimum\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"mean\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"maximum\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"districts\":{{\"central_commercial\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"residential_suburb\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"industrial_corridor\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"distressed\":[{:.6f},{:.6f},{:.6f},{:.6f}]}},\"timing_ms_per_tick\":{{\"land_value\":{:.6f},\"closed_loop\":{:.6f}}},\"memory_bytes\":{},\"geographically_distinct\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks,
            result.minimum[0], result.minimum[1], result.minimum[2], result.minimum[3],
            result.mean[0], result.mean[1], result.mean[2], result.mean[3],
            result.maximum[0], result.maximum[1], result.maximum[2], result.maximum[3],
            result.districts[0][0], result.districts[0][1], result.districts[0][2], result.districts[0][3],
            result.districts[1][0], result.districts[1][1], result.districts[1][2], result.districts[1][3],
            result.districts[2][0], result.districts[2][1], result.districts[2][2], result.districts[2][3],
            result.districts[3][0], result.districts[3][1], result.districts[3][2], result.districts[3][3],
            result.land_value_ms_per_tick, result.closed_loop_ms_per_tick, result.memory_bytes,
            result.geographically_distinct, result.stable, result.state_hash);
    } else {
        std::cout << "workload: land_value\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\nminimum R/C/I/Mixed: " << result.minimum[0] << '/' << result.minimum[1] << '/' << result.minimum[2] << '/' << result.minimum[3]
            << "\nmean R/C/I/Mixed: " << result.mean[0] << '/' << result.mean[1] << '/' << result.mean[2] << '/' << result.mean[3]
            << "\nmaximum R/C/I/Mixed: " << result.maximum[0] << '/' << result.maximum[1] << '/' << result.maximum[2] << '/' << result.maximum[3]
            << "\ncentral commercial: " << result.districts[0][0] << '/' << result.districts[0][1] << '/' << result.districts[0][2] << '/' << result.districts[0][3]
            << "\nresidential suburb: " << result.districts[1][0] << '/' << result.districts[1][1] << '/' << result.districts[1][2] << '/' << result.districts[1][3]
            << "\nindustrial corridor: " << result.districts[2][0] << '/' << result.districts[2][1] << '/' << result.districts[2][2] << '/' << result.districts[2][3]
            << "\ndistressed: " << result.districts[3][0] << '/' << result.districts[3][1] << '/' << result.districts[3][2] << '/' << result.districts[3][3]
            << "\nland-value/closed-loop ms per tick: " << result.land_value_ms_per_tick << '/' << result.closed_loop_ms_per_tick
            << "\nmemory bytes: " << result.memory_bytes << " geographically distinct: " << result.geographically_distinct
            << " stable: " << result.stable << " state hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct ZoningBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::size_t designations = 0;
    double coverage_ms = 0.0;
    double land_use_ms_per_tick = 0.0;
    std::array<double, metroplex::land_use::LandUseComponentCount> blocked_pressure{};
    double unused_zoned_fraction = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

ZoningBenchmarkResult run_zoning_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    std::uint32_t designation_count, bool demand_shock, bool supply_shock, std::uint32_t shock_chunk, double shock_multiplier) {
    if (population == 0 || chunk_count == 0 || ticks == 0 || designation_count == 0) {
        throw std::invalid_argument("zoning requires positive population, chunks, ticks, and designations");
    }
    if (designation_count > 100'000U) throw std::invalid_argument("zoning designations are capped at 100000");
    metroplex::world::ChunkWorld world({population, chunk_count, seed});
    metroplex::economy::AggregateEconomy economy(world);
    metroplex::land_use::ResidentialHousingSystem housing(world);
    metroplex::land_use::ZoningSystem zoning(world, {.chunk_world_size = 128.0, .seed = seed ^ 0xA11CEULL});
    double coverage_ms = 0.0;
    for (std::uint32_t index = 0; index < designation_count; ++index) {
        const auto& chunk = world.chunks()[static_cast<std::size_t>(index) % world.chunks().size()];
        const auto offset = static_cast<double>((index % 4U) * 8U);
        const auto minimum_x = static_cast<double>(chunk.coord().x) * 128.0 + offset;
        const auto minimum_z = static_cast<double>(chunk.coord().y) * 128.0 + offset;
        const auto area = metroplex::land_use::ZoningRect{minimum_x, minimum_z, minimum_x + 64.0, minimum_z + 64.0};
        const auto type = static_cast<metroplex::land_use::ZoningDesignationType>(index % 6U + 1U);
        const auto id = zoning.create_rectangle(area, type, static_cast<std::int32_t>(index % 3U));
        if (id == 0) throw std::runtime_error("zoning benchmark failed to create designation");
        coverage_ms += zoning.last_edit_metrics().coverage_update_ms;
    }
    metroplex::land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = 32;
    metroplex::land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    land_use.set_zoning_system(&zoning);
    double land_use_ms = 0.0;
    std::array<double, metroplex::land_use::LandUseComponentCount> blocked{};
    double unused = 0.0;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        metroplex::economy::EconomyShock shock{};
        shock.kind = demand_shock ? metroplex::economy::ShockKind::Demand :
            supply_shock ? metroplex::economy::ShockKind::Supply : metroplex::economy::ShockKind::None;
        shock.sector = demand_shock ? metroplex::economy::Sector::Services : metroplex::economy::Sector::Manufacturing;
        shock.chunk_index = shock_chunk;
        shock.first_tick = 0;
        shock.last_tick = ticks;
        shock.multiplier = shock_multiplier;
        const auto economy_metrics = economy.tick(tick, metroplex::economy::EconomyMode::Lod, shock);
        (void)economy_metrics;
        (void)housing.update(tick, economy, {}, {}, {}, zoning.residential_development_permissions());
        const auto start = std::chrono::steady_clock::now();
        const auto metrics = land_use.update(tick);
        land_use_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        for (std::size_t component = 0; component < blocked.size(); ++component) blocked[component] = std::max(blocked[component], metrics.blocked_development_pressure[component]);
        unused = std::max(unused, metrics.unused_zoned_fraction / static_cast<double>(std::max<std::uint32_t>(1U, chunk_count)));
        if (!economy.validate_invariants() || !housing.validate_invariants() || !land_use.validate_invariants() ||
            !zoning.validate_invariants() || !world.validate_invariants()) throw std::runtime_error("zoning benchmark invariant failure");
    }
    ZoningBenchmarkResult result{};
    result.population = population;
    result.chunks = chunk_count;
    result.ticks = ticks;
    result.designations = zoning.designations().size();
    result.coverage_ms = coverage_ms;
    result.land_use_ms_per_tick = land_use_ms / static_cast<double>(ticks);
    result.blocked_pressure = blocked;
    result.unused_zoned_fraction = unused;
    result.memory_bytes = zoning.memory_bytes() + land_use.state_bytes();
    result.state_hash = zoning.state_hash() ^ land_use.state_hash() ^ economy.state_hash() ^ housing.state_hash();
    return result;
}

void print_zoning_result(const ZoningBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"zoning\",\"population\":{},\"chunks\":{},\"ticks\":{},\"designations\":{},\"coverage_ms\":{:.6f},\"land_use_ms_per_tick\":{:.6f},\"blocked_pressure\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"unused_zoned_fraction\":{:.6f},\"memory_bytes\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.designations, result.coverage_ms, result.land_use_ms_per_tick,
            result.blocked_pressure[0], result.blocked_pressure[1], result.blocked_pressure[2], result.blocked_pressure[3],
            result.unused_zoned_fraction, result.memory_bytes, result.stable, result.state_hash);
    } else {
        std::cout << "workload: zoning\npopulation/chunks/ticks: " << result.population << '/' << result.chunks << '/' << result.ticks
            << "\ndesignations: " << result.designations << "\ncoverage ms: " << result.coverage_ms
            << "\nland-use ms per tick: " << result.land_use_ms_per_tick
            << "\nblocked pressure R/C/I/Civic: " << result.blocked_pressure[0] << '/' << result.blocked_pressure[1]
            << '/' << result.blocked_pressure[2] << '/' << result.blocked_pressure[3]
            << "\nunused zoned fraction: " << result.unused_zoned_fraction << "\nmemory: " << result.memory_bytes
            << " bytes\nstable: " << result.stable << " state hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct CivicBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t facilities = 0;
    std::uint32_t updates = 0;
    std::uint32_t road_severance_tick = std::numeric_limits<std::uint32_t>::max();
    std::array<double, metroplex::civic::CivicServiceTypeCount> demand{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> capacity{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> accessible_capacity{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> delivered{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> unmet{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> coverage{};
    std::array<double, metroplex::civic::CivicServiceTypeCount> service_ratio{};
    double demand_ms = 0.0;
    double accessibility_ms = 0.0;
    double allocation_ms = 0.0;
    double statistics_ms = 0.0;
    double solve_ms = 0.0;
    std::uint64_t max_state_age = 0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

CivicBenchmarkResult run_civic_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    std::uint32_t facility_count, std::uint32_t refresh_period, std::uint32_t road_severance_tick,
    std::uint32_t capacity_change_tick, double capacity_multiplier) {
    using namespace metroplex;
    if (population == 0 || chunk_count == 0 || ticks == 0 || facility_count == 0) {
        throw std::invalid_argument("civic requires positive population, chunks, ticks, and facilities");
    }
    if (facility_count > 10'000U) throw std::invalid_argument("civic facilities are capped at 10000");
    const auto width = std::max<std::uint32_t>(1U, static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(chunk_count)))));
    const auto height = std::max<std::uint32_t>(1U, (chunk_count + width - 1U) / width);
    world::ChunkWorld world({population, chunk_count, seed});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = std::max<std::uint32_t>(1U, refresh_period);
    land_use::ResidentialHousingSystem housing(world, housing_config);
    land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = std::max<std::uint32_t>(1U, refresh_period);
    land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    civic::CivicServiceConfig civic_config{};
    civic_config.update_period = std::max<std::uint32_t>(1U, refresh_period);
    civic_config.max_access_labels_per_node = 8;
    const auto route_limit = std::max(8.0, static_cast<double>(width + height) * 2.5);
    civic_config.maximum_travel_cost = {route_limit, route_limit, route_limit, route_limit};
    civic_config.impedance_scale = {route_limit * 0.45, route_limit * 0.55, route_limit * 0.60, route_limit * 0.70};
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use, civic_config);
    auto road = transport::RoadNetwork::make_grid(width, height, seed ^ 0xC1C1CULL, transport::SyntheticNetworkProfile::HighCapacity, 1.0);
    civic_system.set_road_network(&road);
    const auto capacity_per_facility = static_cast<double>(population) / static_cast<double>(facility_count) * 0.020;
    for (std::uint32_t index = 0; index < facility_count; ++index) {
        const auto chunk = world.chunks()[static_cast<std::size_t>((static_cast<std::uint64_t>(index) * 2654435761ULL) % chunk_count)].coord();
        const auto service = static_cast<civic::CivicServiceType>(index % civic::CivicServiceTypeCount);
        civic_system.create_facility(service, chunk, std::max(1.0, capacity_per_facility),
            index % 17U == 0U ? civic::CivicFacilityArchetype::Major : civic::CivicFacilityArchetype::Standard);
    }
    bool severed = false;
    bool capacity_changed = false;
    CivicBenchmarkResult result{};
    result.population = population; result.chunks = chunk_count; result.ticks = ticks; result.facilities = facility_count;
    result.road_severance_tick = road_severance_tick;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        (void)economy.tick(tick, economy::EconomyMode::Lod);
        (void)housing.update(tick, economy);
        (void)land_use.update(tick);
        if (!severed && road_severance_tick != std::numeric_limits<std::uint32_t>::max() && tick == road_severance_tick) {
            const auto cut_x = width / 2U;
            for (std::uint32_t y = 0; y < height; ++y) {
                if (cut_x == 0U || cut_x >= width) continue;
                const auto left = road.node_at(cut_x - 1U, y), right = road.node_at(cut_x, y);
                road.remove_edge(road.find_edge(left, right));
                road.remove_edge(road.find_edge(right, left));
            }
            severed = true;
        }
        if (!capacity_changed && capacity_change_tick != std::numeric_limits<std::uint32_t>::max() && tick == capacity_change_tick) {
            for (const auto& facility : civic_system.facilities()) civic_system.set_capacity(facility.id, facility.capacity * capacity_multiplier);
            capacity_changed = true;
        }
        const auto metrics = civic_system.update(tick);
        if (metrics.updated) {
            ++result.updates;
            result.demand_ms += metrics.demand_derivation_ms;
            result.accessibility_ms += metrics.accessibility_ms;
            result.allocation_ms += metrics.allocation_ms;
            result.statistics_ms += metrics.statistics_ms;
            result.solve_ms += metrics.solve_ms;
        }
        result.max_state_age = std::max(result.max_state_age, metrics.service_state_age);
        result.stable = result.stable && metrics.stable && civic_system.validate_invariants() && economy.validate_invariants() &&
            housing.validate_invariants() && land_use.validate_invariants() && world.validate_invariants();
    }
    for (std::size_t service = 0; service < civic::CivicServiceTypeCount; ++service) {
        const auto& summary = civic_system.services()[service];
        result.demand[service] = summary.total_demand;
        result.capacity[service] = summary.total_capacity;
        result.accessible_capacity[service] = summary.total_accessible_capacity;
        result.delivered[service] = summary.total_delivered;
        result.unmet[service] = summary.total_unmet;
        result.coverage[service] = summary.mean_coverage_ratio;
        result.service_ratio[service] = summary.total_demand > 0.0 ? summary.total_delivered / summary.total_demand : 1.0;
    }
    result.demand_ms /= std::max<std::uint32_t>(1U, result.updates);
    result.accessibility_ms /= std::max<std::uint32_t>(1U, result.updates);
    result.allocation_ms /= std::max<std::uint32_t>(1U, result.updates);
    result.statistics_ms /= std::max<std::uint32_t>(1U, result.updates);
    result.solve_ms /= std::max<std::uint32_t>(1U, result.updates);
    result.memory_bytes = civic_system.state_bytes() + road.graph_memory_bytes();
    result.state_hash = civic_system.state_hash() ^ road.state_hash() ^ economy.state_hash() ^ housing.state_hash() ^ land_use.state_hash();
    return result;
}

void print_civic_result(const CivicBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"civic\",\"population\":{},\"chunks\":{},\"ticks\":{},\"facilities\":{},\"updates\":{},\"road_severance_tick\":{},\"demand\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"capacity\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"accessible_capacity\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"delivered\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"unmet\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"coverage\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"service_ratio\":[{:.6f},{:.6f},{:.6f},{:.6f}],\"timing_ms_per_update\":{{\"demand\":{:.6f},\"accessibility\":{:.6f},\"allocation\":{:.6f},\"statistics\":{:.6f},\"solve\":{:.6f}}},\"max_state_age\":{},\"memory_bytes\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.facilities, result.updates, result.road_severance_tick,
            result.demand[0], result.demand[1], result.demand[2], result.demand[3], result.capacity[0], result.capacity[1], result.capacity[2], result.capacity[3],
            result.accessible_capacity[0], result.accessible_capacity[1], result.accessible_capacity[2], result.accessible_capacity[3], result.delivered[0], result.delivered[1], result.delivered[2], result.delivered[3],
            result.unmet[0], result.unmet[1], result.unmet[2], result.unmet[3], result.coverage[0], result.coverage[1], result.coverage[2], result.coverage[3],
            result.service_ratio[0], result.service_ratio[1], result.service_ratio[2], result.service_ratio[3], result.demand_ms, result.accessibility_ms, result.allocation_ms,
            result.statistics_ms, result.solve_ms, result.max_state_age, result.memory_bytes, result.stable, result.state_hash);
    } else {
        std::cout << "workload: civic\npopulation/chunks/ticks/facilities: " << result.population << '/' << result.chunks << '/' << result.ticks << '/' << result.facilities
            << "\nupdates/max state age: " << result.updates << '/' << result.max_state_age
            << "\ndemand R/P/H/E: " << result.demand[0] << '/' << result.demand[1] << '/' << result.demand[2] << '/' << result.demand[3]
            << "\ncapacity R/P/H/E: " << result.capacity[0] << '/' << result.capacity[1] << '/' << result.capacity[2] << '/' << result.capacity[3]
            << "\naccessible capacity R/P/H/E: " << result.accessible_capacity[0] << '/' << result.accessible_capacity[1] << '/' << result.accessible_capacity[2] << '/' << result.accessible_capacity[3]
            << "\ndelivered R/P/H/E: " << result.delivered[0] << '/' << result.delivered[1] << '/' << result.delivered[2] << '/' << result.delivered[3]
            << "\ncoverage R/P/H/E: " << result.coverage[0] << '/' << result.coverage[1] << '/' << result.coverage[2] << '/' << result.coverage[3]
            << "\nservice ratio R/P/H/E: " << result.service_ratio[0] << '/' << result.service_ratio[1] << '/' << result.service_ratio[2] << '/' << result.service_ratio[3]
            << "\ndemand/accessibility/allocation/statistics/solve ms per update: " << result.demand_ms << '/' << result.accessibility_ms << '/' << result.allocation_ms << '/' << result.statistics_ms << '/' << result.solve_ms
            << "\nroad severance tick: " << result.road_severance_tick << " memory bytes: " << result.memory_bytes << " stable: " << result.stable
            << " state hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct OutcomesBenchmarkResult {
    std::uint64_t population = 0;
    std::uint32_t chunks = 0;
    std::uint32_t ticks = 0;
    std::uint32_t period = 0;
    std::uint32_t civic_updates = 0;
    std::uint32_t outcome_updates = 0;
    double education_service_mean = 1.0;
    double healthcare_service_mean = 1.0;
    double human_capital_min = 1.0;
    double human_capital_mean = 1.0;
    double human_capital_max = 1.0;
    double health_min = 1.0;
    double health_mean = 1.0;
    double health_max = 1.0;
    double human_capital_modifier = 1.0;
    double health_modifier = 1.0;
    double education_service_before = 1.0;
    double education_service_during = 1.0;
    double healthcare_service_before = 1.0;
    double healthcare_service_during = 1.0;
    double minimum_human_capital = 1.0;
    double minimum_health = 1.0;
    double outcome_update_ms = 0.0;
    double feedback_ms = 0.0;
    double aggregation_ms = 0.0;
    double closed_loop_ms_per_tick = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

OutcomesBenchmarkResult run_outcomes_benchmark(
    std::uint64_t population, std::uint32_t chunk_count, std::uint32_t ticks, std::uint64_t seed,
    std::uint32_t period, std::uint32_t facility_count, bool education_shock, bool healthcare_shock,
    std::uint32_t shock_start, std::uint32_t shock_end, bool disable_feedback) {
    using namespace metroplex;
    if (population == 0 || chunk_count == 0 || ticks == 0 || facility_count == 0) throw std::invalid_argument("outcomes requires positive population, chunks, ticks, and facilities");
    const auto width = std::max<std::uint32_t>(1U, static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(chunk_count)))));
    const auto height = std::max<std::uint32_t>(1U, (chunk_count + width - 1U) / width);
    world::ChunkWorld world({population, chunk_count, seed});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingConfig housing_config{}; housing_config.update_period = std::max<std::uint32_t>(1U, period);
    land_use::ResidentialHousingSystem housing(world, housing_config);
    land_use::GeneralizedLandUseConfig land_use_config{}; land_use_config.update_period = std::max<std::uint32_t>(1U, period);
    land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    civic::CivicServiceConfig civic_config{}; civic_config.update_period = 8;
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use, civic_config);
    auto road = transport::RoadNetwork::make_grid(width, height, seed ^ 0x07C0DEULL, transport::SyntheticNetworkProfile::HighCapacity, 1.0);
    civic_system.set_road_network(&road);
    const auto facility_capacity = static_cast<double>(population) / static_cast<double>(facility_count);
    for (std::uint32_t index = 0; index < facility_count; ++index) {
        const auto chunk = world.chunks()[static_cast<std::size_t>((static_cast<std::uint64_t>(index) * 2654435761ULL) % chunk_count)].coord();
        civic_system.create_facility(static_cast<civic::CivicServiceType>(index % civic::CivicServiceTypeCount), chunk, facility_capacity);
    }
    civic::CivicOutcomeConfig outcome_config{}; outcome_config.update_period = std::max<std::uint32_t>(1U, period); outcome_config.economy_feedback_enabled = !disable_feedback;
    civic::CivicOutcomeSystem outcomes(world, civic_system, economy, outcome_config);
    std::vector<std::pair<civic::CivicFacilityId, double>> original_capacities;
    for (const auto& facility : civic_system.facilities()) original_capacities.emplace_back(facility.id, facility.capacity);
    const auto shock_active = education_shock || healthcare_shock;
    const auto effective_shock_end = shock_end == 0U ? ticks : std::min(shock_end, ticks);
    OutcomesBenchmarkResult result{}; result.population = population; result.chunks = chunk_count; result.ticks = ticks; result.period = period;
    result.minimum_human_capital = 1.0; result.minimum_health = 1.0;
    for (std::uint32_t tick = 0; tick < ticks; ++tick) {
        const auto loop_start = std::chrono::steady_clock::now();
        const auto economy_metrics = economy.tick(tick, economy::EconomyMode::Lod);
        result.feedback_ms += economy_metrics.total_ms;
        (void)housing.update(tick, economy);
        (void)land_use.update(tick);
        if (shock_active && tick == shock_start) {
            for (const auto& facility : civic_system.facilities()) {
                const auto education = facility.service == civic::CivicServiceType::Education;
                const auto healthcare = facility.service == civic::CivicServiceType::Healthcare;
                if ((education_shock && education) || (healthcare_shock && healthcare)) civic_system.set_capacity(facility.id, 0.0);
            }
        }
        if (shock_active && tick == effective_shock_end) {
            for (const auto& original : original_capacities) civic_system.set_capacity(original.first, original.second);
        }
        const auto civic_metrics = civic_system.update(tick);
        if (civic_metrics.updated) ++result.civic_updates;
        const auto outcome_metrics = outcomes.update(tick);
        if (outcome_metrics.updated) {
            ++result.outcome_updates;
            result.outcome_update_ms += outcome_metrics.update_ms;
            result.aggregation_ms += outcome_metrics.aggregation_ms;
        }
        const auto& summary = outcomes.summary();
        if (tick == 0U) {
            result.education_service_before = summary.education_service_mean;
            result.healthcare_service_before = summary.healthcare_service_mean;
        }
        if (shock_active && tick >= shock_start && tick < effective_shock_end) {
            result.education_service_during = std::min(result.education_service_during, summary.education_service_mean);
            result.healthcare_service_during = std::min(result.healthcare_service_during, summary.healthcare_service_mean);
        }
        result.minimum_human_capital = std::min(result.minimum_human_capital, summary.human_capital_min);
        result.minimum_health = std::min(result.minimum_health, summary.health_min);
        result.stable = result.stable && economy_metrics.stable && civic_metrics.stable && outcome_metrics.stable && economy.validate_invariants() &&
            civic_system.validate_invariants() && outcomes.validate_invariants() && world.validate_invariants();
        result.closed_loop_ms_per_tick += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loop_start).count();
    }
    const auto& summary = outcomes.summary();
    result.education_service_mean = summary.education_service_mean; result.healthcare_service_mean = summary.healthcare_service_mean;
    result.human_capital_min = summary.human_capital_min; result.human_capital_mean = summary.human_capital_mean; result.human_capital_max = summary.human_capital_max;
    result.health_min = summary.health_min; result.health_mean = summary.health_mean; result.health_max = summary.health_max;
    result.human_capital_modifier = summary.human_capital_modifier[static_cast<std::size_t>(economy::Sector::Services)]; result.health_modifier = summary.health_modifier;
    result.feedback_ms /= static_cast<double>(ticks); result.outcome_update_ms /= std::max<std::uint32_t>(1U, result.outcome_updates);
    result.aggregation_ms /= std::max<std::uint32_t>(1U, result.outcome_updates); result.closed_loop_ms_per_tick /= static_cast<double>(ticks);
    result.memory_bytes = outcomes.state_bytes() + economy.state_bytes() + civic_system.state_bytes();
    result.state_hash = outcomes.state_hash() ^ economy.state_hash() ^ civic_system.state_hash();
    return result;
}

void print_outcomes_result(const OutcomesBenchmarkResult& result, bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"outcomes\",\"population\":{},\"chunks\":{},\"ticks\":{},\"period\":{},\"civic_updates\":{},\"outcome_updates\":{},\"education_service_mean\":{:.6f},\"human_capital_min\":{:.6f},\"human_capital_mean\":{:.6f},\"human_capital_max\":{:.6f},\"human_capital_modifier_services\":{:.6f},\"healthcare_service_mean\":{:.6f},\"health_min\":{:.6f},\"health_mean\":{:.6f},\"health_max\":{:.6f},\"health_modifier\":{:.6f},\"education_service_before\":{:.6f},\"education_service_during\":{:.6f},\"healthcare_service_before\":{:.6f},\"healthcare_service_during\":{:.6f},\"minimum_human_capital\":{:.6f},\"minimum_health\":{:.6f},\"outcome_update_ms\":{:.6f},\"aggregation_ms\":{:.6f},\"economy_feedback_ms\":{:.6f},\"closed_loop_per_tick_ms\":{:.6f},\"memory_bytes\":{},\"stable\":{},\"state_hash\":\"{:016x}\"}}\n",
            result.population, result.chunks, result.ticks, result.period, result.civic_updates, result.outcome_updates,
            result.education_service_mean, result.human_capital_min, result.human_capital_mean, result.human_capital_max, result.human_capital_modifier,
            result.healthcare_service_mean, result.health_min, result.health_mean, result.health_max, result.health_modifier,
            result.education_service_before, result.education_service_during, result.healthcare_service_before, result.healthcare_service_during,
            result.minimum_human_capital, result.minimum_health, result.outcome_update_ms, result.aggregation_ms, result.feedback_ms,
            result.closed_loop_ms_per_tick, result.memory_bytes, result.stable, result.state_hash);
    } else {
        std::cout << "workload: outcomes\npopulation/chunks/ticks/period: " << result.population << '/' << result.chunks << '/' << result.ticks << '/' << result.period
            << "\nEducation service / HC min-mean-max: " << result.education_service_mean << " / " << result.human_capital_min << '/' << result.human_capital_mean << '/' << result.human_capital_max
            << "\nHealthcare service / Health min-mean-max: " << result.healthcare_service_mean << " / " << result.health_min << '/' << result.health_mean << '/' << result.health_max
            << "\nHC Services modifier / Health modifier: " << result.human_capital_modifier << '/' << result.health_modifier
            << "\noutcome update / aggregation / economy feedback / closed loop ms: " << result.outcome_update_ms << '/' << result.aggregation_ms << '/' << result.feedback_ms << '/' << result.closed_loop_ms_per_tick
            << "\nmemory bytes: " << result.memory_bytes << " stable: " << result.stable << " state hash: " << std::format("{:016x}\n", result.state_hash);
    }
}

struct RailBenchmarkResult {
    std::uint32_t stations = 0;
    std::uint32_t services = 0;
    std::uint32_t edges = 0;
    std::uint32_t trainsets = 0;
    double headway = 0.0;
    double waiting = 0.0;
    double load_factor = 0.0;
    double mode_share = 0.0;
    double operations_ms = 0.0;
    std::uint64_t state_hash = 0;
    bool stable = false;
};

RailBenchmarkResult run_rail_benchmark(std::uint32_t station_count, std::uint32_t ticks) {
    using namespace metroplex;
    if (station_count < 3U || ticks == 0U) throw std::invalid_argument("rail requires at least 3 stations and one tick");
    terrain::TerrainConfig config{}; config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config); terrain.update_residency(static_cast<double>(station_count), 2.0, 2U);
    terrain::HydrologySystem hydrology; const auto& hydro = hydrology.rebuild(terrain);
    const auto water = terrain::WaterGeographySnapshot::build(terrain, hydro);
    rail::RailNetwork network;
    std::vector<rail::RailStationId> stations;
    std::vector<rail::RailEdgeId> edges;
    for (std::uint32_t index = 0; index < station_count; ++index) {
        const double x = static_cast<double>(index) * 2.0 + 1.0;
        stations.push_back(network.add_station(x, 2.0, "S" + std::to_string(index), terrain));
        if (index > 0U) edges.push_back(network.build_track({x - 2.0, 2.0, x, 2.0}, terrain, &water).edge);
    }
    const auto depot = network.add_depot(1.0, 2.0, terrain, 16U);
    const auto local = network.create_service("Local", rail::RailServiceType::Local, stations, edges);
    const auto rapid = network.create_service("Rapid", rail::RailServiceType::Rapid, stations, edges);
    (void)network.assign_depot(local, depot); (void)network.assign_depot(rapid, depot);
    (void)network.assign_trainsets(local, 4U); (void)network.assign_trainsets(rapid, 2U);
    std::vector<std::uint8_t> rapid_pattern(stations.size(), 0U); for (std::size_t i = 0; i < rapid_pattern.size(); i += 2U) rapid_pattern[i] = 1U; rapid_pattern.back() = 1U;
    (void)network.set_service_pattern(rapid, rapid_pattern);
    (void)network.set_service_state(local, rail::RailOperatingState::Active); (void)network.set_service_state(rapid, rail::RailOperatingState::Active);
    for (std::uint32_t tick = 0; tick < ticks; ++tick) network.tick(tick);
    const auto& metrics = network.metrics();
    return {station_count, static_cast<std::uint32_t>(network.services().size()), static_cast<std::uint32_t>(network.edges().size()), 6U,
        metrics.mean_headway_minutes, metrics.mean_waiting_time_minutes, metrics.mean_load_factor, metrics.rail_mode_share,
        metrics.operations_ms, network.state_hash(), network.validate_invariants()};
}

void print_rail_result(const RailBenchmarkResult& result, bool json) {
    if (json) std::cout << std::format("{{\"workload\":\"rail\",\"stations\":{},\"services\":{},\"edges\":{},\"trainsets\":{},\"mean_headway_minutes\":{:.6f},\"mean_waiting_time_minutes\":{:.6f},\"mean_load_factor\":{:.6f},\"rail_mode_share\":{:.6f},\"operations_ms\":{:.6f},\"state_hash\":\"{:016x}\",\"stable\":{}}}\n", result.stations, result.services, result.edges, result.trainsets, result.headway, result.waiting, result.load_factor, result.mode_share, result.operations_ms, result.state_hash, result.stable);
    else std::cout << "workload: rail\nstations/services/edges/trainsets: " << result.stations << '/' << result.services << '/' << result.edges << '/' << result.trainsets << "\nheadway/wait/load/mode share: " << result.headway << '/' << result.waiting << '/' << result.load_factor << '/' << result.mode_share << "\noperations ms: " << result.operations_ms << "\nstate hash/stable: " << std::format("{:016x}", result.state_hash) << '/' << result.stable << '\n';
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage: metroplex_benchmark <population|buildings|building_development|lifecycle|roads|rail|chunks|economy|land_use|land_value|zoning|civic|outcomes|mobility|transport_demand|municipal_finance|road_network|road_edit|road_mesh|terrain|terrain_blueprint|terrain_blueprint_heightfield|terrain_edit|structures|hydrology|water|sewage|utility_only|power|combined_utility|integrated_utility|infrastructure_feedback|housing|network_assignment|congestion_assignment|chunk_lookup|population_fidelity> <count> [--json] [--threads N]\n"
                     "       metroplex_benchmark chunks 1024 --population 10000000 [--ticks N] [--hot N] [--warm N]\n"
                     "       metroplex_benchmark economy 10000000 --chunks 4096 --ticks 10000 --warm-period 4 --cold-period 16 [--warm-substeps N --cold-substeps N] [--supply-shock|--demand-shock]\n"
                     "       metroplex_benchmark mobility 10000000 --chunks 4096 --ticks 1000 --refresh-period 8 --top-k 8 [--local-assignment-ratio 0.70] [--employment-shock|--population-shock|--trade-shock]\n"
                     "       metroplex_benchmark transport_demand 10000000 --chunks 4096 --ticks 1000 --grid 64 --iterations 8 [--threads 1|4|12] [--json]\n"
                     "       metroplex_benchmark network_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 [--routing-strategy per-od|origin-grouped] [--network-change-tick N]\n"
                     "       metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --iterations 8 [--threads 1|4|12] [--capacity-profile extreme|low|balanced|high|hierarchical] [--capacity-scale N]\n"
                     "       metroplex_benchmark road_network 100000 --fixture benchmark|irregular|bridge [--seed N] [--json]\n"
                     "       metroplex_benchmark rail 128 --ticks 1000 [--json]\n"
                     "       metroplex_benchmark road_edit 100000 --pattern sequential|many|intersection-heavy|long|curve [--operations N] [--crossings 1..1000] [--seed N] [--json]\n"
                     "       metroplex_benchmark road_mesh 100000 --pattern straight|curve-heavy|churn [--operations 1..10000] [--json]\n"
                     "       metroplex_benchmark terrain 1000000 --fixture flat|rolling|ridge|mountainous|coastal|river-valley [--seed N] [--json]\n"
                     "       metroplex_benchmark terrain_blueprint 16 --preset <river-terrace|mountain-basin|lakeside-basin> --seed 1000 --extent 8192 --map-resolution 256 --output build/terrain-blueprint-audit [--json]\n"
                     "       metroplex_benchmark terrain_blueprint_heightfield 100000 --seed 1000 [--json]\n"
                     "       metroplex_benchmark terrain_edit 100000 [--json]\n"
                     "       metroplex_benchmark structures 100000 [--json]\n"
                     "       metroplex_benchmark hydrology 100000 [--json]\n"
                     "       metroplex_benchmark water 100000 [--json]\n"
                     "       metroplex_benchmark sewage 100000 [--json]\n"
                     "       metroplex_benchmark utility_only 100000000 --chunks 65536 [--json]\n"
                     "       metroplex_benchmark power 10000000 --chunks 4096 --ticks 128 --utility-period 8 [--json]\n"
                     "       metroplex_benchmark combined_utility 10000000 --chunks 4096 --ticks 128 --utility-period 8 [--json]\n"
                     "       metroplex_benchmark infrastructure_feedback 10000000 --chunks 4096 --ticks 512 --utility-period 8 [--feedback-floor 0.40 --degradation-rate 0.12 --recovery-rate 0.05] [--json]\n"
                     "       metroplex_benchmark buildings 10000000 --chunks 4096 --ticks 1 [--json]\n"
                     "       metroplex_benchmark building_development 10000000 --chunks 4096 --ticks 10000 [--json]\n"
                     "       metroplex_benchmark lifecycle 10000000 --population 10000000 --chunks 1024 --ticks 10000 --scenario \"Baseline Growth\" [--json]\n"
                     "       metroplex_benchmark housing 10000000 --chunks 4096 --ticks 10000 [--json]\n"
                     "       metroplex_benchmark migration 10000000 --chunks 4096 --ticks 1000 [--json]\n"
                     "       metroplex_benchmark land_use 10000000 --chunks 4096 --ticks 10000 [--demand-shock|--supply-shock] [--json]\n"
                     "       metroplex_benchmark land_value 10000000 --chunks 4096 --ticks 10000 [--demand-shock|--supply-shock] [--json]\n"
                     "       metroplex_benchmark zoning 10000000 --chunks 4096 --ticks 10000 --designations 1024 [--demand-shock|--supply-shock] [--json]\n"
                     "       metroplex_benchmark civic 10000000 --chunks 4096 --facilities 100 --ticks 1000 --refresh-period 8 [--network-change-tick N] [--capacity-change-tick N] [--capacity-multiplier N] [--json]\n"
                     "       metroplex_benchmark outcomes 10000000 --chunks 4096 --facilities 100 --ticks 1000 --period 8 [--education-shock|--healthcare-shock|--combined-outcome-shock] [--shock-start N --shock-end N] [--disable-outcome-feedback] [--json]\n"
                     "       metroplex_benchmark save_load 100000 --population 100000 --chunks 64 --ticks 1000 [--json]\n"
                     "       metroplex_benchmark municipal_finance 10000000 --chunks 4096 --ticks 1000 [--json]\n"
                     "       metroplex_benchmark integrated_utility 10000000 --chunks 4096 --ticks 128 --utility-period 8 [--json]\n"
                     "         [--road-mode-share N --vehicle-occupancy N --freight-road-factor N --transport-interval-ticks N]\n"
                     "       metroplex_benchmark population_fidelity 10000000 --chunks 4096 --ticks 10000 --warm-period 4 --cold-period 16 [--disable-migration|--disable-employment|--disable-income]\n";
        return 2;
    }
    try {
        std::size_t count_end = 0;
        const auto count = std::stoull(argv[2], &count_end);
        if (count_end != std::string(argv[2]).size()) throw std::runtime_error("invalid count");
        bool json = false;
        std::size_t threads = 1;
        std::uint64_t population = 10'000'000ULL;
        bool population_override = false;
        std::uint32_t fidelity_chunks = 1024;
        std::uint64_t seed = 12345;
        std::uint32_t ticks = 16;
        std::uint32_t zoning_designations = 16;
        std::uint32_t civic_facilities = 100;
        std::uint32_t warm_period = 4;
        std::uint32_t cold_period = 16;
        std::uint32_t warm_substeps = 1;
        std::uint32_t cold_substeps = 1;
        std::uint32_t refresh_period = 1;
        std::uint32_t utility_solve_period = 8;
        std::uint32_t network_grid = 64;
        std::string road_fixture = "benchmark";
        std::string blueprint_preset = "river-terrace";
        double blueprint_extent = 8'192.0;
        std::uint32_t blueprint_map_resolution = 256U;
        std::filesystem::path blueprint_output = "build/terrain-blueprint-audit";
        std::string road_edit_pattern = "sequential";
        std::uint32_t road_edit_operations = 16;
        std::uint32_t road_edit_crossings = 32;
        std::uint32_t network_change_tick = std::numeric_limits<std::uint32_t>::max();
        metroplex::transport::RoutingStrategy network_strategy = metroplex::transport::RoutingStrategy::OriginGrouped;
        bool network_path_cache = true;
        std::uint32_t congestion_iterations = 8;
        double congestion_alpha = 0.15;
        double congestion_beta = 4.0;
        double congestion_cost_ceiling = 1.0e6;
        double road_mode_share = 0.65;
        double vehicle_occupancy = 1.25;
        double freight_equivalent_factor = 0.25;
        std::uint32_t transport_interval_ticks = 1;
        metroplex::transport::SyntheticNetworkProfile capacity_profile = metroplex::transport::SyntheticNetworkProfile::ExtremeOverload;
        double capacity_scale = 1.0;
        double convergence_threshold = 0.0;
        std::uint32_t capacity_change_tick = std::numeric_limits<std::uint32_t>::max();
        double capacity_multiplier = 0.5;
        std::uint32_t candidate_radius = 4;
        std::uint32_t top_k_destinations = 8;
        std::uint32_t major_center_count = 16;
        bool include_major_centers = true;
        double local_assignment_ratio = 0.70;
        bool enable_trade = true;
        bool enable_price_feedback = true;
        bool enable_inventory_feedback = true;
        bool enable_production_response = true;
        bool enable_migration = true;
        bool enable_employment = true;
        bool enable_income = true;
        bool supply_shock = false;
        bool demand_shock = false;
        bool employment_shock = false;
        bool population_shock = false;
        bool trade_shock = false;
        bool education_shock = false;
        bool healthcare_shock = false;
        bool combined_outcome_shock = false;
        bool disable_outcome_feedback = false;
        std::uint32_t shock_chunk = 0;
        std::uint32_t shock_start = 0;
        std::uint32_t shock_end = 0;
        double shock_multiplier = 1.0;
        double feedback_floor = 0.40;
        double feedback_degradation_rate = 0.12;
        double feedback_recovery_rate = 0.05;
        std::string lifecycle_scenario = "Baseline Growth";
        std::uint32_t hot_count = count <= 1024 ? 1U : 9U;
        std::uint32_t warm_count = count <= 1024 ? 8U : 40U;
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--json") json = true;
            else if (std::string(argv[i]) == "--threads" && i + 1 < argc) threads = std::stoull(argv[++i]);
            else if (std::string(argv[i]) == "--population" && i + 1 < argc) { population = std::stoull(argv[++i]); population_override = true; }
            else if (std::string(argv[i]) == "--ticks" && i + 1 < argc) ticks = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--designations" && i + 1 < argc) zoning_designations = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--facilities" && i + 1 < argc) civic_facilities = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--hot" && i + 1 < argc) hot_count = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--warm" && i + 1 < argc) warm_count = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--chunks" && i + 1 < argc) fidelity_chunks = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--seed" && i + 1 < argc) seed = std::stoull(argv[++i]);
            else if (std::string(argv[i]) == "--warm-period" && i + 1 < argc) warm_period = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--cold-period" && i + 1 < argc) cold_period = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--warm-substeps" && i + 1 < argc) warm_substeps = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--cold-substeps" && i + 1 < argc) cold_substeps = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--refresh-period" && i + 1 < argc) refresh_period = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--period" && i + 1 < argc) refresh_period = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--utility-period" && i + 1 < argc) utility_solve_period = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--grid" && i + 1 < argc) network_grid = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--fixture" && i + 1 < argc) road_fixture = argv[++i];
            else if (std::string(argv[i]) == "--preset" && i + 1 < argc) blueprint_preset = argv[++i];
            else if (std::string(argv[i]) == "--extent" && i + 1 < argc) blueprint_extent = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--map-resolution" && i + 1 < argc) blueprint_map_resolution = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--output" && i + 1 < argc) blueprint_output = argv[++i];
            else if (std::string(argv[i]) == "--pattern" && i + 1 < argc) road_edit_pattern = argv[++i];
            else if (std::string(argv[i]) == "--operations" && i + 1 < argc) road_edit_operations = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--crossings" && i + 1 < argc) road_edit_crossings = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--network-change-tick" && i + 1 < argc) network_change_tick = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--routing-strategy" && i + 1 < argc) {
                const auto value = std::string(argv[++i]);
                if (value == "per-od") network_strategy = metroplex::transport::RoutingStrategy::PerOD;
                else if (value == "origin-grouped") network_strategy = metroplex::transport::RoutingStrategy::OriginGrouped;
                else throw std::runtime_error("routing strategy must be per-od or origin-grouped");
            }
            else if (std::string(argv[i]) == "--disable-path-cache") network_path_cache = false;
            else if (std::string(argv[i]) == "--iterations" && i + 1 < argc) congestion_iterations = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--alpha" && i + 1 < argc) congestion_alpha = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--beta" && i + 1 < argc) congestion_beta = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--cost-ceiling" && i + 1 < argc) congestion_cost_ceiling = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--freight-equivalent" && i + 1 < argc) freight_equivalent_factor = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--freight-road-factor" && i + 1 < argc) freight_equivalent_factor = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--road-mode-share" && i + 1 < argc) road_mode_share = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--vehicle-occupancy" && i + 1 < argc) vehicle_occupancy = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--transport-interval-ticks" && i + 1 < argc) transport_interval_ticks = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--capacity-profile" && i + 1 < argc) capacity_profile = parse_synthetic_profile(argv[++i]);
            else if (std::string(argv[i]) == "--capacity-scale" && i + 1 < argc) capacity_scale = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--convergence-threshold" && i + 1 < argc) convergence_threshold = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--capacity-change-tick" && i + 1 < argc) capacity_change_tick = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--capacity-multiplier" && i + 1 < argc) capacity_multiplier = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--candidate-radius" && i + 1 < argc) candidate_radius = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--top-k" && i + 1 < argc) top_k_destinations = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--major-centers" && i + 1 < argc) major_center_count = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--disable-major-centers") include_major_centers = false;
            else if (std::string(argv[i]) == "--local-assignment-ratio" && i + 1 < argc) local_assignment_ratio = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--disable-trade") enable_trade = false;
            else if (std::string(argv[i]) == "--disable-price-feedback") enable_price_feedback = false;
            else if (std::string(argv[i]) == "--disable-inventory-feedback") enable_inventory_feedback = false;
            else if (std::string(argv[i]) == "--disable-production-response") enable_production_response = false;
            else if (std::string(argv[i]) == "--disable-migration") enable_migration = false;
            else if (std::string(argv[i]) == "--disable-employment") enable_employment = false;
            else if (std::string(argv[i]) == "--disable-income") enable_income = false;
            else if (std::string(argv[i]) == "--supply-shock") { supply_shock = true; shock_multiplier = 0.35; }
            else if (std::string(argv[i]) == "--demand-shock") { demand_shock = true; shock_multiplier = 1.80; }
            else if (std::string(argv[i]) == "--employment-shock") { employment_shock = true; shock_multiplier = 0.35; }
            else if (std::string(argv[i]) == "--population-shock") { population_shock = true; shock_multiplier = 1.80; }
            else if (std::string(argv[i]) == "--trade-shock") { trade_shock = true; shock_multiplier = 0.35; }
            else if (std::string(argv[i]) == "--education-shock") education_shock = true;
            else if (std::string(argv[i]) == "--healthcare-shock") healthcare_shock = true;
            else if (std::string(argv[i]) == "--combined-outcome-shock") { education_shock = true; healthcare_shock = true; combined_outcome_shock = true; }
            else if (std::string(argv[i]) == "--disable-outcome-feedback") disable_outcome_feedback = true;
            else if (std::string(argv[i]) == "--shock-chunk" && i + 1 < argc) shock_chunk = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--shock-start" && i + 1 < argc) shock_start = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--shock-end" && i + 1 < argc) shock_end = std::stoul(argv[++i]);
            else if (std::string(argv[i]) == "--shock-multiplier" && i + 1 < argc) shock_multiplier = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--feedback-floor" && i + 1 < argc) feedback_floor = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--degradation-rate" && i + 1 < argc) feedback_degradation_rate = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--recovery-rate" && i + 1 < argc) feedback_recovery_rate = std::stod(argv[++i]);
            else if (std::string(argv[i]) == "--scenario" && i + 1 < argc) lifecycle_scenario = argv[++i];
            else throw std::runtime_error(std::string("unknown option: ") + argv[i]);
        }
        const std::string workload = argv[1];
        if (workload != "population" && workload != "buildings" && workload != "building_development" && workload != "lifecycle" && workload != "roads" && workload != "rail" && workload != "chunks" && workload != "economy" && workload != "land_use" && workload != "land_value" && workload != "zoning" && workload != "civic" && workload != "outcomes" && workload != "save_load" && workload != "mobility" && workload != "transport_demand" && workload != "municipal_finance" && workload != "road_network" && workload != "road_edit" && workload != "road_mesh" && workload != "terrain" && workload != "terrain_blueprint" && workload != "terrain_blueprint_heightfield" && workload != "terrain_edit" && workload != "structures" && workload != "hydrology" && workload != "water" && workload != "sewage" && workload != "utility_only" && workload != "power" && workload != "combined_utility" && workload != "integrated_utility" && workload != "infrastructure_feedback" && workload != "housing" && workload != "migration" && workload != "network_assignment" && workload != "congestion_assignment" && workload != "chunk_lookup" && workload != "population_fidelity") throw std::runtime_error("unknown workload");
        if (workload == "chunk_lookup") {
            if (count > std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("chunk count exceeds uint32 range");
            run_chunk_lookup_benchmark(static_cast<std::uint32_t>(count), json);
        } else if (workload == "population_fidelity") {
            const auto fidelity_hot = fidelity_chunks <= 1024U ? 1U : 9U;
            const auto fidelity_warm = fidelity_chunks <= 1024U ? 8U : 40U;
            print_population_fidelity(run_population_fidelity(count, fidelity_chunks, ticks, seed, fidelity_hot, fidelity_warm,
                warm_period, cold_period, enable_migration, enable_employment, enable_income), json);
        } else if (workload == "chunks") {
            print_chunk_result(run_chunk_benchmark(static_cast<std::uint32_t>(count), population, hot_count, warm_count, ticks, threads), json);
        } else if (workload == "economy") {
            metroplex::economy::EconomyShock shock{};
            shock.kind = supply_shock ? metroplex::economy::ShockKind::Supply : demand_shock ? metroplex::economy::ShockKind::Demand : metroplex::economy::ShockKind::None;
            shock.chunk_index = shock_chunk;
            shock.first_tick = shock_start;
            shock.last_tick = shock_end == 0 ? std::max<std::uint32_t>(shock_start, ticks / 2) : shock_end;
            shock.multiplier = shock_multiplier;
            const auto economy_population = population_override ? population : count;
            print_economy_result_detailed(run_economy_benchmark(economy_population, fidelity_chunks, ticks, seed, threads, warm_period, cold_period,
                warm_substeps, cold_substeps, enable_trade, enable_price_feedback, enable_inventory_feedback, enable_production_response,
                fidelity_chunks <= 1024U ? 1U : 9U, fidelity_chunks <= 1024U ? 8U : 40U, shock), json);
        } else if (workload == "land_use") {
            const auto land_use_population = population_override ? population : count;
            const auto land_use_shock_multiplier = demand_shock || supply_shock ? shock_multiplier : 1.0;
            print_land_use_result(run_land_use_benchmark(land_use_population, fidelity_chunks, ticks, seed,
                demand_shock, supply_shock, shock_chunk, land_use_shock_multiplier), json);
        } else if (workload == "land_value") {
            const auto land_value_population = population_override ? population : count;
            const auto land_value_shock_multiplier = demand_shock || supply_shock ? shock_multiplier : 1.0;
            print_land_value_result(run_land_value_benchmark(land_value_population, fidelity_chunks, ticks, seed,
                demand_shock, supply_shock, shock_chunk, land_value_shock_multiplier), json);
        } else if (workload == "zoning") {
            const auto zoning_population = population_override ? population : count;
            const auto zoning_shock_multiplier = demand_shock || supply_shock ? shock_multiplier : 1.0;
            print_zoning_result(run_zoning_benchmark(zoning_population, fidelity_chunks, ticks, seed, zoning_designations,
                demand_shock, supply_shock, shock_chunk, zoning_shock_multiplier), json);
        } else if (workload == "civic") {
            const auto civic_population = population_override ? population : count;
            print_civic_result(run_civic_benchmark(civic_population, fidelity_chunks, ticks, seed, civic_facilities, refresh_period,
                network_change_tick, capacity_change_tick, capacity_multiplier), json);
        } else if (workload == "outcomes") {
            const auto outcomes_population = population_override ? population : count;
            print_outcomes_result(run_outcomes_benchmark(outcomes_population, fidelity_chunks, ticks, seed, refresh_period, civic_facilities,
                education_shock || combined_outcome_shock, healthcare_shock || combined_outcome_shock, shock_start, shock_end, disable_outcome_feedback), json);
        } else if (workload == "save_load") {
            const auto save_population = population_override ? population : count;
            print_save_load_result(run_save_load_benchmark(save_population, fidelity_chunks, ticks, seed), json);
        } else if (workload == "building_development") {
            const auto development_population = population_override ? population : count;
            print_building_development_result(run_building_development_benchmark(development_population, fidelity_chunks, ticks, seed), json);
        } else if (workload == "lifecycle") {
            const auto lifecycle_population = population_override ? population : count;
            constexpr std::array all_scenarios{
                LifecycleScenario::BaselineGrowth, LifecycleScenario::MatureStableCity, LifecycleScenario::HousingBoom,
                LifecycleScenario::EconomicRecession, LifecycleScenario::IndustrialDecline, LifecycleScenario::InfrastructureConstraint,
                LifecycleScenario::TrafficCrisis, LifecycleScenario::FreightCrisis, LifecycleScenario::FiscalCrisis,
                LifecycleScenario::BoomBustRecovery, LifecycleScenario::RegionalDivergence, LifecycleScenario::LongTermEquilibrium};
            if (lifecycle_scenario == "all") {
                bool all_passed = true;
                for (const auto scenario : all_scenarios) { const auto result = run_lifecycle_scenario(scenario, lifecycle_population, fidelity_chunks, ticks, seed); print_lifecycle_result(result, json); all_passed = all_passed && result.pass; }
                if (!all_passed) throw std::runtime_error("one or more lifecycle scenarios failed");
            } else {
                print_lifecycle_result(run_lifecycle_scenario(parse_lifecycle_scenario(lifecycle_scenario), lifecycle_population, fidelity_chunks, ticks, seed), json);
            }
        } else if (workload == "transport_demand") {
            const auto transport_population = population_override ? population : count;
            const auto profile = capacity_profile;
            print_transport_demand_result(run_transport_demand_benchmark(transport_population, fidelity_chunks, ticks, seed, threads,
                network_grid, refresh_period, congestion_iterations, profile, capacity_scale, candidate_radius, top_k_destinations,
                major_center_count, local_assignment_ratio), json);
        } else if (workload == "municipal_finance") {
            const auto finance_population = population_override ? population : count;
            print_municipal_finance_result(run_municipal_finance_benchmark(finance_population, fidelity_chunks, ticks, seed), json);
        } else if (workload == "mobility") {
            if ((employment_shock ? 1 : 0) + (population_shock ? 1 : 0) + (trade_shock ? 1 : 0) > 1) throw std::runtime_error("mobility accepts only one shock kind");
            metroplex::transport::MobilityConfig mobility_config{};
            mobility_config.refresh_period = refresh_period;
            mobility_config.candidate_radius = candidate_radius;
            mobility_config.top_k_destinations = top_k_destinations;
            mobility_config.major_center_count = major_center_count;
            mobility_config.include_major_centers = include_major_centers;
            mobility_config.local_assignment_ratio = local_assignment_ratio;
            const auto effective_shock_end = shock_end == 0 ? std::max<std::uint32_t>(shock_start, ticks / 2) : shock_end;
            metroplex::transport::MobilityShock mobility_shock{};
            metroplex::economy::EconomyShock economy_shock{};
            std::string mobility_shock_name = "none";
            if (employment_shock) {
                mobility_shock.kind = metroplex::transport::MobilityShockKind::Employment;
                mobility_shock_name = "employment";
            } else if (population_shock) {
                mobility_shock.kind = metroplex::transport::MobilityShockKind::Population;
                mobility_shock_name = "population";
            } else if (trade_shock) {
                economy_shock.kind = metroplex::economy::ShockKind::Supply;
                economy_shock.sector = metroplex::economy::Sector::Food;
                mobility_shock_name = "trade";
            }
            mobility_shock.chunk_index = shock_chunk;
            mobility_shock.first_tick = shock_start;
            mobility_shock.last_tick = effective_shock_end;
            mobility_shock.multiplier = shock_multiplier;
            economy_shock.chunk_index = shock_chunk;
            economy_shock.first_tick = shock_start;
            economy_shock.last_tick = effective_shock_end;
            economy_shock.multiplier = shock_multiplier;
            const auto mobility_population = population_override ? population : count;
            print_mobility_result(run_mobility_benchmark(mobility_population, fidelity_chunks, ticks, seed, threads, mobility_config,
                fidelity_chunks <= 1024U ? 1U : 9U, fidelity_chunks <= 1024U ? 8U : 40U, mobility_shock, economy_shock, mobility_shock_name), json);
        } else if (workload == "rail") {
            print_rail_result(run_rail_benchmark(static_cast<std::uint32_t>(count), ticks), json);
        } else if (workload == "road_network") {
            print_road_network_result(run_road_network_benchmark(count, seed, road_fixture), json);
        } else if (workload == "road_edit") {
            print_road_edit_result(run_road_edit_benchmark(count, seed, road_edit_operations, road_edit_pattern, road_edit_crossings), json);
        } else if (workload == "road_mesh") {
            print_road_mesh_result(run_road_mesh_benchmark(count, road_edit_operations, road_edit_pattern), json);
        } else if (workload == "terrain") {
            print_terrain_result(run_terrain_benchmark(count, seed, road_fixture), json);
        } else if (workload == "terrain_blueprint") {
            if (count > 256U) throw std::runtime_error("terrain blueprint seed count must be in [1, 256]");
            metroplex::benchmark::TerrainBlueprintBatchOptions options{};
            options.seed_count = static_cast<std::uint32_t>(count);
            options.first_seed = seed;
            options.preset = blueprint_preset;
            options.extent = blueprint_extent;
            options.map_resolution = blueprint_map_resolution;
            options.output_directory = blueprint_output;
            const auto report = metroplex::benchmark::run_terrain_blueprint_batch(options);
            metroplex::benchmark::print_terrain_blueprint_batch(report, json);
            if (!report.hard_pass) throw std::runtime_error("terrain blueprint hard checks failed");
        } else if (workload == "terrain_blueprint_heightfield") {
            const auto report = metroplex::benchmark::run_terrain_blueprint_heightfield(count, seed);
            metroplex::benchmark::print_terrain_blueprint_heightfield(report, json);
            if (!report.hard_pass) throw std::runtime_error("terrain blueprint heightfield hard checks failed");
        } else if (workload == "terrain_edit") {
            print_terrain_edit_result(run_terrain_edit_benchmark(count), json);
        } else if (workload == "structures") {
            print_structure_result(run_structure_benchmark(count), json);
        } else if (workload == "hydrology") {
            std::vector<HydrologyBenchmarkSample> samples;
            for (const auto pages : std::array<std::uint64_t, 3>{{1'000U, 10'000U, 100'000U}}) samples.push_back(run_hydrology_sample(pages));
            print_hydrology_result(samples, json);
        } else if (workload == "water" || workload == "sewage") {
            std::vector<UtilityBenchmarkSample> samples;
            for (const auto nodes : std::array<std::uint64_t, 3>{{1'000U, 10'000U, 100'000U}}) samples.push_back(run_utility_sample(nodes, workload == "sewage"));
            print_utility_result(samples, workload == "sewage", json);
        } else if (workload == "utility_only") {
            print_utility_only_result(run_utility_only_benchmark(population_override ? population : count, fidelity_chunks), json);
        } else if (workload == "integrated_utility") {
            const auto integrated_population = population_override ? population : count;
            print_integrated_utility_result(run_integrated_utility_benchmark(integrated_population, fidelity_chunks, ticks, utility_solve_period, seed), json);
        } else if (workload == "power") {
            const auto power_population = population_override ? population : count;
            print_power_result(run_power_benchmark(power_population, fidelity_chunks, ticks, utility_solve_period, seed), json);
        } else if (workload == "combined_utility") {
            const auto combined_population = population_override ? population : count;
            print_combined_utility_result(run_combined_utility_benchmark(combined_population, fidelity_chunks, ticks, utility_solve_period, seed), json);
        } else if (workload == "infrastructure_feedback") {
            const auto feedback_population = population_override ? population : count;
            print_infrastructure_feedback_result(run_infrastructure_feedback_benchmark(feedback_population, fidelity_chunks, ticks, utility_solve_period, seed,
                feedback_floor, feedback_degradation_rate, feedback_recovery_rate), json);
        } else if (workload == "buildings") {
            const auto building_population = population_override ? population : count;
            print_building_projection_result(run_building_projection_benchmark(building_population, fidelity_chunks, ticks, seed), json);
        } else if (workload == "housing") {
            const auto housing_population = population_override ? population : count;
            const auto housing_shock_multiplier = demand_shock || supply_shock ? shock_multiplier : 1.0;
            print_housing_result(run_housing_benchmark(housing_population, fidelity_chunks, ticks, seed,
                demand_shock, supply_shock, shock_chunk, housing_shock_multiplier, shock_start, shock_end), json);
        } else if (workload == "migration") {
            const auto migration_population = population_override ? population : count;
            print_migration_result(run_migration_benchmark(migration_population, fidelity_chunks, ticks, seed), json);
        } else if (workload == "network_assignment") {
            const auto network_population = population_override ? population : count;
            print_network_assignment_result(run_network_assignment_benchmark(network_population, fidelity_chunks, ticks, seed, threads,
                network_grid, refresh_period, network_strategy, network_path_cache, network_change_tick), json);
        } else if (workload == "congestion_assignment") {
            const auto congestion_population = population_override ? population : count;
            metroplex::transport::CongestionConfig congestion_config{};
            congestion_config.alpha = congestion_alpha;
            congestion_config.beta = congestion_beta;
            congestion_config.cost_ceiling = congestion_cost_ceiling;
            congestion_config.road_mode_share = road_mode_share;
            congestion_config.vehicle_occupancy = vehicle_occupancy;
            congestion_config.freight_equivalent_factor = freight_equivalent_factor;
            congestion_config.transport_interval_ticks = transport_interval_ticks;
            congestion_config.max_iterations = congestion_iterations;
            congestion_config.convergence_threshold = convergence_threshold;
            congestion_config.threads = threads;
            congestion_config.enable_path_cache = network_path_cache;
            print_congestion_result(run_congestion_benchmark(congestion_population, fidelity_chunks, ticks, seed, threads, network_grid,
                refresh_period, congestion_config, network_change_tick, capacity_change_tick, capacity_multiplier, capacity_profile, capacity_scale), json);
        } else {
            print_result(run_simple_benchmark(workload, count, threads), json);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "benchmark error: " << error.what() << '\n';
        return 1;
    }
}
