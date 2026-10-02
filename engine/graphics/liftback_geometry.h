#pragma once
#include "engine/graphics/japanese_plate_geometry.h"
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/liftback_wheels.h"
#include "engine/graphics/liftback_surfaces.h"
#include <vector>

namespace metroplex::graphics::product::liftback {
inline constexpr double length=4.60, width=1.78, height=1.43;
inline constexpr double axle=1.375, tyre_radius=.345;
inline constexpr double pi=3.141592653589793;
inline void tube(Builder b, std::span<const Point> path,double radius,Color color,
    unsigned sides=5) {
    if(path.size()<2)return;
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    Point previous_u{};
    for(std::size_t i=0;i<path.size();++i) {
        const auto& a=path[i?i-1:0];const auto& c=path[std::min(i+1,path.size()-1)];
        const auto tangent=unit({c[0]-a[0],c[1]-a[1],c[2]-a[2]});
        Point u{};
        if(i==0) {
            u=unit({-tangent[1],tangent[0],0});
            if(std::abs(tangent[2])>.98)u={1,0,0};
        } else {
            const double dot=previous_u[0]*tangent[0]+previous_u[1]*tangent[1]+previous_u[2]*tangent[2];
            u=unit({previous_u[0]-dot*tangent[0],previous_u[1]-dot*tangent[1],previous_u[2]-dot*tangent[2]});
        }
        previous_u=u;
        const auto v=unit({tangent[1]*u[2]-tangent[2]*u[1],
            tangent[2]*u[0]-tangent[0]*u[2],tangent[0]*u[1]-tangent[1]*u[0]});
        for(unsigned j=0;j<sides;++j) {
            const double theta=2*pi*j/sides;Point p=path[i],n{};
            for(unsigned k=0;k<3;++k){n[k]=u[k]*std::cos(theta)+v[k]*std::sin(theta);p[k]+=radius*n[k];}
            b.vertex(p,n,color);
        }
    }
    for(unsigned i=0;i+1<path.size();++i)for(unsigned j=0;j<sides;++j) {
        const auto a=base+i*sides+j,c=base+i*sides+(j+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,c,a+sides,c,c+sides,a+sides});
    }
    for(const auto i:{std::size_t{0},path.size()-1}) {
        const auto center=static_cast<std::uint32_t>(b.mesh.vertices.size());
        const auto& a=path[i==0?0:i-1];const auto& c=path[i==0?1:i];
        const double sign=i==0?-1.:1.;
        b.vertex(path[i],{sign*(c[0]-a[0]),sign*(c[1]-a[1]),sign*(c[2]-a[2])},color);
        for(unsigned j=0;j<sides;++j) {
            const auto p=base+static_cast<std::uint32_t>(i)*sides+j,
                q=base+static_cast<std::uint32_t>(i)*sides+(j+1)%sides;
            if(i==0)b.mesh.indices.insert(b.mesh.indices.end(),{center,q,p});
            else b.mesh.indices.insert(b.mesh.indices.end(),{center,p,q});
        }
    }
}
inline void panel(Builder b,std::span<const Point> points,Color color,Point outward) {
    if(points.size()<3)return;
    Point center{};for(const auto& p:points)for(unsigned k=0;k<3;++k)center[k]+=p[k]/points.size();
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    b.vertex(center,outward,color);
    for(const auto& p:points)b.vertex(p,outward,color);
    for(unsigned i=0;i<points.size();++i) {
        const auto a=points[i],c=points[(i+1)%points.size()];
        Point u{},v{};for(unsigned k=0;k<3;++k){u[k]=a[k]-center[k];v[k]=c[k]-center[k];}
        const double dot=(u[1]*v[2]-u[2]*v[1])*outward[0]+
            (u[2]*v[0]-u[0]*v[2])*outward[1]+(u[0]*v[1]-u[1]*v[0])*outward[2];
        const auto p=base+i+1,q=base+1+(i+1)%static_cast<unsigned>(points.size());
        if(dot>=0)b.mesh.indices.insert(b.mesh.indices.end(),{base,p,q});
        else b.mesh.indices.insert(b.mesh.indices.end(),{base,q,p});
    }
}

