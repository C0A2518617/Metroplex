#include "engine/economy/aggregate_economy.h"
#include "engine/economy/flow_units.h"
#include "engine/finance/municipal_finance.h"
#include "engine/graphics/rail_cant.h"
#include "engine/graphics/rail_fence_policy.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_taper_path.h"
#include "engine/rail/rail_upgrade.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "rail experience check failed: " << #expression << '\n'; return 1; \
} } while (false)

using namespace metroplex;

terrain::TerrainHeightfield make_flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield result(config);
    (void)result.update_residency(120.0, 60.0, 8U);
    return result;
}

struct PlayableLine {
    rail::RailNetwork network;
    rail::RailStationId first_station = 0U;
    rail::RailStationId second_station = 0U;
    rail::RailDepotId depot = 0U;
    rail::RailServiceId service = 0U;
    rail::RailEdgeId public_edge = 0U;
    rail::RailStationPort first_port{};
    rail::RailStationPort second_port{};
};

PlayableLine make_playable_line(const terrain::TerrainHeightfield& terrain) {
    PlayableLine result{};
    result.first_station = result.network.add_station(0.0, 0.0, "西駅", terrain,
        2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar);
    result.second_station = result.network.add_station(240.0, 0.0, "東駅", terrain,
        2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar);
    const auto first = result.network.station_port(result.first_station, 0U, 1U);
    const auto second = result.network.station_port(result.second_station, 0U, 0U);
    if (!first || !second) return result;
    result.first_port = *first;
    result.second_port = *second;
    const auto track = result.network.build_track({first->x, first->z,
        second->x, second->z}, terrain);
    if (!track.success()) return result;
    result.public_edge = track.edge;
    result.depot = result.network.add_depot(first->x, first->z, terrain, 8U);
    const auto first_stop = result.network.station_stop(result.first_station, 0U);
    const auto second_stop = result.network.station_stop(result.second_station, 0U);
    if (!first_stop || !second_stop) return result;
    const std::vector<rail::RailServiceStop> stops{
        {first_stop->station_id, first_stop->node_id, 0U, first_stop->track_index},
        {second_stop->station_id, second_stop->node_id, 0U, second_stop->track_index},
    };
    const std::vector<rail::RailEdgeId> route{track.edge};
    result.service = result.network.create_service("東西線",
        rail::RailServiceType::Local, stops, route);
    if (result.service == 0U ||
        !result.network.assign_depot(result.service, result.depot) ||
        !result.network.assign_trainsets(result.service, 1U)) return result;
    (void)result.network.set_service_state(result.service,
        rail::RailOperatingState::Active);
    result.network.tick(1U);
    return result;
}

const rail::RailService* find_service(const rail::RailNetwork& network,
    rail::RailServiceId id) {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const auto& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

int cant_radius_scale_test(terrain::TerrainHeightfield& terrain) {
    constexpr double pi = 3.14159265358979323846;
    constexpr int segments = 12;
    constexpr double approach = 120.0;
    double previous_cap = -1.0;
    for (const double radius : {20.0, 40.0, 80.0, 150.0}) {
        const double t = std::clamp((radius - rail::rail_minimum_curve_radius_metres) /
            (graphics::rail_cant_full_radius_m - rail::rail_minimum_curve_radius_metres), 0.0, 1.0);
        const double cap = graphics::rail_cant_limit_m * t * t * (3.0 - 2.0 * t);
        CHECK(cap >= previous_cap);
        previous_cap = cap;

        double first_peak = 0.0;
        for (const double side : {1.0}) {
            rail::RailNetwork network;
            terrain::TerrainEditResult edit;
            rail::RailPlayerBundleRequest spec{};
            spec.lane_count = 1;
            spec.centreline.push_back({-approach, 0.0});
            for (int i = 0; i <= segments; ++i) {
                const double theta = (pi / 2.0) * static_cast<double>(i) / segments;
                spec.centreline.push_back({radius * std::sin(theta),
                    side * radius * (1.0 - std::cos(theta))});
            }
            spec.centreline.push_back({radius, side * (radius + approach)});
            std::vector<rail::RailTrackPlacementRequest> requests;
            for (std::size_t i = 1; i < spec.centreline.size(); ++i) {
                const auto& a = spec.centreline[i - 1];
                const auto& b = spec.centreline[i];
                requests.push_back({a.x, a.z, b.x, b.z});
                spec.request_lanes.push_back(0);
            }
            const auto built = network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
            CHECK(built.success());
            CHECK(built.edge_ids.size() == requests.size());
            const auto& profile = graphics::rail_cant_profile(network);
            double peak = 0.0;
            for (std::size_t i = 0; i < built.edge_ids.size(); ++i) {
                const auto* edge = profile.edge(built.edge_ids[i]);
                CHECK(edge != nullptr && !edge->samples.empty());
                for (std::size_t j = 0; j < edge->samples.size(); ++j) {
                    const auto& sample = edge->samples[j];
                    peak = std::max(peak, std::abs(sample.cross_level));
                }
            }
            // Cross-level sign follows each edge's own direction, so mirrored curves are compared by magnitude only.
            // The radius is estimated over a 24 m chord, so near the tangent points a
            // curve reads up to about three times as wide as it is; allow the cap of 3R.
            const double wide = std::clamp((3.0 * radius - rail::rail_minimum_curve_radius_metres) /
                (graphics::rail_cant_full_radius_m - rail::rail_minimum_curve_radius_metres), 0.0, 1.0);
            CHECK(peak <= graphics::rail_cant_limit_m * wide * wide * (3.0 - 2.0 * wide) + 1e-9);
            if (radius == 20.0) CHECK(peak <= 0.02); // about one degree at most
            // A 12-gon is coarse, so the 24 m chord over-reads curvature at its vertices and the
            // peak stays below the cap.
            if (radius == 150.0) CHECK(peak >= 0.6 * graphics::rail_cant_limit_m);
            if (side > 0.0) first_peak = peak;
            else CHECK(std::abs(peak - first_peak) <= 0.1 * graphics::rail_cant_limit_m);
        }
    }
    return 0;
}

} // namespace

