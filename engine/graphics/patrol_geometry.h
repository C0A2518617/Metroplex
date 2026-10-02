#pragma once
#include "engine/graphics/patrol_surfaces.h"
#include "engine/graphics/patrol_wheels.h"

namespace metroplex::graphics::product::patrol {
inline constexpr double length=3.710,width=1.620,body_height=1.765,height=2.12;
inline void append(Builder& source,Color paint,double travel,double steering,std::uint32_t lod){
    lod=std::min(lod,2U);auto body=source;body.code=50U;
    body.flags=vehicle_material_with(body.flags|(1U<<8U),vehicle_material_paint)|vehicle_clearcoat_flag;
    const float alpha=paint[3];const Color black{.012F,.015F,.018F,alpha},seal_color{.024F,.028F,.031F,alpha},
        chrome{.56F,.59F,.60F,alpha},lens{.62F,.70F,.73F,alpha},red{.63F,.012F,.019F,alpha},
        glass_color{.105F,.155F,.145F,alpha};
    auto trim=body;trim.flags=vehicle_material_with(body.flags,vehicle_material_plastic);
    auto rubber=body;rubber.flags=vehicle_material_with(body.flags,vehicle_material_rubber);
    auto metal=body;metal.flags=vehicle_material_with(body.flags,vehicle_material_metal);
    auto glass=body;glass.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    if(lod<2)glass.flags|=vehicle_clear_glazing_flag;
    auto reflector=body;reflector.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    auto lamp=reflector;lamp.code=52U;
    const unsigned fine=lod==0?16U:lod==1?8U:3U;

    // MA15S compact tall wagon: short bonnet, almost vertical rear, separate
    // white greenhouse and a deep black lower body. No badge or lettering.
    for(double side:{-1.,1.}){
        constexpr std::array<double,6> cuts{-1.780,-1.55,-.900,.900,1.550,1.705};
        for(unsigned part=0;part<5;++part){
            const bool arch=part==1||part==3;const double axle=part==1?-1.225:1.225;
            for(unsigned band=0;band<2;++band){
                const auto surface=[&](double u,double v){
                    const double x=arch?axle-.325*std::cos(pi*u):std::lerp(cuts[part],cuts[part+1],u),
                        floor=arch?.285+.325*std::sin(pi*u):.185,
                        top=x>1.50?std::lerp(1.156,.899,(x-1.50)/.205):
                            x>1.005?1.13+.026*std::sin(pi*.5*(x-1.005)/.495):1.13,
                        y=band?std::lerp(.895,top,v):std::lerp(floor,.895,v);
                    return side_point(x,y,side);
                };
                patch(body,band?paint:black,arch?fine:std::max(2U,fine/2),band?2U:4U,surface,[&](double u,double v){
                    const auto p=surface(u,v);
                    return normal_at([&](double x,double y){return side_point(x,y,side);},p[0],p[1],Point{0,0,side});
                });
            }
        }
        // The side skin ends at the bumper corner, not at the centreline
        // extremity. These short curved returns close the former fins.
        for(bool front:{false,true})for(unsigned band=0;band<2;++band){
            const double end=front?1.705:-1.780;
            patch(body,band?paint:black,lod<2?3U:1U,lod<2?(band?2U:3U):1U,[&](double u,double v){
                const double y=band?std::lerp(.895,front?.899:1.09,v):std::lerp(.20,.895,v);
                return mix(side_point(end,y,side),front?front_point(side*.788,y):rear_point(side*.785,y),u);
            },Point{front?1.:-1.,0,side});
        }
        for(double axle:{-1.225,1.225}){
            patch(rubber,seal_color,fine,2,[&](double u,double v){const double a=pi*u;
                return Point{axle+.323*std::cos(a),.285+.323*std::sin(a),side*std::lerp(.789,.616,v)};
            },Point{0,-1,side});
            const auto first=static_cast<std::uint32_t>(body.mesh.vertices.size());
            rubber.vertex({axle,.285,side*.612},{0,0,side},seal_color);
            const unsigned segments=lod==2?12U:fine*2;
            for(unsigned i=0;i<=segments;++i)rubber.vertex({axle+.324*std::cos(2*pi*i/segments),
                std::max(.185,.285+.324*std::sin(2*pi*i/segments)),side*.612},{0,0,side},seal_color);
            for(unsigned i=0;i<segments;++i){
                if(side>0)body.mesh.indices.insert(body.mesh.indices.end(),{first,first+i+1,first+i+2});
                else body.mesh.indices.insert(body.mesh.indices.end(),{first,first+i+2,first+i+1});
            }
        }
        // White window frames bound genuine openings; no opaque slab sits
        // behind the panes. The front quarter follows the raked A pillar.
        const auto frame=[&](double u0,double u1,double v0,double v1,Builder b,Color color,unsigned nu,unsigned nv){
            patch(b,color,nu,nv,[&](double u,double v){return cabin_point(std::lerp(u0,u1,u),std::lerp(v0,v1,v),side);},Point{0,.25,side});
        };
        frame(0,1,0,.065,body,paint,fine,1);frame(0,1,.945,1,body,paint,fine,1);
        constexpr std::array<std::array<double,2>,3> panes{{{.030,.193},{.235,.574},{.615,.968}}};
        for(const auto bounds:panes){
            const auto [a,b]=bounds;
            frame(a,b,.065,.085,rubber,seal_color,fine/2+1,1);
            frame(a,b,.925,.945,rubber,seal_color,fine/2+1,1);
            frame(a,a+.007,.085,.925,rubber,seal_color,1,2);
            frame(b-.007,b,.085,.925,rubber,seal_color,1,2);
            frame(a+.007,b-.007,.085,.925,glass,glass_color,fine/2+1,lod<2?4U:1U);
        }
        for(const auto bounds:std::array<std::array<double,2>,4>{{{0,.030},{.193,.235},{.574,.615},{.968,1}}})
            frame(bounds[0],bounds[1],.065,.945,body,paint,1,4);
        if(lod<2){
            // Sliding-door guide and narrow shut lines run on the actual skin.
            for(double x:{-.20,-1.16,.81}){
                std::vector<Point> path;for(unsigned i=0;i<9;++i){auto p=side_point(x,.235+.887*i/8,side);p[2]+=side*.0015;path.push_back(p);}
                tube(trim,path,.0022,seal_color,4);
            }
            std::vector<Point> guide;
            for(unsigned i=0;i<10;++i){auto p=side_point(-1.77+.60*i/9,.922,side);p[2]+=side*.002;guide.push_back(p);}
            tube(trim,guide,.006,seal_color,4);
            for(double x:{-.34,-.02}){
                const double y=1.055,z=side_width(x,y);
                rounded_box(trim,seal_color,{x,y,side*(z+.009)},{.083,.014,.018},.010,0);
            }
            // A black mirror on a short sail, with a separate opaque mirror.
            rounded_box(trim,black,{.690,1.245,side*.887},{.103,.073,.065},.035,1);
            const std::array<Point,4> mirror{{{.584,1.199,side*.843},{.584,1.292,side*.843},
                {.584,1.292,side*.934},{.584,1.199,side*.934}}};
            panel(reflector,mirror,{.24F,.28F,.29F,alpha},Point{-1,0,0});
            const std::array<Point,2> stalk{{{.79,1.19,side*.793},{.70,1.22,side*.86}}};
            tube(trim,stalk,.019,black,5);
            // Small side indicator, without any manufacturer marking.
            rounded_box(reflector,{.77F,.47F,.13F,alpha},{1.04,1.05,side*.803},{.029,.017,.006},.005,0);
        }
    }
    patch(body,paint,fine,fine,[&](double u,double v){const double x=std::lerp(-1.705,.410,u),t=2*v-1;
        return Point{x,1.715+.05*(1-t*t)-.012*std::pow(2*u-1,4),t*.731};},Point{0,1,0});
    // The bonnet spear is a partition of the same surface, not an overlay.
    // Shared edge samples avoid paint intersections on the coarse far mesh.
    const unsigned hood_cross=std::max(1U,fine/4U),hood_tail=std::max(1U,fine/3U);
    const auto hood_band=[](unsigned band,double u,double v) {
        const double half=.385*std::pow(1-.97*u,1.25);
        const std::array<double,4> edges{0.,.5-half,.5+half,1.};
        return std::lerp(edges[band],edges[band+1U],v);
    };
    for(unsigned band=0;band<3U;++band) {
        patch(body,band==1U?black:paint,fine,hood_cross,[&](double u,double v){
            return hood(u*.76,hood_band(band,u,v));},Point{0,1,0});
        patch(body,paint,hood_tail,hood_cross,[&](double u,double v){
            return hood(.76+.24*u,hood_band(band,1.,v));},Point{0,1,0});
    }
    const auto window=[&](const auto& shape,Point normal){
        for(unsigned edge=0;edge<4;++edge)patch(rubber,seal_color,fine,1,[&](double u,double v){
            return shape(edge<2?u:edge==2?v*.025:1-v*.025,edge>=2?u:edge==0?v*.035:1-v*.035);},normal);
        patch(glass,glass_color,fine,lod<2?6U:2U,[&](double u,double v){return shape(.025+.950*u,.035+.930*v);},normal);
    };
    window(front_glass,Point{1,.4,0});window(rear_glass,Point{-1,.15,0});
    // White rear corner strips and front A pillars close the greenhouse.
    for(double side:{-1.,1.}){
        patch(body,paint,fine,2,[&](double u,double v){return mix(cabin_point(0,u,side),rear_glass(side>0?1.:0.,u),v);},Point{-1,0,side});
    }
    // The bumper is black; plated horizontal grille ribs sit between the
    // large teardrop headlamps. Lenses have depth and physical reflectors.
    patch(body,black,fine*2,6,[&](double u,double v){return front_point(std::lerp(-.788,.788,u),std::lerp(.20,.844,v));},Point{1,0,0});
    patch(body,black,fine,1,[&](double u,double v){return front_point(std::lerp(-.435,.435,u),std::lerp(.844,.868,v));},Point{1,0,0});
    patch(trim,seal_color,fine,3,[&](double u,double v){auto p=front_point(std::lerp(-.43,.43,u),std::lerp(.30,.615,v));p[0]+=.003;return p;},Point{1,0,0});
    patch(metal,chrome,fine,2,[&](double u,double v){auto p=front_point(std::lerp(-.425,.425,u),std::lerp(.867,1.018,v));p[0]+=.004;return p;},Point{1,0,0});
    if(lod<2){
        for(unsigned row=0;row<3;++row)patch(metal,{.72F,.75F,.75F,alpha},fine,1,[&](double u,double v){
            auto p=front_point(std::lerp(-.42,.42,u),.887+row*.046+v*.010);p[0]+=.009;return p;},Point{1,.1,0});
        for(unsigned row=0;row<5;++row)patch(trim,{.052F,.058F,.064F,alpha},fine,1,[&](double u,double v){
            auto p=front_point(std::lerp(-.425,.425,u),.32+row*.055+v*.013);p[0]+=.012;return p;},Point{1,.15,0});
    }
    for(double side:{-1.,1.}){
        const auto headlight=[&](double u,double v){
            const Point a{1.842,.865,side*.435},b{1.727,.846,side*.755},
                c{1.507,1.156,side*.790},d{1.771,1.043,side*.475};
            auto p=mix(mix(a,b,u),mix(d,c,u),v);p[0]+=.018*std::sin(pi*u)*std::sin(pi*v);return p;
        };
        patch(trim,seal_color,lod<2?8U:2U,3,headlight,Point{1,.1,side*.3});
        patch(reflector,lens,lod<2?8U:2U,3,[&](double u,double v){auto p=headlight(.035+.93*u,.06+.88*v);p[0]+=.006;return p;},Point{1,.1,side*.3});
        // Rounded reflector bowl and clear projector face remain behind the
        // outer lens outline; no LED strip floats over the bonnet.
        const auto center=headlight(.50,.40);
        patch(lamp,{.93F,.92F,.81F,alpha},lod<2?16U:8U,2,[&](double u,double v){const double t=2*pi*u,r=.016+.068*v;
            return Point{center[0]+.012-.019*v*v,center[1]+r*std::sin(t),center[2]+side*r*std::cos(t)};},Point{1,0,0});
        if(lod<2){
            rounded_box(reflector,black,{1.785,.576,side*.610},{.015,.052,.055},.012,1);
            const auto plate=std::array<Point,4>{{{1.878,.448,-.166},{1.878,.590,-.166},{1.878,.590,.166},{1.878,.448,.166}}};
            if(side>0)panel(body,plate,{.78F,.79F,.72F,alpha},Point{1,0,0});
        }
    }
    // Broad rear hatch and the distinctive full-width red/clear garnish.
    patch(body,black,fine,3,[&](double u,double v){return rear_point(std::lerp(-.785,.785,u),std::lerp(.20,.635,v));},Point{-1,0,0});
    patch(body,paint,fine,3,[&](double u,double v){return rear_point(std::lerp(-.765,.765,u),std::lerp(.635,1.09,v));},Point{-1,0,0});
    for(unsigned band=0;band<2;++band)patch(band?lamp:reflector,band?red:lens,fine,2,[&](double u,double v){
        auto p=rear_point(std::lerp(-.752,.752,u),std::lerp(band?1.045:.944,band?1.102:1.045,v));p[0]-=.008;return p;},Point{-1,0,0});
    if(lod<2){
        const std::array<Point,4> plate{{{-1.865,.773,-.164},{-1.865,.918,-.164},{-1.865,.918,.164},{-1.865,.773,.164}}};
        panel(body,plate,{.76F,.77F,.70F,alpha},Point{-1,0,0});
        for(double side:{-1.,1.})rounded_box(reflector,red,{-1.833,.352,side*.604},{.010,.021,.091},.010,0);
        const std::array<Point,2> rear_wiper{{{-1.846,1.166,-.22},{-1.851,1.169,.32}}};tube(trim,rear_wiper,.008,seal_color,5);
        for(double side:{-1.,1.}){
            std::vector<Point> wipe;for(unsigned i=0;i<6;++i){auto p=front_glass(.50+side*(.035+.061*i),.065+.02*i);p[0]+=.008;wipe.push_back(p);}
            tube(trim,wipe,.006,seal_color,4);
        }
    }
    // Real seats, visible headrests and a T-shaped right-hand dashboard.
    if(lod<2){
        const Color fabric{.19F,.18F,.166F,alpha},dash{.080F,.081F,.077F,alpha};
        rounded_box(trim,dash,{-.32,.35,0},{1.40,.08,.68},.025,0);
        rounded_box(trim,dash,{.80,1.06,0},{.215,.105,.710},.030,0);
        rounded_box(trim,dash,{.63,.96,0},{.150,.23,.150},.025,0);
        for(double x:{.02,-.96})for(double side:{-1.,1.}){
            rounded_box(trim,fabric,{x,.655,side*.345},{.265,.078,.240},.035,0);
            rounded_box(trim,fabric,{x-.25,.965,side*.345},{.085,.285,.234},.052,0);
            rounded_box(trim,fabric,{x-.255,1.335,side*.345},{.070,.100,.122},.035,0);
        }
        rounded_box(trim,black,{.602,1.210,-.340},{.09,.055,.155},.028,0);
        std::vector<Point> steering_wheel;for(unsigned i=0;i<=20;++i){const double a=2*pi*i/20;
            steering_wheel.push_back({.495+.045*std::sin(a),1.135+.120*std::sin(a),-.345+.120*std::cos(a)});}
        tube(trim,steering_wheel,.013,black,5);
        rounded_box(trim,black,{.496,1.136,-.345},{.023,.036,.044},.015,0);
    }
    // All-red, gently rounded scatter lightbar with white support feet and
    // an inset central siren grille; never the obsolete red/blue blocks.
    for(double side:{-1.,1.})rounded_box(body,paint,{-.04,1.802,side*.402},{.117,.036,.045},.016,0);
    rounded_box(metal,{.28F,.30F,.31F,alpha},{-.04,1.844,0},{.155,.020,.591},.018,0);
    rounded_box(lamp,red,{-.04,1.935,0},{.157,.078,.611},.074,lod==0?2U:lod==1?1U:0U);
    rounded_box(trim,{.30F,.32F,.32F,alpha},{.122,1.903,0},{.016,.038,.140},.008,0);
    if(lod<2){
        for(unsigned i=0;i<5;++i)rounded_box(metal,{.60F,.61F,.59F,alpha},{.140,1.876+.013*i,0},{.003,.002,.121},.001,0);
        const std::array<Point,2> antenna{{{-1.53,1.75,-.58},{-1.56,2.10,-.59}}};tube(trim,antenna,.003,seal_color,5);
    }
    if(lod<2)rounded_box(trim,black,{0,.205,0},{1.63,.020,.64},.012,0);
    else {
        const std::array<Point,4> undertray{{{-1.63,.20,-.64},{1.63,.20,-.64},{1.63,.20,.64},{-1.63,.20,.64}}};
        panel(trim,undertray,black,Point{0,-1,0});
    }
    wheels(body,travel,steering,lod,alpha);
}
} // namespace metroplex::graphics::product::patrol
