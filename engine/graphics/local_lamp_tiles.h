#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace metroplex::graphics {
// Two ordered 32-bit lamp masks per cell, packed as 32 HLSL uint4s.
// Only a broad phase: the original sphere, occlusion rays and falloff remain.
inline std::array<std::uint32_t,128> local_lamp_tile_masks(
    std::span<const std::array<float,4>> lamps,float tan_half_fov,float aspect) {
    std::array<std::uint32_t,128> masks{};
    for(std::size_t lamp=0;lamp<std::min<std::size_t>(64U,lamps.size());++lamp) {
        const auto& p=lamps[lamp];
        if(p[3]<=0.F) break;
        int x0=0,y0=0,x1=7,y1=7;
        const float sx=2.F*tan_half_fov*aspect,sy=2.F*tan_half_fov;
        if(std::isfinite(p[0])&&std::isfinite(p[1])&&std::isfinite(p[2])&&
            std::isfinite(p[3])&&std::isfinite(sx)&&std::isfinite(sy)&&
            sx>0.F&&sy>0.F&&p[2]-p[3]>.01F) {
            // Project every corner of a conservative cube around the sphere.
            // A cell guard covers boundary/float reconstruction differences.
            float lo_x=1.F,lo_y=1.F,hi_x=0.F,hi_y=0.F;
            for(int z:{-1,1}) for(int y:{-1,1}) for(int x:{-1,1}) {
                const float depth=p[2]+static_cast<float>(z)*p[3];
                const float u=.5F+(p[0]+static_cast<float>(x)*p[3])/(depth*sx);
                const float v=.5F-(p[1]+static_cast<float>(y)*p[3])/(depth*sy);
                lo_x=std::min(lo_x,u);hi_x=std::max(hi_x,u);
                lo_y=std::min(lo_y,v);hi_y=std::max(hi_y,v);
            }
            const auto cell=[](float uv) {return static_cast<int>(std::floor(std::clamp(uv,0.F,1.F)*8.F));};
            x0=std::clamp(cell(lo_x)-1,0,7);x1=std::clamp(cell(hi_x)+1,0,7);
            y0=std::clamp(cell(lo_y)-1,0,7);y1=std::clamp(cell(hi_y)+1,0,7);
        }
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
            // A projected cube plus a whole-cell guard is deliberately broad.
            // Reject a cell only if its view pyramid is separated from the
            // physical influence sphere by one of its four side planes.
            // Expand both UV and world bounds for FP reconstruction at edges;
            // near-plane/non-finite lights retain the fail-open mask above.
            if(std::isfinite(p[0])&&std::isfinite(p[1])&&std::isfinite(p[2])&&
                std::isfinite(p[3])&&std::isfinite(sx)&&std::isfinite(sy)&&
                sx>0.F&&sy>0.F&&p[2]-p[3]>.01F) {
                constexpr double guard=1.0/4096.0;
                const double left=(double(x)/8.-guard-.5)*double(sx);
                const double right=(double(x+1)/8.+guard-.5)*double(sx);
                const double top=(.5-double(y)/8.+guard)*double(sy);
                const double bottom=(.5-double(y+1)/8.-guard)*double(sy);
                const double radius=double(p[3])+.025;
                const auto outside=[&](double distance,double slope) {
                    return distance>radius*std::sqrt(1.+slope*slope);
                };
                if(outside(left*p[2]-p[0],left)||outside(p[0]-right*p[2],right)||
                    outside(p[1]-top*p[2],top)||outside(bottom*p[2]-p[1],bottom))continue;
            }
            masks[static_cast<std::size_t>((y*8+x)*2)+lamp/32U]|=1U<<(lamp%32U);
        }
    }
    return masks;
}
}
