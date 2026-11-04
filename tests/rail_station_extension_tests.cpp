#include "engine/rail/rail_network.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

using namespace metroplex;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "rail station extension check failed at " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

namespace {
terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.amplitude = 0.0;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(150.0, 0.0, 20U);
    return terrain;
}
bool near(double a, double b) { return std::abs(a - b) < 1.0e-6; }
const rail::RailEdge* edge(const rail::RailNetwork& network, rail::RailEdgeId id) {
    const auto found = std::find_if(network.edges().begin(), network.edges().end(),
        [id](const auto& value) { return value.id == id; });
    return found == network.edges().end() ? nullptr : &*found;
}
rail::RailStationId add(rail::RailNetwork& network,
    const terrain::TerrainHeightfield& terrain, double x = 0.0, double length = 0.0,
    rail::RailStationLayout layout = rail::RailStationLayout::LocalThreeCar,
    double heading = 0.0) {
    return network.add_station(x, 0.0, "Station", terrain, 2U,
        rail::RailElevationMode::Surface, {}, layout, heading, length);
}
bool unchanged(const rail::RailNetwork& network, const rail::RailPersistentState& before) {
    if (network.state_hash() != before.metrics.state_hash ||
        network.nodes().size() != before.nodes.size() || network.edges().size() != before.edges.size() ||
        network.stations().size() != before.stations.size()) return false;
    for (std::size_t i = 0U; i < before.nodes.size(); ++i) {
        const auto& a = network.nodes()[i];
        const auto& b = before.nodes[i];
        if (a.id != b.id || a.x != b.x || a.z != b.z || a.elevation != b.elevation) return false;
    }
    for (std::size_t i = 0U; i < before.edges.size(); ++i) {
        const auto& a = network.edges()[i];
        const auto& b = before.edges[i];
        if (a.id != b.id || a.from != b.from || a.to != b.to || a.length != b.length ||
            a.maximum_grade != b.maximum_grade || a.station_id != b.station_id) return false;
    }
    for (std::size_t i = 0U; i < before.stations.size(); ++i) {
        const auto& a = network.stations()[i];
        const auto& b = before.stations[i];
        if (a.id != b.id || a.name != b.name || a.layout != b.layout ||
            a.heading_radians != b.heading_radians || a.civic_concourse != b.civic_concourse ||
            a.document_revision != b.document_revision ||
            a.platform_length_metres != b.platform_length_metres ||
            a.connected_edges != b.connected_edges) return false;
    }
    const auto after = network.capture_persistent_state();
    return after.next_node_id == before.next_node_id && after.next_edge_id == before.next_edge_id &&
        after.next_station_id == before.next_station_id && after.next_service_id == before.next_service_id &&
        after.next_depot_id == before.next_depot_id;
}
}

// A call keeps the compile-time-known comparisons from tripping the constant-condition warning.
[[nodiscard]] static bool same_value(unsigned a, unsigned b) { return a == b; }

