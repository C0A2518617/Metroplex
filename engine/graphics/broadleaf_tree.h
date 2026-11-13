#pragma once

#include "engine/graphics/road_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

inline constexpr std::size_t broadleaf_tree_vertices = 636U;
inline constexpr std::size_t broadleaf_tree_indices = 1'962U;
// Distinguishes compact standalone crowns from complete mature-tree models.
// Bit 29 is a ground-UV modifier only when the separate ground bit 30 is set.
inline constexpr std::uint32_t compact_foliage_crown_marker = 1U << 29U;

inline void append_compact_foliage_crown(RoadRenderMesh& mesh,double x,double y,
    double z,double radius,double height,std::array<float,4> color,
    std::uint64_t seed,unsigned segments, bool double_winding = true, bool normalized_prototype = false) {
    constexpr double tau=6.28318530717958647692;
    // Exactly the old hull's index cost (24 * segments), but disconnected,
    // masked branchlets break its opaque sphere silhouette.
    const unsigned cards=segments*2;
    for(unsigned card=0;card<cards;++card) {
        const double t=(card+.5)/cards;
        const double azimuth=card*2.39996323+(seed&255U)*tau/255.0;
        const double band=std::sin(t*3.14159265358979323846);
        const double cx=x+std::cos(azimuth)*radius*.40*band;
        const double cz=z+std::sin(azimuth)*radius*.40*band;
        const double cy=y+height*(.24+t*.52);
        const double roll=card*1.324717957;
        const double tilt=std::sin(card*2.173)*.9;
        const double ux=std::cos(azimuth)*std::cos(tilt),uy=std::sin(tilt),uz=std::sin(azimuth)*std::cos(tilt);
        const double vx=-std::sin(azimuth)*std::cos(roll)-uy*std::cos(azimuth)*std::sin(roll);
        const double vy=std::cos(tilt)*std::sin(roll);
        const double vz=std::cos(azimuth)*std::cos(roll)-uy*std::sin(azimuth)*std::sin(roll);
        const double extent=radius*(.43+.03*std::sin(card*1.7));
        const double width=extent*.65;
        const double nx=std::cos(azimuth)*band,nz=std::sin(azimuth)*band,ny=.45+t*.40;
        const double norm=std::abs(nx)+ny+std::abs(nz);
        const auto nu=static_cast<std::uint32_t>((nx/norm*.5+.5)*31+.5);
        const auto nv=static_cast<std::uint32_t>((nz/norm*.5+.5)*31+.5);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& q:std::array<std::array<double,2>,4>{{{{-1,-1}},{{1,-1}},{{1,1}},{{-1,1}}}}) {
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(cx+ux*q[0]*extent+vx*q[1]*width);
            const auto vertical_offset = uy*q[0]*extent+vy*q[1]*width;
            v.position[1]=static_cast<float>(normalized_prototype ? vertical_offset :
                std::clamp(cy+vertical_offset,y,y+height));
            v.position[2]=static_cast<float>(cz+uz*q[0]*extent+vz*q[1]*width);
            std::copy(color.begin(),color.end(),v.color);
            const float shade=static_cast<float>(.58+.24*t+.10*std::sin(card*1.32));
            for(unsigned c=0;c<3;++c) v.color[c]*=shade;
            v.road_coordinates[0]=static_cast<float>(q[0]);v.road_coordinates[1]=static_cast<float>(q[1]);
            if (normalized_prototype) v.color[3] = static_cast<float>(cy);
            v.asset_material=foliage_normal_material_marker|(1U<<26U)|compact_foliage_crown_marker|
                static_cast<std::uint32_t>(seed&255U)|(160U<<8U)|(nu<<16U)|(nv<<21U);
            mesh.vertices.push_back(v);mesh.structural_values.push_back(254U);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
        if (double_winding)
            mesh.indices.insert(mesh.indices.end(),{base,base+2,base+1,base,base+3,base+2});
    }
}

