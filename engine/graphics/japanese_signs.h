#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace metroplex::graphics {

[[nodiscard]] constexpr bool is_japanese_sign_texture(std::uint32_t texture) noexcept {
    return (texture>=46U && texture<=53U) ||
        (texture>=58U && texture<=73U) || texture==120U ||
        (texture>=78U && texture<=87U) || (texture>=96U && texture<=115U);
}

// Locate independent authored sign quads by topology, never by assuming that
// six consecutive faces form a box (compact/detail meshes omit some faces).
// NaN means ordinary building geometry, whose height transform is unchanged.
inline std::vector<float> japanese_sign_face_centers(const RoadRenderMesh& mesh) {
    std::vector<float> centers(mesh.vertices.size(),std::numeric_limits<float>::quiet_NaN());
    // Explicit authored-object groups include the untextured sides, back and
    // caps of a sign housing. Validate every range before using it; malformed
    // optional metadata must not affect ordinary building geometry.
    for(const auto& group:mesh.rigid_height_groups) {
        if(!std::isfinite(group.center_y) || group.vertex_count==0U ||
            group.first_vertex>mesh.vertices.size() ||
            group.vertex_count>mesh.vertices.size()-group.first_vertex) continue;
        std::fill_n(centers.begin()+group.first_vertex,group.vertex_count,group.center_y);
    }
    std::vector<unsigned> references(mesh.vertices.size(),0U);
    for(auto i:mesh.indices) if(i<references.size()) ++references[i];
    for(std::size_t i=0;i+5<mesh.indices.size();i+=3) {
        const std::array<std::uint32_t,4> q{mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2],mesh.indices[i+5]};
        if(mesh.indices[i+3]!=q[0] || mesh.indices[i+4]!=q[2]) continue;
        bool valid=true;
        for(unsigned c=0;c<4;++c) {
            if(q[c]>=mesh.vertices.size() || references[q[c]]!=((c==0 || c==2)?2U:1U)) {valid=false;break;}
            for(unsigned d=0;d<c;++d) if(q[c]==q[d]) valid=false;
        }
        if(!valid) continue;
        const auto flags=mesh.vertices[q[0]].road_flags;
        const auto texture=(flags>>24U)&127U;
        if((flags&0x80000000U)==0 || !is_japanese_sign_texture(texture)) continue;
        float center=0;
        for(auto index:q) {
            const auto& v=mesh.vertices[index];
            if(v.road_flags!=flags) valid=false;
            center+=v.position[1]*.25F;
        }
        if(valid) for(auto index:q)
            if(!std::isfinite(centers[index])) centers[index]=center;
    }
    return centers;
}
inline float japanese_sign_world_height(float y,float center,float scale,
    float height_factor,float vertical_scale,float ground) {
    return std::isfinite(center) ? ground+scale*(center*height_factor*vertical_scale+(y-center)) :
        ground+y*scale*height_factor*vertical_scale;
}

enum class JapaneseSignRole : std::uint8_t {
    Storefront,
    RuralStorefront,
    UrbanStorefront,
    RuralSleeve,
    UrbanSleeve,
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
    // Storefronts use actual business identities. Wayfinding signs (parking,
    // bicycle, entrance) remain available to their dedicated callers only.
    constexpr std::array<std::uint32_t, 7U> rural_storefront{
        58U,59U,60U,61U,63U,67U,68U};
    constexpr std::array<std::uint32_t, 7U> urban_storefront{
        61U,62U,63U,64U,65U,66U,69U};
    constexpr std::array<std::uint32_t, 12U> storefront{
        58U,59U,60U,61U,62U,63U,64U,65U,66U,67U,68U,69U};
    constexpr std::array<std::uint32_t,3U> rural_sleeve{70U,71U,72U};
    constexpr std::array<std::uint32_t,4U> urban_sleeve{70U,71U,72U,73U};
    constexpr std::array<std::uint32_t, 4U> office{48U,64U,65U,66U};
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
    case JapaneseSignRole::RuralStorefront: return pick(rural_storefront);
    case JapaneseSignRole::UrbanStorefront: return pick(urban_storefront);
    case JapaneseSignRole::RuralSleeve: return pick(rural_sleeve);
    case JapaneseSignRole::UrbanSleeve: return pick(urban_sleeve);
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
    std::array<float,4> color={1,1,1,1},double image_aspect=4.0) {
    // The caller supplies a physical aperture, not permission to stretch type.
    // Preserve its centre and contain the complete lettering within that board.
    if(width<=0 || height<=0 || image_aspect<=0) return;
    const double fitted_height=std::min(height,width/image_aspect);
    bottom+=(height-fitted_height)*.5;
    width=fitted_height*image_aspect;height=fitted_height;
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
