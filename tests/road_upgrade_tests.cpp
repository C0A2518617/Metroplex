#include "engine/transport/road_upgrade.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace metroplex;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "road upgrade check failed at " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

namespace {
bool near(double a,double b) { return std::abs(a-b)<1.0e-8; }
transport::RoadNetworkSource make_road(int geometry_kind=0) {
    transport::RoadNetworkSource source;
    (void)source.add_node({1U,{0.0,0.0}});
    (void)source.add_node({2U,{80.0,20.0}});
    transport::RoadSourceSegment segment;
    segment.id=7U; segment.from_node=1U; segment.to_node=2U;
    if (geometry_kind!=0) {
        if (geometry_kind==2) segment.geometry={{0.0,0.0},{30.0,18.0},{80.0,20.0}};
        else segment.curve=transport::RoadCubicBezier{{0.0,0.0},{15.0,30.0},{60.0,30.0},{80.0,20.0}};
        segment.grade=transport::RoadGrade::GradeSeparated;
        segment.elevation_mode=transport::RoadElevationMode::Fixed;
        segment.fixed_elevation=12.0; segment.fixed_elevation_end=18.0;
        segment.linear_vertical_profile=true;
    }
    (void)source.add_segment(segment);
    return source;
}
bool same_geometry(const transport::RoadSourceSegment& a,const transport::RoadSourceSegment& b) {
    if (a.id!=b.id || a.from_node!=b.from_node || a.to_node!=b.to_node ||
        a.geometry.size()!=b.geometry.size() || a.curve.has_value()!=b.curve.has_value() ||
        a.grade!=b.grade || a.elevation_mode!=b.elevation_mode ||
        !near(a.fixed_elevation,b.fixed_elevation) || !near(a.fixed_elevation_end,b.fixed_elevation_end) ||
        a.linear_vertical_profile!=b.linear_vertical_profile) return false;
    for (std::size_t i=0U;i<a.geometry.size();++i)
        if (!near(a.geometry[i].x,b.geometry[i].x) || !near(a.geometry[i].y,b.geometry[i].y)) return false;
    if (a.curve && (!near(a.curve->p0.x,b.curve->p0.x) || !near(a.curve->p0.y,b.curve->p0.y) ||
        !near(a.curve->p1.x,b.curve->p1.x) || !near(a.curve->p1.y,b.curve->p1.y) ||
        !near(a.curve->p2.x,b.curve->p2.x) || !near(a.curve->p2.y,b.curve->p2.y) ||
        !near(a.curve->p3.x,b.curve->p3.x) || !near(a.curve->p3.y,b.curve->p3.y))) return false;
    return true;
}

transport::RoadNetworkSource parallel_roads(double spacing,
    transport::RoadProfile source_profile = transport::RoadProfile::Local,
    double source_height = 0.0, double other_height = 0.0) {
    transport::RoadNetworkSource roads;
    (void)roads.add_node({1U, {0.0, 0.0}});
    (void)roads.add_node({2U, {80.0, 0.0}});
    (void)roads.add_node({3U, {0.0, spacing}});
    (void)roads.add_node({4U, {80.0, spacing}});
    transport::RoadSourceSegment source{1U, 1U, 2U, source_profile};
    transport::RoadSourceSegment other{2U, 3U, 4U, transport::RoadProfile::Local};
    if (source_height != 0.0) {
        source.grade = transport::RoadGrade::GradeSeparated;
        source.elevation_mode = transport::RoadElevationMode::Fixed;
        source.fixed_elevation = source_height;
    }
    if (other_height != 0.0) {
        other.grade = transport::RoadGrade::GradeSeparated;
        other.elevation_mode = transport::RoadElevationMode::Fixed;
        other.fixed_elevation = other_height;
    }
    (void)roads.add_segment(source);
    (void)roads.add_segment(other);
    return roads;
}
}

