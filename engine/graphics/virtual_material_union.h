#pragma once
#include "engine/graphics/virtual_material_coverage.h"
#include <array>
#include <span>

namespace metroplex::graphics::virtual_material_cache {
struct UnionSupport {
    bool valid=false;
    std::array<std::size_t,64> owners{};
    std::size_t count=0;
    bool contains(std::size_t owner) const noexcept {
        return std::find(owners.begin(),owners.begin()+count,owner)!=owners.begin()+count;
    }
};
// Neighbours are admitted only after exact, full-edge attribute comparison.
// Any missing edge crossed by the support rectangle rejects the whole query.
inline UnionSupport union_supports(std::span<const Coverage* const> coverage,
    std::span<const std::array<int,4>> neighbours,std::size_t origin,BoundsXZ b,double radius) {
    UnionSupport out;
    if(origin>=coverage.size() || coverage.size()!=neighbours.size() || !coverage[origin] ||
        !coverage[origin]->valid || !std::isfinite(radius) || radius<0 ||
        !std::isfinite(b.min_x)||!std::isfinite(b.max_x)||!std::isfinite(b.min_z)||!std::isfinite(b.max_z)||
        b.min_x>b.max_x || b.min_z>b.max_z)return out;
    b.min_x-=radius;b.min_z-=radius;b.max_x+=radius;b.max_z+=radius;
    if(!std::isfinite(b.min_x)||!std::isfinite(b.max_x)||!std::isfinite(b.min_z)||!std::isfinite(b.max_z))return out;
    const auto& start=coverage[origin]->bounds;
    if(b.max_x<=start.min_x || b.min_x>=start.max_x || b.max_z<=start.min_z || b.min_z>=start.max_z)return out;
    out.owners[out.count++]=origin;
    for(std::size_t head=0;head<out.count;++head) {
        const auto owner=out.owners[head];const auto& box=coverage[owner]->bounds;
        const bool crosses[4]={b.min_x<=box.min_x,b.max_x>=box.max_x,b.min_z<=box.min_z,b.max_z>=box.max_z};
        for(unsigned side=0;side<4;++side)if(crosses[side]) {
            const int next=neighbours[owner][side];
            if(next<0 || static_cast<std::size_t>(next)>=coverage.size() || !coverage[next] || !coverage[next]->valid)return out;
            if(out.contains(static_cast<std::size_t>(next)))continue;
            if(out.count==out.owners.size())return out;
            // Ambiguous overlapping ownership cannot certify a surface union.
            const auto& nb=coverage[next]->bounds;
            for(std::size_t i=0;i<out.count;++i) {
                const auto& old=coverage[out.owners[i]]->bounds;
                if(nb.min_x<old.max_x && nb.max_x>old.min_x && nb.min_z<old.max_z && nb.max_z>old.min_z)return out;
            }
            out.owners[out.count++]=static_cast<std::size_t>(next);
        }
    }
    out.valid=true;return out;
}
}
