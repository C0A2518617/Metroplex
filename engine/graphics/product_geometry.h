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

// A longitudinal loft with rounded-rectangle cross sections. Shared normals
// follow the actual changing shell, not independent box-face derivatives.
struct Section { double x, bottom, top, half_width; };
inline void loft(Builder& b, std::span<const Section> sections, Color color) {
    if(sections.size()<2) return;
    constexpr unsigned count=32;
    constexpr double tau=6.283185307179586;
    std::vector<Point> points;
    for(const auto& s:sections) for(unsigned i=0;i<count;++i) {
        const auto a=tau*i/count;
        const auto shape=[](double v) { return std::copysign(std::pow(std::abs(v),.36),v); };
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
