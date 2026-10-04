#include "engine/graphics/road_render.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

// Keep the regression independent of machine speed: a rejected corner must
// not allocate a support snapshot proportional to the unrelated page mesh.
namespace {
thread_local bool measure_allocations = false;
thread_local std::size_t allocation_calls = 0;
thread_local std::size_t allocation_bytes = 0;
}
void* operator new(std::size_t size) {
    if (void* memory = std::malloc(size == 0 ? 1 : size)) {
        if (measure_allocations) { ++allocation_calls; allocation_bytes += size; }
        return memory;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
#if defined(_MSC_VER)
#define WIRE_TEST_NOINLINE __declspec(noinline)
#elif defined(__GNUC__)
#define WIRE_TEST_NOINLINE __attribute__((noinline))
#else
#define WIRE_TEST_NOINLINE
#endif
WIRE_TEST_NOINLINE void operator delete(void* memory) noexcept { std::free(memory); }
WIRE_TEST_NOINLINE void operator delete[](void* memory) noexcept { std::free(memory); }
WIRE_TEST_NOINLINE void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
WIRE_TEST_NOINLINE void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }
#undef WIRE_TEST_NOINLINE

namespace {
using namespace metroplex;
using Mesh = graphics::RoadRenderMesh;
using Anchor = graphics::RoadUtilityPoleAnchor;
using Point = transport::RoadGeometryPoint;
using Clock = std::chrono::steady_clock;
std::filesystem::path dump_directory;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct AllocationSample { std::size_t calls, bytes; double ms; };
template<class T> void dump_vector(std::ofstream& file, const std::vector<T>& data) {
    const auto size = data.size();
    file.write(reinterpret_cast<const char*>(&size), sizeof(size));
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size() * sizeof(T)));
}
void dump_mesh(const Mesh& mesh, std::string_view name) {
    if (dump_directory.empty()) return;
    std::ofstream file(dump_directory / (std::string(name) + ".bin"), std::ios::binary);
    dump_vector(file, mesh.vertices); dump_vector(file, mesh.indices); dump_vector(file, mesh.structural_values);
    file.close();
    require(static_cast<bool>(file), "mesh dump failed");
}
template<class Work> AllocationSample measure(Work work) {
    allocation_calls = allocation_bytes = 0;
    const auto start = Clock::now();
    measure_allocations = true;
    try { work(); } catch (...) { measure_allocations = false; throw; }
    measure_allocations = false;
    return {allocation_calls, allocation_bytes,
        std::chrono::duration<double, std::milli>(Clock::now() - start).count()};
}
void quad(Mesh& mesh, float x, float z, float width, float depth) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto point : std::array<std::array<float, 2>, 4>{
            std::array{x, z}, {x + width, z}, {x + width, z + depth}, {x, z + depth}}) {
        graphics::RoadRenderVertex vertex{};
        vertex.position[0] = point[0]; vertex.position[1] = .2F; vertex.position[2] = point[1];
        vertex.road_flags = graphics::RoadRenderCorridorBand |
            (static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) << graphics::road_render_element_shift);
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0);
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}
Mesh support_mesh(std::size_t unrelated_quads, bool narrow, bool blocked) {
    Mesh mesh;
    quad(mesh, -20.F, narrow ? -.05F : -20.F, 40.F, narrow ? .10F : 40.F);
    for (std::size_t i = 0; i < unrelated_quads; ++i)
        quad(mesh, 1000.F + static_cast<float>(i) * 3.F, 1000.F, 2.F, 2.F);
    if (blocked) for (float x : {-1.F, 0.F, 1.F}) for (float z : {-1.F, 0.F, 1.F}) {
        graphics::RoadRenderVertex vertex{};
        vertex.position[0] = x; vertex.position[1] = .2F; vertex.position[2] = z;
        vertex.road_flags = graphics::RoadRenderTrafficSignal;
        mesh.vertices.push_back(vertex); mesh.structural_values.push_back(0);
    }
    mesh.vertices.reserve(mesh.vertices.size() + 4096);
    mesh.indices.reserve(mesh.indices.size() + 16384);
    mesh.structural_values.reserve(mesh.structural_values.size() + 4096);
    return mesh;
}
Anchor anchor(Point position, Point normal) {
    Anchor result{1, position, normal, 6.0, 1.0, {}};
    result.road_corridor.push_back({Point{-200, -200}, Point{200, -200}, Point{200, 200}, Point{-200, 200}});
    return result;
}
std::vector<Anchor> endpoints(std::string_view name) {
    std::vector<Anchor> result{anchor({-12, 0}, {0, 1}), anchor({12, 0}, {0, 1})};
    if (name == "different_nodes") result[1].node_id = 2;
    if (name == "height_gap") result[1].height = 13;
    if (name == "far_corner") result[1] = anchor({100, 100}, {1, 0});
    if (name == "bend" || name == "blocked" || name == "narrow" || name == "multiple")
        result[1] = anchor({0, 12}, {1, 0});
    if (name == "multiple") result.push_back(anchor({12, 0}, {0, 1}));
    return result;
}
std::uint64_t hash_bytes(std::uint64_t value, const void* data, std::size_t bytes) {
    const auto* begin = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < bytes; ++i) { value ^= begin[i]; value *= 1099511628211ULL; }
    return value;
}
template<class T> void hash_vector(std::uint64_t& value, const std::vector<T>& data) {
    const auto size = data.size();
    value = hash_bytes(value, &size, sizeof(size));
    value = hash_bytes(value, data.data(), data.size() * sizeof(T));
}
std::uint64_t mesh_hash(const Mesh& mesh) {
    // RoadRenderVertex has no padding; hash every submitted attribute, not
    // just positions. Counters are listed rather than hashing struct padding.
    static_assert(sizeof(graphics::RoadRenderVertex) == 48);
    std::uint64_t value = 1469598103934665603ULL;
    hash_vector(value, mesh.vertices); hash_vector(value, mesh.indices);
    hash_vector(value, mesh.structural_values);
    const std::array counters{mesh.bridge_deck_vertices, mesh.pier_count,
        mesh.cantilever_pier_count, mesh.portal_pier_count, mesh.tunnel_portal_count,
        mesh.guardrail_sections, mesh.fence_sections, mesh.streetlight_count,
        mesh.speed_sign_count, mesh.traffic_signal_count, mesh.pedestrian_signal_count,
        mesh.bollard_count, mesh.hydrant_count, mesh.rail_cut_slope_sections,
        mesh.rail_fill_slope_sections, mesh.rail_retaining_wall_sections,
        mesh.rail_drainage_sections, mesh.curve_mirror_count, mesh.roadside_marking_count,
        mesh.utility_pole_count, mesh.utility_wire_span_count, mesh.covered_gutter_sections,
        mesh.ground_equipment_count, mesh.cut_slope_sections, mesh.fill_slope_sections,
        mesh.retaining_wall_sections, mesh.drainage_sections};
    return hash_bytes(value, counters.data(), sizeof(counters));
}
void direct_tests(bool benchmark) {
    for (const auto name : {"straight", "different_nodes", "height_gap", "far_corner", "bend", "blocked", "narrow", "multiple"}) {
        const auto anchors = endpoints(name);
        const bool rejected = std::string_view(name) == "straight" || std::string_view(name) == "different_nodes" ||
            std::string_view(name) == "height_gap" || std::string_view(name) == "far_corner";
        auto small = support_mesh(0, std::string_view(name) == "narrow", std::string_view(name) == "blocked");
        auto large = support_mesh(4096, std::string_view(name) == "narrow", std::string_view(name) == "blocked");
        const auto initial_vertices = large.vertices.size(), initial_indices = large.indices.size();
        const auto small_work = measure([&] { graphics::append_road_junction_wires(small, anchors); });
        const auto cold = measure([&] { graphics::append_road_junction_wires(large, anchors); });
        if (rejected && !benchmark) {
            require(cold.calls == small_work.calls && cold.bytes == small_work.bytes,
                "rejected corner allocated page-sized support geometry");
        }
        if (std::string_view(name) == "straight") require(large.utility_wire_span_count == 1, "straight wire lost");
        if (std::string_view(name) == "bend") require(large.utility_pole_count == 1 && large.utility_wire_span_count == 2,
            "supported bend lost its corner or wires");
        if (std::string_view(name) == "blocked" || std::string_view(name) == "narrow")
            require(large.utility_pole_count == 0, "unsupported corner emitted hardware");
        const auto expected_hash = mesh_hash(large);
        dump_mesh(large, name);
        double warm_ms = 0;
        constexpr unsigned repetitions = 8;
        for (unsigned repeat = 0; repeat < repetitions; ++repeat) {
            large.vertices.resize(initial_vertices); large.indices.resize(initial_indices);
            large.structural_values.resize(initial_vertices);
            large.utility_pole_count = large.utility_wire_span_count = 0;
            warm_ms += measure([&] { graphics::append_road_junction_wires(large, anchors); }).ms;
            require(mesh_hash(large) == expected_hash, "warm wire output changed");
        }
        std::cout << "direct " << name << " hash=" << expected_hash << " vertices=" << large.vertices.size()
            << " indices=" << large.indices.size() << " poles=" << large.utility_pole_count
            << " spans=" << large.utility_wire_span_count << " small_allocations=" << small_work.calls
            << " large_allocations=" << cold.calls << " small_bytes=" << small_work.bytes
            << " large_bytes=" << cold.bytes << " cold_ms=" << cold.ms
            << " warm_ms=" << warm_ms / repetitions << '\n';
    }
}
transport::RoadNetworkSource street() {
    transport::RoadNetworkSource roads;
    for (unsigned i = 0; i <= 32; ++i)
        require(roads.add_node({i + 1, {100.0 + i * 45.0, 100.0}, {}}), "street node");
    for (unsigned i = 0; i < 32; ++i) {
        transport::RoadSourceSegment segment{};
        segment.id = i + 1; segment.from_node = i + 1; segment.to_node = i + 2;
        segment.profile = transport::RoadProfile::Local;
        require(roads.add_segment(segment), "street segment");
    }
    return roads;
}
std::uint64_t page_hash(const graphics::RoadRenderPageCache& cache) {
    std::uint64_t value = 0;
    for (const auto* page : cache.pages()) {
        const auto hash = mesh_hash(page->mesh);
        value = hash_bytes(value, &hash, sizeof(hash));
        hash_vector(value, page->traffic_values); hash_vector(value, page->structural_values);
    }
    return value;
}
void cache_tests() {
    const auto roads = street();
    const auto source_hash = roads.state_hash();
    const auto source_stamp = roads.change_stamp();
    graphics::RoadRenderPageCache cache(8192.0);
    cache.mark_all_dirty(roads);
    const auto cold = cache.rebuild_geometry(roads);
    const auto expected = page_hash(cache);
    for (std::size_t i = 0; i < cache.pages().size(); ++i)
        dump_mesh(cache.pages()[i]->mesh, "page-" + std::to_string(i));
    cache.mark_all_dirty(roads);
    const auto warm = cache.rebuild_geometry(roads);
    require(page_hash(cache) == expected, "warm page geometry changed");
    const auto unchanged = cache.rebuild_geometry(roads);
    require(page_hash(cache) == expected && unchanged.rebuilt_pages == 0, "unchanged page invalidated");
    require(roads.state_hash() == source_hash && roads.change_stamp() == source_stamp,
        "wire presentation changed the authoritative source");
    std::cout << "paged hash=" << expected << " vertices=" << warm.vertices << " indices=" << warm.indices
        << " poles=" << warm.utility_pole_count << " spans=" << warm.utility_wire_span_count
        << " upload_bytes=" << warm.geometry_upload_bytes << " cold_page_ms=" << cold.page_rebuild_ms
        << " warm_page_ms=" << warm.page_rebuild_ms << " cold_total_ms=" << cold.total_update_ms
        << " warm_total_ms=" << warm.total_update_ms << " unchanged_total_ms=" << unchanged.total_update_ms << '\n';
}
}
int main(int argc, char** argv) {
    try {
        bool benchmark = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view argument(argv[i]);
            if (argument == "--benchmark") benchmark = true;
            else if (argument.starts_with("--dump=")) dump_directory = argument.substr(7);
            else throw std::runtime_error("unknown test argument");
        }
        if (!dump_directory.empty()) std::filesystem::create_directories(dump_directory);
        direct_tests(benchmark);
        cache_tests();
        std::cout << "Road junction wire work tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Road junction wire work tests failed: " << error.what() << '\n';
        return 1;
    }
}
