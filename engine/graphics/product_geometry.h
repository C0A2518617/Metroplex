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

// E233-like section, independent of the generic symmetric product loft.
// The main shell is 2.86 m wide; glazing/trim and the existing boarding
// envelope are separate dimensions. Do not replace this with the 2.95 m
// published overall width without also reviewing platform clearance.
inline constexpr std::array<std::array<double,2>,13> commuter_section{{
    {1.00,1.335},{1.17,1.355},{1.40,1.408},{1.59,1.430},
    {3.10,1.430},{3.28,1.413},{3.44,1.360},{3.58,1.265},
    {3.69,1.120},{3.77,.910},{3.815,.630},{3.83,.320},{3.835,0.0}}};
inline double commuter_half_width(double y) {
    for(std::size_t i=1;i<commuter_section.size();++i) {
        const auto a=commuter_section[i-1],b=commuter_section[i];
        if(y<=b[0]) return a[1]+(b[1]-a[1])*std::clamp((y-a[0])/(b[0]-a[0]),0.,1.);
    }
    return 0;
}
struct CommuterOpening { double x,y,width,height; };
inline void commuter_body(Builder& b,double length,std::span<const CommuterOpening> openings,Color silver,Color roof) {
    const double end=length*.5-.06, shoulder=length*.5-.36;
    const auto taper=[&](double x){return 1.-.10*std::clamp((std::abs(x)-shoulder)/.30,0.,1.);};
    const auto point=[&](double x,double y,double side){
        const double end_fraction=std::clamp((std::abs(x)-shoulder)/.30,0.,1.);
        return Point{x,y-.28*std::max(0.,(y-3.10)/.735)*end_fraction,
            side*commuter_half_width(y)*taper(x)};
    };
    // Only the wall is split at opening boundaries. Roof strips remain long,
    // avoiding a roof grid proportional to the number of side windows.
    std::vector<double> xs{-end,-shoulder,shoulder,end}, ys{1.,1.17,1.40,1.59,3.10};
    for(const auto& o:openings) {xs.push_back(o.x-o.width*.5);xs.push_back(o.x+o.width*.5);ys.push_back(o.y);ys.push_back(o.y+o.height);}
    const auto sort_unique=[](auto& v){std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end(),[](double a,double c){return std::abs(a-c)<1e-8;}),v.end());};
    sort_unique(xs);sort_unique(ys);
    for(double side:{-1.,1.}) {
        const auto wall=static_cast<std::uint32_t>(b.mesh.vertices.size());
        for(double x:xs)for(double y:ys) {
            const double slope=(commuter_half_width(y+.001)-commuter_half_width(y-.001))/.002;
            const double nx=std::abs(x)>shoulder+.001?std::copysign(commuter_half_width(y)/3.,x):0;
            b.vertex(point(x,y,side),unit({nx,-slope,side}),silver);
        }
        const auto stride=static_cast<std::uint32_t>(ys.size());
        for(std::size_t i=1;i<xs.size();++i)for(std::size_t j=1;j<ys.size();++j) {
            const double cx=(xs[i-1]+xs[i])*.5,cy=(ys[j-1]+ys[j])*.5;
            if(std::any_of(openings.begin(),openings.end(),[&](const auto& o){return std::abs(cx-o.x)<o.width*.5 && cy>o.y && cy<o.y+o.height;}))continue;
            const auto a=wall+static_cast<std::uint32_t>((i-1)*ys.size()+j-1),
                e=a+stride,c=e+1,d=a+1;
            if(side>0)b.mesh.indices.insert(b.mesh.indices.end(),{a,e,c,a,c,d});
            else b.mesh.indices.insert(b.mesh.indices.end(),{a,c,e,a,d,c});
        }
        const std::array<double,4> roof_x{{-end,-shoulder,shoulder,end}};
        for(std::size_t k=1;k<roof_x.size();++k) {
            const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
            for(double x:{roof_x[k-1],roof_x[k]})for(std::size_t j=4;j<commuter_section.size();++j) {
                const auto prev=commuter_section[j-1],next=commuter_section[std::min(j+1,commuter_section.size()-1)];
                const double fraction=std::clamp((std::abs(x)-shoulder)/.30,0.,1.);
                const double ny=j+1==commuter_section.size()?1:(prev[1]-next[1])*taper(x);
                const double nz=j+1==commuter_section.size()?0:side*(next[0]-prev[0])*(1-.28/.735*fraction);
                const double nx=fraction>0?std::copysign(
                    ny*.28/.30*(commuter_section[j][0]-3.10)/.735+
                    std::abs(nz)*commuter_section[j][1]/3.,x):0;
                const Point n=unit({nx,ny,nz});
                b.vertex(point(x,commuter_section[j][0],side),n,roof);
            }
            constexpr unsigned count=9;
            for(unsigned j=0;j+1<count;++j) {
                const auto a=base+j,c=a+count+1,d=a+1,e=a+count;
                if(side>0)b.mesh.indices.insert(b.mesh.indices.end(),{a,e,c,a,c,d});
                else b.mesh.indices.insert(b.mesh.indices.end(),{a,c,e,a,d,c});
            }
        }
    }
    // A floor and end bulkheads close the shell, never the side openings.
    b.quad(point(-end,1,-1),point(end,1,-1),point(end,1,1),point(-end,1,1),silver);
    for(double x:{-end,end})for(double side:{-1.,1.})for(std::size_t j=1;j<commuter_section.size();++j) {
        const auto a=point(x,commuter_section[j-1][0],side),c=point(x,commuter_section[j][0],side);
        const Point d{x,c[1],0},e{x,a[1],0};
        if(j+1==commuter_section.size()) {
            if(x*side>0)b.triangle(a,e,c,silver);else b.triangle(c,e,a,silver);
        } else if(x*side>0)b.quad(a,e,d,c,silver);else b.quad(c,d,e,a,silver);
    }
}

