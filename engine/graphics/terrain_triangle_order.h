#pragma once
#include "engine/graphics/terrain_render.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

// Index ranges are the unit of baked-material routing. Grid rows would make each
// range a thin strip across the whole mesh, passing behind the camera; a Morton
// order keeps every run of triangles a compact patch of ground.
inline void sort_triangles_spatially(std::span<const TerrainRenderVertex> vertices,
    std::vector<std::uint32_t>& indices) {
    constexpr double cell_metres=32.0;
    const auto spread=[](std::uint64_t v) {
        v&=0xffffffffULL;
        v=(v|(v<<16U))&0x0000ffff0000ffffULL;
        v=(v|(v<<8U))&0x00ff00ff00ff00ffULL;
        v=(v|(v<<4U))&0x0f0f0f0f0f0f0f0fULL;
        v=(v|(v<<2U))&0x3333333333333333ULL;
        return (v|(v<<1U))&0x5555555555555555ULL;
    };
    struct Keyed {std::uint64_t key;std::uint32_t first;};
    std::vector<Keyed> triangles;triangles.reserve(indices.size()/3U);
    for(std::uint32_t i=0;i+2U<indices.size();i+=3U) {
        const auto& a=vertices[indices[i]].position;
        const auto& b=vertices[indices[i+1U]].position;
        const auto& c=vertices[indices[i+2U]].position;
        const auto cell=[&](float p,float q,float r) {
            return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(
                (double(p)+q+r)/(3.0*cell_metres)))+0x40000000LL);
        };
        triangles.push_back({spread(cell(a[0],b[0],c[0]))|(spread(cell(a[2],b[2],c[2]))<<1U),i});
    }
    std::stable_sort(triangles.begin(),triangles.end(),
        [](const Keyed& l,const Keyed& r){return l.key<r.key;});
    std::vector<std::uint32_t> sorted;sorted.reserve(indices.size());
    for(const auto& triangle:triangles)
        sorted.insert(sorted.end(),{indices[triangle.first],indices[triangle.first+1U],indices[triangle.first+2U]});
    indices=std::move(sorted);
}

}
