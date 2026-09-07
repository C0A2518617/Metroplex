#pragma once

#include <optional>

namespace metroplex::terrain {

class TerrainHeightfield;

// A rigid, yaw-rotated site on the terrain.  This deliberately mirrors the
// geometric fields of a building parcel without making the terrain layer
// depend on the building system.
struct RotatedTerrainFootprint {
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double rotation = 0.0;
};

struct TerrainFootprintHeightExtrema {
    double minimum = 0.0;
    double maximum = 0.0;

    [[nodiscard]] double relief() const noexcept { return maximum - minimum; }
};

// Returns conservative extrema for the complete bilinear terrain surface
// covered by the rotated footprint.  Edited resident and evicted pages are
// included through TerrainHeightfield::sample_render_height().  Invalid or
// pathologically large footprints return nullopt instead of performing an
// unbounded lattice walk.
[[nodiscard]] std::optional<TerrainFootprintHeightExtrema>
sample_footprint_render_height_extrema(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint) noexcept;

} // namespace metroplex::terrain
