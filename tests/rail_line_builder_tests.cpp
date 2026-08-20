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
        RailLineIssueCode::StopPointUnsupported));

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
