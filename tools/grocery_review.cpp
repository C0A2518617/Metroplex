#include "engine/assets/photo_building_sites.h"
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
        check(v.position[1]>=-.41 && v.position[1]<160,"ground and height bounds");
    }
    for(const auto i:mesh.indices)check(i<mesh.vertices.size(),"triangle indices");
}
void circulation(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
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
void glass_coverage(const assets::AssetDocument& document,const graphics::RoadRenderMesh& mesh){
    unsigned panes=0;
    for(const auto& object:document.objects){
        if(object.name!="Grocery side recessed clear glazing")continue;
        ++panes;const double outer=object.position[0]+(object.position[0]<0?-.5:.5)*object.dimensions[0];
        double area=0,min_u=1e20,max_u=-1e20,min_v=1e20,max_v=-1e20;
        for(std::size_t t=0;t<mesh.indices.size();t+=3){
            const auto& a=mesh.vertices[mesh.indices[t]];const auto& b=mesh.vertices[mesh.indices[t+1]];const auto& c=mesh.vertices[mesh.indices[t+2]];
            if(std::abs(a.position[0]-outer)>.0001 || std::abs(b.position[0]-outer)>.0001 || std::abs(c.position[0]-outer)>.0001)continue;
            if((a.asset_material&graphics::clear_glazing_material_marker)!=graphics::clear_glazing_material_marker)continue;
            for(const auto* vertex:{&a,&b,&c}){
                check((vertex->asset_material&graphics::clear_glazing_material_marker)==graphics::clear_glazing_material_marker && vertex->color[3]==document.materials[object.face_materials[0]].base_color[3],"complete pane triangle retains glass marker and authored alpha");
                check(std::abs(vertex->position[1]-object.position[1])<=object.dimensions[1]*.5+.0001 && std::abs(vertex->position[2]-object.position[2])<=object.dimensions[2]*.5+.0001,"glazing fits its real side-wall opening");
                min_u=std::min(min_u,double(vertex->road_coordinates[0]));max_u=std::max(max_u,double(vertex->road_coordinates[0]));
                min_v=std::min(min_v,double(vertex->road_coordinates[1]));max_v=std::max(max_v,double(vertex->road_coordinates[1]));
            }
            area+=std::abs((b.position[1]-a.position[1])*(c.position[2]-a.position[2])-(b.position[2]-a.position[2])*(c.position[1]-a.position[1]))*.5;
        }
        check(std::abs(area-object.dimensions[1]*object.dimensions[2])<.0001,"actual outward glazing triangle area covers complete authored pane at every LOD");
        const double scale=document.materials[object.face_materials[0]].texture_scale_m;
        check(std::abs(min_u)<.0001 && std::abs(min_v)<.0001 && std::abs(max_u-object.dimensions[2]/scale)<.0001 && std::abs(max_v-object.dimensions[1]/scale)<.0001,"actual pane UV spans authored physical dimensions");
    }
    check(panes==2,"two real side-wall panes checked individually");
}
void awning_surface_coverage(const assets::AssetDocument& document,const graphics::RoadRenderMesh& mesh){
    unsigned stripes=0,valances=0;
    for(const auto& object:document.objects){
        const bool stripe=object.name.starts_with("Grocery canvas subdued woven stripe");
        const bool valance=object.name.starts_with("Grocery canvas valance accent");
        if(!stripe && !valance)continue;
        if(stripe)++stripes;else ++valances;
        const unsigned axis=stripe?1:2,other=stripe?2:1;
        check(object.rotation_degrees[1]==0 && object.rotation_degrees[2]==0,"awning fixture rotation contract");
        const double angle=object.rotation_degrees[0]*std::numbers::pi/180.,c=std::cos(angle),s=std::sin(angle);
        const auto local=[&](const auto& vertex){const double x=vertex.position[0]-object.position[0],y=vertex.position[1]-object.position[1],z=vertex.position[2]-object.position[2];return std::array<double,3>{x,y*c+z*s,-y*s+z*c};};
        const auto& material=document.materials[object.face_materials[stripe?4:0]];
        double area=0,min_u=1e20,max_u=-1e20,min_v=1e20,max_v=-1e20;
        for(std::size_t t=0;t<mesh.indices.size();t+=3){
            const auto& va=mesh.vertices[mesh.indices[t]];const auto& vb=mesh.vertices[mesh.indices[t+1]];const auto& vc=mesh.vertices[mesh.indices[t+2]];
            const auto a=local(va),b=local(vb),d=local(vc);
            bool on_face=true;for(const auto& p:{a,b,d}){
                if(std::abs(p[axis]-object.dimensions[axis]*.5)>.00001)on_face=false;
                for(unsigned k=0;k<3;++k)if(std::abs(p[k])>object.dimensions[k]*.5+.00001)on_face=false;
            }
            if(!on_face)continue;
            std::array<double,3> normal{};for(unsigned k=0;k<3;++k)normal[k]=(b[(k+1)%3]-a[(k+1)%3])*(d[(k+2)%3]-a[(k+2)%3])-(b[(k+2)%3]-a[(k+2)%3])*(d[(k+1)%3]-a[(k+1)%3]);
            if(normal[axis]<=0)continue;
            for(const auto* v:{&va,&vb,&vc}){
                check(std::equal(material.base_color.begin(),material.base_color.end(),v->color) && graphics::authored_texture_index(*v)==0 && ((v->road_flags>>16U)&255U)==0,"awning outward triangles retain authored stripe material and non-emissive finish");
                min_u=std::min(min_u,double(v->road_coordinates[0]));max_u=std::max(max_u,double(v->road_coordinates[0]));
                min_v=std::min(min_v,double(v->road_coordinates[1]));max_v=std::max(max_v,double(v->road_coordinates[1]));
            }
            area+=normal[axis]*.5;
        }
        check(std::abs(area-object.dimensions[0]*object.dimensions[other])<.00001,"complete actual outward awning stripe or valance area survives LOD: "+object.name);
        check(std::abs(min_u)<.00001 && std::abs(min_v)<.00001 && std::abs(max_u-object.dimensions[0]/material.texture_scale_m)<.00001 && std::abs(max_v-object.dimensions[other]/material.texture_scale_m)<.00001,"awning outward face UV retains physical width and length");
    }
    check(stripes==6 && valances==6,"all twelve independently placed awning color parts checked");
}
void photographic_materials(const graphics::RoadRenderMesh& mesh) {
    std::array<std::size_t,6> cells{};std::array<std::size_t,2> rooms{};
    for(const auto& v:mesh.vertices){
        const auto texture=graphics::authored_texture_index(v);
        if(texture!=144 && texture!=145)continue;
        check((v.asset_material&graphics::storefront_glazing_material_marker)!=0 &&
            (v.asset_material&graphics::photographic_texture_high_bit_marker)!=0 && (v.asset_material&1U)==0 && v.color[3]==1,
            "opaque high-bit photographic material preserved");
        const unsigned family=(v.asset_material>>24U)&3U;
        const double u=v.road_coordinates[0],w=v.road_coordinates[1];
        if(texture==144){
            check(family==3 && ((v.road_flags>>16U)&255U)==0,"produce remains static non-emissive photographic material");
            check(u>=0 && u<=1 && w>=0 && w<=1,"produce UV lies in atlas");
            const unsigned col=std::min(2U,unsigned(u*3)),row=std::min(1U,unsigned(w*2));
            check(u>=(col+.03)/3-.00001 && u<=(col+.97)/3+.00001 &&
                w>=(row+.03)/2-.00001 && w<=(row+.97)/2+.00001,"produce UV respects six independent inset atlas cells");
            ++cells[row*3+col];
        }else{
            check(family<2 && u>=0 && u<=1 && w>=0 && w<=1,"interior family and native normalized UV valid");
            ++rooms[family];
        }
    }
    for(auto count:cells)check(count>=4,"all six produce photographic patches have actual vertices");
    for(auto count:rooms)check(count>=4,"both authored day/night interior families have actual vertices");
}
void structural_support(const assets::AssetDocument& doc,const graphics::RoadRenderMesh& mesh){
    unsigned legs=0,equipment=0,hangings=0;
    for(const auto& o:doc.objects){
        const bool leg=o.name=="Grocery timber stand grounded leg";
        const bool grounded=leg || o.name=="Grocery cashier grounded cabinet" || o.name=="Grocery rear shelf supported cabinet" || o.name=="Grocery rear condenser grounded plinth";
        const bool supported=o.name=="Grocery rear condenser bearing feet" || o.name=="Grocery rear condenser cabinet";
        const bool hanging=o.name=="Grocery ceiling lamp fixing";
        if(!grounded && !supported && !hanging)continue;
        const double y=o.position[1]+o.dimensions[1]*(hanging?.5:-.5);
        for(double dx:{-.40,0.,.40})for(double dz:{-.40,0.,.40})
            check(horizontal_surface(mesh,o.position[0]+dx*o.dimensions[0],o.position[2]+dz*o.dimensions[2],y,!hanging),o.name+" actual triangle support/contact");
        if(leg)++legs;
        if(supported)++equipment;
        if(hanging)++hangings;
    }
    check(legs==24 && equipment==2 && hangings==2,"all display legs condenser supports and ceiling hangers checked");
}
void exterior_joints(const assets::AssetDocument& doc){
    for(const auto& a:doc.objects)for(const auto& b:doc.objects){
        const bool facade=a.name=="Grocery front timber loadbearing post" &&
            (b.name=="Grocery side wall below window" || b.name=="Grocery side wall above window" || b.name=="Grocery side front window pier");
        const bool bracket=a.name=="Grocery awning wall bracket" && b.name=="Grocery storefront structural timber beam";
        if(!facade && !bracket)continue;
        const unsigned axis=facade?0:2,u=(axis+1)%3,v=(axis+2)%3;
        for(double sign:{-1.,1.}){
            const double ap=a.position[axis]+sign*a.dimensions[axis]*.5,bp=b.position[axis]+sign*b.dimensions[axis]*.5;
            if(std::abs(ap-bp)>.0001)continue;
            const double du=std::min(a.position[u]+a.dimensions[u]*.5,b.position[u]+b.dimensions[u]*.5)-std::max(a.position[u]-a.dimensions[u]*.5,b.position[u]-b.dimensions[u]*.5);
            const double dv=std::min(a.position[v]+a.dimensions[v]*.5,b.position[v]+b.dimensions[v]*.5)-std::max(a.position[v]-a.dimensions[v]*.5,b.position[v]-b.dimensions[v]*.5);
            check(du<=.0001 || dv<=.0001,"confirmed exterior coplanar overlap: "+a.name+" / "+b.name);
        }
    }
}
void ridge_end_joints(const assets::AssetDocument& document,const std::filesystem::path& root){
    auto cap=document,fascia=document;
    std::erase_if(cap.objects,[](const auto& o){return o.name!="Grocery continuous weather ridge cap";});
    std::erase_if(fascia.objects,[](const auto& o){return o.name!="Grocery folded roof fascia";});
    check(cap.objects.size()==1 && fascia.objects.size()==4,"ridge and four sloped fascia fixtures present");
    graphics::RoadRenderMesh a,b;std::string error;
    check(graphics::build_asset_preview_mesh(root,cap,a,&error),error);check(graphics::build_asset_preview_mesh(root,fascia,b,&error),error);
    using P=std::array<double,2>;
    const auto cross=[](const P& x,const P& y,const P& z){return (y[0]-x[0])*(z[1]-x[1])-(y[1]-x[1])*(z[0]-x[0]);};
    for(std::size_t i=0;i<a.indices.size();i+=3)for(std::size_t j=0;j<b.indices.size();j+=3){
        const auto& p=a.vertices[a.indices[i]].position;const auto& q=a.vertices[a.indices[i+1]].position;const auto& r=a.vertices[a.indices[i+2]].position;
        const auto& x=b.vertices[b.indices[j]].position;const auto& y=b.vertices[b.indices[j+1]].position;const auto& z=b.vertices[b.indices[j+2]].position;
        if(std::abs(p[2]-q[2])>.0001 || std::abs(p[2]-r[2])>.0001 || std::abs(p[2]-x[2])>.0001 || std::abs(p[2]-y[2])>.0001 || std::abs(p[2]-z[2])>.0001)continue;
        std::vector<P> polygon{{p[0],p[1]},{q[0],q[1]},{r[0],r[1]}};
        const std::array<P,3> clip{{{x[0],x[1]},{y[0],y[1]},{z[0],z[1]}}};
        const double normal=cross(clip[0],clip[1],clip[2]);
        if(cross(polygon[0],polygon[1],polygon[2])*normal<=0)continue;
        for(unsigned edge=0;edge<3 && !polygon.empty();++edge){
            std::vector<P> next;const auto& u=clip[edge];const auto& v=clip[(edge+1)%3];
            for(std::size_t k=0;k<polygon.size();++k){const auto& t=polygon[k];const auto& w=polygon[(k+1)%polygon.size()];
                const double dt=cross(u,v,t)*normal,dw=cross(u,v,w)*normal;
                if(dt>=0)next.push_back(t);
                if((dt<0)!=(dw<0)){const double f=dt/(dt-dw);next.push_back({t[0]+f*(w[0]-t[0]),t[1]+f*(w[1]-t[1])});}
            }polygon=std::move(next);
        }
        double area=0;for(std::size_t k=0;k<polygon.size();++k){const auto& u=polygon[k];const auto& v=polygon[(k+1)%polygon.size()];area+=u[0]*v[1]-u[1]*v[0];}
        check(std::abs(area)*.5<1e-7,"actual rotated fascia/ridge end triangles have no positive-area outward coplanar overlap");
    }
}
void photographic_patch_aspect(const assets::AssetDocument& document){
    unsigned patches=0;
    for(const auto& object:document.objects)if(object.name=="Grocery photographic produce square subtray [face +Y]"){
        ++patches;check(std::abs(object.dimensions[0]-object.dimensions[2])<.00001,"square produce source is not stretched over a rectangular tray");
    }
    check(patches==22,"22 square local photographic produce patches cover six trays");
}
void duplicate_boxes(const assets::AssetDocument& doc){
    for(std::size_t i=0;i<doc.objects.size();++i)for(std::size_t j=i+1;j<doc.objects.size();++j){
        const auto& a=doc.objects[i];const auto& b=doc.objects[j];
        if(a.kind!=assets::AssetObjectKind::Box || b.kind!=assets::AssetObjectKind::Box || a.rotation_degrees!=b.rotation_degrees)continue;
        check(a.position!=b.position || a.dimensions!=b.dimensions,"coincident duplicate box faces: "+a.name+" / "+b.name);
    }
}
void service_aperture(const assets::AssetDocument& doc,const std::filesystem::path& root){
    auto open=doc;std::size_t removed=std::erase_if(open.objects,[](const auto& o){return o.name=="Grocery rear closed service door" || o.name=="Grocery rear service door pull";});
    check(removed==2,"service door closed leaf and attached pull fixture exist");
    graphics::RoadRenderMesh mesh;std::string error;
    check(graphics::build_asset_preview_mesh(root,open,mesh,&error),error);
    standing_area(mesh,{.055,-2.25,.845,-1.85,.12,1.95},"Rear service wall real aperture with leaf open");
    standing_area(mesh,{.055,-2.8,1.84,-2.5,.12,1.95},"Side route to rear service turn");
    standing_area(mesh,{.055,-2.8,.845,-2.25,.12,1.95},"Rear service turn to doorway");
    check(graphics::build_asset_preview_mesh(root,doc,mesh,&error),error);
    bool blocked=false;try{standing_area(mesh,{.055,-2.25,.845,-1.85,.12,1.95},"Closed leaf negative fixture");}catch(const std::runtime_error&){blocked=true;}
    check(blocked,"closed rear leaf obstructs actual aperture test");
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
        if(pick && pick->revision.id==asset.revision.id)seed=candidate;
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
    // Manual create_building defers authored binding until catalog rebinding.
    world.set_growable_asset_catalog(&catalog);
    auto saved_natural=world.capture_persistent_state();
    check(ref.id && !saved_natural.asset_bindings.empty(),"natural fixture has a binding");
    saved_natural.asset_bindings.front().revision=asset.revision;
    saved_natural.metrics.state_hash=0;
    check(world.restore_persistent_state(saved_natural),"restore historical natural grocery binding");
    world.set_growable_asset_catalog(&catalog);const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"restored natural world retains full-size revision2");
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
        // A temporary 8m crane can be taller than the final small grocery and
        // remain fixed across early phases; compare the actual staged geometry.
        check(!same_geometry(mesh,completed) && !same_geometry(mesh,previous),"construction stage changes and never substitutes completed Far");
        previous=std::move(mesh);
    }
}
void catalog_archive_lifecycle(const assets::GrowableBuildingCatalog& catalog) {
    struct Snapshot {assets::AssetRevision revision;std::uint64_t hash;};
    std::vector<Snapshot> snapshots;
    for(const std::uint64_t revision:{1U,2U,3U,4U,5U,6U}) {
        const assets::AssetRevision key{catalog.assets()[8].revision.id,revision};
        const auto* document=catalog.resolve(key);check(document!=nullptr,"all grocery revisions resolve");
        snapshots.push_back({key,assets::deterministic_hash(*document)});
    }
    const auto retained=[&](const assets::GrowableBuildingCatalog& candidate,const std::string& label){
        check(candidate.size()==catalog.size(),label+" catalog size");
        for(const auto& saved:snapshots){const auto* document=candidate.resolve(saved.revision);
            check(document && assets::deterministic_hash(*document)==saved.hash,
                label+" immutable grocery revision geometry lot and palette");}};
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
void inspect_grocery(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal) {
    const auto slot=std::array<std::size_t,1>{8}[ordinal];
    const assets::AssetRevision archived_revision{catalog.assets()[slot].revision.id,2U};
    const auto* archived=catalog.resolve(archived_revision);check(archived!=nullptr,"saved grocery revision2 resolves");
    const assets::PublishedBuildingAsset a{archived_revision,*archived};
    const auto& d=a.document;const auto& g=d.growable;
    const std::array<double,2> dimensions{4.5,6.0};
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==2 && d.revision==0,"stable UUID/explicit saved revision2");
    check(assets::photo_building_sites::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    check(g.use==assets::GrowableBuildingUse::Commercial && g.density==assets::GrowableBuildingDensity::Low && g.level==1,"commercial low density and level 1 preserved");
    auto altered=d;altered.transform.size=.9F;check(!assets::photo_building_sites::owns_lot(altered),"edited transform cannot borrow canonical site policy");
    altered=d;altered.asset_type=assets::AssetBuilderType::Prop;check(!assets::photo_building_sites::owns_lot(altered),"prop metadata cannot borrow canonical grocery site policy");
    altered=d;altered.growable.road_frontage=4.4F;check(!assets::photo_building_sites::owns_lot(altered),"edited road frontage cannot borrow canonical grocery site policy");
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && assets::deterministic_hash(*old)==3502104844199460651ULL,"immutable GCC baseline revision1 document including old lot and palette");
    check(!assets::photo_building_sites::owns_lot(*old),"old binding retains old site policy");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from new construction");
    const auto filename=slug(d.name);
    // Keep editor roundtrip writes isolated from newer revision review targets.
    const auto roundtrip=output/"editor-roundtrip-revision2";
    std::filesystem::create_directories(roundtrip);
    const auto project=roundtrip/(filename+"-revision2.massetproj");
    check(assets::save_document(project,d,&error),error);
    check(assets::save_document(roundtrip/(filename+"-revision1.massetproj"),*old,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(project,decoded,&error) &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"editable project roundtrip");
    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(d,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"published runtime roundtrip");
    check(!building::find_direct_building(catalog,building::direct_building_key(a.revision)),"revision2 excluded from new construction");
    for(std::uint64_t seed=1;seed<512;++seed) {
        const auto p=catalog.select(g.use,g.density,g.level,float(width),float(depth),seed,30,30);
        check(!p || p->revision!=a.revision,"revision2 excluded from new natural selection");
        for(const auto site:std::array<std::array<float,2>,2>{{{float(width-.1),float(depth)},{float(width),float(depth-.1)}}}) {
            const auto small=catalog.select(g.use,g.density,g.level,site[0],site[1],seed,30,30);
            check(!small || small->revision.id!=a.revision.id,"undersized sites reject new revision");
        }
    }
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
            check(d.materials[change.slot].name.starts_with("Architectural ") && d.materials[change.slot].base_color[3]==1 && d.materials[change.slot].alpha_mode==assets::AssetAlphaMode::Opaque &&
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
    for(const auto& m:d.materials)if(m.texture.empty() && m.base_color[3]<1){
        check(m.name=="Architectural clear glazing","transparent glass uses production material dispatch name");

    }
    awning_surface_coverage(d,near);awning_surface_coverage(d,compact);awning_surface_coverage(assets::photo_building_sites::distant_document(d),far);
    for(const std::string prefix:{"Grocery canvas subdued woven stripe","Grocery canvas valance accent"}){
        auto untagged=d;for(auto& o:untagged.objects)if(o.name.starts_with(prefix))o.name=prefix;
        graphics::RoadRenderMesh old_compact;graphics::AssetPreviewLimits compact_limits;compact_limits.compact_facade_panels=true;
        check(graphics::build_asset_preview_mesh(root,untagged,old_compact,&error,compact_limits),error);
        bool lost=false;try{awning_surface_coverage(untagged,old_compact);}catch(const std::runtime_error&){lost=true;}
        check(lost,"original untagged awning face-selection negative fixture detected: "+prefix);
    }
    glass_coverage(d,near);glass_coverage(d,compact);glass_coverage(assets::photo_building_sites::distant_document(d),far);
    auto missing_pane=compact;for(auto& v:missing_pane.vertices)if(v.position[0]<0)v.asset_material&=~graphics::clear_glazing_material_marker;
    bool glazing_lost=false;try{glass_coverage(d,missing_pane);}catch(const std::runtime_error&){glazing_lost=true;}
    check(glazing_lost,"missing left clear-glazing marker negative fixture detected");
    inspect(near,width,depth);inspect(far,width,depth);circulation(slot,near);circulation(slot,compact);circulation(slot,far);prop_support(slot,near);prop_support(slot,compact);
    const auto distant_document=assets::photo_building_sites::distant_document(d);
    structural_support(d,near);structural_support(d,compact);structural_support(distant_document,far);
    service_aperture(d,root);service_aperture(distant_document,root);duplicate_boxes(d);duplicate_boxes(distant_document);
    exterior_joints(d);exterior_joints(distant_document);
    auto overlapping=d;for(auto& o:overlapping.objects)if(o.name=="Grocery front timber loadbearing post")o.dimensions[2]+=.12F;
    bool bad_joint=false;try{exterior_joints(overlapping);}catch(const std::runtime_error&){bad_joint=true;}
    check(bad_joint,"extended front post coplanar corner negative fixture detected");
    ridge_end_joints(d,root);ridge_end_joints(distant_document,root);
    auto old_cap=d;for(auto& o:old_cap.objects)if(o.name=="Grocery continuous weather ridge cap")o.dimensions[2]-=.02F;
    bool black_cap=false;try{ridge_end_joints(old_cap,root);}catch(const std::runtime_error&){black_cap=true;}
    check(black_cap,"original ridge cap depth end-overlap negative fixture detected");
    photographic_patch_aspect(d);photographic_patch_aspect(distant_document);
    auto duplicate=d;duplicate.objects.push_back(d.objects.front());
    bool overlap=false;try{duplicate_boxes(duplicate);}catch(const std::runtime_error&){overlap=true;}
    check(overlap,"duplicate floor same-plane negative fixture detected");
    auto detached=d;for(auto& o:detached.objects)if(o.name=="Grocery rear condenser cabinet")o.position[1]+=.03F;
    graphics::RoadRenderMesh floating;check(graphics::build_asset_preview_mesh(root,detached,floating,&error),error);
    bool unsupported_equipment=false;try{structural_support(detached,floating);}catch(const std::runtime_error&){unsupported_equipment=true;}
    check(unsupported_equipment,"floating condenser negative fixture detected");
    photographic_materials(near);photographic_materials(compact);photographic_materials(far);
    auto lost_texture=near;for(auto& v:lost_texture.vertices)if(graphics::authored_texture_index(v)==144)v.asset_material&=~graphics::photographic_texture_high_bit_marker;
    bool missing_photography=false;try{photographic_materials(lost_texture);}catch(const std::runtime_error&){missing_photography=true;}
    check(missing_photography,"texture decoder catches missing high-bit negative fixture");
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

    const auto spec=*building::direct_building_spec(a);
    check(spec.photo_palette_variation,"direct construction cycles coherent wall finishes");
    check(spec.width==width && spec.depth==depth && spec.completed_photo_detached==static_cast<int>(slot),"direct reservation matches authored site");
    std::uint64_t preview_seed=17;
    while(assets::select_asset_appearance(d,preview_seed)->id!=d.appearances.front().id)++preview_seed;
    for(const double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint footprint{0,0,width,depth,rotation};
        // Seed a valid current placement, then restore the historical binding.
        // Even create_direct_building intentionally rejects archived menu keys.
        const auto& current=catalog.assets()[slot];
        const auto current_spec=building::direct_building_spec(current);
        check(current_spec.has_value(),"current grocery placement fixture available");
        const auto ref=world.create_direct_building(0,1,footprint,1,current.revision,current_spec->base_cost,1,preview_seed);
        check(ref.id && world.validate_invariants(),"current placement fixture invariants");
        auto historical=world.capture_persistent_state();
        check(historical.asset_bindings.size()==1,"one placement binding to restore");
        historical.asset_bindings.front().revision=a.revision;
        historical.metrics.state_hash=0;
        check(world.restore_persistent_state(historical) && world.validate_invariants() &&
            world.asset_binding(ref.id)->revision==a.revision,"saved revision2 fixture invariants");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save codec");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"saved revision2 restored");
        if(rotation==0){construction(catalog,saved,root);asynchronous(world,catalog,root);palette_world_restore(world,catalog,a,saved,root);}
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
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        const auto legacy_spec=*building::direct_building_spec({{a.revision.id,1},*old});
        legacy.parcels.front().footprint.width=legacy_spec.width;legacy.parcels.front().footprint.depth=legacy_spec.depth;
        legacy.parcels.front().area=legacy_spec.width*legacy_spec.depth;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old revision restored");
        if(rotation==0) {
            graphics::RoadRenderMesh old_runtime;graphics::GrowableBuildingMeshMetrics old_metrics;
            check(graphics::build_growable_building_mesh(loaded,catalog,root,nullptr,1,old_runtime,&old_metrics,&error),error);
            check(old_metrics.authored_buildings==1,"legacy runtime lot still renders");
            export_mesh(old_runtime,output/("grocery-"+std::to_string(slot)+"-before.mesh"));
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
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision=2\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\npreview_seed="<<preview_seed<<"\nappearance="<<assets::select_asset_appearance(d,preview_seed)->id<<"\ndocument_hash="<<assets::deterministic_hash(d)
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: grocery_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/grocery-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();check(catalog.size()==94,"catalog includes industrial expansion");
    catalog_archive_lifecycle(catalog);
    unsigned failures=0;
    for(std::size_t i=0;i<std::array<std::size_t,1>{8}.size();++i) {
        try{inspect_grocery(root,output,catalog,i);}
        catch(const std::exception& e){++failures;std::cerr<<"FAIL slot "<<std::array<std::size_t,1>{8}[i]<<": "<<e.what()<<std::endl;}
    }
    check(failures==0,std::to_string(failures)+" grocery reviews failed");
    std::cout<<"PASS: grocery revision2 archive, editor/runtime/save, restored natural bindings, rotated runtime and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
