#pragma once
#include "engine/graphics/road_render.h"
#include <cstring>
namespace metroplex::graphics {
inline bool exact_lod_surface(const RoadRenderMesh& a,const RoadRenderMesh& b) {
    return a.indices==b.indices && a.structural_values==b.structural_values &&
        a.vertices.size()==b.vertices.size() &&
        (a.vertices.empty() || std::memcmp(a.vertices.data(),b.vertices.data(),a.vertices.size()*sizeof(RoadRenderVertex))==0);
}
}
