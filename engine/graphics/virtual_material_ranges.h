#pragma once

#include "engine/graphics/terrain_render.h"
#include "engine/graphics/virtual_material_range_types.h"
#include "engine/graphics/virtual_material_coverage.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::graphics::virtual_material_cache {

// Mirrors applyTerrainMaterialField/decodeTerrainField: only valid semantic
// samples (bit8) participate in coverBlend. Dry type bits produce negative
// materialAux.z, so interpolation with dry mesh values cannot yield water_type.
inline bool terrain_field_all_dry(std::span<const std::uint32_t> words) noexcept {
    if(words.empty())return true;
    if(words.size()<8)return false;
    const std::uint64_t columns=words[4],rows=words[5];
    if(columns<2 || rows<2)return true;
    if(columns*rows>(words.size()-8)/3)return false;
    for(std::size_t i=0;i<columns*rows;++i) {
        const auto visual=words[8+i*3];
        if((visual&0x100U)!=0U && (visual&0xc0U)!=0U)return false;
    }
    return true;
}

inline bool dry_with_field_proof(const TerrainRange& range,bool field_dry,
    std::uint64_t proof_hash,std::uint64_t current_hash) noexcept {
    return !range.may_water || (range.mesh_dry && field_dry && proof_hash==current_hash);
}

// Preserve original draw order and every index exactly once. land_index_count
// separates a known water suffix; dry semantic metadata alone cannot prove a
// fragment is dry because terrainMaterialField may override water type.
inline TerrainRanges build_ranges(std::span<const TerrainRenderVertex> vertices,
    std::span<const std::uint32_t> indices, std::span<const std::uint8_t> visual,
    std::uint32_t land_index_count,
    std::uint32_t coverage_index_count=std::numeric_limits<std::uint32_t>::max()) {
    TerrainRanges result;
    if (indices.size()>std::numeric_limits<std::uint32_t>::max() || indices.size()%3U ||
        land_index_count>indices.size() || land_index_count%3U ||
        (!visual.empty() && visual.size()!=vertices.size())) return result;
    // Overview skirts remain in the native index ranges but must not poison
    // the top-surface coverage proof (their XZ triangles are degenerate).
    const auto proof_count=coverage_index_count==std::numeric_limits<std::uint32_t>::max() ?
        land_index_count : coverage_index_count;
    auto proof=std::make_shared<Coverage>(proof_count<=land_index_count ?
        build_coverage(vertices,indices,proof_count) : Coverage{});
    if(proof->valid)populate_seams(*proof,vertices,indices,proof_count,visual);
    result.coverage=std::move(proof);
    constexpr std::uint32_t max_indices=32U*3U;
    for (std::uint32_t first=0;first<indices.size();) {
        const bool water_suffix=first>=land_index_count;
        const auto end=water_suffix ? static_cast<std::uint32_t>(indices.size()) : land_index_count;
        const std::uint32_t count=std::min(max_indices,end-first);
        TerrainRange range{first,count,{
            std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()},water_suffix};
        range.mesh_dry=!water_suffix && !visual.empty();
        for(std::uint32_t i=first;i<first+count;++i) {
            if(indices[i]>=vertices.size()) return {};
            const auto& v=vertices[indices[i]];
            if(!std::isfinite(v.position[0]) || !std::isfinite(v.position[1]) ||
                !std::isfinite(v.position[2]) || !std::isfinite(v.water_depth)) return {};
            range.min_y=std::min(range.min_y,double(v.position[1]));
            range.max_y=std::max(range.max_y,double(v.position[1]));
            range.bounds.min_x=std::min(range.bounds.min_x,double(v.position[0]));
            range.bounds.max_x=std::max(range.bounds.max_x,double(v.position[0]));
            range.bounds.min_z=std::min(range.bounds.min_z,double(v.position[2]));
            range.bounds.max_z=std::max(range.bounds.max_z,double(v.position[2]));
            range.may_water |= v.water_depth > -1.5F;
            range.mesh_dry &= v.water_depth<0.F && !visual.empty() && (visual[indices[i]]&0xc0U)==0U;
        }
        for(std::uint32_t i=first;i<first+count;i+=3U) {
            const auto& a=vertices[indices[i]];const auto& b=vertices[indices[i+1]];
            const auto& c=vertices[indices[i+2]];
            const double ux=double(b.position[0])-a.position[0], uy=double(b.position[1])-a.position[1], uz=double(b.position[2])-a.position[2];
            const double vx=double(c.position[0])-a.position[0], vy=double(c.position[1])-a.position[1], vz=double(c.position[2])-a.position[2];
            const double nx=uy*vz-uz*vy, ny=uz*vx-ux*vz, nz=ux*vy-uy*vx;
            if(ny==0.0 || !std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz)) {
                range.material_safe=false;continue;
            }
            const double sx=std::abs(nx/ny),sz=std::abs(nz/ny);
            if(!std::isfinite(sx) || !std::isfinite(sz)) {range.material_safe=false;continue;}
            const double plane_x=-nx/ny,plane_z=-nz/ny;
            const double plane_d=double(a.position[1])-plane_x*a.position[0]-plane_z*a.position[2];
            range.slope_x_min=std::min(range.slope_x_min,plane_x);range.slope_x_max=std::max(range.slope_x_max,plane_x);
            range.slope_z_min=std::min(range.slope_z_min,plane_z);range.slope_z_max=std::max(range.slope_z_max,plane_z);
            range.plane_d_min=std::min(range.plane_d_min,plane_d);range.plane_d_max=std::max(range.plane_d_max,plane_d);
            range.max_abs_slope_x=std::max(range.max_abs_slope_x,sx);
            range.max_abs_slope_z=std::max(range.max_abs_slope_z,sz);
        }
        result.ranges.push_back(range);
        first+=count;
    }
    result.valid=true;
    return result;
}

} // namespace metroplex::graphics::virtual_material_cache
