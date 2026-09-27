#include "engine/terrain/japan_playable_dem.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/terrain_world_preview.h"
#include "engine/terrain/water_geography.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_material.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
} // namespace

int main() {
    try {
        using namespace metroplex::terrain;
        std::string error;
        const auto asset = std::filesystem::path(METROPLEX_SOURCE_ROOT) /
            "assets_source/geodata/japan_national.mjp";
        require(install_japan_playable_dem(asset, &error), "Japan DEM asset failed to load");
        TerrainConfig config{};
        config.fixture = TerrainFixture::Japan;
        config.generator_version = terrain_generator_japan_dem_version;
        config.sample_spacing = 0.5;
        config.water_level = 0.0;
        TerrainHeightfield world(config);
        for (const auto [lon, lat] : {
                 std::pair{139.76, 35.68}, // Tokyo, Honshu
                 std::pair{135.75, 35.02}, // Kyoto, Honshu
                 std::pair{141.35, 43.06}, // Sapporo, Hokkaido
                 std::pair{130.40, 33.59}, // Fukuoka, Kyushu
             }) {
            const auto x = japan_playable_world_x(lon);
            const auto z = japan_playable_world_z(lat);
            require(std::abs(x) < 24'576.0 && std::abs(z) < 24'576.0,
                "Japanese city lies outside playable district grid");
            require(world.sample_generated_height(x, z) > 0.0F,
                "Japanese city is underwater or missing from DEM");
        }
        const auto sea_x = japan_playable_world_x(145.0);
        const auto sea_z = japan_playable_world_z(36.0);
        const auto sea = world.sample_authored_surface(sea_x, sea_z);
        require(sea.available && sea.water && sea.water_kind == TerrainWaterKind::Ocean,
            "Pacific ocean was not classified as ocean");
        require(japan_playable_water(japan_playable_world_x(130.0),
            japan_playable_world_z(40.0)),
            "continental terrain leaked into the Japan map");
        TerrainHeightfield sea_world(config);
        sea_world.ensure_resident(sea_world.page_coord(sea_x, sea_z));
        metroplex::graphics::TerrainRenderPageCache sea_pages;
        sea_pages.synchronize(sea_world);
        require(!sea_pages.pages().empty(), "Japan sea terrain page was not rendered");
        for (const auto* page : sea_pages.pages()) {
            for (const auto& vertex : page->mesh.vertices)
                require(std::abs(vertex.position[1]) < 0.01F,
                    "Japan resident ocean does not match the overview sea surface");
        }
        const auto start = world.suggested_start();
        require(start.available && !world.sample_authored_surface(
            start.world_x, start.world_z).water, "Japan start is underwater");
        const auto before = world.sample_render_height(start.world_x, start.world_z);
        world.ensure_resident(world.page_coord(start.world_x, start.world_z));
        const auto edit = apply_terrain_brush(world,
            {TerrainEditOperation::Raise, start.world_x, start.world_z,
                3.0, 3.0, 0.0, TerrainBrushFalloff::Constant});
        require(edit.success, "Japan terrain edit failed");
        const auto after = world.sample_render_height(start.world_x, start.world_z);
        require(after > before + 1.0F, "Japan terrain edit did not change height");
        const auto saved = world.capture_persistent_state();
        require(!saved.edited_pages.empty(), "Japan terrain edit was not persisted");
        TerrainHeightfield restored(config);
        require(restored.restore_persistent_state(saved, &error),
            "Japan terrain edit failed to restore");
        require(std::abs(restored.sample_render_height(start.world_x, start.world_z) - after) < 0.01F,
            "Japan terrain edit changed after reload");
        const auto preview = build_terrain_world_preview(config);
        require(preview.width == 96U && preview.height == 96U &&
            preview.water_fraction > 0.1 && preview.water_fraction < 0.9 &&
            preview.buildable_fraction > 0.01 && preview.start_v > 0.5,
            "Japan map preview did not cover land and sea");
        const auto sea_landscape = metroplex::graphics::build_metro_resident_landscape(
            world, {sea_x - 512.0, sea_z - 512.0, sea_x + 512.0, sea_z + 512.0},
            {sea_x, sea_z});
        require(sea_landscape.core_vertex_count > 0U,
            "Japan fallback has no ocean ground");
        for (std::size_t index = 0; index < sea_landscape.core_vertex_count; ++index) {
            bool wet = false;
            WaterBodyType type{};
            float proximity = 0.0F;
            float curvature = 0.0F;
            unpack_terrain_visual(sea_landscape.terrain_visual[index],
                wet, type, proximity, curvature);
            require(wet && type == WaterBodyType::Ocean &&
                std::abs(sea_landscape.terrain.vertices[index].position[1]) < 0.01F,
                "Japan fallback renders ocean as land or seabed");
        }
        const auto city_overview = metroplex::graphics::build_metro_overview(
            world, nullptr, nullptr, metroplex::graphics::MetroZoomBand::City);
        require(city_overview.core_vertex_count > 100'000U &&
            city_overview.water_cells > 0U,
            "Japan city overview lost the national DEM resolution");
        const auto full_asset = std::filesystem::path(METROPLEX_SOURCE_ROOT) /
            "assets_source/geodata/japan_full.mjp";
        require(install_japan_full_dem(full_asset, &error),
            "full-scale Japan DEM asset failed to load");
        config.fixture = TerrainFixture::JapanFull;
        config.generator_version = terrain_generator_japan_full_version;
        TerrainHeightfield full_world(config);
        const auto full_tokyo_x = japan_full_world_x(139.76);
        const auto full_tokyo_z = japan_full_world_z(35.68);
        require(std::abs(full_tokyo_x) < 0.01 && std::abs(full_tokyo_z) < 0.01,
            "Tokyo is not the full-scale map origin");
        require(std::abs(japan_full_world_z(43.06) - full_tokyo_z) > 800'000.0,
            "Hokkaido was compressed in the full-scale map");
        for (const auto [lon, lat] : {
                 std::pair{139.76, 35.68}, std::pair{135.75, 35.02},
                 std::pair{141.35, 43.06}, std::pair{130.40, 33.59}})
            require(full_world.sample_generated_height(
                japan_full_world_x(lon), japan_full_world_z(lat)) > 0.0F,
                "full-scale Japanese city is underwater or missing");
        require(full_world.sample_authored_surface(japan_full_world_x(145.0),
            japan_full_world_z(36.0)).water_kind == TerrainWaterKind::Ocean,
            "full-scale Pacific ocean was not classified as ocean");
        const auto full_preview = build_terrain_world_preview(config);
        require(full_preview.width == full_preview.height &&
            full_preview.world_width >= 2'000'000.0 &&
            full_preview.water_fraction > 0.1 && full_preview.water_fraction < 0.995 &&
            full_preview.buildable_fraction > 0.001,
            "full-scale Japan map preview is invalid");
        std::cout << "Japan playable DEM, ocean, preview and edited save passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
