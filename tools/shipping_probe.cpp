#include "engine/game/game_session_save.h"
#include "engine/assets/growable_buildings.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/city_save.h"
#include "engine/shipping/settings.h"
#include "engine/corridor/corridor_save.h"
#include "engine/corridor/road_builder.h"
#include "engine/graphics/road_render.h"
#include "engine/persistence/world_save.h"
#include "engine/transport/road_network_source.h"
#include "engine/transport/road_editing.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

metroplex::corridor::CorridorDefinition probe_corridor(std::uint32_t revision) {
    using namespace metroplex::corridor;
    constexpr std::uint32_t vehicles = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    CorridorDefinition definition{};
    definition.asset_id = {0x465245534850524FULL, 0x4345535341564532ULL};
    definition.revision = revision;
    definition.name = revision == 1U ? "Fresh Process Road rev1" : "Fresh Process Road rev2";
    definition.centerline_offset_from_left = revision == 1U ? 5.1 : 5.8;
    definition.simulation_rules.free_flow_cost = revision == 1U ? 1.2 : 0.9;
    definition.elements = {
        {1U, CorridorElementType::Sidewalk, revision == 1U ? 2.0 : 2.7,
            CorridorDirection::Bidirectional, mode_mask(CorridorMode::Pedestrian),
            CorridorSurface::Paving, true, true, 5.0, 0.0},
        {2U, CorridorElementType::VehicleLane, 3.1, CorridorDirection::Backward,
            vehicles, CorridorSurface::Asphalt, false, false, 40.0, revision == 1U ? 130.0 : 170.0},
        {3U, CorridorElementType::VehicleLane, revision == 1U ? 3.0 : 3.4,
            CorridorDirection::Forward, vehicles, CorridorSurface::Asphalt,
            false, false, 45.0, revision == 1U ? 120.0 : 160.0},
        {4U, CorridorElementType::Sidewalk, 1.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0}};
    return definition;
}

