#include "engine/assets/photo_building_sites.h"
#include "engine/assets/grocery_market_lettering.h"
#include "shaders/retail_operations.h"
#include "shaders/parcel_material.h"
#include "engine/graphics/authored_surface_tags.h"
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
#ifndef GROCERY_REVIEW_REVISION
#define GROCERY_REVIEW_REVISION 3
#endif
constexpr unsigned reviewed_revision=GROCERY_REVIEW_REVISION;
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
        check(v.position[1]>=-.41 && v.position[1]<160,"ground and height bounds");
    }
    for(const auto i:mesh.indices)check(i<mesh.vertices.size(),"triangle indices");
}
graphics::RoadRenderMesh visible_mesh(const graphics::RoadRenderMesh& raw,float hour){
    auto visible=raw;visible.indices.clear();
    for(std::size_t t=0;t<raw.indices.size();t+=3){const auto& first=raw.vertices[raw.indices[t]];
        bool draw=true;
        if(graphics::retail_profile(first.road_profile,first.asset_material)){
            const auto role=graphics::retail_role(first.road_profile),schedule=graphics::retail_schedule_index(first.road_profile);
            for(unsigned k=1;k<3;++k){const auto& v=raw.vertices[raw.indices[t+k]];check(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==role && graphics::retail_schedule_index(v.road_profile)==schedule,"triangle operation metadata uniform");}
            draw=graphics::retail_role_visible(role,graphics::retail_state(schedule,hour));
        }
        if(draw)visible.indices.insert(visible.indices.end(),raw.indices.begin()+std::ptrdiff_t(t),raw.indices.begin()+std::ptrdiff_t(t+3));
    }
    return visible;
}
void circulation(std::size_t slot,const graphics::RoadRenderMesh& raw) {
    const auto mesh=visible_mesh(raw,12.F);
    using P=std::array<double,3>;
    struct Sweep {const char* name;double x0,z0,x1,z1,floor,height;};
    std::vector<Sweep> sweeps;
    check(slot==8,"grocery circulation slot");
    sweeps={{"Continuous customer aisle",-.55,-1.5,.55,2.9,.12,2.25},
        {"Exterior side service route",1.49,-2.6,2.19,2.8,.12,2.0}};
    const auto fail=[&](const std::string& text){std::string error_text=std::to_string(slot)+": "+text;throw std::runtime_error(error_text);};
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(const auto& s:sweeps){
        const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,s.floor+.045,1},{1,s.floor+s.height,-1}}};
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
                if(y>=s.floor-.001 && y<=s.floor+.025){support=true;break;}}
            if(!support)fail(std::string(s.name)+" missing ground support");}
    }
}
struct StandingArea {double x0,z0,x1,z1,floor,height;};
void standing_area(const graphics::RoadRenderMesh& mesh,const StandingArea& s,const std::string& label,double threshold_step=0) {
    using P=std::array<double,3>;
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,s.floor+threshold_step+.045,1},{1,s.floor+s.height,-1}}};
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
            double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);if(y>=s.floor-.004 && y<=s.floor+threshold_step+.004){support=true;break;}}
        check(support,label+" missing tread or landing support");
    }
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
bool surface_point(const graphics::RoadRenderMesh& mesh,const std::array<double,3>& p){
    for(std::size_t t=0;t<mesh.indices.size();t+=3){
        const auto& a=mesh.vertices[mesh.indices[t]].position;const auto& b=mesh.vertices[mesh.indices[t+1]].position;const auto& c=mesh.vertices[mesh.indices[t+2]].position;
        std::array<double,3> ab{},ac{},ap{},normal{};for(unsigned k=0;k<3;++k){ab[k]=b[k]-a[k];ac[k]=c[k]-a[k];ap[k]=p[k]-a[k];}
        for(unsigned k=0;k<3;++k)normal[k]=ab[(k+1)%3]*ac[(k+2)%3]-ab[(k+2)%3]*ac[(k+1)%3];
        const auto dot=[](const auto& l,const auto& r){return l[0]*r[0]+l[1]*r[1]+l[2]*r[2];};
        const double norm=dot(normal,normal);if(norm<1e-16 || std::abs(dot(normal,ap))>.002*std::sqrt(norm))continue;
        const double aa=dot(ab,ab),cc=dot(ac,ac),abac=dot(ab,ac),pa=dot(ap,ab),pc=dot(ap,ac),det=aa*cc-abac*abac;
        const double u=(pa*cc-pc*abac)/det,v=(pc*aa-pa*abac)/det;
        if(u>=-.0001 && v>=-.0001 && u+v<=1.0001)return true;
    }
    return false;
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
        check(item.kind==graphics::residential_props::Kind::Cleaning,"grocery shared property fixture is the authored cleaning set");
        const double c=std::cos(item.heading),sn=std::sin(item.heading);
        const auto world=[&](double x,double y,double z){return std::array<double,3>{item.origin[0]+x*c-z*sn,item.origin[1]+y,item.origin[2]+x*sn+z*c};};
        for(double x:{-.0575,-.035,-.0125})for(double z:{-.16,.04}){
            const auto p=world(x,.0125,z);const double floor=floor_at(p[0],p[2],p[1]+.002);
            check(std::abs(floor-p[1])<.002,"shared cleaning bristle feet touch actual paving triangles");
        }
        for(const auto local:std::array<std::array<double,3>,2>{{{.105,.95,-.06},{.105,.58,.06}}}){
            const auto p=world(local[0],local[1],local[2]);
            check(surface_point(mesh,p),"shared cleaning wall clips contact actual supporting wall");
        }
    }
}
unsigned named_role(const std::string& name){
    if(name.find("[retail:sales]")!=std::string::npos)return 7;
    const std::array<std::string,7> tags{"[retail:open]","[retail:trading]","[retail:closed]","[retail:stored]","[retail:task]","[retail:security]","[retail:sign]"};
    for(unsigned i=0;i<tags.size();++i)if(name.find(tags[i])!=std::string::npos)return i+1;
    return 0;
}
void role_compiler_contract(const assets::AssetDocument& document,const std::filesystem::path& root){
    std::array<unsigned,8> parts{};std::string error;
    for(const auto& object:document.objects){const auto expected=named_role(object.name);++parts[expected];
        auto fixture=document;fixture.objects={object};graphics::RoadRenderMesh mesh;
        check(graphics::build_asset_preview_mesh(root,fixture,mesh,&error),error);
        for(const auto& v:mesh.vertices)check(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==expected && graphics::retail_schedule_index(v.road_profile)==0,"every actual object compiles to its role, fixed schedule and local-coordinate profile: "+object.name);
    }
    if constexpr(reviewed_revision>=4){
        unsigned marked_faces=0;
        for(const auto& object:document.objects){auto fixture=document;fixture.objects={object};graphics::RoadRenderMesh mesh;check(graphics::build_asset_preview_mesh(root,fixture,mesh,&error),error);
            for(const auto& v:mesh.vertices)if((v.road_profile&0xf0000000U)==0x30000000U){++marked_faces;const auto semantic=(v.road_profile>>23U)&7U;
                if(semantic==1 || (reviewed_revision==6 && semantic==3))check(object.name=="Grocery complete original-scale paved lot" && std::abs(v.position[1]-(object.position[1]+object.dimensions[1]*.5F))<.0001F,"wear floor marker confined to real upward lot surface");
                else check(semantic==2 && object.name=="Grocery side wall below window" && std::abs(v.position[0]-(object.position[0]+(object.position[0]<0?-.5F:.5F)*object.dimensions[0]))<.0001F,"wall wear confined to exterior lower plaster faces");
            }
        }check(marked_faces==12,"exactly three original quad faces receive wear metadata without duplicated surfaces");
    }
    for(auto n:parts)check(n>0,"each operational role represented by authored objects");
    for(bool wrong_id:{false,true}){
        auto unrelated=document;if(wrong_id)unrelated.id=assets::make_test_asset_uuid(9876543);else unrelated.provenance="unrelated editor asset";
        graphics::RoadRenderMesh mesh;check(graphics::build_asset_preview_mesh(root,unrelated,mesh,&error),error);
        for(const auto& v:mesh.vertices)check(!graphics::retail_profile(v.road_profile,v.asset_material),"role names cannot activate scheduling on unrelated identity or provenance");
    }
}
void merchandising_role_contract(const assets::AssetDocument& doc,const std::filesystem::path& root){
    unsigned bags=0;std::string error;
    for(const auto& o:doc.objects){if(!o.name.starts_with("Grocery merchandising "))continue;
        const bool banner=o.name.starts_with("Grocery merchandising banner ") || o.name.starts_with("Grocery merchandising connected banner cloth");
        const bool bag=o.name.starts_with("Grocery merchandising clear citrus pair bag") || o.name.starts_with("Grocery merchandising gathered clear bag neck");
        const bool fixture=o.name.starts_with("Grocery merchandising rear shelf grounded-on-counter upright") || o.name.starts_with("Grocery merchandising rear selling shelf");
        check(named_role(o.name)==(banner || bag?1U:fixture?0U:2U),"new portable banner and bags OpenOnly, rearstock Trading, rear fixtures permanent: "+o.name);
        if(o.name.starts_with("Grocery merchandising clear citrus pair bag")){
            ++bags;auto single=doc;single.objects={o};
            for(unsigned lod=0;lod<3;++lod){graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;graphics::RoadRenderMesh mesh;
                if(lod==2)single=assets::photo_building_sites::distant_document(doc),single.objects={o};
                check(graphics::build_asset_preview_mesh(root,single,mesh,&error,limits),error);check(!mesh.vertices.empty(),"clear produce bag survives each production LOD");
                const auto tags=graphics::authored_surface_tags(mesh);for(std::size_t i=0;i<mesh.vertices.size();++i){const auto& v=mesh.vertices[i];check(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==1,"actual front bag receives OpenOnly profile");check(graphics::is_authored_clear_glazing(tags[i],v.road_profile,v.asset_material),"actual retail bag routes through authored transparent glazing");}
                check(!visible_mesh(mesh,12).indices.empty() && visible_mesh(mesh,20.25F).indices.empty() && visible_mesh(mesh,22).indices.empty(),"transparent front bag visible Open and withdrawn Closing/Closed");
            }
        }
    }check(bags==2,"two authored transparent produce bags");
}
void merchandising_supports(const assets::AssetDocument& doc,const graphics::RoadRenderMesh& mesh,float hour){
    auto opaque_support=mesh;opaque_support.indices.clear();const auto tags=graphics::authored_surface_tags(mesh);
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3){const auto vertex=mesh.indices[i];const auto& v=mesh.vertices[vertex];
        if(graphics::retail_role(v.road_profile)==1 && graphics::is_authored_clear_glazing(tags[vertex],v.road_profile,v.asset_material))continue;
        opaque_support.indices.insert(opaque_support.indices.end(),mesh.indices.begin()+i,mesh.indices.begin()+i+3);
    }

    for(const auto& o:doc.objects){if(!o.name.starts_with("Grocery merchandising ") || !graphics::retail_role_visible(named_role(o.name),graphics::retail_state(0,hour)))continue;
        if(o.name.starts_with("Grocery merchandising clear citrus pair bag")){
            const double angle=o.rotation_degrees[0]*std::numbers::pi/180.;
            const double y=o.position[1]-.5*o.dimensions[1]*std::cos(angle),z=o.position[2]-.5*o.dimensions[1]*std::sin(angle);
            check(horizontal_surface(opaque_support,o.position[0],z,y,true),"transparent bag tangent contacts real inclined backing after removing bag surfaces");
        }
        if(o.name.starts_with("Grocery merchandising bag station grounded leg") || o.name.starts_with("Grocery merchandising banner weighted base") || o.name.starts_with("Grocery merchandising rear shelf grounded-on-counter upright")){
            for(double dx:{-.35,0.,.35})for(double dz:{-.35,0.,.35})check(horizontal_surface(mesh,o.position[0]+dx*o.dimensions[0],o.position[2]+dz*o.dimensions[2],o.position[1]-.5*o.dimensions[1],true),"merchandising loadbearing feet contact actual ground or counter: "+o.name);
        }
        if(o.name.starts_with("Grocery merchandising bag crate floor") || o.name.starts_with("Grocery merchandising bagged citrus contents") || o.name.starts_with("Grocery merchandising rear stocked colour bin") || o.name.starts_with("Grocery merchandising banner mast")){
            for(double dx:{-.3,0.,.3})for(double dz:{-.3,0.,.3})check(horizontal_surface(mesh,o.position[0]+dx*o.dimensions[0],o.position[2]+dz*o.dimensions[2],o.position[1]-.5*o.dimensions[1],true),"merchandising stock or mast has real bearing surface: "+o.name);
        }
    }
}
void market_supports(const assets::AssetDocument& doc,const graphics::RoadRenderMesh& mesh,float hour){
    for(const auto& o:doc.objects){if(!o.name.starts_with("Grocery market "))continue;
        const auto expected=o.name.starts_with("Grocery market crate ") && o.position[0]<0?1U:2U;
        check(named_role(o.name)==expected,"crate supports follow their stock state and basket trolley trades Open/Closing");
        if(!graphics::retail_role_visible(expected,graphics::retail_state(0,hour)))continue;
        if(o.name.starts_with("Grocery market crate loadbearing body")){
            for(double dx:{-.35,0.,.35})for(double dz:{-.35,0.,.35})check(horizontal_surface(mesh,o.position[0]+dx*o.dimensions[0],o.position[2]+dz*o.dimensions[2],o.position[1]-.5*o.dimensions[1],true),"reusable loadbearing crate rests on paving or previous crate");
        }
        if(o.name.starts_with("Grocery market basket trolley caster wheel"))check(horizontal_surface(mesh,o.position[0],o.position[2],o.position[1]-.5*o.dimensions[0],true),"basket caster contacts actual paving");
        if(o.name.starts_with("Grocery market stacked basket floor")){
            for(double dx:{-.15,.15})for(double dz:{-.17,.17})check(horizontal_surface(mesh,o.position[0]+dx,o.position[2]+dz,o.position[1]-.5*o.dimensions[1],true),"stacked basket floor has actual chassis or four lower rim contacts");
        }
    }
    if(hour==12){for(const auto point:std::array<std::array<double,3>,2>{{{-1.24,.26,2.54},{.99,.74,1.48}}})check(horizontal_surface(mesh,point[0],point[2],point[1],true),"original produce deck reaches replacement loadbearing crate top");}
}
void operation_mesh_contract(const assets::AssetDocument& doc,const graphics::RoadRenderMesh& mesh,const std::filesystem::path&){
    std::array<std::size_t,8> raw{};
    for(std::size_t t=0;t<mesh.indices.size();t+=3){const auto& v=mesh.vertices[mesh.indices[t]];if(graphics::retail_profile(v.road_profile,v.asset_material)){
        check(graphics::retail_schedule_index(v.road_profile)==0,"all grocery triangles keep store-type schedule0");++raw[graphics::retail_role(v.road_profile)];}}
    for(auto n:raw)check(n>0,"all eight operational roles survive production LOD");
    std::array<unsigned,8> luminous{};for(const auto& v:mesh.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material) && ((v.road_flags>>16U)&255U)>0)++luminous[graphics::retail_role(v.road_profile)];
    check(luminous[5]>0 && luminous[7]>0 && graphics::retail_light_factor(5,2)>.0F && graphics::retail_light_factor(7,2)==0,"Closing keeps task circuit and switches off actual sales/sign circuit");
    for(const float hour:{12.F,20.25F,22.F}){
        const auto visible=visible_mesh(mesh,hour);if constexpr(reviewed_revision>=5)merchandising_supports(doc,visible,hour);if constexpr(reviewed_revision==6)market_supports(doc,visible,hour);std::array<std::size_t,8> counts{};
        for(std::size_t t=0;t<visible.indices.size();t+=3){const auto& v=visible.vertices[visible.indices[t]];if(graphics::retail_profile(v.road_profile,v.asset_material))++counts[graphics::retail_role(v.road_profile)];}
        for(unsigned role:{0U,5U,6U,7U})check(counts[role]==raw[role],"shell and physical lamp/sign geometry survive all clock states");
        check(counts[1]==(hour==12?raw[1]:0),"complete front stock exists only Open");
        check(counts[2]==(hour==22?0:raw[2]),"interior trading stock withdraws only Closed");
        check(counts[3]==(hour==22?raw[3]:0),"closed shutter and folded stands use Closed state");
        check(counts[4]==(hour==12?0:raw[4]),"stored crates replace front stock during Closing and Closed");
        standing_area(visible,{1.49,-2.6,2.19,2.8,.12,2.0},"all-state external service route");
        if(hour!=22)standing_area(visible,{-.55,-1.5,.55,2.9,.12,2.25},"Open/Closing actual customer and staff aisle");
        else {bool blocked=false;try{standing_area(visible,{-.55,1.35,.55,1.50,.12,2.1},"Closed shutter barrier");}catch(const std::runtime_error&){blocked=true;}check(blocked,"Closed actual shutter blocks entrance");}
        if(hour!=12){
            standing_area(visible,{-1.78,2.3,-.70,2.84,.12,1.6},"front left trading display completely withdrawn");
            standing_area(visible,{.60,2.15,1.42,2.79,.12,1.6},"front right trading display completely withdrawn");
            for(const auto& o:doc.objects){
                if(o.name.starts_with("Grocery operations folded stand grounded leg") && (hour==22 || named_role(o.name)==4)){
                    for(double dx:{-.4,0.,.4})for(double dz:{-.4,0.,.4})check(horizontal_surface(visible,o.position[0]+dx*o.dimensions[0],o.position[2]+dz*o.dimensions[2],o.position[1]-.5*o.dimensions[1],true),"stored folded stand actual ground support");
                }
                if(o.name.starts_with("Grocery operations stored crate floor"))for(double dx:{-.34,.34})for(double dz:{-.20,.20})
                    check(horizontal_surface(visible,o.position[0]+dx,o.position[2]+dz,o.position[1]-.5*o.dimensions[1],true),"stored crate corners supported by pavement or lower crate rim");
            }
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
    // Respect production minimum_frontage=10 and minimum_area=120. A deep
    // 10x13 commercial parcel keeps the original small shop eligible without
    // invoking the broad-street-wall coverage filter or changing global policy.
    const building::ParcelFootprint footprint{30,30,std::min(32.,std::max(10.,double(g.footprint_width)+.2)),std::max(13.,double(g.footprint_depth)+1),.37};
    std::uint64_t seed=0;
    for(std::uint64_t candidate=1;candidate<1024 && !seed;++candidate) {
        const auto pick=catalog.select(g.use,g.density,g.level,float(footprint.width),float(footprint.depth),candidate,30,30);
        if(pick && pick->revision==catalog.assets()[8].revision)seed=candidate;
    }
    check(seed!=0,"new plan reachable on a larger natural parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Commercial,1,1,1,0,building::DevelopmentDensity::Low});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Commercial;
    prototype.use_shares={};prototype.use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)]=1.;
    prototype.floor_count=2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::Low;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);
    if(asset.revision!=catalog.assets()[8].revision){auto saved=world.capture_persistent_state();check(!saved.asset_bindings.empty(),"natural current fixture binding");saved.asset_bindings.front().revision=asset.revision;saved.metrics.state_hash=0;check(world.restore_persistent_state(saved),"restore archived natural binding");}
    const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    check(world.validate_invariants() && world.buildings().front().use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)]==1.,"natural commercial shares and world invariants");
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
        const auto scene=drain();check(scene->tiles.size()==1,"one authored grocery dressing tile");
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
        check(grounding.valid,"shared-prop world terrain supports grocery");context.photo_detached_house_height=grounding.placement_height;
        const float ground=float(terrain.sample_render_height(parcel.footprint.center_x,parcel.footprint.center_z));
        check(graphics::photo_detached_lot::plan(parcel,context,ground).size()==graphics::photo_detached_lot::layout(slot).size(),
            "authored cleaning set survives production ground plan");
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
void clock_mesh_reuse(const building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog,const std::filesystem::path& root){
    graphics::RoadRenderMesh before,after;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
    const auto initial_start=std::chrono::steady_clock::now();
    check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,before,&metrics,&error),error);
    const auto initial_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-initial_start).count();
    const auto immutable=before;const auto state_hash=world.metrics().state_hash;
    std::uint64_t visible_triangle_sum=0;unsigned changes=0,previous=graphics::retail_shadow_signature(0);
    const auto start=std::chrono::steady_clock::now();
    for(unsigned minute=0;minute<=1440;++minute){const float hour=float(minute)/60.F;
        visible_triangle_sum+=visible_mesh(before,hour).indices.size()/3;
        const auto signature=graphics::retail_shadow_signature(hour);if(signature!=previous)++changes;previous=signature;
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    same_mesh(before,immutable,"one-day decoder uses fixed production vertices without mutation");
    check(world.metrics().state_hash==state_hash && changes==3,"render-only clock does not change gameplay state and has three schedule transitions");
    const auto endpoint_start=std::chrono::steady_clock::now();
    check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1441,after,&metrics,&error),error);
    const auto endpoint_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-endpoint_start).count();
    same_mesh(before,after,"production geometry and encoded roles unchanged at day endpoints");
    std::cout<<"  clock_state_updates=1441 shadow_transitions="<<changes<<" filtered_triangle_checksum="<<visible_triangle_sum
        <<" initial_fixture_mesh_build_ms="<<initial_ms<<" endpoint_cached_mesh_call_ms="<<endpoint_ms<<" fixed_mesh_decode_ms="<<elapsed<<" endpoint_mesh_build_calls=2 builds_inside_clock_loop=0 (CPU reuse fixture, not native frame profiler)\n";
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
        for(const auto& v:mesh.vertices)check(!graphics::retail_profile(v.road_profile,v.asset_material),"construction proxy never receives completed-store operation visibility");
        double height=0;for(const auto& v:mesh.vertices)height=std::max(height,double(v.position[1]));
        std::cout<<"  construction tick="<<tick<<" height="<<height<<std::endl;
        // A temporary 8m crane can be taller than the final small grocery and
        // remain fixed across early phases; compare the actual staged geometry.
        check(!same_geometry(mesh,completed) && !same_geometry(mesh,previous),"construction stage changes and never substitutes completed Far");
        previous=std::move(mesh);
    }
}
void catalog_archive_lifecycle(const assets::GrowableBuildingCatalog& catalog) {
    struct Snapshot {assets::AssetRevision revision;std::uint64_t current_hash,old_hash;};
    std::vector<Snapshot> snapshots;
    for(auto slot:std::array<std::size_t,1>{8}){const auto& a=catalog.assets()[slot];
        const auto* old=catalog.resolve({a.revision.id,2});check(old!=nullptr,"initial revision2 exists");
        snapshots.push_back({a.revision,assets::deterministic_hash(a.document),assets::deterministic_hash(*old)});}
    const auto retained=[&](const assets::GrowableBuildingCatalog& candidate,const std::string& label){
        check(candidate.size()==catalog.size(),label+" catalog size");
        for(const auto& saved:snapshots){const auto* old=candidate.resolve({saved.revision.id,2});
            const auto* current=candidate.resolve(saved.revision);
            check(old && assets::deterministic_hash(*old)==saved.old_hash,label+" immutable old geometry lot and palette");
            check(current && assets::deterministic_hash(*current)==saved.current_hash,label+" current document preserved");}}
    ;
    auto copied=catalog;retained(copied,"copy construction");
    auto moved=std::move(copied);retained(moved,"move construction");
    copied=moved;retained(copied,"copy assignment");
    assets::GrowableBuildingCatalog assigned;assigned=std::move(copied);retained(assigned,"move assignment");
    assets::PublishedAssetCatalog empty;assigned.append(empty);retained(assigned,"append empty published catalog");
    assigned.reset_to_builtins();retained(assigned,"second builtin reset");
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
            // FarBase currently renders the same certified compact shell as CompactBase.
            auto expected_document=resolved.document;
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
                if(!semantic)continue;
                ++architectural;
                check(std::equal(reference.color,reference.color+4,actual.vertices[v].color),
                    "same-world Near Compact Far semantic architectural color matches saved resolved palette");
            }
            check(walls>=24 && architectural>=walls,"resolved wall palette assertion covers actual geometry");
        }
    }
    check(world.restore_persistent_state(original),"restore original world after palette cache exercise");
}
void wear_geometry_parity(const assets::AssetDocument& current,const assets::AssetDocument& archived,const std::filesystem::path& root){
    std::vector<std::uint64_t> seeds;for(const auto& appearance:current.appearances){std::uint64_t seed=1;while(seed<65536 && assets::select_asset_appearance(current,seed)->id!=appearance.id)++seed;check(seed<65536,"wear palette reachable by saved seed");seeds.push_back(seed);}
    for(const auto seed:seeds)for(unsigned lod=0;lod<4;++lod){
        auto now=assets::resolve_asset_appearance(current,seed).document;
        auto old=assets::resolve_asset_appearance(archived,seed).document;
        graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;limits.facade_detail_only=lod==2;
        if(lod==3){now=assets::photo_building_sites::distant_document(now);old=assets::photo_building_sites::distant_document(old);}
        graphics::RoadRenderMesh a,b;std::string error;
        check(graphics::build_asset_preview_mesh(root,now,a,&error,limits),error);check(graphics::build_asset_preview_mesh(root,old,b,&error,limits),error);
        check(a.vertices.size()==b.vertices.size() && a.indices==b.indices && a.structural_values==b.structural_values,"wear adds no vertices triangles overlays or structural change");
        std::array<unsigned,3> changed{};
        for(std::size_t i=0;i<a.vertices.size();++i){const auto& x=a.vertices[i];const auto& y=b.vertices[i];
            check(std::equal(x.position,x.position+3,y.position) && std::equal(x.color,x.color+4,y.color) && std::equal(x.road_coordinates,x.road_coordinates+2,y.road_coordinates),"wear preserves actual geometry palette and UV");
            check(x.road_flags==y.road_flags && x.asset_material==y.asset_material,"wear adds no material render flags texture binding or draw classification");
            if(x.road_profile!=y.road_profile){check((x.road_profile&0xf0000000U)==0x30000000U && graphics::retail_role(x.road_profile)==0 && graphics::retail_role(y.road_profile)==0,"only static surfaces gain wear metadata");
                const auto semantic=(x.road_profile>>23U)&7U;check(semantic==1 || semantic==2,"only floor and wall wear semantics");++changed[semantic];
                check((x.road_profile&0x07ffffffU)==((y.road_profile&0x07ffffffU)|(semantic<<23U)),"wear retains quantized local coordinates and schedule");
            }
        }
        if(lod!=2)check(changed[1]>0 && changed[2]>0,"floor and wall wear survives production LOD and saved palette seed");
        for(float hour:{12.F,20.25F,22.F})check(visible_mesh(a,hour).indices==visible_mesh(b,hour).indices,"wear leaves all three operational-state visibility topologies unchanged");
    }
}
bool merchandising_changed_original(const assets::AssetObject& object){
    const auto& n=object.name;const auto x=object.position[0],z=object.position[2];
    return (n.starts_with("Grocery Japanese matched produce price") && ((x<0 && z>1.9F)||(x>0 && z<1.F))) ||
        n.starts_with("Grocery photographic rear wall") ||
        ((n.starts_with("Grocery crate low front lip") || n.starts_with("Grocery crate supported high rear rim") || n.starts_with("Grocery crate side rim")) && x>0 && z>1.F && z<1.9F);
}
void merchandising_preservation(const assets::AssetDocument& current,const assets::AssetDocument& archived,const std::filesystem::path& root){
    check(current.objects.size()>archived.objects.size(),"merchandising adds authored objects");
    for(const auto& appearance:current.appearances){std::uint64_t seed=1;while(seed<65536 && assets::select_asset_appearance(current,seed)->id!=appearance.id)++seed;
        check(seed<65536,"merchandising palette reachable by saved seed");
        for(unsigned lod=0;lod<4;++lod){auto now=assets::resolve_asset_appearance(current,seed).document;auto old=assets::resolve_asset_appearance(archived,seed).document;
            graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;limits.facade_detail_only=lod==2;
            if(lod==3){now=assets::photo_building_sites::distant_document(now);old=assets::photo_building_sites::distant_document(old);}
            std::vector<assets::AssetObject> kept_old,kept_now;
            for(const auto& object:old.objects)if(!merchandising_changed_original(object)){
                const auto found=std::find_if(now.objects.begin(),now.objects.end(),[&](const auto& candidate){return candidate.id==object.id;});
                check(found!=now.objects.end(),"merchandising retains every unaffected original object");kept_old.push_back(object);kept_now.push_back(*found);
            }
            check(!kept_old.empty(),"preservation covers unaffected original objects");old.objects=std::move(kept_old);now.objects=std::move(kept_now);
            graphics::RoadRenderMesh a,b;std::string error;check(graphics::build_asset_preview_mesh(root,now,a,&error,limits),error);check(graphics::build_asset_preview_mesh(root,old,b,&error,limits),error);
            same_mesh(a,b,"merchandising preserves all unaffected original geometry material UV operational role lighting and wear vertices");
        }
    }
}
void market_produce_preservation(const assets::AssetDocument& current,const assets::AssetDocument& archived,const std::filesystem::path& root){
    const auto produce=[](const auto& o){return o.name.starts_with("Grocery loose ") || o.name.starts_with("Grocery photographic produce square subtray") || o.name.starts_with("Grocery inclined continuous tray backing") || o.name.starts_with("Grocery supported display deck");};
    for(const auto& appearance:current.appearances){std::uint64_t seed=1;while(seed<65536 && assets::select_asset_appearance(current,seed)->id!=appearance.id)++seed;check(seed<65536,"market palette seed reachable");
        for(unsigned lod=0;lod<4;++lod){auto now=assets::resolve_asset_appearance(current,seed).document;auto old=assets::resolve_asset_appearance(archived,seed).document;
            graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;limits.facade_detail_only=lod==2;
            if(lod==3){now=assets::photo_building_sites::distant_document(now);old=assets::photo_building_sites::distant_document(old);}
            std::vector<assets::AssetObject> kept_now,kept_old;
            for(const auto& o:old.objects)if(produce(o)){const auto found=std::find_if(now.objects.begin(),now.objects.end(),[&](const auto& p){return p.name==o.name && p.position==o.position;});check(found!=now.objects.end(),"market retains original produce and atlas support object");kept_old.push_back(o);kept_now.push_back(*found);}
            check(!kept_old.empty(),"market produce preservation has actual coverage");old.objects=std::move(kept_old);now.objects=std::move(kept_now);
            graphics::RoadRenderMesh a,b;std::string error;check(graphics::build_asset_preview_mesh(root,now,a,&error,limits),error);check(graphics::build_asset_preview_mesh(root,old,b,&error,limits),error);
            same_mesh(a,b,"market preserves original produce shapes atlas UV colors role metadata and display backing across palettes and LODs");
        }
    }
}
void market_rim_contract(const assets::AssetDocument& doc,const std::filesystem::path& root){
    unsigned rims=0;std::string error;
    for(const auto& o:doc.objects){const bool side=o.name.starts_with("Grocery market basket exterior side rim"),end=o.name.starts_with("Grocery market basket exterior end rim");if(!side&&!end)continue;++rims;
        std::array<double,3> contact{o.position[0],o.position[1],o.position[2]};
        if(side)contact[0]+=o.position[0]<-1.98F?o.dimensions[0]*.5:-o.dimensions[0]*.5;
        else contact[2]+=o.position[2]<1.90F?o.dimensions[2]*.5:-o.dimensions[2]*.5;
        for(unsigned lod=0;lod<3;++lod){auto d=lod==2?assets::photo_building_sites::distant_document(doc):doc;d.objects={o};graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;graphics::RoadRenderMesh rim;
            check(graphics::build_asset_preview_mesh(root,d,rim,&error,limits),error);check(surface_point(rim,contact),"actual rim mesh retains inward attachment surface in every LOD");
            d.objects.clear();for(const auto& wall:doc.objects)if(wall.name.starts_with("Grocery market stacked basket side")||wall.name.starts_with("Grocery market stacked basket end"))d.objects.push_back(wall);
            graphics::RoadRenderMesh walls;check(graphics::build_asset_preview_mesh(root,d,walls,&error,limits),error);check(surface_point(walls,contact),"rim inner surface touches an actual independent basket wall");
        }
        for(const auto& deck:doc.objects)if(deck.name.starts_with("Grocery supported display deck")){
            bool intersects=true;for(unsigned axis=0;axis<3;++axis)intersects&=std::min(o.position[axis]+o.dimensions[axis]*.5F,deck.position[axis]+deck.dimensions[axis]*.5F)-std::max(o.position[axis]-o.dimensions[axis]*.5F,deck.position[axis]-deck.dimensions[axis]*.5F)>.00001F;
            check(!intersects,"basket rim never intrudes into existing produce deck");
        }
    }check(rims==12,"three baskets retain twelve connected exterior rim pieces");
}
void market_lettering_contract(const assets::AssetDocument& doc,const std::filesystem::path& root){
    namespace lettering=assets::grocery_market_lettering;
    const auto labels=lettering::labels(doc);check(labels.size()==17,"six product and price pairs plus five banner labels");
    for(const auto text:std::array<std::u32string_view,12>{U"小松菜",U"にんじん",U"キャベツ",U"トマト",U"みかん",U"じゃがいも",U"120円",U"180円",U"250円",U"198円",U"298円",U"199円"})check(std::count_if(labels.begin(),labels.end(),[&](const auto& label){return label.text==text;})==1,"all six original product names and numeric prices remain exact and unique");
    unsigned open=0,trading=0;std::size_t quads=0;
    for(const auto& label:labels){open+=label.operational_role==1;trading+=label.operational_role==2;quads+=lettering::quad_count(label);for(auto c:label.text)check(lettering::glyph(c)!=nullptr,"every displayed Japanese/price character has real glyph coverage");}
    check(open==9 && trading==8,"banner/front prices OpenOnly, remaining price cards Trading");check(quads>1000 && quads*4<6000,"actual glyph ink has bounded production geometry");
    std::string error;graphics::RoadRenderMesh glyphs;check(lettering::append(doc,glyphs,{},&error),error);check(glyphs.vertices.size()==quads*4 && glyphs.indices.size()==quads*6,"glyph quad count matches actual compiled ink");
    const auto facing=[&](const auto& mesh){std::size_t vertex=0;
        for(const auto& label:labels){const auto right=lettering::rotate({-1,0,0},label.rotation),up=lettering::rotate({0,1,0},label.rotation),normal=lettering::rotate({0,0,1},label.rotation);
            const auto dot=[](const auto& a,const auto& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
            for(std::size_t q=0;q<lettering::quad_count(label);++q,vertex+=4){const auto& a=mesh.vertices[vertex];const auto& b=mesh.vertices[vertex+1];const auto& d=mesh.vertices[vertex+3];std::array<float,3> ab{},ad{};
                for(unsigned axis=0;axis<3;++axis){ab[axis]=b.position[axis]-a.position[axis];ad[axis]=d.position[axis]-a.position[axis];}
                check(dot(ab,right)>0 && dot(ad,up)>0,"glyph ink follows native screen-right negativeX and positiveY without mirroring");
                const std::array<float,3> front{ad[1]*ab[2]-ad[2]*ab[1],ad[2]*ab[0]-ad[0]*ab[2],ad[0]*ab[1]-ad[1]*ab[0]};check(dot(front,normal)>0,"glyph winding faces its supporting paper front");
            }
        }
    };facing(glyphs);
    auto mirrored=glyphs;for(auto& v:mirrored.vertices)v.position[0]=-v.position[0];bool caught=false;try{facing(mirrored);}catch(const std::runtime_error&){caught=true;}check(caught,"glyph orientation check rejects mirrored actual ink negative fixture");
    graphics::RoadRenderMesh baseline;
    for(unsigned lod=0;lod<3;++lod){auto d=lod==2?assets::photo_building_sites::distant_document(doc):doc;graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;
        graphics::RoadRenderMesh mesh;check(graphics::build_asset_preview_mesh(root,d,mesh,&error,limits),error);check(mesh.vertices.size()>=glyphs.vertices.size(),"production LOD retains all glyph ink");
        const auto offset=mesh.vertices.size()-glyphs.vertices.size();for(std::size_t i=0;i<glyphs.vertices.size();++i){const auto& a=mesh.vertices[offset+i];const auto& b=glyphs.vertices[i];
            check(std::equal(a.position,a.position+3,b.position) && std::equal(a.color,a.color+4,b.color) && a.road_profile==b.road_profile && a.road_flags==b.road_flags && a.asset_material==b.asset_material,"actual production LOD retains unmirrored label ink, colors, state and opaque material");
        }if(lod==0)baseline=std::move(mesh);
    }
    for(float degrees:{0.F,90.F,180.F,270.F}){auto d=doc;d.transform.orientation_degrees=degrees;graphics::RoadRenderMesh rotated;check(graphics::build_asset_preview_mesh(root,d,rotated,&error),error);
        check(rotated.vertices.size()==baseline.vertices.size(),"document orientation preserves glyph topology");const double angle=degrees*std::numbers::pi/180.;
        for(std::size_t i=baseline.vertices.size()-glyphs.vertices.size();i<baseline.vertices.size();++i){const auto& a=baseline.vertices[i].position;const auto& b=rotated.vertices[i].position;
            check(std::abs(b[0]-(a[0]*std::cos(angle)-a[2]*std::sin(angle)))<.0002 && std::abs(b[2]-(a[0]*std::sin(angle)+a[2]*std::cos(angle)))<.0002 && std::abs(b[1]-a[1])<.0002,"document quarter-turns keep glyphs attached with same transform as card");
        }
    }
    std::cout<<"  lettering_labels="<<labels.size()<<" glyph_quads="<<quads<<" glyph_vertices="<<glyphs.vertices.size()<<" orientations_checked=4\n";
}
void inspect_grocery(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal) {
    const auto slot=std::array<std::size_t,1>{8}[ordinal];
    const assets::AssetRevision wanted{catalog.assets()[slot].revision.id,reviewed_revision};
    const auto* explicit_document=catalog.resolve(wanted);check(explicit_document!=nullptr,"explicit reviewed revision resolves");
    const assets::PublishedBuildingAsset a{wanted,*explicit_document};const auto& d=a.document;const auto& g=d.growable;
    const bool is_current=a.revision==catalog.assets()[slot].revision;
    const std::array<double,2> dimensions{4.5,6.0};
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==reviewed_revision && d.revision==0,"stable UUID/new immutable revision");
    check(assets::photo_building_sites::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    if constexpr(reviewed_revision==4){const auto* previous=catalog.resolve({a.revision.id,3});check(previous && assets::deterministic_hash(*previous)==945709188779921004ULL,"exact immutable revision3 document");wear_geometry_parity(d,*previous,root);}
    if constexpr(reviewed_revision==5){const auto* previous=catalog.resolve({a.revision.id,4});check(previous && assets::deterministic_hash(*previous)==1033981243860193549ULL,"exact immutable revision4 document");merchandising_preservation(d,*previous,root);}
    if constexpr(reviewed_revision==6){const auto* previous=catalog.resolve({a.revision.id,5});check(previous && assets::deterministic_hash(*previous)==3251828457918223303ULL,"exact immutable revision5 document");market_produce_preservation(d,*previous,root);}
    check(g.use==assets::GrowableBuildingUse::Commercial && g.density==assets::GrowableBuildingDensity::Low && g.level==1,"commercial low density and level 1 preserved");
    auto altered=d;altered.transform.size=.9F;check(!assets::photo_building_sites::owns_lot(altered),"edited transform cannot borrow canonical site policy");
    altered=d;altered.asset_type=assets::AssetBuilderType::Prop;check(!assets::photo_building_sites::owns_lot(altered),"prop metadata cannot borrow canonical grocery site policy");
    altered=d;altered.growable.road_frontage=4.4F;check(!assets::photo_building_sites::owns_lot(altered),"edited road frontage cannot borrow canonical grocery site policy");
    const auto* old=catalog.resolve({a.revision.id,2});
    check(old && assets::deterministic_hash(*old)==15913495342470678745ULL,"immutable GCC baseline revision2 document including old lot and palette");
    check(assets::photo_building_sites::owns_lot(*old),"revision2 binding retains complete-site policy");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,2})),"archive excluded from new construction");
    const auto filename=slug(d.name);
    // Parallel review targets must not atomically replace shared source projects.
    const auto roundtrip=output/("editor-roundtrip-revision"+std::to_string(reviewed_revision));
    std::filesystem::create_directories(roundtrip);
    const auto project=roundtrip/(filename+".massetproj");
    check(assets::save_document(project,d,&error),error);
    check(assets::save_document(roundtrip/(filename+"-revision2.massetproj"),*old,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(project,decoded,&error) &&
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
    check(selected==is_current,"only current revision reachable through natural selection");
    check(bool(building::find_direct_building(catalog,building::direct_building_key(a.revision)))==is_current,"only current revision appears in paid construction menu");
    natural_binding(catalog,a,root);
    graphics::RoadRenderMesh near,compact,detail,far,before;
    check(graphics::build_asset_preview_mesh(root,d,near,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,d,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,d,detail,&error,limits),error);
    check(near.indices.size()==compact.indices.size()+detail.indices.size(),"complementary near/compact/detail");
    check(graphics::build_asset_preview_mesh(root,assets::photo_building_sites::distant_document(d),far,&error),error);
    check(near.vertices.size()<18000 && far.vertices.size()<18000,"expanded geometry budgets");
    check(d.objects.size()<=512,"editable object budget");
    check(d.appearances.size()==3,"coherent authored finish variants");
    for(const auto& appearance:d.appearances) {
        auto painted=d;
        for(const auto& change:appearance.overrides) {
            check(change.slot<painted.materials.size(),"valid semantic palette slot");
            check((d.materials[change.slot].name.starts_with("Architectural ") || d.materials[change.slot].name=="Grocery restrained wall wear v4") && d.materials[change.slot].base_color[3]==1 && d.materials[change.slot].alpha_mode==assets::AssetAlphaMode::Opaque &&
                d.materials[change.slot].emission==0 && change.material.emission==0,"palette cannot recolor glazing or emission");
            painted.materials[change.slot]=change.material;
        }
        graphics::RoadRenderMesh palette_mesh;
        check(graphics::build_asset_preview_mesh(root,painted,palette_mesh,&error),error);
        export_mesh(palette_mesh,output/("grocery-"+std::to_string(slot)+"-palette-"+appearance.id+".mesh"));
        const auto distant=assets::photo_building_sites::distant_document(painted);
        for(std::size_t m=0;m<painted.materials.size();++m)
            check(distant.materials[m].base_color==painted.materials[m].base_color && distant.materials[m].texture==painted.materials[m].texture,"far preserves resolved finish");
    }
    inspect(near,width,depth);inspect(far,width,depth);
    circulation(slot,near);circulation(slot,compact);circulation(slot,far);
    prop_support(slot,near);prop_support(slot,compact);
    role_compiler_contract(d,root);
    if constexpr(reviewed_revision>=5)merchandising_role_contract(d,root);
    if constexpr(reviewed_revision==6){market_lettering_contract(d,root);market_rim_contract(d,root);}
    operation_mesh_contract(d,near,root);operation_mesh_contract(d,compact,root);
    operation_mesh_contract(assets::photo_building_sites::distant_document(d),far,root);
    auto always_closed=near;
    for(auto& v:always_closed.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==3)v.road_profile&=~(7U<<23U);
    bool shutter_leak=false;try{circulation(slot,always_closed);}catch(const std::runtime_error&){shutter_leak=true;}
    check(shutter_leak,"lost shutter role makes Open aisle physically blocked negative fixture");
    auto leaked_display=near;
    for(auto& v:leaked_display.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==1)v.road_profile&=~(7U<<23U);
    bool stock_leak=false;try{standing_area(visible_mesh(leaked_display,20.25F),{-1.78,2.3,-.70,2.84,.12,1.6},"leaked front display fixture");}catch(const std::runtime_error&){stock_leak=true;}
    check(stock_leak,"lost front display role leaves physical stock in Closing forecourt negative fixture");
    // Negative fixtures prove these route checks reject blocked and unsupported paths.
    auto blocked=near;const float entry=0.F;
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

    if constexpr(reviewed_revision==6){
        for(unsigned lod=0;lod<3;++lod){auto testdoc=lod==2?assets::photo_building_sites::distant_document(d):d;
            std::erase_if(testdoc.objects,[](const auto& o){return o.name.starts_with("Grocery rear closed service door") || o.name=="Grocery rear service door pull";});
            graphics::AssetPreviewLimits aperture_limits;aperture_limits.compact_facade_panels=lod==1;graphics::RoadRenderMesh aperture;
            check(graphics::build_asset_preview_mesh(root,testdoc,aperture,&error,aperture_limits),error);
            standing_area(visible_mesh(aperture,12),{.07,-2.25,.83,-1.85,.12,1.95},"rear glazed leaf group removed leaves real service aperture");
        }
    }
    if constexpr(reviewed_revision>=5){auto floating=d;const auto mast=std::find_if(floating.objects.begin(),floating.objects.end(),[](const auto& o){return o.name.starts_with("Grocery merchandising banner mast");});
        check(mast!=floating.objects.end(),"floating mast negative fixture source");mast->position[1]+=.08F;graphics::RoadRenderMesh floating_mesh;
        check(graphics::build_asset_preview_mesh(root,floating,floating_mesh,&error),error);bool caught=false;
        try{merchandising_supports(floating,visible_mesh(floating_mesh,12),12);}catch(const std::runtime_error&){caught=true;}
        check(caught,"actual support probe rejects disconnected banner mast negative fixture");
    }
    const auto spec=*building::direct_building_spec(a);
    check(spec.photo_palette_variation,"direct construction cycles coherent wall finishes");
    check(spec.width==width && spec.depth==depth && spec.completed_photo_detached==static_cast<int>(slot),"direct reservation matches authored site");
    std::uint64_t preview_seed=17;
    while(assets::select_asset_appearance(d,preview_seed)->id!=d.appearances.front().id)++preview_seed;
    for(const double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);int charges=0;
        const building::ParcelFootprint footprint{0,0,width,depth,rotation};
        const auto& place_asset=catalog.assets()[slot];
        const auto place_spec=*building::direct_building_spec(place_asset);
        const auto place=[&](double quote,bool pay) {
            return building::commit_direct_building(world,catalog,building::direct_building_key(place_asset.revision),
                footprint,0,1,1,1,quote,100000,1,[]{return true;},[&](double){++charges;return pay;},preview_seed);
        };
        check(!place(place_spec.base_cost+1,true).id && charges==0,"stale quote does not charge");
        const auto prepayment=world.capture_persistent_state();
        const auto next_seed=world.direct_building_variation_seed(a.revision);
        check(!place(place_spec.base_cost,false).id && world.buildings().empty() &&
            world.metrics().state_hash==prepayment.metrics.state_hash && world.direct_building_variation_seed(a.revision)==next_seed,"failed payment preserves state and palette sequence");
        const auto ref=place(place_spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct world invariants");
        if(!is_current){auto historical=world.capture_persistent_state();historical.asset_bindings.front().revision=a.revision;historical.metrics.state_hash=0;check(world.restore_persistent_state(historical),"restore explicit archived placement fixture");}
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save codec");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"new revision restored");
        if(rotation==0){construction(catalog,saved,root);asynchronous(world,catalog,root);palette_world_restore(world,catalog,a,saved,root);clock_mesh_reuse(world,catalog,root);}
        check(saved.buildings.front().variation_seed==preview_seed,"fixed appearance seed saved");
        const auto ghost=assets::resolve_asset_appearance(d,preview_seed);
        const auto committed=assets::resolve_asset_appearance(d,world.find(ref)->variation_seed);
        const auto restored=assets::resolve_asset_appearance(d,loaded.find(ref)->variation_seed);
        check(assets::deterministic_hash(ghost.document)==assets::deterministic_hash(committed.document) &&
            assets::deterministic_hash(ghost.document)==assets::deterministic_hash(restored.document),"frozen ghost committed and restored appearance match");
        // Reproduce the native placement ghost assembly (main.cpp): resolved
        // production preview + original offsets + the same authored prop planner.
        graphics::RoadRenderMesh ghost_mesh;
        check(graphics::build_asset_preview_mesh(root,ghost.document,ghost_mesh,&error),error);
        for(auto& vertex:ghost_mesh.vertices){vertex.position[0]+=float(spec.offset_x);vertex.position[2]+=float(spec.offset_z);}
        building::ParcelRecord ghost_lot;ghost_lot.footprint={0,0,width,depth,0};
        graphics::ParcelLifeDressingContext ghost_context;ghost_context.photo_detached_index=int(slot);
        ghost_context.photo_detached_house_height=0.F;ghost_context.building_occupancy=ghost_lot.footprint;
        ghost_mesh.structural_values.resize(ghost_mesh.vertices.size(),0);
        check(graphics::photo_detached_lot::append(ghost_mesh,ghost_lot,ghost_context,0,preview_seed)>0,"placement ghost includes shared supported props");
        const auto charged=charges;check(!place(place_spec.base_cost,true).id && charges==charged,"collision rejects without charging");
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,2};legacy.metrics.state_hash=0;
        const auto legacy_spec=*building::direct_building_spec({{a.revision.id,2},*old});
        legacy.parcels.front().footprint.width=legacy_spec.width;legacy.parcels.front().footprint.depth=legacy_spec.depth;
        legacy.parcels.front().area=legacy_spec.width*legacy_spec.depth;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==2,"old revision restored");
        if(rotation==0) {
            graphics::RoadRenderMesh old_runtime;graphics::GrowableBuildingMeshMetrics old_metrics;
            check(graphics::build_growable_building_mesh(loaded,catalog,root,nullptr,1,old_runtime,&old_metrics,&error),error);
            check(old_metrics.authored_buildings==1,"legacy runtime lot still renders");
            graphics::ParcelLifeDressingContext legacy_context;legacy_context.photo_detached_index=8;legacy_context.photo_detached_house_height=0.F;
            legacy_context.building_occupancy=legacy.parcels.front().footprint;legacy_context.ground_boundary=graphics::parcel_ground::corners(legacy.parcels.front().footprint);
            legacy_context.sample_ground_height=[](double,double){return 0.F;};legacy_context.building_mesh_present=true;
            check(graphics::photo_detached_lot::plan(loaded.parcels().front(),legacy_context,0).size()==graphics::photo_detached_lot::layout(8).size(),"archived revision2 plans original logical Cleaning placement");
            graphics::RoadRenderMesh legacy_prop_reference;
            const auto expected_parts=graphics::photo_detached_lot::append(legacy_prop_reference,loaded.parcels().front(),legacy_context,0,loaded.buildings().front().variation_seed);
            const auto old_props=graphics::append_parcel_life_dressing(old_runtime,loaded.parcels().front(),loaded.buildings().front(),preview_seed,{},0,legacy_context);
            check(expected_parts>0 && old_props.props==expected_parts && old_props.vertices==legacy_prop_reference.vertices.size() && old_props.indices==legacy_prop_reference.indices.size(),"archived revision2 includes its original shared property fixture");
            export_mesh(old_runtime,output/("grocery-"+std::to_string(slot)+"-revision2.mesh"));
            if constexpr(reviewed_revision>=4){auto previous_state=legacy;previous_state.asset_bindings.front().revision={a.revision.id,reviewed_revision-1};previous_state.metrics.state_hash=0;
                check(loaded.restore_persistent_state(previous_state),"restore revision3 comparison");graphics::RoadRenderMesh previous_mesh;
                check(graphics::build_growable_building_mesh(loaded,catalog,root,nullptr,1,previous_mesh,&old_metrics,&error),error);
                const auto previous_props=graphics::append_parcel_life_dressing(previous_mesh,loaded.parcels().front(),loaded.buildings().front(),preview_seed,{},0,legacy_context);
                check(previous_props.props==expected_parts,"revision3 comparison includes identical Cleaning fixture");
                export_mesh(previous_mesh,output/("grocery-"+std::to_string(slot)+"-revision"+std::to_string(reviewed_revision-1)+".mesh"));
            }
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
            operation_mesh_contract(d,mesh,root);
            if(layer==graphics::GrowableMeshLayer::Combined){
                // Native runtime adds one 8-vertex / 36-index terrain foundation
                // between the authored body and props. The ghost intentionally
                // contains only the building and authored property details.
                const auto body_vertices=near.vertices.size(),body_indices=near.indices.size();
                check(mesh.vertices.size()==ghost_mesh.vertices.size()+8 && mesh.indices.size()==ghost_mesh.indices.size()+36,"ghost/runtime differ only by production terrain foundation");
                for(std::size_t i=0;i<ghost_mesh.indices.size();++i){
                    const auto actual=i<body_indices?mesh.indices[i]:mesh.indices[i+36]-8;
                    check(actual==ghost_mesh.indices[i],"ghost body and prop index topology matches runtime");
                }
                for(std::size_t i=0;i<ghost_mesh.vertices.size();++i)for(unsigned axis=0;axis<3;++axis){
                    const auto& actual=mesh.vertices[i<body_vertices?i:i+8];
                    check(std::abs(actual.position[axis]-ghost_mesh.vertices[i].position[axis])<.003,"production ghost and rotated committed geometry match");
                }
                for(std::size_t i=body_vertices;i<body_vertices+8;++i){const auto& p=mesh.vertices[i].position;
                    check(std::abs(std::abs(p[0])-(width-.04)*.5)<.003 && std::abs(std::abs(p[2])-(depth-.04)*.5)<.003 &&
                        (std::abs(p[1]+.18)<.003 || std::abs(p[1]-.02)<.003),"runtime-only vertices are actual grounded foundation corners");}
            }
            check(mesh.vertices.size()<18000U,"placed geometry budget");
            if(rotation==0)export_mesh(mesh,output/("grocery-"+std::to_string(slot)+"-"+
                (layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far")+".mesh"));
        }
    }
    std::ofstream metrics(output/("grocery-"+std::to_string(slot)+"-metrics.txt"));
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision="<<reviewed_revision<<"\noperations_schedule=0\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\npreview_seed="<<preview_seed<<"\nappearance="<<assets::select_asset_appearance(d,preview_seed)->id<<"\ndocument_hash="<<assets::deterministic_hash(d)
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: grocery_operations_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:(reviewed_revision==6?"out/visual-reviews/grocery-market-finish":reviewed_revision==5?"out/visual-reviews/grocery-merchandising":reviewed_revision==4?"out/visual-reviews/grocery-wear":"out/visual-reviews/grocery-operations");
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();check(catalog.size()==94,"catalog includes industrial expansion");
    catalog_archive_lifecycle(catalog);
    unsigned failures=0;
    for(std::size_t i=0;i<std::array<std::size_t,1>{8}.size();++i) {
        try{inspect_grocery(root,output,catalog,i);}
        catch(const std::exception& e){++failures;std::cerr<<"FAIL slot "<<std::array<std::size_t,1>{8}[i]<<": "<<e.what()<<std::endl;}
    }
    check(failures==0,std::to_string(failures)+" grocery reviews failed");
    std::cout<<"PASS: grocery operations revision"<<reviewed_revision<<", immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
