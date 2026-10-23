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
    for(unsigned ring=1;ring<rings;++ring) for(unsigned side=0;side<sides;++side) {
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
    const auto bottom=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(double sign:{-1.,1.}) {
        Point p=center,n{};for(unsigned k=0;k<3;++k){p[k]+=sign*y[k]*radii[1];n[k]=sign*y[k];}
        b.vertex(p,n,color);
    }
    for(unsigned r=0;r+2<rings;++r) for(unsigned s=0;s<sides;++s) {
        const auto a=base+r*sides+s,c=base+r*sides+(s+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+sides,c,c,a+sides,c+sides});
    }
    for(unsigned s=0;s<sides;++s) {
        const auto a=base+s,c=base+(s+1)%sides,upper=base+(rings-2)*sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{bottom,a,c,upper+s,bottom+1,upper+(s+1)%sides});
    }
}

struct BodyRing { double y, depth, width; double forward=0; };
inline void person_torso(Builder& b, std::span<const BodyRing> rings, Color color,bool cloth=false) {
    constexpr unsigned sides=12;
    const auto cloth_shape=[cloth](double v) {return cloth?std::copysign(std::pow(std::abs(v),.78),v):v;};
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(std::size_t r=0;r<rings.size();++r) {
        const auto& prev=rings[r>0?r-1:r];const auto& next=rings[r+1<rings.size()?r+1:r];
        const double dy=next.y-prev.y,dx=(next.depth-prev.depth)/dy,dz=(next.width-prev.width)/dy;
        for(unsigned s=0;s<sides;++s) {
            const double a=s*6.283185307179586/sides,c=std::cos(a),sn=std::sin(a);
            b.vertex({rings[r].forward+rings[r].depth*cloth_shape(c),rings[r].y,rings[r].width*cloth_shape(sn)},
                unit({rings[r].width*c,-dx*rings[r].width*c*c-dz*rings[r].depth*sn*sn,
                    rings[r].depth*sn}),color);
        }
    }
    for(unsigned r=0;r+1<rings.size();++r) for(unsigned s=0;s<sides;++s) {
        const auto a=base+r*sides+s,c=base+r*sides+(s+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+sides,c,c,a+sides,c+sides});
    }
    for(const auto r:{std::size_t{0},rings.size()-1}) {
        const auto cap=static_cast<std::uint32_t>(b.mesh.vertices.size());
        const Point normal{0,r==0?-1.:1.,0};
        b.vertex({rings[r].forward,rings[r].y,0},normal,color);
        for(unsigned s=0;s<sides;++s) {
            const double a=s*6.283185307179586/sides;
            b.vertex({rings[r].forward+rings[r].depth*cloth_shape(std::cos(a)),rings[r].y,rings[r].width*cloth_shape(std::sin(a))},normal,color);
        }
        for(unsigned s=0;s<sides;++s) {
            const auto p=cap+1+s,q=cap+1+(s+1)%sides;
            if(r==0) b.mesh.indices.insert(b.mesh.indices.end(),{cap,p,q});
            else b.mesh.indices.insert(b.mesh.indices.end(),{cap,q,p});
        }
    }
}

