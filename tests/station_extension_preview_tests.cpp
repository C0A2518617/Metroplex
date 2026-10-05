#include "engine/app/station_extension_preview.h"
#include "engine/app/station_extension_ui.h"
#include "engine/ui/player_ui.h"
#include "engine/ui/inspection.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/finance/municipal_finance.h"
#include "engine/land_use/zoning.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <type_traits>

using namespace metroplex;
#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "station extension preview check failed at " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

int main() {
    static_assert(std::is_nothrow_move_assignable_v<rail::RailNetwork>);
    static_assert(std::is_nothrow_move_assignable_v<finance::MunicipalFinanceSystem>);
    static_assert(std::is_copy_constructible_v<land_use::ZoningSystem>);
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.amplitude = 0.0;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0.0, 0.0, 16U);
    rail::RailNetwork network;
    const auto station = network.add_station(0.0, 0.0, "Keep this name", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
    CHECK(station != 0U);
    transport::RoadNetworkSource roads;
    const auto initial_hash = network.state_hash();
    const auto preview = [&](std::uint32_t cars = 8U,
        std::span<const placement::PlacementObstacle> obstacles = {},
        std::span<const rail::RailVehicleState> vehicles = {},
        double cash = 100000.0) {
        return app::preview_station_extension(network, station, cars, terrain,
            roads, obstacles, vehicles, {}, 3600.0, cash);
    };
    const auto ready = preview();
    CHECK(ready.placement.valid && ready.cars == 8U && ready.platform_length == 165.0);
    CHECK(ready.topology_status == rail::RailStationExtensionStatus::Valid);
    CHECK(ready.old_platform_length == 65.0 && ready.cost == 3600.0);
    CHECK(ready.site.footprint.width > 170.0);
    CHECK(network.state_hash() == initial_hash); // Preview never edits or charges.
    {
        // Exercise the same transaction used by the Windows station inspector.
        // Refused/throwing finance must not retain a longer station or consume IDs.
        auto transaction = network;
        double cash = 100000.0;
        double cost = 3600.0;
        bool blocked = false;
        const std::array<placement::PlacementObstacle, 1> obstruction{{{70.0, 0.0, 5.0, 5.0, 0.0}}};
        const auto validate = [&](rail::RailStationId id, std::uint32_t cars) {
            return app::preview_station_extension(transaction, id, cars, terrain, roads,
                blocked ? std::span<const placement::PlacementObstacle>{obstruction} :
                    std::span<const placement::PlacementObstacle>{},
                {}, {}, cost, cash);
        };
        const auto before = app::station_extension_history_signature(transaction);
        unsigned charges = 0U;
        std::string error;
        CHECK(!app::commit_station_extension(transaction, ready, validate,
            [&](double) { ++charges; return false; }, &error));
        CHECK(charges == 1U && !error.empty());
        CHECK(app::station_extension_history_signature(transaction) == before);
        bool threw = false;
        try {
            (void)app::commit_station_extension(transaction, ready, validate,
                [&](double) -> bool { ++charges; throw std::runtime_error("finance failure"); });
        } catch (const std::runtime_error& failure) {
            threw = std::string_view{failure.what()} == "finance failure";
        }
        CHECK(threw && charges == 2U);
        CHECK(app::station_extension_history_signature(transaction) == before);
        const auto pay = [&](double amount) { ++charges; cash -= amount; return true; };
        cash = 100.0;
        CHECK(!app::commit_station_extension(transaction, ready, validate, pay));
        cash = 100000.0;
        blocked = true;
        CHECK(!app::commit_station_extension(transaction, ready, validate, pay));
        blocked = false;
        cost = 4000.0;
        CHECK(!app::commit_station_extension(transaction, ready, validate, pay));
        CHECK(charges == 2U && app::station_extension_history_signature(transaction) == before);
        cost = 3600.0;
        CHECK(app::commit_station_extension(transaction, ready, validate, pay));
        CHECK(charges == 3U && cash == 96400.0);
        CHECK(rail::rail_station_spec(transaction.stations().front()).platform_length == 165.0);
        CHECK(!app::commit_station_extension(transaction, ready, validate, pay));
        CHECK(charges == 3U && cash == 96400.0);
    }
    for (const auto cars : {8U, 10U, 12U, 15U}) CHECK(preview(cars).placement.valid);
    CHECK(!preview(3U).placement.valid); // Equal length and shrinking are not upgrades.
    CHECK(preview(3U).topology_status == rail::RailStationExtensionStatus::NotLonger);
    CHECK(!preview(7U).placement.valid);
    CHECK(preview(8U, {}, {}, 3000.0).placement.reason == "InsufficientFunds");
    CHECK(network.state_hash() == initial_hash);
    for (const auto invalid_cash : {-1.0, std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN()})
        CHECK(preview(8U, {}, {}, invalid_cash).placement.reason == "InsufficientFunds");
    CHECK(preview(8U, {}, {}, 3600.0).placement.valid);
    for (const auto invalid_cost : {-1.0, std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN()})
        CHECK(app::preview_station_extension(network, station, 8U, terrain, roads,
            {}, {}, {}, invalid_cost, 100000.0).placement.reason == "InsufficientFunds");

    const std::array<placement::PlacementObstacle, 1> obstacles{{{70.0, 0.0, 5.0, 5.0, 0.0}}};
    CHECK(preview(8U, obstacles).placement.reason == "Collision");
    CHECK(network.state_hash() == initial_hash);
    CHECK(roads.add_node({1U, {70.0, -50.0}}));
    CHECK(roads.add_node({2U, {70.0, 50.0}}));
    CHECK(roads.add_segment({1U, 1U, 2U}));
    CHECK(preview().placement.reason == "RoadOccupied");
    CHECK(roads.remove_segment(1U));

    transport::RoadSourceSegment overpass{2U, 1U, 2U};
    overpass.grade = transport::RoadGrade::GradeSeparated;
    overpass.elevation_mode = transport::RoadElevationMode::Fixed;
    overpass.fixed_elevation = 6.0;
    CHECK(roads.add_segment(overpass));
    CHECK(preview().placement.reason == "VerticalInfrastructureConflict");
    CHECK(roads.remove_segment(2U));
    const auto high_rail = network.build_track({50.0, 8.0, 78.0, 8.0,
        rail::RailElevationMode::Elevated}, terrain);
    CHECK(high_rail.success());
    CHECK(preview().placement.reason == "VerticalInfrastructureConflict");
    CHECK(network.remove_edge(high_rail.edge));

    // A disabled track beside the running tracks still physically occupies
    // the prospective platform/hall site even without a centreline crossing.
    const auto physical = network.build_track({50.0, 8.0, 78.0, 8.0}, terrain);
    CHECK(physical.success());
    auto state = network.capture_persistent_state();
    for (auto& edge : state.edges) if (edge.id == physical.edge) edge.enabled = false;
    CHECK(network.restore_persistent_state(state));
    CHECK(preview().placement.reason == "RailOccupied");
    CHECK(network.remove_edge(physical.edge));

    terrain::TerrainBrush brush{};
    brush.operation = terrain::TerrainEditOperation::Raise;
    brush.center_x = 70.0; brush.center_z = 0.0; brush.radius = 5.0; brush.strength = 10.0;
    brush.falloff = terrain::TerrainBrushFalloff::Constant;
    const auto edit = terrain::apply_terrain_brush(terrain, brush);
    CHECK(edit.success);
    CHECK(preview().placement.reason == "RailGradeMismatch");
    CHECK(terrain::apply_terrain_delta(terrain, edit.delta, false).success);
    CHECK(preview().placement.valid);

    // Even perfectly flat ground can now be above the existing railhead.
    // A relief-only validator would wrongly accept buried extension rails.
    brush.center_x = 0.0; brush.radius = 200.0;
    const auto plateau = terrain::apply_terrain_brush(terrain, brush);
    CHECK(plateau.success);
    CHECK(preview().placement.reason == "RailGradeMismatch");
    CHECK(terrain::apply_terrain_delta(terrain, plateau.delta, false).success);

    for (const auto mode : {rail::RailElevationMode::Surface,
            rail::RailElevationMode::Elevated, rail::RailElevationMode::Underground}) {
        rail::RailNetwork rotated;
        const auto id = rotated.add_station(24.0, 32.0, "Rotated", terrain, 2U,
            mode, {}, rail::RailStationLayout::LocalThreeCar, 0.63);
        CHECK(id != 0U);
        const auto plan = app::preview_station_extension(rotated, id, 15U, terrain,
            roads, {}, {}, {}, 1.0, 100.0);
        CHECK(plan.placement.valid);
        CHECK(std::abs(plan.site.footprint.rotation - 0.63) < 1.0e-6);
    }

    // Full 15-car authority must sample both new tips in world coordinates.
    // Each terrain change happens after a successful plan; reevaluation must
    // reject it without moving the railhead or silently grading the terrain.
    for (const auto heading : {std::numbers::pi / 2.0, -0.63}) {
        rail::RailNetwork rotated;
        const auto id = rotated.add_station(-24.0, 32.0, "Long rotated", terrain, 2U,
            rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar, heading);
        CHECK(id != 0U);
        const auto checked = [&] {
            return app::preview_station_extension(rotated, id, 15U, terrain, roads,
                {}, {}, {}, 12000.0, 12000.0);
        };
        const auto rail_before = app::station_extension_history_signature(rotated);
        CHECK(checked().placement.valid);
        for (const auto end : {-1.0, 1.0}) {
            brush.center_x = -24.0 + std::cos(heading) * end * 148.0;
            brush.center_z = 32.0 + std::sin(heading) * end * 148.0;
            brush.radius = 6.0;
            brush.strength = 2.0;
            const auto raised = terrain::apply_terrain_brush(terrain, brush);
            CHECK(raised.success);
            CHECK(checked().placement.reason == "RailGradeMismatch");
            CHECK(app::station_extension_history_signature(rotated) == rail_before);
            CHECK(terrain::apply_terrain_delta(terrain, raised.delta, false).success);
            CHECK(checked().placement.valid);
        }
        // Small, dry relief within the existing railhead tolerance is allowed;
        // the read-only native plan leaves the player's grading untouched.
        brush.center_x = -24.0;
        brush.center_z = 32.0;
        brush.radius = 200.0;
        brush.strength = 0.25;
        const auto level = terrain::apply_terrain_brush(terrain, brush);
        CHECK(level.success);
        const auto height_before = terrain.sample_render_height(-24.0, 32.0);
        CHECK(checked().placement.valid);
        CHECK(terrain.sample_render_height(-24.0, 32.0) == height_before);
        CHECK(app::station_extension_history_signature(rotated) == rail_before);
        CHECK(terrain::apply_terrain_delta(terrain, level.delta, false).success);
    }

    config.water_level = 1000.0;
    terrain::TerrainHeightfield underwater(config);
    CHECK(app::preview_station_extension(network, station, 8U, underwater, roads,
        {}, {}, {}, 1.0, 100.0).placement.reason == "TerrainUneven");

    // Physical suspended trains, including an authored fleet, must remain
    // untouched until explicitly withdrawn. Even distant route bindings block.
    const auto other = network.add_station(400.0, 0.0, "Other", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
    const auto from = network.station_port(station, 0U, 1U);
    const auto to = network.station_port(other, 0U, 0U);
    CHECK(from && to);
    const auto approach = network.build_track({from->x, from->z, to->x, to->z}, terrain);
    CHECK(approach.success());
    const std::array stops{station, other};
    const std::array route{approach.edge};
    const auto service = network.create_service("Affected service", rail::RailServiceType::Local, stops, route);
    CHECK(service != 0U);
    CHECK(app::station_extension_service_affected(network, station, network.services().front()));
    CHECK(app::station_extension_service_affected(network, other, network.services().front()));
    CHECK(!app::station_extension_service_affected(network, 99999U, network.services().front()));
    auto approach_only = network.services().front();
    approach_only.stops.clear(); // Predicate input: route still touches real station ports.
    CHECK(app::station_extension_service_affected(network, station, approach_only));
    approach_only.route_edges.clear();
    CHECK(!app::station_extension_service_affected(network, station, approach_only));
    for (const auto operating_state : {rail::RailOperatingState::Suspended, rail::RailOperatingState::Active,
            rail::RailOperatingState::Disconnected, rail::RailOperatingState::DepotUnavailable}) {
        auto candidate = network.services().front();
        candidate.state = operating_state;
        CHECK(app::station_extension_withdrawal_allowed(candidate, 0.0) ==
            (operating_state == rail::RailOperatingState::Suspended));
        for (const auto amount : {-1.0, 0.5, 1.0, std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::quiet_NaN()})
            CHECK(!app::station_extension_withdrawal_allowed(candidate, amount));
    }
    const std::array<rail::RailVehicleState, 1> fleet{{{.service_id = service,
        .metres_along_route_edge = 225.0, .status = rail::RailVehicleStatus::ServiceInactive}}};
    const auto before_runtime_rejection = network.state_hash();
    CHECK(preview(8U, {}, fleet).placement.reason == "TrainsPresent");
    CHECK(app::preview_station_extension(network, station, 8U, terrain, roads,
        {}, {}, fleet, 1.0, 100.0).placement.reason == "TrainsPresent");
    CHECK(fleet.front().metres_along_route_edge == 225.0);
    CHECK(network.state_hash() == before_runtime_rejection);
    CHECK(preview().placement.valid); // An explicitly withdrawn fleet can upgrade.
    const auto before_extension = network.capture_persistent_state();
    const auto before_extension_hash = network.state_hash();
    const auto before_extension_signature = app::station_extension_history_signature(network);
    CHECK(network.extend_station(station, 165.0).success());
    CHECK(!preview(8U).placement.valid); // Repeated apply is rejected.
    CHECK(network.stations().front().name == "Keep this name");
    CHECK(network.stations().front().layout == rail::RailStationLayout::LocalThreeCar);
    const auto model = ui::inspect_station(network.stations().front(), network.services());
    CHECK(std::any_of(model.rows.begin(), model.rows.end(), [](const auto& row) {
        return row.label == "Platform length" && row.value == "165 m";
    }));
    for (const auto& [label, value] : std::array{
            std::pair{"Length preset", "8 cars"}, std::pair{"Layout", "Side platforms"},
            std::pair{"Tracks", "2"}, std::pair{"Platforms", "2"},
            std::pair{"Gate access", "Shared IC entrance + footbridge"},
            std::pair{"Step-free access", "Not provided (stairs only)"}})
        CHECK(std::any_of(model.rows.begin(), model.rows.end(), [&](const auto& row) {
            return row.label == label && row.value == value;
        }));

    // Legacy/custom records retain their authoritative configured count;
    // the length-layout default must not overwrite inspector facts.
    auto legacy_record=network.stations().front();
    legacy_record.layout=rail::RailStationLayout::LegacyCompact;
    legacy_record.platform_length_metres=0.0;
    legacy_record.platforms=3U;
    const auto legacy_model=ui::inspect_station(legacy_record,{});
    CHECK(std::any_of(legacy_model.rows.begin(),legacy_model.rows.end(),[](const auto& row) {
        return row.label=="Platforms" && row.value=="3";
    }));
    CHECK(std::any_of(legacy_model.rows.begin(),legacy_model.rows.end(),[](const auto& row) {
        return row.label=="Length preset" && row.value=="Legacy compatibility";
    }));

    // Undo/redo has its own direction-independent guard: ordinary extension
    // preflight would reject shortening before noticing retained physical trains.
    const auto after_extension = network.capture_persistent_state();
    const auto after_extension_hash = network.state_hash();
    const auto after_extension_signature = app::station_extension_history_signature(network);
    CHECK(app::station_extension_history_block_reason(network, station,
        after_extension_signature, true, {}, {}).empty());
    CHECK(!app::station_extension_history_block_reason(network, station,
        after_extension_signature, true, fleet, {}).empty());
    CHECK(!app::station_extension_history_block_reason(network, station,
        after_extension_signature, true, {}, fleet).empty());
    CHECK(!app::station_extension_history_block_reason(network, station,
        before_extension_signature, true, {}, {}).empty());
    CHECK(!app::station_extension_history_block_reason(network, station,
        after_extension_signature, false, {}, {}).empty());
    CHECK(network.state_hash() == after_extension_hash);
    CHECK(fleet.front().metres_along_route_edge == 225.0);
    auto active_after_extension = after_extension;
    active_after_extension.services.front().state = rail::RailOperatingState::Active;
    CHECK(network.restore_persistent_state(active_after_extension));
    const auto active_hash = network.state_hash();
    const auto active_rejection = app::station_extension_history_block_reason(network,
        station, app::station_extension_history_signature(network), true, {}, {});
    CHECK(active_rejection.find("Suspend") != std::string::npos);
    CHECK(network.state_hash() == active_hash);
    CHECK(network.restore_persistent_state(after_extension));

    // The topology hash deliberately ignores labels, colors and simulation
    // outputs. A full-snapshot undo must fail closed after any such edit rather
    // than silently erasing it. These exercise the real headless guard only;
    // main.cpp's undo stack and finance transaction are not invoked here.
    const auto reject_changed_history = [&] {
        return !app::station_extension_history_block_reason(network, station,
            after_extension_signature, true, {}, {}).empty();
    };
    CHECK(network.set_service_name(service, "Renamed service"));
    CHECK(network.state_hash() == after_extension_hash && reject_changed_history());
    CHECK(network.restore_persistent_state(after_extension));
    CHECK(network.set_service_display_name(service, "Airport express"));
    CHECK(network.state_hash() == after_extension_hash && reject_changed_history());
    CHECK(network.restore_persistent_state(after_extension));
    CHECK(network.set_service_color(service, 0.9, 0.1, 0.3));
    CHECK(network.state_hash() == after_extension_hash && reject_changed_history());
    CHECK(network.restore_persistent_state(after_extension));
    for (unsigned change = 0U; change < 6U; ++change) {
        auto changed = after_extension;
        if (change == 0U) changed.stations.front().name = "Renamed after extension";
        if (change == 1U) changed.stations.front().waiting_passengers = 19.0;
        if (change == 2U) changed.services.front().forward_arrivals = {0.0, 4.0};
        if (change == 3U) ++changed.metrics.tick;
        if (change == 4U) ++changed.next_node_id;
        if (change == 5U) changed.edges.front().maximum_speed_kmh = 60.0;
        CHECK(network.restore_persistent_state(changed));
        CHECK(network.state_hash() == after_extension_hash && reject_changed_history());
        const auto preserved = app::station_extension_history_signature(network);
        CHECK(reject_changed_history());
        CHECK(app::station_extension_history_signature(network) == preserved);
        CHECK(network.restore_persistent_state(after_extension));
    }
    network.tick(123U);
    CHECK(reject_changed_history());
    CHECK(network.restore_persistent_state(after_extension));
    CHECK(app::station_extension_history_signature(network) == after_extension_signature);

    const std::array<rail::RailVehicleState, 1> unknown_fleet{{{.service_id = 99999U}}};
    CHECK(!app::station_extension_history_block_reason(network, station,
        after_extension_signature, true, unknown_fleet, {}).empty());
    CHECK(!app::station_extension_history_block_reason(network, station,
        after_extension_signature, true, {}, unknown_fleet).empty());
    CHECK(!app::station_extension_history_block_reason(network, 99999U,
        after_extension_signature, true, {}, {}).empty());

    // After safe undo, redo must use the current world instead of restoring
    // yesterday's clear terrain/buildings or blindly recharging the ledger.
    rail::RailNetwork undone = network;
    CHECK(undone.restore_persistent_state(before_extension));
    CHECK(app::station_extension_history_signature(undone) == before_extension_signature);
    CHECK(app::station_extension_history_block_reason(undone, station,
        before_extension_signature, true, {}, {}).empty());
    const auto blocked_redo = app::preview_station_extension(undone, station, 8U,
        terrain, roads, obstacles, {}, {}, 3600.0, 100000.0);
    CHECK(blocked_redo.placement.reason == "Collision");
    const auto unfunded_redo = app::preview_station_extension(undone, station, 8U,
        terrain, roads, {}, {}, {}, 3600.0, 100.0);
    CHECK(unfunded_redo.placement.reason == "InsufficientFunds");
    CHECK(undone.state_hash() == before_extension_hash);
    CHECK(app::preview_station_extension(undone, station, 8U, terrain, roads,
        {}, {}, {}, 3600.0, 100000.0).placement.valid);
    // Exercise exactly the exported snapshot/guard contracts in both
    // directions without claiming this invokes main.cpp's history handlers.
    for (unsigned replay = 0U; replay < 2U; ++replay) {
        CHECK(undone.restore_persistent_state(after_extension));
        CHECK(app::station_extension_history_signature(undone) == after_extension_signature);
        CHECK(undone.stations().front().platform_length_metres == 165.0);
        CHECK(app::station_extension_history_block_reason(undone, station,
            after_extension_signature, true, {}, {}).empty());
        CHECK(undone.restore_persistent_state(before_extension));
        CHECK(app::station_extension_history_signature(undone) == before_extension_signature);
        CHECK(rail::rail_station_spec(undone.stations().front()).platform_length == 65.0);
        CHECK(app::station_extension_history_block_reason(undone, station,
            before_extension_signature, true, {}, {}).empty());
    }

    {
        // Use actual fleet synchronization to test suspend -> withdraw ->
        // extend -> resume. Merely changing a UI flag or passing an invented
        // empty fleet would not prove that retained trains are protected.
        rail::RailNetwork operating;
        (void)terrain.update_residency(250.0, 0.0, 16U);
        const auto first = operating.add_station(0.0, 0.0, "Operating first", terrain, 2U,
            rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
        const auto last = operating.add_station(600.0, 0.0, "Operating last", terrain, 2U,
            rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar, 0.0, 305.0);
        CHECK(first != 0U && last != 0U);
        std::array<rail::RailEdgeId, 2U> approaches{};
        for (unsigned track = 0U; track < 2U; ++track) {
            const auto ap = operating.station_port(first, track, 1U);
            const auto bp = operating.station_port(last, track, 0U);
            CHECK(ap && bp);
            const auto built = operating.build_track({ap->x, ap->z, bp->x, bp->z}, terrain);
            CHECK(built.success());
            approaches[track] = built.edge;
        }
        const std::array line_stops{first, last};
        const std::array line_route{approaches[0]};
        const auto line = operating.create_service("Resumable line", rail::RailServiceType::Local,
            line_stops, line_route);
        const auto depot_port = operating.station_port(last, 0U, 0U);
        const auto depot = operating.add_depot(depot_port->x, depot_port->z, terrain, 2U);
        CHECK(line != 0U && depot != 0U);
        CHECK(operating.assign_depot(line, depot) && operating.assign_trainsets(line, 1U));
        CHECK(operating.set_service_state(line, rail::RailOperatingState::Active));
        rail::RailVehicleRuntimeConfig runtime_config;
        runtime_config.station_dwell_seconds = 0.05;
        rail::RailVehicleRuntime runtime(runtime_config);
        CHECK(!runtime.synchronize_services(operating, rail::default_rail_service_motion_spec));
        CHECK(runtime.states().size() == 1U);
        for (unsigned tick = 0U; tick < 200U; ++tick) {
            CHECK(runtime.tick(operating).invalid_vehicles == 0U);
        }
        CHECK(runtime.poses().front().valid && runtime.poses().front().x > 1.0);
        const auto operational_preview = [&] {
            return app::preview_station_extension(operating, first, 15U, terrain,
                roads, {}, runtime.states(), {}, 12000.0, 12000.0);
        };
        CHECK(operational_preview().topology_status == rail::RailStationExtensionStatus::ActiveService);
        CHECK(operating.set_service_state(line, rail::RailOperatingState::Suspended));
        CHECK(!runtime.synchronize_services(operating, rail::default_rail_service_motion_spec));
        const auto stopped = runtime.states().front();
        const auto pose = runtime.poses().front();
        CHECK(runtime.tick(operating).inactive_vehicles == 1U);
        CHECK(runtime.states().front().route_index == stopped.route_index);
        CHECK(runtime.states().front().metres_along_route_edge == stopped.metres_along_route_edge);
        CHECK(runtime.poses().front().x == pose.x && runtime.poses().front().z == pose.z);
        CHECK(operational_preview().placement.reason == "TrainsPresent");
        CHECK(operating.assign_trainsets(line, 0U));
        // Allocation alone does not remove the retained runtime object.
        CHECK(operational_preview().placement.reason == "TrainsPresent");
        CHECK(!runtime.synchronize_services(operating, rail::default_rail_service_motion_spec));
        CHECK(runtime.states().empty() && runtime.bound_service_count() == 0U);
        CHECK(operational_preview().placement.valid);
        const auto preserved_service = operating.services().front();
        CHECK(operating.extend_station(first, 305.0).success());
        CHECK(operating.services().front().state == rail::RailOperatingState::Suspended);
        CHECK(operating.services().front().stop_points == preserved_service.stop_points);
        CHECK(operating.services().front().route_edges == preserved_service.route_edges);
        CHECK(!operating.set_service_state(line, rail::RailOperatingState::Active));
        CHECK(operating.assign_trainsets(line, 1U));
        CHECK(operating.service_opening_status(line).status == rail::RailServiceOpeningStatus::Ready);
        CHECK(operating.set_service_state(line, rail::RailOperatingState::Active));
        CHECK(!runtime.synchronize_services(operating, rail::default_rail_service_motion_spec));
        CHECK(runtime.states().size() == 1U && runtime.poses().front().valid);
        for (unsigned tick = 0U; tick < 200U; ++tick)
            CHECK(runtime.tick(operating).invalid_vehicles == 0U);
        CHECK(runtime.poses().front().valid && runtime.poses().front().x > 1.0);
        CHECK(operating.validate_invariants());
    }

    // Native controls expose the same choices and block click-through of a
    // disabled/current-length button into the underlying world inspector.
    ui::PlayerUiState ui_state{};
    ui_state.station_extension_available = true;
    ui_state.station_platform_length = 165.0;
    for (const auto dimensions : {std::pair{1280U, 720U}, std::pair{1920U, 1080U}}) {
        auto layout = ui::build_player_ui_layout(dimensions.first, dimensions.second, ui_state);
        CHECK(layout.valid(dimensions.first, dimensions.second));
        const auto button = [&](ui::UiControlId id) -> const ui::UiControl* {
            const auto it = std::find_if(layout.controls.begin(), layout.controls.end(),
                [id](const auto& control) { return control.id == id; });
            return it == layout.controls.end() ? nullptr : &*it;
        };
        CHECK(button(ui::UiControlId::StationExtend8) && !button(ui::UiControlId::StationExtend8)->enabled);
        CHECK(button(ui::UiControlId::StationExtend10) && button(ui::UiControlId::StationExtend10)->enabled);
        CHECK(button(ui::UiControlId::StationExtendApply) && !button(ui::UiControlId::StationExtendApply)->enabled);
        const auto* disabled = button(ui::UiControlId::StationExtend8);
        CHECK(ui::hit_test_player_ui(layout, disabled->bounds.x + 2.0F, disabled->bounds.y + 2.0F) == ui::UiControlId::CaptureOnly);
    }
    ui_state.station_extension_active = ui_state.station_extension_valid = true;
    ui_state.station_extension_cars = 10U;
    const auto layout = ui::build_player_ui_layout(1920U, 1080U, ui_state);
    CHECK(std::any_of(layout.controls.begin(), layout.controls.end(), [](const auto& control) {
        return control.id == ui::UiControlId::StationExtendApply && control.enabled;
    }));
    std::cout << "Station extension preview tests passed\n";
    return 0;
}
