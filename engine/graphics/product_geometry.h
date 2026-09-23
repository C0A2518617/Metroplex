#pragma once

#include "engine/graphics/road_render.h"
#include "shaders/vehicle_material.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace metroplex::graphics::product {

// Render-only contract: packed signed normals occupy road_profile ONLY on
// tagged actor vertices. The vertex shader restores profile zero before PS.
inline constexpr std::uint32_t smooth_normal_flag = 1U << 15U;
using Point = std::array<double, 3>;
using Color = std::array<float, 4>;
inline Point unit(Point v) {
    const auto length = std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
    if (length < 1e-12) return {0,1,0};
    for (auto& c : v) c /= length;
    return v;
}
inline std::uint32_t pack_normal(Point n) {
    n = unit(n);
    const auto encode = [](double c) { return static_cast<std::uint32_t>(
        std::lround(std::clamp(c*.5+.5,0.0,1.0)*1023.0)); };
    return encode(n[0]) | (encode(n[1]) << 10U) | (encode(n[2]) << 20U);
}

struct Builder {
    RoadRenderMesh& mesh;
    double x, y, z, heading;
    std::uint8_t code;
    std::uint32_t flags = 0, metadata = 0;
    float lateral = 0, distance = 0;

    void vertex(Point p, Point n, Color color) {
        const auto c=std::cos(heading), s=std::sin(heading);
        RoadRenderVertex v{};
        v.position[0]=static_cast<float>(x+p[0]*c-p[2]*s);
        v.position[1]=static_cast<float>(y+p[1]);
        v.position[2]=static_cast<float>(z+p[0]*s+p[2]*c);
        std::copy(color.begin(),color.end(),v.color);
        v.road_profile=pack_normal({n[0]*c-n[2]*s,n[1],n[0]*s+n[2]*c});
        v.road_flags=flags|smooth_normal_flag;
        v.asset_material=metadata;
        v.road_coordinates[0]=lateral;
        v.road_coordinates[1]=distance;
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(code);
    }
    void triangle(Point a, Point b, Point c, Color color) {
        const Point u{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
        const Point v{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
        const auto n=unit({u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]});
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(a,n,color); vertex(b,n,color); vertex(c,n,color);
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2});
    }
    void quad(Point a, Point b, Point c, Point d, Color color) {
        triangle(a,b,c,color); triangle(a,c,d,color);
    }
    // Circular, bevel-shouldered rubber tyre; separate planar alloy face and
    // five spokes expose wheel rotation rather than rotating a uniform disc.
    void wheel(double axle, double side, double radius, double width,
               double travel, double steering, float alpha=1) {
        Builder w{mesh,x+axle*std::cos(heading)-side*std::sin(heading),
            y+radius,z+axle*std::sin(heading)+side*std::cos(heading),
            heading+steering,code,flags,metadata,lateral,distance};
        if(code==50U) w.flags=vehicle_material_with(w.flags,vehicle_material_rubber);
        constexpr unsigned count=32;
        constexpr double tau=6.283185307179586;
        const Color tyre{.023F,.026F,.028F,alpha}, alloy{.43F,.46F,.48F,alpha};
        if(code==50U) {
            // Road wheels expose one alloy face. Keep the rubber shoulder's
            // real section, but spend no spokes/hub geometry inside the car.
            constexpr unsigned segments=24;
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            constexpr double section_z[]{-.50,-.47,-.31,.31,.47,.50};
            constexpr double section_r[]{.64,.90,1,1,.90,.64};
            for(unsigned ring=0;ring<6;++ring) for(unsigned i=0;i<segments;++i) {
                const double a=tau*i/segments;
                w.vertex({radius*section_r[ring]*std::cos(a),radius*section_r[ring]*std::sin(a),width*section_z[ring]},
                    {std::cos(a),std::sin(a),ring<2?-1.:ring>3?1.:0.},tyre);
            }
            for(unsigned ring=0;ring<5;++ring) for(unsigned i=0;i<segments;++i) {
                const auto a=first+ring*segments+i,b=first+ring*segments+(i+1)%segments;
                mesh.indices.insert(mesh.indices.end(),{a,b,a+segments,b,b+segments,a+segments});
            }
            w.flags=vehicle_material_with(w.flags,vehicle_material_metal);
            const double phase=-std::fmod(travel/radius,tau);
            for(double sign:{-1.,1.}) {
                if(side!=0 && sign*side<0) continue;
                const auto rim=static_cast<std::uint32_t>(mesh.vertices.size());
                constexpr double radii[]{.77,.68,.19},depths[]{.004,-.012,-.022};
                for(unsigned ring=0;ring<3;++ring) for(unsigned i=0;i<segments;++i) {
                    const double a=tau*i/segments;
                    w.vertex({radius*radii[ring]*std::cos(a),radius*radii[ring]*std::sin(a),sign*(width*.5+depths[ring])},
                        {ring==0?std::cos(a)*.25:0,ring==0?std::sin(a)*.25:0,sign},
                        ring==1?Color{.105F,.12F,.13F,alpha}:alloy);
                }
                w.vertex({0,0,sign*(width*.5-.022)},{0,0,sign},alloy);
                const auto tri=[&](unsigned a,unsigned b,unsigned c) {
                    if(sign>0) mesh.indices.insert(mesh.indices.end(),{rim+a,rim+b,rim+c});
                    else mesh.indices.insert(mesh.indices.end(),{rim+c,rim+b,rim+a});
                };
                for(unsigned i=0;i<segments;++i) {
                    const unsigned next=(i+1)%segments;
                    for(unsigned ring=0;ring<2;++ring) {const unsigned a=ring*segments;
                        tri(a+i,a+next,a+segments+next);tri(a+i,a+segments+next,a+segments+i);}
                    tri(72,48+i,48+next);
                }
                // Broad tapered spokes bridge the recessed dish, not five
                // hairlines painted on a flat black disc.
                for(unsigned i=0;i<5;++i) {
                    const double a=phase+tau*i/5;
                    const auto p=[&](double r,double angle,double depth){return Point{
                        radius*r*std::cos(angle),radius*r*std::sin(angle),sign*(width*.5+depth)};};
                    const auto a0=p(.19,a-.38,-.009),a1=p(.70,a-.13,-.003),
                        a2=p(.70,a+.13,-.003),a3=p(.19,a+.38,-.009);
                    if(sign>0) w.quad(a0,a1,a2,a3,alloy);else w.quad(a3,a2,a1,a0,alloy);
                }
            }
            return;
        }
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        const double zs[]{-width*.5,-width*.36,width*.36,width*.5};
        const double rs[]{radius*.88,radius,radius,radius*.88};
        for(unsigned ring=0;ring<4;++ring) for(unsigned i=0;i<count;++i) {
            const double a=tau*i/count;
            w.vertex({rs[ring]*std::cos(a),rs[ring]*std::sin(a),zs[ring]},
                {std::cos(a),std::sin(a),ring==0?-.5:(ring==3?.5:0)},tyre);
        }
        for(unsigned ring=0;ring<3;++ring) for(unsigned i=0;i<count;++i) {
            const auto a=base+ring*count+i,b=base+ring*count+(i+1)%count;
            mesh.indices.insert(mesh.indices.end(),{a,b,a+count,b,b+count,a+count});
        }
        const double phase=-std::fmod(travel/radius,tau);
        for(const double sign : {-1.,1.}) {
            if(code==50U) w.flags=vehicle_material_with(w.flags,vehicle_material_rubber);
            const double face=sign*(width*.5+.002);
            for(unsigned i=0;i<count;++i) {
                const auto a=tau*i/count,b=tau*(i+1)/count;
                const Point p{radius*.88*std::cos(a),radius*.88*std::sin(a),face};
                const Point q{radius*.88*std::cos(b),radius*.88*std::sin(b),face};
                if(sign>0) w.triangle({0,0,face},p,q,tyre);
                else w.triangle({0,0,face},q,p,tyre);
            }
            // Machined rim lip and central hub remain concentric while the
            // spokes turn. The old five bare strips resembled a painted star.
            if(code==50U) w.flags=vehicle_material_with(w.flags,vehicle_material_metal);
            for(unsigned i=0;code==50U && i<count;++i) {
                const double a=tau*i/count,b=tau*(i+1)/count;
                const auto point=[&](double r,double angle){return Point{
                    r*std::cos(angle),r*std::sin(angle),face+sign*.004};};
                const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
                const Point n{0,0,sign};
                w.vertex(point(radius*.72,a),n,alloy);w.vertex(point(radius*.81,a),n,alloy);
                w.vertex(point(radius*.81,b),n,alloy);w.vertex(point(radius*.72,b),n,alloy);
                if(sign>0) mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
                else mesh.indices.insert(mesh.indices.end(),{first+3,first+2,first,first+2,first+1,first});
                if(i%2==0) {
                    const auto h=point(radius*.16,a),j=point(radius*.16,tau*(i+2)/count);
                    if(sign>0) w.triangle({0,0,face+sign*.004},h,j,alloy);
                    else w.triangle({0,0,face+sign*.004},j,h,alloy);
                }
            }
            for(unsigned i=0;i<5;++i) {
                const auto a=phase+tau*i/5;
                const auto point=[&](double r,double angle) { return Point{
                    r*std::cos(angle),r*std::sin(angle),face+sign*.003}; };
                const auto a0=point(radius*.18,a-.36), a1=point(radius*.73,a-.10);
                const auto a2=point(radius*.73,a+.10), a3=point(radius*.18,a+.36);
                if(sign>0) w.quad(a0,a1,a2,a3,alloy); else w.quad(a3,a2,a1,a0,alloy);
            }
        }
    }
};

