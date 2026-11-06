#include "engine/app/new_world_setup.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/persistence/world_save.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}

int main() { try {
    terrain::TerrainConfig config;
    require(app::new_world::select_terrain_preset(config, "JapaneseCoast", 1000), "coast preset");
    // The default new world keeps connections only: no villages, no farmland.
    require(config.map_content == terrain::TerrainMapContent::Connections, "default map content");
    require(terrain::japanese_coast_generate_farmland(config).empty(), "no farmland without settlements");
    config.map_content = terrain::TerrainMapContent::Wild;
    require(terrain::japanese_coast_generate_farmland(config).empty(), "no farmland in the wild");

    config.map_content = terrain::TerrainMapContent::Settlements;
    const auto areas = terrain::japanese_coast_generate_farmland(config);
    require(!areas.empty(), "settlements bring farmland");
    require(areas.size() == terrain::japanese_coast_generate_farmland(config).size(), "deterministic area count");
    for (const auto& area : areas) {
        require(area.vertex_count >= 4U && area.vertex_count <= area.vertices.size(), "area polygon size");
        double cx = 0, cz = 0;
        for (std::uint32_t i = 0; i < area.vertex_count; ++i) { cx += area.vertices[i][0]; cz += area.vertices[i][1]; }
        cx /= area.vertex_count; cz /= area.vertex_count;
        require(area.contains(cx, cz), "area contains its centroid");
        std::cout << "area centre " << cx << ' ' << cz << " heading " << area.angle << '\n';
        // Farmland is cleared, open ground: no forest grows inside it.
        const auto sample = terrain::japanese_coast_sample(config, cx, cz);
        require(sample.available && !sample.water &&
            sample.land_cover == terrain::TerrainLandCover::Grassland, "farmland is grassland");
    }
    // The player's starting ground stays open.
    require(!terrain::japanese_coast_farmland_contains(config, 0.0, 0.0), "start area is not farmland");
    // The older coast recipe never gains settlements.
    auto legacy = config;
    legacy.generator_version = terrain::terrain_generator_japanese_coast_version;
    require(terrain::japanese_coast_generate_farmland(legacy).empty(), "V19 coast unchanged");

    // The map content choice survives save and load.
    terrain::TerrainHeightfield world(config);
    const auto path = std::filesystem::temp_directory_path() /
        ("metroplex-settlements-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".mplxsave");
    auto saved = std::make_unique<persistence::WorldSaveState>();
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    saved->terrain = world.capture_persistent_state();
    persistence::SaveError error;
    require(persistence::save_world(path, *saved, nullptr, &error) &&
        persistence::load_world(path, *loaded, nullptr, &error), "save and load");
    std::error_code ignored; std::filesystem::remove(path, ignored);
    require(loaded->terrain.config.map_content == terrain::TerrainMapContent::Settlements &&
        loaded->terrain.config == config, "map content round trip");
    std::cout << "settlement farmland tests passed (" << areas.size() << " areas)\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; } }
