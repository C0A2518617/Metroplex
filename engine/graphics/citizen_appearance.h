#pragma once

#include "engine/graphics/pedestrian_geometry.h"
#include <string_view>

namespace metroplex::graphics::product {

// One appearance owns its silhouette AND palette. Never add a separate colour
// axis to the shared crowd templates (10 appearances * 8 poses * 3 LODs).
inline constexpr unsigned citizen_appearance_count = 10U;
inline constexpr unsigned citizen_gait_phase_count = 8U;
inline constexpr std::array<std::string_view, citizen_appearance_count> citizen_appearance_names{
    "Office jacket / briefcase", "Bob / skirt / tote", "Workwear / hard hat",
    "Hoodie / backpack", "Cardigan / long hair", "Long coat / brimmed hat",
    "Courier vest / satchel", "Puffer / scarf / beanie", "Apron / tied hair",
    "Sportswear / shorts / ponytail"};

[[nodiscard]] inline unsigned citizen_appearance_for_id(std::uint64_t id) noexcept {
    id += 0x9e3779b97f4a7c15ULL;
    id = (id ^ (id >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    id = (id ^ (id >> 27U)) * 0x94d049bb133111ebULL;
    return static_cast<unsigned>((id ^ (id >> 31U)) % citizen_appearance_count);
}

[[nodiscard]] inline unsigned citizen_gait_phase(double metres, unsigned lod=0U) noexcept {
    if(!std::isfinite(metres))return 0U;
    const unsigned phases=citizen_gait_phase_count >> std::min(lod,2U);
    double within_stride=std::fmod(metres,pedestrian_stride);
    if(within_stride<0)within_stride+=pedestrian_stride;
    return static_cast<unsigned>(within_stride/pedestrian_stride*phases) % phases;
}

[[nodiscard]] inline double citizen_gait_metres(unsigned phase, unsigned lod=0U) noexcept {
    const unsigned phases=citizen_gait_phase_count >> std::min(lod,2U);
    // Bin centres are invariant under re-quantization and avoid FP boundary flips.
    return (static_cast<double>(phase % phases)+.5)*pedestrian_stride/phases;
}

struct CitizenPalette { Color clothes, lower, skin, hair, accent; double width; };
inline constexpr std::array<CitizenPalette, citizen_appearance_count> citizen_palettes{{
    {{.16F,.21F,.29F,1},{.105F,.13F,.18F,1},{.72F,.52F,.38F,1},{.09F,.052F,.033F,1},{.68F,.25F,.22F,1},1.00},
    {{.72F,.59F,.43F,1},{.23F,.30F,.36F,1},{.48F,.30F,.20F,1},{.055F,.032F,.026F,1},{.73F,.68F,.55F,1},.95},
    {{.24F,.36F,.40F,1},{.16F,.23F,.27F,1},{.82F,.65F,.50F,1},{.17F,.095F,.052F,1},{.94F,.67F,.15F,1},1.09},
    {{.32F,.39F,.29F,1},{.14F,.20F,.28F,1},{.32F,.20F,.14F,1},{.045F,.030F,.024F,1},{.65F,.39F,.20F,1},1.05},
    {{.56F,.29F,.30F,1},{.21F,.20F,.26F,1},{.82F,.65F,.50F,1},{.23F,.12F,.059F,1},{.79F,.72F,.60F,1},.94},
    {{.44F,.42F,.36F,1},{.16F,.17F,.19F,1},{.72F,.52F,.38F,1},{.30F,.29F,.27F,1},{.31F,.27F,.22F,1},1.04},
    {{.72F,.42F,.16F,1},{.13F,.21F,.27F,1},{.48F,.30F,.20F,1},{.062F,.039F,.028F,1},{.81F,.80F,.67F,1},1.01},
    {{.24F,.33F,.47F,1},{.13F,.15F,.19F,1},{.32F,.20F,.14F,1},{.049F,.033F,.026F,1},{.71F,.32F,.24F,1},1.13},
    {{.77F,.72F,.62F,1},{.16F,.23F,.22F,1},{.72F,.52F,.38F,1},{.083F,.044F,.028F,1},{.34F,.43F,.32F,1},.98},
    {{.20F,.46F,.48F,1},{.11F,.16F,.23F,1},{.48F,.30F,.20F,1},{.055F,.033F,.026F,1},{.84F,.78F,.63F,1},.92}
}};

namespace citizen_detail {
inline void box(Builder& b,Point center,Point half,Color color) {
    for(unsigned axis=0;axis<3;++axis)for(double sign:{-1.,1.}) {
        const unsigned a=(axis+1)%3,c=(axis+2)%3;
        const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
        Point normal{};normal[axis]=sign;
        for(const auto uv:std::array<std::array<double,2>,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}}) {
            auto p=center;p[axis]+=sign*half[axis];p[a]+=uv[0]*half[a];p[c]+=uv[1]*half[c];
            b.vertex(p,normal,color);
        }
        if(sign>0)b.mesh.indices.insert(b.mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
        else b.mesh.indices.insert(b.mesh.indices.end(),{first,first+2,first+1,first,first+3,first+2});
    }
}

// A closed rounded tube retains width at knees/elbows. Stretched ellipsoids
// taper at both joints and make walking limbs look detached at street scale.
inline void limb(Builder& b,Point a,Point c,double radius,Color tint,unsigned sides) {
    Point axis{};for(unsigned k=0;k<3;++k)axis[k]=c[k]-a[k];
    const auto y=unit(axis),x=unit(Point{y[1],-y[0],0});
    const Point z{x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0]};
    const auto start=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(const auto& end:{a,c})for(unsigned side=0;side<sides;++side) {
        const double angle=side*6.283185307179586/sides;
        Point p=end,n{};for(unsigned k=0;k<3;++k) {
            n[k]=x[k]*std::cos(angle)+z[k]*std::sin(angle);p[k]+=n[k]*radius;
        }
        b.vertex(p,n,tint);
    }
    for(unsigned end=0;end<2;++end) {
        Point p=end?c:a,n{};for(unsigned k=0;k<3;++k) {
            n[k]=y[k]*(end?1.:-1.);p[k]+=n[k]*radius*.45;
        }
        b.vertex(p,n,tint);
    }
    for(unsigned side=0;side<sides;++side) {
        const auto p=start+side,q=start+(side+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{p,p+sides,q,q,p+sides,q+sides,
            start+2*sides,p,q,start+2*sides+1,q+sides,p+sides});
    }
}

// Closed faceted cloth loft with independent cap normals. The same profile is
// sampled more coarsely at distance; no discarded triangle subset or open skirt.
inline void cloth(Builder& b, std::span<const BodyRing> rings, Color color, unsigned sides) {
    const auto base = static_cast<std::uint32_t>(b.mesh.vertices.size());
    constexpr double tau = 6.283185307179586;
    for (std::size_t r=0; r<rings.size(); ++r) {
        const auto& previous=rings[r?r-1:r];
        const auto& next=rings[r+1<rings.size()?r+1:r];
        const double dy=next.y-previous.y;
        const double dd=(next.depth-previous.depth)/dy, dw=(next.width-previous.width)/dy;
        const double forward=(next.forward-previous.forward)/dy;
        for (unsigned s=0; s<sides; ++s) {
            const double a=tau*s/sides,c=std::cos(a),sn=std::sin(a);
            b.vertex({rings[r].forward+rings[r].depth*c,rings[r].y,rings[r].width*sn},
                unit({rings[r].width*c,-(dd*c+forward)*rings[r].width*c-
                    dw*rings[r].depth*sn*sn,rings[r].depth*sn}),color);
        }
    }
    for (unsigned r=0; r+1<rings.size(); ++r) for (unsigned s=0; s<sides; ++s) {
        const auto a=base+r*sides+s,c=base+r*sides+(s+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+sides,c,c,a+sides,c+sides});
    }
    for (const auto r:{std::size_t{0},rings.size()-1}) {
        const auto cap=static_cast<std::uint32_t>(b.mesh.vertices.size());
        const Point normal{0,r==0?-1.:1.,0};
        b.vertex({rings[r].forward,rings[r].y,0},normal,color);
        for (unsigned s=0; s<sides; ++s) {
            const double a=tau*s/sides;
            b.vertex({rings[r].forward+rings[r].depth*std::cos(a),rings[r].y,
                rings[r].width*std::sin(a)},normal,color);
        }
        for (unsigned s=0; s<sides; ++s) {
            const auto a=cap+1+s,c=cap+1+(s+1)%sides;
            if (r==0) b.mesh.indices.insert(b.mesh.indices.end(),{cap,a,c});
            else b.mesh.indices.insert(b.mesh.indices.end(),{cap,c,a});
        }
    }
}
} // namespace citizen_detail

