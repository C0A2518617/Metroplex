#include "engine/graphics/async_zoning_overlay.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

using namespace metroplex;
namespace {
using Type = land_use::ZoningDesignationType;
using Mesh = graphics::RoadRenderMesh;
std::uint64_t mesh_fingerprint = 14695981039346656037ULL;
void fingerprint(std::uint64_t value) {
    for (unsigned byte = 0; byte < 8; ++byte) {
        mesh_fingerprint ^= (value >> (byte * 8U)) & 255U;
        mesh_fingerprint *= 1099511628211ULL;
    }
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void check_attributes(const Mesh& mesh) {
    require((mesh.structural_values.empty() || mesh.structural_values.size() == mesh.vertices.size()) &&
        std::all_of(mesh.structural_values.begin(), mesh.structural_values.end(), [](auto v) { return v == 0; }) &&
        mesh.rigid_height_groups.empty() &&
        mesh.utility_anchors.empty(), "unexpected zoning mesh metadata");
    const std::array counters{mesh.bridge_deck_vertices, mesh.pier_count, mesh.cantilever_pier_count,
        mesh.portal_pier_count, mesh.tunnel_portal_count, mesh.guardrail_sections, mesh.fence_sections,
        mesh.streetlight_count, mesh.speed_sign_count, mesh.traffic_signal_count, mesh.pedestrian_signal_count,
        mesh.bollard_count, mesh.hydrant_count, mesh.rail_cut_slope_sections, mesh.rail_fill_slope_sections,
        mesh.rail_retaining_wall_sections, mesh.rail_drainage_sections, mesh.curve_mirror_count,
        mesh.roadside_marking_count, mesh.utility_pole_count, mesh.utility_wire_span_count,
        mesh.covered_gutter_sections, mesh.ground_equipment_count, mesh.cut_slope_sections,
        mesh.fill_slope_sections, mesh.retaining_wall_sections, mesh.drainage_sections};
    require(std::all_of(counters.begin(), counters.end(), [](auto value) { return value == 0; }),
        "zoning acquired road counters");
    const auto& metrics = mesh.presentation_metrics;
    require(metrics.road_class == graphics::RoadPresentationClass::Local && metrics.vehicle_lane_count == 0 &&
        !metrics.has_median && !metrics.has_shoulders && metrics.total_width == 0 && metrics.vehicle_width == 0 &&
        metrics.median_width == 0 && metrics.shoulder_width == 0 && metrics.render_band_count == 0 &&
        metrics.lane_marking_band_count == 0 && metrics.element_boundary_band_count == 0 &&
        metrics.geometry_vertices == 0 && metrics.geometry_indices == 0, "zoning presentation metadata changed");
    for (const auto& vertex : mesh.vertices)
        require(vertex.road_coordinates[0] == 0 && vertex.road_coordinates[1] == 0 &&
            vertex.road_profile == 0 && vertex.road_flags == 0 && vertex.asset_material == 0,
            "zoning acquired road/material attributes");
    require(mesh.indices.size() % 3 == 0, "incomplete zoning triangle");
    for (const auto index : mesh.indices)
        require(index < mesh.vertices.size(), "zoning index out of bounds");
}
void equal_mesh(const Mesh& a, const Mesh& b) {
    require(a.vertices.size() == b.vertices.size(), "zoning vertex count changed");
    require(a.indices == b.indices, "zoning triangle/index order changed");
    require(a.structural_values == b.structural_values, "zoning structural payload changed");
    check_attributes(a); check_attributes(b);
    fingerprint(a.vertices.size()); fingerprint(a.indices.size());
    for (const auto index : a.indices) fingerprint(index);
    fingerprint(a.structural_values.size());
    for (const auto tag : a.structural_values) fingerprint(tag);
    for (std::size_t i = 0; i < a.vertices.size(); ++i) {
        require(std::equal(std::begin(a.vertices[i].position), std::end(a.vertices[i].position),
            std::begin(b.vertices[i].position)), "zoning position/order changed");
        require(std::equal(std::begin(a.vertices[i].color), std::end(a.vertices[i].color),
            std::begin(b.vertices[i].color)), "zoning color/alpha/order changed");
        for (const auto value : a.vertices[i].position) fingerprint(std::bit_cast<std::uint32_t>(value));
        for (const auto value : a.vertices[i].color) fingerprint(std::bit_cast<std::uint32_t>(value));
        for (const auto value : a.vertices[i].road_coordinates) fingerprint(std::bit_cast<std::uint32_t>(value));
        fingerprint(a.vertices[i].road_profile); fingerprint(a.vertices[i].road_flags);
        fingerprint(a.vertices[i].asset_material);
    }
}
void append(Mesh& destination, const Mesh& source) {
    const auto offset = static_cast<std::uint32_t>(destination.vertices.size());
    destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
    for (const auto index : source.indices) destination.indices.push_back(offset + index);
}
Mesh build(std::span<const land_use::ZoningDesignation> designations,
    std::span<const land_use::ZoningRect> available, std::span<const land_use::ZoningRect> preview,
    bool boundaries = false, const terrain::TerrainHeightfield* terrain = nullptr,
    bool parallel = true, std::span<const land_use::ZoningRect> roads = {}) {
    return graphics::zoning_overlay_mesh(designations, available, preview,
        Type::NoDevelopment, 3, boundaries, terrain, parallel, roads);
}
void wait_ready(graphics::AsyncZoningOverlay& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (!worker.ready()) {
        require(std::chrono::steady_clock::now() < deadline, "zoning worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
}
void rectangle_attributes() {
    const std::array cells{land_use::ZoningRect{0, 0, 2, 2}};
    const std::array designations{land_use::ZoningDesignation{1, cells[0], Type::Residential, 4}};
    const auto mesh = build(designations, cells, cells);
    require(mesh.vertices.size() == 12, "three zoning layers must emit three quads");
    const std::vector<std::uint32_t> expected_indices{
        0,1,2,0,2,3, 4,5,6,4,6,7, 8,9,10,8,10,11};
    require(mesh.indices == expected_indices, "quad winding or layer order changed");
    const std::array<std::array<float, 2>, 4> corners{{{0,0},{2,0},{2,2},{0,2}}};
    const std::array<float, 3> heights{0.10F, 0.13F, 0.16F};
    const std::array<std::array<float, 4>, 3> colors{{
        {0.46F,0.47F,0.49F,0.22F}, {0.078F,0.5616F,0.2184F,0.42F},
        {0.82F,0.20F,0.24F,0.52F}}};
    for (std::size_t layer = 0; layer < 3; ++layer) for (std::size_t corner = 0; corner < 4; ++corner) {
        const auto& vertex = mesh.vertices[layer * 4 + corner];
        require(vertex.position[0] == corners[corner][0] && vertex.position[2] == corners[corner][1] &&
            vertex.position[1] == heights[layer], "layer position or height changed");
        for (std::size_t channel = 0; channel < 4; ++channel)
            require(std::abs(vertex.color[channel] - colors[layer][channel]) < 1e-7F,
                "layer color or transparency changed");
    }
    check_attributes(mesh);
    const std::array reversed{land_use::ZoningRect{2,2,0,0}};
    equal_mesh(build({}, cells, {}), build({}, reversed, {}));
    const std::array degenerate{land_use::ZoningRect{0,0,0,2}, land_use::ZoningRect{0,0,2,0}};
    equal_mesh(build({}, degenerate, {}), {});
    auto auto_designation = designations;
    auto_designation[0].type = Type::Auto;
    auto_designation[0].resolved_type = Type::Residential;
    equal_mesh(build(designations, {}, {}), build(auto_designation, {}, {}));
    const auto inset = build({}, cells, {}, true);
    require(inset.vertices.front().position[0] == 0.055F &&
        inset.vertices[2].position[2] == 1.945F, "cell boundary inset changed");
}
void input_combinations(const terrain::TerrainHeightfield& terrain) {
    const std::array cells{land_use::ZoningRect{0,0,4,4,0.2}, land_use::ZoningRect{6,0,8,2}};
    const std::array previews{land_use::ZoningRect{1,1,3,3,-0.3}};
    const std::array designations{
        land_use::ZoningDesignation{1, {0,0,4,4}, Type::Auto, 2, Type::Office},
        land_use::ZoningDesignation{2, {6,0,8,2}, Type::Commercial, 1}};
    const std::array roads{land_use::ZoningRect{1,-2,2,8},
        land_use::ZoningRect{7,0,8,2,0.4}, land_use::ZoningRect{-10,-10,-8,-8}};
    for (const auto* field : {static_cast<const terrain::TerrainHeightfield*>(nullptr), &terrain})
        for (const bool boundaries : {false, true}) for (const bool exclude_roads : {false, true})
            for (unsigned mask = 0; mask < 8; ++mask) {
                const auto d = mask & 1 ? std::span{designations} : std::span<const land_use::ZoningDesignation>{};
                const auto a = mask & 2 ? std::span{cells} : std::span<const land_use::ZoningRect>{};
                const auto p = mask & 4 ? std::span{previews} : std::span<const land_use::ZoningRect>{};
                const auto r = exclude_roads ? std::span{roads} : std::span<const land_use::ZoningRect>{};
                Mesh expected;
                append(expected, build({}, a, {}, boundaries, field, false, r));
                append(expected, build(d, {}, {}, boundaries, field, false, r));
                append(expected, build({}, {}, p, boundaries, field, false, r));
                equal_mesh(build(d, a, p, boundaries, field, false, r), expected);
                equal_mesh(build(d, a, p, boundaries, field, true, r), expected);
                if (mask == 0) require(expected.vertices.empty() && expected.indices.empty(),
                    "empty inputs generated zoning geometry");
            }
    // A full-height road removes exactly one quarter of an axis-aligned cell.
    const std::array cell{land_use::ZoningRect{0,0,4,4}};
    const auto clipped = build({}, cell, {}, false, nullptr, false, std::span{roads}.first(1));
    double area = 0;
    for (std::size_t i = 0; i < clipped.indices.size(); i += 3) {
        const auto& a = clipped.vertices[clipped.indices[i]].position;
        const auto& b = clipped.vertices[clipped.indices[i+1]].position;
        const auto& c = clipped.vertices[clipped.indices[i+2]].position;
        area += std::abs((b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0])) * 0.5;
    }
    require(area == 12, "road clipping changed zoning coverage");
}
void parallel_layer_order() {
    for (const unsigned count : {4095U, 4096U, 4097U}) {
        std::vector<land_use::ZoningRect> available, preview;
        std::vector<land_use::ZoningDesignation> designations;
        for (unsigned i = 0; i < count; ++i) {
            const land_use::ZoningRect rect{double(i % 64)*2, double(i / 64)*2,
                double(i % 64)*2+1, double(i / 64)*2+1, 0.13};
            if (i < count / 3) available.push_back(rect);
            else if (i < count * 2 / 3) designations.push_back({i, rect,
                static_cast<Type>(i % 9), static_cast<int>(i % 5), Type::Mixed});
            else preview.push_back(rect);
        }
        const std::array roads{land_use::ZoningRect{0,-2,1,130,0.1}};
        equal_mesh(build(designations, available, preview, true, nullptr, true, roads),
            build(designations, available, preview, true, nullptr, false, roads));
    }
}
void preview_payload_equivalence() {
    const std::array cells{land_use::ZoningRect{0,0,2,2}};
    const std::array designation{land_use::ZoningDesignation{1, cells[0], Type::Residential, 3}};
    const auto base = build(designation, cells, {});
    const auto hover = build({}, {}, cells);
    // Reference renderer input: append_rail_preview_mesh fills missing tags
    // with zero even when its source is empty. Include that effective payload.
    for (const auto* preview : {static_cast<const Mesh*>(nullptr), &hover}) {
        auto previous = base;
        previous.structural_values.resize(previous.vertices.size(), 0U);
        if (preview) {
            append(previous, *preview);
            previous.structural_values.insert(previous.structural_values.end(), preview->vertices.size(), 0U);
        }
        auto cached = base;
        if (cached.structural_values.size() != cached.vertices.size())
            cached.structural_values.resize(cached.vertices.size(), 0U);
        if (preview) {
            append(cached, *preview);
            cached.structural_values.insert(cached.structural_values.end(), preview->vertices.size(), 0U);
        }
        equal_mesh(previous, cached);
        // Independent all-layer build verifies the base-then-hover ordering.
        auto reference = build(designation, cells, preview ? std::span{cells} :
            std::span<const land_use::ZoningRect>{});
        reference.structural_values.resize(reference.vertices.size(), 0U);
        equal_mesh(cached, reference);
    }
}
void async_generation_guards(const terrain::TerrainHeightfield& terrain) {
    graphics::AsyncZoningOverlay worker;
    graphics::ZoningOverlayKey key{1,2,3,4,true,5};
    std::vector<land_use::ZoningRect> cells{{0,0,2,2}};
    require(worker.request(key, {}, cells, terrain), "initial zoning request ignored");
    require(!worker.request(key, {}, cells, terrain), "same zoning key rebuilt");
    wait_ready(worker);
    ++key.grid;
    cells = {{4,4,6,6}};
    const auto expected = build({}, cells, {}, true, &terrain);
    require(worker.request(key, {}, cells, terrain), "new zoning generation ignored");
    cells.clear(); // Worker inputs must own their rectangle snapshot.
    require(!worker.poll(), "stale zoning generation published");
    wait_ready(worker);
    const auto latest = worker.poll();
    require(latest.has_value(), "latest zoning generation missing");
    equal_mesh(*latest, expected);
    require(worker.metrics().discarded == 1 && worker.metrics().completed == 1,
        "zoning generation accounting changed");
    ++key.grid;
    require(worker.request(key, {}, {}, terrain), "empty zoning request ignored");
    wait_ready(worker);
    const auto empty = worker.poll();
    require(empty.has_value(), "empty zoning result must still publish");
    equal_mesh(*empty, {});
    ++key.grid;
    require(worker.request(key, {}, {}, terrain), "invalidation fixture request ignored");
    wait_ready(worker);
    worker.invalidate();
    require(!worker.poll() && worker.metrics().discarded == 2,
        "invalidated zoning result published");
}
}
int main(int argc, char** argv) {
    try {
        terrain::TerrainConfig config;
        config.fixture = terrain::TerrainFixture::Rolling;
        config.resolution = 17;
        terrain::TerrainHeightfield terrain(config);
        terrain.ensure_resident({0,0});
        const auto terrain_hash = terrain.state_hash();
        rectangle_attributes();
        input_combinations(terrain);
        parallel_layer_order();
        preview_payload_equivalence();
        async_generation_guards(terrain);
        require(terrain.state_hash() == terrain_hash, "zoning mutated source terrain");
        std::cout << "CPU zoning mesh and async generation tests passed\n";
        if (argc == 2 && std::string_view{argv[1]} == "--dump-equivalence")
            std::cout << "mesh_fingerprint=" << mesh_fingerprint << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