int main() {
    auto terrain = make_flat_terrain();
    CHECK(cant_radius_scale_test(terrain) == 0);
    {
        rail::RailBundle policy_bundle{};
        policy_bundle.lanes = {{0U, -2.2, {{1U, 0.0, 100.0, true}}},
            {1U, 2.2, {{2U, 0.0, 100.0, true}}}};
        const auto& lower = policy_bundle.lanes[0].edges[0];
        CHECK(graphics::rail_fence_bundle_side(policy_bundle, lower, 0U, -1.0, 50.0));
        CHECK(!graphics::rail_fence_bundle_side(policy_bundle, lower, 0U, 1.0, 50.0));
        CHECK(graphics::rail_fence_near_track(0, 0, 4, 0, 2, -4, 2, 4));
        CHECK(!graphics::rail_fence_near_track(0, 0, 4, 0, 0, 3, 4, 3));
    }
    {
        rail::RailNetwork staggered;
        terrain::TerrainEditResult staggered_edit;
        rail::RailPlayerBundleRequest original{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> original_requests{
            {0, 17.8, 98, 17.8}, {0, 22.2, 102, 22.2}};
        const auto original_result = staggered.build_tracks_with_earthworks_atomic(
            original_requests, terrain, staggered_edit, nullptr, {}, &original);
        CHECK(original_result.success());
        rail::RailSnapTarget staggered_snap{};
        staggered_snap.kind = rail::RailSnapKind::Node;
        staggered_snap.node_id = original_result.segments[0].to;
        staggered_snap.x = 98; staggered_snap.z = 17.8;
        const auto partner = staggered.parallel_track_target(staggered_snap);
        CHECK(partner && partner->kind == rail::RailSnapKind::Node &&
            partner->node_id == original_result.segments[1].to && std::abs(partner->x-102) < 1e-8);
        rail::RailPlayerBundleRequest extension{{{100, 20}, {150, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> extension_requests{
            {98, 17.8, 150, 17.8}, {partner->x, partner->z, 150, 22.2}};
        const auto extension_result = staggered.build_tracks_with_earthworks_atomic(
            extension_requests, terrain, staggered_edit, nullptr, {}, &extension);
        CHECK(extension_result.success() && staggered.validate_bundles());
        CHECK(extension_result.segments[0].from == original_result.segments[0].to &&
            extension_result.segments[1].from == original_result.segments[1].to);
    }
    // Two approaches reuse the two station ports and share the centre profile.
    {
        rail::RailNetwork approach_network;
        const auto approach_station = approach_network.add_station(0.0, 0.0, "Approach", terrain,
            2U, rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
        const auto approach_first = approach_network.station_port(approach_station, 0U, 1U);
        const auto approach_second = approach_network.station_port(approach_station, 1U, 1U);
        CHECK(approach_first && approach_second);
        const double approach_direction = approach_first->x >= 0.0 ? 1.0 : -1.0;
        const double approach_centre_z = (approach_first->z + approach_second->z) * 0.5;
        rail::RailTrackPlacementRequest approach_centre{approach_first->x, approach_centre_z,
            approach_first->x + approach_direction * 100.0, approach_centre_z};
        approach_centre.start_elevation = approach_first->elevation;
        approach_centre.end_elevation = approach_first->elevation;
        approach_centre.automatic_structure = true;
        const auto approach_checked = approach_network.validate_track(approach_centre, terrain);
        CHECK(approach_checked.success());
        CHECK(approach_checked.applied_mode == rail::RailElevationMode::Surface);
        for (const auto& station_edge : approach_network.edges()) {
            if (station_edge.station_id == approach_station && station_edge.station_internal)
                CHECK(station_edge.elevation_mode == rail::RailElevationMode::Surface);
        }
        auto low_approach = approach_centre;
        low_approach.end_elevation = *low_approach.start_elevation + 1.0;
        CHECK(approach_network.validate_track(low_approach, terrain).applied_mode == rail::RailElevationMode::Surface);
        auto high_approach = approach_centre;
        high_approach.start_elevation = *high_approach.start_elevation + 6.0;
        high_approach.end_elevation = *high_approach.end_elevation + 6.0;
        CHECK(approach_network.validate_track(high_approach, terrain).applied_mode == rail::RailElevationMode::Elevated);
        rail::RailNetwork high_station_network;
        const auto high_station_id = high_station_network.add_station(0.0, 0.0, "High", terrain,
            2U, rail::RailElevationMode::Elevated, {}, rail::RailStationLayout::LocalThreeCar);
        CHECK(high_station_id != 0U);
        CHECK(high_station_network.stations().front().elevation_mode == rail::RailElevationMode::Elevated);
        for (const auto& high_station_edge : high_station_network.edges()) {
            if (high_station_edge.station_id == high_station_id && high_station_edge.station_internal)
                CHECK(high_station_edge.elevation_mode == rail::RailElevationMode::Elevated);
        }
        auto approach_lane_first = approach_centre;
        auto approach_lane_second = approach_centre;
        approach_lane_first.start_z = approach_lane_first.end_z = approach_first->z;
        approach_lane_second.start_z = approach_lane_second.end_z = approach_second->z;
        approach_lane_first.shared_structure = approach_checked.applied_mode;
        approach_lane_second.shared_structure = approach_checked.applied_mode;
        approach_lane_first.allow_automatic_bridge = false;
        approach_lane_second.allow_automatic_bridge = false;
        const std::vector<rail::RailTrackPlacementRequest> approach_requests{approach_lane_first, approach_lane_second};
        rail::RailPlayerBundleRequest approach_bundle{{{approach_centre.start_x, approach_centre.start_z},
            {approach_centre.end_x, approach_centre.end_z}}, {0, 1}, 2};
        terrain::TerrainEditResult approach_edit;
        const auto approach_built = approach_network.build_tracks_with_earthworks_atomic(
            approach_requests, terrain, approach_edit, nullptr, {}, &approach_bundle);
        CHECK(approach_built.success() && approach_network.validate_bundles());
        CHECK(approach_network.bundles().size() == 1U && approach_network.bundles()[0].lanes.size() == 2U);
        CHECK(approach_built.segments[0].from == approach_first->node_id &&
            approach_built.segments[1].from == approach_second->node_id);
        CHECK(approach_built.segments[0].applied_mode == approach_built.segments[1].applied_mode);
        for (const auto& approach_segment : approach_built.segments) {
            const auto approach_node = std::find_if(approach_network.nodes().begin(), approach_network.nodes().end(),
                [&](const auto& node) { return node.id == approach_segment.to; });
            CHECK(approach_node != approach_network.nodes().end());
            CHECK(std::abs(approach_node->elevation - *approach_centre.end_elevation) < 1e-9);
        }
    }
    // A two-lane bundle failure rolls back both constructed tracks.
    {
        rail::RailNetwork rejected_pair_network;
        terrain::TerrainEditResult rejected_pair_edit;
        rail::RailPlayerBundleRequest rejected_pair_spec{{{0, 70}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> rejected_pair_requests{
            {0, 68, 100, 68}, {0, 72.4, 100, 72.4}};
        const auto rejected_pair_result = rejected_pair_network.build_tracks_with_earthworks_atomic(
            rejected_pair_requests, terrain, rejected_pair_edit, nullptr, {}, &rejected_pair_spec);
        CHECK(!rejected_pair_result.success() && rejected_pair_network.edges().empty());
        CHECK(rejected_pair_network.bundles().empty() && rejected_pair_network.validate_bundles());
    }
    // Adding a parallel track preserves the original bundle intervals.
    {
        rail::RailNetwork upgrade_network;
        terrain::TerrainEditResult upgrade_edit;
        rail::RailPlayerBundleRequest upgrade_spec{{{0, 40}, {100, 40}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> upgrade_requests{{0, 40, 100, 40}};
        const auto upgrade_built = upgrade_network.build_tracks_with_earthworks_atomic(
            upgrade_requests, terrain, upgrade_edit, nullptr, {}, &upgrade_spec);
        CHECK(upgrade_built.success() && upgrade_network.bundles().size() == 1U);
        const auto upgrade_plan = rail::plan_rail_upgrade(upgrade_network, upgrade_built.edge_ids[0], 2, terrain);
        CHECK(upgrade_plan.valid);
        CHECK(rail::apply_rail_upgrade(upgrade_network, upgrade_plan, terrain));
        CHECK(upgrade_network.validate_bundles() && upgrade_network.bundles().size() == 1U);
        const auto& upgrade_bundle = upgrade_network.bundles()[0];
        CHECK(upgrade_bundle.lanes.size() == 2U);
        for (const auto& upgrade_lane : upgrade_bundle.lanes) {
            CHECK(upgrade_lane.edges.size() == 1U);
            const auto upgrade_edge = std::find_if(upgrade_network.edges().begin(), upgrade_network.edges().end(),
                [&](const auto& edge) { return edge.id == upgrade_lane.edges[0].edge_id; });
            CHECK(upgrade_edge != upgrade_network.edges().end());
            CHECK(upgrade_edge->bundle_id == upgrade_bundle.id && upgrade_edge->lane_index == upgrade_lane.lane_index);
            CHECK(std::abs(upgrade_lane.edges[0].s_begin) < 1e-9 &&
                std::abs(upgrade_lane.edges[0].s_end - 100.0) < 1e-9);
        }
    }
    // Shared structure and elevations survive a transverse slope and atomic rollback.
    {
        terrain::TerrainConfig profile_config{};
        profile_config.fixture = terrain::TerrainFixture::Coastal;
        profile_config.sample_spacing = 1.0;
        profile_config.water_level = 0.0;
        terrain::TerrainHeightfield profile_terrain(profile_config);
        auto& profile_page = profile_terrain.ensure_resident({0, 0});
        for (std::uint32_t z = 0; z < profile_page.resolution; ++z)
            for (std::uint32_t x = 0; x < profile_page.resolution; ++x)
                profile_page.heights[z * profile_page.resolution + x] = 2.0F + 0.1F * static_cast<float>(z);
        profile_page.edited = true;
        rail::RailNetwork profile_network;
        rail::RailTrackPlacementRequest profile_centre{5, 10, 25, 10};
        profile_centre.start_elevation = profile_terrain.sample_render_height(5, 10);
        profile_centre.end_elevation = profile_terrain.sample_render_height(25, 10);
        profile_centre.automatic_structure = true;
        const auto centre_result = profile_network.validate_track(profile_centre, profile_terrain);
        CHECK(centre_result.success());
        auto profile_first = profile_centre;
        auto profile_second = profile_centre;
        profile_first.start_z = profile_first.end_z = 7.8;
        profile_second.start_z = profile_second.end_z = 12.2;
        profile_first.shared_structure = centre_result.applied_mode;
        profile_second.shared_structure = centre_result.applied_mode;
        const std::vector<rail::RailTrackPlacementRequest> profile_requests{profile_first, profile_second};
        rail::RailPlayerBundleRequest profile_spec{{{5,10},{25,10}}, {0,1}, 2};
        terrain::TerrainEditResult profile_edit;
        const auto profile_built = profile_network.build_tracks_with_earthworks_atomic(
            profile_requests, profile_terrain, profile_edit, nullptr, {}, &profile_spec);
        CHECK(profile_built.success() && profile_built.segments.size() == 2U);
        CHECK(profile_built.segments[0].applied_mode == profile_built.segments[1].applied_mode);
        const auto profile_height = [&](rail::RailNodeId id) {
            const auto nodes = profile_network.nodes();
            const auto node = std::find_if(nodes.begin(), nodes.end(),
                [id](const auto& candidate) { return candidate.id == id; });
            return node == nodes.end() ? -10000.0 : node->elevation;
        };
        CHECK(std::abs(profile_height(profile_built.segments[0].from) - *profile_centre.start_elevation) < 1e-9);
        CHECK(std::abs(profile_height(profile_built.segments[1].from) - *profile_centre.start_elevation) < 1e-9);
        CHECK(std::abs(profile_height(profile_built.segments[0].to) - *profile_centre.end_elevation) < 1e-9);
        CHECK(std::abs(profile_height(profile_built.segments[1].to) - *profile_centre.end_elevation) < 1e-9);
        rail::RailNetwork single_network;
        const auto single_result = single_network.validate_track(profile_centre, profile_terrain);
        const auto single_built = single_network.build_track(profile_centre, profile_terrain);
        CHECK(single_result.success() && single_built.success());
        CHECK(single_built.applied_mode == single_result.applied_mode);
        CHECK(std::abs(single_built.maximum_grade - single_result.maximum_grade) < 1e-9);

        auto& shore_page = profile_terrain.ensure_resident({0, 0});
        for (std::uint32_t z = 0; z < shore_page.resolution; ++z)
            for (std::uint32_t x = 0; x < shore_page.resolution; ++x)
                shore_page.heights[z * shore_page.resolution + x] = z >= 12U ? -1.0F : 2.0F;
        shore_page.edited = true;
        const auto shore_hydrology = terrain::HydrologySnapshot::build(profile_terrain);
        const auto shore_water = terrain::WaterGeographySnapshot::build(profile_terrain, shore_hydrology);
        CHECK(!shore_water.sample(10, 7.8, 1.0) && shore_water.sample(10, 12.2, 1.0));
        profile_first.start_elevation = profile_first.end_elevation = 2.0;
        profile_second.start_elevation = profile_second.end_elevation = 2.0;
        profile_first.shared_structure = profile_second.shared_structure = rail::RailElevationMode::Surface;
        const std::vector<rail::RailTrackPlacementRequest> shore_requests{profile_first, profile_second};
        rail::RailNetwork shore_network;
        terrain::TerrainEditResult shore_edit;
        const auto shore_built = shore_network.build_tracks_with_earthworks_atomic(
            shore_requests, profile_terrain, shore_edit, &shore_water, {}, &profile_spec);
        CHECK(!shore_built.success() && shore_network.edges().empty());
    }
    // Sample two parallel offsets and submit them through the player transaction.
    // The second fixture joins two opposite 30-degree arcs into an S curve.
    for (const bool s_curve : {false, true}) {
        rail::RailNetwork curved;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{};
        spec.lane_count = 2;
        std::vector<rail::RailTrackPlacementRequest> requests;
        std::vector<std::vector<rail::RailAlignmentPoint>> paths(2);
        constexpr double pi = 3.14159265358979323846;
        for (int i = 0; i <= 12; ++i) {
            const double t = static_cast<double>(i) / 12.0;
            const double theta = s_curve ? (t <= 0.5 ? t * pi / 3.0 : (1.0-t) * pi / 3.0) : t * pi / 3.0;
            double x, z;
            if (!s_curve || t <= 0.5) {
                x = 150.0 * std::sin(theta);
                z = 150.0 * (1.0-std::cos(theta));
            } else {
                x = 150.0 * (1.0-std::sin(theta));
                z = 150.0 * (1.0+std::cos(theta)-2.0*std::cos(pi/6.0));
            }
            spec.centreline.push_back({x,z});
            for (int lane=0; lane<2; ++lane) {
                const double offset = lane == 0 ? -2.2 : 2.2;
                paths[lane].push_back({x-offset*std::sin(theta),z+offset*std::cos(theta)});
            }
        }
        for (std::uint8_t lane=0; lane<2; ++lane) for (std::size_t i=1; i<paths[lane].size(); ++i) {
            const auto& a=paths[lane][i-1]; const auto& b=paths[lane][i];
            requests.push_back({a.x,a.z,b.x,b.z}); spec.request_lanes.push_back(lane);
        }
        const auto built=curved.build_tracks_with_earthworks_atomic(requests,terrain,edit,nullptr,{},&spec);
        CHECK(built.success() && curved.bundles().size()==1U && curved.validate_bundles());
        const auto& bundle=curved.bundles().front();
        CHECK(bundle.lanes.size()==2U);
        std::unordered_set<rail::RailEdgeId> seen;
        for (const auto& lane : bundle.lanes) {
            CHECK(lane.edges.size()==12U);
            for (std::size_t i=0; i<lane.edges.size(); ++i) {
                const auto& entry=lane.edges[i];
                CHECK(seen.insert(entry.edge_id).second && entry.s_begin<entry.s_end);
                if (i) CHECK(std::abs(lane.edges[i-1].s_end-entry.s_begin)<1e-7);
            }
        }
        CHECK(seen.size()==built.edge_ids.size());
        for (const auto id : built.edge_ids) CHECK(seen.contains(id));
    }
    {
        rail::RailNetwork reverse;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0,0},{100,0}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> requests{{100,0,0,0}};
        CHECK(reverse.build_tracks_with_earthworks_atomic(requests,terrain,edit,nullptr,{},&spec).success());
        CHECK(reverse.bundles().size()==1U && reverse.validate_bundles());
        const auto& entry=reverse.bundles()[0].lanes[0].edges[0];
        CHECK(!entry.forward && entry.s_begin<entry.s_end);
    }
    {
        // An almost reversing centreline collapses both endpoint projections.
        rail::RailNetwork sharp;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0,0},{100,0},{0,0.01}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> requests{{120,0,120,20}};
        const auto built=sharp.build_tracks_with_earthworks_atomic(requests,terrain,edit,nullptr,{},&spec);
        CHECK(built.success() && sharp.bundles().empty() && sharp.validate_bundles());
        CHECK(sharp.edges().size()==1U && sharp.edges()[0].bundle_id==0U &&
            sharp.edges()[0].lane_index==0U && sharp.edges()[0].build_operation_id==0U);
    }
    {
        // create_bundle rejects the empty second lane after an operation ID is allocated.
        rail::RailNetwork incomplete;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0,0},{100,0}}, {0}, 2};
        const std::vector<rail::RailTrackPlacementRequest> requests{{0,0,100,0}};
        const auto built=incomplete.build_tracks_with_earthworks_atomic(requests,terrain,edit,nullptr,{},&spec);
        CHECK(built.success() && incomplete.bundles().empty() && incomplete.validate_bundles());
        CHECK(incomplete.edges().size()==1U && incomplete.edges()[0].bundle_id==0U &&
            incomplete.edges()[0].lane_index==0U && incomplete.edges()[0].build_operation_id==0U);
        CHECK(incomplete.capture_persistent_state().next_build_operation_id==2U);
    }
    // Exercise the same opt-in transaction used by player construction.
    {
        rail::RailNetwork built_network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest single{{{0, 0}, {100, 0}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> first{{0, 0, 100, 0}};
        CHECK(built_network.build_tracks_with_earthworks_atomic(first, terrain, edit, nullptr, {}, &single).success());
        CHECK(built_network.bundles().size() == 1U);
        CHECK(built_network.bundles()[0].lanes.size() == 1U);
        const auto first_bundle = built_network.bundles()[0].id;
        const auto first_operation = built_network.bundles()[0].build_operation_id;
        CHECK(built_network.validate_bundles(nullptr));
        rail::RailPlayerBundleRequest branch{{{50, 0}, {65, 10}, {70, 30}}, {0, 0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> branch_requests{{50, 0, 65, 10}, {65, 10, 70, 30}};
        CHECK(built_network.build_tracks_with_earthworks_atomic(branch_requests, terrain, edit, nullptr, {}, &branch).success());
        CHECK(built_network.bundles().size() == 2U);
        CHECK(built_network.bundles()[0].lanes[0].edges.size() == 2U);
        CHECK(built_network.bundles()[1].build_operation_id != first_operation);
        for (const auto& item : built_network.bundles()[0].lanes[0].edges) {
            const auto found = std::find_if(built_network.edges().begin(), built_network.edges().end(),
                [&](const auto& edge) { return edge.id == item.edge_id; });
            CHECK(found != built_network.edges().end() && found->bundle_id == first_bundle);
        }
        CHECK(built_network.validate_bundles(nullptr));
        const auto before = built_network.capture_persistent_state();
        const auto before_hash = built_network.state_hash();
        rail::RailPlayerBundleRequest rejected{{{0, 80}, {100, 80}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> reject_requests{{0, 80, 100, 80}};
        CHECK(!built_network.build_tracks_with_earthworks_atomic(reject_requests, terrain, edit, nullptr,
            [](const rail::RailConstructionFootprint&) { return true; }, &rejected).success());
        CHECK(built_network.bundles().size() == 2U);
        CHECK(built_network.state_hash() == before_hash && built_network.validate_bundles());
        CHECK(built_network.capture_persistent_state().next_build_operation_id == before.next_build_operation_id);
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(before, nullptr));
        CHECK(restored.bundles().size() == 2U && restored.validate_bundles(nullptr));
    }
    // Free bundle ends resolve from every lane; one connected lane closes the whole end.
    for (const std::size_t lane_count : {2U, 4U}) {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {}, lane_count};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (std::size_t i = 0; i < lane_count; ++i) {
            const double z = 20.0 + (static_cast<double>(i) - (lane_count - 1.0) / 2.0) * 4.4;
            requests.push_back({0, z, 100, z});
            spec.request_lanes.push_back(static_cast<std::uint8_t>(i));
        }
        CHECK(network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
        const auto bundle_id = network.bundles()[0].id;
        std::vector<rail::RailNodeId> starts, ends;
        for (const auto& lane : network.bundles()[0].lanes) {
            const auto& first = lane.edges.front();
            const auto& last = lane.edges.back();
            const auto first_edge = std::find_if(network.edges().begin(), network.edges().end(),
                [&](const auto& edge) { return edge.id == first.edge_id; });
            const auto last_edge = std::find_if(network.edges().begin(), network.edges().end(),
                [&](const auto& edge) { return edge.id == last.edge_id; });
            CHECK(first_edge != network.edges().end() && last_edge != network.edges().end());
            starts.push_back(first.forward ? first_edge->from : first_edge->to);
            ends.push_back(last.forward ? last_edge->to : last_edge->from);
        }
        for (const bool at_start : {true, false}) {
            const auto& nodes = at_start ? starts : ends;
            for (const auto node_id : nodes) {
                const auto end = network.find_bundle_end_at_node(node_id);
                CHECK(end && end->bundle_id == bundle_id && end->at_start == at_start);
                CHECK(std::abs(end->s - (at_start ? 0.0 : 100.0)) < 1e-6);
                CHECK(end->lanes.size() == lane_count && end->elevations.size() == lane_count);
                CHECK(std::abs(end->outward_tangent_x - (at_start ? -1.0 : 1.0)) < 1e-6);
                CHECK(std::abs(end->outward_tangent_z) < 1e-6);
                for (std::size_t i = 0; i < lane_count; ++i) {
                    const auto endpoint = std::find_if(network.nodes().begin(), network.nodes().end(),
                        [&](const auto& n) { return n.id == nodes[i]; });
                    CHECK(endpoint != network.nodes().end());
                    CHECK(std::hypot(end->lanes[i].x - endpoint->x, end->lanes[i].z - endpoint->z) < 1e-6);
                    CHECK(std::abs(end->elevations[i] - endpoint->elevation) < 1e-6);
                    CHECK(std::abs(end->lanes[i].tangent_x - 1.0) < 1e-6);
                }
            }
        }
        CHECK(!network.find_bundle_end_at_node(999999999U));
        const double first_z = requests[0].end_z;
        CHECK(network.build_track({100, first_z, 150, first_z}, terrain).success());
        for (const auto node_id : ends) CHECK(!network.find_bundle_end_at_node(node_id));
        CHECK(network.find_bundle_end_at_node(starts[0]));
    }
    {
        rail::RailNetwork single;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> requests{{0, 20, 100, 20}};
        const auto built = single.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success());
        const auto edge = std::find_if(single.edges().begin(), single.edges().end(),
            [&](const auto& item) { return item.id == built.edge_ids[0]; });
        CHECK(edge != single.edges().end() && !single.find_bundle_end_at_node(edge->to));
        auto state = single.capture_persistent_state();
        const auto isolated = state.next_node_id++;
        state.nodes.push_back({isolated, 500, 500, 0});
        CHECK(single.restore_persistent_state(state));
        CHECK(!single.find_bundle_end_at_node(isolated));
    }
    {
        rail::RailNetwork network;
        const auto first = network.build_track({0, 20, 100, 20}, terrain);
        const auto second = network.build_track({100, 24.4, 0, 24.4}, terrain);
        CHECK(first.success() && second.success());
        const auto operation = network.allocate_build_operation_id();
        const std::vector<rail::RailAlignmentPoint> centre{{0, 22.2}, {100, 22.2}};
        const auto id = network.create_bundle(operation, centre, 4.4,
            {{{first.edge, 0.0, 100.0, true}}, {{second.edge, 0.0, 100.0008, false}}});
        CHECK(id != 0U);
        const auto end = network.find_bundle_end_at_node(second.from);
        CHECK(end && !end->at_start && std::abs(end->s - 100.0004) < 1e-8);
        CHECK(end->lanes.size() == 2U && end->lanes[1].edge_fraction == 0.0);
        CHECK(std::abs(end->lanes[1].x - 100.0) < 1e-6 && end->lanes[1].tangent_x > 0.999999);
        // A wider discrepancy must reject the same end, even when each lane is free.
        rail::RailNetwork staggered;
        const auto a = staggered.build_track({0, 20, 100, 20}, terrain);
        const auto b = staggered.build_track({0, 24.4, 100, 24.4}, terrain);
        CHECK(a.success() && b.success());
        const auto op = staggered.allocate_build_operation_id();
        CHECK(staggered.create_bundle(op, centre, 4.4,
            {{{a.edge, 0.0, 100.0, true}}, {{b.edge, 0.0, 100.002, true}}}) != 0U);
        CHECK(!staggered.find_bundle_end_at_node(a.to));
    }
    {
        rail::RailNetwork paired;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> requests{{0, 17.8, 100, 17.8}, {0, 22.2, 100, 22.2}};
        CHECK(paired.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
        CHECK(paired.bundles().size() == 1U && paired.bundles()[0].lanes.size() == 2U);
        CHECK(std::abs(paired.bundles()[0].lanes[0].lateral_offset_metres + 2.2) < 1e-9);
        CHECK(std::abs(paired.bundles()[0].lanes[1].lateral_offset_metres - 2.2) < 1e-9);
        for (const auto& lane : paired.bundles()[0].lanes) for (const auto& item : lane.edges) {
            const auto found = std::find_if(paired.edges().begin(), paired.edges().end(),
                [&](const auto& edge) { return edge.id == item.edge_id; });
            CHECK(found != paired.edges().end() && found->bundle_id == paired.bundles()[0].id &&
                found->lane_index == lane.lane_index);
        }
        CHECK(paired.validate_bundles(nullptr));
    }
    {
        rail::RailNetwork merge;
        terrain::TerrainEditResult edit;
        const auto single = merge.build_track({0, 0, 50, 0}, terrain);
        CHECK(single.success());
        const std::vector<rail::RailAlignmentPoint> centre{{50, 0}, {150, 0}};
        std::vector<rail::RailTrackPlacementRequest> requests;
        std::vector<std::uint8_t> request_lanes;
        for (std::uint8_t lane = 0; lane < 2; ++lane) {
            const auto path = rail::tapered_offset_path(centre, lane == 0 ? -2.2 : 2.2, 30, 0);
            CHECK(path.size() > 2U);
            for (std::size_t i = 1; i < path.size(); ++i) {
                requests.push_back({path[i-1].x, path[i-1].z, path[i].x, path[i].z});
                request_lanes.push_back(lane);
            }
        }
        rail::RailPlayerBundleRequest spec{centre, request_lanes, 2};
        auto invalid = spec;
        invalid.centreline = {{50, 0}};
        const auto before = merge.state_hash();
        CHECK(!merge.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &invalid).success());
        CHECK(merge.state_hash() == before);
        const auto built = merge.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success());
        CHECK(std::count_if(merge.edges().begin(), merge.edges().end(), [&](const auto& edge) {
            return edge.from == single.to || edge.to == single.to;
        }) == 3);
        CHECK(merge.bundles().size() == 1U && merge.bundles()[0].lanes.size() == 2U && merge.validate_bundles());
        const auto lane_edge = merge.bundles()[0].lanes[0].edges.back().edge_id;
        auto operation_removal = merge;
        const auto operation_edges = operation_removal.edges_in_build_operation(lane_edge);
        CHECK(operation_edges.size() == built.edge_ids.size());
        CHECK(operation_removal.remove_build_operation(lane_edge) == operation_edges.size());
        CHECK(operation_removal.bundles().empty() && operation_removal.validate_bundles());
        CHECK(std::any_of(operation_removal.edges().begin(), operation_removal.edges().end(),
            [&](const auto& edge) { return edge.id == single.edge; }));
        CHECK(std::any_of(operation_removal.nodes().begin(), operation_removal.nodes().end(),
            [&](const auto& node) { return node.id == single.to; }));
        CHECK(merge.remove_track_section(lane_edge, 0.5) > 0U);
        CHECK(std::any_of(merge.edges().begin(), merge.edges().end(), [&](const auto& edge) { return edge.id == single.edge; }));
        CHECK(merge.bundles().empty() && merge.validate_bundles());
    }
    // Branch both lanes from actual points in the middle of an existing bundle.
    {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest main_spec{{{0, 20}, {120, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> main_requests{
            {0, 17.8, 120, 17.8}, {0, 22.2, 120, 22.2}};
        CHECK(network.build_tracks_with_earthworks_atomic(main_requests, terrain, edit, nullptr, {}, &main_spec).success());
        CHECK(network.bundles().size() == 1U && network.validate_bundles());
        const auto main_id = network.bundles()[0].id;
        const auto main_operation = network.bundles()[0].build_operation_id;
        const auto station = network.resolve_bundle_station(main_id, 50.0);
        CHECK(station && station->size() == 2U);
        std::vector<rail::RailAlignmentPoint> starts;
        for (const auto& lane : *station) starts.push_back({lane.x, lane.z});
        constexpr double angle = 3.14159265358979323846 / 12.0;
        const std::vector<rail::RailAlignmentPoint> centre{{50, 20},
            {50 + 60*std::cos(angle), 20 + 60*std::sin(angle)}};
        const std::vector<double> offsets{-2.2, 2.2};
        const auto paths = rail::branch_lane_paths(centre, offsets, starts, 30.0);
        CHECK(paths.size() == 2U);
        std::vector<rail::RailTrackPlacementRequest> requests;
        rail::RailPlayerBundleRequest spec{centre, {}, 2};
        for (std::uint8_t lane = 0; lane < 2; ++lane) {
            for (std::size_t i = 1; i < paths[lane].size(); ++i) {
                const auto& a = paths[lane][i-1];
                const auto& b = paths[lane][i];
                requests.push_back({a.x, a.z, b.x, b.z});
                spec.request_lanes.push_back(lane);
            }
        }
        auto invalid = spec;
        invalid.centreline.resize(1);
        const auto before = network.state_hash();
        CHECK(!network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &invalid).success());
        CHECK(network.state_hash() == before && network.validate_bundles());
        const auto built = network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success() && network.bundles().size() == 2U && network.validate_bundles());
        const auto branch_id = network.bundles().back().id;
        CHECK(branch_id != main_id && network.bundles().back().build_operation_id != main_operation);
        CHECK(network.bundle(main_id) && network.bundle(main_id)->lanes.size() == 2U);
        for (const auto& start : starts) {
            const auto node = std::find_if(network.nodes().begin(), network.nodes().end(), [&](const auto& n) {
                return std::hypot(n.x-start.x, n.z-start.z) < 1e-8;
            });
            CHECK(node != network.nodes().end());
            CHECK(std::count_if(network.edges().begin(), network.edges().end(), [&](const auto& edge) {
                return edge.from == node->id || edge.to == node->id;
            }) == 3);
        }
        const auto selected = network.bundle(branch_id)->lanes[0].edges[0].edge_id;
        const auto operation_edges = network.edges_in_build_operation(selected);
        CHECK(operation_edges.size() == built.edge_ids.size());
        CHECK(network.remove_build_operation(selected) == operation_edges.size());
        CHECK(!network.bundle(branch_id) && network.bundle(main_id) && network.bundles().size() == 1U);
        CHECK(network.bundle(main_id)->build_operation_id == main_operation && network.validate_bundles());
        CHECK(network.bundle(main_id)->lanes.size() == 2U);
        for (const auto& lane : network.bundle(main_id)->lanes) CHECK(lane.edges.size() == 2U);
    }
    // Branch a pair from the middle two lanes of an existing four-track bundle.
    {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest main_spec{{{0, 20}, {120, 20}}, {0, 1, 2, 3}, 4};
        const std::vector<rail::RailTrackPlacementRequest> main_requests{
            {0, 13.4, 120, 13.4}, {0, 17.8, 120, 17.8},
            {0, 22.2, 120, 22.2}, {0, 26.6, 120, 26.6}};
        CHECK(network.build_tracks_with_earthworks_atomic(main_requests, terrain, edit, nullptr, {}, &main_spec).success());
        CHECK(network.bundles().size() == 1U && network.validate_bundles());
        const auto main_id = network.bundles()[0].id;
        const auto main_operation = network.bundles()[0].build_operation_id;
        const auto station = network.resolve_bundle_station(main_id, 50.0);
        CHECK(station && station->size() == 4U);
        std::vector<rail::RailAlignmentPoint> starts;
        for (std::size_t lane : {1U, 2U})
            starts.push_back({(*station)[lane].x, (*station)[lane].z});
        constexpr double angle = 3.14159265358979323846 / 90.0;
        const std::vector<rail::RailAlignmentPoint> centre{{50, 20},
            {50 + 60*std::cos(angle), 20 + 60*std::sin(angle)}};
        const std::vector<double> offsets{-2.2, 2.2};
        const auto paths = rail::branch_lane_paths(centre, offsets, starts, 30.0);
        CHECK(paths.size() == 2U);
        std::vector<rail::RailTrackPlacementRequest> requests;
        rail::RailPlayerBundleRequest spec{centre, {}, 2};
        for (std::uint8_t lane = 0; lane < 2; ++lane) {
            for (std::size_t i = 1; i < paths[lane].size(); ++i) {
                const auto& a = paths[lane][i-1];
                const auto& b = paths[lane][i];
                requests.push_back({a.x, a.z, b.x, b.z});
                spec.request_lanes.push_back(lane);
            }
        }
        auto invalid = spec;
        invalid.centreline.resize(1);
        const auto before = network.state_hash();
        CHECK(!network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &invalid).success());
        CHECK(network.state_hash() == before && network.validate_bundles());
        const auto built = network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success() && network.bundles().size() == 2U && network.validate_bundles());
        const auto branch_id = network.bundles().back().id;
        CHECK(branch_id != main_id && network.bundles().back().build_operation_id != main_operation);
        CHECK(network.bundle(main_id) && network.bundle(main_id)->lanes.size() == 4U);
        for (const auto& start : starts) {
            const auto node = std::find_if(network.nodes().begin(), network.nodes().end(), [&](const auto& n) {
                return std::hypot(n.x-start.x, n.z-start.z) < 1e-8;
            });
            CHECK(node != network.nodes().end());
            CHECK(std::count_if(network.edges().begin(), network.edges().end(), [&](const auto& edge) {
                return edge.from == node->id || edge.to == node->id;
            }) == 3);
        }
        const auto selected = network.bundle(branch_id)->lanes[0].edges[0].edge_id;
        const auto operation_edges = network.edges_in_build_operation(selected);
        CHECK(operation_edges.size() == built.edge_ids.size());
        CHECK(network.remove_build_operation(selected) == operation_edges.size());
        CHECK(!network.bundle(branch_id) && network.bundle(main_id) && network.bundles().size() == 1U);
        CHECK(network.bundle(main_id)->build_operation_id == main_operation && network.validate_bundles());
        CHECK(network.bundle(main_id)->lanes.size() == 4U);
        for (std::size_t lane = 0; lane < 4; ++lane)
            CHECK(network.bundle(main_id)->lanes[lane].edges.size() == (lane == 1 || lane == 2 ? 2U : 1U));
    }
    // Continue into four lanes from the end of four lanes, or from two shared end points.
    for (const std::size_t main_lanes : {4U, 2U}) {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest main_spec{{{0, 20}, {120, 20}}, {}, main_lanes};
        std::vector<rail::RailTrackPlacementRequest> main_requests;
        for (std::size_t lane = 0; lane < main_lanes; ++lane) {
            const double z = 20.0 + (static_cast<double>(lane) - (main_lanes - 1.0) / 2.0) * 4.4;
            main_requests.push_back({0, z, 120, z});
            main_spec.request_lanes.push_back(static_cast<std::uint8_t>(lane));
        }
        CHECK(network.build_tracks_with_earthworks_atomic(main_requests, terrain, edit, nullptr, {}, &main_spec).success());
        const auto main_id = network.bundles()[0].id;
        const auto main_operation = network.bundles()[0].build_operation_id;
        const auto station = network.resolve_bundle_station(main_id, 120.0);
        CHECK(station && station->size() == main_lanes);
        std::vector<rail::RailAlignmentPoint> starts;
        for (std::size_t lane = 0; lane < 4; ++lane) {
            const auto& point = (*station)[main_lanes == 4 ? lane : lane / 2];
            starts.push_back({point.x, point.z});
        }
        constexpr double angle = 3.14159265358979323846 / 60.0;
        const std::vector<rail::RailAlignmentPoint> centre{{120, 20},
            {120 + 60 * std::cos(angle), 20 + 60 * std::sin(angle)}};
        const std::vector<double> offsets{-6.6, -2.2, 2.2, 6.6};
        const auto paths = rail::branch_lane_paths(centre, offsets, starts, 30.0);
        CHECK(paths.size() == 4U);
        std::vector<rail::RailTrackPlacementRequest> requests;
        rail::RailPlayerBundleRequest spec{centre, {}, 4};
        for (std::uint8_t lane = 0; lane < 4; ++lane) {
            spec.allowed_connections.push_back({lane, starts[lane].x, starts[lane].z});
            for (std::size_t i = 1; i < paths[lane].size(); ++i) {
                const auto& a = paths[lane][i-1]; const auto& b = paths[lane][i];
                requests.push_back({a.x, a.z, b.x, b.z});
                spec.request_lanes.push_back(lane);
            }
        }
        const auto before = network.state_hash();
        auto missing = spec; missing.allowed_connections.pop_back();
        CHECK(!network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &missing).success());
        CHECK(network.state_hash() == before && network.validate_bundles());
        auto shifted = spec; shifted.allowed_connections[0].x += 1.0;
        CHECK(!network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &shifted).success());
        CHECK(network.state_hash() == before && network.validate_bundles());
        auto other = network;
        const auto& end = paths[3].back();
        CHECK(other.build_track({end.x, end.z, end.x + 20, end.z}, terrain).success());
        const auto other_before = other.state_hash();
        CHECK(!other.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
        CHECK(other.state_hash() == other_before && other.validate_bundles());
        const auto built = network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success() && network.bundles().size() == 2U && network.validate_bundles());
        const auto branch_id = network.bundles().back().id;
        CHECK(branch_id != main_id && network.bundles().back().build_operation_id != main_operation);
        CHECK(network.bundle(main_id) && network.bundle(main_id)->lanes.size() == main_lanes);
        CHECK(network.bundle(branch_id) && network.bundle(branch_id)->lanes.size() == 4U);
        if (main_lanes == 4U) {
            const auto& branch = *network.bundle(branch_id);
            for (const auto& lane : branch.lanes) {
                const auto& entry = lane.edges.back();
                const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
                    [&](const auto& item) { return item.id == entry.edge_id; });
                CHECK(edge != network.edges().end());
                const auto bundle_end = network.find_bundle_end_at_node(entry.forward ? edge->to : edge->from);
                CHECK(bundle_end && bundle_end->bundle_id == branch_id && !bundle_end->at_start && bundle_end->lanes.size() == 4U);
            }
        }
        for (std::size_t lane = 0; lane < main_lanes; ++lane) {
            const auto& point = (*station)[lane];
            const auto node = std::find_if(network.nodes().begin(), network.nodes().end(), [&](const auto& n) {
                return std::hypot(n.x - point.x, n.z - point.z) < 1e-8;
            });
            CHECK(node != network.nodes().end());
            const auto degree = std::count_if(network.edges().begin(), network.edges().end(), [&](const auto& edge) {
                return edge.from == node->id || edge.to == node->id;
            });
            CHECK(main_lanes == 4 ? degree == 2 : degree >= 3);
        }
        const auto selected = network.bundle(branch_id)->lanes[0].edges[0].edge_id;
        const auto operation_edges = network.edges_in_build_operation(selected);
        CHECK(operation_edges.size() == built.edge_ids.size());
        CHECK(network.remove_build_operation(selected) == operation_edges.size());
        CHECK(!network.bundle(branch_id) && network.bundle(main_id) && network.bundles().size() == 1U);
        CHECK(network.bundle(main_id)->build_operation_id == main_operation && network.validate_bundles());
    }
    // An authorization cannot be reused by another segment of the same lane.
    {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        CHECK(network.build_track({-50, 13.4, 0, 13.4}, terrain).success());
        const auto before = network.state_hash();
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 0}, 4};
        spec.allowed_connections.push_back({0, 0, 13.4});
        const std::vector<rail::RailTrackPlacementRequest> requests{
            {0, 13.4, 20, 13.4}, {0, 13.4, 20, 18.0}};
        const auto rejected = network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(!rejected.success() && rejected.failed_segment == 1U);
        CHECK(network.state_hash() == before);
    }
    // Quad construction rejects actual connections to the original topology, including
    // a split, even when environment constraints are bypassed.
    for (const bool split : {false, true}) {
        rail::RailNetwork connected;
        terrain::TerrainEditResult edit;
        CHECK(connected.build_track({-50, 13.4, split ? 50.0 : 0.0, 13.4}, terrain).success());
        const auto before = connected.state_hash();
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1, 2, 3}, 4};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (const double offset : {-6.6, -2.2, 2.2, 6.6}) {
            requests.push_back({0, 20.0 + offset, 100, 20.0 + offset});
            requests.back().ignore_environment_constraints = true;
        }
        const auto rejected = connected.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(!rejected.success() && !rejected.error.empty());
        CHECK(connected.state_hash() == before);
    }
    {
        rail::RailNetwork nearby;
        terrain::TerrainEditResult edit;
        CHECK(nearby.build_track({-50, 13.3, 0, 13.3}, terrain).success());
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1, 2, 3}, 4};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (const double offset : {-6.6, -2.2, 2.2, 6.6})
            requests.push_back({0, 20.0 + offset, 100, 20.0 + offset});
        CHECK(nearby.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
    }
    // Upgrading a quad is rejected, including when the selected edge leads into it.
    {
        rail::RailNetwork quad;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1, 2, 3}, 4};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (const double offset : {-6.6, -2.2, 2.2, 6.6})
            requests.push_back({0, 20.0 + offset, 100, 20.0 + offset});
        const auto built = quad.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success());
        const auto extension = quad.build_track({100, 13.4, 150, 13.4}, terrain);
        CHECK(extension.success());
        const auto before = quad.state_hash();
        for (const auto id : {built.edge_ids[0], extension.edge}) {
            const auto plan = rail::plan_rail_upgrade(quad, id, 1, terrain);
            CHECK(!plan.valid && !plan.reason.empty());
            CHECK(!rail::apply_rail_upgrade(quad, plan, terrain));
            CHECK(quad.state_hash() == before);
        }
    }
    // A quad found as the parallel companion is protected as well.
    {
        rail::RailNetwork quad;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1, 2, 3}, 4};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (const double offset : {-6.6, -2.2, 2.2, 6.6})
            requests.push_back({0, 20.0 + offset, 100, 20.0 + offset});
        CHECK(quad.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
        const auto single = quad.build_track({0, 9.0, 100, 9.0}, terrain);
        CHECK(single.success());
        const auto before = quad.state_hash();
        const auto plan = rail::plan_rail_upgrade(quad, single.edge, 1, terrain);
        CHECK(!plan.valid && !plan.reason.empty());
        CHECK(!rail::apply_rail_upgrade(quad, plan, terrain));
        CHECK(quad.state_hash() == before);
    }
    {
        rail::RailNetwork pair;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> requests{{0, 17.8, 100, 17.8}, {0, 22.2, 100, 22.2}};
        const auto built = pair.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec);
        CHECK(built.success());
        const auto plan = rail::plan_rail_upgrade(pair, built.edge_ids[0], 1, terrain);
        CHECK(plan.valid && rail::apply_rail_upgrade(pair, plan, terrain));
        CHECK(pair.validate_bundles() && pair.edges().size() == 1U);
    }
    // Four tracks (quad) are one atomic build: one bundle with four ordered lanes, and demolishing any
    // lane removes the whole bundle section.
    for (const std::size_t selected_lane : {0U, 3U}) {
        rail::RailNetwork quad;
        terrain::TerrainEditResult quad_edit;
        rail::RailPlayerBundleRequest quad_spec{{{0, 20}, {100, 20}}, {0, 0, 1, 2, 3}, 4};
        quad_spec.request_lanes = {0, 1, 2, 3};
        std::vector<rail::RailTrackPlacementRequest> quad_requests;
        for (const double offset : {-6.6, -2.2, 2.2, 6.6})
            quad_requests.push_back({0, 20.0 + offset, 100, 20.0 + offset});
        CHECK(quad.build_tracks_with_earthworks_atomic(quad_requests, terrain, quad_edit, nullptr, {},
            &quad_spec).success());
        CHECK(quad.bundles().size() == 1U && quad.bundles()[0].lanes.size() == 4U && quad.validate_bundles());
        CHECK(quad.remove_track_section(quad.bundles()[0].lanes[selected_lane].edges[0].edge_id) == 4U);
        CHECK(quad.edges().empty() && quad.bundles().empty() && quad.validate_bundles());
    }
    // Demolition of either lane removes the whole bundle section.
    for (const std::size_t selected_lane : {0U, 1U}) {
        rail::RailNetwork demolition;
        terrain::TerrainEditResult demolition_edit;
        rail::RailPlayerBundleRequest demolition_spec{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> demolition_requests{
            {0, 17.8, 100, 17.8}, {0, 22.2, 100, 22.2}};
        CHECK(demolition.build_tracks_with_earthworks_atomic(demolition_requests, terrain,
            demolition_edit, nullptr, {}, &demolition_spec).success());
        CHECK(demolition.bundles().size() == 1U && demolition.bundles()[0].lanes.size() == 2U);
        const auto selected_id = demolition.bundles()[0].lanes[selected_lane].edges[0].edge_id;
        CHECK(demolition.remove_track_section(selected_id) == 2U);
        CHECK(demolition.edges().empty() && demolition.bundles().empty() && demolition.validate_bundles());
    }
    {
        rail::RailNetwork operations;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest pair_spec{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> pair_requests{
            {0, 17.8, 100, 17.8}, {0, 22.2, 100, 22.2}};
        CHECK(operations.build_tracks_with_earthworks_atomic(pair_requests, terrain, edit,
            nullptr, {}, &pair_spec).success());
        const auto pair_id = operations.bundles()[0].id;
        const auto pair_operation = operations.bundles()[0].build_operation_id;
        rail::RailPlayerBundleRequest branch_spec{{{50, 17.8}, {50, -25}}, {0}, 1};
        const std::vector<rail::RailTrackPlacementRequest> branch_requests{{50, 17.8, 50, -25}};
        const auto branch = operations.build_tracks_with_earthworks_atomic(branch_requests, terrain,
            edit, nullptr, {}, &branch_spec);
        CHECK(branch.success() && operations.bundles().size() == 2U);
        CHECK(operations.bundles()[1].build_operation_id != pair_operation);
        const auto* pair = operations.bundle(pair_id);
        CHECK(pair && pair->lanes[0].edges.size() == 2U);
        const auto selected = pair->lanes[0].edges[0].edge_id;
        const auto edges = operations.edges_in_build_operation(selected);
        std::unordered_set<rail::RailEdgeId> expected;
        for (const auto& lane : pair->lanes) for (const auto& entry : lane.edges)
            expected.insert(entry.edge_id);
        CHECK(expected.size() == 3U && edges.size() == expected.size());
        for (const auto edge : edges) CHECK(expected.contains(edge));
        CHECK(operations.remove_build_operation(selected) == expected.size());
        CHECK(operations.bundle(pair_id) == nullptr && operations.validate_bundles());
        CHECK(operations.edges().size() == 1U && operations.edges()[0].id == branch.edge_ids[0]);
    }
    {
        rail::RailNetwork junction_removal;
        terrain::TerrainEditResult junction_edit;
        rail::RailPlayerBundleRequest junction_spec{{{0, 20}, {100, 20}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> junction_requests{
            {0, 17.8, 100, 17.8}, {0, 22.2, 100, 22.2}};
        CHECK(junction_removal.build_tracks_with_earthworks_atomic(junction_requests, terrain,
            junction_edit, nullptr, {}, &junction_spec).success());
        const auto main_bundle_id = junction_removal.bundles()[0].id;
        const auto middle = junction_removal.resolve_bundle_station(main_bundle_id, 40.0);
        CHECK(middle && middle->size() == 2U);
        for (std::size_t i = 0; i < middle->size(); ++i) {
            const auto& point = (*middle)[i];
            CHECK(point.lane_index == i && std::abs(point.x - 40.0) < 1e-9);
            CHECK(std::abs(point.z - (i == 0U ? 17.8 : 22.2)) < 1e-9);
            CHECK(std::abs(point.tangent_x - 1.0) < 1e-9 && std::abs(point.tangent_z) < 1e-9);
            CHECK(std::abs(point.edge_fraction - 0.4) < 1e-9);
        }
        CHECK(!junction_removal.resolve_bundle_station(main_bundle_id, -0.01));
        CHECK(!junction_removal.resolve_bundle_station(main_bundle_id, 100.01));
        CHECK(!junction_removal.resolve_bundle_station(999999999U, 50.0));
        const auto branch_track = junction_removal.build_track({50, 17.8, 50, -25}, terrain);
        CHECK(branch_track.success());
        const auto* main_bundle = junction_removal.bundle(main_bundle_id);
        CHECK(main_bundle && main_bundle->lanes[0].edges.size() == 2U);
        const auto left_id = main_bundle->lanes[0].edges[0].edge_id;
        const auto right_id = main_bundle->lanes[0].edges[1].edge_id;
        const auto opposite_id = main_bundle->lanes[1].edges[0].edge_id;
        const auto before_split = junction_removal.resolve_bundle_station(main_bundle_id, 49.0);
        const auto at_split = junction_removal.resolve_bundle_station(main_bundle_id, 50.0);
        const auto after_split = junction_removal.resolve_bundle_station(main_bundle_id, 51.0);
        CHECK(before_split && at_split && after_split);
        CHECK((*before_split)[0].edge_id == left_id && (*after_split)[0].edge_id == right_id);
        CHECK((*at_split)[0].edge_id == std::min(left_id, right_id));
        for (const auto* result : {&*before_split, &*at_split, &*after_split}) {
            CHECK(result->size() == 2U && (*result)[1].edge_id == opposite_id);
            CHECK(std::abs((*result)[0].x - (*result)[1].x) < 1e-9);
            CHECK(std::abs((*result)[0].z - 17.8) < 1e-9);
            CHECK(std::abs((*result)[1].z - 22.2) < 1e-9);
        }
        CHECK(std::abs((*before_split)[0].x - 49.0) < 1e-9);
        CHECK(std::abs((*at_split)[0].x - 50.0) < 1e-9);
        CHECK(std::abs((*after_split)[0].x - 51.0) < 1e-9);
        auto operation_removal = junction_removal;
        const auto operation_edges = operation_removal.edges_in_build_operation(left_id);
        std::unordered_set<rail::RailEdgeId> expected;
        for (const auto& lane : main_bundle->lanes) for (const auto& entry : lane.edges)
            expected.insert(entry.edge_id);
        CHECK(expected.size() == 3U && operation_edges.size() == expected.size());
        for (const auto edge_id : operation_edges) CHECK(expected.contains(edge_id));
        CHECK(operation_removal.remove_build_operation(left_id) == expected.size());
        CHECK(operation_removal.bundle(main_bundle_id) == nullptr && operation_removal.validate_bundles());
        CHECK(operation_removal.edges().size() == 1U && operation_removal.edges()[0].id == branch_track.edge);
        CHECK(std::any_of(operation_removal.nodes().begin(), operation_removal.nodes().end(),
            [&](const auto& node) { return node.id == branch_track.from; }));
        auto opposite_removal = junction_removal;
        CHECK(opposite_removal.remove_track_section(opposite_id, 0.25) == 2U);
        CHECK(opposite_removal.validate_bundles() && opposite_removal.bundle(main_bundle_id));
        CHECK(opposite_removal.bundle(main_bundle_id)->lanes.size() == 2U);
        CHECK(std::any_of(opposite_removal.edges().begin(), opposite_removal.edges().end(),
            [right_id](const auto& edge) { return edge.id == right_id; }));
        CHECK(std::any_of(opposite_removal.edges().begin(), opposite_removal.edges().end(),
            [&branch_track](const auto& edge) { return edge.id == branch_track.edge; }));
        CHECK(junction_removal.remove_track_section(left_id) == 2U);
        CHECK(junction_removal.bundle(main_bundle_id) && junction_removal.validate_bundles());
        CHECK(junction_removal.bundle(main_bundle_id)->lanes.size() == 2U);
        CHECK(junction_removal.bundle(main_bundle_id)->lanes[0].edges.size() == 1U);
        CHECK(junction_removal.bundle(main_bundle_id)->lanes[1].edges.size() == 1U);
        CHECK(std::any_of(junction_removal.edges().begin(), junction_removal.edges().end(),
            [right_id](const auto& edge) { return edge.id == right_id; }));
        CHECK(std::any_of(junction_removal.edges().begin(), junction_removal.edges().end(),
            [&branch_track](const auto& edge) { return edge.id == branch_track.edge; }));
    }
    {
        rail::RailNetwork reverse;
        const auto track = reverse.build_track({100, 20, 0, 20}, terrain);
        CHECK(track.success());
        const auto operation = reverse.allocate_build_operation_id();
        const std::vector<rail::RailAlignmentPoint> centreline{{0, 20}, {100, 20}};
        const auto id = reverse.create_bundle(operation, centreline, 4.4,
            {{{track.edge, 0.0, 100.0, false}}});
        CHECK(id != 0U);
        const auto point = reverse.resolve_bundle_station(id, 25.0);
        CHECK(point && point->size() == 1U);
        CHECK((*point)[0].edge_id == track.edge && std::abs((*point)[0].edge_fraction - 0.75) < 1e-9);
        CHECK(std::abs((*point)[0].x - 25.0) < 1e-9 && std::abs((*point)[0].z - 20.0) < 1e-9);
        CHECK(std::abs((*point)[0].tangent_x - 1.0) < 1e-9 && std::abs((*point)[0].tangent_z) < 1e-9);
    }
    {
        rail::RailNetwork unbundled_removal;
        const auto unbundled_track = unbundled_removal.build_track({0, 0, 100, 0}, terrain);
        CHECK(unbundled_track.success() && unbundled_removal.bundles().empty());
        const auto before = unbundled_removal.state_hash();
        CHECK(unbundled_removal.edges_in_build_operation(unbundled_track.edge).empty());
        CHECK(unbundled_removal.remove_build_operation(unbundled_track.edge) == 0U);
        CHECK(unbundled_removal.state_hash() == before);
        CHECK(unbundled_removal.remove_track_section(unbundled_track.edge) == 1U);
        CHECK(unbundled_removal.edges().empty() && unbundled_removal.validate_bundles());
    }
    {
        // A later request splits an edge already created in this transaction.
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest spec{{{0, 0}, {100, 0}, {50, 40}}, {0, 1}, 2};
        const std::vector<rail::RailTrackPlacementRequest> requests{{0, 0, 100, 0}, {50, 0, 50, 40}};
        CHECK(network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success());
        CHECK(network.bundles().size() == 1U && network.bundles()[0].lanes[0].edges.size() == 2U);
        CHECK(network.validate_bundles());
    }
    auto line = make_playable_line(terrain);
    CHECK(line.first_station != 0U && line.second_station != 0U &&
        line.depot != 0U && line.service != 0U && line.public_edge != 0U);
    {
        auto operation_removal = line.network;
        const auto operation = operation_removal.allocate_build_operation_id();
        const std::vector<rail::RailAlignmentPoint> centreline{
            {line.first_port.x, line.first_port.z}, {line.second_port.x, line.second_port.z}};
        const auto length = std::hypot(line.second_port.x - line.first_port.x,
            line.second_port.z - line.first_port.z);
        CHECK(operation_removal.create_bundle(operation, centreline, 4.4,
            {{{line.public_edge, 0.0, length, true}}}) != 0U);
        CHECK(operation_removal.remove_build_operation(line.public_edge) == 1U);
        const auto* service = find_service(operation_removal, line.service);
        CHECK(service && service->state == rail::RailOperatingState::Disconnected &&
            service->route_edges.empty());
    }
    // Programmatic construction and station topology are unbundled.
    for (const auto& edge : line.network.edges()) {
        CHECK(edge.bundle_id == 0U);
        CHECK(edge.build_operation_id == 0U);
    }
    // Bundle table: creation, rejection, reverse-direction split and deletion.
    {
        auto network = line.network;
        const auto other = network.build_track({0.0, 100.0, 200.0, 100.0}, terrain);
        CHECK(other.success());
        const auto before_hash = network.state_hash();
        const auto operation = network.allocate_build_operation_id();
        CHECK(operation != 0U && network.state_hash() == before_hash);
        const std::vector<rail::RailAlignmentPoint> centreline{{0.0, 0.0}, {200.0, 0.0}};
        const rail::RailBundleEdge first{line.public_edge, 0.0, 100.0, false};
        const rail::RailBundleEdge second{other.edge, 0.0, 100.0, true};
        std::string error;
        const auto reject = [&](const std::vector<std::vector<rail::RailBundleEdge>>& lanes) {
            const auto before = network.capture_persistent_state();
            const auto hash = network.state_hash();
            const auto id = network.create_bundle(operation, centreline, 4.4, lanes, &error);
            const auto after = network.capture_persistent_state();
            return id == 0U && !error.empty() && hash == network.state_hash() &&
                before.next_bundle_id == after.next_bundle_id && before.bundles.size() == after.bundles.size();
        };
        CHECK(reject({}));
        CHECK(reject({{first}, {first}, {first}, {first}, {first}}));
        CHECK(reject({{{999999999U, 0.0, 1.0, true}}}));
        const auto internal = std::find_if(network.edges().begin(), network.edges().end(),
            [](const auto& edge) { return edge.station_internal; });
        CHECK(internal != network.edges().end());
        CHECK(reject({{{internal->id, 0.0, 1.0, true}}}));
        const auto id = network.create_bundle(operation, centreline, 4.4, {{first}, {second}}, &error);
        CHECK(id != 0U && network.validate_bundles(&error));
        CHECK(network.state_hash() != before_hash);
        auto altered = network.capture_persistent_state();
        altered.bundles[0].spacing_metres += 1.0;
        auto changed_bundle = network;
        CHECK(changed_bundle.restore_persistent_state(altered, &error));
        CHECK(changed_bundle.state_hash() != network.state_hash());
        CHECK(network.bundle(id) && network.bundle(id)->lanes.size() == 2U);
        CHECK(std::abs(network.bundle(id)->lanes[0].lateral_offset_metres + 2.2) < 1e-9);
        CHECK(std::abs(network.bundle(id)->lanes[1].lateral_offset_metres - 2.2) < 1e-9);
        CHECK(reject({{first}}));
        for (const auto& edge : network.edges()) if (edge.id == first.edge_id || edge.id == second.edge_id) {
            CHECK(edge.bundle_id == id && edge.build_operation_id == operation);
            CHECK(edge.lane_index == (edge.id == first.edge_id ? 0U : 1U));
        }
        const auto original = *std::find_if(network.edges().begin(), network.edges().end(),
            [&](const auto& edge) { return edge.id == first.edge_id; });
        const auto a = *std::find_if(network.nodes().begin(), network.nodes().end(),
            [&](const auto& node) { return node.id == original.from; });
        const auto b = *std::find_if(network.nodes().begin(), network.nodes().end(),
            [&](const auto& node) { return node.id == original.to; });
        const double mid_x = (a.x + b.x) / 2.0, mid_z = (a.z + b.z) / 2.0;
        CHECK(network.build_track({mid_x, mid_z, mid_x, mid_z - 40.0}, terrain).success());
        CHECK(network.validate_bundles(&error));
        const auto* bundle = network.bundle(id);
        CHECK(bundle && bundle->lanes[0].edges.size() == 2U && bundle->lanes[1].edges.size() == 1U);
        CHECK(bundle->lanes[1].edges[0].edge_id == other.edge);
        const auto split_first = bundle->lanes[0].edges[0];
        const auto split_second = bundle->lanes[0].edges[1];
        CHECK(split_first.edge_id != first.edge_id && split_second.edge_id == first.edge_id);
        CHECK(split_first.s_begin == 0.0 && split_first.s_end == split_second.s_begin && split_second.s_end == 100.0);
        for (const auto& edge : network.edges()) if (edge.id == split_first.edge_id || edge.id == split_second.edge_id)
            CHECK(edge.bundle_id == id && edge.lane_index == 0U && edge.build_operation_id == operation);
        CHECK(network.remove_edge(split_first.edge_id));
        CHECK(network.validate_bundles(&error));
        CHECK(network.remove_edge(split_second.edge_id));
        CHECK(network.bundle(id) && network.bundle(id)->lanes.size() == 1U);
        CHECK(network.remove_edge(other.edge));
        CHECK(network.bundle(id) == nullptr && network.bundles().empty() && network.validate_bundles(&error));

        auto single = line.network;
        const auto single_op = single.allocate_build_operation_id();
        const auto single_id = single.create_bundle(single_op, centreline, 4.4, {{first}}, &error);
        CHECK(single_id != 0U && single.validate_bundles(&error));
        CHECK(single.bundle(single_id)->lanes[0].lateral_offset_metres == 0.0);
    }
    CHECK(line.network.validate_invariants());
    CHECK(line.network.service_opening_status(line.service).ready());
    CHECK(find_service(line.network, line.service)->state ==
        rail::RailOperatingState::Active);

    // Opening preflight explains a formation/platform mismatch and refuses
    // to start it rather than accepting an active service that cannot stop.
    CHECK(line.network.set_service_state(line.service,
        rail::RailOperatingState::Suspended));
    auto too_long = rail::default_rail_service_motion_spec;
    too_long.train_length_metres = 70.0;
    const auto formation_hash_before = line.network.state_hash();
    CHECK(line.network.set_service_formation(line.service, too_long, 320U));
    CHECK(line.network.state_hash() != formation_hash_before);
    const auto platform_failure = line.network.service_opening_status(line.service);
    CHECK(platform_failure.status ==
        rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
    CHECK(platform_failure.station_id == line.first_station);
    CHECK(platform_failure.available_metres == 65.0 &&
        platform_failure.required_metres == 70.0);
    CHECK(line.network.set_service_formation(line.service,
        rail::default_rail_service_motion_spec,
        rail::default_rail_car_count * rail::default_rail_capacity_per_car));
    CHECK(line.network.service_opening_status(line.service).ready());

    // Demolition invalidates the route without deleting its stations or
    // operating choices. The disconnected state itself is safe to save and
    // restore. Rebuilding the physical gap reconstructs the route, leaves it
    // safely suspended, and permits an explicit restart.
    CHECK(line.network.remove_edge(line.public_edge));
    const auto* disconnected = find_service(line.network, line.service);
    CHECK(disconnected != nullptr && disconnected->route_edges.empty() &&
        disconnected->state == rail::RailOperatingState::Disconnected);
    CHECK(line.network.service_opening_status(line.service).status ==
        rail::RailServiceOpeningStatus::RouteMissing);
    const auto disconnected_save = line.network.capture_persistent_state();
    rail::RailNetwork disconnected_reload;
    std::string error;
    CHECK(disconnected_reload.restore_persistent_state(disconnected_save, &error));
    CHECK(disconnected_reload.validate_invariants());
    CHECK(find_service(disconnected_reload, line.service)->state ==
        rail::RailOperatingState::Disconnected);

    const auto replacement = disconnected_reload.build_track({
        line.first_port.x, line.first_port.z,
        line.second_port.x, line.second_port.z}, terrain);
    CHECK(replacement.success() && replacement.edge != line.public_edge);
    const auto* repaired = find_service(disconnected_reload, line.service);
    CHECK(repaired != nullptr && repaired->route_edges.size() == 1U &&
        repaired->route_edges.front() == replacement.edge &&
        repaired->state == rail::RailOperatingState::Suspended);
    CHECK(disconnected_reload.service_opening_status(line.service).ready());
    CHECK(disconnected_reload.set_service_state(line.service,
        rail::RailOperatingState::Active));
    disconnected_reload.tick(2U);
    CHECK(find_service(disconnected_reload, line.service)->frequency_per_hour > 0.0);

    rail::RailVehicleRuntime runtime;
    CHECK(runtime.bind_service(disconnected_reload, line.service,
        rail::default_rail_service_motion_spec).success());
    CHECK(runtime.tick(disconnected_reload).invalid_vehicles == 0U);

    const auto repaired_save = disconnected_reload.capture_persistent_state();
    rail::RailNetwork repaired_reload;
    CHECK(repaired_reload.restore_persistent_state(repaired_save, &error));
    CHECK(repaired_reload.state_hash() == disconnected_reload.state_hash());
    CHECK(repaired_reload.service_opening_status(line.service).ready());

    // Fare and trainset edits made while trains are running survive a normal
    // save/reload and remain operational rather than resetting the service.
    CHECK(repaired_reload.set_service_fare(line.service, 3.75));
    CHECK(repaired_reload.assign_trainsets(line.service, 2U));
    CHECK(find_service(repaired_reload, line.service)->state ==
        rail::RailOperatingState::Active);
    const auto active_edit_save = repaired_reload.capture_persistent_state();
    rail::RailNetwork active_edit_reload;
    CHECK(active_edit_reload.restore_persistent_state(active_edit_save, &error));
    const auto* active_edit_service = find_service(active_edit_reload, line.service);
    CHECK(active_edit_service != nullptr && active_edit_service->state ==
        rail::RailOperatingState::Active &&
        active_edit_service->assigned_trainsets == 2U &&
        active_edit_service->fare == 3.75);
    active_edit_reload.tick(3U);
    CHECK(find_service(active_edit_reload, line.service)->frequency_per_hour > 0.0);
    repaired_reload = std::move(active_edit_reload);

    // Too many assigned formations on a short corridor produces a distinct,
    // actionable opening reason. Reducing the assignment recovers the line.
    CHECK(repaired_reload.set_service_state(line.service,
        rail::RailOperatingState::Suspended));
    CHECK(repaired_reload.assign_trainsets(line.service, 8U));
    CHECK(repaired_reload.service_opening_status(line.service).status ==
        rail::RailServiceOpeningStatus::RouteTooShortForFormation);
    CHECK(repaired_reload.assign_trainsets(line.service, 2U));
    CHECK(repaired_reload.service_opening_status(line.service).ready());

    // Keep the secondary multimodal projection consistent with each service's
    // actual fare. Product UI and finance use the native demand loop checked
    // below rather than this projection.
    world::ChunkWorld city({200'000U, 16U, 0xA11CEU});
    economy::AggregateEconomy economy(city);
    for (std::uint64_t tick = 0U; tick < 16U; ++tick)
        (void)economy.tick(tick, economy::EconomyMode::Lod);

    CHECK(repaired_reload.assign_trainsets(line.service, 1U));
    CHECK(repaired_reload.set_service_fare(line.service, 1.0));
    CHECK(repaired_reload.set_service_state(line.service,
        rail::RailOperatingState::Active));
    repaired_reload.tick(3U);

    // The product loop feeds live city locations to RailNetwork directly.
    // Its per-service fare is part of route choice and the same native result
    // supplies both the tray's hourly values and municipal rail cash flow.
    const std::vector<rail::RailDemandLocation> native_demand{
        {0.0, 0.0, 1'000.0, 500.0, 0.0, 0.0, 0U},
        {240.0, 0.0, 0.0, 0.0, 800.0, 200.0, 0U},
    };
    repaired_reload.update_passenger_demand(native_demand, 1U);
    const auto native_cheap_riders = repaired_reload.demand().served;
    const auto native_cheap_revenue = repaired_reload.demand().fare_per_hour;
    const auto* native_cheap_service = find_service(repaired_reload, line.service);
    CHECK(native_cheap_riders > 0.0 && native_cheap_revenue > 0.0);
    CHECK(native_cheap_service != nullptr && std::abs(native_cheap_revenue -
        native_cheap_service->ridership_per_hour * native_cheap_service->fare) < 1.0e-6);
    CHECK(std::abs(economy::monthly_from_hourly(repaired_reload.demand().trips) -
        (500.0 * 2.0 + 1000.0 * 0.20) * economy::days_per_city_month) < 1e-6);

    // A live operating line enters the ledger in city-month currency.
    // Compare identical cities over two years, including hourly-to-monthly
    // conversion, to catch repeated posting and explosive budget effects.
    land_use::ResidentialHousingSystem housing(city);
    land_use::GeneralizedLandUseSystem land(city, housing, economy);
    civic::CivicServiceSystem civic(city, economy, housing, land);
    transport::RoadNetworkSource roads;
    finance::MunicipalFinanceConfig finance_config;
    finance_config.accounting_period_ticks = 2400U;
    finance_config.policy_period_ticks = 2400U;
    finance_config.initial_cash = 5'000'000.0;
    finance_config.initial_reserve = 0.0;
    finance::MunicipalFinanceSystem baseline(city.chunks().size(), finance_config);
    finance::MunicipalFinanceSystem with_rail(city.chunks().size(), finance_config);
    const auto monthly_fares = economy::monthly_from_hourly(native_cheap_revenue);
    const auto monthly_costs = economy::monthly_from_hourly(repaired_reload.demand().operating_per_hour);
    with_rail.set_rail_cash_flow(monthly_fares, monthly_costs);
    for (std::uint64_t month = 0; month < 24U; ++month) {
        const auto tick = month * 2400U;
        CHECK(baseline.tick(tick, city, economy, housing, land, civic, roads).stable);
        CHECK(with_rail.tick(tick, city, economy, housing, land, civic, roads).stable);
        if (month == 0U || with_rail.metrics().unfunded_expenditure > 0.0)
            std::cout << "rail ledger month=" << month << " fares=" << monthly_fares << " costs=" << monthly_costs
                      << " revenue=" << baseline.revenue().total << " baseline cost=" << baseline.expenditure().operating_total
                      << " rail cost=" << with_rail.expenditure().operating_total << " cash=" << with_rail.cash_balance() << '\n';
        CHECK(std::abs(with_rail.revenue().total - baseline.revenue().total - monthly_fares) < 1e-6);
        CHECK(std::abs(with_rail.expenditure().operating_total -
            baseline.expenditure().operating_total - monthly_costs) < 1e-6);
        const auto cash = with_rail.cash_balance();
        CHECK(!with_rail.tick(tick, city, economy, housing, land, civic, roads).updated);
        CHECK(cash == with_rail.cash_balance());
        CHECK(with_rail.validate_invariants());
    }
    std::cout << "rail monthly balance: fares=" << monthly_fares << " costs=" << monthly_costs
              << " city revenue=" << baseline.revenue().total << '\n';
    // One short line must not dominate this 200k city's entire economy.
    CHECK(std::max(monthly_fares, monthly_costs) < baseline.revenue().total);
    CHECK(with_rail.outstanding_debt() == 0.0);
    CHECK(with_rail.cash_balance() > 0.0);

    CHECK(repaired_reload.set_service_fare(line.service, 20.0));
    repaired_reload.update_passenger_demand(native_demand, 1U);
    CHECK(repaired_reload.demand().served < native_cheap_riders);
    const auto* native_expensive_service = find_service(repaired_reload, line.service);
    CHECK(native_expensive_service != nullptr && std::abs(
        repaired_reload.demand().fare_per_hour -
        native_expensive_service->ridership_per_hour * native_expensive_service->fare) < 1.0e-6);

    CHECK(repaired_reload.set_service_fare(line.service, 1.0));
    transport::MultimodalConfig transport_config{};
    transport_config.update_period = 1U;
    transport_config.road_capacity = 20'000.0;
    transport::MultimodalTransportSystem cheap(city.chunks().size(), transport_config);
    const auto cheap_metrics = cheap.tick(0U, city, economy, repaired_reload);
    CHECK(cheap_metrics.rail_ridership > 0.0 &&
        cheap_metrics.fare_revenue > 0.0);
    CHECK(std::abs(cheap.services().front().fare_revenue -
        cheap.services().front().passengers) < 1.0e-6);

    CHECK(repaired_reload.set_service_fare(line.service, 20.0));
    transport::MultimodalTransportSystem expensive(city.chunks().size(), transport_config);
    const auto expensive_metrics = expensive.tick(0U, city, economy, repaired_reload);
    CHECK(expensive_metrics.rail_ridership > 0.0);
    CHECK(std::abs(expensive.services().front().fare_revenue -
        expensive.services().front().passengers * 20.0) < 1.0e-6);

    return 0;
}
