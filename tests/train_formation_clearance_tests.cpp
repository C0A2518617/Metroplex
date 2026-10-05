#include "engine/assets/asset_builder.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/train_builder.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace metroplex;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << ": " << #expression << '\n'; \
    return 1; \
} } while (false)

bool nearly_equal(double left, double right) {
    return std::abs(left - right) < 1.0e-9;
}

assets::AssetRevision vehicle_asset() {
    return {assets::make_test_asset_uuid(42U), 1U};
}

rail::TrainDocument make_formation(std::size_t count, double car_length) {
    rail::TrainDocument train{"Clearance test", {}};
    for (std::size_t index = 0U; index < count; ++index) {
        train.cars.push_back({vehicle_asset(), car_length, 100U, 120.0,
            1.0, 1.0, index == 0U, "Clearance test"});
    }
    return train;
}

terrain::TerrainHeightfield make_flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield result(config);
    // Include both 400 m-separated stations and the ten-car terminal throats.
    (void)result.update_residency(200.0, 60.0, 12U);
    return result;
}

rail::RailServiceId make_service(rail::RailNetwork& network,
    const terrain::TerrainHeightfield& terrain, rail::RailStationLayout layout,
    double first_length = 0.0, double second_length = 0.0) {
    const auto first = network.add_station(0.0, 0.0, "A", terrain,
        2U, rail::RailElevationMode::Surface, {}, layout, 0.0, first_length);
    const auto second = network.add_station(400.0, 0.0, "B", terrain,
        2U, rail::RailElevationMode::Surface, {}, layout, 0.0, second_length);
    const auto first_port = network.station_port(first, 0U, 1U);
    const auto second_port = network.station_port(second, 0U, 0U);
    const auto first_stop = network.station_stop(first, 0U);
    const auto second_stop = network.station_stop(second, 0U);
    if (!first || !second || !first_port || !second_port || !first_stop || !second_stop)
        return 0U;
    rail::RailTrackPlacementRequest request{};
    request.start_x = first_port->x;
    request.start_z = first_port->z;
    request.end_x = second_port->x;
    request.end_z = second_port->z;
    const auto track = network.build_track(request, terrain);
    if (!track.success()) return 0U;
    const auto depot = network.add_depot(first_port->x, first_port->z, terrain, 4U);
    const std::vector<rail::RailServiceStop> stops{
        {first, first_stop->node_id, 0U, first_stop->track_index},
        {second, second_stop->node_id, 0U, second_stop->track_index},
    };
    const std::vector<rail::RailEdgeId> route{track.edge};
    const auto service = network.create_service("Clearance service",
        rail::RailServiceType::Local, stops, route);
    if (!service || !depot || !network.assign_depot(service, depot) ||
        !network.assign_trainsets(service, 1U)) return 0U;
    return service;
}

bool mesh_matches_envelope(const rail::TrainDocument& document) {
    const auto mesh = graphics::build_commuter_train_visual(document,
        graphics::RailPresetPlacement{});
    if (mesh.vertices.empty()) return false;
    double minimum = std::numeric_limits<double>::max();
    double maximum = std::numeric_limits<double>::lowest();
    for (const auto& vertex : mesh.vertices) {
        minimum = std::min(minimum, static_cast<double>(vertex.position[0]));
        maximum = std::max(maximum, static_cast<double>(vertex.position[0]));
    }
    // The preview origin remains the first body end, not the coupler end.
    // This catches accidental recentering as well as underreported clearance.
    return std::abs(minimum + rail::train_end_overhang_metres) < 1.0e-4 &&
        std::abs(maximum - rail::train_formation_body_span(document) -
            rail::train_end_overhang_metres) < 1.0e-4 &&
        std::abs(maximum - minimum - rail::train_formation_envelope_length(document)) < 1.0e-4;
}

} // namespace