metroplex::transport::RoadNetworkSource probe_roads() {
    using namespace metroplex::transport;
    RoadNetworkSource roads;
    if (!roads.add_node({1U, {0.0, 0.0}, {}}) || !roads.add_node({2U, {25.0, 0.0}, {}}) ||
        !roads.add_node({3U, {50.0, 8.0}, {}})) throw std::runtime_error("could not add probe road nodes");
    RoadSourceSegment first{}; first.id = 1U; first.from_node = 1U; first.to_node = 2U;
    RoadSourceSegment second{}; second.id = 2U; second.from_node = 2U; second.to_node = 3U;
    if (!roads.add_segment(first) || !roads.add_segment(second)) throw std::runtime_error("could not add probe road segments");
    return roads;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: metroplex_shipping_probe create-demo|validate|inspect-city|create-corridor|validate-corridor|create-road-builder|validate-road-builder <path>\n"; return 2; }
    const std::string command = argv[1]; const std::filesystem::path path = argv[2];
    if (command == "inspect-city") {
        metroplex::shipping::CitySaveState city{};
        metroplex::game::SaveMetadata metadata{};
        std::string error;
        if (!metroplex::shipping::load_city(path, city, &error, &metadata)) {
            std::cerr << error << '\n';
            return 1;
        }
        const auto population = std::accumulate(city.world.world.chunks.begin(),
            city.world.world.chunks.end(), std::uint64_t{0}, [](std::uint64_t total,
                const metroplex::world::ChunkPersistentState& chunk) {
                return total + chunk.aggregate.population;
            });
        metroplex::transport::RoadNetworkSource roads;
        metroplex::assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins();
        metroplex::building::ParcelBuildingSystem buildings(
            city.world.world.chunks.size(), city.world.parcel_buildings.config);
        buildings.set_growable_asset_catalog(&catalog);
        std::string restore_error;
        std::vector<metroplex::transport::RoadSegmentId> road_building_conflicts;
        std::vector<std::string> conflict_examples;
        if (roads.restore_persistent_state(city.world.roads, &restore_error) &&
            buildings.restore_persistent_state(city.world.parcel_buildings, &restore_error)) {
            for (const auto& segment : roads.segments()) {
                const auto* from = roads.find_node(segment.from_node);
                const auto* to = roads.find_node(segment.to_node);
                if (from == nullptr || to == nullptr) continue;
                const auto centerline = metroplex::transport::segment_centerline(
                    segment, from->position, to->position);
                std::vector<std::array<double, 2U>> points;
                points.reserve(centerline.size());
                for (const auto& point : centerline) points.push_back({point.x, point.y});
                const auto half_width = std::max(0.0,
                    metroplex::transport::road_corridor_type(
                        segment.profile).total_width * 0.5 - 0.25);
                const bool conflicts = std::any_of(buildings.buildings().begin(),
                    buildings.buildings().end(), [&](const metroplex::building::BuildingEntity& building) {
                        if (building.lifecycle == metroplex::building::BuildingLifecycleState::Demolished)
                            return false;
                        const auto* parcel = buildings.find(building.parcel);
                        if (parcel == nullptr) return false;
                        auto occupied = parcel->footprint;
                        const auto* binding = buildings.asset_binding(building.id);
                        const auto* document = binding != nullptr ?
                            catalog.resolve(binding->revision) : nullptr;
                        if (binding != nullptr && document != nullptr) {
                            occupied = metroplex::building::fitted_building_occupancy_footprint(
                                parcel->footprint, document->growable.footprint_width,
                                document->growable.footprint_depth, binding->scale);
                        }
                        const bool overlaps = metroplex::building::parcel_footprint_intersects_polyline(
                            occupied, points, half_width);
                        if (overlaps && conflict_examples.size() < 12U) {
                            std::ostringstream example;
                            example << "road=" << segment.id << " (" << from->position.x << ','
                                << from->position.y << ")->(" << to->position.x << ','
                                << to->position.y << ") hw=" << half_width << " building="
                                << building.id << " center=(" << occupied.center_x << ','
                                << occupied.center_z << ") size=(" << occupied.width << ','
                                << occupied.depth << ") rotation=" << occupied.rotation;
                            conflict_examples.push_back(example.str());
                        }
                        return overlaps;
                    });
                if (conflicts)
                    road_building_conflicts.push_back(segment.id);
            }
        }
        std::cout << "city=\"" << city.session.rules.city_name << "\""
            << " build=" << metadata.build_version
            << " tick=" << city.world.simulation_tick
            << " calendar=" << city.session.calendar.year << '/'
            << static_cast<unsigned int>(city.session.calendar.month)
            << " population=" << population
            << " roads=" << city.world.roads.segments.size()
            << " zoning=" << city.world.zoning.designations.size()
            << " parcels=" << city.world.parcel_buildings.parcels.size()
            << " buildings=" << city.world.parcel_buildings.buildings.size()
            << " road_building_conflicts=" << road_building_conflicts.size()
            << " cash=" << city.world.municipal_finance.cash_balance
            << " hash=" << metroplex::persistence::authoritative_state_hash(city.world)
            << '\n';
        if (!road_building_conflicts.empty()) {
            std::cout << "conflicting_road_ids=";
            for (std::size_t index = 0U; index < road_building_conflicts.size(); ++index) {
                if (index != 0U) std::cout << ',';
                std::cout << road_building_conflicts[index];
            }
            std::cout << '\n';
        }
        for (const auto& example : conflict_examples)
            std::cout << "conflict_example " << example << '\n';
        return 0;
    }
    if (command == "create-demo") {
        metroplex::game::GameRules rules{}; rules.mode = metroplex::game::GameMode::Demo; rules.maximum_elapsed_ticks = 8U; rules.city_name = "Probe Demo";
        metroplex::game::GameSession session(rules); session.start_new_game(); metroplex::game::ProgressMetrics metrics{}; metrics.population = 100U; metrics.cash = 10'000.0; session.tick(8U, metrics);
        metroplex::game::SaveMetadata metadata{}; metadata.build_version = "1.0.0";
        std::string error; if (!metroplex::game::save_game_session(path, session.capture_persistent_state(), &error, metadata)) { std::cerr << error << '\n'; return 1; }
        return 0;
    }
    if (command == "validate") {
        metroplex::game::GameSessionPersistentState state{}; metroplex::game::SaveMetadata metadata{}; std::string error;
        if (!metroplex::game::load_game_session(path, state, &error, &metadata)) { std::cerr << error << '\n'; return 1; }
        std::cout << "validated build=" << metadata.build_version << " mode=" << static_cast<int>(state.rules.mode) << " tick=" << state.calendar.elapsed_ticks << '\n';
        return 0;
    }
    if (command == "create-corridor") {
        try {
            auto roads = probe_roads();
            metroplex::corridor::CorridorRuntimeState runtime;
            std::string runtime_error;
            if (!runtime.restore({}, roads, {}, &runtime_error) ||
                !runtime.bind_segment(roads, 1U, probe_corridor(1U), &runtime_error) ||
                !runtime.bind_segment(roads, 2U, probe_corridor(2U), &runtime_error)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            metroplex::persistence::WorldSaveState state{};
            state.roads = roads.capture_persistent_state();
            state.corridors = runtime.capture(roads);
            metroplex::persistence::SaveError save_error;
            if (!metroplex::persistence::save_world(path, state, nullptr, &save_error)) {
                std::cerr << save_error.message << '\n'; return 1;
            }
            return 0;
        } catch (const std::exception& exception) {
            std::cerr << exception.what() << '\n'; return 1;
        }
    }
    if (command == "validate-corridor") {
        metroplex::persistence::WorldSaveState state{};
        metroplex::persistence::SaveError load_error;
        if (!metroplex::persistence::load_world(path, state, nullptr, &load_error)) {
            std::cerr << load_error.message << '\n'; return 1;
        }
        metroplex::transport::RoadNetworkSource roads;
        std::string runtime_error;
        if (!roads.restore_persistent_state(state.roads, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        metroplex::corridor::CorridorRuntimeState runtime;
        if (!runtime.restore(state.corridors, roads, {}, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        const auto* first = runtime.registry().find_runtime(probe_corridor(1U).asset_id, 1U);
        const auto* second = runtime.registry().find_runtime(probe_corridor(2U).asset_id, 2U);
        if (first == nullptr || second == nullptr ||
            first->content_hash != metroplex::corridor::compile_corridor_definition(probe_corridor(1U)).runtime.content_hash ||
            second->content_hash != metroplex::corridor::compile_corridor_definition(probe_corridor(2U)).runtime.content_hash) {
            std::cerr << "corridor revisions did not survive fresh-process load\n"; return 1;
        }
        const auto network = metroplex::transport::RoadNetwork::compile_with_corridors(roads, runtime.bindings());
        if (network.edges().size() != 4U || network.edges()[0].corridor_content_hash != first->content_hash ||
            network.edges()[2].corridor_content_hash != second->content_hash) {
            std::cerr << "corridor CSR aggregation changed after fresh-process load\n"; return 1;
        }
        for (const auto& segment : roads.segments()) {
            const auto found = std::find_if(runtime.bindings().begin(), runtime.bindings().end(),
                [&segment](const auto& binding) { return binding.segment_id == segment.id; });
            if (found == runtime.bindings().end()) {
                std::cerr << "corridor render binding is missing after fresh-process load\n"; return 1;
            }
            const auto actual = metroplex::graphics::build_road_segment_mesh(
                roads, segment, nullptr, nullptr, found->runtime, metroplex::graphics::CorridorRenderLod::Near);
            const auto expected_runtime = metroplex::corridor::compile_corridor_definition(
                probe_corridor(segment.id == 1U ? 1U : 2U));
            const auto expected = metroplex::graphics::build_road_segment_mesh(
                roads, segment, nullptr, nullptr, &expected_runtime.runtime, metroplex::graphics::CorridorRenderLod::Near);
            if (actual.vertices.size() != expected.vertices.size() || actual.indices != expected.indices ||
                actual.structural_values != expected.structural_values) {
                std::cerr << "corridor mesh topology changed after fresh-process load\n"; return 1;
            }
        }
        std::cout << "validated corridor save v2 rev1=" << first->content_hash <<
            " rev2=" << second->content_hash << '\n';
        return 0;
    }
    if (command == "create-road-builder") {
        using namespace metroplex;
        try {
            transport::RoadNetworkSource roads;
            if (!transport::place_straight_road(roads, {0.0, 0.0}, {40.0, 0.0}).success) {
                std::cerr << "could not create road builder fixture\n"; return 1;
            }
            corridor::CorridorRuntimeState runtime;
            corridor::RoadBuilderEditor editor;
            std::string runtime_error;
            if (!runtime.restore({}, roads, {}, &runtime_error) ||
                !editor.begin_from_preset(corridor::BuiltInCorridorPreset::LocalStreet, &runtime_error) ||
                !editor.set_name("Fresh Process Four Lane") ||
                !editor.select_element(1U) || !editor.set_width(3.0) ||
                !editor.select_element(2U) || !editor.duplicate_element() ||
                !editor.select_element(3U) || !editor.duplicate_element() ||
                !editor.select_element(3U) || !editor.add_element(corridor::CorridorElementType::Median) ||
                !editor.move_element(-1) || !editor.select_element(4U) || !editor.set_width(1.5)) {
                std::cerr << (runtime_error.empty() ? "could not author road builder asset" : runtime_error) << '\n'; return 1;
            }
            corridor::CorridorAssetReference revision_one{};
            if (!editor.save(runtime, roads, &revision_one, &runtime_error) ||
                !editor.select_element(1U) || !editor.set_width(2.8)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            corridor::CorridorAssetReference revision_two{};
            if (!editor.save(runtime, roads, &revision_two, &runtime_error)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            const auto* selected = runtime.registry().find_runtime(revision_two.asset_id, revision_two.revision);
            if (selected == nullptr) { std::cerr << "road builder runtime is missing\n"; return 1; }
            transport::RoadPlacementRequest request{};
            request.points = {{20.0, -18.0}, {20.0, 18.0}};
            request.curve = transport::RoadCubicBezier{{20.0, -18.0}, {14.0, -6.0}, {26.0, 6.0}, {20.0, 18.0}};
            request.profile = transport::RoadProfile::Arterial;
            request.capacity = selected->nominal_direction_capacity;
            request.free_flow_cost = selected->free_flow_cost;
            const auto edit = transport::place_road(roads, request);
            if (!edit.success || !runtime.apply_road_edit(roads, edit, revision_two, &runtime_error)) {
                std::cerr << (runtime_error.empty() ? edit.error : runtime_error) << '\n'; return 1;
            }
            persistence::WorldSaveState state{};
            state.roads = roads.capture_persistent_state();
            state.corridors = runtime.capture(roads);
            persistence::SaveError save_error;
            if (!persistence::save_world(path, state, nullptr, &save_error)) {
                std::cerr << save_error.message << '\n'; return 1;
            }
            return 0;
        } catch (const std::exception& exception) {
            std::cerr << exception.what() << '\n'; return 1;
        }
    }
    if (command == "validate-road-builder") {
        using namespace metroplex;
        persistence::WorldSaveState state{};
        persistence::SaveError load_error;
        if (!persistence::load_world(path, state, nullptr, &load_error)) {
            std::cerr << load_error.message << '\n'; return 1;
        }
        transport::RoadNetworkSource roads;
        corridor::CorridorRuntimeState runtime;
        std::string runtime_error;
        if (!roads.restore_persistent_state(state.roads, &runtime_error) ||
            !runtime.restore(state.corridors, roads, {}, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        const corridor::CorridorAssetId asset{corridor::user_corridor_asset_namespace, 1U};
        const auto* revision_one = runtime.registry().find_runtime(asset, 1U);
        const auto* revision_two = runtime.registry().find_runtime(asset, 2U);
        if (revision_one == nullptr || revision_two == nullptr ||
            revision_one->content_hash == revision_two->content_hash ||
            revision_two->left_extent == revision_two->right_extent) {
            std::cerr << "road builder revisions or asymmetric section did not survive restart\n"; return 1;
        }
        const auto custom_bindings = std::count_if(runtime.references().begin(), runtime.references().end(),
            [asset](const auto& binding) { return binding.corridor.asset_id == asset && binding.corridor.revision == 2U; });
        if (custom_bindings < 2U) {
            std::cerr << "road builder placement bindings did not survive restart\n"; return 1;
        }
        const auto network = transport::RoadNetwork::compile_with_corridors(roads, runtime.bindings());
        if (!std::any_of(network.edges().begin(), network.edges().end(), [revision_two](const auto& edge) {
            return edge.corridor_content_hash == revision_two->content_hash;
        })) {
            std::cerr << "road builder CSR did not survive restart\n"; return 1;
        }
        graphics::RoadRenderPageCache render_cache(32.0);
        render_cache.set_corridor_bindings(runtime.bindings());
        render_cache.mark_all_dirty(roads);
        const auto rendered = render_cache.rebuild_geometry(roads);
        if (rendered.junctions == 0U) {
            std::cerr << "road builder junction mesh did not survive restart\n"; return 1;
        }
        std::cout << "validated road builder rev1=" << revision_one->content_hash <<
            " rev2=" << revision_two->content_hash << " custom_segments=" << custom_bindings << '\n';
        return 0;
    }
    return 2;
}
