#pragma once
#include "engine/graphics/road_render.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

enum class JapaneseSignRole : std::uint8_t {
    Storefront,
    Office,
    Factory,
    Transit,
    Park,
    Dock,
};

// The building Texture2DArray is the reusable sign atlas. Keep role-specific
// choices semantically plausible while cycling entity IDs inside each 64 m
// district cell; a street can therefore vary without random mirrored text or
// per-building baked facade images.
[[nodiscard]] inline std::uint32_t select_japanese_sign_texture(
    JapaneseSignRole role, std::int64_t district_x, std::int64_t district_z,
    std::uint64_t entity_id) noexcept {
    constexpr std::array<std::uint32_t, 4U> storefront{46U, 52U, 50U, 49U};
    constexpr std::array<std::uint32_t, 3U> office{48U, 52U, 49U};
    constexpr std::array<std::uint32_t, 3U> factory{47U, 49U, 53U};
    constexpr std::array<std::uint32_t, 3U> transit{52U, 50U, 49U};
    constexpr std::array<std::uint32_t, 2U> park{51U, 53U};
    constexpr std::array<std::uint32_t, 3U> dock{47U, 49U, 53U};
    const auto phase = entity_id +
        static_cast<std::uint64_t>(district_x) * 3U +
        static_cast<std::uint64_t>(district_z) * 5U;
    const auto pick = [phase](const auto& candidates) {
        return candidates[static_cast<std::size_t>(phase % candidates.size())];
    };
    switch (role) {
    case JapaneseSignRole::Storefront: return pick(storefront);
    case JapaneseSignRole::Office: return pick(office);
    case JapaneseSignRole::Factory: return pick(factory);
    case JapaneseSignRole::Transit: return pick(transit);
    case JapaneseSignRole::Park: return pick(park);
    case JapaneseSignRole::Dock: return pick(dock);
    }
    return 52U;
}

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
