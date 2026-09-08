#pragma once
#include "engine/graphics/road_render.h"
#include <cmath>

namespace metroplex::graphics {
// A single outward-facing label, +Z at rotation zero. Texture slots are the
// append-only buildings manifest slots. Backboard/support is owned by caller.
inline void append_japanese_sign_face(RoadRenderMesh& mesh,double x,double bottom,double z,
    double width,double height,double rotation,std::uint32_t texture,
    std::array<float,4> color={1,1,1,1}) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.structural_values.resize(base,0);
    for (unsigned i=0;i<4;++i) {
        const bool right=i==1 || i==2,top=i>=2;
        const double offset=(right?.5:-.5)*width;
        RoadRenderVertex v{};
        v.position[0]=static_cast<float>(x+std::cos(rotation)*offset);
        v.position[1]=static_cast<float>(bottom+(top?height:0));
        v.position[2]=static_cast<float>(z+std::sin(rotation)*offset);
        for (unsigned c=0;c<4;++c) v.color[c]=color[c];
        v.road_coordinates[0]=right?0.F:1.F;
        v.road_coordinates[1]=top?0.F:1.F;
        v.road_flags=0x80000000U|((texture&127U)<<24U)|(217U<<8U);
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
}
}