int main() {
    {
        // Ordinary edit history creates independent adjacency/storage orders.
        transport::RoadNetworkSource source;
        CHECK(source.add_node({1U,{0.0,0.0}}));
        CHECK(source.add_node({2U,{20.0,0.0}}));
        CHECK(source.add_node({3U,{0.0,20.0}}));
        CHECK(source.add_node({4U,{-20.0,0.0}}));
        for (unsigned i=0; i<3; ++i) {
            transport::RoadSourceSegment segment;
            segment.id=(i+1U)*10U; segment.from_node=1U; segment.to_node=i+2U;
            CHECK(source.add_segment(segment));
        }
        CHECK(source.remove_segment(10U));
        CHECK(source.validate());
        const auto saved=source.capture_persistent_state();
        CHECK(saved.segments[0].id==30U && saved.segments[1].id==20U);
        CHECK((source.find_node(1U)->connected_segments==
            std::vector<transport::RoadSegmentId>{20U,30U}));
        transport::RoadNetworkSource restored;
        CHECK(restored.restore_persistent_state(saved));
        const auto captured=restored.capture_persistent_state();
        CHECK(captured.nodes.size()==saved.nodes.size());
        for (std::size_t i=0; i<saved.nodes.size(); ++i) {
            CHECK(captured.nodes[i].id==saved.nodes[i].id);
            CHECK(captured.nodes[i].connected_segments==saved.nodes[i].connected_segments);
        }
        CHECK(captured.segments[0].id==30U && captured.segments[1].id==20U);
        CHECK(captured.topology_version==saved.topology_version);
        CHECK(captured.cost_capacity_version==saved.cost_capacity_version);
        CHECK(captured.next_node_id==saved.next_node_id);
        CHECK(captured.next_segment_id==saved.next_segment_id);
        CHECK(restored.validate());
        for (unsigned invalid=0; invalid<4; ++invalid) {
            auto malformed=saved;
            if (invalid==0) malformed.nodes[0].connected_segments={20U,20U}; // duplicate
            if (invalid==1) malformed.nodes[0].connected_segments={20U,999U}; // unknown
            if (invalid==2) malformed.nodes[0].connected_segments={20U}; // missing
            if (invalid==3) malformed.nodes[2].connected_segments={30U}; // wrong endpoint
            CHECK(!restored.restore_persistent_state(malformed));
            const auto after=restored.capture_persistent_state();
            for (std::size_t i=0; i<saved.nodes.size(); ++i)
                CHECK(after.nodes[i].connected_segments==saved.nodes[i].connected_segments);
            CHECK(restored.validate());
        }
    }
    for (const int geometry_kind : {0,1,2}) {
        auto roads=make_road(geometry_kind);
        CHECK(roads.find_segment(7U));
        corridor::CorridorRuntimeState corridors;
        CHECK(corridors.synchronize(roads));
        const auto original=*roads.find_segment(7U);
        const auto plan=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Arterial);
        CHECK(plan.preview.valid && plan.cost>0.0 && plan.preview.distance>80.0);
        CHECK(plan.preview.request.elevation_mode==original.elevation_mode);
        CHECK(near(plan.preview.request.fixed_elevation_end,original.fixed_elevation_end));
        CHECK(transport::apply_road_upgrade(roads,corridors,plan));
        const auto* updated=roads.find_segment(7U);
        CHECK(updated && same_geometry(original,*updated));
        CHECK(updated->profile==transport::RoadProfile::Arterial);
        CHECK(near(updated->capacity,plan.preview.request.capacity));
        CHECK(near(updated->free_flow_cost,plan.preview.request.free_flow_cost));
        CHECK(corridors.find_reference(7U)->corridor==plan.target);
        CHECK(roads.validate() && roads.validate_spatial_index());
        const auto hash=roads.state_hash();
        const auto noop=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Arterial);
        CHECK(!noop.preview.valid && noop.preview.reason=="AlreadyUpgradeTarget");
        CHECK(!transport::apply_road_upgrade(roads,corridors,noop));
        CHECK(roads.state_hash()==hash);
        const auto narrow=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Local);
        CHECK(narrow.preview.valid && narrow.cost>0.0);
        CHECK(transport::apply_road_upgrade(roads,corridors,narrow));
        CHECK(same_geometry(original,*roads.find_segment(7U)));
    }
    {
        auto roads=make_road(true);
        CHECK(roads.find_segment(7U));
        corridor::CorridorRuntimeState corridors;
        CHECK(corridors.synchronize(roads));
        auto custom=transport::road_corridor_definition(transport::RoadProfile::Local);
        custom.asset_id={0x5550475241444500ULL,0x435553544f4d0001ULL};
        custom.name="Upgrade test one-way"; custom.revision=2U;
        custom.simulation_rules.free_flow_cost=0.37;
        custom.construction_rules.capital_cost_per_reference_length=660.0;
        for (auto& element : custom.elements) {
            if (element.type==corridor::CorridorElementType::VehicleLane) {
                element.direction=corridor::CorridorDirection::Forward;
                element.capacity=320.0;
            }
        }
        corridor::CorridorAssetReference reference;
        CHECK(corridors.save_asset(roads,custom,&reference));
        const auto original=*roads.find_segment(7U);
        const auto plan=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Local,reference);
        CHECK(plan.preview.valid && plan.preview.request.directionality==transport::RoadDirectionality::OneWay);
        CHECK(near(plan.preview.request.free_flow_cost,0.37));
        CHECK(transport::apply_road_upgrade(roads,corridors,plan));
        const auto* updated=roads.find_segment(7U);
        CHECK(updated && same_geometry(original,*updated));
        CHECK(updated->directionality==transport::RoadDirectionality::OneWay && near(updated->free_flow_cost,0.37));
        CHECK(corridors.find_reference(7U)->corridor==reference);
        const auto compiled=transport::RoadNetwork::compile_with_corridors(roads,corridors.bindings());
        CHECK(compiled.edges().size()==1U && near(compiled.edges().front().free_flow_cost,0.37));
        const auto noop=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Local,reference);
        CHECK(!noop.preview.valid);
    }
    {
        auto roads=make_road();
        CHECK(roads.find_segment(7U));
        corridor::CorridorRuntimeState corridors;
        CHECK(corridors.synchronize(roads));
        const auto plan=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Arterial);
        CHECK(plan.preview.valid);
        CHECK(roads.update_segment_capacity(7U,999.0));
        const auto hash=roads.state_hash();
        std::string error;
        CHECK(!transport::apply_road_upgrade(roads,corridors,plan,&error));
        CHECK(error=="UpgradeTargetChanged" && roads.state_hash()==hash);
    }
    {
        auto roads=make_road(true);
        CHECK(roads.find_segment(7U));
        corridor::CorridorRuntimeState corridors;
        CHECK(corridors.synchronize(roads));
        auto plan=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Arterial);
        CHECK(plan.preview.valid);
        const auto hash=roads.state_hash();
        const auto reference=corridors.find_reference(7U)->corridor;
        // Binding fails after the source mutation: all of it must roll back.
        plan.target={{0x1234ULL,0x5678ULL},99U};
        std::string error;
        CHECK(!transport::apply_road_upgrade(roads,corridors,plan,&error));
        CHECK(!error.empty() && roads.state_hash()==hash);
        CHECK(corridors.find_reference(7U)->corridor==reference);
        CHECK(roads.validate() && roads.validate_spatial_index());
        auto invalid=transport::plan_road_upgrade(roads,corridors,7U,transport::RoadProfile::Arterial);
        invalid.preview.request.free_flow_cost=std::numeric_limits<double>::quiet_NaN();
        CHECK(!transport::apply_road_upgrade(roads,corridors,invalid));
        CHECK(roads.state_hash()==hash);
    }
    {
        const auto local_width = transport::road_corridor_type(transport::RoadProfile::Local).total_width;
        const auto arterial_width = transport::road_corridor_type(transport::RoadProfile::Arterial).total_width;
        CHECK(arterial_width > local_width);
        const auto old_clearance = local_width;
        const auto new_clearance = (arterial_width + local_width) * 0.5;
        const auto spacing = (old_clearance + new_clearance) * 0.5;
        auto roads = parallel_roads(spacing);
        corridor::CorridorRuntimeState corridors;
        CHECK(corridors.synchronize(roads));
        const auto before = roads.state_hash();
        const auto blocked = transport::plan_road_upgrade(roads, corridors, 1U, transport::RoadProfile::Arterial);
        CHECK(!blocked.preview.valid && blocked.preview.reason == "RoadOccupied");
        CHECK(!transport::apply_road_upgrade(roads, corridors, blocked));
        CHECK(roads.state_hash() == before);

        // Merely touching the other sidewalk is permitted; a positive-area
        // overlap in the new strip is required to reject an upgrade.
        auto touching = parallel_roads(new_clearance);
        corridor::CorridorRuntimeState touching_corridors;
        CHECK(touching_corridors.synchronize(touching));
        CHECK(transport::plan_road_upgrade(touching, touching_corridors, 1U,
            transport::RoadProfile::Arterial).preview.valid);

        // Existing overlap is not a blanket exemption. Widening further into
        // that road is still a new intrusion and must not make it worse.
        auto partial = parallel_roads(old_clearance - 0.5);
        corridor::CorridorRuntimeState partial_corridors;
        CHECK(partial_corridors.synchronize(partial));
        CHECK(!transport::plan_road_upgrade(partial, partial_corridors, 1U,
            transport::RoadProfile::Arterial).preview.valid);

        // An inherited narrow ribbon entirely inside the old surface gains no
        // additional overlap from this widening; do not block on old damage.
        auto contained = parallel_roads(0.0, transport::RoadProfile::Arterial);
        corridor::CorridorRuntimeState contained_corridors;
        CHECK(contained_corridors.synchronize(contained));
        CHECK(transport::plan_road_upgrade(contained, contained_corridors, 1U,
            transport::RoadProfile::HighCapacity).preview.valid);

        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain_config.water_level = -100.0;
        terrain::TerrainHeightfield terrain(terrain_config);
        terrain.update_residency(40.0, 0.0, 2U);
        auto separated = parallel_roads(spacing, transport::RoadProfile::Local, 6.0);
        corridor::CorridorRuntimeState separated_corridors;
        CHECK(separated_corridors.synchronize(separated));
        CHECK(transport::plan_road_upgrade(separated, separated_corridors, 1U,
            transport::RoadProfile::Arterial, {}, &terrain).preview.valid);
        auto same_deck = parallel_roads(spacing, transport::RoadProfile::Local, 6.0, 6.0);
        corridor::CorridorRuntimeState same_deck_corridors;
        CHECK(same_deck_corridors.synchronize(same_deck));
        CHECK(!transport::plan_road_upgrade(same_deck, same_deck_corridors, 1U,
            transport::RoadProfile::Arterial, {}, &terrain).preview.valid);

        // A ramp can meet the other deck in the middle even if neither of its
        // endpoint heights matches the neighbouring road.
        auto ramp = parallel_roads(spacing, transport::RoadProfile::Local, 1.0, 6.0);
        auto ramp_state = ramp.capture_persistent_state();
        ramp_state.segments.front().linear_vertical_profile = true;
        ramp_state.segments.front().fixed_elevation_end = 11.0;
        CHECK(ramp.restore_persistent_state(ramp_state));
        corridor::CorridorRuntimeState ramp_corridors;
        CHECK(ramp_corridors.synchronize(ramp));
        CHECK(!transport::plan_road_upgrade(ramp, ramp_corridors, 1U,
            transport::RoadProfile::Arterial, {}, &terrain).preview.valid);

        // A proper junction shares a node; its mouths are adjusted together.
        transport::RoadNetworkSource junction;
        CHECK(junction.add_node({1U, {0.0, 0.0}}));
        CHECK(junction.add_node({2U, {80.0, 0.0}}));
        CHECK(junction.add_node({3U, {80.0, 60.0}}));
        CHECK(junction.add_segment({1U, 1U, 2U, transport::RoadProfile::Local}));
        CHECK(junction.add_segment({2U, 2U, 3U, transport::RoadProfile::Local}));
        corridor::CorridorRuntimeState junction_corridors;
        CHECK(junction_corridors.synchronize(junction));
        CHECK(transport::plan_road_upgrade(junction, junction_corridors, 1U,
            transport::RoadProfile::Arterial, {}, &terrain).preview.valid);
    }
    std::cout << "road upgrade: replacement, curves, elevations, custom routing, no-op, stale plans, rollback and widening clearance passed\n";
    return 0;
}
