#include "engine/graphics/night_signage_mesh.h"
#include <algorithm>
#include <cmath>

namespace metroplex::graphics {
namespace {
using Point = std::array<float,3>;
using Color = std::array<float,3>;

void append_sign_box(RoadRenderMesh& mesh, const std::array<Point,8>& points,
    const Color& front, const Color& sides, bool lit) {
    constexpr std::array<std::array<unsigned,4>,6> faces{{
        {{0,3,2,1}},{{4,5,6,7}},{{0,1,5,4}},
        {{3,7,6,2}},{{0,4,7,3}},{{1,2,6,5}},
    }};
    for (unsigned face=0; face<faces.size(); ++face) {
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        const bool luminous = lit && face==1U;
        const auto& color = face==1U ? front : sides;
        for (const auto index : faces[face]) {
            RoadRenderVertex vertex{};
            std::copy(points[index].begin(),points[index].end(),vertex.position);
            std::copy(color.begin(),color.end(),vertex.color);
            vertex.color[3] = 1.F;
            vertex.road_flags = 0x80000000U | (156U<<8U) | 30U;
            if (luminous) {
                vertex.road_flags |= 115U<<16U;
                vertex.asset_material = authored_sign_light_marker;
            }
            vertex.authored_texture_id = pack_authored_building_metadata(
                0U,0U,AuthoredBuildingMaterial::Sign,0U);
            mesh.vertices.push_back(vertex);
        }
        for (const unsigned i : {0U,1U,2U,0U,2U,3U}) mesh.indices.push_back(first+i);
    }
}

struct SignSpot {
    Point center;
    float width, height, depth, yaw;
    std::string_view identity;
    unsigned position = 0U;
    bool needs_backing = false;
};

std::vector<SignSpot> commercial_frontage_spots(const assets::AssetDocument& document) {
    const assets::AssetObject* fascia = nullptr;
    const assets::AssetObject* lintel = nullptr;
    const assets::AssetObject* main = nullptr;
    for (const auto& object : document.objects) {
        if (object.kind != assets::AssetObjectKind::Box || object.rotation_degrees != Point{}) continue;
        if (object.name == "[lod:body] Shop facade fascia mounting band") fascia = &object;
        const float top = object.position[1] + object.dimensions[1]*.5F;
        if (object.name.starts_with(assets::procgen::building_sign_spot_prefix) && top < 6.F)
            main = &object;
        if (object.name == "[lod:body] aperture wall" && object.position[2] > 0.F &&
            object.dimensions[0] > 2.F && object.dimensions[2] <= .21F &&
            top >= 2.8F && top <= 5.5F &&
            (!lintel || object.position[2] > lintel->position[2]+.02F ||
             (std::abs(object.position[2]-lintel->position[2])<=.02F &&
              object.dimensions[0]>lintel->dimensions[0])))
            lintel = &object;
    }
    const auto* mount = fascia ? fascia : lintel;
    if (!mount) return {};

    const float frontage = mount->dimensions[0];
    const unsigned count = frontage >= 9.F ? 3U : 2U;
    const float width = std::clamp((frontage-.42F)/count-.16F,.45F,2.8F);
    const float height = width*.25F;
    const float pitch = std::max(width+.18F,std::min(frontage/4.F,3.45F));
    const float face = mount->position[2]+mount->dimensions[2]*.5F;
    const float top = mount->position[1]+mount->dimensions[1]*.5F;
    // Set over the storefront sign band so existing fascia, awnings and
    // projecting signs keep their own positions. The prototype's two extra
    // signs sit on either side of its original entrance plate.
    const float center_x = main ? main->position[0] : mount->position[0];
    const float center_y = main ? main->position[1] : fascia ? top+.19F : top-height*.5F-.045F;
    constexpr float depth = .20F;
    const float front_limit = document.growable.footprint_depth*.5F;
    const float front = main ? main->position[2]+main->dimensions[2]*.5F : face+.095F;
    const float center_z = std::min(front,front_limit-height*.072F-.005F)-depth*.5F;
    std::vector<SignSpot> spots;
    for (unsigned i=0; i<count; ++i) {
        if (main && count==3U && i==1U) continue;
        const float x = center_x + (static_cast<float>(i)-static_cast<float>(count-1U)*.5F)*pitch;
        const unsigned position = main ? (i==0U ? 1U : 2U) : i;
        spots.push_back({{x,center_y,center_z},width,height,depth,0.F,
            main ? "main" : "frontage",position,true});
    }
    return spots;
}
} // namespace

bool append_building_signs(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    std::uint64_t building_id, std::size_t vertex_limit, std::size_t index_limit) {
    using namespace assets::procgen;
    if (!supports_building_signs(document)) return true;

    // Stage all of this building's inserts so a mesh budget failure cannot
    // leave a half-rendered wordmark or disconnect an entrance from its crown.
    RoadRenderMesh signs;
    constexpr float radians = .01745329251994329577F;
    auto spots = commercial_frontage_spots(document);
    for (const auto& object : document.objects) {
        if (object.kind == assets::AssetObjectKind::Box && object.name.starts_with(building_sign_spot_prefix))
            spots.push_back({object.position,object.dimensions[0],object.dimensions[1],object.dimensions[2],
                object.rotation_degrees[1],std::string_view(object.name).substr(building_sign_spot_prefix.size())});
    }
    for (const auto& spot : spots) {
        const float height = spot.height;
        if (height<=0.F) continue;
        const auto* design = choose_building_sign(document.growable.use,spot.width/height,
            building_id,spot.identity,spot.position);
        if (!design) continue;
        const float yaw = spot.yaw * radians;
        const float c = std::cos(yaw), s = std::sin(yaw);
        const float half_stroke = .052F * height;
        const float depth = .072F * height;
        const float front = spot.depth * .5F;
        const auto point = [&](float x,float y,float z) -> Point {
            return {spot.center[0]+x*c+z*s,spot.center[1]+y,spot.center[2]-x*s+z*c};
        };
        constexpr std::array<std::array<float,2>,4> corners{{{-1,-1},{1,-1},{1,1},{-1,1}}};
        if (spot.needs_backing) {
            std::array<Point,8> points{};
            for (unsigned i=0; i<points.size(); ++i)
                points[i] = point(corners[i%4][0]*spot.width*.5F,
                    corners[i%4][1]*height*.5F,i<4 ? -front : front);
            append_sign_box(signs,points,{.030F,.040F,.052F},{.060F,.068F,.079F},false);
        }
        const Color side_color{design->color[0]*.27F,design->color[1]*.27F,design->color[2]*.27F};
        for (const auto& stroke : design->strokes) {
            // The street-facing +Z side reads from native -X.
            const float dx = stroke.x0 - stroke.x1, dy = stroke.y1 - stroke.y0;
            const float length = std::hypot(dx,dy);
            const float ux = dx / length, uy = dy / length;
            const float half_length = length * height * .5F + half_stroke * .42F;
            const float x = -(stroke.x0 + stroke.x1) * height * .5F;
            const float y = (stroke.y0 + stroke.y1) * height * .5F;
            std::array<std::array<float,3>,8> points{};
            for (unsigned i=0; i<points.size(); ++i) {
                const float u = corners[i%4][0]*half_length;
                const float v = corners[i%4][1]*half_stroke;
                const float local_x = x + u*ux - v*uy;
                const float local_z = front + (i<4 ? -.005F : depth);
                points[i] = point(local_x,y+u*uy+v*ux,local_z);
            }
            append_sign_box(signs,points,design->color,side_color,true);
        }
    }
    if (mesh.vertices.size()+signs.vertices.size()>vertex_limit ||
        mesh.indices.size()+signs.indices.size()>index_limit) return false;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(),signs.vertices.begin(),signs.vertices.end());
    for (const auto index : signs.indices) mesh.indices.push_back(base+index);
    if (!mesh.structural_values.empty()) mesh.structural_values.resize(mesh.vertices.size(),254U);
    return true;
}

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
