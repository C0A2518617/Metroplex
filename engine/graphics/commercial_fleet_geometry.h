#pragma once
#include "engine/graphics/liftback_surfaces.h"
#include "engine/graphics/liftback_wheels.h"
#include "engine/graphics/japanese_plate_geometry.h"
#include <vector>

namespace metroplex::graphics::product::commercial_fleet {
// Full-size, metre-scale silhouettes. Cargo dimensions are an authored
// standard-body aluminium-van configuration, rather than a stretched cab.
struct Dimensions { double length, width, height, wheelbase, front_axle, rear_axle, radius; };
inline constexpr Dimensions van_dimensions{4.695,1.695,1.980,2.570,1.4175,-1.1525,.3465};
inline constexpr Dimensions truck_dimensions{5.000,1.890,2.850,2.490,1.435,-1.055,.350};
inline constexpr Dimensions kei_truck_dimensions{3.395,1.475,1.765,1.905,1.105,-.800,.263};
inline constexpr Dimensions dimensions(std::uint8_t style) {
    return style==4?van_dimensions:style==5?truck_dimensions:kei_truck_dimensions;
}

namespace detail {
inline constexpr double pi=3.14159265358979323846;
using liftback::patch; using liftback::mix; using liftback::add; using liftback::sub;
using liftback::mul; using liftback::cross; using liftback::dot;
inline unsigned tess(std::uint32_t lod,unsigned close,unsigned middle,unsigned distant) {
    return lod==0?close:lod==1?middle:distant;
}
inline Builder material(Builder b,std::uint32_t kind) {
    b.code=50;b.flags=vehicle_material_with(b.flags|(1U<<8U),kind);
    b.flags &= ~(vehicle_clear_glazing_flag|vehicle_clearcoat_flag);
    if(kind==vehicle_material_paint)b.flags|=vehicle_clearcoat_flag;
    return b;
}
inline void box(Builder b,Color c,Point p,Point h,double bevel=.008) {
    // Large thin cargo panels need planar normals. The generic rounded cube's
    // corner normals otherwise interpolate over a metre-wide plate and make
    // the aluminium doors or load-bed gates look inflated.
    if(std::max({h[0],h[1],h[2]})>25*std::min({h[0],h[1],h[2]})) {
        for(unsigned axis=0;axis<3;++axis)for(double sign:{-1.,1.}) {
            const unsigned a=(axis+1)%3,cross_axis=(axis+2)%3;
            Point normal{};normal[axis]=sign;
            const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
            for(const auto uv:std::array<std::array<double,2>,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}}) {
                auto q=p;q[axis]+=sign*h[axis];q[a]+=uv[0]*h[a];q[cross_axis]+=uv[1]*h[cross_axis];
                b.vertex(q,normal,c);
            }
            if(sign>0)b.mesh.indices.insert(b.mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
            else b.mesh.indices.insert(b.mesh.indices.end(),{base,base+2,base+1,base,base+3,base+2});
        }
        return;
    }
    const double r=std::min(bevel,std::min({h[0],h[1],h[2]})*.80);
    liftback::rounded_box(b,c,p,h,r,0);
}
inline void polygon(Builder b,std::span<const Point> points,Color color,Point outward) {
    if(points.size()<3)return;
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(const auto& p:points)b.vertex(p,outward,color);
    for(unsigned i=1;i+1<points.size();++i) {
        if(dot(cross(sub(points[i],points[0]),sub(points[i+1],points[0])),outward)>=0)
            b.mesh.indices.insert(b.mesh.indices.end(),{first,first+i,first+i+1});
        else b.mesh.indices.insert(b.mesh.indices.end(),{first,first+i+1,first+i});
    }
}
inline void rod(Builder b,Color color,Point a,Point c,double radius,unsigned sides=8) {
    const auto axis=unit(sub(c,a));
    const auto u=unit(cross(axis,std::abs(axis[1])<.9?Point{0,1,0}:Point{1,0,0}));
    const auto v=cross(axis,u);
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned end=0;end<2;++end)for(unsigned i=0;i<sides;++i) {
        const double angle=2*pi*i/sides;
        const auto n=add(mul(u,std::cos(angle)),mul(v,std::sin(angle)));
        b.vertex(add(end?c:a,mul(n,radius)),n,color);
    }
    for(unsigned i=0;i<sides;++i) {
        const auto p=first+i,q=first+(i+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{p,q,p+sides,q,q+sides,p+sides});
    }
}
inline void polyline(Builder b,Color color,std::span<const Point> points,double radius,unsigned sides=8) {
    for(unsigned i=1;i<points.size();++i)rod(b,color,points[i-1],points[i],radius,sides);
}
struct Palette {
    Color paint, rubber, black, darkmetal, silver, upholstery, pane, white, red, amber;
    explicit Palette(Color p):paint(p),rubber{.034F,.037F,.040F,p[3]},black{.024F,.029F,.031F,p[3]},
        darkmetal{.17F,.19F,.20F,p[3]},silver{.55F,.59F,.61F,p[3]},upholstery{.09F,.105F,.11F,p[3]},
        pane{.12F,.18F,.17F,p[3]},white{.89F,.94F,.96F,p[3]},red{.66F,.018F,.024F,p[3]},
        amber{.93F,.25F,.025F,p[3]}{}
};
struct Parts {
    Builder paint,plastic,rubber,metal,glass,lamp;
    Parts(Builder b,std::uint32_t lod):paint(material(b,vehicle_material_paint)),
        plastic(material(b,vehicle_material_plastic)),rubber(material(b,vehicle_material_rubber)),
        metal(material(b,vehicle_material_metal)),glass(material(b,vehicle_material_glass)),
        lamp(material(b,vehicle_material_glass)) {
        if(lod<2)glass.flags|=vehicle_clear_glazing_flag;
        lamp.code=52;
    }
};

