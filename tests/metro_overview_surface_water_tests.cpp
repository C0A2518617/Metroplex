#include "engine/graphics/metro_overview_surface_water.h"

#include <cstring>
#include <future>
#include <iostream>
#include <stdexcept>

using namespace metroplex;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T> static bool bytes_equal(const std::vector<T>& a, const std::vector<T>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
}

static bool water_equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    return bytes_equal(a.vertices, b.vertices) && bytes_equal(a.indices, b.indices) &&
        bytes_equal(a.structural_values, b.structural_values);
}

static void check_prepared(graphics::MetroOverviewMesh mesh, bool& saw_water, bool& saw_dry) {
    const auto expected = graphics::metro_continuous_water_surface(mesh);
    saw_water |= !expected.indices.empty();
    saw_dry |= expected.indices.empty();
    // A real worker thread calls exactly the preparation used by both app jobs.
    auto prepared = std::async(std::launch::async, [mesh = std::move(mesh)]() mutable {
        graphics::prepare_overview_surface_water(mesh);
        return mesh;
    }).get();
    const auto* water = graphics::prepared_overview_surface_water(prepared);
    require(water && water_equal(expected, *water), "worker water bytes differ from main-thread conversion");
    require(water_equal(*water, graphics::metro_continuous_water_surface(prepared)), "conversion is not repeatable");
    const auto original = prepared.prepared_surface_water_parameters;
    // Exercise every recorded size/range/identity guard, without relying on a
    // fixed vertex count or visual snapshot for any terrain recipe.
    const auto reject = [&] {
        require(!graphics::prepared_overview_surface_water(prepared), "stale attachment accepted");
        require(water_equal(graphics::metro_continuous_water_surface(prepared), expected),
            "guard test unexpectedly modified source arrays");
        prepared.prepared_surface_water_parameters = original;
    };
    ++prepared.prepared_surface_water_parameters.vertex_count; reject();
    ++prepared.prepared_surface_water_parameters.index_count; reject();
    ++prepared.prepared_surface_water_parameters.visual_count; reject();
    ++prepared.prepared_surface_water_parameters.core_vertex_count; reject();
    ++prepared.prepared_surface_water_parameters.core_index_count; reject();
    ++prepared.prepared_surface_water_parameters.skirt_vertex_count; reject();
    ++prepared.prepared_surface_water_parameters.skirt_index_count; reject();
    ++prepared.prepared_surface_water_parameters.content_hash; reject();
    prepared.prepared_surface_water_parameters.continuous = !original.continuous; reject();
    prepared.prepared_surface_water.reset();
    require(!graphics::prepared_overview_surface_water(prepared), "missing attachment accepted");
    std::cout << "water equivalence: vertices=" << expected.vertices.size()
        << " indices=" << expected.indices.size() << '\n';
}

int main() try {
    bool saw_water = false, saw_dry = false;
    for (const auto fixture : {terrain::TerrainFixture::Natural, terrain::TerrainFixture::RiverValley,
            terrain::TerrainFixture::Coastal}) {
        terrain::TerrainConfig config{};
        config.fixture = fixture;
        config.seed = 1000U;
        config.sample_spacing = 2.0;
        config.generator_version = fixture == terrain::TerrainFixture::Natural ? terrain::terrain_generator_natural_version :
            fixture == terrain::TerrainFixture::Coastal ? terrain::terrain_generator_japanese_coast_v20_version :
            terrain::terrain_generator_blueprint_version;
        const terrain::TerrainHeightfield field(config);
        for (const bool include_water : {true, false}) {
            auto mesh = graphics::build_metro_resident_landscape(field, {-1024.0, -1024.0, 1024.0, 1024.0},
                {0.0, 0.0}, include_water);
            require(!mesh.terrain.vertices.empty(), "fixture did not build terrain");
            check_prepared(std::move(mesh), saw_water, saw_dry);
        }
    }
    check_prepared({}, saw_water, saw_dry);
    require(saw_water && saw_dry, "both wet and dry conversions must be exercised");
    std::cout << "overview worker/main water byte equivalence passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
