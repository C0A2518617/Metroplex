#pragma once

#include "engine/graphics/product_geometry.h"

namespace metroplex::graphics::product {

inline constexpr double pedestrian_stride = 1.35;
struct WalkingFoot { double x, lift; };
inline WalkingFoot walking_foot(double metres, bool right) {
    const double cycles=metres/pedestrian_stride+(right?.5:0.0);
    const double phase=cycles-std::floor(cycles);
    if(phase<.5) return {pedestrian_stride*(.25-phase),0};
    const double swing=(phase-.5)*2;
    return {pedestrian_stride*(-.25+.5*swing*swing*(3-2*swing)),
        .105*std::sin(swing*3.141592653589793)};
}

// Smooth solid volumes: no translucent skin, colour-derived materials or
// extra lighting semantics. The caller owns world placement and road lighting.
inline void person_volume(Builder& b, Point center, Point radii, Color color,
                          Point axis={0,1,0}, unsigned sides=10, unsigned rings=6) {
    const auto y=unit(axis);
    const auto x=unit(Point{y[1],-y[0],0});
    const Point z{x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0]};
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    constexpr double pi=3.141592653589793;
    for(unsigned ring=0;ring<=rings;++ring) for(unsigned side=0;side<sides;++side) {
        const double latitude=-pi*.5+pi*ring/rings,angle=2*pi*side/sides;
        const Point n{std::cos(latitude)*std::cos(angle),std::sin(latitude),
            std::cos(latitude)*std::sin(angle)};
        Point p=center,normal{};
        for(unsigned k=0;k<3;++k) {
            p[k]+=x[k]*n[0]*radii[0]+y[k]*n[1]*radii[1]+z[k]*n[2]*radii[2];
            normal[k]=x[k]*n[0]/radii[0]+y[k]*n[1]/radii[1]+z[k]*n[2]/radii[2];
        }
        b.vertex(p,unit(normal),color);
    }
    for(unsigned r=0;r<rings;++r) for(unsigned s=0;s<sides;++s) {
        const auto a=base+r*sides+s,c=base+r*sides+(s+1)%sides;
        if(r>0) b.mesh.indices.insert(b.mesh.indices.end(),{a,a+sides,c});
        if(r+1<rings) b.mesh.indices.insert(b.mesh.indices.end(),{c,a+sides,c+sides});
    }
}

struct BodyRing { double y, depth, width; };
inline void person_torso(Builder& b, std::span<const BodyRing> rings, Color color) {
    constexpr unsigned sides=12;
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(std::size_t r=0;r<rings.size();++r) {
        const auto& prev=rings[r>0?r-1:r];const auto& next=rings[r+1<rings.size()?r+1:r];
        const double dy=next.y-prev.y,dx=(next.depth-prev.depth)/dy,dz=(next.width-prev.width)/dy;
        for(unsigned s=0;s<sides;++s) {
            const double a=s*6.283185307179586/sides,c=std::cos(a),sn=std::sin(a);
            b.vertex({rings[r].depth*c,rings[r].y,rings[r].width*sn},
                unit({rings[r].width*c,-dx*rings[r].width*c*c-dz*rings[r].depth*sn*sn,
                    rings[r].depth*sn}),color);
        }
    }
    for(unsigned r=0;r+1<rings.size();++r) for(unsigned s=0;s<sides;++s) {
        const auto a=base+r*sides+s,c=base+r*sides+(s+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+sides,c,c,a+sides,c+sides});
    }
    for(const auto r:{std::size_t{0},rings.size()-1}) for(unsigned s=0;s<sides;++s) {
        const double a=s*6.283185307179586/sides,c=(s+1)*6.283185307179586/sides;
        const Point p{rings[r].depth*std::cos(a),rings[r].y,rings[r].width*std::sin(a)};
        const Point q{rings[r].depth*std::cos(c),rings[r].y,rings[r].width*std::sin(c)};
        if(r==0) b.triangle({0,rings[r].y,0},p,q,color);
        else b.triangle({0,rings[r].y,0},q,p,color);
    }
}

