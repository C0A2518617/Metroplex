#include "engine/rail/rail_upgrade.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

using namespace metroplex;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "rail upgrade check failed at " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

namespace {
terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config;
    config.fixture=terrain::TerrainFixture::Flat;
    config.amplitude=0.0;
    config.water_level=-100.0;
    terrain::TerrainHeightfield result(config);
    (void)result.update_residency(120.0,0.0,12U);
    return result;
}
bool near(double a,double b) { return std::abs(a-b)<1.0e-6; }
const rail::RailEdge* edge(const rail::RailNetwork& network,rail::RailEdgeId id) {
    const auto found=std::find_if(network.edges().begin(),network.edges().end(),
        [id](const auto& value) { return value.id==id; });
    return found==network.edges().end() ? nullptr : &*found;
}
}

int main() {
    // Placement and parcel protection use the same rotated depot footprint.
    for (const double heading : {0.0, 0.7, 1.5707963267948966}) {
        const auto site = rail::rail_depot_site_footprint(12.0, -8.0, heading);
        CHECK(near(site.center_x, 12.0 - 51.5 * std::cos(heading)));
        CHECK(near(site.center_z, -8.0 - 51.5 * std::sin(heading)));
        CHECK(near(site.width, 104.0) && near(site.depth, 29.0));
        CHECK(near(site.rotation, heading));
    }
    const auto terrain=flat_terrain();
    {
        rail::RailNetwork network;
        const auto a=network.build_track({0.0,0.0,30.0,0.0},terrain);
        const auto b=network.build_track({30.0,0.0,58.0,8.0},terrain);
        const auto c=network.build_track({58.0,8.0,84.0,23.0},terrain);
        CHECK(a.success() && b.success() && c.success());
        const auto before=network.capture_persistent_state();
        const auto plan=rail::plan_rail_upgrade(network,b.edge,2,terrain);
        CHECK(plan.valid && plan.source_edges.size()==3U && plan.paths.size()==2U);
        CHECK(plan.paths[1].size()==4U && plan.cost>0.0);
        CHECK(near(plan.paths[1].front().z,4.4));
        CHECK(rail::apply_rail_upgrade(network,plan,terrain));
        CHECK(network.edges().size()==6U && network.validate_invariants());
        for (const auto& original : before.edges) {
            const auto* retained=edge(network,original.id);
            CHECK(retained && retained->from==original.from && retained->to==original.to);
            CHECK(near(retained->length,original.length));
        }
        CHECK(!rail::plan_rail_upgrade(network,b.edge,2,terrain).valid);
        const auto downgrade=rail::plan_rail_upgrade(network,b.edge,1,terrain);
        CHECK(downgrade.valid && downgrade.remove_edges.size()==3U);
        CHECK(rail::apply_rail_upgrade(network,downgrade,terrain));
        CHECK(network.edges().size()==3U && edge(network,b.edge));
    }
    {
        // A real station connection follows the adjacent port, and a service
        // on the selected track keeps its route, stop points and assignments.
        rail::RailNetwork network;
        const auto a=network.add_station(0.0,0.0,"A",terrain,2U,rail::RailElevationMode::Surface,
            {},rail::RailStationLayout::LocalThreeCar);
        const auto b=network.add_station(200.0,0.0,"B",terrain,2U,rail::RailElevationMode::Surface,
            {},rail::RailStationLayout::LocalThreeCar);
        const auto ap=network.station_port(a,0U,1U),bp=network.station_port(b,0U,0U);
        CHECK(ap && bp);
        const auto built=network.build_track({ap->x,ap->z,bp->x,bp->z},terrain);
        CHECK(built.success());
        const std::array<rail::RailStationId,2U> stops{a,b};
        const std::array<rail::RailEdgeId,1U> route{built.edge};
        const auto service=network.create_service("Keep this service",rail::RailServiceType::Local,stops,route);
        CHECK(service!=0U);
        const auto old_stops=network.services().front().stop_points;
        const auto plan=rail::plan_rail_upgrade(network,built.edge,2,terrain);
        CHECK(plan.valid);
        const auto parallel_start=network.parallel_station_port(a,0U,1U);
        CHECK(parallel_start && near(plan.paths[1].front().z,parallel_start->z));
        CHECK(rail::apply_rail_upgrade(network,plan,terrain));
        CHECK(network.services().front().id==service);
        CHECK(network.services().front().route_edges==std::vector<rail::RailEdgeId>{built.edge});
        CHECK(network.services().front().stop_points==old_stops);
        const auto other=edge(network,network.edges().back().id);
        CHECK(other && other->from==parallel_start->node_id);
        // Selecting the other track for single track must not delete the used one.
        const auto blocked=rail::plan_rail_upgrade(network,other->id,1,terrain);
        CHECK(!blocked.valid && blocked.reason.find("service")!=std::string::npos);
        const auto valid=rail::plan_rail_upgrade(network,built.edge,1,terrain);
        CHECK(valid.valid && rail::apply_rail_upgrade(network,valid,terrain));
        CHECK(network.services().front().route_edges==std::vector<rail::RailEdgeId>{built.edge});
        CHECK(network.validate_invariants());
    }
    {
        // Existing arbitrary track elevations must not revert to the default +6m.
        rail::RailNetwork network;
        const auto built=network.build_track({0.0,0.0,60.0,0.0,rail::RailElevationMode::Elevated},terrain);
        CHECK(built.success());
        auto state=network.capture_persistent_state();
        for (auto& node : state.nodes) node.elevation=12.0;
        CHECK(network.restore_persistent_state(state));
        const auto plan=rail::plan_rail_upgrade(network,built.edge,2,terrain);
        CHECK(plan.valid && plan.elevation_mode==rail::RailElevationMode::Elevated);
        CHECK(rail::apply_rail_upgrade(network,plan,terrain));
        for (const auto& node : network.nodes()) CHECK(near(node.elevation,12.0));
        for (const auto& value : network.edges()) CHECK(value.elevation_mode==rail::RailElevationMode::Elevated);
    }
    {
        rail::RailNetwork network;
        const auto built=network.build_track({0.0,0.0,60.0,0.0},terrain);
        CHECK(built.success());
        const auto plan=rail::plan_rail_upgrade(network,built.edge,2,terrain);
        CHECK(plan.valid);
        // Split the clicked corridor after its preview. The old plan is rejected.
        CHECK(network.build_track({30.0,0.0,30.0,-40.0},terrain).success());
        const auto hash=network.state_hash();
        CHECK(!rail::apply_rail_upgrade(network,plan,terrain));
        CHECK(network.state_hash()==hash);
    }
    {
        rail::RailNetwork network;
        const auto built=network.build_track({0.0,0.0,60.0,0.0},terrain);
        CHECK(built.success());
        const auto plan=rail::plan_rail_upgrade(network,built.edge,2,terrain);
        CHECK(plan.valid && rail::apply_rail_upgrade(network,plan,terrain));
        CHECK(network.build_track({30.0,4.4,30.0,40.0},terrain).success());
        const auto downgrade=rail::plan_rail_upgrade(network,built.edge,1,terrain);
        CHECK(!downgrade.valid && downgrade.reason.find("branch")!=std::string::npos);
        const auto hash=network.state_hash();
        CHECK(!rail::apply_rail_upgrade(network,downgrade,terrain));
        CHECK(network.state_hash()==hash);
    }
    {
        rail::RailNetwork network;
        const auto built=network.build_track({0.0,0.0,60.0,0.0},terrain);
        CHECK(built.success());
        const auto plan=rail::plan_rail_upgrade(network,built.edge,2,terrain);
        CHECK(plan.valid && rail::apply_rail_upgrade(network,plan,terrain));
        const auto depot=network.add_depot(0.0,4.4,terrain);
        CHECK(depot!=0U && network.depot_has_physical_connection(depot));
        const auto downgrade=rail::plan_rail_upgrade(network,built.edge,1,terrain);
        CHECK(!downgrade.valid && downgrade.reason.find("depot")!=std::string::npos);
        CHECK(near(network.depots().front().x,0.0) && near(network.depots().front().z,4.4));
    }
    std::cout << "rail upgrade: curves, station ports, service/depot protection, elevations and stale plans passed\n";
    return 0;
}
