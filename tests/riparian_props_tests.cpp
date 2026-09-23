#include "engine/graphics/riparian_props.h"
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace metroplex::graphics;
namespace {
void require(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
void check(const RoadRenderMesh& mesh,RiparianPropBounds bounds,std::size_t vertices,std::size_t indices) {
    require(mesh.vertices.size()==vertices && mesh.indices.size()==indices,"fixed topology budget");
    require(mesh.structural_values.size()==vertices,"complete semantic stream");
    float low=100,high=-100;
    for(const auto& v:mesh.vertices) {
        for(float p:v.position) require(std::isfinite(p),"finite position");
        require(std::hypot(v.position[0],v.position[2])<=bounds.radius+.00001,"radial bound");
        require(v.position[1]>=0 && v.position[1]<=bounds.height+.00001,"vertical bound");
        low=std::min(low,v.position[1]);high=std::max(high,v.position[1]);
        require(v.color[3]==1 && v.road_profile==0 && v.road_flags==0,"opaque non-emissive plain prop");
        require(v.asset_material==foliage_normal_material_marker,"normal only, no leaf atlas mask");
        require(std::abs(v.road_coordinates[0])<=1 && std::abs(v.road_coordinates[1])<=1,"oct normal bounds");
    }
    require(low==0 && std::abs(high-bounds.height)<.00001,"ground origin and full authored height");
    for(auto index:mesh.indices) require(index<vertices,"index bounds");
    for(auto value:mesh.structural_values) require(value==254,"ordinary prop semantic");
    for(std::size_t i=0;i<indices;i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];const auto& b=mesh.vertices[mesh.indices[i+1]];const auto& c=mesh.vertices[mesh.indices[i+2]];
        double u[3],v[3];for(unsigned j=0;j<3;++j){u[j]=b.position[j]-a.position[j];v[j]=c.position[j]-a.position[j];}
        const double area=std::hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]);
        require(area>1e-10,"nondegenerate triangles including tapered tips");
    }
}
}
int main() {
    try {
        for(unsigned variant=0;variant<3;++variant) for(std::uint64_t seed=0;seed<64;++seed) {
            RoadRenderMesh stone,repeat,reeds;
            append_riparian_stone(stone,0,0,0,seed,variant);append_riparian_stone(repeat,0,0,0,seed,variant);
            check(stone,riparian_stone_bounds(variant),riparian_stone_vertices,riparian_stone_indices);
            require(stone.indices==repeat.indices && std::memcmp(stone.vertices.data(),repeat.vertices.data(),stone.vertices.size()*sizeof(RoadRenderVertex))==0,"deterministic stone");
            const double height=seed%2?1.4:.6,radius=seed%2?.3:.7;
            append_riparian_reeds(reeds,0,0,0,height,radius,seed,variant);
            check(reeds,riparian_reed_bounds(height,radius),riparian_reed_vertices,riparian_reed_indices);
            require(reeds.vertices.size()<=200U,"bounded natural patch, not unlimited blade multiplication");
            unsigned drooping=0;
            double inner_peak=0,outer_peak=0;
            for(unsigned blade=0;blade<21U;++blade) {
                const auto base=blade*9U;
                const auto& shoulder=reeds.vertices[base+6U];
                const auto& tip=reeds.vertices[base+8U];
                drooping+=tip.position[1]<shoulder.position[1];
                if(blade<4U) inner_peak=std::max(inner_peak,static_cast<double>(tip.position[1]));
                if(blade>=15U) outer_peak=std::max(outer_peak,static_cast<double>(shoulder.position[1]));
                const auto width_at=[&](unsigned ring) {
                    const auto& a=reeds.vertices[base+ring*2U];const auto& b=reeds.vertices[base+ring*2U+1U];
                    return std::hypot(a.position[0]-b.position[0],a.position[2]-b.position[2]);
                };
                require(width_at(3)<width_at(2),"leaf narrows toward pointed tip");
                if(blade>=6U) require(width_at(1)>width_at(0)*2,"leaf broadens beyond rooted sheath");
            }
            require(drooping>=15U && inner_peak>outer_peak*1.5,"arching outer leaves and tall inner culms");
            RoadRenderMesh same;append_riparian_reeds(same,0,0,0,height,radius,seed,variant);
            require(reeds.indices==same.indices && std::memcmp(reeds.vertices.data(),same.vertices.data(),reeds.vertices.size()*sizeof(RoadRenderVertex))==0,"deterministic reeds");
            const auto before=stone.vertices.size();append_riparian_reeds(stone,10,2,-4,height,radius,seed,variant);
            require(stone.vertices.size()==before+reeds.vertices.size(),"append preserves existing stone");
            for(std::size_t i=riparian_stone_indices;i<stone.indices.size();++i) require(stone.indices[i]>=before && stone.indices[i]<stone.vertices.size(),"append rebases indices");
        }
        require(riparian_stone_bounds(0).height!=riparian_stone_bounds(1).height && riparian_stone_bounds(1).radius!=riparian_stone_bounds(2).radius,"three distinct stone profiles");
        std::cout<<"Riparian prop models passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
