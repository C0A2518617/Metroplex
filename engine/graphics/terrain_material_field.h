#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/japanese_coast.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace metroplex::graphics {
// One field sample (visual, packed normal, bank) at a world position. Shared
// by the full build and by in-place patches after terrain edits.
inline void append_terrain_material_field_sample(std::vector<std::uint32_t>& out,
    const terrain::TerrainHeightfield& heightfield, double wx, double wz) {
    const auto surface=heightfield.sample_authored_surface(wx,wz);
    const float h=heightfield.sample_render_height(wx,wz);
    const float w=heightfield.sample_render_height(wx-8.0,wz);
    const float e=heightfield.sample_render_height(wx+8.0,wz);
    const float n=heightfield.sample_render_height(wx,wz-8.0);
    const float s=heightfield.sample_render_height(wx,wz+8.0);
    // Japan uses one macro-scale curvature everywhere (pages, overview, fallback).
    const float curvature=terrain::terrain_fixture_is_japan(heightfield.config().fixture) ?
        heightfield.macro_curvature(wx,wz) :
        std::clamp((h-(w+e+n+s)*.25F)/1.5F+.5F,0.0F,1.0F);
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
    // The legacy Coastal recipe has no authored surface, so its beach exists
    // only in the near pages' per-vertex classification and the far ground
    // ends in a hard grass-to-water line. Classify the shoreline here from
    // the physical height: planar-bank distance is continuous across the
    // waterline and agrees with the sea level the water meshes use.
    bool legacy_shore=false;
    double legacy_bank=0.0;
    if (!surface.available && heightfield.config().fixture==terrain::TerrainFixture::Coastal &&
        !terrain::terrain_generator_is_japanese_coast(heightfield.config().generator_version)) {
        const double sea=heightfield.config().water_level+0.02;
        const double slope=std::max(0.02,std::hypot((e-w)/16.0,(s-n)/16.0));
        legacy_bank=(static_cast<double>(h)-sea)/slope;
        bool near_sea=h<=sea;
        if (!near_sea && legacy_bank<110.0) {
            // Flat lowland also has a small height-over-slope estimate, so a
            // real water sample must lie within reach down the gradient.
            const double gx=-(e-w), gz=-(s-n), length=std::hypot(gx,gz);
            const double ux=length>1e-6 ? gx/length : -1.0, uz=length>1e-6 ? gz/length : 0.0;
            for (const double reach : {40.0,110.0})
                if (heightfield.sample_render_height(wx+ux*reach,wz+uz*reach)<=sea) { near_sea=true; break; }
        }
        if (near_sea) {
            const auto type=terrain::WaterBodyType::Ocean;
            const float proximity=h<=sea ? 0.F : std::max(
                static_cast<float>(legacy_bank/terrain::terrain_shore_width(heightfield.config().fixture,type)),
                terrain::terrain_shore_elevation_proximity(h,static_cast<float>(sea),type));
            visual=terrain::pack_terrain_visual(true,type,std::min(1.F,proximity),curvature);
            legacy_bank=std::clamp(h<=sea ? -std::abs(legacy_bank) : legacy_bank,-160.0,160.0);
            legacy_shore=true;
        } else {
            // Same dry classification the page vertices carry, so the field
            // has no valid/invalid edge for the shader to blend across.
            visual=terrain::pack_terrain_visual(false,terrain::WaterBodyType::Lake,1.F,curvature);
            legacy_shore=true;
            legacy_bank=terrain::terrain_shore_width(heightfield.config().fixture,terrain::WaterBodyType::Ocean)*1.1;
        }
    }
    // The packed visual occupies eight bits. Keep authored validity in
    // bit 8 so a field that crosses its finite atlas cannot paint the
    // un-authored exterior with the fallback OpenLand classification.
    if (surface.available || legacy_shore) visual |= 0x100U;
    const float dx=(e-w)/16.0F, dz=(s-n)/16.0F;
    const float inverse_length=1.0F/std::sqrt(1.0F+dx*dx+dz*dz);
    const auto snorm=[](float value) {
        return static_cast<std::uint16_t>(static_cast<std::int16_t>(
            std::lround(std::clamp(value,-1.0F,1.0F)*32767.0F)));
    };
    out.push_back(visual);
    out.push_back(static_cast<std::uint32_t>(snorm(-dx*inverse_length)) |
        (static_cast<std::uint32_t>(snorm(-dz*inverse_length))<<16U));
    double bank = surface.available ? std::clamp(surface.river_bank_distance,-1000000.0,1000000.0) :
        legacy_shore ? legacy_bank : 1000000.0;
    if (surface.available && (heightfield.config().generator_version==terrain::terrain_generator_natural_version ||
        (heightfield.config().fixture==terrain::TerrainFixture::Coastal &&
            !terrain::terrain_generator_is_japanese_coast(heightfield.config().generator_version))) &&
        std::abs(bank)<160.0) {
        // The Natural recipe interpolates a coarse distance grid, so its bank
        // distance does not reach zero at the shoreline and carries the grid's
        // cell pattern into the sand/wet-sand placement. Near a shore, the
        // height over the water datum divided by the local slope is the exact
        // distance for a planar bank, and is continuous across the waterline.
        const double slope=std::max(0.02,std::hypot((e-w)/16.0,(s-n)/16.0));
        const double estimate=(static_cast<double>(h)-surface.water_surface)/slope;
        if (std::abs(estimate)<240.0) bank=std::clamp(estimate,-160.0,160.0);
    }
    out.push_back(std::bit_cast<std::uint32_t>(static_cast<float>(bank)));
}