// Small rounded mirror: triangular foot, tapered shell and inset rear glass.
// 37 vertices, no unseen inner cap. Placement stays inside the old box mirror.
inline void vehicle_mirror(Builder& body,double x,double y,double side,Color paint) {
    const double sign=side<0?-1.:1.;
    auto shell=body;auto trim=body;trim.flags=vehicle_material_with(trim.flags,vehicle_material_plastic);
    const Color dark{.035F,.042F,.046F,paint[3]};
    trim.triangle({x+.035,y-.034,side-.025*sign},{x-.025,y-.034,side-.025*sign},
        {x,y-.008,side+.05*sign},dark);
    trim.triangle({x,y-.008,side+.05*sign},{x-.025,y-.034,side-.025*sign},
        {x+.035,y-.034,side-.025*sign},dark);
    const auto base=static_cast<std::uint32_t>(body.mesh.vertices.size());
    for(unsigned ring=0;ring<3;++ring) for(unsigned i=0;i<8;++i) {
        const double a=i*6.283185307179586/8;
        const double size=ring==0?.60:ring==1?1:.78;
        shell.vertex({x+.088*size*std::cos(a),y+.037*size*std::sin(a),side+sign*(.008+ring*.038)},
            {std::cos(a),std::sin(a),sign*.35},paint);
    }
    for(unsigned ring=0;ring<2;++ring) for(unsigned i=0;i<8;++i) {
        const auto a=base+ring*8+i,b=base+ring*8+(i+1)%8;
        if(sign>0) body.mesh.indices.insert(body.mesh.indices.end(),{a,b,a+8,b,b+8,a+8});
        else body.mesh.indices.insert(body.mesh.indices.end(),{a+8,b,a,b+8,b,a+8});
    }
    shell.vertex({x,y,side+sign*.084},{0,0,sign},paint);
    for(unsigned i=0;i<8;++i) {
        const auto a=base+16+i,b=base+16+(i+1)%8;
        if(sign>0) body.mesh.indices.insert(body.mesh.indices.end(),{base+24,a,b});
        else body.mesh.indices.insert(body.mesh.indices.end(),{base+24,b,a});
    }
    auto glass=body;glass.flags=vehicle_material_with(glass.flags,vehicle_material_glass);
    // Rearward-facing inset, not a silver square on the outside end cap.
    const Point a{x-.070,y-.022,side+.022*sign},b{x-.070,y+.022,side+.022*sign},
        c{x-.060,y+.024,side+.070*sign},d{x-.060,y-.024,side+.070*sign};
    if(sign>0) glass.quad(d,c,b,a,{.08F,.13F,.16F,paint[3]});
    else glass.quad(a,b,c,d,{.08F,.13F,.16F,paint[3]});
}

