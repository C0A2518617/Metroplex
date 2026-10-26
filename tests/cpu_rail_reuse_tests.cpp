#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace rail = metroplex::rail;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class... Values>
void fields(std::ostream& out, const Values&... values) {
    ((out << values << ' '), ...);
    out << '\n';
}

// Field-wise serialization deliberately excludes native padding and timing.
// --dump-equivalence is also compiled against the unchanged public headers
// and baseline engine archive to compare the complete trace byte for byte.
void serialize_runtime(std::ostream& out, const rail::RailVehicleRuntime& runtime) {
    const auto saved = runtime.capture_persistent_state();
    fields(out, saved.bindings.size(), saved.vehicles.size());
    for (const auto& binding : saved.bindings) {
        fields(out, binding.service_id, binding.trainsets, binding.motion.train_length_metres,
            binding.motion.maximum_speed_kmh, binding.motion.acceleration_metres_per_second_squared,
            binding.motion.deceleration_metres_per_second_squared);
    }
    for (const auto& state : saved.vehicles) {
        fields(out, state.service_id, state.trainset_index, state.route_index,
            state.metres_along_route_edge, state.speed_metres_per_second,
            state.movement_authority_metres, state.dwell_remaining_seconds,
            state.dwelling_station_id, state.dwelling_x, state.dwelling_z, state.dwelling_elevation,
            state.fixed_ticks_elapsed, state.travelling_forward, state.terminal_stop_serviced,
            static_cast<unsigned>(state.status));
    }
    for (const auto& pose : runtime.poses()) {
        fields(out, pose.service_id, pose.trainset_index, pose.edge_id, pose.station_id,
            pose.metres_from_edge_origin, pose.x, pose.z, pose.elevation, pose.heading_radians,
            pose.speed_metres_per_second, pose.speed_limit_kmh, pose.movement_authority_metres,
            pose.next_station_id, pose.distance_to_next_station_metres,
            pose.station_stop_error_metres, pose.valid, pose.dwelling, pose.signal_held);
    }
    for (std::size_t index = 0U; index < runtime.states().size(); ++index)
        fields(out, runtime.visual_route_metres(index));
}

struct Fixture {
    rail::RailNetwork network;
    rail::RailServiceId service = 0U;
    rail::RailDepotId depot = 0U;
    std::array<rail::RailStationId, 3U> stations{};
    std::array<std::vector<rail::RailServiceStop>, 2U> stops;
    std::array<std::vector<rail::RailEdgeId>, 2U> routes;
    rail::RailVehicleMotionSpec motion{20.0, 100.0, 3.0, 5.0};

    explicit Fixture(bool modern, double platform_length = 0.0) {
        metroplex::terrain::TerrainConfig config{};
        config.fixture = metroplex::terrain::TerrainFixture::Flat;
        config.water_level = -100.0;
        config.sample_spacing = 8.0;
        metroplex::terrain::TerrainHeightfield terrain(config);
        (void)terrain.update_residency(600.0, 0.0, 4U);
        if (!modern) {
            for (unsigned index = 0U; index < 4U; ++index) {
                const double x = index * 300.0;
                rail::RailTrackPlacementRequest request{};
                request.start_x = x;
                request.end_x = x + 300.0;
                const auto built = network.build_track(request, terrain);
                require(built.success(), "legacy track construction");
                routes[0].push_back(built.edge);
            }
        }
        for (std::size_t index = 0U; index < stations.size(); ++index) {
            stations[index] = network.add_station(static_cast<double>(index) * 600.0,
                0.0, "CPU station", terrain,
                2U, rail::RailElevationMode::Surface, {}, modern ?
                rail::RailStationLayout::LocalThreeCar : rail::RailStationLayout::LegacyCompact,
                0.0, platform_length);
            require(stations[index] != 0U, "station construction");
            for (unsigned track = 0U; track < 2U; ++track) {
                const auto physical = network.station_stop(stations[index], track);
                require(physical.has_value(), "physical stop");
                stops[track].push_back({stations[index], physical->node_id, 0U, track});
            }
        }
        if (modern) {
            for (unsigned track = 0U; track < 2U; ++track) {
                for (std::size_t index = 1U; index < stations.size(); ++index) {
                    const auto from = network.station_port(stations[index - 1U], track, 1U);
                    const auto to = network.station_port(stations[index], track, 0U);
                    require(from.has_value() && to.has_value(), "physical ports");
                    rail::RailTrackPlacementRequest request{};
                    request.start_x = from->x;
                    request.start_z = from->z;
                    request.end_x = to->x;
                    request.end_z = to->z;
                    const auto built = network.build_track(request, terrain);
                    require(built.success(), "modern approach construction");
                    routes[track].push_back(built.edge);
                }
            }
        }
        service = network.create_service("CPU local", rail::RailServiceType::Local,
            stops[0], routes[0]);
        require(service != 0U, "service creation");
        const auto port = network.station_port(stations.front(), 0U, 1U);
        require(port.has_value(), "depot port");
        depot = network.add_depot(modern ? port->x : 0.0, modern ? port->z : 0.0, terrain, 16U);
        require(depot != 0U && network.assign_depot(service, depot), "depot assignment");
        require(network.assign_trainsets(service, 6U), "trainset assignment");
        require(network.set_service_formation(service, motion, 120U), "formation assignment");
        require(network.set_service_state(service, rail::RailOperatingState::Active), "activation");
    }
};

