#include "engine/assets/photo_building_sites.h"
#include "tools/builtin_review_hashes.h"
#include "engine/assets/high_office_rebuilds.h"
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
    switch(slot) {
    case 28:sweeps={{"Road to Metroplex vestibule",-1.3,4.8,1.3,14.8,.12,3.0}};break;
    case 29:sweeps={{"Road to Aurora vestibule",-1.3,3.8,1.3,14.8,.12,3.0}};break;
    case 34:sweeps={{"Road to Civic vestibule",-1.3,6.8,1.3,15.8,.12,3.0}};break;
    case 35:sweeps={{"Road to Gateway vestibule",-1.3,6.6,1.3,13.7,.08,2.8}};break;
    case 47:sweeps={{"Road to Station vestibule",-1.3,5.0,1.3,11.7,.08,2.8}};break;
    case 48:sweeps={{"Road to Business Slab vestibule",-1.3,5.5,1.3,11.7,.08,2.8}};break;
    case 72:sweeps={{"Road through garden to vestibule",-.65,-.2,.65,13.8,.08,2.8}};break;
    case 77:sweeps={{"Road to Aster vestibule",-.65,4.8,.65,11.8,.08,2.8}};break;
    case 78:sweeps={{"Road to Nami vestibule",-.65,4.8,.65,12.8,.08,2.8}};break;
    case 79:sweeps={{"Road to Mirai vestibule",-.65,5.8,.65,13.8,.08,2.8}};break;
    default:throw std::runtime_error("missing high office circulation contract");
    }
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
struct PlaneRectangle {int axis,sign;double plane,lo,hi,y0,y1;};
bool coplanar_overlap(const PlaneRectangle& l,const PlaneRectangle& r){
    return l.axis==r.axis && l.sign==r.sign && std::abs(l.plane-r.plane)<=.0001 &&
        std::min(l.hi,r.hi)-std::max(l.lo,r.lo)>.0001 && std::min(l.y1,r.y1)-std::max(l.y0,r.y0)>.0001;
}
void lintel_corner_planes(const assets::AssetDocument& document){
    using Face=PlaneRectangle;
    std::vector<Face> lintels,corners;
    for(const auto& o:document.objects){
        const bool lintel=o.name=="Top facade continuous lintel",corner=o.name=="Facade corner return pier";
        if(!lintel && !corner)continue;
        const int q=((int(std::lround(o.rotation_degrees[1]/90))%4)+4)%4;
        check(std::abs(o.rotation_degrees[1]-std::round(o.rotation_degrees[1]/90)*90)<.001,"facade overlap fixture quarter-turns");
        const int axis=q%2?0:2,sign=q<2?1:-1,tangent=axis==0?2:0;
        for(unsigned ix=0;ix<o.array_count[0];++ix)for(unsigned iy=0;iy<o.array_count[1];++iy)for(unsigned iz=0;iz<o.array_count[2];++iz){
            std::array<double,3> p{o.position[0]+ix*o.array_spacing[0],o.position[1]+iy*o.array_spacing[1],o.position[2]+iz*o.array_spacing[2]};
            Face f{axis,sign,p[axis]+sign*o.dimensions[2]*.5,p[tangent]-o.dimensions[0]*.5,p[tangent]+o.dimensions[0]*.5,p[1]-o.dimensions[1]*.5,p[1]+o.dimensions[1]*.5};
            (lintel?lintels:corners).push_back(f);
        }
    }
    for(const auto& l:lintels)for(const auto& c:corners)
        check(!coplanar_overlap(l,c),"continuous facade lintel overlaps coplanar corner pier face");
}
bool overlap_hidden_inside_other_boxes(const assets::AssetDocument& document,const PlaneRectangle& l,const PlaneRectangle& r){
    const unsigned axis=unsigned(l.axis),u=(axis+1)%3,v=(axis+2)%3;
    for(double fu:{.15,.5,.85})for(double fv:{.15,.5,.85}){
        std::array<double,3> p{};p[axis]=l.plane+l.sign*.002;
        p[u]=std::max(l.lo,r.lo)+fu*(std::min(l.hi,r.hi)-std::max(l.lo,r.lo));
        p[v]=std::max(l.y0,r.y0)+fv*(std::min(l.y1,r.y1)-std::max(l.y0,r.y0));
        bool hidden=false;
        for(const auto& o:document.objects){
            if(o.rotation_degrees[0]!=0 || o.rotation_degrees[2]!=0 || std::abs(o.rotation_degrees[1]-std::round(o.rotation_degrees[1]/90)*90)>.001)continue;
            if(std::any_of(o.face_materials.begin(),o.face_materials.end(),[&](auto m){return m>=document.materials.size() || document.materials[m].base_color[3]<.999F;}))continue;
            const int q=((int(std::lround(o.rotation_degrees[1]/90))%4)+4)%4;
            const std::array<double,3> dim{o.dimensions[q%2?2:0],o.dimensions[1],o.dimensions[q%2?0:2]};
            for(unsigned ix=0;ix<o.array_count[0];++ix)for(unsigned iy=0;iy<o.array_count[1];++iy)for(unsigned iz=0;iz<o.array_count[2];++iz){
                const std::array<double,3> center{o.position[0]+ix*o.array_spacing[0],o.position[1]+iy*o.array_spacing[1],o.position[2]+iz*o.array_spacing[2]};
                bool inside=true;for(unsigned k=0;k<3;++k)inside=inside && p[k]>center[k]-dim[k]*.5+.00001 && p[k]<center[k]+dim[k]*.5-.00001;
                hidden=hidden || inside;
            }
            if(hidden)break;
        }
        if(!hidden)return false;
    }
    return true;
}
void station_crown_planes(const assets::AssetDocument& document){
    std::vector<PlaneRectangle> blades,parapets;
    for(const auto& o:document.objects){
        const bool blade=o.name=="Station tower vertical crown blade",parapet=o.name=="Roof perimeter parapet" || o.name=="Roof side parapet butt joint";
        if(!blade && !parapet)continue;
        check(o.rotation_degrees==std::array<float,3>{0,0,0},"crown/parapet overlap contract axis aligned");
        for(unsigned axis=0;axis<3;++axis)for(int sign:{-1,1}){
            const unsigned u=(axis+1)%3,v=(axis+2)%3;
            (blade?blades:parapets).push_back({int(axis),sign,o.position[axis]+sign*o.dimensions[axis]*.5,
                o.position[u]-o.dimensions[u]*.5,o.position[u]+o.dimensions[u]*.5,
                o.position[v]-o.dimensions[v]*.5,o.position[v]+o.dimensions[v]*.5});
        }
    }
    check(blades.size()==6 && !parapets.empty(),"Station crown and roof parapet faces present");
    for(const auto& b:blades)for(const auto& p:parapets)
        check(!coplanar_overlap(b,p) || overlap_hidden_inside_other_boxes(document,b,p),"Station crown blade overlaps coplanar roof parapet exterior face");
}

