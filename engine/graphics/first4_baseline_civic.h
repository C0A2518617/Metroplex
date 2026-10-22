#pragma once
#include "engine/graphics/civic_facility_render.h"
namespace metroplex::graphics::first4_baseline_civic {
RoadRenderMesh build_civic_facility_mesh(const civic::CivicFacility&,
    const terrain::TerrainHeightfield*,bool preview=false,bool placement_valid=true);
}