rail::RailVehicleRuntimeConfig runtime_config() {
    rail::RailVehicleRuntimeConfig result{};
    result.fixed_tick_seconds = 0.25;
    result.station_dwell_seconds = 0.5;
    return result;
}

void serialize_opening(std::ostream& out, const Fixture& fixture) {
    const auto opening = fixture.network.service_opening_status(fixture.service);
    fields(out, "opening", static_cast<unsigned>(opening.status), opening.service_id,
        opening.edge_id, opening.station_id, opening.required_metres, opening.available_metres);
}

void snapshot(std::ostream& out, std::string_view label, const Fixture& fixture,
    const rail::RailVehicleRuntime& runtime, const rail::RailVehicleTickResult& tick = {}) {
    fields(out, label, fixture.network.state_hash(), runtime.binding_revision(),
        tick.running_vehicles, tick.dwelling_vehicles, tick.signal_held_vehicles,
        tick.inactive_vehicles, tick.invalid_vehicles, tick.transition_limited_vehicles,
        tick.comparable_train_pairs, tick.minimum_train_clearance_metres);
    serialize_runtime(out, runtime);
}

template<class Edit>
void edit_network(Fixture& fixture, Edit edit) {
    auto state = fixture.network.capture_persistent_state();
    edit(state);
    std::string error;
    if (!fixture.network.restore_persistent_state(state, &error))
        throw std::runtime_error("network restore: " + error);
}

void run_mutations(std::ostream& out, bool modern) {
    Fixture fixture(modern);
    fields(out, "fixture", modern);
    rail::RailVehicleRuntime runtime(runtime_config());
    require(runtime.bind_service(fixture.network, fixture.service, fixture.motion).success(), "initial bind");
    require(fixture.network.service_opening_status(fixture.service).ready(), "initial opening");
    const auto hash = fixture.network.state_hash();
    serialize_opening(out, fixture);
    serialize_opening(out, fixture);
    require(fixture.network.state_hash() == hash, "opening must be read only");
    snapshot(out, "bound", fixture, runtime);
    for (unsigned tick = 0U; tick < 80U; ++tick) {
        const auto result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 0U, "unchanged route validity");
        snapshot(out, "steady", fixture, runtime, result);
    }

    // Save/load uses the same authoritative graph and complete vehicle state.
    rail::RailVehicleRuntime restored(runtime_config());
    require(restored.restore_persistent_state(fixture.network, runtime.capture_persistent_state()),
        "runtime restore");
    for (unsigned tick = 0U; tick < 8U; ++tick) {
        const auto result = runtime.tick(fixture.network);
        (void)restored.tick(fixture.network);
        std::ostringstream actual, expected;
        actual << std::hexfloat;
        expected << std::hexfloat;
        serialize_runtime(actual, runtime);
        serialize_runtime(expected, restored);
        require(actual.str() == expected.str(), "restored states and poses diverged");
        snapshot(out, "restored", fixture, runtime, result);
    }

    auto revision = runtime.binding_revision();
    edit_network(fixture, [&](auto& state) {
        for (auto& edge : state.edges)
            if (edge.id == fixture.routes[0].front()) edge.maximum_speed_kmh = 9.0;
    });
    auto result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 0U && runtime.binding_revision() == revision + 1U,
        "speed edit must rebuild once for all trains");
    snapshot(out, "speed", fixture, runtime, result);
    result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 0U && runtime.binding_revision() == revision + 1U,
        "next tick must not rebuild again");
    snapshot(out, "after-speed", fixture, runtime, result);

    if (modern) {
        revision = runtime.binding_revision();
        edit_network(fixture, [&](auto& state) {
            state.services.front().route_edges = fixture.routes[1];
            state.services.front().stop_points = fixture.stops[1];
        });
        result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 0U && runtime.binding_revision() == revision + 1U,
            "platform edit must rebuild once");
        const auto stop = fixture.network.station_stop(fixture.stations.front(), 1U);
        require(stop.has_value() && runtime.poses().front().dwelling &&
            std::abs(runtime.poses().front().z - stop->z) < 1.0e-8, "selected platform pose");
        snapshot(out, "platform", fixture, runtime, result);
    }

    require(fixture.network.set_service_state(fixture.service, rail::RailOperatingState::Suspended),
        "suspend service");
    result = runtime.tick(fixture.network);
    require(result.inactive_vehicles == 6U && result.invalid_vehicles == 0U, "inactive trains");
    snapshot(out, "inactive", fixture, runtime, result);
    require(fixture.network.set_service_state(fixture.service, rail::RailOperatingState::Active),
        "resume service");
    result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 0U && result.inactive_vehicles == 0U, "resumed trains");
    snapshot(out, "resumed", fixture, runtime, result);

    const auto valid = fixture.network.capture_persistent_state();
    revision = runtime.binding_revision();
    edit_network(fixture, [&](auto& state) {
        const auto selected_edge = state.services.front().route_edges.front();
        for (auto& edge : state.edges) if (edge.id == selected_edge) edge.enabled = false;
    });
    serialize_opening(out, fixture);
    for (unsigned tick = 0U; tick < 3U; ++tick) {
        result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 6U && runtime.binding_revision() == revision,
            "failed rebuild must invalidate every old train on every tick");
        require(std::none_of(runtime.poses().begin(), runtime.poses().end(),
            [](const auto& pose) { return pose.valid; }), "invalid route pose");
        snapshot(out, "disabled", fixture, runtime, result);
    }
    require(fixture.network.restore_persistent_state(valid), "restore enabled graph");
    result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 0U, "valid graph recovers next tick");
    snapshot(out, "reenabled", fixture, runtime, result);

    require(runtime.remove_trainset(fixture.network, fixture.service, 2U), "remove consist");
    result = runtime.tick(fixture.network);
    require(runtime.states().size() == 5U && result.invalid_vehicles == 0U, "remaining consists");
    require(std::none_of(runtime.states().begin(), runtime.states().end(),
        [](const auto& state) { return state.trainset_index == 2U; }), "stable consist identities");
    snapshot(out, "removed-consist", fixture, runtime, result);

    const auto selected_edge = fixture.network.services().front().route_edges.front();
    require(fixture.network.remove_edge(selected_edge), "remove public track");
    serialize_opening(out, fixture);
    result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 5U, "removed track invalidates all survivors");
    snapshot(out, "removed-track", fixture, runtime, result);
    require(fixture.network.remove_service(fixture.service), "cancel service");
    result = runtime.tick(fixture.network);
    require(result.invalid_vehicles == 5U, "missing service invalidates trains");
    snapshot(out, "cancelled", fixture, runtime, result);
}