int main() {
    const auto terrain = flat_terrain();
    constexpr std::array<unsigned, 5U> cars{3U, 8U, 10U, 12U, 15U};
    constexpr std::array<double, 5U> lengths{65.0, 165.0, 205.0, 245.0, 305.0};
    {
        constexpr auto layout = rail::RailStationLayout::IslandTwoTrack;
        const auto spec = rail::rail_station_layout_spec(layout);
        CHECK(same_value(static_cast<unsigned>(rail::RailStationLayout::LegacyCompact), 0U) &&
            same_value(static_cast<unsigned>(rail::RailStationLayout::LocalThreeCar), 1U) &&
            same_value(static_cast<unsigned>(rail::RailStationLayout::CentralTenCar), 2U) &&
            same_value(static_cast<unsigned>(rail::RailStationLayout::CorridorThreeCar), 3U));
        CHECK(same_value(static_cast<unsigned>(layout), 4U));
        CHECK(spec.platforms == 1U && spec.tracks == 2U && spec.maximum_cars == 3U);
        CHECK(near(spec.platform_length, 65.0) && near(spec.half_track_length, 34.0));
        CHECK(near(spec.footprint_length, 75.0 + 60.0 + 3.0) && near(spec.footprint_width, 22.0));
        CHECK(near(rail::rail_station_track_offset(layout, 0U), -4.1));
        CHECK(near(rail::rail_station_track_offset(layout, 1U), 4.1));
        CHECK(near(rail::rail_station_platform_offset(layout, 0U, spec.platforms), 0.0));
        CHECK(near(rail::rail_station_platform_half_width(layout), 2.55));
        CHECK(rail::rail_station_boarding_side(layout, 0U) == 1.0 &&
            rail::rail_station_boarding_side(layout, 1U) == -1.0);
        rail::RailNetwork network;
        const auto id = add(network, terrain, 0.0, 0.0, layout);
        CHECK(id != 0U && network.validate_invariants());
        CHECK(network.stations().front().platform_capacity == 1200.0 &&
            network.stations().front().passenger_capacity == 2400.0);
        const auto stops = network.station_stops(id);
        CHECK(stops.size() == 2U);
        for (const auto& stop : stops) {
            CHECK(near(stop.x, 0.0));
            CHECK(near(stop.z, rail::rail_station_track_offset(layout, stop.track_index)));
        }
        const auto ports = network.station_ports(id);
        CHECK(ports.size() == 4U);
        for (const auto& port : ports) {
            CHECK(near(std::abs(port.x), 64.0));
            CHECK(near(port.z, port.track_index == 0U ? -2.2 : 2.2));
            const auto snap = network.find_snap_target({port.x, port.z, 0.1});
            CHECK(snap && snap->kind == rail::RailSnapKind::StationPort && snap->node_id == port.node_id);
        }
        CHECK(network.nodes().size() == 30U && network.edges().size() == 28U);
        for (unsigned track = 0U; track < 2U; ++track) {
            const double inner = track == 0U ? -4.1 : 4.1;
            const double outer = track == 0U ? -2.2 : 2.2;
            for (unsigned end = 0U; end < 2U; ++end) {
                for (unsigned sample = 1U; sample <= 6U; ++sample) {
                    const double t = sample / 6.0;
                    const double x = (end == 0U ? -1.0 : 1.0) * (64.0 - 30.0 * t);
                    const double z = outer + (inner - outer) * t * t * (3.0 - 2.0 * t);
                    const auto node = std::find_if(network.nodes().begin(), network.nodes().end(),
                        [&](const auto& n) { return near(n.x, x) && near(n.z, z); });
                    CHECK(node != network.nodes().end());
                    CHECK(!network.find_snap_target({x, z, 0.1}));
                    CHECK(std::none_of(ports.begin(), ports.end(),
                        [&](const auto& port) { return port.node_id == node->id; }));
                }
            }
            std::vector<rail::RailNodeId> reachable{ports[track * 2U].node_id};
            for (std::size_t i = 0U; i < reachable.size(); ++i) {
                for (const auto& e : network.edges()) {
                    CHECK(e.station_internal && e.station_id == id);
                    const auto next = e.from == reachable[i] ? e.to :
                        e.to == reachable[i] ? e.from : 0U;
                    if (next != 0U && std::find(reachable.begin(), reachable.end(), next) == reachable.end())
                        reachable.push_back(next);
                }
            }
            CHECK(reachable.size() == 15U);
            CHECK(std::find(reachable.begin(), reachable.end(), ports[track * 2U + 1U].node_id) != reachable.end());
            CHECK(std::find(reachable.begin(), reachable.end(), stops[track].node_id) != reachable.end());
            CHECK(std::find(reachable.begin(), reachable.end(), ports[(track ^ 1U) * 2U].node_id) == reachable.end());
        }
        const auto saved = network.capture_persistent_state();
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(saved));
        CHECK(restored.nodes().size() == saved.nodes.size() && restored.edges().size() == saved.edges.size());
        const auto rejection = network.preview_station_extension(id, 165.0);
        CHECK(rejection.status == rail::RailStationExtensionStatus::InvalidTopology && !rejection.error.empty());
        CHECK(network.extend_station(id, 165.0).status == rejection.status && unchanged(network, saved));
    }
    for (const double length : {0.0, 65.0, 165.0, 205.0, 245.0, 305.0}) {
        rail::RailNetwork network;
        constexpr auto layout = rail::RailStationLayout::IslandTwoTrack;
        const double heading = 0.63;
        const auto id = add(network, terrain, 0.0, length, layout, heading);
        CHECK(id != 0U);
        const auto& station = network.stations().front();
        const auto spec = rail::rail_station_spec(station);
        const auto site = rail::rail_station_site_layout(station, heading);
        const double old_length = 75.0 + spec.platform_length - 65.0;
        CHECK(near(site.footprint.width, old_length + 60.0 + 3.0));
        CHECK(near(site.footprint.depth, 22.0));
        CHECK(near(site.reservations[0].width, site.footprint.width));
        const auto ports = network.station_ports(id);
        CHECK(ports.size() == 4U);
        for (const auto& port : ports) {
            const double along = (port.x - station.x) * std::cos(heading) +
                (port.z - station.z) * std::sin(heading);
            CHECK(near(std::abs(along), spec.half_track_length + 30.0));
            CHECK(site.footprint.width * 0.5 - std::abs(along) >= 5.0 - 1.0e-6);
        }
    }
    {
        auto bundle_terrain = flat_terrain();
        rail::RailNetwork network;
        const auto id = add(network, bundle_terrain, 0.0, 0.0, rail::RailStationLayout::IslandTwoTrack);
        CHECK(id != 0U);
        const auto ports = network.station_ports(id);
        for (unsigned end = 0U; end < 2U; ++end) {
            const auto& first = ports[end];
            const auto& second = ports[2U + end];
            const double far_x = first.x + (end == 0U ? -100.0 : 100.0);
            std::vector<rail::RailTrackPlacementRequest> requests{
                {first.x, first.z, far_x, first.z}, {second.x, second.z, far_x, second.z}};
            rail::RailPlayerBundleRequest bundle{{{first.x, 0.0}, {far_x, 0.0}},
                end == 0U ? std::vector<std::uint8_t>{1, 0} : std::vector<std::uint8_t>{0, 1}, 2};
            terrain::TerrainEditResult earthwork;
            const auto built = network.build_tracks_with_earthworks_atomic(
                requests, bundle_terrain, earthwork, nullptr, {}, &bundle);
            CHECK(built.success() && built.segments.size() == 2U);
            CHECK(built.segments[0].from == first.node_id && built.segments[1].from == second.node_id);
        }
        CHECK(network.bundles().size() == 2U && network.validate_bundles());
        CHECK(network.remove_station(id));
        CHECK(network.edges().size() == 4U && network.nodes().size() == 8U);
        CHECK(std::none_of(network.edges().begin(), network.edges().end(),
            [id](const auto& e) { return e.station_id == id || e.station_internal; }));
    }
    CHECK(rail::rail_station_platform_length_for_cars(4U) == 0.0);
    for (const auto layout : {rail::RailStationLayout::LegacyCompact,
             rail::RailStationLayout::LocalThreeCar, rail::RailStationLayout::CentralTenCar,
             rail::RailStationLayout::CorridorThreeCar}) {
        rail::RailStation old_station;
        old_station.layout = layout;
        const auto original = rail::rail_station_layout_spec(layout);
        CHECK(near(rail::rail_station_spec(old_station).platform_length, original.platform_length));
        for (std::size_t i = 0U; i < lengths.size(); ++i) {
            rail::RailNetwork network;
            const auto id = add(network, terrain, 0.0, lengths[i], layout);
            CHECK(id != 0U && network.validate_invariants());
            const auto& station = network.stations().front();
            const auto spec = rail::rail_station_spec(station);
            CHECK(rail::rail_station_valid_platform_length(lengths[i]));
            CHECK(near(rail::rail_station_platform_length_for_cars(cars[i]), lengths[i]));
            CHECK(near(spec.platform_length, lengths[i]) && spec.maximum_cars == cars[i]);
            CHECK(spec.platforms == original.platforms && spec.tracks == original.tracks);
            CHECK(near(spec.footprint_width, original.footprint_width));
            CHECK(near(spec.half_track_length - spec.platform_length * 0.5,
                original.half_track_length - original.platform_length * 0.5));
            CHECK(near(spec.footprint_length - spec.platform_length,
                original.footprint_length - original.platform_length));
            for (const auto& port : network.station_ports(id)) {
                CHECK(near(std::abs(port.x), spec.half_track_length));
                CHECK(near(port.z, rail::rail_station_track_offset(layout, port.track_index)));
            }
            const auto site = rail::rail_station_site_layout(station, 0.0);
            if (layout == rail::RailStationLayout::LocalThreeCar) {
                CHECK(near(site.reservations[0].width, spec.half_track_length * 2.0));
                CHECK(near(site.reservations[0].depth, 7.5));
                const double portal_span = 2.0 * (spec.half_track_length -
                    std::min(13.0, spec.half_track_length * .38));
                const auto portal_count = std::max(2U, 1U + static_cast<unsigned>(std::ceil(portal_span / 45.0)));
                CHECK(site.reservation_count == 8U + portal_count);
            } else {
                CHECK(near(site.reservations[0].width, spec.footprint_length));
                CHECK(near(site.reservations[0].depth, original.footprint_width));
            }
        }
    }
    for (const double invalid : {-1.0, 1.0, 64.0, 166.0, 306.0,
             std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        rail::RailNetwork network;
        CHECK(!rail::rail_station_valid_platform_length(invalid));
        CHECK(add(network, terrain, 0.0, invalid) == 0U && network.nodes().empty());
        const auto id = add(network, terrain);
        const auto before = network.capture_persistent_state();
        CHECK(network.extend_station(id, invalid).status == rail::RailStationExtensionStatus::InvalidLength);
        CHECK(unchanged(network, before));
        auto broken = before;
        broken.stations.front().platform_length_metres = invalid;
        std::string error;
        CHECK(!network.restore_persistent_state(broken, &error));
        CHECK(error == "invalid station platform length" && unchanged(network, before));
    }
    {
        // Rotation, repeated extensions and canonical IDs survive in-place growth.
        rail::RailNetwork network;
        const auto id = add(network, terrain, 0.0, 65.0,
            rail::RailStationLayout::CentralTenCar, 0.7);
        const auto original_ports = network.station_ports(id);
        const auto original_stops = network.station_stops(id);
        const auto original = network.capture_persistent_state();
        const auto original_site = rail::rail_station_site_layout(network.stations().front(), 0.7);
        for (const double length : {165.0, 205.0, 245.0, 305.0}) {
            const auto before = network.capture_persistent_state();
            const auto preview = network.preview_station_extension(id, length);
            CHECK(preview.success() && preview.error.empty() && preview.affected_edges.size() == 8U);
            CHECK(unchanged(network, before));
            CHECK(network.extend_station(id, length).success());
            CHECK(network.validate_invariants());
            const auto ports = network.station_ports(id);
            const auto stops = network.station_stops(id);
            CHECK(ports.size() == original_ports.size() && stops.size() == original_stops.size());
            for (std::size_t i = 0U; i < ports.size(); ++i) CHECK(ports[i].node_id == original_ports[i].node_id);
            for (std::size_t i = 0U; i < stops.size(); ++i) {
                CHECK(stops[i].node_id == original_stops[i].node_id);
                CHECK(near(stops[i].x, original_stops[i].x) && near(stops[i].z, original_stops[i].z));
            }
            CHECK(network.nodes().size() == original.nodes.size() && network.edges().size() == original.edges.size());
            const auto site = rail::rail_station_site_layout(network.stations().front(), 0.7);
            CHECK(near(site.hall.center_x, original_site.hall.center_x) &&
                near(site.hall.center_z, original_site.hall.center_z));
            CHECK(near(site.street_plaza.width, original_site.street_plaza.width));
        }
        const auto saved = network.capture_persistent_state();
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(saved));
        CHECK(restored.state_hash() == network.state_hash() && unchanged(restored, saved));
        CHECK(restored.station_ports(id).front().node_id == original_ports.front().node_id);
        CHECK(network.extend_station(id, 305.0).status == rail::RailStationExtensionStatus::NotLonger);
        CHECK(network.extend_station(id, 65.0).status == rail::RailStationExtensionStatus::NotLonger);
        CHECK(network.extend_station(99999U, 305.0).status == rail::RailStationExtensionStatus::StationMissing);
    }
    {
        // Connect every port, including west/north-facing approaches and the
        // reverse edge direction. Growth must preserve the far endpoints and
        // track offsets at translated, rotated sites, not just around (0, 0).
        for (const auto layout : {rail::RailStationLayout::LocalThreeCar,
                rail::RailStationLayout::CentralTenCar, rail::RailStationLayout::CorridorThreeCar}) {
            for (const double heading : {std::numbers::pi / 2.0, -0.81, std::numbers::pi}) {
                rail::RailNetwork network;
                const auto id = network.add_station(-83.0, 91.0, "Long rotated", terrain, 2U,
                    rail::RailElevationMode::Surface, {}, layout, heading, 65.0);
                CHECK(id != 0U);
                const auto original_ports = network.station_ports(id);
                const auto original_stops = network.station_stops(id);
                std::vector<rail::RailEdgeId> approaches;
                for (const auto& port : original_ports) {
                    const auto direction = port.end_index == 0U ? -1.0 : 1.0;
                    const auto far_x = port.x + direction * std::cos(heading) * 250.0;
                    const auto far_z = port.z + direction * std::sin(heading) * 250.0;
                    const auto built = port.end_index == 0U ?
                        network.build_track({far_x, far_z, port.x, port.z}, terrain) :
                        network.build_track({port.x, port.z, far_x, far_z}, terrain);
                    CHECK(built.success());
                    approaches.push_back(built.edge);
                }
                auto named = network.capture_persistent_state();
                named.stations.front().name = "Renamed Central platform";
                named.stations.front().civic_concourse = layout == rail::RailStationLayout::CorridorThreeCar;
                CHECK(network.restore_persistent_state(named));
                const auto before = network.capture_persistent_state();
                CHECK(network.preview_station_extension(id, 305.0).affected_edges.size() ==
                    original_ports.size() * 2U);
                CHECK(network.extend_station(id, 305.0).success());
                CHECK(network.validate_invariants());
                CHECK(network.stations().front().name == named.stations.front().name);
                CHECK(network.stations().front().civic_concourse == named.stations.front().civic_concourse);
                CHECK(network.stations().front().connected_edges == before.stations.front().connected_edges);
                const auto ports = network.station_ports(id);
                for (std::size_t i = 0U; i < ports.size(); ++i) {
                    CHECK(ports[i].node_id == original_ports[i].node_id);
                    const auto direction = ports[i].end_index == 0U ? -1.0 : 1.0;
                    CHECK(near(ports[i].x, original_ports[i].x + direction * std::cos(heading) * 120.0));
                    CHECK(near(ports[i].z, original_ports[i].z + direction * std::sin(heading) * 120.0));
                    CHECK(near(ports[i].elevation, original_ports[i].elevation));
                }
                const auto stops = network.station_stops(id);
                for (std::size_t i = 0U; i < stops.size(); ++i) {
                    CHECK(stops[i].node_id == original_stops[i].node_id);
                    CHECK(near(stops[i].x, original_stops[i].x) && near(stops[i].z, original_stops[i].z));
                }
                for (const auto approach : approaches) {
                    const auto* current = edge(network, approach);
                    const auto previous = std::find_if(before.edges.begin(), before.edges.end(),
                        [approach](const auto& value) { return value.id == approach; });
                    CHECK(current && previous != before.edges.end());
                    CHECK(current->from == previous->from && current->to == previous->to);
                    CHECK(near(current->length, 130.0) && near(current->maximum_grade, 0.0));
                }
                for (const auto& previous : before.nodes) {
                    if (std::any_of(original_ports.begin(), original_ports.end(),
                            [&](const auto& port) { return port.node_id == previous.id; })) continue;
                    const auto current = std::find_if(network.nodes().begin(), network.nodes().end(),
                        [&](const auto& node) { return node.id == previous.id; });
                    CHECK(current != network.nodes().end());
                    CHECK(current->x == previous.x && current->z == previous.z &&
                        current->elevation == previous.elevation);
                }
                const auto extended = network.capture_persistent_state();
                for (const auto repeated : {305.0, 245.0, 65.0}) {
                    CHECK(network.extend_station(id, repeated).status == rail::RailStationExtensionStatus::NotLonger);
                    CHECK(unchanged(network, extended));
                }
            }
        }
    }
    {
        // A clear plan is not permission to apply after new topology arrives.
        // Put the new junction on the final port to exercise atomic rejection.
        rail::RailNetwork network;
        const auto id = add(network, terrain);
        const auto port = network.station_port(id, 1U, 1U);
        CHECK(port);
        CHECK(network.preview_station_extension(id, 165.0).success());
        CHECK(network.build_track({port->x, port->z, port->x + 180.0, port->z}, terrain).success());
        const auto branch = network.build_track({port->x, port->z,
            port->x + 180.0, port->z + 20.0}, terrain);
        CHECK(branch.success());
        const auto blocked = network.capture_persistent_state();
        CHECK(network.extend_station(id, 165.0).status == rail::RailStationExtensionStatus::UnsafeApproach);
        CHECK(unchanged(network, blocked));
        CHECK(network.remove_edge(branch.edge));
        CHECK(network.extend_station(id, 165.0).success());
        CHECK(network.validate_invariants());
        const auto completed = network.capture_persistent_state();
        CHECK(network.extend_station(id, 165.0).status == rail::RailStationExtensionStatus::NotLonger);
        CHECK(unchanged(network, completed));
    }
    {
        // Connected double tracks, stops, service routes and asset metadata retain identity.
        rail::RailNetwork network;
        const auto a = add(network, terrain), b = add(network, terrain, 450.0, 305.0);
        std::array<rail::RailEdgeId, 2U> approaches{};
        for (unsigned track = 0U; track < 2U; ++track) {
            const auto ap = network.station_port(a, track, 1U), bp = network.station_port(b, track, 0U);
            CHECK(ap && bp);
            const auto built = network.build_track({ap->x, ap->z, bp->x, bp->z}, terrain);
            CHECK(built.success());
            approaches[track] = built.edge;
        }
        const std::array<rail::RailStationId, 2U> stops{a, b};
        const std::array<rail::RailEdgeId, 1U> route{approaches[0]};
        const auto service_id = network.create_service("Preserved service", rail::RailServiceType::Local, stops, route);
        CHECK(service_id != 0U);
        const auto service = network.services().front();
        const auto old_ports = network.station_ports(a);
        const auto old_edges = network.capture_persistent_state().edges;
        const auto old_connections = network.stations().front().connected_edges;
        CHECK(network.extend_station(a, 165.0).success());
        CHECK(network.services().front().id == service.id && network.services().front().name == service.name);
        CHECK(network.services().front().stop_points == service.stop_points);
        CHECK(network.services().front().route_edges == service.route_edges);
        CHECK(network.stations().front().connected_edges == old_connections);
        for (const auto& previous : old_edges) {
            const auto* current = edge(network, previous.id);
            CHECK(current && current->from == previous.from && current->to == previous.to);
            if (previous.id == approaches[0] || previous.id == approaches[1])
                CHECK(near(current->length, previous.length - 50.0));
        }
        CHECK(network.validate_invariants());
        auto active = network.capture_persistent_state();
        active.services.front().state = rail::RailOperatingState::Active;
        CHECK(network.restore_persistent_state(active));
        const auto before = network.capture_persistent_state();
        CHECK(network.extend_station(a, 205.0).status == rail::RailStationExtensionStatus::ActiveService);
        CHECK(unchanged(network, before));
    }
    {
        // Legacy heading was inferred from a centre connection. Expansion freezes
        // that direction instead of rebuilding the old stop nodes after a reload.
        rail::RailNetwork network;
        CHECK(network.build_track({0.0, 0.0, 100.0, 100.0}, terrain).success());
        const auto id = add(network, terrain, 0.0, 0.0, rail::RailStationLayout::LegacyCompact);
        const auto stops = network.station_stops(id);
        const auto heading = network.station_heading_radians(id);
        CHECK(near(heading, std::atan2(1.0, 1.0)));
        CHECK(network.extend_station(id, 65.0).success());
        CHECK(near(network.station_heading_radians(id), heading));
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(network.capture_persistent_state()));
        CHECK(near(restored.station_heading_radians(id), heading));
        for (std::size_t i = 0U; i < stops.size(); ++i) CHECK(restored.station_stops(id)[i].node_id == stops[i].node_id);
    }
    {
        rail::RailNetwork network;
        const rail::StationDocumentRevision revision{rail::StationDocumentKind::SurfaceSidePlatform,
            rail::rail_surface_side_platform_recipe_revision,
            {assets::make_test_asset_uuid(77U), 1U}, 42U};
        const auto id = network.add_station(0.0, 0.0, "Authored station", terrain, 2U,
            rail::RailElevationMode::Surface, revision, rail::RailStationLayout::LocalThreeCar);
        CHECK(id != 0U);
        const auto before = network.capture_persistent_state();
        CHECK(network.extend_station(id, 165.0).status == rail::RailStationExtensionStatus::UnsupportedDocument);
        CHECK(unchanged(network, before));
        CHECK(network.add_station(300.0, 0.0, "Invalid authored station", terrain, 2U,
            rail::RailElevationMode::Surface, revision, rail::RailStationLayout::LocalThreeCar, 0.0, 165.0) == 0U);
        auto broken = before;
        broken.stations.front().platform_length_metres = 165.0;
        CHECK(!network.restore_persistent_state(broken) && unchanged(network, before));
        const auto extended = add(network, terrain, 400.0, 165.0);
        CHECK(extended != 0U && !network.set_station_document(extended, revision));
    }
    {
        // Legacy station compatibility bypass ends once it has a real override.
        rail::RailNetwork network;
        const auto first = add(network, terrain, 0.0, 0.0, rail::RailStationLayout::LegacyCompact);
        const auto second = add(network, terrain, 450.0, 0.0, rail::RailStationLayout::LegacyCompact);
        const auto ap = network.station_port(first, 0U, 1U), bp = network.station_port(second, 0U, 0U);
        CHECK(ap && bp);
        const auto track = network.build_track({ap->x, ap->z, bp->x, bp->z}, terrain);
        CHECK(track.success());
        CHECK(network.extend_station(first, 65.0).success() && network.extend_station(second, 65.0).success());
        const auto port = network.station_port(first, 0U, 1U);
        const auto depot = network.add_depot(port->x, port->z, terrain);
        const std::array<rail::RailStationId, 2U> stops{first, second};
        const std::array<rail::RailEdgeId, 1U> route{track.edge};
        const auto service = network.create_service("Legacy length check", rail::RailServiceType::Local, stops, route);
        CHECK(service != 0U && depot != 0U && network.assign_depot(service, depot));
        CHECK(network.assign_trainsets(service, 1U));
        CHECK(network.set_service_formation(service, {100.0, 100.0, 1.0, 1.3}, 400U));
        const auto opening = network.service_opening_status(service);
        CHECK(opening.status == rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
        CHECK(near(opening.available_metres, 65.0) && near(opening.required_metres, 100.0));
    }
    for (unsigned scenario = 0U; scenario < 7U; ++scenario) {
        rail::RailNetwork network;
        const auto id = add(network, terrain);
        // Use the final port: a rejection must not leave earlier ports moved.
        const auto port = network.station_port(id, 1U, 1U);
        CHECK(port);
        auto expected = rail::RailStationExtensionStatus::UnsafeApproach;
        if (scenario == 0U) {
            CHECK(network.build_track({port->x, port->z, port->x + 20.0, port->z}, terrain).success());
            expected = rail::RailStationExtensionStatus::ApproachTooShort;
        } else if (scenario == 1U) {
            CHECK(network.build_track({port->x, port->z, port->x + 150.0, port->z + 10.0}, terrain).success());
        } else if (scenario == 2U) {
            CHECK(network.build_track({port->x, port->z, port->x + 150.0, port->z}, terrain).success());
            CHECK(network.build_track({port->x, port->z, port->x + 140.0, port->z + 10.0}, terrain).success());
        } else if (scenario == 3U) {
            rail::RailTrackPlacementRequest request{port->x, port->z, port->x + 150.0, port->z};
            request.start_elevation = port->elevation;
            request.end_elevation = port->elevation + 1.0;
            CHECK(network.build_track(request, terrain).success());
        } else if (scenario == 4U) {
            CHECK(network.add_depot(port->x, port->z, terrain) != 0U);
            expected = rail::RailStationExtensionStatus::SharedAsset;
        } else if (scenario == 5U) {
            CHECK(network.add_depot(port->x + 25.0, port->z, terrain) != 0U);
            expected = rail::RailStationExtensionStatus::TrackOccupied;
        } else {
            CHECK(network.build_track({60.0, -20.0, 60.0, 20.0}, terrain).success());
            expected = rail::RailStationExtensionStatus::TrackOccupied;
        }
        const auto before = network.capture_persistent_state();
        const auto rejected = network.extend_station(id, 165.0);
        CHECK(rejected.status == expected && !rejected.error.empty());
        CHECK(unchanged(network, before) && network.validate_invariants());
    }
    {
        rail::RailNetwork network;
        const auto id = add(network, terrain);
        CHECK(network.build_track({60.0, -20.0, 60.0, 20.0,
            rail::RailElevationMode::Elevated}, terrain).success());
        CHECK(network.extend_station(id, 165.0).success());
        CHECK(network.validate_invariants());
    }
    std::cout << "rail station extension: independent presets, identity, atomic safety and restore passed\n";
    return 0;
}