// Rounded sidewalls, recessed commercial steel dish and ventilated rim.
// The holes are open sectors, with a brake disc behind, never painted stars.
inline void wheel(Builder b,const Palette& colors,double axle,double side,double track,
    double radius,double tyre_width,double travel,double steering,std::uint32_t lod,bool front,
    bool inside_dual=false) {
    b.x+=axle*std::cos(b.heading)-side*track*std::sin(b.heading);
    b.z+=axle*std::sin(b.heading)+side*track*std::cos(b.heading);
    b.y+=radius;if(front)b.heading+=steering;
    auto rubber=material(b,vehicle_material_rubber),alloy=material(b,vehicle_material_metal),
        dark=material(b,vehicle_material_plastic);
    const unsigned n=tess(lod,28,20,10);
    const double half=tyre_width*.5,face=half+.002,phase=-travel/radius;
    using Section=liftback::wheel_detail::Section;
    const std::array<Section,6> tyre{{{radius*.72,-half*.96},{radius*.90,-half},
        {radius,-half*.65},{radius,half*.65},{radius*.90,half},{radius*.72,half*.96}}};
    const std::array<Section,3> far_tyre{{{radius*.78,-half},{radius,0},{radius*.78,half}}};
    if(lod<2)liftback::wheel_detail::revolve(rubber,tyre,n,side,colors.rubber);
    else liftback::wheel_detail::revolve(rubber,far_tyre,n,side,colors.rubber);
    if(inside_dual) {liftback::wheel_detail::disk(dark,radius*.74,face,side,n,colors.darkmetal);return;}
    if(lod>=2) {
        liftback::wheel_detail::disk(alloy,radius*.74,face,side,n,colors.silver);
        liftback::wheel_detail::disk(dark,radius*.22,face+.003,side,6,colors.darkmetal);
        return;
    }
    const std::array<Section,4> rim{{{radius*.75,face-.012},{radius*.77,face+.005},
        {radius*.66,face+.007},{radius*.63,face-.018}}};
    liftback::wheel_detail::revolve(alloy,rim,n,side,colors.silver);
    liftback::wheel_detail::disk(alloy,radius*.56,face-.050,side,n,colors.darkmetal);
    const std::array<Section,2> hub{{{radius*.40,face-.010},{radius*.22,face+.025}}};
    liftback::wheel_detail::revolve(alloy,hub,n,side,colors.silver);
    liftback::wheel_detail::disk(alloy,radius*.22,face+.025,side,n/2,colors.darkmetal);
    for(unsigned i=0;i<8;++i) {
        const double angle=phase+2*pi*i/8;
        const std::array<Point,4> spoke{{
            liftback::wheel_detail::polar(radius*.38,angle-.23,face-.010,side),
            liftback::wheel_detail::polar(radius*.665,angle-.15,face-.018,side),
            liftback::wheel_detail::polar(radius*.665,angle+.15,face-.018,side),
            liftback::wheel_detail::polar(radius*.38,angle+.23,face-.010,side)}};
        polygon(alloy,spoke,colors.silver,{0,0,side});
    }
    if(lod==0)for(unsigned i=0;i<5;++i) {
        const double angle=phase+2*pi*i/5;
        const auto center=liftback::wheel_detail::polar(radius*.30,angle,face+.004,side);
        std::array<Point,6> bolt{};
        for(unsigned j=0;j<6;++j)bolt[j]={center[0]+.010*std::cos(2*pi*j/6),
            center[1]+.010*std::sin(2*pi*j/6),center[2]};
        polygon(dark,bolt,colors.black,{0,0,side});
    }
}

struct Cab {
    double front,rear,width,roof,window_bottom,window_front,window_top_front,bottom,axle,radius;
};
inline Point side_lower(const Cab& c,double x,double y,double sign) {
    const double h=(y-c.bottom)/(c.window_bottom-.07-c.bottom);
    // The side returns into the bowed front panel; both endpoints must agree.
    // Leaving x at c.front created an open sixty-millimetre vertical corner.
    const double corner=std::clamp(1.-(c.front-x)/.16,0.,1.);
    return {x+corner*(-.060+.012*std::sin(pi*h)),y,
        sign*(c.width*.5-.020*std::pow(1-h,2)+.007*std::sin(pi*h)*(1.-corner))};
}
inline Point cab_window(const Cab& c,double u,double v,double sign) {
    return {std::lerp(c.rear,std::lerp(c.window_front,c.window_top_front,v)-.070*(1-v),u),
        std::lerp(c.window_bottom,c.roof-.080,v),
        sign*c.width*.5*std::lerp(.98,.93,v)};
}
inline Point front_point(const Cab& c,double t,double y,double offset=0) {
    const double h=(y-c.bottom)/(c.window_bottom-.07-c.bottom);
    return {c.front-.060*std::pow(t,4)+.012*std::sin(pi*h)+offset,
        y,t*(c.width*.5-.020*std::pow(1-h,2))};
}
inline Point screen_point(const Cab& c,double u,double v) {
    const double t=2*u-1;
    return {std::lerp(c.window_front,c.window_top_front,v)-.045*std::pow(t,4)*(1-v),
        std::lerp(c.window_bottom,c.roof-.080,v),
        t*c.width*.5*std::lerp(.965,.915,v)};
}
template<class S> inline void framed_pane(Parts& p,const Palette& colors,std::uint32_t lod,
    unsigned nu,unsigned nv,const S& surface,Point outward,double border=.05) {
    for(unsigned edge=0;edge<4;++edge) {
        patch(p.rubber,colors.black,edge<2?nu:1,edge<2?1:nv,[&](double u,double v){
            return edge==0?surface(u,v*border):edge==1?surface(u,1-v*border):
                edge==2?surface(u*border,v):surface(1-u*border,v);},outward);
    }
    patch(p.glass,colors.pane,nu,nv,[&](double u,double v){return surface(
        std::lerp(border,1-border,u),std::lerp(border,1-border,v));},outward);
    (void)lod;
}