// Eight-corner annulus, not a filled plate. The inner contour can be set
// behind the outer contour to give glazing a real reveal in clay renders.
inline void commuter_reveal(Builder b,const CommuterOpening& o,double side,
    double outer_depth,double inner_depth,double border,double radius,Color color,
    bool follow_section=false) {
    const auto outline=[](double w,double h,double r){return std::array<std::array<double,2>,8>{{
        {-w*.5+r,0},{w*.5-r,0},{w*.5,r},{w*.5,h-r},
        {w*.5-r,h},{-w*.5+r,h},{-w*.5,h-r},{-w*.5,r}}};};
    const auto outer=outline(o.width,o.height,0),inner=outline(o.width-2*border,o.height-2*border,radius);
    std::array<Point,16> points{};
    for(unsigned ring=0;ring<2;++ring)for(unsigned i=0;i<8;++i) {
        const auto uv=ring==1?inner[i]:outer[i];
        const double y=o.y+uv[1]+(ring==1?border:0);
        points[ring*8+i]={o.x+uv[0],y,side*(ring==1?inner_depth:
            follow_section?commuter_half_width(y)+outer_depth:outer_depth)};
    }
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned ring=0;ring<2;++ring)for(unsigned i=0;i<8;++i) {
        const auto prev=points[ring*8+(i+7)%8],next=points[ring*8+(i+1)%8];
        const auto a=points[i],c=points[8+i];
        const Point u{next[0]-prev[0],next[1]-prev[1],next[2]-prev[2]},
            v{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
        b.vertex(points[ring*8+i],unit({side*(u[1]*v[2]-u[2]*v[1]),
            side*(u[2]*v[0]-u[0]*v[2]),side*(u[0]*v[1]-u[1]*v[0])}),color);
    }
    const auto triangle=[&](unsigned a,unsigned c,unsigned d) {
        if(side>0)b.mesh.indices.insert(b.mesh.indices.end(),{base+a,base+c,base+d});
        else b.mesh.indices.insert(b.mesh.indices.end(),{base+d,base+c,base+a});
    };
    for(unsigned i=0;i<8;++i) {
        const auto j=(i+1)%8;
        if(i%2==0)triangle(i,j,j+8);
        triangle(i,j+8,i+8);
    }
}

} // namespace metroplex::graphics::product