// One part-based master feeds both parked scenery and animated traffic.
// Hood, wings, doors, glazing and lamp cavities keep independent, smooth
// surface derivatives; LOD only changes their tessellation and small fittings.
inline void append(Builder body,Color paint,double travel,double steering,unsigned lod) {
    body.flags|=vehicle_clearcoat_flag;
    const float alpha=paint[3];
    const Color black{.018F,.022F,.022F,alpha},rubber{.027F,.030F,.032F,alpha},
        glass{.11F,.17F,.15F,alpha},metal{.42F,.45F,.46F,alpha},
        seam{.050F,.055F,.057F,alpha},light{.91F,.965F,1.F,alpha};
    auto trim=body;trim.flags=vehicle_material_with(body.flags,vehicle_material_plastic);
    auto seal=body;seal.flags=vehicle_material_with(body.flags,vehicle_material_rubber);
    auto alloy=body;alloy.flags=vehicle_material_with(body.flags,vehicle_material_metal);
    auto panes=body;panes.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    if(lod<2)panes.flags|=vehicle_clear_glazing_flag;
    auto lamp=body;lamp.code=52U;lamp.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    const unsigned fine=lod==0?15U:lod==1?7U:2U;

    // Sheet metal side panels. The wheel openings are cut only into this
    // domain. In particular, no arch derivative reaches the door or bonnet.
    for(double side:{-1.,1.}) {
        const std::array<double,6> cuts{-2.30,-axle-.405,-axle+.405,axle-.405,axle+.405,1.80};
        for(unsigned part=0;part<5;++part) {
            const bool arch=part==1||part==3;
            const double center=part==1?-axle:axle;
            const auto surface=[&](double u,double v) {
                const double x=arch?center-.405*std::cos(pi*u):std::lerp(cuts[part],cuts[part+1],u),
                    bottom=arch?tyre_radius+.405*std::sin(pi*u):.195;
                return side_point(x,std::lerp(bottom,belt(x),v),side);
            };
            const auto normal=[&](double u,double v){const auto p=surface(u,v);return side_normal(p[0],p[1],side);};
            const unsigned along=arch?(lod==0?fine:lod==1?12U:6U):std::max(2U,fine/2),
                across=lod==0?10U:lod==1?(arch?4U:6U):2U;
            patch(body,paint,along,across,surface,normal);
        }
        // Recessed wheel housing and a narrow body-coloured rolled edge,
        // with a separate thin rubber lip instead of an inflated black tube.
        for(double a:{-axle,axle}) {
            if(lod==2)continue;
            const unsigned arch_steps=lod==0?fine:12U;
            const auto edge=[&](double u,double v) {
                const double t=pi*u,r=.405+.013*v,x=a+r*std::cos(t),y=tyre_radius+r*std::sin(t);
                auto p=side_point(x,y,side);p[2]+=side*.002*std::sin(pi*v);return p;
            };
            patch(body,paint,arch_steps,2,edge,Point{0,0,side});
            const auto well=[&](double u,double v) {
                const double t=pi*u,x=a+.403*std::cos(t),y=tyre_radius+.403*std::sin(t);
                return Point{x,y,side*std::lerp(side_width(x,y),.644,v)};
            };
            patch(seal,rubber,arch_steps,1,well,[&](double u,double){return Point{-std::cos(pi*u),-std::sin(pi*u),0};});
        }

        // The upper shoulder turns gently into the lower window seal.
        const auto shoulder=[&](double u,double v) {
            const double x=std::lerp(-1.88,1.075,u);
            return mix(side_point(x,belt(x),side),window_point(x,0,side),v);
        };
        patch(body,paint,fine*2,3,shoulder,Point{0,1,side});

        // Individual side panes with continuous seals, B pillar and hidden
        // rear door release. None of these panes closes the cabin volume.
        const std::array<double,7> edges{-1.88,-1.50,-1.464,-.701,-.642,.715,1.075};
        for(unsigned part=0;part<6;++part) {
            const bool pillar=part==1||part==3;
            const double start=edges[part],end=edges[part+1];
            const auto s=[&](double u,double v){return window_point(std::lerp(start,end,u),v,side);};
            if(pillar) {patch(trim,black,2,2,s,Point{0,0,side});continue;}
            const double inset=part==0?.012:.006;
            // Full rubber backing frame around an actual open pane.
            for(unsigned edge=0;edge<4;++edge) {
                const auto strip=[&](double u,double v) {
                    const double x=std::lerp(start,end,(edge==0||edge==2)?u:
                        edge==1?std::lerp(1-inset,1.,v):std::lerp(0.,inset,v));
                    const double h=(edge==1||edge==3)?u:edge==0?v*.035:1-v*.035;
                    return window_point(x,h,side);
                };
                patch(seal,black,std::max(2U,fine/2),1,strip,Point{0,0,side});
            }
            const auto pane=[&](double u,double v) {
                auto p=window_point(std::lerp(start,end,std::lerp(inset,1-inset,u)),std::lerp(.035,.965,v),side);
                p[2]-=side*.002;return p;
            };
            patch(panes,glass,std::max(2U,fine/2),lod<2?4U:1U,pane,Point{0,.3,side});
        }

        // Roof rail / A and C pillars are a narrow, curved painted bridge,
        // not the broad planar wedge produced by the old ring loft.
        const auto rail=[&](double u,double v) {
            const double x=std::lerp(-1.88,1.075,u);
            return mix(roof_point(x,side),window_point(x,1,side),v);
        };
        patch(body,paint,fine*2,3,rail,Point{0,1,side});

        // Forward fender shoulder joins the side sheet to the bonnet edge.
        const auto fender=[&](double u,double v) {
            const double x=std::lerp(1.075,1.80,u),h=(1.80-x)/.725;
            return mix(side_point(x,belt(x),side),hood_point(h,side),v);
        };
        patch(body,paint,fine,4,fender,Point{0,1,side});
        const auto rear_shoulder=[&](double u,double v) {
            const double x=std::lerp(-2.30,-1.88,u);
            return mix(side_point(x,belt(x),side),roof_point(x,side),v);
        };
        patch(body,paint,fine/2+1,3,rear_shoulder,Point{-1,1,side});

        if(lod<2) {
            // Shut lines are narrow dark ribbons tangent to the sheet metal.
            // Their bevel edges catch light; they do not protrude as tubes.
            const auto shut=[&](std::span<const Point> path) {
                for(unsigned i=1;i<path.size();++i) {
                    const auto a=path[i-1],c=path[i];const double d=std::hypot(c[0]-a[0],c[1]-a[1]);
                    if(d<.00001)continue;
                    const double nx=-(c[1]-a[1])/d*.0023,ny=(c[0]-a[0])/d*.0023;
                    const auto s=[&](double u,double v) {
                        const double x=std::lerp(a[0],c[0],u)+(2*v-1)*nx,
                            y=std::lerp(a[1],c[1],u)+(2*v-1)*ny;
                        auto p=side_point(x,y,side);p[2]+=side*.002;return p;
                    };
                    patch(trim,seam,std::max(1U,static_cast<unsigned>(std::ceil(d/.07))),1,s,Point{0,0,side});
                }
            };
            const std::array<Point,7> front_door{{{.93,.898,0},{.85,.79,0},{.78,.55,0},{.73,.257,0},
                {-.64,.257,0},{-.672,.63,0},{-.674,.958,0}}};
            const std::array<Point,7> rear_door{{{-.674,.958,0},{-.672,.63,0},{-.64,.257,0},
                {-.955,.257,0},{-.955,.51,0},{-1.08,.69,0},{-1.69,1.02,0}}};
            shut(front_door);shut(rear_door);
            const auto sill=[&](double u,double v) {
                const double x=std::lerp(-.965,.965,u),y=std::lerp(.196,.245,v);
                auto p=side_point(x,y,side);p[2]+=side*.006*std::sin(pi*v);return p;
            };
            patch(body,paint,fine,3,sill,Point{0,0,side});
            // Pull handle seated in a shallow body-coloured recess.
            const double hx=-.48,hy=.887,hz=side_width(hx,hy);
            rounded_box(body,{.19F*paint[0],.19F*paint[1],.19F*paint[2],alpha},
                {hx,hy,side*(hz+.001)},{.112,.027,.003},.002,0);
            rounded_box(body,paint,{hx,hy+.008,side*(hz+.016)},{.103,.018,.016},.010,0);
            const auto rear_release=[&](double u,double v){auto p=window_point(std::lerp(-1.75,-1.575,u),
                std::lerp(.16,.32,v),side);p[2]+=side*.004;return p;};
            patch(trim,black,4,2,rear_release,Point{0,0,side});
            if(side>0&&lod==0) {
                std::vector<Point> fuel;
                for(unsigned i=0;i<=32;++i) {
                    const double t=2*pi*i/32,x=-1.94+.105*std::cos(t),y=.906+.095*std::sin(t);
                    auto p=side_point(x,y,side);p[2]+=.0006;fuel.push_back(p);
                }
                tube(trim,fuel,.0013,seam,4);
            }

            // Two-tone mirror with a broad flat rearward glass face. The
            // mounting sail grows from the door rather than floating above it.
            const auto mount=std::array<Point,4>{{{.67,.930,side*.819},{.47,.928,side*.846},
                {.47,.953,side*.937},{.60,.968,side*.938}}};
            panel(trim,mount,black,Point{0,1,side});
            const Point mc{.52,.979,side*.977};
            rounded_box(trim,black,{mc[0],mc[1]-.020,mc[2]},{.141,.038,.077},.031,1);
            const auto cap=[&](double u,double v) {
                const double a=2*pi*u,p=.04+(pi*.5-.04)*v;
                return Point{mc[0]+.142*std::cos(a)*std::sin(p),mc[1]+.066*std::cos(p),
                    mc[2]+.078*std::sin(a)*std::sin(p)};
            };
            patch(body,paint,16,4,cap,[&](double u,double v){const auto p=sub(cap(u,v),mc);
                return unit(Point{p[0]/(.142*.142),p[1]/(.066*.066),p[2]/(.078*.078)});});
            std::vector<Point> mirror_crown;
            for(unsigned i=0;i<16;++i)mirror_crown.push_back(cap(double(i)/16,0.));
            panel(body,mirror_crown,paint,Point{0,1,0});
            const std::array<Point,4> mirror{{{.382,.966,side*.921},{.382,1.019,side*.921},
                {.394,1.015,side*1.033},{.394,.965,side*1.033}}};
            auto reflective=body;reflective.flags=vehicle_material_with(body.flags,vehicle_material_glass);
            panel(reflective,mirror,{.25F,.29F,.28F,alpha},Point{-1,0,0});
        }
    }

    // The bonnet terminates at the actual top rim of the light assembly.
    patch(body,paint,fine,fine*2,[&](double u,double v){return hood_point(u,2*v-1);},Point{0,1,0});
    const auto top_patch=[&](double x0,double x1,Builder b,Color color,double edge) {
        const unsigned along=std::max(1U,static_cast<unsigned>(std::ceil((x1-x0)*fine/1.1)));
        patch(b,color,along,fine,[&](double u,double v){return roof_point(std::lerp(x0,x1,u),(2*v-1)*edge);},Point{0,1,0});
    };
    // Continuous painted roof; separately framed front and rear glass.
    top_patch(-1.15,-.12,body,paint,1.);
    top_patch(-2.30,-2.03,body,paint,1.);
    for(const auto bounds:{std::array<double,2>{-.12,1.075},std::array<double,2>{-2.03,-1.15}}) {
        const double a=bounds[0],c=bounds[1];
        top_patch(a,a+.026,seal,black,1.);top_patch(c-.030,c,seal,black,1.);
        for(double side:{-1.,1.}) {
            patch(body,paint,fine,2,[&](double u,double v){return roof_point(std::lerp(a,c,u),side*std::lerp(.955,1.,v));},Point{0,1,side});
            patch(seal,black,fine,1,[&](double u,double v){return roof_point(std::lerp(a+.026,c-.030,u),side*std::lerp(.939,.955,v));},Point{0,1,side});
        }
        top_patch(a+.026,c-.030,panes,glass,.939);
    }
    if(lod<2) {
        for(double side:{-1.,1.}) {
            std::vector<Point> wiper;
            for(unsigned i=0;i<5;++i) {
                auto p=roof_point(1.023-.04*i,side*(.10+.18*i));p[1]+=.006;wiper.push_back(p);
            }
            tube(trim,wiper,.005,black,4);
        }
        const std::array<Point,4> fin{{{-1.11,1.406,-.031},{-1.11,1.406,.031},
            {-.87,1.430,0},{-1.045,1.490,0}}};
        panel(body,fin,paint,Point{0,1,1});panel(body,fin,paint,Point{0,1,-1});
    }

    // Front bumper: its central intake is a physical opening. A recessed
    // back wall and bevel surround are visible between the separated ribs.
    const auto grille_y=[&](double u,bool top){u=std::clamp(u,-1.,1.);return top?.442-.107*std::pow(u,4):.231+.010*u*u;};
    patch(body,paint,fine*2,6,[&](double u,double v){const double t=2*u-1;
        return nose_point(t,std::lerp(grille_y(t/.808,true),nose_lower(t)[1],v));},Point{1,0,0});
    patch(body,paint,fine*2,2,[&](double u,double v){const double t=2*u-1;
        return nose_point(t,std::lerp(.205,grille_y(t/.808,false),v));},Point{1,-.1,0});
    for(double side:{-1.,1.}) {
        patch(body,paint,fine/2+1,6,[&](double u,double v){const double t=side*std::lerp(.808,1.,u);
            return nose_point(t,std::lerp(grille_y(t/.808,false),grille_y(t/.808,true),v));},Point{1,0,side});
    }
    const auto intake=[&](double u,double v,double depth){const double t=std::lerp(-.808,.808,u);
        auto p=nose_point(t,std::lerp(grille_y(2*u-1,false),grille_y(2*u-1,true),v));p[0]-=depth;return p;};
    patch(trim,black,fine*2,4,[&](double u,double v){return intake(u,v,.055);},Point{1,0,0});
    for(unsigned edge=0;edge<4;++edge) {
        patch(trim,{.07F,.078F,.077F,alpha},fine,2,[&](double u,double v){
            return edge<2?intake(u,double(edge),v*.055):intake(double(edge-2),u,v*.055);},
            edge<2?Point{0,edge==0?1.:-1.,0}:Point{0,0,edge==2?1.:-1.});
    }
    if(lod<2)for(double edge:{0.,1.}) {
        patch(trim,{.125F,.135F,.133F,alpha},fine*2,2,[&](double u,double v){
            auto p=intake(u,edge,-.0015);
            p[1]+=(edge==0?-1.:1.)*.018*v;
            p[0]-=.006*v;return p;
        },Point{1,edge==0?-1.:1.,0});
    }
    if(lod<2) {
        for(unsigned row=0;row<5;++row) {
            const double v=.12+row*.17;
            patch(trim,{.095F,.102F,.103F,alpha},fine*2,1,[&](double u,double t){
                auto p=intake(.012+.976*u,v,.013);p[1]+=(t-.5)*.009;return p;},Point{1,.4,0});
        }
        for(unsigned column=0;column<7;++column) {
            const double u=.10+column*.133;
            patch(trim,black,1,3,[&](double s,double v){return intake(u+(s-.5)*.004,v,.020);},Point{1,0,0});
        }
    }
    // Upper slit connects the lower portions of the two headlights.
    patch(trim,black,fine,2,[&](double u,double v){const double t=std::lerp(-.30,.30,u);
        return lamp_point(t,v*.37,.001);},Point{1,.2,0});
    patch(body,paint,fine,3,[&](double u,double v){const double t=std::lerp(-.30,.30,u);
        return lamp_point(t,std::lerp(.37,1.,v));},Point{1,.4,0});

    for(double side:{-1.,1.}) {
        // Lamps stay below the hood edge. The cavity is black, the C-shaped
        // DRL wraps its upper and outboard edges, and the projector lives in
        // the lower chamber. All parts retain independent 3D coordinates.
        const auto housing=[&](double u,double v){return lamp_point(side*std::lerp(.30,1.,u),v,-.012);};
        patch(trim,black,fine,5,housing,Point{1,.2,side*.5});
        for(unsigned edge=0;edge<4;++edge) {
            patch(trim,{.045F,.052F,.052F,alpha},fine,2,[&](double u,double v){
                const double t=side*(edge<2?std::lerp(.30,1.,u):edge==2?.30:1.);
                return lamp_point(t,edge<2?double(edge):u,-.012*v);},
                edge<2?Point{0,edge==0?1.:-1.,0}:Point{0,0,side*(edge==2?1.:-1.)});
        }
        // A bevelled chrome rim is small enough to read as a lens edge.
        for(double top:{0.,1.}) {
            patch(alloy,{.21F,.24F,.25F,alpha},fine,1,[&](double u,double v){
                return lamp_point(side*std::lerp(.303,.997,u),top+(top==0?1:-1)*v*.025,.001);},Point{1,.2,side*.5});
        }
        const auto led=[&](double t0,double v0,double t1,double v1) {
            const unsigned n=std::max(2U,static_cast<unsigned>(std::ceil(std::abs(t1-t0)*fine)));
            patch(lamp,light,n,1,[&](double u,double v){
                return lamp_point(side*std::lerp(t0,t1,u),std::lerp(v0,v1,u)+(v-.5)*.087,.004);},Point{1,.2,side*.5});
        };
        led(.34,.86,.946,.86);led(.946,.86,.876,.53);led(.876,.53,.657,.32);
        if(lod<2) {
            // Lower reflector bar and one round projector, behind the DRL.
            patch(alloy,{.30F,.33F,.33F,alpha},fine/2,1,[&](double u,double v){
                return lamp_point(side*std::lerp(.345,.632,u),.15+.12*v,-.005);},Point{1,.2,side*.4});
            const auto pc=lamp_point(side*.77,.26,.0);
            const Point n=unit(Point{1,.08,side*.55}),up{0,1,0},lateral=unit(cross(up,n));
            std::vector<Point> bezel,projector;
            for(unsigned i=0;i<20;++i) {
                const double angle=2*pi*i/20;
                const auto r=add(mul(up,.027*std::sin(angle)),mul(lateral,.027*std::cos(angle)));
                bezel.push_back(add(pc,r));projector.push_back(add(add(pc,mul(r,.68)),mul(n,.002)));
            }
            panel(alloy,bezel,metal,n);
            auto optical=body;optical.flags=vehicle_material_with(body.flags,vehicle_material_glass);
            panel(optical,projector,{.035F,.063F,.070F,alpha},n);
        }
        const auto corner=[&](double u,double v){const double t=side*std::lerp(.70,.995,u);
            auto p=nose_point(t,.255+.031*std::sin(pi*u)+(v-.5)*.025);p[0]+=.001;return p;};
        patch(trim,black,fine/2+1,2,corner,Point{1,0,side});
    }
    if(lod<2) {
        rounded_box(trim,black,{2.349,.510,0},{.012,.091,.174},.007,0);
        const std::array<Point,4> plate{{{2.364,.430,-.162},{2.364,.430,.162},
            {2.364,.590,.162},{2.364,.590,-.162}}};
        panel(trim,plate,{.74F,.753F,.740F,alpha},Point{1,0,0});
        append_japanese_plate_ink(trim,[](double u,double v) {return Point{2.3655,.510+v,-u};},false,alpha);
    }

    // Rounded hatch / rear bumper with a recessed light band. The strip
    // follows the corner, rather than clipping diagonally through the body.
    const auto rear=[&](double u,double v) {
        const double t=2*u-1,y=std::lerp(.205,belt(-2.30),v);
        return Point{-2.30-.018*std::sin(pi*v)*(1-t*t),y,t*side_width(-2.30,y)};
    };
    patch(body,paint,fine*2,10,rear,Point{-1,0,0});
    patch(body,paint,fine*2,3,[&](double u,double v){return mix(rear(u,1.),roof_point(-2.30,2*u-1),v);},Point{-1,1,0});
    patch(trim,black,fine*2,2,[&](double u,double v){auto p=rear(u,.820+.101*v);p[0]-=.002;return p;},Point{-1,0,0});
    patch(lamp,{.75F,.020F,.015F,alpha},fine*2,1,[&](double u,double v){auto p=rear(.025+.95*u,.871+.012*v);p[0]-=.004;return p;},Point{-1,0,0});
    patch(trim,rubber,fine,2,[&](double u,double v){auto p=rear(u,v*.070);p[0]-=.002;return p;},Point{-1,-.2,0});
    if(lod<2) {
        const std::array<Point,4> rear_plate{{{-2.328,.428,-.165},{-2.328,.576,-.165},
            {-2.328,.576,.165},{-2.328,.428,.165}}};
        panel(trim,rear_plate,{.74F,.753F,.740F,alpha},Point{-1,0,0});
        append_japanese_plate_ink(trim,[](double u,double v) {return Point{-2.3295,.502+v,u};},true,alpha);
        for(double side:{-1.,1.}) {
            std::array<Point,4> reflector{{{-2.30,.308,side*.51},{-2.27,.308,side*.636},
                {-2.27,.326,side*.636},{-2.30,.326,side*.51}}};
            auto passive=body;passive.flags=vehicle_material_with(body.flags,vehicle_material_glass);
            panel(passive,reflector,{.42F,.012F,.014F,alpha},Point{-1,0,0});
        }
    }

    const std::array<Point,7> undertray{{{-2.20,.184,-.64},{-2.20,.184,.64},
        {1.80,.184,.695},{2.24,.184,.33},{2.29,.184,0},
        {2.24,.184,-.33},{1.80,.184,-.695}}};
    panel(trim,undertray,black,Point{0,-1,0});
    // Opaque inner shell, real seats and a right-hand driving position.
    // These are behind the panes, never painted into the exterior glass.
    if(lod<2) {
        const Color upholstery{.075F,.085F,.086F,alpha},dash{.036F,.046F,.047F,alpha};
        const unsigned cabin_steps=lod==0?8U:4U;
        const Color headlining{.082F,.087F,.083F,alpha};
        patch(trim,headlining,cabin_steps,lod==0?4U:2U,[&](double u,double v){
            auto p=roof_point(std::lerp(-1.15,-.12,u),2*v-1);p[1]-=.012;return p;
        },Point{0,-1,0});
        for(double side:{-1.,1.}) {
            patch(trim,dash,cabin_steps,1,[&](double u,double v){
                const double x=std::lerp(-1.88,1.075,u);
                auto p=window_point(x,0,side);p[1]-=.006+.105*v;p[2]-=side*.021;return p;
            },Point{0,0,-side});
            patch(trim,headlining,cabin_steps,1,[&](double u,double v){
                const double x=std::lerp(-1.88,1.075,u);
                auto p=mix(roof_point(x,side),window_point(x,1,side),v);
                p[1]-=.010;p[2]-=side*.012;return p;
            },Point{0,-1,-side});
            for(const auto bounds:{std::array<double,2>{-.12,1.075},std::array<double,2>{-2.03,-1.15}}) {
                patch(trim,headlining,cabin_steps,1,[&](double u,double v){
                    auto p=roof_point(std::lerp(bounds[0],bounds[1],u),side*std::lerp(.947,1.,v));
                    p[1]-=.010;p[2]-=side*.006;return p;
                },Point{0,-1,-side});
            }
        }
        rounded_box(trim,dash,{-.48,.44,0},{1.48,.13,.70},.04,0);
        rounded_box(trim,dash,{.64,.809,0},{.285,.097,.725},.045,0);
        rounded_box(trim,upholstery,{-1.15,.697,0},{.22,.12,.655},.055,0);
        rounded_box(trim,upholstery,{-1.43,.906,0},{.105,.233,.655},.065,0);
        for(double side:{-1.,1.}) {
            rounded_box(trim,upholstery,{-.20,.650,side*.366},{.262,.075,.235},.048,0);
            rounded_box(trim,upholstery,{-.43,.886,side*.366},{.084,.253,.232},.052,0);
            rounded_box(trim,{.102F,.111F,.112F,alpha},{-.447,1.170,side*.366},{.070,.080,.122},.037,0);
            rounded_box(trim,upholstery,{-1.455,1.16,side*.420},{.065,.066,.114},.036,0);
            // Interior door card, below the window line.
            rounded_box(trim,dash,{-.35,.710,side*.775},{.98,.154,.025},.012,0);
        }
        rounded_box(trim,dash,{-.035,.683,0},{.41,.114,.097},.025,0);
        rounded_box(trim,black,{.403,.932,0},{.022,.105,.173},.012,0);
        if(lod==0) {
            std::vector<Point> wheel;
            for(unsigned i=0;i<=32;++i) {
                const double t=2*pi*i/32;wheel.push_back({.267+.042*std::sin(t),.916+.136*std::sin(t),-.355+.139*std::cos(t)});
            }
            tube(trim,wheel,.014,dash,6);
            rounded_box(trim,dash,{.26,.913,-.355},{.025,.043,.056},.018,0);
            const std::array<Point,2> spoke{{{.26,.913,-.482},{.26,.913,-.229}}};
            tube(alloy,spoke,.008,metal,4);
            rounded_box(trim,black,{.73,.958,-.355},{.05,.031,.136},.017,0);
        }
    } else {
        // Far panes retain their glass material and silhouette without
        // spending transparent draw ranges and invisible interior triangles.
    }
    append_wheels(body,paint,travel,steering,lod);
}
} // namespace metroplex::graphics::product::liftback

