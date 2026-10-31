#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_material.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace metroplex::graphics {
// World-aligned material samples shared by every ground representation.
// Header: origin x/z, spacing, edge blend distance, columns/rows, stride, version.
// Each sample: packed visual, signed 16-bit normal x/z, signed bank distance.
// A small local field keeps fine material detail around resident pages without
// making its precision depend on their triangles, LOD, or arrival order.
inline std::vector<std::uint32_t> build_terrain_material_field(
    const terrain::TerrainHeightfield& heightfield, double focus_x, double focus_z,
    double half_extent = 2048.0, double spacing = 16.0) {
    std::vector<std::uint32_t> words(8U, 0U);
    if (!std::isfinite(focus_x) || !std::isfinite(focus_z) ||
        !std::isfinite(half_extent) || !std::isfinite(spacing) ||
        spacing < 1.0 || half_extent < spacing || half_extent / spacing > 512.0)
        return words;
    const auto cells = static_cast<std::uint32_t>(std::ceil(half_extent / spacing));
    const auto width = cells * 2U + 1U;
    const double ox = std::floor(focus_x / spacing) * spacing - cells * spacing;
    const double oz = std::floor(focus_z / spacing) * spacing - cells * spacing;
    words[0] = std::bit_cast<std::uint32_t>(static_cast<float>(ox));
    words[1] = std::bit_cast<std::uint32_t>(static_cast<float>(oz));
    words[2] = std::bit_cast<std::uint32_t>(static_cast<float>(spacing));
    words[3] = std::bit_cast<std::uint32_t>(static_cast<float>(std::min(256.0, half_extent * .25)));
    words[4] = width; words[5] = width; words[6] = 3U; words[7] = 1U;
    words.reserve(8U + static_cast<std::size_t>(width) * width * 3U);
    for (std::uint32_t z=0; z<width; ++z) for (std::uint32_t x=0; x<width; ++x) {
        const double wx=ox+x*spacing, wz=oz+z*spacing;
        const auto surface=heightfield.sample_authored_surface(wx,wz);
        const float h=heightfield.sample_render_height(wx,wz);
        const float w=heightfield.sample_render_height(wx-8.0,wz);
        const float e=heightfield.sample_render_height(wx+8.0,wz);
        const float n=heightfield.sample_render_height(wx,wz-8.0);
        const float s=heightfield.sample_render_height(wx,wz+8.0);
        const float curvature=std::clamp((h-(w+e+n+s)*.25F)/1.5F+.5F,0.0F,1.0F);
        std::uint32_t visual=terrain::pack_terrain_visual_land_cover(surface.available && !surface.water ?
            surface.land_cover : terrain::TerrainLandCover::OpenLand,curvature);
        if (surface.available && (surface.water ||
            (surface.water_kind==terrain::TerrainWaterKind::Ocean && surface.river_bank_distance<110.0) ||
            ((surface.landform==terrain::TerrainLandform::Floodplain ||
                heightfield.config().generator_version==terrain::terrain_generator_new200k_version) &&
                surface.river_bank_distance<36.0))) {
            const auto type=surface.water_kind==terrain::TerrainWaterKind::Ocean ? terrain::WaterBodyType::Ocean :
                surface.water_kind==terrain::TerrainWaterKind::Lake ? terrain::WaterBodyType::Lake : terrain::WaterBodyType::River;
            const float water_width=type==terrain::WaterBodyType::River?22.F:terrain::terrain_shore_width(heightfield.config().fixture,type);
            const float proximity=std::max(static_cast<float>(std::max(0.0,surface.river_bank_distance))/water_width,
                terrain::terrain_shore_elevation_proximity(h,static_cast<float>(surface.water_surface),type));
            visual=terrain::pack_terrain_visual(true,type,proximity,curvature);
        }
        // The packed visual occupies eight bits. Keep authored validity in
        // bit 8 so a field that crosses its finite atlas cannot paint the
        // un-authored exterior with the fallback OpenLand classification.
        if (surface.available) visual |= 0x100U;
        const float dx=(e-w)/16.0F, dz=(s-n)/16.0F;
        const float inverse_length=1.0F/std::sqrt(1.0F+dx*dx+dz*dz);
        const auto snorm=[](float value) {
            return static_cast<std::uint16_t>(static_cast<std::int16_t>(
                std::lround(std::clamp(value,-1.0F,1.0F)*32767.0F)));
        };
        words.push_back(visual);
        words.push_back(static_cast<std::uint32_t>(snorm(-dx*inverse_length)) |
            (static_cast<std::uint32_t>(snorm(-dz*inverse_length))<<16U));
        words.push_back(std::bit_cast<std::uint32_t>(static_cast<float>(surface.available ?
            std::clamp(surface.river_bank_distance,-1000000.0,1000000.0) : 1000000.0)));
    }
    return words;
}
} // namespace metroplex::graphics
