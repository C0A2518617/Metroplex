#include "engine/app/train_selection.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/graphics/entity_selection.h"
#include "engine/terrain/road_elevation.h"
#include "engine/terrain/terrain_heightfield.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

#define CHECK(value) do { if (!(value)) { std::cerr << "train selection check failed: " << #value << '\n'; return 1; } } while (false)

int main() {
    using namespace metroplex;
    app::TrainSelection selection;
    CHECK(!selection.current() && !selection.accepts("train-0"));
    const app::TrainIdentity first{12U,3U,7U,0U,false};
    selection.select(first);
    const auto first_token = selection.token();
    CHECK(selection.current() == first && selection.accepts(first_token));
    selection.acknowledge();
    CHECK(!selection.accepts(first_token));
    const auto acknowledged = selection.token();
    selection.clear();
    CHECK(!selection.current() && !selection.accepts(acknowledged));
    selection.select(first); // Same index after load/reselection must not reuse a command token.
    CHECK(!selection.accepts(first_token) && !selection.accepts(acknowledged));
    const auto replacement_token = selection.token();
    selection.select({12U,3U,8U,0U,false});
    CHECK(!selection.accepts(replacement_token));
    selection.select({});
    CHECK(!selection.current());

    const app::TrainCarBox car{0.0,0.0,8.0,0.0,20.0,3.0,4.0};
    const double above[]{0.0,20.0,0.0}, down[]{0.0,-1.0,0.0};
    CHECK(app::intersect_train_box(car,above,down) == 8.0);
    const double beside[]{0.0,20.0,3.0};
    CHECK(!app::intersect_train_box(car,beside,down));
    CHECK(!app::intersect_train_box(car,above,down,7.0)); // Occluded by nearer geometry.
    const double behind[]{0.0,0.0,0.0};
    CHECK(!app::intersect_train_box(car,behind,down));
    const double zero[]{0.0,0.0,0.0};
    CHECK(!app::intersect_train_box(car,above,zero));
    const double invalid[]{std::numeric_limits<double>::quiet_NaN(),0.0,0.0};
    CHECK(!app::intersect_train_box(car,above,invalid));
    auto rotated = car; rotated.heading = std::numbers::pi * 0.5;
    const double above_end[]{0.0,20.0,8.0};
    CHECK(!app::intersect_train_box(car,above_end,down));
    CHECK(app::intersect_train_box(rotated,above_end,down) == 8.0);

    // The screen ray chooses the nearest actual actor surface, follows its
    // stable ID across a publication, and respects a foreground depth limit.
    graphics::RoadRenderMesh actor_shape;
    graphics::RoadRenderVertex v0{},v1{},v2{};
    v0.position[0]=-1.F;v0.position[2]=-1.F;
    v1.position[0]=1.F;v1.position[2]=-1.F;
    v2.position[2]=1.F;
    actor_shape.vertices={v0,v1,v2};actor_shape.indices={0U,1U,2U};
    graphics::RoadActorInstanceScene actors;
    graphics::RoadActorInstanceGroup actor_group;
    actor_group.geometry=std::make_shared<const graphics::RoadRenderMesh>(actor_shape);
    graphics::RoadActorInstance lower{},upper{};
    lower.stable_id=101U;upper.stable_id=102U;
    upper.position[1]=upper.previous_position[1]=2.F;
    actor_group.instances={lower,upper};actors.groups.push_back(actor_group);
    graphics::EntityPickIndex actor_index;
    actor_index.actors(actors);
    const double actor_origin[]{0.0,10.0,0.0};
    const auto actor_hit=actor_index.pick_actor(actor_origin,down,20.0,1.0);
    CHECK(actor_hit && actor_hit->actor->stable_id==102U && std::abs(actor_hit->distance-8.0)<1e-6);
    CHECK(!actor_index.pick_actor(actor_origin,down,7.0,1.0));
    const double empty_corner[]{.9,10.0,.9};
    CHECK(!actor_index.pick_actor(empty_corner,down,20.0,1.0));
    actors.groups[0].instances.erase(actors.groups[0].instances.begin()+1);
    actors.groups[0].instances[0].position[0]=4.F;
    actors.groups[0].instances[0].previous_position[0]=4.F;
    actor_index.actors(actors);
    CHECK(!actor_index.actor(102U) && actor_index.actor(101U));
    CHECK(!actor_index.pick_actor(actor_origin,down,20.0,1.0));
    const double moved_origin[]{4.0,10.0,0.0};
    const auto moved=actor_index.pick_actor(moved_origin,down,20.0,1.0);
    CHECK(moved && moved->actor->stable_id==101U);
    // Thin people remain easy to point at: exact triangles win, a small miss
    // can approach a real edge, and a larger miss or foreground depth cannot.
    graphics::IndividualPickIndex person_index;
    const auto person_range=graphics::make_individual_visual_range(actor_shape,55U,3U,{0.F,0.F,0.F},0U,0U);
    person_index.update(&actor_shape,{person_range});
    CHECK(person_index.pick(actor_origin,down,20.0));
    const double near_person[]{1.08,10.0,-1.0};
    CHECK(!person_index.pick(near_person,down,20.0));
    const auto near_hit=person_index.pick_near(near_person,down,20.0,.10);
    CHECK(near_hit && near_hit->hit.visual.id==55U && near_hit->separation<.081);
    CHECK(!person_index.pick_near(near_person,down,20.0,.04));
    CHECK(!person_index.pick_near(near_person,down,9.9,.10));
    actors.groups[0].template_key=graphics::road_actor_vehicle_templates_per_lod;
    actor_index.actors(actors);
    const double near_moving_person[]{5.08,10.0,-1.0};
    CHECK(!actor_index.pick_actor(near_moving_person,down,20.0,1.0));
    const auto near_actor=actor_index.pick_pedestrian_near(near_moving_person,down,20.0,1.0,.10);
    CHECK(near_actor && near_actor->hit.actor->stable_id==101U && near_actor->separation<.081);
    CHECK(!actor_index.pick_pedestrian_near(near_moving_person,down,20.0,1.0,.04));
    CHECK(!actor_index.pick_pedestrian_near(near_moving_person,down,9.9,1.0,.10));

    // Published rail ranges retain only the requested station/depot parts,
    // including authored pieces appended after the common rail mesh.
    graphics::RoadRenderMesh rail_parts;
    rail_parts.vertices.resize(9U);rail_parts.structural_values.resize(9U);
    rail_parts.indices={0U,1U,2U,3U,4U,5U,6U,7U,8U};
    const std::array<graphics::RailObjectRenderRange,3U> parts{{
        {graphics::RailObjectKind::Station,7U,0U,3U,0U,3U},
        {graphics::RailObjectKind::Depot,8U,3U,3U,3U,3U},
        {graphics::RailObjectKind::Station,7U,6U,3U,6U,3U}}};
    const auto selected_station=graphics::rail_object_render_mesh(rail_parts,parts,graphics::RailObjectKind::Station,7U);
    CHECK(selected_station.vertices.size()==6U && selected_station.indices.size()==6U);
    CHECK(selected_station.indices[3]==3U && selected_station.indices[5]==5U);
    CHECK(graphics::rail_object_render_mesh(rail_parts,parts,graphics::RailObjectKind::Depot,7U).vertices.empty());

    // A 40m terrain edit must not lose a surface train whose raw track datum
    // is still 0m. Broad phase ignores height; exact phase uses rendered height.
    const double high_origin[]{0.0,60.0,0.0};
    CHECK(graphics::train_ray_may_reach_formation(0.0,0.0,70.0,high_origin,down,20.5));
    const app::TrainCarBox raised_car{0.0,0.0,40.0,0.0,20.0,3.0,4.0};
    CHECK(app::intersect_train_box(raised_car,high_origin,down,20.5) == 16.0);
    CHECK(!graphics::train_ray_may_reach_formation(200.0,0.0,70.0,high_origin,down,20.5));
    // The same existing road ribbon picker must occlude a lower train in
    // Select/Inspect, even though construction snapping is inactive.
    terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain_config.water_level = -100.0;
    terrain::TerrainHeightfield ground(terrain_config);
    (void)ground.update_residency(0.0,0.0,8U);
    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U,{-20.0,0.0},{}}));
    CHECK(roads.add_node({2U,{20.0,0.0},{}}));
    transport::RoadSourceSegment bridge{1U,1U,2U};
    bridge.elevation_mode = transport::RoadElevationMode::Fixed;
    bridge.fixed_elevation = 16.0;
    bridge.fixed_elevation_end = 16.0;
    CHECK(roads.add_segment(bridge));
    const auto deck = terrain::find_road_surface_ray(ground,roads,above,down,0.0);
    CHECK(deck && deck->ray_distance < *app::intersect_train_box(car,above,down));
    CHECK(!app::intersect_train_box(car,above,down,deck->ray_distance));

    graphics::RoadRenderMesh mesh;
    app::append_train_selection_outline(mesh,rotated);
    CHECK(mesh.vertices.size() == 288U && mesh.indices.size() == 432U);
    CHECK(mesh.structural_values.size() == mesh.vertices.size());
    for (const auto index : mesh.indices) CHECK(index < mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        CHECK(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) && std::isfinite(vertex.position[2]));
        CHECK(std::abs(vertex.position[0]) < 1.7 && std::abs(vertex.position[2]) < 10.2);
        CHECK(vertex.position[1] > 8.0 && vertex.position[1] < 12.2);
        CHECK(vertex.asset_material == graphics::data_overlay_material_marker);
    }
    // The authored slice's saved-preset reconstruction creates procedural
    // stock without catalog/texture/font dependencies. Exercise real deletion
    // even where the larger asset suite requires Windows font rasterization.
    {
        (void)ground.update_residency(150.0,30.0,8U);
        rail::RailNetwork network;
        const auto edge = network.build_track({0.0,30.0,300.0,30.0},ground);
        CHECK(edge.success());
        const auto a = network.add_station(0.0,30.0,"Selection A",ground);
        const auto b = network.add_station(300.0,30.0,"Selection B",ground);
        const std::array<rail::RailStationId,2U> stops{a,b};
        const std::array<rail::RailEdgeId,1U> route{edge.edge};
        const auto service = network.create_service("Selection Line",rail::RailServiceType::Local,stops,route);
        const auto depot = network.add_depot(0.0,30.0,ground,8U);
        CHECK(service != 0U && depot != 0U && network.assign_depot(service,depot));
        std::vector<graphics::RailObjectRenderRange> published_ranges;
        const auto published_rail=graphics::build_rail_mesh(network,0.0,&ground,nullptr,nullptr,
            graphics::CorridorRenderLod::Near,false,true,false,&published_ranges);
        CHECK(!graphics::rail_object_render_mesh(published_rail,published_ranges,graphics::RailObjectKind::Station,a).vertices.empty());
        CHECK(!graphics::rail_object_render_mesh(published_rail,published_ranges,graphics::RailObjectKind::Depot,depot).vertices.empty());
        CHECK(network.assign_trainsets(service,2U));
        CHECK(network.set_service_state(service,rail::RailOperatingState::Active));
        const assets::AssetRevision revision{assets::AssetUuid{{1U,2U,3U,4U}},1U};
        CHECK(network.set_service_vehicle_asset(service,revision));
        app::RailVerticalSliceRuntime slice;
        std::string error;
        CHECK(slice.restore_generated_train(revision,service,network,&error));
        CHECK(slice.train_visible() && slice.train_poses().size() == 2U);
        graphics::RoadRenderMesh ordinary, highlighted, hidden, highlighted_hidden;
        CHECK(slice.build_train_visuals(ordinary,network));
        CHECK(slice.build_train_visuals(highlighted,network,nullptr,0U,~0U,1.0,nullptr,nullptr,service,1U));
        CHECK(highlighted.vertices.size() == ordinary.vertices.size() + 10U*288U);
        graphics::RoadRenderMesh selected_geometry,hovered_geometry,two_train_visuals;
        CHECK(slice.build_train_visuals(two_train_visuals,network,nullptr,0U,~0U,1.0,nullptr,nullptr,
            service,0U,nullptr,&selected_geometry,service,1U,&hovered_geometry));
        CHECK(!selected_geometry.indices.empty() && !hovered_geometry.indices.empty());
        CHECK(slice.build_train_visuals(hidden,network,nullptr,service,1U));
        CHECK(slice.build_train_visuals(highlighted_hidden,network,nullptr,service,1U,1.0,nullptr,nullptr,service,1U));
        CHECK(hidden.vertices.size() == highlighted_hidden.vertices.size());
        for (unsigned tick = 0U; tick < 20U; ++tick) slice.tick(network);
        const auto survivor = slice.train_states()[1];
        const auto survivor_pose = slice.train_poses()[1];
        CHECK(!slice.remove_trainset(network,99U));
        CHECK(slice.remove_trainset(network,0U));
        CHECK(slice.train_states().size() == 1U && slice.train_states()[0].trainset_index == survivor.trainset_index);
        CHECK(slice.train_poses()[0].x == survivor_pose.x && slice.train_poses()[0].z == survivor_pose.z);
        const auto saved = slice.capture_train_runtime_state();
        CHECK(saved);
        app::RailVerticalSliceRuntime restored;
        CHECK(restored.restore_generated_train(revision,service,network,&error));
        CHECK(restored.restore_train_runtime_state(network,*saved,&error));
        CHECK(restored.train_states()[0].trainset_index == survivor.trainset_index);
        CHECK(restored.train_poses()[0].x == survivor_pose.x && restored.train_poses()[0].z == survivor_pose.z);
        slice.tick(network); restored.tick(network);
        CHECK(slice.train_states()[0].fixed_ticks_elapsed == survivor.fixed_ticks_elapsed+1U);
        CHECK(slice.train_poses()[0].x == restored.train_poses()[0].x && slice.train_poses()[0].z == restored.train_poses()[0].z);
        CHECK(!slice.remove_trainset(network,0U));
        CHECK(slice.remove_trainset(network,survivor.trainset_index));
        slice.tick(network);
        CHECK(!slice.train_visible() && slice.train_poses().empty());
        CHECK(!slice.remove_trainset(network,survivor.trainset_index));
    }
    std::cout << "train selection tests passed\n";
}