// Settlement farmland appended after the sample grid, read by the ground
// shader to lay out paddies: magic 'PADY', count, then per area its bounds,
// grid frame (origin, cos, sin), salt, vertex count and eight vertices.
inline constexpr std::uint32_t terrain_farmland_magic = 0x50414459U;
inline constexpr std::uint32_t terrain_farmland_area_words = 26U;
inline constexpr std::uint32_t terrain_farmland_maximum_areas = 48U;
inline void append_terrain_farmland_areas(std::vector<std::uint32_t>& words,
    const terrain::TerrainConfig& config, double focus_x, double focus_z, double radius = 7000.0) {
    std::vector<const terrain::FarmlandArea*> nearby;
    for (const auto& area : terrain::japanese_coast_farmland(config)) {
        const double dx = std::max({area.minimum_x - focus_x, 0.0, focus_x - area.maximum_x});
        const double dz = std::max({area.minimum_z - focus_z, 0.0, focus_z - area.maximum_z});
        if (dx * dx + dz * dz <= radius * radius && nearby.size() < terrain_farmland_maximum_areas)
            nearby.push_back(&area);
    }
    if (nearby.empty()) return;
    const auto f = [](double value) { return std::bit_cast<std::uint32_t>(static_cast<float>(value)); };
    words.push_back(terrain_farmland_magic);
    words.push_back(static_cast<std::uint32_t>(nearby.size()));
    for (const auto* area : nearby) {
        words.push_back(f(area->minimum_x)); words.push_back(f(area->minimum_z));
        words.push_back(f(area->maximum_x)); words.push_back(f(area->maximum_z));
        words.push_back(f(area->origin_x)); words.push_back(f(area->origin_z));
        words.push_back(f(std::cos(area->angle))); words.push_back(f(std::sin(area->angle)));
        words.push_back(area->salt); words.push_back(area->vertex_count);
        for (std::size_t i = 0; i < 8U; ++i) {
            words.push_back(f(area->vertices[i][0])); words.push_back(f(area->vertices[i][1]));
        }
    }
}

// World-aligned material samples shared by every ground representation.
// Header: origin x/z, spacing, edge blend distance, columns/rows, stride, version.
// Each sample: packed visual, signed 16-bit normal x/z, signed bank distance.
// A small local field keeps fine material detail around resident pages without
// making its precision depend on their triangles, LOD, or arrival order.
inline std::vector<std::uint32_t> build_terrain_material_field(
    const terrain::TerrainHeightfield& heightfield, double focus_x, double focus_z,
    double half_extent = 4096.0, double spacing = 16.0) {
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
    for (std::uint32_t z=0; z<width; ++z) for (std::uint32_t x=0; x<width; ++x)
        append_terrain_material_field_sample(words,heightfield,ox+x*spacing,oz+z*spacing);
    append_terrain_farmland_areas(words,heightfield.config(),focus_x,focus_z);
    return words;
}

// Recompute the samples inside a world rectangle (plus one cell). The full
// field is rebuilt with the resident landscape, which can take many seconds;
// until then an edited hill kept the old flat normals and lighting.
inline bool patch_terrain_material_field(std::vector<std::uint32_t>& words,
    const terrain::TerrainHeightfield& heightfield,
    double minimum_x, double minimum_z, double maximum_x, double maximum_z) {
    if (words.size() < 8U || !std::isfinite(minimum_x) || !std::isfinite(minimum_z) ||
        !std::isfinite(maximum_x) || !std::isfinite(maximum_z)) return false;
    const double ox=std::bit_cast<float>(words[0]), oz=std::bit_cast<float>(words[1]);
    const double spacing=std::bit_cast<float>(words[2]);
    const auto columns=words[4], rows=words[5];
    if (!(spacing > 0.0) || columns < 2U || rows < 2U || words[6] != 3U ||
        words.size() < 8U + static_cast<std::size_t>(columns) * rows * 3U) return false;
    const auto index=[&](double world, double origin, std::uint32_t count, bool upper) {
        const double cell=(world-origin)/spacing+(upper ? 1.0 : -1.0);
        return static_cast<std::int64_t>(std::clamp(upper ? std::ceil(cell) : std::floor(cell),
            0.0, static_cast<double>(count-1U)));
    };
    const auto x0=index(minimum_x,ox,columns,false), x1=index(maximum_x,ox,columns,true);
    const auto z0=index(minimum_z,oz,rows,false), z1=index(maximum_z,oz,rows,true);
    if (minimum_x > ox+(columns-1U)*spacing || maximum_x < ox ||
        minimum_z > oz+(rows-1U)*spacing || maximum_z < oz) return false;
    bool changed=false;
    std::vector<std::uint32_t> sample;
    sample.reserve(3U);
    for (auto z=z0; z<=z1; ++z) for (auto x=x0; x<=x1; ++x) {
        sample.clear();
        append_terrain_material_field_sample(sample,heightfield,ox+x*spacing,oz+z*spacing);
        const auto offset=8U+(static_cast<std::size_t>(z)*columns+static_cast<std::size_t>(x))*3U;
        for (std::size_t i=0; i<3U; ++i) {
            changed=changed || words[offset+i]!=sample[i];
            words[offset+i]=sample[i];
        }
    }
    return changed;
}
} // namespace metroplex::graphics