inline void arches(Parts& p,const Palette& colors,const Cab& c,double back,double front,
    std::span<const double> axles,std::uint32_t lod) {
    std::vector<double> cuts{back,front};
    const double ar=c.radius+.045;
    for(double a:axles)if(a-ar>back&&a+ar<front){cuts.push_back(a-ar);cuts.push_back(a+ar);}
    std::sort(cuts.begin(),cuts.end());
    const unsigned n=tess(lod,18,10,4);
    for(double sign:{-1.,1.}) {
        for(unsigned i=1;i<cuts.size();++i) {
            const double lo=cuts[i-1],hi=cuts[i],middle=(lo+hi)*.5;
            double center=0;bool curved=false;
            for(double a:axles)if(std::abs(middle-a)<ar*.9){curved=true;center=a;}
            patch(p.paint,colors.paint,curved?n:tess(lod,8,5,2),tess(lod,5,3,1),
                [&](double u,double v){const double x=curved?center-ar*std::cos(pi*u):std::lerp(lo,hi,u);
                    const double floor=curved?c.radius+ar*std::sin(pi*u):c.bottom;
                    return side_lower(c,x,std::lerp(floor,c.window_bottom-.07,v),sign);},Point{0,0,sign});
        }
        for(double a:axles) {
            patch(p.paint,colors.paint,n,2,[&](double u,double v){const double t=pi*u,r=ar+.016*v;
                auto q=side_lower(c,a+r*std::cos(t),c.radius+r*std::sin(t),sign);q[2]+=sign*.0025*std::sin(pi*v);return q;},Point{0,0,sign});
            patch(p.rubber,colors.rubber,n,1,[&](double u,double v){const double t=pi*u;
                return Point{a+ar*std::cos(t),c.radius+ar*std::sin(t),sign*std::lerp(c.width*.5-.006,c.width*.5-.20,v)};},
                [&](double u,double){return Point{-std::cos(pi*u),-std::sin(pi*u),0};});
        }
    }
}

inline void cab_shell(Parts& p,const Palette& colors,const Cab& c,std::uint32_t lod,bool backwall) {
    const unsigned n=tess(lod,14,8,3);
    // The front paint stops at the cowl: the windscreen is an actual opening.
    patch(p.paint,colors.paint,n,7,[&](double u,double v){return front_point(c,2*u-1,
        std::lerp(c.bottom,c.window_bottom-.07,v));},Point{1,0,0});
    patch(p.paint,colors.paint,n,2,[&](double u,double v){return mix(front_point(c,2*u-1,c.window_bottom-.07),screen_point(c,u,0),v);},Point{1,1,0});
    framed_pane(p,colors,lod,n,tess(lod,7,4,2),[&](double u,double v){return screen_point(c,u,v);},Point{1,.3,0},.045);
    for(double sign:{-1.,1.}) {
        const auto side=[&](double u,double v){return cab_window(c,u,v,sign);};
        // An actual painted B pillar, A pillar and belt below the black seals.
        for(unsigned end=0;end<2;++end)
            patch(p.paint,colors.paint,2,6,[&](double u,double v){return side(end?1-u*.075:u*.075,v);},Point{0,0,sign});
        framed_pane(p,colors,lod,tess(lod,8,5,2),tess(lod,5,3,1),[&](double u,double v){return side(.075+.85*u,v);},Point{0,.1,sign},.038);
        patch(p.paint,colors.paint,n,2,[&](double u,double v){return mix(side_lower(c,std::lerp(c.rear,c.front,u),c.window_bottom-.07,sign),side(u,0),v);},Point{0,.5,sign});
        patch(p.paint,colors.paint,n,2,[&](double u,double v){auto q=side(u,1);return Point{q[0],q[1]+v*.045,q[2]};},Point{0,.8,sign});
        patch(p.paint,colors.paint,2,6,[&](double u,double v){return mix(screen_point(c,sign>0?1.:0.,v),side(1,v),u);},Point{1,0,sign});
    }
    patch(p.paint,colors.paint,n,2,[&](double u,double v){const double t=2*u-1;
        auto q=screen_point(c,u,1);return Point{q[0],q[1]+v*(.080-.035*t*t),q[2]+t*c.width*.0075*v};},Point{1,0,0});
    patch(p.paint,colors.paint,n,n,[&](double u,double v){const double t=2*v-1;
        return Point{std::lerp(c.rear,c.window_top_front,u),c.roof-.035*t*t,c.width*.465*t};},Point{0,1,0});
    if(backwall) {
        // Rear window occupies the upper cab wall, with metal around it.
        const auto rear=[&](double u,double v){const double t=2*u-1;
            return Point{c.rear,std::lerp(c.bottom,c.roof-.035*t*t,v),
            t*c.width*.5*std::lerp(1.,.93,v)};};
        patch(p.paint,colors.paint,6,4,[&](double u,double v){return rear(u,v*.61);},Point{-1,0,0});
        patch(p.paint,colors.paint,6,2,[&](double u,double v){return rear(u,.92+.08*v);},Point{-1,0,0});
        for(unsigned edge=0;edge<2;++edge)patch(p.paint,colors.paint,2,3,[&](double u,double v){return rear(edge?1-u*.20:u*.20,.61+.31*v);},Point{-1,0,0});
        framed_pane(p,colors,lod,4,2,[&](double u,double v){return rear(.20+.60*u,.61+.31*v);},Point{-1,0,0},.055);
    }
    if(lod<2) {
        for(double sign:{-1.,1.}) {
            const std::array<Point,3> wipe{{add(screen_point(c,.50+sign*.03,.08),Point{.004,0,0}),
                add(screen_point(c,.50+sign*.20,.065),Point{.004,0,0}),add(screen_point(c,.50+sign*.38,.10),Point{.004,0,0})}};
            polyline(p.plastic,colors.black,wipe,.006,5);
            const double handle_x=c.rear+.19,hy=c.window_bottom-.16;
            box(p.plastic,colors.black,{handle_x,hy,sign*(c.width*.5+.008)},{.073,.026,.012},.010);
            box(p.metal,colors.silver,{handle_x,hy+.010,sign*(c.width*.5+.021)},{.060,.009,.008},.006);
            const std::array<Point,3> seam{{{c.rear+.025,c.window_bottom-.075,sign*(c.width*.5+.001)},
                {c.rear+.025,c.bottom+.025,sign*(c.width*.5-.015)},
                {c.axle-c.radius-.050,c.bottom+.025,sign*(c.width*.5-.015)}}};
            polyline(p.plastic,colors.black,seam,.0016,4);
        }
    }
}

