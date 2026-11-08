#include "engine/game/simulation_clock.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_physical_contracts.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/train_builder.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "rail vehicle runtime check failed: " << #expression << '\n'; return 1; \
} } while (false)

using metroplex::rail::RailEdgeId;
using metroplex::rail::RailNetwork;
using metroplex::rail::RailOperatingState;
using metroplex::rail::RailServiceId;
using metroplex::rail::RailServiceStop;
using metroplex::rail::RailServiceType;
using metroplex::rail::RailVehicleBindStatus;
using metroplex::rail::RailVehicleMotionSpec;
using metroplex::rail::RailVehicleRuntime;
using metroplex::rail::RailVehicleRuntimeConfig;
using metroplex::rail::RailVehicleStatus;
using metroplex::terrain::TerrainHeightfield;

struct LinearNetwork {
    RailNetwork network;
    RailServiceId service = 0U;
    RailEdgeId first_edge = 0U;
    RailEdgeId second_edge = 0U;
    metroplex::rail::RailStationId first_station = 0U;
    metroplex::rail::RailStationId middle_station = 0U;
    metroplex::rail::RailStationId last_station = 0U;
};

TerrainHeightfield make_flat_terrain() {
    metroplex::terrain::TerrainConfig config{};
    config.fixture = metroplex::terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    TerrainHeightfield terrain(config);
    (void)terrain.update_residency(100.0, 30.0, 8U);
    return terrain;
}

LinearNetwork make_linear_network(const TerrainHeightfield& terrain, bool reverse_first = false,
    bool short_middle = false) {
    LinearNetwork result{};
    const auto first = reverse_first ? result.network.build_track({100.0, 0.0, 0.0, 0.0}, terrain) :
        result.network.build_track({0.0, 0.0, 100.0, 0.0}, terrain);
    const auto second = result.network.build_track({100.0, 0.0, 200.0, 0.0}, terrain);
    if (!first.success() || !second.success()) return result;
    result.first_edge = first.edge;
    result.second_edge = second.edge;
    result.first_station = result.network.add_station(0.0, 0.0, "A", terrain);
    result.middle_station = result.network.add_station(100.0, 0.0, "B", terrain, 2U,
        metroplex::rail::RailElevationMode::Surface, {}, short_middle ?
        metroplex::rail::RailStationLayout::LocalThreeCar :
        metroplex::rail::RailStationLayout::LegacyCompact);
    result.last_station = result.network.add_station(200.0, 0.0, "C", terrain);
    const std::vector<metroplex::rail::RailStationId> stops{
        result.first_station, result.middle_station, result.last_station};
    const std::vector<RailEdgeId> route{result.first_edge, result.second_edge};
    result.service = result.network.create_service("Local", RailServiceType::Local, stops, route);
    const auto depot = result.network.add_depot(0.0, 0.0, terrain, 8U);
    if (result.service != 0U && depot != 0U && result.network.assign_depot(result.service, depot) &&
        result.network.assign_trainsets(result.service, 2U)) {
        (void)result.network.set_service_state(result.service, RailOperatingState::Active);
    }
    return result;
}

LinearNetwork make_long_linear_network(const TerrainHeightfield& terrain) {
    LinearNetwork result{};
    std::vector<RailEdgeId> route;
    route.reserve(6U);
    for (std::uint32_t index = 0U; index < 6U; ++index) {
        const double from = static_cast<double>(index) * 50.0;
        const double to = from + 50.0;
        const auto built = result.network.build_track({from, 20.0, to, 20.0}, terrain);
        if (!built.success()) return result;
        route.push_back(built.edge);
    }
    result.first_edge = route.front();
    result.second_edge = route[1U];
    result.first_station = result.network.add_station(0.0, 20.0, "Long A", terrain);
    result.middle_station = result.network.add_station(150.0, 20.0, "Long B", terrain);
    result.last_station = result.network.add_station(300.0, 20.0, "Long C", terrain);
    const std::vector<metroplex::rail::RailStationId> stops{
        result.first_station, result.middle_station, result.last_station};
    result.service = result.network.create_service("Block local", RailServiceType::Local,
        stops, route);
    const auto depot = result.network.add_depot(0.0, 20.0, terrain, 8U);
    if (result.service != 0U && depot != 0U && result.network.assign_depot(result.service, depot) &&
        result.network.assign_trainsets(result.service, 6U)) {
        (void)result.network.set_service_state(result.service, RailOperatingState::Active);
    }
    return result;
}

RailVehicleRuntimeConfig runtime_config() {
    RailVehicleRuntimeConfig config{};
    config.fixed_tick_seconds = 0.25;
    config.station_dwell_seconds = 0.5;
    config.maximum_route_edges = 32U;
    config.maximum_trainsets_per_service = 8U;
    config.maximum_segment_transitions_per_tick = 64U;
    return config;
}

RailVehicleMotionSpec motion_spec() {
    return {195.1, 120.0, 3.0, 5.0};
}

bool nearly_equal(double first, double second, double epsilon = 1.0e-6) {
    return std::abs(first - second) <= epsilon;
}

} // namespace

