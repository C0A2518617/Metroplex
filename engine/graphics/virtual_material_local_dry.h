#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>
#include <algorithm>

// Conservative local water exclusion; source words match terrain_material_field.hlsli.
namespace metroplex::graphics {
struct LocalDryProof {
    std::uint32_t columns=0,rows=0;double origin_x=0,origin_z=0,spacing=0;
    std::vector<std::uint64_t> integral;
    bool valid=false;
    LocalDryProof() = default;
    explicit LocalDryProof(std::span<const std::uint32_t> words) {
        if(words.size()<8)return;
        const auto f=[](std::uint32_t w){return std::bit_cast<float>(w);};
        origin_x=f(words[0]);origin_z=f(words[1]);spacing=f(words[2]);
        const double edge=f(words[3]);columns=words[4];rows=words[5];
        if(!std::isfinite(origin_x)||!std::isfinite(origin_z)||!std::isfinite(spacing)||spacing<=0||
           !std::isfinite(edge)||edge<0||columns<2||rows<2)return;
        const std::uint64_t n=std::uint64_t(columns)*rows;
        if(n>(words.size()-8)/3 || n>100000000ULL)return;
        const std::uint64_t stride=std::uint64_t(columns)+1;
        const std::uint64_t sz=stride*(std::uint64_t(rows)+1);
        if(sz>std::numeric_limits<std::size_t>::max())return;
        integral.assign(static_cast<std::size_t>(sz),0);
        for(std::uint32_t z=0;z<rows;++z) {
            std::uint64_t row_sum=0;
            for(std::uint32_t x=0;x<columns;++x) {
                const auto idx=8+3*(std::uint64_t(z)*columns+x);
                const auto visual=words[idx];const float bank=f(words[idx+2]);
                // Invalid samples are conservatively treated as uncertain,
                // even though the shader ignores their semantic contribution.
                row_sum += !(visual&0x100U) || (visual&0xc0U) || !std::isfinite(bank);
                integral[(std::uint64_t(z)+1)*stride+x+1]=integral[std::uint64_t(z)*stride+x+1]+row_sum;
            }
        }
        valid=true;
    }
    bool dry(double min_x,double min_z,double max_x,double max_z,bool dry_mesh) const {
        if(!valid || !dry_mesh || !std::isfinite(min_x)||!std::isfinite(min_z)||
           !std::isfinite(max_x)||!std::isfinite(max_z)||min_x>max_x||min_z>max_z)return false;
        // Reserve a full neighbour cell for FP32 interpolation/subtraction/division
        // error. Reject large-coordinate/tiny-spacing cases before indexing.
        const double magnitude=std::max({std::abs(min_x),std::abs(max_x),
            std::abs(min_z),std::abs(max_z),std::abs(origin_x),std::abs(origin_z)});
        const double grid_error=32.0*std::numeric_limits<float>::epsilon()*(2.0*magnitude+spacing)/spacing;
        if(!std::isfinite(grid_error) || grid_error>.25)return false;
        const double x0=(min_x-origin_x)/spacing,z0=(min_z-origin_z)/spacing,
            x1=(max_x-origin_x)/spacing,z1=(max_z-origin_z)/spacing;
        // Out-of-field uses interpolated mesh semantics; deliberately reject
        // rather than depend on floating point edge/blend rounding.
        if(!std::isfinite(x0)||!std::isfinite(z0)||!std::isfinite(x1)||!std::isfinite(z1)||
           x0<0||z0<0||x1>columns-1.0||z1>rows-1.0)return false;
        // One extra cell either side covers bilinear neighbours and CPU/GPU
        // rounding at grid boundaries.  Bounds are clipped only after proof
        // that the queried area lies within the field.
        const auto low=[](double v){return static_cast<std::int64_t>(std::floor(v))-1;};
        const auto high=[](double v){return static_cast<std::int64_t>(std::floor(v))+2;};
        const auto ax=std::max<std::int64_t>(0,low(x0)),az=std::max<std::int64_t>(0,low(z0));
        const auto bx=std::min<std::int64_t>(columns-1,high(x1)),bz=std::min<std::int64_t>(rows-1,high(z1));
        const auto stride=std::uint64_t(columns)+1;
        const auto at=[&](std::int64_t x,std::int64_t z){return integral[std::uint64_t(z)*stride+std::uint64_t(x)];};
        return at(bx+1,bz+1)-at(ax,bz+1)-at(bx+1,az)+at(ax,az)==0;
    }
};

} // namespace metroplex::graphics
