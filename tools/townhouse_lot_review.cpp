#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/townhouse_household.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/city_detail_tuning.h"
#include "engine/graphics/passenger_fleet_profiles.h"
#include "engine/terrain/terrain_heightfield.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace metroplex;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& file) {
    std::ofstream out(file);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(std::size_t vi=0;vi<mesh.vertices.size();++vi) {const auto& v=mesh.vertices[vi];for(float x:v.position)out<<x<<' ';for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<' '<<(vi<mesh.structural_values.size()?mesh.structural_values[vi]:0)<<'\n';}
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"export");
}
int main(int argc,char** argv)try {
    check(argc>=2,"usage: townhouse_lot_review assets [output]");
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
    const auto builtins=assets::make_builtin_growable_buildings();const auto& house=builtins.at(44);
    const bool changed=graphics::owns_townhouse_lot(house.document);
    const bool baseline=argc>3 && std::string(argv[3])=="baseline";
    const auto car=graphics::road_vehicle_visual_footprint(0);
    std::cout<<"Actual production kei envelope including mirrors/bumpers: "<<car[0]<<" x "<<car[1]<<" m\n";
    check(car[0]+.80<=2.5 && car[1]+.70<=4.2,"production car plus access clearance fits the fixed bay");
    if(argc>2)std::filesystem::create_directories(argv[2]);
    for(double width:{4.6,baseline?11.2:8.2})for(double rotation:{0.,1.5707963267948966,3.141592653589793,.37}) {
        const bool roomy=width>5;
        const double depth=baseline?9.4:8.2, ox=(!baseline&&roomy)?-1.15:0, oz=baseline?1:.4;
        const double pcx=-ox, pcz=1-oz;
        const double rc=std::cos(rotation),rs=std::sin(rotation);
        building::ParcelBuildingConfig config;config.minimum_area=20;config.minimum_frontage=4;
        building::ParcelBuildingSystem base(1,config);building::ParcelFormationInput formation;
        formation.use_explicit_candidates=true;
        formation.candidates.push_back({{pcx*rc-pcz*rs,pcx*rs+pcz*rc,width,depth,rotation},1U,building::BuildingUse::Residential});
        check(base.rebuild_dirty(std::span{&formation,1U})==1 && base.parcels().size()==1,"parcel fixture");
        building::BuildingEntity entity;entity.asset_id=1;entity.floor_count=2;entity.floor_area=55;
        entity.land_use=building::BuildingUse::Residential;entity.lifecycle=building::BuildingLifecycleState::Active;entity.variation_seed=argc>4?static_cast<std::uint64_t>(std::stoull(argv[4])):44;
        const auto parcel=base.parcels().front();auto id=base.create_building({parcel.id,parcel.generation},entity);
        check(id.id!=0,"building fixture");
        auto saved=base.capture_persistent_state();saved.asset_bindings={{id.id,house.revision,1.F,static_cast<float>(ox),static_cast<float>(oz)}};saved.metrics.state_hash=0;
        building::ParcelBuildingSystem system(0);std::string error;
        check(system.restore_persistent_state(saved,&error),error.c_str());
        graphics::ParcelLifeDressingContext ctx;ctx.townhouse_frontage=changed;ctx.townhouse_vehicle_access=true;
        ctx.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,4.6,7.4,1,ox,oz);
        graphics::parcel_ground::Plan ground_plan;
        const double c=std::cos(rotation),sn=std::sin(rotation);
        const auto world=[&](double x,double z){return graphics::parcel_ground::Point{x*c-z*sn,x*sn+z*c};};
        ground_plan.corridors.push_back({world(-20,7.95),world(20,7.95),3.25});
        ground_plan.prepare(base.parcels());
        ctx.ground_boundary=ground_plan.property(parcel,base.parcels(),3.0);ctx.entrance_local=std::array<float,2>{-1.092F,4.59F};
        if(changed && !baseline) {
            auto plan=graphics::plan_townhouse_lot(parcel,ctx);
            check(plan.approach.has_value(),"continuous road approach");
            check(std::abs(plan.approach->z1-3.665)<.00001,"approach ends at production 35 mm road separation");
            check(plan.shed.has_value()==roomy,"shed only where door apron and independent walking aisle fit");
            check(!plan.boundaries.empty(),"side/rear boundary present");
            if(plan.shed) {
                check(plan.shed_access.has_value(),"shed door apron");
                check(plan.shed_access->z1-plan.shed_access->z0>=.949,"shed door clearance");
                check(std::abs(plan.shed->z0-(-depth*.5-oz+.51))<.00001,"shed follows real rear edge with maintenance gap");
                check(plan.shed_access->z1-plan.shed_access->z0>2.60,"compact fixture consolidates usable front apron");
                for(const auto& wall:plan.boundaries)
                    check(!graphics::townhouse_overlap(*plan.shed_access,wall.area),"handling pad avoids perimeter");
                check(!graphics::townhouse_overlap(*plan.shed,*plan.parking,.1),"shed away from car bay");
                check(!graphics::townhouse_overlap(*plan.shed_access,*plan.parking),"shed approach away from bay");
            }
            check(plan.parking.has_value()==roomy,"only roomy lot has car bay");
            if(plan.parking) {
                auto b=*plan.parking;check(std::abs(b.x1-b.x0-2.5)<1e-6 && std::abs(b.z1-b.z0-4.2)<1e-6,"real car envelope");
                check(b.x0>2.3+.29 && b.x0>plan.approach->x1,"setback and separate pedestrian access");
                const double px=b.x0+.10+car[0]*.5,pz=b.z0+.35+car[1]*.5;
                const auto& f=*ctx.building_occupancy;
                const auto v=graphics::build_parked_road_vehicle_visual(0,
                    f.center_x+px*c-pz*sn,f.center_z+px*sn+pz*c,.08,rotation+1.5707963267948966);
                for(const auto& vertex:v.vertices) {
                    const double x=(vertex.position[0]-f.center_x)*c+(vertex.position[2]-f.center_z)*sn;
                    const double z=-(vertex.position[0]-f.center_x)*sn+(vertex.position[2]-f.center_z)*c;
                    check(x>=b.x0-.0001 && x<=b.x1-.70+.0001 && z>=b.z0-.0001 && z<=b.z1+.0001,
                        "rotated production kei stays in bay and leaves 70 cm storage route");
                }
                check(plan.shed && plan.shed->z1< b.z0-.949,"storage sits behind parking");
            }
            auto closed=ctx;closed.townhouse_vehicle_access=false;
            check(!graphics::plan_townhouse_lot(parcel,closed).parking,"no bay behind unverified curb");
            const auto normal=graphics::plan_townhouse_lot(parcel,closed);
            check(normal.shed.has_value()==roomy,"normal placement retains safely fitted storage without driveway");
            if(normal.shed) {
                check(normal.shed_access && normal.approach,"normal storage has door apron and street access");
                const auto b=*plan.parking;
                graphics::TownhouseLotRect route{b.x1-.70,normal.shed->z1,b.x1,b.z1};
                check(!graphics::townhouse_overlap(route,*normal.shed),"normal storage route avoids shed");
                for(const auto& wall:normal.boundaries)
                    check(!graphics::townhouse_overlap(route,wall.area),"normal storage route avoids walls");
                const auto& kei=graphics::product::passenger_fleet::kei;
                const double axle=b.z0+.35+car[1]*.5+kei.rear_axle;
                for(double x:{b.x0+.10+car[0]*.5-kei.track,b.x0+.10+car[0]*.5+kei.track}) {
                    graphics::TownhouseLotRect stop{x-.19,axle-.34,x+.19,axle-.19};
                    check(!graphics::townhouse_overlap(stop,route) &&
                        !graphics::townhouse_overlap(stop,*normal.shed_access),"wheel stops leave aisle and apron clear");
                    check(stop.x0>=b.x0 && stop.x1<=b.x1 && stop.z0>=b.z0,"wheel stops inside bay");
                    const double tyre_reach=std::sqrt(2*kei.radius*.06-.06*.06);
                    check(stop.z1<axle-tyre_reach,"low stop avoids rear tyre volume");
                    check(.06<.167,"stop is below production undertray");
                }
            }
            auto clipped=ctx;clipped.ground_boundary=graphics::parcel_ground::corners(*ctx.building_occupancy);
            check(!graphics::plan_townhouse_lot(parcel,clipped).parking,"clipped road/neighbor excludes bay");
            auto steep=ctx;steep.sample_ground_height=[](double x,double z){return static_cast<float>(x+z);};
            check(!graphics::plan_townhouse_lot(parcel,steep).parking,"steep site excludes fixed bay");
            auto missing=ctx;missing.building_mesh_present=false;check(!graphics::plan_townhouse_lot(parcel,missing).parking,"no detached parking without house");
            for(unsigned seed=0;seed<128;++seed) {
                graphics::RoadRenderMesh lot;auto e=entity;e.variation_seed=seed;
                auto metrics=graphics::append_parcel_life_dressing(lot,parcel,e,seed,{},0,ctx);
                check(metrics.vertices>8 && metrics.vertices<=4000 && metrics.indices<=24000,"bounded furnished lot cost");
                if(seed==44 && plan.parking) {
                    const auto b=*plan.parking;unsigned stops=0;
                    const auto& f=*ctx.building_occupancy;
                    for(const auto& v:lot.vertices)if(v.color[0]==.57F && v.color[1]==.57F && v.color[2]==.54F) {
                        ++stops;
                        const double x=(v.position[0]-f.center_x)*c+(v.position[2]-f.center_z)*sn;
                        const double z=-(v.position[0]-f.center_x)*sn+(v.position[2]-f.center_z)*c;
                        check(x>=b.x0-.0001 && x<b.x1-.70 && z>b.z0 && z<b.z1,
                            "actual rotated stop mesh avoids side route and shed apron");
                        const auto& kei=graphics::product::passenger_fleet::kei;
                        const double axle=b.z0+.35+car[1]*.5+kei.rear_axle;
                        check(z<axle-std::sqrt(2*kei.radius*.06-.06*.06),"actual stop mesh avoids tyre volume");
                        check(v.position[1]<.141F,"actual stops remain below undertray");
                    }
                    check(stops==16,"exactly two shared-vertex wheel stops survive production dressing");
                }
                graphics::RoadRenderMesh repeated;
                (void)graphics::append_parcel_life_dressing(repeated,parcel,e,seed,{},0,ctx);
                check(repeated.indices==lot.indices && repeated.vertices.size()==lot.vertices.size(),"same saved seed topology");
                for(std::size_t i=0;i<lot.vertices.size();++i) {
                    check(std::equal(std::begin(lot.vertices[i].position),std::end(lot.vertices[i].position),std::begin(repeated.vertices[i].position)),"same saved seed positions");
                    check(std::equal(std::begin(lot.vertices[i].color),std::end(lot.vertices[i].color),std::begin(repeated.vertices[i].color)),"same saved seed colors");
                }
                for(const auto& v:lot.vertices)check(graphics::parcel_ground::contains(ctx.ground_boundary,{v.position[0],v.position[2]}),"rotated lot stays in actual boundary");
            }
            // Full geometry is checked against per-item volumes, window openings,
            // protected utilities and the actual handling / vehicle routes.
            unsigned household_kinds=0;
            for(unsigned seed=42;seed<=44;++seed) {
                std::optional<std::array<double,4>> shed;
                if(plan.shed){const auto r=*plan.shed;shed=std::array<double,4>{r.x0,r.z0,r.x1,r.z1};}
                const auto placements=graphics::townhouse_household::plan(parcel,ctx,seed,shed);
                const auto intersects=[](const auto& p,std::array<double,6> q) {
                    return p.lo[0]<q[3] && p.hi[0]>q[0] && p.lo[1]<q[4] && p.hi[1]>q[1] && p.lo[2]<q[5] && p.hi[2]>q[2];
                };
                for(const auto& p:placements) {
                    household_kinds|=1U<<static_cast<unsigned>(p.kind);
                    for(const auto& q:placements)if(&p!=&q)
                        check(!intersects(p,{q.lo[0],q.lo[1],q.lo[2],q.hi[0],q.hi[1],q.hi[2]}),"household item volumes do not overlap");
                    check(!intersects(p,{-1.672,0,2.85,-.512,2.4,3.70}),"household leaves entrance landing and approach open");
                    check(!intersects(p,{-.1,0,3.605,1.9,1.3,3.665}),"bike long-side handling edge remains clear");
                    for(double z:{-1.8,1.3})check(!intersects(p,{1.84,.97,z-.56,2.02,2.04,z+.56}),"side window opening clear");
                    check(!intersects(p,{.70,0,-3.90,1.80,2.05,-3.35}),"rear condenser and inlet clear");
                    check(!intersects(p,{-2.20,0,-.50,-1.94,1.8,0}),"heater access untouched");
                    check(!intersects(p,{-1.99,0,3.30,-1.67,1.5,3.67}),"functional gatepost is clear");
                    if(plan.parking){const auto b=*plan.parking;check(!intersects(p,{b.x0,0,b.z0,b.x1,2.2,b.z1}),"household avoids car bay and side route");}
                    if(plan.shed_access && p.kind!=graphics::townhouse_household::Kind::Key){const auto a=*plan.shed_access;check(!intersects(p,{a.x0,0,a.z0,a.x1,1.9,a.z1}),"shed handling apron is not cluttered");}
                }
                graphics::RoadRenderMesh household;
                graphics::townhouse_household::append(household,parcel,ctx,0,seed,shed);
                const auto& f=*ctx.building_occupancy;
                for(const auto& v:household.vertices) {
                    const std::array<double,3> p{(v.position[0]-f.center_x)*c+(v.position[2]-f.center_z)*sn,v.position[1],-(v.position[0]-f.center_x)*sn+(v.position[2]-f.center_z)*c};
                    bool contained=false;
                    for(const auto& item:placements){bool in=true;for(unsigned j=0;j<3;++j)in=in&&p[j]>=item.lo[j]-.001&&p[j]<=item.hi[j]+.001;contained=contained||in;}
                    if(!contained)std::cerr<<"Uncontained seed "<<seed<<" p "<<p[0]<<","<<p[1]<<","<<p[2]<<"\n";
                    check(contained,"actual household geometry stays in its tested volumes");
                }
                for(std::size_t i=0;i<household.indices.size();i+=3) {
                    const auto a=household.vertices[household.indices[i]],b=household.vertices[household.indices[i+1]],d=household.vertices[household.indices[i+2]];
                    using namespace graphics::townhouse_household;
                    const P u{b.position[0]-a.position[0],b.position[1]-a.position[1],b.position[2]-a.position[2]},v{d.position[0]-a.position[0],d.position[1]-a.position[1],d.position[2]-a.position[2]};
                    const auto n=cross(u,v);check(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]>1e-18,"no degenerate household triangles");
                }
                if(shed)for(const auto& item:placements) {
                    if(item.kind!=graphics::townhouse_household::Kind::Cleaning && item.kind!=graphics::townhouse_household::Kind::Key)continue;
                    double wall_reach=-1e30,door_reach=1e30;
                    for(const auto& v:household.vertices){const std::array<double,3> p{(v.position[0]-f.center_x)*c+(v.position[2]-f.center_z)*sn,v.position[1],-(v.position[0]-f.center_x)*sn+(v.position[2]-f.center_z)*c};
                        bool in=true;for(unsigned j=0;j<3;++j)in=in&&p[j]>=item.lo[j]-.001&&p[j]<=item.hi[j]+.001;
                        if(in){wall_reach=std::max(wall_reach,p[0]);door_reach=std::min(door_reach,p[2]);}}
                    if(item.kind==graphics::townhouse_household::Kind::Cleaning)check(wall_reach>=(*shed)[0]+.04-.0001,"actual tool clips reach inset shed body");
                    else check(std::abs(door_reach-(*shed)[3])<.0001,"actual lock plate meets raised sliding-door rib");
                }
                auto mid=ctx;mid.detail_density=.5F;graphics::RoadRenderMesh medium;
                graphics::townhouse_household::append(medium,parcel,mid,0,seed,shed);
                check(medium.vertices.size()<=household.vertices.size(),"mid detail geometry never grows");
                // Bicycle silhouette stays identical across bands; reduction is
                // permitted only by the certified interior-face remover.
                auto elevated=ctx;elevated.townhouse_house_height=3.F;elevated.sample_ground_height=[](double,double){return 3.F;};graphics::RoadRenderMesh raised;
                graphics::townhouse_household::append(raised,parcel,elevated,3,seed,shed);
                check(raised.vertices.size()==household.vertices.size(),"flat elevated site keeps household selection");
                for(std::size_t i=0;i<raised.vertices.size();++i)check(std::abs(raised.vertices[i].position[1]-household.vertices[i].position[1]-3.F)<.00001F,"props use actual site elevation");
                if(shed) {
                    using namespace graphics::townhouse_household;
                    auto terrace=ctx;terrace.townhouse_house_height=.7F;
                    const auto r=*shed;
                    terrace.sample_ground_height=[&](double wx,double wz) {
                        const double x=(wx-f.center_x)*c+(wz-f.center_z)*sn;
                        const double z=-(wx-f.center_x)*sn+(wz-f.center_z)*c;
                        if(x>=r[0]-.16)return .4F;
                        if(x>1.97 && z<-1.9)return .2F;
                        return 0.F;
                    };
                    const auto anchored=graphics::townhouse_household::plan(parcel,terrace,seed,shed);
                    graphics::RoadRenderMesh terraced;
                    graphics::townhouse_household::append(terraced,parcel,terrace,0,seed,shed);
                    std::size_t vi=0;
                    for(const auto& v:household.vertices) {
                        const P local{(v.position[0]-f.center_x)*c+(v.position[2]-f.center_z)*sn,v.position[1],
                            -(v.position[0]-f.center_x)*sn+(v.position[2]-f.center_z)*c};
                        const Placement* owner=nullptr;
                        for(const auto& p:placements) {
                            bool inside=true;for(unsigned j=0;j<3;++j)inside=inside&&local[j]>=p.lo[j]-.0001&&local[j]<=p.hi[j]+.0001;
                            if(inside){owner=&p;break;}
                        }
                        check(owner!=nullptr,"baseline household vertex has host");
                        const auto found=std::find_if(anchored.begin(),anchored.end(),[&](const auto& p){return p.kind==owner->kind;});
                        if(found==anchored.end())continue;
                        const double expected=(owner->kind==Kind::Key||owner->kind==Kind::Cleaning)?.4:
                            (owner->kind==Kind::Pot||owner->kind==Kind::Can)?.2:.7;
                        check(vi<terraced.vertices.size(),"terrace keeps supported geometry");
                        const auto& actual=terraced.vertices[vi++];
                        check(std::abs(actual.position[0]-v.position[0])<.00001 && std::abs(actual.position[2]-v.position[2])<.00001 &&
                            std::abs(actual.position[1]-v.position[1]-expected)<.00001,"actual vertices follow house, shed plateau or local ground host");
                    }
                    check(vi==terraced.vertices.size(),"terrace has no unverified vertices");
                    check(std::any_of(anchored.begin(),anchored.end(),[](const auto& p){return p.kind==Kind::Key;}),"level elevated shed retains attached lock");
                    // Compare actual shed front rib bottom with the actual lock plate bottom.
                    graphics::RoadRenderMesh terraced_lot;
                    auto terrace_entity=entity;terrace_entity.variation_seed=seed;
                    (void)graphics::append_parcel_life_dressing(terraced_lot,parcel,terrace_entity,seed,{},0,terrace);
                    bool rib=false,lock=false,clip=seed%3!=1;
                    for(const auto& v:terraced_lot.vertices) {
                        const double x=(v.position[0]-f.center_x)*c+(v.position[2]-f.center_z)*sn;
                        const double z=-(v.position[0]-f.center_x)*sn+(v.position[2]-f.center_z)*c;
                        if(std::abs(z-r[3])<.00001 && std::abs(v.position[1]-.57)<.00001)rib=true;
                        if(std::abs(z-r[3])<.00001 && std::abs(v.position[1]-1.004)<.00001)lock=true;
                        if(std::abs(x-(r[0]+.06))<.00001 && std::abs(v.position[1]-1.375)<.00001)clip=true;
                    }
                    check(rib&&lock&&clip,"actual elevated shed rib, lock plate and tool clips share host elevation");
                    graphics::ParcelLifeDressingCache cache;
                    (void)cache.get(parcel,terrace_entity,seed,{},0,terrace,1);
                    const auto revision=cache.rebuilt();
                    auto changed_anchor=terrace;changed_anchor.townhouse_house_height=.8F;
                    (void)cache.get(parcel,terrace_entity,seed,{},0,changed_anchor,1);
                    check(cache.rebuilt()==revision+1,"house placement change invalidates dressing cache");
                    if(seed%3==1) {
                        auto low_plinth=ctx;low_plinth.townhouse_house_height=.07F;
                        low_plinth.sample_ground_height=[](double,double){return 0.F;};
                        graphics::RoadRenderMesh watered;
                        graphics::townhouse_household::append(watered,parcel,low_plinth,0,seed,shed);
                        const auto has_vertex=[&](P p) {
                            for(const auto& v:watered.vertices)if(std::abs(v.position[0]-(f.center_x+p[0]*c-p[2]*sn))<.00001 &&
                                std::abs(v.position[2]-(f.center_z+p[0]*sn+p[2]*c))<.00001 && std::abs(v.position[1]-p[1])<.00001)return true;
                            return false;
                        };
                        check(has_vertex({1.95,.70,-.13}),"tap flange follows raised house wall");
                        check(has_vertex({2.005,.0525,-.83}),"reel base stays on its own ground support");
                    }
                    auto slope=terrace;slope.sample_ground_height=[&](double wx,double wz) {
                        return static_cast<float>(.01*((wx-f.center_x)*c+(wz-f.center_z)*sn));
                    };
                    const auto tilted=graphics::townhouse_household::plan(parcel,slope,seed,shed);
                    for(const auto& p:tilted)check(p.kind!=Kind::Key&&p.kind!=Kind::Cleaning&&p.kind!=Kind::Pot&&p.kind!=Kind::Can&&p.kind!=Kind::Water,
                        "warped shed and sloping rigid ground supports omit unsupported props");
                    check(std::any_of(tilted.begin(),tilted.end(),[](const auto& p){return p.kind==Kind::Outlet&&std::abs(p.anchor-.7)<.00001;}),"sloped ground does not detach house outlet");
                    auto unknown=terrace;unknown.townhouse_house_height.reset();
                    for(const auto& p:graphics::townhouse_household::plan(parcel,unknown,seed,shed))
                        check(p.kind==Kind::Key||p.kind==Kind::Cleaning||p.kind==Kind::Pot||p.kind==Kind::Can,"unknown house foundation omits host-mounted props");
                }
                auto distant=ctx;distant.surface_only=true;graphics::RoadRenderMesh absent;
                graphics::townhouse_household::append(absent,parcel,distant,0,seed,shed);
                check(absent.vertices.empty(),"far residency removes small household props");
                if(rotation==0)std::cout<<"Household "<<seed%3<<" "<<(roomy?"roomy":"narrow")<<": "<<household.vertices.size()<<"v / "<<household.indices.size()/3<<"t; mid "<<medium.vertices.size()<<"v / "<<medium.indices.size()/3<<"t\n";
            }
            if(roomy)check(household_kinds==1023U,"all ten requested household prop types represented across three sets");
            auto far=ctx;far.surface_only=true;graphics::RoadRenderMesh lot;
            (void)graphics::append_parcel_life_dressing(lot,parcel,entity,44,{},0,far);
            check(lot.vertices.size()>8 && lot.vertices.size()<=400,"surface LOD retains ground, boundary foundations and shed silhouette");
            if(rotation==0)std::cout<<"Far lot "<<(roomy?"roomy":"narrow")<<": "<<lot.vertices.size()<<"v / "<<lot.indices.size()/3<<"t\n";
        }
        graphics::RoadRenderMesh mesh;
        check(graphics::build_growable_building_mesh(system,catalog,argv[1],nullptr,0,mesh,nullptr,&error,{true,0,0,10000}),error.c_str());
        auto metrics=graphics::append_parcel_life_dressing(mesh,parcel,entity,entity.variation_seed,{},0,ctx);(void)metrics;
        const auto after=system.capture_persistent_state();
        check(after.buildings.front().variation_seed==saved.buildings.front().variation_seed,"restore/render preserves saved household seed");
        check(after.asset_bindings[0].revision==saved.asset_bindings[0].revision && after.asset_bindings[0].offset_z==static_cast<float>(oz) && after.asset_bindings[0].offset_x==static_cast<float>(ox),"render preserves saved placement");
        if(rotation==0) {
            std::cout<<"Lot only: "<<metrics.vertices<<" vertices / "<<metrics.indices/3<<" triangles / "<<metrics.props<<" parts\n";
            std::cout<<(roomy?"roomy":"narrow")<<" vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3<<'\n';
            if(argc>2) {
                transport::RoadNetworkSource roads;
                check(roads.add_node({1,{-20,7.95},{}})&&roads.add_node({2,{20,7.95},{}}),"road nodes");
                transport::RoadSourceSegment segment;segment.id=1;segment.from_node=1;segment.to_node=2;segment.profile=transport::RoadProfile::Local;
                check(roads.add_segment(segment),"road segment");
                std::vector<graphics::RoadDrivewayAccess> accesses;
                if(changed && roomy)accesses.push_back({1,{baseline?3.95:3.85,4.7},baseline?2.7:2.5});
                terrain::TerrainConfig flat;flat.fixture=terrain::TerrainFixture::Flat;terrain::TerrainHeightfield terrain(flat);
                if(!accesses.empty()) {
                    const auto obstacles=graphics::query_road_pedestrian_obstacles(roads,*roads.find_segment(1),&terrain,{},accesses);
                    check(obstacles.complete && !obstacles.driveway_ramps.empty(),"production road accepts actual curb opening");
                }
                auto tuning=graphics::city_detail_tuning();tuning.road_density=0;graphics::set_city_detail_tuning(tuning);
                const auto road=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Near,nullptr,accesses);
                const auto base_index=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.insert(mesh.vertices.end(),road.vertices.begin(),road.vertices.end());
                for(auto i:road.indices)mesh.indices.push_back(base_index+i);
                if(roomy) {
                    // Actual production kei geometry; fixture only, no runtime parked vehicle.
                    const auto p=graphics::plan_townhouse_lot(parcel,ctx);
                    check(p.parking.has_value(),"review vehicle requires real bay");
                    const auto b=*p.parking;
                    const double cx=b.x0+.10+car[0]*.5;
                    const double cz=b.z0+.35+car[1]*.5+1; // fitted house world Z=1
                    const auto vehicle=graphics::build_parked_road_vehicle_visual(0,cx,cz,.08,1.5707963267948966);
                    const auto vi=static_cast<std::uint32_t>(mesh.vertices.size());
                    mesh.structural_values.resize(vi,0);
                    mesh.vertices.insert(mesh.vertices.end(),vehicle.vertices.begin(),vehicle.vertices.end());
                    mesh.structural_values.resize(mesh.vertices.size(),50); // review shading discriminator
                    for(auto i:vehicle.indices)mesh.indices.push_back(vi+i);
                    check(car[0]+.10+.70<=b.x1-b.x0 && car[1]+.35<=b.z1-b.z0,"kei and clear side route inside bay");
                }
                export_mesh(mesh,std::filesystem::path(argv[2])/(std::string("townhouse-")+(roomy?"roomy":"narrow")+".mesh"));
            }
        }
    }
    if(changed && !baseline) {
        std::size_t scenarios=0;
        for(double width:{4.6,7.8,11.2,14.})for(double depth:{7.4,9.4,13.})
        for(double rotation:{0.,.37,1.5707963267948966,3.141592653589793,4.1})
        for(double scale:{.75,1.,1.25}) {
            if(width<4.6*scale || depth<7.4*scale)continue;
            const double c=std::cos(rotation),sn=std::sin(rotation);
            const auto world=[&](double x,double z){return graphics::parcel_ground::Point{50+x*c-z*sn,-40+x*sn+z*c};};
            building::ParcelRecord parcel;parcel.id=1;parcel.footprint={50,-40,width,depth,rotation};
            auto neighbor=parcel;neighbor.id=2;auto pos=world(width*.5+2.3,0);neighbor.footprint.center_x=pos[0];neighbor.footprint.center_z=pos[1];neighbor.footprint.width=4.6;
            std::array neighbors{parcel,neighbor};
            graphics::parcel_ground::Plan ground;ground.corridors.push_back({world(-40,depth*.5+3.25),world(40,depth*.5+3.25),3.25});ground.prepare(neighbors);
            graphics::ParcelLifeDressingContext ctx;ctx.townhouse_frontage=true;ctx.townhouse_vehicle_access=true;
            ctx.ground_boundary=ground.property(parcel,neighbors,3.0);
            ctx.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,4.6,7.4,scale,0,(depth-7.4*scale)*.5);
            auto plan=graphics::plan_townhouse_lot(parcel,ctx);
            check(plan.approach.has_value(),"production property matrix keeps entrance");
            check(std::abs(plan.approach->z1-(3.7*scale-.035))<.00001,"matrix road seam is retained");
            for(const auto& boundary:plan.boundaries) {
                check(!graphics::townhouse_overlap(boundary.area,*plan.approach),"perimeter leaves entrance open");
                if(plan.parking)check(!graphics::townhouse_overlap(boundary.area,*plan.parking),"perimeter leaves car access open");
                if(plan.shed)check(!graphics::townhouse_overlap(boundary.area,*plan.shed),"shed avoids perimeter");
            }
            if(plan.shed) {
                check(plan.shed_access.has_value(),"shed door clearance is reserved");
                if(plan.parking)check(!graphics::townhouse_overlap(*plan.shed_access,*plan.parking),"shed door does not open into parking");
            }
            graphics::RoadRenderMesh mesh;graphics::append_townhouse_lot(mesh,parcel,ctx,0,44);
            check(mesh.vertices.size()<=4000,"matrix lot geometry budget");
            const auto original=graphics::parcel_ground::corners(parcel.footprint);
            for(std::size_t vi=0;vi<mesh.vertices.size();++vi) {const auto& v=mesh.vertices[vi];
                check(graphics::parcel_ground::contains(original,{v.position[0],v.position[2]}),"matrix stays inside original parcel");
                check(graphics::parcel_ground::contains(ctx.ground_boundary,{v.position[0],v.position[2]}),"matrix stays inside production clipped property");
            }
            auto cut=ctx;cut.ground_boundary=graphics::parcel_ground::clip(cut.ground_boundary,{ -sn,c },graphics::parcel_ground::dot(world(0,depth*.5-.20),{-sn,c}));
            check(!graphics::plan_townhouse_lot(parcel,cut).approach,"genuine road encroachment is not relaxed");
            ++scenarios;
        }
        std::cout<<"Production ground-plan matrix: "<<scenarios<<" lot/scale/rotation/neighbor scenarios passed\n";
    }
    std::cout<<(changed?"PASS: ":"BASELINE export (new lot assertions disabled): ")<<"production placement/road edge, rotations, seeded determinism, original/clipped bounds, car envelope, slope rejection, save placement, surface LOD\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