inline void interior(Parts& p,const Palette& colors,const Cab& c,std::uint32_t lod,bool widebench=false) {
    if(lod>=2)return;
    const double seat_x=c.rear+.36,seat_y=c.window_bottom-.43;
    box(p.plastic,colors.black,{(c.rear+c.front)*.5,c.bottom+.11,0},{(c.front-c.rear)*.46,.07,c.width*.44},.025);
    box(p.plastic,colors.black,{c.window_front-.14,c.window_bottom-.12,0},{.18,.08,c.width*.43},.035);
    for(double sign:{-1.,1.}) {
        box(p.plastic,colors.upholstery,{seat_x,seat_y,sign*c.width*.235},{.22,.070,c.width*.155},.040);
        box(p.plastic,colors.upholstery,{seat_x-.17,seat_y+.23,sign*c.width*.235},{.063,.235,c.width*.155},.045);
        box(p.plastic,colors.upholstery,{seat_x-.175,seat_y+.49,sign*c.width*.235},{.055,.075,c.width*.090},.035);
    }
    if(widebench)box(p.plastic,colors.upholstery,{seat_x,seat_y,0},{.22,.07,c.width*.15},.035);
    if(lod==0) {
        const Point center{c.window_front-.31,c.window_bottom-.01,-c.width*.235};
        const unsigned n=24;
        for(unsigned i=0;i<n;++i) {
            const auto point=[&](unsigned j){const double a=2*pi*j/n;return Point{center[0]+.025*std::sin(a),center[1]+.125*std::sin(a),center[2]+.125*std::cos(a)};};
            rod(p.rubber,colors.black,point(i),point(i+1),.012,5);
        }
        rod(p.plastic,colors.black,add(center,Point{0,0,-.10}),add(center,Point{0,0,.10}),.017,5);
    }
}
inline void mirrors(Parts& p,const Palette& colors,const Cab& c,std::uint32_t lod,bool truck) {
    if(lod>=2)return;
    for(double sign:{-1.,1.}) {
        const double x=c.window_front-.16,w=c.width*.5,h=c.window_bottom+.16;
        const Point mount{x,h-.09,sign*(w-.018)},joint{x+.030,h-.11,sign*(w+(truck?.18:.09))};
        rod(p.plastic,colors.black,mount,joint,truck?.016:.025,6);
        const Point center{x+.02,h+.025,sign*(w+(truck?.21:.115))};
        if(truck)rod(p.plastic,colors.black,joint,add(center,Point{0,.085,0}),.014,6);
        box(p.plastic,colors.black,center,{.054,truck?.16:.095,truck?.075:.07},.025);
        const std::array<Point,4> face{{{center[0]-.057,center[1]-.080,center[2]-.058},
            {center[0]-.057,center[1]+.080,center[2]-.058},
            {center[0]-.057,center[1]+.080,center[2]+.058},
            {center[0]-.057,center[1]-.080,center[2]+.058}}};
        auto reflective=material(p.paint,vehicle_material_glass);
        polygon(reflective,face,{.30F,.36F,.35F,colors.paint[3]},{-1,0,0});
        if(truck&&sign<0)box(p.plastic,colors.black,{x+.07,h-.22,sign*(w+.16)},{.065,.044,.065},.030);
    }
}

