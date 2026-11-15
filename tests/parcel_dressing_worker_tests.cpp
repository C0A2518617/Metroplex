#include "engine/graphics/async_parcel_dressing.h"
#include "engine/graphics/entity_selection.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/residential_buildings.h"
#include <limits>
#include <bit>
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>
#include <utility>
using namespace metroplex;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
using Triangle=std::array<std::uint32_t,39>;
using Triangles=std::map<Triangle,std::size_t>;
void add(Triangles& result,const graphics::RoadRenderMesh& mesh){
    for(std::size_t i=0;i<mesh.indices.size();i+=3){
        Triangle triangle{};
        for(std::size_t c=0;c<3;++c){
            const auto index=mesh.indices.at(i+c);const auto& v=mesh.vertices.at(index);auto p=c*13;
            for(float x:v.position)triangle[p++]=std::bit_cast<std::uint32_t>(x);
            for(float x:v.color)triangle[p++]=std::bit_cast<std::uint32_t>(x);
            for(float x:v.road_coordinates)triangle[p++]=std::bit_cast<std::uint32_t>(x);
            triangle[p++]=v.road_profile;triangle[p++]=v.road_flags;triangle[p++]=v.asset_material;
            triangle[p++]=mesh.structural_values.at(index);
        }
        ++result[triangle];
    }
}
std::shared_ptr<const graphics::ParcelDressingScene> drain(graphics::AsyncParcelDressing& worker){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    std::shared_ptr<const graphics::ParcelDressingScene> scene;
    while(worker.busy()){
        if(auto result=worker.poll()){
            require(result->error.empty(),result->error.c_str());require(bool(result->scene),"missing scene");
            scene=std::move(result->scene);
        }
        require(std::chrono::steady_clock::now()<deadline,"parcel worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return scene;
}
// Direct legacy per-parcel reference for flat, dry terrain. No worker/tile
// builder is involved, so a wrong context, seed, clipping or omission fails.
Triangles reference(const building::ParcelBuildingSystem& system,const assets::GrowableBuildingCatalog& catalog,
    const terrain::TerrainHeightfield& terrain,const graphics::parcel_ground::Plan& plan,
    std::span<const building::BuildingId> ids,std::span<const graphics::ParcelDressingFallback> fallback,
    graphics::ParcelDressingOptions options){
    Triangles result;
    for(const auto& entity:system.buildings()){
        const auto* parcel=system.find(entity.parcel);if(!parcel)continue;
        graphics::ParcelLifeDressingContext context;
        context.detail_density=options.detail_density;
        context.ground_boundary=plan.property(*parcel,system.parcels());
        context.sample_ground_height=[&terrain](double x,double z){return static_cast<float>(terrain.sample_render_height(x,z));};
        context.surface_only=options.surface_only_far&&options.focus.enabled&&
            std::hypot(parcel->footprint.center_x-options.focus.x,parcel->footprint.center_z-options.focus.z)>options.focus.radius;
        const auto* binding=system.asset_binding(entity.id);
        const auto* document=binding?catalog.resolve(binding->revision):nullptr;
        if(document){
            context.building_mesh_present=std::find(ids.begin(),ids.end(),entity.id)!=ids.end();
            context.building_occupancy=building::fitted_building_occupancy_footprint(parcel->footprint,
                document->growable.footprint_width,document->growable.footprint_depth,binding->scale,binding->offset_x,binding->offset_z);
            for(const auto& object:document->objects){
                if(object.name!="Street entrance threshold"&&object.name!="Entrance step"&&
                    object.name!="Reference lobby landing"&&object.name!="Reference shopfront floor")continue;
                const auto outer=object.position[2]+object.dimensions[2]*.5F;
                if(outer<document->growable.footprint_depth*.25F)continue;
                context.entrance_local=std::array<float,2>{object.position[0]*binding->scale+binding->offset_x,outer*binding->scale+binding->offset_z};break;
            }
        }else{
            const auto found=std::find_if(fallback.begin(),fallback.end(),[&](const auto& item){return item.id==entity.id;});
            context.building_mesh_present=found!=fallback.end();
            if(context.building_mesh_present)context.building_occupancy=found->occupancy;
        }
        graphics::RoadRenderMesh mesh;
        (void)graphics::append_parcel_life_dressing(mesh,*parcel,entity,entity.variation_seed,{},0,context);
        add(result,mesh);
    }
    return result;
}
Triangles geometry(const graphics::ParcelDressingScene& scene){
    Triangles result;
    for(const auto& tile:scene.tiles){
        const auto geometry=tile->decoded_geometry();
        add(result,geometry);
        require(tile->surface_tags.size()==geometry.vertices.size(),"surface metadata missing");
        for(const auto& vertex:geometry.vertices)for(unsigned axis=0;axis<3;++axis)
            require(vertex.position[axis]>=tile->bounds.minimum[axis]&&vertex.position[axis]<=tile->bounds.maximum[axis],
                "property crossing tile boundary clipped by bounds");
    }
    return result;
}
void selectable_individuals(){
    using Family=graphics::ParcelLifePropFamily;
    for(const auto family:{Family::ParkedKei,Family::ParkedSedan,Family::ParkedVan,
            Family::ParkedTruck,Family::Pedestrian,Family::Cyclist,Family::Tree}) {
        const auto use=family==Family::ParkedSedan?building::BuildingUse::Office:
            family==Family::ParkedVan || family==Family::Pedestrian || family==Family::Cyclist ?
                building::BuildingUse::Commercial : family==Family::ParkedTruck ?
                    building::BuildingUse::Industrial : building::BuildingUse::Residential;
        building::ParcelRecord parcel{};parcel.id=18U;parcel.area=720;parcel.road_access=.85;
        parcel.land_use=use;parcel.footprint={12,-6,18,22,.21};
        building::BuildingEntity entity{};entity.id=22U;entity.land_use=use;
        entity.development_level=building::DevelopmentDensity::Medium;entity.floor_count=3U;
        entity.lifecycle=building::BuildingLifecycleState::Active;
        entity.residential_capacity=entity.residential_occupancy=80;
        entity.commercial_capacity=entity.commercial_occupancy=80;
        entity.industrial_capacity=entity.industrial_occupancy=80;
        entity.office_capacity=entity.office_occupancy=80;
        if(family==Family::ParkedSedan || family==Family::ParkedVan || family==Family::ParkedTruck)
            entity.floor_area=18.0*22.0*.40*entity.floor_count;
        graphics::ParcelLifeDressingBudget budget{};budget.family_filter=family;
        graphics::RoadRenderMesh source;graphics::IndividualVisualBatch batch;std::uint64_t seed=0U;
        for(std::uint64_t candidate=1U;candidate<=8192U;++candidate){
            source={};batch={};
            const auto metrics=graphics::append_parcel_life_dressing(source,parcel,entity,candidate,budget,0.0F,{},&batch);
            if(metrics.family_count(family)>0U){seed=candidate;break;}
        }
        require(seed!=0U,"individual family was not produced by the parcel fixture");
        const bool vehicle=family>=Family::ParkedKei && family<=Family::ParkedTruck;
        const bool tree=family==Family::Tree;
        const auto& ranges=vehicle?batch.vehicles:tree?batch.trees:batch.people;
        require(!ranges.empty() && ranges.front().id!=0U && ranges.front().source==(vehicle?2U:tree?3U:4U),
            "parcel individual identity or source missing");
        graphics::RoadRenderMesh repeated;graphics::IndividualVisualBatch again;
        (void)graphics::append_parcel_life_dressing(repeated,parcel,entity,seed,budget,0.0F,{},&again);
        const auto& repeated_ranges=vehicle?again.vehicles:tree?again.trees:again.people;
        require(repeated_ranges.size()==ranges.size() && repeated_ranges.front().id==ranges.front().id,
            "parcel individual identity changed on rebuild");
        Triangles emitted,selected;add(emitted,source);add(selected,batch.mesh);
        for(const auto& [triangle,count]:selected)
            require(emitted.contains(triangle) && emitted.at(triangle)>=count,"individual geometry differs from rendered parcel");
        graphics::IndividualPickIndex index;index.update(&batch.mesh,ranges);bool picked=false;
        const auto& range=ranges.front();
        for(std::size_t i=range.first_index;i+2U<range.first_index+range.index_count && !picked;i+=3U){
            const auto& a=batch.mesh.vertices[batch.mesh.indices[i]].position;
            const auto& b=batch.mesh.vertices[batch.mesh.indices[i+1U]].position;
            const auto& c=batch.mesh.vertices[batch.mesh.indices[i+2U]].position;
            if(std::abs((b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]))<1e-7)continue;
            const double origin[]{(a[0]+b[0]+c[0])/3.0,range.maximum[1]+10.0,(a[2]+b[2]+c[2])/3.0};
            const double direction[]{0,-1,0};const auto hit=index.pick(origin,direction,1000.0);
            picked=hit && hit->visual.id==range.id;
        }
        require(picked && !index.mesh(range).indices.empty(),"parcel individual ray did not hit its rendered body");
    }
}

void coastal_private_ground_stays_near_its_lot() {
    building::ParcelBuildingConfig config;
    config.minimum_area=40; config.minimum_frontage=4; config.maximum_frontage=16;
    building::ParcelBuildingSystem city(1,config);
    std::vector<building::ParcelFormationInput> formation(1);
    formation[0].use_explicit_candidates=true;
    for (double x : {30.0, 90.0}) {
        building::ParcelFormationInput::Candidate candidate;
        candidate.footprint={x,40.0,10.0,11.0,0.0};
        candidate.road_id=1; candidate.land_use=building::BuildingUse::Commercial;
        formation[0].candidates.push_back(candidate);
    }
    (void)city.rebuild_dirty(formation);
    std::vector<building::BuildingCreationRequest> requests;
    for (const auto& parcel : city.parcels()) {
        building::BuildingEntity entity; entity.asset_id=1; entity.floor_area=110;
        entity.land_use=building::BuildingUse::Commercial;
        entity.use_shares={0,1,0,0,0}; entity.lifecycle=building::BuildingLifecycleState::Active;
        requests.push_back({{parcel.id,parcel.generation},entity});
    }
    const auto created=city.create_buildings(requests);
    require(created.size()==2 && created[0].id && created[1].id,"coastal lot fixture");
    std::vector<graphics::ParcelDressingFallback> visible_buildings;
    for (const auto& reference : created) {
        const auto* entity=std::as_const(city).find(reference);
        const auto* parcel=entity?std::as_const(city).find(entity->parcel):nullptr;
        require(parcel!=nullptr,"coastal visible building fixture");
        visible_buildings.push_back({reference.id,parcel->footprint});
    }
    terrain::TerrainConfig tc; tc.fixture=terrain::TerrainFixture::Coastal;
    tc.generator_version=terrain::terrain_generator_japanese_coast_v20_version;
    tc.seed=1000; terrain::TerrainHeightfield terrain(tc);
    graphics::parcel_ground::Plan plan;
    plan.corridors.push_back({{0,30},{120,30},3.25});
    plan.prepare(city.parcels());
    assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    const graphics::ParcelDressingOptions options{{true,10000,10000,1},true};
    const auto tile=graphics::build_parcel_dressing_tile(city,catalog,terrain,plan,{}, visible_buildings, options,{0,0});
    require(!tile.mesh.vertices.empty(),"coastal lot ground was not rendered");
    for (const auto& vertex : tile.mesh.vertices) {
        const auto x=vertex.position[0], z=vertex.position[2];
        const bool near_first=std::abs(x-30.0F)<=8.1F && std::abs(z-40.0F)<=8.6F;
        const bool near_second=std::abs(x-90.0F)<=8.1F && std::abs(z-40.0F)<=8.6F;
        require(near_first || near_second,"coastal lot paved a distant undeveloped field");
    }
}
}
int main(){
    try{
        selectable_individuals();
        coastal_private_ground_stays_near_its_lot();
        assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
        building::ParcelBuildingConfig config;
        config.chunk_world_size=16;config.minimum_area=20;config.minimum_frontage=4;config.maximum_frontage=16;
        config.usable_depth=10;config.update_period=1;config.maximum_parcel_evaluations=8;
        config.maximum_building_evaluations=8;config.construction_duration_low=32;
        building::ParcelBuildingSystem system(3,config);system.set_growable_asset_catalog(&catalog);
        std::vector<building::ParcelFormationInput> formation(3,{1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0});
        (void)system.rebuild_dirty(formation);
        std::vector<building::ParcelDevelopmentInput> inputs(3);
        for(auto& item:inputs){item.demand[0]=1;item.land_value=.2;item.accessibility=.2;
            item.civic_quality=.5;item.freight_accessibility=.5;item.municipality_condition=.5;}
        for(std::uint64_t tick=0;tick<720;++tick)(void)system.tick(tick,inputs,true);
        auto initial=system.capture_persistent_state();require(initial.buildings.size()==3&&initial.parcels.size()==3,"fixture size");
        // Current complete-site worker contract, independent of the legacy
        // saved fixtures below. Inspect natural current selection before pinning.
        {
            const auto current_initial=initial;
            std::vector<building::BuildingId> current_ids;
            for(const auto& entity:initial.buildings)current_ids.push_back(entity.id);
            for(std::size_t i=0;i<initial.asset_bindings.size();++i) {
                const auto& binding=initial.asset_bindings[i];
                const auto slot=i==0?38U:83U;
                require(binding.revision==catalog.assets()[slot].revision,
                    "natural current worker UUID/revision changed");
                require(binding.scale==1.F && binding.offset_x==0.F,
                    "natural current worker authored scale changed");
            }
            auto scene_state=initial;
            for(std::size_t i=0;i<3;++i){scene_state.parcels[i].footprint.center_x=std::array{120.,140.,800.}[i];scene_state.parcels[i].footprint.center_z=0;}
            std::string current_error;
            const auto restore_current=[&](auto state){state.metrics.state_hash=0;require(system.restore_persistent_state(state,&current_error),current_error.c_str());system.set_growable_asset_catalog(&catalog);};
            restore_current(scene_state);
            terrain::TerrainConfig current_tc;current_tc.fixture=terrain::TerrainFixture::Flat;current_tc.water_level=-10;
            terrain::TerrainHeightfield current_terrain(current_tc);
            auto current_support=std::make_shared<graphics::ParcelDressingGroundSupport>();
            current_support->corridors.push_back({{80,20},{200,20},3});
            current_support->reserved_surfaces.push_back(graphics::parcel_ground::corners({105,-18,10,8,0}));
            const graphics::ParcelDressingOptions current_options{{true,128,0,260},true};
            // Explicit flat-terrain/photo-site public context schema. This
            // bypasses context_for, tile builder and AsyncParcelDressing.
            const auto current_oracle=[&] {
                graphics::parcel_ground::Plan current_plan;current_plan.corridors=current_support->corridors;
                for(const auto& polygon:current_support->reserved_surfaces)current_plan.reserve(polygon);
                current_plan.prepare(system.parcels());
                Triangles expected;
                for(const auto& entity:system.buildings()) {
                    const auto* parcel=system.find(entity.parcel);const auto* binding=system.asset_binding(entity.id);
                    require(parcel && binding,"current worker oracle lost binding");
                    const auto* document=catalog.resolve(binding->revision);require(document,"current worker oracle revision unavailable");
                    const bool loggia=binding->revision.id==catalog.assets()[38].revision.id;
                    require(loggia || binding->revision.id==catalog.assets()[83].revision.id,"current worker oracle unexpected typology");
                    graphics::ParcelLifeDressingContext context;
                    context.surface_override=binding->surface_override;
                    context.detail_density=1.F;context.landscaped_backland=false;
                    context.surface_only=std::hypot(parcel->footprint.center_x-128.,parcel->footprint.center_z)>260.;
                    context.ground_boundary=current_plan.property(*parcel,system.parcels());
                    context.sample_ground_height=[&](double x,double z){return static_cast<float>(current_terrain.sample_render_height(x,z));};
                    context.building_mesh_present=true;
                    context.photo_detached_index=loggia?38:83;
                    context.building_occupancy=building::fitted_building_occupancy_footprint(parcel->footprint,document->growable.footprint_width,document->growable.footprint_depth,binding->scale,binding->offset_x,binding->offset_z);
                    const auto& f=*context.building_occupancy;
                    const auto grounding=graphics::sample_building_grounding(&current_terrain,f.center_x,f.center_z,f.rotation,f.width,f.depth);
                    require(grounding.valid,"current worker oracle grounding unavailable");
                    context.photo_detached_house_height=grounding.placement_height;
                    // These reviewed current site schemas have no legacy
                    // Street entrance threshold/Entrance step marker. Their
                    // ground/entry slabs have separate strict body coverage.
                    for(const auto& object:document->objects)
                        require(object.name!="Street entrance threshold" && object.name!="Entrance step" && object.name!="Reference lobby landing" && object.name!="Reference shopfront floor","current entry context schema changed");
                    graphics::RoadRenderMesh mesh;
                    const graphics::ParcelLifeDressingBudget unlimited{std::numeric_limits<std::uint32_t>::max(),std::numeric_limits<std::uint32_t>::max(),std::numeric_limits<std::size_t>::max()};
                    const auto ground_y=static_cast<float>(current_terrain.sample_render_height(parcel->footprint.center_x,parcel->footprint.center_z));
                    (void)graphics::append_parcel_life_dressing(mesh,*parcel,entity,entity.variation_seed,unlimited,ground_y,context);
                    add(expected,mesh);
                }
                return expected;
            };
            graphics::AsyncParcelDressing current_worker;
            const auto submit_current=[&](std::uint64_t epoch=20){current_worker.request(system,catalog,current_terrain,current_ids,{},current_support,current_options,epoch);};
            const auto expected_current=current_oracle();
            submit_current();auto current_first=drain(current_worker);
            require(current_first && current_first->tiles.size()==3 && geometry(*current_first)==expected_current,"current authored worker differs from direct context oracle");
            submit_current();auto current_reused=drain(current_worker);require(current_reused && current_reused->rebuilt_tiles==0,"unchanged current authored tiles rebuilt");
            auto current_construction=scene_state;current_construction.buildings[0].lifecycle=building::BuildingLifecycleState::UnderConstruction;current_construction.buildings[0].construction_duration=160;current_construction.parcels[0].development_state=building::ParcelDevelopmentState::UnderConstruction;
            restore_current(current_construction);submit_current();auto current_started=drain(current_worker);require(current_started && current_started->rebuilt_tiles==1 && current_started->tiles[0]->mesh.indices.empty(),"current construction retained lot or rebuilt neighbors");
            restore_current(scene_state);submit_current();auto current_completed=drain(current_worker);require(current_completed && current_completed->rebuilt_tiles==1 && geometry(*current_completed)==expected_current,"current completion lost exact authored dressing");
            auto current_moved=scene_state;current_moved.parcels[1].footprint.center_x=150;
            restore_current(current_moved);submit_current();auto current_neighbor=drain(current_worker);require(current_neighbor && current_neighbor->rebuilt_tiles==2 && current_neighbor->reused_tiles==1 && current_neighbor->tiles[2]==current_first->tiles[2],"current local edit invalidated distant tile");
            require(geometry(*current_neighbor)==current_oracle(),"current neighbor context stale");
            submit_current(21);restore_current(scene_state);submit_current(22);auto current_latest=drain(current_worker);require(current_latest && current_latest->epoch==22 && geometry(*current_latest)==expected_current,"current stale epoch published");
            require(geometry(*current_first)==expected_current,"current later edits mutated retained scene");
            restore_current(current_initial);
        }

        // This fixture owns the original procedural lot/entrance contract.
        // Merely forcing revision1 is insufficient: slot83 was already a
        // complete authored site at its first revision. Pin named original
        // generic residential UUIDs, independently of current growth selection.
        constexpr std::array<std::size_t,3> legacy_slots{0U,2U,36U};
        require(initial.asset_bindings.size()==legacy_slots.size(),"legacy fixture binding count");
        for(std::size_t i=0;i<legacy_slots.size();++i) {
            auto& binding=initial.asset_bindings[i];
            binding.revision={catalog.assets()[legacy_slots[i]].revision.id,1U};
            binding.scale=1.F;binding.offset_x=0.F;binding.offset_z=0.F;
            const auto* archived=catalog.resolve(binding.revision);
            require(archived!=nullptr,"named legacy revision1 unavailable");
            require(archived->growable.minimum_scale<=1.F && archived->growable.maximum_scale>=1.F,
                "legacy fixture scale outside archived contract");
        }
        std::vector<building::BuildingId> ids;for(const auto& entity:initial.buildings)ids.push_back(entity.id);
        for(std::size_t i=0;i<3;++i){initial.parcels[i].footprint.center_x=std::array{120.,140.,800.}[i];initial.parcels[i].footprint.center_z=0;}
        std::string error;
        const auto restore=[&](auto value,bool attach_catalog=true){value.metrics.state_hash=0;require(system.restore_persistent_state(value,&error),error.c_str());if(attach_catalog)system.set_growable_asset_catalog(&catalog);};
        restore(initial);
        terrain::TerrainConfig tc;tc.fixture=terrain::TerrainFixture::Flat;tc.water_level=-10;
        terrain::TerrainHeightfield terrain(tc);
        auto support=std::make_shared<graphics::ParcelDressingGroundSupport>();
        support->corridors.push_back({{80,20},{200,20},3});
        support->reserved_surfaces.push_back(graphics::parcel_ground::corners({105,-18,10,8,0}));
        graphics::parcel_ground::Plan plan;plan.corridors=support->corridors;
        for(const auto& polygon:support->reserved_surfaces)plan.reserve(polygon);plan.prepare(system.parcels());
        const graphics::ParcelDressingOptions options{{true,128,0,260},true};
        graphics::AsyncParcelDressing worker;
        auto submit=[&](std::uint64_t epoch=1){worker.request(system,catalog,terrain,ids,{},support,options,epoch);};
        submit();auto first=drain(worker);require(first&&first->tiles.size()==3&&first->metrics.vertices>0,"no initial lots");
        const auto ground_count=first->metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::ResidentialGravel)]+
            first->metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::ResidentialDriveway)];
        require(ground_count==3,"completed residential parcels lost durable ground surfaces");
        const auto expected=reference(system,catalog,terrain,plan,ids,{},options);
        require(geometry(*first)==expected,"worker differs from legacy parcel geometry/material/tag contract");
        graphics::AsyncParcelDressing serial_worker(1);
        serial_worker.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,terrain,ids,{},support,options,1,terrain.render_world_snapshot());const auto serial_first=drain(serial_worker);
        require(serial_first && serial_first->content_hash==first->content_hash && geometry(*serial_first)==expected &&
            serial_first->revision==first->revision,"serial/parallel parcel output or revision differs");
        Triangles synchronous;
        require(first->individuals.size()==first->tiles.size(),"lot individual metadata count mismatch");
        for(std::size_t i=0;i<first->tiles.size();++i){
            const auto direct=graphics::build_parcel_dressing_tile(system,catalog,terrain,plan,ids,{},options,first->tiles[i]->tile);
            add(synchronous,direct.mesh);
            const auto& published=first->individuals[i];require(bool(published),"missing individual tile metadata");
            const auto same_ranges=[](const auto& left,const auto& right){
                if(left.size()!=right.size())return false;
                for(std::size_t n=0;n<left.size();++n)
                    if(left[n].id!=right[n].id || left[n].source!=right[n].source || left[n].position!=right[n].position ||
                        left[n].vertex_count!=right[n].vertex_count || left[n].index_count!=right[n].index_count)return false;
                return true;
            };
            require(same_ranges(published->vehicles,direct.individuals.vehicles) &&
                same_ranges(published->people,direct.individuals.people) && same_ranges(published->trees,direct.individuals.trees),
                "published individual identities differ from synchronous tile");
            Triangles direct_parts,published_parts;add(direct_parts,direct.individuals.mesh);add(published_parts,published->mesh);
            require(direct_parts==published_parts,"published individual geometry differs from synchronous tile");
        }
        require(synchronous==expected,"public synchronous tile builder differs from legacy contract");
        submit();auto unchanged=drain(worker);require(unchanged&&unchanged->rebuilt_tiles==0,"unchanged lots rebuilt");
        const auto saved_support=support;
        auto equivalent=std::make_shared<graphics::ParcelDressingGroundSupport>(*support);++equivalent->revision;support=equivalent;
        submit();const auto hinted=drain(worker);
        require(hinted && hinted->rebuilt_tiles==0 && geometry(*hinted)==expected,"metadata-only support hint rebuilt unchanged geometry");
        support=saved_support;
        graphics::AsyncParcelDressing distant_worker;
        auto far_options=options;far_options.focus={true,100000,100000,1};far_options.surface_only_far=true;
        far_options.detail_density=1.F;far_options.mid_cards=false;
        distant_worker.request(system,catalog,terrain,ids,{},support,far_options,1);const auto distant=drain(distant_worker);
        far_options.detail_density=.25F;far_options.mid_cards=true;
        distant_worker.request(system,catalog,terrain,ids,{},support,far_options,1);const auto distant_reused=drain(distant_worker);
        require(distant && distant_reused && distant_reused->rebuilt_tiles==0 && geometry(*distant)==geometry(*distant_reused),
            "optional density/card change rebuilt surface-only lots");
        graphics::AsyncParcelDressing distant_reference(1);
        distant_reference.request(system,catalog,terrain,ids,{},support,far_options,1);const auto recomputed=drain(distant_reference);
        require(recomputed && geometry(*recomputed)==geometry(*distant_reused),"reused distant ground differs from a full fresh build");
        require(first->individuals.size()==first->tiles.size() && unchanged->individuals.size()==unchanged->tiles.size(),
            "individual metadata did not publish with the lot tiles");
        for(std::size_t i=0;i<3;++i){
            require(first->tiles[i]==unchanged->tiles[i],"unchanged geometry copied");
            require(first->individuals[i]==unchanged->individuals[i],"unchanged individual metadata copied or lost");
        }
        {
            // A road refresh can rebuild a whole chunk and give unchanged,
            // vacant neighbours new parcel IDs. Property clipping observes
            // their geometry and order, not those IDs.
            auto with_vacant=initial;
            auto vacant=with_vacant.parcels.front();
            vacant.id=with_vacant.next_parcel_id++;
            vacant.building={};vacant.development_state=building::ParcelDevelopmentState::Vacant;
            vacant.footprint.center_z=-20.;
            const auto chunk=vacant.chunk_index;
            const auto end=with_vacant.parcel_begin_by_chunk[chunk]+with_vacant.parcel_count_by_chunk[chunk];
            with_vacant.parcels.insert(with_vacant.parcels.begin()+end,vacant);
            ++with_vacant.parcel_count_by_chunk[chunk];
            for(std::size_t later=chunk+1U;later<with_vacant.parcel_begin_by_chunk.size();++later)
                ++with_vacant.parcel_begin_by_chunk[later];
            restore(with_vacant);
            graphics::AsyncParcelDressing vacant_worker;
            const auto submit_vacant=[&]{vacant_worker.request(system,catalog,terrain,ids,{},support,options,1);};
            submit_vacant();const auto before=drain(vacant_worker);
            require(before && before->tiles.size()==3,"vacant parcel fixture missing lot tiles");
            std::vector<building::ParcelFormationInput> reformation(system.chunk_count());
            reformation[chunk].use_explicit_candidates=true;
            building::ParcelFormationInput::Candidate candidate;
            candidate.footprint=vacant.footprint;candidate.road_id=vacant.road_id;
            candidate.land_use=vacant.land_use;candidate.municipality=vacant.municipality;
            candidate.road_access=vacant.road_access;candidate.terrain_suitability=vacant.terrain_suitability;
            candidate.water_exclusion=vacant.water_exclusion;candidate.maximum_density=vacant.maximum_density;
            reformation[chunk].candidates.push_back(candidate);
            (void)system.mark_chunk_dirty(chunk);
            require(system.rebuild_dirty(reformation,1)==1,"vacant chunk did not rebuild");
            const auto recreated=std::find_if(system.parcels().begin(),system.parcels().end(),
                [](const auto& item){return item.building.id==0U;});
            require(recreated!=system.parcels().end() && recreated->id!=vacant.id &&
                recreated->footprint.center_x==vacant.footprint.center_x &&
                recreated->footprint.center_z==vacant.footprint.center_z,
                "vacant fixture was not recreated at the same site");
            submit_vacant();const auto renewed=drain(vacant_worker);
            require(renewed && renewed->rebuilt_tiles==0 && renewed->tiles==before->tiles,
                "new ID for an unchanged vacant neighbour rebuilt lots");
            graphics::AsyncParcelDressing vacant_reference(1);
            vacant_reference.request(system,catalog,terrain,ids,{},support,options,1);
            const auto fresh=drain(vacant_reference);
            require(fresh && geometry(*renewed)==geometry(*fresh),
                "reused lots differ from fresh geometry after vacant parcel recreation");

            reformation[chunk].candidates[0].footprint.center_z-=4.;
            (void)system.mark_chunk_dirty(chunk);
            require(system.rebuild_dirty(reformation,1)==1,"moved vacant chunk did not rebuild");
            submit_vacant();const auto shifted=drain(vacant_worker);
            require(shifted && shifted->rebuilt_tiles>0 && shifted->tiles[2]==before->tiles[2],
                "moving a vacant neighbour missed local lots or rebuilt a distant lot");
            graphics::AsyncParcelDressing shifted_reference(1);
            shifted_reference.request(system,catalog,terrain,ids,{},support,options,1);
            const auto shifted_fresh=drain(shifted_reference);
            require(shifted_fresh && geometry(*shifted)==geometry(*shifted_fresh),
                "moved vacant neighbour differs from a fresh build");
            reformation[chunk].candidates.clear();
            (void)system.mark_chunk_dirty(chunk);
            require(system.rebuild_dirty(reformation,1)==1,"vacant neighbour removal failed");
            submit_vacant();const auto removed=drain(vacant_worker);
            require(removed && removed->rebuilt_tiles>0 && geometry(*removed)==expected,
                "vacant neighbour removal left stale clipping");
            restore(initial);
        }
        auto constructing=initial;constructing.buildings[0].lifecycle=building::BuildingLifecycleState::UnderConstruction;
        constructing.buildings[0].construction_duration=160;constructing.parcels[0].development_state=building::ParcelDevelopmentState::UnderConstruction;
        restore(constructing);submit();auto started=drain(worker);
        require(started&&started->rebuilt_tiles==1&&started->tiles[0]->mesh.indices.empty(),"start retained developed lot or rebuilt neighbors");
        constructing.buildings[0].age_ticks=100;constructing.buildings[0].construction_started_tick=10;
        restore(constructing);submit();auto progress=drain(worker);
        require(progress&&progress->rebuilt_tiles==0,"intermediate construction progress regenerated lot dressing");
        restore(initial);submit();auto completed=drain(worker);
        require(completed&&completed->rebuilt_tiles==1&&geometry(*completed)==expected,"completion did not restore exact developed lot");
        auto moved=initial;moved.parcels[1].footprint.center_x=150;
        restore(moved);submit();auto neighbor=drain(worker);
        require(neighbor&&neighbor->rebuilt_tiles==2&&neighbor->reused_tiles==1,"neighbor property change missed or invalidated distant tile");
        require(neighbor->tiles[2]==first->tiles[2],"distant parcel mesh copied after local edit");
        plan.prepare(system.parcels());require(geometry(*neighbor)==reference(system,catalog,terrain,plan,ids,{},options),"neighbor clipping stale");
        // Exact fallback occupancy must survive without an authored binding.
        auto fallback_state=initial;
        std::erase_if(fallback_state.asset_bindings,[&](const auto& binding){return binding.building_id==ids[0];});
        // Attaching a catalog automatically repairs missing bindings. Keep this
        // deliberately unbound fixture unbound so the actual fallback path is
        // exercised, rather than comparing two accidentally authored meshes.
        restore(fallback_state,false);
        require(system.asset_binding(ids[0])==nullptr,"fallback fixture was automatically rebound");
        auto footprint=initial.parcels[0].footprint;footprint.width=5;footprint.depth=6;
        std::vector<graphics::ParcelDressingFallback> fallback{{ids[0],footprint}};
        auto fallback_authored=ids;std::erase(fallback_authored,ids[0]);
        worker.request(system,catalog,terrain,fallback_authored,fallback,support,options,1);auto alternatives=drain(worker);
        plan.prepare(system.parcels());require(alternatives&&!alternatives->tiles[0]->mesh.indices.empty()&&geometry(*alternatives)==reference(system,catalog,terrain,plan,fallback_authored,fallback,options),"fallback actual dimensions lost");
        worker.request(system,catalog,terrain,fallback_authored,{},support,options,1);
        auto absent=drain(worker);require(absent&&absent->tiles[0]->mesh.indices.empty(),"missing body left floating private lot");
        // Roads and public footprints can change independently of parcel
        // records. Both adjacent ownership tiles must see a boundary-crossing
        // edit, while a distant tile remains the same immutable object.
        restore(initial);support=saved_support;submit();const auto support_base=drain(worker);
        require(support_base && geometry(*support_base)==expected,"support fixture did not restore");
        auto road=std::make_shared<graphics::ParcelDressingGroundSupport>(*support);
        road->corridors.push_back({{100,8},{160,8},2});support=road;
        submit();const auto road_added=drain(worker);
        require(road_added && road_added->rebuilt_tiles==2 && road_added->tiles[2]==support_base->tiles[2],
            "boundary-crossing road did not invalidate only nearby lots");
        graphics::AsyncParcelDressing road_reference(1);
        road_reference.request(system,catalog,terrain,ids,{},support,options,1);
        const auto road_fresh=drain(road_reference);
        require(road_fresh && geometry(*road_added)==geometry(*road_fresh) && geometry(*road_added)!=expected,
            "road clipping differs from a fresh build or did not affect the fixture");
        support=saved_support;submit();const auto road_removed=drain(worker);
        require(road_removed && road_removed->rebuilt_tiles==2 && road_removed->tiles[2]==support_base->tiles[2] &&
            geometry(*road_removed)==expected,"road removal left stale clipping");
        support=road;submit();const auto road_redone=drain(worker);
        require(road_redone && road_redone->rebuilt_tiles==2 && geometry(*road_redone)==geometry(*road_fresh),
            "road redo did not restore clipping");
        auto distant_support=std::make_shared<graphics::ParcelDressingGroundSupport>(*road);
        distant_support->corridors.insert(distant_support->corridors.begin(),
            graphics::parcel_ground::Corridor{{2000,2000},{2080,2000},3});
        support=distant_support;submit();const auto distant_road=drain(worker);
        require(distant_road && distant_road->rebuilt_tiles==0 && geometry(*distant_road)==geometry(*road_fresh),
            "distant road or shifted candidate indices rebuilt lots");
        support=saved_support;submit();require(bool(drain(worker)),"road fixture restore failed");
        auto updated=std::make_shared<graphics::ParcelDressingGroundSupport>(*support);
        updated->reserved_surfaces.push_back(graphics::parcel_ground::corners({130,9,60,3,0}));support=updated;
        submit();const auto civic=drain(worker);
        require(civic && civic->rebuilt_tiles==2 && civic->tiles[2]==support_base->tiles[2],
            "public footprint edit did not stay local");
        graphics::AsyncParcelDressing civic_reference(1);
        civic_reference.request(system,catalog,terrain,ids,{},support,options,1);
        const auto civic_fresh=drain(civic_reference);
        require(civic_fresh && geometry(*civic)==geometry(*civic_fresh) && geometry(*civic)!=expected,
            "public footprint clipping differs from a fresh build");
        support=saved_support;submit();const auto civic_removed=drain(worker);
        require(civic_removed && civic_removed->rebuilt_tiles==2 && geometry(*civic_removed)==expected,
            "public footprint removal left stale clipping");

        // Terrain invalidation follows every sampled page, including either
        // side of the z=0 page boundary, rather than the city's global hash.
        terrain::TerrainHeightfield edited_terrain(tc);
        graphics::AsyncParcelDressing terrain_worker;
        const auto submit_terrain=[&]{terrain_worker.request(system,catalog,edited_terrain,ids,{},support,options,1);};
        submit_terrain();const auto terrain_base=drain(terrain_worker);
        auto& remote_page=edited_terrain.ensure_resident({100,100});
        std::fill(remote_page.heights.begin(),remote_page.heights.end(),1.F);
        remote_page.edited=true;++remote_page.version;edited_terrain.notify_render_content_changed();
        submit_terrain();const auto terrain_remote=drain(terrain_worker);
        require(terrain_remote && terrain_remote->rebuilt_tiles==0 && geometry(*terrain_remote)==expected,
            "remote terrain edit rebuilt unchanged lot tiles");
        auto& local_page=edited_terrain.ensure_resident({3,-1});
        std::fill(local_page.heights.begin(),local_page.heights.end(),.3F);
        local_page.edited=true;++local_page.version;edited_terrain.notify_render_content_changed();
        submit_terrain();const auto terrain_changed=drain(terrain_worker);
        require(terrain_base && terrain_changed && terrain_changed->rebuilt_tiles>0 &&
            terrain_changed->rebuilt_tiles<3 && terrain_changed->tiles[2]==terrain_base->tiles[2],
            "local terrain edit missed a lot or rebuilt a distant tile");
        graphics::AsyncParcelDressing terrain_reference(1);
        terrain_reference.request(system,catalog,edited_terrain,ids,{},support,options,1);
        const auto terrain_fresh=drain(terrain_reference);
        require(terrain_fresh && geometry(*terrain_changed)==geometry(*terrain_fresh) && geometry(*terrain_changed)!=expected,
            "local terrain result differs from a fresh build or fixture was unaffected");
        std::fill(local_page.heights.begin(),local_page.heights.end(),0.F);
        local_page.edited=false;++local_page.version;edited_terrain.notify_render_content_changed();
        submit_terrain();const auto terrain_undone=drain(terrain_worker);
        require(terrain_undone && terrain_undone->rebuilt_tiles>0 && geometry(*terrain_undone)==expected,
            "terrain undo left stale lot geometry");
        submit(2);restore(moved);submit(3);system=building::ParcelBuildingSystem(0);
        auto latest=drain(worker);require(latest&&latest->epoch==3,"stale model published");
        restore(initial);submit(3);worker.invalidate();require(!drain(worker),"invalidated lots published");
        submit(3);auto restarted=drain(worker);require(bool(restarted),"restart failed");
        const std::weak_ptr<const graphics::ParcelDressingScene> released_scene=restarted;
        const std::weak_ptr<const graphics::BuildingBaseTile> cached_tile=restarted->tiles.front();
        restarted.reset();
        require(released_scene.expired(),"lot worker retained an unnecessary full published scene");
        require(!cached_tile.expired(),"dropping lot metadata removed needed worker cache geometry");
        auto demolished=initial;
        for(auto& entity:demolished.buildings)entity.lifecycle=building::BuildingLifecycleState::Demolished;
        for(auto& parcel:demolished.parcels)parcel.development_state=building::ParcelDevelopmentState::Demolished;
        restore(demolished);submit(3);auto empty=drain(worker);
        require(empty&&empty->tiles.empty()&&empty->removed_tiles.size()==3,"demolition left old lots");
        require(cached_tile.expired(),"demolished lot geometry remained pinned by publication metadata");
        require(geometry(*first)==expected,"later changes mutated retained immutable lots");
        // A detached house has an off-centre authored step. Check the actual
        // access surface, independently of the reference context above: a
        // centre-of-building fallback leads straight into the living-room wall.
        auto entrance_state=initial;
        auto& entrance_parcel=entrance_state.parcels[0];
        entrance_parcel.footprint={120,10,10,14,.37};
        auto& entrance_binding=*std::find_if(entrance_state.asset_bindings.begin(),
            entrance_state.asset_bindings.end(),[&](const auto& value){return value.building_id==ids[0];});
        // The offset-door/0.85-scale fixture describes original Maple Detached,
        // not the current fixed1:1 complete kawara site. Preserve every endpoint
        // and .098m procedural paving assertion against its saved revision1.
        const assets::AssetRevision detached_revision{catalog.assets()[0].revision.id,1U};
        const auto* archived_detached=catalog.resolve(detached_revision);
        require(archived_detached!=nullptr,"legacy detached entrance revision1 unavailable");
        const assets::PublishedBuildingAsset detached{detached_revision,*archived_detached};
        const auto step=std::find_if(detached.document.objects.begin(),detached.document.objects.end(),
            [](const auto& object){return object.name=="Entrance step";});
        require(step!=detached.document.objects.end(),"detached entrance fixture missing");
        entrance_binding.revision=detached.revision;entrance_binding.scale=.85F;
        entrance_binding.offset_x=.35F;entrance_binding.offset_z=.15F;
        const auto expected_x=step->position[0]*entrance_binding.scale+entrance_binding.offset_x;
        const auto expected_start=(step->position[2]+step->dimensions[2]*.5F)*
            entrance_binding.scale+entrance_binding.offset_z-.05F;
        restore(entrance_state);
        graphics::parcel_ground::Plan entrance_plan;entrance_plan.prepare(system.parcels());
        const auto entrance_geometry=graphics::build_parcel_dressing_tile(system,catalog,terrain,
            entrance_plan,ids,{}, {}, {0,0});
        double minimum_x=1e9,maximum_x=-1e9,minimum_z=1e9;
        std::size_t access_vertices=0;
        for(const auto& vertex:entrance_geometry.mesh.vertices) {
            if(!(vertex.asset_material&graphics::parcel_life_ground_material_marker) ||
                std::abs(vertex.position[1]-.098F)>.0001F)continue;
            const double dx=vertex.position[0]-120.,dz=vertex.position[2]-10.;
            const double x=dx*std::cos(.37)+dz*std::sin(.37);
            const double z=-dx*std::sin(.37)+dz*std::cos(.37);
            minimum_x=std::min(minimum_x,x);maximum_x=std::max(maximum_x,x);
            minimum_z=std::min(minimum_z,z);++access_vertices;
        }
        require(access_vertices>=4,"detached entrance access paving missing");
        require(std::abs((minimum_x+maximum_x)*.5-expected_x)<.001,
            "detached entrance path ends at the wall instead of the authored door");
        require(std::abs(minimum_z-expected_start)<.001,
            "detached entrance path does not meet the authored doorstep");
        std::cout<<"parcel dressing legacy parity, locality, lifecycle, fallback and async tests passed\n";
        return 0;
    }catch(const std::exception& exception){std::cerr<<exception.what()<<'\n';return 1;}
}