int main() {
    CHECK(nearly_equal(RailVehicleRuntimeConfig{}.fixed_tick_seconds, 0.05));
    {
        using metroplex::rail::RailVisualPosition;
        using metroplex::rail::rail_visual_interpolation_offset;
        const RailVisualPosition previous{0U, 10U, 40.0, true, true};
        const RailVisualPosition current{0U, 10U, 44.0, true, true};
        CHECK(nearly_equal(current.route_metres + rail_visual_interpolation_offset(previous, current, 10U, 0.0, 10.0), 40.0));
        CHECK(nearly_equal(current.route_metres + rail_visual_interpolation_offset(previous, current, 10U, 0.5, 10.0), 42.0));
        CHECK(nearly_equal(current.route_metres + rail_visual_interpolation_offset(previous, current, 10U, 1.0, 10.0), 44.0));
        // Edge A ends at route metre 100; halfway remains on A, not B.
        const RailVisualPosition before_junction{0U, 10U, 98.0, true, true};
        const RailVisualPosition after_junction{1U, 20U, 101.0, true, true};
        CHECK(nearly_equal(after_junction.route_metres + rail_visual_interpolation_offset(
            before_junction, after_junction, 10U, 0.5, 10.0), 99.5));
        // The current route no longer contains the previous edge at its index.
        CHECK(nearly_equal(rail_visual_interpolation_offset(before_junction, after_junction, 30U, 0.5, 10.0), 0.0));
        CHECK(nearly_equal(rail_visual_interpolation_offset(before_junction, after_junction, 10U, 0.5, 2.0), 0.0));
    }
    {
        using metroplex::game::TrainRenderInterpolation;
        using metroplex::game::train_render_interpolation;
        using metroplex::rail::RailVisualPosition;
        using metroplex::rail::rail_visual_interpolation_offset;
        const RailVisualPosition previous{0U, 10U, 40.0, true, true};
        const RailVisualPosition current{0U, 10U, 44.0, true, true};
        const auto position = [&](double alpha) {
            return current.route_metres + rail_visual_interpolation_offset(
                previous, current, 10U, alpha, 10.0);
        };
        TrainRenderInterpolation state{0.4, 1.0, false};
        const double before_pause = position(state.alpha);
        state = train_render_interpolation(state, false, false, 0.0);
        CHECK(nearly_equal(position(state.alpha), before_pause));
        state = train_render_interpolation(state, true, false, 0.0);
        CHECK(nearly_equal(position(state.alpha), before_pause));
        double last = before_pause;
        for (const double fraction : {0.25, 0.5, 0.75, 1.0}) {
            state = train_render_interpolation(state, true, false, fraction);
            const double next = position(state.alpha);
            CHECK(next >= last);
            last = next;
        }
        CHECK(nearly_equal(last, current.route_metres));
        state = train_render_interpolation(state, true, true, 0.0);
        const RailVisualPosition next{0U, 10U, 48.0, true, true};
        CHECK(nearly_equal(next.route_metres + rail_visual_interpolation_offset(
            current, next, 10U, state.alpha, 10.0), last));
        // Pausing again partway through the first interval retains that point.
        state = train_render_interpolation({0.4, 1.0, false}, false, false, 0.0);
        state = train_render_interpolation(state, true, false, 0.5);
        state = train_render_interpolation(state, false, false, 0.0);
        CHECK(nearly_equal(state.alpha, 0.7));
        state = train_render_interpolation(state, true, false, 0.5);
        CHECK(nearly_equal(state.alpha, 0.85));
    }
    auto terrain = make_flat_terrain();
    auto linear = make_linear_network(terrain);
    CHECK(linear.service != 0U);
    {
        auto labels = make_linear_network(terrain);
        CHECK(labels.network.set_line_name(labels.service, "Coastal Line"));
        CHECK(labels.network.set_service_display_name(labels.service, "Airport Rapid"));
        CHECK(labels.network.services().front().name == "Coastal Line");
        CHECK(labels.network.services().front().display_name == "Airport Rapid");
    }

    // A rapid passes a short platform: only scheduled stops constrain formation length.
    {
        auto passing = make_linear_network(terrain, false, true);
        CHECK(passing.service != 0U);
        CHECK(passing.network.assign_trainsets(passing.service, 1U));
        auto motion = motion_spec();
        motion.train_length_metres = 70.0;
        CHECK(passing.network.set_service_formation(passing.service, motion, 320U));
        CHECK(passing.network.service_opening_status(passing.service).status ==
            metroplex::rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
        RailVehicleRuntime local(runtime_config());
        CHECK(local.bind_service(passing.network, passing.service, motion).status ==
            RailVehicleBindStatus::PlatformTooShortForFormation);
        const std::array<std::uint8_t, 3U> pattern{1U, 0U, 1U};
        CHECK(passing.network.set_service_pattern(passing.service, pattern));
        CHECK(passing.network.service_opening_status(passing.service).ready());
        CHECK(passing.network.set_service_state(passing.service, RailOperatingState::Active));
        RailVehicleRuntime rapid(runtime_config());
        CHECK(rapid.bind_service(passing.network, passing.service, motion).success());
        bool reached_last = false;
        for (unsigned tick = 0U; tick < 1000U; ++tick) {
            CHECK(rapid.tick(passing.network).invalid_vehicles == 0U);
            const auto& pose = rapid.poses().front();
            CHECK(pose.valid);
            CHECK(!pose.dwelling || pose.station_id != passing.middle_station);
            CHECK(rapid.station_timeline(passing.network, 0U).size() == 2U);
            if (pose.dwelling && pose.station_id == passing.last_station) {
                reached_last = true;
                break;
            }
        }
        CHECK(reached_last);
        const std::array<std::uint8_t, 3U> all_stops{1U, 1U, 1U};
        CHECK(passing.network.set_service_pattern(passing.service, all_stops));
        CHECK(passing.network.service_opening_status(passing.service).status ==
            metroplex::rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
        RailVehicleRuntime stopping(runtime_config());
        CHECK(stopping.bind_service(passing.network, passing.service, motion).status ==
            RailVehicleBindStatus::PlatformTooShortForFormation);
    }

    RailVehicleRuntime runtime(runtime_config());
    const auto bound = runtime.bind_service(linear.network, linear.service, motion_spec());
    CHECK(bound.success() && bound.trainsets == 2U);
    CHECK(runtime.bound_service_count() == 1U && runtime.states().size() == 2U &&
        runtime.poses().size() == 2U);
    CHECK(runtime.states().front().status == RailVehicleStatus::Dwelling);
    CHECK(nearly_equal(runtime.visual_route_metres(0),0));
    CHECK(nearly_equal(runtime.visual_route_metres(runtime.states().size()),0));
    CHECK(nearly_equal(runtime.visual_dwell_seconds(linear.network,runtime.states().size()),
        runtime.config().station_dwell_seconds));
    CHECK(runtime.poses().front().valid && runtime.poses().front().dwelling &&
        runtime.poses().front().station_id == linear.first_station);
    {
        const auto pose=runtime.poses().front();
        auto state=runtime.states().front();
        for(const double duration : {0.1, 1.25, 1.5, 2.0, 3.0, 3.65}) {
            const double available=std::max(0.0,duration-1.25);
            const double peak_time=std::min(1.2,available*2.0/3.0);
            double previous=1.0;
            for(int i=0;i<=100;++i) {
                const double elapsed=peak_time+(duration-peak_time)*i/100.0;
                state.dwell_remaining_seconds=duration-elapsed;
                const auto opening=metroplex::rail::rail_door_state(linear.network,state,pose,duration).opening;
                CHECK(opening>=0.0 && opening<=1.0 && opening<=previous+1.e-9);
                if(state.dwell_remaining_seconds<=1.25) CHECK(nearly_equal(opening,0.0));
                previous=opening;
            }
        }
    }
    {
        const auto ordinary_mesh = metroplex::graphics::build_rail_service_train_visuals(linear.network, runtime);
        const auto selected_mesh = metroplex::graphics::build_rail_service_train_visuals(linear.network, runtime,
            nullptr, nullptr, 0U, 0U, ~0U, 1.0, linear.service, 0U);
        CHECK(selected_mesh.vertices.size() == ordinary_mesh.vertices.size() + 3U * 288U);
        CHECK(selected_mesh.indices.size() == ordinary_mesh.indices.size() + 3U * 432U);
        const auto hidden_mesh = metroplex::graphics::build_rail_service_train_visuals(linear.network, runtime,
            nullptr, nullptr, 0U, linear.service, 0U, 1.0);
        const auto selected_hidden_mesh = metroplex::graphics::build_rail_service_train_visuals(linear.network, runtime,
            nullptr, nullptr, 0U, linear.service, 0U, 1.0, linear.service, 0U);
        CHECK(selected_hidden_mesh.vertices.size() == hidden_mesh.vertices.size());
    }

    const auto initial_timeline = runtime.station_timeline(linear.network, 0U);
    CHECK(initial_timeline.size() == 3U);
    CHECK(initial_timeline[0].station_id == linear.first_station &&
        initial_timeline[0].status == metroplex::rail::RailVehicleStopStatus::Current &&
        initial_timeline[0].eta_seconds == 0.0);
    CHECK(initial_timeline[1].station_id == linear.middle_station &&
        initial_timeline[1].status == metroplex::rail::RailVehicleStopStatus::Next &&
        initial_timeline[1].eta_seconds && *initial_timeline[1].eta_seconds > 0.0);
    CHECK(initial_timeline[2].status == metroplex::rail::RailVehicleStopStatus::Future &&
        initial_timeline[2].eta_seconds && *initial_timeline[2].eta_seconds > *initial_timeline[1].eta_seconds);
    const auto reverse_timeline = runtime.station_timeline(linear.network, 1U);
    CHECK(reverse_timeline.size() == 3U && reverse_timeline.front().station_id == linear.last_station &&
        reverse_timeline.back().station_id == linear.first_station);
    CHECK(runtime.station_timeline(linear.network, runtime.states().size()).empty());
    {
        auto held_state = runtime.capture_persistent_state();
        held_state.vehicles[1].status = RailVehicleStatus::SignalHeld;
        held_state.vehicles[1].speed_metres_per_second = 0.0;
        RailVehicleRuntime held(runtime_config());
        CHECK(held.restore_persistent_state(linear.network, held_state));
        const auto held_timeline = held.station_timeline(linear.network, 1U);
        CHECK(!held_timeline.empty());
        for (const auto& stop : held_timeline) CHECK(!stop.eta_seconds);
    }

    {
        RailVehicleRuntime departed(runtime_config());
        CHECK(departed.bind_service(linear.network, linear.service, motion_spec()).success());
        for (unsigned tick = 0U; tick < 20U && departed.poses()[0].dwelling; ++tick)
            (void)departed.tick(linear.network);
        CHECK(!departed.poses()[0].dwelling);
        const auto timeline = departed.station_timeline(linear.network, 0U);
        CHECK(timeline[0].status == metroplex::rail::RailVehicleStopStatus::Past);
        CHECK(timeline[1].status == metroplex::rail::RailVehicleStopStatus::Next);
    }
    // Read-only ETA must not advance physical state or change the binding.
    const auto timeline_revision = runtime.binding_revision();
    const auto before_timeline = runtime.capture_persistent_state();
    (void)runtime.station_timeline(linear.network, 0U);
    CHECK(runtime.binding_revision() == timeline_revision &&
        runtime.states()[0].fixed_ticks_elapsed == before_timeline.vehicles[0].fixed_ticks_elapsed);
    {
        auto deleting = make_linear_network(terrain);
        RailVehicleRuntime fleet(runtime_config());
        CHECK(fleet.bind_service(deleting.network, deleting.service, motion_spec()).success());
        for (int tick = 0; tick < 20; ++tick) (void)fleet.tick(deleting.network);
        const auto survivor = fleet.states()[1];
        const auto survivor_pose = fleet.poses()[1];
        const auto survivor_car = fleet.pose_at_formation_offset(deleting.network, 1U, 15.0);
        const auto revision = fleet.binding_revision();
        CHECK(!fleet.remove_trainset(deleting.network, deleting.service, 99U));
        CHECK(fleet.binding_revision() == revision && fleet.states().size() == 2U);
        CHECK(fleet.remove_trainset(deleting.network, deleting.service, 0U));
        CHECK(fleet.binding_revision() != revision && fleet.states().size() == 1U);
        CHECK(fleet.states()[0].trainset_index == survivor.trainset_index &&
            fleet.states()[0].route_index == survivor.route_index &&
            nearly_equal(fleet.states()[0].metres_along_route_edge, survivor.metres_along_route_edge) &&
            fleet.states()[0].travelling_forward == survivor.travelling_forward &&
            nearly_equal(fleet.poses()[0].x, survivor_pose.x) && nearly_equal(fleet.poses()[0].z, survivor_pose.z));
        const auto surviving_car = fleet.pose_at_formation_offset(deleting.network, 0U, 15.0);
        CHECK(survivor_car && surviving_car && nearly_equal(survivor_car->x, surviving_car->x) &&
            nearly_equal(survivor_car->z, surviving_car->z));
        CHECK(deleting.network.services().front().assigned_trainsets == 1U);
        const auto saved = fleet.capture_persistent_state();
        RailVehicleRuntime restored(runtime_config());
        std::string restore_error;
        CHECK(restored.restore_persistent_state(deleting.network, saved, &restore_error));
        CHECK(restored.states()[0].trainset_index == survivor.trainset_index &&
            nearly_equal(restored.poses()[0].x, survivor_pose.x) && nearly_equal(restored.poses()[0].z, survivor_pose.z));
        const auto retained_revision = fleet.binding_revision();
        CHECK(!fleet.synchronize_services(deleting.network, motion_spec()));
        CHECK(fleet.binding_revision() == retained_revision);
        (void)fleet.tick(deleting.network); (void)restored.tick(deleting.network);
        CHECK(nearly_equal(fleet.poses()[0].z, survivor_pose.z));
        CHECK(nearly_equal(fleet.poses()[0].x, restored.poses()[0].x) &&
            nearly_equal(fleet.poses()[0].z, restored.poses()[0].z));
        const auto next_car = fleet.pose_at_formation_offset(deleting.network, 0U, 15.0);
        const auto restored_car = restored.pose_at_formation_offset(deleting.network, 0U, 15.0);
        CHECK(next_car && restored_car && nearly_equal(next_car->x, restored_car->x) &&
            nearly_equal(next_car->z, restored_car->z));
        auto invalid = saved;
        invalid.vehicles.front().trainset_index = runtime_config().maximum_trainsets_per_service;
        CHECK(!restored.restore_persistent_state(deleting.network, invalid, &restore_error));
        const std::array<std::uint8_t,3U> express_pattern{1U,0U,1U};
        CHECK(deleting.network.set_service_pattern(deleting.service, express_pattern));
        (void)fleet.tick(deleting.network);
        CHECK(fleet.binding_revision() != retained_revision && fleet.states()[0].trainset_index == 0U);
        CHECK(fleet.poses()[0].valid);
        // A later explicit allocation rebind is allowed to create a fresh dense
        // fleet. Its changed binding revision invalidates all old selections.
        CHECK(deleting.network.assign_trainsets(deleting.service, 2U));
        CHECK(!fleet.synchronize_services(deleting.network, motion_spec()));
        CHECK(fleet.binding_revision() != retained_revision && fleet.states().size() == 2U);
        CHECK(fleet.states()[0].trainset_index == 0U && fleet.states()[1].trainset_index == 1U);
        auto duplicate = fleet.capture_persistent_state();
        duplicate.vehicles[1].trainset_index = duplicate.vehicles[0].trainset_index;
        CHECK(!restored.restore_persistent_state(deleting.network, duplicate, &restore_error));
        CHECK(fleet.remove_trainset(deleting.network, deleting.service, 0U));
        CHECK(!fleet.remove_trainset(deleting.network, deleting.service, 0U));
        CHECK(fleet.remove_trainset(deleting.network, deleting.service, 1U));
        CHECK(fleet.states().empty() && fleet.poses().empty() && fleet.bound_service_count() == 0U);
        CHECK(deleting.network.services().front().assigned_trainsets == 0U &&
            deleting.network.services().front().state == RailOperatingState::Suspended);
        CHECK(!fleet.remove_trainset(deleting.network, deleting.service, 1U));
        CHECK(!fleet.synchronize_services(deleting.network, motion_spec()));
        CHECK(fleet.states().empty());
    }

    CHECK(runtime.poses().front().next_station_id == linear.middle_station &&
        runtime.poses().front().distance_to_next_station_metres > 0.0 &&
        runtime.poses().front().speed_limit_kmh > 0.0 &&
        runtime.poses().front().station_stop_error_metres <=
            runtime.config().station_stop_tolerance_metres);
    // A standard station maps the centre-line service stop to one of its real
    // platform stop nodes rather than leaving a train in the road-like centre.
    CHECK(nearly_equal(runtime.poses().front().x, 0.0));
    CHECK(nearly_equal(runtime.poses().front().z, -1.55));
    // The public route is a double-track corridor centreline, not a running
    // rail. Each direction must be projected onto one of the rendered rails.
    CHECK(runtime.poses()[1U].valid);
    CHECK(nearly_equal(runtime.poses()[1U].z, 1.55));
    const auto first_car = runtime.pose_at_formation_offset(linear.network, 0U, 10.0);
    const auto distant_car = runtime.pose_at_formation_offset(linear.network, 0U, 130.0);
    CHECK(first_car && distant_car && first_car->valid && distant_car->valid);
    CHECK(first_car->x < distant_car->x && distant_car->edge_id == linear.second_edge);
    CHECK(nearly_equal(first_car->z, -1.55) && nearly_equal(distant_car->z, -1.55));
    CHECK(!runtime.pose_at_formation_offset(linear.network, runtime.states().size(), 1.0));
    const auto rear_car = runtime.pose_at_formation_offset(linear.network, 0U, -1.0);
    const auto distant_rear_car = runtime.pose_at_formation_offset(linear.network, 0U, -30.0);
    CHECK(rear_car && distant_rear_car && rear_car->valid && distant_rear_car->valid);
    CHECK(nearly_equal(rear_car->x, -1.0) && nearly_equal(distant_rear_car->x, -30.0));
    CHECK(nearly_equal(rear_car->z, -1.55) && nearly_equal(distant_rear_car->z, -1.55));

    // Splitting a route edge preserves the complete fleet at its route
    // coordinates, both during frame synchronization and at a tick boundary.
    for (const bool rebuild_in_tick : {false, true}) {
        for (const bool initially_dwelling : {false, true}) {
            auto split_line = make_linear_network(terrain);
            RailVehicleRuntime split_runtime(runtime_config());
            CHECK(!split_runtime.synchronize_services(split_line.network, motion_spec()));
            if (!initially_dwelling) {
                for (std::uint32_t n = 0U; n < 100U &&
                    (split_runtime.states()[0].speed_metres_per_second < 1.0 ||
                     split_runtime.states()[1].speed_metres_per_second < 1.0); ++n)
                    (void)split_runtime.tick(split_line.network);
                CHECK(split_runtime.states()[0].speed_metres_per_second >= 1.0);
                CHECK(split_runtime.states()[1].speed_metres_per_second >= 1.0);
            } else {
                CHECK(split_runtime.states()[0].dwell_remaining_seconds > 0.0);
            }
            auto original_network = split_line.network;
            const auto saved = split_runtime.capture_persistent_state();
            RailVehicleRuntime reference(runtime_config());
            std::string restore_error;
            CHECK(reference.restore_persistent_state(original_network, saved, &restore_error));
            const auto revision = split_runtime.binding_revision();
            CHECK(split_line.network.build_track({50.0, 0.0, 50.0, -50.0}, terrain).success());
            if (rebuild_in_tick) {
                (void)reference.tick(original_network);
                (void)split_runtime.tick(split_line.network);
            } else {
                CHECK(!split_runtime.synchronize_services(split_line.network, motion_spec()));
            }
            CHECK(split_runtime.binding_revision() != revision);
            CHECK(split_runtime.states().size() == reference.states().size());
            for (std::size_t i = 0U; i < reference.states().size(); ++i) {
                const auto& before = reference.states()[i];
                const auto& after = split_runtime.states()[i];
                CHECK(nearly_equal(split_runtime.visual_route_metres(i), reference.visual_route_metres(i), 0.01));
                CHECK(nearly_equal(after.speed_metres_per_second, before.speed_metres_per_second, 0.01));
                CHECK(after.travelling_forward == before.travelling_forward);
                CHECK(after.trainset_index == before.trainset_index);
                CHECK(nearly_equal(after.dwell_remaining_seconds, before.dwell_remaining_seconds, 0.01));
                CHECK(after.dwelling_station_id == before.dwelling_station_id);
            }
        }
    }

    // The live fleet synchronizer keeps a suspended formation allocated at its
    // exact route position, hides it through ServiceInactive, and resumes it
    // without inventing a second animation or losing the assigned consist.
    auto synchronized_line = make_linear_network(terrain);
    RailVehicleRuntime synchronized(runtime_config());
    CHECK(!synchronized.synchronize_services(synchronized_line.network,
        motion_spec()).has_value());
    CHECK(synchronized.bound_service_count() == 1U &&
        synchronized.states().size() == 2U);
    CHECK(synchronized_line.network.set_service_state(synchronized_line.service,
        RailOperatingState::Suspended));
    CHECK(!synchronized.synchronize_services(synchronized_line.network,
        motion_spec()).has_value());
    const auto suspended_tick = synchronized.tick(synchronized_line.network);
    CHECK(suspended_tick.inactive_vehicles == 2U &&
        synchronized.states().size() == 2U);
    CHECK(synchronized_line.network.set_service_state(synchronized_line.service,
        RailOperatingState::Active));
    CHECK(!synchronized.synchronize_services(synchronized_line.network,
        motion_spec()).has_value());
    const auto resumed_tick = synchronized.tick(synchronized_line.network);
    CHECK(resumed_tick.invalid_vehicles == 0U &&
        std::all_of(synchronized.poses().begin(), synchronized.poses().end(),
            [](const auto& pose) { return pose.valid; }));

    // A service owned by the authored vertical slice must never also acquire a
    // generic consist. This applies to already-restored bindings as well as to
    // every subsequent frame synchronization.
    const auto synchronized_state = synchronized.capture_persistent_state();
    RailVehicleRuntime restored_excluded(runtime_config());
    std::string excluded_restore_error;
    CHECK(restored_excluded.restore_persistent_state(synchronized_line.network,
        synchronized_state, &excluded_restore_error));
    CHECK(restored_excluded.bound_service_count() == 1U);
    CHECK(!restored_excluded.synchronize_services(synchronized_line.network,
        motion_spec(), synchronized_line.service).has_value());
    CHECK(restored_excluded.bound_service_count() == 0U &&
        restored_excluded.states().empty() && restored_excluded.poses().empty());
    CHECK(!restored_excluded.synchronize_services(synchronized_line.network,
        motion_spec(), synchronized_line.service).has_value());
    CHECK(restored_excluded.bound_service_count() == 0U);

    // Formation edits have to replace the runtime's physical length even
    // when neither the route nor the number of trainsets changed.
    auto formation_line = make_long_linear_network(terrain);
    CHECK(formation_line.network.set_service_state(formation_line.service, RailOperatingState::Suspended));
    CHECK(formation_line.network.assign_trainsets(formation_line.service, 1U));
    RailVehicleRuntime formation_runtime(runtime_config());
    for (const auto cars : {3U, 6U, 8U, 10U}) {
        const auto formation = metroplex::rail::mtpx_formation_motion(cars);
        CHECK(formation_line.network.set_service_formation(formation_line.service, formation, cars * 80U));
        CHECK(!formation_runtime.synchronize_services(formation_line.network, motion_spec()));
        const auto saved = formation_runtime.capture_persistent_state();
        CHECK(saved.bindings.size() == 1U);
        CHECK(nearly_equal(saved.bindings.front().motion.train_length_metres, formation.train_length_metres));
        CHECK(formation_line.network.service_opening_status(formation_line.service).ready());
    }

    bool visited_middle = false;
    double middle_stop_error = std::numeric_limits<double>::infinity();
    double observed_speed = 0.0;
    for (std::uint32_t tick = 0U; tick < 500U; ++tick) {
        const auto tick_result = runtime.tick(linear.network);
        CHECK(tick_result.invalid_vehicles == 0U);
        for (const auto& pose : runtime.poses()) {
            observed_speed = std::max(observed_speed, pose.speed_metres_per_second);
            if (pose.trainset_index == 0U) {
                // Invisible legacy centre-to-platform links may remain in the
                // route graph, but they must not pull a vehicle off the rail
                // or turn a 195 m cab sideways between simulation ticks.
                CHECK(nearly_equal(pose.z, -1.55));
                CHECK(std::abs(pose.heading_radians) < 1.0e-6);
            }
            if (pose.trainset_index == 0U && pose.dwelling &&
                pose.station_id == linear.middle_station) {
                const auto centre=runtime.pose_at_formation_offset(linear.network,0U,0.);
                const auto front=runtime.pose_at_formation_offset(linear.network,0U,40.);
                const auto rear=runtime.pose_at_formation_offset(linear.network,0U,-40.);
                CHECK(centre && front && rear);
                CHECK(std::hypot(centre->x-pose.x,centre->z-pose.z)<.001);
                CHECK(nearly_equal(front->x-rear->x,80.));
                CHECK(nearly_equal(front->z,rear->z));
                const auto stops = linear.network.station_stops(linear.middle_station);
                for (const auto& stop : stops) middle_stop_error = std::min(middle_stop_error,
                    std::hypot(pose.x - stop.x, pose.z - stop.z));
                visited_middle = true;
            }
        }
        if (visited_middle) break;
    }
    CHECK(visited_middle);
    CHECK(middle_stop_error <= runtime.config().station_stop_tolerance_metres);
    CHECK(observed_speed > 0.0 && observed_speed <= 120.0 / 3.6 + 1.0e-6);

    // A station may sit behind a short throat segment. Braking must begin on
    // the preceding long segment and may not collapse the remaining speed at
    // the platform boundary in one simulation tick.
    RailNetwork throat_network;
    const auto long_approach = throat_network.build_track({0.0, 45.0, 180.0, 45.0}, terrain);
    const auto short_throat = throat_network.build_track({180.0, 45.0, 200.0, 45.0}, terrain);
    CHECK(long_approach.success() && short_throat.success());
    const auto throat_a = throat_network.add_station(0.0, 45.0, "Throat A", terrain);
    const auto throat_b = throat_network.add_station(200.0, 45.0, "Throat B", terrain);
    const std::vector<metroplex::rail::RailStationId> throat_stops{throat_a, throat_b};
    const std::vector<RailEdgeId> throat_route{long_approach.edge, short_throat.edge};
    const auto throat_service = throat_network.create_service("Short throat local",
        RailServiceType::Local, throat_stops, throat_route);
    CHECK(throat_service != 0U);
    const auto throat_depot = throat_network.add_depot(0.0, 45.0, terrain, 2U);
    CHECK(throat_depot != 0U && throat_network.assign_depot(throat_service, throat_depot) &&
        throat_network.assign_trainsets(throat_service, 1U) &&
        throat_network.set_service_state(throat_service, RailOperatingState::Active));
    RailVehicleRuntime throat_runtime(runtime_config());
    constexpr double throat_deceleration = 1.0;
    CHECK(throat_runtime.bind_service(throat_network, throat_service,
        {50.0, 120.0, 1.0, throat_deceleration}, 1U).success());
    double previous_throat_speed = 0.0;
    bool throat_train_moved = false;
    bool throat_train_stopped = false;
    for (std::uint32_t tick = 0U; tick < 8'000U; ++tick) {
        CHECK(throat_runtime.tick(throat_network).invalid_vehicles == 0U);
        const auto& pose = throat_runtime.poses().front();
        if (throat_train_moved) {
            CHECK(previous_throat_speed - pose.speed_metres_per_second <=
                throat_deceleration * throat_runtime.config().fixed_tick_seconds + 1.0e-6);
        }
        throat_train_moved = throat_train_moved || pose.speed_metres_per_second > 0.0;
        previous_throat_speed = pose.speed_metres_per_second;
        if (throat_train_moved && pose.dwelling && pose.station_id == throat_b) {
            throat_train_stopped = true;
            break;
        }
    }
    CHECK(throat_train_stopped);

    // Four 195.1 m formations cannot be safely initialized on this short
    // shuttle. Capacity validation rejects the impossible timetable instead
    // of spawning overlapping consists.
    RailVehicleRuntime short_capacity_runtime(runtime_config());
    CHECK(short_capacity_runtime.bind_service(linear.network, linear.service,
        motion_spec(), 4U).status == RailVehicleBindStatus::InsufficientBlockCapacity);

    // Fixed blocks keep every same-direction formation at or above the
    // configured clearance, including after terminal reversals. A long dwell
    // deliberately makes a follower encounter a red movement authority.
    auto block_line = make_long_linear_network(terrain);
    CHECK(block_line.service != 0U);
    auto block_config = runtime_config();
    block_config.station_dwell_seconds = 120.0;
    block_config.block_length_metres = 60.0;
    block_config.minimum_train_separation_metres = 10.0;
    RailVehicleRuntime block_runtime(block_config);
    const RailVehicleMotionSpec short_motion{20.0, 70.0, 2.8, 4.0};
    CHECK(block_runtime.bind_service(block_line.network, block_line.service,
        short_motion).success());
    bool observed_signal_hold = false;
    for (std::uint32_t tick = 0U; tick < 20'000U; ++tick) {
        const auto tick_result = block_runtime.tick(block_line.network);
        CHECK(tick_result.invalid_vehicles == 0U);
        if (tick_result.comparable_train_pairs > 0U &&
            tick_result.minimum_train_clearance_metres + 1.0e-6 <
                block_config.minimum_train_separation_metres) {
            std::cerr << "unsafe clearance at tick " << tick << ": "
                << tick_result.minimum_train_clearance_metres << '\n';
            for (const auto& state : block_runtime.states())
                std::cerr << "  train " << state.trainset_index << " pos-edge "
                    << state.route_index << ':' << state.metres_along_route_edge
                    << " forward " << state.travelling_forward << " status "
                    << static_cast<unsigned>(state.status) << '\n';
            return 1;
        }
        observed_signal_hold = observed_signal_hold || tick_result.signal_held_vehicles > 0U;
    }
    CHECK(observed_signal_hold);

    // Save/load keeps the physical route coordinate, speed, direction, dwell
    // and fixed-block occupancy. The route plan itself is reconstructed from
    // RailNetwork, then both runtimes must advance identically.
    const auto saved_block_state = block_runtime.capture_persistent_state();
    RailVehicleRuntime restored_block_runtime(block_config);
    std::string vehicle_restore_error;
    CHECK(restored_block_runtime.restore_persistent_state(block_line.network,
        saved_block_state, &vehicle_restore_error));
    CHECK(restored_block_runtime.states().size() == block_runtime.states().size());
    for (std::size_t index = 0U; index < block_runtime.states().size(); ++index) {
        const auto& before = block_runtime.states()[index];
        const auto& after = restored_block_runtime.states()[index];
        CHECK(before.service_id == after.service_id &&
            before.trainset_index == after.trainset_index &&
            before.route_index == after.route_index &&
            nearly_equal(before.metres_along_route_edge, after.metres_along_route_edge) &&
            nearly_equal(before.speed_metres_per_second, after.speed_metres_per_second) &&
            before.travelling_forward == after.travelling_forward &&
            before.fixed_ticks_elapsed == after.fixed_ticks_elapsed &&
            before.status == after.status);
    }
    (void)block_runtime.tick(block_line.network);
    (void)restored_block_runtime.tick(block_line.network);
    for (std::size_t index = 0U; index < block_runtime.states().size(); ++index) {
        CHECK(block_runtime.states()[index].route_index ==
            restored_block_runtime.states()[index].route_index);
        CHECK(nearly_equal(block_runtime.states()[index].metres_along_route_edge,
            restored_block_runtime.states()[index].metres_along_route_edge));
        CHECK(nearly_equal(block_runtime.states()[index].speed_metres_per_second,
            restored_block_runtime.states()[index].speed_metres_per_second));
    }

    // Reversed RailEdge storage must not reverse a player-authored A -> B -> C
    // service.  Ordered connectivity resolves the first segment backwards.
    auto reversed = make_linear_network(terrain, true);
    RailVehicleRuntime reversed_runtime(runtime_config());
    CHECK(reversed_runtime.bind_service(reversed.network, reversed.service, motion_spec()).success());
    CHECK(reversed_runtime.poses().front().valid);
    CHECK(std::abs(reversed_runtime.poses().front().heading_radians) < 1.0e-6);

    // The topology builder omits station-internal edges from a public service
    // route.  Distinct station ports on B are nevertheless a legal ordered
    // connection for a route that stops there.
    RailNetwork port_network;
    const auto station_a = port_network.add_station(0.0, 30.0, "Port A", terrain);
    const auto station_b = port_network.add_station(50.0, 30.0, "Port B", terrain);
    const auto station_c = port_network.add_station(100.0, 30.0, "Port C", terrain);
    const auto ports_a = port_network.station_ports(station_a);
    const auto ports_b = port_network.station_ports(station_b);
    const auto ports_c = port_network.station_ports(station_c);
    CHECK(ports_a.size() == 4U && ports_b.size() == 4U && ports_c.size() == 4U);
    const auto port_first = port_network.build_track(
        {ports_a[1].x, ports_a[1].z, ports_b[0].x, ports_b[0].z}, terrain);
    const auto port_second = port_network.build_track(
        {ports_b[1].x, ports_b[1].z, ports_c[0].x, ports_c[0].z}, terrain);
    CHECK(port_first.success() && port_second.success());
    const std::vector<metroplex::rail::RailStationId> port_stops{station_a, station_b, station_c};
    const std::vector<RailEdgeId> port_route{port_first.edge, port_second.edge};
    const auto port_service = port_network.create_service("Port Local", RailServiceType::Local,
        port_stops, port_route);
    CHECK(port_service != 0U);
    RailVehicleRuntime port_runtime(runtime_config());
    CHECK(port_runtime.bind_service(port_network, port_service, motion_spec(), 1U).success());

    // Island ramps expand each public route into multiple physical segments.
    {
        RailNetwork island_network;
        auto island_terrain = make_flat_terrain();
        (void)island_terrain.update_residency(250.0, 90.0, 20U);
        std::array<metroplex::rail::RailStationId, 3U> islands{};
        for (std::size_t i = 0U; i < islands.size(); ++i) {
            islands[i] = island_network.add_station(static_cast<double>(i) * 250.0, 90.0,
                "Island", island_terrain, 2U, metroplex::rail::RailElevationMode::Surface, {},
                metroplex::rail::RailStationLayout::IslandTwoTrack);
            CHECK(islands[i] != 0U);
        }
        for (unsigned track = 0U; track < 2U; ++track) {
            std::vector<RailEdgeId> route;
            std::vector<RailServiceStop> stops;
            for (const auto id : islands) {
                const auto station_stops = island_network.station_stops(id);
                stops.push_back({id, station_stops[track].node_id, 0U, track});
            }
            for (std::size_t i = 0U; i + 1U < islands.size(); ++i) {
                const auto from = island_network.station_port(islands[i], track, 1U);
                const auto to = island_network.station_port(islands[i + 1U], track, 0U);
                CHECK(from && to);
                const auto built = island_network.build_track({from->x, from->z, to->x, to->z}, island_terrain);
                CHECK(built.success());
                route.push_back(built.edge);
            }
            const auto found = island_network.route_between_stops(stops[0], stops[2]);
            CHECK(found == route);
            const auto service = island_network.create_service("Island local", RailServiceType::Local,
                stops, route);
            CHECK(service != 0U);
            RailVehicleRuntime island_runtime(runtime_config());
            const RailVehicleMotionSpec island_motion{50.0, 120.0, 3.0, 5.0};
            CHECK(island_runtime.bind_service(island_network, service, island_motion, 1U).success());
        }
    }

    // Platform selections are runtime topology, not just line-editor
    // metadata.  The track-one service must reach and dwell at the physical
    // track-one stops even though track zero is an equally valid parallel
    // route through all three stations.
    RailNetwork platform_network;
    const auto platform_a = platform_network.add_station(0.0, 90.0, "Platform A", terrain);
    const auto platform_b = platform_network.add_station(60.0, 90.0, "Platform B", terrain);
    const auto platform_c = platform_network.add_station(120.0, 90.0, "Platform C", terrain);
    const auto platform_ports_a = platform_network.station_ports(platform_a);
    const auto platform_ports_b = platform_network.station_ports(platform_b);
    const auto platform_ports_c = platform_network.station_ports(platform_c);
    const auto platform_stops_a = platform_network.station_stops(platform_a);
    const auto platform_stops_b = platform_network.station_stops(platform_b);
    const auto platform_stops_c = platform_network.station_stops(platform_c);
    CHECK(platform_ports_a.size() == 4U && platform_ports_b.size() == 4U &&
        platform_ports_c.size() == 4U && platform_stops_a.size() == 2U &&
        platform_stops_b.size() == 2U && platform_stops_c.size() == 2U);
    const auto track_zero_ab = platform_network.build_track({platform_ports_a[1].x,
        platform_ports_a[1].z, platform_ports_b[0].x, platform_ports_b[0].z}, terrain);
    const auto track_zero_bc = platform_network.build_track({platform_ports_b[1].x,
        platform_ports_b[1].z, platform_ports_c[0].x, platform_ports_c[0].z}, terrain);
    const auto track_one_ab = platform_network.build_track({platform_ports_a[3].x,
        platform_ports_a[3].z, platform_ports_b[2].x, platform_ports_b[2].z}, terrain);
    const auto track_one_bc = platform_network.build_track({platform_ports_b[3].x,
        platform_ports_b[3].z, platform_ports_c[2].x, platform_ports_c[2].z}, terrain);
    CHECK(track_zero_ab.success() && track_zero_bc.success() && track_one_ab.success() &&
        track_one_bc.success());
    const std::vector<RailServiceStop> platform_stops_one{
        {platform_a, platform_stops_a[1].node_id, 0U, 1U},
        {platform_b, platform_stops_b[1].node_id, 0U, 1U},
        {platform_c, platform_stops_c[1].node_id, 0U, 1U}};
    const std::vector<RailServiceStop> platform_stops_zero{
        {platform_a, platform_stops_a[0].node_id, 0U, 0U},
        {platform_b, platform_stops_b[0].node_id, 0U, 0U},
        {platform_c, platform_stops_c[0].node_id, 0U, 0U}};
    const std::vector<RailEdgeId> platform_route_one{track_one_ab.edge, track_one_bc.edge};
    const std::vector<RailEdgeId> platform_route_zero{track_zero_ab.edge, track_zero_bc.edge};
    const auto platform_service = platform_network.create_service("Track one local",
        RailServiceType::Local, platform_stops_one, platform_route_one);
    const auto mixed_platform_service = platform_network.create_service("Wrong platform local",
        RailServiceType::Local, platform_stops_one, platform_route_zero);
    CHECK(platform_service != 0U && mixed_platform_service != 0U);
    const auto platform_depot = platform_network.add_depot(platform_ports_a[1].x,
        platform_ports_a[1].z, terrain, 2U);
    CHECK(platform_depot != 0U && platform_network.assign_depot(platform_service, platform_depot) &&
        platform_network.assign_trainsets(platform_service, 1U) &&
        platform_network.set_service_state(platform_service, RailOperatingState::Active));
    RailVehicleRuntime platform_runtime(runtime_config());
    CHECK(platform_runtime.bind_service(platform_network, platform_service, motion_spec()).success());
    CHECK(platform_runtime.poses().front().dwelling &&
        nearly_equal(platform_runtime.poses().front().z, platform_stops_a[1].z));
    RailVehicleRuntime mixed_platform_runtime(runtime_config());
    CHECK(mixed_platform_runtime.bind_service(platform_network, mixed_platform_service,
        motion_spec(), 1U).status == RailVehicleBindStatus::RouteDisconnected);
    bool visited_track_one_middle = false;
    for (std::uint32_t tick = 0U; tick < 500U; ++tick) {
        const auto tick_result = platform_runtime.tick(platform_network);
        CHECK(tick_result.invalid_vehicles == 0U);
        const auto& pose = platform_runtime.poses().front();
        if (pose.dwelling && pose.station_id == platform_b) {
            CHECK(nearly_equal(pose.z, platform_stops_b[1].z));
            visited_track_one_middle = true;
            break;
        }
    }
    CHECK(visited_track_one_middle);

    // A changed line is replanned at a tick boundary.  It moves the bound
    // train to the newly selected physical track instead of continuing a
    // stale track-one pose, while preserving the service and train binding.
    auto platform_state = platform_network.capture_persistent_state();
    auto updated_service = std::find_if(platform_state.services.begin(), platform_state.services.end(),
        [platform_service](const auto& service) { return service.id == platform_service; });
    CHECK(updated_service != platform_state.services.end());
    updated_service->route_edges = platform_route_zero;
    updated_service->stop_points = platform_stops_zero;
    std::string platform_restore_error;
    CHECK(platform_network.restore_persistent_state(platform_state, &platform_restore_error));
    const auto platform_revision = platform_runtime.binding_revision();
    const auto replanned_tick = platform_runtime.tick(platform_network);
    CHECK(platform_runtime.binding_revision() > platform_revision);
    CHECK(replanned_tick.invalid_vehicles == 0U && platform_runtime.poses().front().valid &&
        platform_runtime.poses().front().dwelling &&
        nearly_equal(platform_runtime.poses().front().z, platform_stops_a[0].z));

    // A route with no shared rail node or shared station port is rejected at
    // bind time instead of teleporting between its two detached pieces.
    RailNetwork disconnected_network;
    const auto disconnected_first = disconnected_network.build_track({0.0, 60.0, 10.0, 60.0}, terrain);
    const auto disconnected_second = disconnected_network.build_track({100.0, 60.0, 110.0, 60.0}, terrain);
    CHECK(disconnected_first.success() && disconnected_second.success());
    const auto disconnected_a = disconnected_network.add_station(0.0, 60.0, "X", terrain);
    const auto disconnected_b = disconnected_network.add_station(110.0, 60.0, "Y", terrain);
    const std::vector<metroplex::rail::RailStationId> disconnected_stops{disconnected_a, disconnected_b};
    const std::vector<RailEdgeId> disconnected_route{disconnected_first.edge, disconnected_second.edge};
    const auto disconnected_service = disconnected_network.create_service("Broken", RailServiceType::Local,
        disconnected_stops, disconnected_route);
    CHECK(disconnected_service != 0U);
    RailVehicleRuntime disconnected_runtime(runtime_config());
    const auto disconnected = disconnected_runtime.bind_service(disconnected_network,
        disconnected_service, motion_spec(), 1U);
    CHECK(disconnected.status == RailVehicleBindStatus::RouteDisconnected &&
        disconnected_runtime.poses().empty());

    // A later topology mutation cannot leave the train following stale cached
    // geometry; all bound trainset poses are invalidated deterministically.
    CHECK(linear.network.remove_edge(linear.second_edge));
    const auto invalid_tick = runtime.tick(linear.network);
    CHECK(invalid_tick.invalid_vehicles == 2U);
    CHECK(std::all_of(runtime.states().begin(), runtime.states().end(), [](const auto& state) {
        return state.status == RailVehicleStatus::RouteInvalid;
    }));
    CHECK(std::none_of(runtime.poses().begin(), runtime.poses().end(), [](const auto& pose) {
        return pose.valid;
    }));

    // Direct TrainRuntimeSpec integration keeps the Asset/Train Builder as
    // the only formation authority.
    auto train_linear = make_linear_network(terrain);
    metroplex::rail::TrainRuntimeSpec train{};
    train.name = "E233-shaped commuter";
    train.length = 195.1;
    train.max_speed_kmh = 120.0;
    train.acceleration = 3.0;
    train.deceleration = 5.0;
    train.trainsets = 1U;
    train.service_id = train_linear.service;
    RailVehicleRuntime train_runtime(runtime_config());
    CHECK(train_runtime.bind_train(train_linear.network, train).success());
    CHECK(train_runtime.poses().size() == 1U);

    // The planner must match the physical integrator, not a second speed formula.
    auto timed = make_linear_network(terrain);
    CHECK(timed.network.assign_trainsets(timed.service, 1U));
    const auto shared_motion = metroplex::rail::default_rail_service_motion_spec;
    RailVehicleRuntime timing_runtime;
    const auto plan = timing_runtime.estimate_service_timing(timed.network, timed.service, shared_motion);
    CHECK(plan.valid && plan.cycle_minutes > 0 && plan.journey_minutes > 0);
    CHECK(std::abs(plan.cycle_minutes - plan.running_minutes - plan.dwell_minutes - plan.turnaround_minutes) < 1e-8);
    CHECK(plan.dwell_minutes > 0.6 && plan.turnaround_minutes > 0.6);
    CHECK(timing_runtime.bind_service(timed.network, timed.service, shared_motion, 1U).success());
    const auto check_door_departure = [&](RailVehicleRuntime& vehicle) -> int {
        auto snapshot=vehicle.capture_persistent_state();
        snapshot.vehicles.front().dwell_remaining_seconds=2.475;
        CHECK(vehicle.restore_persistent_state(timed.network,snapshot));
        const auto opening=[&]() {
            return metroplex::rail::rail_door_state(timed.network,vehicle.states().front(),
                vehicle.poses().front(),vehicle.visual_dwell_seconds(timed.network,0)).opening;
        };
        auto boundary_state=vehicle.states().front();
        const auto boundary_opening=[&](double remaining) {
            boundary_state.dwell_remaining_seconds=remaining;
            return metroplex::rail::rail_door_state(timed.network,boundary_state,
                vehicle.poses().front(),vehicle.visual_dwell_seconds(timed.network,0)).opening;
        };
        CHECK(nearly_equal(boundary_opening(2.45),1.0));
        CHECK(boundary_opening(2.44)<1.0);
        CHECK(boundary_opening(1.26)>0.0);
        CHECK(nearly_equal(boundary_opening(1.25),0.0));
        CHECK(nearly_equal(opening(),1.0));
        (void)vehicle.tick(timed.network);
        CHECK(opening()<1.0 && opening()>0.0);
        while(vehicle.states().front().dwell_remaining_seconds>1.25) {
            CHECK(nearly_equal(vehicle.states().front().speed_metres_per_second,0.0));
            (void)vehicle.tick(timed.network);
        }
        CHECK(nearly_equal(opening(),0.0));
        while(vehicle.states().front().dwell_remaining_seconds>0.05+1.e-8) {
            CHECK(nearly_equal(vehicle.states().front().speed_metres_per_second,0.0));
            CHECK(nearly_equal(opening(),0.0));
            (void)vehicle.tick(timed.network);
        }
        CHECK(nearly_equal(vehicle.states().front().speed_metres_per_second,0.0));
        (void)vehicle.tick(timed.network);
        CHECK(vehicle.states().front().speed_metres_per_second>0.0);
        return 0;
    };
    {
        RailVehicleRuntime ordinary;
        CHECK(ordinary.bind_service(timed.network,timed.service,shared_motion,1U).success());
        for(unsigned tick=0;tick<10000;++tick) {
            (void)ordinary.tick(timed.network);
            if(ordinary.states().front().status==RailVehicleStatus::Dwelling &&
                ordinary.states().front().dwelling_station_id==timed.middle_station) break;
        }
        CHECK(ordinary.states().front().dwelling_station_id==timed.middle_station);
        CHECK(nearly_equal(ordinary.visual_dwell_seconds(timed.network,0),20.0));
        CHECK(check_door_departure(ordinary)==0);
    }
    auto departure = timing_runtime.capture_persistent_state();
    departure.vehicles.front().status = RailVehicleStatus::Running;
    departure.vehicles.front().dwell_remaining_seconds = 0;
    CHECK(timing_runtime.restore_persistent_state(timed.network, departure));
    bool reverse_seen = false;
    double elapsed = 0;
    for (unsigned tick = 0; tick < 20000; ++tick) {
        (void)timing_runtime.tick(timed.network);
        elapsed += timing_runtime.config().fixed_tick_seconds;
        if (!timing_runtime.states().front().travelling_forward) reverse_seen = true;
        if (reverse_seen && timing_runtime.states().front().travelling_forward) break;
    }
    CHECK(reverse_seen);
    CHECK(std::abs(plan.cycle_minutes * 60 - elapsed - timing_runtime.config().station_dwell_seconds) < 0.11);
    auto slower = shared_motion; slower.maximum_speed_kmh = 10;
    const auto slow_plan = timing_runtime.estimate_service_timing(timed.network, timed.service, slower);
    CHECK(slow_plan.valid && slow_plan.cycle_minutes > plan.cycle_minutes);
    auto restricted = make_linear_network(terrain);
    auto restricted_state = restricted.network.capture_persistent_state();
    for (auto& edge : restricted_state.edges) edge.maximum_speed_kmh = 8.0;
    CHECK(restricted.network.restore_persistent_state(restricted_state));
    CHECK(timing_runtime.estimate_service_timing(restricted.network, restricted.service, shared_motion).cycle_minutes > plan.cycle_minutes);
    {
        auto approach = make_linear_network(terrain);
        const std::vector<std::uint8_t> through_pattern{1U, 0U, 1U};
        CHECK(approach.network.set_service_pattern(approach.service, through_pattern));
        CHECK(approach.network.assign_trainsets(approach.service, 1U));
        auto track_state = approach.network.capture_persistent_state();
        for (auto& edge : track_state.edges)
            if (edge.id == approach.second_edge) edge.maximum_speed_kmh = 15.0;
        CHECK(approach.network.restore_persistent_state(track_state));
        RailVehicleRuntime approach_runtime(runtime_config());
        CHECK(approach_runtime.bind_service(approach.network, approach.service, motion_spec(), 1U).success());
        bool braking_before_curve = false;
        bool entered_curve = false;
        double previous_approach_speed = 0.0;
        for (unsigned tick = 0U; tick < 1200U; ++tick) {
            CHECK(approach_runtime.tick(approach.network).invalid_vehicles == 0U);
            const auto& train_state = approach_runtime.states().front();
            if (!train_state.travelling_forward) break;
            const auto& train_pose = approach_runtime.poses().front();
            if (train_pose.edge_id == approach.first_edge && previous_approach_speed > 15.0 / 3.6 &&
                train_state.speed_metres_per_second < previous_approach_speed - 1.0e-6)
                braking_before_curve = true;
            if (train_pose.edge_id == approach.second_edge) {
                entered_curve = true;
                CHECK(train_state.speed_metres_per_second <= 15.0 / 3.6 + 1.0e-6);
                CHECK(nearly_equal(train_pose.speed_limit_kmh, 15.0));
            }
            previous_approach_speed = train_state.speed_metres_per_second;
        }
        CHECK(braking_before_curve && entered_curve);
    }
    auto weak = shared_motion; weak.acceleration_metres_per_second_squared = 0.2;
    CHECK(timing_runtime.estimate_service_timing(timed.network, timed.service, weak).cycle_minutes > plan.cycle_minutes);
    timed.network.tick(1);
    // Enforced track path limit becomes terminal holding in the physical fleet.
    RailVehicleRuntime scheduled;
    CHECK(scheduled.bind_service(timed.network, timed.service, shared_motion, 1U).success());
    auto scheduled_start = scheduled.capture_persistent_state();
    scheduled_start.vehicles.front().status = RailVehicleStatus::Running;
    scheduled_start.vehicles.front().dwell_remaining_seconds = 0;
    CHECK(scheduled.restore_persistent_state(timed.network, scheduled_start));
    double scheduled_seconds = 0; bool scheduled_reversed = false;
    for (unsigned tick = 0; tick < 20000; ++tick) {
        (void)scheduled.tick(timed.network); scheduled_seconds += scheduled.config().fixed_tick_seconds;
        if (!scheduled.states().front().travelling_forward) scheduled_reversed = true;
        if (scheduled_reversed && scheduled.states().front().travelling_forward) {
            scheduled_seconds += scheduled.states().front().dwell_remaining_seconds;
            break;
        }
    }
    CHECK(scheduled_reversed);
    const auto& scheduled_service=timed.network.services().front();
    const auto expected_dwell=scheduled.config().station_dwell_seconds+
        std::max(0.0,60.0*scheduled_service.assigned_trainsets/scheduled_service.frequency_per_hour-
            scheduled_service.cycle_time_minutes)*30.0;
    CHECK(nearly_equal(scheduled.visual_dwell_seconds(timed.network,0),expected_dwell));
    CHECK(std::abs(scheduled_seconds - 3600.0 / timed.network.services().front().frequency_per_hour) < 0.2);
    CHECK(check_door_departure(scheduled)==0);
    const auto first_frequency = timed.network.services().front().frequency_per_hour;
    CHECK(first_frequency > 0);
    CHECK(std::abs(timed.network.services().front().cycle_time_minutes - plan.cycle_minutes) < 1e-9);
    CHECK(timed.network.set_service_formation(timed.service, shared_motion, 500));
    timed.network.tick(2);
    CHECK(std::abs(timed.network.services().front().capacity_per_hour - first_frequency * 500) < 1e-8);
    CHECK(timed.network.assign_trainsets(timed.service, 2));
    timed.network.tick(3);
    CHECK(timed.network.services().front().frequency_per_hour >= first_frequency);
    // Skipping an intermediate stop removes both its dwell and braking/acceleration.
    const std::vector<std::uint8_t> express_pattern{1,0,1};
    CHECK(timed.network.set_service_pattern(timed.service, express_pattern));
    timed.network.tick(4);
    CHECK(timed.network.services().front().cycle_time_minutes < plan.cycle_minutes);
    CHECK(timed.network.services().front().intermediate_dwell_minutes == 0);

    // Route sheet circular line, 東京(A) → 高尾(C, terminal) → 神田(B) and the
    // automatic closing leg 神田 → 東京. Every train runs the cycle forward,
    // changes ends only at 高尾 and at the origin, and never shuttles.
    {
        auto loop = make_linear_network(terrain);
        auto& network = loop.network;
        CHECK(network.set_service_state(loop.service, RailOperatingState::Suspended));
        CHECK(network.assign_trainsets(loop.service, 0U));
        std::vector<RailServiceStop> points;
        for (const auto station : {loop.first_station, loop.last_station, loop.middle_station}) {
            RailServiceStop requested{};
            requested.station_id = station;
            const auto resolved = network.resolve_service_stop(requested);
            CHECK(resolved.has_value());
            points.push_back(*resolved);
        }
        const auto route = network.route_for_stop_points(points, true);
        // A→C over both edges, C→B back over the second, B→A over the first.
        CHECK(route.size() == 4U && route[0] == loop.first_edge && route[1] == loop.second_edge &&
            route[2] == loop.second_edge && route[3] == loop.first_edge);
        CHECK(network.route_for_stop_points(points, false).size() == 3U);
        auto repeated = points;
        repeated.push_back(points.front());
        CHECK(network.create_circular_service("Bad loop", RailServiceType::Local, repeated, route) == 0U);
        const auto circular = network.create_circular_service("Chuo", RailServiceType::Local, points, route);
        CHECK(circular != 0U);
        const auto depot = network.depots().front().id;
        CHECK(network.assign_depot(circular, depot) && network.assign_trainsets(circular, 2U));
        CHECK(network.service_opening_status(circular).ready());
        CHECK(network.set_service_state(circular, RailOperatingState::Active));
        // The origin of a circular service can never become a pass.
        CHECK(!network.set_station_stop(circular, loop.first_station, false));
        const std::array<std::uint8_t, 3U> no_origin{0U, 1U, 1U};
        CHECK(!network.set_service_pattern(circular, no_origin));
        // Another station may pass (all of its visits) and stop again.
        CHECK(network.set_station_stop(circular, loop.middle_station, false));
        CHECK(network.services().back().stopping_pattern[2] == false);
        CHECK(!network.set_station_stop(circular, loop.last_station, false)); // would leave one stop
        CHECK(network.set_station_stop(circular, loop.middle_station, true));
        CHECK(!network.set_station_stop(circular, 9999U, true));
        network.tick(1U);
        const auto find_circular = [&]() -> const metroplex::rail::RailService& {
            return *std::find_if(network.services().begin(), network.services().end(),
                [circular](const auto& service) { return service.id == circular; });
        };
        {
            const auto& service = find_circular();
            CHECK(service.circular && service.cycle_time_minutes > 0.0);
            // One loop: forward arrivals per stop (origin first, not repeated),
            // no backward shuttle timing, origin dwell as the holding point.
            CHECK(service.forward_arrivals.size() == 3U && service.backward_arrivals.empty());
            CHECK(service.forward_arrivals[0] == 0.0 && service.forward_arrivals[1] > 0.0 &&
                service.forward_arrivals[2] > service.forward_arrivals[1]);
            CHECK(service.journey_minutes > service.forward_arrivals[2] &&
                service.cycle_time_minutes > service.journey_minutes);
            CHECK(service.frequency_per_hour > 0.0);
        }
        const RailVehicleMotionSpec loop_motion{40.0, 120.0, 3.0, 5.0};
        RailVehicleRuntime cycle(runtime_config());
        CHECK(cycle.bind_service(network, circular, loop_motion).success());
        CHECK(cycle.states().size() == 2U);
        for (const auto& state : cycle.states()) CHECK(state.travelling_forward);
        std::array<unsigned, 2U> wraps{};
        std::array<std::size_t, 2U> previous_index{cycle.states()[0].route_index, cycle.states()[1].route_index};
        bool dwelt_at_terminal = false;
        bool dwelt_at_middle = false;
        for (unsigned tick = 0U; tick < 20000U && (wraps[0] < 2U || wraps[1] < 2U); ++tick) {
            CHECK(cycle.tick(network).invalid_vehicles == 0U);
            for (std::size_t vehicle = 0U; vehicle < 2U; ++vehicle) {
                const auto& state = cycle.states()[vehicle];
                const auto& pose = cycle.poses()[vehicle];
                CHECK(pose.valid && state.travelling_forward);
                if (state.route_index < previous_index[vehicle]) ++wraps[vehicle];
                previous_index[vehicle] = state.route_index;
                if (pose.dwelling && pose.station_id == loop.last_station) dwelt_at_terminal = true;
                if (pose.dwelling && pose.station_id == loop.middle_station) dwelt_at_middle = true;
                // Cars behind the head stay on the route (no fold-back at 高尾).
                const auto tail = cycle.pose_at_formation_offset(network, vehicle,
                    -loop_motion.train_length_metres);
                CHECK(tail.has_value() && tail->x >= -loop_motion.train_length_metres - 1.0 &&
                    tail->x <= 200.0 + loop_motion.train_length_metres + 1.0);
            }
        }
        CHECK(wraps[0] >= 2U && wraps[1] >= 2U);
        CHECK(dwelt_at_terminal && dwelt_at_middle);

        // Persistence of the route-sheet fields (in-memory capture/restore).
        CHECK(network.set_service_reservation_factor(circular, 4U));
        CHECK(network.set_service_vehicle(circular, "mtpx_1326", 3U) ==
            metroplex::rail::RailServiceVehicleStatus::Applied);
        RailNetwork restored;
        CHECK(restored.restore_persistent_state(network.capture_persistent_state()));
        CHECK(restored.state_hash() == network.state_hash());
        const auto restored_service = std::find_if(restored.services().begin(), restored.services().end(),
            [circular](const auto& service) { return service.id == circular; });
        CHECK(restored_service != restored.services().end() && restored_service->circular &&
            restored_service->reservation_factor == 4U && restored_service->vehicle_type == "mtpx_1326" &&
            restored_service->car_count == 3U);
    }

    // Route sheet 上り/下り buttons: a visit's track cycles to the next track of
    // that station that can be routed; the route is rebuilt with it.
    {
        auto y_terrain = make_flat_terrain();
        (void)y_terrain.update_residency(250.0, 150.0, 20U);
        RailNetwork network;
        const auto a = network.add_station(0.0, 150.0, "Y A", y_terrain);
        const auto b = network.add_station(400.0, 150.0, "Y B", y_terrain);
        CHECK(a != 0U && b != 0U);
        const auto y_ports_a = network.station_ports(a);
        const auto y_ports_b = network.station_ports(b);
        CHECK(y_ports_a.size() == 4U && y_ports_b.size() == 4U);
        // Both tracks of each station meet at a junction between them.
        const double junction_x = 200.0, junction_z = 150.0;
        CHECK(network.build_track({y_ports_a[1].x, y_ports_a[1].z, junction_x, junction_z}, y_terrain).success());
        CHECK(network.build_track({y_ports_a[3].x, y_ports_a[3].z, junction_x, junction_z}, y_terrain).success());
        CHECK(network.build_track({junction_x, junction_z, y_ports_b[0].x, y_ports_b[0].z}, y_terrain).success());
        const auto b_track_one = network.build_track({junction_x, junction_z, y_ports_b[2].x, y_ports_b[2].z}, y_terrain);
        CHECK(b_track_one.success());
        const auto y_stops_a = network.station_stops(a);
        const auto y_stops_b = network.station_stops(b);
        CHECK(y_stops_a.size() == 2U && y_stops_b.size() == 2U);
        const std::vector<RailServiceStop> points{
            {a, y_stops_a[0].node_id, 0U, y_stops_a[0].track_index},
            {b, y_stops_b[0].node_id, 0U, y_stops_b[0].track_index}};
        const auto route = network.route_for_stop_points(points, true);
        CHECK(!route.empty());
        const auto service = network.create_circular_service("Y loop", RailServiceType::Local, points, route);
        CHECK(service != 0U);
        const auto stop_track = [&](std::size_t index) {
            return network.services().front().stop_points[index].track_index;
        };
        using metroplex::rail::RailStopPlatformStatus;
        CHECK(network.set_stop_platform(service, 1U, 1) == RailStopPlatformStatus::Applied);
        CHECK(stop_track(1U) == 1U && network.services().front().stop_points[1].stop_node_id == y_stops_b[1].node_id);
        CHECK(network.services().front().stops.size() == 2U &&
            network.services().front().stopping_pattern.size() == 2U &&
            network.services().front().route_edges == network.route_for_stop_points(
                network.services().front().stop_points, true));
        CHECK(network.set_stop_platform(service, 1U, 1) == RailStopPlatformStatus::Applied);
        CHECK(stop_track(1U) == 0U); // wraps round
        CHECK(network.set_stop_platform(service, 1U, -1) == RailStopPlatformStatus::Applied);
        CHECK(stop_track(1U) == 1U);
        CHECK(network.set_stop_platform(service, 0U, 1) == RailStopPlatformStatus::Applied);
        CHECK(stop_track(0U) == 1U);
        CHECK(network.set_stop_platform(service, 5U, 1) == RailStopPlatformStatus::StopMissing);
        CHECK(network.set_stop_platform(9999U, 0U, 1) == RailStopPlatformStatus::ServiceMissing);
        // Disconnect B's track one: the only other track can no longer be
        // routed, so cycling B is rejected and the service is unchanged.
        CHECK(network.set_stop_platform(service, 1U, 1) == RailStopPlatformStatus::Applied);
        CHECK(stop_track(1U) == 0U);
        CHECK(network.remove_edge(b_track_one.edge));
        const auto before = network.services().front().stop_points;
        CHECK(network.set_stop_platform(service, 1U, 1) == RailStopPlatformStatus::NoRoutableTrack);
        CHECK(network.services().front().stop_points == before);
    }

    // Vehicle catalog: unique ids, every formation fits a preset platform
    // length, and a selected vehicle drives motion and capacity.
    {
        using namespace metroplex::rail;
        const auto types = rail_vehicle_types();
        CHECK(!types.empty() && find_rail_vehicle_type(generic_commuter_vehicle_type_id) != nullptr &&
            find_rail_vehicle_type(mtpx_1326_vehicle_type_id) != nullptr);
        CHECK(find_rail_vehicle_type("unknown") == nullptr);
        constexpr std::array<double, 5U> platform_presets{65.0, 165.0, 205.0, 245.0, 305.0};
        for (std::size_t index = 0U; index < types.size(); ++index) {
            const auto& spec = types[index];
            CHECK(!spec.id.empty() && !spec.name_ja.empty() && !spec.name_en.empty() &&
                !spec.label_ja.empty() && !spec.label_en.empty() && !spec.car_counts.empty());
            CHECK(rail_vehicle_supports_cars(spec, spec.default_cars));
            CHECK(spec.capacity_per_car > 0U && spec.maximum_speed_kmh > 0.0 &&
                spec.acceleration_metres_per_second_squared > 0.0 &&
                spec.deceleration_metres_per_second_squared > 0.0 &&
                spec.car_pitch_metres >= spec.car_body_metres && spec.car_body_metres > 0.0);
            for (std::size_t other = index + 1U; other < types.size(); ++other)
                CHECK(types[other].id != spec.id);
            for (const auto cars : spec.car_counts) {
                const auto length = rail_vehicle_formation_length(spec, cars);
                CHECK(std::any_of(platform_presets.begin(), platform_presets.end(),
                    [length](double platform) { return length <= platform + 1.0e-6; }));
            }
        }
        // The generic stock is the historic default formation exactly.
        const auto& generic = *find_rail_vehicle_type(generic_commuter_vehicle_type_id);
        CHECK(rail_vehicle_motion(generic, 3U).train_length_metres ==
            default_rail_service_motion_spec.train_length_metres);
        const auto& mtpx = *find_rail_vehicle_type(mtpx_1326_vehicle_type_id);
        for (const auto cars : {3U, 6U, 8U, 10U}) {
            CHECK(rail_vehicle_supports_cars(mtpx, cars));
            CHECK(nearly_equal(rail_vehicle_formation_length(mtpx, cars), cars * 20.20));
        }
        CHECK(!rail_vehicle_supports_cars(mtpx, 5U));

        auto vehicle_line = make_linear_network(terrain);
        auto& network = vehicle_line.network;
        CHECK(network.set_service_vehicle(vehicle_line.service, "missing", 3U) ==
            RailServiceVehicleStatus::UnknownVehicleType);
        CHECK(network.set_service_vehicle(vehicle_line.service, "mtpx_1326", 5U) ==
            RailServiceVehicleStatus::UnsupportedCarCount);
        // LegacyCompact platforms do not limit length, so a running service
        // may switch stock; the runtime rebinds the new formation.
        CHECK(network.set_service_vehicle(vehicle_line.service, "mtpx_1326", 6U) ==
            RailServiceVehicleStatus::Applied);
        const auto& service = network.services().front();
        CHECK(service.vehicle_type == "mtpx_1326" && service.car_count == 6U &&
            service.vehicle_capacity == 6U * mtpx.capacity_per_car &&
            nearly_equal(service.motion.train_length_metres, 6U * 20.20));
        CHECK(mtpx_formation_cars(service) == 6U);
        // Legacy setFormation of an exact catalog formation adopts it.
        CHECK(network.set_service_formation(vehicle_line.service, mtpx_formation_motion(8U), 640U));
        CHECK(network.services().front().car_count == 8U);
        // A short stopping platform rejects a longer formation while running.
        auto short_line = make_linear_network(terrain, false, true);
        CHECK(short_line.network.set_service_vehicle(short_line.service, "mtpx_1326", 10U) ==
            RailServiceVehicleStatus::PlatformTooShortWhileRunning);
        CHECK(short_line.network.set_service_state(short_line.service, RailOperatingState::Suspended));
        CHECK(short_line.network.set_service_vehicle(short_line.service, "mtpx_1326", 10U) ==
            RailServiceVehicleStatus::Applied);
        CHECK(short_line.network.service_opening_status(short_line.service).status ==
            RailServiceOpeningStatus::PlatformTooShortForFormation);
        CHECK(rail_service_issue_text(RailServiceOpeningStatus::PlatformTooShortForFormation).code ==
            "PlatformTooShortForFormation");
        CHECK(rail_service_issue_text(RailServiceOpeningStatus::DepotMissing).code == "NoDepot");
        CHECK(rail_service_issue_text(RailServiceOpeningStatus::RouteDisconnected).code == "Unroutable");
    }

    // Track reservation factor (線路確保係数): clamp, and a weighted share of
    // an over-subscribed shared edge.
    {
        auto shared = make_linear_network(terrain);
        auto& network = shared.network;
        CHECK(network.set_service_reservation_factor(shared.service, 0U));
        CHECK(network.services().front().reservation_factor == 1U);
        CHECK(network.set_service_reservation_factor(shared.service, 99U));
        CHECK(network.services().front().reservation_factor == 10U);
        CHECK(!network.set_service_reservation_factor(9999U, 2U));
        const auto second = network.duplicate_service(shared.service);
        CHECK(second != 0U);
        CHECK(network.set_service_reservation_factor(shared.service, 3U));
        CHECK(network.set_service_reservation_factor(second, 1U));
        CHECK(network.assign_trainsets(shared.service, 4U) && network.assign_trainsets(second, 4U));
        CHECK(network.set_service_state(second, RailOperatingState::Active));
        network.tick(1U);
        // Each type alone would fill the shared edges (24 paths/h), so the
        // edge is divided 3:1 by the factors instead of first come.
        const double edge_capacity = metroplex::rail::RailEdge{}.capacity_paths_per_hour;
        const auto first_share = network.services()[0].frequency_per_hour;
        const auto second_share = network.services()[1].frequency_per_hour;
        CHECK(nearly_equal(first_share + second_share, edge_capacity, 1.0e-6));
        CHECK(nearly_equal(first_share, 3.0 * second_share, 1.0e-6));
        // Equal factors share equally.
        CHECK(network.set_service_reservation_factor(shared.service, 1U));
        network.tick(2U);
        CHECK(nearly_equal(network.services()[0].frequency_per_hour,
            network.services()[1].frequency_per_hour, 1.0e-6));
    }

    return 0;
}
