#include "engine/rail/rail_line_builder.h"
#include "engine/terrain/terrain_heightfield.h"

#include <iostream>
#include <string>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "rail line builder check failed: " << #expression << '\\n'; return 1; \
} } while (false)

using metroplex::rail::RailLineBuilder;
using metroplex::rail::RailLineIssueCode;
using metroplex::rail::RailNetwork;
using metroplex::rail::RailServiceType;
using metroplex::rail::RailStationStopRef;
using metroplex::rail::StationLevelRailLinePathResolver;

bool has_issue(const metroplex::rail::RailLineValidation& validation,
    RailLineIssueCode code) {
    for (const auto& issue : validation.issues) {
        if (issue.code == code) return true;
    }
    return false;
}

} // namespace

int main() {
    using namespace metroplex;
    terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield terrain(terrain_config);
    terrain.ensure_resident({0, 0});

    RailNetwork network;
    const auto first = network.build_track({1.0, 1.0, 10.0, 1.0}, terrain);
    const auto second = network.build_track({10.0, 1.0, 19.0, 1.0}, terrain);
    CHECK(first.success() && second.success());
    const auto station_a = network.add_station(1.0, 1.0, "A", terrain);
    const auto station_b = network.add_station(10.0, 1.0, "B", terrain);
    const auto station_c = network.add_station(19.0, 1.0, "C", terrain);
    CHECK(station_a != 0U && station_b != 0U && station_c != 0U);

    StationLevelRailLinePathResolver resolver;
    RailLineBuilder builder(resolver);
    CHECK(!builder.active());
    CHECK(has_issue(builder.append_stop(network, {station_a}).validation,
        RailLineIssueCode::NoActiveDraft));

    builder.begin("Blue", RailServiceType::Local);
    const auto first_stop = builder.append_stop(network, {station_a});
    CHECK(first_stop.changed && first_stop.stop_index == 0U && first_stop.leg_index == static_cast<std::size_t>(-1));
    const auto duplicate = builder.append_stop(network, {station_a});
    CHECK(!duplicate.changed && has_issue(duplicate.validation,
        RailLineIssueCode::ConsecutiveStopsUseSameStation));
    const auto unknown = builder.append_stop(network, {9999U});
    CHECK(!unknown.changed && has_issue(unknown.validation, RailLineIssueCode::StationMissing));
    const auto unsupported_port = builder.append_stop(network,
        {station_b, first.to, 0U, 0U});
    CHECK(!unsupported_port.changed && has_issue(unsupported_port.validation,
        RailLineIssueCode::StopPointMissing));

    const auto second_stop = builder.append_stop(network, {station_b});
    const auto third_stop = builder.append_stop(network, {station_c});
    CHECK(second_stop.changed && second_stop.leg_index == 0U);
    CHECK(third_stop.changed && third_stop.leg_index == 1U);
    CHECK(builder.draft() != nullptr && builder.draft()->stops.size() == 3U &&
        builder.draft()->legs.size() == 2U);
    CHECK(builder.validate(network).can_finalize());

    const auto undo = builder.remove_last_stop();
    CHECK(undo.changed && builder.draft()->stops.size() == 2U && builder.draft()->legs.size() == 1U);
    CHECK(builder.append_stop(network, {station_c}).changed);
    const auto finalized = builder.finalize(network);
    CHECK(finalized.success() && finalized.service_id != 0U && !builder.active());
    CHECK(network.services().size() == 1U && network.services().front().stops.size() == 3U &&
        network.services().front().route_edges.size() == 2U);
    // A station-only draft remains supported, but the completed service now
    // owns a deterministic physical track-zero stop for every station.
    CHECK(network.services().front().stop_points.size() == 3U);
    for (const auto& stop : network.services().front().stop_points) {
        CHECK(stop.stop_node_id != 0U && stop.track_index == 0U);
    }

    // Build two independently connected station tracks.  Selecting each
    // platform must choose the matching physical route rather than collapsing
    // both dots back to the station centre.
    RailNetwork platform_network;
    const auto platform_a = platform_network.add_station(1.0, 16.0, "Platform A", terrain);
    const auto platform_b = platform_network.add_station(30.0, 16.0, "Platform B", terrain);
    CHECK(platform_a != 0U && platform_b != 0U);
    const auto a_port_0 = platform_network.station_port(platform_a, 0U, 1U);
    const auto b_port_0 = platform_network.station_port(platform_b, 0U, 0U);
    const auto a_port_1 = platform_network.station_port(platform_a, 1U, 1U);
    const auto b_port_1 = platform_network.station_port(platform_b, 1U, 0U);
    CHECK(a_port_0 && b_port_0 && a_port_1 && b_port_1);
    const auto track_zero = platform_network.build_track(
        {a_port_0->x, a_port_0->z, b_port_0->x, b_port_0->z}, terrain);
    const auto track_one = platform_network.build_track(
        {a_port_1->x, a_port_1->z, b_port_1->x, b_port_1->z}, terrain);
    CHECK(track_zero.success() && track_one.success() && track_zero.edge != track_one.edge);
    const auto a_stop_0 = platform_network.station_stop(platform_a, 0U);
    const auto b_stop_0 = platform_network.station_stop(platform_b, 0U);
    const auto a_stop_1 = platform_network.station_stop(platform_a, 1U);
    const auto b_stop_1 = platform_network.station_stop(platform_b, 1U);
    CHECK(a_stop_0 && b_stop_0 && a_stop_1 && b_stop_1);
    const auto as_ref = [](const metroplex::rail::RailStationStop& stop) {
        RailStationStopRef result{};
        result.station_id = stop.station_id;
        result.stop_node_id = stop.node_id;
        result.track_index = stop.track_index;
        return result;
    };
    const auto a0 = as_ref(*a_stop_0);
    const auto b0 = as_ref(*b_stop_0);
    const auto a1 = as_ref(*a_stop_1);
    const auto b1 = as_ref(*b_stop_1);
    const auto route_zero = platform_network.route_between_stops(a0, b0);
    const auto route_one = platform_network.route_between_stops(a1, b1);
    CHECK(route_zero.size() == 1U && route_zero.front() == track_zero.edge);
    CHECK(route_one.size() == 1U && route_one.front() == track_one.edge);
    CHECK(route_zero != route_one);
    auto mismatched_stop = a0;
    mismatched_stop.stop_node_id = a1.stop_node_id;
    RailLineBuilder platform_builder(resolver);
    platform_builder.begin("Invalid platform", RailServiceType::Local);
    const auto rejected_mismatched = platform_builder.append_stop(platform_network, mismatched_stop);
    CHECK(!rejected_mismatched.changed && has_issue(rejected_mismatched.validation,
        RailLineIssueCode::StopPointMissing));
    CHECK(has_issue(platform_builder.validate(platform_network), RailLineIssueCode::AtLeastTwoStopsRequired));
    platform_builder.clear();

    platform_builder.begin("Track zero", RailServiceType::Local);
    CHECK(platform_builder.append_stop(platform_network, a0).changed);
    const auto zero_append = platform_builder.append_stop(platform_network, b0);
    CHECK(zero_append.changed && platform_builder.draft() != nullptr &&
        platform_builder.draft()->legs.front().route_edges == route_zero);
    CHECK(platform_builder.finalize(platform_network).success());

    platform_builder.begin("Track one", RailServiceType::Local);
    CHECK(platform_builder.append_stop(platform_network, a1).changed);
    const auto one_append = platform_builder.append_stop(platform_network, b1);
    CHECK(one_append.changed && platform_builder.draft() != nullptr &&
        platform_builder.draft()->legs.front().route_edges == route_one);
    CHECK(platform_builder.finalize(platform_network).success());
    CHECK(platform_network.services().size() == 2U);
    const auto& zero_service = platform_network.services()[0];
    const auto& one_service = platform_network.services()[1];
    CHECK(zero_service.stops == one_service.stops &&
        zero_service.stop_points.size() == 2U && one_service.stop_points.size() == 2U);
    CHECK(zero_service.stop_points[0] == a0 && zero_service.stop_points[1] == b0);
    CHECK(one_service.stop_points[0] == a1 && one_service.stop_points[1] == b1);
    CHECK(zero_service.stop_points != one_service.stop_points);

    // Explicit track selections survive an in-memory save/restore exactly.
    const auto explicit_saved = platform_network.capture_persistent_state();
    RailNetwork explicit_reloaded;
    CHECK(explicit_reloaded.restore_persistent_state(explicit_saved));
    CHECK(explicit_reloaded.state_hash() == platform_network.state_hash());
    CHECK(explicit_reloaded.services().size() == 2U &&
        explicit_reloaded.services()[1].stop_points == one_service.stop_points);

    // A v1-style state did not contain stop_points.  Restore derives the
    // same deterministic track-zero point used by the legacy create API.
    auto v1_state = explicit_saved;
    v1_state.services.erase(v1_state.services.begin() + 1U, v1_state.services.end());
    RailNetwork legacy_source;
    CHECK(legacy_source.restore_persistent_state(v1_state));
    const auto legacy_hash = legacy_source.state_hash();
    auto v1_without_stop_points = legacy_source.capture_persistent_state();
    v1_without_stop_points.services.front().stop_points.clear();
    RailNetwork migrated_v1;
    CHECK(migrated_v1.restore_persistent_state(v1_without_stop_points));
    CHECK(migrated_v1.state_hash() == legacy_hash);
    CHECK(migrated_v1.services().front().stop_points.size() == 2U &&
        migrated_v1.services().front().stop_points[0] == a0 &&
        migrated_v1.services().front().stop_points[1] == b0);

    // Route-sheet line tool: 完成 closes the route from the last stop back to
    // the origin. 東京(A) → 高尾(C, the train turns back) → 神田(B) circulates
    // as A→C→B→A, with the closing leg routed automatically.
    {
        const auto services_before = network.services().size();
        RailLineBuilder loop_builder(resolver);
        CHECK(has_issue(loop_builder.finalize_circular(network).validation, RailLineIssueCode::NoActiveDraft));
        loop_builder.begin("Chuo", RailServiceType::Local);
        CHECK(loop_builder.append_stop(network, {station_a}).changed);
        CHECK(!loop_builder.finalize_circular(network).success());
        CHECK(loop_builder.append_stop(network, {station_c}).changed);
        CHECK(loop_builder.append_stop(network, {station_b}).changed);
        const auto closed = loop_builder.finalize_circular(network);
        CHECK(closed.success() && !loop_builder.active());
        CHECK(network.services().size() == services_before + 1U);
        const auto& loop = network.services().back();
        CHECK(loop.id == closed.service_id && loop.circular);
        CHECK(loop.stops.size() == 3U && loop.stops[0] == station_a && loop.stops[1] == station_c &&
            loop.stops[2] == station_b);
        CHECK(loop.stop_points.size() == 3U && loop.stopping_pattern.size() == 3U);
        // A→C (both edges), C→B (reversal at C), and the closing B→A.
        CHECK(loop.route_edges.size() == 4U && loop.route_edges[0] == first.edge &&
            loop.route_edges[1] == second.edge && loop.route_edges[2] == second.edge &&
            loop.route_edges[3] == first.edge);

        // Clicking the origin again as the last stop means "close here": the
        // origin is not duplicated at the end of the cycle.
        loop_builder.begin("Shuttle loop", RailServiceType::Local);
        CHECK(loop_builder.append_stop(network, {station_a}).changed);
        CHECK(loop_builder.append_stop(network, {station_b}).changed);
        CHECK(loop_builder.append_stop(network, {station_a}).changed);
        const auto closed_at_origin = loop_builder.finalize_circular(network);
        CHECK(closed_at_origin.success());
        const auto& two_stop = network.services().back();
        CHECK(two_stop.circular && two_stop.stops.size() == 2U && two_stop.stops.front() == station_a &&
            two_stop.stops.back() == station_b && two_stop.route_edges.size() == 2U);
    }

    builder.begin("Needs re-route", RailServiceType::Rapid);
    CHECK(builder.append_stop(network, {station_a}).changed);
    CHECK(builder.append_stop(network, {station_b}).changed);
    const auto legs_before_disconnect = builder.draft()->legs;
    CHECK(network.remove_edge(first.edge));
    const auto refresh = builder.refresh_legs(network);
    CHECK(!refresh.changed && has_issue(refresh.validation,
        RailLineIssueCode::StopsAreDisconnected));
    CHECK(builder.draft()->legs == legs_before_disconnect);
    CHECK(!builder.validate(network).can_finalize());

    return 0;
}
