#pragma once

#include "engine/graphics/road_render.h"
#include "engine/ui/player_ui.h"

#include <utility>

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {

// Utility sites are authored procedurally but deliberately share the same
// RoadRenderMesh/material contract as growable buildings.  Committed sites and
// placement previews call the same builder; preview only changes tint/alpha.
[[nodiscard]] RoadRenderMesh build_utility_facility_mesh(
    ui::UtilityFacilityKind kind, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain = nullptr,
    bool preview = false, bool placement_valid = true);

[[nodiscard]] RoadRenderMesh build_utility_facility_preview_mesh(
    ui::UtilityFacilityKind kind, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain = nullptr,
    bool placement_valid = true);

// These are kept next to the renderer so placement and tests do not duplicate
// the authoritative site footprints.
[[nodiscard]] std::pair<double, double> utility_facility_render_dimensions(
    ui::UtilityFacilityKind kind) noexcept;

} // namespace metroplex::graphics
