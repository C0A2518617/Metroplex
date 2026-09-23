#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace metroplex::graphics {
struct RiparianPropBounds { double radius, height; };
inline constexpr std::size_t riparian_reed_vertices=189U, riparian_reed_indices=882U;
inline constexpr std::size_t riparian_stone_vertices=38U, riparian_stone_indices=216U;
// Bounds are cylindrical, relative to the placement's ground-level origin.
inline RiparianPropBounds riparian_reed_bounds(double height,double radius) {
    return {std::clamp(std::isfinite(radius)?radius:.45,.30,.70),
        std::clamp(std::isfinite(height)?height:1.0,.60,1.40)};
}
inline constexpr RiparianPropBounds riparian_stone_bounds(unsigned variant) {
    constexpr std::array<RiparianPropBounds,3> shapes{{{.32,.28},{.48,.18},{.36,.46}}};
    return shapes[variant%3U];
}
namespace riparian_detail {
inline double random(std::uint64_t seed,std::uint64_t salt) {
    auto v=seed+salt*0x9e3779b97f4a7c15ULL;
    v=(v^(v>>30U))*0xbf58476d1ce4e5b9ULL;
    v=(v^(v>>27U))*0x94d049bb133111ebULL;
    return static_cast<double>((v^(v>>31U))>>11U)/9007199254740992.0;
}
inline void vertex(RoadRenderMesh& mesh,double x,double y,double z,
    std::array<float,3> color,double nx,double ny,double nz) {
    RoadRenderVertex v{};
    v.position[0]=static_cast<float>(x);v.position[1]=static_cast<float>(y);v.position[2]=static_cast<float>(z);
    std::copy(color.begin(),color.end(),v.color);v.color[3]=1;
    const double norm=std::abs(nx)+std::abs(ny)+std::abs(nz);
    nx/=norm;nz/=norm;
    if(ny<0) {const double old=nx;nx=(1-std::abs(nz))*(old<0?-1:1);nz=(1-std::abs(old))*(nz<0?-1:1);}
    v.road_coordinates[0]=static_cast<float>(nx);v.road_coordinates[1]=static_cast<float>(nz);
    // Smooth untextured normal, NOT broadleaf alpha-card metadata (bit 26).
    // No road_flags material/emission bits: ordinary sunlight/shadow response.
    v.asset_material=foliage_normal_material_marker;
    mesh.vertices.push_back(v);mesh.structural_values.push_back(254U);
}
}

