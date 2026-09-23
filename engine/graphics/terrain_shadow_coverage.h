#pragma once

#include "engine/graphics/road_render.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::graphics {

// Packed uint32 contract for the terrain shadow pixel shader:
// 0 origin X float bits, 1 origin Z float bits, 2 cell width float bits,
// 3 cell depth float bits, 4 columns, 5 rows, 6 words per row, 7 reserved.
// Bit (z * words_per_row * 32 + x) means a resident detail page owns that
// half-open ground cell. Zero columns/rows mean no coverage: draw fallback.
inline constexpr std::size_t terrain_shadow_coverage_header_words = 8U;
inline constexpr std::uint32_t terrain_shadow_coverage_max_dimension = 1024U;

[[nodiscard]] inline std::vector<std::uint32_t> build_terrain_shadow_coverage(
    std::span<const RoadRenderBounds> pages) {
    std::vector<std::uint32_t> empty(terrain_shadow_coverage_header_words, 0U);
    if (pages.empty()) return empty;
    double step_x=std::numeric_limits<double>::infinity();
    double step_z=std::numeric_limits<double>::infinity();
    double minimum_x=std::numeric_limits<double>::infinity();
    double minimum_z=std::numeric_limits<double>::infinity();
    double maximum_x=-std::numeric_limits<double>::infinity();
    double maximum_z=-std::numeric_limits<double>::infinity();
    for (const auto& page : pages) {
        if (!std::isfinite(page.minimum_x) || !std::isfinite(page.minimum_y) ||
            !std::isfinite(page.maximum_x) || !std::isfinite(page.maximum_y) ||
            page.maximum_x<=page.minimum_x || page.maximum_y<=page.minimum_y)
            return empty;
        step_x=std::min(step_x,page.maximum_x-page.minimum_x);
        step_z=std::min(step_z,page.maximum_y-page.minimum_y);
        minimum_x=std::min(minimum_x,page.minimum_x);
        minimum_z=std::min(minimum_z,page.minimum_y);
        maximum_x=std::max(maximum_x,page.maximum_x);
        maximum_z=std::max(maximum_z,page.maximum_y);
    }
    if (!(step_x>0.0) || !(step_z>0.0)) return empty;
    // A nested page may start midway through the smallest page's width.
    // Refine only the affected axis until every bound is exactly representable;
    // never round an ownership rectangle outward over an uncovered cell.
    const auto aligned=[&](double step,bool x_axis) {
        const double minimum=x_axis?minimum_x:minimum_z;
        const double maximum=x_axis?maximum_x:maximum_z;
        const double origin=std::floor(minimum/step)*step;
        if ((maximum-origin)/step>terrain_shadow_coverage_max_dimension) return false;
        for (const auto& page:pages) {
            const double low=(x_axis?page.minimum_x:page.minimum_y)-origin;
            const double high=(x_axis?page.maximum_x:page.maximum_y)-origin;
            if (std::abs(low/step-std::round(low/step))>1e-6 ||
                std::abs(high/step-std::round(high/step))>1e-6) return false;
        }
        return true;
    };
    for (int attempt=0;attempt<20 && (!aligned(step_x,true) ||
         !aligned(step_z,false));++attempt) {
        if (!aligned(step_x,true)) step_x*=0.5;
        if (!aligned(step_z,false)) step_z*=0.5;
        if (step_x<=0.0 || step_z<=0.0 ||
            (maximum_x-minimum_x)/step_x>terrain_shadow_coverage_max_dimension ||
            (maximum_z-minimum_z)/step_z>terrain_shadow_coverage_max_dimension)
            return empty;
    }
    if (!aligned(step_x,true) || !aligned(step_z,false)) return empty;
    const double origin_x=std::floor(minimum_x/step_x)*step_x;
    const double origin_z=std::floor(minimum_z/step_z)*step_z;
    const double columns_f=std::ceil((maximum_x-origin_x)/step_x);
    const double rows_f=std::ceil((maximum_z-origin_z)/step_z);
    if (!std::isfinite(columns_f) || !std::isfinite(rows_f) ||
        columns_f<1.0 || rows_f<1.0 ||
        columns_f>terrain_shadow_coverage_max_dimension ||
        rows_f>terrain_shadow_coverage_max_dimension) return empty;
    const auto columns=static_cast<std::uint32_t>(columns_f);
    const auto rows=static_cast<std::uint32_t>(rows_f);
    const auto words_per_row=(columns+31U)/32U;
    const float packed_x=static_cast<float>(origin_x);
    const float packed_z=static_cast<float>(origin_z);
    const float packed_step_x=static_cast<float>(step_x);
    const float packed_step_z=static_cast<float>(step_z);
    if (!std::isfinite(packed_x) || !std::isfinite(packed_z) ||
        !std::isfinite(packed_step_x) || !std::isfinite(packed_step_z) ||
        packed_step_x<=0.0F || packed_step_z<=0.0F ||
        std::abs(double(packed_x)-origin_x)>step_x*1e-4 ||
        std::abs(double(packed_z)-origin_z)>step_z*1e-4 ||
        std::abs(double(packed_step_x)-step_x)>step_x*1e-4 ||
        std::abs(double(packed_step_z)-step_z)>step_z*1e-4) return empty;
    const auto grid_coordinate=[](double value,double origin,double step,
        std::uint32_t limit,std::uint32_t& output) {
        const double scaled=(value-origin)/step;
        const double rounded=std::round(scaled);
        if (!std::isfinite(scaled) || std::abs(scaled-rounded)>1e-6 ||
            rounded<0.0 || rounded>limit) return false;
        output=static_cast<std::uint32_t>(rounded);
        return true;
    };
    std::vector<std::uint32_t> bits(terrain_shadow_coverage_header_words+
        static_cast<std::size_t>(words_per_row)*rows,0U);
    bits[0]=std::bit_cast<std::uint32_t>(packed_x);
    bits[1]=std::bit_cast<std::uint32_t>(packed_z);
    bits[2]=std::bit_cast<std::uint32_t>(packed_step_x);
    bits[3]=std::bit_cast<std::uint32_t>(packed_step_z);
    bits[4]=columns;bits[5]=rows;bits[6]=words_per_row;
    for (const auto& page : pages) {
        std::uint32_t x0=0,x1=0,z0=0,z1=0;
        if (!grid_coordinate(page.minimum_x,origin_x,step_x,columns,x0) ||
            !grid_coordinate(page.maximum_x,origin_x,step_x,columns,x1) ||
            !grid_coordinate(page.minimum_y,origin_z,step_z,rows,z0) ||
            !grid_coordinate(page.maximum_y,origin_z,step_z,rows,z1) ||
            x0>=x1 || z0>=z1) return empty;
        for (std::uint32_t z=z0;z<z1;++z)
            for (std::uint32_t x=x0;x<x1;++x)
                bits[terrain_shadow_coverage_header_words+
                    static_cast<std::size_t>(z)*words_per_row+x/32U] |= 1U<<(x%32U);
    }
    return bits;
}