inline void front_rectangle(Builder b,Color color,const Cab& c,double z0,double z1,double y0,double y1,
    double offset,unsigned n=4) {
    patch(b,color,n,2,[&](double u,double v){return front_point(c,std::lerp(z0,z1,u)/(c.width*.5),std::lerp(y0,y1,v),offset);},Point{1,0,0});
}
inline void projector(Parts& p,const Palette& colors,const Cab& c,double z,double y,double r) {
    const auto center=front_point(c,z/(c.width*.5),y,.011);
    std::array<Point,16> rim{},lens{};
    for(unsigned i=0;i<16;++i){const double a=2*pi*i/16;rim[i]={center[0],center[1]+r*std::sin(a),center[2]+r*std::cos(a)};
        lens[i]={center[0]+.003,center[1]+r*.72*std::sin(a),center[2]+r*.72*std::cos(a)};}
    polygon(p.metal,rim,colors.silver,{1,0,0});
    auto optical=material(p.paint,vehicle_material_glass);
    polygon(optical,lens,{.13F,.17F,.19F,colors.paint[3]},{1,0,0});
}
inline void plate(Parts& p,const Palette& colors,Point center,bool rear,bool kei) {
    box(p.plastic,colors.black,center,{.008,.083,.166},.005);
    const double x=center[0]+(rear?-.009:.009);
    const std::array<Point,4> points{{{x,center[1]-.070,-.150},{x,center[1]+.070,-.150},
        {x,center[1]+.070,.150},{x,center[1]-.070,.150}}};
    polygon(p.plastic,points,kei?Color{.83F,.67F,.16F,colors.paint[3]}:Color{.75F,.78F,.76F,colors.paint[3]},Point{rear?-1.:1.,0,0});
    append_japanese_plate_ink(p.plastic,[&](double u,double v) {
        return Point{x+(rear?-.0015:.0015),center[1]+v,center[2]+(rear?-u:u)};
    },rear,colors.paint[3]);
}
inline void fascia(Parts& p,const Palette& colors,const Cab& c,std::uint8_t style,std::uint32_t lod) {
    const bool van=style==4,truck=style==5;
    const double w=c.width*.5;
    const double lamp_lo=van?.91:truck?.57:.865,lamp_hi=van?1.145:truck?1.21:1.035;
    const double lamp_inner=van?.48:truck?.65:.34;
    for(double sign:{-1.,1.}) {
        front_rectangle(p.plastic,colors.black,c,sign*lamp_inner,sign*(w-.035),lamp_lo,lamp_hi,.004);
        if(truck) {
            const std::array<Point,4> blade{{front_point(c,sign*.94,1.195,.008),front_point(c,sign*.83,1.11,.008),
                front_point(c,sign*.82,.92,.008),front_point(c,sign*.94,1.10,.008)}};
            polygon(p.lamp,blade,colors.white,{1,0,0});
            front_rectangle(p.lamp,colors.white,c,sign*.68,sign*.80,.605,.644,.009,2);
            if(lod<2)projector(p,colors,c,sign*.74,.77,.041);
        } else {
            front_rectangle(p.metal,colors.silver,c,sign*(lamp_inner+.010),sign*(w-.045),lamp_lo+.018,lamp_hi-.020,.006);
            front_rectangle(p.plastic,colors.black,c,sign*(lamp_inner+.020),sign*(w-.068),lamp_lo+.035,lamp_hi-.035,.008);
            front_rectangle(p.lamp,colors.white,c,sign*(lamp_inner+.020),sign*(w-.065),lamp_lo+.021,lamp_lo+.039,.011);
            if(!van)front_rectangle(p.lamp,colors.white,c,sign*(lamp_inner+.022),sign*(w-.066),lamp_hi-.040,lamp_hi-.026,.011);
            front_rectangle(p.lamp,colors.amber,c,sign*(w-.093),sign*(w-.051),lamp_lo+.068,lamp_hi-.04,.011,2);
            if(lod<2)projector(p,colors,c,sign*(lamp_inner+.105),(lamp_lo+lamp_hi)*.5,.047);
        }
    }
    if(truck) {
        front_rectangle(p.plastic,colors.black,c,-.61,.61,.50,.99,.003);
        for(unsigned row=0;row<2;++row) {
            const double y=.985-row*.103;
            const std::array<Point,6> chev{{front_point(c,-.70,y,.008),front_point(c,-.47,y-.09,.009),
                front_point(c,.47,y-.09,.009),front_point(c,.70,y,.008),
                front_point(c,.45,y-.045,.012),front_point(c,-.45,y-.045,.012)}};
            polygon(p.metal,chev,colors.silver,{1,0,0});
        }
        if(lod<2)for(unsigned i=0;i<4;++i)front_rectangle(p.plastic,colors.darkmetal,c,-.48,.48,.53+i*.047,.544+i*.047,.007);
    } else if(van) {
        front_rectangle(p.plastic,colors.black,c,-.47,.47,.855,1.13,.005);
        front_rectangle(p.plastic,colors.black,c,-.54,.54,.435,.735,.005);
        for(unsigned row=0;row<2;++row)front_rectangle(p.metal,colors.silver,c,-.46,.46,1.032-row*.122,1.055-row*.122,.010);
        if(lod<2)for(unsigned row=0;row<4;++row)front_rectangle(p.plastic,colors.darkmetal,c,-.52,.52,.461+row*.068,.472+row*.068,.010);
    } else {
        front_rectangle(p.plastic,colors.black,c,-.39,.39,.792,.844,.004);
        front_rectangle(p.plastic,colors.black,c,-.45,.45,.412,.674,.004);
        if(lod<2)for(unsigned row=0;row<3;++row)front_rectangle(p.plastic,colors.darkmetal,c,-.43,.43,.455+row*.073,.468+row*.073,.010);
    }
    for(double sign:{-1.,1.}) {
        if(lod<2&&!truck) {
            const double fz=sign*(w-.16),fy=van?.445:.525;
            front_rectangle(p.plastic,colors.black,c,fz-.060,fz+.060,fy-.066,fy+.066,.008,2);
            projector(p,colors,c,fz,fy,.031);
        }
    }
    if(lod<2)plate(p,colors,{c.front+.023,c.bottom+.115,0},false,style==6);
}

