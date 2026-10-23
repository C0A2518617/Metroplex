// Include the public API first: it must not depend on house44's include order.
#include "engine/graphics/residential_props.h"
#include "examples/residential_props/courtyard_home.h"
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace props=graphics::residential_props;
namespace home=examples::courtyard_home;
static void check(bool ok,const char* message) { if(!ok)throw std::runtime_error(message); }
static bool same(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b) {
    if(a.indices!=b.indices||a.structural_values!=b.structural_values||a.vertices.size()!=b.vertices.size())return false;
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        if(!std::equal(std::begin(x.position),std::end(x.position),y.position)||
            !std::equal(std::begin(x.color),std::end(x.color),y.color)||
            !std::equal(std::begin(x.road_coordinates),std::end(x.road_coordinates),y.road_coordinates)||
            x.road_profile!=y.road_profile||x.road_flags!=y.road_flags||x.asset_material!=y.asset_material)return false;
    }
    return true;
}
static void validate_mesh(const graphics::RoadRenderMesh& mesh) {
    check(!mesh.vertices.empty()&&mesh.indices.size()%3==0,"complete triangles");
    check(mesh.structural_values.size()==mesh.vertices.size(),"structural stream tracks vertices");
    for(const auto& v:mesh.vertices)for(float x:v.position)check(std::isfinite(x),"finite position");
    for(auto i:mesh.indices)check(i<mesh.vertices.size(),"index within mesh");
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        const props::P u{b.position[0]-a.position[0],b.position[1]-a.position[1],b.position[2]-a.position[2]};
        const props::P v{c.position[0]-a.position[0],c.position[1]-a.position[1],c.position[2]-a.position[2]};
        const auto n=props::cross(u,v);
        check(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]>1e-18,"nondegenerate triangle");
    }
}
static void catalog_test() {
    const building::ParcelFootprint local{0,0,6,5,0};
    for(int k=0;k<10;++k)for(bool clothes:{false,true}) {
        const auto kind=static_cast<props::Kind>(k);const auto bounds=props::bounds(kind);
        std::size_t near_vertices=0,near_indices=0;
        graphics::RoadRenderMesh near_mesh;
        for(bool near:{true,false}) {
            graphics::RoadRenderMesh canonical;
            props::Builder b{canonical,local,0,{},0,near};
            const auto count=props::append(b,kind,0,clothes);
            check(count>0&&count==b.parts,"append reports added primitives");validate_mesh(canonical);
            if(near){near_vertices=canonical.vertices.size();near_indices=canonical.indices.size();near_mesh=canonical;}
            else check(canonical.vertices.size()<=near_vertices&&canonical.indices.size()<=near_indices,"mid never grows");
            if(!near && kind==props::Kind::Bicycle)check(same(canonical,near_mesh),"bicycle silhouette and colour must not change at the Near/Mid boundary");
            for(const auto& v:canonical.vertices) {
                for(unsigned j=0;j<3;++j)check(v.position[j]>=bounds.lo[j]-1e-6&&v.position[j]<=bounds.hi[j]+1e-6,"canonical bounds contain each kind");
                check(v.road_flags==0x8000df05U&&v.asset_material==0&&v.road_profile==(kind==props::Kind::Bicycle?0xe5000000U:0U)&&
                    v.road_coordinates[0]==0&&v.road_coordinates[1]==0,"authored material contract");
            }
            for(double rotation:{0.,.37,1.5707963267948966,3.141592653589793})for(double heading:{0.,-.62,1.5707963267948966}) {
                // Changing the frame's dimensions must never scale the prop.
                const building::ParcelFootprint frame{21,-13,12,10,rotation};
                const props::P origin{1.3,.08,-.7};graphics::RoadRenderMesh actual,repeated;
                props::Builder a{actual,frame,2,origin,0,near,heading};
                props::Builder r{repeated,frame,2,origin,0,near,heading};
                props::append(a,kind,2,clothes);props::append(r,kind,2,clothes);
                check(same(actual,repeated),"all mesh fields deterministic");
                check(actual.indices==canonical.indices,"rigid transform preserves topology");
                for(std::size_t i=0;i<actual.vertices.size();++i) {
                    const auto& v=canonical.vertices[i];const auto& out=actual.vertices[i];
                    if(kind==props::Kind::Bicycle){
                        check(out.road_profile==0xe5000000U,"bicycle fade identity survives placement");
                        check(out.road_coordinates[0]==static_cast<float>(frame.center_x+origin[0]*std::cos(rotation)-origin[2]*std::sin(rotation)) &&
                              out.road_coordinates[1]==static_cast<float>(frame.center_z+origin[0]*std::sin(rotation)+origin[2]*std::cos(rotation)),"all bicycle faces share the exact same fade anchor");
                    }
                    const double x=v.position[0]*std::cos(heading)-v.position[2]*std::sin(heading)+origin[0];
                    const double z=v.position[0]*std::sin(heading)+v.position[2]*std::cos(heading)+origin[2];
                    check(std::abs(out.position[0]-(frame.center_x+x*std::cos(rotation)-z*std::sin(rotation)))<3e-6&&
                        std::abs(out.position[2]-(frame.center_z+x*std::sin(rotation)+z*std::cos(rotation)))<3e-6&&
                        std::abs(out.position[1]-(2+origin[1]+v.position[1]))<1e-6,"metre size, local yaw and building frame");
                }
                const auto old_vertices=actual.vertices.size(),old_indices=actual.indices.size();
                check(props::append(a,kind,2,clothes)==count,"primitive count is per append");
                for(std::size_t i=0;i<old_indices;++i)check(actual.indices[old_indices+i]==canonical.indices[i]+old_vertices,"append indices offset");
                check(actual.structural_values.size()==actual.vertices.size(),"append preserves structural stream");
            }
        }
    }
    // A split-height tap/reel changes only the supported pieces and joining hose.
    for(double delta:{-.1,.08,.1}) {
        graphics::RoadRenderMesh flat,split;
        props::Builder a{flat,local,1},b{split,local,1};
        props::append(a,props::Kind::Water,1);props::append(b,props::Kind::Water,1+delta);
        check(b.ground==1,"Water restores host height");
        check(flat.indices==split.indices,"two anchors preserve topology");
        unsigned fixed=0,moved=0;const auto bound=props::bounds(props::Kind::Water);
        for(std::size_t i=0;i<flat.vertices.size();++i) {
            const double dy=split.vertices[i].position[1]-flat.vertices[i].position[1];
            if(std::abs(dy)<1e-6)++fixed;
            if(std::abs(dy-delta)<1e-6)++moved;
            const double y=split.vertices[i].position[1]-1;
            check(y>=bound.lo[1]+std::min(0.,delta)-1e-6&&y<=bound.hi[1]+std::max(0.,delta)+1e-6,"two-anchor conservative bound");
        }
        check(fixed>0&&moved>0,"tap follows house, reel follows support");
    }
}
static void second_building_test(const std::filesystem::path& assets,const char* output) {
    std::string error;check(assets::validate(home::document(),&error),error.c_str());
    graphics::RoadRenderMesh exportable;
    for(double rotation:{0.,.37,1.5707963267948966,3.141592653589793})for(std::uint64_t seed:{42,43,44}) {
        const building::ParcelFootprint frame{12,-9,6,5,rotation};
        graphics::RoadRenderMesh near,mid,repeat,surface;
        check(home::build(assets,frame,2,seed,1,near,&error),error.c_str());validate_mesh(near);
        check(home::build(assets,frame,2,seed,.5F,mid,&error),error.c_str());
        check(home::build(assets,frame,2,seed,1,repeat,&error),error.c_str());
        check(same(near,repeat)&&mid.vertices.size()<near.vertices.size(),"second building determinism and LOD");
        check(home::append_props(surface,frame,2,seed,1,true)==0&&surface.vertices.empty(),"surface-only omits props");
        for(float density:{0.F,-1.F,std::numeric_limits<float>::quiet_NaN()})
            check(home::append_props(surface,frame,2,seed,density)==0&&surface.vertices.empty(),"disabled/invalid detail omitted");
        graphics::RoadRenderMesh props_mesh;
        check(home::append_props(props_mesh,frame,2,seed)>0,"second building uses shared props");
        for(const auto& v:props_mesh.vertices) {
            const double x=(v.position[0]-frame.center_x)*std::cos(rotation)+(v.position[2]-frame.center_z)*std::sin(rotation);
            const double z=-(v.position[0]-frame.center_x)*std::sin(rotation)+(v.position[2]-frame.center_z)*std::cos(rotation);
            check(std::abs(x)<4.5&&std::abs(z)<4.5,"props inside reserved 9m lot");
            check(!(x>-.65&&x<.65&&z>2.5),"entrance aisle remains clear");
            check(!(x>-2.99999&&x<2.99999&&z>-2.5&&z<2.5),"props do not penetrate building body");
        }
        exportable=std::move(near);
    }
    if(output) {
        std::ofstream out(output);check(bool(out),"open example OBJ");
        out<<"# Courtyard home and shared residential props; metres, Y up\n";
        for(const auto& v:exportable.vertices)out<<"v "<<v.position[0]<<' '<<v.position[1]<<' '<<v.position[2]<<' '<<v.color[0]<<' '<<v.color[1]<<' '<<v.color[2]<<'\n';
        for(std::size_t i=0;i<exportable.indices.size();i+=3)out<<"f "<<exportable.indices[i]+1<<' '<<exportable.indices[i+1]+1<<' '<<exportable.indices[i+2]+1<<'\n';
        check(bool(out),"write example OBJ");
    }
}
int main(int argc,char** argv)try {
    check(argc>=2,"usage: metroplex_residential_props_tests assets_source [courtyard.obj]");
    catalog_test();second_building_test(argv[1],argc>2?argv[2]:nullptr);
    std::cout<<"PASS: ten prop kinds, canonical bounds, rigid transforms, split supports, materials, LOD, second building and OBJ export\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
