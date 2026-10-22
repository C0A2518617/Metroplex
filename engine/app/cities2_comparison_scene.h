#pragma once
// Dedicated static photographic comparison scene. Never installs a save,
// changes the global catalog or edits a PopulationCityBlueprint.
#include "engine/app/render_benchmark_rail_fixture.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/window_lighting.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "shaders/station_lighting.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cctype>
#include <filesystem>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace metroplex::app::cities2_comparison {
inline constexpr std::size_t building_count = 35;
inline constexpr std::size_t maximum_vertices = 8'000'000;
inline constexpr std::size_t maximum_indices = 24'000'000;
struct Placement { std::string_view name; double x,z,rotation; };
// Physical metres. +X is the station long axis; +Z is screen-left.
// Positions are a composition proposal, not surveyed source-image distances.
inline constexpr std::array<Placement,building_count> placements{{
    {"Skyline Apartments",-100,45,0},
    {"Station Side Offices",-53,47,0},
    {"Skyline Apartments",-8,48,0},
    {"Aster Blade Offices",48,57,0},
    {"Nami Crown Offices",106,65,0},
    {"Mirai Exchange",166,67,0},
    {"Aster Blade Offices",227,72,0},
    {"Station Side Offices",287,58,0},
    {"Nami Crown Offices",346,76,0},
    {"Mirai Exchange",412,85,0},
    {"Nami Crown Offices",-55,103,0},
    {"Mirai Exchange",28,112,0},
    {"Aster Blade Offices",116,121,0},
    {"Nami Crown Offices",219,132,0},
    {"Mirai Exchange",325,143,0},
    {"Canal Balcony Slab",-78,-44,3.141592653589793},
    {"Garden L Apartments",-30,-45,3.141592653589793},
    {"Parkside Long Residence",19,-48,3.141592653589793},
    {"Station Courtyard Residence",70,-49,3.141592653589793},
    {"Canal Balcony Slab",121,-48,3.141592653589793},
    {"Garden L Apartments",169,-51,3.141592653589793},
    {"Parkside Long Residence",220,-54,3.141592653589793},
    {"Station Courtyard Residence",272,-57,3.141592653589793},
    {"Garden L Apartments",-45,-99,3.141592653589793},
    {"Canal Balcony Slab",16,-108,3.141592653589793},
    {"Station Courtyard Residence",79,-119,3.141592653589793},
    {"Parkside Long Residence",145,-128,3.141592653589793},
    {"Garden L Apartments",210,-136,3.141592653589793},
    {"Canal Balcony Slab",280,-145,3.141592653589793},
    {"Station Side Offices",483,73,0},
    {"Aster Blade Offices",550,62,0},
    {"Mirai Exchange",623,84,0},
    {"Canal Balcony Slab",350,-62,3.141592653589793},
    {"Garden L Apartments",407,-68,3.141592653589793},
    {"Parkside Long Residence",466,-77,3.141592653589793}
}};
struct Bounds {
    double x0=1e30,y0=1e30,z0=1e30,x1=-1e30,y1=-1e30,z1=-1e30;
    void add(const graphics::RoadRenderMesh& m) {
        for(const auto& v:m.vertices) {
            x0=std::min(x0,double(v.position[0]));x1=std::max(x1,double(v.position[0]));
            y0=std::min(y0,double(v.position[1]));y1=std::max(y1,double(v.position[1]));
            z0=std::min(z0,double(v.position[2]));z1=std::max(z1,double(v.position[2]));
        }
    }
};
struct BuildingReceipt {
    std::string name; assets::AssetRevision revision{}; Bounds bounds;
    std::size_t vertices{},indices{};
};
struct Scene {
    graphics::RoadRenderMesh mesh;
    // Separate upload owners: rail keeps21/29/31, authored importer keeps254/glass.
    graphics::RoadRenderMesh rail_mesh, authored_scene_mesh;
    rail::RailPersistentState railway;
    rail::TrainDocument static_train;
    graphics::RoadCamera camera;
    std::vector<BuildingReceipt> buildings;
    std::size_t apron_vertices{},west_guard_removed_indices{},office_analytic_slots{};
    std::size_t ground_vertices{},warm_poles{},pedestrian_agents{},pedestrian_vertices{},night_material_slots{},scheduled_window_vertices{},warm_floor_vertices{};
    std::size_t unique_templates{},approach_segments{},station_ports{},rail_vertices{},train_vertices{},ridge_triangles{};
    double ground{},hour=22.35;
    // Non-operating scene actors are static graphical evidence only.
    bool operational_service=false;
};
inline void require(bool ok,const std::string& why) {
    if(!ok)throw std::runtime_error("cities2 comparison: "+why);
}
inline void validate_mesh(const graphics::RoadRenderMesh& m) {
    require(m.indices.size()%3==0,"triangle index count");
    require(m.structural_values.empty()||m.structural_values.size()==m.vertices.size(),"structural stream mismatch");
    for(const auto& v:m.vertices) {
        for(float f:v.position)require(std::isfinite(f),"nonfinite position");
        for(float f:v.color)require(std::isfinite(f),"nonfinite color");
        for(float f:v.road_coordinates)require(std::isfinite(f),"nonfinite UV");
    }
    for(auto i:m.indices)require(i<m.vertices.size(),"index outside vertices");
}
inline void append(graphics::RoadRenderMesh& out,const graphics::RoadRenderMesh& part) {
    validate_mesh(part);
    const auto offset=out.vertices.size();
    require(offset+part.vertices.size()<=maximum_vertices,"vertex budget");
    require(out.indices.size()+part.indices.size()<=maximum_indices,"index budget");
    require(offset+part.vertices.size()<std::numeric_limits<std::uint32_t>::max(),"32bit index overflow");
    if(!out.structural_values.empty()||!part.structural_values.empty()) {
        if(out.structural_values.empty())out.structural_values.resize(offset,0);
        if(part.structural_values.empty())out.structural_values.insert(out.structural_values.end(),part.vertices.size(),0);
        else out.structural_values.insert(out.structural_values.end(),part.structural_values.begin(),part.structural_values.end());
    }
    out.vertices.insert(out.vertices.end(),part.vertices.begin(),part.vertices.end());
    for(auto i:part.indices)out.indices.push_back(static_cast<std::uint32_t>(offset)+i);
    for(auto group:part.rigid_height_groups) {
        group.first_vertex+=static_cast<std::uint32_t>(offset);out.rigid_height_groups.push_back(group);
    }
    out.utility_anchors.insert(out.utility_anchors.end(),part.utility_anchors.begin(),part.utility_anchors.end());
    out.streetlight_count+=part.streetlight_count;
}
// Coarse visible ridge silhouette only. No hidden city/terrain/save is edited.
inline graphics::RoadRenderMesh ridge(double ground) {
    graphics::RoadRenderMesh m;
    constexpr std::array<std::array<float,3>,10> crest{{
        {{280,0,-420}},{{340,45,-440}},{{405,62,-455}},{{470,103,-470}},{{535,91,-480}},
        {{600,137,-490}},{{665,118,-510}},{{730,154,-525}},{{795,129,-545}},{{875,115,-565}}
    }};
    const auto triangle=[&](std::array<float,3>a,std::array<float,3>b,std::array<float,3>c,float shade) {
        const auto n=static_cast<std::uint32_t>(m.vertices.size());
        for(auto point:{a,b,c}) {
            graphics::RoadRenderVertex v{};
            for(unsigned k=0;k<3;++k)v.position[k]=point[k];
            v.position[1]+=static_cast<float>(ground);
            v.color[0]=.20F*shade;v.color[1]=.215F*shade;v.color[2]=.225F*shade;v.color[3]=1;
            m.vertices.push_back(v);
        }
        m.indices.insert(m.indices.end(),{n,n+1,n+2});
        // Reverse winding: scene-only broad ridge cannot disappear from culling.
        m.indices.insert(m.indices.end(),{n+2,n+1,n});
    };
    for(std::size_t i=1;i<crest.size();++i) {
        auto a=crest[i-1],b=crest[i],a0=a,b0=b;
        a0[1]=b0[1]=0;a0[2]+=60;b0[2]+=60;
        triangle(a0,b0,b,.86F+float(i%3)*.04F);triangle(a0,b,a,1.F);
    }
    return m;
}
inline void add_scene_public_realm(Scene& scene,const std::filesystem::path& asset_root) {
    // This catalog capture intentionally has no world terrain draw. Own real,
    // non-emissive ground surfaces instead of leaving the background clear.
    assets::AssetDocument ground;ground.name="Cities2 comparison owned ground";
    ground.id=assets::make_test_asset_uuid(0x43533247524f554eULL);
    assets::AssetMaterialSlot grass;grass.name="Scene weedy ground";grass.texture="ground_weedy_soil_01";
    grass.base_color={.29F,.36F,.20F,1};grass.roughness=1;grass.texture_scale_m=4;
    assets::AssetMaterialSlot paving;paving.name="Scene pedestrian paving";paving.texture="concrete001";
    paving.base_color={.58F,.56F,.49F,1};paving.roughness=.95F;paving.texture_scale_m=3;
    ground.materials={grass,paving};
    const auto box=[](assets::AssetDocument& doc,std::string name,
        std::array<float,3> pos,std::array<float,3> size,std::uint16_t slot) {
        assets::AssetObject object;object.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        object.name=std::move(name);object.position=pos;object.dimensions=size;object.face_materials.fill(slot);
        doc.objects.push_back(std::move(object));
    };
    box(ground,"Continuous scene-owned earth plane",{200,static_cast<float>(scene.ground-.10),0},{1000,.20F,600},0);
    for(float side:{-1.F,1.F})box(ground,"Rail-side public paving",{200,static_cast<float>(scene.ground+.005),side*23.F},{1000,.01F,10},1);
    graphics::RoadRenderMesh pad;std::string error;
    const bool ground_ok=graphics::build_asset_preview_mesh(asset_root,ground,pad,&error);
    require(ground_ok,"ground preview: "+error);
    scene.ground_vertices=pad.vertices.size();append(scene.authored_scene_mesh,pad);

    // Existing station pool shader distributes lights within its canopy span.
    // This open-platform scene owns an explicit lighting domain whose canopy
    // span is the physical205m platform, keeping poles and analytical pools in
    // the same shared helper. This is a light-coordinate domain, NOT a changed
    // RailStation platform length or topology. Quantization is shader-exact.
    const unsigned pool_units=33065U;
    const float domain=float(pool_units)*.01F;
    const float lit_span=graphics::station_light_canopy(domain,0U);
    const unsigned pole_count=graphics::station_light_count(lit_span,0U);
    const double floor_y=scene.ground+graphics::rail_station_boarding_surface_height(rail::RailStationLayout::CentralTenCar);
    for(std::size_t i=0;i<scene.rail_mesh.vertices.size();++i) {
        auto& v=scene.rail_mesh.vertices[i];
        const unsigned surface=(v.road_flags>>16U)&255U;
        if(scene.rail_mesh.structural_values[i]!=graphics::rail_station_visual_code ||
            (surface!=graphics::rail_station_concrete_surface&&surface!=graphics::rail_station_asphalt_surface) ||
            std::abs(double(v.position[1])-floor_y)>.025 || std::abs(v.position[0])>102.6)continue;
        const double center=v.position[2]<0?-6.3:6.3;
        if(std::abs(v.position[2]-center)>2.56)continue;
        v.asset_material|=graphics::rail_station_light_pool_marker;
        v.road_flags=(v.road_flags&~(65535U|(3U<<24U)))|pool_units;
        v.road_coordinates[0]=static_cast<float>(v.position[2]-center);
        v.road_coordinates[1]=v.position[0]+domain*.5F;
        v.color[0]=.62F;v.color[1]=.60F;v.color[2]=.53F;
        ++scene.warm_floor_vertices;
    }
    require(scene.warm_floor_vertices>0,"no eligible physical platform floor for existing warm pool contract");
    assets::AssetDocument lamps;lamps.name="Cities2 comparison station lamps";
    lamps.id=assets::make_test_asset_uuid(0x4353324c414d5053ULL);
    assets::AssetMaterialSlot metal;metal.name="Station pole metal";metal.base_color={.35F,.36F,.33F,1};metal.roughness=.65F;
    assets::AssetMaterialSlot glow;glow.name="Existing station warm lamp surface";glow.base_color={1.F,.78F,.46F,1};glow.emission=1;
    lamps.materials={metal,glow};
    std::vector<std::array<double,2>> pole_locations;
    for(double center:{-6.3,6.3})for(unsigned i=0;i<pole_count;++i) {
        const double x=graphics::station_light_position(lit_span,0U,i);
        if(!graphics::station_light_present(static_cast<float>(x),0U))continue;
        const float y=static_cast<float>(floor_y),z=static_cast<float>(center+.90);
        box(lamps,"Platform lamp grounded pole",{static_cast<float>(x),y+2.6F,z},{.065F,5.2F,.065F},0);
        box(lamps,"Platform lamp real bracket",{static_cast<float>(x),y+5.17F,z-.18F},{.07F,.065F,.43F},0);
        box(lamps,"Warm downward fixture",{static_cast<float>(x),y+5.15F,static_cast<float>(center+.57)},{.11F,.09F,.50F},1);
        pole_locations.push_back({x,center+.90});++scene.warm_poles;
    }
    graphics::RoadRenderMesh poles;
    const bool lamps_ok=graphics::build_asset_preview_mesh(asset_root,lamps,poles,&error);
    require(lamps_ok,"lamp preview: "+error);
    // Convert only this owned lamp mesh into existing non-authored station
    // semantic surfaces; this is the same5/9 contract as permanent rail lamps.
    poles.structural_values.assign(poles.vertices.size(),graphics::rail_station_visual_code);
    for(auto& v:poles.vertices) {
        const bool emitter=((v.road_flags>>16U)&255U)>0;
        v.road_flags=(emitter?graphics::rail_station_warm_light_surface:graphics::rail_station_painted_metal_surface)<<16U;
        v.asset_material=0;v.road_profile=0;v.road_coordinates[0]=v.road_coordinates[1]=0;
    }
    append(scene.rail_mesh,poles);

    // Static photographic representatives use the actual station pedestrian
    // renderer and its existing citizen geometry. They own no trips/fares or
    // RailService; no simulated demand or connected boarding path is claimed.
    std::vector<rail::StationPedestrianAgent> agents;
    for(unsigned platform=0;platform<2;++platform)for(unsigned i=0;i<24;++i) {
        rail::StationPedestrianAgent agent;agent.id=1U+platform*24U+i;agent.station_id=scene.railway.stations.front().id;
        agent.track_index=platform==0?1U:2U;agent.phase=rail::StationPedestrianPhase::PlatformWaiting;
        double x=-94.+8.05*double(i),z=(platform==0?-6.3:6.3)+(i%2==0?-.65:.20);
        for(const auto& pole:pole_locations)if(std::hypot(x-pole[0],z-pole[1])<.9)x+=1.2;
        require(std::abs(x)<99.&&std::abs(z-(platform==0?-6.3:6.3))<2.,"static person outside platform interior");
        agent.position={x,floor_y,z};agent.previous_position=agent.position;
        agent.heading_radians=agent.previous_heading_radians=(i%3)*1.2;
        agent.appearance_seed=0xC1720000U+i*127U+platform*1709U;
        agents.push_back(agent);
    }
    graphics::RoadRenderMesh people;
    const auto stats=graphics::append_station_pedestrian_visuals(people,agents,1.,nullptr,graphics::CorridorRenderLod::Near);
    require(stats.rendered_agents==48&&stats.invalid_agents==0,"48 existing pedestrian visuals required");
    scene.pedestrian_agents=stats.rendered_agents;scene.pedestrian_vertices=people.vertices.size();append(scene.rail_mesh,people);
}
inline void add_west_aprons(Scene& scene,const std::filesystem::path& asset_root) {
    const double floor_y=scene.ground+graphics::rail_station_boarding_surface_height(rail::RailStationLayout::CentralTenCar);
    // Drop only a positively identified obsolete station end-guard face. Never
    // filter track21, slab/tactile/column/railway perimeter geometry by RGB.
    std::vector<std::uint32_t> retained;retained.reserve(scene.rail_mesh.indices.size());
    for(std::size_t i=0;i<scene.rail_mesh.indices.size();i+=3) {
        bool guard=true;
        for(unsigned k=0;k<3;++k) {
            const auto index=scene.rail_mesh.indices[i+k];const auto& v=scene.rail_mesh.vertices[index];
            const unsigned surface=(v.road_flags>>16U)&255U;
            const double center=v.position[2]<0?-6.3:6.3;
            guard=guard&&scene.rail_mesh.structural_values[index]==graphics::rail_station_visual_code&&
                v.road_profile==0U&&(v.road_flags&0x80000000U)==0U&&
                (surface==graphics::rail_station_painted_metal_surface||surface==graphics::rail_station_brushed_metal_surface)&&
                (v.asset_material&(graphics::rail_station_boundary_marker|graphics::rail_station_platform_furniture_marker))!=0U&&
                std::abs(double(v.position[0])+102.5)<.081&&
                v.position[1]>floor_y+.12&&v.position[1]<floor_y+1.25&&std::abs(v.position[2]-center)<2.56;
        }
        if(guard)scene.west_guard_removed_indices+=3;
        else retained.insert(retained.end(),{scene.rail_mesh.indices[i],scene.rail_mesh.indices[i+1],scene.rail_mesh.indices[i+2]});
    }
    scene.rail_mesh.indices=std::move(retained);
    assets::AssetDocument apron;apron.name="Cities2 comparison west visual aprons";
    apron.id=assets::make_test_asset_uuid(0x4353324150524f4eULL);
    assets::AssetMaterialSlot concrete;concrete.name="Apron structural concrete";concrete.base_color={.62F,.60F,.53F,1};concrete.roughness=.94F;
    assets::AssetMaterialSlot yellow;yellow.name="Apron tactile yellow";yellow.base_color={.86F,.62F,.10F,1};yellow.roughness=.80F;
    apron.materials={concrete,yellow};
    const auto box=[](assets::AssetDocument& d,std::string name,std::array<float,3> pos,std::array<float,3> size,unsigned slot) {
        assets::AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);o.position=pos;o.dimensions=size;o.face_materials.fill(static_cast<std::uint16_t>(slot));d.objects.push_back(std::move(o));
    };
    constexpr float first=-140.F,last=-102.5F,center_x=(first+last)*.5F;
    for(float center:{-6.3F,6.3F}) {
        box(apron,"Solid continuous west visual apron",{center_x,static_cast<float>(scene.ground+(floor_y-scene.ground)*.5),center},{last-first,static_cast<float>(floor_y-scene.ground),5.1F},0);
        for(float side:{-1.F,1.F})box(apron,"Apron continuous tactile edge",{center_x,static_cast<float>(floor_y+.003),center+side*2.40F},{last-first,.006F,.17F},1);
    }
    graphics::RoadRenderMesh mesh;std::string error;
    const bool ok=graphics::build_asset_preview_mesh(asset_root,apron,mesh,&error);require(ok,"owned apron: "+error);
    mesh.structural_values.assign(mesh.vertices.size(),graphics::rail_station_visual_code);
    const unsigned units=6048U;const float domain=float(units)*.01F;
    for(auto& v:mesh.vertices) {
        const bool tactile=v.color[0]>.80F;const double center=v.position[2]<0?-6.3:6.3;
        v.road_profile=0;v.asset_material=graphics::rail_station_boarding_deck_marker;
        v.road_flags=(tactile?graphics::rail_station_tactile_dot_surface:graphics::rail_station_concrete_surface)<<16U;
        if(!tactile&&std::abs(v.position[1]-floor_y)<.001) {
            v.asset_material|=graphics::rail_station_light_pool_marker;v.road_flags|=units;
            v.road_coordinates[0]=static_cast<float>(v.position[2]-center);
            v.road_coordinates[1]=v.position[0]-center_x+domain*.5F;
        }
    }
    scene.apron_vertices=mesh.vertices.size();append(scene.rail_mesh,mesh);
    // Match foreground fixtures to the same existing light-position helper.
    assets::AssetDocument lamps;lamps.name="Cities2 west apron lamps";
    lamps.id=assets::make_test_asset_uuid(0x43533241504c414dULL);
    assets::AssetMaterialSlot metal;metal.name="Apron pole";metal.base_color={.35F,.36F,.33F,1};
    assets::AssetMaterialSlot glow;glow.name="Apron actual warm fixture";glow.base_color={1,.78F,.46F,1};glow.emission=1;lamps.materials={metal,glow};
    const float span=graphics::station_light_canopy(domain,0U);const unsigned count=graphics::station_light_count(span,0U);
    for(float center:{-6.3F,6.3F})for(unsigned i=0;i<count;++i) {
        const float x=center_x+graphics::station_light_position(span,0U,i),y=static_cast<float>(floor_y);
        box(lamps,"Apron grounded pole",{x,y+2.6F,center+.90F},{.065F,5.2F,.065F},0);
        box(lamps,"Apron real lamp bracket",{x,y+5.17F,center+.72F},{.07F,.065F,.43F},0);
        box(lamps,"Apron downward warm fixture",{x,y+5.15F,center+.57F},{.11F,.09F,.50F},1);++scene.warm_poles;
    }
    graphics::RoadRenderMesh poles;const bool lamp_ok=graphics::build_asset_preview_mesh(asset_root,lamps,poles,&error);require(lamp_ok,"apron lamps: "+error);
    poles.structural_values.assign(poles.vertices.size(),graphics::rail_station_visual_code);
    for(auto& v:poles.vertices) {
        const bool emitter=((v.road_flags>>16U)&255U)>0;
        v.road_flags=(emitter?graphics::rail_station_warm_light_surface:graphics::rail_station_painted_metal_surface)<<16U;
        v.asset_material=0;v.road_profile=0;v.road_coordinates[0]=v.road_coordinates[1]=0;
    }
    append(scene.rail_mesh,poles);
}
inline Scene build(const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,terrain::TerrainHeightfield& terrain) {
    require(terrain.config().fixture==terrain::TerrainFixture::Flat,"dedicated scene requires flat disposable terrain");
    Scene scene;scene.ground=terrain.sample_render_height(0,0);
    // Populate resident pages only in this disposable heightfield.
    for(double x:{-350.,0.,350.,700.})for(double z:{-200.,0.,200.})
        (void)terrain.ensure_resident(terrain.page_coord(x,z));
    rail::RailNetwork network;
    const auto station=network.add_station(0,0,"Metroplex Central",terrain,2,
        rail::RailElevationMode::Surface,{},rail::RailStationLayout::CentralTenCar,0.);
    require(station!=0,"CentralTenCar placement rejected");
    const auto ports=network.station_ports(station);scene.station_ports=ports.size();
    require(ports.size()==8,"CentralTenCar must expose exact four-track/eight-port topology");
    for(const auto& port:ports) {
        const double end=port.x<0?-320.:650.;
        // Public validate_track requires resident endpoint samples (generated
        // render sampling alone is insufficient). Own these disposable pages.
        for(double x:{port.x,end})for(double dx:{-1.,0.,1.})for(double dz:{-1.,0.,1.})
            (void)terrain.ensure_resident(terrain.page_coord(x+dx,port.z+dz));
        rail::RailTrackPlacementRequest request{port.x,port.z,end,port.z};
        request.start_elevation=port.elevation;request.end_elevation=port.elevation;
        const auto result=network.build_track(request,terrain);
        require(result.success(),"physical station-port approach rejected track="+std::to_string(port.track_index)+" end="+std::to_string(port.end_index)+" x="+std::to_string(port.x)+" z="+std::to_string(port.z)+": "+"status="+std::to_string(static_cast<unsigned>(result.status)));
        ++scene.approach_segments;
    }
    require(network.validate_invariants(),"rail topology invariants");
    auto rails=graphics::build_rail_mesh(network,0,&terrain,nullptr,nullptr,graphics::CorridorRenderLod::Near);
    require(!rails.vertices.empty(),"station rail mesh empty");
    scene.rail_vertices=rails.vertices.size();append(scene.mesh,rails);append(scene.rail_mesh,rails);
    scene.railway=network.capture_persistent_state();
    // Existing commuter renderer; intentionally static, not a phantom service.
    const auto fixture=make_render_benchmark_rail_fixture(terrain.config());
    scene.static_train=rail::make_orange_line_commuter_preset({fixture.vehicle_asset.id,1U},0,1);
    require(rail::validate_train(scene.static_train),"existing ten-car document invalid");
    require(rail::train_formation_envelope_length(scene.static_train)<=205.,"train exceeds actual platform length");
    const double track_z=rail::rail_station_track_offset(rail::RailStationLayout::CentralTenCar,1);
    const double train_start=rail::train_formation_body_span(scene.static_train)*.5;
    auto train=graphics::build_commuter_train_visual(scene.static_train,{train_start,track_z,scene.ground,3.141592653589793});
    scene.train_vertices=train.vertices.size();require(scene.train_vertices>0,"commuter visual empty");append(scene.mesh,train);append(scene.rail_mesh,train);
    std::map<std::string_view,graphics::RoadRenderMesh> templates;
    std::map<std::string_view,assets::AssetRevision> revisions;
    for(const auto& p:placements) {
        if(!templates.contains(p.name)) {
            const assets::PublishedBuildingAsset* source=nullptr;
            for(const auto& asset:catalog.assets())if(asset.document.name==p.name) {
                require(source==nullptr,"ambiguous current catalog name "+std::string(p.name));source=&asset;
            }
            require(source!=nullptr,"missing current catalog name "+std::string(p.name));
            graphics::RoadRenderMesh local;std::string error;
            graphics::AssetPreviewLimits limits;limits.max_vertices=500'000;limits.max_indices=1'500'000;
            auto derived=source->document;
            if(derived.growable.use==assets::GrowableBuildingUse::Office)
                for(auto& material:derived.materials)if(material.name=="Architectural clear glazing" && material.texture.empty() && material.roughness<.34F) {
                    // Existing clear-glass shader overwrites emission with its
                    // reflected environment. This scene-only role uses the
                    // existing analytic occupied-pane family and room schedule.
                    material.name="Scene analytic occupied office glazing";++scene.office_analytic_slots;
                }
            for(auto& material:derived.materials) {
                std::string name=material.name;for(auto& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                const bool paneRole=name.find("glazing")!=std::string::npos || name.find("glass")!=std::string::npos || name.find("window pane")!=std::string::npos;
                if(paneRole && material.texture.empty() && material.alpha_mode==assets::AssetAlphaMode::Opaque && material.roughness<.34F && name.find("frame")==std::string::npos && name.find("trim")==std::string::npos && name.find("mullion")==std::string::npos) {
                    material.emission=std::max(material.emission,.65F);material.reflectivity=std::max(material.reflectivity,.25F);++scene.night_material_slots;
                }
            }
            require(graphics::build_asset_preview_mesh(asset_root,derived,local,&error,limits),"asset preview "+std::string(p.name)+": "+error);
            require(!local.vertices.empty(),"empty authored building");
            // Preserve authored metre datum and below-ground foundations.
            templates.emplace(p.name,std::move(local));revisions.emplace(p.name,source->revision);
        }
        auto transformed=templates.at(p.name);
        const auto source=std::find_if(catalog.assets().begin(),catalog.assets().end(),[&](const auto& a){return a.document.name==p.name;});
        require(source!=catalog.assets().end(),"missing schedule source");
        const bool residential=source->document.growable.use==assets::GrowableBuildingUse::Residential;
        const unsigned use=residential?0U:3U;
        const auto lighting=graphics::evaluate_window_lighting(scene.buildings.size()+1U,residential?graphics::WindowUse::Residential:graphics::WindowUse::Office,static_cast<float>(scene.hour/24.));
        const auto metadata=(1U<<22U)|(use<<16U)|(static_cast<unsigned>(lighting.pattern)<<18U);
        for(auto& vertex:transformed.vertices) {
            // Same leaf-card exclusion as normal-city append_transformed.
            if((vertex.asset_material&0x0c000000U)==0x0c000000U && (vertex.asset_material&(1U<<29U))!=0U && vertex.road_profile==0U)continue;
            vertex.asset_material|=metadata;++scene.scheduled_window_vertices;
        }
        graphics::transform_asset_preview_mesh(transformed,p.x,scene.ground,p.z,p.rotation);
        BuildingReceipt receipt;receipt.name=p.name;receipt.revision=revisions.at(p.name);
        receipt.bounds.add(transformed);receipt.vertices=transformed.vertices.size();receipt.indices=transformed.indices.size();
        // Conservatively reserve the whole central public-site corridor.
        require(receipt.bounds.z0>27. || receipt.bounds.z1< -27.,"building enters station/track reserve");
        for(const auto& previous:scene.buildings) {
            const auto& a=receipt.bounds;const auto& b=previous.bounds;
            require(a.x1+1.<b.x0 || b.x1+1.<a.x0 || a.z1+1.<b.z0 || b.z1+1.<a.z0,"building footprints overlap or touch");
        }
        append(scene.mesh,transformed);append(scene.authored_scene_mesh,transformed);scene.buildings.push_back(std::move(receipt));
    }
    scene.unique_templates=templates.size();require(scene.buildings.size()==building_count,"deterministic building count");
    auto mountain=ridge(scene.ground);scene.ridge_triangles=mountain.indices.size()/3;append(scene.mesh,mountain);append(scene.authored_scene_mesh,mountain);
    add_scene_public_realm(scene,asset_root);
    add_west_aprons(scene,asset_root);
    // Deterministic owner order; shared renderer receives the two owners only.
    scene.mesh={};append(scene.mesh,scene.rail_mesh);append(scene.mesh,scene.authored_scene_mesh);
    validate_mesh(scene.mesh);
    scene.camera.projection=graphics::CameraProjection::Perspective;
    scene.camera.allow_horizon=true;scene.camera.world_height=12.;scene.camera.distance=80.;
    scene.camera.vertical_fov=.96;scene.camera.yaw=1.5707963267948966-.14;scene.camera.pitch=1.53;
    // Canonical perspective distance before translating the eye. Repeated
    // sanitize is idempotent; root must exempt this fixed eye from terrain-follow.
    graphics::sanitize_camera(scene.camera,2.,250000.);
    const auto old_eye=scene.camera.eye_position();
    scene.camera.center_x+=-130.-old_eye[0];scene.camera.target_height+=scene.ground+10.5-old_eye[1];
    scene.camera.center_y+=track_z-old_eye[2];
    return scene;
}
} // namespace metroplex::app::cities2_comparison