// Variant 0: taller reed tuft; variant 1: lower, spreading sedge architecture.
// Individual leaves are solid tapered ribbons, never broadleaf texture cards.
inline void append_riparian_reeds(RoadRenderMesh& mesh,double x,double y,double z,
    double height,double radius,std::uint64_t seed,unsigned variant=0U) {
    const auto bounds=riparian_reed_bounds(height,radius);
    constexpr double tau=6.28318530717958647692;
    // Three rooted fans, not twelve parallel strips: high inner culms sit
    // above arching middle leaves and a low, outward-drooping skirt.
    const unsigned culms=variant%2U?4U:6U;
    for(unsigned blade=0;blade<21;++blade) {
        const auto rnd=[&](unsigned salt){return riparian_detail::random(seed,blade*19U+salt);};
        const double angle=blade*2.39996323+rnd(1)*.7+(seed&255U)*tau/256;
        const double dx=std::cos(angle),dz=std::sin(angle);
        const bool upright=blade<culms,outer=blade>=15U;
        const double fan=tau*(blade%3U)/3+(seed&255U)*tau/256;
        const double root=bounds.radius*(.09+.10*rnd(2));
        const double bend=bounds.radius*(upright?.14+.18*rnd(3):outer?.70+.10*rnd(3):.48+.20*rnd(3));
        const double tall=blade==0?1.0:upright?.78+.20*rnd(4):outer?.40+.19*rnd(4):.61+.23*rnd(4);
        const double width=upright?.010+.009*rnd(5):.024+.020*rnd(5);
        const bool dry=blade==5U || blade==17U;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned ring=0;ring<5;++ring) {
            const double t=ring*.25;
            const double radial=bend*(upright?t*t:(.25*t+.75*t*t));
            constexpr std::array<double,5> culm_y{0,.38,.72,.92,1},leaf_y{0,.50,.88,1,.79};
            constexpr std::array<double,5> leaf_width{.20,.95,1,.48,0};
            const double h=bounds.height*tall*(upright?culm_y[ring]:leaf_y[ring]);
            const double twist=angle+(.20+.65*rnd(7))*t;
            for(unsigned edge=0;edge<(ring==4?1U:2U);++edge) {
                const double spread=ring==4?0:(edge==0?-1:1)*width*(upright?1-.90*t:leaf_width[ring]);
                const float shade=static_cast<float>(.61+.26*t+.13*rnd(6));
                const std::array<float,3> color=dry?std::array<float,3>{.31F*shade,.29F*shade,.16F*shade}:
                    std::array<float,3>{.16F*shade,.25F*shade,.105F*shade};
                double px=std::cos(fan)*root+dx*radial-std::sin(twist)*spread;
                double pz=std::sin(fan)*root+dz*radial+std::cos(twist)*spread;
                const double distance=std::hypot(px,pz);
                if(distance>bounds.radius*.99) {px*=bounds.radius*.99/distance;pz*=bounds.radius*.99/distance;}
                riparian_detail::vertex(mesh,x+px,y+h,z+pz,
                    color,dx,.25+t*.45,dz);
            }
        }
        const auto triangle=[&](unsigned a,unsigned b,unsigned c) {
            mesh.indices.insert(mesh.indices.end(),{base+a,base+b,base+c,base+c,base+b,base+a});
        };
        for(unsigned ring=0;ring<3;++ring) {const unsigned a=ring*2;triangle(a,a+1,a+3);triangle(a,a+3,a+2);}
        triangle(6,7,8);
    }
}

// Rounded river cobble, flat oval pebble and taller weathered stone. Lower
// ring and underside lie on the origin plane, not half-buried bounding spheres.
inline void append_riparian_stone(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed,unsigned variant=0U) {
    variant%=3U;
    const auto bounds=riparian_stone_bounds(variant);
    constexpr double tau=6.28318530717958647692;
    constexpr std::array<double,3> widths{.53,.94,.65},levels{0,.32,.78};
    const double turn=riparian_detail::random(seed,1)*tau;
    const double aspect=variant==1?.62:variant==2?.79:.91;
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const auto add=[&](double px,double py,double pz,double nx,double ny,double nz,float shade) {
        riparian_detail::vertex(mesh,x+px*std::cos(turn)-pz*std::sin(turn),y+py,z+px*std::sin(turn)+pz*std::cos(turn),
            {.30F*shade,.29F*shade,.265F*shade},nx*std::cos(turn)-nz*std::sin(turn),ny,nx*std::sin(turn)+nz*std::cos(turn));
    };
    for(unsigned ring=0;ring<3;++ring) for(unsigned side=0;side<12;++side) {
        const double angle=tau*side/12;
        const double rough=.94+.06*riparian_detail::random(seed,side+20);
        const double r=bounds.radius*widths[ring]*rough;
        add(std::cos(angle)*r,bounds.height*levels[ring],std::sin(angle)*r*aspect,
            std::cos(angle),ring==0?-.65:ring==1?.08:.85,std::sin(angle)/aspect,
            static_cast<float>(.88+.12*riparian_detail::random(seed,side+ring*12+40)));
    }
    add(0,bounds.height,0,0,1,0,1);add(0,0,0,0,-1,0,.86F);
    for(unsigned side=0;side<12;++side) {
        const unsigned next=(side+1)%12;
        for(unsigned ring=0;ring<2;++ring) {const auto a=base+ring*12;
            mesh.indices.insert(mesh.indices.end(),{a+side,a+12+side,a+12+next,a+side,a+12+next,a+next});}
        mesh.indices.insert(mesh.indices.end(),{base+24+side,base+36,base+24+next,base+side,base+next,base+37});
    }
}
} // namespace metroplex::graphics
