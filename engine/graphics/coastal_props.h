#pragma once
#include "engine/graphics/riparian_props.h"

namespace metroplex::graphics {
// Small, solid geometry uses the ordinary lit prop pass and needs no new atlas.
inline void append_coastal_driftwood(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed,double heading=0.0,bool fixed_heading=false) {
    constexpr double tau=6.28318530717958647692;
    const double yaw=fixed_heading ? heading : riparian_detail::random(seed,1)*tau+heading;
    const double length=2.0+2.5*riparian_detail::random(seed,2);
    const double radius=.075+.065*riparian_detail::random(seed,3);
    const auto limb=[&](std::array<double,3> a,std::array<double,3> b,double ra,double rb) {
        double dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        const double len=std::hypot(dx,dy,dz);dx/=len;dy/=len;dz/=len;
        const double flat=std::hypot(dx,dz);
        const std::array<double,3> u{-dz/flat,0,dx/flat};
        const std::array<double,3> v{dy*u[2],dz*u[0]-dx*u[2],-dy*u[0]};
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned end=0;end<2;++end) for(unsigned side=0;side<6;++side) {
            const double angle=tau*side/6;
            const auto& center=end?b:a;
            const double r=end?rb:ra;
            std::array<double,3> n{},p{};
            for(unsigned axis=0;axis<3;++axis) {
                n[axis]=u[axis]*std::cos(angle)+v[axis]*std::sin(angle);
                p[axis]=center[axis]+r*n[axis];
            }
            const float shade=static_cast<float>(.84+.16*riparian_detail::random(seed,side+8));
            riparian_detail::vertex(mesh,x+p[0]*std::cos(yaw)-p[2]*std::sin(yaw),
                y+std::max(.015,p[1]),z+p[0]*std::sin(yaw)+p[2]*std::cos(yaw),
                {.37F*shade,.325F*shade,.255F*shade},
                n[0]*std::cos(yaw)-n[2]*std::sin(yaw),n[1],n[0]*std::sin(yaw)+n[2]*std::cos(yaw));
        }
        for(unsigned side=0;side<6;++side) {
            const auto next=(side+1)%6;
            mesh.indices.insert(mesh.indices.end(),{base+side,base+6+next,base+6+side,
                base+side,base+next,base+6+next});
        }
        for(unsigned i=1;i<5;++i) mesh.indices.insert(mesh.indices.end(),
            {base,base+i+1,base+i,base+6,base+6+i,base+6+i+1});
    };
    const std::array<double,3> a{-length*.5,radius,0},b{0,radius+.06,.09},
        c{length*.5,radius*.6,-.07};
    limb(a,b,radius,radius*.82);limb(b,c,radius*.82,radius*.40);
    for(unsigned branch=0;branch<3;++branch) {
        const double side=branch%2?1.0:-1.0;
        const std::array<double,3> root{(branch-1.0)*length*.17,radius+.035,.03};
        limb(root,{root[0]+.35+.55*riparian_detail::random(seed,30+branch),
            radius*.6+.10*riparian_detail::random(seed,40+branch),side*(.45+.60*riparian_detail::random(seed,50+branch))},
            radius*.47,.018);
    }
}
inline void append_coastal_grass(RoadRenderMesh& mesh,double x,double y,double z,
    double height,double radius,std::uint64_t seed) {
    const auto begin=mesh.vertices.size();
    append_riparian_reeds(mesh,x,y,z,.8,radius,seed,1U);
    for(auto i=begin;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];
        v.position[1]=static_cast<float>(y+(v.position[1]-y)*height/.8);
        const float shade=.78F+static_cast<float>(riparian_detail::random(seed,i-begin))*.22F;
        v.color[0]=.30F*shade;v.color[1]=.32F*shade;v.color[2]=.14F*shade;
    }
    // A few low pink beach-morning-glory blossoms break up the grass clumps.
    // They are geometry, so no new alpha texture or draw call is required.
    if(riparian_detail::random(seed,203)>.72) {
        constexpr double tau=6.28318530717958647692;
        const double px=x+(riparian_detail::random(seed,204)-.5)*radius;
        const double pz=z+(riparian_detail::random(seed,205)-.5)*radius;
        const double r=.10+.04*riparian_detail::random(seed,206);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        riparian_detail::vertex(mesh,px,y+.05,pz,{.72F,.54F,.38F},0,1,0);
        for(unsigned petal=0;petal<5;++petal) {
            const double a=tau*petal/5;
            riparian_detail::vertex(mesh,px+std::cos(a)*r,y+.05,pz+std::sin(a)*r,
                {.78F,.53F,.58F},0,1,0);
        }
        for(unsigned petal=0;petal<5;++petal)
            mesh.indices.insert(mesh.indices.end(),{base,base+1+(petal+1)%5,base+1+petal});
    }
}
// Low, broken wrack deposits and a few shell fragments; world-space identity
// is supplied by the same stable coastal candidate as the driftwood.
inline void append_coastal_wrack(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed) {
    constexpr double tau=6.28318530717958647692;
    for(unsigned frond=0;frond<4;++frond) {
        const double angle=tau*riparian_detail::random(seed,60+frond);
        const double c=std::cos(angle),s=std::sin(angle);
        const double length=.45+.60*riparian_detail::random(seed,70+frond);
        const double width=.055+.035*riparian_detail::random(seed,80+frond);
        const double ox=(riparian_detail::random(seed,90+frond)-.5)*.65;
        const double oz=(riparian_detail::random(seed,100+frond)-.5)*.65;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned segment=0;segment<5;++segment) {
            const double t=segment/4.0;
            const double bend=.09*std::sin(t*4.5+frond);
            const double taper=.35+.65*std::sin(t*3.141592653589793);
            for(int side:{-1,1}) {
                const double across=bend+side*width*taper;
                riparian_detail::vertex(mesh,x+ox+c*(t-.5)*length-s*across,
                    y+.025,z+oz+s*(t-.5)*length+c*across,
                    {.12F,.145F,.065F},0,1,0);
            }
        }
        for(unsigned segment=0;segment<4;++segment) {
            const auto a=base+segment*2;
            mesh.indices.insert(mesh.indices.end(),{a,a+1,a+2,a+1,a+3,a+2});
        }
    }
    for(unsigned shell=0;shell<3;++shell) {
        const double px=x+(riparian_detail::random(seed,120+shell)-.5)*1.2;
        const double pz=z+(riparian_detail::random(seed,130+shell)-.5)*1.2;
        const double r=.04+.04*riparian_detail::random(seed,140+shell);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& p:std::array<std::array<double,2>,3>{{{-r,-r},{r,-r},{0,r}}})
            riparian_detail::vertex(mesh,px+p[0],y+.028,pz+p[1],{.65F,.62F,.52F},0,1,0);
        mesh.indices.insert(mesh.indices.end(),{base,base+2,base+1});
    }
}
} // namespace metroplex::graphics