void run_preflight(std::ostream& out, bool modern) {
    Fixture fixture(modern);
    const auto original = fixture.network.capture_persistent_state();
    auto bind = [&] {
        rail::RailVehicleRuntime runtime(runtime_config());
        const auto result = runtime.bind_service(fixture.network, fixture.service, fixture.motion);
        fields(out, "bind", static_cast<unsigned>(result.status), result.route_index,
            result.edge_id, result.station_id, result.required_metres, result.available_metres);
        serialize_runtime(out, runtime);
        serialize_opening(out, fixture);
        return result.status;
    };
    require(bind() == rail::RailVehicleBindStatus::Valid, "valid preflight");

    auto long_motion = fixture.motion;
    long_motion.train_length_metres = 100.0;
    require(fixture.network.set_service_formation(fixture.service, long_motion, 300U), "long formation");
    rail::RailVehicleRuntime long_runtime(runtime_config());
    const auto long_bind = long_runtime.bind_service(fixture.network, fixture.service, long_motion);
    require(long_bind.success() == !modern, "modern platform envelope and legacy exemption");
    fields(out, "formation", static_cast<unsigned>(long_bind.status));
    serialize_opening(out, fixture);
    require(fixture.network.restore_persistent_state(original), "restore formation");

    edit_network(fixture, [](auto& state) { state.depots.front().enabled = false; });
    require(fixture.network.service_opening_status(fixture.service).status ==
        rail::RailServiceOpeningStatus::DepotDisabled, "disabled depot opening");
    require(bind() == rail::RailVehicleBindStatus::Valid, "bind preserves depot-independent contract");
    require(fixture.network.restore_persistent_state(original), "restore depot");

    edit_network(fixture, [](auto& state) {
        state.services.front().stopping_pattern[1U] = false;
    });
    require(bind() == rail::RailVehicleBindStatus::Valid, "passing intermediate station");
    require(fixture.network.restore_persistent_state(original), "restore pattern");

    edit_network(fixture, [](auto& state) { state.services.front().stop_points.clear(); });
    require(bind() == rail::RailVehicleBindStatus::Valid, "migrated station-only stops");
    require(fixture.network.restore_persistent_state(original), "restore selected stops");

    if (modern) {
        edit_network(fixture, [&](auto& state) {
            state.services.front().stop_points = fixture.stops[1];
        });
        require(bind() == rail::RailVehicleBindStatus::RouteDisconnected, "reject wrong platform route");
    }
}