[[nodiscard]] inline bool terrain_shadow_coverage_contains(
    std::span<const std::uint32_t> bits,double x,double z) noexcept {
    if (bits.size()<terrain_shadow_coverage_header_words ||
        !std::isfinite(x) || !std::isfinite(z)) return false;
    const auto columns=bits[4],rows=bits[5],words_per_row=bits[6];
    if (columns==0U || rows==0U || columns>terrain_shadow_coverage_max_dimension ||
        rows>terrain_shadow_coverage_max_dimension ||
        words_per_row!=(columns+31U)/32U ||
        bits.size()<terrain_shadow_coverage_header_words+
            static_cast<std::size_t>(rows)*words_per_row) return false;
    const double origin_x=std::bit_cast<float>(bits[0]);
    const double origin_z=std::bit_cast<float>(bits[1]);
    const double step_x=std::bit_cast<float>(bits[2]);
    const double step_z=std::bit_cast<float>(bits[3]);
    if (!(step_x>0.0) || !(step_z>0.0)) return false;
    const double gx=(x-origin_x)/step_x,gz=(z-origin_z)/step_z;
    if (gx<0.0 || gz<0.0 || gx>=columns || gz>=rows) return false;
    const auto ix=static_cast<std::uint32_t>(std::floor(gx));
    const auto iz=static_cast<std::uint32_t>(std::floor(gz));
    return (bits[terrain_shadow_coverage_header_words+
        static_cast<std::size_t>(iz)*words_per_row+ix/32U] & (1U<<(ix%32U)))!=0U;
}

} // namespace metroplex::graphics
