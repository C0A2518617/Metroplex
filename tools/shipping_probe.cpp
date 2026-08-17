#include "engine/game/game_session_save.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/settings.h"
#include "engine/corridor/corridor_save.h"
#include "engine/graphics/road_render.h"
#include "engine/persistence/world_save.h"
#include "engine/transport/road_network_source.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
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
    if (argc < 3) { std::cerr << "usage: metroplex_shipping_probe create-demo|validate|create-corridor|validate-corridor <path>\n"; return 2; }
    const std::string command = argv[1]; const std::filesystem::path path = argv[2];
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
    return 2;
}