void office_b_corner_planes(const assets::AssetDocument& document){
    std::vector<PlaneRectangle> front_piers,side_bands;
    for(const auto& o:document.objects){
        const int q=((int(std::lround(o.rotation_degrees[1]/90))%4)+4)%4;
        const bool pier=o.name=="Continuous vertical facade piers" && q%2==0;
        const bool band=o.name=="Solid floor spandrel band" && q%2==1;
        if(!pier && !band)continue;
        check(std::abs(o.rotation_degrees[1]-std::round(o.rotation_degrees[1]/90)*90)<.001,"B corner face contract quarter-turns");
        const double dx=o.dimensions[q%2?2:0],dy=o.dimensions[1],dz=o.dimensions[q%2?0:2];
        for(unsigned ix=0;ix<o.array_count[0];++ix)for(unsigned iy=0;iy<o.array_count[1];++iy)for(unsigned iz=0;iz<o.array_count[2];++iz){
            const double x=o.position[0]+ix*o.array_spacing[0],y=o.position[1]+iy*o.array_spacing[1],z=o.position[2]+iz*o.array_spacing[2];
            for(int sign:{-1,1})(pier?front_piers:side_bands).push_back({0,sign,x+sign*dx*.5,z-dz*.5,z+dz*.5,y-dy*.5,y+dy*.5});
        }
    }
    check(!front_piers.empty() && !side_bands.empty(),"B front pier and perpendicular spandrel faces present");
    for(const auto& p:front_piers)for(const auto& b:side_bands)
        check(!coplanar_overlap(p,b),"B perpendicular facade spandrel overlaps front pier exterior face");
}
void targeted_exterior_planes(const assets::AssetDocument& document,const std::vector<std::pair<std::string,std::string>>& pairs,const std::string& group){
    struct NamedFace {std::string name;PlaneRectangle face;std::size_t instance;};
    std::vector<NamedFace> faces;std::size_t instance=0;
    for(const auto& o:document.objects){
        if(std::none_of(pairs.begin(),pairs.end(),[&](const auto& p){return o.name==p.first || o.name==p.second;}))continue;
        const int q=((int(std::lround(o.rotation_degrees[1]/90))%4)+4)%4;
        check(o.rotation_degrees[0]==0 && o.rotation_degrees[2]==0 && std::abs(o.rotation_degrees[1]-std::round(o.rotation_degrees[1]/90)*90)<.001,group+" exterior face contract quarter-turns");
        std::array<double,3> dim{o.dimensions[q%2?2:0],o.dimensions[1],o.dimensions[q%2?0:2]};
        for(unsigned ix=0;ix<o.array_count[0];++ix)for(unsigned iy=0;iy<o.array_count[1];++iy)for(unsigned iz=0;iz<o.array_count[2];++iz){
            std::array<double,3> p{o.position[0]+ix*o.array_spacing[0],o.position[1]+iy*o.array_spacing[1],o.position[2]+iz*o.array_spacing[2]};++instance;
            for(unsigned axis=0;axis<3;++axis)for(int sign:{-1,1}){unsigned u=(axis+1)%3,v=(axis+2)%3;
                faces.push_back({o.name,{int(axis),sign,p[axis]+sign*dim[axis]*.5,p[u]-dim[u]*.5,p[u]+dim[u]*.5,p[v]-dim[v]*.5,p[v]+dim[v]*.5},instance});}
        }
    }
    for(std::size_t i=0;i<faces.size();++i)for(std::size_t j=i+1;j<faces.size();++j){const auto& l=faces[i];const auto& r=faces[j];
        if(l.instance==r.instance || !coplanar_overlap(l.face,r.face))continue;
        // B continuous piers deliberately intersect internal floor bands. This
        // regression covers their exposed vertical corner/end planes; underside
        // contacts are separately triaged by the broad occlusion candidate audit.
        if(group=="B" && l.face.axis==1 && (l.name=="Continuous vertical facade piers" || r.name=="Continuous vertical facade piers") &&
            (l.name=="Solid floor spandrel band" || r.name=="Solid floor spandrel band" || l.name=="Window sill projecting metal flashing" || r.name=="Window sill projecting metal flashing"))continue;
        const bool selected=std::any_of(pairs.begin(),pairs.end(),[&](const auto& p){return (l.name==p.first && r.name==p.second) || (r.name==p.first && l.name==p.second);});
        check(!selected,group+" confirmed exterior coplanar overlap: "+l.name+" / "+r.name);
    }
}
void office_c_exterior_planes(const assets::AssetDocument& document){
const std::vector<std::pair<std::string,std::string>> pairs{
        {"Deep entrance side reveal","Opening full height structural pier"},
        {"Deep entrance side reveal","Opening end structural pier"},
        {"Roof continuous supported waterproof deck","Roof side parapet"},
        {"Roof continuous supported waterproof deck","Roof end parapet"},
        {"Roof continuous supported waterproof deck","Opening end structural pier"},
        {"Continuous curtain wall vertical mullions","Tower upper window rail"},
        {"Blade full height projecting vertical fins","Tower upper window rail"},
        {"Continuous curtain wall vertical mullions","Continuous curtain wall vertical mullions"},
        {"Roof side parapet","Tower opaque insulated spandrel"}};
    targeted_exterior_planes(document,pairs,"C");
}
void office_b_exterior_planes(const assets::AssetDocument& document){
    const std::vector<std::pair<std::string,std::string>> pairs{
        {"Continuous vertical facade piers","Solid floor spandrel band"},
        {"Continuous vertical facade piers","Window sill projecting metal flashing"},
        {"Solid floor spandrel band","Tower intermediate supported floor plates"},
        {"Deep entry overhead solid lintel","Entrance deep masonry reveal"},
        {"Vestibule head frame","Vestibule vertical door frames"},
        {"Twin podium front terrace membrane","Continuous vertical facade piers"}};
    targeted_exterior_planes(document,pairs,"B");
}
void office_a_exterior_planes(const assets::AssetDocument& document){
    const std::vector<std::pair<std::string,std::string>> pairs{
        {"Internal lift and stair service core","Supported waterproof roof deck"},
        {"Supported waterproof roof deck","Top facade continuous lintel"},
        {"Supported waterproof roof deck","Headquarters monumental vertical stone rib"},
        {"Supported waterproof roof deck","Aurora slender continuous corner blade"},
        {"Facade corner return pier","Solid horizontal floor spandrel"},
        {"Facade corner return pier","Fine floor transom at opening heads"},
        {"Facade full height structural pier","Top facade continuous lintel"},
        {"Recessed continuous protected glazing bay","Top facade continuous lintel"},
        {"Vestibule door aluminium jamb","Vestibule door head"},
        {"Entrance closed recessed glazed door","Vestibule door head"},
        {"Entrance deep stone return","Entrance vestibule sheltered soffit"},
        {"Crown ventilation grille","Crown louver supported horizontal blades"}};
    targeted_exterior_planes(document,pairs,"A");
}
void structural_support(std::size_t slot,const assets::AssetDocument& document,const graphics::RoadRenderMesh& mesh) {
    lintel_corner_planes(document);
    if(slot==28 || slot==29 || slot==34)office_a_exterior_planes(document);
    if(slot==47)station_crown_planes(document);
    if(slot==35 || slot==47 || slot==48){office_b_corner_planes(document);office_b_exterior_planes(document);}
    if(slot==72 || slot==77 || slot==78 || slot==79)office_c_exterior_planes(document);
    unsigned supports=0,major=0;
    std::vector<const assets::AssetObject*> copings;
    for(const auto& item:document.objects) {
        const auto& n=item.name;
        const bool base=n=="Roof plant raised support plinth" || n=="Roof equipment structural curb" || n=="HVAC roof bearing curb";
        const bool rail=n=="Plant steel support rail" || n=="Roof equipment steel bearing feet" || n=="Canopy ground to soffit support" || n=="Civic broad canopy ground to soffit column";
        const bool machine=n=="Major roof chiller retained at all LOD" || n=="Roof equipment supported air handler" || n=="HVAC cabinet";
        if(n.find("coping")!=std::string::npos)copings.push_back(&item);
        if(machine){++major;check(horizontal_surface(mesh,item.position[0],item.position[2],item.position[1]+item.dimensions[1]*.5,true),"major roof plant top survives compiler and LOD");}
        if(!base && !rail)continue;
        ++supports;
        for(unsigned ix=0;ix<item.array_count[0];++ix)for(unsigned iz=0;iz<item.array_count[2];++iz)
        for(double dx:{-.45,0.,.45})for(double dz:{-.45,0.,.45}){
            const double x=item.position[0]+ix*item.array_spacing[0]+dx*item.dimensions[0];
            const double z=item.position[2]+iz*item.array_spacing[2]+dz*item.dimensions[2];
            check(horizontal_surface(mesh,x,z,item.position[1]-item.dimensions[1]*.5,true),std::to_string(slot)+" unsupported bearing bottom: "+n);
            if(rail)check(horizontal_surface(mesh,x,z,item.position[1]+item.dimensions[1]*.5,false),std::to_string(slot)+" bearing top does not meet supported object: "+n);
        }
    }
    check(supports>=2 && major>=1,"roof equipment and structural bearing contracts present");
    if(slot==35)for(auto [x,y]:std::array<std::pair<double,double>,2>{{{-7.7,49.635},{7.7,39.435}}})standing_area(mesh,{x-.45,-2.45,x+.45,-1.1,y,2.1},"Gateway roof maintenance passage");
    if(slot==47)standing_area(mesh,{-.45,-1.95,.45,-.6,52.235,2.1},"Station roof maintenance passage");
    if(slot==48)standing_area(mesh,{-.45,-1.45,.45,-.1,45.435,2.1},"Slab roof maintenance passage");

    for(std::size_t a=0;a<copings.size();++a)for(std::size_t b=a+1;b<copings.size();++b){
        const auto& l=*copings[a];const auto& r=*copings[b];
        check(l.rotation_degrees==std::array<float,3>{0,0,0} && r.rotation_degrees==std::array<float,3>{0,0,0},"coping overlap contract axis aligned");
        if(std::abs(l.position[1]+l.dimensions[1]*.5-r.position[1]-r.dimensions[1]*.5)>.001)continue;
        const auto overlap=[&](unsigned k){return std::min(l.position[k]+l.dimensions[k]*.5,r.position[k]+r.dimensions[k]*.5)-std::max(l.position[k]-l.dimensions[k]*.5,r.position[k]-r.dimensions[k]*.5);};
        check(overlap(0)<=.0001 || overlap(2)<=.0001,"coplanar coping overlap: "+l.name+" / "+r.name);
    }
}
void far_equipment(const assets::AssetDocument& near,const assets::AssetDocument& far){
    for(const auto& o:near.objects){
        if(o.name.find("Major roof chiller")==std::string::npos && o.name!="Roof equipment supported air handler" && o.name!="HVAC cabinet" && o.name!="Roof mechanical room supported walls")continue;
        check(std::any_of(far.objects.begin(),far.objects.end(),[&](const auto& f){return o.name==f.name && o.position==f.position && o.dimensions==f.dimensions && o.array_count==f.array_count && o.array_spacing==f.array_spacing;}),"Far retains every major roof equipment silhouette");
    }
}
void service_aperture(std::size_t slot,const assets::AssetDocument& document,const std::filesystem::path& root){
    const bool a=slot==28 || slot==29 || slot==34,b=slot==35 || slot==47 || slot==48;
    const char* leaf=a?"Service entrance closed rear door":b?"Rear service closed leaf":"Service rear flush door";
    const double back=a?-10:slot==35?-11:slot==47?-10:slot==48?-8.5:slot==72?-10:slot==77?-9:slot==78?-10:-11;
    const double x=a || b?0:slot==72?6.6:slot==77?3.96:slot==78?5.94:7.26;
    const double half=a?.65:b?.50:.43,step=a || b?0:.07;
    StandingArea area{x-half,back-(a?.4:b?.45:.35),x+half,back+(a?.4:b?.6:.35),a?.12:.08,a?2.3:b?2.1:2.05};
    auto opened=document;const auto removed=std::erase_if(opened.objects,[&](const auto& o){return o.name==leaf;});
    check(removed==1,"service door has one explicitly closed leaf");
    graphics::RoadRenderMesh mesh;std::string error;
    check(graphics::build_asset_preview_mesh(root,opened,mesh,&error),error);
    standing_area(mesh,area,std::to_string(slot)+" true rear service aperture with closed leaf omitted",step);
    check(graphics::build_asset_preview_mesh(root,document,mesh,&error),error);
    bool blocked=false;try{standing_area(mesh,area,"closed service leaf negative fixture",step);}catch(const std::runtime_error&){blocked=true;}
    check(blocked,"service opening test must detect actual closed leaf");
    if(a){const double side=slot==28?13.2:slot==29?10.7:14.9,front=slot==28?6:slot==29?5:8;
        standing_area(mesh,{side-.4,-11.1,side+.4,front+1,.12,2.1},"A exterior side service passage");
        standing_area(mesh,{0,-11.4,side,-10.6,.12,2.1},"A rear connecting service passage");
    }else if(b){const double side=slot==35?14.6:slot==47?7.7:13.5,front=slot==35?7.6:slot==47?6:6.5;
        standing_area(mesh,{side-.4,back-.9,side+.4,front-.05,.05,2.1},"B exterior side service passage");
        standing_area(mesh,{0,back-1.3,side,back-.6,.05,2.1},"B rear connecting service passage");
    }else{
        const double depth=document.growable.footprint_depth;
        standing_area(mesh,{x-.43,-depth*.5+.4,x+.43,back-.35,.08,2.05},"C rear service approach");
    }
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
    // Respect production maximum_frontage=32; no global parcel-policy relaxation.
    const building::ParcelFootprint footprint{30,30,std::min(32.,std::max(10.,double(g.footprint_width)+.2)),double(g.footprint_depth)+1,.37};
    std::uint64_t seed=0;
    for(std::uint64_t candidate=1;candidate<1024 && !seed;++candidate) {
        const auto pick=catalog.select(g.use,g.density,g.level,float(footprint.width),float(footprint.depth),candidate,30,30);
        if(pick && pick->revision==asset.revision)seed=candidate;
    }
    check(seed!=0,"new plan reachable on a larger natural parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Office,1,1,1,0,building::DevelopmentDensity::High});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Office;
    prototype.use_shares={};prototype.use_shares[static_cast<std::size_t>(building::BuildingUse::Office)]=1.;
    prototype.floor_count=2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::High;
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
    for(auto slot:assets::high_office_rebuilds::indices){const auto& a=catalog.assets()[slot];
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
    const auto slot=assets::high_office_rebuilds::indices[ordinal];
    const auto& a=catalog.assets()[slot];const auto& d=a.document;const auto& g=d.growable;
    const auto dimensions=assets::high_office_rebuilds::footprints[ordinal];
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==2 && d.revision==0,"stable UUID/new immutable revision");
    check(assets::high_office_rebuilds::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    check(g.use==assets::GrowableBuildingUse::Office && g.density==assets::GrowableBuildingDensity::High && g.level==3,"office high density and level 3 preserved");
    auto altered=d;altered.transform.size=.9F;check(!assets::photo_building_sites::owns_lot(altered),"edited transform cannot borrow canonical site policy");
    const auto* old=catalog.resolve({a.revision.id,1});
    constexpr std::array<std::uint64_t,10> baseline{15832115260264133774ULL,1956693618047094673ULL,14303246719517089236ULL,12944082529484882551ULL,22888126898426269ULL,14541034633064879498ULL,18171601293699318938ULL,6384279536883884135ULL,10541216710058157627ULL,6001494435958202351ULL};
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
    for(const auto& m:d.materials)if(m.texture.empty() && m.base_color[3]<1){
        check(m.name=="Architectural clear glazing","transparent glass uses production material dispatch name");
        for(const auto* mesh:{&near,&compact,&far})check(std::count_if(mesh->vertices.begin(),mesh->vertices.end(),[](const auto& v){return (v.asset_material & graphics::clear_glazing_material_marker)==graphics::clear_glazing_material_marker;})>=24,"actual transparent glass material marker survives every LOD");
    }
    inspect(near,width,depth);inspect(far,width,depth);circulation(slot,near);circulation(slot,compact);circulation(slot,far);prop_support(slot,near);prop_support(slot,compact);
    structural_support(slot,d,near);structural_support(slot,d,compact);
    const auto far_document=assets::photo_building_sites::distant_document(d);
    structural_support(slot,far_document,far);
    service_aperture(slot,d,root);service_aperture(slot,far_document,root);
    far_equipment(d,far_document);
    if(slot==72 || slot==77 || slot==78 || slot==79){
        auto old_roof=far_document;
        for(auto& o:old_roof.objects){
            if(o.name=="Roof continuous supported waterproof deck"){o.dimensions[0]+=.02F;o.dimensions[2]+=.02F;}
            if(o.name=="Roof side parapet" || o.name=="Roof end parapet")o.position[1]-=.005F;
        }
        bool detected=false;try{office_c_exterior_planes(old_roof);}catch(const std::runtime_error&){detected=true;}
        check(detected,"C original deck/parapet exterior overlap negative fixture detected");
        auto old_mullion=far_document;
        for(auto& o:old_mullion.objects)if(o.name=="Continuous curtain wall vertical mullions" || o.name=="Blade full height projecting vertical fins"){
            o.dimensions[1]+=.08F;o.position[1]+=.04F;
        }
        detected=false;try{office_c_exterior_planes(old_mullion);}catch(const std::runtime_error&){detected=true;}
        check(detected,"C original full-height mullion upper-rail overlap negative fixture detected");
        auto old_entry=far_document;const float entry_front=slot==72?1.F:slot==79?7.F:6.F;bool changed=false;
        for(auto& o:old_entry.objects)if(o.name=="Opening end structural pier" && o.rotation_degrees[1]==0 && std::abs(o.position[2]-(entry_front-1.4F))<.001){
            o.dimensions[0]+=.26F;o.position[0]+=.13F;changed=true;break;
        }
        check(changed,"C entry rear right pier negative fixture present");
        detected=false;try{office_c_exterior_planes(old_entry);}catch(const std::runtime_error&){detected=true;}
        check(detected,"C original entrance rear pier/reveal overlap negative fixture detected");

    }

    if(slot==35 || slot==47 || slot==48){
        auto old_corner=far_document;bool changed=false;
        for(auto& o:old_corner.objects)if(o.name=="Solid floor spandrel band" && int(std::lround(o.rotation_degrees[1]/90))%2){
            o.dimensions[0]+=(slot==47?.64F:.36F)+.01F;changed=true;
        }
        check(changed,"B old side-band extent negative fixture present");
        bool detected=false;try{office_b_corner_planes(old_corner);}catch(const std::runtime_error&){detected=true;}
        check(detected,"B original five millimetre corner overlap negative fixture detected");
        for(const std::string name:{"Solid floor spandrel band","Tower intermediate supported floor plates","Entrance deep masonry reveal","Vestibule head frame"}){
            auto overlap_fixture=far_document;bool changed_extent=false;
            for(auto& o:overlap_fixture.objects)if(o.name==name){
                if(name=="Solid floor spandrel band")o.dimensions[0]+=slot==47?.64F:.36F;
                else if(name=="Tower intermediate supported floor plates")o.dimensions[0]+=.16F;
                else if(name=="Entrance deep masonry reveal"){o.position[1]+=.06F;o.dimensions[1]+=.12F;}
                else {o.position[1]-=.03F;o.dimensions[1]-=.02F;}
                changed_extent=true;
            }
            check(changed_extent,"B original exterior extent negative fixture present: "+name);
            bool caught=false;try{office_b_exterior_planes(overlap_fixture);}catch(const std::runtime_error&){caught=true;}
            check(caught,"B original exterior overlap negative fixture detected: "+name);
        }

    }

    if(slot==47){
        auto old_depth=far_document;bool changed=false;
        for(auto& o:old_depth.objects)if(o.name=="Station tower vertical crown blade"){
            o.dimensions[2]+=.6F;changed=true;
        }
        check(changed,"Station crown old-depth negative fixture present");
        bool detected=false;try{station_crown_planes(old_depth);}catch(const std::runtime_error&){detected=true;}
        check(detected,"Station original crown depth coplanar overlap negative fixture detected");
    }

    if(slot==28 || slot==29 || slot==34){
        for(const std::string name:{"Internal lift and stair service core","Top facade continuous lintel","Solid horizontal floor spandrel","Vestibule door aluminium jamb","Entrance closed recessed glazed door","Entrance deep stone return"}){
            auto overlapping=far_document;bool changed=false;
            for(auto& o:overlapping.objects)if(o.name==name){
                if(name=="Solid horizontal floor spandrel")o.dimensions[0]+=slot==29 && o.face_materials[0]!=0?.14F:.48F;
                else {const float extension=(name=="Vestibule door aluminium jamb" || name=="Entrance closed recessed glazed door")?.06F:name=="Entrance deep stone return"?.02F:.12F;
                    o.dimensions[1]+=extension;o.position[1]+=extension*.5F;}
                changed=true;
            }
            check(changed,"A original extent negative fixture present: "+name);
            bool detected=false;try{office_a_exterior_planes(overlapping);}catch(const std::runtime_error&){detected=true;}
            check(detected,"A original exterior coplanar overlap negative fixture detected: "+name);
        }
        if(slot==29){auto old_louver=d;
            for(auto& o:old_louver.objects)if(o.name=="Crown louver supported horizontal blades")o.dimensions[0]+=.08F;
            bool detected=false;try{office_a_exterior_planes(old_louver);}catch(const std::runtime_error&){detected=true;}
            check(detected,"Aurora original louver/grille side overlap negative fixture detected");}
    }
    if(slot==28 || slot==29 || slot==34 || slot==72 || slot==77 || slot==78 || slot==79){
        auto duplicate=far_document;
        const auto it=std::find_if(duplicate.objects.begin(),duplicate.objects.end(),[](const auto& o){return o.name.find("coping")!=std::string::npos;});
        check(it!=duplicate.objects.end(),"coping overlap negative fixture present");
        auto cap=*it;cap.id=std::uint32_t(duplicate.objects.size()+1);duplicate.objects.push_back(cap);
        bool detected=false;try{structural_support(slot,duplicate,far);}catch(const std::runtime_error&){detected=true;}
        check(detected,"coplanar duplicate coping negative fixture detected");
    }

    auto missing_plant=far_document;
    std::erase_if(missing_plant.objects,[](const auto& o){return o.name=="HVAC cabinet" || o.name=="Roof equipment supported air handler" || o.name.find("Major roof chiller")!=std::string::npos;});
    bool lost_plant=false;try{far_equipment(d,missing_plant);}catch(const std::runtime_error&){lost_plant=true;}
    check(lost_plant,"missing Far roof equipment negative fixture detected");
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
    check(argc==2 || argc==3,"usage: high_office_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/high-office-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"catalog includes industrial expansion");
    catalog_archive_lifecycle(catalog);
    unsigned failures=0;
    for(std::size_t i=0;i<assets::high_office_rebuilds::indices.size();++i) {
        try{inspect_office(root,output,catalog,i);}
        catch(const std::exception& e){++failures;std::cerr<<"FAIL slot "<<assets::high_office_rebuilds::indices[i]<<": "<<e.what()<<std::endl;}
    }
    check(failures==0,std::to_string(failures)+" high office reviews failed");
    std::cout<<"PASS: 10 high-office revisions, immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
