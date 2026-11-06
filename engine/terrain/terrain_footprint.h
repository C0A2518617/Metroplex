#pragma once

#include <cstdint>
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

inline constexpr double default_facility_maximum_terrain_relief = 2.5;

// Identity of the complete conservative sampling region used for grounding.
// Distant edits and camera residency do not invalidate it. Invalid footprints
// fall back to the whole-world identity.
[[nodiscard]] std::uint64_t footprint_render_height_dependency_hash(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint) noexcept;

// Returns conservative extrema for the complete bilinear terrain surface
// covered by the rotated footprint. Edited resident and evicted pages are
// included through TerrainHeightfield::sample_render_height(). Invalid or
// pathologically large footprints return nullopt instead of an unbounded walk.
[[nodiscard]] std::optional<TerrainFootprintHeightExtrema>
sample_footprint_render_height_extrema(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint) noexcept;

// Uses the same conservative full-footprint sampling as placement previews
// and commits. Invalid footprints or relief limits fail closed.
[[nodiscard]] bool terrain_supports_facility(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint,
    double maximum_relief = default_facility_maximum_terrain_relief) noexcept;

} // namespace metroplex::terrain