inline void van(Builder body,Color paint,double travel,double steering,std::uint32_t lod) {
    const auto d=van_dimensions;const Palette colors(paint);Parts p(body,lod);
    const Cab c{d.length*.5,.59,d.width,d.height,1.275,2.225,1.690,.230,d.front_axle,d.radius};
    const std::array<double,2> axles{d.rear_axle,d.front_axle};
    arches(p,colors,c,-d.length*.5,c.front,axles,lod);cab_shell(p,colors,c,lod,false);
    const unsigned n=tess(lod,16,8,3);
    // Long glazing and sliding-door rails are characteristic of the 200 body.
    for(double sign:{-1.,1.}) {
        for(const auto limits:{std::array<double,2>{-2.255,-.77},std::array<double,2>{-.715,.59}}) {
            const auto surface=[&](double u,double v){return Point{std::lerp(limits[0],limits[1],u),
                std::lerp(c.window_bottom,c.roof-.080,v),sign*d.width*.5*std::lerp(.98,.93,v)};};
            framed_pane(p,colors,lod,n,4,surface,Point{0,0,sign},.045);
        }
        for(const auto limits:{std::array<double,2>{-d.length*.5,-2.255},std::array<double,2>{-.77,-.715}})
            patch(p.paint,paint,1,4,[&](double u,double v){return Point{std::lerp(limits[0],limits[1],u),
                std::lerp(c.window_bottom,c.roof-.080,v),sign*d.width*.5*std::lerp(.98,.93,v)};},Point{0,0,sign});
        patch(p.paint,paint,n,2,[&](double u,double v){const double x=std::lerp(-d.length*.5,c.rear,u);
            return mix(side_lower(c,x,c.window_bottom-.07,sign),Point{x,c.window_bottom,sign*d.width*.49},v);},Point{0,.5,sign});
        patch(p.paint,paint,n,1,[&](double u,double v){return Point{std::lerp(-d.length*.5,c.rear,u),c.roof-.080+.045*v,sign*d.width*.465};},Point{0,.6,sign});
        if(lod<2) {
            rod(p.metal,colors.darkmetal,{-2.19,1.160,sign*(d.width*.5+.004)},{-.70,1.160,sign*(d.width*.5+.004)},.013,5);
            rod(p.paint,paint,{-2.19,1.186,sign*(d.width*.5+.007)},{-.70,1.186,sign*(d.width*.5+.007)},.009,5);
            const std::array<Point,3> seam{{{-.72,1.23,sign*(d.width*.5+.002)},
                {-.72,.270,sign*(d.width*.5-.014)},{.59,.270,sign*(d.width*.5-.014)}}};
            polyline(p.plastic,colors.black,seam,.0017,4);
            box(p.plastic,colors.black,{.465,1.133,sign*(d.width*.5+.014)},{.023,.070,.012},.010);
            box(p.metal,colors.silver,{.465,1.134,sign*(d.width*.5+.025)},{.011,.057,.010},.008);
            rod(p.plastic,colors.black,{-2.24,1.956,sign*.777},{1.57,1.956,sign*.777},.008,5);
        }
    }
    patch(p.paint,paint,n,n,[&](double u,double v){const double t=2*v-1;return Point{
        std::lerp(-d.length*.5,c.rear,u),c.roof-.035*t*t,d.width*.465*t};},Point{0,1,0});
    const auto rear=[&](double u,double v){const double t=2*u-1;return Point{-d.length*.5,
        std::lerp(.25,c.roof-.035*t*t,v),t*d.width*.5*std::lerp(.965,.93,v)};};
    patch(p.paint,paint,n,5,[&](double u,double v){return rear(u,v*.607);},Point{-1,0,0});
    patch(p.paint,paint,n,1,[&](double u,double v){return rear(u,.94+.06*v);},Point{-1,0,0});
    for(unsigned side=0;side<2;++side)patch(p.paint,paint,2,5,[&](double u,double v){return rear(side?1-u*.10:u*.10,.607+.333*v);},Point{-1,0,0});
    framed_pane(p,colors,lod,n,5,[&](double u,double v){return rear(.10+.80*u,.607+.333*v);},Point{-1,0,0},.035);
    for(double sign:{-1.,1.}) {
        box(p.plastic,colors.black,{-d.length*.5-.009,1.015,sign*.763},{.018,.260,.058},.016);
        for(unsigned part=0;part<3;++part) {
            const double y=.80+part*.164;
            const std::array<Point,4> lamp{{{-d.length*.5-.029,y-.064,sign*.711},
                {-d.length*.5-.029,y+.064,sign*.711},{-d.length*.5-.020,y+.064,sign*.810},
                {-d.length*.5-.020,y-.064,sign*.810}}};
            polygon(p.lamp,lamp,part==1?colors.white:colors.red,{-1,0,0});
        }
    }
    box(p.paint,paint,{-d.length*.5+.045,.323,0},{.075,.095,.815},.045);
    if(lod<2) {
        plate(p,colors,{-d.length*.5-.015,.740,0},true,false);
        box(p.metal,colors.silver,{-d.length*.5-.030,.879,0},{.012,.025,.19},.008);
        rod(p.plastic,colors.black,{-d.length*.5-.006,1.365,-.45},{-d.length*.5-.006,1.342,.10},.005,5);
        box(p.plastic,colors.black,{-1.12,.510,0},{1.20,.050,.735},.025);
        box(p.plastic,colors.upholstery,{-.65,.800,0},{.23,.080,.60},.040);
        box(p.plastic,colors.upholstery,{-.87,1.025,0},{.060,.24,.60},.040);
    }
    interior(p,colors,c,lod);mirrors(p,colors,c,lod,false);fascia(p,colors,c,4,lod);
    for(double sign:{-1.,1.}) {
        wheel(body,colors,d.front_axle,sign,.735,d.radius,.195,travel,steering,lod,true);
        wheel(body,colors,d.rear_axle,sign,.7325,d.radius,.195,travel,steering,lod,false);
    }
}

