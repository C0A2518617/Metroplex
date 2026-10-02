#pragma once
#include "engine/graphics/patrol_surfaces.h"

namespace metroplex::graphics::product::patrol {
inline void wheels(Builder body,double travel,double steering,std::uint32_t lod,float alpha){
    constexpr double radius=.285,axle=1.225,track=.700;
    const Color rubber{.027F,.029F,.030F,alpha},silver{.49F,.52F,.53F,alpha},dark{.07F,.076F,.080F,alpha};
    for(double x:{-axle,axle})for(double side:{-1.,1.}){
        const double c=std::cos(body.heading),s=std::sin(body.heading);auto wheel=body;
        wheel.x+=x*c-side*track*s;wheel.z+=x*s+side*track*c;wheel.y+=radius;wheel.heading+=x>0?steering:0.;
        wheel.flags=vehicle_material_with(wheel.flags,vehicle_material_rubber);
        const unsigned segments=lod==0?32U:lod==1?24U:12U;
        constexpr std::array<Point,7> full_section{{{.213,-.083,0},{.258,-.083,0},{.280,-.063,0},
            {.285,-.038,0},{.285,.038,0},{.280,.063,0},{.213,.083,0}}};
        constexpr std::array<Point,4> far_section{{{.213,-.083,0},{.285,-.038,0},{.285,.038,0},{.213,.083,0}}};
        const std::span<const Point> section=lod==2?std::span<const Point>{far_section}:std::span<const Point>{full_section};
        const auto first=static_cast<std::uint32_t>(wheel.mesh.vertices.size());
        for(unsigned ring=0;ring<section.size();++ring){
            const auto a=section[ring?ring-1:ring],b=section[std::min<std::size_t>(ring+1,section.size()-1)];
            for(unsigned i=0;i<segments;++i){const double t=2*pi*i/segments;
                wheel.vertex({section[ring][0]*std::cos(t),section[ring][0]*std::sin(t),section[ring][1]},
                    {(b[1]-a[1])*std::cos(t),(b[1]-a[1])*std::sin(t),a[0]-b[0]},rubber);}
        }
        for(unsigned r=0;r+1<section.size();++r)for(unsigned i=0;i<segments;++i){
            const auto a=first+r*segments+i,b=first+r*segments+(i+1)%segments;
            wheel.mesh.indices.insert(wheel.mesh.indices.end(),{a,b,a+segments,b,b+segments,a+segments});
        }
        wheel.flags=vehicle_material_with(wheel.flags,vehicle_material_metal);
        const auto polar=[&](double r,double a,double z){return Point{r*std::cos(a),r*std::sin(a),side*z};};
        for(const auto rim:std::array<std::array<double,4>,3>{{{.213,.201,.084,.092},{.201,.177,.092,.080},{.177,.045,.067,.067}}}){
            patch(wheel,rim[0]<.19?dark:silver,segments,1,[&](double u,double v){return polar(std::lerp(rim[0],rim[1],v),2*pi*u,std::lerp(rim[2],rim[3],v));},Point{0,0,side});
        }
        const double phase=-std::fmod(travel/radius,2*pi);const unsigned spokes=lod==2?5U:10U;
        for(unsigned i=0;i<spokes;++i){const double a=phase+2*pi*i/spokes;
            const std::array<Point,4> spoke{{polar(.047,a-.13,.089),polar(.196,a-.06,.090),
                polar(.196,a+.06,.090),polar(.047,a+.13,.089)}};
            panel(wheel,spoke,silver,Point{0,0,side});
        }
        const auto hub=static_cast<std::uint32_t>(wheel.mesh.vertices.size());wheel.vertex({0,0,side*.095},{0,0,side},silver);
        const unsigned hub_segments=lod==2?6U:12U;
        for(unsigned i=0;i<=hub_segments;++i)wheel.vertex(polar(.045,2*pi*i/hub_segments,.095),{0,0,side},silver);
        for(unsigned i=0;i<hub_segments;++i){if(side>0)wheel.mesh.indices.insert(wheel.mesh.indices.end(),{hub,hub+i+1,hub+i+2});
            else wheel.mesh.indices.insert(wheel.mesh.indices.end(),{hub,hub+i+2,hub+i+1});}
    }
}
} // namespace metroplex::graphics::product::patrol
