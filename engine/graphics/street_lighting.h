#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace metroplex::graphics {
// A road's presentation class is stable across segment rebuilds and LODs.
// Keep the small palette coherent along a street, rather than randomising
// individual lamps. Main roads read neutral white; neighbourhoods stay warm.
inline constexpr std::array<float, 3> street_lamp_colour(RoadPresentationClass road_class) noexcept {
    switch (road_class) {
    case RoadPresentationClass::Local: return {1.0F, .74F, .46F};
    case RoadPresentationClass::Collector: return {1.0F, .86F, .68F};
    case RoadPresentationClass::Arterial: return {1.0F, .95F, .86F};
    case RoadPresentationClass::Expressway: return {.90F, .95F, 1.0F};
    }
    return {1.0F, .74F, .46F};
}

struct StreetLampEmitter {
    std::array<float, 3> position{};
    std::array<float, 3> color{1.0F, .74F, .46F};
};

inline bool is_street_lamp_vertex(const RoadRenderVertex& vertex) noexcept {
    // Authored lights reuse road flags and packed profiles, but never belong
    // to the road-light field. Check before interpreting any shared bits.
    if ((vertex.asset_material & reference_house_lighting_marker) != 0U &&
        (vertex.road_profile & 0x80000000U) != 0U) return false;
    if ((vertex.asset_material & architectural_lighting_material_marker) != 0U &&
        ((vertex.road_profile & 0xc0000000U) == 0x40000000U ||
         (vertex.road_profile & 0xf0000000U) == 0x20000000U)) return false;
    return (vertex.road_flags & RoadRenderLampHead) != 0U && vertex.road_profile != 0U &&
        (vertex.road_flags & RoadRenderTrafficSignal) == 0U &&
        ((vertex.road_flags & RoadRenderRoadsideProp) == 0U ||
         (vertex.road_flags & RoadRenderStreetLight) != 0U);
}

// Lamp boxes have eight consecutive corners. Use their centre, not whichever
// corner happened to be emitted first. Road props/actors cannot become lamps.
inline std::vector<StreetLampEmitter> collect_street_lamp_emitters(const RoadRenderMesh& mesh) {
    std::vector<StreetLampEmitter> result;
    for(std::size_t i=0;i<mesh.vertices.size();) {
        if(!is_street_lamp_vertex(mesh.vertices[i])) {++i;continue;}
        const auto& head = mesh.vertices[i];
        std::array<float,3> color{head.color[0],head.color[1],head.color[2]};
        // Old/generated diagnostic meshes can omit tint. Preserve their
        // lighting instead of producing black lights, without altering a
        // valid authored road-lamp colour.
        if (!std::isfinite(color[0]) || !std::isfinite(color[1]) || !std::isfinite(color[2]) ||
            *std::max_element(color.begin(),color.end()) <= 0.0F)
            color = street_lamp_colour(RoadPresentationClass::Local);
        for(auto& channel : color) channel = std::clamp(channel,0.0F,1.0F);
        auto low=std::array<float,3>{mesh.vertices[i].position[0],mesh.vertices[i].position[1],mesh.vertices[i].position[2]};
        auto high=low;
        std::size_t count=0;
        bool finite=true;
        const auto profile=head.road_profile;
        const auto flags=head.road_flags;
        while(i<mesh.vertices.size() && count<8 && is_street_lamp_vertex(mesh.vertices[i]) &&
            mesh.vertices[i].road_profile==profile && mesh.vertices[i].road_flags==flags) {
            for(unsigned c=0;c<3;++c) {
                finite=finite && std::isfinite(mesh.vertices[i].position[c]);
                low[c]=std::min(low[c],mesh.vertices[i].position[c]);
                high[c]=std::max(high[c],mesh.vertices[i].position[c]);
            }
            ++i;++count;
        }
        if(count==8 && finite) result.push_back({{(low[0]+high[0])*.5F,low[1]-.04F,(low[2]+high[2])*.5F},color});
    }
    return result;
}

inline std::vector<std::array<float,3>> collect_street_lamp_positions(const RoadRenderMesh& mesh) {
    const auto emitters=collect_street_lamp_emitters(mesh);
    std::vector<std::array<float,3>> result;
    result.reserve(emitters.size());
    for(const auto& emitter : emitters) result.push_back(emitter.position);
    return result;
}
}