inline void truck(Builder body,Color paint,double travel,double steering,std::uint32_t lod) {
    const auto d=truck_dimensions;const Palette colors(paint);Parts p(body,lod);
    const Cab c{2.50,.805,1.770,2.035,1.275,2.395,2.115,.365,d.front_axle,d.radius};
    const std::array<double,1> axles{d.front_axle};
    arches(p,colors,c,c.rear,c.front,axles,lod);cab_shell(p,colors,c,lod,true);
    fascia(p,colors,c,5,lod);interior(p,colors,c,lod,true);mirrors(p,colors,c,lod,true);
    // Aluminium cargo shell: fine horizontal corrugation, distinct extruded
    // edge rails and double rear doors with real locking rods.
    const Color cargo{.63F,.66F,.67F,paint[3]},rail{.45F,.49F,.51F,paint[3]};
    const auto satin=material(body,vehicle_material_satin_metal);
    constexpr double bx0=-2.50,bx1=.765,y0=.915,y1=2.850,w=.945;
    const unsigned grooves=tess(lod,72,32,2);
    for(double sign:{-1.,1.}) {
        patch(satin,cargo,tess(lod,6,3,1),grooves,[&](double u,double v){const double y=std::lerp(y0,y1,v);
            const double corrugation=lod==0?.005*(.5+.5*std::cos(v*72*pi)):lod==1?.0025*(.5+.5*std::cos(v*32*pi)):0.;
            return Point{std::lerp(bx0,bx1,u),y,sign*(w+corrugation)};},Point{0,0,sign});
        for(double height:{y0,y1})box(p.metal,rail,{(bx0+bx1)*.5,height,sign*w},{(bx1-bx0)*.5,.026,.024},.010);
        for(double end:{bx0,bx1})box(p.metal,rail,{end,(y0+y1)*.5,sign*w},{.028,(y1-y0)*.5,.028},.010);
        if(lod<2) {
            // Side access door interrupts the corrugation near the cab.
            box(p.metal,rail,{.24,1.860,sign*(w+.014)},{.380,.840,.013},.008);
            box(satin,cargo,{.24,1.860,sign*(w+.030)},{.344,.800,.010},.007);
            for(double height:{1.225,1.860,2.495})box(p.metal,colors.silver,{.603,height,sign*(w+.052)},{.062,.019,.018},.009);
            rod(p.metal,colors.darkmetal,{-.025,1.135,sign*(w+.052)},{-.025,2.565,sign*(w+.052)},.013,6);
            rod(p.metal,colors.darkmetal,{-.12,1.44,sign*(w+.070)},{.08,1.44,sign*(w+.070)},.016,6);
            box(p.plastic,colors.black,{-.22,.601,sign*.67},{.35,.16,.18},.025);
            rod(p.metal,colors.darkmetal,{-.57,.431,sign*.88},{.63,.431,sign*.88},.026,6);
            for(double x:{-.55,.60})rod(p.metal,colors.darkmetal,{x,.44,sign*.88},{x,.87,sign*.79},.020,6);
            box(p.rubber,colors.rubber,{d.rear_axle-.38,.376,sign*.74},{.022,.23,.19},.004);
        }
    }
    box(satin,cargo,{(bx0+bx1)*.5,y1-.016,0},{(bx1-bx0)*.5,.016,w},.008);
    box(satin,cargo,{bx1-.015,(y0+y1)*.5,0},{.015,(y1-y0)*.5,w},.008);
    box(p.plastic,colors.black,{-.4,.79,0},{1.95,.065,.65},.010);
    for(double sign:{-1.,1.}) {
        box(p.metal,rail,{bx0-.009,(y0+y1)*.5,sign*.459},{.012,(y1-y0)*.5-.033,.450},.008);
        box(satin,cargo,{bx0-.024,(y0+y1)*.5,sign*.459},{.009,(y1-y0)*.5-.062,.418},.006);
        if(lod<2) {
            rod(p.metal,colors.darkmetal,{bx0-.049,y0+.065,sign*.135},{bx0-.049,y1-.065,sign*.135},.017,6);
            for(double height:{1.10,1.77,2.58}) {
                box(p.metal,colors.silver,{bx0-.049,height,sign*.817},{.022,.035,.102},.010);
                box(p.metal,colors.darkmetal,{bx0-.053,height,sign*.135},{.018,.036,.028},.006);
            }
            rod(p.metal,colors.silver,{bx0-.075,1.335,sign*.135},{bx0-.075,1.335,sign*.38},.015,6);
        }
        box(p.plastic,colors.black,{bx0+.035,.720,sign*.69},{.095,.091,.16},.010);
        const std::array<Point,4> rear_light{{{bx0-.065,.665,sign*.555},{bx0-.065,.786,sign*.555},
            {bx0-.065,.786,sign*.820},{bx0-.065,.665,sign*.820}}};
        polygon(p.lamp,rear_light,colors.red,{-1,0,0});
        if(lod<2)box(p.lamp,colors.amber,{bx0+.08,y1-.09,sign*(w+.022)},{.034,.018,.009},.004);
    }
    box(p.metal,colors.darkmetal,{bx0+.045,.394,0},{.065,.055,.885},.018);
    if(lod<2)plate(p,colors,{bx0-.064,.610,0},true,false);
    for(double sign:{-1.,1.}) {
        wheel(body,colors,d.front_axle,sign,.717,d.radius,.205,travel,steering,lod,true);
        wheel(body,colors,d.rear_axle,sign,.765,d.radius,.180,travel,steering,lod,false);
        if(lod<2)wheel(body,colors,d.rear_axle,sign,.572,d.radius,.180,travel,steering,lod,false,true);
    }
}

