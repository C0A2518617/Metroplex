#include "engine/graphics/night_signage_mesh.h"
#include <cmath>

namespace metroplex::graphics {
bool append_night_sign_panel(RoadRenderMesh& mesh, const assets::procgen::NightSignPanel& p,
    double x, double z, double rotation, float ground, std::size_t vertex_limit, std::size_t index_limit) {
    if (mesh.vertices.size()+16U>vertex_limit || mesh.indices.size()+36U>index_limit ||
        p.cell>=std::size(assets::procgen::night_sign_cells)) return false;
    const auto& cell=assets::procgen::night_sign_cells[p.cell];
    const float tx=p.tangent[0], tz=p.tangent[1], nx=-tz, nz=tx;
    const float c=static_cast<float>(std::cos(rotation)), s=static_cast<float>(std::sin(rotation));
    const float gain=p.kind==assets::procgen::NightSignKind::Billboard ? 6.F :
        p.kind==assets::procgen::NightSignKind::TopLogo ? 5.F :
        p.kind==assets::procgen::NightSignKind::Station ? 4.F :
        p.kind==assets::procgen::NightSignKind::Vertical ? 3.5F : 2.8F;
    const auto quad=[&](std::array<std::array<float,3>,4> local, bool printed, bool mirror=false) {
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned i=0;i<4;++i) {
            const auto& a=local[i];
            const float lx=p.center[0]+tx*a[0]+nx*a[2];
            const float lz=p.center[2]+tz*a[0]+nz*a[2];
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(x)+lx*c-lz*s;
            v.position[1]=ground+p.center[1]+a[1];
            v.position[2]=static_cast<float>(z)+lx*s+lz*c;
            v.color[0]=v.color[1]=v.color[2]=printed?1.F:.045F; v.color[3]=1.F;
            v.road_flags=0x80000000U | 12U | (120U<<8U);
            if (printed) {
                v.road_coordinates[0]=cell.uv[((i==0||i==3)!=mirror)?0:2];
                v.road_coordinates[1]=cell.uv[i<2?3:1];
                v.authored_texture_id=pack_authored_building_metadata(cell.texture_id,0,AuthoredBuildingMaterial::Sign,0);
                // A sign-only gain, decoded in the shader after the usual
                // albedo path. No window schedule/aviation blink metadata.
                v.asset_material=static_cast<std::uint32_t>(std::lround(gain*16.F))<<8U;
            }
            mesh.vertices.push_back(v);
        }
        for(const unsigned i:{0U,1U,2U,0U,2U,3U})mesh.indices.push_back(first+i);
    };
    const float w=p.width*.5F,h=p.height*.5F,d=.075F;
    if (p.kind==assets::procgen::NightSignKind::Banner) {
        // Two cloth faces and two dark horizontal bars, still 16 vertices.
        // Each bar is a double-sided strip; its four vertices span
        // the width and 5cm depth. No extra objects or draw calls are needed.
        quad({{{-w,-h,.003F},{w,-h,.003F},{w,h,.003F},{-w,h,.003F}}},true,true);
        quad({{{w,-h,-.003F},{-w,-h,-.003F},{-w,h,-.003F},{w,h,-.003F}}},true);
        for (const float ybar : {-h,h}) {
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            quad({{{-w-.06F,ybar-.025F,-.025F},{w+.06F,ybar-.025F,-.025F},
                {w+.06F,ybar+.025F,.025F},{-w-.06F,ybar+.025F,.025F}}},false);
            // Back faces of the thin bar reuse its vertices.
            for (const unsigned i:{2U,1U,0U,3U,2U,0U}) mesh.indices.push_back(first+i);
        }
        if(!mesh.structural_values.empty())mesh.structural_values.resize(mesh.vertices.size(),254U);
        return true;
    }
    // Winding and UV orientation face outward on both sides of each blade.
    quad({{{-w,-h,d},{w,-h,d},{w,h,d},{-w,h,d}}},true,true);
    quad({{{w,-h,-d},{-w,-h,-d},{-w,h,-d},{w,h,-d}}},true);
    const auto shell=static_cast<std::uint32_t>(mesh.vertices.size());
    quad({{{-w,-h,d},{w,-h,d},{w,h,d},{-w,h,d}}},false);
    quad({{{-w,-h,-d},{w,-h,-d},{w,h,-d},{-w,h,-d}}},false);
    mesh.indices.resize(mesh.indices.size()-12U);
    for(const unsigned i:{0U,4U,5U,0U,5U,1U,3U,2U,6U,3U,6U,7U,
        0U,3U,7U,0U,7U,4U,1U,5U,6U,1U,6U,2U})mesh.indices.push_back(shell+i);
    // Rail meshes carry a structural byte for every vertex; ordinary building
    // meshes leave this stream empty and the upload path supplies authored=254.
    if(!mesh.structural_values.empty())mesh.structural_values.resize(mesh.vertices.size(),254U);
    return true;
}
} // namespace metroplex::graphics
