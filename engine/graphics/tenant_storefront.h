#pragma once
#include "engine/building/parcel_building.h"
#include "engine/graphics/japanese_signs.h"

namespace metroplex::graphics {
[[nodiscard]] inline std::uint32_t tenant_sign_texture(building::TenantAppearance appearance,std::uint64_t id) {
    using A=building::TenantAppearance;
    switch(appearance) {
    case A::Retail:return id%2==0?58U:63U;
    case A::Dining:return std::array{59U,61U,67U,68U}[id%4];
    case A::Medical:return 65U;
    case A::Education:return 120U;
    case A::Office:return std::array{96U,97U,98U}[id%3];
    case A::Industrial:return 99U;
    case A::Logistics:return 100U;
    case A::Hospitality:return 66U;
    case A::Unspecified:return 0U;
    }
    return 0U;
}

// Update identity panels, preserving geometry/UV and all physical material
// bits. Wayfinding, parking, traffic signs and ordinary facade textures stay
// untouched. Vertical sleeves use their existing vertical generic artwork.
[[nodiscard]] inline bool apply_tenant_signage(RoadRenderMesh& mesh,std::size_t first_vertex,
    building::TenantAppearance appearance,std::uint64_t id) {
    const auto replacement=tenant_sign_texture(appearance,id);
    if(replacement==0)return false;
    bool found=false;
    for(std::size_t index=first_vertex;index<mesh.vertices.size();++index) {
        auto& vertex=mesh.vertices[index];
        if((vertex.road_flags&0x80000000U)==0)continue;
        const auto texture=(vertex.road_flags>>24U)&127U;
        if((texture>=58 && texture<=69)||(texture>=96 && texture<=101)||texture==120) {
            vertex.road_flags=(vertex.road_flags&0x80ffffffU)|(replacement<<24U);found=true;
        } else if(texture>=70 && texture<=73) {
            vertex.road_flags=(vertex.road_flags&0x80ffffffU)|(73U<<24U);
        }
    }
    return found;
}

inline void append_tenant_identity_plaque(RoadRenderMesh& mesh,const building::ParcelFootprint& footprint,
    float width,float depth,float sign_y,building::TenantAppearance appearance,std::uint64_t id) {
    const auto texture=tenant_sign_texture(appearance,id);
    if(texture==0)return;
    const float sign_width=std::clamp(width*.55F,.8F,3.6F);
    const double front=depth*.5+.045;
    append_japanese_sign_face(mesh,footprint.center_x-front*std::sin(footprint.rotation),sign_y,
        footprint.center_z+front*std::cos(footprint.rotation),sign_width,sign_width*.25F,
        footprint.rotation,texture);
}
}