// A longitudinal loft with rounded-rectangle cross sections. Shared normals
// follow the actual changing shell, not independent box-face derivatives.
struct Section { double x, bottom, top, half_width; double curvature=.36; };
inline void loft(Builder& b, std::span<const Section> sections, Color color) {
    if(sections.size()<2) return;
    constexpr unsigned count=32;
    constexpr double tau=6.283185307179586;
    std::vector<Point> points;
    for(const auto& s:sections) for(unsigned i=0;i<count;++i) {
        const auto a=tau*i/count;
        const auto shape=[&](double v) { return std::copysign(std::pow(std::abs(v),s.curvature),v); };
        points.push_back({s.x,(s.top+s.bottom)*.5+(s.top-s.bottom)*.5*shape(std::sin(a)),
            s.half_width*shape(std::cos(a))});
    }
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(std::size_t ring=0;ring<sections.size();++ring) for(unsigned i=0;i<count;++i) {
        const auto& prev=points[ring*count+(i+count-1)%count];
        const auto& next=points[ring*count+(i+1)%count];
        const auto& left=points[(ring==0?0:ring-1)*count+i];
        const auto& right=points[std::min(ring+1,sections.size()-1)*count+i];
        const Point u{right[0]-left[0],right[1]-left[1],right[2]-left[2]};
        const Point v{next[0]-prev[0],next[1]-prev[1],next[2]-prev[2]};
        b.vertex(points[ring*count+i],unit({u[1]*v[2]-u[2]*v[1],
            u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]}),color);
    }
    for(unsigned ring=0;ring+1<sections.size();++ring) for(unsigned i=0;i<count;++i) {
        const auto a=base+ring*count+i,c=base+ring*count+(i+1)%count;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,a+count,c,c,a+count,c+count});
    }
    for(const auto ring : {std::size_t{0},sections.size()-1}) {
        const auto& s=sections[ring]; const Point center{s.x,(s.top+s.bottom)*.5,0};
        for(unsigned i=0;i<count;++i) {
            auto p=points[ring*count+i],q=points[ring*count+(i+1)%count];
            if(ring==0) b.triangle(center,p,q,color); else b.triangle(center,q,p,color);
        }
    }
}
} // namespace metroplex::graphics::product
