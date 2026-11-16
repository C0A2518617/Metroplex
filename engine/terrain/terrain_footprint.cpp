#include "engine/terrain/terrain_footprint.h"

#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace metroplex::terrain {
namespace {

constexpr std::uint64_t maximum_lattice_samples = 262'144U;
constexpr std::uint64_t maximum_strided_lattice_cells = 16'777'216U;

bool lattice_vertex_can_bound_footprint(double vertex_x, double vertex_z,
    double sample_spacing, const RotatedTerrainFootprint& footprint,
    double cosine, double sine, double half_width,
    double half_depth) noexcept {
    // A height at this lattice vertex participates in the four adjacent
    // bilinear cells, whose union is the axis-aligned square extending one
    // sample in every direction.  SAT against that square selects all and
    // only the lattice values capable of affecting the rotated footprint.
    const double dx = vertex_x - footprint.center_x;
    const double dz = vertex_z - footprint.center_z;
    const double absolute_cosine = std::abs(cosine);
    const double absolute_sine = std::abs(sine);
    const double epsilon = 1.0e-9 * std::max({1.0, sample_spacing,
        half_width, half_depth});
    if (std::abs(dx) > sample_spacing + half_width * absolute_cosine +
            half_depth * absolute_sine + epsilon ||
        std::abs(dz) > sample_spacing + half_width * absolute_sine +
            half_depth * absolute_cosine + epsilon) {
        return false;
    }
    const double square_projection = sample_spacing *
        (absolute_cosine + absolute_sine);
    if (std::abs(dx * cosine + dz * sine) >
        half_width + square_projection + epsilon) {
        return false;
    }
    return std::abs(-dx * sine + dz * cosine) <=
        half_depth + square_projection + epsilon;
}

} // namespace

std::uint64_t footprint_render_height_dependency_hash(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint) noexcept {
    if (!std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
        !std::isfinite(footprint.rotation) || footprint.width <= 0.0 ||
        footprint.depth <= 0.0) return terrain.render_content_hash();
    const double cosine = std::abs(std::cos(footprint.rotation));
    const double sine = std::abs(std::sin(footprint.rotation));
    // The extrema walker rounds the AABB out to the lattice. Two samples of
    // padding also cover rounding at shared page boundaries.
    const double padding = 2.0 * terrain.config().sample_spacing;
    const double half_x = footprint.width * 0.5 * cosine + footprint.depth * 0.5 * sine + padding;
    const double half_z = footprint.width * 0.5 * sine + footprint.depth * 0.5 * cosine + padding;
    return terrain.render_height_region_hash(
        footprint.center_x - half_x, footprint.center_z - half_z,
        footprint.center_x + half_x, footprint.center_z + half_z);
}

