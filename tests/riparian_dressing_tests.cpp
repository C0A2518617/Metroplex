#include "engine/graphics/riparian_dressing.h"

#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

bool identical(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    return a.indices == b.indices && a.structural_values == b.structural_values &&
        a.vertices.size() == b.vertices.size() &&
        (a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(),
            a.vertices.size() * sizeof(graphics::RoadRenderVertex)) == 0);
}
}

int main() {
    try {
        terrain::TerrainConfig config{};
        config.generator_version = terrain::terrain_generator_blueprint_version;
        config.fixture = terrain::TerrainFixture::RiverValley;
        config.blueprint_preset = terrain::TerrainBlueprintPreset::RiverTerrace;
        config.seed = 0x524950415249414EULL;
        terrain::TerrainHeightfield terrain(config);
        const auto river = terrain.authored_river_centerline();
        require(!river.empty(), "authored river fixture");
        const auto anchor = river[river.size() / 2U];

        graphics::RiparianDressingRequest request{};
        require(request.maximum_vertices == std::numeric_limits<std::size_t>::max(),
            "ordinary riparian dressing has no arbitrary vertex quota");
        request.bounds = {anchor.world_x - 420.0, anchor.world_z - 420.0,
            anchor.world_x + 420.0, anchor.world_z + 420.0};
        request.maximum_vertices = 32'000U;
        request.maximum_camera_distance = 500.0;
        graphics::RiparianDressingExclusions clear{};
        clear.road = [](double, double, double) { return false; };
        clear.building = [](double, double, double) { return false; };
        graphics::RiparianDressingMetrics first_metrics{}, repeat_metrics{};
        const auto first = graphics::build_riparian_dressing_mesh(
            terrain, 77U, request, clear, &first_metrics);
        const auto repeat = graphics::build_riparian_dressing_mesh(
            terrain, 77U, request, clear, &repeat_metrics);
        require(!first.vertices.empty(), "authored shore produces dressing");
        require(identical(first, repeat), "global hash placement is deterministic");
        require(first.vertices.size() <= request.maximum_vertices, "vertex budget");
        require(first.vertices.size() == first.structural_values.size(), "complete semantic stream");
        require(first_metrics.reeds > 0U && first_metrics.stones > 0U,
            "real river terrace produces both wet reeds and dry-bank stones");
        require(first_metrics.clusters > 0U &&
            first_metrics.reeds + first_metrics.stones >= first_metrics.clusters * 4U,
            "shore dressing forms colonies rather than isolated single props");
        for (const auto& vertex : first.vertices) {
            require(vertex.position[0] >= request.bounds.minimum_x - 1.0 &&
                vertex.position[0] <= request.bounds.maximum_x + 1.0 &&
                vertex.position[2] >= request.bounds.minimum_y - 1.0 &&
                vertex.position[2] <= request.bounds.maximum_y + 1.0,
                "finite camera bounds");
        }

        graphics::RiparianDressingExclusions excluded{};
        excluded.road = [](double, double, double) { return true; };
        excluded.building = [](double, double, double) { return false; };
        graphics::RiparianDressingMetrics road_metrics{};
        const auto without_roads = graphics::build_riparian_dressing_mesh(
            terrain, 77U, request, excluded, &road_metrics);
        require(without_roads.vertices.empty() && road_metrics.road_rejected > 0U,
            "road occupancy excludes shoreline props");

        excluded.road = [](double, double, double) { return false; };
        excluded.building = [](double, double, double) { return true; };
        graphics::RiparianDressingMetrics building_metrics{};
        const auto without_buildings = graphics::build_riparian_dressing_mesh(
            terrain, 77U, request, excluded, &building_metrics);
        require(without_buildings.vertices.empty() && building_metrics.building_rejected > 0U,
            "building occupancy excludes shoreline props");

        request.maximum_vertices = 20'000U;
        const auto limited = graphics::build_riparian_dressing_mesh(terrain, 91U, request, clear);
        require(limited.vertices.size() <= 20'000U, "finite vertex budget");
        request.maximum_vertices = 37U;
        const auto tiny = graphics::build_riparian_dressing_mesh(terrain, 91U, request, clear);
        require(tiny.vertices.empty(), "tiny budget is a hard upper bound");
        request.maximum_vertices = 32'000U;
        auto invalid = request;
        invalid.bounds.minimum_x = std::numeric_limits<double>::quiet_NaN();
        require(graphics::build_riparian_dressing_mesh(terrain, 91U, invalid, clear).vertices.empty(),
            "non-finite bounds rejected");
        invalid = request;
        invalid.maximum_camera_distance = std::numeric_limits<double>::infinity();
        require(graphics::build_riparian_dressing_mesh(terrain, 91U, invalid, clear).vertices.empty(),
            "non-finite camera radius rejected");
        invalid = request;
        invalid.bounds = {1.0e300, 1.0e300, 1.0e300 + 1.0e290, 1.0e300 + 1.0e290};
        require(graphics::build_riparian_dressing_mesh(terrain, 91U, invalid, clear).vertices.empty(),
            "coordinates outside cell index range rejected");
        auto broad = request;
        broad.bounds = {-1.0e300, -1.0e300, 1.0e300, 1.0e300};
        broad.maximum_camera_distance = 1.0e200;
        broad.maximum_vertices = 100U;
        const auto broad_mesh = graphics::build_riparian_dressing_mesh(terrain, 91U, broad, clear);
        require(broad_mesh.vertices.size() <= 100U,
            "huge finite bounds are clipped before cell enumeration");
        graphics::RiparianDressingMetrics missing_metrics{};
        const auto fail_closed = graphics::build_riparian_dressing_mesh(
            terrain, 91U, request, {}, &missing_metrics);
        require(fail_closed.vertices.empty() && missing_metrics.missing_exclusion_queries == 1U,
            "missing occupancy queries fail closed");
        std::cout << "Riparian dressing placement passed\n";
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