inline void append_pedestrian(Builder& b, double metres, std::uint64_t identity,
                              Color clothes, bool walking=true, unsigned everyday_activity=0U) {
    const float alpha=clothes[3];
    const Color trousers{.075F,.095F,.13F,alpha},shoes{.028F,.032F,.037F,alpha};
    constexpr std::array<Color,4> skins{{{.72F,.52F,.38F,1},{.48F,.30F,.20F,1},
        {.82F,.65F,.50F,1},{.32F,.20F,.14F,1}}};
    auto skin=skins[(identity>>2U)%skins.size()];skin[3]=alpha;
    const Color hair{.065F,.038F,.023F,alpha};
    const unsigned outfit=static_cast<unsigned>(identity%3U),hair_style=static_cast<unsigned>((identity/3U)%3U);
    Color trim=clothes;for(unsigned c=0;c<3;++c) trim[c]*=.68F;
    const double width=.94+static_cast<double>((identity>>6U)%7U)*.025;
    const double gait=metres*6.283185307179586/pedestrian_stride;
    const double bob=walking?.009*(1-std::cos(gait*2)):.065;
    const auto limb=[&](Point a,Point c,double radius,Color tint,bool sleeve=false) {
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
            const double t=ring/3.0,r=radius*(sleeve?
                std::array<double,4>{1.06,1.0,.87,.79}[ring]:(ring==0||ring==3?.85:1));
            Point point{},normal{};
            for(unsigned k=0;k<3;++k){normal[k]=x[k]*c0+z[k]*sn;point[k]=a[k]+y[k]*extent*t+
                (x[k]*c0*(sleeve?.90:1)+z[k]*sn)*r;}
            auto fabric=tint;
            if(sleeve) for(unsigned channel=0;channel<3;++channel)
                fabric[channel]*=static_cast<float>(.94+.06*c0*c0);
            b.vertex(point,normal,fabric);
        }
        for(unsigned ring=0;ring<3;++ring) for(unsigned s=0;s<8;++s) {
            const auto p=start+ring*8+s,q=start+ring*8+(s+1)%8;
            b.mesh.indices.insert(b.mesh.indices.end(),{p,p+8,q,q,p+8,q+8});
        }
        // A low sloping cloth shoulder replaces the protruding joint sphere.
        if(!sleeve) person_volume(b,a,{radius*.85,radius*.85,radius*.85},tint,{0,1,0},8,4);
        else {
            const auto cap=static_cast<std::uint32_t>(b.mesh.vertices.size());
            Point top=a;top[1]+=.021;top[2]*=.87;
            b.vertex(top,{0,1,0},tint);
            for(unsigned s=0;s<8;++s)
                b.mesh.indices.insert(b.mesh.indices.end(),{cap,start+s,start+(s+1)%8});
        }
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
        person_volume(b,{foot.x+.05,.074+foot.lift,z},{.145,.052,.065},shoes,{0,1,0},10,5);
        person_volume(b,{foot.x+.04,.012+foot.lift,z},{.15,.012,.067},shoes,{0,1,0},8,3);
        const double swing=walking ? -foot.x*.55 : .015;
        const Point shoulder{0,1.32+bob,side*.19*width};
        Point elbow{swing*.55+.020,1.08+bob,side*.225*width};
        Point wrist{swing+.07,.88+bob,side*.235*width};
        // Keep carrying/phone poses on the moving skeleton. An accessory
        // floating beside an unchanged walking hand reads as a mannequin.
        if (right && everyday_activity==3U) {
            elbow={.19,1.12+bob,.20*width}; wrist={.31,1.30+bob,.13*width};
        } else if (right && everyday_activity==4U) {
            elbow={.17,1.13+bob,.24*width}; wrist={.22,1.41+bob,.25*width};
        } else if (right && everyday_activity==5U) {
            elbow={.025,1.08+bob,.245*width}; wrist={.06,.88+bob,.30*width};
        }
        limb(shoulder,elbow,.057*width,clothes,true);limb(elbow,wrist,.045*width,outfit==0?skin:clothes);
        const auto cuff=outfit==0?elbow:wrist;
        person_volume(b,cuff,{.049*width,.018,.049*width},trim,{0,1,0},8,3);
        person_volume(b,{wrist[0],wrist[1]-.035,wrist[2]},{.033,.066,.038},skin,{0,1,0},8,5);
        person_volume(b,{wrist[0]+.028,wrist[1]-.024,wrist[2]-side*.022},
            {.018,.031,.019},skin,{.35,1,0},6,3);
    }
    person_volume(b,{-.008,.83+bob,0},{.13,.16,.16*width},trousers);
    std::array<BodyRing,6> shirt{{{.87+bob,.115,.155*width},
        {.95+bob,.12,.145*width},{1.18+bob,.135,.185*width},
        {1.30+bob,.127,.207*width},{1.355+bob,.093,.17*width},
        {1.395+bob,.063,.067*width}}};
    if(outfit==2) {shirt[0].y-=.045;shirt[0].depth+=.015;shirt[1].width+=.014;shirt[2].depth+=.010;}
    const auto shirt_begin=b.mesh.vertices.size();
    person_torso(b,shirt,clothes,true);
    // Broad front/back fabric panels with shallow asymmetric drape, not
    // extra seam lines floating over a perfectly inflated torso.
    for(unsigned ring=0;ring<6;++ring) for(unsigned s=0;s<12;++s) {
        auto& v=b.mesh.vertices[shirt_begin+ring*12+s];
        const double a=s*6.283185307179586/12;
        const float tone=static_cast<float>(.94+.06*std::abs(std::cos(a)));
        for(unsigned channel=0;channel<3;++channel) v.color[channel]*=tone;
    }
    const std::array<BodyRing,2> hem{{{shirt[0].y,.117+(outfit==2?.015:0),.157*width},
        {shirt[0].y+.025,.118+(outfit==2?.015:0),.158*width}}};
    person_torso(b,hem,trim);
    // Thin neckline follows the sloping shoulder; lower front opening avoids
    // the old thick horizontal doughnut surrounding the neck.
    const auto collar_base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned ring=0;ring<2;++ring) for(unsigned s=0;s<12;++s) {
        const double a=s*6.283185307179586/12,c=std::cos(a),sn=std::sin(a);
        const double depth=ring==0?.074:.064,width0=ring==0?.079:.068;
        b.vertex({depth*c,1.400+bob-.030*std::max(0.,c)-(ring==0?.009:0),width0*width*sn},
            unit({c*.3,1,sn*.3}),trim);
    }
    for(unsigned s=0;s<12;++s) {const auto a=collar_base+s,c=collar_base+(s+1)%12;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+12,c,c,a+12,c+12});}
    if(outfit!=0) {
        // Open overshirt/jacket lapels; no animated or oversized accessory.
        for(double side:{-1.,1.}) {
            const Point a{.080,1.375+bob,side*.046},c{.137,1.265+bob,side*.018},d{.110,1.34+bob,side*.093};
            if(side>0) b.triangle(a,c,d,trim);else b.triangle(d,c,a,trim);
        }
    }
    person_volume(b,{.008,1.435+bob,0},{.062,.095,.064},skin);
    const std::array<BodyRing,7> head{{{1.458+bob,.043,.044,.032},
        {1.485+bob,.074,.071,.025},{1.545+bob,.096,.098,.018},
        {1.598+bob,.103,.100,.012},{1.658+bob,.098,.095,.005},
        {1.710+bob,.076,.078,-.006},{1.735+bob,.028,.031,-.012}}};
    person_torso(b,head,skin);
    // A fitted cap of hair, ears and a small nose establish facing direction
    // without glowing eye pixels or an identical face texture on every actor.
    // Hairline varies around the head instead of a detached brown ellipsoid.
    const auto hair_base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    constexpr unsigned hair_sides=16;
    for(unsigned ring=0;ring<4;++ring) for(unsigned s=0;s<hair_sides;++s) {
        const double a=s*6.283185307179586/hair_sides,c=std::cos(a),sn=std::sin(a);
        const double ear_notch=.030*std::pow(std::abs(sn),6);
        const double low=1.642+.035*c-.016*std::max(0.,-c)+ear_notch+
            (hair_style==1?.012*sn:hair_style==2?-.008*(1-c):0)+.006*std::sin(s*2.4);
        const double level=ring==0?low:ring==1?1.704:ring==2?1.731:1.746;
        const double r=std::array<double,4>{.94,.85,.59,.24}[ring];
        const double part=std::pow(std::max(0.,std::cos(a-(hair_style==1?.8:-.6))),12);
        const double wave=1+.065*std::sin(s*1.9+hair_style)-.075*part;
        auto lock=hair;for(unsigned channel=0;channel<3;++channel)
            lock[channel]*=static_cast<float>(.86+.16*(.5+.5*std::sin(s*1.9+hair_style)));
        b.vertex({-.009+.108*r*c*wave,level+bob-.005*part*(ring>0?1:0),.104*r*sn*wave},
            unit({c,ring*.6,sn}),lock);
    }
    b.vertex({-.009,1.751+bob,0},{0,1,0},hair);
    for(unsigned s=0;s<hair_sides;++s) {
        const unsigned next=(s+1)%hair_sides;
        for(unsigned ring=0;ring<3;++ring) {const auto a=hair_base+ring*hair_sides;
            b.mesh.indices.insert(b.mesh.indices.end(),{a+s,a+hair_sides+s,a+next,a+next,a+hair_sides+s,a+hair_sides+next});}
        b.mesh.indices.insert(b.mesh.indices.end(),{hair_base+48+s,hair_base+64,hair_base+48+next});
    }
    person_volume(b,{.123,1.585+bob,0},{.025,.035,.023},skin,{0,1,0},8,4);
    const Color face_detail{skin[0]*.44F,skin[1]*.44F,skin[2]*.44F,alpha};
    for(double side:{-1.,1.}) person_volume(b,{.108,1.616+bob,side*.041},
        {.006,.008,.016},face_detail,{0,1,0},6,3);
    for(double side:{-1.,1.}) person_volume(b,{.006,1.586+bob,side*.102},
        {.025,.039,.016},skin,{0,1,0},8,4);
}
} // namespace metroplex::graphics::product