inline void append_pedestrian(Builder& b, double metres, std::uint64_t identity,
                              Color clothes, bool walking=true) {
    const float alpha=clothes[3];
    const Color trousers{.075F,.095F,.13F,alpha},shoes{.028F,.032F,.037F,alpha};
    constexpr std::array<Color,4> skins{{{.72F,.52F,.38F,1},{.48F,.30F,.20F,1},
        {.82F,.65F,.50F,1},{.32F,.20F,.14F,1}}};
    auto skin=skins[(identity>>2U)%skins.size()];skin[3]=alpha;
    const Color hair{.065F,.038F,.023F,alpha};
    const double width=.94+static_cast<double>((identity>>6U)%7U)*.025;
    const double gait=metres*6.283185307179586/pedestrian_stride;
    const double bob=walking?.009*(1-std::cos(gait*2)):.065;
    const auto limb=[&](Point a,Point c,double radius,Color tint) {
        Point delta{};double length=0;
        for(unsigned k=0;k<3;++k){delta[k]=c[k]-a[k];length+=delta[k]*delta[k];}
        // A rounded tube keeps substantial width at joints, unlike stretched
        // spheres that tapered to pinpoints at every elbow and knee.
        const double extent=std::sqrt(length);
        const auto y=unit(delta),x=unit(Point{y[1],-y[0],0});
        const Point z{x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0]};
        const auto start=static_cast<std::uint32_t>(b.mesh.vertices.size());
        for(unsigned ring=0;ring<4;++ring) for(unsigned s=0;s<8;++s) {
            const double angle=s*6.283185307179586/8,c0=std::cos(angle),sn=std::sin(angle);
            const double t=ring/3.0,r=radius*(ring==0||ring==3?.85:1);
            Point point{},normal{};
            for(unsigned k=0;k<3;++k){normal[k]=x[k]*c0+z[k]*sn;point[k]=a[k]+y[k]*extent*t+normal[k]*r;}
            b.vertex(point,normal,tint);
        }
        for(unsigned ring=0;ring<3;++ring) for(unsigned s=0;s<8;++s) {
            const auto p=start+ring*8+s,q=start+ring*8+(s+1)%8;
            b.mesh.indices.insert(b.mesh.indices.end(),{p,p+8,q,q,p+8,q+8});
        }
        person_volume(b,a,{radius*.85,radius*.85,radius*.85},tint,{0,1,0},8,4);
    };
    for(const bool right : {false,true}) {
        const double side=right?1:-1,z=side*.09*width;
        const auto foot=walking?walking_foot(metres,right):WalkingFoot{0,0};
        const Point hip{0,.79+bob,z},ankle{foot.x,.085+foot.lift,z};
        // Two equal 0.40 m bones, solved in the sagittal plane. Knees bend
        // forwards while the stance foot remains fixed in world space.
        const double dx=ankle[0]-hip[0],dy=ankle[1]-hip[1];
        const double d=std::max(.001,std::hypot(dx,dy));
        const double bend=std::sqrt(std::max(0.0,.40*.40-d*d*.25));
        const Point knee{(hip[0]+ankle[0])*.5-dy/d*bend,
            (hip[1]+ankle[1])*.5+dx/d*bend,z};
        limb(hip,knee,.072*width,trousers);limb(knee,ankle,.056*width,trousers);
        person_volume(b,{foot.x+.05,.063+foot.lift,z},{.145,.063,.065},shoes,{0,1,0},10,5);
        const double swing=walking ? -foot.x*.55 : .015;
        const Point shoulder{0,1.32+bob,side*.19*width};
        const Point elbow{swing,1.08+bob,side*.225*width};
        const Point wrist{swing+.07,.88+bob,side*.235*width};
        limb(shoulder,elbow,.057*width,clothes);limb(elbow,wrist,.045*width,clothes);
        person_volume(b,{wrist[0],wrist[1]-.035,wrist[2]},{.043,.072,.043},skin,{0,1,0},8,5);
    }
    person_volume(b,{-.008,.83+bob,0},{.13,.16,.16*width},trousers);
    const std::array<BodyRing,6> shirt{{{.87+bob,.115,.155*width},
        {.95+bob,.12,.145*width},{1.18+bob,.135,.185*width},
        {1.30+bob,.125,.198*width},{1.355+bob,.09,.16*width},
        {1.395+bob,.063,.067*width}}};
    person_torso(b,shirt,clothes);
    person_volume(b,{.008,1.435+bob,0},{.062,.095,.064},skin);
    person_volume(b,{.018,1.59+bob,0},{.108,.145,.102},skin,{0,1,0},12,8);
    // A fitted cap of hair, ears and a small nose establish facing direction
    // without glowing eye pixels or an identical face texture on every actor.
    person_volume(b,{-.017,1.682+bob,0},{.103,.07,.105},hair,{0,1,0},12,6);
    person_volume(b,{.123,1.585+bob,0},{.025,.035,.023},skin,{0,1,0},8,4);
    for(double side:{-1.,1.}) person_volume(b,{.006,1.586+bob,side*.102},
        {.025,.039,.016},skin,{0,1,0},8,4);
}
} // namespace metroplex::graphics::product