inline void kei_truck(Builder body,Color paint,double travel,double steering,std::uint32_t lod) {
    const auto d=kei_truck_dimensions;const Palette colors(paint);Parts p(body,lod);
    const Cab c{1.6975,.274,d.width,d.height,1.105,1.565,1.265,.205,d.front_axle,d.radius};
    const std::array<double,1> axles{d.front_axle};
    arches(p,colors,c,c.rear,c.front,axles,lod);cab_shell(p,colors,c,lod,true);
    fascia(p,colors,c,6,lod);interior(p,colors,c,lod);mirrors(p,colors,c,lod,false);
    constexpr double bx0=-1.6975,bx1=.270,floor=.650,w=.7375,rail_top=.940;
    box(p.paint,paint,{(bx0+bx1)*.5,floor-.020,0},{(bx1-bx0)*.5,.020,w},.008);
    // Three shallow, separately hinged gates surround an open ribbed bed.
    for(double sign:{-1.,1.}) {
        box(p.paint,paint,{(bx0+bx1)*.5,(floor+rail_top)*.5,sign*(w-.019)},
            {(bx1-bx0)*.5,.145,.019},.012);
        rod(p.paint,paint,{bx0,rail_top,sign*w},{bx1,rail_top,sign*w},.022,6);
        if(lod<2) {
            rod(p.paint,paint,{bx0+.06,floor+.09,sign*(w+.002)},{bx1-.06,floor+.09,sign*(w+.002)},.011,5);
            for(double x:{-1.50,-.76,.02}) {
                box(p.metal,colors.silver,{x,floor+.011,sign*(w+.015)},{.065,.024,.013},.006);
                box(p.paint,paint,{x,rail_top-.03,sign*(w+.015)},{.038,.022,.012},.006);
            }
            box(p.rubber,colors.rubber,{d.rear_axle-.315,.31,sign*.625},{.025,.20,.125},.004);
            box(p.plastic,colors.black,{-.10,.435,sign*.43},{.27,.12,.15},.010);
        }
        // Visible rear tyre mudguard and frame underneath the open deck.
        patch(p.paint,paint,tess(lod,16,10,4),1,[&](double u,double v){const double t=pi*u;
            return Point{d.rear_axle+.307*std::cos(t),d.radius+.307*std::sin(t),sign*std::lerp(.515,.720,v)};},
            [&](double u,double){return Point{std::cos(pi*u),std::sin(pi*u),0};});
        box(p.metal,colors.darkmetal,{-.62,.355,sign*.405},{1.01,.045,.032},.005);
    }
    box(p.paint,paint,{bx0+.019,(floor+rail_top)*.5,0},{.019,.145,w-.025},.012);
    rod(p.paint,paint,{bx0,rail_top,-w},{bx0,rail_top,w},.023,6);
    box(p.paint,paint,{bx1-.015,.860,0},{.018,.210,.702},.012);
    if(lod<2) {
        // Cab guard uprights and central bar reproduce the exposed ladder
        // behind the small rear window, without filling it with an opaque box.
        for(double z:{-.61,.61})rod(p.paint,paint,{bx1-.070,.95,z},{bx1-.070,1.67,z},.024,6);
        rod(p.paint,paint,{bx1-.070,1.67,-.61},{bx1-.070,1.67,.61},.024,6);
        for(double z:{-.28,.28})rod(p.paint,paint,{bx1-.070,1.06,z},{bx1-.070,1.62,z},.015,5);
        for(unsigned i=0;i<11;++i) {
            const double z=-.64+i*.128;
            rod(p.paint,paint,{bx0+.065,floor+.007,z},{bx1-.045,floor+.007,z},.007,4);
        }
        for(double sign:{-1.,1.}) {
            box(p.metal,colors.silver,{bx0-.009,.667,sign*.455},{.018,.023,.065},.008);
            box(p.plastic,colors.black,{bx0+.11,.486,sign*.540},{.055,.062,.130},.012);
        }
        plate(p,colors,{bx0-.006,.440,0},true,true);
    }
    for(double sign:{-1.,1.}) {
        const std::array<Point,4> light{{{bx0+.05,.44,sign*.423},{bx0+.05,.535,sign*.423},
            {bx0+.05,.535,sign*.657},{bx0+.05,.44,sign*.657}}};
        polygon(p.lamp,light,colors.red,{-1,0,0});
        wheel(body,colors,d.front_axle,sign,.6525,d.radius,.145,travel,steering,lod,true);
        wheel(body,colors,d.rear_axle,sign,.6450,d.radius,.145,travel,steering,lod,false);
    }
}
} // namespace detail

inline void append(Builder& body,std::uint8_t style,Color paint,double travel,double steering,std::uint32_t lod) {
    lod=std::min(lod,2U);
    if(style==4)detail::van(body,paint,travel,steering,lod);
    else if(style==5)detail::truck(body,paint,travel,steering,lod);
    else if(style==6)detail::kei_truck(body,paint,travel,steering,lod);
}
} // namespace metroplex::graphics::product::commercial_fleet
