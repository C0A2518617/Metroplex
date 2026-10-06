#include "engine/graphics/metro_view.h"
#include "engine/graphics/rail_render.h"
#include "engine/terrain/road_construction.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    return terrain::TerrainHeightfield(config);
}
template<class Height>
void edit_profile(terrain::TerrainHeightfield& terrain, Height height) {
    for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 17; ++x) {
        auto& page = terrain.ensure_resident({x, z});
        for (std::uint32_t row = 0; row < page.resolution; ++row)
            for (std::uint32_t column = 0; column < page.resolution; ++column)
                page.heights[row * page.resolution + column] = static_cast<float>(
                    height(x * terrain.page_extent() + column * page.sample_spacing));
        page.edited = true;
        page.dirty = true;
        ++page.version;
    }
}
transport::RoadNetworkSource road(double start_height, double end_height, bool ramp) {
    transport::RoadNetworkSource result;
    require(result.add_node({1U, {0.0, 0.0}, {}}), "road start");
    require(result.add_node({2U, {256.0, 0.0}, {}}), "road end");
    transport::RoadSourceSegment segment{1U, 1U, 2U, transport::RoadProfile::Local};
    segment.elevation_mode = transport::RoadElevationMode::Fixed;
    segment.grade = transport::RoadGrade::GradeSeparated;
    segment.fixed_elevation = start_height;
    segment.fixed_elevation_end = end_height;
    segment.linear_vertical_profile = ramp;
    require(result.add_segment(segment), "road segment");
    return result;
}
void rail_formation() {
    auto terrain = flat_terrain();
    rail::RailPersistentState state;
    state.nodes = {{1U, 0.0, 0.0, 0.0}, {2U, 512.0, 0.0, 0.0}};
    state.edges = {{1U, 1U, 2U, 512.0}};
    state.next_node_id = 3U;
    state.next_edge_id = 2U;
    rail::RailNetwork rail;
    require(rail.restore_persistent_state(state), "rail fixture");
    const auto flat = graphics::build_rail_mesh(rail, 0.0, &terrain, nullptr, nullptr,
        graphics::CorridorRenderLod::Far);
    require(!flat.vertices.empty() && flat.vertices.size() <= 16U,
        "flat distant formation did not simplify");
    // Both extrema fall between the old 64 m probes. The old second stride
    // then removed even extrema that happened to coincide with those probes.
    edit_profile(terrain, [](double x) {
        return 6.0 * std::max(0.0, 1.0 - std::abs(x - 96.0) / 24.0) -
            3.0 * std::max(0.0, 1.0 - std::abs(x - 176.0) / 24.0);
    });
    const auto mesh = graphics::build_rail_mesh(rail, 0.0, &terrain, nullptr, nullptr,
        graphics::CorridorRenderLod::Far);
    // One ballast quad plus two real rail-head quads per retained section.
    require(mesh.vertices.size() > flat.vertices.size() && mesh.vertices.size() % 12U == 0U,
        "distant rail discarded vertical profile breaks");
    require(mesh.vertices.size() <= 4096U * 12U, "unbounded distant formation");
    for (int x = 0; x <= 512; x += 8) {
        bool covered = false;
        for (std::size_t first = 0; first < mesh.vertices.size(); first += 12U) {
            const auto& a = mesh.vertices[first].position;
            const auto& b = mesh.vertices[first + 2U].position;
            if (x < a[0] - 1.e-5 || x > b[0] + 1.e-5 || b[0] <= a[0]) continue;
            const double t = (x - a[0]) / (b[0] - a[0]);
            const double formation = a[1] + (b[1] - a[1]) * t - 0.04;
            const double ground = terrain.sample_render_height(x, 0.0);
            require(formation >= ground - 0.021 && formation <= ground + 0.201,
                "distant rail crosses a ridge or floats over a valley");
            covered = true;
            break;
        }
        require(covered, "distant rail lost route coverage");
    }
}
void road_structures() {
    auto terrain = flat_terrain();
    const auto bridge = road(12.0, 28.0, true);
    const auto tunnel = road(-12.0, -12.0, false);
    for (const auto band : {graphics::MetroZoomBand::City, graphics::MetroZoomBand::Metropolitan}) {
        const auto mesh = graphics::build_metro_overview(terrain, &bridge, nullptr, band);
        require(!mesh.overlay.vertices.empty(), "overview bridge disappeared");
        for (const auto& vertex : mesh.overlay.vertices) {
            const double blend = transport::road_vertical_profile_blend(vertex.position[0] / 256.0);
            const double expected = 12.0 + 16.0 * blend + 0.18 + graphics::metro_overview_road_layer_m;
            require(std::abs(vertex.position[1] - expected) < 1.e-4,
                "overview bridge/ramp was flattened onto terrain");
        }
        const auto hidden = graphics::build_metro_overview(terrain, &tunnel, nullptr, band);
        require(hidden.overlay.vertices.empty(), "overview exposes an underground road");
    }
    edit_profile(terrain, [](double x) {
        return 20.0 * std::clamp((48.0 - std::abs(x - 96.0)) / 16.0, 0.0, 1.0);
    });
    const auto mixed = road(0.0, 0.0, false);
    const auto mesh = graphics::build_metro_overview(terrain, &mixed, nullptr,
        graphics::MetroZoomBand::City);
    require(!mesh.overlay.vertices.empty(), "tunnel swallowed the exposed approach roads");
    bool west = false, east = false;
    for (const auto& vertex : mesh.overlay.vertices) {
        require(vertex.position[0] <= 64.0 || vertex.position[0] >= 128.0,
            "overview road ribbon crosses the covered tunnel core");
        west |= vertex.position[0] < 32.0;
        east |= vertex.position[0] > 160.0;
    }
    require(west && east, "overview tunnel cut lost a portal approach");
}
void physical_building_dimensions() {
    auto terrain = flat_terrain();
    graphics::MetroOverviewStructure building{32.0, 48.0, 9.0, 13.0, 0.0, 27.0, 42U, 0U};
    building.base_elevation = 16.0;
    for (const auto band : {graphics::MetroZoomBand::District, graphics::MetroZoomBand::City,
            graphics::MetroZoomBand::Metropolitan}) {
        const auto mesh = graphics::build_metro_overview(terrain, nullptr, nullptr, band,
            nullptr, {}, true, {&building, 1U});
        require(mesh.overlay.vertices.size() == 8U, "physical building proxy missing");
        double min_x = std::numeric_limits<double>::infinity(), min_z = min_x, min_y = min_x;
        double max_x = -min_x, max_z = -min_x, max_y = -min_x;
        for (const auto& vertex : mesh.overlay.vertices) {
            min_x = std::min(min_x, static_cast<double>(vertex.position[0]));
            max_x = std::max(max_x, static_cast<double>(vertex.position[0]));
            min_z = std::min(min_z, static_cast<double>(vertex.position[2]));
            max_z = std::max(max_z, static_cast<double>(vertex.position[2]));
            min_y = std::min(min_y, static_cast<double>(vertex.position[1]));
            max_y = std::max(max_y, static_cast<double>(vertex.position[1]));
        }
        require(std::abs(max_x - min_x - building.width) < 1.e-5 &&
            std::abs(max_z - min_z - building.depth) < 1.e-5,
            "zoom enlarged a physical building footprint");
        require(std::abs(min_y - *building.base_elevation -
                graphics::metro_overview_structure_base_offset_m) < 1.e-5 &&
            std::abs(max_y - min_y - building.height) < 1.e-5,
            "overview replaced authored foundation/height with terrain");
    }
    for (const double height : {1.25, 620.0}) {
        building.height = height;
        const auto mesh = graphics::build_metro_overview(terrain, nullptr, nullptr,
            graphics::MetroZoomBand::Metropolitan, nullptr, {}, true, {&building, 1U});
        require(mesh.overlay.vertices.size() == 8U &&
            std::abs(mesh.overlay.vertices[4].position[1] - mesh.overlay.vertices[0].position[1] -
                height) < 1.e-4, "overview clamped a physical building height");
    }
}
}
int main() {
    try {
        require(metroplex::graphics::camera_residency_radius(16.0,64.0,16.0/9.0,2U,64U,1.40)==64U,
            "shallow camera footprint was clamped to a steeper camera");
        rail_formation();
        road_structures();
        physical_building_dimensions();
        std::cout << "LOD geometry continuity passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
