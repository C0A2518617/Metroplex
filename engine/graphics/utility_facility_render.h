#pragma once

#include "engine/graphics/road_render.h"
#include "engine/ui/player_ui.h"

#include <utility>

namespace metroplex::terrain { class TerrainHeightfield; class WaterGeographySnapshot; }

namespace metroplex::graphics {

struct UtilityFacilityRendering {
    const terrain::WaterGeographySnapshot* water = nullptr;
    bool discharging = false;
    unsigned landfill_fill_stage = 0U;
};

// Utility sites share the RoadRenderMesh/material contract as growable buildings.
// Most are procedural; solar and wind facilities pass their compiled Asset
// Builder models here.
// Read-only diagnostic of the exact ordinary full-footprint grounding rule.
[[nodiscard]] double utility_facility_placement_height(ui::UtilityFacilityKind kind,
    double x,double z,double rotation,const terrain::TerrainHeightfield* terrain=nullptr) noexcept;
[[nodiscard]] bool utility_facility_terrain_supported(ui::UtilityFacilityKind kind,
    double x, double z, double rotation, const terrain::TerrainHeightfield& terrain) noexcept;

// Committed sites and placement previews call the same builder; preview only
// changes tint/alpha.
[[nodiscard]] RoadRenderMesh build_utility_facility_mesh(
    ui::UtilityFacilityKind kind, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain = nullptr,
    bool preview = false, bool placement_valid = true,
    const RoadRenderMesh* authored_model = nullptr, UtilityFacilityRendering appearance = {});

[[nodiscard]] RoadRenderMesh build_utility_facility_preview_mesh(
    ui::UtilityFacilityKind kind, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain = nullptr,
    bool placement_valid = true,
    const RoadRenderMesh* authored_model = nullptr, UtilityFacilityRendering appearance = {});

// These are kept next to the renderer so placement and tests do not duplicate
// the authoritative site footprints.
[[nodiscard]] std::pair<double, double> utility_facility_render_dimensions(
    ui::UtilityFacilityKind kind) noexcept;

} // namespace metroplex::graphics