// Fixed topology and seed: camera distance never changes the tree silhouette.
// Leaves use the shared colour/depth alpha-mask contract, including depth writes.
inline void append_broadleaf_tree(RoadRenderMesh& mesh, double x, double y,
    double z, double height, double radius, std::uint64_t seed,
    unsigned species, std::array<float, 4> lower, std::array<float, 4> upper) {
    constexpr double tau = 6.28318530717958647692;
    const auto random = [seed](std::uint64_t salt) {
        auto v = seed ^ (salt * 0x9E3779B97F4A7C15ULL);
        v = (v ^ (v >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        v = (v ^ (v >> 27U)) * 0x94D049BB133111EBULL;
        return static_cast<double>((v ^ (v >> 31U)) >> 11U) / 9007199254740992.0;
    };
    const auto add = [&](double px, double py, double pz, std::array<float, 4> color) {
        RoadRenderVertex v{};
        v.position[0] = static_cast<float>(px);
        v.position[1] = static_cast<float>(py);
        v.position[2] = static_cast<float>(pz);
        std::copy(color.begin(), color.end(), v.color);
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(254U);
    };
    // Tapered limbs with rings perpendicular to each limb, rather than vertical
    // prisms stretched diagonally. Bark variation follows the limb, not camera.
    const auto limb = [&](std::array<double, 3> a, std::array<double, 3> b,
        double thickness, unsigned sides, unsigned salt) {
        const double dx=b[0]-a[0], dy=b[1]-a[1], dz=b[2]-a[2];
        const double length=std::sqrt(dx*dx+dy*dy+dz*dz);
        const double horizontal=std::hypot(dx,dz);
        const double ux=horizontal>.0001 ? -dz/horizontal : 1.0;
        const double uz=horizontal>.0001 ? dx/horizontal : 0.0;
        const double vx=dy*uz/length, vy=(dz*ux-dx*uz)/length, vz=-dy*ux/length;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned ring=0;ring<2;++ring) for(unsigned side=0;side<sides;++side) {
            const double angle=tau*side/sides;
            const double r=thickness*(ring ? .38 : 1.0);
            const auto& p=ring ? b : a;
            const float shade=static_cast<float>(.78+random(salt+side)*.30);
            add(p[0]+r*(ux*std::cos(angle)+vx*std::sin(angle)),
                std::max(y,p[1]+r*vy*std::sin(angle)),
                p[2]+r*(uz*std::cos(angle)+vz*std::sin(angle)),
                {.24F*shade,.19F*shade,.13F*shade,upper[3]});
            mesh.vertices.back().road_flags=0x8000dc0aU;
        }
        for(unsigned side=0;side<sides;++side) {
            const auto next=(side+1)%sides;
            mesh.indices.insert(mesh.indices.end(),{base+side,base+sides+next,base+sides+side,
                base+side,base+next,base+sides+next});
        }
    };
    species%=4U;
    const double maturity=std::clamp((height-3.5)/5.5,0.0,1.0);
    // Japanese garden profiles, retaining the caller's planting envelope and
    // fixed card budget: tiered pine, narrow evergreen hedge tree, low maple,
    // and branching crape myrtle. These are silhouettes, not botanical meshes.
    constexpr std::array<double,4> profile_height{1.0,1.0,.78,.94};
    constexpr std::array<double,4> profile_width{1.0,.48,1.04,.88};
    constexpr std::array<double,4> fork_offset{0,.08,-.035,-.015};
    height*=profile_height[species];
    const double fork_height=.38-maturity*.13+fork_offset[species];
    const double lean_x=(random(3)-.5)*radius*(species==3 ? .42 : .20);
    const double lean_z=(random(4)-.5)*radius*(species==3 ? .36 : .20);
    const double bole_radius=height*(.018+maturity*.004);
    // A rooted, bent bole needs a root flare and a narrow neck, not a single
    // cone. Mature trees fork lower and spread into scaffold limbs; saplings
    // keep the higher leader. Nine sides soften the old hexagonal silhouette.
    constexpr unsigned trunk_sides=9;
    const auto trunk_base=static_cast<std::uint32_t>(mesh.vertices.size());
    const std::array<double,4> ring_height{0,.025,fork_height,.65};
    const std::array<double,4> ring_radius{1.18+maturity*.17,1.0,.69,.24};
    const std::array<double,4> ring_bend{0,.10,.75,1.40};
    for(unsigned ring=0;ring<4;++ring) for(unsigned side=0;side<trunk_sides;++side) {
        const double angle=tau*side/trunk_sides+random(2)*.6;
        const double buttress=ring==0 ? 1.0+.11*std::cos(angle*3+random(8)*tau) : 1.0;
        const double r=bole_radius*ring_radius[ring]*buttress;
        const float shade=static_cast<float>(.82+random(1000+side)*.21);
        add(x+lean_x*ring_bend[ring]+std::cos(angle)*r,
            y+height*ring_height[ring]*(ring==1 ? 1.0+.20*std::sin(angle*2.0) : 1.0),
            z+lean_z*ring_bend[ring]+std::sin(angle)*r,
            {.24F*shade,.19F*shade,.13F*shade,upper[3]});
        mesh.vertices.back().road_flags=0x8000dc0aU;
    }
    for(unsigned ring=0;ring<3;++ring) for(unsigned side=0;side<trunk_sides;++side) {
        const auto a=trunk_base+ring*trunk_sides+side;
        const auto b=trunk_base+ring*trunk_sides+(side+1)%trunk_sides;
        mesh.indices.insert(mesh.indices.end(),{a,a+trunk_sides,b+trunk_sides,a,b+trunk_sides,b});
    }
    for(unsigned cluster=0;cluster<12;++cluster) {
        // Three uneven scaffold systems carry distinct leaders, outer masses
        // and smaller hanging branchlets. Their gaps expose branch crotches.
        const unsigned scaffold=cluster/4,terminal=cluster%4;
        const double axis=scaffold*2.18+random(1)*tau+(random(30+scaffold)-.5)*.38;
        constexpr std::array<double,4> terminal_angle{-.08,-.47,.49,.18};
        const double azimuth=axis+terminal_angle[terminal];
        const double taper=profile_width[species]*(.86+random(40+scaffold)*.14);
        constexpr std::array<std::array<double,4>,4> branch_spread{{
            {{.17,.49,.43,.30}},{{.10,.31,.22,.35}},
            {{.24,.49,.46,.35}},{{.17,.49,.43,.27}}}};
        const double spread=radius*branch_spread[species][terminal]*taper;
        const double cx=x+lean_x*.4+std::cos(azimuth)*spread;
        const double cz=z+lean_z*.4+std::sin(azimuth)*spread;
        constexpr std::array<std::array<double,4>,4> branch_height{{
            {{.85,.47,.66,.66}},{{.89,.64,.78,.51}},
            {{.76,.62,.70,.60}},{{.84,.52,.69,.60}}}};
        // Pine tiers remain, but irregular scaffold heights and thicker sprays
        // break forest-wide horizontal shelves without adding leaf cards.
        const double scaffold_lift=species==0 ? (random(1500+scaffold)-.5)*.10 : 0.0;
        const double tier=std::clamp(branch_height[species][terminal]+(random(20+scaffold)-.5)*
            (species==0 ? .10 : species==3 ? .17 : .075)+scaffold_lift+
            (terminal==3 ? (1-maturity)*.04 : 0),.36,.94);
        const double cy=y+height*tier;
        const std::array<double,3> junction{
            x+lean_x*.8+std::cos(axis)*radius*.22,
            y+height*(fork_height+.16+scaffold*.015),
            z+lean_z*.8+std::sin(axis)*radius*.22};
        if(terminal==0)
            limb({x+lean_x*.75,y+height*(fork_height+scaffold*.022),z+lean_z*.75},
                junction,bole_radius*.62,4,1100+cluster*4);
        else if(terminal<3)
            limb(junction,{cx,cy,cz},bole_radius*.29,4,1100+cluster*4);
        for(unsigned spray=0;spray<11;++spray) {
            const unsigned salt=200+cluster*100+spray*7;
            const double angle=spray*2.39996323+random(salt)*tau;
            const double mass=(terminal==0 ? .96 : terminal==1 ? 1.04 : terminal==2 ? .86 : .76)*
                (.88+random(90+cluster)*.22);
            // Reuse five of the existing terminal sprays as intermediate
            // branch layers. Two sit deeper toward the scaffold and three
            // retain a shallower offset; the other six remain at the tip.
            // This builds real overlapping foliage behind the silhouette,
            // without new cards, detached masses or a filled-in branch crotch.
            const double inward=species==0 ? (spray<2 ? .18 : spray<5 ? .08 : 0) : spray<2 ? .38 : spray<5 ? .20 : 0;
            const double px=std::lerp(cx,junction[0],inward)+std::cos(angle)*radius*.08*mass;
            const double pz=std::lerp(cz,junction[2],inward)+std::sin(angle)*radius*.08*mass;
            const double vertical_spread=species==0 ? .085 : species==2 ? .075 : .14;
            const double py=std::lerp(cy,junction[1],inward)+(random(salt+1)-.5)*height*vertical_spread*mass;
            // Rolled terminal branchlet cards cover street and aerial views.
            const double tilt=(random(salt+2)-.5)*(species==0 ? 1.05 : 2.5);
            // Pine sprays lie in horizontal branch pads; a few upright cards
            // retain street-view coverage within each shallow tier.
            const double roll=species==0 ? (spray%4==0 ? tau*.25 : (random(salt+3)-.5)*.90) : random(salt+3)*tau;
            const double ux=std::cos(angle)*std::cos(tilt);
            const double uy=std::sin(tilt), uz=std::sin(angle)*std::cos(tilt);
            const double vx=-std::sin(angle)*std::cos(roll)-uy*std::cos(angle)*std::sin(roll);
            const double vy=std::cos(tilt)*std::sin(roll);
            const double vz=std::cos(angle)*std::cos(roll)-uy*std::sin(angle)*std::sin(roll);
            const double desired_extent=radius*(.25+random(salt+4)*.060)*taper*mass;
            // Entire cards, not just their centres, must stay in the caller's
            // circular planting envelope, including the broad spreading type.
            const double card_aspect=species==0 ? .48 : .68;
            const double extent=std::min({desired_extent,
                std::max(radius*.02,radius-std::hypot(px-x,pz-z))/std::sqrt(1.0+card_aspect*card_aspect),
                std::max(height*.002,std::min(py-y,y+height-py))/
                    std::max(.001,std::abs(uy)+card_aspect*std::abs(vy))});
            const double width=extent*card_aspect;
            // Crown-biased normals avoid alternating black/white leaf cards.
            const double nx=(px-x)/radius, nz=(pz-z)/radius;
            const double ny=.30+std::max(.0,(py-y)/height-.55)*1.6;
            const double norm=std::abs(nx)+ny+std::abs(nz);
            const auto nu=static_cast<std::uint32_t>((nx/norm*.5+.5)*31+.5);
            const auto nv=static_cast<std::uint32_t>((nz/norm*.5+.5)*31+.5);
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto& q:std::array<std::array<double,2>,4>{{{{-1,-1}},{{1,-1}},{{1,1}},{{-1,1}}}}) {
                auto color=lower;
                const float tone=static_cast<float>(.14+(tier-.5)*.8+random(salt+5)*.30);
                const float occlusion=static_cast<float>(species==0 ? .88+random(salt+6)*.12 :
                    terminal==0 ? .72 : .83+random(salt+6)*.13);
                for(unsigned c=0;c<3;++c) color[c]=std::lerp(lower[c],upper[c],tone)*occlusion;
                if(species==0) {
                    color[0]*=.86F;color[1]*=.93F;color[2]*=.96F;
                } else if(species==1) {
                    color[0]*=.80F;color[1]*=.94F;color[2]*=.92F;
                } else if(species==2) {
                    // A single outer maple spray group changes colour before
                    // the rest: restrained autumn variation, not a red tree.
                    const float autumn=cluster==8U ? .48F : .045F;
                    for(unsigned c=0;c<3;++c)
                        color[c]=std::lerp(color[c],std::array<float,3>{.33F,.12F,.055F}[c],autumn);
                } else if(spray==10U&&cluster%4U==0U) {
                    // Three flower clusters among 132 leaf cards leave the
                    // branching green crown dominant in summer/autumn views.
                    color[0]=.43F;color[1]=.15F;color[2]=.27F;
                }
                add(px+ux*q[0]*extent+vx*q[1]*width,
                    py+uy*q[0]*extent+vy*q[1]*width,
                    pz+uz*q[0]*extent+vz*q[1]*width,color);
                auto& leaf=mesh.vertices.back();
                leaf.road_coordinates[0]=static_cast<float>(q[0]);
                leaf.road_coordinates[1]=static_cast<float>(q[1]);
                const auto flex=static_cast<std::uint32_t>(std::clamp((leaf.position[1]-y)/height,0.0,1.0)*255);
                leaf.asset_material=foliage_normal_material_marker|(1U<<26U)|
                    static_cast<std::uint32_t>(seed&255U)|(flex<<8U)|(nu<<16U)|(nv<<21U);
            }
            mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3,
                base,base+2,base+1,base,base+3,base+2});
        }
    }
}

} // namespace metroplex::graphics
