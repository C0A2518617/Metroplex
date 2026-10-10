#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <vector>

namespace metroplex::graphics {
// Lamp boxes have eight consecutive corners. Use their centre, not whichever
// corner happened to be emitted first. Road props/actors cannot become lamps.
inline std::vector<std::array<float,3>> collect_street_lamp_positions(const RoadRenderMesh& mesh) {
    std::vector<std::array<float,3>> result;
    for(std::size_t i=0;i<mesh.vertices.size();) {
        if((mesh.vertices[i].asset_material&reference_house_lighting_marker) && (mesh.vertices[i].road_profile&0x80000000U)!=0U) {++i;continue;}
        if((mesh.vertices[i].asset_material&architectural_lighting_material_marker) &&
            (mesh.vertices[i].road_profile&0xc0000000U)==0x40000000U) {++i;continue;}
        if((mesh.vertices[i].asset_material&architectural_lighting_material_marker) &&
            (mesh.vertices[i].road_profile&0xf0000000U)==0x20000000U) {++i;continue;}
        if(!(mesh.vertices[i].road_flags&RoadRenderLampHead) || mesh.vertices[i].road_profile==0) {++i;continue;}
        auto low=std::array<float,3>{mesh.vertices[i].position[0],mesh.vertices[i].position[1],mesh.vertices[i].position[2]};
        auto high=low;
        std::size_t count=0;
        while(i<mesh.vertices.size() && count<8 && (mesh.vertices[i].road_flags&RoadRenderLampHead)) {
            for(unsigned c=0;c<3;++c) {
                low[c]=std::min(low[c],mesh.vertices[i].position[c]);
                high[c]=std::max(high[c],mesh.vertices[i].position[c]);
            }
            ++i;++count;
        }
        if(count==8) result.push_back({(low[0]+high[0])*.5F,low[1]-.04F,(low[2]+high[2])*.5F});
    }
    return result;
}
}
