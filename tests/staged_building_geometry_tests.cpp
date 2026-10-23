#include "engine/graphics/staged_building_geometry.h"
#include "engine/graphics/metro_structure_clusters.h"
int main() {
    using namespace metroplex::graphics;
    RoadRenderMesh source;
    const auto box=[&](float x,float height,std::uint32_t material) {
        const auto base=static_cast<std::uint32_t>(source.vertices.size());
        for(const auto p:std::array<std::array<float,3>,8>{{{x,0,0},{x+2,0,0},{x+2,0,2},{x,0,2},{x,height,0},{x+2,height,0},{x+2,height,2},{x,height,2}}}) {
            RoadRenderVertex v{};std::copy(p.begin(),p.end(),v.position);v.color[0]=v.color[1]=v.color[2]=.5F;v.color[3]=1;v.asset_material=material;
            source.vertices.push_back(v);source.structural_values.push_back(254);
        }
        for(const auto i:std::array<unsigned,36>{0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7})source.indices.push_back(base+i);
    };
    box(0,2,optional_city_prop_material_marker);box(10,1,0x40000000U);
    const auto original=source;
    flatten_optional_props(source);
    if(source.indices.size()!=original.indices.size())return 10;
    for(std::size_t i=0;i<source.indices.size();++i)
        if(std::memcmp(&source.vertices[source.indices[i]],&original.vertices[original.indices[i]],sizeof(RoadRenderVertex)))return 11;
    // Retain the old research comparator, but never call it in production.
    source=original;
    legacy_flatten_optional_props(source);
    if(source.vertices.size()>=original.vertices.size()||source.indices.size()>=original.indices.size())return 1;
    unsigned ground=0,cards=0;
    for(const auto& v:source.vertices) {
        if(v.asset_material==0x40000000U){++ground;if(v.position[0]<10)return 2;}
        if(((v.road_flags>>24)&127U)==121U) {
            ++cards;if(is_optional_city_prop(254,v.road_profile,v.asset_material)||!(v.asset_material&1U))return 3;
            if(v.road_coordinates[0]<=0||v.road_coordinates[0]>=.5F||v.road_coordinates[1]<=0||v.road_coordinates[1]>=.5F)return 4;
        }
    }
    if(ground!=8||cards!=4)return 5;
    source=original;source.vertices.resize(8);source.structural_values.resize(8);source.indices.resize(36);
    const auto body_indices=source.indices;
    for(unsigned repeat=0;repeat<32;++repeat)source.indices.insert(source.indices.end(),body_indices.begin(),body_indices.end());
    const auto far=far_building_proxy(source);
    if(far.vertices.size()>128||far.indices.size()>=source.indices.size())return 6;
    for(const auto& v:far.vertices)if(v.position[0]<0||v.position[0]>2||v.position[1]<0||v.position[1]>2||v.position[2]<0||v.position[2]>2)return 7;
    std::array<MetroOverviewStructure,3> buildings{};
    buildings[0]={10,10,8,8,0,12,1,0,0};buildings[1]={20,10,8,8,0,13,2,0,0};
    buildings[2]={30,10,8,8,0,12,3,1,0};
    const auto clusters=cluster_metro_structures(buildings);
    if(clusters.size()!=2||clusters[0].height!=13||clusters[0].width>64)return 8;
    const auto blocked=cluster_metro_structures(buildings,[](double,double,double,double){return true;});
    if(blocked.size()!=3)return 9;
    return 0;
}