int main() {
    rail::RailNetwork network;
    rail::TrainRuntimeSpec runtime;
    std::string error;

    // Empty previews have no geometry; a single car has two outer couplers
    // but no inter-car gaps. Body-span placement stays independent of clearance.
    CHECK(rail::train_formation_envelope_length({}) == 0.0);
    CHECK(rail::train_formation_body_span({}) == 0.0);
    const auto single = make_formation(1U, 20.0);
    CHECK(rail::compile_train(single, network, runtime, &error));
    CHECK(nearly_equal(rail::train_formation_body_span(single), 20.0));
    CHECK(nearly_equal(runtime.length, 21.03));
    CHECK(nearly_equal(rail::train_formation_envelope_length(single), runtime.length));
    CHECK(mesh_matches_envelope(single));

    const auto three = make_formation(3U, 20.0);
    CHECK(rail::compile_train(three, network, runtime, &error));
    CHECK(nearly_equal(rail::train_formation_body_span(three), 60.84));
    CHECK(nearly_equal(runtime.length, 61.87));
    CHECK(nearly_equal(rail::train_formation_envelope_length(three), runtime.length));
    CHECK(runtime.capacity == 300U);
    CHECK(nearly_equal(rail::make_rail_vehicle_motion_spec(runtime).train_length_metres,
        runtime.length));
    CHECK(mesh_matches_envelope(three));

    auto ten = make_formation(10U, 20.0);
    ten.trainsets = 4U;
    CHECK(rail::compile_train(ten, network, runtime, &error));
    CHECK(nearly_equal(rail::train_formation_body_span(ten), 203.78));
    CHECK(nearly_equal(runtime.length, 204.81));
    CHECK(nearly_equal(rail::train_formation_envelope_length(ten), runtime.length));
    CHECK(runtime.capacity == 1000U && runtime.trainsets == 4U);
    CHECK(mesh_matches_envelope(ten));

    const auto preset = rail::make_orange_line_commuter_preset(vehicle_asset());
    CHECK(rail::compile_train(preset, network, runtime, &error));
    CHECK(nearly_equal(rail::train_formation_body_span(preset), 198.92));
    CHECK(nearly_equal(runtime.length, 199.95));
    CHECK(nearly_equal(rail::train_formation_envelope_length(preset), runtime.length));
    CHECK(nearly_equal(runtime.length - 195.14,
        9.0 * rail::train_coupling_gap_metres + 2.0 * rail::train_end_overhang_metres));
    CHECK(mesh_matches_envelope(preset));
    CHECK(nearly_equal(rail::default_rail_service_motion_spec.train_length_metres, 59.92));

    // Use a real, connected service so its only opening failure is clearance.
    // This valid custom formation has a body span of exactly 65 m. Its outer
    // couplers take the physical envelope past the 65 m platform limit.
    auto terrain = make_flat_terrain();
    CHECK(terrain.sample_height(-104.0, -10.4) && terrain.sample_height(504.0, -10.4));
    const auto service = make_service(network, terrain, rail::RailStationLayout::LocalThreeCar);
    CHECK(service != 0U);
    const auto first_station = network.stations().front().id;

    auto near_limit = make_formation(3U, (65.0 - 0.84) / 3.0);
    CHECK(nearly_equal(rail::train_formation_body_span(near_limit), 65.0));
    near_limit.service_id = service;
    CHECK(rail::validate_train(near_limit, &error));
    CHECK(rail::compile_train(near_limit, network, runtime, &error));
    CHECK(nearly_equal(runtime.length, 66.03));
    CHECK(mesh_matches_envelope(near_limit));
    const auto near_limit_runtime = runtime;
    CHECK(rail::bind_train(network, runtime, &error));
    const auto rejected = network.service_opening_status(service);
    CHECK(rejected.status == rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
    CHECK(rejected.station_id == first_station);
    CHECK(nearly_equal(rejected.required_metres, 66.03));
    CHECK(nearly_equal(rejected.available_metres, 65.0));
    rail::RailVehicleRuntime vehicles;
    const auto direct_rejected = vehicles.bind_train(network, runtime);
    CHECK(direct_rejected.status == rail::RailVehicleBindStatus::PlatformTooShortForFormation);
    CHECK(direct_rejected.station_id == first_station);
    CHECK(nearly_equal(direct_rejected.required_metres, 66.03));
    CHECK(nearly_equal(direct_rejected.available_metres, 65.0));
    CHECK(vehicles.states().empty());
    CHECK(vehicles.bind_service(network, service,
        rail::make_rail_vehicle_motion_spec(runtime)).status ==
        rail::RailVehicleBindStatus::PlatformTooShortForFormation);

    // A normally sized formation still passes the same fully connected route.
    auto fitting = three;
    fitting.service_id = service;
    CHECK(rail::compile_train(fitting, network, runtime, &error));
    CHECK(rail::bind_train(network, runtime, &error));
    CHECK(network.service_opening_status(service).ready());
    CHECK(vehicles.bind_train(network, runtime).success());
    CHECK(vehicles.states().size() == 1U);
    const auto binding_revision = vehicles.binding_revision();
    // Direct authored binding uses its own motion, not the shorter shared
    // service motion, and a failed replacement retains the previous consist.
    CHECK(vehicles.bind_train(network, near_limit_runtime).status ==
        rail::RailVehicleBindStatus::PlatformTooShortForFormation);
    CHECK(vehicles.binding_revision() == binding_revision && vehicles.states().size() == 1U);

    auto exact_limit = make_formation(3U, (65.0 - 0.84 - 1.03) / 3.0);
    exact_limit.service_id = service;
    CHECK(rail::compile_train(exact_limit, network, runtime, &error));
    CHECK(nearly_equal(runtime.length, 65.0));
    CHECK(mesh_matches_envelope(exact_limit));
    CHECK(rail::bind_train(network, runtime, &error));
    CHECK(network.service_opening_status(service).ready());
    CHECK(vehicles.bind_train(network, runtime).success());
    CHECK(network.validate_invariants());

    // Independent length on the same two-track layout admits the physical
    // 15-car envelope only when every stop fits, including the terminal.
    for (const auto cars : {3U,8U,10U,12U,15U}) {
        const double length=rail::rail_station_platform_length_for_cars(cars);
        rail::RailNetwork expanded;
        const auto expanded_service=make_service(expanded,terrain,
            rail::RailStationLayout::LocalThreeCar,length,length);
        CHECK(expanded_service!=0U);
        auto formation=make_formation(cars,19.35);
        formation.service_id=expanded_service;
        rail::TrainRuntimeSpec expanded_runtime;
        CHECK(rail::compile_train(formation,expanded,expanded_runtime,&error));
        CHECK(expanded_runtime.length<length);
        CHECK(rail::bind_train(expanded,expanded_runtime,&error));
        CHECK(expanded.service_opening_status(expanded_service).ready());
        rail::RailVehicleRuntime expanded_vehicles;
        CHECK(expanded_vehicles.bind_train(expanded,expanded_runtime).success());
        CHECK(expanded.validate_invariants());
    }
    rail::RailNetwork mismatched;
    const auto mismatched_service=make_service(mismatched,terrain,
        rail::RailStationLayout::LocalThreeCar,305.0,245.0);
    CHECK(mismatched_service!=0U);
    rail::RailVehicleRuntime mismatched_vehicles;
    const rail::RailVehicleMotionSpec fifteen_car_motion{297.16,100,1,1.3};
    const auto mismatched_result=mismatched_vehicles.bind_service(mismatched,
        mismatched_service,fifteen_car_motion);
    CHECK(mismatched_result.status==rail::RailVehicleBindStatus::PlatformTooShortForFormation);
    CHECK(nearly_equal(mismatched_result.available_metres,245.0));
    CHECK(mismatched_vehicles.states().empty());

    // A rebuilt authored document remains authoritative when restoring old
    // body-only/gap-only bindings, or a crafted undersized saved motion.
    // Restoring must retain the saved vehicle position instead of rebinding
    // it at the departure platform or shifting centres by the end overhang.
    rail::RailNetwork authored_network;
    const auto authored_service = make_service(authored_network, terrain,
        rail::RailStationLayout::CentralTenCar);
    CHECK(authored_service != 0U);
    CHECK(authored_network.set_service_state(authored_service,
        rail::RailOperatingState::Active));
    app::RailVerticalSliceRuntime authored;
    CHECK(authored.restore_generated_train(vehicle_asset(), authored_service,
        authored_network, &error));
    CHECK(authored.train_visible() && authored.train_poses().size() == 1U);
    graphics::RoadRenderMesh centered_mesh;
    CHECK(authored.build_train_visuals(centered_mesh, authored_network));
    CHECK(!centered_mesh.vertices.empty());
    double centered_minimum = std::numeric_limits<double>::max();
    double centered_maximum = std::numeric_limits<double>::lowest();
    for (const auto& vertex : centered_mesh.vertices) {
        centered_minimum = std::min(centered_minimum, static_cast<double>(vertex.position[0]));
        centered_maximum = std::max(centered_maximum, static_cast<double>(vertex.position[0]));
    }
    CHECK(std::abs((centered_minimum + centered_maximum) * 0.5 -
        authored.train_poses().front().x) < 1.0e-4);
    CHECK(std::abs(centered_maximum - centered_minimum - 199.95) < 1.0e-4);
    for (std::size_t tick = 0U; tick < 500U; ++tick) authored.tick(authored_network);
    const auto saved = authored.capture_train_runtime_state();
    CHECK(saved && saved->bindings.size() == 1U && saved->vehicles.size() == 1U);
    const auto saved_pose = authored.train_poses().front();
    CHECK(saved->vehicles.front().fixed_ticks_elapsed > 0U);
    for (const double old_length : {195.14, 198.92, 1.0}) {
        auto old_state = *saved;
        old_state.bindings.front().motion.train_length_metres = old_length;
        old_state.bindings.front().motion.maximum_speed_kmh = 99.0;
        old_state.bindings.front().motion.acceleration_metres_per_second_squared = 0.7;
        old_state.bindings.front().motion.deceleration_metres_per_second_squared = 0.9;
        CHECK(authored.restore_train_runtime_state(authored_network, old_state, &error));
        const auto restored = authored.capture_train_runtime_state();
        CHECK(restored && restored->bindings.size() == 1U && restored->vehicles.size() == 1U);
        CHECK(nearly_equal(restored->bindings.front().motion.train_length_metres, 199.95));
        CHECK(nearly_equal(restored->bindings.front().motion.maximum_speed_kmh, 99.0));
        CHECK(nearly_equal(restored->bindings.front().motion.acceleration_metres_per_second_squared, 0.7));
        CHECK(nearly_equal(restored->bindings.front().motion.deceleration_metres_per_second_squared, 0.9));
        CHECK(restored->vehicles.front().route_index == saved->vehicles.front().route_index);
        CHECK(nearly_equal(restored->vehicles.front().metres_along_route_edge,
            saved->vehicles.front().metres_along_route_edge));
        CHECK(restored->vehicles.front().fixed_ticks_elapsed ==
            saved->vehicles.front().fixed_ticks_elapsed);
        CHECK(nearly_equal(authored.train_poses().front().x, saved_pose.x));
        CHECK(nearly_equal(authored.train_poses().front().z, saved_pose.z));
    }
    return 0;
}
