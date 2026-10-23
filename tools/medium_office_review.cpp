#include "engine/assets/photo_building_sites.h"
#include "tools/builtin_review_hashes.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/persistence/building_save.h"
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/async_parcel_dressing.h"
#include <chrono>
#include <thread>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
void check(bool ok,const std::string& message) {if(!ok)throw std::runtime_error(message);}
void same_mesh(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b,
    const std::string& label) {
    check(a.indices==b.indices && a.structural_values==b.structural_values &&
        a.vertices.size()==b.vertices.size(),label+" topology");
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        check(std::equal(std::begin(x.position),std::end(x.position),std::begin(y.position)) &&
            std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)) &&
            std::equal(std::begin(x.road_coordinates),std::end(x.road_coordinates),std::begin(y.road_coordinates)) &&
            x.road_profile==y.road_profile && x.road_flags==y.road_flags && x.asset_material==y.asset_material,
            label+" vertex attributes");
    }
}
void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)out<<p<<' ';
        for(float c:v.color)out<<c<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"mesh export");
}

std::string slug(std::string name) {
    for(auto& c:name)c=c==' '?'\x2d':static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}
void inspect(const graphics::RoadRenderMesh& mesh,double width,double depth) {
    check(!mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3==0,"drawable mesh");
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)check(std::isfinite(p),"finite geometry");
        check(std::abs(v.position[0])<=width*.5+.003 && std::abs(v.position[2])<=depth*.5+.003,"inside complete site");
        check(v.position[1]>=-.41 && v.position[1]<45,"ground and height bounds");
    }
    for(const auto i:mesh.indices)check(i<mesh.vertices.size(),"triangle indices");
}
void circulation(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
    using P=std::array<double,3>;
    struct Sweep {const char* name;double x0,z0,x1,z1,height;};
    std::vector<Sweep> sweeps;
    switch(slot) {
    case 25:sweeps={{"road to recessed entrance",2.25,2.05,3.55,8.9,2.4}};break;
    case 26:sweeps={{"road to recessed entrance",-3.35,2.05,-2.05,9.9,2.4}};break;
    case 27:sweeps={{"road to recessed entrance",4.05,2.05,5.35,9.9,2.4}};break;
    case 42:sweeps={{"road through atrium to recessed entrance",-.65,-1.88,.65,8.90,2.55}};break;
    case 51:sweeps={{"road to side annex entrance",3.35,1.57,4.00,7.40,2.55}};break;
    case 52:sweeps={{"road to recessed entrance",-1.80,5.57,-.70,9.90,2.55}};break;
    case 54:sweeps={{"road to recessed entrance",2.2,2.27,3.4,7.9,2.3}};break;
    case 70:sweeps={{"road under supported canopy",-.6,1.57,.6,6.9,2.3}};break;
    case 71:sweeps={{"road through L courtyard to entrance",2.4,-2.23,3.6,9.9,2.3}};break;
    default:throw std::runtime_error("missing medium office circulation contract");
    }
    const auto fail=[&](const std::string& text){std::string error_text=std::to_string(slot)+": "+text;throw std::runtime_error(error_text);};
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(const auto& s:sweeps){
        const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,slot==25 || slot==26 || slot==27?.15:.09,1},{1,s.height,-1}}};
        for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
            std::vector<P> poly{point(mesh.indices[t]),point(mesh.indices[t+1]),point(mesh.indices[t+2])};
            for(auto p:planes){std::vector<P> next;auto axis=static_cast<unsigned>(p[0]);
                for(std::size_t j=0;j<poly.size();++j){auto a=poly[j],b=poly[(j+1)%poly.size()];
                    double da=(a[axis]-p[1])*p[2],db=(b[axis]-p[1])*p[2];
                    if(da>=0)next.push_back(a);
                    if((da<0)!=(db<0)){double u=da/(da-db);next.push_back({a[0]+u*(b[0]-a[0]),a[1]+u*(b[1]-a[1]),a[2]+u*(b[2]-a[2])});}}
                poly=std::move(next);if(poly.empty())break;}
            if(!poly.empty())fail(std::string(s.name)+" obstructed at "+std::to_string(poly[0][0])+","+std::to_string(poly[0][1])+","+std::to_string(poly[0][2]));
        }
        // Centre and both edges at <=0.35m intervals: support is assessed from
        // actual projected triangle barycentrics, not document box metadata.
        const unsigned steps=static_cast<unsigned>(std::ceil((s.z1-s.z0)/.35));
        for(double x:{s.x0+.01,(s.x0+s.x1)/2,s.x1-.01})for(unsigned j=0;j<=steps;++j){
            const double z=s.z0+(s.z1-s.z0)*double(j)/double(steps);bool support=false;
            for(std::size_t t=0;t+2<mesh.indices.size();t+=3){auto a=point(mesh.indices[t]),b=point(mesh.indices[t+1]),c=point(mesh.indices[t+2]);
                double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
                if(std::abs(det)<1.e-10)continue;
                double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
                if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
                double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
                if(y>=(slot==42 || slot==51 || slot==52?.049:.079) && y<=.141){support=true;break;}}
            if(!support)fail(std::string(s.name)+" missing ground support");}
    }
}
struct StandingArea {double x0,z0,x1,z1,floor,height;};
void standing_area(const graphics::RoadRenderMesh& mesh,const StandingArea& s,const std::string& label) {
    using P=std::array<double,3>;
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,s.floor+.045,1},{1,s.floor+s.height,-1}}};
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
        std::vector<P> poly{point(mesh.indices[t]),point(mesh.indices[t+1]),point(mesh.indices[t+2])};
        for(auto plane:planes){std::vector<P> next;auto axis=unsigned(plane[0]);
            for(std::size_t j=0;j<poly.size();++j){auto a=poly[j],b=poly[(j+1)%poly.size()];
                double da=(a[axis]-plane[1])*plane[2],db=(b[axis]-plane[1])*plane[2];
                if(da>=0)next.push_back(a);
                if((da<0)!=(db<0)){double u=da/(da-db);next.push_back({a[0]+u*(b[0]-a[0]),a[1]+u*(b[1]-a[1]),a[2]+u*(b[2]-a[2])});}}
            poly=std::move(next);if(poly.empty())break;}
        if(!poly.empty())throw std::runtime_error(label+" headroom obstruction at "+std::to_string(poly[0][0])+","+std::to_string(poly[0][1])+","+std::to_string(poly[0][2]));
    }
    for(double x:{s.x0,(s.x0+s.x1)*.5,s.x1})for(double z:{s.z0,(s.z0+s.z1)*.5,s.z1}){
        bool support=false;
        for(std::size_t t=0;t+2<mesh.indices.size();t+=3){auto a=point(mesh.indices[t]),b=point(mesh.indices[t+1]),c=point(mesh.indices[t+2]);
            double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
            if(std::abs(det)<1e-10)continue;
            double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
            if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
            double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);if(std::abs(y-s.floor)<.004){support=true;break;}}
        check(support,label+" missing tread or landing support");
    }
}
void stairs(std::size_t slot,const assets::AssetDocument& document,const graphics::RoadRenderMesh& mesh) {
    if(slot!=26 && slot!=52)return;
    std::vector<StandingArea> areas;
    for(const auto& object:document.objects) {
        if(object.name!="External stair supported tread" && object.name!="External stair individually supported tread")continue;
        const auto& p=object.position;const auto& d=object.dimensions;
        // The final Harbor tread overlaps the raised landing. The physical
        // standing surface is the landing top, which is verified by triangles.
        const double floor=slot==26 && areas.size()==71?13.22:p[1]+d[1]*.5;
        areas.push_back({p[0]-.28,p[2]-.035,p[0]+.28,p[2]+.035,floor,2.0});
    }
    check(areas.size()==(slot==26?72U:60U),"authored full stair flight count");
    if(slot==52)for(int level=0;level<3;++level){double y=3.28+3.2*level;
        // Full landing crosses the wall-side tread lane and reaches the closed door.
        areas.push_back({2.35,1.9,3.55,2.38,y,2.0});
        areas.push_back({3.10,-2.3,4.60,-1.65,1.68+3.2*level,2.0});
    }
    if(slot==26){
        for(int level=0;level<4;++level){double z=level%2?-.43:-4.45,y=.12+(level+1)*3.25+(level==3?.10:0);
            areas.push_back({6.13,z-.22,7.88,z+.22,y,2.0});}
        // Final service deck crosses the roof parapet opening at the roof surface.
        areas.push_back({5.45,-.8,6.30,-.10,13.22,2.0});
    }
    for(std::size_t i=0;i<areas.size();++i)standing_area(mesh,areas[i],std::to_string(slot)+" stair area "+std::to_string(i));
    bool rejected=false;try{standing_area({},areas.front(),"missing tread negative fixture");}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"stair support negative fixture detected");
    auto blocked=mesh;const auto& s=areas.front();const auto start=std::uint32_t(blocked.vertices.size());
    for(const auto xyz:std::array<std::array<double,3>,3>{{{s.x0,s.floor+.4,s.z0},{s.x1,s.floor+.4,s.z1},{(s.x0+s.x1)/2,s.floor+1.5,(s.z0+s.z1)/2}}}){
        auto v=mesh.vertices.front();for(unsigned k=0;k<3;++k)v.position[k]=float(xyz[k]);blocked.vertices.push_back(v);}
    blocked.indices.insert(blocked.indices.end(),{start,start+1,start+2});rejected=false;
    try{standing_area(blocked,s,"blocked stair negative fixture");}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"stair headroom negative fixture detected");
}
bool horizontal_surface(const graphics::RoadRenderMesh& mesh,double x,double z,double expected_y,bool upward) {
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
        const auto& a=mesh.vertices[mesh.indices[t]].position;const auto& b=mesh.vertices[mesh.indices[t+1]].position;
        const auto& c=mesh.vertices[mesh.indices[t+2]].position;
        const double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
        // Upward and downward winding distinguish a supporting surface from
        // the tested object's own bottom/top face at the same location.
        if(std::abs(det)<1e-10 || (upward?det>=0:det<=0))continue;
        const double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
        if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
        if(std::abs(a[1]+u*(b[1]-a[1])+v*(c[1]-a[1])-expected_y)<=.001)return true;
    }
    return false;
}
void terrace_surface_tiling(const assets::AssetDocument& document) {
    struct Surface {double x0,x1,z0,z1,y;std::string name;};
    std::vector<Surface> floors,walls,parapets;
    for(const auto& object:document.objects){
        const bool floor=object.name=="Step terrace supporting floor extension";
        const bool parapet=object.name=="Step terrace front parapet" || object.name=="Step terrace closed side return";
        const bool wall=object.name=="Continuous window lintel" || object.name=="Entrance lintel above clear passage" ||
            object.name=="Solid corner pier" || object.name=="Structural piers between real apertures" || object.name=="Continuous lower window spandrel";
        if(!floor && !parapet && !wall)continue;
        check(object.rotation_degrees[0]==0 && object.rotation_degrees[2]==0 &&
            std::abs(std::remainder(object.rotation_degrees[1],90.F))<.001F,"terrace wall bounds preserve quarter-turn geometry");
        const double angle=object.rotation_degrees[1]*std::numbers::pi/180.,c=std::abs(std::cos(angle)),s=std::abs(std::sin(angle));
        const double hx=(object.dimensions[0]*c+object.dimensions[2]*s)*.5,
            hz=(object.dimensions[0]*s+object.dimensions[2]*c)*.5;
        for(unsigned ix=0;ix<object.array_count[0];++ix)for(unsigned iy=0;iy<object.array_count[1];++iy)for(unsigned iz=0;iz<object.array_count[2];++iz){
            const double x=object.position[0]+ix*object.array_spacing[0],z=object.position[2]+iz*object.array_spacing[2];
            Surface face{x-hx,x+hx,z-hz,z+hz,object.position[1]+iy*object.array_spacing[1]+object.dimensions[1]*.5,object.name};
            (floor?floors:parapet?parapets:walls).push_back(face);
        }
    }
    check(floors.size()==2 && parapets.size()==6 && !walls.empty(),"27 both terraces and all parapet returns covered");
    const auto disjoint=[](const Surface& a,const Surface& b){
        if(std::abs(a.y-b.y)>.001)return;
        const double x=std::min(a.x1,b.x1)-std::max(a.x0,b.x0),z=std::min(a.z1,b.z1)-std::max(a.z0,b.z0);
        check(x<=.0001 || z<=.0001,"27 coplanar terrace/wall/parapet surfaces cannot overlap: "+a.name+" / "+b.name);
    };
    for(const auto& floor:floors)for(const auto& wall:walls)disjoint(floor,wall);
    for(std::size_t a=0;a<parapets.size();++a)for(std::size_t b=a+1;b<parapets.size();++b)disjoint(parapets[a],parapets[b]);
}
void coping_tiling(const assets::AssetDocument& document) {
    std::vector<const assets::AssetObject*> copings;
    for(const auto& object:document.objects)if(object.name.find("coping")!=std::string::npos){
        check(object.rotation_degrees==std::array<float,3>{0,0,0},"coping overlap fixture uses axis-aligned caps");
        copings.push_back(&object);}
    check(copings.size()>=4,"roof retains at least four coping segments");
    for(std::size_t a=0;a<copings.size();++a)for(std::size_t b=a+1;b<copings.size();++b){
        const auto& left=*copings[a];const auto& right=*copings[b];
        const double left_top=left.position[1]+left.dimensions[1]*.5,right_top=right.position[1]+right.dimensions[1]*.5;
        if(std::abs(left_top-right_top)>.001)continue;
        const auto overlap=[&](unsigned axis){return std::min(left.position[axis]+left.dimensions[axis]*.5,
            right.position[axis]+right.dimensions[axis]*.5)-std::max(left.position[axis]-left.dimensions[axis]*.5,
            right.position[axis]-right.dimensions[axis]*.5);};
        check(overlap(0)<=.0001 || overlap(2)<=.0001,"equal-height roof and terrace copings cannot overlap: "+left.name+" / "+right.name);
    }
}
void roof_walk_tiling(const assets::AssetDocument& document) {
    const assets::AssetObject *roof=nullptr,*connector=nullptr,*landing=nullptr;
    const auto top=[](const auto& object){return object.position[1]+object.dimensions[1]*.5;};
    const auto low=[](const auto& object,unsigned axis){return object.position[axis]-object.dimensions[axis]*.5;};
    const auto high=[](const auto& object,unsigned axis){return object.position[axis]+object.dimensions[axis]*.5;};
    for(const auto& object:document.objects){
        if(object.name=="Supported roof waterproof deck")roof=&object;
        if(object.name=="Roof service stair final connecting deck through parapet opening")connector=&object;
        if(object.name=="External steel stair landing" && (!landing || top(object)>top(*landing)))landing=&object;
    }
    check(roof && connector && landing,"26 roof walk retains roof connector and final landing");
    check(std::abs(top(*roof)-top(*connector))<=.001 && std::abs(top(*connector)-top(*landing))<=.001,
        "26 roof connector and final landing have common walking height");
    check(std::abs(high(*roof,0)-low(*connector,0))<=.001 &&
        std::abs(high(*connector,0)-low(*landing,0))<=.001,"26 roof walk edges meet without gaps or overlap");
    for(const auto* neighbor:{roof,landing}){
        check(low(*connector,2)>=low(*neighbor,2)-.001 && high(*connector,2)<=high(*neighbor,2)+.001,
            "26 full connector width reaches neighboring walk surface");
        const double overlap_x=std::min(high(*connector,0),high(*neighbor,0))-std::max(low(*connector,0),low(*neighbor,0));
        const double overlap_z=std::min(high(*connector,2),high(*neighbor,2))-std::max(low(*connector,2),low(*neighbor,2));
        check(overlap_x<=.001 || overlap_z<=.001,"26 coplanar walk surfaces have no positive-area overlap");
    }
}
void structural_support(std::size_t slot,const assets::AssetDocument& document,const graphics::RoadRenderMesh& mesh) {
    if(slot>=25 && slot<=27)coping_tiling(document);
    if(slot==27)terrace_surface_tiling(document);
    if(slot==26){roof_walk_tiling(document);return;}
    if(slot!=54 && slot!=70 && slot!=71)return;
    const auto object=[&](const std::string& name)->const assets::AssetObject&{
        const auto found=std::find_if(document.objects.begin(),document.objects.end(),[&](const auto& o){return o.name==name;});
        check(found!=document.objects.end(),std::to_string(slot)+" retains "+name);return *found;};
    const auto probe=[&](const assets::AssetObject& item,double y,bool upward,const std::string& label){
        for(double dx:{-.45,0.,.45})for(double dz:{-.45,0.,.45})
            check(horizontal_surface(mesh,item.position[0]+dx*item.dimensions[0],item.position[2]+dz*item.dimensions[2],y,upward),label);};
    if(slot==54){
        const auto& tank=object("Roof sectional water tank");const auto& curb=object("Roof water tank supported curb");
        const double bottom=tank.position[1]-tank.dimensions[1]*.5,curbtop=curb.position[1]+curb.dimensions[1]*.5;
        check(std::abs(bottom-curbtop)<=.001,"54 tank contacts retained curb");
        for(unsigned axis:{0U,2U})check(std::abs(tank.position[axis]-curb.position[axis])+tank.dimensions[axis]*.5<=curb.dimensions[axis]*.5+.001,"54 tank footprint fully supported by curb");
        probe(tank,bottom,true,"54 actual tank base has upward curb surface");
        probe(curb,curb.position[1]-curb.dimensions[1]*.5,true,"54 actual tank curb contacts roof deck");
        probe(tank,tank.position[1]+tank.dimensions[1]*.5,true,"54 actual tank top survives LOD compiler");
        return;
    }
    const auto& canopy=object(slot==70?"Broad office entrance canopy":"Court sheltered entrance roof");
    const auto post_name=slot==70?"Canopy load bearing columns":"Court canopy grounded posts";
    const double underside=canopy.position[1]-canopy.dimensions[1]*.5;unsigned posts=0;
    for(const auto& post:document.objects)if(post.name==post_name){++posts;
        const double bottom=post.position[1]-post.dimensions[1]*.5,top=post.position[1]+post.dimensions[1]*.5;
        check(std::abs(top-underside)<=.001,"canopy post meets underside within 1mm");
        for(unsigned axis:{0U,2U})check(std::abs(post.position[axis]-canopy.position[axis])+post.dimensions[axis]*.5<=canopy.dimensions[axis]*.5+.001,"canopy post footprint overlaps supported roof");
        probe(post,bottom,true,"canopy post base rests on actual upward ground triangles");
        probe(post,top,false,"canopy post top touches actual downward canopy triangles");
    }
    check(posts==2,"both named loadbearing canopy posts retained");
}
void prop_support(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
    const auto floor_at=[&](double x,double z,double ceiling) {
        double highest=-1e20;
        for(std::size_t t=0;t<mesh.indices.size();t+=3) {
            const auto& a=mesh.vertices[mesh.indices[t]].position;const auto& b=mesh.vertices[mesh.indices[t+1]].position;const auto& c=mesh.vertices[mesh.indices[t+2]].position;
            double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
            if(std::abs(det)<1e-10)continue;
            double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
            if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
            double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);if(y<=ceiling)highest=std::max(highest,y);
        }
        return highest;
    };
    for(const auto& item:graphics::photo_detached_lot::layout(int(slot))) {
        std::vector<std::array<double,2>> feet=item.kind==graphics::residential_props::Kind::Bicycle?
            std::vector<std::array<double,2>>{{-.53,0},{.53,0},{-.29,-.12}}:
            std::vector<std::array<double,2>>{{0,0},{-.1,0},{.1,0},{0,-.1},{0,.1}};
        for(auto foot:feet) {
            double c=std::cos(item.heading),sn=std::sin(item.heading);
            const double y=floor_at(item.origin[0]+foot[0]*c-foot[1]*sn,item.origin[2]+foot[0]*sn+foot[1]*c,item.origin[1]+.003);
            check(std::abs(y-item.origin[1])<.003,"shared bicycle/pot feet supported by authored mesh");
        }
    }
}
void prop_rejections(const building::ParcelRecord& parcel,const building::BuildingEntity& entity,const graphics::ParcelLifeDressingContext& ctx) {
    const auto reject=[&](const auto& invalid) {
        graphics::RoadRenderMesh none;
        check(graphics::photo_detached_lot::plan(parcel,invalid,0).empty() &&
            graphics::photo_detached_lot::append(none,parcel,invalid,0,entity.variation_seed)==0 && none.vertices.empty(),"invalid prop support/boundary emits nothing");
    };
    auto invalid=ctx;invalid.photo_detached_house_height.reset();reject(invalid);
    invalid=ctx;invalid.sample_ground_height=[](double x,double){return float(x*.08);};reject(invalid);
    invalid=ctx;invalid.ground_boundary={{-1,-1},{1,-1},{1,1},{-1,1}};reject(invalid);
    invalid=ctx;invalid.surface_only=true;reject(invalid);
    invalid=ctx;invalid.building_mesh_present=false;reject(invalid);
    graphics::RoadRenderMesh none;graphics::ParcelLifeDressingBudget zero;zero.max_vertices=0;
    check(graphics::append_parcel_life_dressing(none,parcel,entity,entity.variation_seed,zero,0,ctx).props==0 && none.vertices.empty(),"zero prop budget atomic rejection");
}
void natural_binding(const assets::GrowableBuildingCatalog& catalog,const assets::PublishedBuildingAsset& asset,const std::filesystem::path& root) {
    const auto& g=asset.document.growable;
    const building::ParcelFootprint footprint{30,30,std::max(10.,double(g.footprint_width)+.2),double(g.footprint_depth)+1,.37};
    std::uint64_t seed=0;
    for(std::uint64_t candidate=1;candidate<1024 && !seed;++candidate) {
        const auto pick=catalog.select(g.use,g.density,g.level,float(footprint.width),float(footprint.depth),candidate,30,30);
        if(pick && pick->revision==asset.revision)seed=candidate;
    }
    check(seed!=0,"new plan reachable on a larger natural parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Office,1,1,1,0,building::DevelopmentDensity::Medium});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Office;
    prototype.use_shares={};prototype.use_shares[static_cast<std::size_t>(building::BuildingUse::Office)]=1.;
    prototype.floor_count=2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::Medium;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    check(world.validate_invariants() && world.buildings().front().use_shares[static_cast<std::size_t>(building::BuildingUse::Office)]==1.,"natural office shares and world invariants");
    const auto fitted=building::fitted_building_occupancy_footprint(footprint,g.footprint_width,g.footprint_depth,
        binding->scale,binding->offset_x,binding->offset_z);
    check(std::abs(fitted.width-g.footprint_width)<1e-6 && std::abs(fitted.depth-g.footprint_depth)<1e-6 &&
        binding->offset_z>0,"natural placement front-aligns the whole site without scaling");
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
    terrain::TerrainHeightfield terrain(config);
    const auto support=graphics::sample_building_grounding(&terrain,fitted.center_x,fitted.center_z,fitted.rotation,fitted.width,fitted.depth);
    check(support.valid,"natural site terrain support");
    graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
    check(graphics::build_growable_building_mesh(world,catalog,root,&terrain,1,mesh,&metrics,&error),error);
    check(metrics.authored_buildings==1 && metrics.skipped_steep_terrain==0,"terrain-grounded natural mesh");
    graphics::transform_asset_preview_mesh(mesh,float(-fitted.center_x),-support.placement_height,float(-fitted.center_z),0);
    graphics::transform_asset_preview_mesh(mesh,0,0,0,-fitted.rotation);inspect(mesh,g.footprint_width,g.footprint_depth);

}
void asynchronous(const building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& root) {
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
    terrain::TerrainHeightfield terrain(config);
    graphics::AsyncBuildingDetails worker;
    for(auto layer:{graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
        graphics::RoadRenderMesh synchronous;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
        check(graphics::build_growable_building_mesh(world,catalog,root,&terrain,1,synchronous,&metrics,&error,{true,0,0,260},layer),error);
        worker.prepare(world,catalog,root,terrain,1);
        check(worker.request({0,0},true,1.F,layer),"async building request accepted");
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        std::optional<graphics::BuildingDetailResult> result;
        while(!result && std::chrono::steady_clock::now()<deadline) {
            result=worker.poll();if(!result)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(result.has_value(),"async building worker completes");check(result->error.empty(),result->error);
        same_mesh(synchronous,result->mesh,"worker and synchronous production mesh parity");
    }
    // Exercise the real shared-prop worker independently of the building-body
    // worker, with the production property plan and the same terrain/world.
    const auto& entity=world.buildings().front();const auto& parcel=world.parcels().front();
    const auto* binding=world.asset_binding(entity.id);check(binding!=nullptr,"dressing authored binding");
    const auto* document=catalog.resolve(binding->revision);check(document!=nullptr,"dressing authored document");
    const int slot=assets::photo_building_sites::index(*document);check(slot>=0,"dressing canonical site identity");
    const std::array ids{entity.id};
    auto support=std::make_shared<graphics::ParcelDressingGroundSupport>();
    graphics::parcel_ground::Plan plan;plan.prepare(world.parcels());
    graphics::AsyncParcelDressing dressing_worker;
    const auto drain=[&](){
        std::shared_ptr<const graphics::ParcelDressingScene> scene;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while(dressing_worker.busy()){
            if(auto result=dressing_worker.poll()){
                check(result->error.empty(),result->error);check(bool(result->scene),"parcel worker publishes scene");scene=result->scene;}
            check(std::chrono::steady_clock::now()<deadline,"parcel dressing worker completes");
            if(dressing_worker.busy())std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(bool(scene),"parcel dressing worker result present");return scene;
    };
    for(float density:{1.F,.5F}){
        graphics::ParcelDressingOptions options;options.detail_density=density;
        dressing_worker.request(world,catalog,terrain,ids,{},support,options,1);
        const auto scene=drain();check(scene->tiles.size()==1,"one authored office dressing tile");
        const auto& tile=*scene->tiles.front();
        const auto tile_mesh=tile.decoded_geometry();
        const auto synchronous=graphics::build_parcel_dressing_tile(world,catalog,terrain,plan,ids,{},options,tile.tile);
        same_mesh(synchronous.mesh,tile_mesh,"shared-prop asynchronous versus synchronous production tile");
        check(tile.surface_tags.size()==tile.vertex_count(),"shared-prop asynchronous surface metadata");
        graphics::ParcelLifeDressingContext context;context.photo_detached_index=slot;
        context.detail_density=density;context.ground_boundary=plan.property(parcel,world.parcels());
        context.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,
            document->growable.footprint_width,document->growable.footprint_depth,binding->scale,binding->offset_x,binding->offset_z);
        context.sample_ground_height=[&](double x,double z){return float(terrain.sample_render_height(x,z));};
        const auto& footprint=*context.building_occupancy;
        const auto grounding=graphics::sample_building_grounding(&terrain,footprint.center_x,footprint.center_z,
            footprint.rotation,footprint.width,footprint.depth);
        check(grounding.valid,"shared-prop world terrain supports office");context.photo_detached_house_height=grounding.placement_height;
        const float ground=float(terrain.sample_render_height(parcel.footprint.center_x,parcel.footprint.center_z));
        check(graphics::photo_detached_lot::plan(parcel,context,ground).size()==graphics::photo_detached_lot::layout(slot).size(),
            "every authored bicycle and planter survives production ground plan");
        graphics::RoadRenderMesh reference;
        const auto reference_metrics=graphics::append_parcel_life_dressing(reference,parcel,entity,entity.variation_seed,{},ground,context);
        check(reference_metrics.props>=graphics::photo_detached_lot::layout(slot).size() && !reference.vertices.empty(),"authored shared props actually generated");
        same_mesh(reference,tile_mesh,"shared-prop worker preserves independent direct context geometry");
        check(scene->metrics.props==reference_metrics.props && synchronous.metrics.props==reference_metrics.props,
            "shared-prop worker and synchronous counts match authored props");
        // Removing authored-body membership must evict existing props, and
        // restoring membership must restore exactly the same saved-seed mesh.
        dressing_worker.request(world,catalog,terrain,{}, {},support,options,1);
        const auto absent=drain();check(absent->metrics.props==0,"absent authored body suppresses shared props");
        for(const auto& empty:absent->tiles)check(empty->vertex_count()==0,"absent body cannot leave cached floating props");
        dressing_worker.request(world,catalog,terrain,ids,{},support,options,1);
        const auto restored=drain();check(restored->tiles.size()==1,"restored authored dressing tile");
        same_mesh(reference,restored->tiles.front()->decoded_geometry(),"shared-prop restored membership and seed parity");
    }

}
void construction(const assets::GrowableBuildingCatalog& catalog,const building::ParcelBuildingPersistentState& state,
    const std::filesystem::path& root) {
    auto staged=state;staged.buildings.front().lifecycle=building::BuildingLifecycleState::UnderConstruction;
    staged.buildings.front().construction_started_tick=1;staged.buildings.front().construction_duration=160;
    staged.parcels.front().development_state=building::ParcelDevelopmentState::UnderConstruction;staged.metrics.state_hash=0;
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    check(world.restore_persistent_state(state),"completed fixture restore");
    graphics::RoadRenderMesh completed;graphics::GrowableBuildingMeshMetrics completed_metrics;std::string completed_error;
    check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,completed,&completed_metrics,&completed_error,{},graphics::GrowableMeshLayer::FarBase),completed_error);
    check(completed_metrics.authored_buildings==1,"warm completed Far cache");
    check(world.restore_persistent_state(staged),"construction fixture restore");
    graphics::RoadRenderMesh previous;
    const auto same_geometry=[](const auto& a,const auto& b) {
        if(a.indices!=b.indices || a.vertices.size()!=b.vertices.size())return false;
        for(std::size_t i=0;i<a.vertices.size();++i)if(!std::equal(a.vertices[i].position,a.vertices[i].position+3,b.vertices[i].position))return false;
        return true;
    };
    for(std::uint64_t tick:{1,81,159}) {
        graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
        check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,tick,mesh,&metrics,&error,{},graphics::GrowableMeshLayer::FarBase),error);
        check(metrics.construction_proxies==1 && !mesh.vertices.empty(),"Far retains construction state");
        double height=0;for(const auto& v:mesh.vertices)height=std::max(height,double(v.position[1]));
        std::cout<<"  construction tick="<<tick<<" height="<<height<<std::endl;
        // A temporary 8m crane can be taller than the final small office and
        // remain fixed across early phases; compare the actual staged geometry.
        check(!same_geometry(mesh,completed) && !same_geometry(mesh,previous),"construction stage changes and never substitutes completed Far");
        previous=std::move(mesh);
    }
}
void catalog_archive_lifecycle(const assets::GrowableBuildingCatalog& catalog) {
    struct Snapshot {assets::AssetRevision revision;std::uint64_t current_hash,old_hash;};
    std::vector<Snapshot> snapshots;
    for(auto slot:assets::medium_office_rebuilds::indices){const auto& a=catalog.assets()[slot];
        const auto* old=catalog.resolve({a.revision.id,1});check(old!=nullptr,"initial old revision exists");
        snapshots.push_back({a.revision,assets::deterministic_hash(a.document),assets::deterministic_hash(*old)});}
    const auto retained=[&](const assets::GrowableBuildingCatalog& candidate,const std::string& label){
        check(candidate.size()==catalog.size(),label+" catalog size");
        for(const auto& saved:snapshots){const auto* old=candidate.resolve({saved.revision.id,1});
            const auto* current=candidate.resolve(saved.revision);
            check(old && assets::deterministic_hash(*old)==saved.old_hash,label+" immutable old geometry lot and palette");
            check(current && assets::deterministic_hash(*current)==saved.current_hash,label+" current document preserved");}}
    ;
    auto copied=catalog;retained(copied,"copy construction");
    auto moved=std::move(copied);retained(moved,"move construction");
    copied=moved;retained(copied,"copy assignment");
    assets::GrowableBuildingCatalog assigned;assigned=std::move(copied);retained(assigned,"move assignment");
    assets::PublishedAssetCatalog empty;assigned.append(empty);retained(assigned,"append empty published catalog");
    assigned.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);retained(assigned,"second builtin reset");
}
void palette_world_restore(building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog,
    const assets::PublishedBuildingAsset& asset,const building::ParcelBuildingPersistentState& original,
    const std::filesystem::path& root) {
    const auto& document=asset.document;
    std::vector<std::uint64_t> seeds;
    for(const auto& appearance:document.appearances){std::uint64_t found=0;
        for(std::uint64_t seed=1;seed<65536;++seed)if(assets::select_asset_appearance(document,seed)->id==appearance.id){found=seed;break;}
        check(found!=0,"every authored palette reachable from saved seed");seeds.push_back(found);}
    check(seeds.size()>=2,"multiple distinct palettes for world cache test");
    seeds.push_back(seeds.front()); // Return to a previously cached finish on the same world object.
    for(const auto seed:seeds){
        auto state=original;state.buildings.front().variation_seed=seed;state.metrics.state_hash=0;
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
        check(persistence::encode_building_state(state,bytes) && persistence::decode_building_state(bytes,decoded),"alternate palette save codec");
        check(world.restore_persistent_state(decoded) && world.buildings().front().variation_seed==seed,"same-world palette seed restored");
        const auto resolved=assets::resolve_asset_appearance(document,seed);
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
            auto expected_document=resolved.document; // Runtime Far retains the compact shell.
            graphics::AssetPreviewLimits limits;limits.compact_facade_panels=layer!=graphics::GrowableMeshLayer::Combined;
            graphics::RoadRenderMesh expected,actual;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
            check(graphics::build_asset_preview_mesh(root,expected_document,expected,&error,limits),error);
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,actual,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && actual.vertices.size()>=expected.vertices.size(),"restored palette world body generated");
            std::size_t walls=0,architectural=0;
            for(std::size_t v=0;v<expected.vertices.size();++v){const auto& reference=expected.vertices[v];
                bool semantic=false;
                for(std::size_t m=0;m<expected_document.materials.size();++m){const auto& material=expected_document.materials[m];
                    if(!material.name.starts_with("Architectural ") || material.base_color[3]!=1 || material.emission!=0)continue;
                    if(std::equal(material.base_color.begin(),material.base_color.end(),reference.color)){
                        semantic=true;if(m==0)++walls;break;}}
                if(!semantic)continue;++architectural;
                check(std::equal(reference.color,reference.color+4,actual.vertices[v].color),
                    "same-world Near Compact Far semantic architectural color matches saved resolved palette");
            }
            check(walls>=24 && architectural>=walls,"resolved wall palette assertion covers actual geometry");
        }
    }
    check(world.restore_persistent_state(original),"restore original world after palette cache exercise");
}
void inspect_office(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal) {
    const auto slot=assets::medium_office_rebuilds::indices[ordinal];
    const auto& a=catalog.assets()[slot];const auto& d=a.document;const auto& g=d.growable;
    const auto dimensions=assets::medium_office_rebuilds::footprints[ordinal];
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==2 && d.revision==0,"stable UUID/new immutable revision");
    check(assets::medium_office_rebuilds::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    check(g.use==assets::GrowableBuildingUse::Office && g.density==assets::GrowableBuildingDensity::Medium,"office medium density preserved");
    auto altered=d;altered.transform.size=.9F;check(!assets::photo_building_sites::owns_lot(altered),"edited transform cannot borrow canonical site policy");
    const auto* old=catalog.resolve({a.revision.id,1});
    constexpr std::array<std::uint64_t,9> baseline{6168970322123321956ULL,7046605334749591824ULL,49209308170662775ULL,14023611305503992822ULL,6840840034264090786ULL,11996822229283012877ULL,7499329498998616581ULL,13444437417894247734ULL,15906389686067854872ULL};
    check(old && assets::deterministic_hash(*old)==metroplex::review::baseline_hash(slot,baseline[ordinal]),"immutable baseline revision1 document including old lot and palette");
    check(!assets::photo_building_sites::owns_lot(*old),"old binding retains old site policy");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from new construction");
    const auto filename=slug(d.name);
    const auto roundtrip=output/"editor-roundtrip";
    std::filesystem::create_directories(roundtrip/"archive");
    check(assets::save_document(roundtrip/(filename+".massetproj"),d,&error),error);
    check(assets::save_document(roundtrip/"archive"/(filename+"-revision1.massetproj"),*old,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(roundtrip/(filename+".massetproj"),decoded,&error) &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"editable project roundtrip");
    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(d,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"published runtime roundtrip");
    bool selected=false;
    for(std::uint64_t seed=1;seed<512;++seed) {
        const auto p=catalog.select(g.use,g.density,g.level,float(width),float(depth),seed,30,30);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"natural scale 1");}
        for(const auto site:std::array<std::array<float,2>,2>{{{float(width-.1),float(depth)},{float(width),float(depth-.1)}}}) {
            const auto small=catalog.select(g.use,g.density,g.level,site[0],site[1],seed,30,30);
            check(!small || small->revision.id!=a.revision.id,"undersized sites reject new revision");
        }
    }
    check(selected,"reachable through natural selection");
    natural_binding(catalog,a,root);
    graphics::RoadRenderMesh near,compact,detail,far,before;
    check(graphics::build_asset_preview_mesh(root,d,near,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,d,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,d,detail,&error,limits),error);
    check(near.indices.size()==compact.indices.size()+detail.indices.size(),"complementary near/compact/detail");
    check(graphics::build_asset_preview_mesh(root,assets::photo_building_sites::distant_document(d),far,&error),error);
    check(near.vertices.size()<50000 && far.vertices.size()<18000,"expanded geometry budgets");
    check(d.objects.size()<=512,"editable object budget");
    check(d.appearances.size()==3,"coherent authored finish variants");
    for(const auto& appearance:d.appearances) {
        auto painted=d;
        for(const auto& change:appearance.overrides) {
            check(change.slot<painted.materials.size(),"valid semantic palette slot");
            check(d.materials[change.slot].name.starts_with("Architectural ") && d.materials[change.slot].base_color[3]==1 && d.materials[change.slot].alpha_mode==assets::AssetAlphaMode::Opaque &&
                d.materials[change.slot].emission==0 && change.material.emission==0,"palette cannot recolor glazing or emission");
            painted.materials[change.slot]=change.material;
        }
        graphics::RoadRenderMesh palette_mesh;
        check(graphics::build_asset_preview_mesh(root,painted,palette_mesh,&error),error);
        export_mesh(palette_mesh,output/("office-"+std::to_string(slot)+"-palette-"+appearance.id+".mesh"));
        const auto distant=assets::photo_building_sites::distant_document(painted);
        for(std::size_t m=0;m<painted.materials.size();++m)
            check(distant.materials[m].base_color==painted.materials[m].base_color && distant.materials[m].texture==painted.materials[m].texture,"far preserves resolved finish");
    }
    inspect(near,width,depth);inspect(far,width,depth);circulation(slot,near);circulation(slot,compact);circulation(slot,far);prop_support(slot,near);prop_support(slot,compact);stairs(slot,d,near);stairs(slot,d,compact);stairs(slot,d,far);
    structural_support(slot,d,near);structural_support(slot,d,compact);
    const auto far_document=assets::photo_building_sites::distant_document(d);
    structural_support(slot,far_document,far);
    if(slot==27){auto expanded_terrace=far_document;bool expanded=false;
        for(auto& object:expanded_terrace.objects)if(object.name=="Step terrace supporting floor extension"){
            object.dimensions[0]*=1.1F;expanded=true;break;}
        check(expanded,"27 terrace width negative fixture present");bool caught=false;
        try{terrace_surface_tiling(expanded_terrace);}catch(const std::runtime_error&){caught=true;}
        check(caught,"27 expanded terrace width hits quarter-turned wall-top negative fixture");}
    if(slot>=25 && slot<=27){auto overlapping_caps=far_document;bool expanded=false;
        for(auto& object:overlapping_caps.objects)if(object.name=="Parapet weather coping front rear"){
            object.dimensions[2]*=1.5F;expanded=true;break;}
        check(expanded,"coping overlap negative fixture has front cap");
        bool caught=false;try{coping_tiling(overlapping_caps);}catch(const std::runtime_error&){caught=true;}
        check(caught,"expanded coping depth coplanar overlap negative fixture detected");}
    if(slot==26){auto overlapping=far_document;
        for(auto& object:overlapping.objects)if(object.name=="Roof service stair final connecting deck through parapet opening"){
            const float extension=object.dimensions[0]*.25F;object.position[0]+=extension*.5F;object.dimensions[0]+=extension;break;}
        bool caught=false;try{roof_walk_tiling(overlapping);}catch(const std::runtime_error&){caught=true;}
        check(caught,"26 coplanar connector overlap negative fixture detected");}
    if(slot==70){auto short_post=d;
        for(auto& object:short_post.objects)if(object.name=="Canopy load bearing columns"){object.dimensions[1]-=.04F;break;}
        bool caught=false;try{structural_support(slot,short_post,near);}catch(const std::runtime_error&){caught=true;}
        check(caught,"canopy short post negative fixture detected");}
    if(slot==54){auto missing_tank=far_document;
        std::erase_if(missing_tank.objects,[](const auto& object){return object.name=="Roof sectional water tank";});
        bool caught=false;try{structural_support(slot,missing_tank,far);}catch(const std::runtime_error&){caught=true;}
        check(caught,"Far major tank omission negative fixture detected");}
    // Negative fixtures prove these route checks reject blocked and unsupported paths.
    auto blocked=near;const float entry=slot==25?2.9F:slot==26?-2.7F:slot==27?4.7F:slot==42?0.F:slot==51?3.7F:slot==52?-1.25F:slot==54?2.8F:slot==71?3.F:0.F;
    const auto start=static_cast<std::uint32_t>(blocked.vertices.size());
    for(const auto point:std::array<std::array<float,3>,3>{{{entry-.2F,1.F,float(depth*.5-1)},{entry+.2F,1.F,float(depth*.5-1)},{entry,2.F,float(depth*.5-1)}}}) {
        auto v=near.vertices.front();std::copy(point.begin(),point.end(),v.position);blocked.vertices.push_back(v);
    }
    blocked.indices.insert(blocked.indices.end(),{start,start+1,start+2});
    bool rejected=false;try{circulation(slot,blocked);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"route test detects obstruction negative fixture");
    graphics::RoadRenderMesh unsupported;rejected=false;
    try{circulation(slot,unsupported);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"route test detects missing floor negative fixture");
    check(graphics::build_asset_preview_mesh(root,*old,before,&error),error);

    const auto spec=*building::direct_building_spec(a);
    check(spec.photo_palette_variation,"direct construction cycles coherent wall finishes");
    check(spec.width==width && spec.depth==depth && spec.completed_photo_detached==static_cast<int>(slot),"direct reservation matches authored site");
    std::uint64_t preview_seed=17;
    while(assets::select_asset_appearance(d,preview_seed)->id!=d.appearances.front().id)++preview_seed;
    for(const double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);int charges=0;
        const building::ParcelFootprint footprint{0,0,width,depth,rotation};
        const auto place=[&](double quote,bool pay) {
            return building::commit_direct_building(world,catalog,building::direct_building_key(a.revision),
                footprint,0,1,1,1,quote,100000,1,[]{return true;},[&](double){++charges;return pay;},preview_seed);
        };
        check(!place(spec.base_cost+1,true).id && charges==0,"stale quote does not charge");
        const auto prepayment=world.capture_persistent_state();
        const auto next_seed=world.direct_building_variation_seed(a.revision);
        check(!place(spec.base_cost,false).id && world.buildings().empty() &&
            world.metrics().state_hash==prepayment.metrics.state_hash && world.direct_building_variation_seed(a.revision)==next_seed,"failed payment preserves state and palette sequence");
        const auto ref=place(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct world invariants");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save codec");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"new revision restored");
        if(rotation==0){construction(catalog,saved,root);asynchronous(world,catalog,root);palette_world_restore(world,catalog,a,saved,root);}
        check(saved.buildings.front().variation_seed==preview_seed,"fixed appearance seed saved");
        const auto ghost=assets::resolve_asset_appearance(d,preview_seed);
        const auto committed=assets::resolve_asset_appearance(d,world.find(ref)->variation_seed);
        const auto restored=assets::resolve_asset_appearance(d,loaded.find(ref)->variation_seed);
        check(assets::deterministic_hash(ghost.document)==assets::deterministic_hash(committed.document) &&
            assets::deterministic_hash(ghost.document)==assets::deterministic_hash(restored.document),"frozen ghost committed and restored appearance match");
        const auto charged=charges;check(!place(spec.base_cost,true).id && charges==charged,"collision rejects without charging");
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        const auto legacy_spec=*building::direct_building_spec({{a.revision.id,1},*old});
        legacy.parcels.front().footprint.width=legacy_spec.width;legacy.parcels.front().footprint.depth=legacy_spec.depth;
        legacy.parcels.front().area=legacy_spec.width*legacy_spec.depth;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old revision restored");
        if(rotation==0) {
            graphics::RoadRenderMesh old_runtime;graphics::GrowableBuildingMeshMetrics old_metrics;
            check(graphics::build_growable_building_mesh(loaded,catalog,root,nullptr,1,old_runtime,&old_metrics,&error),error);
            check(old_metrics.authored_buildings==1,"legacy runtime lot still renders");
            export_mesh(old_runtime,output/("office-"+std::to_string(slot)+"-before.mesh"));
        }
        for(const auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"placed mesh generated");
            const auto& authored=layer==graphics::GrowableMeshLayer::Combined?near:layer==graphics::GrowableMeshLayer::CompactBase?compact:far;
            float authored_height=0,placed_height=0;
            for(const auto& v:authored.vertices)authored_height=std::max(authored_height,v.position[1]);
            for(const auto& v:mesh.vertices)placed_height=std::max(placed_height,v.position[1]);
            check(std::abs(authored_height-placed_height)<.005F,"fixed-storey height is not randomly stretched");
            graphics::RoadRenderMesh repeated;graphics::GrowableBuildingMeshMetrics repeated_metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,repeated,&repeated_metrics,&error,{},layer),error);
            check(mesh.indices==repeated.indices && mesh.vertices.size()==repeated.vertices.size(),"repeat mesh topology");
            for(std::size_t v=0;v<mesh.vertices.size();++v)check(std::equal(mesh.vertices[v].position,mesh.vertices[v].position+3,repeated.vertices[v].position) && std::equal(mesh.vertices[v].color,mesh.vertices[v].color+4,repeated.vertices[v].color) && std::equal(mesh.vertices[v].road_coordinates,mesh.vertices[v].road_coordinates+2,repeated.vertices[v].road_coordinates) && mesh.vertices[v].road_flags==repeated.vertices[v].road_flags && mesh.vertices[v].asset_material==repeated.vertices[v].asset_material,"deterministic geometry colors UV and packed materials");
            if(layer!=graphics::GrowableMeshLayer::FarBase) {
                graphics::ParcelLifeDressingContext ctx;ctx.photo_detached_index=int(slot);ctx.photo_detached_house_height=0.F;
                ctx.building_occupancy=footprint;ctx.ground_boundary=graphics::parcel_ground::corners(footprint);
                ctx.sample_ground_height=[](double,double){return 0.F;};
                ctx.detail_density=layer==graphics::GrowableMeshLayer::Combined?1.F:.5F;
                check(graphics::photo_detached_lot::plan(world.parcels().front(),ctx,0).size()==graphics::photo_detached_lot::layout(int(slot)).size(),"all authored shared props planned at every rotation and LOD");
                const auto before_props=mesh.vertices.size();
                const auto props=graphics::append_parcel_life_dressing(mesh,world.parcels().front(),world.buildings().front(),preview_seed,{},0,ctx);
                check(props.props>0 && mesh.vertices.size()>before_props,"shared props actually emitted");
                prop_rejections(world.parcels().front(),world.buildings().front(),ctx);
            }
            graphics::transform_asset_preview_mesh(mesh,0,0,0,-rotation);inspect(mesh,width,depth);circulation(slot,mesh);
            check(mesh.vertices.size()<(layer==graphics::GrowableMeshLayer::FarBase?18000U:50000U),"placed geometry budget");
            if(rotation==0)export_mesh(mesh,output/("office-"+std::to_string(slot)+"-"+
                (layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far")+".mesh"));
        }
    }
    std::ofstream metrics(output/("office-"+std::to_string(slot)+"-metrics.txt"));
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision=2\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\npreview_seed="<<preview_seed<<"\nappearance="<<assets::select_asset_appearance(d,preview_seed)->id<<"\ndocument_hash="<<assets::deterministic_hash(d)
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: medium_office_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/medium-office-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"catalog includes industrial expansion");
    catalog_archive_lifecycle(catalog);
    unsigned failures=0;
    for(std::size_t i=0;i<assets::medium_office_rebuilds::indices.size();++i) {
        try{inspect_office(root,output,catalog,i);}
        catch(const std::exception& e){++failures;std::cerr<<"FAIL slot "<<assets::medium_office_rebuilds::indices[i]<<": "<<e.what()<<std::endl;}
    }
    check(failures==0,std::to_string(failures)+" medium office reviews failed");
    std::cout<<"PASS: 9 medium-office revisions, immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