std::optional<TerrainFootprintHeightExtrema>
sample_footprint_render_height_extrema(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint) noexcept {
    if (!std::isfinite(footprint.center_x) ||
        !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.width) ||
        !std::isfinite(footprint.depth) ||
        !std::isfinite(footprint.rotation) ||
        footprint.width <= 0.0 || footprint.depth <= 0.0) {
        return std::nullopt;
    }

    const double sample_spacing = terrain.config().sample_spacing;
    if (!std::isfinite(sample_spacing) || sample_spacing <= 0.0)
        return std::nullopt;

    const double cosine = std::cos(footprint.rotation);
    const double sine = std::sin(footprint.rotation);
    if (!std::isfinite(cosine) || !std::isfinite(sine))
        return std::nullopt;
    const double half_width = footprint.width * 0.5;
    const double half_depth = footprint.depth * 0.5;
    const double aabb_half_width = half_width * std::abs(cosine) +
        half_depth * std::abs(sine);
    const double aabb_half_depth = half_width * std::abs(sine) +
        half_depth * std::abs(cosine);
    if (!std::isfinite(aabb_half_width) ||
        !std::isfinite(aabb_half_depth)) {
        return std::nullopt;
    }

    const double minimum_grid_x = std::floor(
        (footprint.center_x - aabb_half_width) / sample_spacing);
    const double maximum_grid_x = std::ceil(
        (footprint.center_x + aabb_half_width) / sample_spacing);
    const double minimum_grid_z = std::floor(
        (footprint.center_z - aabb_half_depth) / sample_spacing);
    const double maximum_grid_z = std::ceil(
        (footprint.center_z + aabb_half_depth) / sample_spacing);

    // Keep conversion and increment loops in the range where double exactly
    // represents every integer.  The tighter sample-count bound below is the
    // normal protection; this also handles hostile coordinates cleanly.
    constexpr double minimum_exact_index = -9'007'199'254'740'000.0;
    constexpr double maximum_exact_index = 9'007'199'254'740'000.0;
    if (!std::isfinite(minimum_grid_x) ||
        !std::isfinite(maximum_grid_x) ||
        !std::isfinite(minimum_grid_z) ||
        !std::isfinite(maximum_grid_z) ||
        minimum_grid_x < minimum_exact_index ||
        maximum_grid_x > maximum_exact_index ||
        minimum_grid_z < minimum_exact_index ||
        maximum_grid_z > maximum_exact_index) {
        return std::nullopt;
    }

    const double x_count = maximum_grid_x - minimum_grid_x + 1.0;
    const double z_count = maximum_grid_z - minimum_grid_z + 1.0;
    if (x_count <= 0.0 || z_count <= 0.0 ||
        x_count > static_cast<double>(maximum_strided_lattice_cells) ||
        z_count > static_cast<double>(maximum_strided_lattice_cells) ||
        x_count * z_count > static_cast<double>(maximum_strided_lattice_cells)) {
        return std::nullopt;
    }
    const std::int64_t lattice_step = (x_count * z_count > static_cast<double>(maximum_lattice_samples)) ?
        std::max<std::int64_t>(2, static_cast<std::int64_t>(std::ceil(
            std::sqrt((x_count * z_count) / static_cast<double>(maximum_lattice_samples))))) :
        1;
    const double effective_spacing = static_cast<double>(lattice_step) * sample_spacing;

    const auto first_x = static_cast<std::int64_t>(minimum_grid_x);
    const auto last_x = static_cast<std::int64_t>(maximum_grid_x);
    const auto first_z = static_cast<std::int64_t>(minimum_grid_z);
    const auto last_z = static_cast<std::int64_t>(maximum_grid_z);
    const double first_world_x = static_cast<double>(first_x) * sample_spacing;
    const double last_world_x = static_cast<double>(last_x) * sample_spacing;
    const double first_world_z = static_cast<double>(first_z) * sample_spacing;
    const double last_world_z = static_cast<double>(last_z) * sample_spacing;
    if (!std::isfinite(first_world_x) || !std::isfinite(last_world_x) ||
        !std::isfinite(first_world_z) || !std::isfinite(last_world_z) ||
        terrain.sample_height(first_world_x, first_world_z).status ==
            TerrainSampleStatus::InvalidCoordinate ||
        terrain.sample_height(last_world_x, last_world_z).status ==
            TerrainSampleStatus::InvalidCoordinate) {
        return std::nullopt;
    }
    TerrainFootprintHeightExtrema result{
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity()};
    for (std::int64_t grid_z = first_z;;) {
        const double world_z = static_cast<double>(grid_z) * sample_spacing;
        for (std::int64_t grid_x = first_x;;) {
            const double world_x = static_cast<double>(grid_x) * sample_spacing;
            if (lattice_vertex_can_bound_footprint(world_x, world_z,
                    effective_spacing, footprint, cosine, sine,
                    half_width, half_depth)) {
                const double height = terrain.sample_render_height(
                    world_x, world_z);
                if (std::isfinite(height)) {
                    result.minimum = std::min(result.minimum, height);
                    result.maximum = std::max(result.maximum, height);
                }
            }
            if (grid_x == last_x) break;
            grid_x = (last_x - grid_x <= lattice_step) ? last_x : grid_x + lattice_step;
        }
        if (grid_z == last_z) break;
        grid_z = (last_z - grid_z <= lattice_step) ? last_z : grid_z + lattice_step;
    }
    if (!std::isfinite(result.minimum) || !std::isfinite(result.maximum))
        return std::nullopt;
    return result;
}

bool terrain_supports_facility(
    const TerrainHeightfield& terrain,
    const RotatedTerrainFootprint& footprint,
    double maximum_relief) noexcept {
    if (!std::isfinite(maximum_relief) || maximum_relief < 0.0)
        return false;
    const auto extrema = sample_footprint_render_height_extrema(
        terrain, footprint);
    return extrema.has_value() && extrema->relief() <= maximum_relief;
}

} // namespace metroplex::terrain