void run_internal_track_restore(std::ostream& out, bool modern) {
    Fixture fixture(modern);
    rail::RailVehicleRuntime runtime(runtime_config());
    require(runtime.bind_service(fixture.network, fixture.service, fixture.motion).success(), "internal bind");
    // Restore repairs station-internal track as structural topology. Preserve
    // that behavior when a save marked a terminal's platform halves disabled.
    edit_network(fixture, [&](auto& state) {
        bool disabled = false;
        for (auto& edge : state.edges) {
            if (edge.station_internal && edge.station_id == fixture.stations.front() &&
                edge.station_track_index == 0U) {
                edge.enabled = false;
                disabled = true;
            }
        }
        require(disabled, "station-internal track exists");
    });
    const auto revision = runtime.binding_revision();
    for (unsigned tick = 0U; tick < 2U; ++tick) {
        const auto result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 0U && runtime.binding_revision() == revision,
            "restored internal topology must retain valid plan");
        snapshot(out, "internal-restored", fixture, runtime, result);
    }
    serialize_opening(out, fixture);
}

void run_platform_shrink(std::ostream& out) {
    Fixture fixture(true, 165.0);
    auto motion = fixture.motion;
    motion.train_length_metres = 100.0;
    require(fixture.network.set_service_formation(fixture.service, motion, 300U), "long valid formation");
    rail::RailVehicleRuntime runtime(runtime_config());
    require(runtime.bind_service(fixture.network, fixture.service, motion).success(), "long platform bind");
    snapshot(out, "long-platform", fixture, runtime);
    const auto revision = runtime.binding_revision();
    edit_network(fixture, [](auto& state) { state.stations[1U].platform_length_metres = 65.0; });
    serialize_opening(out, fixture);
    for (unsigned tick = 0U; tick < 2U; ++tick) {
        const auto result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 6U && runtime.binding_revision() == revision,
            "shortened platform rejects old formation for every train");
        snapshot(out, "short-platform", fixture, runtime, result);
    }
}

void run_multiple_plans(std::ostream& out) {
    Fixture fixture(true);
    const auto second = fixture.network.create_service("Parallel local", rail::RailServiceType::Local,
        fixture.stops[1], fixture.routes[1]);
    require(second != 0U && fixture.network.assign_depot(second, fixture.depot) &&
        fixture.network.assign_trainsets(second, 2U) &&
        fixture.network.set_service_formation(second, fixture.motion, 120U) &&
        fixture.network.set_service_state(second, rail::RailOperatingState::Active), "second service");
    rail::RailVehicleRuntime runtime(runtime_config());
    require(runtime.bind_service(fixture.network, fixture.service, fixture.motion).success() &&
        runtime.bind_service(fixture.network, second, fixture.motion).success(), "two plan bindings");
    (void)runtime.tick(fixture.network);
    snapshot(out, "two-plans", fixture, runtime);
    edit_network(fixture, [&](auto& state) {
        for (auto& edge : state.edges)
            if (edge.id == fixture.routes[0].front()) edge.enabled = false;
    });
    for (unsigned tick = 0U; tick < 3U; ++tick) {
        const auto result = runtime.tick(fixture.network);
        require(result.invalid_vehicles == 6U && result.inactive_vehicles == 0U &&
            runtime.poses().size() == 8U, "validation must remain per plan");
        for (std::size_t index = 0U; index < runtime.states().size(); ++index) {
            const bool valid = runtime.states()[index].service_id == second;
            require(runtime.poses()[index].valid == valid, "parallel plan keeps valid poses");
        }
        snapshot(out, "one-plan-invalid", fixture, runtime, result);
    }
}

std::string trace() {
    std::ostringstream out;
    out << std::hexfloat;
    for (const bool modern : {false, true}) {
        run_mutations(out, modern);
        run_preflight(out, modern);
        run_internal_track_restore(out, modern);
    }
    run_platform_shrink(out);
    run_multiple_plans(out);
    return out.str();
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto actual = trace();
        require(actual == trace(), "repeated run must serialize identically");
        if (argc == 2 && std::string_view(argv[1]) == "--dump-equivalence") {
            std::cout << actual;
        } else {
            std::uint64_t hash = 14695981039346656037ULL;
            for (const unsigned char byte : actual) hash = (hash ^ byte) * 1099511628211ULL;
            std::cout << "rail reuse checks passed; serialized_bytes=" << actual.size()
                << "; trace_hash=" << hash << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "rail reuse check failed: " << error.what() << '\n';
        return 1;
    }
}