// Production procedural citizen. +X is forward and y=0 is the sole contact
// plane. Model identity is a function only of appearance; actor ID, camera and
// insertion order cannot alter a cached face, body proportion or accessory.
inline void append_citizen(Builder& b, double metres, unsigned appearance,
                           std::uint32_t lod=0U, float alpha=1.0F, bool walking=true,
                           bool seated=false) {
    if(!std::isfinite(metres))return;
    // A long-lived actor and public preview may supply any finite distance.
    // Reduce it before multiplying by tau, which could otherwise overflow.
    metres=std::fmod(metres,pedestrian_stride);
    if(metres<0)metres+=pedestrian_stride;
    appearance%=citizen_appearance_count;lod=std::min(lod,2U);
    const bool active_walk=walking && !seated;
    if(lod>0U && active_walk) metres=citizen_gait_metres(citizen_gait_phase(metres,lod),lod);
    auto palette=citizen_palettes[appearance];
    for (auto* color:{&palette.clothes,&palette.lower,&palette.skin,&palette.hair,&palette.accent})
        (*color)[3]=alpha;
    const auto clothes=palette.clothes,lower=palette.lower,skin=palette.skin,
        hair=palette.hair,accent=palette.accent;
    const Color shoes{.035F,.041F,.048F,alpha},light{.84F,.82F,.74F,alpha};
    Color trim=clothes;for(unsigned k=0;k<3;++k)trim[k]*=.70F;
    const double w=palette.width;
    const unsigned sides=lod==0U?14U:lod==1U?8U:4U;
    const unsigned volume_sides=lod==0U?12U:lod==1U?8U:4U;
    const unsigned rings=lod==0U?7U:lod==1U?4U:2U;
    const double gait=metres*6.283185307179586/pedestrian_stride;
    const double bob=seated?-.34:(active_walk?.009*(1-std::cos(gait*2)):.02);
    const auto volume=[&](Point center,Point radii,Color tint,Point axis=Point{0,1,0}) {
        person_volume(b,center,radii,tint,axis,volume_sides,rings);
    };
    const auto limb=[&](Point a,Point c,double radius,Color tint) {
        if(lod<2U) citizen_detail::limb(b,a,c,radius,tint,volume_sides);
        else {
            Point center{},axis{};double length=0;
            for(unsigned k=0;k<3;++k){center[k]=(a[k]+c[k])*.5;axis[k]=c[k]-a[k];length+=axis[k]*axis[k];}
            volume(center,{radius,std::sqrt(length)*.5+radius*.45,radius},tint,axis);
        }
    };
    const bool skirt=appearance==1U,long_coat=appearance==5U,sports=appearance==9U;
    std::array<Point,2> wrists{};
    for (unsigned side_index=0;side_index<2;++side_index) {
        const bool right=side_index!=0;const double sign=right?1.:-1.;
        const auto foot=active_walk?walking_foot(metres,right):WalkingFoot{seated?.36:0.,0};
        const double z=sign*.09*w;
        const Point hip{0,.79+bob,z},ankle{foot.x,.085+foot.lift,z};
        const double dx=ankle[0]-hip[0],dy=ankle[1]-hip[1],d=std::max(.001,std::hypot(dx,dy));
        const double bend=std::sqrt(std::max(0.,.40*.40-d*d*.25));
        const Point knee=seated?Point{.34,.44,z}:
            Point{(hip[0]+ankle[0])*.5-dy/d*bend,(hip[1]+ankle[1])*.5+dx/d*bend,z};
        if(lod<2U) {
            limb(hip,knee,(sports?.079:.072)*w,skirt?skin:lower);
            limb(knee,ankle,.055*w,(skirt||sports)?skin:lower);
        } else limb(hip,ankle,.065*w,(skirt||sports)?skin:lower);
        if(sports && lod==2U) limb(hip,knee,.079*w,lower);
        volume({foot.x+.045,.050+foot.lift,z},{.142,.050,.065},sports?light:shoes);
        const Point shoulder{0,1.30+bob,sign*.19*w};
        const double swing=active_walk?-foot.x*.55:0.;
        Point elbow=seated?Point{.05,1.08+bob,sign*.220*w}:Point{swing*.55+.020,1.08+bob,sign*.225*w};
        Point wrist=seated?Point{.23,.96+bob,sign*.175*w}:Point{swing+.045,.88+bob,sign*.238*w};
        if(!seated && right && (appearance==0U||appearance==1U)) {
            elbow={.015,1.08+bob,.235*w};wrist={.025,.87+bob,.285*w};
        }
        wrists[side_index]=wrist;
        const double sleeve=appearance==7U?.077:appearance==3U?.069:.058;
        const Color sleeve_color=appearance==6U?lower:clothes;
        if(lod==0U) {
            volume(shoulder,{.056*w,.056,.056*w},sleeve_color);
            limb(shoulder,elbow,sleeve*w,sleeve_color);
            limb(elbow,wrist,.047*w,(sports||appearance==8U)?skin:sleeve_color);
        } else limb(shoulder,wrist,sleeve*w,sleeve_color);
        if(lod<2U) volume({wrist[0],wrist[1]-.030,wrist[2]},{.035,.057,.038},skin);
    }
    const double raw_hem=long_coat?.53:appearance==4U?.73:lod==2U?.76:.86;
    const double hem=seated?std::max(raw_hem,.46):raw_hem;
    const double depth=appearance==7U?.178:appearance==3U?.155:.134;
    if(lod<2U) volume({0,.83+bob,0},{.125,.13,.159*w},lower);
    const std::array<BodyRing,5> torso{{{hem,depth*.92,(long_coat?.245:.164)*w},
        {.96+bob,depth*.91,.158*w},{1.22+bob,depth,.196*w},
        {1.32+bob,depth*.91,.210*w},{1.425+bob,.070,.080*w}}};
    if(lod<2U) citizen_detail::cloth(b,torso,clothes,sides);
    else {
        const std::array<BodyRing,3> coarse{torso[0],torso[3],torso[4]};
        citizen_detail::cloth(b,coarse,clothes,sides);
    }
    if(skirt) {
        const std::array<BodyRing,3> skirt_rings{{{.47,.205,.245*w},
            {.70,.162,.195*w},{.93,.129,.155*w}}};
        citizen_detail::cloth(b,skirt_rings,lower,sides);
    }
    if(lod<2U) volume({.005,1.454+bob,0},{.056,.055,.058},skin);
    volume({.012,(lod==2U?1.580:1.600)+bob,0},{.096,lod==2U?.165:.128,.090},skin);
    // Fitted short cap forms the hairline, with independent masses for longer
    // cuts. Head coverings and large hair masses survive every LOD.
    volume({-.010,1.682+bob,0},{.102,.062,.099},hair);
    if(appearance==1U) {
        volume({-.048,1.590+bob,0},{.082,.115,lod==2U?.112:.102},hair);
        if(lod<2U) for(double sign:{-1.,1.})volume({.012,1.590+bob,sign*.088},{.055,.110,.028},hair);
    } else if(appearance==4U) {
        volume({-.078,1.455+bob,0},{.060,.210,.098},hair);
    } else if(appearance==8U) volume({-.110,1.654+bob,0},{.058,.058,.054},hair);
    else if(sports) volume({-.125,1.575+bob,0},{.044,.140,.044},hair,{-.45,1,0});
    if(lod==0U) {
        volume({.105,1.596+bob,0},{.020,.026,.018},skin);
        for(double sign:{-1.,1.})volume({.009,1.596+bob,sign*.090},{.018,.028,.012},skin);
        // Small matte facial planes follow the head surface. At street zoom
        // brows/eyes and the mouth provide expression without bright eye dots.
        const auto face_patch=[&](double y,double z,double half_y,double half_z,Color tint) {
            const double forward=.012+.096*std::sqrt(std::max(0.,1-
                std::pow((y-1.600)/.128,2)-std::pow(z/.090,2)))+.0015;
            person_volume(b,{forward,y+bob,z},{.003,half_y,half_z},tint,{0,1,0},4,2);
        };
        Color detail=skin;for(unsigned channel=0;channel<3;++channel)detail[channel]*=.38F;
        face_patch(1.622,-.033,.005,.011,detail);
        face_patch(1.622,.033,.005,.011,detail);
        for(unsigned channel=0;channel<3;++channel)detail[channel]=skin[channel]*.59F;
        face_patch(1.560,0,.0032,.020,detail);
    }
    if(appearance==0U) {
        // Shirt front, narrow tie, and briefcase joined to the carrying wrist.
        if(lod<2U) {
            const auto front_panel=[&](Point center,Point radii,Color tint,double lift) {
                RoadRenderMesh panel;
                Builder local{panel,0,0,0,0,b.code};
                person_volume(local,center,radii,tint,{0,1,0},volume_sides,rings);
                const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
                double front=0;
                for(const auto& ring:torso)front=std::max(front,ring.depth);
                for(auto& vertex:panel.vertices) {
                    // Bound the entire panel against every torso triangle,
                    // not only sampled vertices on a differently triangulated
                    // surface. Keep its depth thin enough to read as fabric.
                    vertex.position[0]=static_cast<float>(front+lift+
                        (vertex.position[0]-center[0])/radii[0]*.0015);
                    Point normal{};
                    for(unsigned k=0;k<3;++k)normal[k]=double((vertex.road_profile>>(10U*k))&1023U)*2./1023.-1.;
                    normal[0]*=radii[0]/.0015;
                    b.vertex({vertex.position[0],vertex.position[1],vertex.position[2]},unit(normal),tint);
                }
                for(const auto index:panel.indices)b.mesh.indices.push_back(first+index);
            };
            front_panel({.124,1.27+bob,0},{.018,.13,.060},light,.004);
            front_panel({.143,1.25+bob,0},{.012,.11,.018},accent,.008);
        }
        const auto& hand=wrists[1];
        const Point bag_pos=seated?Point{.24,.145,.26*w}:Point{hand[0],hand[1]-.25,hand[2]};
        citizen_detail::box(b,bag_pos,{.158,.145,.044},lower);
        limb({bag_pos[0]-.055,bag_pos[1]+.135,bag_pos[2]},seated?Point{bag_pos[0],bag_pos[1]+.20,bag_pos[2]}:hand,.014,lower);
        limb(seated?Point{bag_pos[0],bag_pos[1]+.20,bag_pos[2]}:hand,{bag_pos[0]+.055,bag_pos[1]+.135,bag_pos[2]},.014,lower);
    } else if(appearance==1U) {
        const auto& hand=wrists[1];
        const Point bag_pos=seated?Point{.24,.19,.26*w}:Point{hand[0],hand[1]-.25,hand[2]};
        volume(bag_pos,{.136,.19,.076},accent);
        limb({bag_pos[0]-.067,bag_pos[1]+.125,bag_pos[2]},seated?Point{bag_pos[0],bag_pos[1]+.20,bag_pos[2]}:hand,.015,accent);
        limb(seated?Point{bag_pos[0],bag_pos[1]+.20,bag_pos[2]}:hand,{bag_pos[0]+.067,bag_pos[1]+.125,bag_pos[2]},.015,accent);
    } else if(appearance==2U) {
        volume({-.005,1.744+bob,0},{.130,.085,.129},accent);
        volume({.025,1.701+bob,0},{.170,.017,.148},accent);
        if(lod<2U) for(double sign:{-1.,1.})
            volume({.137,1.21+bob,sign*.073},{.010,.055,.047},trim);
    } else if(appearance==3U) {
        volume({-.080,1.40+bob,0},{.120,.107,.14},trim);
        volume({-.197,1.13+bob,0},{.101,.224,.160},accent);
        if(lod<2U) for(double sign:{-1.,1.})
            limb({.047,1.31+bob,sign*.13},{.135,1.00+bob,sign*.11},.019,accent);
    } else if(appearance==4U) {
        volume({.132,1.14+bob,0},{.015,.21,.069},accent);
        if(lod<2U) for(double sign:{-1.,1.})
            volume({.136,.89+bob,sign*.093},{.016,.068,.043},trim);
    } else if(appearance==5U) {
        volume({0,1.746+bob,0},{.117,.090,.112},accent);
        volume({.019,1.702+bob,0},{.183,.022,.161},accent);
        if(lod<2U) {
            const std::array<BodyRing,2> belt{{{.975+bob,.128,.166*w},
                {1.008+bob,.131,.171*w}}};
            citizen_detail::cloth(b,belt,accent,sides);
        }
    } else if(appearance==6U) {
        volume({-.006,1.738+bob,0},{.116,.061,.112},lower);
        volume({.105,1.701+bob,0},{.121,.014,.105},lower);
        volume({-.11,.92+bob,-.25*w},{.116,.192,.080},lower);
        limb({.06,1.33+bob,.16*w},{.16,.93+bob,-.17*w},.023,accent);
        if(lod<2U) for(double y:{1.08,1.25}) {
            const double width=(y<1.2?.178:.204)*w;
            const std::array<BodyRing,2> band{{{y-.012+bob,.139,width},
                {y+.012+bob,.139,width+.003}}};
            citizen_detail::cloth(b,band,accent,sides);
        }
    } else if(appearance==7U) {
        volume({-.011,1.75+bob,0},{.115,.090,.115},accent);
        volume({0,1.421+bob,0},{.091,.052,.098},accent);
        volume({.154,1.255+bob,-.061},{.021,.18,.037},accent);
        if(lod<2U) for(double y:{.99,1.13,1.26}) {
            const double width=(y<1.05?.166:y<1.2?.187:.205)*w;
            const double band_depth=y<1.05?.169:y<1.2?.18:.177;
            const std::array<BodyRing,2> band{{{y-.008+bob,band_depth,width},
                {y+.008+bob,band_depth,width+.002}}};
            citizen_detail::cloth(b,band,trim,sides);
        }
    } else if(appearance==8U) {
        const std::array<BodyRing,3> apron{{{.58,.171,.19*w,.02},
            {.95,.141,.16*w,.018},{1.25,.146,.125*w,.018}}};
        citizen_detail::cloth(b,apron,accent,sides);
        if(lod<2U) volume({.184,.86+bob,0},{.010,.064,.076},trim);
    } else if(sports && lod<2U) {
        for(double sign:{-1.,1.})
            limb({.046,1.29+bob,sign*.163*w},{.13,1.06+bob,sign*.124*w},.016,accent);
    }
}

} // namespace metroplex::graphics::product
