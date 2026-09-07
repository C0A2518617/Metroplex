#pragma once

#include "engine/civic/civic_services.h"
#include "engine/graphics/road_render.h"

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {

// Builds a deterministic, low-poly civic facility from its authoritative
// world pose.  The same vocabulary is used for committed facilities and the
// placement preview; preview only changes tint/alpha.
[[nodiscard]] RoadRenderMesh build_civic_facility_mesh(
    const civic::CivicFacility& facility,
    const terrain::TerrainHeightfield* terrain,
    bool preview = false,
    bool placement_valid = true);

[[nodiscard]] RoadRenderMesh build_civic_facility_preview_mesh(
    civic::CivicServiceType service,
    civic::CivicFacilityArchetype archetype,
    double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain,
    bool placement_valid = true);

} // namespace metroplex::graphics
