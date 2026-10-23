#include "engine/assets/piloti_house.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/persistence/building_save.h"
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace metroplex;
static void check(bool ok,const std::string& msg){if(!ok)throw std::runtime_error(msg);}
using Box=std::array<double,6>;
static bool overlap(Box a,Box b) {
    return a[0]<b[3]-1e-5 && a[3]>b[0]+1e-5 && a[1]<b[4]-1e-5 &&
        a[4]>b[1]+1e-5 && a[2]<b[5]-1e-5 && a[5]>b[2]+1e-5;
}
// Clip every production triangle to a walking rectangle, then inspect its
// complete vertical range. This checks whole tread/landing areas, including
// sloped undersides, rather than a few point rays that can miss a low beam.
static double headroom(const graphics::RoadRenderMesh& mesh,Box walking) {
    using P=std::array<double,3>;
    double clearance=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        std::vector<P> polygon;
        for(unsigned j=0;j<3;++j) {
            const auto& p=mesh.vertices[mesh.indices[i+j]].position;
            polygon.push_back({p[0],p[1],p[2]});
        }
        for(unsigned axis:{0U,2U})for(bool upper:{false,true}) {
            const double edge=walking[axis+(upper?3:0)];
            std::vector<P> clipped;
            for(std::size_t j=0;j<polygon.size();++j) {
                const auto& a=polygon[j];const auto& b=polygon[(j+1)%polygon.size()];
                const double da=(upper?-1.:1.)*(a[axis]-edge);
                const double db=(upper?-1.:1.)*(b[axis]-edge);
                if(da>=0)clipped.push_back(a);
                if((da<0)!=(db<0)) {
                    const double t=da/(da-db);
                    clipped.push_back({a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])});
                }
            }
            polygon=std::move(clipped);
        }
        if(polygon.empty())continue;
        double lo=1e20,hi=-1e20;
        for(const auto& p:polygon){lo=std::min(lo,p[1]);hi=std::max(hi,p[1]);}
        if(hi<=walking[1]+.015)continue; // supporting surface / float tolerance
        clearance=std::min(clearance,std::max(lo,walking[1])-walking[1]);
    }
    return clearance;
}
static double inspect_stair_headroom(const graphics::RoadRenderMesh& mesh) {
    double minimum=1e20;unsigned regions=0;
    const auto sweep=[&](double x0,double x1,double z0,double z1,double floor) {
        const double value=headroom(mesh,{x0,floor,z0,x1,floor+2.,z1});
        check(value>=2.0,"stair swept headroom below 2m at floor="+std::to_string(floor)+
            " x="+std::to_string(x0)+" z="+std::to_string(z0)+" clearance="+std::to_string(value));
        minimum=std::min(minimum,value);++regions;
    };
    for(const auto flight:std::array<std::array<double,2>,2>{{{.13,3.17},{3.30,3.04}}}) {
        const auto base=flight[0],rise=flight[1],half=rise*.5;
        for(int i=0;i<9;++i) {
            const auto h=double(i+1)*rise/18.;
            const double lower=-1.525+i*.25,upper=.475-i*.25;
            sweep(lower-.12,lower+.12,-2.63,-1.87,base+h);
            sweep(upper-.12,upper+.12,-3.76,-3.00,base+half+h);
        }
        // Turn beyond the inner handrail ends, retaining both tread-to-
        // landing connections at the platform's western edge.
        sweep(.65,1.72,-3.76,-1.87,base+half);
        sweep(.605,.65,-2.63,-1.87,base+half);
        sweep(.605,.65,-3.76,-3.00,base+half);
    }
    // Entry, floor openings, and the west landing joining successive U flights.
    for(double floor:{.13,3.30,6.34}) {
        sweep(-2.37,-1.72,-3.76,-1.80,floor);
        sweep(-1.72,-1.655,-2.63,-1.87,floor);
        sweep(-1.72,-1.655,-3.76,-3.00,floor);
    }
    std::cout<<"stair swept regions="<<regions<<" minimum headroom="<<minimum<<" m\n";
    return minimum;
}
static void inspect(const graphics::RoadRenderMesh& mesh,bool routes=true) {
    check(!mesh.vertices.empty() && mesh.indices.size()%3==0,"drawable triangles");
    for(const auto& v:mesh.vertices) {
        for(float a:v.position)check(std::isfinite(a),"finite geometry");
        check(std::abs(v.position[0])<=3.1001 && std::abs(v.position[2])<=5.2001,"whole authored lot stays in parcel");
        check(v.position[1]>=-.40 && v.position[1]<=9.511,"height bound");
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        Box b{1e20,1e20,1e20,-1e20,-1e20,-1e20};
        for(unsigned j=0;j<3;++j) {
            check(mesh.indices[i+j]<mesh.vertices.size(),"valid index");
            const auto& v=mesh.vertices[mesh.indices[i+j]];
            for(unsigned k=0;k<3;++k){b[k]=std::min(b[k],double(v.position[k]));b[k+3]=std::max(b[k+3],double(v.position[k]));}
        }
        if(routes) {
            check(!overlap(b,{-.98,.16,-1.50,2.30,2.68,5.18}),"garage/drive route obstructed");
            check(!overlap(b,{-2.37,.16,-1.50,-1.39,2.20,5.18}),"pedestrian route obstructed");
            check(!overlap(b,{-1.55,6.39,2.72,1.55,8.30,3.92}),"upper loggia standing zone obstructed");
            check(!overlap(b,{-1.425,1.13,-5.19,-.775,1.605,-4.85}),
                "condenser grille outward visibility blocked by raised boundary");
            check(!overlap(b,{-.40,1.355,-5.19,-.10,1.805,-4.425}),
                "raised condenser must not mask existing meter access");
            check(!overlap(b,{1.11,1.11,-5.19,1.61,1.93,-4.535}),
                "heater front visibility blocked by raised boundary");
        }
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& c=mesh.vertices[mesh.indices[i+1]].position;
        const auto& d=mesh.vertices[mesh.indices[i+2]].position;
        double u[3],v[3];for(unsigned k=0;k<3;++k){u[k]=c[k]-a[k];v[k]=d[k]-a[k];}
        const double nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2],nz=u[0]*v[1]-u[1]*v[0];
        check(nx*nx+ny*ny+nz*nz>1e-16,"nondegenerate triangles");
    }
}
static void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float x:v.position)out<<x<<' ';
        for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"mesh export");
}
int main(int argc,char** argv)try {
    check(argc==2 || argc==3,"usage: piloti_house_review assets [output]");
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    check(catalog.size()==94,"append-only catalogue count");
    const auto& house=catalog.assets()[81];
    check(house.revision.id==assets::piloti_house::id() && assets::piloti_house::owns_lot(house.document),"new independent ID");
    check(catalog.assets()[44].document.name=="Two Tone Townhouse","house44 preserved");
    std::string error;check(assets::validate(house.document,&error),error);
    std::vector<std::byte> encoded;assets::AssetDocument decoded;assets::AssetRevision revision;
    check(assets::encode_runtime(house.document,house.revision,encoded,&error),error);
    check(assets::decode_runtime(encoded,decoded,revision,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(house.document),"editable runtime round trip");
    const auto spec=*building::direct_building_spec(house);
    check(spec.completed_piloti && !spec.completed_townhouse && spec.width==6.2 && spec.depth==10.4 && spec.floors==2,"compact residential defaults");
    bool selectable=false;
    for(std::uint64_t seed=0;seed<1024;++seed) {
        const auto pick=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,6.2F,10.4F,seed);
        selectable|=pick && pick->revision.id==house.revision.id && pick->scale==1;
        const auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,5.9F,10.4F,seed);
        check(!small || small->revision.id!=house.revision.id,"small lots cannot shrink clearances");
    }
    check(selectable,"natural selection can reach piloti");
    const auto& objects=house.document.objects;
    unsigned side_caps=0,rear_caps=0,bracket_arms=0;
    float grille_bottom=0,rear_wall_top=0;
    for(const auto& o:objects) {
        const float top=o.position[1]+o.dimensions[1]*.5F;
        if(o.name=="Domestic piloti boundary cap") {
            const float expected=o.position[2]>2.3F?.63F:o.position[2]>1.2F?.805F:.98F;
            check(std::abs(top-expected)<1e-5F,"road-to-rear stepped cap heights");
            check(std::abs(o.position[0])==3.01F && o.dimensions[0]==.17F,"boundary remains at original lateral position");
            ++side_caps;
        }
        if(o.name=="Piloti stepped concrete boundary")
            check(std::abs(o.position[1]-o.dimensions[1]*.5F-.08F)<1e-5F,"stepped boundary rests on site slab");
        if(o.name=="Domestic piloti rear boundary cap") {
            rear_wall_top=top;++rear_caps;
            check(std::abs(top-.98F)<1e-5F,"rear boundary 0.90m above finished slab");
        }
        if(o.name=="Domestic piloti condenser grille")grille_bottom=o.position[1]-o.dimensions[1]*.5F;
        if(o.name=="Domestic piloti condenser bracket arm") {
            check(std::abs(top-1.065F)<1e-5F,"wall brackets support raised condenser base");++bracket_arms;
        }
        if(o.name=="Domestic piloti water heater" || o.name=="Domestic piloti meter cabinet")
            check(o.position[1]-o.dimensions[1]*.5F>.98F,"existing utility housings stay visible above rear boundary");
    }
    check(side_caps==6 && rear_caps==1 && bracket_arms==2,"complete stepped boundaries and condenser mounts");
    check(std::abs(grille_bottom-rear_wall_top-.155F)<1e-5F,"condenser grille clears raised wall by 155mm");
    std::cout<<"boundary heights above slab: entrance=0.55 transition=0.725 rear=0.90 m; grille clearance=0.155 m\n";
    std::vector<Box> floor_slabs;
    for(const auto& o:objects)if(o.name=="Piloti residential floor front" ||
        o.name=="Piloti stair floor east strip" || o.name=="Piloti stair floor west strip" ||
        o.name=="Piloti stair rear landing" || o.name=="Piloti stair turning landing" ||
        o.name=="Piloti stair landing edge beam") {
        Box bounds{};
        for(unsigned k=0;k<3;++k) {
            bounds[k]=o.position[k]-o.dimensions[k]*.5;
            bounds[k+3]=o.position[k]+o.dimensions[k]*.5;
        }
        for(const auto& slab:floor_slabs)check(!overlap(bounds,slab),"floor slab corner overlap causes coplanar seams");
        floor_slabs.push_back(bounds);
    }
    float track_front=0,rail_back=10,glass_front=0,shutter_top=0;
    for(const auto& o:objects)if(o.position[1]>6) {
        if(o.name=="Piloti sliding door bottom track")track_front=o.position[2]+o.dimensions[2]*.5F;
        if(o.name=="Piloti upper balustrade post")rail_back=std::min(rail_back,o.position[2]-o.dimensions[2]*.5F);
        if(o.name=="Piloti living glass leaf")glass_front=std::max(glass_front,o.position[2]+o.dimensions[2]*.5F);
        if(o.name=="Piloti sliding door shutter box")shutter_top=o.position[1]+o.dimensions[1]*.5F;
    }
    check(rail_back-track_front>1.70F && 8.955F-shutter_top>.35F,"deep loggia with dark headspace");
    const auto laundry=std::find_if(graphics::piloti_lot::layout.begin(),graphics::piloti_lot::layout.end(),
        [](const auto& item){return item.kind==graphics::residential_props::Kind::Laundry;});
    check(laundry!=graphics::piloti_lot::layout.end(),"upper laundry arms present");
    const auto laundry_bounds=graphics::residential_props::bounds(laundry->kind);
    check(laundry->origin[2]+laundry_bounds.lo[2]>glass_front+.15 &&
        laundry->origin[2]+laundry_bounds.hi[2]<rail_back &&
        laundry->origin[1]+laundry_bounds.hi[1]<8.955,"laundry arms in front of glazing under soffit");
    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,detail,&error,limits),error);
    inspect(full);inspect(compact);inspect(detail);
    check(inspect_stair_headroom(full)>2.7,"continuous stair headroom margin");
    auto blocked=house.document;
    for(auto& o:blocked.objects)if(o.name=="Piloti rear stair lower tread" && o.position[1]>3.3F) {
        const float top=o.position[1]+o.dimensions[1]*.5F;
        o.dimensions[1]=top-3.30F;o.position[1]=3.30F+o.dimensions[1]*.5F;
    }
    graphics::RoadRenderMesh blocked_mesh;
    check(graphics::build_asset_preview_mesh(argv[1],blocked,blocked_mesh,&error),error);
    check(headroom(blocked_mesh,{.355,1.715,-2.63,.595,3.715,-1.87})<1.60,
        "headroom regression detects former solid upper treads");
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"compact/detail complementary topology");
    check(full.vertices.size()<20000 && compact.vertices.size()<10000,"explicit body budget");
    std::cout<<"body near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<" vertices\n";
    if(argc==3){
        std::filesystem::create_directories(argv[2]);
        check(assets::save_document(std::filesystem::path(argv[2])/"charcoal-piloti-house.massetproj",house.document,&error),error);
        auto cutaway=house.document;
        std::erase_if(cutaway.objects,[](const auto& o){
            return (o.name.find("stair")==std::string::npos || o.name=="Piloti stair hall garage partition") &&
                o.name!="Piloti garage and pedestrian floor";
        });
        graphics::RoadRenderMesh stair_mesh;
        check(graphics::build_asset_preview_mesh(argv[1],cutaway,stair_mesh,&error),error);
        export_mesh(stair_mesh,std::filesystem::path(argv[2])/"piloti-stair-cutaway.mesh");
    }
    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint parcel{0,0,spec.width,spec.depth,rotation};
        int charges=0;
        const auto commit=[&] {return building::commit_direct_building(world,catalog,building::direct_building_key(house.revision),
            parcel,0,1,1,1,spec.base_cost,1000,1,[]{return true;},[&](double){++charges;return true;});};
        const auto ref=commit();check(ref.id && charges==1 && world.validate_invariants(),"compact direct placement");
        check(!commit().id && charges==1,"overlap rejected without charge");
        const auto entity=*world.find(ref);const auto lot=*world.find(entity.parcel);
        const auto binding=*world.asset_binding(ref.id);
        check(binding.scale==1 && binding.offset_x==0 && binding.offset_z==0 && entity.variation_seed==81,"real-size saved binding");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState restored;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,restored),"save encode/decode");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(restored) && loaded.validate_invariants(),"compact save restore");
        auto forged=restored;forged.asset_bindings.front().player_placed=false;forged.metrics.state_hash=0;
        check(!loaded.restore_persistent_state(forged),"compact exception requires paid binding");
        check(loaded.demolish(ref) && loaded.restore_persistent_state(loaded.capture_persistent_state()),"demolition remnant reload");
        graphics::ParcelLifeDressingContext ctx;ctx.piloti_frontage=true;ctx.building_occupancy=parcel;
        ctx.piloti_house_height=0.F;ctx.sample_ground_height=[](double,double){return 0.F;};
        ctx.ground_boundary=graphics::parcel_ground::corners(parcel);
        for(float density:{1.F,.5F})for(std::uint64_t seed=0;seed<12;++seed) {
            ctx.detail_density=density;graphics::RoadRenderMesh a,b;
            auto household=entity;household.variation_seed=seed;
            const auto stats=graphics::append_parcel_life_dressing(a,lot,household,seed,{},0,ctx);
            const auto repeat=graphics::append_parcel_life_dressing(b,lot,household,seed,{},0,ctx);
            check(stats.props>0 && a.indices==b.indices && a.vertices.size()==b.vertices.size() && stats.props==repeat.props,"deterministic shared props");
            check(a.vertices.size()<6000 && a.indices.size()<30000,"explicit household budget");
            graphics::transform_asset_preview_mesh(a,0,0,0,-rotation);inspect(a);
        }
        ctx.detail_density=1;
        graphics::RoadRenderMesh none;ctx.surface_only=true;
        check(graphics::append_parcel_life_dressing(none,lot,entity,81,{},0,ctx).props==0 && none.vertices.empty(),"far household suppression");ctx.surface_only=false;
        ctx.piloti_house_height.reset();check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"missing host support rejected");ctx.piloti_house_height=0.F;
        ctx.sample_ground_height=[](double x,double){return float(x*.05);};check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"sloping property rejects rigid props");
        ctx.sample_ground_height=[](double,double){return 0.F;};
        ctx.ground_boundary={{-1,-1},{1,-1},{1,1},{-1,1}};check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"clipped property rejected");
        ctx.ground_boundary=graphics::parcel_ground::corners(parcel);
        graphics::ParcelLifeDressingBudget zero;zero.max_vertices=0;
        check(graphics::append_parcel_life_dressing(none,lot,entity,81,zero,0,ctx).props==0 && none.vertices.empty(),"atomic budget rejection");
        if(rotation==0) {
            graphics::ParcelLifeDressingCache cache;cache.begin_update();
            const auto& first=cache.get(lot,entity,81,{},0,ctx,1);
            check(!first.mesh.vertices.empty(),"cached piloti props");
            const float first_y=first.mesh.vertices.front().position[1];
            (void)cache.get(lot,entity,81,{},0,ctx,1);
            check(cache.reused()==1,"unchanged piloti cache reused");
            auto raised=ctx;raised.piloti_house_height=2.F;
            raised.sample_ground_height=[](double,double){return 2.F;};
            const auto& higher=cache.get(lot,entity,81,{},0,raised,1);
            check(cache.rebuilt()==2 && std::abs(higher.mesh.vertices.front().position[1]-first_y-2)<1e-5,
                "host height invalidates piloti cache independently of ground_y");
            terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
            terrain::TerrainHeightfield terrain(config);
            graphics::parcel_ground::Plan plan;plan.prepare(world.parcels());
            const std::array ids{ref.id};
            const auto tile=graphics::build_parcel_dressing_tile(world,catalog,terrain,plan,ids,{}, {},{0,0});
            graphics::RoadRenderMesh direct;
            auto production_ctx=ctx;
            production_ctx.building_occupancy=building::fitted_building_occupancy_footprint(lot.footprint,
                house.document.growable.footprint_width,house.document.growable.footprint_depth,1,0,0);
            const auto& f=*production_ctx.building_occupancy;
            production_ctx.piloti_house_height=graphics::sample_building_grounding(&terrain,
                f.center_x,f.center_z,f.rotation,f.width,f.depth).placement_height;
            (void)graphics::append_parcel_life_dressing(direct,lot,entity,81,{},0,production_ctx);
            check(tile.mesh.indices==direct.indices && tile.mesh.vertices.size()==direct.vertices.size(),
                "production worker context uses piloti planner");
            for(std::size_t i=0;i<direct.vertices.size();++i) {
                check(std::equal(std::begin(direct.vertices[i].position),std::end(direct.vertices[i].position),
                    std::begin(tile.mesh.vertices[i].position)),"worker/synchronous placement parity");
            }
        }
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,argv[1],nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && metrics.skipped_limits==0,"actual production placement");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect(placed);
            if(layer==graphics::GrowableMeshLayer::FarBase)
                check(placed.vertices.size()<=compact.vertices.size()+8,"Far retains certified compact silhouette plus foundation");
            const bool near=layer==graphics::GrowableMeshLayer::Combined;
            if(near) {
                placed.structural_values.resize(placed.vertices.size(),0);
                auto local_ctx=ctx;local_ctx.building_occupancy=building::ParcelFootprint{0,0,6.2,10.4,0};
                auto local_lot=lot;local_lot.footprint=*local_ctx.building_occupancy;
                local_ctx.ground_boundary=graphics::parcel_ground::corners(local_lot.footprint);
                graphics::piloti_lot::append(placed,local_lot,local_ctx,0,81);inspect(placed);
            }
            if(rotation==0) {
                const std::string name=near?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
                std::cout<<"production "<<name<<" vertices="<<placed.vertices.size()<<" triangles="<<placed.indices.size()/3<<'\n';
                if(argc==3) {
                    export_mesh(placed,std::filesystem::path(argv[2])/("piloti-"+name+".mesh"));
                    if(near) {
                        // Existing production tall van, review scale evidence
                        // only. No runtime parking or curb access is invented.
                        auto van=graphics::build_parked_road_vehicle_visual(4,.65,1.1,.13,std::numbers::pi*.5);
                        for(const auto& v:van.vertices)check(v.position[0]>=-.98 && v.position[0]<=2.30 && v.position[1]<=2.68 && v.position[2]>=-1.50 && v.position[2]<=4.05,"actual tall van fits reserved clear bay");
                        const auto base=static_cast<std::uint32_t>(placed.vertices.size());
                        placed.vertices.insert(placed.vertices.end(),van.vertices.begin(),van.vertices.end());
                        for(auto i:van.indices)placed.indices.push_back(base+i);
                        export_mesh(placed,std::filesystem::path(argv[2])/"piloti-with-van.mesh");
                    }
                }
            }
        }
        if(rotation==0) {
            // The finished Far appearance may already be cached. It must never
            // replace lifecycle-owned construction geometry at any later tick.
            auto building_state=restored;
            building_state.buildings.front().lifecycle=building::BuildingLifecycleState::UnderConstruction;
            building_state.buildings.front().construction_started_tick=1;
            building_state.buildings.front().construction_duration=160;
            building_state.parcels.front().development_state=building::ParcelDevelopmentState::UnderConstruction;
            building_state.metrics.state_hash=0;
            building::ParcelBuildingSystem site(1);site.set_growable_asset_catalog(&catalog);
            check(site.restore_persistent_state(building_state),"construction review fixture restore");
            double previous_height=0;
            for(std::uint64_t tick:{1,81}) {
                graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
                check(graphics::build_growable_building_mesh(site,catalog,argv[1],nullptr,tick,mesh,
                    &metrics,&error,{},graphics::GrowableMeshLayer::FarBase),error);
                double height=0;for(const auto& v:mesh.vertices)height=std::max(height,double(v.position[1]));
                check(metrics.construction_proxies==1 && !mesh.vertices.empty(),"Far keeps construction proxy");
                check(height>(tick==1?1.:previous_height+1.) && height<(tick==1?2.:7.),
                    "Far staged construction height, not complete piloti silhouette");
                previous_height=height;
            }
        }
    }
    std::cout<<"PASS: catalogue, editable roundtrip, real-size selection, routes/clearance, bounds, compact save, rotations, support/clipping, shared props, LOD and budgets\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
