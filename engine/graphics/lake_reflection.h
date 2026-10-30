#pragma once

#include "engine/graphics/terrain_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <utility>

namespace metroplex::graphics {
struct LakeReflectionPlane {
    float height = 0.0F;
    RoadRenderBounds bounds{};
    double area = 0.0;
    bool valid = false;
};

// Called once on an uploaded overview, never in the frame loop. Only actual
// appended, flat lake triangles can nominate a plane. Separate exact heights
// within each tenth-metre bucket cannot silently merge distinct water bodies.
[[nodiscard]] inline LakeReflectionPlane lake_reflection_plane(
    const TerrainRenderMesh& mesh, std::span<const std::uint8_t> visual,
    std::size_t water_index_begin) {
    struct Group {
        double area=0.0, weighted_height=0.0;
        RoadRenderBounds bounds{std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity()};
    };
    // A finite cap bounds scratch memory for malformed or highly varied data.
    // Existing groups still accumulate if the cap is reached.
    constexpr std::size_t max_groups=4096U;
    std::map<std::pair<std::int64_t,double>,Group> groups;
    if(water_index_begin >= mesh.indices.size()) return {};
    for(std::size_t i=water_index_begin; mesh.indices.size()-i>=3U; i+=3U) {
        std::array<const TerrainRenderVertex*,3> vertices{};
        bool valid=true;
        for(unsigned j=0;j<3U;++j) {
            const auto index=mesh.indices[i+j];
            if(index>=mesh.vertices.size() || index>=visual.size() || (visual[index]>>6U)!=2U) {
                valid=false;break;
            }
            const auto& v=mesh.vertices[index];
            if(!std::isfinite(v.position[0]) || !std::isfinite(v.position[1]) ||
                !std::isfinite(v.position[2]) || !std::isfinite(v.water_depth) || v.water_depth<0.0F) {
                valid=false;break;
            }
            vertices[j]=&v;
        }
        if(!valid) continue;
        const auto& a=*vertices[0];const auto& b=*vertices[1];const auto& c=*vertices[2];
        const double minimum=std::min({a.position[1],b.position[1],c.position[1]});
        const double maximum=std::max({a.position[1],b.position[1],c.position[1]});
        if(maximum-minimum>.05) continue;
        const double height=(static_cast<double>(a.position[1])+b.position[1]+c.position[1])/3.0;
        if(std::abs(height)>9.0e17) continue;
        const double area=std::abs((static_cast<double>(b.position[0])-a.position[0])*
            (static_cast<double>(c.position[2])-a.position[2])-
            (static_cast<double>(b.position[2])-a.position[2])*
            (static_cast<double>(c.position[0])-a.position[0]))*.5;
        if(!std::isfinite(area) || area<=0.0) continue;
        const auto key=std::pair{static_cast<std::int64_t>(std::llround(height*10.0)),height};
        auto found=groups.find(key);
        if(found==groups.end()) {
            if(groups.size()>=max_groups) continue;
            found=groups.emplace(key,Group{}).first;
        }
        auto& group=found->second;
        group.area+=area;group.weighted_height+=height*area;
        for(const auto* vertex:vertices) {
            group.bounds.minimum_x=std::min(group.bounds.minimum_x,static_cast<double>(vertex->position[0]));
            group.bounds.maximum_x=std::max(group.bounds.maximum_x,static_cast<double>(vertex->position[0]));
            group.bounds.minimum_y=std::min(group.bounds.minimum_y,static_cast<double>(vertex->position[2]));
            group.bounds.maximum_y=std::max(group.bounds.maximum_y,static_cast<double>(vertex->position[2]));
        }
    }
    LakeReflectionPlane result{};
    for(const auto& [key,group]:groups) {
        (void)key;
        if(group.area<256.0 || group.area<=result.area) continue;
        result.height=static_cast<float>(group.weighted_height/group.area);
        result.bounds=group.bounds;result.area=group.area;result.valid=true;
    }
    return result;
}
} // namespace metroplex::graphics
