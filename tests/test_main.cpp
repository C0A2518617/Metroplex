#include "engine/assets/runtime_asset.h"
#include "engine/assets/material_runtime.h"
#include "engine/assets/mtx_asset.h"
#include "engine/core/atomic_file.h"
#include "engine/core/log.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/corridor/corridor_definition.h"
#include "engine/corridor/corridor_registry.h"
#include "engine/corridor/corridor_save.h"
#include "engine/corridor/road_builder.h"
#include "engine/jobs/job_system.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/road_visuals.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/generalized_buildings.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/japan_night_showcase.h"
#include "engine/terrain/terrain_material.h"
#include "engine/ui/player_ui.h"
#include "engine/ui/player_ui_render.h"
#include "engine/ui/ui_icon.h"
#include "engine/ui/text_input.h"
#include "engine/ui/production_ui.h"
#include "engine/ui/data_visualization.h"
#include "engine/ui/inspection.h"
#include "engine/ui/management_ui.h"
#include "engine/ui/notification_center.h"
#include "engine/ui/advisor_news.h"
#include "engine/ui/tutorial.h"
#include "engine/math/vector2.h"
#include "engine/simulation/population_lod.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/land_use/zoning.h"
#include "engine/persistence/world_save.h"
#include "engine/persistence/building_save.h"
#include "engine/simulation/simulation_utils.h"
#include "engine/transport/mobility_demand.h"
#include "engine/transport/transport_demand.h"
#include "engine/transport/goods_flow.h"
#include "engine/building/building_development.h"
#include "engine/game/game_session.h"
#include "engine/game/game_session_save.h"
#include "engine/audio/audio_runtime.h"
#include "engine/audio/audio_system.h"
#include "engine/audio/train_motor_audio.h"
#include "engine/graphics/world_scale.h"
#include "engine/graphics/window_lighting.h"
#include "engine/graphics/day_night.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/settings.h"
#include "engine/shipping/city_save.h"
#include "engine/shipping/leave_guard.h"
#include "engine/shipping/save_manager.h"
#include "engine/ui/menu.h"

#include <chrono>
#include <thread>

// Keep test/save fixtures coupled to aggregate freight state layout changes.
#include "engine/finance/municipal_finance.h"
#include "engine/transport/congestion_assignment.h"
#include "engine/transport/network_assignment.h"
#include "engine/transport/road_editing.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_preview.h"
#include "engine/transport/road_tool.h"
#include "engine/transport/infrastructure_alignment.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/placement/placement_solver.h"
#include "engine/transport/road_network.h"
#include "engine/terrain/road_elevation.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/terrain/terrain_diagnostics.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/rail/rail_network.h"
#include "engine/world/chunk_coords.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <numeric>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#include "engine/platform/windows/win32_window.h"
#endif

namespace {
int failures = 0;
void check(bool condition, const char* expression) {
    if (!condition) { std::cerr << "FAIL: " << expression << '\n'; ++failures; }
}
#define CHECK(expression) check((expression), #expression)

void math_tests() {
    const metroplex::math::Vector2<float> a{1.0f, 2.0f};
    const metroplex::math::Vector2<float> b{3.0f, 4.0f};
    CHECK((a + b).x == 4.0f);
    CHECK((a - b).y == -2.0f);
    CHECK(a.dot(b) == 11.0f);
}

void representative_road_activity_tests() {
    using namespace metroplex;
    transport::RoadNetworkSource source;
    CHECK(source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(source.add_node({2U, {120.0, 0.0}, {}}));
    CHECK(source.add_segment({7U, 1U, 2U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    const std::array statistics{transport::RoadSegmentTrafficStats{
        7U, 2U, 48.0, 36.0, 84.0, 0.38, 0.29, 0.67}};
    graphics::RoadActivityMetrics metrics{};
    const graphics::RoadRenderBounds bounds{-16.0, -24.0, 136.0, 24.0};
    const auto first = graphics::build_representative_road_activity(source,
        statistics, 12.0, nullptr, &bounds, {}, &metrics);
    CHECK(metrics.considered_segments == 1U);
    CHECK(metrics.represented_segments == 1U);
    CHECK(metrics.vehicle_count > 0U && metrics.vehicle_count <= 6U);
    CHECK(metrics.pedestrian_count > 0U && metrics.pedestrian_count <= 3U);
    CHECK(!first.vertices.empty() && !first.indices.empty());
    CHECK(first.structural_values.size() == first.vertices.size());
    CHECK(std::all_of(first.structural_values.begin(), first.structural_values.end(),
        [](std::uint8_t value) {
            return value == graphics::road_activity_actor_visual_code ||
                value == graphics::road_activity_lamp_visual_code;
        }));
    CHECK(std::any_of(first.vertices.begin(), first.vertices.end(),
        [](const auto& vertex) {
            return vertex.road_flags != 0U &&
                (vertex.asset_material & 0x80000000U) != 0U;
        }));
    const auto repeat = graphics::build_representative_road_activity(source,
        statistics, 12.0, nullptr, &bounds);
    CHECK(repeat.vertices.size() == first.vertices.size());
    CHECK(repeat.indices == first.indices);
    if (!first.vertices.empty() && repeat.vertices.size() == first.vertices.size()) {
        CHECK(repeat.vertices.front().position[0] == first.vertices.front().position[0]);
        CHECK(repeat.vertices.front().position[2] == first.vertices.front().position[2]);
    }
    const auto advanced = graphics::build_representative_road_activity(source,
        statistics, 13.0, nullptr, &bounds);
    CHECK(advanced.vertices.size() == first.vertices.size());
    if (!first.vertices.empty() && advanced.vertices.size() == first.vertices.size()) {
        CHECK(advanced.vertices.front().position[0] != first.vertices.front().position[0] ||
            advanced.vertices.front().position[2] != first.vertices.front().position[2]);
    }
    const std::array idle{transport::RoadSegmentTrafficStats{7U, 2U}};
    CHECK(graphics::build_representative_road_activity(source, idle, 12.0).vertices.empty());

    const auto close_visibility = graphics::road_activity_visibility_for_camera(100.0);
    const auto transition_visibility = graphics::road_activity_visibility_for_camera(600.0);
    const auto distant_visibility = graphics::road_activity_visibility_for_camera(1200.0);
    CHECK(close_visibility.individual == 1.0 && close_visibility.flow == 0.0);
    CHECK(transition_visibility.individual > 0.0 && transition_visibility.individual < 1.0);
    CHECK(transition_visibility.flow > 0.0 && transition_visibility.flow < 1.0);
    CHECK(distant_visibility.individual == 0.0 && distant_visibility.flow == 1.0);

    // A very short two-way link intentionally produces more analytical
    // candidates than can occupy its lanes. The presentation layer must thin
    // those representatives instead of rendering cars through one another.
    transport::RoadNetworkSource dense_source;
    CHECK(dense_source.add_node({31U, {0.0, 0.0}, {}}));
    CHECK(dense_source.add_node({32U, {5.0, 0.0}, {}}));
    CHECK(dense_source.add_segment({41U, 31U, 32U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    const std::array dense_statistics{transport::RoadSegmentTrafficStats{
        41U, 2U, 120.0, 120.0, 240.0, 0.95, 0.95, 1.90}};
    graphics::RoadActivityMetrics dense_metrics{};
    const auto dense_mesh = graphics::build_representative_road_activity(dense_source,
        dense_statistics, 7.0, nullptr, nullptr, {}, &dense_metrics);
    CHECK(!dense_mesh.vertices.empty());
    CHECK(dense_metrics.candidate_vehicle_count > dense_metrics.vehicle_count);
    CHECK(dense_metrics.collision_rejected_vehicle_count > 0U);

    // A representative has a camera-independent analytical trip: it can
    // traverse multiple connected road segments and produces the same pose in
    // overlapping view queries at the same simulation time.
    transport::RoadNetworkSource route_source;
    CHECK(route_source.add_node({11U, {0.0, 0.0}, {}}));
    CHECK(route_source.add_node({12U, {100.0, 0.0}, {}}));
    CHECK(route_source.add_node({13U, {200.0, 0.0}, {}}));
    CHECK(route_source.add_node({14U, {300.0, 0.0}, {}}));
    CHECK(route_source.add_segment({21U, 11U, 12U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(route_source.add_segment({22U, 12U, 13U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(route_source.add_segment({23U, 13U, 14U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    const std::array route_statistics{
        transport::RoadSegmentTrafficStats{21U, 2U, 52.0, 41.0, 93.0, 0.42, 0.33, 0.75},
        transport::RoadSegmentTrafficStats{22U, 2U, 54.0, 39.0, 93.0, 0.43, 0.31, 0.74},
        transport::RoadSegmentTrafficStats{23U, 2U, 48.0, 37.0, 85.0, 0.38, 0.30, 0.68}};
    graphics::RoadActivityConfig stable_config;
    stable_config.boundary_fade_distance = 0.0;
    stable_config.origin_query_margin = 0.0;
    const graphics::RoadRenderBounds route_bounds{-20.0, -30.0, 320.0, 30.0};
    const graphics::RoadRenderBounds larger_route_bounds{-80.0, -80.0, 380.0, 80.0};
    graphics::RoadActivityMetrics route_metrics{};
    const auto route_mesh = graphics::build_representative_road_activity(route_source,
        route_statistics, 19.0, nullptr, &route_bounds, stable_config, &route_metrics);
    const auto larger_route_mesh = graphics::build_representative_road_activity(route_source,
        route_statistics, 19.0, nullptr, &larger_route_bounds, stable_config);
    CHECK(route_metrics.multi_segment_trip_count > 0U);
    CHECK(route_mesh.indices == larger_route_mesh.indices);
    CHECK(route_mesh.vertices.size() == larger_route_mesh.vertices.size());
    if (!route_mesh.vertices.empty() &&
        route_mesh.vertices.size() == larger_route_mesh.vertices.size()) {
        CHECK(route_mesh.vertices.front().position[0] ==
            larger_route_mesh.vertices.front().position[0]);
        CHECK(route_mesh.vertices.front().position[2] ==
            larger_route_mesh.vertices.front().position[2]);
    }

    // A forced right-angle itinerary must spend part of its trip on a smooth
    // connector. A raw segment hand-off made the whole car snap sideways at
    // the node and visibly park across the centre of the junction.
    transport::RoadNetworkSource turn_source;
    CHECK(turn_source.add_node({61U, {0.0, 0.0}, {}}));
    CHECK(turn_source.add_node({62U, {60.0, 0.0}, {}}));
    CHECK(turn_source.add_node({63U, {60.0, 60.0}, {}}));
    CHECK(turn_source.add_segment({71U, 61U, 62U, transport::RoadProfile::Collector,
        transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}));
    CHECK(turn_source.add_segment({72U, 62U, 63U, transport::RoadProfile::Collector,
        transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}));
    const std::array turn_statistics{transport::RoadSegmentTrafficStats{
        71U, 1U, 62.0, 0.0, 62.0, 0.62, 0.0, 0.62}};
    graphics::RoadActivityConfig turn_config;
    turn_config.maximum_vehicles = 8U;
    turn_config.maximum_pedestrians = 0U;
    turn_config.minimum_vehicles_per_origin = 1U;
    turn_config.boundary_fade_distance = 0.0;
    turn_config.origin_query_margin = 0.0;
    const graphics::RoadRenderBounds turn_bounds{-20.0, -20.0, 80.0, 80.0};
    bool observed_rounded_turn = false;
    for (std::uint32_t frame = 0U; frame < 240U && !observed_rounded_turn; ++frame) {
        graphics::RoadActivityMetrics turn_metrics{};
        (void)graphics::build_representative_road_activity(turn_source,
            turn_statistics, static_cast<double>(frame) * 0.25, nullptr,
            &turn_bounds, turn_config, &turn_metrics);
        observed_rounded_turn = turn_metrics.turning_vehicle_count > 0U;
    }
    CHECK(observed_rounded_turn);

    graphics::RoadActivityConfig flow_config;
    flow_config.individual_visibility = 0.0;
    flow_config.flow_visibility = 1.0;
    flow_config.boundary_fade_distance = 0.0;
    graphics::RoadActivityMetrics flow_metrics{};
    const auto flow_mesh = graphics::build_representative_road_activity(route_source,
        route_statistics, 19.0, nullptr, &route_bounds, flow_config, &flow_metrics);
    CHECK(flow_metrics.vehicle_count == 0U && flow_metrics.pedestrian_count == 0U);
    CHECK(flow_metrics.flow_ribbon_count == 3U);
    CHECK(!flow_mesh.vertices.empty());
    CHECK(std::all_of(flow_mesh.structural_values.begin(), flow_mesh.structural_values.end(),
        [](std::uint8_t value) { return value == graphics::road_activity_flow_visual_code; }));
}

void utility_tests() {
    std::unordered_set<metroplex::world::ChunkCoord, metroplex::world::ChunkCoordHash> chunks;
    chunks.insert({-2, 4});
    CHECK(chunks.contains({-2, 4}));
    CHECK(metroplex::simulation::should_update(0, metroplex::simulation::SimulationLod::Cold));
    CHECK(!metroplex::simulation::should_update(1, metroplex::simulation::SimulationLod::Cold));
}

void asset_tests() {
    using namespace metroplex::assets;
    const auto path = std::filesystem::temp_directory_path() / "metroplex_test_asset.masset";
    const std::vector<std::byte> payload{std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    metroplex::assets::write_runtime_asset(path, metroplex::assets::AssetType::Generic, payload);
    const auto loaded = metroplex::assets::read_runtime_asset(path);
    CHECK(loaded.header.magic == metroplex::assets::runtime_asset_magic);
    CHECK(loaded.header.version == metroplex::assets::runtime_asset_version);
    CHECK(loaded.payload == payload);
    std::error_code error;
    std::filesystem::remove(path, error);

    auto asset_root = std::filesystem::current_path();
    for (std::size_t depth = 0U; depth < 6U && !std::filesystem::exists(asset_root / "assets_source"); ++depth) {
        if (asset_root == asset_root.root_path()) break;
        asset_root = asset_root.parent_path();
    }
    asset_root /= "assets_source";
    TextureRegistry textures; std::string message;
    CHECK(textures.load_manifest(asset_root / "textures/buildings/textures.manifest", &message));
    CHECK(textures.definitions().size() == 54U);
    for (const auto& texture : textures.definitions()) {
        if (texture.id == fallback_texture_id) continue;
        const bool requested = textures.request(texture.id, &message);
        if (!requested) std::cerr << "texture load: " << texture.name << ": " << message << '\n';
        CHECK(requested);
        const auto* resident = textures.find(texture.id);
        const bool sign=texture.name.starts_with("sign_");
        const auto expected_width = sign || texture.name == "iron_fence" ? 1024U :
            (texture.name == "iron_plate" || texture.id >= 31U) ? 1254U : 256U;
        CHECK(resident != nullptr && resident->width == expected_width &&
            resident->height == (sign ? 256U : expected_width));
    }
    CHECK(textures.metrics().resident == 54U);
    CHECK(textures.resolve(123456U, true) == fallback_texture_id);
    CHECK(textures.resolve(123456U, false) == 0U);
    TextureDefinition duplicate{}; duplicate.id = 1U; duplicate.name = "duplicate"; duplicate.source_path = "duplicate.jpg";
    CHECK(!textures.register_texture(duplicate, &message));
    CHECK(textures.evict(1U));
    CHECK(textures.find(1U)->residency == TextureResidency::NonResident);

    const auto boundary_root = std::filesystem::temp_directory_path() /
        "metroplex_texture_boundary_test";
    std::filesystem::remove_all(boundary_root, error);
    std::filesystem::create_directories(boundary_root / "textures/buildings", error);
    std::filesystem::create_directories(boundary_root / "textures/roads", error);
    std::filesystem::create_directories(boundary_root / "outside", error);
    { std::ofstream file(boundary_root / "textures/roads/shared.png", std::ios::binary); file << "fixture"; }
    { std::ofstream file(boundary_root / "outside/escaped.png", std::ios::binary); file << "fixture"; }
    const auto boundary_manifest = boundary_root / "textures/buildings/textures.manifest";
    { std::ofstream file(boundary_manifest); file << "texture|1|shared|../roads/shared.png|BaseColor|test|generated|fixture\n"; }
    TextureRegistry boundary_textures;
    CHECK(boundary_textures.load_manifest(boundary_manifest, &message));
    CHECK(boundary_textures.find("shared") != nullptr);
    if (const auto* shared = boundary_textures.find("shared"))
        CHECK(shared->source_path == std::filesystem::weakly_canonical(boundary_root / "textures/roads/shared.png"));
    { std::ofstream file(boundary_manifest); file << "texture|1|escaped|../../outside/escaped.png|BaseColor|test|generated|fixture\n"; }
    CHECK(!boundary_textures.load_manifest(boundary_manifest, &message));
    { std::ofstream file(boundary_manifest); file << "texture|1|absolute|" <<
        std::filesystem::absolute(boundary_root / "outside/escaped.png").string() <<
        "|BaseColor|test|generated|fixture\n"; }
    CHECK(!boundary_textures.load_manifest(boundary_manifest, &message));
    const auto linked_directory = boundary_root / "textures/buildings/linked";
    std::filesystem::create_directory_symlink(boundary_root / "outside", linked_directory, error);
    if (!error) {
        { std::ofstream file(boundary_manifest); file << "texture|1|linked|linked/escaped.png|BaseColor|test|generated|fixture\n"; }
        CHECK(!boundary_textures.load_manifest(boundary_manifest, &message));
    }
    std::filesystem::remove_all(boundary_root, error);

    MaterialRegistry materials;
    CHECK(materials.load_manifest(asset_root / "materials/buildings.manifest", textures, &message));
    CHECK(materials.definitions().size() == 12U);
    CHECK(materials.find("wall_brick") != nullptr);
    CHECK(materials.find("wall_brick")->normal == 0U);
    AssetRuntimeRegistry assets;
    CHECK(assets.load_directory(asset_root / "buildings", materials, &message));
    CHECK(assets.metrics().building_assets == 7U);
    CHECK(assets.metrics().attachment_slots >= 7U);
    CHECK(assets.find("factory") != nullptr);

    const auto temp = std::filesystem::temp_directory_path();
    const auto mtx_path = temp / "metroplex_roundtrip.mtx";
    MtxBuildingAsset roundtrip = *assets.find("detached_house");
    roundtrip.id = 9001U; roundtrip.name = "roundtrip";
    CHECK(write_mtx(mtx_path, roundtrip, &message));
    MtxBuildingAsset decoded{}; CHECK(read_mtx(mtx_path, decoded, &message));
    CHECK(decoded.id == roundtrip.id && decoded.attachment_slots == roundtrip.attachment_slots);
    const auto corrupt_jpeg = temp / "metroplex_corrupt.jpg";
    { std::ofstream output(corrupt_jpeg, std::ios::binary | std::ios::trunc); output << "not a jpeg"; }
    CHECK(!inspect_texture_dimensions(corrupt_jpeg, &message).has_value());
    const auto corrupt_mtx = temp / "metroplex_corrupt.mtx";
    { std::ofstream output(corrupt_mtx, std::ios::trunc); output << "WRONG|99\n"; }
    CHECK(!read_mtx(corrupt_mtx, decoded, &message));
    std::filesystem::remove(mtx_path, error); std::filesystem::remove(corrupt_jpeg, error); std::filesystem::remove(corrupt_mtx, error);
}

void ui_icon_system_tests() {
    using namespace metroplex;
    using namespace ui;

    auto& system = UiIconSystem::instance();
    std::string message;
    const bool loaded = system.load_default(&message);
    if (!loaded) std::cerr << "UI icon atlas load: " << message << '\n';
    CHECK(loaded);
    const auto atlas = system.atlas();
    CHECK(atlas != nullptr);
    if (atlas == nullptr) return;
    CHECK(atlas->valid());
    CHECK(validate_ui_icon_atlas(*atlas, &message));
    CHECK(atlas->page_count == 1U);
    CHECK(atlas->width > 0U && atlas->height > 0U);
    CHECK(atlas->width <= 2048U && atlas->height <= 2048U);
    CHECK(atlas->pixels.size() == static_cast<std::size_t>(atlas->width) * atlas->height * atlas->page_count);
    CHECK(std::any_of(atlas->pixels.begin(), atlas->pixels.end(), [](std::uint8_t value) { return value != 0U; }));
    const auto semantic_count = static_cast<std::size_t>(UiIcon::Count) - 1U;
    CHECK(semantic_count == 73U);
    CHECK(atlas->entries.size() == semantic_count * ui_icon_raster_sizes.size());

    for (std::uint16_t raw = 1U; raw < static_cast<std::uint16_t>(UiIcon::Count); ++raw) {
        const auto icon = static_cast<UiIcon>(raw);
        CHECK(is_valid_ui_icon(icon));
        CHECK(!ui_icon_name(icon).empty());
        CHECK(!ui_icon_tooltip(icon).empty());
        CHECK(ui_icon_from_name(ui_icon_name(icon)) == icon);
        for (const auto size : ui_icon_raster_sizes) {
            const auto entry = system.resolve(icon, static_cast<float>(size));
            CHECK(entry.icon == icon);
            CHECK(entry.page < atlas->page_count);
            CHECK(entry.pixel_width == size && entry.pixel_height == size);
            CHECK(entry.x + entry.pixel_width <= atlas->width);
            CHECK(entry.y + entry.pixel_height <= atlas->height);
            CHECK(entry.u0 >= 0.0F && entry.v0 >= 0.0F && entry.u1 <= 1.0F && entry.v1 <= 1.0F);
            CHECK(entry.u0 < entry.u1 && entry.v0 < entry.v1);
        }
    }
    CHECK(system.resolve(UiIcon::Roads, 17.0F).pixel_width == 20U);
    CHECK(system.resolve(UiIcon::Roads, 25.0F).pixel_width == 32U);
    CHECK(system.resolve(UiIcon::Roads, 40.0F).pixel_width == 48U);
    CHECK(system.resolve(UiIcon::Roads, 96.0F).pixel_width == 48U);
    CHECK(system.resolve(static_cast<UiIcon>(0xFFFFU), 24.0F).icon == UiIcon::Missing);

    const auto residential = system.resolve(UiIcon::Residential, 24.0F);
    const auto commercial = system.resolve(UiIcon::Commercial, 24.0F);
    const auto industrial = system.resolve(UiIcon::Industrial, 24.0F);
    const auto office = system.resolve(UiIcon::Office, 24.0F);
    const auto cell_hash = [&atlas](const UiIconAtlasEntry& entry) {
        std::uint64_t hash = 1469598103934665603ULL;
        const std::size_t page_stride = static_cast<std::size_t>(atlas->width) * atlas->height;
        for (std::uint32_t y = 0U; y < entry.pixel_height; ++y) {
            for (std::uint32_t x = 0U; x < entry.pixel_width; ++x) {
                const auto offset = static_cast<std::size_t>(entry.page) * page_stride +
                    static_cast<std::size_t>(entry.y + y) * atlas->width + entry.x + x;
                hash ^= atlas->pixels[offset];
                hash *= 1099511628211ULL;
            }
        }
        return hash;
    };
    const std::array zoning_hashes{cell_hash(residential), cell_hash(commercial),
        cell_hash(industrial), cell_hash(office)};
    for (std::size_t left = 0U; left < zoning_hashes.size(); ++left) {
        for (std::size_t right = left + 1U; right < zoning_hashes.size(); ++right) {
            CHECK(zoning_hashes[left] != zoning_hashes[right]);
        }
    }

    const auto encoded = encode_ui_icon_atlas_payload(*atlas, &message);
    CHECK(!encoded.empty());
    UiIconAtlas decoded{};
    CHECK(decode_ui_icon_atlas_payload(encoded, decoded, &message));
    CHECK(decoded.valid());
    CHECK(encode_ui_icon_atlas_payload(decoded, &message) == encoded);
    auto truncated = encoded;
    truncated.pop_back();
    CHECK(!decode_ui_icon_atlas_payload(truncated, decoded, &message));

    const auto runtime_path = shipping::RuntimePaths::from_process().asset_root /
        std::filesystem::path{std::string{ui_icon_runtime_asset}};
    const auto container = assets::read_runtime_asset(runtime_path);
    CHECK(container.header.type == static_cast<std::uint16_t>(assets::AssetType::UiIconAtlas));
    UiIconAtlas file_atlas{};
    CHECK(read_ui_icon_atlas(runtime_path, file_atlas, &message));
    CHECK(file_atlas.content_hash == atlas->content_hash);

    const auto temp = std::filesystem::temp_directory_path();
    const auto roundtrip_path = temp / "metroplex_ui_icon_roundtrip.masset";
    CHECK(write_ui_icon_atlas(roundtrip_path, file_atlas, &message));
    UiIconAtlas roundtrip{};
    CHECK(read_ui_icon_atlas(roundtrip_path, roundtrip, &message));
    CHECK(roundtrip.content_hash == file_atlas.content_hash);
    const auto wrong_type_path = temp / "metroplex_ui_icon_wrong_type.masset";
    assets::write_runtime_asset(wrong_type_path, assets::AssetType::Generic, encoded);
    CHECK(!read_ui_icon_atlas(wrong_type_path, roundtrip, &message));
    std::error_code cleanup;
    std::filesystem::remove(roundtrip_path, cleanup);
    std::filesystem::remove(wrong_type_path, cleanup);
}

void job_tests() {
    metroplex::jobs::JobSystem jobs(2);
    std::atomic<int> counter = 0;
    for (int i = 0; i < 32; ++i) jobs.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    jobs.wait_idle();
    CHECK(counter == 32);

    std::vector<std::function<void()>> batch;
    batch.reserve(32U);
    for (int i = 0; i < 32; ++i) {
        batch.emplace_back([&counter] {
            counter.fetch_add(1, std::memory_order_relaxed);
        });
    }
    jobs.submit_many(std::move(batch));
    jobs.wait_idle();
    CHECK(counter == 64);

    std::atomic<bool> nested_wait_rejected = false;
    jobs.submit([&] {
        try {
            jobs.wait_idle();
        } catch (const std::logic_error&) {
            nested_wait_rejected.store(true, std::memory_order_relaxed);
        }
    });
    jobs.wait_idle();
    CHECK(nested_wait_rejected.load(std::memory_order_relaxed));

    jobs.submit_named("intentional failure", [] {
        throw std::runtime_error("diagnostic payload");
    });
    bool named_failure_propagated = false;
    try {
        jobs.wait_idle();
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        named_failure_propagated = message.find("intentional failure") != std::string::npos &&
            message.find("diagnostic payload") != std::string::npos;
    }
    CHECK(named_failure_propagated);

    jobs.submit_named("polled failure", [] { throw 7; });
    std::vector<metroplex::jobs::JobFailure> polled_failures;
    const auto poll_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (polled_failures.empty() && std::chrono::steady_clock::now() < poll_deadline) {
        polled_failures = jobs.take_failures();
        std::this_thread::yield();
    }
    CHECK(polled_failures.size() == 1U);
    if (!polled_failures.empty()) {
        CHECK(polled_failures.front().name == "polled failure");
        CHECK(polled_failures.front().message == "non-standard exception");
    }

    std::vector<std::function<void()>> invalid_batch;
    invalid_batch.emplace_back([&counter] { counter.fetch_add(1000); });
    invalid_batch.emplace_back();
    bool invalid_batch_rejected = false;
    try { jobs.submit_many(std::move(invalid_batch)); }
    catch (const std::invalid_argument&) { invalid_batch_rejected = true; }
    CHECK(invalid_batch_rejected);
    jobs.wait_idle();
    CHECK(counter == 64);
}

void windows_pointer_injection_tests() {
#ifdef _WIN32
    metroplex::platform::windows::Win32Window window;
    std::int32_t delta_x = 0;
    std::int32_t delta_y = 0;
    window.inject_mouse_button(2U, true, 100, 100);
    window.inject_mouse_move(124, 82);
    CHECK(window.mouse_x() == 124 && window.mouse_y() == 82);
    CHECK(window.consume_right_drag(delta_x, delta_y));
    CHECK(delta_x == 24 && delta_y == -18);
    CHECK(!window.consume_right_drag(delta_x, delta_y));
    window.inject_mouse_button(2U, false, 124, 82);
    CHECK(!window.consume_right_click());

    window.inject_mouse_button(1U, true, 300, 240);
    window.inject_mouse_move(281, 267);
    CHECK(window.mouse_x() == 281 && window.mouse_y() == 267);
    CHECK(window.consume_middle_drag(delta_x, delta_y));
    CHECK(delta_x == -19 && delta_y == 27);
    window.inject_mouse_cancel(1U, 281, 267);
    CHECK(!window.consume_middle_drag(delta_x, delta_y));
#endif
}

void chunk_world_tests() {
    using metroplex::world::ChunkState;
    using metroplex::world::ChunkWorld;
    const metroplex::world::WorldConfig config{10'000, 4, 0x1234};
    ChunkWorld world(config);
    CHECK(world.chunks().size() == 4);
    CHECK(world.total_population() == config.population);
    CHECK(world.validate_invariants());

    const auto coord = world.chunks()[0].coord();
    CHECK(world.chunks()[0].state() == ChunkState::Cold);
    CHECK(world.set_state(coord, ChunkState::Hot));
    CHECK(world.chunks()[0].detail().size() == world.chunks()[0].aggregate().population);
    const std::vector<metroplex::world::PopulationRecord> original_detail(world.chunks()[0].detail().begin(), world.chunks()[0].detail().end());
    const auto original_aggregate = world.chunks()[0].aggregate();
    CHECK(world.set_state(coord, ChunkState::Warm));
    CHECK(world.chunks()[0].detail().empty());
    CHECK(world.chunks()[0].aggregate().population == original_aggregate.population);
    CHECK(world.chunks()[0].aggregate().employed == original_aggregate.employed);
    CHECK(world.set_state(coord, ChunkState::Hot));
    CHECK(std::vector<metroplex::world::PopulationRecord>(world.chunks()[0].detail().begin(), world.chunks()[0].detail().end()) == original_detail);
    CHECK(world.chunks()[0].aggregate() == original_aggregate);

    ChunkWorld same_world(config);
    CHECK(same_world.set_state(coord, ChunkState::Hot));
    CHECK(std::vector<metroplex::world::PopulationRecord>(same_world.chunks()[0].detail().begin(), same_world.chunks()[0].detail().end()) == original_detail);
    CHECK(!world.set_state(coord, static_cast<ChunkState>(255)));
    CHECK(!world.set_state({999, 999}, ChunkState::Hot));
    CHECK(world.set_resident(coord, false));
    CHECK(world.chunks()[0].detail().empty());
    CHECK(world.validate_invariants());
    CHECK(world.set_resident(coord, true));
    CHECK(world.chunks()[0].detail().size() == original_detail.size());
    CHECK(world.total_population() == config.population);

    // World placement coordinates are measured in metres. The compact Phase 1
    // simulation can contain only a strip of aggregate chunks, so authored
    // facilities outside that strip must still resolve to the nearest owner.
    const auto* exact_world_chunk = world.find_nearest_world_chunk(200.0, 10.0, 128.0);
    CHECK(exact_world_chunk != nullptr);
    CHECK((exact_world_chunk->coord() == metroplex::world::ChunkCoord{1, 0}));
    const auto* outer_world_chunk = world.find_nearest_world_chunk(450.0, 600.0, 128.0);
    CHECK(outer_world_chunk != nullptr);
    CHECK((outer_world_chunk->coord() == metroplex::world::ChunkCoord{3, 0}));
    const auto* negative_world_chunk = world.find_nearest_world_chunk(-200.0, 400.0, 128.0);
    CHECK(negative_world_chunk != nullptr);
    CHECK((negative_world_chunk->coord() == metroplex::world::ChunkCoord{0, 0}));
    CHECK(world.find_nearest_world_chunk(0.0, 0.0, 0.0) == nullptr);
    CHECK(world.find_nearest_world_chunk(
        std::numeric_limits<double>::quiet_NaN(), 0.0, 128.0) == nullptr);
}

void chunk_index_tests() {
    metroplex::world::ChunkWorld world({65'536, 65'536, 0x55AA});
    CHECK(world.find(world.chunks().front().coord()) == &world.chunks().front());
    CHECK(world.find(world.chunks().back().coord()) == &world.chunks().back());
    CHECK(world.find({-1, -1}) == nullptr);
    CHECK(world.find({std::numeric_limits<std::int32_t>::max(), 0}) == nullptr);
    CHECK(world.validate_invariants());
    CHECK(world.memory_breakdown().chunk_index_bytes > 0);
}

void camera_projection_tests() {
    using namespace metroplex::graphics;
    constexpr std::uint32_t width = 1920U;
    constexpr std::uint32_t height = 1080U;
    constexpr double aspect = static_cast<double>(width) / static_cast<double>(height);

    const auto project = [](const RoadCamera& camera, double world_x, double world_y, double world_z,
                             std::uint32_t viewport_width, std::uint32_t viewport_height) {
        const auto rows = camera.clip_rows(static_cast<double>(viewport_width) /
            static_cast<double>(viewport_height));
        const double value[4]{world_x - camera.center_x, world_y, world_z - camera.center_y, 1.0};
        double clip[4]{};
        for (std::size_t row = 0; row < 4U; ++row) {
            for (std::size_t column = 0; column < 4U; ++column) {
                clip[row] += static_cast<double>(rows[row * 4U + column]) * value[column];
            }
        }
        const double inverse_w = 1.0 / clip[3];
        return std::array<double, 4>{
            (clip[0] * inverse_w * 0.5 + 0.5) * static_cast<double>(viewport_width),
            (0.5 - clip[1] * inverse_w * 0.5) * static_cast<double>(viewport_height),
            clip[2] * inverse_w,
            clip[3]};
    };

    RoadCamera perspective{};
    perspective.center_x = 12'345.0;
    perspective.center_y = -6'789.0;
    perspective.world_height = 180.0;
    perspective.yaw = 0.63;
    perspective.pitch = 0.74;
    perspective.target_height = 37.0;
    perspective.distance = std::numeric_limits<double>::quiet_NaN();
    perspective.projection = CameraProjection::Perspective;
    sanitize_camera(perspective);
    CHECK(perspective.projection == CameraProjection::Perspective);
    CHECK(std::abs(perspective.vertical_fov - road_camera_default_vertical_fov) < 1.0e-12);
    const double expected_distance = perspective.world_height /
        (2.0 * std::tan(perspective.vertical_fov * 0.5));
    CHECK(std::abs(perspective.distance - expected_distance) < 1.0e-9);

    const auto eye = perspective.eye_position();
    CHECK(std::all_of(eye.begin(), eye.end(), [](double value) { return std::isfinite(value); }));
    CHECK(eye[1] > perspective.target_height);
    const auto rows = perspective.clip_rows(aspect);
    CHECK(std::all_of(rows.begin(), rows.end(), [](float value) { return std::isfinite(value); }));
    CHECK(std::abs(rows[12]) + std::abs(rows[13]) + std::abs(rows[14]) > 0.0F);
    const auto projected_target = project(perspective, perspective.center_x, perspective.target_height,
        perspective.center_y, width, height);
    CHECK(projected_target[3] > 0.0);
    CHECK(projected_target[2] >= 0.0 && projected_target[2] <= 1.0);
    CHECK(std::abs(projected_target[0] - static_cast<double>(width) * 0.5) < 1.0e-3);
    CHECK(std::abs(projected_target[1] - static_cast<double>(height) * 0.5) < 1.0e-3);

    double upper_left_origin[3]{}; double upper_left_direction[3]{};
    double lower_right_origin[3]{}; double lower_right_direction[3]{};
    perspective.screen_ray(0.0, 0.0, width, height, upper_left_origin, upper_left_direction);
    perspective.screen_ray(static_cast<double>(width), static_cast<double>(height), width, height,
        lower_right_origin, lower_right_direction);
    for (std::size_t component = 0; component < 3U; ++component) {
        CHECK(std::abs(upper_left_origin[component] - eye[component]) < 1.0e-9);
        CHECK(std::abs(lower_right_origin[component] - eye[component]) < 1.0e-9);
    }
    CHECK(std::hypot(upper_left_direction[0] - lower_right_direction[0],
        upper_left_direction[2] - lower_right_direction[2]) > 0.1);
    CHECK(std::abs(upper_left_direction[1] - lower_right_direction[1]) > 0.01);

    for (const double yaw : {-2.4, -0.3, 0.0, 1.7, 3.0}) {
        for (const double pitch : {0.18, 0.62, 1.05}) {
            RoadCamera camera = perspective;
            camera.yaw = yaw;
            camera.pitch = pitch;
            sanitize_camera(camera);
            const double right_x = std::cos(camera.yaw);
            const double right_z = -std::sin(camera.yaw);
            const double forward_x = std::sin(camera.yaw);
            const double forward_z = std::cos(camera.yaw);
            const double point_x = camera.center_x + right_x * camera.world_height * 0.16 +
                forward_x * camera.world_height * 0.04;
            const double point_z = camera.center_y + right_z * camera.world_height * 0.16 +
                forward_z * camera.world_height * 0.04;
            const auto pixel = project(camera, point_x, camera.target_height, point_z, width, height);
            CHECK(pixel[3] > 0.0 && pixel[2] >= 0.0 && pixel[2] <= 1.0);
            const auto inverse = camera.screen_to_world(pixel[0], pixel[1], width, height);
            CHECK(std::abs(inverse.x - point_x) < 2.0e-3);
            CHECK(std::abs(inverse.y - point_z) < 2.0e-3);
        }
    }

    RoadCamera unsafe{};
    unsafe.world_height = 2.0;
    unsafe.pitch = std::numeric_limits<double>::infinity();
    unsafe.target_height = 250.0;
    unsafe.vertical_fov = std::numeric_limits<double>::quiet_NaN();
    unsafe.distance = -1.0;
    unsafe.projection = static_cast<CameraProjection>(255U);
    sanitize_camera(unsafe);
    const auto safe_eye = unsafe.eye_position();
    CHECK(unsafe.projection == CameraProjection::Perspective);
    CHECK(unsafe.pitch >= road_camera_minimum_pitch && unsafe.pitch <= road_camera_maximum_pitch);
    CHECK(std::isfinite(unsafe.distance) && unsafe.distance > 0.0);
    CHECK(std::all_of(safe_eye.begin(), safe_eye.end(), [](double value) { return std::isfinite(value); }));
    CHECK(safe_eye[1] > unsafe.target_height);

    RoadCamera orthographic = perspective;
    orthographic.projection = CameraProjection::Orthographic;
    orthographic.distance = 75.0;
    sanitize_camera(orthographic);
    CHECK(orthographic.distance == 75.0);
    const auto orthographic_rows = orthographic.clip_rows(aspect);
    CHECK(orthographic_rows[12] == 0.0F && orthographic_rows[13] == 0.0F &&
        orthographic_rows[14] == 0.0F && orthographic_rows[15] == 1.0F);
    double left_origin[3]{}; double left_direction[3]{};
    double right_origin[3]{}; double right_direction[3]{};
    orthographic.screen_ray(200.0, 300.0, width, height, left_origin, left_direction);
    orthographic.screen_ray(1700.0, 800.0, width, height, right_origin, right_direction);
    CHECK(std::hypot(left_origin[0] - right_origin[0], left_origin[2] - right_origin[2]) > 1.0);
    for (std::size_t component = 0; component < 3U; ++component) {
        CHECK(std::abs(left_direction[component] - right_direction[component]) < 1.0e-12);
    }
    const double ortho_point_x = orthographic.center_x + 12.0;
    const double ortho_point_z = orthographic.center_y - 9.0;
    const auto ortho_pixel = project(orthographic, ortho_point_x, orthographic.target_height,
        ortho_point_z, width, height);
    const auto ortho_inverse = orthographic.screen_to_world(ortho_pixel[0], ortho_pixel[1], width, height);
    CHECK(std::abs(ortho_inverse.x - ortho_point_x) < 2.0e-3);
    CHECK(std::abs(ortho_inverse.y - ortho_point_z) < 2.0e-3);

    metroplex::rail::RailVehiclePose cab_previous{};
    cab_previous.service_id = 7U;
    cab_previous.trainset_index = 1U;
    cab_previous.x = 100.0;
    cab_previous.z = 200.0;
    cab_previous.elevation = 4.0;
    cab_previous.heading_radians = 0.0;
    cab_previous.speed_metres_per_second = 10.0;
    cab_previous.valid = true;
    auto cab_current = cab_previous;
    cab_current.x = 101.0;
    cab_current.speed_metres_per_second = 12.0;
    const auto cab = build_rail_cab_view(cab_previous, cab_current, 0.5, 200.0);
    CHECK(cab.has_value());
    CHECK(cab->camera.allow_horizon);
    CHECK(cab->camera.pitch > road_camera_maximum_pitch);
    CHECK(std::abs(cab->speed_kmh - 39.6) < 1.0e-6);
    const auto cab_eye = cab->camera.eye_position();
    CHECK(std::abs(cab_eye[0] - 101.6) < 1.0e-6 &&
        std::abs(cab_eye[2] - 199.58) < 1.0e-6);
}

void terrain_tests() {
    using namespace metroplex;
    graphics::RoadCamera camera{}; camera.center_x = std::numeric_limits<double>::quiet_NaN(); camera.world_height = -1.0; camera.pitch = 99.0;
    graphics::sanitize_camera(camera); CHECK(std::isfinite(camera.center_x)); CHECK(camera.world_height >= 2.0 && camera.pitch <= 1.52);
    CHECK(graphics::default_world_scale.valid());
    using namespace terrain;
    TerrainConfig config{};
    config.resolution = 5U;
    config.sample_spacing = 2.0;
    config.fixture = TerrainFixture::Rolling;
    config.seed = 12345U;
    TerrainHeightfield first(config);
    TerrainHeightfield second(config);
    first.update_residency(4.0, 4.0, 1U);
    second.update_residency(4.0, 4.0, 1U);
    CHECK(first.resident_pages().size() == 9U);
    CHECK(first.state_hash() == second.state_hash());
    CHECK(first.find_page({0, 0}) != nullptr);
    CHECK(first.find_page({1, 0}) != nullptr);
    const auto* left = first.find_page({0, 0});
    const auto* right = first.find_page({1, 0});
    for (std::uint32_t z = 0; z < config.resolution; ++z) {
        CHECK(left->heights[static_cast<std::size_t>(z) * config.resolution + config.resolution - 1U] ==
            right->heights[static_cast<std::size_t>(z) * config.resolution]);
    }
    const auto exact = first.sample_height(2.0, 2.0);
    CHECK(static_cast<bool>(exact));
    CHECK(std::abs(exact.height - left->heights[config.resolution + 1U]) < 1.0e-7);
    const auto midpoint = first.sample_height(1.0, 1.0);
    const double expected_midpoint = (left->heights[0] + left->heights[1] +
        left->heights[config.resolution] + left->heights[config.resolution + 1U]) * 0.25;
    CHECK(static_cast<bool>(midpoint));
    CHECK(std::abs(midpoint.height - expected_midpoint) < 1.0e-6);
    const auto gradient = first.sample_gradient(3.0, 3.0);
    CHECK(static_cast<bool>(gradient));
    CHECK(std::abs(std::sqrt(gradient.normal_x * gradient.normal_x + gradient.normal_y * gradient.normal_y +
        gradient.normal_z * gradient.normal_z) - 1.0) < 1.0e-9);
    CHECK(first.sample_height(1000.0, 1000.0).status == TerrainSampleStatus::NotResident);
    CHECK(first.sample_height(std::numeric_limits<double>::quiet_NaN(), 0.0).status == TerrainSampleStatus::InvalidCoordinate);
    CHECK(first.sample_height(std::numeric_limits<double>::max(), 0.0).status == TerrainSampleStatus::InvalidCoordinate);
    const auto quantization = compare_uint16_quantization(left->heights);
    CHECK(quantization.uint16_bytes * 2U == quantization.float32_bytes);
    CHECK(quantization.max_error < 0.001);

    TerrainHeightfield large(config);
    constexpr double large_coordinate = 1'000'000'000.0;
    large.update_residency(large_coordinate, -large_coordinate, 0U);
    CHECK(static_cast<bool>(large.sample_height(large_coordinate, -large_coordinate)));
    const auto large_page = large.page_coord(large_coordinate, -large_coordinate);
    CHECK(large_page.x != 0);
    const double large_origin_x = static_cast<double>(large_page.x) * large.page_extent();
    const double large_origin_z = static_cast<double>(large_page.z) * large.page_extent();
    transport::RoadNetworkSource large_road;
    CHECK(large_road.add_node({1U, {large_origin_x + 2.0, large_origin_z + 2.0}, {}}));
    CHECK(large_road.add_node({2U, {large_origin_x + 6.0, large_origin_z + 6.0}, {}}));
    CHECK(large_road.add_segment({1U, 1U, 2U}));
    CHECK(build_road_elevation_profile(large, large_road, *large_road.find_segment(1U)).complete);

    TerrainHeightfield flat({.resolution = 5U, .sample_spacing = 1.0, .fixture = TerrainFixture::Flat});
    flat.update_residency(0.0, 0.0, 1U);
    CHECK(flat.sample_height(1.25, 2.75).height == 0.0);
    const auto flat_gradient = flat.sample_gradient(1.25, 2.75);
    CHECK(flat_gradient.dx == 0.0 && flat_gradient.dz == 0.0 && flat_gradient.normal_y == 1.0);
    auto& invalid_page = flat.ensure_resident({0, 0});
    invalid_page.heights[0] = std::numeric_limits<float>::infinity();
    CHECK(!invalid_page.validate());
    invalid_page.heights[0] = 0.0f;

    const auto terrain_hash_before_camera_constraint = flat.state_hash();
    graphics::RoadCamera terrain_camera{};
    terrain_camera.center_x = 1.5;
    terrain_camera.center_y = 1.5;
    terrain_camera.world_height = 2.0;
    terrain_camera.pitch = graphics::road_camera_maximum_pitch;
    terrain_camera.target_height = -20.0;
    const auto constrained = graphics::constrain_camera_to_terrain(
        terrain_camera, flat, 0.0, 10.0, 3.0);
    CHECK(constrained.target_sampled && constrained.eye_sampled);
    CHECK(constrained.distance_adjusted);
    CHECK(std::abs(terrain_camera.target_height) < 1.0e-9);
    CHECK(constrained.eye_clearance >= 3.0 - 1.0e-6);
    CHECK(terrain_camera.eye_position()[1] >= constrained.eye_ground_height + 3.0 - 1.0e-6);
    CHECK(flat.state_hash() == terrain_hash_before_camera_constraint);

    graphics::RoadCamera smoothing_camera{};
    smoothing_camera.center_x = 1.5;
    smoothing_camera.center_y = 1.5;
    smoothing_camera.world_height = 100.0;
    smoothing_camera.target_height = -10.0;
    const auto smoothed = graphics::constrain_camera_to_terrain(
        smoothing_camera, flat, 1.0 / 60.0, 10.0, 0.25);
    CHECK(smoothed.target_sampled);
    CHECK(smoothing_camera.target_height > -10.0 && smoothing_camera.target_height < 0.0);
    CHECK(flat.state_hash() == terrain_hash_before_camera_constraint);

    TerrainConfig ridge_constraint_config{};
    ridge_constraint_config.resolution = 33U;
    ridge_constraint_config.sample_spacing = 1.0;
    ridge_constraint_config.fixture = TerrainFixture::Ridge;
    ridge_constraint_config.amplitude = 30.0;
    ridge_constraint_config.seed = 0xC0111510ULL;
    TerrainHeightfield ridge_constraint(ridge_constraint_config);
    ridge_constraint.update_residency(0.0, 0.0, 4U);
    graphics::RoadCamera ridge_camera{};
    ridge_camera.center_x = 0.0;
    ridge_camera.center_y = 0.0;
    ridge_camera.world_height = 2.0;
    ridge_camera.yaw = 1.1;
    ridge_camera.pitch = graphics::road_camera_maximum_pitch;
    ridge_camera.target_height = -100.0;
    const auto ridge_constrained = graphics::constrain_camera_to_terrain(
        ridge_camera, ridge_constraint, 0.0, 10.0, 50.0, 1000.0);
    const auto ridge_eye = ridge_camera.eye_position();
    const auto ridge_final_sample = ridge_constraint.sample_height(ridge_eye[0], ridge_eye[2]);
    CHECK(ridge_constrained.target_sampled && ridge_constrained.eye_sampled);
    CHECK(ridge_constrained.distance_adjusted);
    CHECK(ridge_final_sample.status == TerrainSampleStatus::Resident);
    CHECK(std::abs(ridge_constrained.eye_ground_height - ridge_final_sample.height) < 1.0e-6);
    CHECK(ridge_eye[1] - ridge_final_sample.height >= 50.0 - 1.0e-6);

    TerrainHeightfield render_fallback(config);
    render_fallback.ensure_resident({0, 0});
    const auto resident_fractional_height = render_fallback.sample_height(1.25, 2.75);
    CHECK(resident_fractional_height.status == TerrainSampleStatus::Resident);
    CHECK(render_fallback.release({0, 0}));
    CHECK(render_fallback.stored_edited_pages() == 0U);
    CHECK(std::abs(render_fallback.sample_render_height(1.25, 2.75) -
        resident_fractional_height.height) < 1.0e-6);

    // Collision must keep using edited authority after the eye's page has
    // streamed out. Clamp zoom at its current value so the correction lifts
    // vertically and the final eye remains over the stored edited page.
    TerrainConfig stored_collision_config{};
    stored_collision_config.resolution = 5U;
    stored_collision_config.sample_spacing = 1.0;
    stored_collision_config.fixture = TerrainFixture::Flat;
    TerrainHeightfield stored_collision(stored_collision_config);
    auto& stored_hill = stored_collision.ensure_resident({0, 0});
    std::fill(stored_hill.heights.begin(), stored_hill.heights.end(), 20.0F);
    stored_hill.edited = true;
    stored_hill.dirty = true;
    ++stored_hill.version;
    CHECK(stored_collision.release({0, 0}));
    CHECK(stored_collision.sample_height(2.0, 2.0).status == TerrainSampleStatus::NotResident);
    CHECK(std::abs(stored_collision.sample_render_height(2.0, 2.0) - 20.0F) < 1.0e-6F);
    graphics::RoadCamera stored_target_camera{};
    stored_target_camera.center_x = 2.0;
    stored_target_camera.center_y = 2.0;
    stored_target_camera.world_height = 100.0;
    stored_target_camera.target_height = 0.0;
    const auto stored_target_hash = stored_collision.state_hash();
    const auto stored_target_constrained = graphics::constrain_camera_to_terrain(
        stored_target_camera, stored_collision, 1.0 / 60.0, 10.0, 0.25);
    const double expected_stored_target = 20.0 * (1.0 - std::exp(-10.0 / 60.0));
    CHECK(stored_target_constrained.target_sampled);
    CHECK(std::abs(stored_target_camera.target_height - expected_stored_target) < 1.0e-6);
    CHECK(stored_collision.sample_height(2.0, 2.0).status == TerrainSampleStatus::NotResident);
    CHECK(stored_collision.state_hash() == stored_target_hash);
    graphics::RoadCamera stored_camera{};
    stored_camera.world_height = 16.0;
    stored_camera.pitch = graphics::road_camera_maximum_pitch;
    graphics::sanitize_camera(stored_camera, 2.0, 16.0);
    stored_camera.center_x = 2.0;
    stored_camera.center_y = 2.0 + std::sin(stored_camera.pitch) * stored_camera.distance;
    stored_camera.target_height = 0.0;
    stored_collision.ensure_resident(stored_collision.page_coord(stored_camera.center_x, stored_camera.center_y));
    const auto stored_collision_hash = stored_collision.state_hash();
    const auto stored_constrained = graphics::constrain_camera_to_terrain(
        stored_camera, stored_collision, 0.0, 10.0, 3.0, 16.0);
    const auto stored_final_eye = stored_camera.eye_position();
    const auto stored_final_ground = stored_collision.sample_render_height(stored_final_eye[0], stored_final_eye[2]);
    CHECK(stored_constrained.target_sampled && stored_constrained.eye_sampled);
    CHECK(stored_constrained.distance_adjusted);
    CHECK(stored_collision.sample_height(stored_final_eye[0], stored_final_eye[2]).status ==
        TerrainSampleStatus::NotResident);
    CHECK(std::abs(stored_final_ground - 20.0F) < 1.0e-5F);
    CHECK(std::abs(stored_constrained.eye_ground_height - stored_final_ground) < 1.0e-5);
    CHECK(stored_final_eye[1] - stored_final_ground >= 3.0 - 1.0e-6);
    CHECK(stored_collision.state_hash() == stored_collision_hash);

    graphics::TerrainRenderPageCache render_cache;
    const auto initial_render = render_cache.synchronize(first);
    CHECK(initial_render.pages == first.resident_pages().size());
    CHECK(initial_render.vertices == initial_render.pages * config.resolution * config.resolution);
    CHECK(initial_render.indices == initial_render.pages * (config.resolution - 1U) * (config.resolution - 1U) * 6U);
    TerrainHeightfield cutout_field(config);
    cutout_field.ensure_resident({0, 0});
    const auto cutout_state = cutout_field.state_hash();
    graphics::TerrainRenderPageCache cutout_cache;
    const auto uncut_indices = cutout_cache.synchronize(cutout_field).indices;
    std::vector<graphics::TerrainRenderCutout> cutouts(128, graphics::TerrainRenderCutout{
        4.0, 4.0, 1.0, 0.0, 2.0, 2.0, 1.0e9});
    const auto cut_render = cutout_cache.synchronize(
        cutout_field, nullptr, 0U, 1U, 0U, nullptr, cutouts);
    CHECK(cut_render.indices != uncut_indices);
    CHECK(cut_render.indices <= uncut_indices);
    CHECK(cut_render.vertices <= cutout_field.resident_pages().front()->resolution *
        cutout_field.resident_pages().front()->resolution);
    const auto check_cutout_open = [&] {
        for (const auto* page : cutout_cache.pages()) {
            for (std::size_t index = 0U; index + 2U < page->mesh.indices.size(); index += 3U) {
                const auto& a = page->mesh.vertices[page->mesh.indices[index]].position;
                const auto& b = page->mesh.vertices[page->mesh.indices[index + 1U]].position;
                const auto& c = page->mesh.vertices[page->mesh.indices[index + 2U]].position;
                const auto center_x = (a[0] + b[0] + c[0]) / 3.0F;
                const auto center_z = (a[2] + b[2] + c[2]) / 3.0F;
                CHECK(std::abs(center_x - 4.0F) >= 2.0F - 1.0e-5F ||
                    std::abs(center_z - 4.0F) >= 2.0F - 1.0e-5F);
            }
        }
    };
    check_cutout_open();
    // Close, district and far terrain LODs rebuild different meshes. The
    // portal opening must survive each rebuild instead of vanishing on zoom.
    for (const auto render_step : {2U, 4U}) {
        (void)cutout_cache.synchronize(
            cutout_field, nullptr, render_step, 1U, 0U, nullptr, cutouts);
        check_cutout_open();
    }
    CHECK(cutout_field.state_hash() == cutout_state);

    // A portal straddling a terrain-page boundary must invalidate every
    // affected page immediately. Duplicate/intersecting entrances must remain
    // bounded and produce the same mesh regardless of input ordering.
    TerrainHeightfield boundary_field(config);
    boundary_field.update_residency(4.0, 4.0, 1U);
    const graphics::TerrainRenderCutout boundary_cutout{8.0, 4.0, 1.0, 0.0, 2.5, 1.5, 1.0e9};
    graphics::TerrainRenderPageCache boundary_cache;
    const auto boundary_uncut = boundary_cache.synchronize(boundary_field);
    const auto boundary_uncut_indices = boundary_uncut.indices;
    const auto boundary_before = [&] (terrain::TerrainPageCoord id) {
        for (const auto* page : boundary_cache.pages()) if (page->id == id) return page->source_version;
        return std::uint64_t{0};
    };
    const auto left_before = boundary_before({0, 0});
    const auto right_before = boundary_before({1, 0});
    CHECK(left_before != 0U);
    CHECK(right_before != 0U);
    const auto boundary_update = boundary_cache.synchronize(boundary_field, nullptr, 0U, 1U, 0U, nullptr,
        std::span<const graphics::TerrainRenderCutout>(&boundary_cutout, 1U));
    CHECK(boundary_update.pages_updated + boundary_update.pages_created >= 2U);
    CHECK(boundary_before({0, 0}) != left_before);
    CHECK(boundary_before({1, 0}) != right_before);
    const std::vector<graphics::TerrainRenderCutout> overlapping{
        boundary_cutout, boundary_cutout,
        {8.25, 4.0, 0.0, 1.0, 2.0, 1.25, 1.0e9}};
    graphics::TerrainRenderPageCache overlap_a;
    graphics::TerrainRenderPageCache overlap_b;
    const auto overlap_a_metrics = overlap_a.synchronize(boundary_field, nullptr, 0U, 1U, 0U, nullptr, overlapping);
    auto reversed = overlapping;
    std::reverse(reversed.begin(), reversed.end());
    const auto overlap_b_metrics = overlap_b.synchronize(boundary_field, nullptr, 0U, 1U, 0U, nullptr, reversed);
    CHECK(overlap_a_metrics.indices <= boundary_uncut_indices && overlap_b_metrics.indices <= boundary_uncut_indices);
    CHECK(overlap_a_metrics.indices == overlap_b_metrics.indices);
    CHECK(overlap_a_metrics.vertices == overlap_b_metrics.vertices);
    CHECK(overlap_a.pages().size() == overlap_b.pages().size());
    for (const auto* page_a : overlap_a.pages()) {
        const auto page_b = std::find_if(overlap_b.pages().begin(), overlap_b.pages().end(),
            [page_a](const auto* page) { return page->id == page_a->id; });
        CHECK(page_b != overlap_b.pages().end());
        CHECK((*page_b)->mesh.indices == page_a->mesh.indices);
        CHECK((*page_b)->mesh.vertices.size() == page_a->mesh.vertices.size());
        CHECK((*page_b)->visual_values == page_a->visual_values);
        CHECK(std::equal((*page_b)->mesh.vertices.begin(), (*page_b)->mesh.vertices.end(),
            page_a->mesh.vertices.begin(), page_a->mesh.vertices.end(),
            [](const auto& left, const auto& right) {
                return left.position[0] == right.position[0] &&
                    left.position[1] == right.position[1] && left.position[2] == right.position[2] &&
                    left.normal[0] == right.normal[0] && left.normal[1] == right.normal[1] &&
                    left.normal[2] == right.normal[2];
            }));
    }

    for (auto& cutout : cutouts) cutout.maximum_height = -1.0e9;
    const auto height_gated = cutout_cache.synchronize(
        cutout_field, nullptr, 0U, 1U, 0U, nullptr, cutouts);
    CHECK(height_gated.indices == uncut_indices);
    CHECK(cutout_field.state_hash() == cutout_state);
    first.update_residency(80.0, 0.0, 1U);
    const auto moved_render = render_cache.synchronize(first);
    CHECK(moved_render.pages == 9U);
    CHECK(moved_render.pages_created > 0U && moved_render.pages_destroyed > 0U);

    TerrainHeightfield keep_field(config);
    keep_field.update_residency(4.0, 4.0, 1U);
    CHECK(keep_field.find_page({-1, 0}) != nullptr);
    keep_field.update_residency(4.0 + keep_field.page_extent(), 4.0, 1U);
    CHECK(keep_field.find_page({-1, 0}) == nullptr);
    TerrainHeightfield keep_field_hysteresis(config);
    keep_field_hysteresis.update_residency(4.0, 4.0, 1U);
    keep_field_hysteresis.update_residency(4.0 + keep_field_hysteresis.page_extent(), 4.0, 1U, 2U);
    CHECK(keep_field_hysteresis.find_page({-1, 0}) != nullptr);
    CHECK(keep_field_hysteresis.find_page({2, 0}) != nullptr);

    TerrainHeightfield streamed(config);
    streamed.update_residency(0.0, 0.0, 4U, 4U, 2U);
    CHECK(streamed.residency_metrics().pages_created == 2U);
    CHECK(streamed.resident_pages().size() == 2U);
    streamed.update_residency(0.0, 0.0, 4U, 4U, 2U);
    CHECK(streamed.residency_metrics().pages_created == 2U);
    CHECK(streamed.resident_pages().size() == 4U);

    TerrainHeightfield asynchronously_streamed(config);
    const auto missing = asynchronously_streamed.missing_residency_pages(0.0, 0.0, 1U);
    CHECK(missing.size() == 9U);
    CHECK((missing.front() == TerrainPageCoord{0, 0}));
    std::vector<TerrainPage> completed;
    for (std::size_t index = 0; index < 3U; ++index) {
        completed.push_back(asynchronously_streamed.generate_page_copy(missing[index]));
    }
    const auto applied = asynchronously_streamed.apply_streaming_pages(0.0, 0.0, 2U, completed);
    CHECK(applied.pages_created == 3U);
    CHECK(asynchronously_streamed.resident_pages().size() == 3U);
    std::vector<TerrainPage> no_completed;
    const auto evicted = asynchronously_streamed.apply_streaming_pages(1000.0, 1000.0, 0U, no_completed);
    CHECK(evicted.pages_destroyed == 3U);
    CHECK(asynchronously_streamed.resident_pages().empty());

    CHECK(graphics::terrain_zoom_tile_size(20.0) == 1U);
    CHECK(graphics::terrain_zoom_tile_size(60.0) == 2U);
    CHECK(graphics::terrain_zoom_tile_size(120.0) == 4U);
    CHECK(graphics::terrain_zoom_visual_step(2U, 20.0) == 2U);
    CHECK(graphics::terrain_zoom_visual_step(2U, 60.0) == 4U);
    CHECK(graphics::terrain_zoom_visual_step(2U, 120.0) == 8U);
    CHECK(graphics::camera_residency_radius(16.0, 16.0, 1.0, 2U, 8U) == 2U);
    CHECK(graphics::camera_residency_radius(96.0, 16.0, 16.0 / 9.0, 2U, 8U) == 8U);
    TerrainHeightfield tiled_field(config);
    tiled_field.ensure_resident({0, 0});
    tiled_field.ensure_resident({1, 0});
    tiled_field.ensure_resident({0, 1});
    tiled_field.ensure_resident({1, 1});
    graphics::TerrainRenderPageCache tiled_cache;
    const auto tiled = tiled_cache.synchronize(tiled_field, nullptr, 1U, 2U);
    CHECK(tiled.pages == 1U);
    CHECK(tiled.vertices == 4U * config.resolution * config.resolution);

    TerrainHeightfield partial_tile_field(config);
    partial_tile_field.ensure_resident({0, 0});
    partial_tile_field.ensure_resident({1, 0});
    partial_tile_field.ensure_resident({0, 1});
    graphics::TerrainRenderPageCache partial_tile_cache;
    const auto partial_tile = partial_tile_cache.synchronize(partial_tile_field, nullptr, 1U, 2U);
    CHECK(partial_tile.pages == 0U);
    CHECK(partial_tile_cache.pages().empty());
    partial_tile_field.ensure_resident({1, 1});
    const auto completed_tile = partial_tile_cache.synchronize(partial_tile_field, nullptr, 1U, 2U);
    CHECK(completed_tile.pages == 1U);

    TerrainHeightfield lod_field(config);
    lod_field.update_residency(4.0, 4.0, 1U);
    graphics::TerrainRenderPageCache lod_cache;
    lod_cache.synchronize(lod_field, nullptr, 8U, 4U);
    graphics::TerrainRenderPageCache expected_lod_cache;
    const auto expected_lod = expected_lod_cache.synchronize(lod_field, nullptr, 4U, 2U);
    const auto transitioned_lod = lod_cache.synchronize(lod_field, nullptr, 4U, 2U, 1U);
    CHECK(transitioned_lod.pages == expected_lod.pages);
    CHECK(std::all_of(lod_cache.pages().begin(), lod_cache.pages().end(), [](const auto* page) {
        return page != nullptr && page->tile_size == 2U && page->visual_step == 4U;
    }));

    TerrainHeightfield pan_field(config);
    pan_field.update_residency(4.0, 4.0, 1U);
    graphics::TerrainRenderPageCache pan_cache;
    CHECK(pan_cache.synchronize(pan_field).pages_created > 0U);
    pan_field.update_residency(4.0 + 0.25, 4.0 + 0.25, 1U);
    const auto pan_render = pan_cache.synchronize(pan_field);
    CHECK(pan_render.pages_created == 0U && pan_render.pages_destroyed == 0U && pan_render.gpu_upload_bytes == 0U);
    transport::RoadNetworkSource pan_roads;
    CHECK(pan_roads.add_node({1U, {0.5, 0.5}, {}}));
    CHECK(pan_roads.add_node({2U, {3.5, 0.5}, {}}));
    CHECK(pan_roads.add_segment({1U, 1U, 2U}));
    graphics::RoadRenderPageCache pan_road_cache(8.0);
    pan_road_cache.set_terrain(&pan_field);
    pan_road_cache.mark_all_dirty(pan_roads);
    CHECK(pan_road_cache.rebuild_geometry(pan_roads).rebuilt_pages > 0U);
    const auto still_roads = pan_road_cache.rebuild_geometry(pan_roads);
    CHECK(still_roads.dirty_segments == 0U && still_roads.rebuilt_pages == 0U && still_roads.geometry_upload_bytes == 0U);

    TerrainHeightfield roads(config);
    roads.update_residency(4.0, 4.0, 1U);
    transport::RoadNetworkSource source;
    CHECK(source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(source.add_node({2U, {7.0, 7.0}, {}}));
    CHECK(source.add_segment({1U, 1U, 2U}));
    const auto terrain_profile = build_road_elevation_profile(roads, source, *source.find_segment(1U));
    CHECK(terrain_profile.complete);
    CHECK(terrain_profile.samples.size() > 2U);
    CHECK(terrain_profile.terrain_queries == terrain_profile.samples.size());
    CHECK(std::isfinite(terrain_profile.max_grade));
    const auto terrain_mesh = graphics::build_road_segment_mesh(source, *source.find_segment(1U), nullptr, &roads);
    CHECK(!terrain_mesh.vertices.empty());
    CHECK(terrain_mesh.vertices.front().position[1] != 0.0f);
    auto fixed_segment = *source.find_segment(1U);
    fixed_segment.elevation_mode = transport::RoadElevationMode::Fixed;
    fixed_segment.fixed_elevation = 12.0;
    CHECK(source.remove_segment(1U));
    CHECK(source.add_segment(fixed_segment));
    const auto fixed_profile = build_road_elevation_profile(roads, source, *source.find_segment(1U));
    CHECK(fixed_profile.complete && fixed_profile.terrain_queries == fixed_profile.samples.size());
    CHECK(fixed_profile.samples.front().elevation == 12.0);
    const auto routing_edges = transport::RoadNetwork::compile(source).edges().size();
    fixed_segment.grade = transport::RoadGrade::GradeSeparated;
    CHECK(source.remove_segment(1U)); CHECK(source.add_segment(fixed_segment));
    CHECK(transport::RoadNetwork::compile(source).edges().size() == routing_edges);
    const auto raised = build_road_elevation_profile(roads, source, *source.find_segment(1U));
    CHECK(std::abs(raised.samples.front().elevation - 12.18) < 1.0e-9);

    transport::RoadNetworkSource switched_source;
    CHECK(switched_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(switched_source.add_node({2U, {16.0, 0.0}, {}}));
    transport::RoadSourceSegment switched_segment{1U, 1U, 2U};
    CHECK(switched_source.add_segment(switched_segment));
    terrain::RoadTerrainDependencyIndex switched_dependencies;
    switched_dependencies.rebuild(roads, switched_source);
    CHECK(switched_dependencies.validate());
    CHECK(switched_dependencies.profile(1U) != nullptr);
    auto switched_fixed = switched_segment;
    switched_fixed.elevation_mode = transport::RoadElevationMode::Fixed;
    switched_fixed.fixed_elevation = 9.0;
    CHECK(switched_source.remove_segment(1U));
    CHECK(switched_source.add_segment(switched_fixed));
    switched_dependencies.update_segment(roads, switched_source, 1U);
    CHECK(switched_dependencies.profile(1U) != nullptr);
    CHECK(switched_dependencies.profile(1U)->mode == transport::RoadElevationMode::Fixed);
    CHECK(switched_dependencies.validate());
    CHECK(switched_source.remove_segment(1U));
    switched_dependencies.update_segment(roads, switched_source, 1U);
    CHECK(switched_dependencies.profile(1U) == nullptr);
    const std::array<terrain::TerrainPageCoord, 2U> switched_pages{{{0, 0}, {1, 0}}};
    CHECK(switched_dependencies.dependent_roads(switched_pages).empty());
    CHECK(switched_dependencies.validate());

    transport::RoadNetworkSource smooth_source;
    CHECK(smooth_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(smooth_source.add_node({2U, {10.0, 0.0}, {}}));
    transport::RoadSourceSegment smooth_segment{1U, 1U, 2U};
    for (int x = 1; x < 10; ++x) smooth_segment.geometry.push_back({static_cast<double>(x), 0.0});
    smooth_segment.elevation_mode = transport::RoadElevationMode::Fixed;
    smooth_segment.fixed_elevation = 2.0;
    smooth_segment.fixed_elevation_end = 12.0;
    smooth_segment.linear_vertical_profile = true;
    CHECK(smooth_source.add_segment(smooth_segment));
    const auto smooth_profile = build_road_elevation_profile(
        roads, smooth_source, smooth_source.segments().front());
    CHECK(smooth_profile.complete && smooth_profile.samples.size() == 11U);
    CHECK(std::abs(smooth_profile.samples.front().elevation - 2.0) < 1.0e-9);
    CHECK(std::abs(smooth_profile.samples[5U].elevation - 7.0) < 1.0e-9);
    CHECK(std::abs(smooth_profile.samples.back().elevation - 12.0) < 1.0e-9);
    CHECK(smooth_profile.samples[1U].elevation - smooth_profile.samples[0U].elevation <
        smooth_profile.samples[5U].elevation - smooth_profile.samples[4U].elevation);
    const auto smooth_hit = find_road_elevation_near(roads, smooth_source, {5.0, 0.1}, 0.35);
    CHECK(smooth_hit && smooth_hit->segment_id == 1U);
    CHECK(std::abs(smooth_hit->elevation - 7.0) < 1.0e-9);
    const double elevated_ray_origin[3]{5.0, 20.0, 0.0};
    const double downward_ray[3]{0.0, -1.0, 0.0};
    const auto elevated_ray_hit = find_road_surface_ray(
        roads, smooth_source, elevated_ray_origin, downward_ray, 0.75);
    CHECK(elevated_ray_hit && elevated_ray_hit->segment_id == 1U);
    CHECK(elevated_ray_hit && std::abs(elevated_ray_hit->elevation - 7.0) < 1.0e-9);
    CHECK(elevated_ray_hit && std::abs(elevated_ray_hit->position.x - 5.0) < 1.0e-9);
    const double endpoint_ray_origin[3]{0.2, 20.0, 0.0};
    const auto endpoint_ray_hit = find_road_surface_ray(
        roads, smooth_source, endpoint_ray_origin, downward_ray, 0.75);
    CHECK(endpoint_ray_hit && endpoint_ray_hit->snapped_to_node);
    CHECK(endpoint_ray_hit && endpoint_ray_hit->position.x == 0.0);

    const auto pick = graphics::pick_projected_terrain(roads, 3.0, 3.0, 16.0);
    CHECK(pick.status == TerrainSampleStatus::Resident);
    CHECK(std::isfinite(pick.world_z) && std::isfinite(pick.height));

    TerrainHeightfield slope_terrain({.resolution = 5U, .sample_spacing = 1.0, .fixture = TerrainFixture::Flat});
    auto& slope_page = slope_terrain.ensure_resident({0, 0});
    for (std::uint32_t z = 0; z < 5U; ++z) for (std::uint32_t x = 0; x < 5U; ++x) {
        slope_page.heights[static_cast<std::size_t>(z) * 5U + x] = static_cast<float>(x) * 0.2f;
    }
    transport::RoadNetworkSource slope_source;
    CHECK(slope_source.add_node({1U, {0.5, 0.5}, {}})); CHECK(slope_source.add_node({2U, {3.5, 0.5}, {}}));
    CHECK(slope_source.add_segment({1U, 1U, 2U}));
    const auto slope = build_road_elevation_profile(slope_terrain, slope_source, *slope_source.find_segment(1U));
    CHECK(slope.complete);
    CHECK(std::abs(slope.max_grade - 0.2) < 1.0e-6);
    CHECK(slope.slope_class == RoadSlopeClass::Extreme);
    const auto slope_diagnostic = evaluate_road_construction(slope_terrain, slope_source, *slope_source.find_segment(1U));
    CHECK(slope_diagnostic.classification == RoadConstructionClass::RequiresIntervention);
    CHECK(slope_diagnostic.minimum_transition_length > slope_diagnostic.horizontal_length / 3.0);

    bool rejected = false;
    try { TerrainHeightfield bad({.resolution = 1U}); } catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { TerrainHeightfield bad({.sample_spacing = std::numeric_limits<double>::quiet_NaN()}); }
    catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { TerrainHeightfield bad({.amplitude = std::numeric_limits<double>::infinity()}); }
    catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
}

void terrain_material_tests() {
    using namespace metroplex;
    using namespace terrain;
    CHECK(parse_terrain_debug_mode("slope") == TerrainMaterialDebugMode::Slope);
    CHECK(parse_terrain_debug_mode("rock") == TerrainMaterialDebugMode::RockFactor);
    CHECK(std::string_view(terrain_debug_mode_name(TerrainMaterialDebugMode::WaterProximity)) == "water");
    CHECK(terrain_material_texture_bytes == 0U);

    bool near_water = false;
    WaterBodyType type = WaterBodyType::Lake;
    float proximity = 0.0F;
    float curvature = 0.0F;
    const auto packed = pack_terrain_visual(true, WaterBodyType::Ocean, 0.25F, 0.8F);
    unpack_terrain_visual(packed, near_water, type, proximity, curvature);
    CHECK(near_water && type == WaterBodyType::Ocean);
    CHECK(std::abs(proximity - 0.25F) < 0.08F);
    const auto dry = pack_terrain_visual(false, WaterBodyType::River, 1.0F, 0.2F);
    unpack_terrain_visual(dry, near_water, type, proximity, curvature);
    CHECK(!near_water);
    CHECK(std::abs(curvature - 0.2F) < 0.08F);
    CHECK(std::abs(curvature) > 0.01F);
    TerrainLandCover decoded_cover = TerrainLandCover::Water;
    CHECK(!unpack_terrain_visual_land_cover(dry, decoded_cover));
    const auto forest_visual = pack_terrain_visual_land_cover(TerrainLandCover::Forest, 0.6F);
    unpack_terrain_visual(forest_visual, near_water, type, proximity, curvature);
    CHECK(!near_water);
    CHECK(unpack_terrain_visual_land_cover(forest_visual, decoded_cover));
    CHECK(decoded_cover == TerrainLandCover::Forest);
    CHECK(std::abs(curvature - 0.6F) < 0.08F);
    CHECK(!unpack_terrain_visual_land_cover(packed, decoded_cover));

    const auto first_noise = terrain_hash01(12.0F, -8.0F, 0x4D4554524F504C58ULL, 160.0F);
    const auto second_noise = terrain_hash01(12.0F, -8.0F, 0x4D4554524F504C58ULL, 160.0F);
    CHECK(first_noise == second_noise);
    CHECK(terrain_hash01(12.0F, -8.0F, 1ULL, 160.0F) != first_noise);
    CHECK(terrain_material_lod(12.0F) < terrain_material_lod(80.0F));
    CHECK(terrain_material_lod(400.0F) > 0.7F);

    TerrainMaterialInput flat{};
    flat.normal_y = 1.0F;
    flat.seed = 99U;
    flat.fixture = TerrainFixture::Rolling;
    const auto grass = evaluate_terrain_material(flat);
    CHECK(grass.surface == TerrainSurfaceClass::Grass);
    CHECK(grass.rock < 0.05F);
    CHECK(grass.slope_degrees < 2.0F);
    TerrainMaterialInput forty_five = flat;
    forty_five.normal_x = 0.70710678F;
    forty_five.normal_y = 0.70710678F;
    CHECK(std::abs(evaluate_terrain_material(forty_five).slope_degrees - 45.0F) < 1.0F);
    CHECK(std::abs(terrain_slope_degrees(0.70710678F, 0.70710678F, 0.0F) - 45.0F) < 1.0F);

    TerrainMaterialInput steep = flat;
    steep.normal_x = 0.82F;
    steep.normal_y = 0.40F;
    steep.normal_z = 0.41F;
    const auto rock = evaluate_terrain_material(steep);
    CHECK(rock.rock > 0.55F);
    CHECK(rock.surface == TerrainSurfaceClass::Rock);
    CHECK(rock.slope_degrees > 40.0F);

    TerrainMaterialInput mountain = steep;
    mountain.fixture = TerrainFixture::Ridge;
    const auto mountain_rock = evaluate_terrain_material(mountain);
    CHECK(mountain_rock.rock >= rock.rock);

    TerrainMaterialInput shore = flat;
    shore.near_water = true;
    shore.water_type = WaterBodyType::Ocean;
    shore.water_proximity = 0.0F;
    shore.height = 0.2F;
    shore.fixture = TerrainFixture::Coastal;
    const auto shore_sample = evaluate_terrain_material(shore);
    CHECK(shore_sample.shore > 0.4F);

    TerrainMaterialInput highland = flat;
    highland.height = 20.0F;
    const auto high = evaluate_terrain_material(highland);
    const float grass_sat = grass.albedo[1] - grass.albedo[0];
    const float high_sat = high.albedo[1] - high.albedo[0];
    CHECK(high_sat < grass_sat + 0.02F);

    steep.debug = TerrainMaterialDebugMode::Slope;
    const auto slope_debug = evaluate_terrain_material(steep);
    CHECK(slope_debug.debug[0] > slope_debug.debug[1]);
    flat.debug = TerrainMaterialDebugMode::Slope;
    const auto flat_debug = evaluate_terrain_material(flat);
    CHECK(flat_debug.debug[1] > flat_debug.debug[0]);

    TerrainConfig config{};
    config.resolution = 5U;
    config.sample_spacing = 2.0;
    config.fixture = TerrainFixture::Rolling;
    config.seed = 12345U;
    TerrainHeightfield field(config);
    field.update_residency(4.0, 4.0, 1U);
    graphics::TerrainRenderPageCache cache;
    const auto first = cache.synchronize(field);
    CHECK(first.pages_created > 0U);
    CHECK(cache.pages().front()->visual_values.size() == cache.pages().front()->mesh.vertices.size());
    field.update_residency(4.0 + 0.25, 4.0 + 0.25, 1U);
    const auto pan = cache.synchronize(field);
    CHECK(pan.pages_created == 0U && pan.pages_updated == 0U && pan.pages_destroyed == 0U && pan.gpu_upload_bytes == 0U);

    TerrainConfig hydro_visual{};
    hydro_visual.resolution = 9U;
    hydro_visual.sample_spacing = 1.0;
    hydro_visual.fixture = TerrainFixture::Coastal;
    TerrainHeightfield hydro_visual_field(hydro_visual);
    hydro_visual_field.ensure_resident({0, 0});
    hydro_visual_field.ensure_resident({1, 0});
    graphics::TerrainRenderPageCache hydro_visual_cache;
    CHECK(hydro_visual_cache.synchronize(hydro_visual_field).pages_created > 0U);
    const auto hydro_snap = HydrologySnapshot::build(hydro_visual_field);
    const auto water_snap = WaterGeographySnapshot::build(hydro_visual_field, hydro_snap);
    const auto visual_only = hydro_visual_cache.synchronize(hydro_visual_field, &hydro_snap, 0U, 1U, 0U, &water_snap);
    CHECK(visual_only.pages_created == 0U);
    if (!water_snap.cells().empty()) {
        CHECK(visual_only.pages_updated > 0U);
        CHECK(visual_only.gpu_upload_bytes > 0U);
        CHECK(visual_only.gpu_upload_bytes < hydro_visual_cache.pages().front()->mesh.vertices.size() * sizeof(graphics::TerrainRenderVertex));
    }

    TerrainHeightfield slope_field({.resolution = 5U, .sample_spacing = 1.0, .fixture = TerrainFixture::Flat});
    auto& page = slope_field.ensure_resident({0, 0});
    for (std::uint32_t z = 0; z < page.resolution; ++z) {
        for (std::uint32_t x = 0; x < page.resolution; ++x) {
            page.heights[static_cast<std::size_t>(z) * page.resolution + x] = static_cast<float>(x) * 1.2F;
        }
    }
    page.version += 1U;
    const auto gradient = slope_field.sample_gradient(2.0, 2.0);
    CHECK(gradient.dx > 1.0 && gradient.normal_y < 0.75);
    graphics::TerrainRenderPageCache slope_cache;
    const auto slope_mesh = slope_cache.synchronize(slope_field);
    CHECK(slope_mesh.vertices > 0U);

    const auto rolling_preset = terrain_material_preset(TerrainFixture::Rolling);
    const auto ridge_preset = terrain_material_preset(TerrainFixture::Ridge);
    const auto coastal_preset = terrain_material_preset(TerrainFixture::Coastal);
    CHECK(ridge_preset.rock_slope_start_deg < rolling_preset.rock_slope_start_deg);
    CHECK(coastal_preset.ocean_shore_width > rolling_preset.ocean_shore_width);

    TerrainConfig rolling_water{};
    rolling_water.resolution = 5U;
    rolling_water.sample_spacing = 1.0;
    rolling_water.fixture = TerrainFixture::Rolling;
    rolling_water.water_level = 0.0;
    TerrainHeightfield rolling_field(rolling_water);
    rolling_field.update_residency(2.0, 2.0, 1U);
    graphics::TerrainRenderPageCache rolling_cache;
    rolling_cache.synchronize(rolling_field);
    CHECK(!rolling_cache.pages().empty());
    bool any_false_shore = false;
    for (const auto packed_visual : rolling_cache.pages().front()->visual_values) {
        bool wet = false;
        WaterBodyType body = WaterBodyType::Lake;
        float prox = 0.0F;
        float curve = 0.0F;
        unpack_terrain_visual(packed_visual, wet, body, prox, curve);
        if (wet) any_false_shore = true;
    }
    CHECK(!any_false_shore);

    TerrainConfig coastal_visual_config{};
    coastal_visual_config.resolution = 5U;
    coastal_visual_config.sample_spacing = 1.0;
    coastal_visual_config.fixture = TerrainFixture::Coastal;
    coastal_visual_config.water_level = 1000.0;
    TerrainHeightfield coastal_visual_field(coastal_visual_config);
    coastal_visual_field.ensure_resident({-1, 0});
    coastal_visual_field.ensure_resident({0, 0});
    const auto coastal_hydro = HydrologySnapshot::build(coastal_visual_field);
    const auto coastal_geo = WaterGeographySnapshot::build(coastal_visual_field, coastal_hydro);
    graphics::TerrainRenderPageCache coastal_visual_cache;
    coastal_visual_cache.synchronize(coastal_visual_field, &coastal_hydro, 0U, 1U, 0U, &coastal_geo);
    bool any_true_shore = false;
    for (const auto* visual_page : coastal_visual_cache.pages()) {
        for (const auto packed_visual : visual_page->visual_values) {
            bool wet = false;
            WaterBodyType body = WaterBodyType::Lake;
            float prox = 0.0F;
            float curve = 0.0F;
            unpack_terrain_visual(packed_visual, wet, body, prox, curve);
            if (wet) any_true_shore = true;
        }
    }
    CHECK(any_true_shore);
    CHECK(std::abs(terrain::overview_height(rolling_water, 12.0, -8.0) -
        terrain::procedural_height(rolling_water, 12.0, -8.0)) < 1.0e-6F);
    CHECK(std::abs(rolling_field.sample_generated_height(12.0, -8.0) -
        terrain::procedural_height(rolling_water, 12.0, -8.0)) < 1.0e-4F);

    TerrainConfig coastal_shape = rolling_water;
    coastal_shape.fixture = TerrainFixture::Coastal;
    const auto coastal_west = terrain::procedural_height(coastal_shape, -10000.0, 0.0);
    const auto coastal_east = terrain::procedural_height(coastal_shape, 10000.0, 0.0);
    CHECK(coastal_west < 0.0F && coastal_east > 0.0F);
    TerrainConfig valley_shape = rolling_water;
    valley_shape.fixture = TerrainFixture::RiverValley;
    CHECK(terrain::procedural_height(valley_shape, 0.0, 0.0) + 10.0F <
        terrain::procedural_height(valley_shape, 1600.0, 0.0));
    for (const auto fixture : {TerrainFixture::Rolling, TerrainFixture::Ridge,
        TerrainFixture::Coastal, TerrainFixture::RiverValley}) {
        TerrainConfig deterministic = rolling_water;
        deterministic.fixture = fixture;
        const auto first_sample = terrain::procedural_height(deterministic, 123.5, -987.25);
        CHECK(std::isfinite(first_sample) && first_sample ==
            terrain::procedural_height(deterministic, 123.5, -987.25));
    }
    const auto rolling_origin = terrain::procedural_height(rolling_water, 0.0, 0.0);
    const auto rolling_x = terrain::procedural_height(rolling_water, 18000.0, 0.0);
    const auto rolling_z = terrain::procedural_height(rolling_water, 0.0, 18000.0);
    const auto rolling_far = terrain::procedural_height(rolling_water, 18000.0, 18000.0);
    const auto rolling_min = std::min({rolling_origin, rolling_x, rolling_z, rolling_far});
    const auto rolling_max = std::max({rolling_origin, rolling_x, rolling_z, rolling_far});
    CHECK(rolling_max - rolling_min > 1.0F);

    TerrainConfig legacy_rolling = rolling_water;
    legacy_rolling.generator_version = terrain_generator_legacy_version;
    CHECK(terrain::procedural_height(legacy_rolling, 123.5, -987.25) !=
        terrain::procedural_height(rolling_water, 123.5, -987.25));
    TerrainConfig ridge_v2 = rolling_water;
    ridge_v2.fixture = TerrainFixture::Ridge;
    float ridge_minimum = std::numeric_limits<float>::max();
    float ridge_maximum = std::numeric_limits<float>::lowest();
    for (double z = -4000.0; z <= 4000.0; z += 1000.0) {
        for (double x = 2000.0; x <= 6000.0; x += 1000.0) {
            const auto height = terrain::procedural_height(ridge_v2, x, z);
            ridge_minimum = std::min(ridge_minimum, height);
            ridge_maximum = std::max(ridge_maximum, height);
        }
    }
    CHECK(ridge_maximum - ridge_minimum > 100.0F);
    float ridge_spawn_minimum = std::numeric_limits<float>::max();
    float ridge_spawn_maximum = std::numeric_limits<float>::lowest();
    for (double z = -128.0; z <= 128.0; z += 32.0) {
        for (double x = -128.0; x <= 128.0; x += 32.0) {
            const auto height = terrain::procedural_height(ridge_v2, x, z);
            ridge_spawn_minimum = std::min(ridge_spawn_minimum, height);
            ridge_spawn_maximum = std::max(ridge_spawn_maximum, height);
        }
    }
    CHECK(ridge_spawn_maximum - ridge_spawn_minimum < 80.0F);
    TerrainConfig legacy_ridge = ridge_v2;
    legacy_ridge.generator_version = terrain_generator_legacy_version;
    CHECK(terrain::procedural_height(legacy_ridge, 4200.0, 1000.0) !=
        terrain::procedural_height(ridge_v2, 4200.0, 1000.0));
    std::size_t buildable_samples = 0U;
    std::size_t sampled_slopes = 0U;
    for (int z = -10; z <= 10; ++z) {
        for (int x = -10; x <= 10; ++x) {
            const double world_x = static_cast<double>(x) * 16.0;
            const double world_z = static_cast<double>(z) * 16.0;
            const auto center = terrain::procedural_height(rolling_water, world_x, world_z);
            const auto east = terrain::procedural_height(rolling_water, world_x + 16.0, world_z);
            const auto south = terrain::procedural_height(rolling_water, world_x, world_z + 16.0);
            const auto grade = std::hypot(static_cast<double>(east - center),
                static_cast<double>(south - center)) / 16.0;
            ++sampled_slopes;
            if (grade <= 0.12) ++buildable_samples;
        }
    }
    CHECK(buildable_samples * 10U >= sampled_slopes * 9U);
}

void infrastructure_alignment_tests() {
    using namespace metroplex::transport;
    const InfrastructureCrossSection road_section{8.0, 4.5, 0.30, 0.35, 0.40};
    const std::vector<InfrastructureAlignmentSample> through_hill{
        {0.0, 0.0, 0.0, 0.0, 0.0},
        {10.0, 10.0, 0.0, 0.0, 8.0},
        {20.0, 20.0, 4.0, 0.0, 8.0},
        {30.0, 30.0, 8.0, 0.0, 0.0},
    };
    const auto alignment_a = classify_infrastructure_alignment(through_hill, road_section);
    const auto alignment_b = classify_infrastructure_alignment(through_hill, road_section);
    CHECK(alignment_a.complete && alignment_a.tunnel_length > 0.0);
    CHECK(alignment_a.spans == alignment_b.spans);
    const auto portals = build_tunnel_portals(alignment_a);
    CHECK(portals.size() == 2U);
    CHECK(portals.front().enters_tunnel && !portals.back().enters_tunnel);
    CHECK(std::hypot(portals.front().tangent_x, portals.front().tangent_z) > 0.99);
    CHECK(portals.front().opening_width > road_section.width);
    const auto costs = estimate_infrastructure_cost(alignment_a);
    CHECK(costs.tunnel_length == alignment_a.tunnel_length);
    CHECK(costs.portal_count == 2U && costs.tunnel_cross_section > 0.0);
    CHECK(costs.estimated_tunnel_cost > costs.estimated_earthwork_cost);
    const auto earthworks = build_infrastructure_earthwork_plan(alignment_a,
        {.shoulder_width = 1.5, .transition_margin = 3.0});
    CHECK(earthworks.complete);
    CHECK(earthworks.maximum_affected_half_width == road_section.width * 0.5 + 4.5);
    CHECK(std::all_of(earthworks.samples.begin(), earthworks.samples.end(),
        [&](const auto& sample) {
            return sample.affected_half_width <= road_section.width * 0.5 + 4.5 + 1.0e-9;
        }));
    CHECK(std::none_of(earthworks.samples.begin(), earthworks.samples.end(),
        [&](const auto& sample) {
            return sample.distance > alignment_a.spans.front().end_distance + 1.0e-8 &&
                sample.distance < alignment_a.spans.back().start_distance - 1.0e-8;
        }));
    CHECK(std::count_if(earthworks.samples.begin(), earthworks.samples.end(),
        [](const auto& sample) { return sample.starts_span; }) == 2);

    const std::vector<InfrastructureAlignmentSample> surface_samples{
        {0.0, 15.0, -10.0, 0.0, 0.0}, {20.0, 15.0, 10.0, 0.0, 0.0}};
    const auto surface = classify_infrastructure_alignment(surface_samples, road_section);
    const std::vector<InfrastructureAlignmentSample> deep_samples{
        {0.0, 0.0, 0.0, -8.0, 0.0}, {30.0, 30.0, 0.0, -8.0, 0.0}};
    const auto deep = classify_infrastructure_alignment(deep_samples, road_section);
    const auto tunnel_under_surface = evaluate_infrastructure_clearance(deep, surface);
    CHECK(tunnel_under_surface.intersects_in_plan);
    CHECK(tunnel_under_surface.clearance_satisfied);
    CHECK(!tunnel_under_surface.creates_surface_junction);

    const std::vector<InfrastructureAlignmentSample> shallow_crossing_samples{
        {0.0, 15.0, -10.0, -10.0, 0.0}, {20.0, 15.0, 10.0, -10.0, 0.0}};
    const auto shallow_crossing = classify_infrastructure_alignment(
        shallow_crossing_samples, road_section);
    const auto tunnel_conflict = evaluate_infrastructure_clearance(deep, shallow_crossing);
    CHECK(tunnel_conflict.intersects_in_plan && !tunnel_conflict.clearance_satisfied);
    CHECK(tunnel_conflict.reason == "InsufficientVerticalClearance");

    const std::vector<InfrastructureAlignmentSample> deep_crossing_samples{
        {0.0, 15.0, -10.0, -22.0, 0.0}, {20.0, 15.0, 10.0, -22.0, 0.0}};
    const auto deep_crossing = classify_infrastructure_alignment(
        deep_crossing_samples, road_section);
    CHECK(evaluate_infrastructure_clearance(deep, deep_crossing).clearance_satisfied);
    const std::vector<InfrastructureAlignmentSample> surface_crossing_samples{
        {0.0, 0.0, 0.0, 0.0, 0.0}, {30.0, 30.0, 0.0, 0.0, 0.0}};
    const auto surface_crossing = classify_infrastructure_alignment(
        surface_crossing_samples, road_section);
    const auto junction = evaluate_infrastructure_clearance(surface_crossing, surface);
    CHECK(junction.creates_surface_junction && junction.clearance_satisfied);

    // A tunnel's logical alignment, classification and portals are derived
    // deterministically from saved road vertical state; no mesh is persisted.
    metroplex::terrain::TerrainConfig flat_config{.resolution = 9U, .sample_spacing = 1.0,
        .fixture = metroplex::terrain::TerrainFixture::Flat, .water_level = -100.0};
    metroplex::terrain::TerrainHeightfield flat_terrain(flat_config);
    flat_terrain.update_residency(8.0, 0.0, 3U);
    metroplex::terrain::TerrainHeightfield hill_terrain(flat_config);
    hill_terrain.update_residency(8.0, 0.0, 3U);
    for (std::size_t dab = 0U; dab < 8U; ++dab) {
        CHECK(metroplex::terrain::apply_terrain_brush(hill_terrain,
            {metroplex::terrain::TerrainEditOperation::Raise, 8.0, 0.0, 6.0,
                1.5, 0.0, metroplex::terrain::TerrainBrushFalloff::Smooth}).success);
    }
    RoadNetworkSource hill_roads;
    CHECK(hill_roads.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(hill_roads.add_node({2U, {16.0, 0.0}, {}}));
    RoadSourceSegment through_hill_road{1U, 1U, 2U, RoadProfile::Local};
    through_hill_road.grade = RoadGrade::GradeSeparated;
    through_hill_road.elevation_mode = RoadElevationMode::Fixed;
    through_hill_road.fixed_elevation = 0.0;
    CHECK(hill_roads.add_segment(through_hill_road));
    const auto hill_profile = metroplex::terrain::build_road_elevation_profile(
        hill_terrain, hill_roads, *hill_roads.find_segment(1U));
    const auto hill_alignment = metroplex::terrain::build_road_infrastructure_alignment(
        hill_terrain, hill_roads, *hill_roads.find_segment(1U), hill_profile);
    CHECK(hill_alignment.tunnel_length > 0.0);
    CHECK(build_tunnel_portals(hill_alignment).size() == 2U);
    // Tunnel classification is world state, not a camera-LOD artifact. Edited
    // terrain is retained in the stored-page cache after its render pages are
    // evicted, so zooming away and back must not remove portals.
    const auto hill_page = hill_terrain.page_coord(8.0, 0.0);
    CHECK(hill_terrain.release(hill_page));
    const auto evicted_profile = metroplex::terrain::build_road_elevation_profile(
        hill_terrain, hill_roads, *hill_roads.find_segment(1U));
    const auto evicted_alignment = metroplex::terrain::build_road_infrastructure_alignment(
        hill_terrain, hill_roads, *hill_roads.find_segment(1U), evicted_profile);
    CHECK(evicted_profile.complete);
    CHECK(evicted_alignment.complete);
    CHECK(build_tunnel_portals(evicted_alignment).size() == 2U);

    RoadNetworkSource tunnel_roads;
    CHECK(tunnel_roads.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(tunnel_roads.add_node({2U, {16.0, 0.0}, {}}));
    RoadSourceSegment saved_tunnel{1U, 1U, 2U, RoadProfile::Local};
    saved_tunnel.grade = RoadGrade::GradeSeparated;
    saved_tunnel.elevation_mode = RoadElevationMode::Fixed;
    saved_tunnel.fixed_elevation = -8.0;
    CHECK(tunnel_roads.add_segment(saved_tunnel));
    const auto before_profile = metroplex::terrain::build_road_elevation_profile(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U));
    const auto before_alignment = metroplex::terrain::build_road_infrastructure_alignment(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U), before_profile);
    const auto before_portals = build_tunnel_portals(before_alignment);
    const auto saved_roads = tunnel_roads.capture_persistent_state();
    CHECK(tunnel_roads.remove_segment(1U));
    CHECK(!metroplex::graphics::pick_tunnel_road_segment(tunnel_roads, flat_terrain,
        {8.0, 0.0}, 2.0).has_value());
    std::string restore_error;
    CHECK(tunnel_roads.restore_persistent_state(saved_roads, &restore_error));
    const auto after_profile = metroplex::terrain::build_road_elevation_profile(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U));
    const auto after_alignment = metroplex::terrain::build_road_infrastructure_alignment(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U), after_profile);
    const auto after_portals = build_tunnel_portals(after_alignment);
    CHECK(before_alignment.spans == after_alignment.spans);
    CHECK(before_portals.size() == after_portals.size());
    CHECK(before_portals.size() == 2U);
    CHECK(std::abs(before_portals.front().x - after_portals.front().x) < 1.0e-9);
    CHECK(metroplex::graphics::pick_tunnel_road_segment(tunnel_roads, flat_terrain,
        {8.0, 0.0}, 2.0) == 1U);
    auto curved_tunnel = *tunnel_roads.find_segment(1U);
    curved_tunnel.curve = RoadCubicBezier{{0.0, 0.0}, {4.0, 5.0},
        {12.0, 5.0}, {16.0, 0.0}};
    CHECK(tunnel_roads.remove_segment(1U));
    CHECK(tunnel_roads.add_segment(curved_tunnel));
    const auto curved_profile = metroplex::terrain::build_road_elevation_profile(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U));
    const auto curved_alignment = metroplex::terrain::build_road_infrastructure_alignment(
        flat_terrain, tunnel_roads, *tunnel_roads.find_segment(1U), curved_profile);
    const auto curved_portals = build_tunnel_portals(curved_alignment);
    CHECK(curved_alignment.tunnel_length > 16.0 && curved_portals.size() == 2U);
    CHECK(std::abs(curved_portals.front().tangent_z) > 0.05);
    CHECK(tunnel_roads.remove_segment(1U));
    CHECK(tunnel_roads.add_segment(saved_tunnel));
    RoadPlacementRequest crossing_request{};
    crossing_request.points = {{8.0, -8.0}, {8.0, 8.0}};
    crossing_request.grade = RoadGrade::GradeSeparated;
    crossing_request.connect_at_grade_intersections = false;
    crossing_request.elevation_mode = RoadElevationMode::Fixed;
    crossing_request.fixed_elevation = -10.0;
    auto crossing_preview = evaluate_road_preview(
        tunnel_roads, crossing_request, &flat_terrain);
    CHECK(!crossing_preview.valid);
    CHECK(crossing_preview.reason == "InsufficientVerticalClearance");
    crossing_request.fixed_elevation = -22.0;
    crossing_preview = evaluate_road_preview(tunnel_roads, crossing_request, &flat_terrain);
    CHECK(crossing_preview.valid);
    RoadPlacementRequest continuation_request{};
    continuation_request.points = {{16.0, 0.0}, {24.0, 0.0}};
    continuation_request.grade = RoadGrade::GradeSeparated;
    continuation_request.connect_at_grade_intersections = false;
    continuation_request.elevation_mode = RoadElevationMode::Fixed;
    continuation_request.fixed_elevation = -8.0;
    CHECK(evaluate_road_preview(tunnel_roads, continuation_request,
        &flat_terrain).valid);
}

void terrain_edit_tests() {
    using namespace metroplex;
    using namespace terrain;
    TerrainConfig config{.resolution = 5U, .sample_spacing = 1.0, .fixture = TerrainFixture::Flat};
    TerrainHeightfield edited(config);
    edited.update_residency(4.0, 4.0, 2U);
    graphics::TerrainRenderPageCache terrain_render;
    terrain_render.synchronize(edited);
    const auto raise = apply_terrain_brush(edited, {TerrainEditOperation::RaiseLower, 4.0, 4.0, 2.25, 2.0, 0.0, TerrainBrushFalloff::Smooth});
    CHECK(raise.success);
    CHECK(raise.changed_pages.size() >= 4U);
    CHECK(raise.changed_samples > 0U && raise.rollback_bytes > 0U);
    CHECK(edited.sample_height(4.0, 4.0).height == 2.0);
    CHECK(validate_terrain_seams(edited));
    const auto localized_mesh = terrain_render.synchronize(edited);
    CHECK(localized_mesh.pages_created == raise.changed_pages.size());
    CHECK(localized_mesh.gpu_upload_bytes == raise.changed_pages.size() * 5U * 5U * sizeof(graphics::TerrainRenderVertex) +
        raise.changed_pages.size() * 4U * 4U * 6U * sizeof(std::uint32_t) + raise.changed_pages.size() * 5U * 5U);

    const auto flatten = apply_terrain_brush(edited, {TerrainEditOperation::Flatten, 4.0, 4.0, 1.5, 0.5, -2.0, TerrainBrushFalloff::Constant});
    CHECK(flatten.success);
    CHECK(std::abs(edited.sample_height(4.0, 4.0).height) < 1.0e-7);
    const auto smooth = apply_terrain_brush(edited, {TerrainEditOperation::Smooth, 4.0, 4.0, 2.0, 1.0, 0.0, TerrainBrushFalloff::Smooth});
    CHECK(smooth.success && validate_terrain_seams(edited));

    TerrainHeightfield deterministic_a(config), deterministic_b(config);
    deterministic_a.update_residency(4.0, 4.0, 2U);
    deterministic_b.update_residency(4.0, 4.0, 2U);
    TerrainBrush explicit_raise{TerrainEditOperation::Raise, 4.0, 4.0, 2.5,
        1.25, 0.0, TerrainBrushFalloff::Smooth};
    const auto raise_preview = preview_terrain_brush(deterministic_a, explicit_raise);
    CHECK(raise_preview.valid && raise_preview.fill_volume > 0.0 &&
        raise_preview.cut_volume == 0.0 && raise_preview.affected_samples > 0U);
    const auto deterministic_raise_a = apply_terrain_brush(deterministic_a, explicit_raise);
    const auto deterministic_raise_b = apply_terrain_brush(deterministic_b, explicit_raise);
    CHECK(deterministic_raise_a.success && deterministic_raise_b.success);
    CHECK(deterministic_a.state_hash() == deterministic_b.state_hash());
    CHECK(std::abs(deterministic_raise_a.fill_volume - raise_preview.fill_volume) < 1.0e-5);
    const auto raised_hash = deterministic_a.state_hash();
    TerrainEditHistory edit_history;
    edit_history.push(deterministic_raise_a.delta);
    const auto base = TerrainHeightfield(config);
    const auto base_state = base.capture_persistent_state();
    const auto undo = edit_history.undo(deterministic_a);
    CHECK(undo.success && edit_history.can_redo());
    CHECK(deterministic_a.capture_persistent_state().edited_pages.empty());
    CHECK(base_state.edited_pages.empty());
    const auto redo = edit_history.redo(deterministic_a);
    CHECK(redo.success && deterministic_a.state_hash() == raised_hash);

    TerrainBrush slope_brush{TerrainEditOperation::Slope, 1.0, 4.0, 1.25,
        1.0, 1.0, TerrainBrushFalloff::Smooth};
    slope_brush.end_x = 7.0;
    slope_brush.end_z = 4.0;
    slope_brush.end_height = 7.0;
    const auto slope_preview = preview_terrain_brush(deterministic_a, slope_brush);
    CHECK(slope_preview.valid && slope_preview.fill_volume > 0.0);
    const auto slope_edit = apply_terrain_brush(deterministic_a, slope_brush);
    CHECK(slope_edit.success && validate_terrain_seams(deterministic_a));
    CHECK(deterministic_a.sample_height(1.0, 4.0).height <
        deterministic_a.sample_height(7.0, 4.0).height);
    TerrainHeightfield road_earthwork(config);
    road_earthwork.update_residency(4.0, 4.0, 2U);
    TerrainBrush road_slope{TerrainEditOperation::Slope, 1.0, 4.0, 3.0,
        1.0, 5.0, TerrainBrushFalloff::Smooth};
    road_slope.end_x = 7.0;
    road_slope.end_z = 4.0;
    road_slope.end_height = 5.0;
    road_slope.inner_radius = 1.0;
    CHECK(apply_terrain_brush(road_earthwork, road_slope).success);
    CHECK(std::abs(road_earthwork.sample_height(4.0, 4.0).height - 5.0) < 1.0e-6);
    CHECK(std::abs(road_earthwork.sample_height(4.0, 5.0).height - 5.0) < 1.0e-6);
    CHECK(road_earthwork.sample_height(4.0, 6.0).height > 0.0 &&
        road_earthwork.sample_height(4.0, 6.0).height < 5.0);
    const auto lowered = apply_terrain_brush(deterministic_a,
        {TerrainEditOperation::Lower, 4.0, 4.0, 1.0, 0.5, 0.0,
            TerrainBrushFalloff::Constant});
    CHECK(lowered.success && lowered.cut_volume > 0.0);
    TerrainHeightfield lower_a(config), lower_b(config);
    lower_a.update_residency(4.0, 4.0, 2U);
    lower_b.update_residency(4.0, 4.0, 2U);
    const TerrainBrush explicit_lower{TerrainEditOperation::Lower, 4.0, 4.0,
        2.0, 0.75, 0.0, TerrainBrushFalloff::Linear};
    CHECK(apply_terrain_brush(lower_a, explicit_lower).success);
    CHECK(apply_terrain_brush(lower_b, explicit_lower).success);
    CHECK(lower_a.state_hash() == lower_b.state_hash());
    const auto level = apply_terrain_brush(lower_a,
        {TerrainEditOperation::Level, 4.0, 4.0, 1.5, 1.0, 3.25,
            TerrainBrushFalloff::Constant});
    CHECK(level.success);
    CHECK(std::abs(lower_a.sample_height(4.0, 4.0).height - 3.25) < 1.0e-6);
    for (std::size_t iteration = 0U; iteration < 32U; ++iteration) {
        const auto stable_smooth = apply_terrain_brush(lower_a,
            {TerrainEditOperation::Smooth, 4.0, 4.0, 2.0, 0.35, 0.0,
                TerrainBrushFalloff::Smooth});
        CHECK(stable_smooth.success);
    }
    for (const auto* page : lower_a.resident_pages())
        CHECK(std::all_of(page->heights.begin(), page->heights.end(),
            [](float height) { return std::isfinite(height); }));

    TerrainHeightfield stroke_terrain(config);
    stroke_terrain.update_residency(4.0, 4.0, 2U);
    const auto stroke_base_hash = stroke_terrain.state_hash();
    TerrainEditDelta stroke_delta;
    auto first_dab = apply_terrain_brush(stroke_terrain,
        {TerrainEditOperation::Raise, 3.0, 4.0, 1.5, 0.5, 0.0,
            TerrainBrushFalloff::Smooth});
    auto second_dab = apply_terrain_brush(stroke_terrain,
        {TerrainEditOperation::Raise, 5.0, 4.0, 1.5, 0.5, 0.0,
            TerrainBrushFalloff::Smooth});
    CHECK(first_dab.success && second_dab.success);
    merge_terrain_deltas(stroke_delta, first_dab.delta);
    merge_terrain_deltas(stroke_delta, second_dab.delta);
    const auto stroke_hash = stroke_terrain.state_hash();
    TerrainEditHistory stroke_history;
    stroke_history.push(stroke_delta);
    CHECK(stroke_history.undo(stroke_terrain).success);
    CHECK(stroke_terrain.state_hash() == stroke_base_hash);
    CHECK(stroke_history.redo(stroke_terrain).success);
    CHECK(stroke_terrain.state_hash() == stroke_hash);

    const auto before_failure = edited.state_hash();
    const auto failed = apply_terrain_brush(edited, {TerrainEditOperation::Flatten, 4.0, 4.0, 1.0, 1.0, 2'000'000.0, TerrainBrushFalloff::Constant});
    CHECK(!failed.success);
    CHECK(edited.state_hash() == before_failure);
    CHECK(validate_terrain_seams(edited));

    const auto persisted_height = edited.sample_height(4.0, 4.0).height;
    persistence::WorldSaveState authoritative_before_render{};
    authoritative_before_render.terrain = edited.capture_persistent_state();
    const auto simulation_hash_before_render =
        persistence::authoritative_state_hash(authoritative_before_render);
    const auto residency_save_before = std::filesystem::temp_directory_path() /
        "metroplex_render_residency_before.bin";
    const auto residency_save_after = std::filesystem::temp_directory_path() /
        "metroplex_render_residency_after.bin";
    persistence::SaveError residency_save_error{};
    CHECK(persistence::save_world(
        residency_save_before, authoritative_before_render, nullptr, &residency_save_error));
    const auto derived_overview = graphics::build_metro_overview(
        edited, nullptr, nullptr, graphics::MetroZoomBand::District);
    CHECK(!derived_overview.terrain.indices.empty());
    (void)terrain_render.synchronize(edited);
    persistence::WorldSaveState authoritative_after_render{};
    authoritative_after_render.terrain = edited.capture_persistent_state();
    CHECK(persistence::authoritative_state_hash(authoritative_after_render) == simulation_hash_before_render);

    edited.update_residency(100.0, 100.0, 1U);
    CHECK(edited.stored_edited_pages() > 0U);
    persistence::WorldSaveState authoritative_after_residency_move{};
    authoritative_after_residency_move.terrain = edited.capture_persistent_state();
    CHECK(persistence::authoritative_state_hash(authoritative_after_residency_move) == simulation_hash_before_render);
    CHECK(persistence::save_world(
        residency_save_after, authoritative_after_residency_move, nullptr, &residency_save_error));
    std::ifstream residency_before_input(residency_save_before, std::ios::binary);
    std::ifstream residency_after_input(residency_save_after, std::ios::binary);
    const std::vector<char> residency_before_bytes(
        (std::istreambuf_iterator<char>(residency_before_input)), std::istreambuf_iterator<char>());
    const std::vector<char> residency_after_bytes(
        (std::istreambuf_iterator<char>(residency_after_input)), std::istreambuf_iterator<char>());
    CHECK(!residency_before_bytes.empty() && residency_before_bytes == residency_after_bytes);
    persistence::WorldSaveState loaded_after_residency_move{};
    CHECK(persistence::load_world(
        residency_save_after, loaded_after_residency_move, nullptr, &residency_save_error));
    CHECK(persistence::authoritative_state_hash(loaded_after_residency_move) == simulation_hash_before_render);
    std::error_code residency_remove_error;
    std::filesystem::remove(residency_save_before, residency_remove_error);
    residency_remove_error.clear();
    std::filesystem::remove(residency_save_after, residency_remove_error);
    edited.update_residency(4.0, 4.0, 2U);
    CHECK(edited.sample_height(4.0, 4.0).height == persisted_height);

    TerrainHeightfield dependency_terrain(config);
    dependency_terrain.update_residency(4.0, 2.0, 3U);
    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {0.5, 2.0}, {}})); CHECK(roads.add_node({2U, {3.5, 2.0}, {}}));
    CHECK(roads.add_node({3U, {8.5, 2.0}, {}})); CHECK(roads.add_node({4U, {11.5, 2.0}, {}}));
    CHECK(roads.add_segment({1U, 1U, 2U})); CHECK(roads.add_segment({2U, 3U, 4U}));
    RoadTerrainDependencyIndex dependencies;
    dependencies.rebuild(dependency_terrain, roads);
    CHECK(dependencies.validate());
    const auto road_edit = apply_terrain_brush(dependency_terrain,
        {TerrainEditOperation::RaiseLower, 2.0, 2.0, 1.25, 3.0, 0.0, TerrainBrushFalloff::Smooth});
    CHECK(road_edit.success);
    const auto dependent = dependencies.dependent_roads(road_edit.changed_pages);
    CHECK(std::find(dependent.begin(), dependent.end(), 1U) != dependent.end());
    CHECK(std::find(dependent.begin(), dependent.end(), 2U) == dependent.end());
    CHECK(roads.validate());
    auto routing = transport::RoadNetwork::compile(roads);
    const auto topology_revision = routing.revision();
    const auto cost_revision = routing.cost_capacity_revision();
    const auto& refresh = dependencies.refresh(dependency_terrain, roads, road_edit.changed_pages, &routing);
    CHECK(refresh.affected_roads == 1U);
    CHECK(refresh.height_samples > 0U && refresh.routing_cost_updates == 1U);
    CHECK(routing.revision() == topology_revision);
    CHECK(routing.cost_capacity_revision() == cost_revision + 1U);
    CHECK(dependencies.validate());
    graphics::RoadRenderPageCache road_render(4.0);
    road_render.set_terrain(&dependency_terrain); road_render.mark_all_dirty(roads); road_render.rebuild_geometry(roads);
    for (const auto id : dependent) road_render.mark_modified(id);
    const auto road_refresh = road_render.rebuild_geometry(roads);
    CHECK(road_refresh.dirty_segments == 1U);

    auto fixed = *roads.find_segment(1U);
    fixed.elevation_mode = transport::RoadElevationMode::Fixed; fixed.fixed_elevation = 3.0;
    CHECK(roads.remove_segment(1U)); CHECK(roads.add_segment(fixed));
    TerrainHeightfield construction_terrain(config); construction_terrain.update_residency(2.0, 2.0, 1U);
    const auto bridge = evaluate_road_construction(construction_terrain, roads, *roads.find_segment(1U));
    CHECK(bridge.classification == RoadConstructionClass::BridgeCandidate);
    CHECK(bridge.fill > 0.0 && bridge.bridge_span >= 2.0);
    const auto bridge_mesh = graphics::build_road_segment_mesh(
        roads, *roads.find_segment(1U), nullptr, &construction_terrain);
    CHECK(bridge_mesh.pier_count > 0U);
    CHECK(bridge_mesh.cantilever_pier_count == bridge_mesh.pier_count);
    CHECK(bridge_mesh.portal_pier_count == 0U);
    CHECK(std::find(bridge_mesh.structural_values.begin(), bridge_mesh.structural_values.end(),
        std::uint8_t{40U}) != bridge_mesh.structural_values.end());
    CHECK(std::find(bridge_mesh.structural_values.begin(), bridge_mesh.structural_values.end(),
        std::uint8_t{20U}) == bridge_mesh.structural_values.end());
    fixed.fixed_elevation = -8.0;
    CHECK(roads.remove_segment(1U)); CHECK(roads.add_segment(fixed));
    const auto tunnel = evaluate_road_construction(construction_terrain, roads, *roads.find_segment(1U));
    CHECK(tunnel.classification == RoadConstructionClass::TunnelCandidate);
    CHECK(tunnel.cut > 0.0 && tunnel.tunnel_span >= 2.0);
    const auto tunnel_elevation = build_road_elevation_profile(construction_terrain, roads, *roads.find_segment(1U));
    const auto tunnel_structure = build_road_structural_profile(construction_terrain, roads, *roads.find_segment(1U), tunnel_elevation);
    CHECK(tunnel_structure.complete && tunnel_structure.tunnel_length >= 2.0);
    const auto tunnel_mesh = graphics::build_road_segment_mesh(roads, *roads.find_segment(1U), nullptr, &construction_terrain);
    CHECK(tunnel_mesh.tunnel_portal_count == 2U);
    CHECK(std::find(tunnel_mesh.structural_values.begin(), tunnel_mesh.structural_values.end(),
        std::uint8_t{41U}) != tunnel_mesh.structural_values.end());
    CHECK(std::any_of(tunnel_mesh.vertices.begin(), tunnel_mesh.vertices.end(),
        [&](const auto& vertex) {
            const auto index = static_cast<std::size_t>(&vertex - tunnel_mesh.vertices.data());
            return vertex.road_profile == 0U &&
                index < tunnel_mesh.structural_values.size() &&
                tunnel_mesh.structural_values[index] == std::uint8_t{41U};
        }));
    CHECK(std::find(tunnel_mesh.structural_values.begin(), tunnel_mesh.structural_values.end(),
        std::uint8_t{21U}) == tunnel_mesh.structural_values.end());
    // Render sampling must remain bounded when an authoritative terrain
    // profile contains one-metre samples over a long road.  The cap is
    // presentation-only: the terrain state hash and road endpoints remain
    // unchanged, and each LOD has its own deterministic budget.
    transport::RoadNetworkSource long_roads;
    CHECK(long_roads.add_node({10U, {-1200.0, 0.0}, {}}));
    CHECK(long_roads.add_node({11U, {1200.0, 0.0}, {}}));
    transport::RoadSourceSegment long_segment{10U, 10U, 11U, transport::RoadProfile::Local};
    long_segment.elevation_mode = transport::RoadElevationMode::FollowTerrain;
    CHECK(long_roads.add_segment(long_segment));
    TerrainHeightfield long_terrain(config);
    long_terrain.update_residency(0.0, 0.0, 2U);
    const auto long_state_hash = long_terrain.state_hash();
    const auto check_render_budget = [&](graphics::CorridorRenderLod lod, std::size_t point_limit) {
        const auto mesh = graphics::build_road_segment_mesh(
            long_roads, *long_roads.find_segment(10U), nullptr, &long_terrain, nullptr, lod);
        const auto repeat = graphics::build_road_segment_mesh(
            long_roads, *long_roads.find_segment(10U), nullptr, &long_terrain, nullptr, lod);
        CHECK(mesh.vertices.size() == repeat.vertices.size());
        CHECK(mesh.indices == repeat.indices);
        CHECK(mesh.structural_values == repeat.structural_values);
        CHECK(std::equal(mesh.vertices.begin(), mesh.vertices.end(), repeat.vertices.begin(),
            [](const auto& left, const auto& right) {
                return std::equal(std::begin(left.position), std::end(left.position), std::begin(right.position)) &&
                    std::equal(std::begin(left.color), std::end(left.color), std::begin(right.color)) &&
                    std::equal(std::begin(left.road_coordinates), std::end(left.road_coordinates),
                        std::begin(right.road_coordinates)) &&
                    left.road_profile == right.road_profile && left.road_flags == right.road_flags;
            }));
        CHECK(mesh.vertices.size() <= point_limit * 64U);
        CHECK(mesh.indices.size() <= point_limit * 64U * 3U);
        CHECK(!mesh.vertices.empty());
        auto minimum_x = std::numeric_limits<float>::max();
        auto maximum_x = std::numeric_limits<float>::lowest();
        for (const auto& vertex : mesh.vertices) {
            minimum_x = std::min(minimum_x, vertex.position[0]);
            maximum_x = std::max(maximum_x, vertex.position[0]);
        }
        CHECK(minimum_x < -1190.0F && maximum_x > 1190.0F);
    };
    check_render_budget(graphics::CorridorRenderLod::Near, 2048U);
    check_render_budget(graphics::CorridorRenderLod::Medium, 1024U);
    check_render_budget(graphics::CorridorRenderLod::Far, 512U);
    CHECK(long_terrain.state_hash() == long_state_hash);
    fixed.fixed_elevation = 3.0; fixed.fixed_elevation_end = -8.0; fixed.linear_vertical_profile = true;
    fixed.geometry = {{1.5, 2.0}, {2.5, 2.0}};
    CHECK(roads.remove_segment(1U)); CHECK(roads.add_segment(fixed));
    const auto mixed_elevation = build_road_elevation_profile(construction_terrain, roads, *roads.find_segment(1U));
    const auto mixed_structure = build_road_structural_profile(construction_terrain, roads, *roads.find_segment(1U), mixed_elevation,
        RoadConstructionConfig{.minimum_structure_span = 0.5});
    CHECK(mixed_structure.complete && mixed_structure.spans.size() >= 2U);

    graphics::RoadCamera orbit{0.0, 0.0, 20.0};
    orbit.target_height = 0.0;
    for (const double yaw : {0.0, 1.5707963267948966, 3.141592653589793, 4.71238898038469, 6.283185307179586}) {
        for (const double pitch : {0.14, 0.72, 1.25}) {
            orbit.yaw = yaw; orbit.pitch = pitch;
            const auto center = orbit.screen_to_world(640.0, 360.0, 1280U, 720U);
            CHECK(std::abs(center.x) < 1.0e-6 && std::abs(center.y) < 1.0e-6);
            double origin[3]{}; double direction[3]{};
            orbit.screen_ray(640.0, 360.0, 1280U, 720U, origin, direction);
            const auto picked = graphics::pick_terrain_ray(construction_terrain, origin, direction);
            CHECK(picked.status == TerrainSampleStatus::Resident);
            CHECK(std::abs(picked.world_x) < 1.0e-6 && std::abs(picked.world_z) < 1.0e-6);
            const auto rows = orbit.clip_rows(1280.0 / 720.0);
            for (const auto value : rows) CHECK(std::isfinite(value));
        }
    }

    TerrainHeightfield fuzz(config); fuzz.update_residency(0.0, 0.0, 2U);
    std::uint64_t random = 0xC0FFEEU;
    for (std::uint32_t operation = 0; operation < 10'000U; ++operation) {
        random = random * 6364136223846793005ULL + 1442695040888963407ULL;
        const double x = static_cast<double>(static_cast<int>((random >> 16U) % 13U) - 6) * 0.5;
        const double z = static_cast<double>(static_cast<int>((random >> 24U) % 13U) - 6) * 0.5;
        const double strength = (random & 1U) != 0U ? 0.01 : -0.01;
        CHECK(apply_terrain_brush(fuzz, {TerrainEditOperation::RaiseLower, x, z, 0.8, strength, 0.0, TerrainBrushFalloff::Constant}).success);
        if (operation % 500U == 0U) CHECK(validate_terrain_seams(fuzz));
        if (operation % 997U == 0U) {
            const auto hash = fuzz.state_hash();
            CHECK(!apply_terrain_brush(fuzz, {TerrainEditOperation::Flatten, x, z, 0.8, 1.0, 2'000'000.0, TerrainBrushFalloff::Constant}).success);
            CHECK(fuzz.state_hash() == hash);
        }
    }
    CHECK(validate_terrain_seams(fuzz));
}

void population_fidelity_tests() {
    metroplex::world::ChunkWorld reference({20'000, 8, 0x12345});
    metroplex::world::ChunkWorld replay({20'000, 8, 0x12345});
    for (const auto& chunk : reference.chunks()) reference.set_state(chunk.coord(), metroplex::world::ChunkState::Hot);
    for (std::uint64_t tick = 0; tick < 128; ++tick) {
        CHECK(reference.simulate_reference_tick(tick) > 0);
        CHECK(replay.simulate_reference_tick(tick) > 0);
        CHECK(reference.validate_invariants());
        CHECK(replay.validate_invariants());
        CHECK(reference.total_population() == 20'000);
        CHECK(replay.total_population() == 20'000);
    }
    CHECK(reference.state_hash() == replay.state_hash());

    metroplex::world::ChunkWorld lod_a({20'000, 8, 0x12345});
    metroplex::world::ChunkWorld lod_b({20'000, 8, 0x12345});
    for (std::uint32_t index = 0; index < 1; ++index) {
        CHECK(lod_a.set_state(lod_a.chunks()[index].coord(), metroplex::world::ChunkState::Hot));
        CHECK(lod_b.set_state(lod_b.chunks()[index].coord(), metroplex::world::ChunkState::Hot));
    }
    for (std::uint64_t tick = 0; tick < 128; ++tick) {
        const auto aggregate_a = lod_a.simulate_approximate_tick(tick);
        const auto aggregate_b = lod_b.simulate_approximate_tick(tick);
        CHECK(aggregate_a == aggregate_b);
    }
    CHECK(lod_a.state_hash() == lod_b.state_hash());
    CHECK(lod_a.total_population() == 20'000);
    CHECK(lod_a.validate_invariants());

    metroplex::world::ChunkWorld cross_lod({8'000, 3, 0xBEEF});
    CHECK(cross_lod.set_state(cross_lod.chunks()[0].coord(), metroplex::world::ChunkState::Hot));
    const auto before_cross_lod = cross_lod.total_population();
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        const auto aggregate_records = cross_lod.simulate_approximate_tick(tick);
        (void)aggregate_records;
        CHECK(cross_lod.validate_invariants());
    }
    CHECK(cross_lod.total_population() == before_cross_lod);
}

void population_lod_tests() {
    using metroplex::world::ChunkState;
    metroplex::world::ChunkWorld world({1'000, 3, 0x9876});
    const auto hot = world.chunks()[0].coord();
    const auto warm = world.chunks()[1].coord();
    const auto cold = world.chunks()[2].coord();
    CHECK(world.set_state(hot, ChunkState::Hot));
    CHECK(world.set_state(warm, ChunkState::Warm));
    metroplex::simulation::PopulationScheduler scheduler(world);
    std::uint64_t hot_updates = 0;
    std::uint64_t warm_updates = 0;
    std::uint64_t cold_updates = 0;
    for (std::uint64_t tick = 0; tick < 16; ++tick) {
        const auto metrics = scheduler.update(tick);
        hot_updates += metrics.hot_chunks_updated;
        warm_updates += metrics.warm_chunks_updated;
        cold_updates += metrics.cold_chunks_updated;
    }
    CHECK(hot_updates == 16);
    CHECK(warm_updates == 4);
    CHECK(cold_updates == 1);
    CHECK(world.chunks()[0].hot_update_count() == 16);
    CHECK(world.chunks()[1].aggregate_update_count() == 4);
    CHECK(world.chunks()[2].aggregate_update_count() == 1);
    CHECK(world.find(cold)->state() == ChunkState::Cold);
    CHECK(world.validate_invariants());
}

void transition_stress_tests() {
    metroplex::world::ChunkWorld world({20'000, 16, 0xCAFE});
    const auto coord = world.chunks()[0].coord();
    const auto expected_population = world.total_population();
    for (int iteration = 0; iteration < 2'000; ++iteration) {
        using metroplex::world::ChunkState;
        CHECK(world.set_state(coord, iteration % 3 == 0 ? ChunkState::Hot : iteration % 3 == 1 ? ChunkState::Warm : ChunkState::Cold));
        if (iteration % 5 == 0) {
            CHECK(world.set_resident(coord, false));
            CHECK(world.set_resident(coord, true));
        }
        CHECK(world.validate_invariants());
    }
    CHECK(world.total_population() == expected_population);
    CHECK(world.transition_count() > 0);
}

void economy_tests() {
    using metroplex::economy::AggregateEconomy;
    using metroplex::economy::EconomyMode;
    using metroplex::economy::EconomyShock;
    using metroplex::economy::Sector;
    using metroplex::economy::ShockKind;
    using metroplex::world::ChunkState;

    metroplex::world::ChunkWorld world({12'000, 6, 0xEC0123});
    CHECK(world.set_state(world.chunks()[0].coord(), ChunkState::Hot));
    CHECK(world.set_state(world.chunks()[1].coord(), ChunkState::Warm));
    AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 256; ++tick) {
        const auto metrics = economy.tick(tick, EconomyMode::Lod);
        CHECK(metrics.stable);
        CHECK(metrics.trade_conservation_error < 1.0e-6);
        CHECK(economy.validate_invariants());
    }
    const auto totals = economy.totals();
    CHECK(totals.labor_supply > 0);
    CHECK(totals.employment > 0.0);
    CHECK(totals.household_income > 0.0);
    CHECK(totals.labor_force > 0.0);
    CHECK(std::abs(totals.employment - totals.employed) < 1.0e-6);
    CHECK(totals.employed <= totals.labor_force + 1.0e-6);
    CHECK(totals.disposable_income >= 0.0);
    CHECK(totals.consumption_capacity >= 0.0);
    CHECK(totals.jobs_available >= totals.jobs_filled);
    CHECK(totals.firm_revenue >= 0.0);
    CHECK(totals.tax_base >= 0.0);
    CHECK(economy.diagnostics().finite);
    CHECK(totals.demand[0] > 0.0);
    CHECK(totals.price[0] > 0.0);
    CHECK(totals.office_demand >= 0.0 && totals.office_demand <= 1.0);
    CHECK(totals.office_jobs_available >= totals.office_jobs_filled);

    // Completed job buildings provide physical job slots. Workers may commute
    // from another chunk, and adding capacity must increase actual employment
    // while remaining bounded by the citywide labor pool.
    metroplex::world::ChunkWorld job_world({2'000, 2, 0xEC0B51});
    CHECK(job_world.set_chunk_population(job_world.chunks()[0].coord(), 0U));
    AggregateEconomy job_economy(job_world);
    std::vector<metroplex::economy::JobCapacityInput> job_inputs(job_world.chunks().size());
    for (std::size_t index = 0; index < job_inputs.size(); ++index) {
        job_inputs[index].chunk = job_world.chunks()[index].coord();
    }
    job_inputs[0].commercial = 10.0;
    job_economy.set_job_capacity_inputs(job_inputs);
    CHECK(job_economy.tick(0, EconomyMode::AllHotReference).stable);
    const auto starter_employment = job_economy.totals().employment;
    CHECK(starter_employment > 0.0);
    CHECK(job_economy.chunks()[0].sectors[static_cast<std::size_t>(Sector::Services)].employment > 0.0);
    CHECK(job_economy.chunks()[0].jobs_available == 10.0);
    job_inputs[0].commercial = 100.0;
    job_economy.set_job_capacity_inputs(job_inputs);
    CHECK(job_economy.tick(1, EconomyMode::AllHotReference).stable);
    CHECK(job_economy.totals().employment > starter_employment);
    CHECK(job_economy.totals().employment <= job_economy.totals().labor_force + 1.0e-6);
    CHECK(std::abs(job_economy.totals().employment - job_economy.totals().employed) < 1.0e-6);

    metroplex::world::ChunkWorld office_low_world({12'000, 1, 0xEC0FF1});
    metroplex::world::ChunkWorld office_high_world({12'000, 1, 0xEC0FF1});
    AggregateEconomy office_low(office_low_world);
    AggregateEconomy office_high(office_high_world);
    metroplex::economy::FirmInput low_tax{}; low_tax.chunk = office_low_world.chunks()[0].coord(); low_tax.office_tax_burden = 0.0;
    metroplex::economy::FirmInput high_tax = low_tax; high_tax.office_tax_burden = 1.0;
    office_low.set_firm_inputs(std::span<const metroplex::economy::FirmInput>(&low_tax, 1));
    office_high.set_firm_inputs(std::span<const metroplex::economy::FirmInput>(&high_tax, 1));
    for (std::uint64_t tick = 0; tick < 32; ++tick) {
        CHECK(office_low.tick(tick, EconomyMode::AllHotReference).stable);
        CHECK(office_high.tick(tick, EconomyMode::AllHotReference).stable);
    }
    CHECK(office_low.totals().office_demand > office_high.totals().office_demand);

    metroplex::world::ChunkWorld deterministic_world({12'000, 6, 0xEC0123});
    deterministic_world.set_state(deterministic_world.chunks()[0].coord(), ChunkState::Hot);
    deterministic_world.set_state(deterministic_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy deterministic_economy(deterministic_world);
    for (std::uint64_t tick = 0; tick < 256; ++tick) deterministic_economy.tick(tick, EconomyMode::Lod);
    CHECK(economy.state_hash() == deterministic_economy.state_hash());

    metroplex::economy::FirmInput firm_input{};
    firm_input.chunk = world.chunks()[0].coord();
    firm_input.accessibility = 0.25;
    firm_input.utility_reliability = 0.55;
    economy.set_firm_inputs(std::span<const metroplex::economy::FirmInput>(&firm_input, 1));
    auto external = economy.external_economy();
    external.industrial_demand_index = 0.45;
    economy.set_external_economy(external);
    CHECK(economy.tick(256, EconomyMode::Lod).stable);
    CHECK(economy.chunks()[0].unemployment_reason != metroplex::economy::UnemploymentReason::None);
    CHECK(economy.chunks()[0].growth_constraint != metroplex::economy::GrowthConstraint::None);
    CHECK(economy.diagnostics().finite);

    // A citywide labor participation change must remain valid while warm/cold
    // LOD chunks wait for their normal update cadence. Their stored sector
    // allocation is authoritative until each chunk refreshes.
    metroplex::world::ChunkWorld labor_lod_world({100'000, 64, 0xEC0B00});
    AggregateEconomy labor_lod_economy(labor_lod_world);
    auto labor_external = labor_lod_economy.external_economy();
    labor_external.labor_supply_index = 1.15;
    labor_lod_economy.set_external_economy(labor_external);
    for (std::uint64_t tick = 0; tick < 38; ++tick)
        CHECK(labor_lod_economy.tick(tick, EconomyMode::Lod).stable);
    labor_external.labor_supply_index = 1.0;
    labor_lod_economy.set_external_economy(labor_external);
    CHECK(labor_lod_economy.tick(38, EconomyMode::Lod).stable);
    CHECK(labor_lod_economy.validate_invariants());

    metroplex::world::ChunkWorld trade_world({3'000, 3, 0xEC0456});
    trade_world.set_state(trade_world.chunks()[0].coord(), ChunkState::Hot);
    trade_world.set_state(trade_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy trade_economy(trade_world);
    for (auto& chunk : trade_economy.chunks()) {
        for (auto& sector : chunk.sectors) sector.inventory = 0.0;
    }
    trade_economy.chunks()[0].sectors[static_cast<std::size_t>(Sector::Food)].inventory = 100'000.0;
    const auto trade_metrics = trade_economy.tick(0, EconomyMode::Lod);
    CHECK(trade_metrics.trade_conservation_error < 1.0e-6);
    CHECK(trade_economy.totals().trade_volume > 0.0);
    CHECK(trade_economy.chunks()[1].sectors[static_cast<std::size_t>(Sector::Food)].imports > 0.0);

    metroplex::world::ChunkWorld zero_world({0, 4, 0xEC0789});
    AggregateEconomy zero_economy(zero_world);
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        CHECK(zero_economy.tick(tick, EconomyMode::AllHotReference).stable);
        CHECK(zero_economy.validate_invariants());
    }

    metroplex::world::ChunkWorld shock_world({12'000, 6, 0xEC0999});
    metroplex::world::ChunkWorld base_world({12'000, 6, 0xEC0999});
    AggregateEconomy shock_economy(shock_world);
    AggregateEconomy base_economy(base_world);
    const EconomyShock shock{ShockKind::Supply, 0, Sector::Food, 0, 32, 0.25};
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        shock_economy.tick(tick, EconomyMode::AllHotReference, shock);
        base_economy.tick(tick, EconomyMode::AllHotReference);
    }
    CHECK(shock_economy.state_hash() != base_economy.state_hash());
    CHECK(shock_economy.validate_invariants());
}

void mobility_demand_tests() {
    using metroplex::economy::AggregateEconomy;
    using metroplex::economy::EconomyMode;
    using metroplex::transport::AggregateMobilityDemand;
    using metroplex::transport::MobilityConfig;
    using metroplex::transport::MobilityShock;
    using metroplex::transport::MobilityShockKind;
    using metroplex::world::ChunkState;
    using metroplex::world::ChunkWorld;

    MobilityConfig config{};
    config.candidate_radius = 2;
    config.top_k_destinations = 4;
    config.major_center_count = 4;
    ChunkWorld world({24'000, 16, 0xD0D0});
    world.set_state(world.chunks()[0].coord(), ChunkState::Hot);
    world.set_state(world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 32; ++tick) {
        CHECK(economy.tick(tick, EconomyMode::AllHotReference).stable);
    }
    AggregateMobilityDemand mobility(config);
    CHECK(mobility.generate(world, economy, 31));
    CHECK(mobility.validate_invariants());
    CHECK(mobility.metrics().passenger_od_pairs == mobility.passenger_od().commuting.size());
    CHECK(mobility.metrics().freight_od_pairs == mobility.freight_od().trade.size());
    CHECK(mobility.metrics().passenger_conservation_residual < 1.0e-6);
    CHECK(mobility.metrics().destination_capacity_residual < 1.0e-6);
    CHECK(mobility.metrics().freight_conservation_residual < 1.0e-6);
    CHECK(mobility.metrics().candidate_pairs_evaluated < static_cast<std::uint64_t>(world.chunks().size() * world.chunks().size()));
    for (const auto& flow : mobility.passenger_od().commuting) CHECK(flow.origin != flow.destination);

    MobilityConfig interval_config = config;
    interval_config.flow_interval_ticks = 4;
    AggregateMobilityDemand interval_mobility(interval_config);
    CHECK(interval_mobility.generate(world, economy, 31));
    CHECK(std::abs(interval_mobility.metrics().commuter_volume - mobility.metrics().commuter_volume * 4.0) < 1.0e-6);
    CHECK(std::abs(interval_mobility.metrics().economic_trade_volume - mobility.metrics().economic_trade_volume * 4.0) < 1.0e-6);
    CHECK(interval_mobility.validate_invariants());

    ChunkWorld same_world({24'000, 16, 0xD0D0});
    same_world.set_state(same_world.chunks()[0].coord(), ChunkState::Hot);
    same_world.set_state(same_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy same_economy(same_world);
    for (std::uint64_t tick = 0; tick < 32; ++tick) same_economy.tick(tick, EconomyMode::AllHotReference);
    AggregateMobilityDemand same_mobility(config);
    CHECK(same_mobility.generate(same_world, same_economy, 31));
    CHECK(mobility.state_hash() == same_mobility.state_hash());

    MobilityShock employment_shock{MobilityShockKind::Employment, 0, 0, 31, 0.35};
    AggregateMobilityDemand shocked_mobility(config);
    CHECK(shocked_mobility.generate(world, economy, 31, employment_shock));
    CHECK(shocked_mobility.metrics().job_capacity < mobility.metrics().job_capacity);
    CHECK(shocked_mobility.state_hash() != mobility.state_hash());

    ChunkWorld zero_world({0, 4, 0xD0D1});
    AggregateEconomy zero_economy(zero_world);
    zero_economy.tick(0, EconomyMode::AllHotReference);
    AggregateMobilityDemand zero_mobility(config);
    CHECK(zero_mobility.generate(zero_world, zero_economy, 0));
    CHECK(zero_mobility.validate_invariants());
    CHECK(zero_mobility.passenger_od().commuting.empty());
    CHECK(zero_mobility.freight_od().trade.empty());

    MobilityConfig zero_distance_config = config;
    zero_distance_config.candidate_radius = 0;
    zero_distance_config.major_center_count = 0;
    AggregateMobilityDemand zero_distance_mobility(zero_distance_config);
    CHECK(zero_distance_mobility.generate(world, economy, 31));
    CHECK(zero_distance_mobility.validate_invariants());
    CHECK(std::isfinite(zero_distance_mobility.metrics().mean_commute_distance));
}

void transport_demand_tests() {
    using metroplex::economy::AggregateEconomy;
    using metroplex::economy::EconomyMode;
    using metroplex::transport::AggregateTransportDemand;
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::TransportDemandConfig;
    using metroplex::world::ChunkWorld;

    TransportDemandConfig config{};
    config.update_period = 1;
    config.mobility.candidate_radius = 3;
    config.mobility.top_k_destinations = 4;
    config.mobility.major_center_count = 4;
    config.congestion.max_iterations = 3;
    config.congestion.threads = 1;
    ChunkWorld world({24'000, 16, 0x7D3A});
    AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 16; ++tick) CHECK(economy.tick(tick, EconomyMode::AllHotReference).stable);
    auto network = RoadNetwork::make_grid(4, 4, 0x7D3A);
    const auto mapping = metroplex::transport::map_chunks_to_network(world, network);
    AggregateTransportDemand demand(world.chunks().size(), config);
    const auto metrics = demand.tick(0, world, economy, network, mapping);
    CHECK(metrics.updated);
    CHECK(metrics.total_commute_demand > 0);
    CHECK(metrics.passenger_conservation_residual < 1.0e-5);
    CHECK(std::isfinite(metrics.average_job_accessibility));
    CHECK(std::isfinite(metrics.average_worker_accessibility));
    CHECK(metrics.accessibility_destination_evaluations <= world.chunks().size() * config.mobility.major_center_count);
    CHECK(demand.chunks()[0].worker_accessibility >= 0.0 && demand.chunks()[0].worker_accessibility <= 1.0);
    CHECK(demand.validate_invariants());
    CHECK(metrics.od_pair_count == demand.last_commute_od().size());
    CHECK(metrics.od_pair_count < world.chunks().size() * world.chunks().size());

    auto rail_network_copy = network;
    AggregateTransportDemand diverted(world.chunks().size(), config);
    const std::vector<double> rail_shares(world.chunks().size(), 0.5);
    diverted.set_rail_shares(rail_shares);
    const auto diverted_metrics = diverted.tick(0, world, economy, rail_network_copy, mapping);
    CHECK(diverted_metrics.passenger_conservation_residual < 1.0e-5);
    CHECK(diverted.validate_invariants());
    double before_road = 0.0, after_road = 0.0;
    for (const auto& flow : demand.last_commute_od()) before_road += flow.quantity;
    for (const auto& flow : diverted.last_commute_od()) after_road += flow.quantity;
    CHECK(std::abs(after_road - before_road * 0.5) < 1.0e-5);
    ChunkWorld same_world({24'000, 16, 0x7D3A});
    AggregateEconomy same_economy(same_world);
    for (std::uint64_t tick = 0; tick < 16; ++tick) same_economy.tick(tick, EconomyMode::AllHotReference);
    auto same_network = RoadNetwork::make_grid(4, 4, 0x7D3A);
    const auto same_mapping = metroplex::transport::map_chunks_to_network(same_world, same_network);
    AggregateTransportDemand same_demand(same_world.chunks().size(), config);
    same_demand.tick(0, same_world, same_economy, same_network, same_mapping);
    CHECK(demand.state_hash() == same_demand.state_hash());

    auto parallel_network = RoadNetwork::make_grid(4, 4, 0x7D3A);
    const auto parallel_mapping = metroplex::transport::map_chunks_to_network(
        same_world, parallel_network);
    auto parallel_config = config;
    parallel_config.congestion.threads = 4;
    AggregateTransportDemand parallel_demand(same_world.chunks().size(),
        parallel_config);
    const auto parallel_metrics = parallel_demand.tick(0, same_world,
        same_economy, parallel_network, parallel_mapping);
    CHECK(parallel_metrics.updated);
    CHECK(parallel_demand.validate_invariants());
    CHECK(parallel_demand.state_hash() == same_demand.state_hash());

    auto disconnected_network = RoadNetwork::make_grid(2, 1, 0x7D3B);
    disconnected_network.remove_edge(disconnected_network.find_edge(0, 1));
    disconnected_network.remove_edge(disconnected_network.find_edge(1, 0));
    ChunkWorld disconnected_world({12'000, 2, 0x7D3B});
    AggregateEconomy disconnected_economy(disconnected_world);
    disconnected_economy.tick(0, EconomyMode::AllHotReference);
    const auto disconnected_mapping = metroplex::transport::map_chunks_to_network(disconnected_world, disconnected_network);
    TransportDemandConfig disconnected_config = config;
    disconnected_config.mobility.local_assignment_ratio = 0.0;
    AggregateTransportDemand disconnected(disconnected_world.chunks().size(), disconnected_config);
    disconnected.tick(0, disconnected_world, disconnected_economy, disconnected_network, disconnected_mapping);
    CHECK(disconnected.validate_invariants());
    CHECK(disconnected.metrics().unreachable_commute_demand > 0);

    TransportDemandConfig shock_config = config;
    shock_config.mobility.local_assignment_ratio = 0.0;
    auto high_capacity_network = RoadNetwork::make_grid(4, 1, 0x7D3C);
    auto low_capacity_network = RoadNetwork::make_grid(4, 1, 0x7D3C);
    for (auto& edge : high_capacity_network.edges()) edge.capacity = 1.0e6;
    for (auto& edge : low_capacity_network.edges()) edge.capacity = 1.0;
    ChunkWorld shock_world({24'000, 4, 0x7D3C});
    AggregateEconomy shock_economy(shock_world);
    for (std::uint64_t tick = 0; tick < 16; ++tick) shock_economy.tick(tick, EconomyMode::AllHotReference);
    const auto high_mapping = metroplex::transport::map_chunks_to_network(shock_world, high_capacity_network);
    const auto low_mapping = metroplex::transport::map_chunks_to_network(shock_world, low_capacity_network);
    AggregateTransportDemand high_capacity(shock_world.chunks().size(), shock_config);
    AggregateTransportDemand low_capacity(shock_world.chunks().size(), shock_config);
    high_capacity.tick(0, shock_world, shock_economy, high_capacity_network, high_mapping);
    low_capacity.tick(0, shock_world, shock_economy, low_capacity_network, low_mapping);
    CHECK(high_capacity.validate_invariants());
    CHECK(low_capacity.validate_invariants());
    CHECK(low_capacity.metrics().max_volume_capacity_ratio >= high_capacity.metrics().max_volume_capacity_ratio);

    TransportDemandConfig cadence_config = config;
    cadence_config.update_period = 2;
    AggregateTransportDemand cadence(world.chunks().size(), cadence_config);
    cadence.tick(0, world, economy, network, mapping);
    const auto cadence_hash = cadence.state_hash();
    const auto skipped = cadence.tick(1, world, economy, network, mapping);
    CHECK(!skipped.updated);
    CHECK(cadence.state_hash() == cadence_hash);
    CHECK(cadence.metrics().tick == 1);
    CHECK(cadence.tick(2, world, economy, network, mapping).updated);

    const auto before_feedback = economy.firm_inputs()[0].accessibility;
    demand.apply_economy_feedback(economy);
    CHECK(economy.firm_inputs()[0].accessibility != before_feedback || demand.chunks()[0].worker_accessibility == demand.chunks()[0].employment_accessibility);
}

void goods_flow_tests() {
    using namespace metroplex;
    world::ChunkWorld world({24'000, 8, 0x6070D5});
    economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 16; ++tick) CHECK(economy.tick(tick, economy::EconomyMode::AllHotReference).stable);
    land_use::ResidentialHousingSystem housing(world);
    land_use::ZoningSystem zoning(world);
    land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy);
    land_use_system.set_zoning_system(&zoning);
    land_use::LandValueSystem land_value(world, economy, housing);
    land_use_system.set_land_value_system(&land_value);
    transport::RoadNetwork network = transport::RoadNetwork::make_grid(4, 2, 0x6070D5);
    transport::AggregateTransportDemand passenger_transport(world.chunks().size());
    transport::AggregateGoodsFlow goods(world.chunks().size());
    CHECK(goods.add_gateway({11U, 0U, 100'000.0, 100'000.0, 100'000.0, 100'000.0, 1.0, 1.0, true}));
    const auto mapping = transport::map_chunks_to_network(world, network);
    const auto metrics = goods.tick(0, world, economy, land_use_system, passenger_transport, network, mapping);
    CHECK(metrics.updated);
    CHECK(goods.validate_invariants());
    CHECK(metrics.total_demand > 0.0);
    CHECK(metrics.imports > 0.0);
    CHECK(metrics.total_unmet_demand < metrics.total_demand);
    CHECK(metrics.internal_flow_conservation_residual < 1.0e-6);
    CHECK(metrics.demand_accounting_residual < 1.0e-6);
    CHECK(metrics.inventory_conservation_residual < 1.0e-6);
    CHECK(metrics.freight_od_pairs == goods.freight_od().size());
    CHECK(metrics.freight_route_searches > 0U);
    CHECK(metrics.freight_candidate_pairs_evaluated < world.chunks().size() * world.chunks().size());
    CHECK(metrics.average_freight_accessibility >= 0.0 && metrics.average_freight_accessibility <= 1.0);
    CHECK(metrics.gateway_inbound_flow >= 0.0 && metrics.gateway_outbound_flow >= 0.0 && metrics.max_gateway_vc >= 0.0);
    CHECK(goods.chunks()[0].categories.size() == transport::GoodsCategoryCount);
    const auto before_goods_feedback = economy.firm_inputs()[0].accessibility;
    goods.apply_economy_feedback(economy);
    CHECK(economy.firm_inputs()[0].accessibility != before_goods_feedback || goods.chunks()[0].industrial_logistics_accessibility == 1.0);
    CHECK(passenger_transport.metrics().total_freight_road_equivalent_volume >= 0.0);
    const auto cached_metrics = goods.tick(8, world, economy, land_use_system,
        passenger_transport, network, mapping);
    CHECK(cached_metrics.updated);
    CHECK(cached_metrics.freight_route_searches == 0U);
    auto saved = goods.capture_persistent_state();
    transport::AggregateGoodsFlow restored(world.chunks().size());
    std::string error;
    CHECK(restored.restore_persistent_state(saved, &error));
    CHECK(restored.state_hash() == goods.state_hash());
    CHECK(restored.validate_invariants());
    CHECK(restored.freight_od().size() == goods.freight_od().size());

    transport::AggregateGoodsFlow recovery(world.chunks().size());
    CHECK(recovery.add_gateway({21U, 0U, 100'000.0, 100'000.0, 100'000.0, 100'000.0, 1.0, 1.0, true}));
    CHECK(recovery.tick(0, world, economy, land_use_system, passenger_transport, network, mapping).imports > 0.0);
    CHECK(recovery.set_gateway_enabled(21U, false));
    const auto failed = recovery.tick(8, world, economy, land_use_system, passenger_transport, network, mapping);
    CHECK(failed.connected_gateways == 0);
    CHECK(failed.total_unmet_demand > 0.0);
    CHECK(recovery.set_gateway_enabled(21U, true));
    CHECK(recovery.set_gateway_capacity(21U, 1.0, 1.0));
    const auto recovered = recovery.tick(16, world, economy, land_use_system, passenger_transport, network, mapping);
    CHECK(recovered.connected_gateways == 1);
    CHECK(recovered.imports > 0.0);
    CHECK(recovered.total_unmet_demand < failed.total_unmet_demand);
    CHECK(recovery.validate_invariants());

    auto disabled = goods.config();
    disabled.update_period = 2;
    transport::AggregateGoodsFlow cadence(world.chunks().size(), disabled);
    cadence.add_gateway({12U, 0U, 100'000.0, 100'000.0, 100'000.0, 100'000.0, 1.0, 1.0, true});
    cadence.tick(0, world, economy, land_use_system, passenger_transport, network, mapping);
    const auto cadence_hash = cadence.state_hash();
    CHECK(!cadence.tick(1, world, economy, land_use_system, passenger_transport, network, mapping).updated);
    CHECK(cadence.state_hash() == cadence_hash);
}

void municipal_finance_tests() {
    using namespace metroplex;
    world::ChunkWorld world({40'000, 4, 0xF15CA1});
    economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 8; ++tick) CHECK(economy.tick(tick, economy::EconomyMode::AllHotReference).stable);
    land_use::ResidentialHousingSystem housing(world);
    land_use::ZoningSystem zoning(world);
    land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy);
    land_use_system.set_zoning_system(&zoning);
    land_use::LandValueSystem land_value(world, economy, housing);
    land_use_system.set_land_value_system(&land_value);
    for (std::size_t i = 0; i < world.chunks().size(); ++i) {
        auto& h = housing.chunks()[i];
        h.residential_capacity = 1000U + static_cast<std::uint64_t>(i) * 500U;
        h.occupied_units = h.residential_capacity / 2U;
        h.vacant_units = h.residential_capacity - h.occupied_units;
        h.housing_price_index = i == 0 ? 2.0 : 0.8;
        h.rent_index = i == 0 ? 1.8 : 0.8;
        auto& p = land_use_system.chunks()[i];
        p.commercial.floor_space = 500.0 + i * 300.0; p.commercial.occupied_space = p.commercial.floor_space * 0.8; p.commercial.vacant_space = p.commercial.floor_space - p.commercial.occupied_space; p.commercial.realized_employment = p.commercial.occupied_space; p.commercial.rent_index = i == 1 ? 2.0 : 0.8;
        p.industrial.floor_space = 600.0 + i * 250.0; p.industrial.occupied_space = p.industrial.floor_space * 0.75; p.industrial.vacant_space = p.industrial.floor_space - p.industrial.occupied_space; p.industrial.realized_employment = p.industrial.occupied_space; p.industrial.rent_index = i == 2 ? 1.5 : 0.9;
        p.office.floor_space = 700.0 + i * 180.0; p.office.occupied_space = p.office.floor_space * 0.70; p.office.vacant_space = p.office.floor_space - p.office.occupied_space; p.office.realized_employment = p.office.occupied_space; p.office.rent_index = i == 3 ? 1.6 : 0.95;
    }
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use_system);
    civic_system.set_road_network(nullptr);
    CHECK(civic_system.create_facility(civic::CivicServiceType::Education, world.chunks()[0].coord(), 500.0) != 0);
    CHECK(civic_system.create_facility(civic::CivicServiceType::Healthcare, world.chunks()[1].coord(), 500.0) != 0);
    CHECK(civic_system.update(0).stable);
    const auto roads = transport::RoadNetworkSource::make_irregular_fixture();
    finance::MunicipalFinanceConfig config{}; config.accounting_period_ticks = 1; config.annual_period_ticks = 12; config.initial_cash = 1000.0; config.initial_reserve = 500.0; config.maximum_borrowing_per_period = 10'000.0; config.policy_period_ticks = 2; config.policy_response_rate = 0.5;
    finance::MunicipalFinanceSystem finance_system(world.chunks().size(), config);
    // Rail receipts are posted once, even when the same boundary is replayed.
    finance::MunicipalFinanceSystem rail_finance(world.chunks().size(), config);
    rail_finance.set_rail_cash_flow(250.0, 120.0);
    (void)rail_finance.tick(0, world, economy, housing, land_use_system, civic_system, roads);
    const auto rail_cash = rail_finance.cash_balance();
    CHECK(!rail_finance.tick(0, world, economy, housing, land_use_system, civic_system, roads).updated);
    CHECK(rail_finance.cash_balance() == rail_cash);
    const auto first = finance_system.tick(0, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(std::abs(rail_finance.revenue().total - finance_system.revenue().total - 250.0) < 1.0e-6);
    CHECK(std::abs(rail_finance.expenditure().operating_total - finance_system.expenditure().operating_total - 120.0) < 1.0e-6);

    CHECK(first.updated); CHECK(first.annualized_revenue > 0.0); CHECK(first.annualized_operating_expenditure > 0.0); CHECK(finance_system.validate_invariants());
    CHECK(finance_system.healthcare_user_fee_rates() ==
        (std::array<double, finance::IncomeTierCount>{0.50, 1.00, 1.50}));
    CHECK(finance_system.citizen_policy().healthcare_access[0] < 1.0);
    CHECK(finance_system.citizen_policy().healthcare_access[2] >
        finance_system.citizen_policy().healthcare_access[1]);
    CHECK(finance_system.borrowing_capacity(5U) > 500.0);
    const auto cash_before_bond = finance_system.cash_balance();
    CHECK(finance_system.issue_bond(500.0, 5U));
    CHECK(finance_system.bonds().size() == 1U);
    const auto issued_bond_id = finance_system.bonds().front().id;
    CHECK(std::abs(finance_system.cash_balance() - cash_before_bond - 500.0) < 1.0e-9);
    CHECK(finance_system.bonds().front().term_years == 5U);
    CHECK(finance_system.refinance_bond(issued_bond_id, 20U));
    CHECK(finance_system.bonds().front().term_years == 20U);
    CHECK(finance_system.redeem_bond(issued_bond_id, 100.0));
    CHECK(std::abs(finance_system.bonds().front().principal - 400.0) < 1.0e-9);
    CHECK(finance_system.validate_invariants());
    CHECK(finance_system.tax_bases()[0].residential != finance_system.tax_bases()[1].residential);
    CHECK(finance_system.tax_bases()[0].office > 0.0);
    CHECK(finance_system.revenue().categories[static_cast<std::size_t>(finance::RevenueCategory::OfficeProperty)] > 0.0);
    const auto old_revenue = finance_system.revenue().categories[0];
    CHECK(finance_system.set_tax_rate(finance::RevenueCategory::ResidentialProperty, 0.10));
    const auto second = finance_system.tick(1, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(second.updated);
    CHECK(std::abs(finance_system.effective_tax_rates()[0] - 0.010) < 1.0e-12);
    CHECK(std::abs(finance_system.revenue().categories[0] - old_revenue) < 1.0e-9);
    CHECK(finance_system.policy_transition_active());
    const auto phased_tax = finance_system.tick(2, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(phased_tax.updated);
    CHECK(std::abs(finance_system.effective_tax_rates()[0] - 0.055) < 1.0e-12);
    CHECK(finance_system.revenue().categories[0] > old_revenue);
    CHECK(economy.firm_inputs()[0].residential_tax_burden > 0.0);
    CHECK(economy.firm_inputs()[0].commercial_tax_burden >= 0.0);
    CHECK(economy.firm_inputs()[0].industrial_tax_burden >= 0.0);
    CHECK(economy.firm_inputs()[0].tax_burden == 0.0);
    civic_system.update(3);
    const auto normal_capacity = civic_system.services()[static_cast<std::size_t>(civic::CivicServiceType::Education)].total_capacity;
    CHECK(finance_system.set_civic_funding(civic::CivicServiceType::Education, 0.20));
    finance_system.tick(3, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(std::abs(finance_system.effective_civic_funding()[3] - 1.0) < 1.0e-12);
    finance_system.tick(4, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(std::abs(finance_system.effective_civic_funding()[3] - 0.60) < 1.0e-12);
    civic_system.update(5);
    CHECK(civic_system.services()[static_cast<std::size_t>(civic::CivicServiceType::Education)].total_capacity < normal_capacity);
    const auto cash_before_capital = finance_system.cash_balance();
    const auto capital_cost = std::min(100.0, cash_before_capital * 0.25);
    CHECK(finance_system.record_capital_expenditure(capital_cost, "Test road"));
    CHECK(finance_system.pending_capital_expenditure() == capital_cost);
    CHECK(std::abs(finance_system.cash_balance() -
        (cash_before_capital - capital_cost)) < 1.0e-9);
    CHECK(finance_system.current_cash_flow().transactions.size() == 1U);
    CHECK(finance_system.current_cash_flow().transactions.front().label == "Test road");
    CHECK(!finance_system.record_capital_expenditure(
        finance_system.cash_balance() + 1.0, "Unaffordable"));
    finance_system.tick(5, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(std::abs(finance_system.expenditure().capital_total - capital_cost) < 1.0e-9);
    CHECK(std::abs(finance_system.expenditure().total -
        (finance_system.expenditure().operating_total +
            finance_system.expenditure().debt_service)) < 1.0e-9);
    CHECK(std::abs(finance_system.previous_cash_flow().capital_expenditure -
        capital_cost) < 1.0e-9);
    CHECK(finance_system.previous_cash_flow().transactions.front().label == "Test road");
    const auto unpaid = finance_system.metrics().unfunded_expenditure;
    finance_system.tick(6, world, economy, housing, land_use_system, civic_system, roads);
    if (unpaid > 0.0) CHECK(finance_system.expenditure().operating[
        static_cast<std::size_t>(finance::OperatingCategory::Other)] >= unpaid);
    CHECK(finance_system.set_household_support(finance::IncomeTier::Low, 10.0));
    CHECK(finance_system.set_healthcare_user_fee(finance::IncomeTier::Low, 0.0));
    finance_system.tick(8, world, economy, housing, land_use_system, civic_system, roads);
    CHECK(std::abs(finance_system.effective_household_support_per_resident()[0] - 5.0) < 1.0e-9);
    CHECK(std::abs(finance_system.effective_healthcare_user_fee_rates()[0] - 0.25) < 1.0e-9);
    CHECK(finance_system.citizen_policy().household_support_expense > 0.0);
    CHECK(std::abs(economy.firm_inputs()[0].household_support_per_resident[0] - 5.0) < 1.0e-9);
    auto saved = finance_system.capture_persistent_state();
    finance::MunicipalFinanceSystem restored(world.chunks().size());
    CHECK(restored.restore_persistent_state(saved));
    CHECK(restored.state_hash() == finance_system.state_hash());
    CHECK(restored.effective_tax_rates() == finance_system.effective_tax_rates());
    CHECK(restored.effective_civic_funding() == finance_system.effective_civic_funding());
    CHECK(restored.effective_healthcare_user_fee_rates() == finance_system.effective_healthcare_user_fee_rates());
    CHECK(restored.effective_household_support_per_resident() == finance_system.effective_household_support_per_resident());

    economy::AggregateEconomy baseline_households(world);
    economy::AggregateEconomy supported_households(world);
    std::vector<economy::FirmInput> support_inputs(world.chunks().size());
    for (std::size_t index = 0U; index < support_inputs.size(); ++index) {
        support_inputs[index].chunk = world.chunks()[index].coord();
        support_inputs[index].household_support_per_resident[0] = 10.0;
    }
    supported_households.set_firm_inputs(support_inputs);
    CHECK(baseline_households.tick(0, economy::EconomyMode::AllHotReference).stable);
    CHECK(supported_households.tick(0, economy::EconomyMode::AllHotReference).stable);
    double baseline_low_disposable = 0.0;
    double supported_low_disposable = 0.0;
    for (std::size_t index = 0U; index < world.chunks().size(); ++index) {
        baseline_low_disposable += baseline_households.chunk_at(index).household_cohorts[0].disposable_income;
        supported_low_disposable += supported_households.chunk_at(index).household_cohorts[0].disposable_income;
    }
    CHECK(supported_low_disposable > baseline_low_disposable);
}

void city_management_beta_scenario_tests() {
    using namespace metroplex;
    enum class Scenario { Baseline, HighTax, FundingCut, ServiceInvestment };
    struct Result {
        double output = 0.0;
        double expenditure = 0.0;
        double land_value = 0.0;
        double health = 0.0;
        double human_capital = 0.0;
        double public_safety = 0.0;
        std::uint64_t hash = 0U;
    };
    const auto run = [](Scenario scenario) {
        world::ChunkWorld world({50'000U, 1U, 0xB37A5000ULL});
        economy::EconomyConfig economy_config{};
        economy_config.warm_period = 1U;
        economy_config.cold_period = 1U;
        economy::AggregateEconomy economy(world, economy_config);
        land_use::ResidentialHousingConfig housing_config{};
        housing_config.update_period = 1U;
        housing_config.development_rate = 0.0;
        land_use::ResidentialHousingSystem housing(world, housing_config);
        auto& home = housing.chunks()[0];
        home.residential_capacity = 24'000U;
        home.occupied_units = 22'000U;
        home.vacant_units = 2'000U;
        home.max_developable_capacity = 24'000U;
        land_use::GeneralizedLandUseConfig use_config{};
        use_config.property_development_rate = 0.0;
        land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy, use_config);
        auto& use = land_use_system.chunks()[0];
        use.commercial.floor_space = 18'000.0; use.commercial.occupied_space = 15'000.0;
        use.commercial.vacant_space = 3'000.0; use.commercial.realized_employment = 12'000.0;
        use.industrial.floor_space = 14'000.0; use.industrial.occupied_space = 12'000.0;
        use.industrial.vacant_space = 2'000.0; use.industrial.realized_employment = 9'000.0;
        use.office.floor_space = 16'000.0; use.office.occupied_space = 13'000.0;
        use.office.vacant_space = 3'000.0; use.office.realized_employment = 10'000.0;
        land_use::LandValueConfig land_value_config{};
        land_value_config.update_period = 1U;
        land_value_config.smoothing_rate = 0.25;
        land_use::LandValueSystem land_value(world, economy, housing, land_value_config);
        land_use_system.set_land_value_system(&land_value);
        civic::CivicServiceConfig civic_config{};
        civic_config.update_period = 1U;
        civic::CivicServiceSystem civic_system(world, economy, housing, land_use_system, civic_config);
        auto service_roads = transport::RoadNetwork::make_grid(2U, 1U, 0xB37A5000ULL,
            transport::SyntheticNetworkProfile::HighCapacity, 1.0);
        civic_system.set_road_network(&service_roads);
        CHECK(civic_system.create_facility(civic::CivicServiceType::Fire, world.chunks()[0].coord(), 700.0) != 0U);
        CHECK(civic_system.create_facility(civic::CivicServiceType::Police, world.chunks()[0].coord(), 700.0) != 0U);
        CHECK(civic_system.create_facility(civic::CivicServiceType::Healthcare, world.chunks()[0].coord(), 500.0) != 0U);
        CHECK(civic_system.create_facility(civic::CivicServiceType::Education, world.chunks()[0].coord(), 11'000.0) != 0U);
        civic::CivicOutcomeConfig outcome_config{};
        outcome_config.update_period = 1U;
        civic::CivicOutcomeSystem outcomes(world, civic_system, economy, outcome_config);
        finance::MunicipalFinanceConfig finance_config{};
        finance_config.accounting_period_ticks = 1U;
        finance_config.annual_period_ticks = 12U;
        finance_config.policy_period_ticks = 1U;
        finance_config.policy_response_rate = 0.50;
        finance_config.initial_cash = 5'000'000.0;
        finance_config.initial_reserve = 500'000.0;
        finance::MunicipalFinanceSystem finance_system(world.chunks().size(), finance_config);
        if (scenario == Scenario::HighTax) {
            CHECK(finance_system.set_tax_rate(finance::RevenueCategory::ResidentialProperty, 0.18));
            CHECK(finance_system.set_tax_rate(finance::RevenueCategory::CommercialProperty, 0.18));
            CHECK(finance_system.set_tax_rate(finance::RevenueCategory::IndustrialProperty, 0.18));
            CHECK(finance_system.set_tax_rate(finance::RevenueCategory::OfficeProperty, 0.18));
        } else if (scenario == Scenario::FundingCut || scenario == Scenario::ServiceInvestment) {
            const auto funding = scenario == Scenario::FundingCut ? 0.25 : 1.50;
            for (std::size_t index = 0U; index < civic::CivicServiceTypeCount; ++index)
                CHECK(finance_system.set_civic_funding(static_cast<civic::CivicServiceType>(index), funding));
        }
        const auto roads = transport::RoadNetworkSource::make_irregular_fixture();
        for (std::uint64_t month = 0U; month < 60U; ++month) {
            CHECK(finance_system.tick(month, world, economy, housing, land_use_system, civic_system, roads).stable);
            CHECK(civic_system.update(month).stable);
            CHECK(outcomes.update(month).stable);
            CHECK(economy.tick(month, economy::EconomyMode::AllHotReference).stable);
            std::vector<land_use::LandValueExternalInput> value_inputs(world.chunks().size());
            value_inputs[0].civic_quality = 0.30 * outcomes.summary().health_mean +
                0.30 * outcomes.summary().human_capital_mean +
                0.40 * outcomes.summary().public_safety_mean;
            land_value.set_external_inputs(value_inputs);
            CHECK(land_value.update(month).updated);
        }
        const auto summary = outcomes.summary();
        Result result{};
        result.output = economy.diagnostics().economic_output;
        result.expenditure = finance_system.expenditure().operating_total;
        result.land_value = land_value.chunks()[0].general_value;
        result.health = summary.health_mean;
        result.human_capital = summary.human_capital_mean;
        result.public_safety = summary.public_safety_mean;
        result.hash = economy.state_hash() ^ finance_system.state_hash() ^ outcomes.state_hash() ^ land_value.state_hash();
        return result;
    };

    const auto baseline = run(Scenario::Baseline);
    const auto repeated = run(Scenario::Baseline);
    const auto high_tax = run(Scenario::HighTax);
    const auto funding_cut = run(Scenario::FundingCut);
    const auto investment = run(Scenario::ServiceInvestment);
    CHECK(baseline.hash == repeated.hash);
    CHECK(std::abs(baseline.output - repeated.output) < 1.0e-9);
    CHECK(high_tax.output < baseline.output);
    CHECK(funding_cut.expenditure < baseline.expenditure);
    CHECK(investment.expenditure > baseline.expenditure);
    CHECK(funding_cut.health < baseline.health);
    CHECK(funding_cut.human_capital < baseline.human_capital);
    CHECK(funding_cut.public_safety < baseline.public_safety);
    CHECK(investment.health > funding_cut.health);
    CHECK(investment.human_capital > funding_cut.human_capital);
    CHECK(investment.public_safety > funding_cut.public_safety);
    CHECK(investment.land_value > funding_cut.land_value);
    CHECK(funding_cut.output < investment.output);
}

void network_assignment_tests() {
    using metroplex::transport::AggregateNetworkAssignment;
    using metroplex::transport::ChunkAccessMapping;
    using metroplex::transport::FreightODFlow;
    using metroplex::transport::NetworkAssignmentConfig;
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::RoutingStrategy;
    using metroplex::transport::PassengerODFlow;
    using metroplex::world::ChunkWorld;

    auto network = RoadNetwork::make_grid(3, 2, 0xA11CE);
    CHECK(network.nodes().size() == 6);
    CHECK(network.edges().size() == 14);
    CHECK(network.outgoing_edges(0).size() == 2);
    CHECK(network.find_edge(0, 1) != std::numeric_limits<std::uint32_t>::max());
    ChunkWorld world({1'000, 6, 0xA11CE});
    const auto mapping = metroplex::transport::map_chunks_to_network(world, network);
    CHECK(mapping.access_nodes.size() == world.chunks().size());

    const std::vector<PassengerODFlow> passenger{{0, 2, 10.0, 0.0}};
    const std::vector<FreightODFlow> freight{{3, 5, metroplex::economy::Sector::Food, 5.0, 0.0}};
    NetworkAssignmentConfig grouped_config{};
    grouped_config.enable_path_cache = false;
    AggregateNetworkAssignment grouped(grouped_config);
    grouped.assign(network, mapping, passenger, freight);
    CHECK(grouped.validate_invariants(network));
    CHECK(grouped.metrics().routed_passenger_pairs == 1);
    CHECK(grouped.metrics().routed_freight_pairs == 1);
    CHECK(grouped.metrics().unrouted_passenger_pairs == 0);
    CHECK(grouped.metrics().passenger_conservation_residual == 0.0);
    CHECK(grouped.metrics().freight_conservation_residual == 0.0);
    CHECK(grouped.metrics().routing_searches == 2);
    CHECK(grouped.metrics().mean_path_edges == 2.0);
    CHECK(network.edges()[network.find_edge(0, 1)].passenger_flow == 10.0);
    CHECK(network.edges()[network.find_edge(1, 2)].passenger_flow == 10.0);

    auto per_od_network = RoadNetwork::make_grid(3, 2, 0xA11CE);
    NetworkAssignmentConfig per_od_config{};
    per_od_config.strategy = RoutingStrategy::PerOD;
    per_od_config.enable_path_cache = false;
    AggregateNetworkAssignment per_od(per_od_config);
    per_od.assign(per_od_network, mapping, passenger, freight);
    CHECK(per_od.validate_invariants(per_od_network));
    CHECK(per_od.state_hash() == grouped.state_hash());

    auto disconnected_network = RoadNetwork::make_grid(2, 1, 0xA11CE);
    const auto disconnected_mapping = metroplex::transport::map_chunks_to_network(world, disconnected_network);
    const auto disconnected_edge = disconnected_network.find_edge(0, 1);
    CHECK(disconnected_network.remove_edge(disconnected_edge));
    const std::vector<PassengerODFlow> disconnected_demand{{0, 1, 7.0, 0.0}};
    AggregateNetworkAssignment disconnected;
    disconnected.assign(disconnected_network, disconnected_mapping, disconnected_demand, {});
    CHECK(disconnected.validate_invariants(disconnected_network));
    CHECK(disconnected.metrics().unrouted_passenger_pairs == 1);
    CHECK(disconnected.metrics().unrouted_passenger_volume == 7.0);

    auto cached_network = RoadNetwork::make_grid(3, 1, 0xA11CE);
    const auto cached_mapping = metroplex::transport::map_chunks_to_network(world, cached_network);
    AggregateNetworkAssignment cached;
    const std::vector<PassengerODFlow> cached_demand{{0, 2, 4.0, 0.0}};
    cached.assign(cached_network, cached_mapping, cached_demand, {});
    CHECK(cached.metrics().cache_misses == 1);
    cached.assign(cached_network, cached_mapping, cached_demand, {});
    CHECK(cached.metrics().cache_hits == 1);
    CHECK(cached_network.remove_edge(cached_network.find_edge(1, 2)));
    cached.assign(cached_network, cached_mapping, cached_demand, {});
    CHECK(cached.metrics().cache_hits == 0);
    CHECK(cached.metrics().unrouted_passenger_pairs == 1);

    auto alternate_network = RoadNetwork::make_grid(2, 2, 0xA11CE);
    const auto alternate_mapping = metroplex::transport::map_chunks_to_network(world, alternate_network);
    const std::vector<PassengerODFlow> alternate_demand{{0, 3, 4.0, 0.0}};
    NetworkAssignmentConfig alternate_config{};
    alternate_config.enable_path_cache = false;
    AggregateNetworkAssignment alternate(alternate_config);
    alternate.assign(alternate_network, alternate_mapping, alternate_demand, {});
    const auto alternate_hash = alternate.state_hash();
    CHECK(alternate.metrics().routed_passenger_pairs == 1);
    CHECK(alternate_network.remove_edge(alternate_network.find_edge(0, 1)));
    alternate.assign(alternate_network, alternate_mapping, alternate_demand, {});
    CHECK(alternate.validate_invariants(alternate_network));
    CHECK(alternate.metrics().routed_passenger_pairs == 1);
    CHECK(alternate_network.edges()[alternate_network.find_edge(0, 2)].passenger_flow == 4.0);
    CHECK(alternate.state_hash() != alternate_hash);

    AggregateNetworkAssignment empty;
    empty.assign(network, mapping, {}, {});
    CHECK(empty.validate_invariants(network));
    CHECK(empty.metrics().routing_searches == 0);

    auto deterministic_network_a = RoadNetwork::make_grid(8, 8, 0xD37);
    auto deterministic_network_b = RoadNetwork::make_grid(8, 8, 0xD37);
    ChunkWorld deterministic_world({10'000, 64, 0xD37});
    const auto deterministic_mapping = metroplex::transport::map_chunks_to_network(deterministic_world, deterministic_network_a);
    const auto deterministic_mapping_b = metroplex::transport::map_chunks_to_network(deterministic_world, deterministic_network_b);
    std::vector<PassengerODFlow> deterministic_demand;
    deterministic_demand.push_back({0, 63, 12.0, 0.0});
    deterministic_demand.push_back({5, 42, 8.0, 0.0});
    NetworkAssignmentConfig one_thread_config{};
    one_thread_config.threads = 1;
    NetworkAssignmentConfig twelve_thread_config{};
    twelve_thread_config.threads = 12;
    AggregateNetworkAssignment one_thread(one_thread_config);
    AggregateNetworkAssignment twelve_thread(twelve_thread_config);
    one_thread.assign(deterministic_network_a, deterministic_mapping, deterministic_demand, {});
    twelve_thread.assign(deterministic_network_b, deterministic_mapping_b, deterministic_demand, {});
    CHECK(one_thread.state_hash() == twelve_thread.state_hash());
}

void congestion_assignment_tests() {
    using metroplex::transport::AggregateNetworkAssignment;
    using metroplex::transport::AggregateCongestionAssignment;
    using metroplex::transport::CongestionConfig;
    using metroplex::transport::FreightODFlow;
    using metroplex::transport::PassengerODFlow;
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::SyntheticNetworkProfile;
    using metroplex::transport::calculate_congested_cost;
    using metroplex::transport::map_chunks_to_network;
    using metroplex::world::ChunkWorld;

    auto cost_network = RoadNetwork::make_grid(2, 1, 0xC0A9);
    const auto cost_edge = cost_network.find_edge(0, 1);
    CongestionConfig cost_config{};
    const auto zero_cost = calculate_congested_cost(cost_network.edges()[cost_edge], 0.0, cost_config);
    const auto loaded_cost = calculate_congested_cost(cost_network.edges()[cost_edge], cost_network.edges()[cost_edge].capacity * 2.0, cost_config);
    const auto extreme_cost = calculate_congested_cost(cost_network.edges()[cost_edge], 1.0e300, cost_config);
    CHECK(zero_cost.cost == cost_network.edges()[cost_edge].free_flow_cost);
    CHECK(loaded_cost.cost > zero_cost.cost);
    CHECK(extreme_cost.cost == cost_config.cost_ceiling);
    CHECK(std::isfinite(extreme_cost.cost));
    auto invalid_capacity_edge = cost_network.edges()[cost_edge];
    invalid_capacity_edge.capacity = 0.0;
    const auto invalid_capacity_cost = calculate_congested_cost(invalid_capacity_edge, 10.0, cost_config);
    CHECK(invalid_capacity_cost.invalid_capacity);
    CHECK(std::isfinite(invalid_capacity_cost.cost));

    auto conversion_network = RoadNetwork::make_grid(2, 1, 0xC0A1);
    const auto conversion_mapping = map_chunks_to_network(ChunkWorld({100, 2, 0xC0A1}), conversion_network);
    const std::vector<PassengerODFlow> conversion_passenger{{0, 1, 10.0, 0.0}};
    const std::vector<FreightODFlow> conversion_freight{{0, 1, metroplex::economy::Sector::Food, 8.0, 0.0}};
    CongestionConfig conversion_config{};
    conversion_config.road_mode_share = 0.5;
    conversion_config.vehicle_occupancy = 2.0;
    conversion_config.freight_equivalent_factor = 0.25;
    conversion_config.transport_interval_ticks = 4;
    conversion_config.max_iterations = 1;
    AggregateCongestionAssignment conversion(conversion_config);
    conversion.assign(conversion_network, conversion_mapping, conversion_passenger, conversion_freight);
    const auto conversion_edge = conversion_network.find_edge(0, 1);
    CHECK(conversion.config().transport_interval_ticks == 4);
    CHECK(conversion_passenger[0].quantity == 10.0);
    CHECK(conversion_freight[0].quantity == 8.0);
    CHECK(conversion_network.edges()[conversion_edge].passenger_flow == 10.0);
    CHECK(conversion_network.edges()[conversion_edge].freight_flow == 8.0);
    CHECK(conversion_network.edges()[conversion_edge].passenger_road_equivalent_flow == 2.5);
    CHECK(conversion_network.edges()[conversion_edge].freight_road_equivalent_flow == 2.0);
    CHECK(conversion.metrics().total_road_equivalent_volume == 4.5);
    CHECK(conversion.metrics().vc_p99 >= conversion.metrics().vc_p50);
    CHECK(std::abs(conversion.metrics().flow_share_vc_lt_0_5 + conversion.metrics().flow_share_vc_0_5_to_0_8 +
        conversion.metrics().flow_share_vc_0_8_to_1 + conversion.metrics().flow_share_vc_1_to_1_5 +
        conversion.metrics().flow_share_vc_1_5_to_2 + conversion.metrics().flow_share_vc_gt_2 - 1.0) < 1.0e-9);

    const auto extreme_profile = RoadNetwork::make_grid(8, 8, 0xC411, SyntheticNetworkProfile::ExtremeOverload, 1.0);
    const auto balanced_profile = RoadNetwork::make_grid(8, 8, 0xC411, SyntheticNetworkProfile::Balanced, 1.0);
    const auto high_profile = RoadNetwork::make_grid(8, 8, 0xC411, SyntheticNetworkProfile::HighCapacity, 1.0);
    const auto hierarchical_profile = RoadNetwork::make_grid(8, 8, 0xC411, SyntheticNetworkProfile::Hierarchical, 1.0);
    CHECK(balanced_profile.edges()[0].capacity > extreme_profile.edges()[0].capacity);
    CHECK(high_profile.edges()[0].capacity > balanced_profile.edges()[0].capacity);
    std::unordered_set<double> hierarchical_costs;
    for (const auto& edge : hierarchical_profile.edges()) hierarchical_costs.insert(edge.free_flow_cost);
    CHECK(hierarchical_costs.size() >= 2);
    CHECK(hierarchical_profile.edges()[0].capacity != hierarchical_profile.edges()[2].capacity ||
        hierarchical_profile.edges()[0].free_flow_cost != hierarchical_profile.edges()[2].free_flow_cost);

    auto alternate_network = RoadNetwork::make_grid(2, 2, 0xC0A9);
    const auto alternate_mapping = map_chunks_to_network(ChunkWorld({100, 4, 0xC0A9}), alternate_network);
    const auto short_a = alternate_network.find_edge(0, 1);
    const auto short_b = alternate_network.find_edge(1, 3);
    const auto long_a = alternate_network.find_edge(0, 2);
    const auto long_b = alternate_network.find_edge(2, 3);
    alternate_network.edges()[short_a].capacity = 5.0;
    alternate_network.edges()[short_b].capacity = 5.0;
    alternate_network.edges()[long_a].capacity = 1000.0;
    alternate_network.edges()[long_b].capacity = 1000.0;
    alternate_network.edges()[long_a].free_flow_cost = 1.5;
    alternate_network.edges()[long_b].free_flow_cost = 1.5;
    const std::vector<PassengerODFlow> alternate_demand{{0, 3, 100.0, 0.0}};
    AggregateCongestionAssignment alternate;
    alternate.assign(alternate_network, alternate_mapping, alternate_demand, {});
    CHECK(alternate.validate_invariants(alternate_network));
    CHECK(alternate.metrics().rerouted_passenger_volume > 0.0);
    CHECK(alternate_network.edges()[long_a].passenger_flow > 0.0);
    CHECK(alternate.metrics().max_volume_capacity > 1.0);
    CHECK(alternate.metrics().travel_cost_index > 1.0);

    auto high_capacity_network = RoadNetwork::make_grid(2, 1, 0xC411);
    auto low_capacity_network = RoadNetwork::make_grid(2, 1, 0xC411);
    const auto capacity_mapping = map_chunks_to_network(ChunkWorld({100, 2, 0xC411}), high_capacity_network);
    low_capacity_network.edges()[low_capacity_network.find_edge(0, 1)].capacity = 1.0;
    low_capacity_network.edges()[low_capacity_network.find_edge(1, 0)].capacity = 1.0;
    const auto high_capacity_mapping = map_chunks_to_network(ChunkWorld({100, 2, 0xC411}), high_capacity_network);
    CongestionConfig capacity_config{};
    capacity_config.max_iterations = 2;
    AggregateCongestionAssignment high_capacity(capacity_config);
    AggregateCongestionAssignment low_capacity(capacity_config);
    const std::vector<PassengerODFlow> capacity_demand{{0, 1, 10.0, 0.0}};
    high_capacity.assign(high_capacity_network, high_capacity_mapping, capacity_demand, {});
    low_capacity.assign(low_capacity_network, capacity_mapping, capacity_demand, {});
    CHECK(high_capacity.validate_invariants(high_capacity_network));
    CHECK(low_capacity.validate_invariants(low_capacity_network));
    CHECK(low_capacity.metrics().travel_cost_index > high_capacity.metrics().travel_cost_index);

    auto bottleneck_network = RoadNetwork::make_grid(3, 1, 0xB077);
    const auto bottleneck_mapping = map_chunks_to_network(ChunkWorld({100, 3, 0xB077}), bottleneck_network);
    for (const auto edge_id : bottleneck_network.adjacency_edges()) bottleneck_network.edges()[edge_id].capacity = 2.0;
    const std::vector<PassengerODFlow> bottleneck_demand{{0, 2, 100.0, 0.0}};
    AggregateCongestionAssignment bottleneck;
    bottleneck.assign(bottleneck_network, bottleneck_mapping, bottleneck_demand, {});
    CHECK(bottleneck.validate_invariants(bottleneck_network));
    CHECK(bottleneck.metrics().unrouted_passenger_volume == 0.0);
    CHECK(bottleneck.metrics().max_volume_capacity > 1.0);
    CHECK(bottleneck_network.edges()[bottleneck_network.find_edge(0, 1)].passenger_flow == 100.0);

    auto cache_network = RoadNetwork::make_grid(2, 2, 0xCAFE);
    const auto cache_mapping = map_chunks_to_network(ChunkWorld({100, 4, 0xCAFE}), cache_network);
    const std::vector<PassengerODFlow> cache_demand{{0, 3, 10.0, 0.0}};
    std::vector<double> free_cost(cache_network.edges().size());
    std::vector<double> reroute_cost(cache_network.edges().size());
    for (std::size_t edge_index = 0; edge_index < cache_network.edges().size(); ++edge_index) {
        free_cost[edge_index] = cache_network.edges()[edge_index].free_flow_cost;
        reroute_cost[edge_index] = free_cost[edge_index];
    }
    reroute_cost[cache_network.find_edge(0, 1)] = 100.0;
    AggregateNetworkAssignment cost_assignment;
    cost_assignment.assign(cache_network, cache_mapping, cache_demand, {}, free_cost);
    const auto free_route_hash = cost_assignment.route_hashes()[0];
    cost_assignment.assign(cache_network, cache_mapping, cache_demand, {}, reroute_cost);
    CHECK(cost_assignment.route_hashes()[0] != free_route_hash);

    auto deterministic_network_a = RoadNetwork::make_grid(8, 8, 0xD37);
    auto deterministic_network_b = RoadNetwork::make_grid(8, 8, 0xD37);
    ChunkWorld deterministic_world({10'000, 64, 0xD37});
    const auto deterministic_mapping_a = map_chunks_to_network(deterministic_world, deterministic_network_a);
    const auto deterministic_mapping_b = map_chunks_to_network(deterministic_world, deterministic_network_b);
    std::vector<PassengerODFlow> deterministic_demand{{0, 63, 100.0, 0.0}, {5, 42, 80.0, 0.0}};
    CongestionConfig one_thread_config{};
    one_thread_config.max_iterations = 4;
    one_thread_config.threads = 1;
    CongestionConfig twelve_thread_config = one_thread_config;
    twelve_thread_config.threads = 12;
    AggregateCongestionAssignment one_thread(one_thread_config);
    AggregateCongestionAssignment twelve_thread(twelve_thread_config);
    one_thread.assign(deterministic_network_a, deterministic_mapping_a, deterministic_demand, {});
    twelve_thread.assign(deterministic_network_b, deterministic_mapping_b, deterministic_demand, {});
    CHECK(one_thread.validate_invariants(deterministic_network_a));
    CHECK(twelve_thread.validate_invariants(deterministic_network_b));
    CHECK(one_thread.state_hash() == twelve_thread.state_hash());
}

void corridor_phase_one_compatibility_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    CHECK(default_traffic_handedness == TrafficHandedness::Left);
    CHECK(std::abs(target_world_units_per_metre - 1.0) < 1.0e-12);
    CHECK(std::abs(corridor_width_quantum_metres - 0.1) < 1.0e-12);
    CHECK(static_cast<std::uint8_t>(RoadProfile::Local) == 0U);
    CHECK(static_cast<std::uint8_t>(RoadProfile::Arterial) == 1U);
    CHECK(static_cast<std::uint8_t>(RoadProfile::HighCapacity) == 2U);
    CHECK(static_cast<std::uint8_t>(RoadProfile::Collector) == 3U);

    const auto& registry = built_in_corridor_registry();
    CHECK(registry.definitions().size() == 10U);
    CHECK(registry.runtime_types().size() == 10U);
    const auto* narrow=registry.find_runtime(built_in_corridor_asset_id(BuiltInCorridorPreset::JapaneseOneLane),1U);
    CHECK(narrow != nullptr);
    CHECK(std::abs(narrow->total_width-4.2)<1e-9);
    CHECK(narrow->supports_zoning_left && narrow->supports_zoning_right);
    CHECK(narrow->supports_building_access_left && narrow->supports_building_access_right);
    {
        transport::RoadNetworkSource roads;
        CHECK(roads.add_node({1,{0,0},{}}));CHECK(roads.add_node({2,{120,0},{}}));
        transport::RoadSourceSegment s;s.id=1;s.from_node=1;s.to_node=2;s.directionality=transport::RoadDirectionality::OneWay;
        CHECK(roads.add_segment(s));
        CorridorRuntimeState state;
        CHECK(state.bind_segment(roads,1,CorridorAssetReference{narrow->asset_id,1}));
        const auto saved=state.capture(roads);
        CorridorRuntimeState restored;
        CHECK(restored.restore(saved,roads));
        CHECK(restored.bindings().size()==1);
        CHECK(restored.bindings()[0].runtime->content_hash==narrow->content_hash);
        const auto routing=transport::RoadNetwork::compile_with_corridors(roads,restored.bindings());
        CHECK(routing.edges().size()==1);
        CHECK(routing.edges().front().lane_count==1);
        CHECK(routing.edges().front().maximum_speed_kmh==20);
        const auto street=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,nullptr,narrow);
        CHECK(street.utility_pole_count>=2);
        std::size_t overhead_vertices=0;
        for (const auto& vertex:street.vertices) if ((vertex.road_flags & graphics::RoadRenderRoadsideProp)!=0 && vertex.position[1]>6) {
            CHECK(vertex.color[3]>0);++overhead_vertices;
        }
        CHECK(overhead_vertices>100);
    }
    CHECK(registry.state_hash() != 0U);
    CHECK(registry.state_hash() == built_in_corridor_registry().state_hash());
    CHECK(std::abs(road_construction_cost_per_metre(220.0) - 11.0) < 1.0e-12);
    CHECK(std::abs(road_construction_cost(100.0, 220.0) - 1100.0) < 1.0e-12);
    CHECK(road_construction_cost(0.0, 220.0) == 0.0);

    struct Expected {
        RoadProfile profile;
        double width;
        double capacity;
        double free_flow_cost;
        bool zoning;
        std::uint32_t visual_code;
        double lane_visual_width;
        double marking_width;
        double curb_width;
    };
    constexpr std::array expected{
        Expected{RoadProfile::Local, 7.5, 128.0, 1.50, true, 1U, 3.0, 0.10, 0.15},
        Expected{RoadProfile::Collector, 10.0, 192.0, 1.30, true, 2U, 3.25, 0.10, 0.15},
        Expected{RoadProfile::Arterial, 20.2, 256.0, 1.10, true, 3U, 3.25, 0.10, 0.15},
        Expected{RoadProfile::HighCapacity, 19.0, 512.0, 0.85, false, 4U, 3.5, 0.15, 0.20}};
    const auto visual_registry = graphics::RoadVisualRegistry::make_default();
    std::unordered_set<std::uint64_t> asset_lows;
    std::unordered_set<std::uint64_t> content_hashes;
    for (const auto& value : expected) {
        const auto& definition = road_corridor_definition(value.profile);
        const auto& runtime = road_corridor_type(value.profile);
        const auto legacy = road_profile_definition(value.profile);
        CHECK(definition.asset_id == runtime.asset_id);
        CHECK(definition.revision == runtime.asset_revision);
        CHECK(definition.domain == CorridorDomain::Road);
        CHECK(definition.elements.size() == runtime.bands.size());
        CHECK(runtime.content_hash != 0U);
        CHECK(asset_lows.insert(runtime.asset_id.low).second);
        CHECK(content_hashes.insert(runtime.content_hash).second);
        CHECK(std::abs(runtime.total_width - value.width) < 1.0e-12);
        CHECK(std::abs(runtime.left_extent + runtime.right_extent - value.width) < 1.0e-12);
        CHECK(std::abs(runtime.nominal_direction_capacity - value.capacity) < 1.0e-12);
        CHECK(std::abs(runtime.free_flow_cost - value.free_flow_cost) < 1.0e-12);
        CHECK(std::abs(legacy.capacity - value.capacity) < 1.0e-12);
        CHECK(std::abs(legacy.free_flow_cost - value.free_flow_cost) < 1.0e-12);
        CHECK((runtime.supports_zoning_left || runtime.supports_zoning_right) == value.zoning);
        CHECK(runtime.visual_style.legacy_profile_code == value.visual_code);
        CHECK(std::abs(runtime.visual_style.lane_visual_width - value.lane_visual_width) < 1.0e-12);
        CHECK(std::abs(runtime.visual_style.marking_width - value.marking_width) < 1.0e-12);
        CHECK(std::abs(runtime.visual_style.curb_width - value.curb_width) < 1.0e-12);
        CHECK(std::abs(graphics::road_visual_width(value.profile) - value.width) < 1.0e-12);
        CHECK(graphics::road_visual_profile_code(value.profile) == value.visual_code);
        const auto* visual = visual_registry.find(value.profile);
        CHECK(visual != nullptr);
        if (visual != nullptr) {
            CHECK(std::abs(visual->width - value.width) < 1.0e-12);
            CHECK(std::abs(visual->lane_visual_width - value.lane_visual_width) < 1.0e-12);
            CHECK(std::abs(visual->marking_width - value.marking_width) < 1.0e-12);
            CHECK(std::abs(visual->curb_width - value.curb_width) < 1.0e-12);
        }
        const auto repeated = compile_corridor_definition(definition);
        CHECK(repeated.success());
        CHECK(repeated.runtime.content_hash == runtime.content_hash);
        CHECK(std::abs(repeated.runtime.total_width - runtime.total_width) < 1.0e-12);
    }

    struct ExpectedJapanesePreset {
        BuiltInCorridorPreset preset;
        std::size_t lanes;
        double width;
        bool median;
        bool shoulders;
    };
    constexpr std::array japanese_presets{
        ExpectedJapanesePreset{BuiltInCorridorPreset::Japanese2Lane, 2U, 11.5, false, false},
        ExpectedJapanesePreset{BuiltInCorridorPreset::Japanese2LaneMarked, 2U, 11.5, false, false},
        ExpectedJapanesePreset{BuiltInCorridorPreset::Japanese4Lane, 4U, 20.2, true, false},
        ExpectedJapanesePreset{BuiltInCorridorPreset::Japanese6Lane, 6U, 27.5, true, false},
        ExpectedJapanesePreset{BuiltInCorridorPreset::Japanese8Lane, 8U, 37.0, true, true}};
    for (const auto& value : japanese_presets) {
        const auto& runtime = built_in_runtime_corridor(value.preset);
        CHECK(std::abs(runtime.total_width - value.width) < 1.0e-9);
        CHECK(std::count_if(runtime.bands.begin(), runtime.bands.end(), [](const auto& band) {
            return band.type == CorridorElementType::VehicleLane;
        }) == static_cast<std::ptrdiff_t>(value.lanes));
        CHECK((std::any_of(runtime.bands.begin(), runtime.bands.end(), [](const auto& band) {
            return band.type == CorridorElementType::Median;
        })) == value.median);
        CHECK((std::any_of(runtime.bands.begin(), runtime.bands.end(), [](const auto& band) {
            return band.type == CorridorElementType::Shoulder;
        })) == value.shoulders);
        CHECK(runtime.left_extent == runtime.right_extent);
    }

    auto invalid = road_corridor_definition(RoadProfile::Local);
    invalid.asset_id.low += 100U;
    invalid.elements.push_back(invalid.elements.front());
    CHECK(!compile_corridor_definition(invalid).success());

    RuntimeCorridorRegistry isolated;
    auto local_copy = road_corridor_definition(RoadProfile::Local);
    std::string error;
    CHECK(isolated.add(local_copy, &error));
    CHECK(error.empty());
    auto local_revision_two = local_copy;
    local_revision_two.revision = 2U;
    CHECK(isolated.add(local_revision_two, &error));
    CHECK(isolated.find_runtime(local_copy.asset_id, 1U) != nullptr);
    CHECK(isolated.find_runtime(local_copy.asset_id, 2U) != nullptr);
    CHECK(!isolated.add(std::move(local_revision_two), &error));
    CHECK(!error.empty());
}

void corridor_phase_two_runtime_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    constexpr std::uint32_t vehicle_modes = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    const auto band = [](std::uint32_t id, CorridorElementType type, double width,
                          CorridorDirection direction, std::uint32_t modes, bool access, bool zoning,
                          double speed, double capacity) {
        return CorridorElement{id, type, width, direction, modes,
            type == CorridorElementType::Sidewalk ? CorridorSurface::Paving : CorridorSurface::Asphalt,
            access, zoning, speed, capacity};
    };
    const auto base_definition = [](CorridorAssetId id, const char* name, double free_flow_cost) {
        CorridorDefinition definition{};
        definition.asset_id = id;
        definition.name = name;
        definition.simulation_rules.free_flow_cost = free_flow_cost;
        definition.visual_style.legacy_profile_code = 1U;
        return definition;
    };

    auto symmetric = base_definition({0x5048415345320001ULL, 1U}, "Phase2SymmetricStreet", 1.05);
    symmetric.elements = {
        band(1U, CorridorElementType::Sidewalk, 2.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), true, true, 5.0, 0.0),
        band(2U, CorridorElementType::VehicleLane, 3.0, CorridorDirection::Backward,
            vehicle_modes, false, false, 40.0, 130.0),
        band(3U, CorridorElementType::VehicleLane, 3.0, CorridorDirection::Forward,
            vehicle_modes, false, false, 40.0, 120.0),
        band(4U, CorridorElementType::Sidewalk, 2.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), true, true, 5.0, 0.0)};

    auto asymmetric = base_definition({0x5048415345320002ULL, 2U}, "Phase2AsymmetricStreet", 0.92);
    asymmetric.centerline_offset_from_left = 6.7;
    asymmetric.elements = {
        band(1U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), true, true, 5.0, 0.0),
        band(2U, CorridorElementType::VehicleLane, 3.2, CorridorDirection::Backward,
            vehicle_modes, false, false, 45.0, 140.0),
        band(3U, CorridorElementType::Median, 1.0, CorridorDirection::None,
            0U, false, false, 0.0, 0.0),
        band(4U, CorridorElementType::VehicleLane, 3.2, CorridorDirection::Forward,
            vehicle_modes, false, false, 50.0, 110.0),
        band(5U, CorridorElementType::Sidewalk, 1.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), true, true, 5.0, 0.0)};

    auto divided = base_definition({0x5048415345320003ULL, 3U}, "Phase2DividedRoad", 0.70);
    divided.elements = {
        band(1U, CorridorElementType::Shoulder, 1.0, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), false, false, 0.0, 0.0),
        band(2U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Backward,
            vehicle_modes, false, false, 90.0, 300.0),
        band(3U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Backward,
            vehicle_modes, false, false, 90.0, 300.0),
        band(4U, CorridorElementType::Median, 2.0, CorridorDirection::None,
            0U, false, false, 0.0, 0.0),
        band(5U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Forward,
            vehicle_modes, false, false, 100.0, 280.0),
        band(6U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Forward,
            vehicle_modes, false, false, 100.0, 280.0),
        band(7U, CorridorElementType::Shoulder, 1.0, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), false, false, 0.0, 0.0)};

    const auto symmetric_compiled = compile_corridor_definition(symmetric);
    const auto asymmetric_compiled = compile_corridor_definition(asymmetric);
    const auto divided_compiled = compile_corridor_definition(divided);
    CHECK(symmetric_compiled.success());
    CHECK(asymmetric_compiled.success());
    CHECK(divided_compiled.success());
    if (!symmetric_compiled.success() || !asymmetric_compiled.success() || !divided_compiled.success()) return;

    const auto& symmetric_runtime = symmetric_compiled.runtime;
    const auto& asymmetric_runtime = asymmetric_compiled.runtime;
    const auto& divided_runtime = divided_compiled.runtime;
    CHECK(std::abs(symmetric_runtime.total_width - 10.0) < 1.0e-12);
    CHECK(std::abs(symmetric_runtime.left_extent - 5.0) < 1.0e-12);
    CHECK(std::abs(symmetric_runtime.right_extent - 5.0) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.total_width - 11.9) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.left_extent - 6.7) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.right_extent - 5.2) < 1.0e-12);
    CHECK(std::abs(divided_runtime.total_width - 18.0) < 1.0e-12);
    CHECK(asymmetric_runtime.bands.size() == 5U);
    CHECK(asymmetric_runtime.bands[0].type == CorridorElementType::Sidewalk);
    CHECK(asymmetric_runtime.bands[2].type == CorridorElementType::Median);
    CHECK(asymmetric_runtime.supports_building_access_left);
    CHECK(asymmetric_runtime.supports_building_access_right);
    CHECK(asymmetric_runtime.supports_zoning_left);
    CHECK(asymmetric_runtime.supports_zoning_right);
    CHECK(std::abs(asymmetric_runtime.building_access_edge_left + 6.7) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.building_access_edge_right - 5.2) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.zoning_edge_left + 6.7) < 1.0e-12);
    CHECK(std::abs(asymmetric_runtime.zoning_edge_right - 5.2) < 1.0e-12);
    CHECK(!divided_runtime.supports_zoning_left && !divided_runtime.supports_zoning_right);

    const auto asymmetric_forward = road_corridor_direction(asymmetric_runtime, CorridorDirection::Forward);
    const auto asymmetric_backward = road_corridor_direction(asymmetric_runtime, CorridorDirection::Backward);
    const auto divided_forward = road_corridor_direction(divided_runtime, CorridorDirection::Forward);
    const auto divided_backward = road_corridor_direction(divided_runtime, CorridorDirection::Backward);
    CHECK(asymmetric_forward.lane_count == 1U && std::abs(asymmetric_forward.capacity - 110.0) < 1.0e-12);
    CHECK(asymmetric_backward.lane_count == 1U && std::abs(asymmetric_backward.capacity - 140.0) < 1.0e-12);
    CHECK(std::abs(asymmetric_forward.maximum_speed_kmh - 50.0) < 1.0e-12);
    CHECK(std::abs(asymmetric_backward.maximum_speed_kmh - 45.0) < 1.0e-12);
    CHECK(divided_forward.lane_count == 2U && std::abs(divided_forward.capacity - 560.0) < 1.0e-12);
    CHECK(divided_backward.lane_count == 2U && std::abs(divided_backward.capacity - 600.0) < 1.0e-12);
    CHECK(divided_forward.allowed_modes == vehicle_modes);

    RuntimeCorridorRegistry registry;
    std::string error;
    CHECK(registry.add(symmetric, &error));
    CHECK(registry.add(asymmetric, &error));
    CHECK(registry.add(divided, &error));
    CHECK(registry.runtime_types().size() == 3U);
    CHECK(registry.find_runtime(asymmetric.asset_id, asymmetric.revision) != nullptr);

    auto bad_centerline = asymmetric;
    bad_centerline.asset_id.low = 99U;
    bad_centerline.centerline_offset_from_left = 12.0;
    CHECK(!compile_corridor_definition(bad_centerline).success());

    RoadNetworkSource source;
    for (std::uint64_t node = 1U; node <= 5U; ++node) {
        CHECK(source.add_node({node, {static_cast<double>(node - 1U) * 10.0, 0.0}, {}}));
    }
    const auto add_segment = [&](RoadSegmentId id, RoadSourceNodeId from, RoadSourceNodeId to,
                                  RoadDirectionality directionality, double capacity, double cost) {
        RoadSourceSegment segment{};
        segment.id = id;
        segment.from_node = from;
        segment.to_node = to;
        segment.directionality = directionality;
        segment.capacity = capacity;
        segment.free_flow_cost = cost;
        CHECK(source.add_segment(std::move(segment)));
    };
    add_segment(1U, 1U, 2U, RoadDirectionality::TwoWay, 901.0, 9.1);
    add_segment(2U, 2U, 3U, RoadDirectionality::TwoWay, 902.0, 9.2);
    add_segment(3U, 3U, 4U, RoadDirectionality::OneWay, 903.0, 9.3);
    add_segment(4U, 4U, 5U, RoadDirectionality::OneWay, 904.0, 9.4);
    CHECK(source.validate());

    const auto legacy_network = RoadNetwork::compile(source);
    const std::array bindings{
        RoadSegmentCorridorBinding{3U, &divided_runtime},
        RoadSegmentCorridorBinding{1U, &symmetric_runtime},
        RoadSegmentCorridorBinding{2U, &asymmetric_runtime}};
    const auto runtime_network = RoadNetwork::compile_with_corridors(source, bindings);
    const auto runtime_network_repeat = RoadNetwork::compile_with_corridors(source, bindings);
    CHECK(runtime_network.edges().size() == legacy_network.edges().size());
    CHECK(runtime_network.nodes().size() == legacy_network.nodes().size());
    CHECK(std::equal(runtime_network.adjacency_offsets().begin(), runtime_network.adjacency_offsets().end(),
        legacy_network.adjacency_offsets().begin(), legacy_network.adjacency_offsets().end()));
    CHECK(std::equal(runtime_network.adjacency_edges().begin(), runtime_network.adjacency_edges().end(),
        legacy_network.adjacency_edges().begin(), legacy_network.adjacency_edges().end()));
    CHECK(runtime_network.state_hash() == runtime_network_repeat.state_hash());
    CHECK(runtime_network.edges().size() == 6U);
    if (runtime_network.edges().size() == 6U) {
        const auto edges = runtime_network.edges();
        CHECK(edges[0].source_segment_id == 1U && std::abs(edges[0].capacity - 120.0) < 1.0e-12);
        CHECK(edges[1].source_segment_id == 1U && std::abs(edges[1].capacity - 130.0) < 1.0e-12);
        CHECK(edges[2].source_segment_id == 2U && std::abs(edges[2].capacity - 110.0) < 1.0e-12);
        CHECK(edges[3].source_segment_id == 2U && std::abs(edges[3].capacity - 140.0) < 1.0e-12);
        CHECK(edges[4].source_segment_id == 3U && std::abs(edges[4].capacity - 560.0) < 1.0e-12);
        CHECK(edges[4].lane_count == 2U);
        CHECK(std::abs(edges[4].maximum_speed_kmh - 100.0) < 1.0e-12);
        CHECK(edges[4].allowed_modes == vehicle_modes);
        CHECK(edges[4].corridor_content_hash == divided_runtime.content_hash);
        CHECK(std::abs(edges[4].free_flow_cost - divided_runtime.free_flow_cost) < 1.0e-12);
        CHECK(edges[5].source_segment_id == 4U && std::abs(edges[5].capacity - 904.0) < 1.0e-12);
        CHECK(std::abs(edges[5].free_flow_cost - 9.4) < 1.0e-12);
        CHECK(edges[5].corridor_content_hash == road_corridor_type(RoadProfile::Local).content_hash);
    }

    bool duplicate_rejected = false;
    try {
        const std::array duplicate_bindings{
            RoadSegmentCorridorBinding{1U, &symmetric_runtime},
            RoadSegmentCorridorBinding{1U, &asymmetric_runtime}};
        static_cast<void>(RoadNetwork::compile_with_corridors(source, duplicate_bindings));
    } catch (const std::invalid_argument&) {
        duplicate_rejected = true;
    }
    CHECK(duplicate_rejected);

    auto forward_only = symmetric;
    forward_only.asset_id.low = 100U;
    forward_only.elements.erase(forward_only.elements.begin() + 1);
    const auto forward_only_compiled = compile_corridor_definition(forward_only);
    CHECK(forward_only_compiled.success());
    bool missing_direction_rejected = false;
    try {
        const std::array forward_only_binding{
            RoadSegmentCorridorBinding{1U, &forward_only_compiled.runtime}};
        static_cast<void>(RoadNetwork::compile_with_corridors(source, forward_only_binding));
    } catch (const std::invalid_argument&) {
        missing_direction_rejected = true;
    }
    CHECK(missing_direction_rejected);
}

void corridor_phase_three_segment_mesh_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    constexpr std::uint32_t vehicle_modes = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    CorridorDefinition definition{};
    definition.asset_id = {0x5048415345334100ULL, 1U};
    definition.name = "Phase3AAsymmetricSweep";
    definition.centerline_offset_from_left = 6.7;
    definition.visual_style = {CorridorSurface::Asphalt, 3.2, 0.10, 0.15, true, 3U};
    definition.elements = {
        {1U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0},
        {2U, CorridorElementType::VehicleLane, 3.2, CorridorDirection::Backward,
            vehicle_modes, CorridorSurface::Asphalt, false, false, 45.0, 140.0},
        {3U, CorridorElementType::Median, 1.0, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0},
        {4U, CorridorElementType::VehicleLane, 3.2, CorridorDirection::Forward,
            vehicle_modes, CorridorSurface::Asphalt, false, false, 50.0, 110.0},
        {5U, CorridorElementType::Sidewalk, 1.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0}};
    const auto compiled = compile_corridor_definition(definition);
    CHECK(compiled.success());
    if (!compiled.success()) return;
    const auto& runtime = compiled.runtime;

    const auto near_section = graphics::build_corridor_render_section(runtime, graphics::CorridorRenderLod::Near);
    const auto medium_section = graphics::build_corridor_render_section(runtime, graphics::CorridorRenderLod::Medium);
    const auto far_section = graphics::build_corridor_render_section(runtime, graphics::CorridorRenderLod::Far);
    CHECK(near_section.bands.size() > medium_section.bands.size());
    CHECK(medium_section.bands.size() > far_section.bands.size());
    CHECK(std::count_if(far_section.bands.begin(), far_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::Element;
    }) == 1);
    CHECK(std::none_of(far_section.bands.begin(), far_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::LaneMarking ||
            band.role == graphics::CorridorRenderBandRole::ElementBoundary;
    }));
    CHECK(std::count_if(near_section.bands.begin(), near_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::Element;
    }) == static_cast<std::ptrdiff_t>(definition.elements.size()));
    CHECK(std::count_if(near_section.bands.begin(), near_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::LaneMarking && band.yellow;
    }) == 0);
    CHECK(std::count_if(near_section.bands.begin(), near_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::ElementBoundary;
    }) == 2);
    CHECK(graphics::corridor_render_lod_for_camera(32.0) == graphics::CorridorRenderLod::Near);
    CHECK(graphics::corridor_render_lod_for_camera(256.0) == graphics::CorridorRenderLod::Medium);
    CHECK(graphics::corridor_render_lod_for_camera(2048.0) == graphics::CorridorRenderLod::Far);
    CHECK(graphics::corridor_render_lod_for_camera(
        graphics::corridor_near_maximum_world_height * 1.05,
        graphics::CorridorRenderLod::Near) == graphics::CorridorRenderLod::Near);
    CHECK(graphics::corridor_render_lod_for_camera(
        graphics::corridor_near_maximum_world_height * 1.20,
        graphics::CorridorRenderLod::Near) == graphics::CorridorRenderLod::Medium);
    CHECK(graphics::corridor_render_lod_for_camera(
        graphics::corridor_medium_maximum_world_height * 0.94,
        graphics::CorridorRenderLod::Far) == graphics::CorridorRenderLod::Far);
    CHECK(graphics::corridor_render_lod_for_camera(
        graphics::corridor_medium_maximum_world_height * 0.80,
        graphics::CorridorRenderLod::Far) == graphics::CorridorRenderLod::Medium);

    const auto& local_runtime = transport::road_corridor_type(RoadProfile::Local);
    const auto local_policy = graphics::road_marking_policy(local_runtime);
    const auto local_section = graphics::build_corridor_render_section(
        local_runtime, graphics::CorridorRenderLod::Near);
    CHECK(local_policy.centerline == graphics::RoadCenterlineStyle::None);
    CHECK(!local_policy.edge_lines);
    CHECK(std::none_of(local_section.bands.begin(), local_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::LaneMarking;
    }));
    const auto& collector_runtime = transport::road_corridor_type(RoadProfile::Collector);
    const auto collector_policy = graphics::road_marking_policy(collector_runtime);
    const auto collector_section = graphics::build_corridor_render_section(
        collector_runtime, graphics::CorridorRenderLod::Near);
    CHECK(collector_policy.centerline == graphics::RoadCenterlineStyle::WhiteDashed);
    CHECK(std::count_if(collector_section.bands.begin(), collector_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::LaneMarking && band.dashed && !band.yellow;
    }) == 1);
    CHECK(std::none_of(collector_section.bands.begin(), collector_section.bands.end(), [](const auto& band) {
        return band.role == graphics::CorridorRenderBandRole::LaneMarking && band.yellow;
    }));
    const auto& japanese_unmarked = built_in_runtime_corridor(BuiltInCorridorPreset::Japanese2Lane);
    const auto& japanese_marked = built_in_runtime_corridor(BuiltInCorridorPreset::Japanese2LaneMarked);
    CHECK(graphics::road_marking_policy(japanese_unmarked).centerline ==
        graphics::RoadCenterlineStyle::None);
    CHECK(graphics::road_marking_policy(japanese_marked).centerline ==
        graphics::RoadCenterlineStyle::WhiteDashed);
    const auto japanese_marked_section = graphics::build_corridor_render_section(
        japanese_marked, graphics::CorridorRenderLod::Near);
    CHECK(std::count_if(japanese_marked_section.bands.begin(), japanese_marked_section.bands.end(),
        [](const auto& band) {
            return band.role == graphics::CorridorRenderBandRole::LaneMarking &&
                band.dashed && !band.yellow;
        }) == 1);

    // Phase 1 hierarchy contract: all four built-in profiles retain an
    // inspectable cross-section signature, while detail only removes
    // furniture/band density.  This catches regressions where an aerial road
    // silently falls back to the same black ribbon for every profile.
    struct HierarchyExpectation {
        RoadProfile profile;
        graphics::RoadPresentationClass road_class;
        double total_width;
        double vehicle_width;
        double median_width;
        double shoulder_width;
        bool has_median;
        bool has_shoulders;
        std::size_t lanes;
        std::size_t near_markings;
    };
    constexpr std::array hierarchy_expectations{
        HierarchyExpectation{RoadProfile::Local, graphics::RoadPresentationClass::Local,
            7.5, 6.0, 0.0, 0.0, false, false, 2U, 0U},
        HierarchyExpectation{RoadProfile::Collector, graphics::RoadPresentationClass::Collector,
            10.0, 6.5, 0.0, 0.0, false, false, 2U, 3U},
        HierarchyExpectation{RoadProfile::Arterial, graphics::RoadPresentationClass::Arterial,
            20.2, 13.0, 1.2, 0.0, true, false, 4U, 6U},
        HierarchyExpectation{RoadProfile::HighCapacity, graphics::RoadPresentationClass::Expressway,
            19.0, 14.0, 2.0, 3.0, true, true, 4U, 6U}};
    for (const auto& expected : hierarchy_expectations) {
        RoadNetworkSource hierarchy_source;
        CHECK(hierarchy_source.add_node({1U, {0.0, 0.0}, {}}));
        CHECK(hierarchy_source.add_node({2U, {120.0, 0.0}, {}}));
        CHECK(hierarchy_source.add_segment({1U, 1U, 2U, expected.profile}));
        const auto& hierarchy_segment = hierarchy_source.segments().front();
        const auto near_hierarchy = graphics::build_road_segment_mesh(
            hierarchy_source, hierarchy_segment, nullptr, nullptr, nullptr,
            graphics::CorridorRenderLod::Near);
        const auto medium_hierarchy = graphics::build_road_segment_mesh(
            hierarchy_source, hierarchy_segment, nullptr, nullptr, nullptr,
            graphics::CorridorRenderLod::Medium);
        const auto far_hierarchy = graphics::build_road_segment_mesh(
            hierarchy_source, hierarchy_segment, nullptr, nullptr, nullptr,
            graphics::CorridorRenderLod::Far);
        const auto& metrics = near_hierarchy.presentation_metrics;
        CHECK(metrics.road_class == expected.road_class);
        CHECK(metrics.vehicle_lane_count == expected.lanes);
        CHECK(std::abs(metrics.total_width - expected.total_width) < 1.0e-12);
        CHECK(std::abs(metrics.vehicle_width - expected.vehicle_width) < 1.0e-12);
        CHECK(std::abs(metrics.median_width - expected.median_width) < 1.0e-12);
        CHECK(std::abs(metrics.shoulder_width - expected.shoulder_width) < 1.0e-12);
        CHECK(metrics.has_median == expected.has_median);
        CHECK(metrics.has_shoulders == expected.has_shoulders);
        CHECK(metrics.lane_marking_band_count == expected.near_markings);
        CHECK(metrics.geometry_vertices == near_hierarchy.vertices.size());
        CHECK(metrics.geometry_indices == near_hierarchy.indices.size());
        CHECK(near_hierarchy.vertices.size() > medium_hierarchy.vertices.size());
        CHECK(medium_hierarchy.vertices.size() > far_hierarchy.vertices.size());
        const auto repeat = graphics::build_road_segment_mesh(
            hierarchy_source, hierarchy_segment, nullptr, nullptr, nullptr,
            graphics::CorridorRenderLod::Near);
        CHECK(repeat.vertices.size() == near_hierarchy.vertices.size());
        CHECK(repeat.indices.size() == near_hierarchy.indices.size());
        CHECK(repeat.presentation_metrics.geometry_vertices == metrics.geometry_vertices);
        CHECK(std::equal(repeat.vertices.begin(), repeat.vertices.end(),
            near_hierarchy.vertices.begin(), [](const auto& left, const auto& right) {
                return std::equal(std::begin(left.position), std::end(left.position),
                    std::begin(right.position)) && left.road_flags == right.road_flags;
            }));
    }

    // A Road Builder asset must be presented from its actual cross-section,
    // even when it was originally duplicated from the Local preset and still
    // carries that legacy visual code.
    const auto builder_lane_runtime = [vehicle_modes](std::size_t lane_count) {
        CorridorDefinition value{};
        value.asset_id = {0x4C414E4550524553ULL, static_cast<std::uint64_t>(lane_count)};
        value.name = "RoadBuilderLanePresentation";
        value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, false, 1U};
        value.elements.push_back({1U, CorridorElementType::Sidewalk, 3.0,
            CorridorDirection::Bidirectional, mode_mask(CorridorMode::Pedestrian),
            CorridorSurface::Paving, true, true, 5.0, 0.0});
        for (std::size_t lane = 0U; lane < lane_count; ++lane) {
            value.elements.push_back({static_cast<std::uint32_t>(lane + 2U),
                CorridorElementType::VehicleLane, 3.25,
                lane < lane_count / 2U ? CorridorDirection::Backward : CorridorDirection::Forward,
                vehicle_modes, CorridorSurface::Asphalt, false, false,
                lane_count == 2U ? 40.0 : 50.0, 160.0});
        }
        value.elements.push_back({static_cast<std::uint32_t>(lane_count + 2U),
            CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0});
        return compile_corridor_definition(value);
    };
    for (const auto lane_count : {2U, 4U, 6U, 8U}) {
        const auto lane_compiled = builder_lane_runtime(lane_count);
        CHECK(lane_compiled.success());
        if (!lane_compiled.success()) continue;
        const auto presentation = graphics::road_presentation_profile(lane_compiled.runtime);
        const auto section = graphics::build_corridor_render_section(
            lane_compiled.runtime, graphics::CorridorRenderLod::Near);
        CHECK(presentation.lane_count == lane_count);
        CHECK(presentation.has_outer_sidewalks);
        CHECK(presentation.road_class == (lane_count == 2U ?
            graphics::RoadPresentationClass::Local : graphics::RoadPresentationClass::Arterial));
        CHECK(std::count_if(section.bands.begin(), section.bands.end(), [](const auto& band) {
            return band.role == graphics::CorridorRenderBandRole::LaneMarking && band.dashed;
        }) == static_cast<std::ptrdiff_t>(lane_count == 2U ? 0U : lane_count - 2U));
        CHECK(section.inferred_median == (lane_count >= 6U));
        CHECK(std::count_if(section.bands.begin(), section.bands.end(), [](const auto& band) {
            return band.role == graphics::CorridorRenderBandRole::Element &&
                band.element_type == CorridorElementType::Median;
        }) == static_cast<std::ptrdiff_t>(lane_count >= 6U ? 1U : 0U));
    }

    RoadNetworkSource source;
    CHECK(source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(source.add_node({2U, {30.0, 0.0}, {}}));
    RoadSourceSegment segment{};
    segment.id = 1U;
    segment.from_node = 1U;
    segment.to_node = 2U;
    CHECK(source.add_segment(segment));
    const auto near_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, nullptr,
        &runtime, graphics::CorridorRenderLod::Near);
    const auto medium_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, nullptr,
        &runtime, graphics::CorridorRenderLod::Medium);
    const auto far_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, nullptr,
        &runtime, graphics::CorridorRenderLod::Far);
    CHECK(near_mesh.vertices.size() > medium_mesh.vertices.size());
    CHECK(medium_mesh.vertices.size() > far_mesh.vertices.size());
    CHECK(near_mesh.structural_values.size() == near_mesh.vertices.size());
    for (const auto index : near_mesh.indices) CHECK(index < near_mesh.vertices.size());
    double minimum_z = std::numeric_limits<double>::max();
    double maximum_z = std::numeric_limits<double>::lowest();
    double minimum_x = std::numeric_limits<double>::max();
    double maximum_x = std::numeric_limits<double>::lowest();
    bool sidewalk_seen = false;
    bool median_seen = false;
    bool marking_seen = false;
    bool boundary_seen = false;
    for (const auto& vertex : near_mesh.vertices) {
        minimum_z = std::min(minimum_z, static_cast<double>(vertex.position[2]));
        maximum_z = std::max(maximum_z, static_cast<double>(vertex.position[2]));
        minimum_x = std::min(minimum_x, static_cast<double>(vertex.position[0]));
        maximum_x = std::max(maximum_x, static_cast<double>(vertex.position[0]));
        const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 0xffU;
        sidewalk_seen = sidewalk_seen || element == static_cast<std::uint32_t>(CorridorElementType::Sidewalk);
        median_seen = median_seen || element == static_cast<std::uint32_t>(CorridorElementType::Median);
        marking_seen = marking_seen || (vertex.road_flags & graphics::RoadRenderLaneMarking) != 0U;
        boundary_seen = boundary_seen || (vertex.road_flags & graphics::RoadRenderElementBoundary) != 0U;
    }
    CHECK(std::abs(minimum_z + 6.7) < 1.0e-5);
    CHECK(std::abs(maximum_z - 5.2) < 1.0e-5);
    // Degree-one road ends use a shallow bullnose rather than a full
    // half-circle. This keeps repeated rail-boundary endings from reading as
    // large round plazas while still closing the road surface cleanly.
    CHECK(minimum_x < -0.3 && minimum_x >= -1.21);
    CHECK(maximum_x > 30.3 && maximum_x <= 31.21);
    CHECK(sidewalk_seen && median_seen && marking_seen && boundary_seen);

    auto curved = source.segments().front();
    curved.curve = RoadCubicBezier{{0.0, 0.0}, {8.0, 0.0}, {22.0, 20.0}, {30.0, 20.0}};
    CHECK(source.remove_segment(1U));
    auto moved_to = *source.find_node(2U);
    CHECK(source.remove_node(2U));
    moved_to.position = {30.0, 20.0};
    CHECK(source.add_node(moved_to));
    CHECK(source.add_segment(curved));
    const auto curve_points = segment_centerline(source.segments().front(),
        source.find_node(1U)->position, source.find_node(2U)->position);
    const auto curve_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, nullptr,
        &runtime, graphics::CorridorRenderLod::Near);
    CHECK(curve_points.size() > 2U);
    CHECK(curve_mesh.vertices.size() >= curve_points.size() * near_section.bands.size() * 2U);
    CHECK(curve_mesh.fence_sections == 0U);
    // Curved two-lane approaches receive the high-signal Japanese convex
    // mirror (orange post plus circular face) at Near and Medium, but not Far.
    // It reserves its verge position before optional lamps and utilities.
    CHECK(curve_mesh.curve_mirror_count == 1U);
    const auto curve_medium_mesh = graphics::build_road_segment_mesh(source,
        source.segments().front(), nullptr, nullptr, &runtime, graphics::CorridorRenderLod::Medium);
    const auto curve_far_mesh = graphics::build_road_segment_mesh(source,
        source.segments().front(), nullptr, nullptr, &runtime, graphics::CorridorRenderLod::Far);
    CHECK(curve_medium_mesh.curve_mirror_count == 1U);
    CHECK(curve_far_mesh.curve_mirror_count == 0U);
    CHECK(curve_mesh.roadside_marking_count == 0U);
    for (std::size_t point = 0U; point < curve_points.size(); ++point) {
        const auto& left = curve_mesh.vertices[point * 2U];
        const auto& right = curve_mesh.vertices[point * 2U + 1U];
        CHECK(std::abs(std::hypot(static_cast<double>(right.position[0] - left.position[0]),
            static_cast<double>(right.position[2] - left.position[2])) - 3.0) < 1.0e-4);
    }

    // Endpoint marking clearance only clips paint. The junction renderer owns
    // stop control, so a bare segment must not infer a stop bar or warning X.
    RoadNetworkSource endpoint_marking_source;
    CHECK(endpoint_marking_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(endpoint_marking_source.add_node({2U, {100.0, 0.0}, {}}));
    CHECK(endpoint_marking_source.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    graphics::RoadSegmentCutbacks endpoint_marking_cutbacks{};
    endpoint_marking_cutbacks.from = graphics::RoadSegmentEndpointCutback{1U, 8.0, std::nullopt, 2.0};
    endpoint_marking_cutbacks.to = graphics::RoadSegmentEndpointCutback{2U, 12.0, std::nullopt, 3.0};
    const auto endpoint_marking_mesh = graphics::build_road_segment_mesh(
        endpoint_marking_source, endpoint_marking_source.segments().front(), nullptr, nullptr,
        nullptr, graphics::CorridorRenderLod::Near, &endpoint_marking_cutbacks);
    std::vector<double> stop_bar_x;
    for (const auto& vertex : endpoint_marking_mesh.vertices) {
        if ((vertex.road_flags & graphics::RoadRenderStopLine) != 0U)
            stop_bar_x.push_back(static_cast<double>(vertex.position[0]));
    }
    CHECK(stop_bar_x.empty());

    RoadNetworkSource furniture_source;
    CHECK(furniture_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(furniture_source.add_node({2U, {40.0, 0.0}, {}}));
    CHECK(furniture_source.add_segment({1U, 1U, 2U, RoadProfile::Arterial}));
    const auto arterial_furniture = graphics::build_road_segment_mesh(
        furniture_source, furniture_source.segments().front(), nullptr, nullptr, nullptr,
        graphics::CorridorRenderLod::Near);
    CHECK(arterial_furniture.fence_sections > 0U);
    CHECK(arterial_furniture.guardrail_sections == 0U);
    CHECK(arterial_furniture.streetlight_count > 0U);
    CHECK(arterial_furniture.speed_sign_count == 2U);
    CHECK(arterial_furniture.hydrant_count <= 1U);
    CHECK(furniture_source.remove_segment(1U));
    CHECK(furniture_source.add_segment({1U, 1U, 2U, RoadProfile::HighCapacity}));
    const auto highway_furniture = graphics::build_road_segment_mesh(
        furniture_source, furniture_source.segments().front(), nullptr, nullptr, nullptr,
        graphics::CorridorRenderLod::Near);
    CHECK(highway_furniture.guardrail_sections > 0U);
    CHECK(highway_furniture.fence_sections == 0U);
    CHECK(highway_furniture.streetlight_count > 0U);
    CHECK(highway_furniture.speed_sign_count == 2U);
    CHECK(highway_furniture.hydrant_count == 0U);
    const auto highway_medium = graphics::build_road_segment_mesh(
        furniture_source, furniture_source.segments().front(), nullptr, nullptr, nullptr,
        graphics::CorridorRenderLod::Medium);
    CHECK(highway_medium.guardrail_sections > 0U);
    CHECK(highway_medium.streetlight_count > 0U);
    CHECK(highway_medium.vertices.size() < highway_furniture.vertices.size());
    const auto highway_far = graphics::build_road_segment_mesh(
        furniture_source, furniture_source.segments().front(), nullptr, nullptr, nullptr,
        graphics::CorridorRenderLod::Far);
    CHECK(highway_far.guardrail_sections == 0U);
    CHECK(highway_far.streetlight_count == 0U);
    CHECK(furniture_source.remove_segment(1U));
    CHECK(furniture_source.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    const auto local_furniture = graphics::build_road_segment_mesh(
        furniture_source, furniture_source.segments().front(), nullptr, nullptr, nullptr,
        graphics::CorridorRenderLod::Near);
    CHECK(local_furniture.guardrail_sections == 0U);
    CHECK(local_furniture.fence_sections == 0U);
    CHECK(local_furniture.streetlight_count > 0U);
    CHECK(local_furniture.speed_sign_count == 0U);
    CHECK(local_furniture.hydrant_count == 0U);
    RoadNetworkSource short_local_source;
    CHECK(short_local_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(short_local_source.add_node({2U, {12.0, 0.0}, {}}));
    CHECK(short_local_source.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    const auto short_local_furniture = graphics::build_road_segment_mesh(
        short_local_source, short_local_source.segments().front(), nullptr, nullptr,
        nullptr, graphics::CorridorRenderLod::Near);
    CHECK(short_local_furniture.streetlight_count == 1U);
    CHECK(std::any_of(short_local_furniture.vertices.begin(),
        short_local_furniture.vertices.end(), [](const auto& vertex) {
            return (vertex.asset_material & 0x80000000U) != 0U;
        }));

    terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain_config.water_level = -100.0;
    terrain_config.sample_spacing = 0.5;
    terrain::TerrainHeightfield flat(terrain_config);
    flat.update_residency(15.0, 10.0, 3U);
    auto structured = source.segments().front();
    structured.curve.reset();
    structured.elevation_mode = RoadElevationMode::Fixed;
    structured.fixed_elevation = 3.0;
    CHECK(source.remove_segment(1U));
    CHECK(source.add_segment(structured));
    const auto bridge_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, &flat,
        &runtime, graphics::CorridorRenderLod::Near);
    CHECK(bridge_mesh.bridge_deck_vertices > 0U);
    CHECK(bridge_mesh.pier_count > 0U);
    CHECK(bridge_mesh.fence_sections > 0U);
    CHECK(bridge_mesh.portal_pier_count == bridge_mesh.pier_count);
    CHECK(bridge_mesh.cantilever_pier_count == 0U);
    structured.fixed_elevation = -8.0;
    CHECK(source.remove_segment(1U));
    CHECK(source.add_segment(structured));
    const auto tunnel_mesh = graphics::build_road_segment_mesh(source, source.segments().front(), nullptr, &flat,
        &runtime, graphics::CorridorRenderLod::Near);
    CHECK(tunnel_mesh.tunnel_portal_count == 2U);

    graphics::RoadRenderPageCache cache(64.0);
    cache.set_terrain(&flat);
    const std::array binding{RoadSegmentCorridorBinding{1U, &runtime}};
    cache.set_corridor_bindings(binding);
    cache.mark_all_dirty(source);
    const auto bound_near = cache.rebuild_geometry(source);
    CHECK(bound_near.vertices == tunnel_mesh.vertices.size());
    CHECK(bound_near.tunnel_portal_count == 2U);
    const std::array tunnel_traffic{
        RoadSegmentTrafficStats{.segment_id = 1U, .combined_vc = 1.25}};
    cache.update_traffic(tunnel_traffic);
    bool found_opaque_tunnel_lining = false;
    for (const auto* page : cache.pages()) {
        CHECK(page->traffic_values.size() == page->mesh.vertices.size());
        for (std::size_t index = 0U; index < page->mesh.vertices.size(); ++index) {
            if (page->mesh.vertices[index].road_profile != 0U ||
                index >= page->structural_values.size() ||
                page->structural_values[index] != std::uint8_t{41U}) continue;
            CHECK(page->traffic_values[index] == std::uint8_t{41U});
            found_opaque_tunnel_lining = true;
        }
    }
    CHECK(found_opaque_tunnel_lining);
    CHECK(cache.set_detail_level(graphics::CorridorRenderLod::Far));
    const auto bound_far = cache.rebuild_geometry(source);
    CHECK(bound_far.dirty_segments == 1U);
    CHECK(bound_far.vertices < bound_near.vertices);
    CHECK(bound_far.tunnel_portal_count == 2U);
    bool duplicate_binding_rejected = false;
    try {
        const std::array duplicate{
            RoadSegmentCorridorBinding{1U, &runtime}, RoadSegmentCorridorBinding{1U, &runtime}};
        cache.set_corridor_bindings(duplicate);
    } catch (const std::invalid_argument&) {
        duplicate_binding_rejected = true;
    }
    CHECK(duplicate_binding_rejected);
}

void corridor_phase_three_junction_mesh_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    const auto add_spoke = [](RoadNetworkSource& source, RoadSegmentId segment_id,
        RoadSourceNodeId outer_node, RoadWorldPosition position, RoadProfile profile = RoadProfile::Local) {
        CHECK(source.add_node({outer_node, position, {}}));
        CHECK(source.add_segment({segment_id, 1U, outer_node, profile}));
    };
    RoadNetworkSource t_junction;
    CHECK(t_junction.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(t_junction, 30U, 2U, {20.0, 0.0});
    add_spoke(t_junction, 10U, 3U, {0.0, 20.0}, RoadProfile::Collector);
    add_spoke(t_junction, 20U, 4U, {-20.0, 0.0});
    const auto first_t = graphics::build_road_junction_geometry(t_junction, *t_junction.find_node(1U));
    const auto second_t = graphics::build_road_junction_geometry(t_junction, *t_junction.find_node(1U));
    RoadNetworkSource reordered_t;
    CHECK(reordered_t.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(reordered_t, 20U, 4U, {-20.0, 0.0});
    add_spoke(reordered_t, 30U, 2U, {20.0, 0.0});
    add_spoke(reordered_t, 10U, 3U, {0.0, 20.0}, RoadProfile::Collector);
    const auto reordered_geometry = graphics::build_road_junction_geometry(
        reordered_t, *reordered_t.find_node(1U));
    CHECK(first_t.approaches.size() == 3U);
    CHECK(first_t.sidewalk_corner_patches == 3U);
    CHECK(first_t.control == graphics::RoadJunctionControl::Priority);
    CHECK(first_t.stop_lines == 1U);
    CHECK(first_t.crosswalk_stripes >= first_t.stop_lines * 4U);
    CHECK(first_t.curb_ramps == 2U);
    CHECK(first_t.tactile_patches == 2U);
    CHECK(std::count_if(first_t.approaches.begin(), first_t.approaches.end(), [](const auto& approach) {
        return approach.priority;
    }) == 2);
    CHECK(std::count_if(first_t.approaches.begin(), first_t.approaches.end(), [](const auto& approach) {
        return approach.stop_control && approach.pedestrian_crossing;
    }) == 1);

    RoadNetworkSource collector_t;
    CHECK(collector_t.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(collector_t, 1U, 2U, {20.0, 0.0}, RoadProfile::Collector);
    add_spoke(collector_t, 2U, 3U, {0.0, 20.0}, RoadProfile::Collector);
    add_spoke(collector_t, 3U, 4U, {-20.0, 0.0}, RoadProfile::Collector);
    const auto collector_t_geometry = graphics::build_road_junction_geometry(
        collector_t, *collector_t.find_node(1U));
    CHECK(collector_t_geometry.control == graphics::RoadJunctionControl::SignalizedPresentation);
    CHECK(collector_t_geometry.stop_lines == 3U);
    CHECK(collector_t_geometry.crosswalk_stripes >= collector_t_geometry.stop_lines * 4U);
    CHECK(collector_t_geometry.mesh.traffic_signal_count == 3U);
    CHECK(collector_t_geometry.mesh.pedestrian_signal_count == 3U);
    CHECK(std::all_of(collector_t_geometry.approaches.begin(), collector_t_geometry.approaches.end(),
        [](const auto& approach) { return approach.stop_control && approach.pedestrian_crossing; }));

    terrain::TerrainConfig elevated_config{};
    elevated_config.fixture = terrain::TerrainFixture::Flat;
    elevated_config.water_level = -100.0;
    elevated_config.sample_spacing = 0.5;
    terrain::TerrainHeightfield elevated_terrain(elevated_config);
    elevated_terrain.update_residency(0.0, 0.0, 2U);
    RoadNetworkSource elevated_t;
    CHECK(elevated_t.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(elevated_t, 1U, 2U, {20.0, 0.0}, RoadProfile::Collector);
    add_spoke(elevated_t, 2U, 3U, {0.0, 20.0}, RoadProfile::Collector);
    add_spoke(elevated_t, 3U, 4U, {-20.0, 0.0}, RoadProfile::Collector);
    for (const auto segment_id : {1U, 2U, 3U}) {
        auto elevated = *elevated_t.find_segment(segment_id);
        CHECK(elevated_t.remove_segment(segment_id));
        elevated.grade = RoadGrade::GradeSeparated;
        elevated.elevation_mode = RoadElevationMode::Fixed;
        elevated.fixed_elevation = 5.82;
        elevated.fixed_elevation_end = 5.82;
        CHECK(elevated_t.add_segment(elevated));
    }
    const auto elevated_t_geometry = graphics::build_road_junction_geometry(
        elevated_t, *elevated_t.find_node(1U), &elevated_terrain);
    CHECK(elevated_t_geometry.approaches.size() == 3U);
    CHECK(!elevated_t_geometry.mesh.indices.empty());
    CHECK(elevated_t_geometry.mesh.fence_sections > 0U);
    CHECK(std::all_of(elevated_t_geometry.approaches.begin(),
        elevated_t_geometry.approaches.end(), [](const auto& approach) {
            return approach.cutback.deck_elevation.has_value() &&
                std::abs(*approach.cutback.deck_elevation - 6.0) < 1.0e-9;
        }));
    CHECK(std::find(elevated_t_geometry.mesh.structural_values.begin(),
        elevated_t_geometry.mesh.structural_values.end(), std::uint8_t{40U}) !=
        elevated_t_geometry.mesh.structural_values.end());
    CHECK(std::all_of(elevated_t_geometry.mesh.vertices.begin(),
        elevated_t_geometry.mesh.vertices.begin() +
            static_cast<std::ptrdiff_t>(elevated_t_geometry.footprint.size()),
        [](const auto& vertex) { return vertex.position[1] > 5.9F; }));
    CHECK(first_t.footprint.size() >= 4U);
    CHECK(!first_t.mesh.indices.empty());
    for (std::size_t index = 0U; index < first_t.footprint.size(); ++index) {
        const auto flags = first_t.mesh.vertices[index].road_flags;
        CHECK((flags & graphics::RoadRenderJunction) != 0U);
        CHECK((flags & graphics::RoadRenderCorridorBand) != 0U);
        CHECK(((flags >> graphics::road_render_element_shift) & 0xFFU) ==
            static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane));
        CHECK(((flags >> graphics::road_render_surface_shift) & 0xFFU) ==
            static_cast<std::uint32_t>(corridor::CorridorSurface::Asphalt));
    }
    CHECK(first_t.mesh.indices == second_t.mesh.indices);
    CHECK(first_t.mesh.indices == reordered_geometry.mesh.indices);
    CHECK(first_t.footprint.size() == second_t.footprint.size());
    CHECK(first_t.footprint.size() == reordered_geometry.footprint.size());
    for (std::size_t index = 0U; index < first_t.footprint.size(); ++index) {
        CHECK(std::abs(first_t.footprint[index].x - second_t.footprint[index].x) < 1.0e-12);
        CHECK(std::abs(first_t.footprint[index].y - second_t.footprint[index].y) < 1.0e-12);
        CHECK(std::abs(first_t.footprint[index].x - reordered_geometry.footprint[index].x) < 1.0e-12);
        CHECK(std::abs(first_t.footprint[index].y - reordered_geometry.footprint[index].y) < 1.0e-12);
    }
    for (std::size_t index = 1U; index < first_t.approaches.size(); ++index) {
        const auto& previous = first_t.approaches[index - 1U];
        const auto& current = first_t.approaches[index];
        CHECK(previous.angle < current.angle ||
            (std::abs(previous.angle - current.angle) < 1.0e-12 && previous.segment_id < current.segment_id));
    }
    for (const auto& approach : first_t.approaches) {
        CHECK(std::isfinite(approach.cutback.distance));
        CHECK(approach.cutback.distance >= 0.0 && approach.cutback.distance <= 32.0);
    }

    // Two straight ribbons meeting at a corner use a bounded miter join. The
    // outer corner must be present, while a collinear two-segment continuation
    // remains mesh-free.
    RoadNetworkSource bend;
    CHECK(bend.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(bend, 1U, 2U, {20.0, 0.0});
    add_spoke(bend, 2U, 3U, {0.0, 20.0});
    const auto bend_geometry = graphics::build_road_junction_geometry(bend, *bend.find_node(1U));
    CHECK(bend_geometry.approaches.size() == 2U);
    CHECK(!bend_geometry.mesh.indices.empty());
    CHECK(bend_geometry.sidewalk_corner_patches == 2U);
    CHECK(bend_geometry.stop_lines == 0U);
    CHECK(bend_geometry.crosswalk_stripes == 0U);
    const auto local_extent = transport::road_corridor_type(RoadProfile::Local).left_extent;
    CHECK(std::any_of(bend_geometry.footprint.begin(), bend_geometry.footprint.end(), [local_extent](const auto& point) {
        return std::hypot(point.x, point.y) > local_extent * 1.2;
    }));
    RoadNetworkSource straight_join;
    CHECK(straight_join.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(straight_join, 1U, 2U, {20.0, 0.0});
    add_spoke(straight_join, 2U, 3U, {-20.0, 0.0});
    const auto straight_geometry = graphics::build_road_junction_geometry(
        straight_join, *straight_join.find_node(1U));
    CHECK(straight_geometry.mesh.indices.empty());

    RoadNetworkSource shallow_join;
    CHECK(shallow_join.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(shallow_join, 1U, 2U, {40.0, 0.0});
    const auto shallow_angle = std::numbers::pi * 165.0 / 180.0;
    add_spoke(shallow_join, 2U, 3U,
        {40.0 * std::cos(shallow_angle), 40.0 * std::sin(shallow_angle)});
    const auto shallow_geometry = graphics::build_road_junction_geometry(
        shallow_join, *shallow_join.find_node(1U));
    CHECK(shallow_geometry.used_bounded_fallback);
    CHECK(!shallow_geometry.mesh.indices.empty());
    const auto local_maximum_extent = std::max(
        transport::road_corridor_type(RoadProfile::Local).left_extent,
        transport::road_corridor_type(RoadProfile::Local).right_extent);
    CHECK(std::all_of(shallow_geometry.footprint.begin(), shallow_geometry.footprint.end(),
        [local_maximum_extent](const auto& point) {
            return std::hypot(point.x, point.y) <= local_maximum_extent * 1.75 + 1.0e-9;
        }));

    RoadNetworkSource incremental_straight;
    CHECK(place_straight_road(incremental_straight, {0.0, 0.0}, {20.0, 0.0}).success);
    graphics::RoadRenderPageCache incremental_cache(64.0);
    incremental_cache.mark_all_dirty(incremental_straight);
    (void)incremental_cache.rebuild_geometry(incremental_straight);
    const auto extension = place_straight_road(
        incremental_straight, {20.0, 0.0}, {40.0, 0.0});
    CHECK(extension.success && extension.snap_node != 0U);
    CHECK(incremental_straight.node_degree(extension.snap_node) == 2U);
    CHECK(RoadNetwork::compile(incremental_straight).edges().size() == 4U);
    for (const auto segment : extension.created_segments) incremental_cache.mark_created(segment);
    const auto incremental_metrics = incremental_cache.rebuild_geometry(incremental_straight);
    graphics::RoadRenderPageCache rebuilt_cache(64.0);
    rebuilt_cache.mark_all_dirty(incremental_straight);
    const auto rebuilt_metrics = rebuilt_cache.rebuild_geometry(incremental_straight);
    CHECK(incremental_metrics.vertices == rebuilt_metrics.vertices);
    CHECK(incremental_metrics.indices == rebuilt_metrics.indices);

    graphics::RoadCorridorRuntimeMap transition_bindings{
        {1U, &built_in_runtime_corridor(BuiltInCorridorPreset::Japanese2Lane)},
        {2U, &built_in_runtime_corridor(BuiltInCorridorPreset::Japanese8Lane)}};
    const auto width_transition = graphics::build_road_junction_geometry(
        straight_join, *straight_join.find_node(1U), nullptr, &transition_bindings);
    CHECK(width_transition.width_transition);
    CHECK(!width_transition.mesh.indices.empty());
    CHECK(width_transition.footprint.size() == 4U);
    CHECK(std::all_of(width_transition.approaches.begin(), width_transition.approaches.end(),
        [](const auto& approach) { return approach.cutback.distance > 0.0; }));
    CHECK(std::any_of(width_transition.footprint.begin(), width_transition.footprint.end(),
        [](const auto& point) { return std::abs(point.y) > 18.0; }));

    RoadNetworkSource local_cross;
    CHECK(local_cross.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(local_cross, 1U, 2U, {20.0, 0.0});
    add_spoke(local_cross, 2U, 3U, {0.0, 20.0});
    add_spoke(local_cross, 3U, 4U, {-20.0, 0.0});
    add_spoke(local_cross, 4U, 5U, {0.0, -20.0});
    const auto local_cross_geometry = graphics::build_road_junction_geometry(
        local_cross, *local_cross.find_node(1U));
    CHECK(local_cross_geometry.control == graphics::RoadJunctionControl::Uncontrolled);
    CHECK(local_cross_geometry.stop_lines == 0U);
    CHECK(local_cross_geometry.crosswalk_stripes == 0U);

    // Hand-drawn connections often form two offset T nodes instead of one
    // exact cross. Their short shared link cannot satisfy both mouth cutbacks;
    // its sidewalks and the neighbouring corner patches must still stay out
    // of all three carriageways, at every detail level.
    const auto& metre_local = built_in_runtime_corridor(BuiltInCorridorPreset::Japanese2Lane);
    RoadNetworkSource staggered_join;
    for (const auto& node : std::array<RoadSourceNode, 6U>{
        RoadSourceNode{1U, {0.0, 0.0}, {}}, RoadSourceNode{2U, {3.0, 0.0}, {}},
        RoadSourceNode{3U, {-80.0, 0.0}, {}}, RoadSourceNode{4U, {80.0, 0.0}, {}},
        RoadSourceNode{5U, {-9.0, 80.0}, {}}, RoadSourceNode{6U, {15.0, -80.0}, {}}})
        CHECK(staggered_join.add_node(node));
    for (const auto& segment : std::array<RoadSourceSegment, 5U>{
        RoadSourceSegment{1U, 3U, 1U, RoadProfile::Local},
        RoadSourceSegment{2U, 1U, 2U, RoadProfile::Local},
        RoadSourceSegment{3U, 2U, 4U, RoadProfile::Local},
        RoadSourceSegment{4U, 1U, 5U, RoadProfile::Local},
        RoadSourceSegment{5U, 6U, 2U, RoadProfile::Local}})
        CHECK(staggered_join.add_segment(segment));
    std::vector<RoadSegmentCorridorBinding> staggered_bindings;
    for (const auto& segment : staggered_join.segments())
        staggered_bindings.push_back({segment.id, &metre_local});
    const auto pedestrian_intrusions = [&metre_local, &staggered_join](const graphics::RoadRenderMesh& mesh) {
        double minimum = 0.0, maximum = 0.0;
        for (const auto& band : metre_local.bands) {
            if (band.type != CorridorElementType::VehicleLane) continue;
            minimum = std::min(minimum, band.minimum_offset);
            maximum = std::max(maximum, band.maximum_offset);
        }
        std::size_t intrusions = 0U;
        for (std::size_t triangle = 0U; triangle + 2U < mesh.indices.size(); triangle += 3U) {
            const auto& first = mesh.vertices[mesh.indices[triangle]];
            if (((first.road_flags >> graphics::road_render_element_shift) & 0xffU) !=
                static_cast<std::uint32_t>(CorridorElementType::Sidewalk) ||
                (first.road_flags & graphics::RoadRenderCorridorBand) == 0U ||
                // A curb boundary stroke intentionally straddles the lane by
                // a few millimetres; it is paint, not raised pedestrian paving.
                (first.road_flags & graphics::RoadRenderElementBoundary) != 0U) continue;
            const auto& second = mesh.vertices[mesh.indices[triangle + 1U]];
            const auto& third = mesh.vertices[mesh.indices[triangle + 2U]];
            for (const auto weights : std::array<std::array<double, 3U>, 4U>{
                std::array{0.34, 0.33, 0.33}, std::array{0.8, 0.1, 0.1},
                std::array{0.1, 0.8, 0.1}, std::array{0.1, 0.1, 0.8}}) {
                const auto x = first.position[0] * weights[0] + second.position[0] * weights[1] +
                    third.position[0] * weights[2];
                const auto z = first.position[2] * weights[0] + second.position[2] * weights[1] +
                    third.position[2] * weights[2];
                for (const auto& segment : staggered_join.segments()) {
                    const auto from = staggered_join.find_node(segment.from_node)->position;
                    const auto to = staggered_join.find_node(segment.to_node)->position;
                    const auto length = std::hypot(to.x - from.x, to.y - from.y);
                    const auto tx = (to.x - from.x) / length;
                    const auto tz = (to.y - from.y) / length;
                    const auto along = (x - from.x) * tx + (z - from.y) * tz;
                    const auto lateral = -(x - from.x) * tz + (z - from.y) * tx;
                    if (along > 0.02 && along < length - 0.02 &&
                        lateral > minimum + 0.02 && lateral < maximum - 0.02) ++intrusions;
                }
            }
        }
        return intrusions;
    };
    std::size_t untrimmed_intrusions = 0U;
    for (const auto lod : {graphics::CorridorRenderLod::Near, graphics::CorridorRenderLod::Medium,
        graphics::CorridorRenderLod::Far}) {
        graphics::RoadNodeRenderCache staggered_cache;
        staggered_cache.set_corridor_bindings(staggered_bindings);
        staggered_cache.set_detail_level(lod);
        staggered_cache.mark_all_dirty(staggered_join);
        (void)staggered_cache.rebuild(staggered_join);
        for (const auto node_id : {1U, 2U}) {
            const auto* node_mesh = staggered_cache.find(node_id);
            CHECK(node_mesh != nullptr);
            if (node_mesh != nullptr) CHECK(pedestrian_intrusions(node_mesh->mesh) == 0U);
        }
        for (const auto& segment : staggered_join.segments()) {
            const auto* cutbacks = staggered_cache.find_segment_cutbacks(segment.id);
            CHECK(cutbacks != nullptr);
            if (cutbacks == nullptr) continue;
            const auto mesh = graphics::build_road_segment_mesh(staggered_join, segment, nullptr,
                nullptr, &metre_local, lod, cutbacks);
            if (const auto intrusions = pedestrian_intrusions(mesh); intrusions != 0U)
                std::cerr << "staggered sidewalk intrusion: segment " << segment.id << " LOD " <<
                    static_cast<unsigned>(lod) << " samples " << intrusions << '\n';
            CHECK(pedestrian_intrusions(mesh) == 0U);
            auto without_exclusions = *cutbacks;
            if (without_exclusions.from) without_exclusions.from->carriageway_exclusions.clear();
            if (without_exclusions.to) without_exclusions.to->carriageway_exclusions.clear();
            untrimmed_intrusions += pedestrian_intrusions(graphics::build_road_segment_mesh(
                staggered_join, segment, nullptr, nullptr, &metre_local, lod, &without_exclusions));
        }
    }
    CHECK(untrimmed_intrusions > 0U);
    graphics::RoadNodeRenderCache incremental_staggered;
    incremental_staggered.set_corridor_bindings(staggered_bindings);
    incremental_staggered.mark_all_dirty(staggered_join);
    (void)incremental_staggered.rebuild(staggered_join);
    const auto south_arm = *staggered_join.find_segment(5U);
    const auto check_staggered_rebuild = [&] {
        graphics::RoadNodeRenderCache fresh;
        fresh.set_corridor_bindings(staggered_bindings);
        fresh.mark_all_dirty(staggered_join);
        (void)fresh.rebuild(staggered_join);
        for (const auto node_id : {1U, 2U}) {
            const auto* incremental = incremental_staggered.find(node_id);
            const auto* rebuilt = fresh.find(node_id);
            CHECK((incremental == nullptr) == (rebuilt == nullptr));
            if (incremental == nullptr || rebuilt == nullptr) continue;
            CHECK(incremental->mesh.indices == rebuilt->mesh.indices);
            CHECK(incremental->mesh.vertices.size() == rebuilt->mesh.vertices.size());
            for (std::size_t vertex = 0U; vertex < std::min(incremental->mesh.vertices.size(),
                rebuilt->mesh.vertices.size()); ++vertex)
                for (std::size_t axis = 0U; axis < 3U; ++axis)
                    CHECK(incremental->mesh.vertices[vertex].position[axis] ==
                        rebuilt->mesh.vertices[vertex].position[axis]);
        }
    };
    CHECK(staggered_join.remove_segment(5U));
    incremental_staggered.mark_segment_removed(5U);
    (void)incremental_staggered.rebuild(staggered_join);
    check_staggered_rebuild();
    CHECK(staggered_join.add_segment(south_arm));
    incremental_staggered.mark_segment_created(5U);
    (void)incremental_staggered.rebuild(staggered_join);
    check_staggered_rebuild();

    RoadNetworkSource arterial_through_local;
    CHECK(arterial_through_local.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(arterial_through_local, 1U, 2U, {20.0, 0.0}, RoadProfile::Arterial);
    add_spoke(arterial_through_local, 2U, 3U, {0.0, 20.0});
    add_spoke(arterial_through_local, 3U, 4U, {-20.0, 0.0}, RoadProfile::Arterial);
    add_spoke(arterial_through_local, 4U, 5U, {0.0, -20.0});
    const auto arterial_through_local_geometry = graphics::build_road_junction_geometry(
        arterial_through_local, *arterial_through_local.find_node(1U));
    CHECK(arterial_through_local_geometry.control == graphics::RoadJunctionControl::Priority);
    CHECK(arterial_through_local_geometry.stop_lines == 2U);
    CHECK(arterial_through_local_geometry.crosswalk_stripes == 0U);
    CHECK(arterial_through_local_geometry.mesh.traffic_signal_count == 0U);
    CHECK(std::none_of(arterial_through_local_geometry.approaches.begin(),
        arterial_through_local_geometry.approaches.end(),
        [](const auto& approach) { return approach.pedestrian_crossing; }));

    RoadNetworkSource collector_cross;
    CHECK(collector_cross.add_node({1U, {0.0, 0.0}, {}}));
    constexpr auto collector_cross_rotation = 0.31;
    for (std::size_t index = 0U; index < 4U; ++index) {
        const auto angle = collector_cross_rotation +
            static_cast<double>(index) * std::numbers::pi * 0.5;
        add_spoke(collector_cross, static_cast<RoadSegmentId>(index + 1U),
            static_cast<RoadSourceNodeId>(index + 2U),
            {20.0 * std::cos(angle), 20.0 * std::sin(angle)},
            RoadProfile::Collector);
    }
    const auto collector_cross_geometry = graphics::build_road_junction_geometry(
        collector_cross, *collector_cross.find_node(1U));
    CHECK(collector_cross_geometry.control == graphics::RoadJunctionControl::SignalizedPresentation);
    CHECK(collector_cross_geometry.stop_lines == 4U);
    CHECK(collector_cross_geometry.crosswalk_stripes >= collector_cross_geometry.stop_lines * 4U);
    CHECK(collector_cross_geometry.curb_ramps == 8U);
    CHECK(collector_cross_geometry.tactile_patches == 8U);
    CHECK(collector_cross_geometry.mesh.traffic_signal_count == 4U);
    CHECK(collector_cross_geometry.mesh.pedestrian_signal_count == 4U);
    CHECK(collector_cross_geometry.mesh.bollard_count == 0U);

    // A pedestrian signal faces across the zebra crossing, while its long
    // horizontal body axis follows the road approach. The vehicle signal
    // faces along the road, so accidentally reusing its approach.normal
    // tangent rotates every pedestrian head by ninety degrees. Verify both
    // the box basis and the display-face offset directly on a rotated set of
    // approaches instead of relying on axis-aligned screenshots.
    std::vector<const graphics::RoadRenderVertex*> pedestrian_body_vertices;
    for (const auto& vertex : collector_cross_geometry.mesh.vertices) {
        const auto element = (vertex.road_flags >>
            graphics::road_render_element_shift) & 0xffU;
        if ((vertex.road_flags & graphics::RoadRenderTrafficSignal) != 0U &&
            element == static_cast<std::uint32_t>(CorridorElementType::ParkingLane) &&
            vertex.position[1] > 1.0F && vertex.position[1] < 3.0F)
            pedestrian_body_vertices.push_back(&vertex);
    }
    CHECK(pedestrian_body_vertices.size() ==
        collector_cross_geometry.mesh.pedestrian_signal_count * 8U);
    if (pedestrian_body_vertices.size() ==
        collector_cross_geometry.approaches.size() * 8U) {
        for (std::size_t approach_index = 0U;
            approach_index < collector_cross_geometry.approaches.size();
            ++approach_index) {
            const auto& approach = collector_cross_geometry.approaches[approach_index];
            const RoadGeometryPoint direction{
                std::cos(approach.angle), std::sin(approach.angle)};
            const RoadGeometryPoint normal{-direction.y, direction.x};
            RoadGeometryPoint body_center{};
            for (std::size_t corner = 0U; corner < 8U; ++corner) {
                const auto* vertex = pedestrian_body_vertices[approach_index * 8U + corner];
                body_center.x += static_cast<double>(vertex->position[0]) / 8.0;
                body_center.y += static_cast<double>(vertex->position[2]) / 8.0;
            }
            auto minimum_along = std::numeric_limits<double>::infinity();
            auto maximum_along = -std::numeric_limits<double>::infinity();
            auto minimum_across = std::numeric_limits<double>::infinity();
            auto maximum_across = -std::numeric_limits<double>::infinity();
            for (std::size_t corner = 0U; corner < 8U; ++corner) {
                const auto* vertex = pedestrian_body_vertices[approach_index * 8U + corner];
                const RoadGeometryPoint delta{
                    static_cast<double>(vertex->position[0]) - body_center.x,
                    static_cast<double>(vertex->position[2]) - body_center.y};
                const auto along = delta.x * direction.x + delta.y * direction.y;
                const auto across = delta.x * normal.x + delta.y * normal.y;
                minimum_along = std::min(minimum_along, along);
                maximum_along = std::max(maximum_along, along);
                minimum_across = std::min(minimum_across, across);
                maximum_across = std::max(maximum_across, across);
            }
            const auto along_span = maximum_along - minimum_along;
            const auto across_span = maximum_across - minimum_across;
            CHECK(std::abs(along_span - 0.40) < 1.0e-4);
            CHECK(std::abs(across_span - 0.22) < 1.0e-4);

            RoadGeometryPoint face_center{};
            std::size_t face_vertices = 0U;
            for (const auto& vertex : collector_cross_geometry.mesh.vertices) {
                const auto element = (vertex.road_flags >>
                    graphics::road_render_element_shift) & 0xffU;
                if ((vertex.road_flags & graphics::RoadRenderTrafficSignal) == 0U ||
                    element == static_cast<std::uint32_t>(CorridorElementType::ParkingLane) ||
                    vertex.position[1] <= 1.0F || vertex.position[1] >= 3.0F)
                    continue;
                const RoadGeometryPoint delta{
                    static_cast<double>(vertex.position[0]) - body_center.x,
                    static_cast<double>(vertex.position[2]) - body_center.y};
                if (std::hypot(delta.x, delta.y) >= 0.60) continue;
                face_center.x += vertex.position[0];
                face_center.y += vertex.position[2];
                ++face_vertices;
            }
            CHECK(face_vertices == 16U);
            if (face_vertices == 16U) {
                face_center.x /= static_cast<double>(face_vertices);
                face_center.y /= static_cast<double>(face_vertices);
                const RoadGeometryPoint face_offset{
                    face_center.x - body_center.x, face_center.y - body_center.y};
                // The mast is on the counter-clockwise sidewalk, so the
                // visible lenses project inward toward the opposite landing.
                CHECK(face_offset.x * -normal.x + face_offset.y * -normal.y > 0.12);
                CHECK(std::abs(face_offset.x * direction.x +
                    face_offset.y * direction.y) < 1.0e-4);
            }
        }
    }
    CHECK(std::none_of(collector_cross_geometry.mesh.vertices.begin(),
        collector_cross_geometry.mesh.vertices.end(), [](const auto& vertex) {
            if ((vertex.road_flags & graphics::RoadRenderTrafficSignal) == 0U)
                return false;
            const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 0xffU;
            return element == static_cast<std::uint32_t>(
                corridor::CorridorElementType::Decoration);
        }));
    CHECK(std::any_of(collector_cross_geometry.mesh.vertices.begin(),
        collector_cross_geometry.mesh.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & graphics::RoadRenderTrafficSignal) != 0U;
        }));
    CHECK(std::none_of(collector_cross_geometry.mesh.vertices.begin(),
        collector_cross_geometry.mesh.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & graphics::RoadRenderRoadsideProp) != 0U;
        }));

    // Catalog MultiEdge proof: five substantial approaches remain a single
    // bounded junction, with one combined mast per approach rather than the
    // former vehicle/pedestrian pole forest. The active vehicle phase follows
    // the most-opposed pair selected by the geometry, not the global X axis.
    RoadNetworkSource multi_edge;
    CHECK(multi_edge.add_node({1U, {0.0, 0.0}, {}}));
    constexpr std::array multi_angles{
        0.19, 1.45, 2.70, 3.96, 5.22};
    for (std::size_t index = 0U; index < multi_angles.size(); ++index) {
        const auto angle = multi_angles[index];
        add_spoke(multi_edge, static_cast<RoadSegmentId>(index + 1U),
            static_cast<RoadSourceNodeId>(index + 2U),
            {28.0 * std::cos(angle), 28.0 * std::sin(angle)},
            RoadProfile::Collector);
    }
    const auto multi_geometry = graphics::build_road_junction_geometry(
        multi_edge, *multi_edge.find_node(1U));
    CHECK(multi_geometry.approaches.size() == 5U);
    CHECK(multi_geometry.control == graphics::RoadJunctionControl::SignalizedPresentation);
    CHECK(multi_geometry.mesh.traffic_signal_count == 5U);
    CHECK(multi_geometry.mesh.pedestrian_signal_count == 5U);
    CHECK(multi_geometry.mesh.bollard_count == 0U);
    CHECK(multi_geometry.stop_lines == 5U);
    CHECK(multi_geometry.curb_ramps == 10U);
    CHECK(std::count_if(multi_geometry.approaches.begin(),
        multi_geometry.approaches.end(), [](const auto& approach) {
            return approach.priority;
        }) == 2);
    CHECK(std::all_of(multi_geometry.approaches.begin(),
        multi_geometry.approaches.end(), [](const auto& approach) {
            return approach.stop_control && approach.pedestrian_crossing;
        }));

    // Each green vehicle lens is one eight-vertex box above four metres. The
    // two selected through approaches therefore produce exactly two active
    // green heads; pedestrian greens sit below this height and are excluded.
    CHECK(std::count_if(multi_geometry.mesh.vertices.begin(),
        multi_geometry.mesh.vertices.end(), [](const auto& vertex) {
            if ((vertex.road_flags & graphics::RoadRenderTrafficSignal) == 0U ||
                vertex.position[1] <= 4.0F) return false;
            const auto element = (vertex.road_flags >>
                graphics::road_render_element_shift) & 0xffU;
            return element == static_cast<std::uint32_t>(
                CorridorElementType::Platform);
        }) == 16);

    // The four bottom vertices of each signal pole must stay beyond the
    // collector's vehicle envelope on its sidewalk. This catches props that
    // visually pierce an adjacent carriageway at a dense multi-arm node.
    std::size_t signal_base_vertices = 0U;
    for (const auto& vertex : multi_geometry.mesh.vertices) {
        if ((vertex.road_flags & graphics::RoadRenderTrafficSignal) == 0U ||
            vertex.position[1] >= 0.5F) continue;
        bool belongs_to_safe_mast = false;
        for (const auto& approach : multi_geometry.approaches) {
            const RoadGeometryPoint direction{
                std::cos(approach.angle), std::sin(approach.angle)};
            const RoadGeometryPoint normal{-direction.y, direction.x};
            const RoadGeometryPoint delta{
                static_cast<double>(vertex.position[0]) - approach.cutback.center.x,
                static_cast<double>(vertex.position[2]) - approach.cutback.center.y};
            const auto along = delta.x * direction.x + delta.y * direction.y;
            const auto lateral = delta.x * normal.x + delta.y * normal.y;
            if (along > 1.5 && along < 4.0 && lateral > 3.35) {
                belongs_to_safe_mast = true;
                break;
            }
        }
        CHECK(belongs_to_safe_mast);
        ++signal_base_vertices;
    }
    CHECK(signal_base_vertices == multi_geometry.mesh.traffic_signal_count * 4U);

    constexpr std::uint32_t vehicle_modes = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    CorridorDefinition asymmetric{};
    asymmetric.asset_id = {0x5048415345334200ULL, 1U};
    asymmetric.name = "Phase3BAsymmetricJunction";
    asymmetric.centerline_offset_from_left = 8.0;
    asymmetric.visual_style = {CorridorSurface::Asphalt, 3.5, 0.10, 0.15, true, 4U};
    asymmetric.elements = {
        {1U, CorridorElementType::Sidewalk, 4.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0},
        {2U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Backward,
            vehicle_modes, CorridorSurface::Asphalt, false, false, 50.0, 180.0},
        {3U, CorridorElementType::Median, 1.0, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0},
        {4U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Forward,
            vehicle_modes, CorridorSurface::Asphalt, false, false, 50.0, 180.0},
        {5U, CorridorElementType::Sidewalk, 2.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0}};
    const auto compiled = compile_corridor_definition(asymmetric);
    CHECK(compiled.success());
    if (!compiled.success()) return;

    RoadNetworkSource cross;
    CHECK(cross.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(cross.add_node({2U, {30.0, 0.0}, {}}));
    // Orient the asymmetric corridor into the node to verify that authored
    // left/right extents are swapped correctly in the outward approach frame.
    CHECK(cross.add_segment({1U, 2U, 1U, RoadProfile::Local}));
    add_spoke(cross, 2U, 3U, {0.0, 30.0});
    add_spoke(cross, 3U, 4U, {-30.0, 0.0});
    add_spoke(cross, 4U, 5U, {8.0, -30.0});
    CHECK(cross.add_node({6U, {100.0, 100.0}, {}}));
    CHECK(cross.add_node({7U, {120.0, 100.0}, {}}));
    CHECK(cross.add_segment({5U, 6U, 7U, RoadProfile::Local}));
    const std::array binding{RoadSegmentCorridorBinding{1U, &compiled.runtime}};
    graphics::RoadNodeRenderCache node_cache;
    node_cache.set_corridor_bindings(binding);
    node_cache.mark_all_dirty(cross);
    const auto initial_nodes = node_cache.rebuild(cross);
    CHECK(initial_nodes.junctions == 1U);
    const auto* geometry = node_cache.find(1U);
    CHECK(geometry != nullptr);
    if (geometry != nullptr) {
        CHECK(geometry->approaches.size() == 4U);
        CHECK(geometry->sidewalk_corner_patches == 4U);
        CHECK(geometry->control == graphics::RoadJunctionControl::Priority);
        CHECK(geometry->stop_lines == 2U);
        CHECK(geometry->crosswalk_stripes >= geometry->stop_lines * 4U);
        CHECK(geometry->curb_ramps == 2U);
        CHECK(geometry->tactile_patches == 2U);
        CHECK(!geometry->lane_endpoints.empty());
        CHECK(!geometry->movements.empty());
        CHECK(std::count_if(geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & graphics::RoadRenderCorridorBand) != 0U &&
                ((vertex.road_flags >> graphics::road_render_element_shift) & 0xffU) ==
                    static_cast<std::uint32_t>(CorridorElementType::Sidewalk);
        }) >= 12U);
        CHECK(std::any_of(geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & graphics::RoadRenderCurbFace) != 0U;
        }));
        for (const auto index : geometry->mesh.indices) CHECK(index < geometry->mesh.vertices.size());
        for (const auto& point : geometry->footprint) {
            CHECK(std::isfinite(point.x) && std::isfinite(point.y));
        }
        for (const auto& approach : geometry->approaches) {
            const auto* segment = cross.find_segment(approach.segment_id);
            const auto* runtime = approach.segment_id == 1U ? &compiled.runtime :
                &transport::road_corridor_type(segment->profile);
            const auto* cutbacks = node_cache.find_segment_cutbacks(approach.segment_id);
            CHECK(cutbacks != nullptr);
            const auto mesh = graphics::build_road_segment_mesh(cross, *segment, nullptr, nullptr, runtime,
                graphics::CorridorRenderLod::Near, cutbacks);
            if (approach.segment_id == 1U) {
                CHECK(std::any_of(mesh.vertices.begin(), mesh.vertices.end(), [](const auto& vertex) {
                    return (vertex.road_flags & graphics::RoadRenderCurbFace) != 0U;
                }));
                CHECK(std::any_of(mesh.vertices.begin(), mesh.vertices.end(), [](const auto& vertex) {
                    const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 0xffU;
                    return element == static_cast<std::uint32_t>(CorridorElementType::Sidewalk) &&
                        std::abs(static_cast<double>(vertex.position[1]) -
                            graphics::road_surface_render_offset -
                            graphics::road_metre_sidewalk_render_offset) < 1.0e-5;
                }));
            }
            bool clockwise_seam = false;
            bool counter_clockwise_seam = false;
            for (const auto& vertex : mesh.vertices) {
                const transport::RoadGeometryPoint point{vertex.position[0], vertex.position[2]};
                clockwise_seam = clockwise_seam || std::hypot(point.x - approach.cutback.clockwise_edge.x,
                    point.y - approach.cutback.clockwise_edge.y) < 1.0e-4;
                counter_clockwise_seam = counter_clockwise_seam ||
                    std::hypot(point.x - approach.cutback.counter_clockwise_edge.x,
                        point.y - approach.cutback.counter_clockwise_edge.y) < 1.0e-4;
            }
            CHECK(clockwise_seam && counter_clockwise_seam);
            if (approach.stop_control) {
                CHECK(approach.cutback.marking_clearance > 0.0);
                const transport::RoadGeometryPoint outward{
                    std::cos(approach.angle), std::sin(approach.angle)};
                for (const auto& vertex : mesh.vertices) {
                    if ((vertex.road_flags & graphics::RoadRenderLaneMarking) == 0U) continue;
                    const auto along =
                        (static_cast<double>(vertex.position[0]) - approach.cutback.center.x) * outward.x +
                        (static_cast<double>(vertex.position[2]) - approach.cutback.center.y) * outward.y;
                    CHECK(along >= approach.cutback.marking_clearance - 1.0e-4);
                }
                if (approach.segment_id == 1U) {
                    bool closed_median_face = false;
                    for (const auto& vertex : mesh.vertices) {
                        const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 0xffU;
                        if (element != static_cast<std::uint32_t>(CorridorElementType::Median)) continue;
                        const auto along =
                            (static_cast<double>(vertex.position[0]) - approach.cutback.center.x) * outward.x +
                            (static_cast<double>(vertex.position[2]) - approach.cutback.center.y) * outward.y;
                        CHECK(along >= approach.cutback.marking_clearance - 1.0e-4);
                        closed_median_face = closed_median_face ||
                            (vertex.road_flags & graphics::RoadRenderCurbFace) != 0U;
                    }
                    CHECK(closed_median_face);
                }
            }
        }
        CHECK(std::count_if(geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & graphics::RoadRenderStopLine) != 0U;
        }) == 8);
        const auto crosswalk_vertices = std::count_if(
            geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(), [](const auto& vertex) {
                return (vertex.road_flags & graphics::RoadRenderCrosswalk) != 0U;
            });
        CHECK(crosswalk_vertices >= 4);
        CHECK(crosswalk_vertices % 4 == 0);
        CHECK(crosswalk_vertices < static_cast<std::ptrdiff_t>(geometry->crosswalk_stripes * 4U));
        CHECK(std::all_of(geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(), [](const auto& vertex) {
            if ((vertex.road_flags & graphics::RoadRenderCrosswalk) == 0U) return true;
            return std::isfinite(vertex.road_coordinates[0]) &&
                vertex.road_coordinates[1] > 0.0F && vertex.road_coordinates[1] < 1.0F &&
                std::abs(static_cast<double>(vertex.position[1]) -
                    graphics::road_surface_render_offset -
                    graphics::road_crosswalk_render_offset) < 1.0e-5;
        }));
        const auto verify_marking_orientation = [&](std::uint32_t flag, bool along_road) {
            const auto first = std::find_if(geometry->mesh.vertices.begin(), geometry->mesh.vertices.end(),
                [flag](const auto& vertex) { return (vertex.road_flags & flag) != 0U; });
            CHECK(first != geometry->mesh.vertices.end());
            if (first == geometry->mesh.vertices.end() ||
                std::distance(first, geometry->mesh.vertices.end()) < 4) return;
            const auto reference_approach = std::find_if(geometry->approaches.begin(),
                geometry->approaches.end(), [flag](const auto& approach) {
                    return flag == graphics::RoadRenderCrosswalk ?
                        approach.pedestrian_crossing : approach.stop_control;
                });
            CHECK(reference_approach != geometry->approaches.end());
            if (reference_approach == geometry->approaches.end()) return;
            const auto direction_x = std::cos(reference_approach->angle);
            const auto direction_y = std::sin(reference_approach->angle);
            double along_minimum = std::numeric_limits<double>::max();
            double along_maximum = std::numeric_limits<double>::lowest();
            double lateral_minimum = std::numeric_limits<double>::max();
            double lateral_maximum = std::numeric_limits<double>::lowest();
            for (std::size_t index = 0U; index < 4U; ++index) {
                const auto& position = (first + static_cast<std::ptrdiff_t>(index))->position;
                const auto along = position[0] * direction_x + position[2] * direction_y;
                const auto lateral = position[0] * -direction_y + position[2] * direction_x;
                along_minimum = std::min(along_minimum, along);
                along_maximum = std::max(along_maximum, along);
                lateral_minimum = std::min(lateral_minimum, lateral);
                lateral_maximum = std::max(lateral_maximum, lateral);
            }
            const auto along_span = along_maximum - along_minimum;
            const auto lateral_span = lateral_maximum - lateral_minimum;
            CHECK(along_road ? along_span > lateral_span : lateral_span > along_span);
        };
        // The zebra is now one full crossing patch; its shader coordinates,
        // checked above, create the longitudinal bars. The carrier quad spans
        // the road laterally like the crossing itself.
        verify_marking_orientation(graphics::RoadRenderCrosswalk, false);
        verify_marking_orientation(graphics::RoadRenderStopLine, false);
    }

    // Use a T junction so the asymmetric, median-bearing approach is guaranteed
    // to receive a pedestrian crossing even when it belongs to the priority axis.
    RoadNetworkSource median_crossing;
    CHECK(median_crossing.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(median_crossing.add_node({2U, {30.0, 0.0}, {}}));
    CHECK(median_crossing.add_segment({1U, 2U, 1U, RoadProfile::Local}));
    add_spoke(median_crossing, 2U, 3U, {0.0, 30.0});
    add_spoke(median_crossing, 3U, 4U, {-30.0, 0.0});
    graphics::RoadNodeRenderCache median_crossing_cache;
    median_crossing_cache.set_corridor_bindings(binding);
    median_crossing_cache.mark_all_dirty(median_crossing);
    (void)median_crossing_cache.rebuild(median_crossing);
    const auto* median_crossing_geometry = median_crossing_cache.find(1U);
    CHECK(median_crossing_geometry != nullptr);
    if (median_crossing_geometry != nullptr) {
        CHECK(median_crossing_geometry->median_crossing_infills == 1U);
        const auto median_approach = std::find_if(median_crossing_geometry->approaches.begin(),
            median_crossing_geometry->approaches.end(), [](const auto& approach) {
                return approach.segment_id == 1U;
            });
        CHECK(median_approach != median_crossing_geometry->approaches.end());
        std::vector<const graphics::RoadRenderVertex*> infill_vertices;
        for (const auto& vertex : median_crossing_geometry->mesh.vertices) {
            const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 0xffU;
            if ((vertex.road_flags & graphics::RoadRenderCurbRamp) != 0U &&
                element == static_cast<std::uint32_t>(CorridorElementType::VehicleLane)) {
                infill_vertices.push_back(&vertex);
            }
        }
        CHECK(infill_vertices.size() == 4U);
        if (median_approach != median_crossing_geometry->approaches.end() &&
            infill_vertices.size() == 4U) {
            const transport::RoadGeometryPoint outward{
                std::cos(median_approach->angle), std::sin(median_approach->angle)};
            double minimum_along = std::numeric_limits<double>::max();
            double maximum_along = std::numeric_limits<double>::lowest();
            for (const auto* vertex : infill_vertices) {
                const auto along =
                    (static_cast<double>(vertex->position[0]) - median_approach->cutback.center.x) * outward.x +
                    (static_cast<double>(vertex->position[2]) - median_approach->cutback.center.y) * outward.y;
                minimum_along = std::min(minimum_along, along);
                maximum_along = std::max(maximum_along, along);
            }
            CHECK(std::abs(minimum_along) < 1.0e-4);
            CHECK(std::abs(maximum_along - median_approach->cutback.marking_clearance) < 1.0e-4);
        }
    }

    const auto near_junction_vertices = geometry == nullptr ? 0U : geometry->mesh.vertices.size();
    CHECK(node_cache.set_detail_level(graphics::CorridorRenderLod::Medium));
    (void)node_cache.rebuild(cross);
    const auto* medium_geometry = node_cache.find(1U);
    CHECK(medium_geometry != nullptr);
    if (medium_geometry != nullptr) {
        CHECK(medium_geometry->sidewalk_corner_patches == 4U);
        CHECK(medium_geometry->stop_lines == 2U);
        CHECK(medium_geometry->crosswalk_stripes == 0U);
        CHECK(medium_geometry->mesh.vertices.size() < near_junction_vertices);
    }
    const auto medium_junction_vertices = medium_geometry == nullptr ? 0U : medium_geometry->mesh.vertices.size();
    CHECK(node_cache.set_detail_level(graphics::CorridorRenderLod::Far));
    (void)node_cache.rebuild(cross);
    const auto* far_geometry = node_cache.find(1U);
    CHECK(far_geometry != nullptr);
    if (far_geometry != nullptr) {
        CHECK(far_geometry->sidewalk_corner_patches == 4U);
        CHECK(far_geometry->stop_lines == 0U);
        CHECK(far_geometry->crosswalk_stripes == 0U);
        CHECK(far_geometry->mesh.vertices.size() < medium_junction_vertices);
    }

    RoadNetworkSource acute;
    CHECK(acute.add_node({1U, {0.0, 0.0}, {}}));
    add_spoke(acute, 1U, 2U, {100.0, 0.0});
    add_spoke(acute, 2U, 3U, {100.0, 0.005});
    add_spoke(acute, 3U, 4U, {-100.0, 0.0});
    const auto acute_geometry = graphics::build_road_junction_geometry(acute, *acute.find_node(1U));
    CHECK(acute_geometry.used_bounded_fallback);
    CHECK(!acute_geometry.mesh.indices.empty());
    for (const auto& approach : acute_geometry.approaches) {
        CHECK(std::isfinite(approach.cutback.distance));
        CHECK(approach.cutback.distance <= 32.0);
    }

    CorridorDefinition extreme = asymmetric;
    extreme.asset_id.low = 2U;
    extreme.centerline_offset_from_left = 18.0;
    extreme.elements.front().width = 14.0;
    extreme.elements.back().width = 8.0;
    const auto extreme_compiled = compile_corridor_definition(extreme);
    CHECK(extreme_compiled.success());
    if (extreme_compiled.success()) {
        graphics::RoadCorridorRuntimeMap map{{2U, &extreme_compiled.runtime}};
        const auto extreme_geometry = graphics::build_road_junction_geometry(
            cross, *cross.find_node(1U), nullptr, &map);
        CHECK(!extreme_geometry.mesh.indices.empty());
        for (const auto index : extreme_geometry.mesh.indices) CHECK(index < extreme_geometry.mesh.vertices.size());
        const auto proper_crossing = [](RoadGeometryPoint a, RoadGeometryPoint b,
            RoadGeometryPoint c, RoadGeometryPoint d) {
            const auto side = [](RoadGeometryPoint first, RoadGeometryPoint second, RoadGeometryPoint point) {
                return (second.x - first.x) * (point.y - first.y) -
                    (second.y - first.y) * (point.x - first.x);
            };
            const auto ab_c = side(a, b, c); const auto ab_d = side(a, b, d);
            const auto cd_a = side(c, d, a); const auto cd_b = side(c, d, b);
            return ab_c * ab_d < -1.0e-10 && cd_a * cd_b < -1.0e-10;
        };
        for (std::size_t first = 0U; first < extreme_geometry.footprint.size(); ++first) {
            const auto first_next = (first + 1U) % extreme_geometry.footprint.size();
            for (std::size_t second = first + 1U; second < extreme_geometry.footprint.size(); ++second) {
                const auto second_next = (second + 1U) % extreme_geometry.footprint.size();
                if (first_next == second || second_next == first) continue;
                CHECK(!proper_crossing(extreme_geometry.footprint[first], extreme_geometry.footprint[first_next],
                    extreme_geometry.footprint[second], extreme_geometry.footprint[second_next]));
            }
        }
    }

    graphics::RoadRenderPageCache page_cache(16.0);
    page_cache.set_corridor_bindings(binding);
    page_cache.mark_all_dirty(cross);
    const auto full = page_cache.rebuild_geometry(cross);
    CHECK(full.junctions == 1U);
    page_cache.mark_modified(1U);
    const auto local = page_cache.rebuild_geometry(cross);
    CHECK(local.dirty_nodes == 2U);
    CHECK(local.dirty_segments == 4U);
    CHECK(local.dirty_segments < cross.segments().size());
    CHECK(local.rebuilt_pages <= 4U);

    CHECK(cross.remove_segment(4U));
    page_cache.mark_removed(4U);
    const auto removed = page_cache.rebuild_geometry(cross);
    CHECK(removed.junctions == 1U);
    CHECK(removed.dirty_segments <= 4U);
    CHECK(cross.remove_segment(3U));
    page_cache.mark_removed(3U);
    const auto dissolved = page_cache.rebuild_geometry(cross);
    CHECK(dissolved.junctions == 1U);
    CHECK(dissolved.dirty_segments <= 3U);
}

void corridor_phase_three_save_v2_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(roads.add_node({2U, {30.0, 0.0}, {}}));
    CHECK(roads.add_node({3U, {60.0, 10.0}, {}}));
    RoadSourceSegment first{};
    first.id = 1U; first.from_node = 1U; first.to_node = 2U;
    first.profile = RoadProfile::Local; first.capacity = 777.0; first.free_flow_cost = 7.7;
    RoadSourceSegment second{};
    second.id = 2U; second.from_node = 2U; second.to_node = 3U;
    second.profile = RoadProfile::Collector; second.capacity = 888.0; second.free_flow_cost = 8.8;
    CHECK(roads.add_segment(first));
    CHECK(roads.add_segment(second));

    // Cities saved before the metric migration embedded the tiny built-in
    // cross section. Loading must resolve that identity to the current metric
    // definition instead of perpetuating 0.1-scale roads and furniture.
    auto pre_metric_local = built_in_corridor_definition(BuiltInCorridorPreset::LocalStreet);
    pre_metric_local.elements[0].width = 0.10;
    pre_metric_local.elements[1].width = 0.30;
    pre_metric_local.elements[2].width = 0.30;
    pre_metric_local.elements[3].width = 0.10;
    pre_metric_local.visual_style = {CorridorSurface::Asphalt, 0.32, 0.00, 0.08, false, 1U};
    CorridorSaveState pre_metric_save{};
    pre_metric_save.embedded_definitions.push_back(pre_metric_local);
    pre_metric_save.segment_bindings.push_back({1U,
        {pre_metric_local.asset_id, pre_metric_local.revision}, false});
    CorridorRuntimeState metric_migration;
    std::string error;
    CHECK(metric_migration.restore(pre_metric_save, roads, {}, &error));
    const auto migrated_binding = std::find_if(metric_migration.bindings().begin(),
        metric_migration.bindings().end(), [](const auto& binding) {
            return binding.segment_id == 1U;
        });
    CHECK(migrated_binding != metric_migration.bindings().end());
    if (migrated_binding != metric_migration.bindings().end()) {
        CHECK(std::abs(migrated_binding->runtime->total_width - 7.5) < 1.0e-12);
        CHECK(graphics::road_presentation_profile(*migrated_binding->runtime).metre_scale);
    }

    constexpr std::uint32_t vehicle_modes = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    const auto make_revision = [vehicle_modes](std::uint32_t revision, double left_walk,
                                                double forward_width, double capacity) {
        CorridorDefinition definition{};
        definition.asset_id = {0x5048415345333500ULL, 0x434F525249444F52ULL};
        definition.revision = revision;
        definition.name = revision == 1U ? "Player Road A rev1" : "Player Road A rev2";
        definition.centerline_offset_from_left = left_walk + 3.1;
        definition.simulation_rules.free_flow_cost = revision == 1U ? 1.15 : 0.95;
        definition.visual_style = {CorridorSurface::Asphalt, 3.1, 0.10, 0.16, false, 1U};
        definition.elements = {
            {1U, CorridorElementType::Sidewalk, left_walk, CorridorDirection::Bidirectional,
                mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0},
            {2U, CorridorElementType::VehicleLane, 3.1, CorridorDirection::Backward,
                vehicle_modes, CorridorSurface::Asphalt, false, false, 40.0, capacity + 10.0},
            {3U, CorridorElementType::VehicleLane, forward_width, CorridorDirection::Forward,
                vehicle_modes, CorridorSurface::Asphalt, false, false, 45.0, capacity},
            {4U, CorridorElementType::Sidewalk, 1.4, CorridorDirection::Bidirectional,
                mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0}};
        return definition;
    };
    const auto revision_one = make_revision(1U, 2.0, 3.0, 125.0);
    const auto revision_two = make_revision(2U, 2.8, 3.4, 165.0);

    CorridorRuntimeState authored;
    CHECK(authored.restore({}, roads, {}, &error));
    CHECK(authored.bind_segment(roads, 1U, revision_one, &error));
    CHECK(authored.bind_segment(roads, 2U, revision_two, &error));
    const auto saved = authored.capture(roads);
    CHECK(saved.segment_bindings.size() == 2U);
    CHECK(std::count_if(saved.embedded_definitions.begin(), saved.embedded_definitions.end(),
        [&revision_one](const auto& definition) { return definition.asset_id == revision_one.asset_id; }) == 2U);
    CHECK(saved.segment_bindings[0].corridor.revision == 1U);
    CHECK(saved.segment_bindings[1].corridor.revision == 2U);

    // Save-embedded revisions are authoritative even when an external asset with
    // the same UUID/revision now contains different data.
    auto conflicting_external = revision_one;
    conflicting_external.elements[0].width = 4.0;
    CorridorRuntimeState restored;
    const std::array external_assets{conflicting_external, revision_two};
    CHECK(restored.restore(saved, roads, external_assets, &error));
    const auto* restored_rev_one = restored.registry().find_runtime(revision_one.asset_id, 1U);
    CHECK(restored_rev_one != nullptr);
    if (restored_rev_one != nullptr) {
        CHECK(restored_rev_one->content_hash == compile_corridor_definition(revision_one).runtime.content_hash);
    }

    // Deleting every external asset must still leave the city self-contained.
    CorridorRuntimeState without_assets;
    CHECK(without_assets.restore(saved, roads, {}, &error));
    const auto original_network = RoadNetwork::compile_with_corridors(roads, authored.bindings());
    const auto restored_network = RoadNetwork::compile_with_corridors(roads, without_assets.bindings());
    CHECK(original_network.state_hash() == restored_network.state_hash());
    CHECK(original_network.edges().size() == restored_network.edges().size());
    CHECK(std::equal(original_network.edges().begin(), original_network.edges().end(), restored_network.edges().begin(),
        [](const auto& left, const auto& right) {
            return left.source_segment_id == right.source_segment_id && left.corridor_content_hash == right.corridor_content_hash &&
                left.capacity == right.capacity && left.free_flow_cost == right.free_flow_cost;
        }));
    for (const auto& segment : roads.segments()) {
        const auto original_binding = std::find_if(authored.bindings().begin(), authored.bindings().end(),
            [&segment](const auto& binding) { return binding.segment_id == segment.id; });
        const auto restored_binding = std::find_if(without_assets.bindings().begin(), without_assets.bindings().end(),
            [&segment](const auto& binding) { return binding.segment_id == segment.id; });
        CHECK(original_binding != authored.bindings().end());
        CHECK(restored_binding != without_assets.bindings().end());
        if (original_binding == authored.bindings().end() || restored_binding == without_assets.bindings().end()) continue;
        const auto original_mesh = graphics::build_road_segment_mesh(
            roads, segment, nullptr, nullptr, original_binding->runtime, graphics::CorridorRenderLod::Near);
        const auto restored_mesh = graphics::build_road_segment_mesh(
            roads, segment, nullptr, nullptr, restored_binding->runtime, graphics::CorridorRenderLod::Near);
        CHECK(original_mesh.vertices.size() == restored_mesh.vertices.size());
        CHECK(original_mesh.indices == restored_mesh.indices);
        CHECK(original_mesh.structural_values == restored_mesh.structural_values);
    }

    // A v14/v15 state has no Corridor section. It migrates each legacy profile
    // to built-in revision 1 while preserving explicit legacy capacity/cost.
    CorridorRuntimeState migrated;
    CHECK(migrated.restore({}, roads, {}, &error));
    CHECK(migrated.references().size() == roads.segments().size());
    CHECK(std::all_of(migrated.references().begin(), migrated.references().end(), [](const auto& binding) {
        return binding.corridor.revision == 1U && !binding.use_runtime_simulation;
    }));
    const auto legacy_network = RoadNetwork::compile_trusted(roads);
    const auto migrated_network = RoadNetwork::compile_with_corridors(roads, migrated.bindings());
    CHECK(legacy_network.state_hash() == migrated_network.state_hash());

    // Rebuilding the registry changes pointer identities, but content-stable
    // bindings must be safe to publish to all render caches.
    graphics::RoadRenderPageCache page_cache(32.0);
    page_cache.set_corridor_bindings(without_assets.bindings());
    page_cache.mark_all_dirty(roads);
    (void)page_cache.rebuild_geometry(roads);
    CHECK(without_assets.synchronize(roads, &error));
    page_cache.set_corridor_bindings(without_assets.bindings());
    const auto& stable_metrics = page_cache.rebuild_geometry(roads);
    CHECK(stable_metrics.dirty_segments == 0U);
}

void corridor_phase_four_road_builder_tests() {
    using namespace metroplex;
    using namespace corridor;
    using namespace transport;

    RoadNetworkSource roads;
    const auto existing = place_straight_road(roads, {0.0, 0.0}, {30.0, 0.0},
        RoadProfile::Local, RoadDirectionality::TwoWay);
    CHECK(existing.success);

    CorridorRuntimeState runtime;
    std::string error;
    CHECK(runtime.restore({}, roads, {}, &error));

    RoadBuilderEditor editor;
    CHECK(editor.begin_from_preset(BuiltInCorridorPreset::LocalStreet, &error));
    CHECK(editor.compile_preview().success());
    CHECK(editor.compile_preview().runtime.total_width >= 7.5);
    CHECK(editor.set_name("Asymmetric Four Lane"));

    CHECK(editor.select_element(1U));
    CHECK(editor.set_width(3.0));
    CHECK(editor.set_zoning(false));
    CHECK(editor.set_zoning(true));
    CHECK(editor.select_element(2U));
    (void)editor.set_width(3.2);
    CHECK(editor.set_speed(50.0));
    CHECK(editor.duplicate_element());
    CHECK(editor.selected_element() != nullptr && editor.selected_element()->direction == CorridorDirection::Backward);
    CHECK(editor.select_element(3U));
    (void)editor.set_width(3.2);
    CHECK(editor.duplicate_element());
    CHECK(editor.select_element(3U));
    CHECK(editor.add_element(CorridorElementType::Median));
    CHECK(editor.move_element(-1));
    CHECK(editor.select_element(4U));
    CHECK(editor.set_width(1.5));
    const auto four_lane_preview = editor.compile_preview();
    CHECK(four_lane_preview.success());
    CHECK(four_lane_preview.runtime.direction_groups.size() == 2U);
    CHECK(four_lane_preview.runtime.left_extent != four_lane_preview.runtime.right_extent);

    CorridorAssetReference revision_one{};
    CHECK(editor.save(runtime, roads, &revision_one, &error));
    CHECK(is_user_corridor_asset(revision_one.asset_id));
    CHECK(revision_one.revision == 1U);
    CHECK(runtime.registry().find_runtime(revision_one.asset_id, 1U) != nullptr);

    // Editing an existing asset creates a new immutable revision while rev1
    // remains available for roads that already use it.
    CHECK(editor.select_element(1U));
    CHECK(editor.set_width(2.8));
    CorridorAssetReference revision_two{};
    CHECK(editor.save(runtime, roads, &revision_two, &error));
    CHECK(revision_two.asset_id == revision_one.asset_id);
    CHECK(revision_two.revision == 2U);
    CHECK(runtime.registry().find_runtime(revision_one.asset_id, 1U) != nullptr);
    CHECK(runtime.registry().find_runtime(revision_two.asset_id, 2U) != nullptr);

    const auto* selected_runtime = runtime.registry().find_runtime(revision_two.asset_id, revision_two.revision);
    CHECK(selected_runtime != nullptr);
    const auto selected_runtime_content_hash = selected_runtime == nullptr ? 0ULL : selected_runtime->content_hash;
    RoadPlacementRequest request{};
    request.points = {{15.0, -15.0}, {15.0, 15.0}};
    request.curve = RoadCubicBezier{{15.0, -15.0}, {10.0, -5.0}, {20.0, 5.0}, {15.0, 15.0}};
    if (selected_runtime != nullptr) {
        request.capacity = selected_runtime->nominal_direction_capacity;
        request.free_flow_cost = selected_runtime->free_flow_cost;
        request.profile = RoadProfile::Arterial;
    }
    const auto edit = place_road(roads, request);
    CHECK(edit.success);
    CHECK(edit.intersection_count == 1U);
    CHECK(!edit.placed_segments.empty());
    CHECK(!edit.replacement_map.empty());
    CHECK(runtime.apply_road_edit(roads, edit, revision_two, &error));
    for (const auto segment_id : edit.placed_segments) {
        const auto found = std::find_if(runtime.references().begin(), runtime.references().end(),
            [segment_id](const auto& binding) { return binding.segment_id == segment_id; });
        CHECK(found != runtime.references().end());
        if (found != runtime.references().end()) CHECK(found->corridor == revision_two);
    }
    for (const auto& replacement : edit.replacement_map) {
        for (const auto segment_id : replacement.replacement_segments) {
            const auto found = std::find_if(runtime.references().begin(), runtime.references().end(),
                [segment_id](const auto& binding) { return binding.segment_id == segment_id; });
            CHECK(found != runtime.references().end());
            if (found != runtime.references().end()) {
                CHECK(found->corridor.asset_id == built_in_corridor_asset_id(BuiltInCorridorPreset::LocalStreet));
            }
        }
    }

    const auto network = RoadNetwork::compile_with_corridors(roads, runtime.bindings());
    CHECK(std::any_of(network.edges().begin(), network.edges().end(), [selected_runtime_content_hash](const auto& edge) {
        return selected_runtime_content_hash != 0ULL && edge.corridor_content_hash == selected_runtime_content_hash;
    }));
    graphics::RoadRenderPageCache render_cache(32.0);
    render_cache.set_corridor_bindings(runtime.bindings());
    render_cache.mark_all_dirty(roads);
    const auto rendered = render_cache.rebuild_geometry(roads);
    CHECK(rendered.junctions >= 1U);

    // The city catalog includes unused historical revisions so My Roads can
    // survive an external asset deletion and a process restart.
    const auto saved = runtime.capture(roads);
    CHECK(std::count_if(saved.embedded_definitions.begin(), saved.embedded_definitions.end(),
        [&revision_one](const auto& definition) { return definition.asset_id == revision_one.asset_id; }) == 2U);
    CorridorRuntimeState reloaded;
    CHECK(reloaded.restore(saved, roads, {}, &error));
    CHECK(reloaded.registry().find_runtime(revision_one.asset_id, 1U) != nullptr);
    CHECK(reloaded.registry().find_runtime(revision_two.asset_id, 2U) != nullptr);
    CHECK(RoadNetwork::compile_with_corridors(roads, reloaded.bindings()).state_hash() == network.state_hash());
}

void road_network_source_tests() {
    using metroplex::transport::RoadDirectionality;
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::RoadNetworkSource;
    using metroplex::transport::RoadProfile;
    using metroplex::transport::RoadSpatialBucket;

    auto irregular = RoadNetworkSource::make_irregular_fixture();
    CHECK(irregular.validate());
    CHECK(irregular.nodes().size() == 7);
    CHECK(irregular.segments().size() == 8);
    CHECK(irregular.nodes()[1].connected_segments.size() >= 2);
    const auto irregular_a = RoadNetwork::compile(irregular);
    const auto irregular_b = RoadNetwork::compile(irregular);
    CHECK(irregular_a.nodes().size() == irregular.nodes().size());
    CHECK(irregular_a.edges().size() == 14);
    CHECK(irregular_a.state_hash() == irregular_b.state_hash());
    CHECK(irregular_a.find_edge(1, 2) != std::numeric_limits<std::uint32_t>::max());
    CHECK(irregular_a.find_edge(2, 1) == std::numeric_limits<std::uint32_t>::max());
    CHECK(irregular_a.edges()[irregular_a.find_edge(1, 2)].source_segment_id == 2);
    CHECK(irregular_a.segment_statistics(1).routing_edge_count == 2);
    CHECK(irregular_a.segment_statistics(2).routing_edge_count == 1);

    auto bridge = RoadNetworkSource::make_bridge_fixture();
    CHECK(bridge.validate());
    const auto bridge_network = RoadNetwork::compile(bridge);
    CHECK(bridge_network.nodes().size() == 7);
    CHECK(bridge_network.edges().size() == 13);
    CHECK(bridge_network.outgoing_edges(6).empty());
    const auto bridge_mapping = metroplex::transport::map_chunks_to_network(metroplex::world::ChunkWorld({16, 10, 0xB17D}), bridge_network);
    CHECK(bridge_mapping.access_nodes.size() == 10);
    CHECK(bridge_mapping.access_nodes.back() == 2);

    RoadNetworkSource long_segment;
    CHECK(long_segment.add_node({10, {0.0, 0.0}, {}}));
    CHECK(long_segment.add_node({20, {1000.0, 0.0}, {}}));
    long_segment.set_spatial_bucket_size(64.0);
    CHECK(long_segment.add_segment({99, 10, 20, RoadProfile::Arterial, RoadDirectionality::TwoWay, 256.0, 1.1, {}}));
    CHECK(long_segment.segments_in_bucket(RoadSpatialBucket{0, 0}).size() == 1);
    CHECK(long_segment.segments_in_bucket(RoadSpatialBucket{15, 0}).size() == 1);
    const auto long_network = RoadNetwork::compile(long_segment);
    CHECK(long_network.nodes().size() == 2);
    CHECK(long_network.edges().size() == 2);
    CHECK(long_network.edges()[0].length == 1000.0);

    const auto initial_topology = irregular.topology_version();
    const auto initial_cost = irregular.cost_capacity_version();
    const auto initial_hash = RoadNetwork::compile(irregular).state_hash();
    CHECK(irregular.update_segment_capacity(1, 512.0));
    CHECK(irregular.topology_version() == initial_topology);
    CHECK(irregular.cost_capacity_version() > initial_cost);
    CHECK(RoadNetwork::compile(irregular).state_hash() != initial_hash);
    CHECK(irregular.update_segment_directionality(2, RoadDirectionality::TwoWay));
    CHECK(irregular.topology_version() > initial_topology);
    CHECK(RoadNetwork::compile(irregular).edges().size() == 15);
    CHECK(irregular.add_node({99, {20.0, 20.0}, {}}));
    CHECK(irregular.add_segment({99, 7, 99, RoadProfile::Local, RoadDirectionality::OneWay, 128.0, 1.5, {}}));
    CHECK(RoadNetwork::compile(irregular).edges().size() == 16);
    CHECK(irregular.remove_segment(99));
    CHECK(irregular.remove_node(99));

    RoadNetworkSource invalid;
    CHECK(invalid.add_node({1, {0.0, 0.0}, {}}));
    CHECK(!invalid.add_node({1, {1.0, 1.0}, {}}));
    CHECK(!invalid.add_segment({1, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(invalid.add_node({2, {1.0, 0.0}, {}}));
    CHECK(!invalid.add_segment({1, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 0.0, 1.0, {}}));
    CHECK(!invalid.add_segment({1, 1, 1, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(invalid.add_segment({1, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(!invalid.remove_node(1));
    CHECK(invalid.remove_segment(1));
    CHECK(invalid.remove_node(1));
    CHECK(invalid.validate());
}

void road_editing_tests() {
    using metroplex::transport::RoadCubicBezier;
    using metroplex::transport::RoadDirectionality;
    using metroplex::transport::RoadGrade;
    using metroplex::transport::RoadGeometryPoint;
    using metroplex::transport::RoadNetwork;
    using metroplex::transport::RoadNetworkSource;
    using metroplex::transport::RoadNetworkCompileWorkspace;
    using metroplex::transport::RoadSourceEditTransaction;
    using metroplex::transport::RoadPlacementRequest;
    using metroplex::transport::RoadProfile;
    using metroplex::transport::place_curve_road;
    using metroplex::transport::place_polyline_road;
    using metroplex::transport::place_road;
    using metroplex::transport::place_straight_road;
    using metroplex::transport::merge_segments;
    using metroplex::transport::remove_segment_edit;
    using metroplex::transport::split_segment;

    RoadNetworkSource straight;
    const auto placed = place_straight_road(straight, {0.0, 0.0}, {10.0, 0.0}, RoadProfile::Arterial,
        RoadDirectionality::OneWay);
    CHECK(placed.success);
    CHECK(straight.validate());
    CHECK(straight.nodes().size() == 2);
    CHECK(straight.segments().size() == 1);
    const auto straight_network = RoadNetwork::compile(straight);
    CHECK(straight_network.edges().size() == 1);
    CHECK(straight_network.edges()[0].length == 10.0);
    CHECK(straight.segments()[0].profile == RoadProfile::Arterial);
    CHECK(straight.segments()[0].directionality == RoadDirectionality::OneWay);

    RoadNetworkSource node_snap_source;
    CHECK(place_straight_road(node_snap_source, {0.0, 0.0}, {10.0, 0.0}).success);
    const auto node_snap = place_straight_road(node_snap_source, {10.1, 0.0}, {15.0, 0.0});
    CHECK(node_snap.success);
    CHECK(node_snap.snap_node != 0);
    CHECK(node_snap_source.nodes().size() == 3);

    RoadNetworkSource segment_snap_source;
    CHECK(place_straight_road(segment_snap_source, {0.0, 0.0}, {10.0, 0.0}).success);
    const auto segment_snap = place_straight_road(segment_snap_source, {5.0, 0.1}, {5.0, 5.0});
    CHECK(segment_snap.success);
    CHECK(segment_snap.snap_segment != 0);
    CHECK(segment_snap_source.segments().size() == 3);
    CHECK(segment_snap_source.validate());

    RoadNetworkSource elevated_split_source;
    CHECK(elevated_split_source.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(elevated_split_source.add_node({2U, {10.0, 0.0}, {}}));
    metroplex::transport::RoadSourceSegment elevated_split{1U, 1U, 2U};
    elevated_split.elevation_mode = metroplex::transport::RoadElevationMode::Fixed;
    elevated_split.fixed_elevation = 2.0;
    elevated_split.fixed_elevation_end = 12.0;
    elevated_split.linear_vertical_profile = true;
    CHECK(elevated_split_source.add_segment(elevated_split));
    const auto elevated_split_result = split_segment(elevated_split_source, 1U, {5.0, 0.0});
    CHECK(elevated_split_result.success && elevated_split_result.created_segments.size() == 2U);
    const auto* elevated_first = elevated_split_source.find_segment(
        elevated_split_result.created_segments.front());
    const auto* elevated_second = elevated_split_source.find_segment(
        elevated_split_result.created_segments.back());
    CHECK(elevated_first != nullptr && elevated_second != nullptr);
    CHECK(std::abs(elevated_first->fixed_elevation_end - 7.0) < 1.0e-9);
    CHECK(std::abs(elevated_second->fixed_elevation - 7.0) < 1.0e-9);

    RoadNetworkSource polyline;
    const std::vector<metroplex::transport::RoadWorldPosition> points{{0.0, 0.0}, {3.0, 4.0}, {6.0, 4.0}};
    const auto polyline_result = place_polyline_road(polyline, points, RoadProfile::Local, RoadDirectionality::TwoWay);
    CHECK(polyline_result.success);
    CHECK(polyline.segments().size() == 1);
    CHECK(RoadNetwork::compile(polyline).edges()[0].length == 8.0);

    RoadNetworkSource curve_source;
    const RoadCubicBezier curve{{0.0, 0.0}, {2.0, 4.0}, {8.0, 4.0}, {10.0, 0.0}};
    const auto curve_result = place_curve_road(curve_source, curve);
    CHECK(curve_result.success);
    CHECK(curve_source.segments().size() == 1);
    CHECK(curve_source.segments()[0].curve.has_value());
    CHECK(RoadNetwork::compile(curve_source).edges()[0].length > 10.0);

    RoadNetworkSource junction;
    CHECK(place_straight_road(junction, {0.0, 0.0}, {10.0, 0.0}).success);
    const auto crossing = place_straight_road(junction, {5.0, -5.0}, {5.0, 5.0});
    CHECK(crossing.success);
    CHECK(crossing.intersection_count == 1);
    CHECK(junction.nodes().size() == 5);
    CHECK(junction.segments().size() == 4);
    CHECK(junction.node_degree(3) == 4 || junction.node_degree(4) == 4 || junction.node_degree(5) == 4);
    CHECK(junction.validate());

    CHECK(RoadNetwork::compile(junction).edges().size() == 8);

    RoadNetworkSource multi;
    CHECK(place_straight_road(multi, {0.0, 0.0}, {10.0, 0.0}).success);
    CHECK(place_straight_road(multi, {0.0, 10.0}, {10.0, 10.0}).success);
    RoadPlacementRequest vertical{};
    vertical.points = {{5.0, -5.0}, {5.0, 15.0}};
    const auto multi_result = place_road(multi, vertical);
    CHECK(multi_result.success);
    CHECK(multi_result.intersection_count == 2);
    CHECK(multi.validate());
    CHECK(multi.segments().size() == 7);

    RoadNetworkSource separated;
    CHECK(place_straight_road(separated, {0.0, 0.0}, {10.0, 0.0}).success);
    RoadPlacementRequest overpass{};
    overpass.points = {{5.0, -5.0}, {5.0, 5.0}};
    overpass.grade = RoadGrade::GradeSeparated;
    const auto overpass_result = place_road(separated, overpass);
    CHECK(overpass_result.success);
    CHECK(overpass_result.intersection_count == 0);
    CHECK(separated.segments().size() == 2);
    CHECK(separated.node_degree(3) != 4);
    CHECK(separated.validate());

    RoadNetworkSource disconnected_crossing;
    CHECK(place_straight_road(disconnected_crossing, {0.0, 0.0}, {10.0, 0.0}).success);
    RoadPlacementRequest disconnected_vertical{};
    disconnected_vertical.points = {{5.0, -5.0}, {5.0, 5.0}};
    disconnected_vertical.connect_at_grade_intersections = false;
    const auto disconnected_result = place_road(disconnected_crossing, disconnected_vertical);
    CHECK(disconnected_result.success);
    CHECK(disconnected_result.intersection_count == 0);
    CHECK(disconnected_crossing.nodes().size() == 4);
    CHECK(disconnected_crossing.segments().size() == 2);

    auto connected_network = RoadNetwork::compile(junction);
    metroplex::transport::ChunkAccessMapping connected_mapping{};
    connected_mapping.access_nodes = {0, 4};
    const std::vector<metroplex::transport::PassengerODFlow> route_demand{{0, 1, 10.0, 0.0}};
    metroplex::transport::AggregateNetworkAssignment connected_assignment;
    connected_assignment.assign(connected_network, connected_mapping, route_demand, {});
    CHECK(connected_assignment.metrics().routed_passenger_pairs == 1);
    auto disconnected_network = RoadNetwork::compile(separated);
    metroplex::transport::ChunkAccessMapping disconnected_mapping{};
    disconnected_mapping.access_nodes = {0, 3};
    metroplex::transport::AggregateNetworkAssignment disconnected_assignment;
    disconnected_assignment.assign(disconnected_network, disconnected_mapping, route_demand, {});
    CHECK(disconnected_assignment.metrics().unrouted_passenger_pairs == 1);
    CHECK(remove_segment_edit(separated, overpass_result.created_segments.front()).success);
    const auto connected_after_edit = place_straight_road(separated, {5.0, -5.0}, {5.0, 5.0});
    CHECK(connected_after_edit.success);
    auto rebuilt_connected_network = RoadNetwork::compile(separated);
    metroplex::transport::ChunkAccessMapping rebuilt_mapping{};
    rebuilt_mapping.access_nodes = {0, 4};
    metroplex::transport::AggregateNetworkAssignment rebuilt_assignment;
    rebuilt_assignment.assign(rebuilt_connected_network, rebuilt_mapping, route_demand, {});
    CHECK(rebuilt_assignment.metrics().routed_passenger_pairs == 1);

    metroplex::transport::AggregateCongestionAssignment geometry_congestion;
    geometry_congestion.assign(connected_network, connected_mapping, route_demand, {});
    CHECK(geometry_congestion.validate_invariants(connected_network));
    CHECK(geometry_congestion.metrics().routed_passenger_volume == 10.0);
    bool mapped_segment_flow = false;
    for (const auto& segment : junction.segments()) {
        mapped_segment_flow = mapped_segment_flow || connected_network.segment_statistics(segment.id).combined_flow > 0.0;
    }
    CHECK(mapped_segment_flow);

    RoadNetworkSource curve_crossing;
    CHECK(place_straight_road(curve_crossing, {-1.0, 2.0}, {11.0, 2.0}).success);
    const RoadCubicBezier crossing_curve{{0.0, 0.0}, {2.0, 4.0}, {8.0, 4.0}, {10.0, 0.0}};
    const auto curve_crossing_result = place_curve_road(curve_crossing, crossing_curve);
    CHECK(curve_crossing_result.success);
    CHECK(curve_crossing_result.intersection_count == 2);
    CHECK(curve_crossing.validate());

    RoadNetworkSource overlap;
    CHECK(place_straight_road(overlap, {0.0, 0.0}, {10.0, 0.0}).success);
    const auto before_overlap = overlap.state_hash();
    CHECK(!place_straight_road(overlap, {5.0, 0.0}, {15.0, 0.0}).success);
    CHECK(overlap.state_hash() == before_overlap);

    RoadNetworkSource split_source;
    const auto original = place_straight_road(split_source, {0.0, 0.0}, {10.0, 0.0}, RoadProfile::Arterial,
        RoadDirectionality::OneWay);
    CHECK(original.success);
    const auto old_id = original.created_segments.front();
    const auto split = split_segment(split_source, old_id, {4.0, 0.0});
    CHECK(split.success);
    CHECK(split_source.segments().size() == 2);
    CHECK(split_source.find_segment(old_id) == nullptr);
    CHECK(split_source.validate());
    for (const auto& segment : split_source.segments()) {
        CHECK(segment.profile == RoadProfile::Arterial);
        CHECK(segment.directionality == RoadDirectionality::OneWay);
    }
    CHECK(split_source.update_segment_profile(split.created_segments.front(), RoadProfile::HighCapacity));
    CHECK(split_source.update_segment_directionality(split.created_segments.back(), RoadDirectionality::TwoWay));
    CHECK(RoadNetwork::compile(split_source).edges().size() == 3);

    RoadNetworkSource removable;
    const auto removable_result = place_straight_road(removable, {0.0, 0.0}, {10.0, 0.0});
    CHECK(removable_result.success);
    const auto removed_edit = remove_segment_edit(removable, removable_result.created_segments.front());
    CHECK(removed_edit.success);
    CHECK(removed_edit.spatial_entries_removed > 0U);
    CHECK(removable.nodes().empty());
    CHECK(removable.segments().empty());

    RoadNetworkSource merge_source;
    CHECK(merge_source.add_node({1, {0.0, 0.0}, {}}));
    CHECK(merge_source.add_node({2, {5.0, 0.0}, {}}));
    CHECK(merge_source.add_node({3, {10.0, 0.0}, {}}));
    CHECK(merge_source.add_segment({10, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(merge_source.add_segment({20, 2, 3, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    const auto merged = merge_segments(merge_source, 10, 20);
    CHECK(merged.success);
    CHECK(merge_source.segments().size() == 1);
    CHECK(merge_source.find_node(2) == nullptr);
    CHECK(RoadNetwork::compile(merge_source).edges()[0].length == 10.0);

    RoadNetworkSource reversed_merge_source;
    CHECK(reversed_merge_source.add_node({1, {0.0, 0.0}, {}}));
    CHECK(reversed_merge_source.add_node({2, {5.0, 1.0}, {}}));
    CHECK(reversed_merge_source.add_node({3, {10.0, 0.0}, {}}));
    CHECK(reversed_merge_source.add_segment({10, 2, 1, RoadProfile::Local, RoadDirectionality::TwoWay,
        128.0, 1.0, {{2.5, 0.5}}}));
    CHECK(reversed_merge_source.add_segment({20, 3, 2, RoadProfile::Local, RoadDirectionality::TwoWay,
        128.0, 1.0, {{7.5, 0.5}}}));
    CHECK(merge_segments(reversed_merge_source, 10, 20).success);
    CHECK(reversed_merge_source.validate());
    CHECK(std::abs(RoadNetwork::compile(reversed_merge_source).edges()[0].length -
        (4.0 * std::hypot(2.5, 0.5))) < 1.0e-9);

    RoadNetworkSource deterministic_a;
    RoadNetworkSource deterministic_b;
    const auto edit_a = place_straight_road(deterministic_a, {0.0, 0.0}, {10.0, 0.0});
    const auto edit_b = place_straight_road(deterministic_b, {0.0, 0.0}, {10.0, 0.0});
    CHECK(edit_a.success && edit_b.success);
    CHECK(deterministic_a.state_hash() == deterministic_b.state_hash());
    metroplex::transport::RoadNetworkCompileMetrics compile_metrics{};
    const auto compiled_a = RoadNetwork::compile(deterministic_a, &compile_metrics);
    const auto compiled_b = RoadNetwork::compile(deterministic_b);
    CHECK(compiled_a.state_hash() == compiled_b.state_hash());
    CHECK(compile_metrics.total_ms >= compile_metrics.directed_edge_generation_ms);
    RoadNetworkCompileWorkspace compile_workspace;
    const auto trusted_a = RoadNetwork::compile_trusted(deterministic_b, nullptr, &compile_workspace);
    const auto trusted_b = RoadNetwork::compile_trusted(deterministic_b, nullptr, &compile_workspace);
    CHECK(trusted_a.state_hash() == compiled_b.state_hash());
    CHECK(trusted_b.state_hash() == compiled_b.state_hash());

    RoadNetworkSource transaction_source = deterministic_b;
    const auto transaction_hash = transaction_source.state_hash();
    const auto transaction_next_node = transaction_source.next_node_id();
    const auto transaction_next_segment = transaction_source.next_segment_id();
    {
        RoadSourceEditTransaction transaction(transaction_source);
        CHECK(transaction_source.remove_segment(transaction_source.segments().front().id));
        CHECK(transaction_source.add_node({transaction_source.next_node_id(), {25.0, 25.0}, {}}));
        CHECK(transaction.validate_local());
    }
    CHECK(transaction_source.state_hash() == transaction_hash);
    CHECK(transaction_source.next_node_id() == transaction_next_node);
    CHECK(transaction_source.next_segment_id() == transaction_next_segment);
    CHECK(transaction_source.validate());
    CHECK(transaction_source.validate_spatial_index());
    {
        RoadSourceEditTransaction transaction(transaction_source);
        CHECK(transaction_source.update_segment_capacity(transaction_source.segments().front().id, 321.0));
        CHECK(transaction.validate_local());
        CHECK(transaction.metrics().journal_entries == 1U);
        transaction.commit();
    }
    CHECK(transaction_source.segments().front().capacity == 321.0);
    const auto stale_routing = RoadNetwork::compile_trusted(transaction_source);
    CHECK(place_straight_road(transaction_source, {30.0, 0.0}, {40.0, 0.0}).success);
    CHECK(transaction_source.topology_version() > stale_routing.revision());
    const auto current_routing = RoadNetwork::compile_trusted(transaction_source, nullptr, &compile_workspace);
    CHECK(current_routing.revision() == transaction_source.topology_version());
    metroplex::transport::RoadRoutingRebuildDebounce debounce;
    debounce.notify_edit();
    CHECK(!debounce.advance_frame());
    debounce.notify_edit();
    CHECK(!debounce.advance_frame());
    CHECK(!debounce.advance_frame());
    CHECK(debounce.advance_frame());
    CHECK(!debounce.pending());
    deterministic_a.reset_spatial_update_metrics();
    const auto local_remove = deterministic_a.segments().front().id;
    CHECK(deterministic_a.remove_segment(local_remove));
    CHECK(deterministic_a.spatial_update_metrics().entries_removed > 0U);
    CHECK(deterministic_a.validate_spatial_index());
    RoadPlacementRequest invalid{};
    invalid.points = {{0.0, 0.0}, {std::numeric_limits<double>::quiet_NaN(), 1.0}};
    const auto invalid_result = place_road(deterministic_a, invalid);
    CHECK(!invalid_result.success);
    CHECK(deterministic_a.validate());
    CHECK(!place_straight_road(deterministic_a, {0.0, 0.0}, {0.01, 0.01}).success);
    CHECK(!place_straight_road(deterministic_a, {0.0, 0.0},
        {std::numeric_limits<double>::infinity(), 1.0}).success);
    RoadPlacementRequest duplicate{};
    duplicate.points = {{0.0, 0.0}, {1.0, 1.0}, {1.0, 1.0}, {2.0, 2.0}};
    CHECK(!place_road(deterministic_a, duplicate).success);
    const RoadCubicBezier invalid_curve{{0.0, 0.0}, {1.0, 1.0},
        {std::numeric_limits<double>::quiet_NaN(), 2.0}, {3.0, 0.0}};
    CHECK(!place_curve_road(deterministic_a, invalid_curve).success);

    RoadNetworkSource large_coordinates;
    CHECK(place_straight_road(large_coordinates, {1.0e9, -1.0e9}, {1.0e9 + 10.0, -1.0e9}).success);
    CHECK(large_coordinates.validate());
    CHECK(std::abs(RoadNetwork::compile(large_coordinates).edges()[0].length - 10.0) < 1.0e-9);

    RoadNetworkSource fuzz;
    std::uint64_t fuzz_state = 0x5EED1234ULL;
    const auto next_random = [&fuzz_state]() {
        fuzz_state ^= fuzz_state >> 12U;
        fuzz_state ^= fuzz_state << 25U;
        fuzz_state ^= fuzz_state >> 27U;
        return fuzz_state * 0x2545F4914F6CDD1DULL;
    };
    for (std::uint32_t iteration = 0; iteration < 10'000; ++iteration) {
        if (iteration != 0U && iteration % 50U == 0U) {
            CHECK(fuzz.validate());
            CHECK(fuzz.validate_spatial_index());
            CHECK(RoadNetwork::compile(fuzz).nodes().size() == fuzz.nodes().size());
            fuzz = RoadNetworkSource{};
        }
        const auto x = static_cast<double>(next_random() % 10'000U) * 0.01;
        const auto y = static_cast<double>(next_random() % 10'000U) * 0.01;
        const auto dx = 0.5 + static_cast<double>(next_random() % 500U) * 0.01;
        const auto dy = -2.5 + static_cast<double>(next_random() % 500U) * 0.01;
        RoadPlacementRequest request{};
        request.points = {{x, y}, {x + dx, y + dy}};
        (void)place_road(fuzz, request);
        if (iteration % 10U == 0U) {
            CHECK(fuzz.validate());
            CHECK(fuzz.validate_spatial_index());
        }
    }
    CHECK(fuzz.validate());
    CHECK(fuzz.validate_spatial_index());
    CHECK(RoadNetwork::compile(fuzz).nodes().size() == fuzz.nodes().size());
}

void road_render_and_interactive_edit_tests() {
    using namespace metroplex;
    using namespace transport;
    auto source = RoadNetworkSource::make_irregular_fixture();
    graphics::RoadRenderCache cache;
    cache.mark_all_dirty(source);
    const auto& metrics = cache.rebuild(source);
    CHECK(metrics.segments == source.segments().size());
    CHECK(metrics.draw_calls == 1U);
    CHECK(metrics.vertices > 0U);
    CHECK(metrics.indices > 0U);
    CHECK(metrics.upload_bytes == metrics.vertices * sizeof(graphics::RoadRenderVertex) + metrics.indices * sizeof(std::uint32_t));
    const auto hierarchy_segments = std::accumulate(metrics.hierarchy_segments.begin(),
        metrics.hierarchy_segments.end(), std::size_t{0});
    CHECK(hierarchy_segments > 0U && hierarchy_segments <= metrics.segments);
    const auto hierarchy_vertices = std::accumulate(metrics.hierarchy_vertices.begin(),
        metrics.hierarchy_vertices.end(), std::size_t{0});
    CHECK(hierarchy_vertices > 0U && hierarchy_vertices <= metrics.vertices);
    for (const auto& vertex : cache.mesh().vertices) {
        CHECK(std::isfinite(vertex.position[0]));
        CHECK(std::isfinite(vertex.position[1]));
        CHECK(std::isfinite(vertex.position[2]));
    }
    for (const auto index : cache.mesh().indices) CHECK(index < cache.mesh().vertices.size());
    CHECK(graphics::road_visual_width(RoadProfile::HighCapacity) > graphics::road_visual_width(RoadProfile::Local));
    const graphics::RoadCamera camera{5.0, 5.0, 10.0};
    const auto center = camera.screen_to_world(500.0, 500.0, 1000U, 1000U);
    CHECK(std::abs(center.x - 5.0) < 1.0e-9);
    CHECK(std::abs(center.y - 5.0) < 1.0e-9);
    CHECK(graphics::pick_road_segment(source, {2.0, 0.5}, 1.0).has_value());
    graphics::RoadRenderPageCache page_cache(4.0);
    page_cache.mark_all_dirty(source);
    const auto page_full = page_cache.rebuild_geometry(source);
    CHECK(page_full.pages > 1U);
    CHECK(page_full.draw_calls == page_full.pages);
    CHECK(page_full.vertices == metrics.vertices);
    CHECK(page_full.indices == metrics.indices);
    CHECK(page_full.used_bytes == metrics.upload_bytes);
    page_cache.mark_modified(source.segments().front().id);
    const auto page_dirty = page_cache.rebuild_geometry(source);
    // Short-link pedestrian clipping also invalidates the next junction's
    // arms. This remains a local edit and must not rebuild the whole fixture.
    CHECK(page_dirty.dirty_segments >= 1U && page_dirty.dirty_segments < source.segments().size());
    CHECK(page_dirty.rebuilt_pages >= 1U && page_dirty.rebuilt_pages <= 5U);
    CHECK(page_dirty.geometry_upload_bytes < page_full.geometry_upload_bytes);
    CHECK(page_cache.set_traffic_visible(true));
    std::vector<RoadSegmentTrafficStats> traffic_stats;
    for (const auto& segment : source.segments()) traffic_stats.push_back({.segment_id = segment.id, .combined_vc = 1.25});
    const auto traffic_update = page_cache.update_traffic(traffic_stats);
    CHECK(traffic_update.changed_traffic_segments == source.segments().size());
    CHECK(traffic_update.dirty_traffic_pages >= 1U && traffic_update.dirty_traffic_pages <= page_full.pages);
    CHECK(traffic_update.traffic_upload_bytes > 0U);
    CHECK(traffic_update.traffic_upload_bytes < page_full.geometry_upload_bytes);
    const auto unchanged_traffic = page_cache.update_traffic(traffic_stats);
    CHECK(unchanged_traffic.changed_traffic_segments == 0U);
    CHECK(unchanged_traffic.dirty_traffic_pages == 0U);
    CHECK(unchanged_traffic.traffic_upload_bytes == 0U);
    const auto invalidated_id = source.segments().front().id;
    const std::array<RoadSegmentId, 1> invalidated{invalidated_id};
    const auto invalidated_traffic = page_cache.invalidate_traffic(invalidated);
    CHECK(invalidated_traffic.changed_traffic_segments == 1U);
    CHECK(invalidated_traffic.dirty_traffic_pages == 1U);
    page_cache.mark_modified(invalidated_id);
    page_cache.rebuild_geometry(source);
    bool found_invalidated = false;
    for (const auto* page : page_cache.pages()) {
        CHECK(page->traffic_values.size() == page->mesh.vertices.size());
        if (std::find(page->traffic_values.begin(), page->traffic_values.end(), std::uint8_t{0U}) != page->traffic_values.end()) {
            found_invalidated = true;
        }
    }
    CHECK(found_invalidated);
    CHECK(page_cache.set_traffic_visible(false));
    CHECK(!page_cache.set_traffic_visible(false));
    for (const auto* page : page_cache.pages())
        CHECK(std::find(page->traffic_values.begin(), page->traffic_values.end(),
            std::uint8_t{4U}) == page->traffic_values.end());
    page_cache.set_selected(source.segments().front().id);
    CHECK(std::any_of(page_cache.pages().begin(), page_cache.pages().end(),
        [](const auto* page) {
            return std::find(page->traffic_values.begin(),
                page->traffic_values.end(), std::uint8_t{255U}) !=
                page->traffic_values.end();
        }));
    page_cache.set_selected({});
    CHECK(page_cache.set_traffic_visible(true));
    CHECK(std::any_of(page_cache.pages().begin(), page_cache.pages().end(),
        [](const auto* page) {
            return std::find(page->traffic_values.begin(),
                page->traffic_values.end(), std::uint8_t{4U}) !=
                page->traffic_values.end();
        }));

    RoadPlacementTool tool;
    // This geometry regression predates assist guides; disable the new default
    // angle/grid assists so it continues checking the exact unsnapped Bezier.
    tool.toggle_angle_snap();
    tool.toggle_grid_snap();
    const auto topology_before_preview = source.topology_version();
    tool.begin({20.0, 20.0});
    CHECK(tool.start_position().has_value());
    CHECK(tool.start_position()->x == 20.0 && tool.start_position()->y == 20.0);
    tool.move({30.0, 22.0});
    CHECK(tool.preview_request().points.size() == 2U);
    CHECK(source.topology_version() == topology_before_preview);
    tool.toggle_mode();
    const auto tangent_click = tool.commit(source, {26.0, 20.0});
    CHECK(!tangent_click.network_dirty);
    CHECK(tool.curve_tangent_locked());
    tool.move({30.0, 26.0});
    const auto curve_preview = tool.preview_request();
    CHECK(curve_preview.curve.has_value());
    if (curve_preview.curve.has_value()) {
        CHECK(std::abs(curve_preview.curve->p1.x - 24.0) < 1.0e-12);
        CHECK(std::abs(curve_preview.curve->p1.y - 20.0) < 1.0e-12);
        CHECK(std::abs(curve_preview.curve->p2.x - 27.3333333333333) < 1.0e-10);
        CHECK(std::abs(curve_preview.curve->p2.y - 22.0) < 1.0e-12);
    }
    const auto commit = tool.commit(source, {30.0, 26.0});
    CHECK(commit.network_dirty);
    CHECK(commit.edit.success);
    CHECK(source.topology_version() != topology_before_preview);

    RoadNetworkSource corridor;
    CHECK(corridor.add_node({1, {0.0, 0.0}, {}}));
    CHECK(corridor.add_node({2, {5.0, 0.0}, {}}));
    CHECK(corridor.add_node({3, {10.0, 0.0}, {}}));
    CHECK(corridor.add_segment({1, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 35.0, 1.0, {}}));
    CHECK(corridor.add_segment({2, 2, 3, RoadProfile::Local, RoadDirectionality::TwoWay, 35.0, 1.0, {}}));
    ChunkAccessMapping mapping{{0U, 2U}, 1U};
    const PassengerODFlow demand{0U, 1U, 300.0, 0.0};
    CongestionConfig config{};
    config.max_iterations = 8U;
    AggregateCongestionAssignment before(config);
    auto initial_network = RoadNetwork::compile(corridor);
    before.assign(initial_network, mapping, std::span<const PassengerODFlow>(&demand, 1U), {});
    const auto initial_edges = initial_network.edges().size();
    const auto initial_max_vc = before.metrics().max_volume_capacity;
    const std::array<RoadWorldPosition, 3> alternate{{{0.0, 0.0}, {5.0, 4.0}, {10.0, 0.0}}};
    const auto alternate_edit = place_polyline_road(corridor, alternate, RoadProfile::HighCapacity, RoadDirectionality::TwoWay);
    CHECK(alternate_edit.success);
    auto rebuilt = RoadNetwork::compile(corridor);
    AggregateCongestionAssignment after(config);
    after.assign(rebuilt, mapping, std::span<const PassengerODFlow>(&demand, 1U), {});
    const auto all_stats = rebuilt.all_segment_statistics();
    CHECK(all_stats.size() == corridor.segments().size());
    CHECK(rebuilt.edges().size() > initial_edges);
    CHECK(after.metrics().max_volume_capacity < initial_max_vc);
    double alternate_flow = 0.0;
    for (const auto id : alternate_edit.created_segments) alternate_flow += rebuilt.segment_statistics(id).combined_flow;
    CHECK(alternate_flow > 0.0);
}

void road_earthwork_render_tests() {
    using namespace metroplex;
    using namespace transport;

    terrain::TerrainConfig config{};
    config.resolution = 33U;
    config.sample_spacing = 1.0;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    terrain::TerrainHeightfield flat(config);
    flat.update_residency(20.0, 0.0, 2U);
    const auto terrain_state_before_render = flat.state_hash();

    RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(roads.add_node({2U, {40.0, 0.0}, {}}));
    RoadSourceSegment segment{1U, 1U, 2U, RoadProfile::Local};
    segment.elevation_mode = RoadElevationMode::Fixed;
    segment.fixed_elevation = 0.65;
    CHECK(roads.add_segment(segment));

    const auto fill = graphics::build_road_segment_mesh(roads,
        *roads.find_segment(1U), nullptr, &flat, nullptr,
        graphics::CorridorRenderLod::Near);
    CHECK(fill.fill_slope_sections > 0U);
    CHECK(fill.cut_slope_sections == 0U);
    CHECK(fill.structural_values.size() == fill.vertices.size());
    CHECK(std::any_of(fill.vertices.begin(), fill.vertices.end(), [](const auto& vertex) {
        return ((vertex.road_flags >> graphics::road_render_element_shift) & 0xffU) ==
            graphics::road_render_exposed_earth_element;
    }));

    segment.fixed_elevation = -0.45;
    CHECK(roads.remove_segment(1U));
    CHECK(roads.add_segment(segment));
    const auto cut = graphics::build_road_segment_mesh(roads,
        *roads.find_segment(1U), nullptr, &flat, nullptr,
        graphics::CorridorRenderLod::Near);
    CHECK(cut.cut_slope_sections > 0U);
    CHECK(cut.fill_slope_sections == 0U);
    CHECK(cut.drainage_sections > 0U);
    CHECK(std::any_of(cut.vertices.begin(), cut.vertices.end(), [](const auto& vertex) {
        return ((vertex.road_flags >> graphics::road_render_element_shift) & 0xffU) ==
            graphics::road_render_drainage_element;
    }));
    for (const auto& vertex : cut.vertices) {
        CHECK(std::isfinite(vertex.position[0]));
        CHECK(std::isfinite(vertex.position[1]));
        CHECK(std::isfinite(vertex.position[2]));
    }
    for (const auto index : cut.indices) CHECK(index < cut.vertices.size());

    const auto medium = graphics::build_road_segment_mesh(roads,
        *roads.find_segment(1U), nullptr, &flat, nullptr,
        graphics::CorridorRenderLod::Medium);
    CHECK(medium.cut_slope_sections > 0U);
    CHECK(medium.drainage_sections == 0U);
    const auto far_mesh = graphics::build_road_segment_mesh(roads,
        *roads.find_segment(1U), nullptr, &flat, nullptr,
        graphics::CorridorRenderLod::Far);
    CHECK(far_mesh.cut_slope_sections == 0U);
    CHECK(far_mesh.fill_slope_sections == 0U);
    CHECK(far_mesh.retaining_wall_sections == 0U);
    CHECK(far_mesh.drainage_sections == 0U);

    graphics::RoadRenderPageCache page_cache(64.0);
    page_cache.set_terrain(&flat);
    page_cache.mark_all_dirty(roads);
    const auto& metrics = page_cache.rebuild_geometry(roads);
    CHECK(metrics.cut_slope_sections == cut.cut_slope_sections);
    CHECK(metrics.drainage_sections == cut.drainage_sections);
    CHECK(flat.state_hash() == terrain_state_before_render);
}

void construction_ux_regression_tests() {
    using namespace metroplex;
    using namespace transport;

    RoadNetworkSource roads;
    CHECK(place_straight_road(roads, {0.0, 0.0}, {10.0, 0.0}).success);
    const auto topology_before = roads.topology_version();
    const auto road_state_before = roads.state_hash();
    RoadPlacementRequest request{};
    request.points = {{0.1, 0.1}, {5.0, 5.0}};
    const auto preview = evaluate_road_preview(roads, request);
    CHECK(preview.valid);
    CHECK(preview.edit.snap_node != 0U || preview.edit.snap_segment != 0U);
    CHECK(!preview.edit.snapped_points.empty());
    CHECK(!preview.edit.intersection_points.empty() || preview.edit.intersection_count == 0U);
    CHECK(roads.topology_version() == topology_before);
    CHECK(roads.state_hash() == road_state_before);
    CHECK(preview.edit.copied_source_bytes == 0U);

    terrain::TerrainConfig slope_config{};
    slope_config.fixture = terrain::TerrainFixture::Flat;
    slope_config.water_level = -100.0;
    slope_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield slope_terrain(slope_config);
    slope_terrain.update_residency(40.0, 0.0, 2U);
    RoadPlacementRequest short_ramp{};
    short_ramp.points = {{0.0, 0.0}, {20.0, 0.0}};
    short_ramp.grade = RoadGrade::GradeSeparated;
    short_ramp.elevation_mode = RoadElevationMode::Fixed;
    short_ramp.fixed_elevation = -0.18;
    short_ramp.fixed_elevation_end = 5.82;
    short_ramp.linear_vertical_profile = true;
    const auto rejected_ramp = evaluate_road_preview({}, short_ramp, &slope_terrain);
    CHECK(!rejected_ramp.valid && rejected_ramp.reason == "SlopeTooSteep");
    auto long_ramp = short_ramp;
    long_ramp.points.back().x = 100.0;
    const auto accepted_ramp = evaluate_road_preview({}, long_ramp, &slope_terrain);
    CHECK(accepted_ramp.valid);

    auto cities_style_ramp = short_ramp;
    cities_style_ramp.fixed_elevation_end = 9.82;
    for (const auto profile : {RoadProfile::Local, RoadProfile::Collector,
            RoadProfile::Arterial, RoadProfile::HighCapacity}) {
        cities_style_ramp.profile = profile;
        cities_style_ramp.points.back().x = 49.5;
        const auto too_steep = evaluate_road_preview(
            {}, cities_style_ramp, &slope_terrain);
        CHECK(!too_steep.valid && too_steep.reason == "SlopeTooSteep");
        cities_style_ramp.points.back().x = 50.5;
        const auto cities_style = evaluate_road_preview(
            {}, cities_style_ramp, &slope_terrain);
        CHECK(cities_style.valid);
        CHECK(std::abs(cities_style.maximum_grade - 10.0 / 50.5) < 1.0e-9);
    }

    RoadPlacementTool tool;
    CHECK(tool.snap_settings().guideline);
    CHECK(tool.snap_settings().grid);
    tool.begin({0.0, 0.0});
    tool.move({2.2, 1.1});
    tool.toggle_angle_snap();
    tool.toggle_length_snap();
    tool.toggle_grid_snap();
    CHECK(tool.preview_request().points.size() == 2U);
    CHECK(!tool.snap_settings().guideline);
    tool.toggle_node_snap();
    CHECK(!tool.preview_request().snap_to_nodes && tool.preview_request().snap_to_segments);
    tool.toggle_snapping();
    CHECK(!tool.preview_request().snap_to_nodes && !tool.preview_request().snap_to_segments);
    tool.toggle_snapping();
    tool.toggle_orthogonal_snap();
    tool.move({3.0, 1.0});
    CHECK(std::abs(tool.preview_request().points.back().y) < 1.0e-12);
    tool.toggle_mode();
    tool.toggle_mode();
    CHECK(tool.mode() == RoadToolMode::Freeform);
    tool.toggle_parallel();
    CHECK(tool.parallel_request().points.size() == 2U);

    RoadPlacementRequest grid_template{};
    grid_template.profile = RoadProfile::Collector;
    const auto regular_grid = build_road_grid({0.0, 0.0}, {96.0, 0.0},
        {70.0, 64.0}, grid_template);
    CHECK(regular_grid.valid);
    CHECK(regular_grid.width == 96.0 && regular_grid.depth == 64.0);
    CHECK(regular_grid.width_lines == 3U && regular_grid.depth_lines == 3U);
    CHECK(regular_grid.roads.size() == 6U);
    CHECK(regular_grid.roads.front().points.front().x == 0.0);
    CHECK(regular_grid.roads.front().points.back().x == 96.0);
    CHECK(regular_grid.roads.back().points.front().x == 96.0);
    CHECK(regular_grid.roads.back().points.back().y == 64.0);
    const auto remainder_grid = build_road_grid({0.0, 0.0}, {70.0, 0.0},
        {20.0, -50.0}, grid_template);
    CHECK(remainder_grid.valid && remainder_grid.roads.size() == 6U);
    CHECK(remainder_grid.depth_corner.y == -50.0);
    CHECK(remainder_grid.roads[2U].points.front().y == -50.0);

    RoadPlacementTool grid_tool;
    grid_tool.set_mode(RoadToolMode::Grid);
    CHECK(!grid_tool.accept_click({0.0, 0.0}));
    CHECK(!grid_tool.accept_click({64.0, 0.0}));
    CHECK(grid_tool.grid_width_locked());
    grid_tool.move({20.0, 64.0});
    CHECK(grid_tool.grid_layout().valid);
    CHECK(grid_tool.grid_layout().roads.size() == 6U);
    CHECK(grid_tool.cancel_step());
    CHECK(grid_tool.placing() && !grid_tool.grid_width_locked());
    CHECK(grid_tool.cancel_step());
    CHECK(!grid_tool.placing());

    RoadPlacementTool committed_grid_tool;
    committed_grid_tool.set_mode(RoadToolMode::Grid);
    committed_grid_tool.set_grid_spacing(32.0);
    CHECK(committed_grid_tool.grid_spacing() == 32.0);
    RoadNetworkSource committed_grid;
    CHECK(!committed_grid_tool.commit(committed_grid, {0.0, 0.0}).network_dirty);
    CHECK(!committed_grid_tool.commit(committed_grid, {64.0, 0.0}).network_dirty);
    const auto grid_commit = committed_grid_tool.commit(committed_grid, {20.0, 64.0});
    CHECK(grid_commit.network_dirty && grid_commit.edit.success);
    CHECK(committed_grid.validate());
    CHECK(committed_grid.nodes().size() == 9U);
    CHECK(committed_grid.segments().size() == 12U);

    RoadPlacementTool magnetic_tool;
    magnetic_tool.begin({0.0, 0.0});
    magnetic_tool.move({4.6, 1.3});
    magnetic_tool.set_magnetic_target(RoadWorldPosition{5.0, 2.0});
    const auto magnetic_preview = magnetic_tool.preview_request();
    CHECK(magnetic_preview.points.size() == 2U);
    CHECK(magnetic_preview.points.back().x == 5.0 && magnetic_preview.points.back().y == 2.0);

    RoadSnapSolver snap_solver;
    const auto centerline_snap = snap_solver.solve(roads, {5.0, 0.24},
        RoadWorldPosition{5.0, 5.0}, RoadSnapSettings{}, 3.0);
    CHECK(centerline_snap.has_value());
    CHECK(centerline_snap->kind == RoadSnapKind::Centerline);
    CHECK(std::abs(centerline_snap->position.y) < 1.0e-12);
    snap_solver.reset();
    const auto node_snap = snap_solver.solve(roads, {0.12, 0.10},
        RoadWorldPosition{-4.0, -4.0}, RoadSnapSettings{}, 3.0);
    CHECK(node_snap.has_value() && node_snap->kind == RoadSnapKind::Node);
    CHECK(node_snap->node_id != 0U);
    snap_solver.reset();
    const auto continuation_snap = snap_solver.solve(roads, {13.2, 0.18},
        RoadWorldPosition{11.0, 4.0}, RoadSnapSettings{}, 4.0);
    CHECK(continuation_snap.has_value());
    CHECK(continuation_snap->kind == RoadSnapKind::Continuation);
    CHECK(std::abs(continuation_snap->position.y) < 1.0e-12);

    land_use::ZoningPlacementTool zoning_tool;
    zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
    zoning_tool.set_mode(land_use::ZoningToolMode::Marquee);
    const auto local_half_width = road_corridor_type(RoadProfile::Local).total_width * 0.5;
    zoning_tool.begin(0.5, local_half_width + 0.5);
    zoning_tool.set_grid_cells(land_use::build_roadside_zoning_grid(roads, 1.0, 0.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 8.0, .maximum_cells = 512U}));
    zoning_tool.move(2.5, local_half_width + 1.5);
    const auto zoning_preview = zoning_tool.preview();
    CHECK(zoning_preview.active && zoning_preview.valid);
    CHECK(zoning_preview.cells.size() >= 2U);
    const auto zoning_finished = zoning_tool.finish();
    CHECK(!zoning_tool.active() && zoning_finished.cells.size() == zoning_preview.cells.size());

    const auto roadside_cells = land_use::build_roadside_zoning_grid(roads, 5.0, 0.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 8.0, .maximum_cells = 512U});
    CHECK(!roadside_cells.empty());
    if (!roadside_cells.empty()) {
        const std::array occupied_footprints{roadside_cells.front()};
        const auto available_cells = land_use::exclude_zoning_footprints(
            roadside_cells, occupied_footprints);
        CHECK(available_cells.size() < roadside_cells.size());
        CHECK(std::none_of(available_cells.begin(), available_cells.end(),
            [&](const auto& cell) {
                return land_use::zoning_rectangles_overlap(
                    cell, occupied_footprints.front());
            }));
    }
    const auto complete_roadside_cells = land_use::build_complete_roadside_zoning_grid(roads,
        {.cell_size = 1.0, .frontage_depth = 10.0, .maximum_cells = 4'096U});
    CHECK(complete_roadside_cells.size() > roadside_cells.size());
    const auto repeated_complete_cells = land_use::build_complete_roadside_zoning_grid(roads,
        {.cell_size = 1.0, .frontage_depth = 10.0, .maximum_cells = 4'096U});
    CHECK(repeated_complete_cells.size() == complete_roadside_cells.size());
    CHECK(repeated_complete_cells.front().minimum_x == complete_roadside_cells.front().minimum_x);
    CHECK(repeated_complete_cells.back().maximum_z == complete_roadside_cells.back().maximum_z);
    for (const auto& cell : roadside_cells) {
        CHECK(std::abs((cell.maximum_x - cell.minimum_x) - 1.0) < 1.0e-9);
        CHECK(std::abs((cell.maximum_z - cell.minimum_z) - 1.0) < 1.0e-9);
        const auto center_x = (cell.minimum_x + cell.maximum_x) * 0.5;
        const auto center_z = (cell.minimum_z + cell.maximum_z) * 0.5;
        if (center_x >= 0.0 && center_x <= 10.0) {
            CHECK(std::abs(center_z) >= local_half_width + 0.5 - 1.0e-6);
        }
        CHECK(std::abs(center_z) <= local_half_width + 3.5 + 1.0e-6);
    }

    RoadNetworkSource phased_frontage;
    CHECK(phased_frontage.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(phased_frontage.add_node({2U, {10.3, 0.0}, {}}));
    CHECK(phased_frontage.add_node({3U, {20.7, 0.0}, {}}));
    CHECK(phased_frontage.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    CHECK(phased_frontage.add_segment({2U, 2U, 3U, RoadProfile::Local}));
    const auto phased_cells = land_use::build_complete_roadside_zoning_grid(phased_frontage,
        {.cell_size = 1.0, .frontage_depth = 1.0, .maximum_cells = 512U});
    CHECK(!phased_cells.empty());
    for (const auto& cell : phased_cells) {
        const auto center = land_use::zoning_rect_center(cell);
        CHECK(std::abs(std::abs(std::remainder(center.x, 1.0)) - 0.5) < 1.0e-6);
    }

    RoadNetworkSource highway;
    CHECK(highway.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(highway.add_node({2U, {10.0, 0.0}, {}}));
    CHECK(highway.add_segment({1U, 1U, 2U, RoadProfile::HighCapacity}));
    CHECK(land_use::build_roadside_zoning_grid(highway, 5.0, 0.0).empty());

    RoadNetworkSource diagonal;
    CHECK(diagonal.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(diagonal.add_node({2U, {10.0, 10.0}, {}}));
    CHECK(diagonal.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    const auto diagonal_cells = land_use::build_roadside_zoning_grid(diagonal, 5.0, 5.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 10.0, .maximum_cells = 512U});
    CHECK(!diagonal_cells.empty());
    for (const auto& cell : diagonal_cells) {
        CHECK(std::abs(cell.rotation - 3.14159265358979323846 * 0.25) < 1.0e-6);
        const auto center = land_use::zoning_rect_center(cell);
        CHECK(land_use::zoning_rect_contains(cell, center.x, center.z));
        const auto corners = land_use::zoning_rect_corners(cell);
        CHECK(std::abs(std::hypot(corners[1].x - corners[0].x, corners[1].z - corners[0].z) - 1.0) < 1.0e-9);
    }
    land_use::ZoningPlacementTool diagonal_marquee;
    diagonal_marquee.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
    diagonal_marquee.set_mode(land_use::ZoningToolMode::Marquee);
    const auto marquee_start = land_use::zoning_rect_center(diagonal_cells[diagonal_cells.size() / 2U]);
    diagonal_marquee.begin(marquee_start.x, marquee_start.z);
    diagonal_marquee.set_grid_cells(diagonal_cells);
    diagonal_marquee.move(marquee_start.x + 3.0, marquee_start.z + 3.0);
    const auto diagonal_marquee_preview = diagonal_marquee.preview();
    CHECK(diagonal_marquee_preview.valid && !diagonal_marquee_preview.cells.empty());
    CHECK(std::abs(diagonal_marquee_preview.area.rotation - 3.14159265358979323846 * 0.25) < 1.0e-6);

    RoadNetworkSource t_junction;
    CHECK(t_junction.add_node({1U, {-8.0, 0.0}, {}}));
    CHECK(t_junction.add_node({2U, {0.0, 0.0}, {}}));
    CHECK(t_junction.add_node({3U, {8.0, 0.0}, {}}));
    CHECK(t_junction.add_node({4U, {0.0, 8.0}, {}}));
    CHECK(t_junction.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    CHECK(t_junction.add_segment({2U, 2U, 3U, RoadProfile::Local}));
    CHECK(t_junction.add_segment({3U, 2U, 4U, RoadProfile::Local}));
    const auto junction_cells = land_use::build_roadside_zoning_grid(t_junction, 0.0, 0.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 12.0, .maximum_cells = 2'048U});
    CHECK(!junction_cells.empty());
    // Original SAT oracle: preserve touching and rotated-rectangle semantics.
    const auto sat_reference=[](const land_use::ZoningRect& a,const land_use::ZoningRect& b) {
        const auto ac=land_use::zoning_rect_corners(a), bc=land_use::zoning_rect_corners(b);
        const std::array<land_use::ZoningPoint,4> axes{{{std::cos(a.rotation),std::sin(a.rotation)},
            {-std::sin(a.rotation),std::cos(a.rotation)},{std::cos(b.rotation),std::sin(b.rotation)},
            {-std::sin(b.rotation),std::cos(b.rotation)}}};
        for (auto axis : axes) {
            double amin=std::numeric_limits<double>::infinity(),amax=-amin,bmin=amin,bmax=-amin;
            for(auto p:ac) { auto v=p.x*axis.x+p.z*axis.z; amin=std::min(amin,v); amax=std::max(amax,v); }
            for(auto p:bc) { auto v=p.x*axis.x+p.z*axis.z; bmin=std::min(bmin,v); bmax=std::max(bmax,v); }
            if(std::min(amax,bmax)-std::max(amin,bmin)<=1e-5) return false;
        }
        return true;
    };
    for (int i=0;i<5000;++i) {
        const double x=(i%43)-21.0,z=(i%37)-18.0,angle=(i%9)*.17;
        const land_use::ZoningRect a{x,z,x+1,z+1,angle};
        const land_use::ZoningRect b{x+(i%7)*.25,z-.01,x+1+(i%7)*.25,z+.99,i%2?angle:(i%5)*.31};
        CHECK(land_use::zoning_rectangles_overlap(a,b)==sat_reference(a,b));
        const std::array cells{a}; const std::array excluded{b};
        CHECK(land_use::exclude_zoning_footprints(cells,excluded).empty()==sat_reference(a,b));
    }

    for (const auto* network : {&roads, &diagonal, &t_junction}) {
        for (double center : {-32.0, 0.0, 32.0}) {
            land_use::RoadsideZoningGridConfig config;
            config.query_radius=48; config.maximum_cells=4096;
            const auto indexed=land_use::build_roadside_zoning_grid(*network, center, center, config);
            config.spatial_road_index=false;
            const auto reference=land_use::build_roadside_zoning_grid(*network, center, center, config);
            CHECK(indexed.size()==reference.size());
            for (std::size_t i=0; i<std::min(indexed.size(),reference.size()); ++i) {
                CHECK(indexed[i].minimum_x==reference[i].minimum_x && indexed[i].maximum_x==reference[i].maximum_x &&
                    indexed[i].minimum_z==reference[i].minimum_z && indexed[i].maximum_z==reference[i].maximum_z &&
                    indexed[i].rotation==reference[i].rotation);
            }
        }
    }

    for (const auto& cell : junction_cells) {
        const auto bounds = land_use::zoning_rect_bounds(cell);
        const auto enters_horizontal_road = bounds.maximum_x > -8.0 && bounds.minimum_x < 8.0 &&
            bounds.maximum_z > -local_half_width + 1.0e-6 &&
            bounds.minimum_z < local_half_width - 1.0e-6;
        const auto enters_vertical_road = bounds.maximum_z > 0.0 && bounds.minimum_z < 8.0 &&
            bounds.maximum_x > -local_half_width + 1.0e-6 &&
            bounds.minimum_x < local_half_width - 1.0e-6;
        CHECK(!enters_horizontal_road);
        CHECK(!enters_vertical_road);
    }
    for (std::size_t left = 0U; left < junction_cells.size(); ++left) {
        const auto left_bounds = land_use::zoning_rect_bounds(junction_cells[left]);
        for (std::size_t right = left + 1U; right < junction_cells.size(); ++right) {
            const auto right_bounds = land_use::zoning_rect_bounds(junction_cells[right]);
            const auto overlap_x = std::min(left_bounds.maximum_x, right_bounds.maximum_x) -
                std::max(left_bounds.minimum_x, right_bounds.minimum_x);
            const auto overlap_z = std::min(left_bounds.maximum_z, right_bounds.maximum_z) -
                std::max(left_bounds.minimum_z, right_bounds.minimum_z);
            CHECK(overlap_x <= 1.0e-5 || overlap_z <= 1.0e-5);
        }
    }

    CHECK(t_junction.add_node({5U, {0.0, -8.0}, {}}));
    CHECK(t_junction.add_segment({4U, 5U, 2U, RoadProfile::Local}));
    const auto cross_cells = land_use::build_roadside_zoning_grid(t_junction, 0.0, 0.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 12.0, .maximum_cells = 2'048U});
    CHECK(!cross_cells.empty());
    for (const auto& cell : cross_cells) {
        const auto bounds = land_use::zoning_rect_bounds(cell);
        const auto enters_horizontal_road = bounds.maximum_x > -8.0 && bounds.minimum_x < 8.0 &&
            bounds.maximum_z > -local_half_width + 1.0e-6 &&
            bounds.minimum_z < local_half_width - 1.0e-6;
        const auto enters_vertical_road = bounds.maximum_z > -8.0 && bounds.minimum_z < 8.0 &&
            bounds.maximum_x > -local_half_width + 1.0e-6 &&
            bounds.minimum_x < local_half_width - 1.0e-6;
        CHECK(!enters_horizontal_road);
        CHECK(!enters_vertical_road);
    }
    for (std::size_t left = 0U; left < cross_cells.size(); ++left) {
        const auto left_bounds = land_use::zoning_rect_bounds(cross_cells[left]);
        for (std::size_t right = left + 1U; right < cross_cells.size(); ++right) {
            const auto right_bounds = land_use::zoning_rect_bounds(cross_cells[right]);
            const auto overlap_x = std::min(left_bounds.maximum_x, right_bounds.maximum_x) -
                std::max(left_bounds.minimum_x, right_bounds.minimum_x);
            const auto overlap_z = std::min(left_bounds.maximum_z, right_bounds.maximum_z) -
                std::max(left_bounds.minimum_z, right_bounds.minimum_z);
            CHECK(overlap_x <= 1.0e-5 || overlap_z <= 1.0e-5);
        }
    }

    // A single manually-drawn polyline can turn a corner. Its own two
    // frontages must not both claim the same ground inside that corner.
    RoadNetworkSource bent_frontage;
    CHECK(bent_frontage.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(bent_frontage.add_node({2U, {30.0, 30.0}, {}}));
    RoadSourceSegment bent_segment{1U, 1U, 2U, RoadProfile::Local};
    // geometry holds interior samples; segment_centerline adds both nodes.
    bent_segment.geometry = {{30.0, 0.0}};
    CHECK(bent_frontage.add_segment(bent_segment));
    const auto bent_cells = land_use::build_complete_roadside_zoning_grid(bent_frontage,
        {.cell_size = 1.0, .frontage_depth = 10.0, .maximum_cells = 4'096U});
    CHECK(!bent_cells.empty());
    for (std::size_t left = 0U; left < bent_cells.size(); ++left) {
        const auto left_bounds = land_use::zoning_rect_bounds(bent_cells[left]);
        for (std::size_t right = left + 1U; right < bent_cells.size(); ++right) {
            const auto right_bounds = land_use::zoning_rect_bounds(bent_cells[right]);
            const auto overlap_x = std::min(left_bounds.maximum_x, right_bounds.maximum_x) -
                std::max(left_bounds.minimum_x, right_bounds.minimum_x);
            const auto overlap_z = std::min(left_bounds.maximum_z, right_bounds.maximum_z) -
                std::max(left_bounds.minimum_z, right_bounds.minimum_z);
            CHECK(overlap_x <= 1.0e-5 || overlap_z <= 1.0e-5);
        }
    }
    land_use::RoadsideZoningGridCache frontage_cache;
    land_use::RoadsideZoningGridConfig cached_grid_config{
        .cell_size = 1.0, .frontage_depth = 10.0, .query_radius = 48.0, .maximum_cells = 4'096U};
    const auto& cached_grid = frontage_cache.update(bent_frontage, 15.0, 15.0, cached_grid_config);
    CHECK(!cached_grid.empty());
    const auto* cached_grid_storage = cached_grid.data();
    auto cache_revision = frontage_cache.revision();
    for (int step = 0; step < 40; ++step) {
        const auto& moved_grid = frontage_cache.update(bent_frontage,
            15.0 + static_cast<double>(step) * 0.1, 15.0, cached_grid_config);
        CHECK(frontage_cache.revision() == cache_revision);
        CHECK(moved_grid.data() == cached_grid_storage);
    }
    cached_grid_config.frontage_depth = 4.0;
    (void)frontage_cache.update(bent_frontage, 15.0, 15.0, cached_grid_config);
    CHECK(frontage_cache.revision() == ++cache_revision);
    CHECK(bent_frontage.update_segment_profile(1U, RoadProfile::Collector));
    (void)frontage_cache.update(bent_frontage, 15.0, 15.0, cached_grid_config);
    CHECK(frontage_cache.revision() == ++cache_revision);
    frontage_cache.invalidate();
    (void)frontage_cache.update(bent_frontage, 15.0, 15.0, cached_grid_config);
    CHECK(frontage_cache.revision() == ++cache_revision);

    // Rendering uses the camera rectangle plus overscan, not a circle around
    // the pointer. Its far screen corners therefore retain full-size cells.
    RoadNetworkSource camera_frontage;
    CHECK(camera_frontage.add_node({1U, {-180.0, 22.0}, {}}));
    CHECK(camera_frontage.add_node({2U, {180.0, 22.0}, {}}));
    CHECK(camera_frontage.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    land_use::RoadsideZoningGridCache camera_cache;
    land_use::RoadsideZoningGridConfig camera_config{
        .cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 32.0,
        .query_half_width = 125.0, .query_half_depth = 30.0,
        .refresh_distance = 10.0, .maximum_cells = 8'192U};
    const auto& camera_cells = camera_cache.update(camera_frontage, 0.0, 0.0, camera_config);
    CHECK(!camera_cells.empty());
    CHECK(std::any_of(camera_cells.begin(), camera_cells.end(), [](const auto& cell) {
        const auto center = land_use::zoning_rect_center(cell);
        return center.x > 115.0 && center.z > 20.0;
    }));
    CHECK(std::none_of(camera_cells.begin(), camera_cells.end(), [](const auto& cell) {
        return std::abs(land_use::zoning_rect_center(cell).x) > 125.01;
    }));
    const auto* camera_storage = camera_cells.data();
    const auto camera_revision = camera_cache.revision();
    const auto& buffered_camera_cells = camera_cache.update(camera_frontage, 9.5, 0.0, camera_config);
    CHECK(camera_cache.revision() == camera_revision);
    CHECK(buffered_camera_cells.data() == camera_storage);
    (void)camera_cache.update(camera_frontage, 10.0, 0.0, camera_config);
    CHECK(camera_cache.revision() == camera_revision + 1U);

    land_use::AsyncRoadsideZoningGridCache async_camera_cache;
    const auto& first_async_cells = async_camera_cache.update(
        camera_frontage, 0.0, 0.0, camera_config);
    CHECK(first_async_cells.empty());
    CHECK(!async_camera_cache.ready());
    for (int attempt = 0; attempt < 5'000 && !async_camera_cache.ready(); ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
        (void)async_camera_cache.update(camera_frontage, 0.0, 0.0, camera_config);
    }
    CHECK(async_camera_cache.ready());
    const auto async_reference = land_use::build_roadside_zoning_grid(camera_frontage,
        async_camera_cache.active_center_x(), async_camera_cache.active_center_z(), camera_config);
    const auto& ready_async_cells = async_camera_cache.update(
        camera_frontage, 0.0, 0.0, camera_config);
    CHECK(ready_async_cells.size() == async_reference.size());
    CHECK(ready_async_cells.empty() || std::memcmp(ready_async_cells.data(),
        async_reference.data(), ready_async_cells.size() *
            sizeof(land_use::ZoningRect)) == 0);
    const auto async_revision = async_camera_cache.revision();
    const auto* async_storage = ready_async_cells.data();
    const auto& same_region_cells = async_camera_cache.update(
        camera_frontage, 1.0, 1.0, camera_config);
    CHECK(async_camera_cache.ready());
    CHECK(async_camera_cache.revision() == async_revision);
    CHECK(same_region_cells.data() == async_storage);
    (void)async_camera_cache.update(camera_frontage, 21.0, 0.0, camera_config);
    CHECK(!async_camera_cache.ready());
    CHECK(async_camera_cache.pending());
    for (int attempt = 0; attempt < 5'000 && !async_camera_cache.ready(); ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
        (void)async_camera_cache.update(camera_frontage, 21.0, 0.0, camera_config);
    }
    CHECK(async_camera_cache.ready());
    CHECK(async_camera_cache.cached_regions() == 2U);
    const auto second_region_revision = async_camera_cache.revision();
    (void)async_camera_cache.update(camera_frontage, 0.0, 0.0, camera_config);
    CHECK(async_camera_cache.ready());
    CHECK(!async_camera_cache.pending());
    CHECK(async_camera_cache.revision() == second_region_revision + 1U);
    CHECK(async_camera_cache.cached_regions() == 2U);
    async_camera_cache.invalidate();
    CHECK(!async_camera_cache.ready());
    CHECK(async_camera_cache.cached_regions() == 0U);

    const std::vector<land_use::ZoningRect> disconnected_cells{
        {0.0, 0.0, 1.0, 1.0}, {1.0, 0.0, 2.0, 1.0}, {2.0, 0.0, 3.0, 1.0},
        {6.0, 0.0, 7.0, 1.0}, {7.0, 0.0, 8.0, 1.0}};
    land_use::ZoningPlacementTool fill_tool;
    fill_tool.set_mode(land_use::ZoningToolMode::Fill);
    fill_tool.begin(0.5, 0.5);
    fill_tool.set_grid_cells(disconnected_cells);
    const auto fill_preview = fill_tool.preview();
    CHECK(fill_preview.valid);
    CHECK(fill_preview.cells.size() == 3U);
    fill_tool.hover(1.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 3U);
    fill_tool.hover(6.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 2U);
    fill_tool.hover(4.5, 0.5);
    CHECK(!fill_tool.preview().valid);
    fill_tool.hover(0.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 3U);
    fill_tool.set_grid_cells({{3.0, 0.0, 4.0, 1.0}, {4.0, 0.0, 5.0, 1.0}, {5.0, 0.0, 6.0, 1.0}});
    CHECK(fill_tool.preview().cells.size() == 8U);
    const std::vector<land_use::ZoningDesignation> fill_zones{
        {1U, {1.0, 0.0, 3.0, 1.0}, land_use::ZoningDesignationType::Residential},
        {2U, {3.0, 0.0, 4.0, 1.0}, land_use::ZoningDesignationType::Commercial}};
    fill_tool.set_existing_zones(fill_zones);
    fill_tool.hover(0.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 1U);
    fill_tool.hover(1.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 2U);
    fill_tool.hover(3.5, 0.5);
    CHECK(fill_tool.preview().cells.size() == 1U);

    RoadNetworkSource long_frontage;
    CHECK(long_frontage.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(long_frontage.add_node({2U, {120.0, 0.0}, {}}));
    CHECK(long_frontage.add_segment({1U, 1U, 2U, RoadProfile::Local}));
    const auto complete_long_cells = land_use::build_complete_roadside_zoning_grid(long_frontage,
        {.cell_size = 1.0, .frontage_depth = 4.0, .maximum_cells = 4'096U});
    land_use::ZoningPlacementTool long_fill_tool;
    long_fill_tool.set_mode(land_use::ZoningToolMode::Fill);
    long_fill_tool.begin(0.5, local_half_width + 0.5);
    long_fill_tool.set_grid_cells(complete_long_cells);
    const auto long_fill = long_fill_tool.preview();
    CHECK(long_fill.valid);
    CHECK(long_fill.cells.size() >= 400U);
    CHECK(std::any_of(long_fill.cells.begin(), long_fill.cells.end(), [](const auto& cell) {
        return land_use::zoning_rect_center(cell).x > 100.0;
    }));

    const std::vector<land_use::ZoningRect> bent_stroke_cells{
        {0.0, 0.0, 1.0, 1.0}, {1.0, 0.0, 2.0, 1.0}, {2.0, 0.0, 3.0, 1.0},
        {2.0, 1.0, 3.0, 2.0}, {2.0, 2.0, 3.0, 3.0}};
    land_use::ZoningPlacementTool brush_tool;
    brush_tool.set_mode(land_use::ZoningToolMode::Brush);
    brush_tool.begin(0.5, 0.5);
    brush_tool.set_grid_cells(bent_stroke_cells);
    brush_tool.move(2.5, 0.5);
    brush_tool.move(2.5, 2.5);
    const auto brush_preview = brush_tool.preview();
    CHECK(brush_preview.valid);
    CHECK(brush_preview.cells.size() == bent_stroke_cells.size());

    placement::PlacementRequest facility{};
    facility.x = 5.0; facility.z = 1.0; facility.service_coverage = 0.85;
    const auto facility_preview = placement::solve(facility, roads);
    CHECK(facility_preview.valid);
    CHECK(facility_preview.road_connected);
    CHECK(facility_preview.coverage > 0.0);
    placement::PlacementRequest large_facility{};
    large_facility.x = 5.0; large_facility.z = 12.0;
    large_facility.width = 20.0; large_facility.depth = 20.0;
    large_facility.road_connection_radius = 2.5;
    const auto large_preview = placement::solve(large_facility, roads);
    CHECK(large_preview.valid && large_preview.road_distance == 0.0);

    placement::PlacementRequest snapped_facility{};
    snapped_facility.x = 5.0; snapped_facility.z = 0.0;
    snapped_facility.width = 40.0; snapped_facility.depth = 34.0;
    snapped_facility.road_connection_radius = 3.0;
    snapped_facility.road_setback = 0.5;
    snapped_facility.snap_to_road = true;
    const auto snapped_preview = placement::solve(snapped_facility, roads);
    CHECK(snapped_preview.valid && snapped_preview.snapped_to_road);
    CHECK(std::abs(snapped_preview.footprint.x - 5.0) < 1.0e-9);
    CHECK(std::abs(snapped_preview.footprint.z - (17.0 + local_half_width + 0.5)) < 1.0e-9);
    CHECK(std::abs(snapped_preview.road_distance - 0.5) < 1.0e-9);

    auto unsnapped_facility = snapped_facility;
    unsnapped_facility.z = 70.0;
    unsnapped_facility.snap_to_road = false;
    const auto unsnapped_preview = placement::solve(unsnapped_facility, roads);
    CHECK(!unsnapped_preview.valid && !unsnapped_preview.snapped_to_road &&
        unsnapped_preview.failure == placement::PlacementFailure::NotConnected);

    const std::array<placement::PlacementObstacle, 1> separated_rectangle{{
        {28.0, snapped_preview.footprint.z, 4.0, 4.0, 0.0}}};
    const auto clear_large_preview = placement::solve(snapped_facility, roads, separated_rectangle);
    CHECK(clear_large_preview.valid);
    const std::array<placement::PlacementObstacle, 1> overlapping_rectangle{{
        {20.0, snapped_preview.footprint.z, 4.0, 4.0, 0.0}}};
    const auto blocked_large_preview = placement::solve(snapped_facility, roads, overlapping_rectangle);
    CHECK(!blocked_large_preview.valid && blocked_large_preview.failure == placement::PlacementFailure::Collision);
    const std::array<placement::PlacementObstacle, 1> anarchy_overlap{{
        {unsnapped_facility.x, unsnapped_facility.z, 4.0, 4.0, 0.0}}};
    const auto anarchy_large_preview = placement::solve(unsnapped_facility, roads,
        anarchy_overlap, placement::PlacementRules{false, false});
    CHECK(anarchy_large_preview.valid);
    CHECK(!anarchy_large_preview.road_connected);
    CHECK(anarchy_large_preview.failure == placement::PlacementFailure::None);

    RoadNetworkSource diagonal_road;
    CHECK(place_straight_road(diagonal_road, {0.0, 0.0}, {20.0, 20.0}).success);
    placement::PlacementRequest independent_snaps{};
    independent_snaps.x = 10.0; independent_snaps.z = 10.0;
    independent_snaps.width = 8.0; independent_snaps.depth = 4.0;
    independent_snaps.road_connection_radius = 3.0;
    independent_snaps.snap_to_road = true;
    independent_snaps.align_to_road = true;
    const auto both_snaps = placement::solve(independent_snaps, diagonal_road);
    CHECK(both_snaps.valid && both_snaps.snapped_to_road && both_snaps.aligned_to_road);
    CHECK(std::abs(both_snaps.aligned_rotation - 3.14159265358979323846 * 0.25) < 1.0e-9);
    CHECK(std::hypot(both_snaps.footprint.x - 10.0, both_snaps.footprint.z - 10.0) > 1.0);

    independent_snaps.align_to_road = false;
    const auto position_only = placement::solve(independent_snaps, diagonal_road);
    CHECK(position_only.valid && position_only.snapped_to_road && !position_only.aligned_to_road);
    CHECK(std::abs(position_only.aligned_rotation) < 1.0e-9);
    CHECK(std::hypot(position_only.footprint.x - 10.0, position_only.footprint.z - 10.0) > 1.0);

    independent_snaps.snap_to_road = false;
    independent_snaps.align_to_road = true;
    const auto angle_only = placement::solve(independent_snaps, diagonal_road);
    CHECK(angle_only.valid && !angle_only.snapped_to_road && angle_only.aligned_to_road);
    CHECK(std::abs(angle_only.footprint.x - 10.0) < 1.0e-9 &&
        std::abs(angle_only.footprint.z - 10.0) < 1.0e-9);
    CHECK(std::abs(angle_only.aligned_rotation - 3.14159265358979323846 * 0.25) < 1.0e-9);

    independent_snaps.align_to_road = false;
    const auto neither_snap = placement::solve(independent_snaps, diagonal_road);
    CHECK(neither_snap.valid && !neither_snap.snapped_to_road && !neither_snap.aligned_to_road);
    CHECK(std::abs(neither_snap.footprint.x - 10.0) < 1.0e-9 &&
        std::abs(neither_snap.footprint.z - 10.0) < 1.0e-9 &&
        std::abs(neither_snap.aligned_rotation) < 1.0e-9);

    const std::array<placement::PlacementObstacle, 1> collision{{{5.0, 1.0, 1.0, 1.0, 0.0}}};
    const auto blocked = placement::solve(facility, roads, collision);
    CHECK(!blocked.valid && blocked.failure == placement::PlacementFailure::Collision);
}

void world_visual_correctness_contract_tests() {
    using namespace metroplex;
    using namespace transport;

    const auto expected_road_offset = [](std::uint32_t flags, double corridor_width) {
        if ((flags & graphics::RoadRenderLaneMarking) != 0U) {
            return graphics::road_surface_render_offset + graphics::road_lane_marking_render_offset;
        }
        if ((flags & graphics::RoadRenderElementBoundary) != 0U) {
            return graphics::road_surface_render_offset + graphics::road_element_boundary_render_offset;
        }
        if ((flags & graphics::RoadRenderCorridorBand) != 0U) {
            const auto element = static_cast<corridor::CorridorElementType>(
                (flags >> graphics::road_render_element_shift) & 0xffU);
            switch (element) {
            case corridor::CorridorElementType::Sidewalk:
                return graphics::road_surface_render_offset +
                    graphics::road_sidewalk_render_height(corridor_width);
            case corridor::CorridorElementType::Median:
            case corridor::CorridorElementType::Platform:
                return graphics::road_surface_render_offset + graphics::road_median_render_offset;
            case corridor::CorridorElementType::Separator:
                return graphics::road_surface_render_offset + graphics::road_separator_render_offset;
            case corridor::CorridorElementType::Shoulder:
                return graphics::road_surface_render_offset + graphics::road_shoulder_render_offset;
            default: break;
            }
        }
        return (flags & graphics::RoadRenderJunction) != 0U ?
            graphics::road_junction_render_offset : graphics::road_surface_render_offset;
    };
    const auto road_furniture = [](std::uint32_t flags) {
        return (flags & (graphics::RoadRenderGuardrail | graphics::RoadRenderPedestrianFence |
            graphics::RoadRenderStreetLight | graphics::RoadRenderLampHead |
            graphics::RoadRenderTrafficSignal | graphics::RoadRenderRoadsideProp)) != 0U;
    };

    terrain::TerrainConfig flat_config{};
    flat_config.fixture = terrain::TerrainFixture::Flat;
    flat_config.water_level = -100.0;
    flat_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield flat(flat_config);
    flat.update_residency(0.0, 0.0, 2U);

    RoadNetworkSource junction;
    CHECK(junction.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(junction.add_node({2U, {-12.0, 0.0}, {}}));
    CHECK(junction.add_node({3U, {12.0, 0.0}, {}}));
    CHECK(junction.add_node({4U, {0.0, 12.0}, {}}));
    CHECK(junction.add_node({5U, {0.0, -12.0}, {}}));
    CHECK(junction.add_segment({1U, 2U, 1U, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(junction.add_segment({2U, 1U, 3U, RoadProfile::Collector, RoadDirectionality::TwoWay, 224.0, 1.0, {}}));
    CHECK(junction.add_segment({3U, 4U, 1U, RoadProfile::Arterial, RoadDirectionality::TwoWay, 384.0, 1.0, {}}));
    CHECK(junction.add_segment({4U, 1U, 5U, RoadProfile::HighCapacity, RoadDirectionality::TwoWay, 768.0, 1.0, {}}));
    CHECK(junction.validate());

    std::size_t center_junction_vertices = 0U;
    std::array<bool, 5> profiles{};
    for (const auto& segment : junction.segments()) {
        const auto corridor_width = road_corridor_type(segment.profile).total_width;
        const auto mesh = graphics::build_road_segment_mesh(junction, segment, nullptr, &flat);
        CHECK(!mesh.indices.empty());
        CHECK(mesh.structural_values.size() == mesh.vertices.size());
        for (const auto& vertex : mesh.vertices) {
            CHECK(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) && std::isfinite(vertex.position[2]));
            CHECK(std::isfinite(vertex.road_coordinates[0]) && std::isfinite(vertex.road_coordinates[1]));
            if (vertex.road_profile == 0U) continue;
            CHECK(vertex.road_profile < profiles.size());
            profiles[vertex.road_profile] = true;
            if (road_furniture(vertex.road_flags)) continue;
            const auto terrain_height = static_cast<double>(flat.sample_render_height(vertex.position[0], vertex.position[2]));
            const auto expected_offset = expected_road_offset(vertex.road_flags, corridor_width);
            const auto actual_offset = static_cast<double>(vertex.position[1]) - terrain_height;
            if ((vertex.road_flags & graphics::RoadRenderCurbFace) != 0U) {
                CHECK(std::abs(actual_offset - expected_offset) < 1.0e-5 ||
                    std::abs(actual_offset - graphics::road_surface_render_offset - 0.004) < 1.0e-5);
            } else {
                CHECK(std::abs(actual_offset - expected_offset) < 1.0e-5);
            }
            if ((vertex.road_flags & graphics::RoadRenderJunction) != 0U) ++center_junction_vertices;
        }
        CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(), std::uint8_t{20U}) == mesh.structural_values.end());
        CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(), std::uint8_t{21U}) == mesh.structural_values.end());
    }
    CHECK(profiles[graphics::road_visual_profile_code(RoadProfile::Local)]);
    CHECK(profiles[graphics::road_visual_profile_code(RoadProfile::Collector)]);
    CHECK(profiles[graphics::road_visual_profile_code(RoadProfile::Arterial)]);
    CHECK(profiles[graphics::road_visual_profile_code(RoadProfile::HighCapacity)]);
    CHECK(center_junction_vertices == 0U);
    graphics::RoadRenderCache junction_cache;
    junction_cache.set_terrain(&flat);
    junction_cache.mark_all_dirty(junction);
    const auto junction_metrics = junction_cache.rebuild(junction);
    CHECK(junction_metrics.junctions == 1U);
    CHECK(std::count_if(junction_cache.mesh().vertices.begin(), junction_cache.mesh().vertices.end(),
        [](const auto& vertex) { return (vertex.road_flags & graphics::RoadRenderJunction) != 0U; }) >= 3);
    graphics::RoadRenderPageCache junction_page_cache(4.0);
    junction_page_cache.set_terrain(&flat);
    junction_page_cache.mark_all_dirty(junction);
    const auto& junction_page_metrics = junction_page_cache.rebuild_geometry(junction);
    CHECK(junction_page_metrics.junctions == 1U);
    std::size_t paged_junctions = 0U;
    std::size_t paged_junction_vertices = 0U;
    for (const auto* page : junction_page_cache.pages()) {
        paged_junctions += page->junction_count;
        paged_junction_vertices += std::count_if(page->mesh.vertices.begin(), page->mesh.vertices.end(),
            [](const auto& vertex) { return (vertex.road_flags & graphics::RoadRenderJunction) != 0U; });
    }
    CHECK(paged_junctions == 1U);
    CHECK(paged_junction_vertices >= 3U);

    terrain::TerrainConfig rolling_config{};
    rolling_config.fixture = terrain::TerrainFixture::Rolling;
    rolling_config.amplitude = 18.0;
    rolling_config.sample_spacing = 0.5;
    rolling_config.water_level = -100.0;
    terrain::TerrainHeightfield rolling(rolling_config);
    rolling.update_residency(48.0, 36.0, 5U);
    RoadNetworkSource slope;
    CHECK(slope.add_node({1U, {20.0, 20.0}, {}}));
    CHECK(slope.add_node({2U, {76.0, 52.0}, {}}));
    CHECK(slope.add_segment({1U, 1U, 2U, RoadProfile::Arterial, RoadDirectionality::TwoWay, 384.0, 1.0, {}}));
    const auto slope_mesh = graphics::build_road_segment_mesh(slope, slope.segments().front(), nullptr, &rolling);
    CHECK(slope_mesh.fence_sections > 0U);
    CHECK(slope_mesh.streetlight_count > 0U);
    for (const auto& vertex : slope_mesh.vertices) {
        if (vertex.road_profile == 0U) continue;
        if (road_furniture(vertex.road_flags)) continue;
        const double terrain_height = rolling.sample_render_height(vertex.position[0], vertex.position[2]);
        const double expected_offset = expected_road_offset(vertex.road_flags,
            road_corridor_type(RoadProfile::Arterial).total_width);
        const auto actual_offset = static_cast<double>(vertex.position[1]) - terrain_height;
        if ((vertex.road_flags & graphics::RoadRenderCurbFace) != 0U) {
            CHECK(std::abs(actual_offset - expected_offset) < 2.0e-4 ||
                std::abs(actual_offset - graphics::road_surface_render_offset - 0.004) < 2.0e-4);
        } else {
            CHECK(std::abs(actual_offset - expected_offset) < 2.0e-4);
        }
    }

    const auto grounding = graphics::sample_building_grounding(&rolling, 54.0, 44.0, 0.37, 20.0, 14.0);
    CHECK(grounding.valid);
    CHECK(grounding.placement_height >= grounding.maximum_height + 0.019F);
    CHECK(grounding.foundation_depth >= grounding.maximum_height - grounding.minimum_height + 0.17F);
    CHECK(grounding.placement_height - grounding.foundation_depth <= grounding.minimum_height - 0.12F);
    CHECK(grounding.footprint_slope >= 0.0);

    auto assets = graphics::BuildingAssetCatalog::make_procedural_residential();
    graphics::BuildingVisualPage page{};
    page.resident = true;
    page.minimum_x = 0.0; page.minimum_z = 0.0; page.maximum_x = 128.0; page.maximum_z = 128.0;
    graphics::BuildingInstance building{};
    building.stable_id = 1U; building.asset_id = assets.archetypes().front().id;
    building.position_x = 54.0F; building.position_y = grounding.placement_height; building.position_z = 44.0F;
    building.foundation_depth = grounding.foundation_depth;
    page.instances.push_back(building);
    const std::array<graphics::BuildingVisualPage, 1> pages{page};
    const auto update = graphics::build_static_instance_update(pages, assets);
    CHECK(update.batches.size() == 1U);
    CHECK(update.batches.front().instances.size() == 1U);
    CHECK(std::abs(update.batches.front().instances.front().foundation_depth - grounding.foundation_depth) < 1.0e-6F);
}

void road_visual_snapshot_tests() {
    using namespace metroplex;
    using namespace transport;
    const auto registry = graphics::RoadVisualRegistry::make_default();
    CHECK(registry.validate());
    CHECK(registry.find(RoadProfile::Local) != nullptr);
    CHECK(registry.find(RoadProfile::Collector) != nullptr);
    CHECK(registry.find(RoadProfile::Arterial) != nullptr);
    CHECK(registry.find(RoadProfile::Highway) != nullptr);
    CHECK(registry.state_hash() != 0U);
    const auto source = RoadNetworkSource::make_irregular_fixture();
    const auto source_hash_before = source.state_hash();
    const auto snapshot = graphics::build_road_visual_snapshot(source, registry, 4.0, {0.0, 0.0}, 0.0);
    const auto repeat = graphics::build_road_visual_snapshot(source, registry, 4.0, {0.0, 0.0}, 0.0);
    const auto very_far = graphics::build_road_visual_snapshot(source, registry, 4.0, {0.0, 0.0}, 2048.0);
    CHECK(snapshot.source_hash == source.state_hash());
    CHECK(source.state_hash() == source_hash_before);
    CHECK(snapshot.segments.size() == source.segments().size());
    CHECK(snapshot.nodes.size() == source.nodes().size());
    CHECK(snapshot.state_hash() == repeat.state_hash());
    CHECK(snapshot.memory_bytes() > 0U);
    bool has_curve = false;
    bool has_junction = false;
    for (const auto& segment : snapshot.segments) {
        has_curve = has_curve || segment.geometry == graphics::RoadVisualGeometry::Curve;
        CHECK(segment.local_points.size() >= 2U);
        CHECK(segment.visual_generation != 0U);
        for (const auto point : segment.local_points) CHECK(std::isfinite(point.x) && std::isfinite(point.y));
    }
    for (const auto& segment : very_far.segments) CHECK(segment.lod == graphics::RoadVisualLod::VeryFar);
    for (const auto& node : snapshot.nodes) has_junction = has_junction || node.junction != graphics::RoadJunctionKind::None;
    CHECK(has_curve);
    CHECK(has_junction);
    const std::array<civic::CivicFacility, 1> facilities{{{1U, civic::CivicServiceType::Fire, {2, 3}, 100.0, true,
        civic::CivicFacilityArchetype::Major}}};
    const std::array<transport::GoodsGateway, 1> gateways{{{2U, 4U, 100.0, 100.0, 0.0, 0.0, 1.0, 1.0, true}}};
    const std::array<water::UtilityNode, 1> water_nodes{{{3U, 8.0, 9.0, water::UtilityNodeType::Source}}};
    const std::array<power::PowerGenerator, 1> generators{{{4U, 1U, power::PowerGeneratorType::Generic, 100.0, true}}};
    const auto infrastructure = graphics::build_infrastructure_visual_snapshot(facilities, gateways, water_nodes, generators, 17U);
    CHECK(infrastructure.assets.size() == 4U);
    CHECK(infrastructure.state_hash() != 0U);
    CHECK(infrastructure.memory_bytes() > 0U);

    const auto persistent = source.capture_persistent_state();
    RoadNetworkSource restored;
    std::string error;
    CHECK(restored.restore_persistent_state(persistent, &error));
    const auto restored_snapshot = graphics::build_road_visual_snapshot(restored, registry, 4.0, {0.0, 0.0}, 0.0);
    CHECK(restored_snapshot.state_hash() == snapshot.state_hash());
}

void player_ui_command_tests() {
    using namespace metroplex;
    using namespace ui;
    PlayerCommandQueue queue;
    transport::RoadPlacementRequest road_request{};
    road_request.points = {{0.0, 0.0}, {10.0, 0.0}};
    road_request.capacity = 128.0;
    road_request.free_flow_cost = 1.0;
    const auto first = queue.enqueue(BuildRoadCommand{road_request});
    const auto second = queue.enqueue(SetTaxRateCommand{finance::RevenueCategory::ResidentialProperty, 0.12});
    CHECK(first == 1U);
    CHECK(second == 2U);
    const auto commands = queue.drain();
    CHECK(queue.size() == 0U);
    CHECK(commands.size() == 2U);
    CHECK(commands[0].sequence < commands[1].sequence);
    CHECK(validate_command(commands[0]).success());
    CHECK(validate_command(commands[1]).success());
    constexpr std::array<std::uint8_t, 10> expected_speed_multipliers{{
        0U, 1U, 2U, 10U, 20U, 30U, 40U, 50U, 75U, 100U
    }};
    for (std::size_t digit = 0U; digit < expected_speed_multipliers.size(); ++digit) {
        const auto preset = simulation_speed_for_digit(digit);
        CHECK(simulation_speed_multiplier(preset) == expected_speed_multipliers[digit]);
        CHECK(validate_command(PlayerCommand{100U + digit,
            SetSimulationSpeedCommand{preset}}).success());
    }
    CHECK(validate_command(PlayerCommand{120U, SetSimulationSpeedCommand{
        static_cast<SimulationSpeed>(3U)}}).code == CommandResultCode::InvalidInput);
    PlayerCommand utility_command{5U, PlaceUtilityLineCommand{UtilityNetworkKind::Water, 10U, 11U, 100.0}};
    CHECK(validate_command(utility_command).success());
    PlayerCommand free_utility_command{51U, PlaceUtilityLineCommand{
        UtilityNetworkKind::Power, 0U, 0U, 250.0,
        2.0, 3.0, 32.0, 3.0, true, true}};
    CHECK(validate_command(free_utility_command).success());
    PlayerCommand zero_length_utility_command{52U, PlaceUtilityLineCommand{
        UtilityNetworkKind::Sewage, 0U, 0U, 250.0,
        2.0, 3.0, 2.0, 3.0, true, true}};
    CHECK(validate_command(zero_length_utility_command).code ==
        CommandResultCode::InfrastructureConflict);
    PlayerCommand split_utility_command{53U, PlaceUtilityLineCommand{
        UtilityNetworkKind::Water, 0U, 42U, 250.0,
        12.0, 4.0, 30.0, 4.0, true, false, 9U, 0U}};
    CHECK(validate_command(split_utility_command).success());
    PlayerCommand same_segment_utility_command{54U, PlaceUtilityLineCommand{
        UtilityNetworkKind::Water, 0U, 0U, 250.0,
        12.0, 4.0, 18.0, 4.0, true, true, 9U, 9U}};
    CHECK(validate_command(same_segment_utility_command).code ==
        CommandResultCode::InfrastructureConflict);
    PlayerCommand utility_facility{6U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::OilPowerPlant, 4.0, 8.0, 0.0, 250.0}};
    CHECK(validate_command(utility_facility).success());
    PlayerCommand invalid_utility_facility{7U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::WaterPlant, NAN, 8.0, 0.0, 250.0}};
    CHECK(validate_command(invalid_utility_facility).code == CommandResultCode::InvalidLocation);
    // Waste and place-making facilities are ordinary validated commands now
    // that their economics, effects and persistence are authoritative.
    CHECK(validate_command(PlayerCommand{8U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::Landfill, 4.0, 8.0, 0.0, 600.0}}).success());
    CHECK(validate_command(PlayerCommand{9U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::WasteIncinerator, 4.0, 8.0, 0.0, 1'000.0}}).success());
    CHECK(validate_command(PlayerCommand{10U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::PocketPark, 4.0, 8.0, 0.0, 0.18}}).success());
    CHECK(validate_command(PlayerCommand{11U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::StationPlaza, 4.0, 8.0, 0.0, 0.12}}).success());
    CHECK(validate_command(PlayerCommand{12U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::MegaSolar, 4.0, 8.0, 0.0, 300.0}}).success());
    CHECK(validate_command(PlayerCommand{13U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::WindTurbine, 4.0, 8.0, 0.0, 160.0}}).success());
    CHECK(validate_command(PlayerCommand{14U, PlaceUtilityFacilityCommand{
        UtilityFacilityKind::LargeWindTurbine, 4.0, 8.0, 0.0, 600.0}}).success());
    PlayerCommand invalid{3U, SetTaxRateCommand{finance::RevenueCategory::Sales, 1.5}};
    const auto invalid_result = validate_command(invalid);
    CHECK(invalid_result.code == CommandResultCode::InvalidInput);
    CHECK(invalid_result.message_key == "InvalidInput");
    CHECK(validate_command(PlayerCommand{31U, IssueMunicipalBondCommand{1'000.0, 10U}}).success());
    CHECK(validate_command(PlayerCommand{32U, IssueMunicipalBondCommand{-1.0, 10U}}).code == CommandResultCode::InvalidInput);
    CHECK(validate_command(PlayerCommand{33U, RedeemMunicipalBondCommand{1U, 100.0}}).success());
    CHECK(validate_command(PlayerCommand{34U, RedeemMunicipalBondCommand{0U, 100.0}}).code == CommandResultCode::InvalidInput);
    CHECK(validate_command(PlayerCommand{35U, RefinanceMunicipalBondCommand{1U, 20U}}).success());
    CHECK(validate_command(PlayerCommand{36U, RefinanceMunicipalBondCommand{1U, 0U}}).code == CommandResultCode::InvalidInput);
    PlayerCommand bad_road{4U, BuildRoadCommand{transport::RoadPlacementRequest{{{0.0, 0.0}, {NAN, 1.0}}}}};
    CHECK(validate_command(bad_road).code == CommandResultCode::InvalidLocation);
    std::vector<transport::RoadPlacementRequest> grid_requests(4U, road_request);
    PlayerCommand road_grid{8U, BuildRoadGridCommand{grid_requests}};
    CHECK(validate_command(road_grid).success());
    grid_requests.resize(3U);
    PlayerCommand short_road_grid{9U, BuildRoadGridCommand{grid_requests}};
    CHECK(validate_command(short_road_grid).code == CommandResultCode::InvalidGeometry);

    NotificationFeed notifications;
    CHECK(notifications.push("SevereCongestion", NotificationSeverity::Warning, 1U));
    CHECK(!notifications.push("SevereCongestion", NotificationSeverity::Warning, 2U));
    CHECK(notifications.warning_count() == 1U);
    notifications.expire(258U);
    CHECK(notifications.visible().empty());
    std::string owned_message = "Owned notification";
    CHECK(notifications.push(owned_message, NotificationSeverity::Info, 300U));
    owned_message.assign("Changed");
    CHECK(notifications.visible().front().message_key == "Owned notification");

    PlayerUiState state;
    state.select(42U, 7U);
    CHECK(state.selection_valid(7U));
    CHECK(!state.selection_valid(8U));
    state.cancel();
    CHECK(!state.selected_entity.has_value());
    CHECK(state.tool == PlayerTool::Inspect);
    CHECK(state.screen == UiScreen::City);
    CHECK(!state.data_panel_open);
    CHECK(!state.context_panel_open);

    world::ChunkWorld world({4U, 4U, 77U});
    finance::MunicipalFinanceSystem finance_system(world.chunks().size());
    const auto hud_a = build_hud_snapshot(finance_system, world, state, notifications.warning_count());
    const auto hud_b = build_hud_snapshot(finance_system, world, state, notifications.warning_count());
    CHECK(hud_a.state_hash == hud_b.state_hash);
    CHECK(hud_a.paused == false);
    CHECK(tool_name(PlayerTool::Road) == "Road");
    CHECK(overlay_name(OverlayKind::Transportation) == "Transportation");

    const auto find_player_control = [](const PlayerUiLayout& layout, UiControlId id) {
        const auto found = std::find_if(layout.controls.begin(), layout.controls.end(), [id](const auto& control) {
            return control.id == id;
        });
        return found == layout.controls.end() ? nullptr : &*found;
    };
    const auto check_player_control_hit = [&find_player_control](const PlayerUiLayout& layout, UiControlId id) {
        const auto* control = find_player_control(layout, id);
        CHECK(control != nullptr);
        if (control == nullptr) return;
        const auto hit = hit_test_player_ui(layout, control->bounds.x + control->bounds.width * 0.5F,
            control->bounds.y + control->bounds.height * 0.5F);
        CHECK(hit.has_value());
        if (hit.has_value()) CHECK(*hit == id);
    };
    PlayerUiState empty_save_menu{};
    empty_save_menu.screen = UiScreen::MainMenu;
    const auto empty_save_layout = build_player_ui_layout(1920U, 1080U, empty_save_menu);
    const auto* disabled_continue = find_player_control(empty_save_layout, UiControlId::MainContinue);
    const auto* disabled_load = find_player_control(empty_save_layout, UiControlId::MainLoadGame);
    CHECK(disabled_continue != nullptr && !disabled_continue->enabled);
    CHECK(disabled_load != nullptr && !disabled_load->enabled);
    if (disabled_continue != nullptr) {
        CHECK(hit_test_player_ui(empty_save_layout,
            disabled_continue->bounds.x + disabled_continue->bounds.width * 0.5F,
            disabled_continue->bounds.y + disabled_continue->bounds.height * 0.5F) == UiControlId::CaptureOnly);
    }
    PlayerUiState populated_save_menu = empty_save_menu;
    populated_save_menu.saved_game_available = true;
    const auto populated_save_layout = build_player_ui_layout(1920U, 1080U, populated_save_menu);
    const auto* enabled_continue = find_player_control(populated_save_layout, UiControlId::MainContinue);
    const auto* enabled_load = find_player_control(populated_save_layout, UiControlId::MainLoadGame);
    CHECK(enabled_continue != nullptr && enabled_continue->enabled);
    CHECK(enabled_load != nullptr && enabled_load->enabled);
    if (enabled_continue != nullptr) {
        CHECK(hit_test_player_ui(populated_save_layout,
            enabled_continue->bounds.x + enabled_continue->bounds.width * 0.5F,
            enabled_continue->bounds.y + enabled_continue->bounds.height * 0.5F) == UiControlId::MainContinue);
    }
    PlayerUiPresentation menu_presentation{};
    const auto disabled_menu_mesh = build_player_ui_mesh(1920U, 1080U, empty_save_menu, menu_presentation);
    const auto enabled_menu_mesh = build_player_ui_mesh(1920U, 1080U, populated_save_menu, menu_presentation);
    CHECK(disabled_menu_mesh.vertices.size() < enabled_menu_mesh.vertices.size());
    PlayerUiState support_state{};
    support_state.screen = UiScreen::Credits;
    const auto support_layout = build_player_ui_layout(1920U, 1080U, support_state);
    for (const auto support_control : {UiControlId::SupportOpenLogs,
            UiControlId::SupportCopySummary, UiControlId::SupportOpenGuide,
            UiControlId::SettingsBack}) {
        check_player_control_hit(support_layout, support_control);
        CHECK(ui_control_name(support_control) != "Unknown");
    }
    constexpr std::array corner_controls{UiControlId::ToggleDataPanel, UiControlId::Overview,
        UiControlId::QuickSave, UiControlId::OpenMenu};
    constexpr std::array dock_tools{UiControlId::Roads, UiControlId::Zoning, UiControlId::Civic,
        UiControlId::Rail, UiControlId::Utilities, UiControlId::Demolition, UiControlId::FinanceScreen,
        UiControlId::StatisticsScreen, UiControlId::RailServicesScreen, UiControlId::MunicipalitiesScreen};
    constexpr std::array speed_controls{UiControlId::Pause, UiControlId::SpeedOne,
        UiControlId::SpeedTwo, UiControlId::SpeedFour};
    constexpr std::array data_controls{UiControlId::DataDevelopment, UiControlId::DataLandValue,
        UiControlId::DataTransportation, UiControlId::DataRail, UiControlId::DataFreight,
        UiControlId::DataPower, UiControlId::DataWater, UiControlId::DataSewage,
        UiControlId::DataCivic, UiControlId::DataEconomy};

    for (const auto [width, height] : std::array<std::pair<std::uint32_t, std::uint32_t>, 4>{{
        {1280U, 720U}, {1920U, 1080U}, {2560U, 1440U}, {3840U, 2160U}}}) {
        const auto layout = build_player_ui_layout(width, height, state);
        CHECK(layout.valid(width, height));
        CHECK(layout.controls.size() >= 14U);
        CHECK(ui_control_icon(UiControlId::ToggleDataPanel) == UiIcon::StatusInfoViews);
        CHECK(ui_control_icon(UiControlId::Overview) == UiIcon::Overview);
        CHECK(ui_control_icon(UiControlId::InspectTool) == UiIcon::Buildings);
        CHECK(ui_control_icon(UiControlId::Roads) == UiIcon::Roads);
        CHECK(ui_control_icon(UiControlId::Zoning) == UiIcon::Zoning);
        CHECK(ui_control_icon(UiControlId::Civic) == UiIcon::CivicServices);
        CHECK(ui_control_icon(UiControlId::Demolition) == UiIcon::Bulldozer);
        CHECK(ui_control_icon(UiControlId::FinanceScreen) == UiIcon::Budget);
        CHECK(ui_control_icon(UiControlId::StatisticsScreen) == UiIcon::Statistics);
        CHECK(ui_control_icon(UiControlId::RailServicesScreen) == UiIcon::TransitRouteMap);
        CHECK(ui_control_icon(UiControlId::MunicipalitiesScreen) == UiIcon::Tiles);
        CHECK(ui_control_icon(UiControlId::NotificationsScreen) == UiIcon::Advisor);
        CHECK(ui_control_tooltip(UiControlId::FinanceScreen) == "Budget");
        CHECK(ui_control_tooltip(UiControlId::MunicipalitiesScreen) == "City Tiles");
        CHECK(ui_control_tooltip(UiControlId::ZoneCommercial) == "Commercial Zoning");
        CHECK(ui_control_tooltip(UiControlId::CivicHealthcare) == "Healthcare");
        PlayerUiState hovered_state = state;
        hovered_state.hovered_control = UiControlId::Roads;
        const auto hovered_layout = build_player_ui_layout(width, height, hovered_state);
        const auto* hovered_roads = find_player_control(hovered_layout, UiControlId::Roads);
        CHECK(hovered_roads != nullptr);
        if (hovered_roads != nullptr) CHECK(hovered_roads->hovered);
        const auto* unhovered_zoning = find_player_control(hovered_layout, UiControlId::Zoning);
        CHECK(unhovered_zoning != nullptr);
        if (unhovered_zoning != nullptr) CHECK(!unhovered_zoning->hovered);
        for (const auto& control : layout.controls) {
            const auto hit = hit_test_player_ui(layout, control.bounds.x + control.bounds.width * 0.5F,
                control.bounds.y + control.bounds.height * 0.5F);
            CHECK(hit.has_value());
            CHECK(*hit == control.id);
        }
        for (const auto id : corner_controls) check_player_control_hit(layout, id);
        for (const auto id : dock_tools) {
            check_player_control_hit(layout, id);
            const auto* control = find_player_control(layout, id);
            if (control != nullptr) CHECK(layout.bottom_hud.contains(
                control->bounds.x + control->bounds.width * 0.5F,
                control->bounds.y + control->bounds.height * 0.5F));
        }
        for (const auto id : speed_controls) check_player_control_hit(layout, id);
        check_player_control_hit(layout, UiControlId::InspectTool);
        check_player_control_hit(layout, UiControlId::NotificationsScreen);

        PlayerUiState open_panels = state;
        open_panels.data_panel_open = true;
        open_panels.context_panel_open = true;
        const auto open_layout = build_player_ui_layout(width, height, open_panels);
        CHECK(open_layout.valid(width, height));
        for (const auto id : data_controls) check_player_control_hit(open_layout, id);
        check_player_control_hit(open_layout, UiControlId::CloseContext);
        const auto data_background = hit_test_player_ui(open_layout,
            open_layout.data_panel.x + open_layout.data_panel.width * 0.5F,
            open_layout.data_panel.y + 15.0F * open_layout.scale);
        CHECK(data_background == UiControlId::CaptureOnly);
        const auto context_background = hit_test_player_ui(open_layout,
            open_layout.context_panel.x + 5.0F * open_layout.scale,
            open_layout.context_panel.y + 5.0F * open_layout.scale);
        CHECK(context_background == UiControlId::CaptureOnly);

        PlayerUiState closed_panels = open_panels;
        closed_panels.data_panel_open = false;
        closed_panels.context_panel_open = false;
        const auto closed_layout = build_player_ui_layout(width, height, closed_panels);
        CHECK(closed_layout.data_panel.width == 0.0F && closed_layout.data_panel.height == 0.0F);
        CHECK(closed_layout.context_panel.width == 0.0F && closed_layout.context_panel.height == 0.0F);
        CHECK(!hit_test_player_ui(closed_layout,
            open_layout.data_panel.x + open_layout.data_panel.width * 0.5F,
            open_layout.data_panel.y + 15.0F * open_layout.scale).has_value());
        CHECK(!hit_test_player_ui(closed_layout,
            open_layout.context_panel.x + 5.0F * open_layout.scale,
            open_layout.context_panel.y + 5.0F * open_layout.scale).has_value());
        CHECK(!hit_test_player_ui(closed_layout,
            closed_layout.notification_panel.x + 5.0F * closed_layout.scale,
            closed_layout.notification_panel.y + 5.0F * closed_layout.scale).has_value());

        PlayerUiState feed_state = closed_panels;
        feed_state.feed_visible = true;
        const auto feed_layout = build_player_ui_layout(width, height, feed_state);
        CHECK(hit_test_player_ui(feed_layout,
            feed_layout.notification_panel.x + 5.0F * feed_layout.scale,
            feed_layout.notification_panel.y + 5.0F * feed_layout.scale) == UiControlId::CaptureOnly);

        PlayerUiState overview_state = closed_panels;
        overview_state.overview_active = true;
        const auto overview_layout = build_player_ui_layout(width, height, overview_state);
        CHECK(overview_layout.overview_backdrop.width == static_cast<float>(width));
        CHECK(hit_test_player_ui(overview_layout, static_cast<float>(width) * 0.5F,
            static_cast<float>(height) * 0.5F) == UiControlId::Overview);
        check_player_control_hit(overview_layout, UiControlId::QuickSave);

        PlayerUiPresentation presentation{};
        presentation.hud = hud_a;
        presentation.feedback = "SELECT A TOOL";
        const auto mesh_a = build_player_ui_mesh(width, height, state, presentation);
        const auto mesh_b = build_player_ui_mesh(width, height, state, presentation);
        CHECK(!mesh_a.vertices.empty());
        CHECK(mesh_a.vertices.size() == mesh_b.vertices.size());
        CHECK(mesh_a.indices == mesh_b.indices);
        CHECK(mesh_a.indices.size() % 6U == 0U);
        for (const auto index : mesh_a.indices) CHECK(index < mesh_a.vertices.size());
        const auto context_mesh = build_player_ui_mesh(width, height, open_panels, presentation);
        presentation.context_panel_visible = false;
        const auto unobstructed_capture_mesh = build_player_ui_mesh(width, height, open_panels, presentation);
        CHECK(!unobstructed_capture_mesh.vertices.empty());
        CHECK(unobstructed_capture_mesh.vertices.size() < context_mesh.vertices.size());
        for (const auto index : unobstructed_capture_mesh.indices) {
            CHECK(index < unobstructed_capture_mesh.vertices.size());
        }
    }
    CHECK(build_player_ui_layout(0U, 0U, state).controls.empty());
    const auto layout = build_player_ui_layout(1280U, 720U, state);
    const auto captured = hit_test_player_ui(layout, layout.bottom_hud.x + layout.bottom_hud.width * 0.5F,
        layout.bottom_hud.y + layout.bottom_hud.height * 0.5F);
    CHECK(captured.has_value());
    CHECK(*captured == UiControlId::CaptureOnly);

    const auto same_player_mesh = [](const PlayerUiMesh& lhs, const PlayerUiMesh& rhs) {
        if (lhs.indices != rhs.indices || lhs.vertices.size() != rhs.vertices.size()) return false;
        for (std::size_t index = 0U; index < lhs.vertices.size(); ++index) {
            for (std::size_t component = 0U; component < 2U; ++component) {
                if (lhs.vertices[index].position[component] != rhs.vertices[index].position[component]) return false;
            }
            for (std::size_t component = 0U; component < 4U; ++component) {
                if (lhs.vertices[index].color[component] != rhs.vertices[index].color[component]) return false;
            }
            for (std::size_t component = 0U; component < 2U; ++component) {
                if (lhs.vertices[index].texcoord[component] != rhs.vertices[index].texcoord[component]) return false;
            }
            if (lhs.vertices[index].texture_mode != rhs.vertices[index].texture_mode ||
                lhs.vertices[index].texture_layer != rhs.vertices[index].texture_layer) return false;
        }
        return true;
    };
    const std::array<UiFeedItem, 2> city_feed{{
        {"NEW TRANSIT SERVICE", "RIDERSHIP IS RISING", NotificationSeverity::Notice},
        {"POWER RESERVE LOW", "ADD GENERATION CAPACITY", NotificationSeverity::Warning}}};
    PlayerUiPresentation city_presentation{};
    city_presentation.hud = hud_a;
    city_presentation.city_name = "HARBOR RIDGE";
    city_presentation.calendar_year = 2037U;
    city_presentation.calendar_month = 9U;
    city_presentation.demand_values = {0.2, 0.55, 0.9};
    city_presentation.city_status[0] = {"PWR", "POWER", 0.92, UiIcon::Electricity};
    city_presentation.city_status[1] = {"WTR", "WATER", 0.68, UiIcon::Water};
    city_presentation.city_status[2] = {"FIRE", "FIRE COVERAGE", 0.41, UiIcon::Fire};
    city_presentation.city_status_count = 3U;
    city_presentation.city_feed = city_feed;
    PlayerUiBuildMetrics city_metrics_a{};
    PlayerUiBuildMetrics city_metrics_b{};
    const auto city_mesh_a = build_player_ui_mesh(1920U, 1080U, state, city_presentation, &city_metrics_a);
    const auto city_mesh_b = build_player_ui_mesh(1920U, 1080U, state, city_presentation, &city_metrics_b);
    CHECK(same_player_mesh(city_mesh_a, city_mesh_b));
    CHECK(city_metrics_a.vertices == city_metrics_b.vertices);
    CHECK(city_metrics_a.indices == city_metrics_b.indices);
    CHECK(city_metrics_a.glyphs == city_metrics_b.glyphs);
    CHECK(city_metrics_a.icons == city_metrics_b.icons);
    CHECK(city_metrics_a.icons > 16U);
    CHECK(city_metrics_a.icon_atlas_pages == 1U);
    CHECK(city_metrics_a.icon_atlas_bytes > 0U);
    CHECK(city_mesh_a.icon_atlas != nullptr);
    CHECK(std::count_if(city_mesh_a.vertices.begin(), city_mesh_a.vertices.end(), [](const UiRenderVertex& vertex) {
        return vertex.texture_mode > 1.5F;
    }) == static_cast<std::ptrdiff_t>(city_metrics_a.icons * 4U));
    auto hovered_city_state = state;
    hovered_city_state.hovered_control = UiControlId::Roads;
    CHECK(!same_player_mesh(city_mesh_a,
        build_player_ui_mesh(1920U, 1080U, hovered_city_state, city_presentation)));
    auto changed_presentation = city_presentation;
    changed_presentation.city_name = "RIDGE";
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));
    changed_presentation = city_presentation;
    changed_presentation.calendar_year = 2048U;
    changed_presentation.calendar_month = 2U;
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));
    changed_presentation = city_presentation;
    changed_presentation.demand_values = {0.9, 0.1, 0.4};
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));
    changed_presentation = city_presentation;
    changed_presentation.city_status_count = 0U;
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));
    changed_presentation = city_presentation;
    changed_presentation.city_status[0].quality = 0.18;
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));
    changed_presentation = city_presentation;
    changed_presentation.city_feed = {};
    CHECK(!same_player_mesh(city_mesh_a, build_player_ui_mesh(1920U, 1080U, state, changed_presentation)));

    state.screen = UiScreen::Finance;
    const auto finance_layout = build_player_ui_layout(1920U, 1080U, state);
    CHECK(finance_layout.valid(1920U, 1080U));
    CHECK(std::any_of(finance_layout.controls.begin(), finance_layout.controls.end(), [](const auto& control) { return control.id == UiControlId::TaxResidentialUp; }));
    const std::array<UiTextRow, 2> rows{{{"Cash", "$10K"}, {"Revenue", "$2K"}}};
    PlayerUiPresentation finance_presentation{}; finance_presentation.hud = hud_a;
    finance_presentation.management_title = "FINANCE"; finance_presentation.management_rows = rows;
    CHECK(!build_player_ui_mesh(1920U, 1080U, state, finance_presentation).vertices.empty());
    state.screen = UiScreen::Settings;
    const auto settings_layout = build_player_ui_layout(1920U, 1080U, state);
    CHECK(settings_layout.valid(1920U, 1080U));
    CHECK(std::any_of(settings_layout.controls.begin(), settings_layout.controls.end(),
        [](const auto& control) { return control.id == UiControlId::SettingsPanUp; }));
    CHECK(std::any_of(settings_layout.controls.begin(), settings_layout.controls.end(),
        [](const auto& control) { return control.id == UiControlId::SettingsVsync; }));
    CHECK(std::any_of(settings_layout.controls.begin(), settings_layout.controls.end(),
        [](const auto& control) { return control.id == UiControlId::SettingsFullscreen; }));
    CHECK(std::any_of(settings_layout.controls.begin(), settings_layout.controls.end(),
        [](const auto& control) { return control.id == UiControlId::SettingsPerformanceOverlay; }));
    PlayerUiPresentation settings_presentation{}; settings_presentation.hud = hud_a;
    settings_presentation.perf.visible = true; settings_presentation.perf.fps = 60.0;
    settings_presentation.perf.cpu_ms = 4.0; settings_presentation.perf.gpu_ms = 3.0;
    settings_presentation.perf.simulation_ms = 2.0; settings_presentation.perf.draw_calls = 12U;
    settings_presentation.perf.triangles = 1000U;
    CHECK(!build_player_ui_mesh(1920U, 1080U, state, settings_presentation).vertices.empty());
}

void production_ui_foundation_tests() {
    using namespace metroplex::ui;
    for (const auto [width, height] : std::array<std::pair<std::uint32_t, std::uint32_t>, 4>{ {
        {1280U, 720U}, {1920U, 1080U}, {2560U, 1440U}, {3840U, 2160U}} }) {
        const auto city = build_production_ui_layout(width, height, UiScreen::City, true);
        CHECK(city.valid(width, height));
        CHECK(city.scale >= 0.667F && city.scale <= 2.0F);
        CHECK(city.find({1U}) != nullptr);
        CHECK(city.find({4U}) != nullptr);
        const auto finance = build_production_ui_layout(width, height, UiScreen::Finance, false);
        CHECK(finance.valid(width, height));
        CHECK(finance.find({7U}) != nullptr);
    }

    const auto layout = build_production_ui_layout(1920U, 1080U);
    const auto* button = layout.find({100U});
    CHECK(button != nullptr);
    const float x = button->bounds.x + button->bounds.width * 0.5F;
    const float y = button->bounds.y + button->bounds.height * 0.5F;
    UiInputRouter input;
    auto event = input.route(layout, {.pointer_x = x, .pointer_y = y, .left_pressed = true, .timestamp_seconds = 1.0});
    CHECK(event.pressed == WidgetId{100U});
    CHECK(event.consumes_world_pointer);
    CHECK(input.capture() == WidgetId{100U});
    event = input.route(layout, {.pointer_x = x + 4.0F, .pointer_y = y, .pointer_delta_x = 4.0F, .timestamp_seconds = 1.1});
    CHECK(event.dragging == WidgetId{100U});
    event = input.route(layout, {.pointer_x = x, .pointer_y = y, .left_released = true, .timestamp_seconds = 1.2});
    CHECK(event.clicked == WidgetId{100U});
    CHECK(!input.capture().has_value());
    (void)input.route(layout, {.pointer_x = x, .pointer_y = y, .left_pressed = true, .timestamp_seconds = 1.3});
    event = input.route(layout, {.pointer_x = x, .pointer_y = y, .left_released = true, .timestamp_seconds = 1.4});
    CHECK(event.double_clicked == WidgetId{100U});
    event = input.route(layout, {.pointer_x = x, .pointer_y = y, .wheel_delta = -1.0F, .timestamp_seconds = 2.0});
    CHECK(event.scrolled == WidgetId{100U});
    CHECK(event.wheel_delta == -1.0F);
    event = input.route(layout, {.pointer_x = 1000.0F, .pointer_y = 500.0F, .right_pressed = true, .timestamp_seconds = 3.0});
    CHECK(event.cancel_requested);

    ToolSession tool;
    tool.activate(ToolMode::Road, 3U);
    CHECK(tool.mode == ToolMode::Road);
    tool.begin_gesture();
    tool.update_preview(false, 725.0, "reason.invalid_location");
    CHECK(tool.preview.active && !tool.preview.valid);
    CHECK(tool.preview.estimated_cost == 725.0);
    const auto generation = tool.generation;
    CHECK(tool.cancel());
    CHECK(tool.mode == ToolMode::None);
    CHECK(!tool.preview.active && !tool.gesture_active);
    CHECK(tool.generation > generation);
    CHECK(!tool.cancel());
    CHECK(tool_mode_name(ToolMode::DataView) == "DataView");

    CHECK(format_compact_number(1'250.0) == "1.2K");
    CHECK(format_money(-2'500'000.0) == "-$2.5M");
    CHECK(format_precise_number(12.345, 2U) == "12.35");
    CHECK(localize("ui.inspector") == "Inspector");
    CHECK(localize("unknown.key") == "unknown.key");
    CHECK(validate_ui_persistent_state({.screen = UiScreen::Finance, .tool = ToolMode::DataView,
        .data_metric = static_cast<std::uint8_t>(DataMetric::Congestion), .interface_scale = 1.25F}));
    CHECK(!validate_ui_persistent_state({.interface_scale = 5.0F}));
    CHECK(validate_ui_persistent_state({.screen = UiScreen::Settings, .audio_master_volume = 0.65F, .audio_muted = true}));
    CHECK(!validate_ui_persistent_state({.audio_music_volume = 2.0F}));
}

void typography_foundation_tests() {
    using namespace metroplex::ui;
    auto& fonts = UiFontSystem::instance();
    fonts.reset();
    constexpr std::string_view mixed = "Metroplex 蘇我線 快速 2030/10/21 18:43 ¥228,884 +3,341/月 21°C";
    fonts.ensure_text(mixed);
    const auto metrics = fonts.measure(mixed, fonts.tokens().body);
    const auto diagnostics = fonts.diagnostics();
    CHECK(metrics.width > 0.0F);
    CHECK(metrics.line_height >= fonts.tokens().body);
    for (const auto codepoint : utf8_to_codepoints(mixed)) CHECK(fonts.find(codepoint) != nullptr);
#if defined(_WIN32)
    CHECK(diagnostics.missing_glyphs == 0U);
#endif
    PlayerUiState state{};
    PlayerUiPresentation presentation{};
    presentation.city_name = "蘇我";
    presentation.feedback = mixed;
    PlayerUiBuildMetrics build_metrics{};
    const auto mesh = build_player_ui_mesh(1920U, 1080U, state, presentation, &build_metrics);
    CHECK(!mesh.vertices.empty());
    CHECK(mesh.font_atlas != nullptr);
    CHECK(build_metrics.atlas_pages >= 1U);
    CHECK(build_metrics.glyphs > 0U);
    for (const auto [width, height] : std::array<std::pair<std::uint32_t, std::uint32_t>, 4>{
        {{1920U, 1080U}, {2560U, 1440U}, {3840U, 2160U}, {2560U, 1600U}}}) {
        PlayerUiBuildMetrics dpi_metrics{};
        const auto dpi_mesh = build_player_ui_mesh(width, height, state, presentation, &dpi_metrics);
        CHECK(!dpi_mesh.vertices.empty());
        CHECK(dpi_metrics.missing_glyphs == 0U);
        CHECK(dpi_metrics.glyphs > 0U);
    }

    TextInputBuffer input("蘇我");
    input.move_home(); input.move_right(); input.insert("市");
    CHECK(input.value() == "蘇市我");
    input.move_end(); input.backspace();
    CHECK(input.value() == "蘇市");
    input.set_selection(0U, input.value().size()); input.insert("Metroplex");
    CHECK(input.value() == "Metroplex");
}

void data_visualization_tests() {
    using namespace metroplex;
    using namespace ui;
    const auto& population = data_view_definition(DataMetric::PopulationDensity);
    CHECK(population.metric == DataMetric::PopulationDensity);
    CHECK(population.normalization == NormalizationMode::Logarithmic);
    CHECK(normalize_data_value(population, population.minimum) == 0.0);
    CHECK(normalize_data_value(population, population.maximum) == 1.0);
    const auto& pressure = data_view_definition(DataMetric::DevelopmentPressure);
    CHECK(std::abs(normalize_data_value(pressure, pressure.pivot) - 0.5) < 1.0e-12);
    CHECK(normalize_data_value(pressure, -10.0) == 0.0);
    CHECK(normalize_data_value(pressure, 10.0) == 1.0);
    CHECK(std::isnan(normalize_data_value(population, NAN)));
    const auto no_data = sample_color_ramp(population, NAN);
    CHECK(no_data.alpha < 0.5F);
    const auto low = sample_color_ramp(population, 0.0);
    const auto high = sample_color_ramp(population, 1.0);
    CHECK(low.red != high.red || low.green != high.green || low.blue != high.blue);
    const auto legend = build_data_legend(population);
    CHECK(legend.tick_count == 5U);
    CHECK(legend.ticks.front().value == population.minimum);
    CHECK(std::abs(legend.ticks[4].value - population.maximum) < 1.0e-6);

    const std::array<world::ChunkCoord, 3> chunks{{{0, 0}, {1, 0}, {0, 1}}};
    const std::array<double, 3> values{{0.0, 500.0, NAN}};
    DataViewCache cache;
    CHECK(cache.update(DataMetric::PopulationDensity, chunks, values, 7U, 8U));
    CHECK(cache.valid());
    CHECK(cache.samples().size() == chunks.size());
    CHECK(cache.find({1, 0}) != nullptr);
    CHECK(cache.find({1, 0})->has_data);
    CHECK(!cache.find({0, 1})->has_data);
    CHECK(!cache.update(DataMetric::PopulationDensity, chunks, values, 7U, 9U));
    CHECK(cache.update(DataMetric::PopulationDensity, chunks, values, 8U, 9U));
    CHECK(!cache.update(DataMetric::PopulationDensity, std::span(chunks).first(2), values, 9U, 10U));
    cache.invalidate();
    CHECK(!cache.valid());

    HistoryStore history(3U, 8U);
    std::array<double, HistoryMetricCount> sample{};
    sample[static_cast<std::size_t>(HistoryMetric::Population)] = 100.0;
    sample[static_cast<std::size_t>(HistoryMetric::Cash)] = -20.0;
    sample[static_cast<std::size_t>(HistoryMetric::CommercialZoningTotal)] = 7.0;
    sample[static_cast<std::size_t>(HistoryMetric::CommercialJobs)] = 5.0;
    sample[static_cast<std::size_t>(HistoryMetric::CommercialEmployment)] = 3.0;
    sample[static_cast<std::size_t>(HistoryMetric::LaborForce)] = 80.0;
    sample[static_cast<std::size_t>(HistoryMetric::UnemployedCount)] = 8.0;
    sample[static_cast<std::size_t>(HistoryMetric::JobVacancies)] = 12.0;
    sample[static_cast<std::size_t>(HistoryMetric::ResidentialVacancyRate)] = 0.25;
    sample[static_cast<std::size_t>(HistoryMetric::ChildPopulation)] = 18.0;
    sample[static_cast<std::size_t>(HistoryMetric::WorkingAgePopulation)] = 63.0;
    sample[static_cast<std::size_t>(HistoryMetric::SeniorPopulation)] = 19.0;
    sample[static_cast<std::size_t>(HistoryMetric::EconomicOutput)] = 4'200.0;
    sample[static_cast<std::size_t>(HistoryMetric::GeneralLandValue)] = 0.64;
    sample[static_cast<std::size_t>(HistoryMetric::ConstructionStartsTotal)] = 12.0;
    sample[static_cast<std::size_t>(HistoryMetric::ConstructionCompletionsTotal)] = 7.0;
    sample[static_cast<std::size_t>(HistoryMetric::BuildingsUnderConstruction)] = 5.0;
    CHECK(history.record(8U, sample));
    CHECK(!history.record(9U, sample));
    sample[static_cast<std::size_t>(HistoryMetric::Population)] = 150.0;
    CHECK(history.record(16U, sample));
    CHECK(history.record(24U, sample));
    CHECK(history.record(32U, sample));
    CHECK(history.samples().size() == 3U);
    CHECK(history.samples().front().tick == 16U);
    const auto population_series = history.series(HistoryMetric::Population);
    CHECK(population_series.size() == 3U);
    CHECK(history.series(HistoryMetric::CommercialZoningTotal).back() == 7.0);
    CHECK(history.series(HistoryMetric::CommercialJobs).back() == 5.0);
    CHECK(history.series(HistoryMetric::CommercialEmployment).back() == 3.0);
    CHECK(history.series(HistoryMetric::LaborForce).back() == 80.0);
    CHECK(history.series(HistoryMetric::UnemployedCount).back() == 8.0);
    CHECK(history.series(HistoryMetric::JobVacancies).back() == 12.0);
    CHECK(history.series(HistoryMetric::ResidentialVacancyRate).back() == 0.25);
    CHECK(history.series(HistoryMetric::ChildPopulation).back() == 18.0);
    CHECK(history.series(HistoryMetric::WorkingAgePopulation).back() == 63.0);
    CHECK(history.series(HistoryMetric::SeniorPopulation).back() == 19.0);
    CHECK(history.series(HistoryMetric::EconomicOutput).back() == 4'200.0);
    CHECK(history.series(HistoryMetric::GeneralLandValue).back() == 0.64);
    CHECK(history.series(HistoryMetric::ConstructionStartsTotal).back() == 12.0);
    CHECK(history.series(HistoryMetric::ConstructionCompletionsTotal).back() == 7.0);
    CHECK(history.series(HistoryMetric::BuildingsUnderConstruction).back() == 5.0);
    const std::array metrics{HistoryMetric::Population, HistoryMetric::Cash};
    const auto range = history.range(metrics, false);
    CHECK(range.minimum == -20.0);
    CHECK(range.maximum == 150.0);
    history.clear();
    CHECK(history.samples().empty());

    HistoryStore monthly(4U, 1U);
    sample[static_cast<std::size_t>(HistoryMetric::Population)] = 200.0;
    CHECK(monthly.record_month(2'399U, 1950U, 1U, sample));
    sample[static_cast<std::size_t>(HistoryMetric::Population)] = 220.0;
    CHECK(monthly.record_month(2'400U, 1950U, 2U, sample));
    sample[static_cast<std::size_t>(HistoryMetric::Population)] = 225.0;
    CHECK(monthly.record_month(2'450U, 1950U, 2U, sample));
    CHECK(monthly.samples().size() == 2U);
    CHECK(monthly.samples().back().year == 1950U && monthly.samples().back().month == 2U);
    CHECK(monthly.series(HistoryMetric::Population).back() == 225.0);
    const auto monthly_state = monthly.capture_persistent_state();
    HistoryStore monthly_restored(4U, 1U);
    CHECK(monthly_restored.restore_persistent_state(monthly_state));
    CHECK(monthly_restored.samples().size() == 2U);
    CHECK(monthly_restored.samples().back().tick == 2'450U);
}

void production_inspection_tests() {
    using namespace metroplex;
    using namespace ui;
    building::ParcelRecord parcel{};
    parcel.id = 7U; parcel.generation = 3U; parcel.area = 420.0; parcel.road_access = 0.05;
    parcel.terrain_suitability = 0.9; parcel.water_exclusion = 0.1;
    const auto parcel_model = inspect_parcel(parcel);
    CHECK(parcel_model.valid);
    CHECK((parcel_model.selection == SelectionRef{SelectionKind::Parcel, 7U, 3U}));
    CHECK(!parcel_model.reasons.empty());

    building::BuildingEntity building{};
    building.id = 9U; building.generation = 2U; building.land_use = building::BuildingUse::Mixed;
    building.lifecycle = building::BuildingLifecycleState::Declining; building.floor_count = 8U;
    building.floor_area = 5000.0; building.residential_capacity = 200.0; building.residential_occupancy = 80.0;
    building.employment_capacity = 300.0; building.employment_occupancy = 100.0; building.condition = 0.3;
    building.variation_seed = 123456U;
    building::ParcelDevelopmentInput environment{};
    environment.utility_service = {1.0, 0.2, 0.8, 1.0, 1.0}; environment.accessibility = 0.1;
    environment.demand[static_cast<std::size_t>(building::BuildingUse::Mixed)] = 0.74;
    environment.vacancy[static_cast<std::size_t>(building::BuildingUse::Mixed)] = 0.16;
    const auto building_model = inspect_building(building, &parcel, &environment);
    CHECK(building_model.valid);
    CHECK(building_model.rows.size() >= 10U);
    CHECK(building_model.advanced_rows.size() >= 15U);
    CHECK(std::any_of(building_model.advanced_rows.begin(), building_model.advanced_rows.end(),
        [](const auto& row) { return row.label == "Demand" && row.value == "74.0%"; }));
    CHECK(building_model.reasons.size() >= 3U);
    const auto building_name = display_building_name(building, "大町");
    CHECK(building_name == display_building_name(building, "大町"));
    CHECK(building_name.find("大町") != std::string::npos);

    transport::RoadSourceSegment segment{};
    segment.id = 11U; segment.profile = transport::RoadProfile::Arterial; segment.capacity = 1000.0;
    const auto road_model = inspect_road(segment, 80.0, 900.0, 200.0, 1.1);
    CHECK(road_model.selection.kind == SelectionKind::Road);
    CHECK(road_model.advanced_rows.size() == 6U);
    CHECK(!road_model.reasons.empty());

    rail::RailStation station{}; station.id = 2U; station.name = "Central"; station.waiting_passengers = 3000.0; station.passenger_capacity = 2400.0;
    rail::RailService service{}; service.id = 3U; service.name = "Blue"; service.stops = {2U}; service.load_factor = 1.2; service.assigned_trainsets = 2U;
    service.headway_minutes = 8.0; service.frequency_per_hour = 7.5; service.capacity_per_hour = 2000.0; service.ridership_per_hour = 2400.0;
    const std::array services{service};
    CHECK(!inspect_station(station, services).reasons.empty());
    CHECK(!inspect_service(service).reasons.empty());
    rail::RailDepot depot{}; depot.id = 4U; depot.trainset_capacity = 8U; depot.assigned_trainsets = 3U;
    CHECK(inspect_depot(depot, services).rows.size() == 3U);

    regional::MunicipalityDefinition municipality{}; municipality.id = 1U;
    constexpr std::string_view municipality_name = "Metroplex";
    std::copy(municipality_name.begin(), municipality_name.end(), municipality.name.begin());
    regional::MunicipalityDiagnostics diagnostics{}; diagnostics.id = 1U; diagnostics.population = 10000U; diagnostics.fiscal_balance = -500.0;
    CHECK(!inspect_municipality(municipality, &diagnostics).reasons.empty());

    building::ParcelBuildingSystem buildings(1U);
    const auto roads = transport::RoadNetworkSource::make_grid(2U, 2U, 7U, transport::SyntheticNetworkProfile::Balanced, 1.0);
    const auto& named_segment = roads.segments().front();
    const auto road_name = display_road_name(named_segment, roads);
    auto reversed_segment = named_segment;
    std::swap(reversed_segment.from_node, reversed_segment.to_node);
    CHECK(road_name == display_road_name(reversed_segment, roads));
    CHECK(road_name.ends_with("通り") || road_name.ends_with("街道") ||
        road_name.ends_with("大通り") || road_name.ends_with("バイパス"));
    CHECK(display_district_name(120.0, -80.0, 1U) ==
        display_district_name(120.0, -80.0, 1U));
    rail::RailNetwork rail_network;
    SelectionState selection;
    selection.select({SelectionKind::Road, roads.segments().front().id, 0U});
    CHECK(selection.validate(buildings, roads, rail_network));
    const auto revision = selection.revision();
    selection.select({SelectionKind::Station, 999U, 0U});
    CHECK(!selection.validate(buildings, roads, rail_network));
    CHECK(!selection.current());
    CHECK(selection.revision() > revision);
}

void management_ui_tests() {
    using namespace metroplex;
    using namespace ui;
    world::ChunkWorld world({1000U, 4U, 42U});
    finance::MunicipalFinanceSystem finance_system(world.chunks().size());
    const auto finance_model = build_finance_model(finance_system);
    CHECK(finance_model.cash == finance_system.cash_balance());
    CHECK(finance_model.revenue_lines.size() == finance::RevenueCategoryCount);
    CHECK(finance_model.expense_lines.size() == finance::OperatingCategoryCount);
    CHECK(make_tax_command(finance::RevenueCategory::Sales, 1.5).rate == 0.015);
    CHECK(make_tax_command(finance::RevenueCategory::Sales, 500.0).rate == 0.20);
    CHECK(make_funding_command(civic::CivicServiceType::Fire, 125.0).funding == 1.25);

    const auto demand = build_demand_indicators(0.6, 0.2, -0.5, 0.20, 0.15, 0.2, 0.3);
    CHECK(demand[0].explanation.find("Vacancy") != std::string::npos);
    CHECK(demand[1].explanation.find("employment") != std::string::npos);
    CHECK(demand[2].severity == NotificationSeverity::Warning);

    terrain::TerrainConfig config{}; config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield terrain(config); terrain.ensure_resident({0, 0});
    rail::RailNetwork network;
    // Two ordered edges give the middle station a real route node. The line is
    // deliberately short enough to reject a second same-direction formation,
    // exercising fleet rollback without malformed station geometry.
    const auto first_edge = network.build_track({1.0, 1.0, 9.0, 1.0}, terrain);
    const auto second_edge = network.build_track({9.0, 1.0, 18.0, 1.0}, terrain);
    CHECK(first_edge.success() && second_edge.success());
    const auto station_a = network.add_station(1.0, 1.0, "A", terrain);
    const auto station_mid = network.add_station(9.0, 1.0, "Mid", terrain);
    const auto station_b = network.add_station(18.0, 1.0, "B", terrain);
    const auto depot = network.add_depot(1.0, 1.0, terrain);
    CHECK(station_a != 0U && station_mid != 0U && station_b != 0U && depot != 0U);
    const CreateRailServiceEdit create{"Local", rail::RailServiceType::Local,
        {station_a, station_mid, station_b}, {first_edge.edge, second_edge.edge}};
    const auto created = apply_rail_service_edit(network, create);
    CHECK(created.success && created.entity_id != 0U);
    const auto commissioned = auto_commission_rail_service(network, created.entity_id, 2U);
    CHECK(commissioned.success);
    CHECK(apply_rail_service_edit(network, SetRailNameEdit{created.entity_id, "City Loop"}).success);
    CHECK(apply_rail_service_edit(network, SetRailPatternEdit{created.entity_id, {1U, 0U, 1U}}).success);
    network.tick(8U);
    const auto services = build_rail_service_models(network);
    CHECK(services.size() == 1U);
    CHECK(services.front().name == "City Loop");
    CHECK(services.front().state == rail::RailOperatingState::Active);
    CHECK(services.front().depot == depot);
    CHECK(services.front().trainsets == 2U);
    CHECK(services.front().stopping_pattern == std::vector<std::uint8_t>({1U, 0U, 1U}));
    const auto rejected_fleet = apply_rail_service_edit(network,
        SetRailTrainsetsEdit{created.entity_id, 3U});
    CHECK(!rejected_fleet.success);
    const auto service_after_rejection = std::find_if(network.services().begin(),
        network.services().end(), [&created](const auto& service) {
            return service.id == created.entity_id;
        });
    CHECK(service_after_rejection != network.services().end());
    CHECK(service_after_rejection->assigned_trainsets == 2U);
    CHECK(service_after_rejection->state == rail::RailOperatingState::Active);
    CHECK(!apply_rail_service_edit(network, SetRailTrainsetsEdit{999U, 1U}).success);
    CHECK(!apply_rail_service_edit(network, CreateRailServiceEdit{"", rail::RailServiceType::Local, {}, {}}).success);

    CHECK(apply_rail_service_edit(network,
        SetRailFareEdit{created.entity_id, 3.75}).success);
    CHECK(!apply_rail_service_edit(network,
        SetRailFareEdit{created.entity_id, 75.0}).success);
    const auto rapid = apply_rail_service_edit(network,
        AddRailServiceVariantEdit{created.entity_id, rail::RailServiceType::Rapid});
    CHECK(rapid.success && rapid.entity_id != 0U);
    const auto line_id = network.services().front().line_id;
    CHECK(apply_rail_service_edit(network,
        SetRailLineNameEdit{line_id, "Metro Line"}).success);
    const auto line_models = build_rail_service_models(network);
    CHECK(line_models.size() == 2U);
    CHECK(std::all_of(line_models.begin(), line_models.end(), [line_id](const auto& service) {
        return service.line_id == line_id && service.name == "Metro Line" &&
            service.fare == 3.75;
    }));
    CHECK(apply_rail_service_edit(network,
        RemoveRailServiceEdit{rapid.entity_id}).success);
    CHECK(network.services().size() == 1U);
    CHECK(apply_rail_service_edit(network, RemoveRailLineEdit{line_id}).success);
    CHECK(network.services().empty());
    CHECK(network.depots().front().assigned_trainsets == 0U);

    regional::RegionalSystem regional_system(world.chunks().size());
    const auto municipality = regional_system.ensure_default_municipality("Metroplex");
    CHECK(municipality != 0U);
    const auto municipalities = build_municipality_models(regional_system);
    CHECK(municipalities.size() == 1U);
    CHECK(municipalities.front().name == "Metroplex");
}

void notification_center_tests() {
    using namespace metroplex::ui;
    NotificationCenter center(16U, 3U, 8U);
    const NotificationTarget target{.data_view = DataMetric::Congestion};
    NotificationSignal congestion{"traffic.congestion", NotificationCategory::Traffic, NotificationSeverity::Warning,
        "Congestion", "Volume is high", "Add capacity", target};
    auto metrics = center.evaluate(1U, std::span<const NotificationSignal>(&congestion, 1U));
    CHECK(metrics.created == 1U);
    CHECK(center.history().size() == 1U);
    CHECK(center.active_warning_count() == 1U);
    metrics = center.evaluate(2U, std::span<const NotificationSignal>(&congestion, 1U));
    CHECK(metrics.updated == 1U && metrics.created == 0U);
    CHECK(center.history().front().occurrences == 2U);
    congestion.severity = NotificationSeverity::Critical;
    metrics = center.evaluate(3U, std::span<const NotificationSignal>(&congestion, 1U));
    CHECK(metrics.updated == 1U);
    CHECK(center.history().front().escalated);
    CHECK(center.visible().front()->signal.target.data_view == DataMetric::Congestion);
    metrics = center.evaluate(4U, {});
    CHECK(metrics.resolved == 1U);
    CHECK(center.visible().empty());
    metrics = center.evaluate(8U, std::span<const NotificationSignal>(&congestion, 1U));
    CHECK(metrics.suppressed == 1U);
    metrics = center.evaluate(24U, std::span<const NotificationSignal>(&congestion, 1U));
    CHECK(metrics.created == 1U);
    CHECK(center.acknowledge(center.visible().front()->id));
    CHECK(center.visible().empty());

}

void advisor_news_tests() {
    using namespace metroplex;
    using namespace metroplex::ui;

    AdvisorInputs inputs{};
    inputs.utility_service[0] = 0.40;
    inputs.maximum_road_volume_capacity = 1.20;
    inputs.unemployment = 0.20;
    inputs.operating_balance = -500.0;
    inputs.cash = 2'000.0;
    inputs.logistics_constraint = 0.30;
    inputs.industrial_freight_constraint = 0.40;
    inputs.development_blocked[2] = 0.80;
    inputs.tax_burden[2] = 0.60;
    inputs.policy_transition_active = true;
    inputs.target_tax_rates[1] = 0.18;
    inputs.effective_tax_rates[1] = 0.09;
    inputs.policy_ticks_until_next_step = 1'200U;
    auto issues = diagnose_advisor_issues(inputs);
    const auto has_issue = [&issues](std::string_view key) {
        return std::any_of(issues.begin(), issues.end(), [key](const auto& issue) { return issue.issue_key == key; });
    };
    CHECK(has_issue("utility.electricity.shortage"));
    CHECK(has_issue("transport.road_congestion"));
    CHECK(has_issue("economy.unemployment"));
    CHECK(has_issue("finance.operating_deficit"));
    CHECK(has_issue("development.freight_constraint"));
    CHECK(has_issue("development.industrial_blocked"));
    CHECK(has_issue("economy.industrial.tax_burden"));
    CHECK(has_issue("finance.policy_transition"));
    const auto electricity = std::find_if(issues.begin(), issues.end(), [](const auto& issue) { return issue.issue_key == "utility.electricity.shortage"; });
    CHECK(electricity != issues.end());
    CHECK(electricity->navigation_target.kind == NavigationTargetKind::OpenDataView);
    CHECK(electricity->navigation_target.destination.data_view == DataMetric::PowerStress);
    CHECK(electricity->causes.size() <= 3U);
    const auto transition = std::find_if(issues.begin(), issues.end(), [](const auto& issue) { return issue.issue_key == "finance.policy_transition"; });
    CHECK(transition != issues.end() && transition->causes.size() == 2U);
    CHECK(transition->causes[0].find("18.0%") != std::string::npos);
    CHECK(transition->causes[0].find("9.0%") != std::string::npos);
    CHECK(transition->causes[1].find("1200") != std::string::npos);

    AdvisorInputs civic{};
    civic.population = 1'000U;
    civic.civic_coverage[0] = 0.50;
    civic.civic_capacity[1] = 0.50;
    civic.target_civic_funding[3] = 0.40;
    civic.effective_civic_funding[3] = 0.60;
    civic.public_safety_outcome = 0.50;
    civic.health_outcome = 0.52;
    civic.human_capital_outcome = 0.44;
    const auto civic_issues = diagnose_advisor_issues(civic);
    CHECK(std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.fire.coverage"; }));
    CHECK(std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.police.capacity"; }));
    CHECK(!std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.fire.capacity"; }));
    CHECK(std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "finance.education.underfunded"; }));
    CHECK(std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.public_safety.outcome"; }));
    CHECK(std::any_of(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.health.outcome"; }));
    const auto education_outcome = std::find_if(civic_issues.begin(), civic_issues.end(), [](const auto& issue) { return issue.issue_key == "civic.education.outcome"; });
    CHECK(education_outcome != civic_issues.end());
    CHECK(education_outcome->causes.front().find("44%") != std::string::npos);

    AdvisorInputs empty_city_civic{};
    empty_city_civic.population = 0U;
    empty_city_civic.civic_coverage.fill(0.0);
    empty_city_civic.civic_capacity.fill(0.0);
    const auto empty_city_issues = diagnose_advisor_issues(empty_city_civic);
    CHECK(!std::any_of(empty_city_issues.begin(), empty_city_issues.end(), [](const auto& issue) {
        return issue.issue_key.starts_with("civic.");
    }));

    AdvisorSystem advisor(8U);
    AdvisorInputs congestion{};
    congestion.maximum_road_volume_capacity = 0.95;
    auto first = advisor.evaluate(10U, congestion);
    CHECK(first.messages.size() == 1U);
    const auto first_id = first.messages.front().id;
    CHECK(first.messages.front().severity == NotificationSeverity::Warning);
    auto duplicate = advisor.evaluate(11U, congestion);
    CHECK(duplicate.messages.size() == 1U);
    CHECK(duplicate.messages.front().id == first_id);
    CHECK(duplicate.messages.front().created_tick == 10U && duplicate.messages.front().updated_tick == 11U);
    congestion.maximum_road_volume_capacity = 1.30;
    const auto escalated = advisor.evaluate(12U, congestion);
    CHECK(escalated.messages.front().severity == NotificationSeverity::Critical);
    CHECK(escalated.messages.front().trend == AdvisorTrend::Worsening);
    CHECK(escalated.messages.front().headline != first.messages.front().headline);
    CHECK(escalated.messages.front().headline == "Severe road network overload");
    CHECK(escalated.messages.front().body.find("Recommended action:") != std::string::npos);
    CHECK(escalated.messages.front().body.find("optimism") == std::string::npos);
    congestion.maximum_road_volume_capacity = 0.91;
    const auto improving = advisor.evaluate(13U, congestion);
    CHECK(improving.messages.front().trend == AdvisorTrend::Improving);
    congestion.maximum_road_volume_capacity = 0.0;
    const auto grace = advisor.evaluate(14U, congestion);
    CHECK(grace.messages.size() == 1U && grace.messages.front().id == first_id);
    CHECK(notification_signals(grace.messages).size() == 1U);
    CHECK(advisor.evaluate(15U, congestion).messages.empty());
    congestion.maximum_road_volume_capacity = 1.20;
    CHECK(advisor.evaluate(18U, congestion).messages.empty());
    const auto recurred = advisor.evaluate(23U, congestion);
    CHECK(recurred.messages.size() == 1U && recurred.messages.front().id != first_id);

    AdvisorSystem deterministic_a;
    AdvisorSystem deterministic_b;
    for (std::uint64_t tick = 0; tick < 32U; ++tick) {
        AdvisorInputs value{};
        value.maximum_road_volume_capacity = tick < 16U ? 1.15 : 0.95;
        value.unemployment = tick % 5U == 0U ? 0.18 : 0.14;
        const auto a = deterministic_a.evaluate(tick, value);
        const auto b = deterministic_b.evaluate(tick, value);
        CHECK(a.messages.size() == b.messages.size());
        for (std::size_t index = 0; index < a.messages.size(); ++index) {
            CHECK(a.messages[index].id == b.messages[index].id);
            CHECK(a.messages[index].issue_key == b.messages[index].issue_key);
            CHECK(a.messages[index].headline == b.messages[index].headline);
            CHECK(a.messages[index].body == b.messages[index].body);
            CHECK(a.messages[index].trend == b.messages[index].trend);
        }
    }

    AdvisorSystem notification_advisor;
    const auto notification_snapshot = notification_advisor.evaluate(1U, inputs);
    const auto signals = notification_signals(notification_snapshot.messages);
    NotificationCenter notification_center;
    CHECK(notification_center.evaluate(1U, signals).created == signals.size());
    CHECK(notification_center.evaluate(2U, signals).created == 0U);
    CHECK(notification_center.history().size() == signals.size());

    NewsFeed news;
    NewsInputs news_inputs{};
    news_inputs.population = 999U;
    CHECK(news.evaluate(1U, news_inputs).items.empty());
    news_inputs.population = 1'000U;
    CHECK(news.evaluate(2U, news_inputs).items.size() == 1U);
    CHECK(news.history().size() == 1U);
    for (std::uint64_t tick = 3U; tick < 20U; ++tick) (void)news.evaluate(tick, news_inputs);
    CHECK(news.history().size() == 1U);
    news_inputs.minimum_utility_service = 0.40;
    (void)news.evaluate(20U, news_inputs);
    CHECK(news.history().size() == 2U);
    CHECK(news.history().back().related_issue_key == "utility.crisis");
    news_inputs.minimum_utility_service = 0.90;
    (void)news.evaluate(21U, news_inputs);
    CHECK(news.history().size() == 3U);
    CHECK(news.history().back().headline.find("Restored") != std::string::npos);

    NewsFeed staged_news;
    NewsInputs staged_inputs{};
    (void)staged_news.evaluate(0U, staged_inputs);
    staged_inputs.maximum_road_volume_capacity = 0.95;
    (void)staged_news.evaluate(1U, staged_inputs);
    CHECK(staged_news.history().size() == 1U);
    CHECK(staged_news.history().back().importance == NotificationSeverity::Notice);
    const auto light_congestion_headline = staged_news.history().back().headline;
    staged_inputs.maximum_road_volume_capacity = 1.20;
    (void)staged_news.evaluate(2U, staged_inputs);
    CHECK(staged_news.history().size() == 2U);
    CHECK(staged_news.history().back().importance == NotificationSeverity::Warning);
    CHECK(staged_news.history().back().headline != light_congestion_headline);
    staged_inputs.maximum_road_volume_capacity = 1.40;
    (void)staged_news.evaluate(3U, staged_inputs);
    CHECK(staged_news.history().size() == 3U);
    CHECK(staged_news.history().back().importance == NotificationSeverity::Critical);
    CHECK(staged_news.history().back().headline == "Severe Road Network Overload");
    CHECK(staged_news.history().back().summary.find("stationary") != std::string::npos);
    (void)staged_news.evaluate(4U, staged_inputs);
    CHECK(staged_news.history().size() == 3U);
    staged_inputs.maximum_road_volume_capacity = 0.50;
    (void)staged_news.evaluate(5U, staged_inputs);
    CHECK(staged_news.history().size() == 4U);
    CHECK(staged_news.history().back().importance == NotificationSeverity::Info);

    NewsFeed expanded_news;
    NewsInputs expanded_inputs{};
    (void)expanded_news.evaluate(0U, expanded_inputs);
    expanded_inputs.rail_unmet_demand = 0.60;
    expanded_inputs.labor_shortage = 0.50;
    expanded_inputs.commuting_burden = 0.97;
    expanded_inputs.healthcare_capacity = 0.15;
    expanded_inputs.education_capacity = 0.15;
    (void)expanded_news.evaluate(1U, expanded_inputs);
    const auto has_news = [&expanded_news](std::string_view key) {
        return std::any_of(expanded_news.history().begin(),
            expanded_news.history().end(), [key](const auto& item) {
                return item.related_issue_key == key;
            });
    };
    CHECK(has_news("rail.overcrowding"));
    CHECK(has_news("economy.labor_shortage"));
    CHECK(has_news("transport.commuting_burden"));
    CHECK(has_news("civic.healthcare.capacity"));
    CHECK(has_news("civic.education.capacity"));

    NewsFeed bounded_news(8U, 2U);
    NewsInputs bounded_inputs{};
    (void)bounded_news.evaluate(0U, bounded_inputs);
    for (std::uint64_t id = 1U; id <= 64U; ++id) {
        const std::array active{NewsEventState{id, "Bounded event"}};
        bounded_inputs.active_events = active; (void)bounded_news.evaluate(id * 2U - 1U, bounded_inputs);
        bounded_inputs.active_events = {}; (void)bounded_news.evaluate(id * 2U, bounded_inputs);
        CHECK(bounded_news.history().size() <= 8U);
    }

    NewsFeed news_a;
    NewsFeed news_b;
    std::array<NewsEventState, 1> event{{{7U, "Industrial Boom"}}};
    for (std::uint64_t tick = 0U; tick < 24U; ++tick) {
        NewsInputs value{};
        value.population = tick * 100U;
        value.maximum_road_volume_capacity = tick >= 4U && tick < 12U ? 1.20 : 0.50;
        value.active_events = tick >= 6U && tick < 10U ? std::span<const NewsEventState>{event} : std::span<const NewsEventState>{};
        const auto a = news_a.evaluate(tick, value);
        const auto b = news_b.evaluate(tick, value);
        CHECK(a.items.size() == b.items.size());
        for (std::size_t index = 0; index < a.items.size(); ++index) {
            CHECK(a.items[index].id == b.items[index].id);
            CHECK(a.items[index].headline == b.items[index].headline);
            CHECK(a.items[index].created_tick == b.items[index].created_tick);
        }
    }

    game::GameSession session;
    const auto authoritative_before = session.state_hash();
    (void)deterministic_a.evaluate(100U, inputs);
    (void)news_a.evaluate(100U, news_inputs);
    CHECK(session.state_hash() == authoritative_before);
}

void production_ui_long_run_tests() {
    using namespace metroplex;
    using namespace ui;
    HistoryStore history(128U, 8U);
    NotificationCenter notifications(32U, 5U, 64U);
    DataViewCache data;
    ToolSession tool;
    const std::array<world::ChunkCoord, 4> chunks{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
    std::array<double, 4> values{};
    std::array<double, HistoryMetricCount> sample{};
    for (std::uint64_t tick = 0U; tick < 10'000U; ++tick) {
        tool.activate(static_cast<ToolMode>(tick % 11U), static_cast<std::uint32_t>(tick % 5U));
        tool.begin_gesture(); tool.update_preview(tick % 7U != 0U, static_cast<double>(tick % 1000U), tick % 7U == 0U ? "reason.invalid_location" : "");
        if (tick % 3U == 0U) (void)tool.cancel(); else tool.finish_gesture();
        for (std::size_t index = 0U; index < values.size(); ++index) values[index] = static_cast<double>((tick + index) % 1000U);
        (void)data.update(DataMetric::PopulationDensity, chunks, values, tick / 8U, tick);
        sample[static_cast<std::size_t>(HistoryMetric::Population)] = static_cast<double>(tick);
        (void)history.record(tick, sample);
        if (tick % 8U == 0U) {
            std::vector<NotificationSignal> signals;
            if (tick % 64U < 32U) signals.push_back({"traffic.congestion", NotificationCategory::Traffic,
                NotificationSeverity::Warning, "Congestion", "Capacity", "Add route", {.data_view = DataMetric::Congestion}});
            (void)notifications.evaluate(tick, signals);
        }
        if (tick % 500U == 0U) CHECK(build_production_ui_layout(1920U, 1080U, UiScreen::City, true).valid(1920U, 1080U));
    }
    CHECK(history.samples().size() == history.capacity());
    CHECK(notifications.history().size() <= 64U);
    CHECK(notifications.visible().size() <= 5U);
    CHECK(data.samples().size() == chunks.size());
    CHECK(tool.generation > 9'000U);
}

void hydrology_and_water_tests() {
    using namespace metroplex;
    using namespace terrain;
    const HydrologyConfig default_hydrology{};
    CHECK(water_accumulation_threshold(TerrainFixture::Rolling, default_hydrology) ==
        default_hydrology.major_river_accumulation * 4U);
    CHECK(water_accumulation_threshold(TerrainFixture::Rolling, default_hydrology, true) ==
        default_hydrology.major_river_accumulation * 8U);
    CHECK(water_accumulation_threshold(TerrainFixture::RiverValley, default_hydrology) ==
        default_hydrology.river_accumulation);
    CHECK(water_accumulation_threshold(TerrainFixture::Flat, default_hydrology) ==
        std::numeric_limits<std::uint64_t>::max());
    {
        TerrainConfig startup{};
        startup.resolution = 33U;
        startup.sample_spacing = 0.5;
        // Use an authored continuous river fixture for render-mesh seam and
        // slope validation. Generic Rolling D8 headwater cells intentionally
        // remain simulation-only because drawing them as quads creates the
        // broken blue staircase artifact.
        startup.fixture = TerrainFixture::RiverValley;
        startup.seed = 5567949226808200280ULL;
        startup.amplitude = 4.0;
        TerrainHeightfield field(startup);
        field.update_residency(5.5, 4.0, 2U);
        const auto hydro = HydrologySnapshot::build(field);
        CHECK(hydro.validate());
        const auto water = WaterGeographySnapshot::build(field, hydro);
        CHECK(water.validate());
        graphics::TerrainRenderPageCache terrain;
        const auto first = terrain.synchronize(field, &hydro, 2U, 1U, 0U, &water);
        CHECK(first.pages_created > 0U);
        CHECK(terrain.pages().front()->visual_values.size() == terrain.pages().front()->mesh.vertices.size());
        graphics::WaterRenderPageCache water_pages;
        const auto rebuilt = water_pages.rebuild_resident(field, hydro, &water);
        CHECK(rebuilt.pages_created > 0U);
        std::unordered_map<std::uint64_t, float> water_vertex_levels;
        std::size_t shared_water_vertices = 0;
        std::size_t sloped_water_cells = 0;
        for (const auto* render_page : water_pages.pages()) {
            CHECK(render_page->source_resolution == startup.resolution);
            for (const auto& vertex : render_page->mesh.vertices) {
                const auto x = static_cast<std::int32_t>(std::llround(vertex.position[0] / startup.sample_spacing));
                const auto z = static_cast<std::int32_t>(std::llround(vertex.position[2] / startup.sample_spacing));
                const auto key = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U) |
                    static_cast<std::uint32_t>(z);
                const auto [found, inserted] = water_vertex_levels.emplace(key, vertex.position[1]);
                CHECK(inserted || std::abs(found->second - vertex.position[1]) < 1.0e-5F);
                if (!inserted) ++shared_water_vertices;
            }
            for (std::size_t vertex = 0; vertex + 3U < render_page->mesh.vertices.size(); vertex += 4U) {
                const auto [low, high] = std::minmax({
                    render_page->mesh.vertices[vertex].position[1],
                    render_page->mesh.vertices[vertex + 1U].position[1],
                    render_page->mesh.vertices[vertex + 2U].position[1],
                    render_page->mesh.vertices[vertex + 3U].position[1]});
                if (high - low > 1.0e-5F) ++sloped_water_cells;
            }
        }
        CHECK(shared_water_vertices > 0U);
        CHECK(sloped_water_cells > 0U);
        const auto still = water_pages.rebuild_resident(field, hydro, &water);
        CHECK(still.pages_created == 0U && still.pages_updated == 0U);
        const auto visual_again = terrain.synchronize(field, &hydro, 2U, 1U, 0U, &water);
        CHECK(visual_again.pages_created == 0U && visual_again.gpu_upload_bytes == 0U);
    }
    TerrainConfig flat_config{};
    flat_config.fixture = TerrainFixture::Flat;
    flat_config.sample_spacing = 1.0;
    TerrainHeightfield flat(flat_config);
    flat.ensure_resident({0, 0});
    flat.ensure_resident({1, 0});
    flat.ensure_resident({0, 1});
    flat.ensure_resident({1, 1});
    const std::array<TerrainPageCoord, 4> pages{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
    const auto hydrology_a = HydrologySnapshot::build(flat, pages);
    const auto hydrology_b = HydrologySnapshot::build(flat, pages);
    CHECK(hydrology_a.validate());
    CHECK(hydrology_a.state_hash() == hydrology_b.state_hash());
    CHECK(hydrology_a.find(32, 8) != nullptr);
    CHECK(hydrology_a.find(33, 8) != nullptr);
    CHECK(hydrology_a.find(32, 8)->downstream >= 0 || hydrology_a.find(32, 8)->sink != HydrologySinkKind::Draining);
    CHECK(hydrology_a.metrics().watersheds > 0U);


    TerrainConfig rolling_config{};
    rolling_config.fixture = TerrainFixture::Rolling;
    rolling_config.sample_spacing = 1.0;
    TerrainHeightfield rolling(rolling_config);
    rolling.ensure_resident({0, 0});
    rolling.ensure_resident({1, 0});
    const auto rolling_hydrology = HydrologySnapshot::build(rolling);
    CHECK(rolling_hydrology.validate());
    CHECK(rolling_hydrology.metrics().cells == 65U * 33U);
    for (const auto& segment : rolling_hydrology.river_segments()) {
        CHECK(segment.accumulation >= rolling_hydrology.config().stream_accumulation);
    }
    HydrologySystem system;
    system.rebuild(rolling);
    const std::array<TerrainPageCoord, 1> nearby_pages{{{0, 0}}};
    system.rebuild(rolling, nearby_pages);
    CHECK(system.snapshot().validate());
    CHECK(system.update_metrics().resident_pages == 1U);
    const auto edit = apply_terrain_brush(rolling, {TerrainEditOperation::RaiseLower, 8.0, 8.0, 2.0, 1.0, 0.0, TerrainBrushFalloff::Constant});
    CHECK(edit.success);
    system.rebuild_after_terrain_edit(rolling, edit.changed_pages);
    CHECK(system.snapshot().validate());
    CHECK(system.update_metrics().changed_pages == edit.changed_pages.size());
    CHECK(system.update_metrics().recomputed_cells > 0U);

    graphics::WaterRenderPageCache water_pages;
    const auto first_water = water_pages.upsert(rolling, {0, 0}, rolling_hydrology);
    const auto second_water = water_pages.upsert(rolling, {1, 0}, rolling_hydrology);
    CHECK(first_water.pages_created == 1U);
    CHECK(water_pages.pages().size() == 2U);
    CHECK(first_water.indices + second_water.indices == 0U);
    CHECK(!graphics::water_body_renderable(TerrainFixture::Rolling, WaterBodyType::River));
    CHECK(!graphics::water_body_renderable(TerrainFixture::Ridge, WaterBodyType::River));
    CHECK(graphics::water_body_renderable(TerrainFixture::Coastal, WaterBodyType::Ocean));
    CHECK(graphics::water_body_renderable(TerrainFixture::RiverValley, WaterBodyType::River));
    rolling.ensure_resident({0, 1});
    const std::array<TerrainPageCoord, 1> extra_page{{{0, 1}}};
    const auto extra_hydrology = HydrologySnapshot::build(rolling, extra_page);
    water_pages.upsert(rolling, {0, 1}, extra_hydrology);
    CHECK(water_pages.pages().size() == 3U);
    rolling.release({0, 1});
    CHECK(water_pages.retain(rolling).pages_destroyed == 1U);
    CHECK(water_pages.pages().size() == 2U);
    const auto still_water = water_pages.upsert(rolling, {0, 0}, rolling_hydrology);
    CHECK(still_water.pages_updated == 0U && still_water.pages_created == 0U);

    CHECK(!classify_water_sample(TerrainFixture::Rolling, 0.0, -1.0F, 0, 8, 0).water);
    const auto rolling_stream = classify_water_sample(TerrainFixture::Rolling, 0.0, 1.0F, 8, 8, 0);
    CHECK(rolling_stream.water && rolling_stream.type == WaterBodyType::River);
    CHECK(!classify_water_sample(TerrainFixture::RiverValley, 0.0, 8.0F, 128, 8, 0).water);
    CHECK(classify_water_sample(TerrainFixture::RiverValley, 0.0, 1.5F, 8, 8, 0).water);
    const auto valley_standing_water = classify_water_sample(
        TerrainFixture::RiverValley, 0.0, -1.0F, 0, 8, 0);
    CHECK(valley_standing_water.water && valley_standing_water.type == WaterBodyType::River);
    const auto coastal_ocean = classify_water_sample(TerrainFixture::Coastal, 0.0, -1.0F, 0, 8, -4);
    CHECK(coastal_ocean.water && coastal_ocean.type == WaterBodyType::Ocean);
    const auto coastal_lake = classify_water_sample(TerrainFixture::Coastal, 0.0, -1.0F, 0, 8, 4);
    CHECK(coastal_lake.water && coastal_lake.type == WaterBodyType::Lake);
    const auto rolling_water = WaterGeographySnapshot::build(rolling, rolling_hydrology);
    CHECK(rolling_water.validate());
    if (!rolling_water.cells().empty()) {
        const auto& cell = rolling_water.cells().front();
        const auto on_water = rolling_water.shoreline(cell.global_x, cell.global_z, 8);
        CHECK(on_water.near_water && on_water.type == cell.type);
        CHECK(std::abs(on_water.proximity01) < 1.0e-6F);
        CHECK(rolling_water.covers(cell.global_x, cell.global_z));
    }
    graphics::TerrainRenderPageCache rolling_visual;
    rolling_visual.synchronize(rolling, &rolling_hydrology, 0U, 1U, 0U, &rolling_water);
    CHECK(!rolling_visual.pages().empty());

    water::WaterNetwork water_network;
    CHECK(water_network.add_node({1, 0.0, 0.0}));
    CHECK(water_network.add_node({2, 1.0, 0.0}));
    CHECK(water_network.add_node({3, 2.0, 0.0}));
    CHECK(water_network.add_pipe({1, 1, 2, 100.0, true}));
    CHECK(water_network.add_pipe({2, 2, 3, 25.0, true}));
    CHECK(water_network.add_source({1, 1, water::WaterSourceType::Reservoir, 100.0, 1.0}));
    CHECK(water_network.add_demand({1, 3, 100, 40.0}));
    CHECK(water_network.validate());
    const auto water_result = water_network.solve();
    CHECK(std::abs(water_result.delivered - 25.0) < 1.0e-9);
    CHECK(std::abs(water_result.unmet_demand - 15.0) < 1.0e-9);
    CHECK(water_result.served_population == 0U);
    CHECK(std::abs(water_result.conservation_residual) < 1.0e-9);

    water::SewageNetwork sewage;
    CHECK(sewage.add_node({1, 0.0, 0.0}));
    CHECK(sewage.add_node({2, 1.0, 0.0}));
    CHECK(sewage.add_pipe({1, 1, 2, 30.0, true}));
    CHECK(sewage.add_treatment({1, 2, 20.0}));
    CHECK(sewage.add_generation(1, 1, 25.0));
    CHECK(sewage.validate());
    const auto sewage_result = sewage.solve();
    CHECK(std::abs(sewage_result.generated - 25.0) < 1.0e-9);
    CHECK(std::abs(sewage_result.collected - 20.0) < 1.0e-9);
    CHECK(std::abs(sewage_result.treated - 20.0) < 1.0e-9);
    CHECK(std::abs(sewage_result.unhandled - 5.0) < 1.0e-9);
    CHECK(std::abs(sewage_result.conservation_residual) < 1.0e-9);

    water::WaterNetwork treated_water;
    CHECK(treated_water.add_node({1, 0.0, 0.0}));
    CHECK(treated_water.add_node({2, 1.0, 0.0}));
    CHECK(treated_water.add_pipe({1, 1, 2, 100.0, true}));
    CHECK(treated_water.add_source({1, 1, water::WaterSourceType::Reservoir, 100.0, 1.0}));
    CHECK(treated_water.add_treatment({1, 1, 40.0}));
    CHECK(treated_water.add_demand({1, 2, 40, 80.0, {40.0, 20.0, 20.0}}));
    const auto treated_water_result = treated_water.solve();
    CHECK(std::abs(treated_water_result.available_supply - 40.0) < 1.0e-9);
    CHECK(std::abs(treated_water_result.delivered - 40.0) < 1.0e-9);
    CHECK(std::abs(treated_water_result.delivered_by_category[0] - 20.0) < 1.0e-9);
    CHECK(treated_water_result.connected_components == 1U);

    water::SewageNetwork split_sewage;
    CHECK(split_sewage.add_node({1, 0.0, 0.0}));
    CHECK(split_sewage.add_node({2, 1.0, 0.0}));
    CHECK(split_sewage.add_pipe({1, 1, 2, 100.0, true}));
    CHECK(split_sewage.add_treatment({1, 2, 100.0, 100.0, 20.0, true}));
    CHECK(split_sewage.add_generation(1, 1, 50.0));
    const auto split_sewage_result = split_sewage.solve();
    CHECK(std::abs(split_sewage_result.collected - 50.0) < 1.0e-9);
    CHECK(std::abs(split_sewage_result.treated - 20.0) < 1.0e-9);
    CHECK(std::abs(split_sewage_result.untreated - 30.0) < 1.0e-9);
    CHECK(std::abs(split_sewage_result.unhandled - 30.0) < 1.0e-9);

    water::WaterNetwork disconnected_water;
    CHECK(disconnected_water.add_node({1, 0.0, 0.0}));
    CHECK(disconnected_water.add_node({2, 1.0, 0.0}));
    CHECK(disconnected_water.add_source({1, 1, water::WaterSourceType::Reservoir, 100.0, 1.0}));
    CHECK(disconnected_water.add_demand({1, 2, 50, 50.0}));
    CHECK(disconnected_water.solve().delivered == 0.0);
    water::SewageNetwork disconnected_sewage;
    CHECK(disconnected_sewage.add_node({1, 0.0, 0.0}));
    CHECK(disconnected_sewage.add_node({2, 1.0, 0.0}));
    CHECK(disconnected_sewage.add_treatment({1, 2, 100.0}));
    CHECK(disconnected_sewage.add_generation(1, 1, 50.0));
    CHECK(disconnected_sewage.solve().collected == 0.0);

    world::ChunkWorld population_world({1'000, 4, 0xBADA55});
    water::WaterNetwork population_water;
    water::SewageNetwork population_sewage;
    const std::uint64_t source_node = 0xF000000000000001ULL;
    const std::uint64_t treatment_node = 0xF000000000000002ULL;
    CHECK(population_water.add_node({source_node, -1.0, -1.0}));
    CHECK(population_sewage.add_node({treatment_node, 2.0, 2.0}));
    CHECK(population_water.add_source({1, source_node, water::WaterSourceType::Reservoir, 600.0, 1.0}));
    CHECK(population_sewage.add_treatment({1, treatment_node, 400.0}));
    for (const auto& chunk : population_world.chunks()) {
        const auto node = water::chunk_utility_node_id(chunk.coord());
        CHECK(population_water.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)}));
        CHECK(population_sewage.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)}));
        CHECK(population_water.add_pipe({node, source_node, node, 1'000.0, true}));
        CHECK(population_sewage.add_pipe({node, node, treatment_node, 1'000.0, true}));
    }
    water::PopulationUtilityLoop population_loop(population_world, population_water, population_sewage,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = 8});
    CHECK(population_loop.update(0, true));
    CHECK(population_loop.services().size() == population_world.chunks().size());
    CHECK(std::abs(population_water.metrics().total_demand - 1'000.0) < 1.0e-9);
    CHECK(std::abs(population_water.metrics().delivered - 600.0) < 1.0e-9);
    CHECK(std::abs(population_sewage.metrics().generated - 480.0) < 1.0e-9);
    CHECK(std::abs(population_sewage.metrics().treated - 400.0) < 1.0e-9);
    CHECK(std::abs(population_sewage.metrics().unhandled - 80.0) < 1.0e-9);
    std::size_t served_chunks = 0U; std::size_t partial_chunks = 0U; std::size_t unserved_chunks = 0U;
    for (const auto& service : population_loop.services()) {
        if (service.water_category == water::WaterServiceCategory::Served) ++served_chunks;
        else if (service.water_category == water::WaterServiceCategory::PartiallyServed) ++partial_chunks;
        else ++unserved_chunks;
    }
    CHECK(served_chunks > 0U && partial_chunks > 0U && unserved_chunks > 0U);
    const auto before_population_hash = population_loop.state_hash();
    CHECK(!population_loop.update(1));
    CHECK(population_loop.metrics().service_state_age == 1U);
    CHECK(population_loop.update(8));
    CHECK(population_loop.state_hash() == before_population_hash);
    CHECK(population_world.set_chunk_population({0, 0}, 500));
    CHECK(population_loop.update(9));
    CHECK(population_water.metrics().total_demand > 1'000.0);
    CHECK(population_water.metrics().delivered <= population_water.metrics().total_demand + 1.0e-9);
    CHECK(population_sewage.metrics().generated <= population_water.metrics().delivered * 0.8 + 1.0e-9);
    CHECK(population_loop.metrics().state_hash == population_loop.state_hash());
    CHECK(population_world.set_chunk_population({0, 0}, 0));
    CHECK(population_loop.update(10));
    for (const auto& service : population_loop.services()) if (service.chunk == world::ChunkCoord{0, 0}) {
        CHECK(service.water_demand == 0.0);
        CHECK(service.water_service_ratio == 1.0);
        CHECK(service.sewage_generated == 0.0);
    }
    CHECK(water::chunk_utility_node_id({3, -7}) == water::chunk_utility_node_id({3, -7}));
    CHECK(population_water.set_source_capacity(1, 0.0));
    CHECK(population_loop.update(11, true));
    CHECK(population_water.metrics().delivered == 0.0);
    CHECK(population_sewage.metrics().generated == 0.0);
    CHECK(population_water.set_source_capacity(1, 600.0));
    CHECK(population_sewage.set_treatment_capacity(1, 400.0));
    CHECK(population_loop.update(12, true));
    const auto stable_water_memory = population_water.memory_bytes();
    const auto stable_sewage_memory = population_sewage.memory_bytes();
    for (std::uint64_t tick = 13; tick < 10'013; ++tick) {
        if (tick % 512U == 0U) CHECK(population_world.set_chunk_population({1, 0}, (tick / 512U) % 2U == 0U ? 300U : 100U));
        (void)population_loop.update(tick);
    }
    CHECK(population_loop.metrics().solve_count > 1U);
    CHECK(population_loop.metrics().max_service_state_age <= 7U);
    CHECK(population_water.memory_bytes() == stable_water_memory);
    CHECK(population_sewage.memory_bytes() == stable_sewage_memory);
    CHECK(population_water.metrics().conservation_residual < 1.0e-9);
    CHECK(population_sewage.metrics().conservation_residual < 1.0e-9);
    for (const auto& service : population_loop.services()) {
        CHECK(std::isfinite(service.water_demand) && std::isfinite(service.water_delivered));
        CHECK(std::isfinite(service.sewage_generated) && std::isfinite(service.sewage_collected));
    }
    CHECK(population_sewage.set_treatment_capacity(1, 0.0));
    CHECK(population_loop.update(10'014, true));
    CHECK(population_water.metrics().delivered > 0.0);
    CHECK(population_sewage.metrics().unhandled > 0.0);
    bool saw_sewage_service_shortage = false;
    for (const auto& service : population_loop.services()) {
        if (service.sewage_generated <= 0.0) continue;
        CHECK(service.sewage_service_ratio >= 0.0 && service.sewage_service_ratio <= 1.0);
        if (service.sewage_service_ratio < 1.0) saw_sewage_service_shortage = true;
    }
    CHECK(saw_sewage_service_shortage);

    world::ChunkWorld office_utility_world({1'000, 1, 0x0FF1CE});
    water::WaterNetwork office_water;
    water::SewageNetwork office_sewage;
    const auto office_node = water::chunk_utility_node_id(office_utility_world.chunks()[0].coord());
    CHECK(office_water.add_node({office_node, 0.0, 0.0}));
    CHECK(office_sewage.add_node({office_node, 0.0, 0.0}));
    CHECK(office_water.add_source({1, office_node, water::WaterSourceType::Reservoir, 10'000.0, 1.0}));
    CHECK(office_sewage.add_treatment({1, office_node, 10'000.0}));
    water::PopulationUtilityLoop office_loop(office_utility_world, office_water, office_sewage);
    std::vector<water::PopulationUtilityDemandInput> office_inputs(1);
    office_inputs[0].office_activity = 100.0;
    office_loop.set_demand_inputs(office_inputs);
    CHECK(office_loop.update(0, true));
    CHECK(office_water.metrics().total_demand > 1'000.0);
    CHECK(office_water.set_source_capacity(1, 10.0));
    CHECK(office_loop.update(1, true));
    CHECK(office_water.metrics().unmet_demand > 0.0);
    CHECK(office_loop.services()[0].water_service_ratio < 1.0);
}
}

void power_utility_tests() {
    using namespace metroplex;
    power::PowerNetwork network;
    for (std::uint64_t id = 1; id <= 4; ++id) CHECK(network.add_node({id, static_cast<double>(id), 0.0}));
    CHECK(network.add_line({1, 1, 2, 100.0, true, true}));
    CHECK(network.add_line({2, 2, 3, 40.0, true, true}));
    CHECK(network.add_generator({1, 1, power::PowerGeneratorType::Baseload, 100.0, true}));
    CHECK(network.add_demand({1, 3, 60, 60.0, 0.0, 0.0, 60.0}));
    CHECK(network.add_demand({2, 4, 50, 50.0, 0.0, 0.0, 50.0}));
    CHECK(network.validate());
    const auto line_bottleneck = network.solve();
    CHECK(std::abs(line_bottleneck.delivered - 40.0) < 1.0e-9);
    CHECK(std::abs(line_bottleneck.unserved - 70.0) < 1.0e-9);
    CHECK(line_bottleneck.islands.size() == 2U);
    CHECK(line_bottleneck.max_line_utilization <= 1.0 + 1.0e-9);
    CHECK(line_bottleneck.generation_residual < 1.0e-9);
    CHECK(line_bottleneck.demand_residual < 1.0e-9);
    const auto first_hash = line_bottleneck.state_hash;
    CHECK(network.solve().state_hash == first_hash);
    CHECK(network.add_generator({2, 4, power::PowerGeneratorType::Variable, 50.0, true}));
    CHECK(network.solve().delivered == 90.0);
    CHECK(network.set_line_enabled(2, false));
    const auto split = network.solve();
    CHECK(split.islands.size() == 3U);
    CHECK(split.delivered == 50.0);
    CHECK(network.set_line_enabled(2, true));
    CHECK(network.set_generator_enabled(1, false));
    const auto generator_outage = network.solve();
    CHECK(generator_outage.available_generation == 50.0);
    CHECK(generator_outage.delivered == 50.0);
    CHECK(generator_outage.unserved == 60.0);
    CHECK(network.set_generator_enabled(1, true));

    power::PowerNetwork removable_power;
    CHECK(removable_power.add_node({1U, 0.0, 0.0}));
    CHECK(removable_power.add_node({2U, 10.0, 0.0}));
    CHECK(removable_power.add_line({1U, 1U, 2U, 100.0, true, true}));
    CHECK(removable_power.add_generator(
        {1U, 1U, power::PowerGeneratorType::Generic, 100.0, true}));
    CHECK(!removable_power.remove_node(1U));
    CHECK(removable_power.remove_line(1U));
    CHECK(removable_power.remove_generator(1U));
    CHECK(removable_power.remove_node(1U) && removable_power.validate());

    world::ChunkWorld world({1'000, 4, 0xE1EC7});
    economy::AggregateEconomy economy(world);
    CHECK(economy.tick(0, economy::EconomyMode::Lod).stable);
    power::PowerNetwork population_power;
    const auto generator_node = 0xE000000000000001ULL;
    CHECK(population_power.add_node({generator_node, -1.0, -1.0}));
    CHECK(population_power.add_generator({1, generator_node, power::PowerGeneratorType::Generic, 1'500.0, true}));
    for (const auto& chunk : world.chunks()) {
        const auto node = power::chunk_power_node_id(chunk.coord());
        CHECK(population_power.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)}));
        CHECK(population_power.add_line({node, generator_node, node, 1'500.0, true, true}));
    }
    power::PopulationPowerLoop population_loop(world, population_power, &economy,
        {.residential_per_person = 1.0, .services_per_employment = 0.25, .manufacturing_per_employment = 0.30, .solve_period_ticks = 8});
    CHECK(population_loop.update(0, true));
    CHECK(population_power.metrics().total_demand >= 1'000.0);
    CHECK(population_power.metrics().delivered <= population_power.metrics().total_demand + 1.0e-9);
    const auto before_demand = population_power.metrics().total_demand;
    CHECK(!population_loop.update(1));
    CHECK(population_loop.metrics().service_state_age == 1U);
    CHECK(world.set_chunk_population({0, 0}, 500));
    CHECK(population_loop.update(2));
    CHECK(population_power.metrics().total_demand > before_demand);
    CHECK(world.set_chunk_population({0, 0}, 0));
    CHECK(population_loop.update(3));
    for (const auto& service : population_loop.services()) if (service.chunk == world::ChunkCoord{0, 0}) {
        CHECK(service.residential_demand == 0.0);
        CHECK(service.service_ratio >= 0.0 && service.service_ratio <= 1.0);
    }
    CHECK(population_power.set_line_enabled(1, false));
    CHECK(population_loop.update(4));
    CHECK(population_power.metrics().unserved > 0.0);
    CHECK(population_power.set_line_enabled(1, true));
    CHECK(population_loop.update(5));
    CHECK(population_power.metrics().unserved < population_power.metrics().total_demand);
    const auto before_memory = population_power.memory_bytes();
    for (std::uint64_t tick = 6; tick < 10'006; ++tick) {
        if (tick % 512U == 0U) CHECK(world.set_chunk_population({1, 0}, (tick / 512U) % 2U == 0U ? 300U : 100U));
        if (tick % 1'024U == 0U) CHECK(population_power.set_generator_enabled(1, false));
        if (tick % 1'024U == 16U) CHECK(population_power.set_generator_enabled(1, true));
        (void)population_loop.update(tick);
    }
    CHECK(population_loop.metrics().solve_count > 1U);
    CHECK(population_loop.metrics().max_service_state_age <= 7U);
    CHECK(population_power.memory_bytes() == before_memory);
    CHECK(population_power.metrics().generation_residual < 1.0e-9);
    CHECK(population_power.metrics().demand_residual < 1.0e-9);
    for (const auto& service : population_loop.services()) {
        CHECK(std::isfinite(service.demand) && std::isfinite(service.delivered));
        CHECK(service.delivered >= 0.0 && service.delivered <= service.demand + 1.0e-9);
    }
    // PowerNetwork solve metrics are derived and therefore intentionally not
    // part of its persistent state.  A city load must force the restored loop
    // once before the first HUD snapshot or development tick.
    const auto saved_power_network = population_power.capture_persistent_state();
    const auto saved_power_loop = population_loop.capture_persistent_state();
    power::PowerNetwork restored_power;
    CHECK(restored_power.restore_persistent_state(saved_power_network));
    power::PopulationPowerLoop restored_power_loop(world, restored_power, &economy,
        saved_power_loop.config);
    CHECK(restored_power_loop.restore_persistent_state(saved_power_loop));
    CHECK(restored_power.metrics().total_demand == 0.0);
    CHECK(restored_power_loop.update(10'006U, true));
    CHECK(restored_power.metrics().total_demand > 0.0);
    CHECK(restored_power.metrics().delivered <=
        restored_power.metrics().total_demand + 1.0e-9);
}

void infrastructure_feedback_tests() {
    using namespace metroplex;
    using economy::EconomyMode;
    const world::WorldConfig world_config{4'000, 4, 1234};
    world::ChunkWorld world(world_config);
    std::vector<economy::InfrastructureServiceInput> full_services(world.chunks().size());
    for (std::size_t index = 0; index < full_services.size(); ++index) full_services[index].chunk = world.chunks()[index].coord();

    auto feedback_config = economy::EconomyConfig{};
    feedback_config.infrastructure_feedback.enabled = true;
    feedback_config.infrastructure_feedback.minimum_productivity = 0.40;
    feedback_config.infrastructure_feedback.degradation_rate = 0.25;
    feedback_config.infrastructure_feedback.recovery_rate = 0.10;
    economy::AggregateEconomy baseline(world);
    economy::AggregateEconomy full_service(world, feedback_config);
    full_service.set_infrastructure_services(full_services, 1, 0);
    baseline.tick(0, EconomyMode::AllHotReference);
    full_service.tick(0, EconomyMode::AllHotReference);
    const auto baseline_totals = baseline.totals();
    const auto full_totals = full_service.totals();
    CHECK(std::abs(baseline_totals.household_income - full_totals.household_income) < 1.0e-9);
    CHECK(baseline.state_hash() == full_service.state_hash());
    for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) {
        CHECK(std::abs(baseline_totals.production[sector] - full_totals.production[sector]) < 1.0e-9);
        CHECK(std::abs(full_totals.infrastructure_modifier[sector] - 1.0) < 1.0e-9);
        CHECK(full_totals.effective_productivity[sector] > 0.0);
    }

    auto shocked_services = full_services;
    for (auto& service : shocked_services) service.power_service_ratio = 0.0;
    full_service.set_infrastructure_services(shocked_services, 2, 8);
    full_service.tick(1, EconomyMode::AllHotReference);
    const auto first_shock = full_service.totals();
    CHECK(first_shock.infrastructure_condition < 1.0);
    CHECK(first_shock.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)] < 1.0);
    CHECK(first_shock.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)] >= 0.40);
    const auto first_modifier = first_shock.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)];
    full_service.tick(2, EconomyMode::AllHotReference);
    const auto second_modifier = full_service.totals().infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)];
    CHECK(second_modifier <= first_modifier + 1.0e-12);
    CHECK(second_modifier >= 0.40);

    full_service.set_infrastructure_services(full_services, 3, 0);
    full_service.tick(3, EconomyMode::AllHotReference);
    const auto recovering_modifier = full_service.totals().infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)];
    CHECK(recovering_modifier >= second_modifier - 1.0e-12);
    CHECK(recovering_modifier <= 1.0 + 1.0e-12);

    auto partial_services = full_services;
    partial_services[0].power_service_ratio = 0.5;
    partial_services[0].water_service_ratio = 0.5;
    partial_services[0].sewage_service_ratio = 0.25;
    economy::AggregateEconomy partial_service_economy(world, feedback_config);
    partial_service_economy.set_infrastructure_services(partial_services, 4, 2);
    partial_service_economy.tick(0, EconomyMode::AllHotReference);
    const auto partial_chunk = partial_service_economy.chunks()[0];
    const auto expected_condition = std::min(0.45, 0.35 + 0.65 * 0.25);
    CHECK(std::abs(partial_chunk.infrastructure_condition - expected_condition) < 1.0e-12);
    CHECK(partial_chunk.infrastructure_target[static_cast<std::size_t>(economy::Sector::Manufacturing)] <
        partial_chunk.infrastructure_target[static_cast<std::size_t>(economy::Sector::Food)]);
    CHECK(partial_chunk.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)] >= 0.40);
    CHECK(partial_service_economy.totals().infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)] >
        partial_chunk.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)]);

    auto zero_services = full_services;
    zero_services[0].water_service_ratio = 0.0;
    zero_services[0].sewage_service_ratio = 0.0;
    economy::AggregateEconomy zero_service_economy(world, feedback_config);
    zero_service_economy.set_infrastructure_services(zero_services, 5, 3);
    zero_service_economy.tick(0, EconomyMode::AllHotReference);
    const auto zero_chunk = zero_service_economy.chunks()[0];
    CHECK(std::abs(zero_chunk.infrastructure_condition - 0.35) < 1.0e-12);
    CHECK(zero_chunk.infrastructure_modifier[static_cast<std::size_t>(economy::Sector::Manufacturing)] >= 0.40);
    CHECK(zero_service_economy.validate_invariants());

    std::vector<economy::InfrastructureServiceInput> mixed_services = full_services;
    mixed_services[0].power_service_ratio = 0.5;
    mixed_services[0].water_service_ratio = 0.5;
    mixed_services[0].sewage_service_ratio = 0.5;
    economy::AggregateEconomy deterministic_a(world, feedback_config);
    economy::AggregateEconomy deterministic_b(world, feedback_config);
    deterministic_a.set_infrastructure_services(mixed_services, 4, 2);
    deterministic_b.set_infrastructure_services(mixed_services, 4, 2);
    for (std::uint64_t tick = 0; tick < 10'000; ++tick) {
        if (tick == 2'000) {
            for (auto& service : mixed_services) service.power_service_ratio = 1.0;
            deterministic_a.set_infrastructure_services(mixed_services, 5, 0);
            deterministic_b.set_infrastructure_services(mixed_services, 5, 0);
        }
        deterministic_a.tick(tick, EconomyMode::Lod);
        deterministic_b.tick(tick, EconomyMode::Lod);
        CHECK(deterministic_a.validate_invariants());
        CHECK(deterministic_b.validate_invariants());
    }
    CHECK(deterministic_a.state_hash() == deterministic_b.state_hash());
    CHECK(deterministic_a.totals().infrastructure_modifier[0] <= 1.0);
}

void migration_feedback_tests() {
    using namespace metroplex;
    using simulation::MigrationAttractivenessConfig;
    using simulation::MigrationAttractivenessSystem;

    for (const auto source_state : {world::ChunkState::Hot, world::ChunkState::Warm, world::ChunkState::Cold}) {
        for (const auto destination_state : {world::ChunkState::Hot, world::ChunkState::Warm, world::ChunkState::Cold}) {
            world::ChunkWorld world({900, 9, 0xA162026ULL});
            CHECK(world.set_state(world.chunks()[0].coord(), source_state));
            CHECK(world.set_state(world.chunks()[1].coord(), destination_state));
            const auto before = world.total_population();
            const world::PopulationMigrationFlow flow{0, 1, 17};
            const auto result = world.apply_internal_migration(std::span<const world::PopulationMigrationFlow>(&flow, 1));
            CHECK(result.valid);
            CHECK(result.requested_population == 17);
            CHECK(result.applied_population == 17);
            CHECK(result.population_before == before);
            CHECK(result.population_after == before);
            CHECK(world.chunks()[0].aggregate().population + 17 ==
                world::ChunkWorld({900, 9, 0xA162026ULL}).chunks()[0].aggregate().population);
            CHECK(world.validate_invariants());
        }
    }

    world::ChunkWorld invalid_world({100, 2, 0xBADC0DEULL});
    const world::PopulationMigrationFlow invalid_flow{0, 1, 101};
    CHECK(!invalid_world.apply_internal_migration(std::span<const world::PopulationMigrationFlow>(&invalid_flow, 1)).valid);
    CHECK(invalid_world.total_population() == 100);

    world::ChunkWorld external_world({2'000, 2, 0xE17E2A1ULL});
    const auto external_before = external_world.total_population();
    const std::array<world::PopulationExternalMigration, 2> external_changes{{
        {0, 0, 37}, {1, 83, 0}}};
    const auto external_result = external_world.apply_external_migration(external_changes);
    CHECK(external_result.valid);
    CHECK(external_result.applied_in_population == 83);
    CHECK(external_result.applied_out_population == 37);
    CHECK(external_world.total_population() == external_before + 83 - 37);
    CHECK(external_world.validate_invariants());

    // Small cities usually receive external migrants one person at a time. The
    // rounding must converge on the cumulative demographic profile instead of
    // classifying every singleton arrival as a senior with no labor supply.
    world::ChunkWorld singleton_arrival_world({0U, 1U, 0x51A61EULL});
    for (std::uint64_t arrival = 0; arrival < 244U; ++arrival) {
        const world::PopulationExternalMigration change{0U, 1U, 0U};
        CHECK(singleton_arrival_world.apply_external_migration(
            std::span<const world::PopulationExternalMigration>(&change, 1)).valid);
    }
    const auto& singleton_population = singleton_arrival_world.chunks()[0].aggregate();
    CHECK(singleton_population.population == 244U);
    CHECK(singleton_population.child_population == 48U);
    CHECK(singleton_population.working_age_population == 158U);
    CHECK(singleton_population.senior_population == 38U);
    CHECK(singleton_arrival_world.validate_invariants());
    economy::AggregateEconomy singleton_arrival_economy(singleton_arrival_world);
    const economy::JobCapacityInput singleton_jobs{
        singleton_arrival_world.chunks()[0].coord(), 56.0, 0.0, 0.0};
    singleton_arrival_economy.set_job_capacity_inputs(
        std::span<const economy::JobCapacityInput>(&singleton_jobs, 1));
    CHECK(singleton_arrival_economy.tick(0U, economy::EconomyMode::AllHotReference).stable);
    CHECK(singleton_arrival_economy.totals().employment > 0.0);

    // Loading a city created by the old singleton-rounding path repairs the
    // unmistakable all-senior aggregate so the existing save gains workers.
    auto legacy_state = world::ChunkWorld({0U, 1U, 0x1E6AC7ULL}).capture_persistent_state();
    auto& legacy_population = legacy_state.chunks[0].aggregate;
    legacy_state.config.population = 244U;
    legacy_population = {};
    legacy_population.population = 244U;
    legacy_population.working_age_population = 1U;
    legacy_population.senior_population = 243U;
    legacy_population.unemployed = 1U;
    legacy_population.households = 82U;
    legacy_population.high_income = 244U;
    world::ChunkWorld repaired_world({0U, 1U, 0x1E6AC7ULL});
    CHECK(repaired_world.restore_persistent_state(legacy_state));
    CHECK(repaired_world.chunks()[0].aggregate().working_age_population == 158U);
    CHECK(repaired_world.validate_invariants());

    MigrationAttractivenessConfig config{};
    config.enabled = true;
    config.update_period = 1;
    config.global_candidates = 0;
    config.candidate_radius = 3;
    config.maximum_destinations = 2;
    config.employment_weight = 0.0;
    config.income_weight = 0.0;
    config.infrastructure_weight = 1.0;
    config.recovery_rate = 0.50;
    config.degradation_rate = 0.50;
    config.hysteresis_threshold = 0.0;
    config.migration_threshold = 0.05;
    config.maximum_outbound_fraction = 0.25;
    config.maximum_inbound_fraction = 0.50;
    config.working_capacity_fraction = 0.50;

    world::ChunkWorld equal_world({4'000, 4, 0xA77AC7ULL});
    economy::AggregateEconomy equal_economy(equal_world);
    equal_economy.tick(0, economy::EconomyMode::AllHotReference);
    for (auto& chunk : equal_economy.chunks()) chunk.infrastructure_condition = 1.0;
    MigrationAttractivenessSystem equal_system(equal_world.chunks().size(), config);
    const auto equal_metrics = equal_system.tick(0, equal_world, equal_economy);
    CHECK(equal_metrics.updated);
    CHECK(equal_system.last_flows().empty());
    CHECK(equal_metrics.population_conserved);

    world::ChunkWorld attractive_world({4'000, 4, 0xA77AC7ULL});
    economy::AggregateEconomy attractive_economy(attractive_world);
    attractive_economy.tick(0, economy::EconomyMode::AllHotReference);
    for (auto& chunk : attractive_economy.chunks()) chunk.infrastructure_condition = 0.0;
    attractive_economy.chunks()[3].infrastructure_condition = 1.0;
    MigrationAttractivenessSystem attractive_system(attractive_world.chunks().size(), config);
    const auto before_population = attractive_world.total_population();
    const auto attractive_metrics = attractive_system.tick(0, attractive_world, attractive_economy);
    CHECK(attractive_metrics.updated);
    CHECK(attractive_metrics.realized_population == attractive_metrics.desired_population);
    CHECK(attractive_metrics.population_conserved);
    CHECK(attractive_world.total_population() == before_population);
    bool moved_to_attractive = false;
    for (const auto& flow : attractive_system.last_flows()) moved_to_attractive |= flow.destination_index == 3;
    CHECK(moved_to_attractive);
    CHECK(attractive_world.chunks()[3].aggregate().population > 1'000);
    CHECK(attractive_world.validate_invariants());

    MigrationAttractivenessConfig residential_config = config;
    residential_config.maximum_outbound_fraction = 0.0;
    residential_config.external_in_migration_rate = 1.0;
    residential_config.external_out_migration_rate = 1.0;
    residential_config.external_attractiveness_threshold = 0.0;
    world::ChunkWorld residential_world({4'000, 4, 0xA77AC7ULL});
    economy::AggregateEconomy residential_economy(residential_world);
    residential_economy.tick(0, economy::EconomyMode::AllHotReference);
    std::vector<simulation::MigrationResidentialInput> residential_inputs(residential_world.chunks().size());
    for (std::size_t index = 0; index < residential_inputs.size(); ++index) {
        residential_inputs[index].chunk = residential_world.chunks()[index].coord();
        residential_inputs[index].housing_affordability = index == 3 ? 1.0 : 0.0;
        residential_inputs[index].housing_vacancy = index == 3 ? 1.0 : 0.0;
        residential_inputs[index].residential_capacity = index == 3 ? 100'000.0 : 0.0;
        residential_inputs[index].residential_land_value = index == 3 ? 1.0 : 0.0;
        residential_inputs[index].employment_accessibility = index == 3 ? 1.0 : 0.0;
        residential_inputs[index].commute_burden = 0.0;
        residential_inputs[index].civic_outcome = index == 3 ? 1.0 : 0.0;
        residential_inputs[index].local_economic_condition = index == 3 ? 1.0 : 0.0;
    }
    MigrationAttractivenessSystem residential_system(residential_world.chunks().size(), residential_config);
    residential_system.set_residential_inputs(residential_inputs);
    const std::array<std::uint64_t, 4> residential_capacity{0, 0, 0, 100'000};
    const auto residential_before = residential_world.total_population();
    const auto residential_metrics = residential_system.tick(0, residential_world, residential_economy, residential_capacity);
    CHECK(residential_metrics.updated);
    CHECK(residential_metrics.external_in_population > 0 || residential_metrics.external_out_population > 0);
    CHECK(residential_world.total_population() == residential_before + residential_metrics.external_in_population - residential_metrics.external_out_population);
    CHECK(residential_system.states()[3].desired_in_migration >= residential_system.states()[3].realized_in_migration);
    CHECK(residential_world.validate_invariants());

    world::ChunkWorld empty_world({0U, 1U, 0xE4B7U});
    economy::AggregateEconomy empty_economy(empty_world);
    empty_economy.tick(0U, economy::EconomyMode::AllHotReference);
    MigrationAttractivenessConfig bootstrap_config = residential_config;
    bootstrap_config.external_in_migration_rate = 0.002;
    MigrationAttractivenessSystem bootstrap_system(1U, bootstrap_config);
    std::array<simulation::MigrationResidentialInput, 1> bootstrap_inputs{};
    bootstrap_inputs[0].housing_affordability = 1.0;
    bootstrap_inputs[0].housing_vacancy = 1.0;
    bootstrap_inputs[0].residential_capacity = 32.0;
    bootstrap_inputs[0].residential_land_value = 0.8;
    bootstrap_inputs[0].employment_accessibility = 0.8;
    bootstrap_inputs[0].civic_outcome = 0.8;
    bootstrap_inputs[0].local_economic_condition = 0.8;
    bootstrap_system.set_residential_inputs(bootstrap_inputs);
    const std::array<std::uint64_t, 1> bootstrap_capacity{96U};
    const auto bootstrap_metrics = bootstrap_system.tick(
        0U, empty_world, empty_economy, bootstrap_capacity);
    CHECK(bootstrap_metrics.external_in_population == 3U);
    CHECK(empty_world.total_population() == 3U);
    const std::array<std::uint64_t, 1> continuing_capacity{93U};
    const auto continuing_metrics = bootstrap_system.tick(
        1U, empty_world, empty_economy, continuing_capacity);
    CHECK(continuing_metrics.external_in_population > 0U);
    CHECK(empty_world.total_population() > 3U);
    CHECK(empty_world.validate_invariants());

    // External migration is a city-wide market. A completed neighbourhood
    // with no current residents must still receive newcomers; basing arrivals
    // on that chunk's zero population leaves its homes vacant forever.
    world::ChunkWorld empty_neighbourhood_world({600U, 2U, 0xE117U});
    CHECK(empty_neighbourhood_world.set_chunk_population(
        empty_neighbourhood_world.chunks()[1].coord(), 0U));
    economy::AggregateEconomy empty_neighbourhood_economy(empty_neighbourhood_world);
    empty_neighbourhood_economy.tick(0U, economy::EconomyMode::AllHotReference);
    MigrationAttractivenessSystem empty_neighbourhood_migration(
        empty_neighbourhood_world.chunks().size(), residential_config);
    std::array<simulation::MigrationResidentialInput, 2> empty_neighbourhood_inputs{};
    empty_neighbourhood_inputs[0].housing_affordability = 0.0;
    empty_neighbourhood_inputs[0].housing_vacancy = 0.0;
    empty_neighbourhood_inputs[0].commute_burden = 1.0;
    empty_neighbourhood_inputs[1].housing_affordability = 1.0;
    empty_neighbourhood_inputs[1].housing_vacancy = 1.0;
    empty_neighbourhood_inputs[1].residential_capacity = 100.0;
    empty_neighbourhood_inputs[1].residential_land_value = 1.0;
    empty_neighbourhood_inputs[1].employment_accessibility = 1.0;
    empty_neighbourhood_inputs[1].civic_outcome = 1.0;
    empty_neighbourhood_inputs[1].local_economic_condition = 1.0;
    empty_neighbourhood_migration.set_residential_inputs(empty_neighbourhood_inputs);
    const std::array<std::uint64_t, 2> empty_neighbourhood_capacity{0U, 300U};
    const auto empty_neighbourhood_metrics = empty_neighbourhood_migration.tick(
        0U, empty_neighbourhood_world, empty_neighbourhood_economy,
        empty_neighbourhood_capacity);
    CHECK(empty_neighbourhood_metrics.external_in_population > 0U);
    CHECK(empty_neighbourhood_world.chunks()[1].aggregate().population > 0U);
    CHECK(empty_neighbourhood_world.validate_invariants());

    MigrationAttractivenessSystem deterministic_system(attractive_world.chunks().size(), config);
    world::ChunkWorld deterministic_world({4'000, 4, 0xA77AC7ULL});
    economy::AggregateEconomy deterministic_economy(deterministic_world);
    deterministic_economy.tick(0, economy::EconomyMode::AllHotReference);
    for (auto& chunk : deterministic_economy.chunks()) chunk.infrastructure_condition = 0.0;
    deterministic_economy.chunks()[3].infrastructure_condition = 1.0;
    const auto deterministic_metrics = deterministic_system.tick(0, deterministic_world, deterministic_economy);
    CHECK(deterministic_metrics.population_conserved);
    CHECK(attractive_world.state_hash() == deterministic_world.state_hash());
    CHECK(attractive_system.state_hash() == deterministic_system.state_hash());

    MigrationAttractivenessConfig delayed_config = config;
    delayed_config.update_period = 8;
    MigrationAttractivenessSystem delayed_system(4, delayed_config);
    world::ChunkWorld delayed_world({4'000, 4, 0xD31A9EDULL});
    economy::AggregateEconomy delayed_economy(delayed_world);
    delayed_economy.tick(0, economy::EconomyMode::AllHotReference);
    for (auto& chunk : delayed_economy.chunks()) chunk.infrastructure_condition = 0.0;
    delayed_economy.chunks()[3].infrastructure_condition = 1.0;
    CHECK(delayed_system.tick(1, delayed_world, delayed_economy).updated == false);
    CHECK(delayed_system.tick(8, delayed_world, delayed_economy).updated);
    CHECK(delayed_world.validate_invariants());

    for (std::uint32_t count : {1U, 4U, 16U, 64U}) {
        world::ChunkWorld fuzz_world({10'000, count, 0xF022ULL + count});
        economy::AggregateEconomy fuzz_economy(fuzz_world);
        MigrationAttractivenessSystem fuzz_system(fuzz_world.chunks().size(), config);
        for (std::uint64_t tick = 0; tick < 128; ++tick) {
            fuzz_economy.tick(tick, economy::EconomyMode::Lod);
            for (std::size_t index = 0; index < fuzz_economy.chunks().size(); ++index) {
                fuzz_economy.chunks()[index].infrastructure_condition =
                    ((tick + index) % 7U == 0U) ? 0.0 : 1.0;
            }
            const auto metrics = fuzz_system.tick(tick, fuzz_world, fuzz_economy);
            CHECK(metrics.population_conserved);
            CHECK(fuzz_world.validate_invariants());
        }
    }
}

void residential_housing_tests() {
    using namespace metroplex;
    using land_use::DensityClass;
    using land_use::ResidentialHousingConfig;
    using land_use::ResidentialHousingSystem;
    using simulation::MigrationAttractivenessConfig;
    using simulation::MigrationAttractivenessSystem;

    ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    housing_config.base_capacity_per_chunk = 32;
    housing_config.development_pressure_smoothing = 1.0;
    housing_config.development_threshold = 0.25;
    housing_config.maximum_development_units_per_update = 64;

    world::ChunkWorld world({4'000, 4, 0xB0U});
    economy::AggregateEconomy economy(world);
    economy.tick(0, economy::EconomyMode::AllHotReference);
    ResidentialHousingSystem housing(world, housing_config);
    CHECK(housing.chunks().size() == world.chunks().size());
    CHECK(housing.validate_invariants());
    for (std::size_t index = 0; index < housing.chunks().size(); ++index) {
        CHECK(housing.chunks()[index].occupied_units == world.chunks()[index].aggregate().households);
        CHECK(housing.chunks()[index].vacant_units + housing.chunks()[index].occupied_units == housing.chunks()[index].residential_capacity);
    }
    CHECK(housing.set_density_class(0, DensityClass::High));
    CHECK(housing.chunks()[0].max_developable_capacity >= housing.chunks()[0].residential_capacity);
    CHECK(!housing.set_residential_capacity(99, 1));

    std::vector<land_use::HousingMarketInput> market_inputs(world.chunks().size());
    market_inputs[0] = {1.0, 1.0, 1.0};
    housing.set_market_inputs(market_inputs);
    economy.chunks()[0].household_income = 0.0;
    (void)housing.update(1, economy, {});
    CHECK(housing.chunks()[0].housing_price_index >= 0.25 && housing.chunks()[0].housing_price_index <= 4.0);
    CHECK(housing.chunks()[0].rent_index >= 0.25 && housing.chunks()[0].rent_index <= 4.0);
    CHECK(housing.chunks()[0].affordability < 1.0);
    CHECK(housing.chunks()[0].demand_realization >= housing.config().demand_realization_floor);

    MigrationAttractivenessConfig migration_config{};
    migration_config.enabled = true;
    migration_config.update_period = 1;
    migration_config.global_candidates = 0;
    migration_config.candidate_radius = 3;
    migration_config.maximum_destinations = 2;
    migration_config.employment_weight = 0.0;
    migration_config.income_weight = 0.0;
    migration_config.infrastructure_weight = 1.0;
    migration_config.recovery_rate = 1.0;
    migration_config.degradation_rate = 1.0;
    migration_config.hysteresis_threshold = 0.0;
    migration_config.migration_threshold = 0.05;
    migration_config.maximum_outbound_fraction = 0.25;
    migration_config.maximum_inbound_fraction = 0.50;
    migration_config.working_capacity_fraction = 0.50;
    for (auto& chunk : economy.chunks()) chunk.infrastructure_condition = 0.0;
    economy.chunks()[3].infrastructure_condition = 1.0;
    const auto occupied_before = housing.chunks()[3].occupied_units;
    CHECK(housing.set_residential_capacity(3, occupied_before));
    const auto constrained_update = housing.update(0, economy, {});
    CHECK(constrained_update.updated);
    MigrationAttractivenessSystem migration(world.chunks().size(), migration_config);
    const auto migration_metrics = migration.tick(0, world, economy, housing.receiving_capacity_people());
    CHECK(migration_metrics.population_conserved);
    CHECK(migration_metrics.housing_blocked_population > 0);
    CHECK(migration.last_destination_housing_blocked()[3] > 0);
    housing.update(1, economy, migration.states(), migration.last_destination_desired(), migration.last_destination_housing_blocked());
    const auto capacity_before_development = housing.chunks()[3].residential_capacity;
    housing.update(2, economy, migration.states(), migration.last_destination_desired(), migration.last_destination_housing_blocked());
    CHECK(housing.chunks()[3].residential_capacity >= capacity_before_development);
    CHECK(housing.chunks()[3].residential_capacity <= housing.chunks()[3].max_developable_capacity);
    CHECK(housing.validate_invariants());

    world::ChunkWorld construction_world({0, 1, 0xC057U});
    economy::AggregateEconomy construction_economy(construction_world);
    construction_economy.tick(0, economy::EconomyMode::AllHotReference);
    ResidentialHousingConfig construction_config = housing_config;
    construction_config.construction_duration_ticks = 4;
    construction_config.development_threshold = 0.0;
    construction_config.development_rate = 1.0;
    construction_config.maximum_construction_units_per_update = 16;
    ResidentialHousingSystem construction_housing(construction_world, construction_config);
    CHECK(construction_housing.set_residential_capacity(0, 0));
    const std::array<std::uint64_t, 1> construction_demand{1000};
    const std::array<double, 1> blocked_permission{0.0};
    (void)construction_housing.update(0, construction_economy, {}, construction_demand, {}, blocked_permission);
    CHECK(construction_housing.chunks()[0].potential_development_pressure > 0.0);
    CHECK(construction_housing.chunks()[0].realized_development_pressure == 0.0);
    CHECK(construction_housing.chunks()[0].blocked_development_pressure > 0.0);
    const std::array<double, 1> open_permission{1.0};
    (void)construction_housing.update(1, construction_economy, {}, construction_demand, {}, open_permission);
    CHECK(construction_housing.chunks()[0].housing_under_construction > 0);
    CHECK(construction_housing.chunks()[0].residential_capacity == 0);
    (void)construction_housing.update(2, construction_economy, {}, construction_demand, {}, open_permission);
    CHECK(construction_housing.chunks()[0].residential_capacity == 0);
    (void)construction_housing.update(4, construction_economy, {}, construction_demand, {}, open_permission);
    CHECK(construction_housing.chunks()[0].residential_capacity == 0);
    (void)construction_housing.update(5, construction_economy, {}, construction_demand, {}, open_permission);
    CHECK(construction_housing.chunks()[0].residential_capacity > 0);
    CHECK(construction_housing.chunks()[0].construction_completed_units > 0);
    CHECK(construction_housing.validate_invariants());

    const auto capacity_after_development = housing.chunks()[3].residential_capacity;
    CHECK(world.set_chunk_population(world.chunks()[3].coord(), world.chunks()[3].aggregate().population / 2));
    housing.sync_after_migration();
    CHECK(housing.chunks()[3].residential_capacity == capacity_after_development);
    CHECK(housing.chunks()[3].vacant_units > 0);
    CHECK(housing.receiving_capacity_people()[3] > 0);
    const auto color = housing.debug_color(3);
    CHECK(color.red >= 0.0 && color.red <= 1.0);
    CHECK(color.green >= 0.0 && color.green <= 1.0);
    CHECK(color.blue >= 0.0 && color.blue <= 1.0);

    world::ChunkWorld empty_world({0, 1, 0xE0U});
    economy::AggregateEconomy empty_economy(empty_world);
    ResidentialHousingSystem empty_housing(empty_world, housing_config);
    CHECK(empty_housing.set_residential_capacity(0, 0));
    empty_economy.tick(0, economy::EconomyMode::AllHotReference);
    empty_housing.update(0, empty_economy);
    CHECK(empty_housing.chunks()[0].residential_capacity == 0);
    CHECK(empty_housing.chunks()[0].occupied_units == 0);
    CHECK(empty_housing.chunks()[0].vacant_units == 0);
    CHECK(empty_housing.receiving_capacity_people()[0] == 0);
    CHECK(empty_housing.validate_invariants());

    world::ChunkWorld deterministic_world({4'000, 4, 0xA11CE});
    world::ChunkWorld deterministic_world_copy({4'000, 4, 0xA11CE});
    economy::AggregateEconomy deterministic_economy(deterministic_world);
    economy::AggregateEconomy deterministic_economy_copy(deterministic_world_copy);
    ResidentialHousingSystem deterministic_housing(deterministic_world, housing_config);
    ResidentialHousingSystem deterministic_housing_copy(deterministic_world_copy, housing_config);
    for (std::uint64_t tick = 0; tick < 256; ++tick) {
        deterministic_economy.tick(tick, economy::EconomyMode::Lod);
        deterministic_economy_copy.tick(tick, economy::EconomyMode::Lod);
        deterministic_housing.update(tick, deterministic_economy);
        deterministic_housing_copy.update(tick, deterministic_economy_copy);
        CHECK(deterministic_housing.validate_invariants());
        CHECK(deterministic_housing_copy.validate_invariants());
    }
    CHECK(deterministic_housing.state_hash() == deterministic_housing_copy.state_hash());

    for (const auto source_state : {world::ChunkState::Hot, world::ChunkState::Warm, world::ChunkState::Cold}) {
        world::ChunkWorld lod_world({3'000, 3, 0xC055U});
        CHECK(lod_world.set_state(lod_world.chunks()[0].coord(), source_state));
        economy::AggregateEconomy lod_economy(lod_world);
        ResidentialHousingSystem lod_housing(lod_world, housing_config);
        lod_economy.tick(0, economy::EconomyMode::Lod);
        lod_housing.update(0, lod_economy);
        CHECK(lod_housing.validate_invariants());
        CHECK(lod_housing.chunks()[0].occupied_units == lod_world.chunks()[0].aggregate().households);
    }
}

void residential_visual_projection_tests() {
    using namespace metroplex;
    using graphics::ResidentialVisualProjection;
    using graphics::ResidentialVisualProjectionConfig;
    using land_use::ResidentialHousingConfig;
    using land_use::ResidentialHousingSystem;

    world::ChunkWorld world({12'000, 4, 0xB17D1A});
    economy::AggregateEconomy economy(world);
    economy.tick(0, economy::EconomyMode::Lod);
    ResidentialHousingConfig housing_config{};
    housing_config.base_capacity_per_chunk = 64;
    ResidentialHousingSystem housing(world, housing_config);
    ResidentialVisualProjectionConfig projection_config{};
    projection_config.units_per_building = 9.0;
    ResidentialVisualProjection projection(world, housing, projection_config);
    CHECK(projection.assets().validate());
    CHECK(projection.assets().archetypes().size() >= 3U);
    CHECK(sizeof(graphics::BuildingGpuInstance) == 48U);
    CHECK(!graphics::BuildingAssetCatalog{}.validate());
    for (const auto& asset : projection.assets().archetypes()) {
        CHECK((asset.usage_mask & static_cast<std::uint8_t>(graphics::BuildingUse::Residential)) != 0U);
    }
    projection.project_all();
    const auto first_hash = projection.state_hash();
    const auto first_metrics = projection.metrics();
    CHECK(first_metrics.building_instances > 0);
    CHECK(first_metrics.building_instances < first_metrics.target_capacity);
    CHECK(first_metrics.visual_capacity > 0);
    CHECK(first_metrics.visual_capacity < first_metrics.target_capacity * 2U);
    CHECK(first_metrics.draw_count == projection.resident_page_count() * projection.assets().archetypes().size());

    const auto old_page = *projection.page(0);
    const auto old_capacity = housing.chunks()[0].residential_capacity;
    CHECK(housing.set_residential_capacity(0, std::min(housing.chunks()[0].max_developable_capacity, old_capacity + 100U)));
    projection.synchronize();
    const auto* grown_page = projection.page(0);
    CHECK(grown_page != nullptr);
    CHECK(grown_page->instances.size() >= old_page.instances.size());
    for (std::size_t index = 0; index < old_page.instances.size(); ++index) {
        CHECK(grown_page->instances[index].stable_id == old_page.instances[index].stable_id);
        CHECK(grown_page->instances[index].position_x == old_page.instances[index].position_x);
        CHECK(grown_page->instances[index].position_z == old_page.instances[index].position_z);
    }

    const auto before_population_change_hash = projection.state_hash();
    CHECK(world.set_chunk_population(world.chunks()[0].coord(), world.chunks()[0].aggregate().population / 2U));
    housing.sync_after_migration();
    projection.synchronize();
    CHECK(projection.state_hash() == before_population_change_hash);

    const auto streamed_hash = projection.state_hash();
    CHECK(projection.evict_chunk(0));
    CHECK(projection.state_hash() == streamed_hash);
    CHECK(projection.reload_chunk(0));
    CHECK(projection.state_hash() == streamed_hash);

    CHECK(housing.set_density_class(0, land_use::DensityClass::High));
    projection.synchronize();
    CHECK(projection.page(0)->instances.size() == grown_page->instances.size());
    for (const auto& instance : projection.page(0)->instances) CHECK(projection.assets().find(instance.asset_id) != nullptr);

    terrain::TerrainHeightfield flat_terrain({33, 1.0, terrain::TerrainFixture::Flat});
    flat_terrain.ensure_resident({0, 0});
    projection.set_terrain(&flat_terrain);
    projection.project_all();
    for (const auto& page : projection.pages()) for (const auto& instance : page.instances) CHECK(std::isfinite(instance.position_y));

    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1, {0.0, 32.0}, {11}}));
    CHECK(roads.add_node({2, {100.0, 32.0}, {11}}));
    transport::RoadSourceSegment segment{};
    segment.id = 11;
    segment.from_node = 1;
    segment.to_node = 2;
    segment.geometry = {{0.0, 32.0}, {100.0, 32.0}};
    CHECK(roads.add_segment(segment));
    projection.set_road_source(&roads);
    projection.project_all();
    bool found_frontage = false;
    for (const auto& instance : projection.page(0)->instances) found_frontage = found_frontage || ((instance.flags & 1U) != 0U);
    CHECK(found_frontage);
    CHECK(first_hash != 0);
}

void static_instance_tests() {
    using namespace metroplex::graphics;
    const auto assets = BuildingAssetCatalog::make_procedural_generalized();
    CHECK(assets.validate() && assets.archetypes().size() >= 3U);
    const auto prototype_a = assets.archetypes()[0].id;
    const auto prototype_b = assets.archetypes()[std::min<std::size_t>(4U, assets.archetypes().size() - 1U)].id;
    const auto make_page = [&](std::uint32_t chunk, std::uint16_t asset_id, std::size_t count, float origin) {
        BuildingVisualPage page{};
        page.chunk_index = chunk;
        page.resident = true;
        page.minimum_x = origin;
        page.minimum_z = origin;
        page.maximum_x = origin + 32.0;
        page.maximum_z = origin + 32.0;
        for (std::size_t index = 0; index < count; ++index) {
            BuildingInstance instance{};
            instance.stable_id = static_cast<std::uint64_t>(chunk) * 10000U + index + 1U;
            instance.asset_id = asset_id;
            instance.lod = static_cast<std::uint8_t>(index % 3U);
            instance.position_x = origin + static_cast<float>(index % 8U);
            instance.position_z = origin + static_cast<float>(index / 8U);
            instance.scale = 1.0F;
            page.instances.push_back(instance);
        }
        return page;
    };
    std::vector<BuildingVisualPage> pages;
    pages.push_back(make_page(0, prototype_a, 120, 0.0F));
    pages.push_back(make_page(1, prototype_a, 80, 40.0F));
    pages.push_back(make_page(2, prototype_b, 60, 80.0F));
    const auto first = build_static_instance_update(pages, assets);
    CHECK(first.total_instances == 260U);
    CHECK(first.dirty_batches == first.batches.size());
    CHECK(!first.batches.empty() && first.batches.size() < first.total_instances);
    CHECK(first.batches.size() <= 9U);
    const auto repeat = build_static_instance_update(pages, assets, first.batches);
    CHECK(repeat.dirty_batches == 0U && repeat.unchanged_batches == first.batches.size() && repeat.upload_bytes == 0U);

    pages[0].instances.front().position_x += 1.25F;
    const auto mutated = build_static_instance_update(pages, assets, first.batches);
    CHECK(mutated.dirty_batches >= 1U && mutated.dirty_batches < mutated.batches.size());
    CHECK(mutated.unchanged_batches > 0U);

    StaticInstanceCulling culling{};
    culling.center_x = 8.0;
    culling.center_y = 8.0;
    culling.half_width = 12.0;
    culling.half_height = 12.0;
    const auto panned = build_static_instance_update(pages, assets, mutated.batches, &culling);
    CHECK(panned.dirty_batches == 0U && panned.upload_bytes == 0U);

    culling.filter_instances = true;
    culling.max_distance = 24.0;
    const auto filtered = build_static_instance_update(pages, assets, {}, &culling);
    CHECK(filtered.culled_instances + filtered.visible_instances == filtered.total_instances);
    CHECK(filtered.culled_instances > 0U);

    BuildingVisualPage stress{};
    stress.resident = true;
    stress.minimum_x = 0.0;
    stress.minimum_z = 0.0;
    stress.maximum_x = 256.0;
    stress.maximum_z = 256.0;
    stress.instances.reserve(10'000U);
    const auto prototype_c = assets.archetypes()[std::min<std::size_t>(8U, assets.archetypes().size() - 1U)].id;
    for (std::uint32_t index = 0; index < 10'000U; ++index) {
        BuildingInstance instance{};
        instance.stable_id = index + 1U;
        instance.asset_id = index % 3U == 0U ? prototype_a : (index % 3U == 1U ? prototype_b : prototype_c);
        instance.lod = static_cast<std::uint8_t>(index % 3U);
        instance.position_x = static_cast<float>(index % 100U);
        instance.position_z = static_cast<float>(index / 100U);
        stress.instances.push_back(instance);
    }
    const auto stress_update = build_static_instance_update(std::span<const BuildingVisualPage>(&stress, 1), assets);
    CHECK(stress_update.total_instances == 10'000U);
    CHECK(stress_update.batches.size() <= 9U);
    CHECK(stress_update.visible_instances == 10'000U);

    StaticInstanceCulling low{};
    low.half_width = 4.0;
    low.half_height = 4.0;
    StaticInstanceCulling high{};
    high.half_width = 48.0;
    high.half_height = 48.0;
    const auto low_update = build_static_instance_update(pages, assets, {}, &low);
    const auto high_update = build_static_instance_update(pages, assets, {}, &high);
    CHECK(low_update.batches.size() == high_update.batches.size());
    for (std::size_t index = 0; index < low_update.batches.size(); ++index) {
        CHECK(low_update.batches[index].content_hash == high_update.batches[index].content_hash);
        CHECK(low_update.batches[index].instance_count == high_update.batches[index].instance_count);
    }
}

void generalized_land_use_tests() {
    using namespace metroplex;
    using land_use::GeneralizedLandUseConfig;
    using land_use::GeneralizedLandUseSystem;
    using land_use::LandUseComponent;

    land_use::LandUseComposition composition{{2.0, 1.0, 1.0, 0.5}};
    composition.normalize(0.90);
    CHECK(std::abs(composition.total() - 0.90) < 1.0e-9);
    CHECK(composition.undeveloped() > 0.09);
    CHECK(composition.is_mixed(0.10));

    world::ChunkWorld world({12'000, 4, 0xA55AULL});
    economy::AggregateEconomy economy(world);
    economy.tick(0, economy::EconomyMode::AllHotReference);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    housing_config.base_capacity_per_chunk = 128;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    housing.update(0, economy);
    GeneralizedLandUseConfig config{};
    config.update_period = 1;
    config.conversion_rate = 1.0;
    config.pressure_smoothing = 1.0;
    GeneralizedLandUseSystem land_use_system(world, housing, economy, config);
    CHECK(land_use_system.bytes_per_chunk() == sizeof(land_use::GeneralizedLandUseChunkState));
    CHECK(land_use_system.set_composition(0, composition));
    CHECK(land_use_system.chunks()[0].desired.is_mixed());
    CHECK(land_use_system.validate_invariants());
    const auto update = land_use_system.update(0);
    CHECK(update.updated);
    CHECK(update.chunks_processed == world.chunks().size());
    CHECK(land_use_system.chunks()[0].capacity[static_cast<std::size_t>(LandUseComponent::Commercial)] >= 0.0);
    CHECK(land_use_system.chunks()[0].capacity[static_cast<std::size_t>(LandUseComponent::Industrial)] >= 0.0);
    const auto& commercial = land_use_system.chunks()[0].commercial;
    const auto& industrial = land_use_system.chunks()[0].industrial;
    CHECK(commercial.rent_index >= 0.25 && commercial.rent_index <= 4.0);
    CHECK(industrial.rent_index >= 0.25 && industrial.rent_index <= 4.0);
    CHECK(commercial.realized_employment <= commercial.desired_employment + 1.0e-9);
    CHECK(industrial.realized_employment <= industrial.desired_employment + 1.0e-9);
    CHECK(std::abs(commercial.floor_space - commercial.occupied_space - commercial.vacant_space) < 1.0e-6);
    CHECK(std::abs(industrial.floor_space - industrial.occupied_space - industrial.vacant_space) < 1.0e-6);
    CHECK(land_use_system.validate_invariants());
    land_use_system.chunks()[0].existing = composition;

    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1, {0.0, 64.0}, {10}}));
    CHECK(roads.add_node({2, {120.0, 64.0}, {10}}));
    CHECK(roads.add_segment({10, 1, 2, transport::RoadProfile::Local, transport::RoadDirectionality::TwoWay,
        128.0, 1.0, {{0.0, 64.0}, {120.0, 64.0}}}));
    graphics::GeneralizedLandUseVisualProjection projection(world, land_use_system,
        {.maximum_lots_per_page = 256, .maximum_buildings_per_page = 256});
    projection.set_road_source(&roads);
    projection.project_all();
    CHECK(projection.assets().archetypes().size() >= 10U);
    CHECK(projection.lots(0).size() > 0U);
    CHECK(projection.page(0)->target_use_capacity[static_cast<std::size_t>(LandUseComponent::Commercial)] > 0.0);
    CHECK(projection.state_hash() != 0U);
    bool has_visual_variation = false;
    for (const auto& instance : projection.page(0)->instances) {
        CHECK(instance.lod <= static_cast<std::uint8_t>(graphics::BuildingVisualLod::Cluster));
        CHECK(instance.value_class < 4U);
        CHECK(instance.age_class < 4U);
        CHECK(instance.condition_class < 4U);
        has_visual_variation = has_visual_variation || instance.material_variant != 0U || instance.roof_variant != 0U ||
            instance.window_variant != 0U || instance.prop_variant != 0U;
    }
    CHECK(has_visual_variation);
    const auto batches = graphics::build_building_batches(projection.pages(), projection.assets());
    std::uint64_t batched_instances = 0U;
    for (const auto& batch : batches) { CHECK(batch.instance_count > 0U); CHECK(batch.key.lod < 3U); batched_instances += batch.instance_count; }
    CHECK(batched_instances == projection.metrics().building_instances);
    CHECK(batches.size() <= projection.metrics().building_instances);
    const auto projection_hash = projection.state_hash();
    const auto first_lot_id = projection.lots(0).front().stable_id;
    CHECK(first_lot_id != 0U);
    CHECK(projection.evict_chunk(0));
    CHECK(projection.reload_chunk(0));
    CHECK(projection.state_hash() == projection_hash);

    world::ChunkWorld copy_world({12'000, 4, 0xA55AULL});
    economy::AggregateEconomy copy_economy(copy_world);
    copy_economy.tick(0, economy::EconomyMode::AllHotReference);
    land_use::ResidentialHousingSystem copy_housing(copy_world, housing_config);
    copy_housing.update(0, copy_economy);
    GeneralizedLandUseSystem copy_land_use(copy_world, copy_housing, copy_economy, config);
    CHECK(copy_land_use.set_composition(0, composition));
    copy_land_use.update(0);
    copy_land_use.chunks()[0].existing = composition;
    graphics::GeneralizedLandUseVisualProjection copy_projection(copy_world, copy_land_use,
        {.maximum_lots_per_page = 256, .maximum_buildings_per_page = 256});
    copy_projection.set_road_source(&roads);
    copy_projection.project_all();
    CHECK(copy_land_use.state_hash() == land_use_system.state_hash());
    CHECK(copy_projection.state_hash() == projection_hash);
}

void zoning_tests() {
    using namespace metroplex;
    using land_use::LandUseComponent;
    using land_use::ZoningDesignationType;
    using land_use::ZoningRect;
    using land_use::ZoningSystem;

    world::ChunkWorld world({6'000, 6, 0xA011U});
    ZoningSystem zoning(world);
    CHECK(zoning.validate_invariants());
    for (const auto& policy : zoning.policies()) {
        CHECK(policy.designated_fraction == 0.0);
        for (const auto value : policy.allowed_fraction) CHECK(value == 1.0);
    }
    const auto full_chunk = [&world](std::size_t index) {
        const auto coord = world.chunks()[index].coord();
        return ZoningRect{static_cast<double>(coord.x) * 128.0, static_cast<double>(coord.y) * 128.0,
            static_cast<double>(coord.x + 1) * 128.0, static_cast<double>(coord.y + 1) * 128.0};
    };
    const auto component = [](LandUseComponent value) { return static_cast<std::size_t>(value); };
    const auto residential_id = zoning.create_rectangle(full_chunk(0), ZoningDesignationType::Residential);
    const auto& residential_policy = zoning.policies()[0];
    CHECK(residential_id != 0U);
    CHECK(residential_policy.allowed_fraction[component(LandUseComponent::Residential)] == 1.0);
    CHECK(residential_policy.allowed_fraction[component(LandUseComponent::Commercial)] == 0.0);
    CHECK(zoning.residential_development_permissions()[0] == 1.0);
    const auto designation_count = zoning.designations().size();
    CHECK(zoning.create_rectangle(full_chunk(0), ZoningDesignationType::Residential) == residential_id);
    CHECK(zoning.designations().size() == designation_count);

    world::ChunkWorld paint_world({1'000, 1, 0xA11CEULL});
    ZoningSystem paint_zoning(paint_world);
    const ZoningRect paint_cell{1.0, 1.0, 2.0, 2.0};
    const auto painted_id = paint_zoning.paint_rectangle(
        paint_cell, ZoningDesignationType::Residential, 1);
    CHECK(painted_id != 0U);
    CHECK(paint_zoning.paint_rectangle(
        paint_cell, ZoningDesignationType::Commercial, 4) == painted_id);
    CHECK(paint_zoning.designations().size() == 1U);
    CHECK(paint_zoning.designations()[0].type == ZoningDesignationType::Commercial);
    CHECK(paint_zoning.designations()[0].priority == 4);
    CHECK(paint_zoning.paint_rectangle(
        paint_cell, ZoningDesignationType::Commercial, 4) == painted_id);
    CHECK(paint_zoning.designations().size() == 1U);
    CHECK(paint_zoning.create_rectangle(
        paint_cell, ZoningDesignationType::Industrial, 2) != 0U);
    CHECK(paint_zoning.designations().size() == 2U);
    CHECK(paint_zoning.paint_rectangle(
        paint_cell, ZoningDesignationType::Residential, 1) == painted_id);
    CHECK(paint_zoning.designations().size() == 1U);
    CHECK(paint_zoning.designations()[0].type == ZoningDesignationType::Residential);

    world::ChunkWorld erase_world({1'000, 1, 0xE2A5EU});
    ZoningSystem erase_zoning(erase_world);
    const ZoningRect erase_area{-10'000.0, -10'000.0, 10'000.0, 10'000.0};
    CHECK(erase_zoning.create_rectangle(erase_area, ZoningDesignationType::Residential, 0) != 0U);
    CHECK(erase_zoning.create_rectangle(erase_area, ZoningDesignationType::Commercial, 4) != 0U);
    CHECK(erase_zoning.designations().size() == 2U);
    CHECK(erase_zoning.remove_at(1.0, 1.0));
    CHECK(erase_zoning.designations().empty());

    auto partial = full_chunk(1);
    partial.maximum_x = partial.minimum_x + 64.0;
    const auto partial_id = zoning.create_rectangle(partial, ZoningDesignationType::Commercial);
    CHECK(partial_id != 0U);
    const auto& partial_policy = zoning.policies()[1];
    CHECK(std::abs(partial_policy.preferred_shares[component(LandUseComponent::Commercial)] - 0.5) < 1.0e-9);
    CHECK(partial_policy.allowed_fraction[component(LandUseComponent::Residential)] == 0.5);
    CHECK(partial_policy.allowed_fraction[component(LandUseComponent::Commercial)] == 1.0);

    const std::array batch_areas{
        ZoningRect{partial.minimum_x, partial.minimum_z, partial.minimum_x + 1.0, partial.minimum_z + 1.0},
        ZoningRect{partial.minimum_x + 1.0, partial.minimum_z, partial.minimum_x + 2.0, partial.minimum_z + 1.0}};
    const auto batch_ids = zoning.create_rectangles(batch_areas, ZoningDesignationType::Industrial, 3);
    CHECK(batch_ids.size() == batch_areas.size());
    CHECK(batch_ids[0] != 0U && batch_ids[0] != batch_ids[1]);
    CHECK(zoning.last_edit_metrics().affected_chunks == 1U);

    CHECK(zoning.create_rectangle(full_chunk(2), ZoningDesignationType::Residential, 0) != 0U);
    const auto overlap_id = zoning.create_rectangle(full_chunk(2), ZoningDesignationType::Commercial, 4);
    CHECK(overlap_id != 0U);
    CHECK(zoning.policies()[2].allowed_fraction[component(LandUseComponent::Residential)] == 0.0);
    CHECK(zoning.policies()[2].allowed_fraction[component(LandUseComponent::Commercial)] == 1.0);
    CHECK(zoning.modify_rectangle(overlap_id, full_chunk(2), ZoningDesignationType::Industrial, 5));
    CHECK(zoning.policies()[2].allowed_fraction[component(LandUseComponent::Industrial)] == 1.0);
    CHECK(zoning.remove(overlap_id));
    CHECK(zoning.policies()[2].allowed_fraction[component(LandUseComponent::Residential)] == 1.0);

    CHECK(zoning.create_rectangle(full_chunk(3), ZoningDesignationType::Mixed) != 0U);
    CHECK(zoning.policies()[3].allowed_fraction[component(LandUseComponent::Residential)] == 1.0);
    CHECK(zoning.policies()[3].allowed_fraction[component(LandUseComponent::Commercial)] == 1.0);
    CHECK(zoning.policies()[3].allowed_fraction[component(LandUseComponent::Industrial)] == 0.0);
    CHECK(zoning.create_rectangle(full_chunk(4), ZoningDesignationType::Civic) != 0U);
    CHECK(zoning.policies()[4].civic_reservation_fraction == 1.0);
    CHECK(zoning.create_rectangle(full_chunk(5), ZoningDesignationType::NoDevelopment) != 0U);
    CHECK(zoning.policies()[5].no_development_fraction == 1.0);
    world::ChunkWorld office_zone_world({1'000, 1, 0x0FF1CE});
    ZoningSystem office_zoning(office_zone_world);
    const auto office_zone = office_zoning.create_rectangle(
        {-1.0, -1.0, 129.0, 129.0}, ZoningDesignationType::Office);
    CHECK(office_zone != 0U);
    CHECK(office_zoning.policies()[0].allowed_fraction[component(LandUseComponent::Office)] == 1.0);
    CHECK(office_zoning.policies()[0].allowed_fraction[component(LandUseComponent::Commercial)] == 0.0);
    CHECK(office_zoning.remove(office_zone));
    CHECK(office_zoning.policies()[0].allowed_fraction[component(LandUseComponent::Office)] == 1.0);
    CHECK(zoning.dirty_chunk_count() == world.chunks().size());
    zoning.clear_dirty();
    CHECK(zoning.dirty_chunk_count() == 0U);
    CHECK(zoning.remove_at(world.chunks()[0].coord().x * 128.0 + 1.0, world.chunks()[0].coord().y * 128.0 + 1.0));
    CHECK(zoning.dirty(0));
    CHECK(zoning.create_rectangle(full_chunk(0), ZoningDesignationType::Residential) != 0U);

    world::ChunkWorld copy_world({6'000, 6, 0xA011U});
    ZoningSystem copy(copy_world);
    const auto apply_sequence = [&full_chunk](ZoningSystem& target) {
        target.create_rectangle(full_chunk(1), ZoningDesignationType::Commercial);
        target.create_rectangle(full_chunk(2), ZoningDesignationType::Residential, 0);
        target.create_rectangle(full_chunk(2), ZoningDesignationType::Commercial, 4);
        const auto id = target.designations().back().id;
        target.modify_rectangle(id, full_chunk(2), ZoningDesignationType::Industrial, 5);
        target.remove(id);
        target.create_rectangle(full_chunk(3), ZoningDesignationType::Mixed);
        target.create_rectangle(full_chunk(4), ZoningDesignationType::Civic);
        target.create_rectangle(full_chunk(5), ZoningDesignationType::NoDevelopment);
    };
    apply_sequence(copy);
    world::ChunkWorld copy_world_again({6'000, 6, 0xA011U});
    ZoningSystem copy_again(copy_world_again);
    apply_sequence(copy_again);
    CHECK(copy.state_hash() == copy_again.state_hash());

    economy::AggregateEconomy economy(world);
    economy.tick(0, economy::EconomyMode::AllHotReference);
    auto& services = economy.chunks()[0].sectors[static_cast<std::size_t>(economy::Sector::Services)];
    services.demand = 100.0;
    services.unmet_demand = 100.0;
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    housing_config.development_pressure_smoothing = 1.0;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    (void)housing.update(0, economy, {}, {}, {}, zoning.residential_development_permissions());
    land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = 1;
    land_use_config.pressure_smoothing = 1.0;
    land_use_config.conversion_rate = 1.0;
    land_use::GeneralizedLandUseSystem land_use(world, housing, economy, land_use_config);
    land_use.set_zoning_system(&zoning);
    (void)land_use.update(0);
    CHECK(land_use.chunks()[0].blocked_development_pressure[component(LandUseComponent::Commercial)] > 0.0);
    CHECK(land_use.chunks()[0].desired[LandUseComponent::Commercial] == 0.0);
    CHECK(land_use.chunks()[1].unused_zoned_fraction > 0.0);
    CHECK(land_use.chunks()[5].unused_zoned_fraction > 0.0);

    const auto no_development_capacity = housing.chunks()[5].residential_capacity;
    const std::array<double, 6> no_development_permissions{1.0, 1.0, 1.0, 1.0, 1.0, 0.0};
    (void)housing.update(1, economy, {}, {}, {}, no_development_permissions);
    CHECK(housing.chunks()[5].residential_capacity == no_development_capacity);
    CHECK(land_use.validate_invariants());
}

void land_value_tests() {
    using namespace metroplex;
    world::ChunkWorld world({12'000, 4, 0x4C56U});
    economy::AggregateEconomy economy(world);
    (void)economy.tick(0, economy::EconomyMode::AllHotReference);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    housing_config.development_pressure_smoothing = 1.0;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    (void)housing.update(0, economy, {}, {}, {}, {});
    land_use::LandValueConfig value_config{};
    value_config.update_period = 4;
    value_config.smoothing_rate = 1.0;
    land_use::LandValueSystem values(world, economy, housing, value_config);
    std::vector<land_use::LandValueExternalInput> inputs(world.chunks().size());
    inputs[0] = {0.98, 0.28, 0.20, 0.55, 0.95, 0.05};
    inputs[1] = {0.38, 0.98, 0.25, 0.82, 0.90, 0.10};
    inputs[2] = {0.28, 0.30, 0.98, 0.98, 0.90, 0.08};
    inputs[3] = {0.10, 0.10, 0.10, 0.12, 0.30, 0.90};
    values.set_external_inputs(inputs);
    CHECK(values.validate_invariants());
    const auto before = values.state_hash();
    CHECK(!values.update(1).updated);
    CHECK(values.state_hash() == before);
    CHECK(values.update(4).updated);
    CHECK(values.validate_invariants());
    const auto& chunks = values.chunks();
    CHECK(chunks[1].value[static_cast<std::size_t>(land_use::LandValueUse::Commercial)] >
        chunks[2].value[static_cast<std::size_t>(land_use::LandValueUse::Commercial)]);
    CHECK(chunks[2].value[static_cast<std::size_t>(land_use::LandValueUse::Industrial)] >
        chunks[1].value[static_cast<std::size_t>(land_use::LandValueUse::Industrial)]);
    CHECK(chunks[0].value[static_cast<std::size_t>(land_use::LandValueUse::Residential)] >
        chunks[3].value[static_cast<std::size_t>(land_use::LandValueUse::Residential)]);
    for (std::size_t index = 0; index < chunks.size(); ++index) {
        for (std::size_t use = 0; use < land_use::LandValueUseCount; ++use) {
            CHECK(values.development_modifier(index, static_cast<land_use::LandValueUse>(use)) >= 0.45);
            CHECK(values.development_modifier(index, static_cast<land_use::LandValueUse>(use)) <= 1.30);
            CHECK(values.density_preference(index, static_cast<land_use::LandValueUse>(use)) >= 0.85);
            CHECK(values.density_preference(index, static_cast<land_use::LandValueUse>(use)) <= 1.25);
        }
    }

    land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.update_period = 1;
    land_use_config.conversion_rate = 0.05;
    land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy, land_use_config);
    land_use_system.set_land_value_system(&values);
    (void)land_use_system.update(0);
    CHECK(land_use_system.validate_invariants());
    CHECK(land_use_system.chunks()[0].land_value_density_feedback != 1.0 ||
        land_use_system.chunks()[1].land_value_density_feedback != 1.0);

    // Sustained demand and easy credit first detach market prices from their
    // fundamentals, then accumulated fragility forces a persistent crash.
    auto bubble_external = economy.external_economy();
    bubble_external.capital_availability = 1.75;
    bubble_external.interest_rate = 0.025;
    economy.set_external_economy(bubble_external);
    land_use::LandValueConfig bubble_config{};
    bubble_config.update_period = 1;
    bubble_config.smoothing_rate = 1.0;
    bubble_config.fragility_threshold = 0.24;
    bubble_config.fragility_recovery = 0.001;
    land_use::LandValueSystem bubble(world, economy, housing, bubble_config);
    std::vector<land_use::LandValueExternalInput> bubble_inputs(
        world.chunks().size());
    for (auto& input : bubble_inputs) {
        input.passenger_accessibility = 0.95;
        input.customer_accessibility = 0.95;
        input.road_access = 0.90;
        input.commercial_pressure = 1.0;
        input.commercial_rent = 1.35;
        input.office_pressure = 0.90;
    }
    bubble.set_external_inputs(bubble_inputs);
    const auto commercial = land_use::LandValueUse::Commercial;
    double peak_price = 0.0;
    double crash_price = std::numeric_limits<double>::max();
    bool saw_bubble = false;
    bool saw_crash = false;
    bool saw_depression = false;
    bool saw_recovery = false;
    for (std::uint64_t tick = 0; tick < 320; ++tick) {
        CHECK(bubble.update(tick).updated);
        const auto price = bubble.market_price_index(0, commercial);
        peak_price = std::max(peak_price, price);
        const auto phase = bubble.market_phase(0, commercial);
        saw_bubble = saw_bubble || phase == land_use::LandMarketPhase::Bubble;
        saw_crash = saw_crash || phase == land_use::LandMarketPhase::Crash;
        saw_depression = saw_depression || phase == land_use::LandMarketPhase::Depression;
        saw_recovery = saw_recovery || phase == land_use::LandMarketPhase::Recovery;
        if (saw_crash) crash_price = std::min(crash_price, price);
    }
    CHECK(saw_bubble);
    CHECK(saw_crash);
    CHECK(saw_depression);
    CHECK(saw_recovery);
    CHECK(crash_price < peak_price * 0.65);
    CHECK(bubble.market_price_per_square_metre(0, commercial) > 0.0);
    CHECK(bubble.validate_invariants());
    bubble.apply_economy_feedback(economy);
    CHECK(economy.firm_inputs()[0].land_value > 0.0);
    CHECK(economy.firm_inputs()[0].rent_pressure > 0.0);
}

void civic_service_tests() {
    using namespace metroplex;
    world::ChunkWorld world({16'000, 16, 0xC1A1C});
    economy::AggregateEconomy economy(world);
    (void)economy.tick(0, economy::EconomyMode::AllHotReference);
    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    (void)housing.update(0, economy, {}, {}, {}, {});
    land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy);
    transport::RoadNetwork road = transport::RoadNetwork::make_grid(16, 1, 0xC1A1C, transport::SyntheticNetworkProfile::HighCapacity, 1.0);
    civic::CivicServiceConfig config{};
    config.update_period = 8;
    config.maximum_travel_cost.fill(64.0);
    config.impedance_scale.fill(8.0);
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use_system, config);
    civic_system.set_road_network(&road);
    const auto fire_id = civic_system.create_facility(civic::CivicServiceType::Fire, world.chunks()[0].coord(), 1.0);
    const auto police_id = civic_system.create_facility(civic::CivicServiceType::Police, world.chunks()[0].coord(), 10'000.0);
    const auto healthcare_id = civic_system.create_facility(civic::CivicServiceType::Healthcare, world.chunks()[0].coord(), 1'000'000.0);
    const auto education_id = civic_system.create_facility(civic::CivicServiceType::Education, world.chunks()[0].coord(), 1'000'000.0);
    CHECK(fire_id != 0 && police_id != 0 && healthcare_id != 0 && education_id != 0);
    const auto first = civic_system.update(0);
    CHECK(first.updated && first.stable);
    CHECK(civic_system.validate_invariants());
    const auto fire_slot = static_cast<std::size_t>(civic::CivicServiceType::Fire);
    CHECK(civic_system.chunks()[0].coverage_ratio[fire_slot] > 0.0);
    CHECK(civic_system.chunks()[0].accessible_capacity[fire_slot] >= civic_system.chunks()[0].delivered[fire_slot]);
    CHECK(civic_system.chunks()[0].service_ratio[fire_slot] < civic_system.chunks()[0].coverage_ratio[fire_slot]);
    CHECK(first.services[fire_slot].unused_capacity == 0.0);
    CHECK(first.services[static_cast<std::size_t>(civic::CivicServiceType::Education)].total_demand ==
        static_cast<double>(world.chunks()[0].aggregate().child_population) * 16.0);

    civic::CivicOutcomeConfig outcome_config{};
    outcome_config.update_period = 8;
    outcome_config.initial_human_capital = 0.30;
    outcome_config.initial_health = 0.50;
    civic::CivicOutcomeSystem outcomes(world, civic_system, economy, outcome_config);
    const auto initial_human_capital = outcomes.chunks()[0].human_capital;
    const auto outcome_first = outcomes.update(0);
    CHECK(outcome_first.updated && outcome_first.stable);
    CHECK(outcomes.chunks()[0].education_service_ratio > 0.0);
    CHECK(outcomes.chunks()[0].human_capital > initial_human_capital);
    CHECK(outcomes.chunks()[0].human_capital < outcomes.chunks()[0].human_capital_target);
    const auto baseline_human_capital = outcomes.chunks()[0].human_capital;
    CHECK(outcomes.chunks()[0].healthcare_service_ratio > 0.0);
    CHECK(outcomes.chunks()[0].health > outcome_config.initial_health);
    CHECK(outcomes.chunks()[0].health < outcomes.chunks()[0].health_target);
    CHECK(outcomes.chunks()[0].fire_service_ratio == civic_system.chunks()[0].service_ratio[fire_slot]);
    CHECK(outcomes.chunks()[0].police_service_ratio ==
        civic_system.chunks()[0].service_ratio[static_cast<std::size_t>(civic::CivicServiceType::Police)]);
    CHECK(outcomes.chunks()[0].public_safety >= outcomes.config().public_safety_floor);
    CHECK(economy.outcome_modifiers()[0].public_safety_modifier == outcomes.chunks()[0].public_safety_modifier);
    const auto baseline_health = outcomes.chunks()[0].health;
    CHECK(outcomes.validate_invariants());
    CHECK(civic_system.set_enabled(education_id, false));
    (void)civic_system.update(8);
    const auto outcome_shortage = outcomes.update(8);
    CHECK(outcome_shortage.updated && outcomes.chunks()[0].human_capital < baseline_human_capital);
    CHECK(outcomes.chunks()[0].human_capital > outcomes.config().human_capital_floor);
    const auto health_before_shortage = outcomes.chunks()[0].health;
    CHECK(civic_system.set_enabled(healthcare_id, false));
    (void)civic_system.update(16);
    (void)outcomes.update(16);
    CHECK(outcomes.chunks()[0].health < health_before_shortage);
    CHECK(outcomes.chunks()[0].health > outcomes.config().health_floor);
    CHECK(civic_system.set_enabled(education_id, true));
    CHECK(civic_system.set_enabled(healthcare_id, true));
    (void)civic_system.update(24);
    (void)outcomes.update(24);
    CHECK(outcomes.chunks()[0].human_capital > outcomes.config().initial_human_capital - 0.001);
    CHECK(outcomes.chunks()[0].health > baseline_health - 0.001);

    CHECK(civic_system.set_enabled(police_id, false));
    const auto outage = civic_system.update(8);
    CHECK(outage.services[static_cast<std::size_t>(civic::CivicServiceType::Police)].total_delivered == 0.0);
    CHECK(civic_system.set_enabled(police_id, true));
    const auto recovered = civic_system.update(16);
    CHECK(recovered.services[static_cast<std::size_t>(civic::CivicServiceType::Police)].total_delivered > 0.0);

    CHECK(road.remove_edge(road.find_edge(7, 8)));
    CHECK(road.remove_edge(road.find_edge(8, 7)));
    const auto severed = civic_system.update(24);
    const auto police_slot = static_cast<std::size_t>(civic::CivicServiceType::Police);
    CHECK(civic_system.chunks()[15].coverage_ratio[police_slot] == 0.0);
    CHECK(severed.services[police_slot].unused_capacity > 0.0);
    CHECK(civic_system.validate_invariants());

}

void building_development_tests() {
    using namespace metroplex;
    world::ChunkWorld world({2'000, 4, 0xB01D1AULL});
    economy::AggregateEconomy economy(world);
    economy.tick(0, economy::EconomyMode::AllHotReference);

    land_use::ResidentialHousingConfig housing_config{};
    housing_config.update_period = 1;
    housing_config.development_rate = 0.0;
    land_use::ResidentialHousingSystem housing(world, housing_config);
    land_use::ZoningSystem zoning(world);
    land_use::GeneralizedLandUseConfig land_use_config{};
    land_use_config.property_development_rate = 0.0;
    land_use::GeneralizedLandUseSystem land_use_system(world, housing, economy, land_use_config);
    land_use_system.set_zoning_system(&zoning);
    land_use::LandValueSystem land_value(world, economy, housing);
    land_value.update(0);
    land_use_system.set_land_value_system(&land_value);
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use_system);
    CHECK(civic_system.update(0).stable);

    transport::AggregateTransportDemand transport(world.chunks().size());
    transport::AggregateGoodsFlow goods(world.chunks().size());
    auto goods_state = goods.capture_persistent_state();
    for (auto& chunk : goods_state.chunks) chunk.industrial_logistics_accessibility = 0.10;
    CHECK(goods.restore_persistent_state(goods_state));
    building::BuildingDevelopmentConfig config{};
    config.update_period = 1;
    config.max_evaluations_per_update = 4;
    config.max_starts_per_update = 1;
    config.max_redevelopments_per_update = 1;
    config.construction_duration_low = 1;
    config.construction_duration_medium = 1;
    config.construction_duration_high = 1;
    config.pressure_threshold = 0.0;
    config.viability_threshold = 0.0;
    config.pressure_smoothing = 1.0;
    config.viability_smoothing = 1.0;
    config.rate_limit_capacity_per_update = 4'096.0;
    config.max_capacity_per_chunk = 4'096.0;
    config.decline_persistence_ticks = 2;
    config.abandonment_persistence_ticks = 4;
    config.recovery_persistence_ticks = 2;
    building::BuildingDevelopmentSystem development(world, config);
    const auto first = development.tick(0, zoning, housing, land_use_system, land_value, economy, transport, goods, {}, {}, civic_system);
    CHECK(first.updated);
    CHECK(first.total_possible_candidates == world.chunks().size() * building::BuildingUseCount);
    CHECK(first.actual_evaluated_candidates <= config.max_evaluations_per_update);
    CHECK(development.validate_invariants());
    CHECK(development.units()[0].evaluation_count == 1);

    std::vector<water::ChunkUtilityService> constrained_utilities(world.chunks().size());
    std::vector<power::ChunkPowerService> constrained_power(world.chunks().size());
    for (auto& service : constrained_utilities) service.combined_reliability = 0.10;
    for (auto& service : constrained_power) service.service_ratio = 0.10;
    const auto constrained = development.tick(1, zoning, housing, land_use_system, land_value, economy, transport, goods,
        constrained_utilities, constrained_power, civic_system);
    CHECK(constrained.updated);
    CHECK(development.units()[0].blocked_reason[0] == building::DevelopmentBlockedReason::Utility);

    std::vector<water::ChunkUtilityService> recovered_utilities(world.chunks().size());
    std::vector<power::ChunkPowerService> recovered_power(world.chunks().size());
    for (auto& service : recovered_utilities) service.combined_reliability = 1.0;
    for (auto& service : recovered_power) service.service_ratio = 1.0;
    const auto recovered = development.tick(2, zoning, housing, land_use_system, land_value, economy, transport, goods,
        recovered_utilities, recovered_power, civic_system);
    CHECK(recovered.updated && recovered.stable);
    CHECK(development.validate_invariants());
    CHECK(development.units()[0].blocked_reason[2] == building::DevelopmentBlockedReason::Freight);

    const auto capacity_before_rezone = development.units()[0].capacity[0];
    CHECK(zoning.create_rectangle({-10'000.0, -10'000.0, 10'000.0, 10'000.0}, land_use::ZoningDesignationType::NoDevelopment) != 0);
    development.tick(3, zoning, housing, land_use_system, land_value, economy, transport, goods,
        recovered_utilities, recovered_power, civic_system);
    CHECK(development.units()[0].blocked_reason[0] == building::DevelopmentBlockedReason::Zoning);
    CHECK(development.units()[0].capacity[0] >= capacity_before_rezone);

    building::ParcelBuildingConfig office_parcel_config{};
    office_parcel_config.maximum_parcels_per_chunk = 1;
    office_parcel_config.update_period = 1;
    office_parcel_config.maximum_starts = 1;
    office_parcel_config.maximum_building_evaluations = 1;
    office_parcel_config.construction_duration_low = 1;
    office_parcel_config.construction_duration_medium = 1;
    office_parcel_config.construction_duration_high = 1;
    building::ParcelBuildingSystem office_parcels(1U, office_parcel_config);
    const building::ParcelFormationInput office_formation{1U, 1.0, 1U, 1.0, 0.0, building::BuildingUse::Office, 1.0};
    CHECK(office_parcels.rebuild_dirty(std::span<const building::ParcelFormationInput>(&office_formation, 1U)) == 1U);
    CHECK(office_parcels.parcels().size() == 1U);
    building::ParcelDevelopmentInput office_development{};
    office_development.demand[static_cast<std::size_t>(building::BuildingUse::Office)] = 1.0;
    office_development.land_value = 0.85;
    office_development.accessibility = 0.90;
    office_development.rail_accessibility = 0.80;
    office_development.freight_accessibility = 0.70;
    office_development.utility_service = {1.0, 1.0, 1.0, 1.0, 1.0};
    const auto office_reference = office_parcels.force_develop(
        {office_parcels.parcels()[0].id, office_parcels.parcels()[0].generation}, office_development, 0U);
    CHECK(office_reference.id != 0U);
    CHECK(office_parcels.find(office_reference)->land_use == building::BuildingUse::Office);
    CHECK(office_parcels.find(office_reference)->office_capacity > 0.0);
    std::vector<building::ParcelDevelopmentInput> office_inputs(1U, office_development);
    office_parcels.tick(1U, office_inputs, true);
    office_parcels.tick(2U, office_inputs, true);
    CHECK(office_parcels.find(office_reference)->office_occupancy > 0.0);

    const auto saved = development.capture_persistent_state();
    building::BuildingDevelopmentSystem restored(world, config);
    std::string error;
    CHECK(restored.restore_persistent_state(saved, &error));
    CHECK(restored.state_hash() == development.state_hash());
    CHECK(restored.validate_invariants());
}

void persistence_tests() {
    using namespace metroplex;
    const auto path = std::filesystem::temp_directory_path() / "metroplex_persistence_test.mplxsave";
    const auto bad_path = std::filesystem::temp_directory_path() / "metroplex_persistence_test_bad.mplxsave";
    const auto legacy_path = std::filesystem::temp_directory_path() / "metroplex_persistence_test_v15.mplxsave";
    const auto blueprint_path = std::filesystem::temp_directory_path() /
        "metroplex_persistence_test_terrain_v4.mplxsave";
    const auto rail_v3_path = std::filesystem::temp_directory_path() /
        "metroplex_persistence_test_rail_v3.mplxsave";
    const auto rail_v2_path = std::filesystem::temp_directory_path() /
        "metroplex_persistence_test_rail_v2.mplxsave";
    const auto generic_rail_path = std::filesystem::temp_directory_path() /
        "metroplex_persistence_test_generic_rail.mplxsave";
    const auto bad_utility_path = std::filesystem::temp_directory_path() /
        "metroplex_persistence_test_bad_utility.mplxsave";
    world::ChunkWorld world({1'000, 4, 0x515A7E});
    economy::AggregateEconomy economy(world);
    water::WaterNetwork water;
    water::SewageNetwork sewage;
    power::PowerNetwork power;
    water::PopulationUtilityLoop water_loop(world, water, sewage);
    power::PopulationPowerLoop power_loop(world, power, &economy);
    simulation::MigrationAttractivenessSystem migration(world.chunks().size());
    land_use::ResidentialHousingSystem housing(world);
    land_use::ZoningSystem zoning(world);
    land_use::GeneralizedLandUseSystem land_use(world, housing, economy);
    land_use.set_zoning_system(&zoning);
    land_use::LandValueSystem land_value(world, economy, housing);
    std::vector<land_use::LandValueExternalInput> land_value_inputs(world.chunks().size());
    for (std::size_t index = 0; index < land_value_inputs.size(); ++index) {
        land_value_inputs[index].customer_accessibility = 0.25 + 0.10 * static_cast<double>(index);
        land_value_inputs[index].civic_quality = 0.55 + 0.05 * static_cast<double>(index);
    }
    land_value.set_external_inputs(land_value_inputs);
    (void)land_value.update(0);
    land_use.set_land_value_system(&land_value);
    std::vector<simulation::MigrationResidentialInput> migration_inputs(world.chunks().size());
    for (std::size_t index = 0; index < migration_inputs.size(); ++index) {
        migration_inputs[index].chunk = world.chunks()[index].coord();
        migration_inputs[index].housing_affordability = 0.45 + 0.05 * static_cast<double>(index);
        migration_inputs[index].housing_vacancy = 0.25 + 0.10 * static_cast<double>(index);
        migration_inputs[index].residential_capacity = 100.0 + 10.0 * static_cast<double>(index);
        migration_inputs[index].residential_land_value = 0.35 + 0.05 * static_cast<double>(index);
        migration_inputs[index].employment_accessibility = 0.40 + 0.04 * static_cast<double>(index);
        migration_inputs[index].commute_burden = 0.20;
        migration_inputs[index].civic_outcome = 0.60;
        migration_inputs[index].local_economic_condition = 0.55;
    }
    migration.set_residential_inputs(migration_inputs);
    terrain::TerrainConfig legacy_terrain_config{};
    legacy_terrain_config.generator_version = terrain::terrain_generator_legacy_version;
    terrain::TerrainHeightfield terrain(legacy_terrain_config);
    transport::RoadNetworkSource roads = transport::RoadNetworkSource::make_irregular_fixture();
    CHECK(zoning.create_rectangle({1.0, 1.0, 2.0, 2.0, 0.625},
        land_use::ZoningDesignationType::Residential, 2) != 0U);
    persistence::WorldSaveState state{};
    state.simulation_tick = 7;
    state.world = world.capture_persistent_state(); state.economy = economy.capture_persistent_state(); state.terrain = terrain.capture_persistent_state();
    state.roads = roads.capture_persistent_state(); state.zoning = zoning.capture_persistent_state(); state.housing = housing.capture_persistent_state();
    corridor::CorridorRuntimeState corridor_runtime;
    std::string corridor_error;
    CHECK(corridor_runtime.restore({}, roads, {}, &corridor_error));
    auto saved_custom_road = transport::road_corridor_definition(transport::RoadProfile::Local);
    saved_custom_road.asset_id = {0x5341564556320001ULL, 0x435553544F4D0001ULL};
    saved_custom_road.revision = 7U;
    saved_custom_road.name = "Persistence Custom Road rev7";
    saved_custom_road.elements.front().width += 0.4;
    CHECK(corridor_runtime.bind_segment(roads, roads.segments().front().id, saved_custom_road, &corridor_error));
    state.corridors = corridor_runtime.capture(roads);
    state.land_use = land_use.capture_persistent_state(); state.land_value = land_value.capture_persistent_state(); state.migration = migration.capture_persistent_state(); state.water = water.capture_persistent_state();
    state.sewage = sewage.capture_persistent_state(); state.water_loop = water_loop.capture_persistent_state(); state.power = power.capture_persistent_state();
    state.power_loop = power_loop.capture_persistent_state();
    transport::RoadNetwork routing = transport::RoadNetwork::compile_trusted(roads);
    transport::AggregateTransportDemand transport_demand(world.chunks().size());
    transport::AggregateGoodsFlow goods_flow(world.chunks().size());
    CHECK(goods_flow.add_gateway({21U, 0U, 100'000.0, 100'000.0, 100'000.0, 100'000.0, 1.0, 1.0, true}));
    const auto transport_mapping = transport::map_chunks_to_network(world, routing);
    goods_flow.tick(0, world, economy, land_use, transport_demand, routing, transport_mapping);
    state.transport_demand = transport_demand.capture_persistent_state();
    state.goods_flow = goods_flow.capture_persistent_state();
    state.land_use = land_use.capture_persistent_state();
    finance::MunicipalFinanceSystem municipal_finance(world.chunks().size());
    civic::CivicServiceSystem civic_system(world, economy, housing, land_use);
    civic_system.set_road_network(&routing);
    CHECK(civic_system.create_facility(civic::CivicServiceType::Fire, world.chunks()[0].coord(), 100.0) != 0);
    CHECK(civic_system.update(0).stable);
    civic::CivicOutcomeSystem outcomes(world, civic_system, economy);
    CHECK(outcomes.update(0).stable);
    state.economy = economy.capture_persistent_state();
    state.civic = civic_system.capture_persistent_state();
    state.outcomes = outcomes.capture_persistent_state();
    building::BuildingDevelopmentSystem development(world);
    state.building_development = development.capture_persistent_state();
    building::ParcelBuildingSystem parcel_building_save(world.chunks().size());
    state.has_parcel_buildings = true;
    state.parcel_buildings = parcel_building_save.capture_persistent_state();
    municipal_finance.tick(0, world, economy, housing, land_use, civic_system, roads);
    CHECK(municipal_finance.issue_bond(100.0, 10U));
    CHECK(municipal_finance.record_capital_expenditure(75.0, "Save test road"));
    state.municipal_finance = municipal_finance.capture_persistent_state();
    state.land_use = land_use.capture_persistent_state();
    state.housing = housing.capture_persistent_state();
    // Rail section v3 persists both the exact platform stop selected by a
    // line and the immutable per-station Asset Builder binding.  A station
    // with no binding remains the intentional generic compatibility path.
    terrain::TerrainConfig rail_save_terrain_config{};
    rail_save_terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield rail_save_terrain(rail_save_terrain_config);
    rail_save_terrain.ensure_resident({0, 0});
    rail_save_terrain.ensure_resident({1, 0});
    rail_save_terrain.ensure_resident({2, 0});
    rail::RailNetwork rail_save_network;
    const rail::StationDocumentRevision rail_save_station_asset{
        rail::StationDocumentKind::SurfaceSidePlatform,
        rail::rail_surface_side_platform_recipe_revision,
        {assets::AssetUuid{{0x51A71001U, 0xA55E7001U, 0x00000001U, 0x00000007U}}, 1U},
        0x7E11A55E00000001ULL};
    const auto rail_save_a = rail_save_network.add_station(1.0, 16.0, "Save A",
        rail_save_terrain, 2U, rail::RailElevationMode::Surface,
        rail_save_station_asset);
    const auto rail_save_b = rail_save_network.add_station(30.0, 16.0, "Save B",
        rail_save_terrain);
    const auto rail_save_local = rail_save_network.add_station(90.0, 16.0,
        "Save Local", rail_save_terrain, 2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar, 0.625);
    const auto rail_save_depot = rail_save_network.add_depot(55.0, 16.0,
        rail_save_terrain, 8U, -0.45);
    const auto rail_save_a_port = rail_save_network.station_port(rail_save_a, 1U, 1U);
    const auto rail_save_b_port = rail_save_network.station_port(rail_save_b, 1U, 0U);
    const auto rail_save_a_stop = rail_save_network.station_stop(rail_save_a, 1U);
    const auto rail_save_b_stop = rail_save_network.station_stop(rail_save_b, 1U);
    CHECK(rail_save_a != 0U && rail_save_b != 0U && rail_save_local != 0U &&
        rail_save_depot != 0U &&
        rail_save_a_port && rail_save_b_port &&
        rail_save_a_stop && rail_save_b_stop);
    const auto rail_save_track = rail_save_network.build_track({rail_save_a_port->x,
        rail_save_a_port->z, rail_save_b_port->x, rail_save_b_port->z}, rail_save_terrain);
    CHECK(rail_save_track.success());
    std::array<rail::RailServiceStop, 2U> rail_save_stops{};
    rail_save_stops[0].station_id = rail_save_a;
    rail_save_stops[0].stop_node_id = rail_save_a_stop->node_id;
    rail_save_stops[0].track_index = rail_save_a_stop->track_index;
    rail_save_stops[1].station_id = rail_save_b;
    rail_save_stops[1].stop_node_id = rail_save_b_stop->node_id;
    rail_save_stops[1].track_index = rail_save_b_stop->track_index;
    const auto rail_save_route = rail_save_network.route_between_stops(
        rail_save_stops[0], rail_save_stops[1]);
    CHECK(rail_save_route.size() == 1U && rail_save_route.front() == rail_save_track.edge);
    const auto rail_save_service = rail_save_network.create_service("Platform save",
        rail::RailServiceType::Local, rail_save_stops, rail_save_route);
    CHECK(rail_save_service != 0U);
    const assets::AssetRevision rail_save_vehicle_asset{
        assets::AssetUuid{{0xE2330000U, 0x00000010U, 0xA55E7001U, 0x00000001U}}, 7U};
    const auto rail_hash_without_vehicle_asset = rail_save_network.state_hash();
    CHECK(!rail_save_network.set_service_vehicle_asset(rail_save_service,
        {rail_save_vehicle_asset.id, 0U}));
    CHECK(rail_save_network.state_hash() == rail_hash_without_vehicle_asset);
    CHECK(rail_save_network.set_service_vehicle_asset(rail_save_service,
        rail_save_vehicle_asset));
    CHECK(rail_save_network.state_hash() != rail_hash_without_vehicle_asset);
    CHECK(rail_save_network.set_service_vehicle_asset(rail_save_service, {}) &&
        rail_save_network.state_hash() == rail_hash_without_vehicle_asset);
    CHECK(rail_save_network.set_service_vehicle_asset(rail_save_service,
        rail_save_vehicle_asset));
    const auto expected_rail_save_stops = rail_save_network.services().front().stop_points;
    state.rail = rail_save_network.capture_persistent_state();
    rail::RailVehicleRuntime rail_save_runtime;
    CHECK(rail_save_runtime.bind_service(rail_save_network, rail_save_service,
        {10.0, 80.0, 1.0, 1.4}, 1U).success());
    for (std::uint32_t tick = 0U; tick < 500U; ++tick)
        (void)rail_save_runtime.tick(rail_save_network);
    state.has_rail_vehicles = true;
    state.rail_vehicles = rail_save_runtime.capture_persistent_state();
    // Placement is not derivable from utility capacity records: preserve the
    // exact visual kinds, their simulation node and their footprint.
    state.has_utility_facilities = true;
    state.utility_facilities.next_node_id = 9'100U;
    state.utility_facilities.next_record_id = 9'200U;
    state.utility_facilities.next_connection_id = 9'300U;
    constexpr std::array utility_kinds{
        persistence::UtilityFacilitySaveKind::WaterPlant,
        persistence::UtilityFacilitySaveKind::SewagePlant,
        persistence::UtilityFacilitySaveKind::OilPowerPlant,
        persistence::UtilityFacilitySaveKind::Landfill,
        persistence::UtilityFacilitySaveKind::WasteIncinerator,
        persistence::UtilityFacilitySaveKind::PocketPark,
        persistence::UtilityFacilitySaveKind::StationPlaza,
        persistence::UtilityFacilitySaveKind::MegaSolar,
        persistence::UtilityFacilitySaveKind::WindTurbine,
        persistence::UtilityFacilitySaveKind::LargeWindTurbine};
    for (std::size_t index = 0U; index < utility_kinds.size(); ++index) {
        const auto node_id = 9'001U + index;
        const auto x = 12.0 + static_cast<double>(index) * 20.0;
        const auto z = -8.0 + static_cast<double>(index) * 3.0;
        state.water.nodes.push_back({node_id, x, z});
        state.sewage.nodes.push_back({node_id, x, z});
        state.power.nodes.push_back({node_id, x, z});
        state.utility_facilities.placements.push_back({node_id,
            utility_kinds[index], x, z, 24.0 + index, 18.0 + index,
            0.125 * static_cast<double>(index)});
    }
    state.water.sources.push_back({9'101U, 9'001U,
        water::WaterSourceType::Reservoir, 250.0, 1.0, true});
    state.sewage.treatments.push_back({9'102U, 9'002U, 250.0, 250.0, 250.0, true});
    state.power.generators.push_back({9'105U, 9'003U,
        power::PowerGeneratorType::Generic, 250.0, true});
    state.power.generators.push_back({9'107U, 9'005U,
        power::PowerGeneratorType::Generic, 100.0, true});
    state.power.generators.push_back({9'108U, 9'008U,
        power::PowerGeneratorType::Variable, 300.0, true});
    state.power.generators.push_back({9'109U, 9'009U,
        power::PowerGeneratorType::Variable, 160.0, true});
    state.power.generators.push_back({9'110U, 9'010U,
        power::PowerGeneratorType::Variable, 600.0, true});
    state.has_chronology = true;
    state.solar_hour = 17.25;
    ui::HistorySnapshot dated_history{};
    dated_history.tick = 7U;
    dated_history.year = 1950U;
    dated_history.month = 1U;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::Population)] = 1'000.0;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::ChildPopulation)] = 180.0;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::EconomicOutput)] = 52'000.0;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::GeneralLandValue)] = 0.72;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::TaxRateResidentialTarget)] = 0.015;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::TaxRateResidentialEffective)] = 0.0125;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::FundingEducationTarget)] = 1.20;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::FundingEducationEffective)] = 1.10;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::FireServiceOutcome)] = 0.81;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::PoliceServiceOutcome)] = 0.82;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::HealthOutcome)] = 0.83;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::HumanCapitalOutcome)] = 0.71;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::PublicSafetyOutcome)] = 0.84;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::ConstructionStartsTotal)] = 14.0;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::ConstructionCompletionsTotal)] = 9.0;
    dated_history.values[static_cast<std::size_t>(ui::HistoryMetric::BuildingsUnderConstruction)] = 5.0;
    state.history.samples.push_back(dated_history);
    CHECK(state.rail.stations.size() == 3U &&
        state.rail.stations[0].document_revision == rail_save_station_asset &&
        !state.rail.stations[1].document_revision.bound() &&
        state.rail.stations[2].layout == rail::RailStationLayout::LocalThreeCar &&
        std::abs(state.rail.stations[2].heading_radians - 0.625) < 1.0e-12 &&
        state.rail.depots.size() == 1U &&
        std::abs(state.rail.depots.front().heading_radians + 0.45) < 1.0e-12);
    persistence::SaveError error{};
    persistence::SaveReport save_report{};
    CHECK(!state.rail.services.empty());
    state.rail.services.front().vehicle_capacity = 777U;
    CHECK(persistence::save_world(path, state, &save_report, &error));
    CHECK(save_report.format_version == persistence::SaveFormatVersion);
    const auto terrain_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Terrain;
    });
    CHECK(terrain_section != save_report.sections.end() && terrain_section->version == 3U);
    const auto zoning_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Zoning;
    });
    CHECK(zoning_section != save_report.sections.end() && zoning_section->version == 2U);
    const auto corridor_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Corridors;
    });
    CHECK(corridor_section != save_report.sections.end() && corridor_section->version == 1U);
    const auto rail_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Rail;
    });
    CHECK(rail_section != save_report.sections.end() && rail_section->version == 11U);
    const auto utility_facility_section = std::find_if(save_report.sections.begin(),
        save_report.sections.end(), [](const auto& section) {
            return section.id == persistence::SaveSectionId::UtilityFacilities;
        });
    CHECK(utility_facility_section != save_report.sections.end() &&
        utility_facility_section->version == 2U);
    const auto chronology_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Chronology;
    });
    CHECK(chronology_section != save_report.sections.end() && chronology_section->version == 5U);
    const auto economy_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Economy;
    });
    CHECK(economy_section != save_report.sections.end() && economy_section->version == 4U);
    const auto land_value_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::LandValue;
    });
    CHECK(land_value_section != save_report.sections.end() && land_value_section->version == 4U);
    const auto outcome_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Outcomes;
    });
    CHECK(outcome_section != save_report.sections.end() && outcome_section->version == 2U);
    const auto finance_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::MunicipalFinance;
    });
    CHECK(finance_section != save_report.sections.end() && finance_section->version == 6U);
    const auto parcel_building_section = std::find_if(save_report.sections.begin(), save_report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::ParcelBuildings;
    });
    CHECK(parcel_building_section != save_report.sections.end() &&
        parcel_building_section->version == persistence::BuildingSaveVersion);
    persistence::WorldSaveState loaded{};
    persistence::SaveReport load_report{};
    CHECK(persistence::load_world(path, loaded, &load_report, &error));
    CHECK(load_report.format_version == persistence::SaveFormatVersion);
    CHECK(loaded.terrain.config.generator_version == terrain::terrain_generator_legacy_version);
    auto blueprint_state = state;
    terrain::TerrainConfig blueprint_config{};
    blueprint_config.fixture = terrain::TerrainFixture::RiverValley;
    blueprint_config.seed = 0x5445525241434534ULL;
    blueprint_config.generator_version = terrain::terrain_generator_blueprint_version;
    blueprint_config.blueprint_preset = terrain::TerrainBlueprintPreset::MountainBasin;
    terrain::TerrainHeightfield blueprint_terrain(blueprint_config);
    blueprint_state.terrain = blueprint_terrain.capture_persistent_state();
    CHECK(persistence::save_world(blueprint_path, blueprint_state, nullptr, &error));
    persistence::WorldSaveState blueprint_loaded{};
    CHECK(persistence::load_world(blueprint_path, blueprint_loaded, nullptr, &error));
    CHECK(blueprint_loaded.terrain.config.fixture == terrain::TerrainFixture::RiverValley);
    CHECK(blueprint_loaded.terrain.config.generator_version ==
        terrain::terrain_generator_blueprint_version);
    CHECK(blueprint_loaded.terrain.config.blueprint_preset ==
        terrain::TerrainBlueprintPreset::MountainBasin);
    terrain::TerrainHeightfield blueprint_restored;
    std::string blueprint_restore_error;
    CHECK(blueprint_restored.restore_persistent_state(
        blueprint_loaded.terrain, &blueprint_restore_error));
    CHECK(blueprint_restore_error.empty());
    CHECK(blueprint_restored.suggested_start().available);
    // The newest preset is encoded by terrain section v3 rather than silently
    // falling back to River Terrace when a Lakeside world is reopened.
    blueprint_config.blueprint_preset = terrain::TerrainBlueprintPreset::LakesideBasin;
    terrain::TerrainHeightfield lakeside_terrain(blueprint_config);
    blueprint_state.terrain = lakeside_terrain.capture_persistent_state();
    CHECK(persistence::save_world(blueprint_path, blueprint_state, nullptr, &error));
    persistence::WorldSaveState lakeside_loaded{};
    CHECK(persistence::load_world(blueprint_path, lakeside_loaded, nullptr, &error));
    CHECK(lakeside_loaded.terrain.config.blueprint_preset ==
        terrain::TerrainBlueprintPreset::LakesideBasin);
    terrain::TerrainHeightfield lakeside_restored;
    CHECK(lakeside_restored.restore_persistent_state(
        lakeside_loaded.terrain, &blueprint_restore_error));
    CHECK(lakeside_restored.config().blueprint_preset ==
        terrain::TerrainBlueprintPreset::LakesideBasin);
    CHECK(lakeside_restored.authored_lakes().size() == 1U);
    CHECK(loaded.zoning.designations.size() == 1U);
    CHECK(loaded.has_parcel_buildings &&
        loaded.parcel_buildings.dirty_chunks.size() == world.chunks().size());
    CHECK(loaded.has_chronology && std::abs(loaded.solar_hour - 17.25) < 1.0e-12);
    CHECK(loaded.history.samples.size() == 1U &&
        loaded.history.samples.front().year == 1950U &&
        loaded.history.samples.front().month == 1U);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::ChildPopulation)] == 180.0);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::EconomicOutput)] == 52'000.0);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::GeneralLandValue)] == 0.72);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::TaxRateResidentialTarget)] == 0.015);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::TaxRateResidentialEffective)] == 0.0125);
    CHECK(loaded.rail.services.front().vehicle_capacity == 777U);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::FundingEducationTarget)] == 1.20);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::FundingEducationEffective)] == 1.10);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::FireServiceOutcome)] == 0.81);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::PublicSafetyOutcome)] == 0.84);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::ConstructionStartsTotal)] == 14.0);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::ConstructionCompletionsTotal)] == 9.0);
    CHECK(loaded.history.samples.front().values[static_cast<std::size_t>(ui::HistoryMetric::BuildingsUnderConstruction)] == 5.0);
    CHECK(loaded.land_value.external_inputs.front().civic_quality == 0.55);
    CHECK(loaded.land_value.states.front().market_price_index ==
        state.land_value.states.front().market_price_index);
    CHECK(loaded.land_value.states.front().fundamental_price_index ==
        state.land_value.states.front().fundamental_price_index);
    CHECK(loaded.land_value.states.front().credit_stress ==
        state.land_value.states.front().credit_stress);
    CHECK(loaded.outcomes.chunks.front().public_safety >= loaded.outcomes.config.public_safety_floor);
    CHECK(loaded.municipal_finance.bonds.size() == 1U);
    CHECK(loaded.municipal_finance.bonds.front().principal == 100.0);
    CHECK(loaded.municipal_finance.bonds.front().term_years == 10U);
    CHECK(loaded.municipal_finance.current_cash_flow.capital_expenditure == 75.0);
    CHECK(loaded.municipal_finance.current_cash_flow.transactions.size() == 2U);
    CHECK(loaded.municipal_finance.current_cash_flow.transactions.back().label ==
        "Save test road");
    CHECK(loaded.economy.outcome_modifiers.front().public_safety_modifier >= 0.5);
    CHECK(std::abs(loaded.zoning.designations.front().area.rotation - 0.625) < 1.0e-12);
    CHECK(loaded.rail.services.size() == 1U &&
        loaded.rail.services.front().stop_points == expected_rail_save_stops &&
        loaded.rail.services.front().vehicle_asset == rail_save_vehicle_asset);
    CHECK(loaded.has_rail_vehicles && loaded.rail_vehicles.bindings.size() == 1U &&
        loaded.rail_vehicles.vehicles.size() == 1U);
    CHECK(loaded.has_utility_facilities &&
        loaded.utility_facilities.placements.size() == utility_kinds.size() &&
        loaded.utility_facilities.next_node_id == 9'100U &&
        loaded.utility_facilities.next_record_id == 9'200U &&
        loaded.utility_facilities.next_connection_id == 9'300U);
    for (std::size_t index = 0U; index < utility_kinds.size(); ++index) {
        const auto& facility = loaded.utility_facilities.placements[index];
        CHECK(facility.kind == utility_kinds[index] &&
            facility.utility_node_id == 9'001U + index &&
            std::abs(facility.x - (12.0 + static_cast<double>(index) * 20.0)) < 1.0e-12 &&
            std::abs(facility.rotation - 0.125 * static_cast<double>(index)) < 1.0e-12);
    }
    CHECK(loaded.rail.stations.size() == 3U &&
        loaded.rail.stations[0].document_revision == rail_save_station_asset &&
        !loaded.rail.stations[1].document_revision.bound() &&
        loaded.rail.stations[2].layout == rail::RailStationLayout::LocalThreeCar &&
        std::abs(loaded.rail.stations[2].heading_radians - 0.625) < 1.0e-12 &&
        loaded.rail.depots.size() == 1U &&
        std::abs(loaded.rail.depots.front().heading_radians + 0.45) < 1.0e-12);
    rail::RailNetwork loaded_rail_save_network;
    CHECK(loaded_rail_save_network.restore_persistent_state(loaded.rail));
    CHECK(loaded_rail_save_network.services().front().stop_points == expected_rail_save_stops &&
        loaded_rail_save_network.services().front().stop_points.front().track_index == 1U &&
        loaded_rail_save_network.services().front().vehicle_asset ==
            rail_save_vehicle_asset);
    rail::RailVehicleRuntime loaded_rail_vehicle_runtime;
    CHECK(loaded_rail_vehicle_runtime.restore_persistent_state(
        loaded_rail_save_network, loaded.rail_vehicles));
    CHECK(loaded_rail_vehicle_runtime.states().front().fixed_ticks_elapsed ==
        rail_save_runtime.states().front().fixed_ticks_elapsed);
    CHECK(std::abs(loaded_rail_vehicle_runtime.states().front().metres_along_route_edge -
        rail_save_runtime.states().front().metres_along_route_edge) < 1.0e-9);
    // The ordinary (non-Asset-Builder) fleet has its own v8 payload. Restore
    // must continue exact position, dwell state, direction and derived pose.
    auto generic_rail_state = state;
    generic_rail_state.has_rail_vehicles = false;
    generic_rail_state.rail_vehicles = {};
    generic_rail_state.has_generic_rail_vehicles = true;
    generic_rail_state.generic_rail_vehicles = state.rail_vehicles;
    persistence::SaveReport generic_save_report{};
    CHECK(persistence::save_world(generic_rail_path, generic_rail_state,
        &generic_save_report, &error));
    persistence::WorldSaveState generic_loaded{};
    CHECK(persistence::load_world(generic_rail_path, generic_loaded, nullptr, &error));
    CHECK(!generic_loaded.has_rail_vehicles &&
        generic_loaded.has_generic_rail_vehicles &&
        generic_loaded.generic_rail_vehicles.vehicles.size() == 1U);
    rail::RailNetwork generic_loaded_network;
    rail::RailVehicleRuntime generic_loaded_runtime;
    CHECK(generic_loaded_network.restore_persistent_state(generic_loaded.rail) &&
        generic_loaded_runtime.restore_persistent_state(generic_loaded_network,
            generic_loaded.generic_rail_vehicles));
    const auto& generic_before = rail_save_runtime.states().front();
    const auto& generic_after = generic_loaded_runtime.states().front();
    CHECK(generic_after.fixed_ticks_elapsed == generic_before.fixed_ticks_elapsed &&
        generic_after.route_index == generic_before.route_index &&
        generic_after.travelling_forward == generic_before.travelling_forward &&
        generic_after.status == generic_before.status &&
        std::abs(generic_after.metres_along_route_edge -
            generic_before.metres_along_route_edge) < 1.0e-9 &&
        std::abs(generic_after.dwell_remaining_seconds -
            generic_before.dwell_remaining_seconds) < 1.0e-9);
    CHECK(generic_loaded_runtime.poses().size() == 1U &&
        rail_save_runtime.poses().size() == 1U &&
        std::abs(generic_loaded_runtime.poses().front().heading_radians -
            rail_save_runtime.poses().front().heading_radians) < 1.0e-9);
    (void)rail_save_runtime.tick(rail_save_network);
    (void)generic_loaded_runtime.tick(generic_loaded_network);
    CHECK(std::abs(generic_loaded_runtime.states().front().metres_along_route_edge -
        rail_save_runtime.states().front().metres_along_route_edge) < 1.0e-9 &&
        std::abs(generic_loaded_runtime.states().front().dwell_remaining_seconds -
            rail_save_runtime.states().front().dwell_remaining_seconds) < 1.0e-9);
    // v1/v2 state has no trailing station document record.  Its default
    // value restores as a generic station without altering rail topology.
    auto legacy_rail_state = loaded.rail;
    for (auto& station : legacy_rail_state.stations) station.document_revision = {};
    rail::RailNetwork legacy_rail_save_network;
    CHECK(legacy_rail_save_network.restore_persistent_state(legacy_rail_state));
    CHECK(std::all_of(legacy_rail_save_network.stations().begin(),
        legacy_rail_save_network.stations().end(), [](const auto& station) {
            return !station.document_revision.bound();
        }) && legacy_rail_save_network.validate_invariants() &&
        legacy_rail_save_network.state_hash() != loaded_rail_save_network.state_hash());
    CHECK(loaded.corridors.embedded_definitions.size() == state.corridors.embedded_definitions.size());
    CHECK(loaded.corridors.segment_bindings.size() == roads.segments().size());
    corridor::CorridorRuntimeState loaded_corridors;
    CHECK(loaded_corridors.restore(loaded.corridors, roads, {}, &corridor_error));
    const auto* loaded_custom = loaded_corridors.registry().find_runtime(saved_custom_road.asset_id, 7U);
    CHECK(loaded_custom != nullptr);
    if (loaded_custom != nullptr) {
        CHECK(loaded_custom->content_hash == corridor::compile_corridor_definition(saved_custom_road).runtime.content_hash);
    }
    CHECK(persistence::authoritative_state_hash(state) == persistence::authoritative_state_hash(loaded));
    auto moved_utility = state;
    moved_utility.utility_facilities.placements.front().x += 1.0;
    CHECK(persistence::authoritative_state_hash(moved_utility) !=
        persistence::authoritative_state_hash(state));
    auto malformed_utility = state;
    malformed_utility.utility_facilities.placements.front().width = 0.0;
    CHECK(!persistence::save_world(bad_utility_path, malformed_utility,
        nullptr, &error) && error.code == persistence::SaveErrorCode::InvalidReference);
    auto malformed_civic = state.civic;
    malformed_civic.facilities.push_back(malformed_civic.facilities.front());
    CHECK(!civic_system.restore_persistent_state(malformed_civic, nullptr));
    auto malformed_outcomes = state.outcomes;
    malformed_outcomes.chunks.front().health = 2.0;
    CHECK(!outcomes.restore_persistent_state(malformed_outcomes, nullptr));
    std::ifstream input(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
    CHECK(!bytes.empty());
    // Exercise the real Rail v3 migration by reducing a current v11 payload
    // to the exact v3 byte layout.  Rail is the final section, so all newer
    // trailing fields can be removed without relocating another section.
    auto rail_v3_bytes = bytes;
    const auto v3_read_u32 = [&rail_v3_bytes](std::size_t offset) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(
                rail_v3_bytes[offset + byte])) << (byte * 8U);
        return value;
    };
    const auto v3_read_u64 = [&rail_v3_bytes](std::size_t offset) {
        std::uint64_t value = 0U;
        for (std::size_t byte = 0U; byte < 8U; ++byte)
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(
                rail_v3_bytes[offset + byte])) << (byte * 8U);
        return value;
    };
    const auto v3_write_u32 = [&rail_v3_bytes](std::size_t offset,
        std::uint32_t value) {
        for (std::size_t byte = 0U; byte < 4U; ++byte)
            rail_v3_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    const auto v3_write_u64 = [&rail_v3_bytes](std::size_t offset,
        std::uint64_t value) {
        for (std::size_t byte = 0U; byte < 8U; ++byte)
            rail_v3_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    const auto v3_hash_range = [&rail_v3_bytes](std::size_t begin,
        std::size_t length) {
        std::uint64_t hash = 1469598103934665603ULL;
        for (std::size_t offset = begin; offset < begin + length; ++offset) {
            hash ^= static_cast<unsigned char>(rail_v3_bytes[offset]);
            hash *= 1099511628211ULL;
        }
        return hash;
    };
    const auto v3_directory_count = v3_read_u32(20U);
    std::size_t v3_rail_directory_entry = std::numeric_limits<std::size_t>::max();
    for (std::uint32_t index = 0U; index < v3_directory_count; ++index) {
        const auto entry = 40U + static_cast<std::size_t>(index) * 32U;
        if (v3_read_u32(entry) == static_cast<std::uint32_t>(
                persistence::SaveSectionId::Rail)) {
            v3_rail_directory_entry = entry;
            break;
        }
    }
    CHECK(v3_rail_directory_entry != std::numeric_limits<std::size_t>::max());
    const auto v3_rail_payload_offset = static_cast<std::size_t>(
        v3_read_u64(v3_rail_directory_entry + 8U));
    const auto rail_v11_size = static_cast<std::size_t>(
        v3_read_u64(v3_rail_directory_entry + 16U));
    CHECK(v3_read_u32(v3_rail_directory_entry + 4U) == 11U &&
        v3_rail_payload_offset + rail_v11_size == rail_v3_bytes.size());
    const std::size_t rail_v8_runtime_tail_size = 1U + 8U +
        state.rail_vehicles.bindings.size() * 44U + 8U +
        state.rail_vehicles.vehicles.size() * 95U + 1U;
    CHECK(state.has_rail_vehicles && !state.has_generic_rail_vehicles &&
        rail_v8_runtime_tail_size <= rail_v11_size);

    std::vector<std::pair<std::size_t, std::size_t>> v11_to_v3_removals;
    std::size_t rail_cursor_v11 = v3_rail_payload_offset;
    rail_cursor_v11 += 8U + state.rail.nodes.size() * 32U;
    rail_cursor_v11 += 8U;
    for (std::size_t index = 0U; index < state.rail.edges.size(); ++index) {
        rail_cursor_v11 += 75U;
        v11_to_v3_removals.push_back({rail_cursor_v11, 10U});
        rail_cursor_v11 += 10U;
    }
    rail_cursor_v11 += 8U;
    for (const auto& station : state.rail.stations) {
        rail_cursor_v11 += 130U + station.name.size() +
            station.connected_edges.size() * 8U;
        v11_to_v3_removals.push_back({rail_cursor_v11, 9U});
        rail_cursor_v11 += 9U;
    }
    rail_cursor_v11 += 8U;
    for (const auto& depot : state.rail.depots) {
        rail_cursor_v11 += 49U + depot.connected_edges.size() * 8U;
        v11_to_v3_removals.push_back({rail_cursor_v11, 8U});
        rail_cursor_v11 += 8U;
    }
    rail_cursor_v11 += 8U;
    for (const auto& service : state.rail.services) {
        rail_cursor_v11 += 150U + service.name.size() +
            service.route_edges.size() * 8U + service.stops.size() * 8U +
            service.stop_points.size() * 20U +
            service.stopping_pattern.size();
        // v4 asset revision (24 bytes) plus v10 motion/capacity (36 bytes).
        v11_to_v3_removals.push_back({rail_cursor_v11, 60U});
        rail_cursor_v11 += 60U;
        v11_to_v3_removals.push_back({rail_cursor_v11, 16U});
        rail_cursor_v11 += 16U;
    }
    constexpr std::size_t rail_metrics_and_next_ids_size = 176U;
    rail_cursor_v11 += rail_metrics_and_next_ids_size;
    CHECK(rail_cursor_v11 + rail_v8_runtime_tail_size ==
        v3_rail_payload_offset + rail_v11_size);
    v11_to_v3_removals.push_back({rail_cursor_v11,
        rail_v8_runtime_tail_size});

    std::size_t removed_from_v11 = 0U;
    for (const auto& range : v11_to_v3_removals) removed_from_v11 += range.second;
    for (auto iterator = v11_to_v3_removals.rbegin();
        iterator != v11_to_v3_removals.rend(); ++iterator) {
        CHECK(iterator->first + iterator->second <= rail_v3_bytes.size());
        rail_v3_bytes.erase(
            rail_v3_bytes.begin() + static_cast<std::ptrdiff_t>(iterator->first),
            rail_v3_bytes.begin() + static_cast<std::ptrdiff_t>(
                iterator->first + iterator->second));
    }
    const auto generated_rail_v3_size = rail_v11_size - removed_from_v11;
    v3_write_u32(v3_rail_directory_entry + 4U, 3U);
    v3_write_u64(v3_rail_directory_entry + 16U, generated_rail_v3_size);
    v3_write_u64(v3_rail_directory_entry + 24U,
        v3_hash_range(v3_rail_payload_offset, generated_rail_v3_size));
    v3_write_u64(24U, rail_v3_bytes.size());
    v3_write_u64(32U, 0U);
    v3_write_u64(32U, v3_hash_range(0U, rail_v3_bytes.size()));
    { std::ofstream rail_v3_output(rail_v3_path,
          std::ios::binary | std::ios::trunc);
      rail_v3_output.write(rail_v3_bytes.data(),
          static_cast<std::streamsize>(rail_v3_bytes.size())); }
    persistence::WorldSaveState rail_v3_loaded{};
    persistence::SaveReport rail_v3_report{};
    CHECK(persistence::load_world(rail_v3_path, rail_v3_loaded,
        &rail_v3_report, &error));
    const auto rail_v3_section = std::find_if(rail_v3_report.sections.begin(),
        rail_v3_report.sections.end(), [](const auto& section) {
            return section.id == persistence::SaveSectionId::Rail;
        });
    CHECK(rail_v3_section != rail_v3_report.sections.end() &&
        rail_v3_section->version == 3U);
    CHECK(rail_v3_loaded.rail.services.size() == 1U &&
        rail_v3_loaded.rail.services.front().vehicle_asset ==
            assets::AssetRevision{});
    auto expected_v3_state = loaded.rail;
    for (auto& service : expected_v3_state.services) service.vehicle_asset = {};
    for (auto& station : expected_v3_state.stations) {
        station.layout = rail::RailStationLayout::LegacyCompact;
        station.heading_radians = 0.0;
    }
    for (auto& edge : expected_v3_state.edges) {
        edge.station_internal = false;
        edge.station_id = 0U;
        edge.station_track_index = 0U;
    }
    for (auto& depot : expected_v3_state.depots) depot.heading_radians = 0.0;
    rail::RailNetwork expected_v3_network;
    rail::RailNetwork migrated_v3_network;
    CHECK(expected_v3_network.restore_persistent_state(expected_v3_state) &&
        migrated_v3_network.restore_persistent_state(rail_v3_loaded.rail) &&
        migrated_v3_network.state_hash() == expected_v3_network.state_hash());
    // Exercise the real on-disk Rail v2 decoder.  Rail is the final section,
    // so removing the v3 per-station 37-byte immutable binding records does
    // not require relocating any other payload.
    auto rail_v2_bytes = rail_v3_bytes;
    const auto v2_read_u32 = [&rail_v2_bytes](std::size_t offset) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(
                rail_v2_bytes[offset + byte])) << (byte * 8U);
        return value;
    };
    const auto v2_read_u64 = [&rail_v2_bytes](std::size_t offset) {
        std::uint64_t value = 0U;
        for (std::size_t byte = 0U; byte < 8U; ++byte)
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(
                rail_v2_bytes[offset + byte])) << (byte * 8U);
        return value;
    };
    const auto v2_write_u32 = [&rail_v2_bytes](std::size_t offset, std::uint32_t value) {
        for (std::size_t byte = 0U; byte < 4U; ++byte)
            rail_v2_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    const auto v2_write_u64 = [&rail_v2_bytes](std::size_t offset, std::uint64_t value) {
        for (std::size_t byte = 0U; byte < 8U; ++byte)
            rail_v2_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    const auto v2_hash_range = [&rail_v2_bytes](std::size_t begin, std::size_t length) {
        std::uint64_t hash = 1469598103934665603ULL;
        for (std::size_t offset = begin; offset < begin + length; ++offset) {
            hash ^= static_cast<unsigned char>(rail_v2_bytes[offset]);
            hash *= 1099511628211ULL;
        }
        return hash;
    };
    const auto v2_directory_count = v2_read_u32(20U);
    std::size_t rail_directory_entry = std::numeric_limits<std::size_t>::max();
    for (std::uint32_t index = 0U; index < v2_directory_count; ++index) {
        const auto entry = 40U + static_cast<std::size_t>(index) * 32U;
        if (v2_read_u32(entry) == static_cast<std::uint32_t>(
                persistence::SaveSectionId::Rail)) {
            rail_directory_entry = entry;
            break;
        }
    }
    CHECK(rail_directory_entry != std::numeric_limits<std::size_t>::max());
    const auto rail_payload_offset = static_cast<std::size_t>(
        v2_read_u64(rail_directory_entry + 8U));
    const auto rail_v3_size = static_cast<std::size_t>(
        v2_read_u64(rail_directory_entry + 16U));
    CHECK(v2_read_u32(rail_directory_entry + 4U) == 3U &&
        rail_payload_offset + rail_v3_size == rail_v2_bytes.size());
    std::size_t rail_cursor = rail_payload_offset;
    rail_cursor += 8U + state.rail.nodes.size() * 32U;
    rail_cursor += 8U + state.rail.edges.size() * 75U;
    rail_cursor += 8U;
    std::vector<std::size_t> station_revision_offsets;
    station_revision_offsets.reserve(state.rail.stations.size());
    for (const auto& station : state.rail.stations) {
        rail_cursor += 93U + station.name.size() + station.connected_edges.size() * 8U;
        station_revision_offsets.push_back(rail_cursor);
        rail_cursor += 37U;
    }
    CHECK(rail_cursor <= rail_payload_offset + rail_v3_size);
    for (auto iterator = station_revision_offsets.rbegin();
        iterator != station_revision_offsets.rend(); ++iterator) {
        CHECK(*iterator + 37U <= rail_v2_bytes.size());
        rail_v2_bytes.erase(rail_v2_bytes.begin() + static_cast<std::ptrdiff_t>(*iterator),
            rail_v2_bytes.begin() + static_cast<std::ptrdiff_t>(*iterator + 37U));
    }
    const auto rail_v2_size = rail_v3_size - station_revision_offsets.size() * 37U;
    v2_write_u32(rail_directory_entry + 4U, 2U);
    v2_write_u64(rail_directory_entry + 16U, rail_v2_size);
    v2_write_u64(rail_directory_entry + 24U,
        v2_hash_range(rail_payload_offset, rail_v2_size));
    v2_write_u64(24U, rail_v2_bytes.size());
    v2_write_u64(32U, 0U);
    v2_write_u64(32U, v2_hash_range(0U, rail_v2_bytes.size()));
    { std::ofstream rail_v2_output(rail_v2_path, std::ios::binary | std::ios::trunc);
      rail_v2_output.write(rail_v2_bytes.data(),
          static_cast<std::streamsize>(rail_v2_bytes.size())); }
    persistence::WorldSaveState rail_v2_loaded{};
    persistence::SaveReport rail_v2_report{};
    CHECK(persistence::load_world(rail_v2_path, rail_v2_loaded, &rail_v2_report, &error));
    const auto rail_v2_section = std::find_if(rail_v2_report.sections.begin(),
        rail_v2_report.sections.end(), [](const auto& section) {
            return section.id == persistence::SaveSectionId::Rail;
        });
    CHECK(rail_v2_section != rail_v2_report.sections.end() &&
        rail_v2_section->version == 2U);
    CHECK(rail_v2_loaded.rail.services.size() == 1U &&
        rail_v2_loaded.rail.services.front().stop_points == expected_rail_save_stops &&
        rail_v2_loaded.rail.services.front().stop_points.front().track_index == 1U &&
        rail_v2_loaded.rail.services.front().vehicle_asset ==
            assets::AssetRevision{});
    CHECK(std::all_of(rail_v2_loaded.rail.stations.begin(),
        rail_v2_loaded.rail.stations.end(), [](const auto& station) {
            return !station.document_revision.bound();
        }));
    rail::RailNetwork rail_v2_migrated;
    CHECK(rail_v2_migrated.restore_persistent_state(rail_v2_loaded.rail) &&
        rail_v2_migrated.validate_invariants());
    auto legacy_bytes = bytes;
    const auto read_u32 = [&legacy_bytes](std::size_t offset) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(legacy_bytes[offset + byte])) << (byte * 8U);
        }
        return value;
    };
    const auto write_u32 = [&legacy_bytes](std::size_t offset, std::uint32_t value) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) legacy_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    const auto write_u64 = [&legacy_bytes](std::size_t offset, std::uint64_t value) {
        for (std::size_t byte = 0U; byte < 8U; ++byte) legacy_bytes[offset + byte] = static_cast<char>(value >> (byte * 8U));
    };
    write_u32(8U, 15U);
    const auto directory_count = read_u32(20U);
    bool corridor_directory_found = false;
    for (std::uint32_t index = 0U; index < directory_count; ++index) {
        const auto entry = 40U + static_cast<std::size_t>(index) * 32U;
        if (read_u32(entry) != static_cast<std::uint32_t>(persistence::SaveSectionId::Corridors)) continue;
        write_u32(entry, 63U); // Unknown zero-length v15 extension: Corridor section is absent.
        write_u64(entry + 16U, 0U);
        write_u64(entry + 24U, 1469598103934665603ULL);
        corridor_directory_found = true;
    }
    CHECK(corridor_directory_found);
    write_u64(32U, 0U);
    std::uint64_t legacy_checksum = 1469598103934665603ULL;
    for (const auto byte : legacy_bytes) {
        legacy_checksum ^= static_cast<unsigned char>(byte);
        legacy_checksum *= 1099511628211ULL;
    }
    write_u64(32U, legacy_checksum);
    { std::ofstream legacy_output(legacy_path, std::ios::binary | std::ios::trunc);
      legacy_output.write(legacy_bytes.data(), static_cast<std::streamsize>(legacy_bytes.size())); }
    persistence::WorldSaveState legacy_loaded{};
    persistence::SaveReport legacy_report{};
    CHECK(persistence::load_world(legacy_path, legacy_loaded, &legacy_report, &error));
    CHECK(legacy_report.format_version == 15U);
    CHECK(legacy_loaded.corridors.embedded_definitions.empty());
    CHECK(legacy_loaded.corridors.segment_bindings.empty());
    transport::RoadNetworkSource legacy_roads;
    CHECK(legacy_roads.restore_persistent_state(legacy_loaded.roads, &corridor_error));
    corridor::CorridorRuntimeState migrated_corridors;
    CHECK(migrated_corridors.restore(legacy_loaded.corridors, legacy_roads, {}, &corridor_error));
    CHECK(migrated_corridors.bindings().size() == legacy_roads.segments().size());
    bytes[0] ^= 0x7f;
    std::ofstream output(bad_path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    persistence::WorldSaveState ignored{};
    CHECK(!persistence::load_world(bad_path, ignored, nullptr, &error));
    std::error_code fs_error;
    std::filesystem::remove(path, fs_error);
    std::filesystem::remove(bad_path, fs_error);
    std::filesystem::remove(legacy_path, fs_error);
    std::filesystem::remove(blueprint_path, fs_error);
    std::filesystem::remove(rail_v3_path, fs_error);
    std::filesystem::remove(rail_v2_path, fs_error);
    std::filesystem::remove(generic_rail_path, fs_error);
    std::filesystem::remove(bad_utility_path, fs_error);
}

void rail_tests() {
    using namespace metroplex;
    const std::array<rail::RailAlignmentPoint, 3U> straight_alignment{{
        {0.0, 0.0}, {10.0, 0.0}, {20.0, 0.0}}};
    const std::array<rail::RailAlignmentPoint, 3U> twenty_metre_arc{{
        {20.0, 0.0}, {14.1421356237, 14.1421356237}, {0.0, 20.0}}};
    const std::array<rail::RailAlignmentPoint, 3U> ten_metre_arc{{
        {10.0, 0.0}, {7.0710678119, 7.0710678119}, {0.0, 10.0}}};
    CHECK(std::isinf(rail::rail_alignment_minimum_curve_radius(straight_alignment)));
    CHECK(rail::rail_alignment_minimum_curve_radius(twenty_metre_arc) >=
        rail::rail_minimum_curve_radius_metres - 1.0e-6);
    CHECK(rail::rail_alignment_minimum_curve_radius(ten_metre_arc) <
        rail::rail_minimum_curve_radius_metres);
    terrain::TerrainConfig config{}; config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100.0; config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(config); terrain.update_residency(8.0, 4.0, 2U);
    terrain::HydrologySystem hydrology; const auto& hydro = hydrology.rebuild(terrain);
    const auto water = terrain::WaterGeographySnapshot::build(terrain, hydro);
    rail::RailNetwork network;
    const auto first = network.build_track({1.0, 1.0, 10.0, 1.0}, terrain, &water);
    CHECK(first.success()); CHECK(first.applied_mode == rail::RailElevationMode::Surface);
    const auto second = network.build_track({10.0, 1.0, 18.0, 1.0, rail::RailElevationMode::Elevated}, terrain, &water);
    CHECK(second.success()); CHECK(network.edges().size() == 2U);
    const auto snapped = network.build_track({10.0, 1.0, 18.0, 1.0}, terrain, &water);
    CHECK(snapped.success());
    const auto snapped_edge = std::find_if(network.edges().begin(), network.edges().end(),
        [&snapped](const auto& edge) { return edge.id == snapped.edge; });
    const auto first_edge = std::find_if(network.edges().begin(), network.edges().end(),
        [&first](const auto& edge) { return edge.id == first.edge; });
    CHECK(snapped_edge != network.edges().end() && first_edge != network.edges().end());
    CHECK(snapped_edge->from == first_edge->to);
    const auto station_a = network.add_station(1.0, 1.0, "Suburb A", terrain);
    const auto station_b = network.add_station(10.0, 1.0, "Center", terrain);
    const auto station_c = network.add_station(18.0, 1.0, "Airport", terrain);
    const auto depot = network.add_depot(1.0, 1.0, terrain, 8U);
    const std::vector<rail::RailStationId> local_stops{station_a, station_b, station_c};
    const auto station_path = network.route_between_stations(station_a, station_c);
    CHECK(station_path.size() == 2U);
    if (station_path.size() == 2U)
        CHECK(station_path[0] == first.edge && station_path[1] == snapped.edge);
    const auto local = network.create_service("Local", rail::RailServiceType::Local,
        local_stops, station_path);
    const auto rapid = network.create_service("Rapid", rail::RailServiceType::Rapid,
        local_stops, station_path);
    const std::array<float, 4> route_preview_color{0.15F, 0.78F, 1.0F, 1.0F};
    const auto route_preview = graphics::build_rail_service_preview_mesh(
        network, station_path, std::array<rail::RailStationId, 2U>{station_a, station_c},
        route_preview_color, &terrain);
    CHECK(!route_preview.indices.empty());
    CHECK(route_preview.structural_values.size() == route_preview.vertices.size());
    CHECK(local != 0U && rapid != 0U); CHECK(network.assign_depot(local, depot)); CHECK(network.assign_depot(rapid, depot));
    CHECK(network.assign_trainsets(local, 4U)); CHECK(network.assign_trainsets(rapid, 2U));
    const bool rapid_pattern[] = {true, false, true}; CHECK(network.set_service_pattern(rapid, rapid_pattern));
    CHECK(network.set_service_state(local, rail::RailOperatingState::Active)); CHECK(network.set_service_state(rapid, rail::RailOperatingState::Active));
    network.tick(100U);
    const std::vector<rail::RailDemandLocation> city_demand{{1,1,1000,800,0,0,0},{18,1,0,0,800,100,1}};
    network.update_passenger_demand(city_demand, 2);
    CHECK(network.metrics().mean_headway_minutes > 0.0); CHECK(network.metrics().rail_mode_share > 0.0); CHECK(network.validate_invariants());
    const auto operating_structure_hash = network.state_hash();
    network.tick(101U);
    CHECK(network.state_hash() == operating_structure_hash);
    const auto before_visual = network.state_hash();
    const auto mesh = graphics::build_rail_mesh(network, 1.0, &terrain);
    CHECK(!mesh.indices.empty());
    CHECK(mesh.structural_values.size() == mesh.vertices.size());
    CHECK(std::all_of(mesh.indices.begin(), mesh.indices.end(), [&mesh](std::uint32_t index) {
        return index < mesh.vertices.size();
    }));
    CHECK(std::all_of(mesh.vertices.begin(), mesh.vertices.end(), [](const auto& vertex) {
        return std::all_of(std::begin(vertex.position), std::end(vertex.position), [](float value) {
            return std::isfinite(value);
        }) && std::all_of(std::begin(vertex.color), std::end(vertex.color), [](float value) {
            return std::isfinite(value);
        });
    }));
    CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(),
        graphics::rail_track_visual_code) != mesh.structural_values.end());
    CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(),
        graphics::rail_station_visual_code) != mesh.structural_values.end());
    CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(),
        graphics::rail_depot_visual_code) != mesh.structural_values.end());
    float depot_min_x = std::numeric_limits<float>::max();
    float depot_max_x = std::numeric_limits<float>::lowest();
    float depot_min_z = std::numeric_limits<float>::max();
    float depot_max_z = std::numeric_limits<float>::lowest();
    float depot_min_y = std::numeric_limits<float>::max();
    float depot_max_y = std::numeric_limits<float>::lowest();
    std::size_t depot_vertex_count = 0U;
    for (std::size_t index = 0U; index < mesh.vertices.size(); ++index) {
        if (mesh.structural_values[index] != graphics::rail_depot_visual_code) continue;
        ++depot_vertex_count;
        depot_min_x = std::min(depot_min_x, mesh.vertices[index].position[0]);
        depot_max_x = std::max(depot_max_x, mesh.vertices[index].position[0]);
        depot_min_z = std::min(depot_min_z, mesh.vertices[index].position[2]);
        depot_max_z = std::max(depot_max_z, mesh.vertices[index].position[2]);
        depot_min_y = std::min(depot_min_y, mesh.vertices[index].position[1]);
        depot_max_y = std::max(depot_max_y, mesh.vertices[index].position[1]);
    }
    // A depot is a full yard with a shed, storage roads and lighting, not the
    // former four-vertex placement marker.
    CHECK(depot_vertex_count > 700U);
    CHECK(std::max(depot_max_x - depot_min_x, depot_max_z - depot_min_z) > 40.0F);
    CHECK(std::min(depot_max_x - depot_min_x, depot_max_z - depot_min_z) > 25.0F);
    CHECK(depot_max_y - depot_min_y > 7.0F);
    // An active consist is rendered from RailVehicleRuntime on the route, not
    // duplicated as a parked car in its depot. Only suspending the service
    // should add the visible stored stock to the static depot mesh.
    CHECK(network.set_service_state(local, rail::RailOperatingState::Suspended));
    CHECK(network.set_service_state(rapid, rail::RailOperatingState::Suspended));
    const auto suspended_depot_mesh = graphics::build_rail_mesh(network, 1.0, &terrain);
    const auto suspended_depot_vertex_count = static_cast<std::size_t>(std::count(
        suspended_depot_mesh.structural_values.begin(),
        suspended_depot_mesh.structural_values.end(), graphics::rail_depot_visual_code));
    CHECK(suspended_depot_vertex_count > depot_vertex_count);
    CHECK(network.set_service_state(local, rail::RailOperatingState::Active));
    CHECK(network.set_service_state(rapid, rail::RailOperatingState::Active));
    float station_min_y = std::numeric_limits<float>::max();
    float station_max_y = std::numeric_limits<float>::lowest();
    std::array<std::size_t, 8U> station_surface_vertices{};
    std::size_t station_light_pool_vertices = 0U;
    for (std::size_t index = 0U; index < mesh.vertices.size(); ++index) {
        if (mesh.structural_values[index] != graphics::rail_station_visual_code) continue;
        station_min_y = std::min(station_min_y, mesh.vertices[index].position[1]);
        station_max_y = std::max(station_max_y, mesh.vertices[index].position[1]);
        const auto surface = (mesh.vertices[index].road_flags >>
            graphics::road_render_surface_shift) & 0xffU;
        if (surface < station_surface_vertices.size())
            ++station_surface_vertices[surface];
        if ((mesh.vertices[index].asset_material &
                graphics::rail_station_light_pool_marker) != 0U)
            ++station_light_pool_vertices;
    }
    // Generic stations include a ticket hall and platform canopies; a flat
    // platform-only marker is no longer sufficient for the city view.
    CHECK(station_max_y - station_min_y > 3.0F);
    // Generic stations must carry narrowly scoped night emitters instead of
    // relying on unrelated road lamps: platform strips, glazing and signs.
    CHECK(station_surface_vertices[graphics::rail_station_warm_light_surface] > 0U);
    CHECK(station_surface_vertices[graphics::rail_station_glazing_light_surface] > 0U);
    CHECK(station_surface_vertices[graphics::rail_station_sign_light_surface] > 0U);
    CHECK(station_light_pool_vertices > 0U);
    // The first fixture edge runs along X. Its first sleeper follows ballast
    // and the two volumetric rails (20 vertices) and must span Z,
    // perpendicular to them. Rails and sleepers both have a real vertical
    // profile instead of being paint on the ballast.
    // A former dark centre ribbon looked like an unexplained third rail.
    CHECK(mesh.vertices.size() >= 28U);
    if (mesh.vertices.size() >= 28U) {
        float first_rail_min_y = std::numeric_limits<float>::max();
        float first_rail_max_y = std::numeric_limits<float>::lowest();
        for (std::size_t index = 4U; index < 12U; ++index) {
            first_rail_min_y = std::min(first_rail_min_y,
                mesh.vertices[index].position[1]);
            first_rail_max_y = std::max(first_rail_max_y,
                mesh.vertices[index].position[1]);
        }
        CHECK(first_rail_max_y - first_rail_min_y > 0.10F);
        float sleeper_min_x = std::numeric_limits<float>::max();
        float sleeper_max_x = std::numeric_limits<float>::lowest();
        float sleeper_min_z = std::numeric_limits<float>::max();
        float sleeper_max_z = std::numeric_limits<float>::lowest();
        float sleeper_min_y = std::numeric_limits<float>::max();
        float sleeper_max_y = std::numeric_limits<float>::lowest();
        for (std::size_t index = 20U; index < 28U; ++index) {
            sleeper_min_x = std::min(sleeper_min_x, mesh.vertices[index].position[0]);
            sleeper_max_x = std::max(sleeper_max_x, mesh.vertices[index].position[0]);
            sleeper_min_z = std::min(sleeper_min_z, mesh.vertices[index].position[2]);
            sleeper_max_z = std::max(sleeper_max_z, mesh.vertices[index].position[2]);
            sleeper_min_y = std::min(sleeper_min_y, mesh.vertices[index].position[1]);
            sleeper_max_y = std::max(sleeper_max_y, mesh.vertices[index].position[1]);
        }
        CHECK(sleeper_max_z - sleeper_min_z > 1.5F);
        CHECK(sleeper_max_x - sleeper_min_x < 0.25F);
        CHECK(sleeper_max_y - sleeper_min_y > 0.08F);
    }
    CHECK(network.station_contains_point(station_a, 8.0, 1.0));
    CHECK(!network.station_contains_point(station_a, 30.0, 1.0));

    // A construction-tool double track is stored as two parallel edge runs.
    // The third segment used to emit two complete gantries because both edge
    // ids met the support cadence. It now owns one portal spanning both wires.
    rail::RailNetwork paired_catenary_network;
    for (const double z : {80.0, 84.4}) {
        for (std::uint32_t segment = 0U; segment < 3U; ++segment) {
            const double x0 = static_cast<double>(segment) * 10.0;
            CHECK(paired_catenary_network.build_track(
                {x0, z, x0 + 10.0, z}, terrain).success());
        }
    }
    const auto paired_catenary_mesh = graphics::build_rail_mesh(
        paired_catenary_network, 0.0, &terrain);
    std::size_t third_pair_overhead_vertices = 0U;
    float third_pair_min_z = std::numeric_limits<float>::max();
    float third_pair_max_z = std::numeric_limits<float>::lowest();
    for (std::size_t index = 0U; index < paired_catenary_mesh.vertices.size(); ++index) {
        const auto& vertex = paired_catenary_mesh.vertices[index];
        if (paired_catenary_mesh.structural_values[index] !=
                graphics::rail_track_visual_code ||
            vertex.position[0] < 20.0F || vertex.position[0] > 30.0F ||
            vertex.position[1] <= 4.8F) continue;
        ++third_pair_overhead_vertices;
        third_pair_min_z = std::min(third_pair_min_z, vertex.position[2]);
        third_pair_max_z = std::max(third_pair_max_z, vertex.position[2]);
    }
    CHECK(third_pair_overhead_vertices >= 24U &&
        third_pair_overhead_vertices <= 40U);
    CHECK(third_pair_max_z - third_pair_min_z > 8.0F);
    // Train poses are a small dynamic overlay. They must not cause this
    // terrain-clipped topology mesh to be rebuilt each simulation tick.
    CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(),
        graphics::rail_train_visual_code) == mesh.structural_values.end());
    rail::RailVehicleRuntime service_train_runtime;
    CHECK(service_train_runtime.bind_service(network, local,
        rail::RailVehicleMotionSpec{0.0, 80.0, 2.0, 2.5}, 1U).success());
    const auto service_train_tick = service_train_runtime.tick(network);
    CHECK(service_train_tick.dwelling_vehicles == 1U);
    CHECK(service_train_runtime.poses().front().station_id == station_a);
    const auto service_train_mesh = graphics::build_rail_service_train_visuals(
        network, service_train_runtime, &terrain);
    CHECK(!service_train_mesh.indices.empty());
    CHECK(service_train_mesh.structural_values.size() == service_train_mesh.vertices.size());
    CHECK(std::any_of(service_train_mesh.vertices.begin(), service_train_mesh.vertices.end(),
        [](const auto& vertex) {
            return (vertex.asset_material & graphics::rail_station_passenger_marker) != 0U;
        }));
    CHECK(std::find(service_train_mesh.structural_values.begin(),
        service_train_mesh.structural_values.end(), graphics::rail_train_visual_code) !=
        service_train_mesh.structural_values.end());
    const auto cab_hidden_train_mesh = graphics::build_rail_service_train_visuals(
        network, service_train_runtime, &terrain, nullptr, 0U, local, 0U);
    CHECK(std::find(cab_hidden_train_mesh.structural_values.begin(),
        cab_hidden_train_mesh.structural_values.end(), graphics::rail_train_visual_code) ==
        cab_hidden_train_mesh.structural_values.end());
    for (std::uint32_t tick = 0U; tick < 500U &&
            (service_train_runtime.poses().front().dwelling ||
                service_train_runtime.poses().front().speed_metres_per_second <= 0.0);
         ++tick) {
        (void)service_train_runtime.tick(network);
    }
    CHECK(!service_train_runtime.poses().front().dwelling &&
        service_train_runtime.poses().front().speed_metres_per_second > 0.0);
    const auto interpolation_start_mesh = graphics::build_rail_service_train_visuals(
        network, service_train_runtime, &terrain, nullptr, 0U, 0.0);
    const auto interpolation_end_mesh = graphics::build_rail_service_train_visuals(
        network, service_train_runtime, &terrain, nullptr, 0U, 1.0);
    const auto train_centroid = [](const graphics::RoadRenderMesh& visual) {
        std::array<double, 2U> result{};
        std::size_t count = 0U;
        for (std::size_t index = 0U; index < visual.vertices.size(); ++index) {
            if (visual.structural_values[index] != graphics::rail_train_visual_code) continue;
            result[0] += visual.vertices[index].position[0];
            result[1] += visual.vertices[index].position[2];
            ++count;
        }
        if (count != 0U) {
            result[0] /= static_cast<double>(count);
            result[1] /= static_cast<double>(count);
        }
        return result;
    };
    const auto interpolation_start = train_centroid(interpolation_start_mesh);
    const auto interpolation_end = train_centroid(interpolation_end_mesh);
    const auto& moving_pose = service_train_runtime.poses().front();
    const double interpolated_advance =
        (interpolation_end[0] - interpolation_start[0]) *
            std::cos(moving_pose.heading_radians) +
        (interpolation_end[1] - interpolation_start[1]) *
            std::sin(moving_pose.heading_radians);
    CHECK(interpolated_advance > 0.0 && interpolated_advance < 0.25);
    float train_min_y = std::numeric_limits<float>::max();
    float train_max_y = std::numeric_limits<float>::lowest();
    std::array<std::size_t, 4U> train_surface_vertices{};
    double headlight_x = 0.0;
    double tail_light_x = 0.0;
    for (std::size_t index = 0U; index < service_train_mesh.vertices.size(); ++index) {
        if (service_train_mesh.structural_values[index] != graphics::rail_train_visual_code) continue;
        train_min_y = std::min(train_min_y, service_train_mesh.vertices[index].position[1]);
        train_max_y = std::max(train_max_y, service_train_mesh.vertices[index].position[1]);
        const auto surface = (service_train_mesh.vertices[index].road_flags >>
            graphics::road_render_surface_shift) & 0xffU;
        if (surface < train_surface_vertices.size()) ++train_surface_vertices[surface];
        if (surface == graphics::rail_train_head_light_surface)
            headlight_x += service_train_mesh.vertices[index].position[0];
        if (surface == graphics::rail_train_tail_light_surface)
            tail_light_x += service_train_mesh.vertices[index].position[0];
    }
    CHECK(train_max_y - train_min_y > 4.5F);
    CHECK(service_train_mesh.vertices.size() >= 250U);
    CHECK(train_surface_vertices[graphics::rail_train_window_light_surface] > 0U);
    CHECK(train_surface_vertices[graphics::rail_train_head_light_surface] > 0U);
    CHECK(train_surface_vertices[graphics::rail_train_head_light_surface] % 8U == 0U);
    CHECK(train_surface_vertices[graphics::rail_train_tail_light_surface] ==
        train_surface_vertices[graphics::rail_train_head_light_surface]);
    headlight_x /= static_cast<double>(
        train_surface_vertices[graphics::rail_train_head_light_surface]);
    tail_light_x /= static_cast<double>(
        train_surface_vertices[graphics::rail_train_tail_light_surface]);
    // Both fixture route edges run from low X to high X. The white pair must
    // therefore sit ahead of the red pair rather than swapping train ends.
    CHECK(headlight_x > tail_light_x + 10.0);
    CHECK(std::find(mesh.structural_values.begin(), mesh.structural_values.end(), 255U) ==
        mesh.structural_values.end());
    CHECK(before_visual == network.state_hash());

    // One construction edge is one physical track (two steel rails). The old
    // renderer expanded every edge into a two-track corridor, so a pair of
    // offset construction edges appeared as four tracks.
    rail::RailNetwork single_track_network;
    const auto single_track = single_track_network.build_track(
        {0.0, 20.0, 50.0, 20.0}, terrain);
    CHECK(single_track.success());
    const auto single_track_mesh = graphics::build_rail_mesh(
        single_track_network, 0.0, &terrain);
    float single_track_max_lateral = 0.0F;
    for (std::size_t index = 0U; index < single_track_mesh.vertices.size(); ++index) {
        if (single_track_mesh.structural_values[index] !=
            graphics::rail_track_visual_code) continue;
        single_track_max_lateral = std::max(single_track_max_lateral,
            std::abs(single_track_mesh.vertices[index].position[2] - 20.0F));
    }
    // Includes the new outer fence at 1.8 m, but not a second phantom track.
    CHECK(single_track_max_lateral > 1.8F && single_track_max_lateral < 2.0F);

    // A three-car local consist is centred on the station stop. The previous
    // one-sided offset placed the first car centre beyond the stop and left
    // roughly half the formation outside a correctly sized local platform.
    rail::RailNetwork local_stop_network;
    const auto local_stop_track_a = local_stop_network.build_track(
        {0.0, 40.0, 32.0, 40.0}, terrain);
    const auto local_stop_track_b = local_stop_network.build_track(
        {32.0, 40.0, 64.0, 40.0}, terrain);
    CHECK(local_stop_track_a.success() && local_stop_track_b.success());
    const auto local_stop_a = local_stop_network.add_station(
        0.0, 40.0, "Local A", terrain);
    const auto local_stop_b = local_stop_network.add_station(
        64.0, 40.0, "Local B", terrain);
    const auto local_stop_depot = local_stop_network.add_depot(0.0, 40.0, terrain, 2U);
    const auto local_stop_route = local_stop_network.route_between_stations(
        local_stop_a, local_stop_b);
    const auto local_stop_service = local_stop_network.create_service("Platform fit",
        rail::RailServiceType::Local,
        std::array<rail::RailStationId, 2U>{local_stop_a, local_stop_b},
        local_stop_route);
    CHECK(local_stop_network.assign_depot(local_stop_service, local_stop_depot));
    CHECK(local_stop_network.assign_trainsets(local_stop_service, 1U));
    CHECK(local_stop_network.set_service_state(local_stop_service,
        rail::RailOperatingState::Active));
    rail::RailVehicleRuntime local_stop_runtime;
    CHECK(local_stop_runtime.bind_service(local_stop_network, local_stop_service,
        rail::RailVehicleMotionSpec{0.0, 80.0, 2.0, 2.5}, 1U).success());
    CHECK(local_stop_runtime.tick(local_stop_network).dwelling_vehicles == 1U);
    const auto local_stop_train_mesh = graphics::build_rail_service_train_visuals(
        local_stop_network, local_stop_runtime, &terrain);
    float local_stop_train_min_x = std::numeric_limits<float>::max();
    float local_stop_train_max_x = std::numeric_limits<float>::lowest();
    for (std::size_t index = 0U; index < local_stop_train_mesh.vertices.size(); ++index) {
        if (local_stop_train_mesh.structural_values[index] !=
            graphics::rail_train_visual_code) continue;
        local_stop_train_min_x = std::min(local_stop_train_min_x,
            local_stop_train_mesh.vertices[index].position[0]);
        local_stop_train_max_x = std::max(local_stop_train_max_x,
            local_stop_train_mesh.vertices[index].position[0]);
    }
    CHECK(local_stop_train_min_x >= -31.0F && local_stop_train_max_x <= 31.0F);

    // A station asset must remain visibly railway infrastructure even before
    // approach tracks are connected by the player.
    rail::RailNetwork standalone_station_network;
    const auto standalone_station = standalone_station_network.add_station(4.0, 4.0, "Standalone", terrain);
    CHECK(standalone_station != 0U);
    const auto standalone_station_mesh = graphics::build_rail_mesh(standalone_station_network, 1.0, &terrain);
    CHECK(std::find(standalone_station_mesh.structural_values.begin(), standalone_station_mesh.structural_values.end(),
        graphics::rail_station_visual_code) != standalone_station_mesh.structural_values.end());
    CHECK(std::find(standalone_station_mesh.structural_values.begin(), standalone_station_mesh.structural_values.end(),
        graphics::rail_track_visual_code) != standalone_station_mesh.structural_values.end());
    bool standalone_station_has_catenary = false;
    for (std::size_t index = 0U; index < standalone_station_mesh.vertices.size(); ++index) {
        if (standalone_station_mesh.structural_values[index] ==
                graphics::rail_track_visual_code &&
            standalone_station_mesh.vertices[index].position[1] > 4.8F)
            standalone_station_has_catenary = true;
    }
    CHECK(standalone_station_has_catenary);

    // The fixture's principal stop must remain a real civic landmark rather
    // than regressing to the same low platform shed as a suburban stop.
    rail::RailNetwork central_station_network;
    const auto central_station = central_station_network.add_station(
        24.0, 4.0, "Metroplex Central", terrain, 2U);
    CHECK(central_station != 0U);
    const auto central_station_mesh = graphics::build_rail_mesh(
        central_station_network, 1.0, &terrain);
    float central_station_min_y = std::numeric_limits<float>::max();
    float central_station_max_y = std::numeric_limits<float>::lowest();
    std::size_t central_station_vertices = 0U;
    std::array<std::size_t, 8U> central_station_surface_vertices{};
    std::array<std::size_t, 3U> central_station_pool_surfaces{};
    for (std::size_t index = 0U; index < central_station_mesh.vertices.size(); ++index) {
        if (central_station_mesh.structural_values[index] !=
            graphics::rail_station_visual_code) continue;
        central_station_min_y = std::min(central_station_min_y,
            central_station_mesh.vertices[index].position[1]);
        central_station_max_y = std::max(central_station_max_y,
            central_station_mesh.vertices[index].position[1]);
        const auto surface = (central_station_mesh.vertices[index].road_flags >>
            graphics::road_render_surface_shift) & 0xffU;
        if (surface < central_station_surface_vertices.size())
            ++central_station_surface_vertices[surface];
        if ((central_station_mesh.vertices[index].asset_material &
                graphics::rail_station_light_pool_marker) != 0U &&
            surface < central_station_pool_surfaces.size())
            ++central_station_pool_surfaces[surface];
        ++central_station_vertices;
    }
    CHECK(central_station_vertices > 0U && central_station_vertices <= 1024U);
    CHECK(central_station_max_y - central_station_min_y > 8.5F);
    CHECK(central_station_surface_vertices[graphics::rail_station_warm_light_surface] > 0U);
    CHECK(central_station_surface_vertices[graphics::rail_station_glazing_light_surface] > 0U);
    CHECK(central_station_surface_vertices[graphics::rail_station_sign_light_surface] > 0U);
    CHECK(central_station_pool_surfaces[graphics::rail_station_concrete_surface] > 0U);
    CHECK(central_station_pool_surfaces[graphics::rail_station_tile_surface] > 0U);

    const auto grade_fixture = [](double grade) {
        terrain::TerrainConfig grade_config{};
        grade_config.resolution = 65U;
        grade_config.sample_spacing = 1.0;
        grade_config.fixture = terrain::TerrainFixture::Flat;
        grade_config.water_level = -100.0;
        terrain::TerrainHeightfield field(grade_config);
        auto& page = field.ensure_resident({0, 0});
        for (std::uint32_t z = 0U; z < page.resolution; ++z) {
            for (std::uint32_t x = 0U; x < page.resolution; ++x) {
                page.heights[static_cast<std::size_t>(z) * page.resolution + x] =
                    static_cast<float>(static_cast<double>(x) * grade);
            }
        }
        ++page.version;
        return field;
    };
    auto cities_rail_terrain = grade_fixture(0.198);
    rail::RailNetwork cities_rail;
    const auto nineteen_point_eight = cities_rail.build_track(
        {0.0, 1.0, 50.0, 1.0}, cities_rail_terrain);
    CHECK(nineteen_point_eight.success());
    CHECK(std::abs(nineteen_point_eight.maximum_grade - 0.198) < 1.0e-5);
    auto excessive_rail_terrain = grade_fixture(0.205);
    rail::RailNetwork excessive_rail;
    const auto over_twenty = excessive_rail.build_track(
        {0.0, 1.0, 50.0, 1.0, rail::RailElevationMode::Surface, false},
        excessive_rail_terrain);
    CHECK(!over_twenty.success());
    CHECK(over_twenty.status == rail::RailConstructionStatus::InvalidGrade);
    rail::RailNetwork anarchy_rail;
    const auto anarchy_over_twenty = anarchy_rail.build_track(
        {0.0, 1.0, 50.0, 1.0, rail::RailElevationMode::Surface, false,
            transport::network_maximum_average_grade, true},
        excessive_rail_terrain);
    CHECK(anarchy_over_twenty.success());
    CHECK(anarchy_over_twenty.applied_mode == rail::RailElevationMode::Surface);

    rail::RailNetwork section_network;
    const auto section_first = section_network.build_track(
        {0.0, 30.0, 10.0, 30.0}, terrain);
    const auto section_second = section_network.build_track(
        {10.0, 30.0, 20.0, 30.0}, terrain);
    const auto section_third = section_network.build_track(
        {20.0, 30.0, 30.0, 30.0}, terrain);
    CHECK(section_first.success() && section_second.success() && section_third.success());
    CHECK(section_network.remove_track_section(section_second.edge) == 3U);
    CHECK(section_network.edges().empty() && section_network.validate_invariants());

    terrain::TerrainConfig rolling_config{};
    rolling_config.fixture = terrain::TerrainFixture::Rolling;
    rolling_config.water_level = -100.0;
    rolling_config.amplitude = 12.0;
    rolling_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield rolling_terrain(rolling_config);
    rolling_terrain.update_residency(0.0, 0.0, 2U);
    rail::RailNetwork surface_network;
    const auto surface_track = surface_network.build_track(
        {-64.0, 0.0, 64.0, 0.0, rail::RailElevationMode::Surface, false, 1.0},
        rolling_terrain, nullptr);
    CHECK(surface_track.success());
    const auto surface_hash = surface_network.state_hash();
    const auto surface_mesh = graphics::build_rail_mesh(surface_network, 0.0, &rolling_terrain);
    CHECK(surface_mesh.vertices.size() > 8U);
    CHECK(surface_mesh.structural_values.size() == surface_mesh.vertices.size());
    const auto far_surface_mesh = graphics::build_rail_mesh(surface_network, 0.0,
        &rolling_terrain, nullptr, nullptr, graphics::CorridorRenderLod::Far);
    CHECK(!far_surface_mesh.indices.empty());
    CHECK(far_surface_mesh.vertices.size() < surface_mesh.vertices.size());
    CHECK(far_surface_mesh.structural_values.size() == far_surface_mesh.vertices.size());
    CHECK(std::all_of(far_surface_mesh.structural_values.begin(),
        far_surface_mesh.structural_values.end(), [](std::uint32_t value) {
            return (value & 0xFFU) == graphics::rail_track_visual_code;
        }));
    // The ballast ribbon remains terrain-following; sleepers and rails are
    // additional detail layers and therefore no longer have a fixed 8-vertex
    // interval stride.
    std::size_t terrain_following_vertices = 0U;
    std::size_t ballast_vertices = 0U;
    for (const auto& vertex : surface_mesh.vertices) {
        const double expected = rolling_terrain.sample_render_height(
            vertex.position[0], vertex.position[2]) + 0.04;
        if (std::abs(static_cast<double>(vertex.position[1]) - expected) < 0.002)
            ++terrain_following_vertices;
        if (std::abs(vertex.color[0] - 0.20F) < 0.001F &&
            std::abs(vertex.color[1] - 0.17F) < 0.001F &&
            std::abs(vertex.color[2] - 0.15F) < 0.001F) {
            ++ballast_vertices;
            // A surface-rail cross-section may stand above the low side of a
            // slope, but no ballast corner may be buried by the terrain.
            CHECK(static_cast<double>(vertex.position[1]) + 0.002 >= expected);
        }
    }
    CHECK(terrain_following_vertices > 0U);
    CHECK(ballast_vertices > 0U);
    CHECK(surface_network.state_hash() == surface_hash);
    const graphics::RoadRenderBounds rail_clip_bounds{-8.0, -8.0, 8.0, 8.0};
    const auto clipped_surface_mesh = graphics::build_rail_mesh(
        surface_network, 0.0, &rolling_terrain, &rail_clip_bounds);
    CHECK(!clipped_surface_mesh.vertices.empty());
    CHECK(clipped_surface_mesh.vertices.size() < surface_mesh.vertices.size());
    CHECK(std::all_of(clipped_surface_mesh.vertices.begin(), clipped_surface_mesh.vertices.end(),
        [&rail_clip_bounds](const auto& vertex) {
            constexpr float ribbon_allowance = 0.96F;
            return vertex.position[0] >= static_cast<float>(rail_clip_bounds.minimum_x) - ribbon_allowance &&
                vertex.position[0] <= static_cast<float>(rail_clip_bounds.maximum_x) + ribbon_allowance &&
                vertex.position[2] >= static_cast<float>(rail_clip_bounds.minimum_y) - ribbon_allowance &&
                vertex.position[2] <= static_cast<float>(rail_clip_bounds.maximum_y) + ribbon_allowance;
        }));

    rail::RailNetwork surface_station_network;
    const auto surface_station = surface_station_network.add_station(
        0.0, 0.0, "Cross-slope", rolling_terrain, 2U);
    CHECK(surface_station != 0U);
    const auto surface_station_mesh = graphics::build_rail_mesh(
        surface_station_network, 0.0, &rolling_terrain);
    std::size_t station_ballast_vertices = 0U;
    for (std::size_t index = 0U; index < surface_station_mesh.vertices.size(); ++index) {
        const auto& vertex = surface_station_mesh.vertices[index];
        if (surface_station_mesh.structural_values[index] !=
                graphics::rail_track_visual_code ||
            std::abs(vertex.color[0] - 0.20F) >= 0.001F ||
            std::abs(vertex.color[1] - 0.17F) >= 0.001F ||
            std::abs(vertex.color[2] - 0.15F) >= 0.001F) continue;
        ++station_ballast_vertices;
        const double expected = rolling_terrain.sample_render_height(
            vertex.position[0], vertex.position[2]) + 0.04;
        CHECK(static_cast<double>(vertex.position[1]) + 0.002 >= expected);
    }
    CHECK(station_ballast_vertices > 0U);

    rail::RailNetwork bridge_network;
    const auto bridge_track = bridge_network.build_track(
        {-12.0, 4.0, 12.0, 4.0, rail::RailElevationMode::Bridge, false, 1.0},
        rolling_terrain, nullptr);
    CHECK(bridge_track.success());
    const auto bridge_mesh = graphics::build_rail_mesh(bridge_network, 0.0, &rolling_terrain);
    CHECK(bridge_mesh.vertices.size() > 8U);
    const auto bridge_nodes = bridge_network.nodes();
    CHECK(std::abs(bridge_mesh.vertices[0].position[1] -
        static_cast<float>(bridge_nodes[0].elevation + 0.04)) < 0.002F);
    CHECK(std::abs(bridge_mesh.vertices[2].position[1] -
        static_cast<float>(bridge_nodes[1].elevation + 0.04)) < 0.002F);
    const auto saved = network.capture_persistent_state(); rail::RailNetwork restored; CHECK(restored.restore_persistent_state(saved)); CHECK(restored.state_hash() == network.state_hash());
    auto broken = saved; broken.services.front().route_edges.push_back(999999U); CHECK(!restored.restore_persistent_state(broken));
    CHECK(network.remove_edge(network.edges()[0].id)); CHECK(network.services()[0].state == rail::RailOperatingState::Disconnected); CHECK(network.validate_invariants()); CHECK(restored.validate_invariants());
}

void game_session_tests() {
    using namespace metroplex::game;
    GameRules rules{};
    rules.seed = 77U;
    rules.start_year = 2025U;
    GameSession session{rules};
    session.start_new_game();
    CHECK(session.started());
    std::string rename_error;
    CHECK(session.set_city_name("A better city", &rename_error));
    CHECK(session.rules().city_name == "A better city");
    CHECK(!session.set_city_name("", &rename_error));
    CHECK(session.rules().city_name == "A better city");
    CHECK(!session.set_city_name(std::string(97U, 'x'), &rename_error));
    CHECK(!session.set_city_name("bad\nname", &rename_error));
    CHECK(session.calendar().year == 2025U && session.calendar().month == 1U);
    CHECK(rules.ticks_per_month == realtime_ticks_per_city_month);
    CHECK(session.starting_cash() == DifficultyConfig{}.starting_cash);
    CHECK(session.unlocked().size() == 6U);
    CHECK(session.milestones().size() == 5U && session.objectives().size() == 6U);
    const auto easy = GameSession::difficulty_config_for(Difficulty::Easy);
    const auto normal = GameSession::difficulty_config_for(Difficulty::Normal);
    const auto hard = GameSession::difficulty_config_for(Difficulty::Hard);
    CHECK(easy.starting_cash == 650'000.0 && normal.starting_cash == 500'000.0 &&
        hard.starting_cash == 400'000.0);
    CHECK(easy.failure_grace_period == realtime_ticks_per_city_month * 6U &&
        normal.failure_grace_period == realtime_ticks_per_city_month * 4U &&
        hard.failure_grace_period == realtime_ticks_per_city_month * 3U);

    ProgressMetrics healthy{};
    healthy.population = 1'500U; healthy.developed_floor_area = 800.0; healthy.municipal_revenue = 400.0;
    healthy.service_coverage = 0.9; healthy.utility_coverage = 0.9; healthy.cash = 10'000.0;
    healthy.employment = 3'000.0; healthy.rail_ridership = 600.0; healthy.congestion = 0.5;
    healthy.freight_access = 0.9; healthy.unemployment = 0.04;
    session.tick(realtime_ticks_per_city_month / 4U, healthy);
    CHECK(session.milestones()[0].completed);
    CHECK(!session.milestones()[1].completed);
    CHECK(session.active_events().size() >= 1U);
    CHECK(session.effective_modifiers().demand > 0.0);

    GameRules ordered_rules = rules;
    ordered_rules.events_enabled = false;
    GameSession ordered{ordered_rules};
    ordered.start_new_game();
    ProgressMetrics metropolis = healthy;
    metropolis.population = 200'000U;
    metropolis.developed_floor_area = 100'000.0;
    metropolis.municipal_revenue = 10'000.0;
    metropolis.employment = 100'000.0;
    metropolis.rail_ridership = 5'000.0;
    metropolis.freight_access = 1.0;
    for (std::size_t step = 0U; step < ordered.milestones().size(); ++step) {
        ordered.tick(step + 1U, metropolis);
        CHECK(std::count_if(ordered.milestones().begin(), ordered.milestones().end(),
            [](const auto& milestone) { return milestone.completed; }) ==
            static_cast<std::ptrdiff_t>(step + 1U));
    }
    CHECK(ordered.unlocked().size() == 16U);

    GameRules programme_rules = ordered_rules;
    programme_rules.ticks_per_month = 10U;
    GameSession programmes{programme_rules}; programmes.start_new_game();
    for (std::uint64_t tick = 1U; tick <= 3U; ++tick)
        programmes.tick(tick, metropolis);
    CHECK(std::none_of(programmes.objectives().begin(), programmes.objectives().end(),
        [](const auto& objective) {
            return objective.required_sustained_ticks != 0U && objective.completed;
        }));
    for (std::uint64_t tick = 4U; tick <= 13U; ++tick)
        programmes.tick(tick, metropolis);
    auto interrupted_programme = metropolis;
    interrupted_programme.cash = -1.0;
    programmes.tick(14U, interrupted_programme);
    CHECK(std::all_of(programmes.objectives().begin(), programmes.objectives().end(),
        [](const auto& objective) {
            return objective.required_sustained_ticks == 0U ||
                objective.sustained_ticks == 0U;
        }));
    for (std::uint64_t tick = 15U; tick <= 44U; ++tick)
        programmes.tick(tick, metropolis);
    CHECK(std::count_if(programmes.objectives().begin(), programmes.objectives().end(),
        [](const auto& objective) {
            return objective.required_sustained_ticks != 0U && objective.completed;
        }) == 3);
    const auto programme_rewards = programmes.effective_modifiers();
    CHECK(programme_rewards.demand == 0.05);
    CHECK(programme_rewards.construction_cost == -0.08);
    CHECK(programme_rewards.export_capacity == 0.08);
    const auto programme_path = std::filesystem::temp_directory_path() /
        "metroplex_programme_session.bin";
    std::string programme_error;
    CHECK(save_game_session(programme_path, programmes.capture_persistent_state(),
        &programme_error));
    GameSessionPersistentState programme_disk{};
    CHECK(load_game_session(programme_path, programme_disk, &programme_error));
    GameSession programme_restored{programme_rules};
    CHECK(programme_restored.restore_persistent_state(programme_disk,
        &programme_error));
    CHECK(programme_restored.effective_modifiers().construction_cost == -0.08);
    CHECK(std::all_of(programme_restored.objectives().begin(),
        programme_restored.objectives().end(), [](const auto& objective) {
            return objective.required_sustained_ticks == 0U ||
                (objective.completed && objective.completed_tick != 0U &&
                    objective.sustained_ticks == objective.required_sustained_ticks);
        }));
    std::error_code programme_remove_error;
    std::filesystem::remove(programme_path, programme_remove_error);

    GameSession calendar_session{rules};
    calendar_session.start_new_game();
    calendar_session.tick(realtime_ticks_per_city_month - 1U, healthy);
    CHECK(calendar_session.calendar().year == 2025U &&
        calendar_session.calendar().month == 1U);
    calendar_session.tick(realtime_ticks_per_city_month, healthy);
    CHECK(calendar_session.calendar().year == 2025U &&
        calendar_session.calendar().month == 2U);
    calendar_session.tick(static_cast<std::uint64_t>(realtime_ticks_per_city_month) * 12U,
        healthy);
    CHECK(calendar_session.calendar().year == 2026U &&
        calendar_session.calendar().month == 1U);

    GameSession deterministic_a{rules}; GameSession deterministic_b{rules};
    for (std::uint64_t tick = 0U; tick < 2'000U; ++tick) {
        ProgressMetrics metrics = healthy;
        metrics.population = static_cast<std::uint64_t>(tick % 10'000U);
        metrics.unemployment = 0.10;
        deterministic_a.tick(tick, metrics); deterministic_b.tick(tick, metrics);
    }
    CHECK(deterministic_a.state_hash() == deterministic_b.state_hash());

    GameSession bounded_history{rules}; bounded_history.start_new_game();
    GameSession empty_city{rules}; empty_city.start_new_game();
    ProgressMetrics empty_metrics{};
    empty_metrics.cash = 10'000.0;
    empty_metrics.utility_coverage = 0.0;
    empty_city.tick(realtime_ticks_per_city_month / 4U, empty_metrics);
    CHECK(std::none_of(empty_city.active_events().begin(), empty_city.active_events().end(),
        [](const auto& event) { return event.type == EventType::UtilityIncident; }));
    ProgressMetrics recurring_incident{};
    recurring_incident.population = 100U;
    recurring_incident.cash = 10'000.0;
    recurring_incident.utility_coverage = 0.0;
    recurring_incident.unemployment = 0.10;
    for (std::uint64_t tick = 0U; tick < 30'000U; ++tick)
        bounded_history.tick(tick, recurring_incident);
    CHECK(!bounded_history.event_history().empty());
    CHECK(bounded_history.event_history().size() < 256U);
    const auto bounded_history_state = bounded_history.capture_persistent_state();
    GameSession bounded_history_restored{rules}; std::string bounded_history_error;
    CHECK(bounded_history_restored.restore_persistent_state(
        bounded_history_state, &bounded_history_error));
    const auto bounded_history_path = std::filesystem::temp_directory_path() /
        "metroplex_bounded_event_history.bin";
    CHECK(save_game_session(bounded_history_path, bounded_history_state,
        &bounded_history_error));
    GameSessionPersistentState bounded_history_loaded{};
    CHECK(load_game_session(bounded_history_path, bounded_history_loaded,
        &bounded_history_error));
    CHECK(bounded_history_loaded.event_history.size() ==
        bounded_history_state.event_history.size());
    std::error_code bounded_history_cleanup;
    std::filesystem::remove(bounded_history_path, bounded_history_cleanup);
    std::filesystem::remove(bounded_history_path.string() + ".bak",
        bounded_history_cleanup);

    ProgressMetrics recession = healthy; recession.unemployment = 0.20; recession.cash = 0.0; recession.fiscal_stress = 0.95;
    GameSession events{rules}; events.tick(realtime_ticks_per_city_month / 4U, recession);
    CHECK(!events.active_events().empty());
    const auto before = events.active_events().size();
    events.tick(static_cast<std::uint64_t>(realtime_ticks_per_city_month) * 4U, healthy);
    CHECK(events.active_events().size() <= before);

    GameRules sandbox_rules = rules; sandbox_rules.mode = GameMode::Sandbox;
    GameSession sandbox{sandbox_rules}; sandbox.tick(realtime_ticks_per_city_month / 4U, recession);
    CHECK(sandbox.unlocked().size() == static_cast<std::size_t>(UnlockId::Count));
    CHECK(sandbox.active_events().empty()); CHECK(sandbox.failure_state() == FailureState::Healthy);

    GameSession tutorial{rules}; tutorial.start_new_game();
    CHECK(tutorial.tutorial().active && tutorial.tutorial().current == TutorialStepId::Camera);
    GameSession skipped{rules}; skipped.start_new_game(); const auto skip_hash = skipped.state_hash(); skipped.skip_tutorial();
    CHECK(skipped.tutorial().skipped && skipped.tutorial().completed && !skipped.tutorial().active); CHECK(skipped.state_hash() == skip_hash);

    GameSession failure{rules};
    ProgressMetrics crisis{}; crisis.population = 1U; crisis.cash = -1.0; crisis.fiscal_stress = 1.0; crisis.debt = 100'000.0;
    for (std::uint64_t tick = 1U; tick <= realtime_ticks_per_city_month * 4U; ++tick) failure.tick(tick, crisis);
    CHECK(failure.failure_state() == FailureState::Failed || failure.failure_state() == FailureState::FailureCandidate);
    failure.tick(realtime_ticks_per_city_month * 4U + 1U, healthy); failure.acknowledge_critical_pause(); CHECK(failure.failure_state() != FailureState::Failed || failure.paused_for_critical() == false);

    GameRules auto_pause_rules = rules; auto_pause_rules.auto_pause_critical = true;
    GameSession acknowledged{auto_pause_rules};
    const auto critical_tick = realtime_ticks_per_city_month * 2U + 1U;
    for (std::uint64_t tick = 1U; tick <= critical_tick; ++tick) acknowledged.tick(tick, crisis);
    CHECK(acknowledged.failure_state() == FailureState::Critical);
    CHECK(acknowledged.paused_for_critical());
    acknowledged.acknowledge_critical_pause();
    acknowledged.tick(critical_tick + 1U, crisis);
    CHECK(acknowledged.failure_state() == FailureState::Critical);
    CHECK(!acknowledged.paused_for_critical());

    GameRules demo_hour_rules = rules;
    demo_hour_rules.mode = GameMode::Demo;
    demo_hour_rules.maximum_elapsed_ticks =
        static_cast<std::uint64_t>(realtime_simulation_ticks_per_second) * 60U * 60U;
    GameSession demo_hour{demo_hour_rules};
    demo_hour.start_new_game();
    demo_hour.tick(demo_hour_rules.maximum_elapsed_ticks - 1U, healthy);
    CHECK(demo_hour.demo_state() == DemoState::Active);
    demo_hour.tick(demo_hour_rules.maximum_elapsed_ticks, healthy);
    CHECK(demo_hour.demo_state() == DemoState::Ending && demo_hour.demo_limit_reached());

    const auto saved = session.capture_persistent_state();
    GameSession restored{rules}; std::string error;
    CHECK(restored.restore_persistent_state(saved, &error)); CHECK(restored.state_hash() == session.state_hash());
    auto invalid = saved; invalid.calendar.month = 0U;
    CHECK(!restored.restore_persistent_state(invalid, &error));
    const auto session_path = std::filesystem::temp_directory_path() / "metroplex_game_session.bin";
    CHECK(save_game_session(session_path, saved, &error));
    GameSessionPersistentState disk_state{};
    CHECK(load_game_session(session_path, disk_state, &error));
    CHECK(disk_state.rules.seed == saved.rules.seed && disk_state.calendar.elapsed_ticks == saved.calendar.elapsed_ticks);
    std::ofstream corrupt(session_path, std::ios::binary | std::ios::trunc); corrupt << "broken"; corrupt.close();
    CHECK(!load_game_session(session_path, disk_state, &error));
    std::error_code remove_error; std::filesystem::remove(session_path, remove_error);
}

void tutorial_system_tests() {
    using namespace metroplex;
    using namespace metroplex::game;
    using namespace metroplex::ui;
    GameRules rules{}; rules.seed = 0x7175746f7269616cULL; rules.events_enabled = false;

    GameRules basic_rules = rules;
    basic_rules.tutorial_course = TutorialCourse::FirstSteps;
    GameSession basic{basic_rules}; basic.start_new_game();
    CHECK(basic.record_action(TutorialAction::CameraPan, 1U));
    CHECK(basic.record_action(TutorialAction::CameraZoom, 2U));
    CHECK(basic.record_action(TutorialAction::RoadBuilt, 3U));
    CHECK(basic.record_action(TutorialAction::ZoneAppliedResidential, 4U));
    CHECK(basic.tutorial().current == TutorialStepId::Complete && basic.tutorial().completed);
    const auto basic_snapshot = build_tutorial_snapshot(basic.tutorial(), 0.0, {}, basic_rules.tutorial_course);
    CHECK(basic_snapshot.step_count == 3U && basic_snapshot.progress == 1.0F);

    GameRules foundation_rules = rules;
    foundation_rules.tutorial_course = TutorialCourse::CityFoundation;
    GameSession foundation{foundation_rules}; foundation.start_new_game();
    auto foundation_state = foundation.capture_persistent_state();
    foundation_state.tutorial.current = TutorialStepId::Residents;
    for (std::size_t index = 0; index < 6U; ++index) foundation_state.tutorial.completed_steps[index] = true;
    std::string foundation_error;
    CHECK(foundation.restore_persistent_state(foundation_state, &foundation_error));
    ProgressMetrics foundation_metrics{};
    foundation_metrics.cash = 100'000.0;
    foundation_metrics.residential_construction_starts = 1U;
    foundation_metrics.residential_capacity = 8.0;
    foundation_metrics.population = 1U;
    foundation.tick(5U, foundation_metrics);
    CHECK(foundation.tutorial().current == TutorialStepId::Complete && foundation.tutorial().completed);

    GameSession session{rules}; session.start_new_game();

    CHECK(!session.record_action(TutorialAction::RoadBuilt, 1U));
    CHECK(session.tutorial().current == TutorialStepId::Camera);
    CHECK(session.record_action(TutorialAction::CameraPan, 2U));
    CHECK(session.tutorial().current == TutorialStepId::Camera && session.tutorial().substep == 1U);
    CHECK(!session.record_action(TutorialAction::CameraPan, 3U));
    CHECK(session.record_action(TutorialAction::CameraZoom, 4U));
    CHECK(session.tutorial().current == TutorialStepId::Road);

    CHECK(!session.record_action(TutorialAction::RoadBuilt, 5U, false));
    CHECK(!session.record_action(TutorialAction::RoadPreview, 5U));
    CHECK(!session.record_action(TutorialAction::RoadCancelled, 5U));
    CHECK(session.tutorial().current == TutorialStepId::Road);
    CHECK(session.record_action(TutorialAction::RoadBuilt, 6U));
    CHECK(session.tutorial().current == TutorialStepId::Zoning);
    CHECK(!session.record_action(TutorialAction::RoadBuilt, 7U));
    CHECK(!session.record_action(TutorialAction::RoadBuilt, 8U));
    CHECK(session.tutorial().current == TutorialStepId::Zoning);

    CHECK(!session.record_action(TutorialAction::ZoneAppliedOther, 9U));
    CHECK(session.record_action(TutorialAction::ZoneAppliedResidential, 10U));
    CHECK(session.tutorial().current == TutorialStepId::Electricity);
    CHECK(session.record_action(TutorialAction::ElectricityFacilityBuilt, 11U));
    CHECK(session.tutorial().current == TutorialStepId::Electricity && session.tutorial().substep == 1U);
    CHECK(session.record_action(TutorialAction::ElectricityLineBuilt, 12U));
    CHECK(session.tutorial().current == TutorialStepId::Electricity && session.tutorial().substep == 2U);
    auto utility_snapshot = build_tutorial_snapshot(session.tutorial(), 0.0);
    CHECK(utility_snapshot.waiting_for_simulation && utility_snapshot.checklist_flags == 3U);
    ProgressMetrics tutorial_metrics{};
    tutorial_metrics.cash = 100'000.0;
    tutorial_metrics.power_facilities = 1U;
    tutorial_metrics.power_lines = 1U;
    session.tick(13U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Electricity);
    tutorial_metrics.power_network_connected = true;
    session.tick(14U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Water);

    CHECK(session.record_action(TutorialAction::WaterFacilityBuilt, 15U));
    CHECK(session.record_action(TutorialAction::WaterLineBuilt, 16U));
    tutorial_metrics.water_facilities = 1U;
    tutorial_metrics.water_lines = 1U;
    tutorial_metrics.water_network_connected = true;
    session.tick(17U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Sewage);

    CHECK(session.record_action(TutorialAction::SewageFacilityBuilt, 18U));
    CHECK(session.record_action(TutorialAction::SewageLineBuilt, 19U));
    tutorial_metrics.sewage_facilities = 1U;
    tutorial_metrics.sewage_lines = 1U;
    tutorial_metrics.sewage_network_connected = true;
    session.tick(20U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Residents);
    CHECK(!session.record_action(TutorialAction::Unrelated, 21U));
    CHECK(session.record_action(TutorialAction::SimulationSpeedChanged, 22U));
    tutorial_metrics.residential_construction_starts = 1U;
    session.tick(23U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Residents && session.tutorial().substep == 1U);
    tutorial_metrics.residential_capacity = 24.0;
    session.tick(24U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Residents && session.tutorial().substep == 2U);
    tutorial_metrics.population = 1U;
    session.tick(25U, tutorial_metrics);
    CHECK(session.tutorial().current == TutorialStepId::Inspection);
    CHECK(!session.record_action(TutorialAction::InvalidInspection, 26U));
    CHECK(session.record_action(TutorialAction::EntityInspected, 27U));
    CHECK(session.tutorial().current == TutorialStepId::DataViews);
    CHECK(session.record_action(TutorialAction::DataViewOpened, 28U));
    CHECK(session.tutorial().current == TutorialStepId::Finance);
    CHECK(session.record_action(TutorialAction::FinanceOpened, 29U));
    CHECK(session.tutorial().current == TutorialStepId::Finance && session.tutorial().substep == 1U);
    CHECK(!session.record_action(TutorialAction::FinanceMaintenanceViewed, 29U));
    CHECK(session.record_action(TutorialAction::FinanceTaxViewed, 29U));
    CHECK(session.record_action(TutorialAction::FinanceMaintenanceViewed, 29U));
    CHECK(session.record_action(TutorialAction::FinanceDebtViewed, 29U));
    CHECK(session.tutorial().substep == 4U);
    CHECK(session.record_action(TutorialAction::FinanceClosed, 29U));
    CHECK(session.tutorial().current == TutorialStepId::Civic);
    const auto locked_civic = build_tutorial_snapshot(session.tutorial(), 0.0,
        {.civic_unlocked = false, .rail_unlocked = false, .settlement_progress = 0.42F});
    CHECK(locked_civic.waiting_for_unlock && locked_civic.unlock_progress == 0.42F);
    tutorial_metrics.population = 1'000U;
    tutorial_metrics.developed_floor_area = 500.0;
    session.tick(30U, tutorial_metrics);
    CHECK(session.is_unlocked(UnlockId::CivicServices) && session.is_unlocked(UnlockId::Rail));
    CHECK(session.record_action(TutorialAction::CivicFacilityBuilt, 31U));
    CHECK(session.tutorial().current == TutorialStepId::Rail);

    CHECK(!session.record_action(TutorialAction::RailServiceCreated, 32U));
    CHECK(session.record_action(TutorialAction::RailStationBuilt, 33U));
    CHECK(session.tutorial().substep == 0U);
    CHECK(session.record_action(TutorialAction::RailStationBuilt, 34U));
    CHECK(session.tutorial().substep == 1U);
    CHECK(session.record_action(TutorialAction::RailDepotBuilt, 35U));
    CHECK(session.tutorial().substep == 2U);
    CHECK(!session.record_action(TutorialAction::RailServiceCreated, 37U));
    CHECK(session.record_action(TutorialAction::RailTrackBuilt, 38U));
    CHECK(session.tutorial().substep == 3U && session.tutorial().rail_stations_built == 2U);

    const auto partial = session.capture_persistent_state();
    GameSession resumed{rules}; std::string error;
    CHECK(resumed.restore_persistent_state(partial, &error));
    CHECK(resumed.tutorial().current == TutorialStepId::Rail);
    CHECK(resumed.tutorial().substep == 3U && resumed.tutorial().rail_stations_built == 2U);
    CHECK(resumed.tutorial().progress_flags == session.tutorial().progress_flags);
    CHECK(resumed.record_action(TutorialAction::RailServiceCreated, 39U));
    CHECK(resumed.tutorial().current == TutorialStepId::Complete && resumed.tutorial().completed && !resumed.tutorial().active);
    CHECK(std::all_of(resumed.tutorial().completed_steps.begin(), resumed.tutorial().completed_steps.end(), [](bool value) { return value; }));

    const auto complete_snapshot = build_tutorial_snapshot(resumed.tutorial(), 0.0);
    CHECK(complete_snapshot.visible && complete_snapshot.progress == 1.0F && !complete_snapshot.can_skip);
    CHECK(build_tutorial_snapshot(resumed.tutorial(), 44.0).visible);
    CHECK(!build_tutorial_snapshot(resumed.tutorial(), 46.0).visible);
    GameSession hints{rules}; hints.start_new_game(); (void)hints.record_action(TutorialAction::CameraPan, 1U);
    const auto hint = build_tutorial_snapshot(hints.tutorial(), 21.0);
    CHECK(hint.visible && !hint.hint.empty() && hint.progress > 0.0F);
    PlayerUiState ui_state{};
    ui_state.category = BuildCategory::Utilities;
    ui_state.context_panel_open = true;
    CHECK(tutorial_highlight_control(TutorialHighlightTarget::ElectricityTool, ui_state) == UiControlId::UtilityPower);
    ui_state.data_panel_open = false;
    CHECK(tutorial_highlight_control(TutorialHighlightTarget::DataViewButton, ui_state) == UiControlId::ToggleDataPanel);
    ui_state.data_panel_open = true;
    CHECK(tutorial_highlight_control(TutorialHighlightTarget::DataViewButton, ui_state) == UiControlId::DataDevelopment);

    const auto tutorial_path = std::filesystem::temp_directory_path() / "metroplex_tutorial_progress.bin";
    CHECK(save_game_session(tutorial_path, partial, &error));
    GameSessionPersistentState loaded{};
    CHECK(load_game_session(tutorial_path, loaded, &error));
    CHECK(loaded.tutorial.current == TutorialStepId::Rail && loaded.tutorial.substep == 3U);
    CHECK(loaded.rules.tutorial_course == TutorialCourse::FirstCity);
    CHECK(loaded.tutorial.rail_stations_built == 2U && loaded.tutorial.progress_flags == partial.tutorial.progress_flags);
    CHECK(save_game_session(tutorial_path, basic.capture_persistent_state(), &error));
    CHECK(load_game_session(tutorial_path, loaded, &error));
    CHECK(loaded.rules.tutorial_course == TutorialCourse::FirstSteps);
    std::error_code fs_error; std::filesystem::remove(tutorial_path, fs_error); std::filesystem::remove(tutorial_path.string() + ".bak", fs_error);

    GameRules disabled_rules = rules; disabled_rules.tutorial_enabled = false;
    GameSession enabled{rules}; GameSession disabled{disabled_rules}; enabled.start_new_game(); disabled.start_new_game();
    ProgressMetrics metrics{}; metrics.population = 100U; metrics.cash = 1'000.0; metrics.utility_coverage = 1.0;
    for (std::uint64_t tick = 0U; tick < 64U; ++tick) { enabled.tick(tick, metrics); disabled.tick(tick, metrics); }
    (void)enabled.record_action(TutorialAction::CameraPan, 64U); (void)enabled.record_action(TutorialAction::CameraZoom, 64U);
    CHECK(enabled.state_hash() == disabled.state_hash());
    CHECK(!disabled.tutorial().active);
}

void metro_view_tests() {
    using namespace metroplex;
    using namespace metroplex::graphics;
    constexpr double aspect = 16.0 / 9.0;
    CHECK(visible_world_width(16.0, aspect) < 50.0);
    CHECK(metro_zoom_band(16.0, aspect) == MetroZoomBand::Close);
    CHECK(metro_zoom_band(world_height_for_visible_width(800.0, aspect), aspect) == MetroZoomBand::Block);
    CHECK(metro_zoom_band(world_height_for_visible_width(8000.0, aspect), aspect) == MetroZoomBand::District);
    CHECK(metro_zoom_band(world_height_for_visible_width(30000.0, aspect), aspect) == MetroZoomBand::City);
    CHECK(metro_zoom_band(metro_maximum_world_height(aspect), aspect) == MetroZoomBand::Metropolitan);
    CHECK(visible_world_width(metro_maximum_world_height(aspect), aspect) + 1.0e-6 >= metro_minimum_visible_width_m);
    CHECK(metro_draw_buildings(MetroZoomBand::Close) && metro_draw_buildings(MetroZoomBand::Block));
    CHECK(!metro_draw_buildings(MetroZoomBand::City) && !metro_draw_buildings(MetroZoomBand::Metropolitan));
    CHECK(metro_draw_overview(MetroZoomBand::Close) && metro_draw_overview(MetroZoomBand::Block));
    CHECK(metro_draw_overview(MetroZoomBand::District) && metro_draw_overview(MetroZoomBand::Metropolitan));
    CHECK(metro_draw_detailed_terrain(MetroZoomBand::District));
    CHECK(!metro_draw_detailed_terrain(MetroZoomBand::City));
    CHECK(metro_draw_detailed_water(MetroZoomBand::Close));
    CHECK(!metro_draw_detailed_water(MetroZoomBand::Block));
    CHECK(!metro_draw_detailed_water(MetroZoomBand::District));
    CHECK(!metro_draw_detailed_water(MetroZoomBand::City));
    CHECK(metro_draw_local_roads(MetroZoomBand::District) && !metro_draw_local_roads(MetroZoomBand::Metropolitan));
    CHECK(metro_draw_overview(MetroZoomBand::District) && metro_draw_detailed_terrain(MetroZoomBand::District));
    CHECK(metro_overview_depth_separation_m > 0.5F);
    CHECK(metro_overview_extent(MetroZoomBand::Close) == 8192.0);
    CHECK(metro_overview_extent(MetroZoomBand::Block) > metro_overview_extent(MetroZoomBand::Close));
    CHECK(metro_overview_extent(MetroZoomBand::Metropolitan) == metro_overview_extent_m);
    const auto close_overview_center = metro_overview_center(2500.0, -2600.0, MetroZoomBand::Close);
    CHECK(close_overview_center.x == 2048.0 && close_overview_center.y == -2048.0);
    const auto moved_overview_center = metro_overview_center(5000.0, -2600.0, MetroZoomBand::Close);
    CHECK(moved_overview_center.x != close_overview_center.x);

    JapanTerrainDataset national_sample{};
    national_sample.width = 3U;
    national_sample.height = 3U;
    national_sample.west = 122.0;
    national_sample.south = 23.0;
    national_sample.east = 149.0;
    national_sample.north = 46.5;
    national_sample.source_zoom = 7U;
    national_sample.elevations_m = {
        japan_terrain_invalid_height, 20, 30,
        40, 50, 60,
        70, 80, japan_terrain_invalid_height};
    CHECK(national_sample.valid());
    CHECK(national_sample.sample_height(135.5, 34.75).value_or(-1.0) == 50.0);
    CHECK(!national_sample.sample_height(122.0, 46.5).has_value());
    JapanNightShowcaseMetrics national_metrics{};
    const auto national_showcase = build_japan_night_showcase(national_sample, &national_metrics);
    CHECK(national_showcase.core_vertex_count == 9U);
    CHECK(national_showcase.core_index_count == 24U);
    CHECK(national_showcase.terrain.indices.size() == 24U);
    CHECK(national_showcase.terrain.indices[0] == 0U);
    CHECK(national_showcase.terrain.indices[1] == 1U);
    CHECK(national_showcase.terrain.indices[2] == 3U);
    CHECK(national_metrics.land_samples == 7U);
    bool national_near_water = false;
    terrain::WaterBodyType national_water_type{};
    float national_water_proximity = 0.0F;
    float national_curvature = 0.0F;
    terrain::unpack_terrain_visual(national_showcase.terrain_visual.front(),
        national_near_water, national_water_type, national_water_proximity,
        national_curvature);
    CHECK(national_near_water);
    CHECK(national_water_type == terrain::WaterBodyType::Ocean);
    CHECK(national_water_proximity > 0.0F && national_water_proximity < 1.0F);
    auto national_camera = japan_night_showcase_camera(national_sample, aspect);
    CHECK(national_camera.projection == CameraProjection::Orthographic);
    CHECK(national_camera.pitch == road_camera_minimum_pitch);
    sanitize_camera(national_camera, 2.0, national_camera.world_height * 2.0);
    CHECK(national_camera.pitch == road_camera_minimum_pitch);

    struct FootprintBandCase {
        MetroZoomBand band;
        double visible_width;
    };
    constexpr std::array footprint_bands{
        FootprintBandCase{MetroZoomBand::Close, 256.0},
        FootprintBandCase{MetroZoomBand::Block, 1000.0},
        FootprintBandCase{MetroZoomBand::District, 6000.0},
        FootprintBandCase{MetroZoomBand::City, 24000.0},
        FootprintBandCase{MetroZoomBand::Metropolitan, 100000.0}};
    for (const auto& test : footprint_bands) {
        RoadCamera camera{};
        camera.center_x = 12345.25;
        camera.center_y = -6789.75;
        camera.world_height = world_height_for_visible_width(test.visible_width, aspect);
        camera.yaw = 0.63;
        camera.pitch = 0.72;
        camera.target_height = 35.0;
        camera.projection = CameraProjection::Perspective;
        sanitize_camera(camera);
        const auto footprint = metro_camera_ground_footprint(camera, 1600U, 900U, camera.target_height);
        CHECK(footprint.valid && metro_bounds_valid(footprint.bounds));
        for (const auto& corner : footprint.corners) {
            CHECK(std::isfinite(corner.x) && std::isfinite(corner.y));
            CHECK(corner.x >= footprint.bounds.minimum_x && corner.x <= footprint.bounds.maximum_x);
            CHECK(corner.y >= footprint.bounds.minimum_y && corner.y <= footprint.bounds.maximum_y);
        }
        const double margin = metro_overview_extent(test.band) * 0.02;
        const auto center = metro_overview_center_for_footprint(footprint, test.band, margin);
        const double snap = metro_overview_extent(test.band) * metro_overview_center_snap_ratio;
        CHECK(std::abs(center.x / snap - std::round(center.x / snap)) < 1.0e-9);
        CHECK(std::abs(center.y / snap - std::round(center.y / snap)) < 1.0e-9);
        const auto bounds = metro_overview_bounds(center, test.band);
        CHECK(metro_overview_covers_footprint(bounds, footprint, margin));
    }
    CHECK(!metro_camera_ground_footprint(RoadCamera{}, 0U, 900U, 0.0).valid);

    struct MaximumAspectCase {
        double aspect;
        std::uint32_t width;
        std::uint32_t height;
    };
    constexpr std::array maximum_aspects{
        MaximumAspectCase{metro_design_aspect, 1600U, 900U},
        MaximumAspectCase{1.0, 1000U, 1000U},
        MaximumAspectCase{9.0 / 16.0, 900U, 1600U}};
    for (const auto maximum : maximum_aspects) {
        RoadCamera maximum_metro_camera{};
        maximum_metro_camera.center_x = 12345.25;
        maximum_metro_camera.center_y = -6789.75;
        maximum_metro_camera.world_height = metro_maximum_world_height(maximum.aspect);
        maximum_metro_camera.pitch = road_camera_maximum_pitch;
        maximum_metro_camera.target_height = 35.0;
        maximum_metro_camera.projection = CameraProjection::Perspective;
        CHECK(metro_zoom_band(maximum_metro_camera.world_height, maximum.aspect) ==
            MetroZoomBand::Metropolitan);
        for (std::uint32_t turn = 0U; turn < 16U; ++turn) {
            maximum_metro_camera.yaw = static_cast<double>(turn) * 6.2831853071795864769 / 16.0;
            sanitize_camera(maximum_metro_camera, 2.0, metro_maximum_world_height(maximum.aspect));
            const auto footprint = metro_camera_ground_footprint(
                maximum_metro_camera, maximum.width, maximum.height, maximum_metro_camera.target_height);
            const double margin = std::max(
                metro_overview_extent(MetroZoomBand::Metropolitan) * metro_overview_extent_margin_ratio,
                maximum_metro_camera.world_height * metro_overview_camera_margin_ratio);
            const auto center = metro_overview_center_for_footprint(
                footprint, MetroZoomBand::Metropolitan, margin);
            CHECK(footprint.valid);
            CHECK(metro_overview_covers_footprint(
                metro_overview_bounds(center, MetroZoomBand::Metropolitan), footprint, margin));
            const double snap = metro_overview_extent(MetroZoomBand::Metropolitan) *
                metro_overview_center_snap_ratio;
            CHECK(std::abs(center.x / snap - std::round(center.x / snap)) < 1.0e-9);
            CHECK(std::abs(center.y / snap - std::round(center.y / snap)) < 1.0e-9);

            auto panned_camera = maximum_metro_camera;
            panned_camera.center_x += 1.0;
            panned_camera.center_y += 1.0;
            const auto panned_footprint = metro_camera_ground_footprint(
                panned_camera, maximum.width, maximum.height, panned_camera.target_height);
            const auto panned_center = metro_overview_center_for_footprint(
                panned_footprint, MetroZoomBand::Metropolitan, margin);
            CHECK(panned_center.x == center.x && panned_center.y == center.y);
        }
    }

    const MetroSurfaceCoverageState lod_transition{false, true, false};
    CHECK(metro_surface_coverage_valid(lod_transition));
    CHECK(metro_active_ground_representation(lod_transition) == MetroGroundRepresentation::Overview);
    CHECK(metro_active_ground_representation({true, true, true}) == MetroGroundRepresentation::Detailed);
    CHECK(metro_active_ground_representation({false, false, true}) == MetroGroundRepresentation::Fallback);
    CHECK(!metro_surface_coverage_valid({false, false, false}));
    CHECK(metro_active_ground_representation({false, false, false}) == MetroGroundRepresentation::None);

    double height = 16.0;
    std::uint32_t ticks = 0;
    while (visible_world_width(height, aspect) < metro_minimum_visible_width_m && ticks < 64U) {
        height = apply_adaptive_zoom(height, -1.0, 1.0);
        RoadCamera camera{}; camera.world_height = height; camera.distance = height * 1.8;
        sanitize_camera(camera);
        height = camera.world_height;
        CHECK(std::isfinite(height) && std::isfinite(camera.center_x) && std::isfinite(camera.distance));
        ++ticks;
    }
    CHECK(visible_world_width(height, aspect) >= metro_minimum_visible_width_m);
    CHECK(ticks <= 24U);
    CHECK(apply_adaptive_zoom(16.0, -1.0, 2.0) > apply_adaptive_zoom(16.0, -1.0, 0.5));
    CHECK(std::abs(apply_adaptive_zoom(16.0, -1.0, 1.0) - apply_adaptive_zoom(16.0, -1.0, 1.0)) < 1.0e-12);

    RoadCamera nan_camera{};
    nan_camera.center_x = std::numeric_limits<double>::quiet_NaN();
    nan_camera.center_y = std::numeric_limits<double>::infinity();
    nan_camera.world_height = 1.0e12;
    nan_camera.pitch = std::numeric_limits<double>::quiet_NaN();
    sanitize_camera(nan_camera);
    CHECK(std::isfinite(nan_camera.center_x) && std::isfinite(nan_camera.center_y));
    CHECK(std::isfinite(nan_camera.world_height) && nan_camera.world_height <= 250000.0);
    CHECK(visible_world_width(nan_camera.world_height, aspect) >= metro_minimum_visible_width_m);
    const auto far_constants = camera_root_constants(
        RoadCamera{80000.0, -45000.0, metro_maximum_world_height(aspect)}, aspect);
    for (const auto value : far_constants) CHECK(std::isfinite(value));
    CHECK(std::abs(far_constants[16] - 80000.0f) < 2.0f);
    CHECK(far_constants[18] > 0.0f);

    terrain::TerrainConfig rolling{};
    rolling.resolution = 5U;
    rolling.sample_spacing = 2.0;
    rolling.fixture = terrain::TerrainFixture::Rolling;
    rolling.seed = 99U;
    terrain::TerrainHeightfield field(rolling);
    field.update_residency(0.0, 0.0, 1U);
    CHECK(std::isfinite(field.sample_generated_height(64000.0, -12000.0)));
    CHECK(std::isfinite(terrain::overview_height(rolling, 64000.0, -12000.0)));
    CHECK(std::abs(terrain::overview_height(rolling, 64000.0, -12000.0) -
        terrain::procedural_height(rolling, 64000.0, -12000.0)) < 1.0e-6F);
    const auto overview = build_metro_overview(field, nullptr, nullptr, MetroZoomBand::Metropolitan);
    CHECK(overview.resolution == metro_overview_resolution);
    CHECK(overview.bounds.maximum_x - overview.bounds.minimum_x >= metro_minimum_visible_width_m);
    const auto expected_core_vertices = static_cast<std::size_t>(metro_overview_resolution) * metro_overview_resolution;
    const auto expected_core_indices = static_cast<std::size_t>(metro_overview_resolution - 1U) *
        (metro_overview_resolution - 1U) * 6U;
    const auto expected_skirt_segments = static_cast<std::size_t>(metro_overview_resolution - 1U) * 4U;
    CHECK(overview.core_vertex_count == expected_core_vertices);
    CHECK(overview.core_index_count == expected_core_indices);
    CHECK(overview.horizon_skirt_vertex_count == expected_skirt_segments * 4U);
    CHECK(overview.horizon_skirt_index_count == expected_skirt_segments * 12U);
    CHECK(overview.terrain.vertices.size() == overview.core_vertex_count + overview.horizon_skirt_vertex_count);
    CHECK(overview.terrain.indices.size() == overview.core_index_count + overview.horizon_skirt_index_count);
    CHECK(overview.terrain_visual.size() == overview.terrain.vertices.size());
    CHECK(overview.horizon_skirt_depth == metro_horizon_skirt_depth(overview.extent));
    CHECK(!overview.terrain.indices.empty());
    // Empty terrain must stay empty. The old Overview invented a radial city
    // around world origin, which made the far view look like a tiled map.
    CHECK(overview.urban_cells == 0U);
    CHECK(overview.water_cells == 0U);
    CHECK(overview.overlay.structural_values.size() == overview.overlay.vertices.size());
    CHECK(metro_overview_road_layer_m < metro_overview_rail_layer_m);
    CHECK(metro_overview_rail_layer_m < metro_overview_station_layer_m);
    CHECK(metro_overview_structure_base_offset_m < 1.0);
    CHECK(overview.overlay.vertices.empty());
    bool checked_dry_height = false;
    for (std::size_t index = 0; index < overview.core_vertex_count; ++index) {
        const auto& vertex = overview.terrain.vertices[index];
        CHECK(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) && std::isfinite(vertex.position[2]));
        bool wet = false;
        terrain::WaterBodyType body = terrain::WaterBodyType::Lake;
        float prox = 0.0F;
        float curve = 0.0F;
        terrain::unpack_terrain_visual(overview.terrain_visual[index], wet, body, prox, curve);
        if (wet) {
            const auto terrain_height = field.sample_render_height(vertex.position[0], vertex.position[2]);
            const auto expected = terrain_height - metro_overview_depth_separation_m;
            CHECK(std::abs(vertex.position[1] - expected) < 0.05F);
            continue;
        }
        if (checked_dry_height) continue;
        const auto expected = field.sample_render_height(vertex.position[0], vertex.position[2]) -
            metro_overview_depth_separation_m;
        CHECK(std::abs(vertex.position[1] - expected) < 0.02F);
        checked_dry_height = true;
    }
    CHECK(checked_dry_height);
    for (std::size_t base = overview.core_vertex_count; base < overview.terrain.vertices.size(); base += 4U) {
        const auto& first_top = overview.terrain.vertices[base];
        const auto& second_top = overview.terrain.vertices[base + 1U];
        const auto& first_bottom = overview.terrain.vertices[base + 2U];
        const auto& second_bottom = overview.terrain.vertices[base + 3U];
        CHECK(first_top.position[0] == first_bottom.position[0] && first_top.position[2] == first_bottom.position[2]);
        CHECK(second_top.position[0] == second_bottom.position[0] && second_top.position[2] == second_bottom.position[2]);
        CHECK(std::abs((first_top.position[1] - first_bottom.position[1]) -
            static_cast<float>(overview.horizon_skirt_depth)) < 0.01F);
        CHECK(std::abs((second_top.position[1] - second_bottom.position[1]) -
            static_cast<float>(overview.horizon_skirt_depth)) < 0.01F);
    }
    const auto close_overview = build_metro_overview(field, nullptr, nullptr, MetroZoomBand::Close);
    CHECK(close_overview.extent == metro_overview_extent(MetroZoomBand::Close));
    CHECK(close_overview.horizon_skirt_depth == metro_horizon_skirt_depth(close_overview.extent));
    CHECK(close_overview.horizon_skirt_depth < overview.horizon_skirt_depth);
    CHECK(close_overview.overlay.indices.empty());
    CHECK(close_overview.content_hash != overview.content_hash);

    const std::array<MetroOverviewStructure, 2U> overview_structures{{
        {120.0, 80.0, 18.0, 12.0, 0.25, 24.0, 1001U, 0U},
        {-140.0, -60.0, 32.0, 20.0, -0.4, 12.0, 1002U, 2U}}};
    const auto structure_overview = build_metro_overview(field, nullptr, nullptr,
        MetroZoomBand::District, nullptr, {}, true, overview_structures);
    CHECK(structure_overview.urban_cells == overview_structures.size());
    CHECK(structure_overview.overlay.vertices.size() == overview_structures.size() * 8U);
    CHECK(structure_overview.overlay.indices.size() == overview_structures.size() * 36U);
    CHECK(structure_overview.overlay.structural_values.size() ==
        structure_overview.overlay.vertices.size());
    CHECK(structure_overview.overlay.structural_values[0] == 42U);
    CHECK(structure_overview.overlay.structural_values[8] == 44U);
    CHECK(structure_overview.content_hash != overview.content_hash);
    const auto first_structure_base = field.sample_render_height(
        overview_structures[0].center_x, overview_structures[0].center_z) +
        metro_overview_structure_base_offset_m;
    CHECK(std::abs(structure_overview.overlay.vertices[0].position[1] -
        static_cast<float>(first_structure_base)) < 0.01F);
    CHECK(std::abs(structure_overview.overlay.vertices[4].position[1] -
        static_cast<float>(first_structure_base + overview_structures[0].height)) < 0.01F);

    // Detailed and Overview use different depth layers, but their logical
    // world-space material inputs must agree at a shared surface sample. This
    // prevents a resident tile rectangle from becoming visible solely because
    // its representation changed.
    terrain::TerrainConfig material_parity_config{};
    material_parity_config.resolution = 5U;
    material_parity_config.sample_spacing = 2.0;
    material_parity_config.fixture = terrain::TerrainFixture::Flat;
    material_parity_config.water_level = -100.0;
    material_parity_config.seed = 123U;
    terrain::TerrainHeightfield material_parity_field(material_parity_config);
    material_parity_field.ensure_resident({0, 0});
    graphics::TerrainRenderPageCache material_parity_cache;
    CHECK(material_parity_cache.synchronize(material_parity_field, nullptr, 1U).pages_created == 1U);
    const auto material_parity_overview = build_metro_overview(
        material_parity_field, nullptr, nullptr, MetroZoomBand::Metropolitan);
    const auto overview_center_index = static_cast<std::size_t>(material_parity_overview.resolution / 2U) *
        material_parity_overview.resolution + material_parity_overview.resolution / 2U;
    const auto detailed_page = std::find_if(material_parity_cache.pages().begin(),
        material_parity_cache.pages().end(), [](const auto* page) {
            return page != nullptr && page->id == terrain::TerrainPageCoord{0, 0};
        });
    CHECK(detailed_page != material_parity_cache.pages().end());
    if (detailed_page != material_parity_cache.pages().end()) {
        const auto& overview_vertex = material_parity_overview.terrain.vertices[overview_center_index];
        const auto& detailed_vertex = (*detailed_page)->mesh.vertices.front();
        CHECK(overview_vertex.position[0] == detailed_vertex.position[0]);
        CHECK(overview_vertex.position[2] == detailed_vertex.position[2]);
        CHECK(std::abs((overview_vertex.position[1] + metro_overview_depth_separation_m) -
            detailed_vertex.position[1]) < 1.0e-6F);
        CHECK(material_parity_overview.terrain_visual[overview_center_index] ==
            (*detailed_page)->visual_values.front());

        bool near_water = false;
        terrain::WaterBodyType water_type = terrain::WaterBodyType::Lake;
        float proximity = 1.0F;
        float curvature = 0.5F;
        terrain::unpack_terrain_visual(material_parity_overview.terrain_visual[overview_center_index],
            near_water, water_type, proximity, curvature);
        terrain::TerrainMaterialInput detailed_input{};
        detailed_input.world_x = detailed_vertex.position[0];
        detailed_input.world_z = detailed_vertex.position[2];
        detailed_input.height = detailed_vertex.position[1];
        detailed_input.normal_x = detailed_vertex.normal[0];
        detailed_input.normal_y = detailed_vertex.normal[1];
        detailed_input.normal_z = detailed_vertex.normal[2];
        detailed_input.water_level = static_cast<float>(material_parity_config.water_level);
        detailed_input.water_proximity = proximity;
        detailed_input.curvature = curvature;
        detailed_input.water_type = water_type;
        detailed_input.near_water = near_water;
        detailed_input.fixture = material_parity_config.fixture;
        detailed_input.seed = material_parity_config.seed;
        detailed_input.camera_world_height = 400.0F;
        auto overview_input = detailed_input;
        overview_input.height = overview_vertex.position[1] + metro_overview_depth_separation_m;
        overview_input.normal_x = overview_vertex.normal[0];
        overview_input.normal_y = overview_vertex.normal[1];
        overview_input.normal_z = overview_vertex.normal[2];
        const auto detailed_material = terrain::evaluate_terrain_material(detailed_input);
        const auto overview_material = terrain::evaluate_terrain_material(overview_input);
        CHECK(detailed_material.surface == overview_material.surface);
        for (std::size_t channel = 0; channel < 3U; ++channel) {
            CHECK(std::abs(detailed_material.albedo[channel] - overview_material.albedo[channel]) < 1.0e-6F);
            CHECK(std::abs(detailed_material.lit[channel] - overview_material.lit[channel]) < 1.0e-6F);
        }
    }
    const auto overview_before_edit_hash = material_parity_overview.content_hash;
    const auto overview_before_edit_height =
        material_parity_overview.terrain.vertices[overview_center_index].position[1];
    const auto overview_edit = terrain::apply_terrain_brush(material_parity_field,
        {terrain::TerrainEditOperation::RaiseLower, 0.0, 0.0, 2.0, 3.0, 0.0,
            terrain::TerrainBrushFalloff::Constant});
    CHECK(overview_edit.success);
    const auto material_parity_edited_overview = build_metro_overview(
        material_parity_field, nullptr, nullptr, MetroZoomBand::Metropolitan);
    CHECK(material_parity_edited_overview.content_hash != overview_before_edit_hash);
    CHECK(material_parity_edited_overview.terrain.vertices[overview_center_index].position[1] >
        overview_before_edit_height + 2.9F);
    const auto resident_edited_height =
        material_parity_edited_overview.terrain.vertices[overview_center_index].position[1];
    const auto resident_edited_hash = material_parity_edited_overview.content_hash;
    material_parity_field.update_residency(1000.0, 1000.0, 0U);
    CHECK(material_parity_field.sample_height(0.0, 0.0).status ==
        terrain::TerrainSampleStatus::NotResident);
    CHECK(material_parity_field.stored_edited_pages() > 0U);
    CHECK(material_parity_field.sample_render_height(0.0, 0.0) >
        overview_before_edit_height + metro_overview_depth_separation_m + 2.9F);
    const auto stored_state_hash = material_parity_field.state_hash();
    const auto material_parity_stored_overview = build_metro_overview(
        material_parity_field, nullptr, nullptr, MetroZoomBand::Metropolitan);
    CHECK(material_parity_stored_overview.content_hash == resident_edited_hash);
    CHECK(std::abs(material_parity_stored_overview.terrain.vertices[overview_center_index].position[1] -
        resident_edited_height) < 1.0e-6F);
    CHECK(material_parity_field.state_hash() == stored_state_hash);

    terrain::TerrainConfig ridge_overview_config = rolling;
    ridge_overview_config.fixture = terrain::TerrainFixture::Ridge;
    terrain::TerrainHeightfield ridge_overview_field(ridge_overview_config);
    const auto ridge_overview = build_metro_overview(
        ridge_overview_field, nullptr, nullptr, MetroZoomBand::Metropolitan);
    CHECK(ridge_overview.water_cells == 0U);

    terrain::TerrainConfig coastal = rolling;
    coastal.fixture = terrain::TerrainFixture::Coastal;
    terrain::TerrainHeightfield coast(coastal);
    const auto coast_overview = build_metro_overview(coast, nullptr, nullptr, MetroZoomBand::Metropolitan);
    CHECK(coast_overview.water_cells > 0U);
    bool checked_coast_ground_under_water = false;
    for (std::size_t index = 0U; index < coast_overview.core_vertex_count; ++index) {
        bool wet = false;
        terrain::WaterBodyType body = terrain::WaterBodyType::Lake;
        float proximity = 0.0F;
        float curvature = 0.0F;
        terrain::unpack_terrain_visual(
            coast_overview.terrain_visual[index], wet, body, proximity, curvature);
        if (!wet) continue;
        const auto& vertex = coast_overview.terrain.vertices[index];
        const auto terrain_height = coast.sample_render_height(vertex.position[0], vertex.position[2]);
        CHECK(std::abs(vertex.position[1] -
            (terrain_height - metro_overview_depth_separation_m)) < 0.02F);
        checked_coast_ground_under_water = true;
        break;
    }
    CHECK(checked_coast_ground_under_water);
    coast.ensure_resident({-1, 0});
    coast.ensure_resident({0, 0});
    const auto coast_hydro = terrain::HydrologySnapshot::build(coast);
    const auto coast_water = terrain::WaterGeographySnapshot::build(coast, coast_hydro);
    const auto coast_overview_auth = build_metro_overview(coast, nullptr, nullptr, MetroZoomBand::Metropolitan, &coast_water);
    CHECK(coast_overview_auth.water_cells > 0U);

    terrain::TerrainConfig valley_overview_config = rolling;
    valley_overview_config.fixture = terrain::TerrainFixture::RiverValley;
    terrain::TerrainHeightfield valley_overview_field(valley_overview_config);
    const auto valley_overview_procedural = build_metro_overview(
        valley_overview_field, nullptr, nullptr, MetroZoomBand::Block);
    valley_overview_field.update_residency(0.0, 0.0, 1U);
    const auto valley_overview_hydro = terrain::HydrologySnapshot::build(valley_overview_field);
    const auto valley_overview_water = terrain::WaterGeographySnapshot::build(
        valley_overview_field, valley_overview_hydro);
    const auto valley_overview_resident = build_metro_overview(
        valley_overview_field, nullptr, nullptr, MetroZoomBand::Block, &valley_overview_water);
    CHECK(valley_overview_procedural.water_cells > 0U);
    CHECK(valley_overview_resident.water_cells == valley_overview_procedural.water_cells);
    CHECK(valley_overview_resident.terrain_visual == valley_overview_procedural.terrain_visual);

    terrain::TerrainConfig blueprint_overview_config = rolling;
    blueprint_overview_config.fixture = terrain::TerrainFixture::RiverValley;
    blueprint_overview_config.generator_version = terrain::terrain_generator_blueprint_version;
    terrain::TerrainHeightfield blueprint_overview_field(blueprint_overview_config);
    const auto blueprint_city_overview = build_metro_overview(
        blueprint_overview_field, nullptr, nullptr, MetroZoomBand::City);
    CHECK(blueprint_city_overview.authored_river_segments > 100U);
    CHECK(blueprint_city_overview.authored_tributary_segments > 0U);
    CHECK(blueprint_city_overview.authored_river_segments >
        blueprint_city_overview.authored_tributary_segments);
    const auto authored_water_vertex_count = blueprint_city_overview.terrain.vertices.size() -
        blueprint_city_overview.core_vertex_count -
        blueprint_city_overview.horizon_skirt_vertex_count;
    CHECK(authored_water_vertex_count >=
        (blueprint_city_overview.authored_river_segments + 1U) * 2U);
    CHECK(authored_water_vertex_count <= blueprint_city_overview.authored_river_segments * 4U);
    CHECK(blueprint_city_overview.terrain.indices.size() ==
        blueprint_city_overview.core_index_count +
        blueprint_city_overview.horizon_skirt_index_count +
        blueprint_city_overview.authored_river_segments * 6U);
    const auto river_vertex_begin = blueprint_city_overview.core_vertex_count +
        blueprint_city_overview.horizon_skirt_vertex_count;
    bool ribbon_is_authored_water = false;
    for (std::size_t index = river_vertex_begin;
         index < blueprint_city_overview.terrain_visual.size(); ++index) {
        bool wet = false;
        terrain::WaterBodyType body = terrain::WaterBodyType::Lake;
        float proximity = 0.0F;
        float curvature = 0.0F;
        terrain::unpack_terrain_visual(blueprint_city_overview.terrain_visual[index],
            wet, body, proximity, curvature);
        ribbon_is_authored_water = ribbon_is_authored_water ||
            (wet && body == terrain::WaterBodyType::River);
    }
    CHECK(ribbon_is_authored_water);
    std::unordered_set<std::uint8_t> authored_covers;
    for (std::size_t index = 0U; index < blueprint_city_overview.core_vertex_count; ++index) {
        terrain::TerrainLandCover cover = terrain::TerrainLandCover::Water;
        if (terrain::unpack_terrain_visual_land_cover(
                blueprint_city_overview.terrain_visual[index], cover)) {
            authored_covers.insert(static_cast<std::uint8_t>(cover));
        }
    }
    CHECK(authored_covers.size() >= 4U);

    auto lakeside_overview_config = blueprint_overview_config;
    lakeside_overview_config.blueprint_preset =
        terrain::TerrainBlueprintPreset::LakesideBasin;
    terrain::TerrainHeightfield lakeside_overview_field(lakeside_overview_config);
    const auto lakeside_city_overview = build_metro_overview(
        lakeside_overview_field, nullptr, nullptr, MetroZoomBand::City);
    CHECK(lakeside_city_overview.authored_lake_triangles == 64U);
    CHECK(lakeside_city_overview.terrain.indices.size() ==
        lakeside_city_overview.core_index_count +
        lakeside_city_overview.horizon_skirt_index_count +
        lakeside_city_overview.authored_river_segments * 6U +
        lakeside_city_overview.authored_lake_triangles * 3U);
    bool lake_disc_is_authored_water = false;
    const auto lakeside_water_vertex_begin = lakeside_city_overview.core_vertex_count +
        lakeside_city_overview.horizon_skirt_vertex_count;
    for (std::size_t index = lakeside_water_vertex_begin;
         index < lakeside_city_overview.terrain_visual.size(); ++index) {
        bool wet = false;
        terrain::WaterBodyType body = terrain::WaterBodyType::River;
        float proximity = 0.0F;
        float curvature = 0.0F;
        terrain::unpack_terrain_visual(lakeside_city_overview.terrain_visual[index],
            wet, body, proximity, curvature);
        lake_disc_is_authored_water = lake_disc_is_authored_water ||
            (wet && body == terrain::WaterBodyType::Lake);
    }
    CHECK(lake_disc_is_authored_water);
    CHECK(lakeside_city_overview.terrain.indices.size() >= 3U);
    const auto lake_index_offset = lakeside_city_overview.terrain.indices.size() - 3U;
    const auto& lake_a = lakeside_city_overview.terrain.vertices[
        lakeside_city_overview.terrain.indices[lake_index_offset]].position;
    const auto& lake_b = lakeside_city_overview.terrain.vertices[
        lakeside_city_overview.terrain.indices[lake_index_offset + 1U]].position;
    const auto& lake_c = lakeside_city_overview.terrain.vertices[
        lakeside_city_overview.terrain.indices[lake_index_offset + 2U]].position;
    const float lake_winding_y =
        (lake_b[2] - lake_a[2]) * (lake_c[0] - lake_a[0]) -
        (lake_b[0] - lake_a[0]) * (lake_c[2] - lake_a[2]);
    CHECK(lake_winding_y > 0.0F);

    transport::RoadNetworkSource vegetation_roads;
    graphics::TerrainVegetationMetrics vegetation_metrics{};
    const auto vegetation = graphics::build_terrain_vegetation_mesh(
        blueprint_overview_field, vegetation_roads, blueprint_overview_config.seed,
        &vegetation_metrics);
    CHECK(vegetation_metrics.clusters > 0U);
    CHECK(vegetation_metrics.trees >= vegetation_metrics.clusters * 2U);
    CHECK(vegetation_metrics.biome_rejected > vegetation_metrics.clusters);
    CHECK(vegetation.vertices.size() > vegetation_metrics.trees);

    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {0.0, 0.0}, {}}));
    CHECK(roads.add_node({2U, {4000.0, 0.0}, {}}));
    CHECK(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Arterial}));
    CHECK(roads.add_node({4U, {0.0, 6000.0}, {}}));
    CHECK(roads.add_segment({2U, 1U, 4U, transport::RoadProfile::HighCapacity}));
    const auto road_overview = build_metro_overview(field, &roads, nullptr, MetroZoomBand::Metropolitan);
    CHECK(road_overview.major_road_segments >= 2U);
    CHECK(!road_overview.overlay.indices.empty());
    CHECK(road_overview.overlay.structural_values.size() == road_overview.overlay.vertices.size());
    CHECK(std::all_of(road_overview.overlay.structural_values.begin(),
        road_overview.overlay.structural_values.end(), [](std::uint8_t visual) {
            return visual == metro_overview_road_visual_code;
        }));
    if (road_overview.overlay.vertices.size() >= 4U) {
        const auto& ribbon = road_overview.overlay.vertices;
        const double road_x = (ribbon[0].position[0] + ribbon[1].position[0]) * 0.5;
        const double road_z = (ribbon[0].position[2] + ribbon[1].position[2]) * 0.5;
        CHECK(std::abs(ribbon[0].position[1] -
            (field.sample_render_height(road_x, road_z) + metro_overview_road_layer_m)) < 0.02);
    }

    rail::RailPersistentState overview_rail_state{};
    overview_rail_state.nodes = {
        {1U, -2000.0, 1000.0, 100.0}, {2U, 2000.0, 1000.0, 100.0}};
    overview_rail_state.edges = {{1U, 1U, 2U, 4000.0, 0.0, 120.0, 24.0,
        rail::RailElevationMode::Surface, false, true, 0.0, 0.0}};
    overview_rail_state.stations = {{1U, "Overview Station", 0.0, 1000.0, 100.0, 4U,
        2400.0, 4800.0, 0.5, rail::RailElevationMode::Surface}};
    overview_rail_state.next_node_id = 3U;
    overview_rail_state.next_edge_id = 2U;
    overview_rail_state.next_station_id = 2U;
    rail::RailNetwork overview_rails;
    CHECK(overview_rails.restore_persistent_state(overview_rail_state));
    const auto overview_rail_hash = overview_rails.state_hash();
    const auto rail_overview = build_metro_overview(
        field, nullptr, &overview_rails, MetroZoomBand::Metropolitan);
    CHECK(rail_overview.rail_edges == 1U);
    CHECK(rail_overview.overlay.structural_values.size() == rail_overview.overlay.vertices.size());
    std::size_t overview_rail_vertices = 0U;
    bool checked_overview_station = false;
    for (std::size_t base = 0U; base + 3U < rail_overview.overlay.vertices.size(); base += 4U) {
        const auto visual = rail_overview.overlay.structural_values[base];
        const auto& vertices = rail_overview.overlay.vertices;
        if (visual == graphics::metro_overview_rail_visual_code) {
            overview_rail_vertices += 4U;
            const double first_x = (vertices[base].position[0] + vertices[base + 1U].position[0]) * 0.5;
            const double first_z = (vertices[base].position[2] + vertices[base + 1U].position[2]) * 0.5;
            const double second_x = (vertices[base + 2U].position[0] + vertices[base + 3U].position[0]) * 0.5;
            const double second_z = (vertices[base + 2U].position[2] + vertices[base + 3U].position[2]) * 0.5;
            CHECK(std::abs(vertices[base].position[1] -
                (field.sample_render_height(first_x, first_z) + metro_overview_rail_layer_m)) < 0.02);
            CHECK(std::abs(vertices[base + 2U].position[1] -
                (field.sample_render_height(second_x, second_z) + metro_overview_rail_layer_m)) < 0.02);
        } else if (visual == graphics::metro_overview_station_visual_code) {
            const double station_x = (vertices[base].position[0] + vertices[base + 1U].position[0] +
                vertices[base + 2U].position[0] + vertices[base + 3U].position[0]) * 0.25;
            const double station_z = (vertices[base].position[2] + vertices[base + 1U].position[2] +
                vertices[base + 2U].position[2] + vertices[base + 3U].position[2]) * 0.25;
            CHECK(std::abs(vertices[base].position[1] -
                (field.sample_render_height(station_x, station_z) + metro_overview_station_layer_m)) < 0.02);
            checked_overview_station = true;
        }
    }
    CHECK(overview_rail_vertices > 4U);
    CHECK(checked_overview_station);
    CHECK(overview_rails.state_hash() == overview_rail_hash);

    // Topology outside the snapped Overview bounds is neither tessellated nor
    // part of the upload revision. This keeps map resources local to the
    // visible representation even when the authoritative world is larger.
    transport::RoadNetworkSource outside_roads;
    const double outside_x = overview.bounds.maximum_x + 10000.0;
    const double outside_z = overview.bounds.maximum_y + 10000.0;
    CHECK(outside_roads.add_node({1U, {outside_x, outside_z}, {}}));
    CHECK(outside_roads.add_node({2U, {outside_x + 1000.0, outside_z}, {}}));
    CHECK(outside_roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Arterial}));
    rail::RailPersistentState outside_rail_state{};
    outside_rail_state.nodes = {
        {1U, outside_x, outside_z + 2000.0, 0.0},
        {2U, outside_x + 1000.0, outside_z + 2000.0, 0.0}};
    outside_rail_state.edges = {{1U, 1U, 2U, 1000.0, 0.0, 120.0, 24.0,
        rail::RailElevationMode::Surface, false, true, 0.0, 0.0}};
    outside_rail_state.stations = {{1U, "Outside Station", outside_x, outside_z, 0.0, 2U,
        600.0, 2400.0, 0.5, rail::RailElevationMode::Surface}};
    outside_rail_state.next_node_id = 3U;
    outside_rail_state.next_edge_id = 2U;
    outside_rail_state.next_station_id = 2U;
    rail::RailNetwork outside_rails;
    CHECK(outside_rails.restore_persistent_state(outside_rail_state));
    const auto outside_overview = build_metro_overview(
        field, &outside_roads, &outside_rails, MetroZoomBand::Metropolitan);
    CHECK(outside_overview.major_road_segments == 0U);
    CHECK(outside_overview.rail_edges == 0U);
    CHECK(outside_overview.overlay.vertices.size() == overview.overlay.vertices.size());
    CHECK(outside_overview.overlay.indices == overview.overlay.indices);
    CHECK(outside_overview.overlay.structural_values == overview.overlay.structural_values);
    bool outside_overlay_matches = outside_overview.overlay.vertices.size() == overview.overlay.vertices.size();
    for (std::size_t index = 0U; outside_overlay_matches && index < overview.overlay.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component) {
            outside_overlay_matches = outside_overlay_matches &&
                outside_overview.overlay.vertices[index].position[component] ==
                    overview.overlay.vertices[index].position[component];
        }
        for (std::size_t component = 0U; component < 4U; ++component) {
            outside_overlay_matches = outside_overlay_matches &&
                outside_overview.overlay.vertices[index].color[component] ==
                    overview.overlay.vertices[index].color[component];
        }
    }
    CHECK(outside_overlay_matches);
    CHECK(outside_overview.content_hash == overview.content_hash);

    // A narrow stored terrain edit between Metropolitan core samples changes
    // the surface rail payload and therefore its upload revision, even though
    // the coarse ground mesh itself is bit-identical.
    terrain::TerrainConfig overlay_hash_config{};
    overlay_hash_config.resolution = 5U;
    overlay_hash_config.sample_spacing = 2.0;
    overlay_hash_config.fixture = terrain::TerrainFixture::Flat;
    overlay_hash_config.water_level = -100.0;
    terrain::TerrainHeightfield overlay_hash_field(overlay_hash_config);
    rail::RailPersistentState overlay_hash_rail_state{};
    overlay_hash_rail_state.nodes = {{1U, -64.0, 32.0, 0.0}, {2U, 64.0, 32.0, 0.0}};
    overlay_hash_rail_state.edges = {{1U, 1U, 2U, 128.0, 0.0, 120.0, 24.0,
        rail::RailElevationMode::Surface, false, true, 0.0, 0.0}};
    overlay_hash_rail_state.next_node_id = 3U;
    overlay_hash_rail_state.next_edge_id = 2U;
    rail::RailNetwork overlay_hash_rails;
    CHECK(overlay_hash_rails.restore_persistent_state(overlay_hash_rail_state));
    const auto overlay_hash_before = build_metro_overview(
        overlay_hash_field, nullptr, &overlay_hash_rails, MetroZoomBand::Metropolitan);
    const auto surface_edit = terrain::apply_terrain_brush(overlay_hash_field,
        {terrain::TerrainEditOperation::RaiseLower, 0.0, 32.0, 2.0, 10.0, 0.0,
            terrain::TerrainBrushFalloff::Constant});
    CHECK(surface_edit.success);
    const auto overlay_hash_after = build_metro_overview(
        overlay_hash_field, nullptr, &overlay_hash_rails, MetroZoomBand::Metropolitan);
    bool coarse_core_matches = overlay_hash_before.core_vertex_count == overlay_hash_after.core_vertex_count;
    for (std::size_t index = 0U; coarse_core_matches && index < overlay_hash_before.core_vertex_count; ++index) {
        for (std::size_t component = 0U; component < 3U; ++component) {
            coarse_core_matches = coarse_core_matches &&
                overlay_hash_before.terrain.vertices[index].position[component] ==
                    overlay_hash_after.terrain.vertices[index].position[component] &&
                overlay_hash_before.terrain.vertices[index].normal[component] ==
                    overlay_hash_after.terrain.vertices[index].normal[component];
        }
        coarse_core_matches = coarse_core_matches &&
            overlay_hash_before.terrain_visual[index] == overlay_hash_after.terrain_visual[index];
    }
    CHECK(coarse_core_matches);
    CHECK(overlay_hash_before.overlay.indices == overlay_hash_after.overlay.indices);
    CHECK(overlay_hash_before.overlay.structural_values == overlay_hash_after.overlay.structural_values);
    bool surface_rail_height_changed = false;
    for (std::size_t index = 0U; index < overlay_hash_before.overlay.vertices.size() &&
        index < overlay_hash_after.overlay.vertices.size(); ++index) {
        if (overlay_hash_before.overlay.structural_values[index] !=
            graphics::metro_overview_rail_visual_code) continue;
        surface_rail_height_changed = surface_rail_height_changed ||
            std::abs(overlay_hash_before.overlay.vertices[index].position[1] -
                overlay_hash_after.overlay.vertices[index].position[1]) > 5.0F;
    }
    CHECK(surface_rail_height_changed);
    CHECK(overlay_hash_before.content_hash != overlay_hash_after.content_hash);
    CHECK(metro_draw_buildings(metro_zoom_band(16.0, aspect)));
    CHECK(!metro_draw_buildings(metro_zoom_band(metro_maximum_world_height(aspect), aspect)));

    graphics::TerrainRenderPageCache zoom_cache;
    CHECK(zoom_cache.synchronize(field).pages_created > 0U);
    const auto zoom_only = zoom_cache.synchronize(field);
    CHECK(zoom_only.pages_created == 0U && zoom_only.pages_destroyed == 0U && zoom_only.gpu_upload_bytes == 0U);
    graphics::RoadRenderPageCache zoom_roads(64.0);
    zoom_roads.mark_all_dirty(roads);
    CHECK(zoom_roads.rebuild_geometry(roads).rebuilt_pages > 0U);
    const auto zoom_roads_again = zoom_roads.rebuild_geometry(roads);
    CHECK(zoom_roads_again.dirty_segments == 0U && zoom_roads_again.rebuilt_pages == 0U);
}

void visual_audio_tests() {
    using namespace metroplex;
    const auto catalog = graphics::BuildingAssetCatalog::make_procedural_generalized();
    CHECK(catalog.validate());
    CHECK(catalog.archetypes().size() >= 20U);
    CHECK(catalog.find(7U)->shape == graphics::BuildingShapeFamily::PodiumTower);
    CHECK(catalog.find(23U)->roof == graphics::BuildingRoofFamily::Industrial);
    CHECK(catalog.find(33U)->facade == graphics::BuildingFacadeFamily::MixedUse);
    CHECK(catalog.find(6U)->floor_height > 0.0F);
    const auto windows_a = graphics::evaluate_window_lighting(42U, graphics::WindowUse::Residential, 0.9F);
    const auto windows_b = graphics::evaluate_window_lighting(42U, graphics::WindowUse::Residential, 0.9F);
    CHECK(windows_a.pattern == windows_b.pattern && windows_a.intensity == windows_b.intensity);
    const auto morning_clock = graphics::simulation_time_of_day(0U);
    const auto evening_clock = graphics::simulation_time_of_day(
        graphics::simulation_ticks_per_hour * 10U);
    CHECK(morning_clock.display_hour == 8U && morning_clock.minute == 0U);
    CHECK(evening_clock.display_hour == 18U && evening_clock.phase == graphics::DayPhase::Evening);
    const auto sunrise = graphics::evaluate_solar_lighting(7.0F);
    const auto noon = graphics::evaluate_solar_lighting(12.0F);
    const auto night = graphics::evaluate_solar_lighting(0.0F);
    CHECK(noon.direction[1] > sunrise.direction[1]);
    CHECK(noon.daylight > sunrise.daylight && sunrise.daylight > night.daylight);
    CHECK(noon.casts_shadows && sunrise.casts_shadows && !night.casts_shadows);
    CHECK(noon.ambient_color[0] > night.ambient_color[0]);
    CHECK(night.ambient_color[0] >= 0.10F && night.sky_color[2] >= 0.08F);
    CHECK(night.exposure > noon.exposure);
    graphics::SolarClock solar_clock{};
    solar_clock.advance(30.0, true);
    const double solar_after_one_x = solar_clock.hour;
    graphics::SolarClock solar_fast_clock{};
    // Simulation speed is deliberately absent from the presentation clock.
    solar_fast_clock.advance(30.0, true);
    CHECK(std::abs(solar_after_one_x - solar_fast_clock.hour) < 1.0e-9);
    solar_fast_clock.advance(30.0, false);
    CHECK(std::abs(solar_after_one_x - solar_fast_clock.hour) < 1.0e-9);
    assets::MaterialDefinition material{}; material.id = 900U; material.name = "fallback_material"; material.material_class = assets::MaterialClass::Opaque;
    CHECK(assets::resolve_material_texture(material, assets::TextureUsage::Normal) == assets::fallback_texture_id);
    assets::apply_material_defaults(material); CHECK(material.roughness > 0.0F && material.metallic >= 0.0F);

    audio::AudioRuntime runtime;
    const auto path = std::filesystem::temp_directory_path() / "metroplex_audio_test.wav";
    { std::ofstream output(path, std::ios::binary); output << "RIFF" << "test"; }
    std::string error;
    CHECK(runtime.register_clip({1U, "ui_click", path, audio::AudioCategory::UI, 0.8F, 1.0F, false, false, 200U}, &error));
    CHECK(runtime.load_clip(1U, &error));
    const auto emitter = runtime.play(1U, 0.0F, 0.0F, 0.0F, 0.5F, &error);
    CHECK(emitter != 0U && runtime.metrics().active_emitters == 1U);
    runtime.set_settings({0.5F, 1.0F, 1.0F, 1.0F, 1.0F, false});
    CHECK(runtime.effective_volume(*runtime.find(1U)) < 0.5F);
    CHECK(runtime.stop(emitter));
    const auto missing = std::filesystem::temp_directory_path() / "metroplex_missing.wav";
    CHECK(runtime.register_clip({2U, "missing", missing, audio::AudioCategory::Notification}, &error));
    CHECK(runtime.play(2U, 0.0F, 0.0F, 0.0F, 1.0F, &error) == 0U);
    CHECK(runtime.register_builtin_clip({3U, "builtin_build", {}, audio::AudioCategory::Construction}, &error));
    CHECK(runtime.play(3U, 0.0F, 0.0F, 0.0F, 1.0F, &error) != 0U);
    for (std::uint32_t i = 0U; i < 256U; ++i) (void)runtime.play(3U, 0.0F, 0.0F, 0.0F, 1.0F, &error);
    CHECK(runtime.metrics().active_emitters <= 64U);
    std::error_code fs_error; std::filesystem::remove(path, fs_error);
}

class RecordingAudioBackend final : public metroplex::audio::IAudioBackend {
public:
    bool play(const metroplex::audio::AudioPlaybackRequest& request, std::string* = nullptr) override {
        requests.push_back(request); return true;
    }
    bool transition_music(metroplex::audio::AudioAssetId asset, const metroplex::audio::MusicTransition&, std::string* = nullptr) override {
        music.push_back(asset); return true;
    }
    void set_ambient_mix(const metroplex::audio::AmbientMix& value) noexcept override { ambient = value; }
    [[nodiscard]] std::size_t active_voice_count() const noexcept override { return forced_active; }
    [[nodiscard]] std::size_t active_voice_count(metroplex::audio::AudioAssetId asset) const noexcept override {
        const auto found = forced_asset_active.find(asset); return found == forced_asset_active.end() ? 0U : found->second;
    }
    std::vector<metroplex::audio::AudioPlaybackRequest> requests;
    std::vector<metroplex::audio::AudioAssetId> music;
    std::unordered_map<metroplex::audio::AudioAssetId, std::size_t> forced_asset_active;
    metroplex::audio::AmbientMix ambient{};
    std::size_t forced_active = 0;
};

void audio_event_foundation_tests() {
    using namespace metroplex;
    using namespace audio;

    AudioEventQueue queue;
    queue.push(make_audio_event(AudioEventType::RoadBuilt, 1U));
    CHECK(queue.size() == 1U);
    CHECK(queue.consume().size() == 1U);
    CHECK(queue.empty());
    AudioEventQueue bounded_queue(2U);
    auto low = make_audio_event(AudioEventType::TrainPass, 1U);
    CHECK(bounded_queue.push(low)); CHECK(bounded_queue.push(low));
    auto critical_event = make_audio_event(AudioEventType::NotificationCritical, 1U);
    CHECK(bounded_queue.push(critical_event));
    CHECK(bounded_queue.size() == 2U && bounded_queue.dropped_events() == 1U);
    const auto bounded_events = bounded_queue.consume();
    CHECK(std::any_of(bounded_events.begin(), bounded_events.end(), [](const auto& event) { return event.priority == AudioPriority::Critical; }));

    RecordingAudioBackend backend;
    AudioSystem system(backend);
    AudioPresentationBridge bridge(system);
    bridge.command_succeeded(PlayerAudioAction::Road, 10U);
    system.update(10U);
    CHECK(backend.requests.size() == 1U);
    CHECK(backend.requests.back().event.type == AudioEventType::RoadBuilt);
    bridge.command_failed(PlayerAudioAction::Road, 11U);
    system.update(11U);
    CHECK(backend.requests.size() == 1U);
    bridge.command_succeeded(PlayerAudioAction::Civic, 12U);
    system.update(12U);
    CHECK(backend.requests.size() == 2U);
    CHECK(backend.requests.back().event.type == AudioEventType::CivicBuilt);
    bridge.command_succeeded(PlayerAudioAction::Other, 13U);
    system.update(13U);
    CHECK(backend.requests.size() == 2U);

    bridge.update_milestones(1U << 3U, 20U);
    system.update(20U);
    const auto milestone_count = static_cast<std::size_t>(std::count_if(backend.requests.begin(), backend.requests.end(), [](const auto& request) {
        return request.event.type == AudioEventType::MilestoneReached;
    }));
    bridge.update_milestones(1U << 3U, 21U);
    system.update(21U);
    CHECK(static_cast<std::size_t>(std::count_if(backend.requests.begin(), backend.requests.end(), [](const auto& request) {
        return request.event.type == AudioEventType::MilestoneReached;
    })) == milestone_count);

    const std::array critical{AudioNotification{"utility.power", AudioNotificationSeverity::Critical}};
    bridge.update_notifications(critical, 30U);
    system.update(30U);
    CHECK(backend.requests.back().event.type == AudioEventType::NotificationCritical);
    const auto after_critical = backend.requests.size();
    bridge.update_notifications(critical, 31U);
    system.update(31U);
    CHECK(backend.requests.size() == after_critical);
    const std::array warning{AudioNotification{"finance.stress", AudioNotificationSeverity::Warning}};
    bridge.update_notifications(warning, 32U); system.update(32U);
    CHECK(backend.requests.back().event.type == AudioEventType::NotificationWarning);
    const std::array escalated_notification{AudioNotification{"finance.stress", AudioNotificationSeverity::Critical}};
    bridge.update_notifications(escalated_notification, 33U); system.update(33U);
    CHECK(backend.requests.back().event.type == AudioEventType::NotificationCritical);

    RecordingAudioBackend spam_backend;
    AudioSystem spam(spam_backend);
    spam.set_suppression_policy(AudioEventType::RoadBuilt, {10U, 2U});
    auto repeated = make_audio_event(AudioEventType::RoadBuilt, 100U); repeated.deduplication_key = 77U;
    spam.emit(repeated); spam.emit(repeated); spam.update(100U);
    CHECK(spam_backend.requests.size() == 1U);
    spam.emit(repeated); spam.update(105U); CHECK(spam_backend.requests.size() == 1U);
    spam.emit(repeated); spam.update(110U); CHECK(spam_backend.requests.size() == 2U);
    spam.set_suppression_policy(AudioEventType::CivicBuilt, {0U, 1U});
    spam_backend.forced_asset_active[AudioAssetId::CivicBuilt] = 1U;
    spam.emit(make_audio_event(AudioEventType::CivicBuilt, 111U)); spam.update(111U);
    CHECK(spam_backend.requests.size() == 2U);

    RecordingAudioBackend volume_backend;
    AudioSystem volume(volume_backend);
    volume.set_settings({-1.0F, 0.5F, 2.0F, 0.5F, 0.5F, false});
    CHECK(volume.settings().master == 0.0F && volume.settings().ui == 0.5F && volume.settings().effects == 1.0F);
    volume.emit(make_audio_event(AudioEventType::UiConfirm, 1U)); volume.update(1U);
    CHECK(volume_backend.requests.back().effective_gain == 0.0F);
    volume.set_settings({1.0F, 0.5F, 1.0F, 1.0F, 1.0F, false});
    volume.emit(make_audio_event(AudioEventType::UiConfirm, 2U)); volume.update(2U);
    CHECK(volume_backend.requests.back().effective_gain == 0.5F);
    volume.set_settings({1.0F, 2.0F, 1.0F, 1.0F, 1.0F, false});
    volume.emit(make_audio_event(AudioEventType::UiConfirm, 3U)); volume.update(3U);
    CHECK(volume_backend.requests.back().effective_gain == 1.0F);
    const auto before_mute = volume_backend.requests.size();
    volume.set_settings({1.0F, 1.0F, 1.0F, 1.0F, 1.0F, true});
    volume.emit(make_audio_event(AudioEventType::UiCancel, 4U)); volume.update(4U);
    CHECK(volume_backend.requests.size() == before_mute);

    NullAudioBackend null_backend;
    AudioSystem null_system(null_backend);
    null_system.emit(make_audio_event(AudioEventType::UiOpen, 5U)); null_system.update(5U);
    CHECK(null_system.queue().empty());
    CHECK(null_system.diagnostics().played_events == 1U);

    RecordingAudioBackend missing_backend;
    AudioSystem missing_system(missing_backend, AudioAssetCatalog{});
    missing_system.emit(make_audio_event(AudioEventType::RoadBuilt, 6U)); missing_system.update(6U);
    CHECK(missing_system.diagnostics().missing_assets == 1U);
    CHECK(missing_backend.requests.empty());

    RecordingAudioBackend director_backend;
    AudioSystem director_system(director_backend);
    AudioDirector director(director_system, 4U);
    CHECK(director.update({false, false, 100U, 0.0, false}, 0U));
    CHECK(director.state() == MusicState::CalmCity);
    CHECK(!director.update({false, false, 100U, 0.73, false}, 1U));
    CHECK(director.update({false, false, 100U, 0.73, false}, 4U));
    CHECK(director.state() == MusicState::Stress);
    const auto stress_transitions = director_backend.music.size();
    for (std::uint64_t tick = 5U; tick < 16U; ++tick)
        CHECK(!director.update({false, false, 100U, tick % 2U == 0U ? 0.71 : 0.73, false}, tick));
    CHECK(director.state() == MusicState::Stress && director_backend.music.size() == stress_transitions);
    CHECK(director.update({false, false, 100U, 0.59, false}, 16U));
    CHECK(director.state() == MusicState::CalmCity);

    game::GameRules rules{}; rules.seed = 0xA0D10U;
    game::GameSession enabled_session(rules); game::GameSession disabled_session(rules);
    enabled_session.start_new_game(); disabled_session.start_new_game();
    AudioRuntime enabled_runtime; std::string enabled_error;
    CHECK(register_default_builtin_audio_assets(enabled_runtime, &enabled_error));
    AudioRuntimeBackend enabled_backend(enabled_runtime);
    AudioSystem enabled_audio(enabled_backend); enabled_audio.emit(make_audio_event(AudioEventType::GameEnter, 0U)); enabled_audio.update(0U);
    AudioSystem disabled_audio(null_backend); disabled_audio.set_settings({1.0F, 1.0F, 1.0F, 1.0F, 1.0F, true});
    disabled_audio.emit(make_audio_event(AudioEventType::GameEnter, 0U)); disabled_audio.update(0U);
    CHECK(enabled_session.state_hash() == disabled_session.state_hash());

    const auto stopped_motor = simulate_train_motor_acoustics({});
    CHECK(stopped_motor.traction_gain == 0.0F && stopped_motor.regenerative_gain == 0.0F &&
        stopped_motor.rolling_gain == 0.0F && stopped_motor.aerodynamic_gain == 0.0F &&
        stopped_motor.rail_joint_gain == 0.0F &&
        stopped_motor.recorded_running_gain == 0.0F &&
        stopped_motor.recorded_bridge_gain == 0.0F);
    const auto accelerating_motor = simulate_train_motor_acoustics({15.0F, 0.8F, 6U, false, false});
    const auto braking_motor = simulate_train_motor_acoustics({15.0F, -0.8F, 6U, false, false});
    const auto faster_motor = simulate_train_motor_acoustics({25.0F, 0.8F, 6U, false, false});
    CHECK(accelerating_motor.traction_gain > accelerating_motor.regenerative_gain);
    CHECK(braking_motor.regenerative_gain > braking_motor.traction_gain);
    CHECK(faster_motor.motor_frequency_ratio > accelerating_motor.motor_frequency_ratio);
    CHECK(faster_motor.rolling_gain > accelerating_motor.rolling_gain);
    CHECK(faster_motor.aerodynamic_gain > accelerating_motor.aerodynamic_gain);
    CHECK(faster_motor.rail_joint_gain > accelerating_motor.rail_joint_gain);
    CHECK(faster_motor.rail_joint_frequency_ratio >
        accelerating_motor.rail_joint_frequency_ratio);
    const auto bridge_motor = simulate_train_motor_acoustics(
        {25.0F, 0.0F, 6U, false, false, true});
    CHECK(bridge_motor.recorded_bridge_gain > 0.0F);
    CHECK(bridge_motor.recorded_running_gain < faster_motor.recorded_running_gain);
}

void shipping_demo_save_tests() {
    using namespace metroplex;
    game::GameRules demo_rules{}; demo_rules.mode = game::GameMode::Demo; demo_rules.maximum_elapsed_ticks = 4U; demo_rules.city_name = "Demo City";
    game::GameSession demo{demo_rules}; demo.start_new_game(); game::ProgressMetrics metrics{}; metrics.population = 100U; metrics.cash = 1000.0;
    demo.tick(4U, metrics); CHECK(demo.demo_state() == game::DemoState::Ending); CHECK(demo.demo_limit_reached());
    const auto demo_state = demo.capture_persistent_state();
    demo.tick(5U, metrics); CHECK(demo.demo_state() == game::DemoState::Ended);
    const auto root = std::filesystem::temp_directory_path() / "metroplex_shipping_test";
    std::error_code cleanup; std::filesystem::remove_all(root, cleanup);
    auto paths = shipping::RuntimePaths::from_executable(root / "package" / "metroplex.exe"); paths.user_data_root = root / "user"; paths.save_root = paths.user_data_root / "saves"; paths.settings_path = paths.user_data_root / "settings.ini";
    shipping::SaveManager manager(paths); std::string error;

    const auto replace_target = root / "atomic/target.txt";
    const auto replace_staging = root / "atomic/target.txt.tmp";
    std::filesystem::create_directories(replace_target.parent_path(), cleanup);
    { std::ofstream old_file(replace_target); old_file << "last-known-good"; }
    error.clear();
    CHECK(!core::replace_file_atomically(root / "atomic/missing.tmp", replace_target, &error));
    { std::ifstream preserved(replace_target); std::string value; preserved >> value; CHECK(value == "last-known-good"); }
    { std::ofstream new_file(replace_staging); new_file << "replacement"; }
    CHECK(core::replace_file_atomically(replace_staging, replace_target, &error));
    { std::ifstream replaced(replace_target); std::string value; replaced >> value; CHECK(value == "replacement"); }

    const auto log_path = root / "logs/metroplex.log";
    core::initialize_logging(log_path, {.maximum_file_bytes = 180U, .retained_generations = 3U});
    std::thread first_writer([] { for (int index = 0; index < 12; ++index) core::log_format(core::LogLevel::Info, "retention-a-{:02}", index); });
    std::thread second_writer([] { for (int index = 0; index < 12; ++index) core::log_format(core::LogLevel::Warning, "retention-b-{:02}", index); });
    first_writer.join(); second_writer.join(); core::shutdown_logging();
    CHECK(std::filesystem::exists(log_path));
    CHECK(std::filesystem::exists(log_path.string() + ".1"));
    CHECK(std::filesystem::exists(log_path.string() + ".3"));
    CHECK(!std::filesystem::exists(log_path.string() + ".4"));
    core::initialize_logging(log_path, {.maximum_file_bytes = 180U, .retained_generations = 3U});
    core::log(core::LogLevel::Fatal, "restart-context-is-retained");
    core::shutdown_logging();
    const auto blocked_log_parent = root / "blocked-log-parent";
    { std::ofstream blocker(blocked_log_parent); blocker << "not a directory"; }
    core::initialize_logging(blocked_log_parent / "metroplex.log", {.maximum_file_bytes = 64U, .retained_generations = 1U});
    core::log(core::LogLevel::Error, "logging failure remains non-fatal");
    core::shutdown_logging();
    unsigned leave_save_attempts = 0U;
    const auto no_city_leave = shipping::resolve_leave_request(false,
        shipping::LeaveChoice::Cancel, [&] { ++leave_save_attempts; return false; });
    CHECK(no_city_leave.allow_leave && !no_city_leave.save_attempted &&
        leave_save_attempts == 0U);
    const auto cancelled_leave = shipping::resolve_leave_request(true,
        shipping::LeaveChoice::Cancel, [&] { ++leave_save_attempts; return true; });
    CHECK(!cancelled_leave.allow_leave && !cancelled_leave.save_attempted &&
        leave_save_attempts == 0U);
    const auto discarded_leave = shipping::resolve_leave_request(true,
        shipping::LeaveChoice::Discard, [&] { ++leave_save_attempts; return true; });
    CHECK(discarded_leave.allow_leave && !discarded_leave.save_attempted &&
        leave_save_attempts == 0U);
    const auto saved_leave = shipping::resolve_leave_request(true,
        shipping::LeaveChoice::Save, [&] { ++leave_save_attempts; return true; });
    CHECK(saved_leave.allow_leave && saved_leave.save_attempted &&
        !saved_leave.save_failed && leave_save_attempts == 1U);
    const auto failed_leave = shipping::resolve_leave_request(true,
        shipping::LeaveChoice::Save, [&] { ++leave_save_attempts; return false; });
    CHECK(!failed_leave.allow_leave && failed_leave.save_attempted &&
        failed_leave.save_failed && leave_save_attempts == 2U);
    auto invalid_autosave = demo_state;
    invalid_autosave.event_history.resize(257U);
    shipping::CitySaveState invalid_city_autosave{};
    invalid_city_autosave.session = invalid_autosave;
    CHECK(manager.autosave_due(std::chrono::steady_clock::now()));
    CHECK(!manager.save(shipping::SaveSlot::Autosave, invalid_city_autosave, {}, &error));
    const auto failed_autosave_at = std::chrono::steady_clock::now();
    CHECK(!manager.autosave_due(failed_autosave_at));
    CHECK(manager.autosave_due(failed_autosave_at + std::chrono::seconds{121}));
    manager.set_autosave_interval(std::chrono::seconds::zero());
    CHECK(!manager.autosave_due(failed_autosave_at + std::chrono::hours{24}));
    manager.set_autosave_interval(std::chrono::seconds{120});
    shipping::CitySaveState summary_city{};
    summary_city.session = demo_state;
    summary_city.world.simulation_tick = demo_state.last_tick;
    CHECK(manager.save(shipping::SaveSlot::QuickSave, summary_city, {}, &error));
    const auto quick_summary = manager.inspect(shipping::SaveSlot::QuickSave);
    CHECK(quick_summary.available);
    CHECK(quick_summary.city_name == "Demo City");
    CHECK(quick_summary.simulation_tick == demo_state.last_tick);
    CHECK(manager.continue_slot() == shipping::SaveSlot::QuickSave);
    { std::ofstream corrupt_quick(manager.slot_path(shipping::SaveSlot::QuickSave),
        std::ios::binary | std::ios::trunc); corrupt_quick << "corrupt"; }
    const auto recovered_quick_summary = manager.inspect(shipping::SaveSlot::QuickSave);
    CHECK(recovered_quick_summary.available && recovered_quick_summary.recovered_backup);
    summary_city.session.rules.city_name = "Autosave Recovery";
    CHECK(manager.save(shipping::SaveSlot::Autosave, summary_city, {}, &error));
    CHECK(manager.inspect(shipping::SaveSlot::Autosave).available);
    CHECK(manager.continue_slot() == shipping::SaveSlot::QuickSave);
    CHECK(manager.save(shipping::SaveSlot::ManualSave, demo_state, {}, &error)); CHECK(manager.has_save(shipping::SaveSlot::ManualSave));
    game::GameSessionPersistentState loaded{}; shipping::SaveLoadReport report{}; CHECK(manager.load(shipping::SaveSlot::ManualSave, loaded, &report));
    CHECK(loaded.rules.mode == game::GameMode::Demo && loaded.demo_state == game::DemoState::Ending); CHECK(report.metadata.save_version == 6U && report.metadata.product_edition == game::ProductEdition::Demo);
    game::GameRules full_rules = loaded.rules; full_rules.mode = game::GameMode::Standard; game::GameSession full{full_rules}; loaded.rules.mode = game::GameMode::Standard; loaded.demo_state = game::DemoState::NotApplicable; CHECK(full.restore_persistent_state(loaded, &error));
    std::ofstream corrupt(manager.slot_path(shipping::SaveSlot::ManualSave), std::ios::binary | std::ios::trunc); corrupt << "corrupt"; corrupt.close(); CHECK(manager.load(shipping::SaveSlot::ManualSave, loaded, &report)); CHECK(report.recovered_backup);
    std::filesystem::remove(manager.slot_path(shipping::SaveSlot::ManualSave), cleanup);
    CHECK(manager.has_save(shipping::SaveSlot::ManualSave));
    CHECK(manager.load(shipping::SaveSlot::ManualSave, loaded, &report));
    CHECK(report.recovered_backup);

    // Product saves are grouped by stable city identity rather than one global
    // quick/manual/autosave slot. A rename changes only the visible label, and
    // each city retains one normal save plus three rotating recovery points.
    const auto legacy_catalog = manager.catalog();
    CHECK(std::any_of(legacy_catalog.begin(), legacy_catalog.end(),
        [](const auto& entry) { return entry.imported_legacy; }));
    auto city_alpha = summary_city;
    city_alpha.session.rules.city_id = "city-alpha";
    city_alpha.session.rules.city_name = "Alpha";
    const auto catalog_revision_before_city_save = manager.catalog_revision();
    CHECK(manager.save_manual(city_alpha, {}, &error));
    CHECK(manager.catalog_revision() != catalog_revision_before_city_save);
    city_alpha.session.rules.city_name = "Alpha Renamed";
    for (std::uint32_t generation = 0U; generation < 4U; ++generation) {
        city_alpha.world.simulation_tick = 100U + generation;
        CHECK(manager.save_autosave(city_alpha, {}, &error));
    }
    auto city_beta = summary_city;
    city_beta.session.rules.city_id = "city-beta";
    city_beta.session.rules.city_name = "Beta";
    CHECK(manager.save_manual(city_beta, {}, &error));
    city_beta.world.simulation_tick += 1U;
    CHECK(manager.save_manual(city_beta, {}, &error));
    const auto catalog_revision_after_city_saves = manager.catalog_revision();
    const auto* cached_catalog_address = &manager.catalog();
    CHECK(&manager.catalog() == cached_catalog_address);
    CHECK(manager.catalog_revision() == catalog_revision_after_city_saves);
    const auto city_catalog = manager.catalog();
    CHECK(std::count_if(city_catalog.begin(), city_catalog.end(), [](const auto& entry) {
        return entry.city_id == "city-alpha" && entry.kind == shipping::CitySaveKind::Manual;
    }) == 1);
    CHECK(std::count_if(city_catalog.begin(), city_catalog.end(), [](const auto& entry) {
        return entry.city_id == "city-alpha" && entry.kind == shipping::CitySaveKind::Autosave;
    }) == 3);
    CHECK(std::count_if(city_catalog.begin(), city_catalog.end(), [](const auto& entry) {
        return entry.city_id == "city-beta" && entry.kind == shipping::CitySaveKind::Manual;
    }) == 1);
    CHECK(std::filesystem::is_regular_file(paths.save_root / "cities" /
        "city-alpha" / "city.mplxsave"));
    const auto alpha_save = std::find_if(city_catalog.begin(), city_catalog.end(),
        [](const auto& entry) {
            return entry.city_id == "city-alpha" &&
                entry.kind == shipping::CitySaveKind::Manual;
        });
    CHECK(alpha_save != city_catalog.end());
    shipping::CitySaveState loaded_alpha{};
    CHECK(manager.load_save(alpha_save->id, loaded_alpha, &report));
    CHECK(loaded_alpha.session.rules.city_id == "city-alpha");
    CHECK(loaded_alpha.session.rules.city_name == "Alpha");
    CHECK(manager.continue_save_id().has_value());
    const auto beta_save = std::find_if(city_catalog.begin(), city_catalog.end(),
        [](const auto& entry) { return entry.city_id == "city-beta"; });
    CHECK(beta_save != city_catalog.end());
    const auto beta_save_id = beta_save->id;
    const auto beta_path = paths.save_root / "cities" / "city-beta" / "city.mplxsave";
    CHECK(std::filesystem::is_regular_file(beta_path));
    CHECK(std::filesystem::is_regular_file(beta_path.string() + ".bak"));
    CHECK(!std::filesystem::exists(beta_path.string() + ".components.session.bak"));
    CHECK(manager.delete_save(beta_save_id, &error));
    CHECK(!std::filesystem::exists(beta_path));
    CHECK(!std::filesystem::exists(beta_path.string() + ".bak"));
    CHECK(!std::filesystem::exists(beta_path.string() + ".meta"));
    CHECK(!std::filesystem::exists(beta_path.parent_path()));
    CHECK(std::none_of(manager.catalog().begin(), manager.catalog().end(),
        [](const auto& entry) { return entry.city_id == "city-beta"; }));
    error.clear();
    CHECK(!manager.delete_save(beta_save_id, &error));
    CHECK(!error.empty());

    // Save catalogs use a compact, signature-bound sidecar. A fresh manager
    // must be able to enumerate a realistic library without restoring any
    // world, while a missing/corrupt sidecar is migrated exactly once.
    auto catalog_paths = paths;
    catalog_paths.user_data_root = root / "catalog-performance";
    catalog_paths.save_root = catalog_paths.user_data_root / "saves";
    catalog_paths.settings_path = catalog_paths.user_data_root / "settings.ini";
    shipping::SaveManager catalog_writer(catalog_paths);
    for (std::uint32_t index = 0U; index < 50U; ++index) {
        auto catalog_city = summary_city;
        catalog_city.session.rules.city_id = std::format("catalog-city-{:02}", index);
        catalog_city.session.rules.city_name = std::format("Catalog City {:02}", index);
        catalog_city.world.simulation_tick = 1000U + index;
        CHECK(catalog_writer.save_manual(catalog_city, {}, &error));
    }
    for (std::uint32_t index = 0U; index < 50U; ++index) {
        const auto save = catalog_paths.save_root / "cities" /
            std::format("catalog-city-{:02}", index) / "city.mplxsave";
        CHECK(std::filesystem::remove(save.string() + ".meta", cleanup));
    }
    shipping::SaveManager legacy_catalog_reader(catalog_paths);
    CHECK(legacy_catalog_reader.catalog().size() == 50U);
    CHECK(legacy_catalog_reader.last_catalog_metrics().full_save_fallbacks == 50U);
    CHECK(legacy_catalog_reader.last_catalog_metrics().metadata_rebuilt == 50U);
    std::cout << "save_catalog_50_legacy_migration_ms=" <<
        legacy_catalog_reader.last_catalog_metrics().elapsed_milliseconds << '\n';

    shipping::SaveManager catalog_reader(catalog_paths);
    const auto fifty_city_catalog = catalog_reader.catalog();
    const auto fifty_city_metrics = catalog_reader.last_catalog_metrics();
    CHECK(fifty_city_catalog.size() == 50U);
    CHECK(fifty_city_metrics.metadata_hits == 50U);
    CHECK(fifty_city_metrics.full_save_fallbacks == 0U);
    std::cout << "save_catalog_50_metadata_ms=" <<
        fifty_city_metrics.elapsed_milliseconds << '\n';

    const auto migration_save = catalog_paths.save_root / "cities" /
        "catalog-city-17" / "city.mplxsave";
    { std::ofstream corrupt_metadata(migration_save.string() + ".meta",
          std::ios::binary | std::ios::trunc);
        corrupt_metadata << "invalid metadata"; }
    shipping::SaveManager migrating_reader(catalog_paths);
    CHECK(migrating_reader.catalog().size() == 50U);
    CHECK(migrating_reader.last_catalog_metrics().full_save_fallbacks == 1U);
    CHECK(migrating_reader.last_catalog_metrics().metadata_rebuilt == 1U);
    shipping::SaveManager migrated_reader(catalog_paths);
    CHECK(migrated_reader.catalog().size() == 50U);
    CHECK(migrated_reader.last_catalog_metrics().metadata_hits == 50U);
    CHECK(migrated_reader.last_catalog_metrics().full_save_fallbacks == 0U);

    CHECK(std::filesystem::is_regular_file(paths.save_root / "cities" /
        "city-alpha" / "autosave_0.mplxsave.meta"));
    CHECK(std::filesystem::is_regular_file(paths.save_root / "cities" /
        "city-alpha" / "autosave_1.mplxsave.meta"));

    // Saving over a corrupt primary must not copy that corruption onto the
    // last known-good backup. A later failure of the replacement must still
    // be recoverable from the original verified generation.
    const auto alpha_path = paths.save_root / "cities" / "city-alpha" /
        "city.mplxsave";
    { std::ofstream corrupt_primary(alpha_path, std::ios::binary | std::ios::trunc);
        corrupt_primary << "corrupt primary before replacement"; }
    city_alpha.session.rules.city_name = "Alpha Replacement";
    city_alpha.world.simulation_tick = 321U;
    CHECK(manager.save_manual(city_alpha, {}, &error));
    { std::ofstream corrupt_replacement(alpha_path, std::ios::binary | std::ios::trunc);
        corrupt_replacement << "corrupt replacement"; }
    shipping::CitySaveState recovered_alpha{};
    CHECK(manager.load_save(alpha_save->id, recovered_alpha, &report));
    CHECK(report.recovered_backup);
    CHECK(recovered_alpha.session.rules.city_name == "Alpha");

    // A process terminated before atomic replacement can leave an incomplete
    // temporary file. Loading must ignore it and retain the verified generation.
    { std::ofstream interrupted_temp(alpha_path.string() + ".tmp",
        std::ios::binary | std::ios::trunc); interrupted_temp << "interrupted write"; }
    recovered_alpha = {};
    CHECK(manager.load_save(alpha_save->id, recovered_alpha, &report));
    CHECK(report.recovered_backup);
    CHECK(recovered_alpha.session.rules.city_name == "Alpha");
    std::filesystem::remove(alpha_path.string() + ".tmp", cleanup);

#ifdef _WIN32
    // An external process holding the destination must turn replacement into
    // a reported failure while preserving the verified backup generation.
    const HANDLE locked_save = CreateFileW(alpha_path.c_str(), GENERIC_READ, 0,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(locked_save != INVALID_HANDLE_VALUE);
    city_alpha.session.rules.city_name = "Locked Replacement";
    error.clear();
    CHECK(!manager.save_manual(city_alpha, {}, &error));
    CHECK(!error.empty());
    CHECK(!std::filesystem::exists(alpha_path.string() + ".tmp"));
    CHECK(CloseHandle(locked_save) != 0);
    recovered_alpha = {};
    CHECK(manager.load_save(alpha_save->id, recovered_alpha, &report));
    CHECK(report.recovered_backup);
    CHECK(recovered_alpha.session.rules.city_name == "Alpha");
#endif

    // A path whose would-be parent is a regular file models an unwritable
    // destination without changing machine ACLs. No staging file may remain.
    const auto blocked_parent = root / "blocked-save-parent";
    { std::ofstream blocker(blocked_parent, std::ios::binary | std::ios::trunc);
        blocker << "not a directory"; }
    const auto blocked_path = blocked_parent / "city.mplxsave";
    error.clear();
    CHECK(!shipping::save_city(blocked_path, city_alpha, {}, &error));
    CHECK(!error.empty());
    CHECK(!std::filesystem::exists(blocked_path.string() + ".tmp"));
    CHECK(!std::filesystem::exists(blocked_path.string() + ".components.session"));
    CHECK(!std::filesystem::exists(blocked_path.string() + ".components.world"));

    shipping::SettingsState settings = shipping::default_settings(); settings.width = 1920U; settings.autosave_interval_seconds = 300U; settings.muted = true;
    CHECK(settings.frame_rate_limit == 60U);
    settings.pan_speed = 1.5F; settings.zoom_speed = 0.75F; settings.edge_scroll = true; settings.performance_overlay = true; settings.vsync = false; settings.fullscreen = true;
    settings.frame_rate_limit = 120U;
    CHECK(shipping::save_settings(paths.settings_path, settings, &error)); shipping::SettingsState restored_settings{}; CHECK(shipping::load_settings(paths.settings_path, restored_settings, &error)); CHECK(restored_settings.width == 1920U && restored_settings.muted && restored_settings.autosave_interval_seconds == 300U);
    restored_settings.autosave_interval_seconds = 0U;
    CHECK(shipping::save_settings(paths.settings_path, restored_settings, &error));
    shipping::SettingsState autosave_disabled_settings{};
    CHECK(shipping::load_settings(paths.settings_path, autosave_disabled_settings, &error));
    CHECK(autosave_disabled_settings.autosave_interval_seconds == 0U);
    CHECK(restored_settings.pan_speed == 1.5F && restored_settings.zoom_speed == 0.75F && restored_settings.edge_scroll && restored_settings.performance_overlay && !restored_settings.vsync && restored_settings.fullscreen);
    CHECK(restored_settings.frame_rate_limit == 120U);
    restored_settings.frame_rate_limit = 29U; CHECK(!restored_settings.valid());
    restored_settings.frame_rate_limit = 241U; CHECK(!restored_settings.valid());
    { std::ofstream broken_settings(paths.settings_path, std::ios::trunc); broken_settings << "muted=not-a-boolean\n"; }
    restored_settings.width = 1920U; CHECK(!shipping::load_settings(paths.settings_path, restored_settings, &error));
    CHECK(restored_settings.width == shipping::default_settings().width && !restored_settings.muted);
    const auto main_items = ui::menu_items(ui::MenuMode::Main, true); CHECK(main_items.size() == 6U && main_items.front().label == "Continue");
    const auto pause_items = ui::menu_items(ui::MenuMode::Pause, true); CHECK(pause_items.size() == 6U && pause_items[1].label == "Save");
    const auto demo_items = ui::menu_items(ui::MenuMode::DemoEnding); CHECK(demo_items.size() == 2U && ui::menu_action_allowed(ui::MenuMode::DemoEnding, ui::MenuAction::ContinueToFull));
    ui::PlayerUiState menu_state{}; menu_state.screen = ui::UiScreen::MainMenu;
    const auto menu_layout = ui::build_player_ui_layout(1920U, 1080U, menu_state); CHECK(menu_layout.valid(1920U, 1080U));
    ui::PlayerUiPresentation menu_presentation{}; menu_presentation.build_version = "1.0.0"; menu_presentation.product_label = "METROPLEX";
    CHECK(!ui::build_player_ui_mesh(1920U, 1080U, menu_state, menu_presentation).vertices.empty());
    menu_state.screen = ui::UiScreen::NewGameSetup;
    const auto setup_layout = ui::build_player_ui_layout(1920U, 1080U, menu_state);
    CHECK(setup_layout.valid(1920U, 1080U));
    CHECK(std::count_if(setup_layout.controls.begin(), setup_layout.controls.end(), [](const auto& control) {
        return static_cast<std::uint8_t>(control.id) >= static_cast<std::uint8_t>(ui::UiControlId::NewGameTerrainPrev);
    }) == 7U);
    CHECK(!ui::build_player_ui_mesh(1920U, 1080U, menu_state, menu_presentation).vertices.empty());

    // The settings reset path removes the complete city library and every
    // legacy recovery companion, but never the user's settings file.
    const auto invalid_city_directory = paths.save_root / "cities" / "broken-city";
    std::filesystem::create_directories(invalid_city_directory, cleanup);
    { std::ofstream corrupt_city(invalid_city_directory / "unreadable.data");
      corrupt_city << "not-a-save"; }
    const auto orphan_companion = std::filesystem::path{
        manager.slot_path(shipping::SaveSlot::QuickSave).string() +
        ".components.session.bak"};
    { std::ofstream orphan(orphan_companion); orphan << "orphan"; }
    auto unsafe_reset_paths = paths;
    unsafe_reset_paths.save_root = unsafe_reset_paths.user_data_root;
    shipping::SaveManager unsafe_reset_manager(unsafe_reset_paths);
    error.clear();
    CHECK(!unsafe_reset_manager.delete_all_saves(&error));
    CHECK(!error.empty());
    CHECK(std::filesystem::is_regular_file(orphan_companion));
    error.clear();
    CHECK(manager.delete_all_saves(&error));
    CHECK(std::filesystem::is_regular_file(paths.settings_path));
    CHECK(!std::filesystem::exists(paths.save_root / "cities"));
    CHECK(!std::filesystem::exists(manager.slot_path(shipping::SaveSlot::ManualSave)));
    CHECK(!std::filesystem::exists(manager.slot_path(shipping::SaveSlot::QuickSave)));
    CHECK(!std::filesystem::exists(manager.slot_path(shipping::SaveSlot::Autosave)));
    CHECK(!std::filesystem::exists(orphan_companion));
    CHECK(manager.catalog().empty());
    CHECK(!manager.continue_save_id().has_value());
    error.clear();
    CHECK(manager.delete_all_saves(&error));
    CHECK(error.empty());

    CHECK(shipping::is_portable_asset_reference("textures/buildings/textures.manifest")); CHECK(!shipping::is_portable_asset_reference("C:/developer/assets/file"));
    std::filesystem::remove_all(root, cleanup);
}

int main() {
    math_tests();
    windows_pointer_injection_tests();
    representative_road_activity_tests();
    utility_tests();
    asset_tests();
    ui_icon_system_tests();
    job_tests();
    chunk_world_tests();
    chunk_index_tests();
    camera_projection_tests();
    terrain_tests();
    terrain_material_tests();
    metro_view_tests();
    infrastructure_alignment_tests();
    terrain_edit_tests();
    population_fidelity_tests();
    population_lod_tests();
    transition_stress_tests();
    economy_tests();
    mobility_demand_tests();
    transport_demand_tests();
    goods_flow_tests();
    municipal_finance_tests();
    city_management_beta_scenario_tests();
    network_assignment_tests();
    corridor_phase_one_compatibility_tests();
    corridor_phase_two_runtime_tests();
    corridor_phase_three_segment_mesh_tests();
    corridor_phase_three_junction_mesh_tests();
    corridor_phase_three_save_v2_tests();
    corridor_phase_four_road_builder_tests();
    road_network_source_tests();
    road_editing_tests();
    road_render_and_interactive_edit_tests();
    road_earthwork_render_tests();
    construction_ux_regression_tests();
    world_visual_correctness_contract_tests();
    road_visual_snapshot_tests();
    player_ui_command_tests();
    production_ui_foundation_tests();
    typography_foundation_tests();
    data_visualization_tests();
    production_inspection_tests();
    management_ui_tests();
    notification_center_tests();
    advisor_news_tests();
    production_ui_long_run_tests();
    congestion_assignment_tests();
    hydrology_and_water_tests();
    power_utility_tests();
    infrastructure_feedback_tests();
    migration_feedback_tests();
    residential_housing_tests();
    residential_visual_projection_tests();
    static_instance_tests();
    generalized_land_use_tests();
    zoning_tests();
    land_value_tests();
    civic_service_tests();
    building_development_tests();
    persistence_tests();
    rail_tests();
    game_session_tests();
    tutorial_system_tests();
    visual_audio_tests();
    audio_event_foundation_tests();
    shipping_demo_save_tests();
    if (failures == 0) std::cout << "metroplex_tests: all checks passed\n";
    else std::cout << "metroplex_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
