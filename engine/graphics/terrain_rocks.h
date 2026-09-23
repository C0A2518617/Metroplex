#pragma once

#include "engine/graphics/metro_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace metroplex::graphics {

// Render-only: positions are stable world-cell samples, never simulation props.
inline constexpr std::uint8_t terrain_rock_visual_code = 29U;
inline constexpr std::size_t terrain_rock_vertex_budget = 24'000U;

namespace terrain_rock_detail {
inline std::uint64_t hash(std::uint64_t x) noexcept {
    x ^= x >> 30U; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27U; x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31U);
}
inline double unit(std::uint64_t x) noexcept {
    return static_cast<double>(hash(x) >> 11U) * (1.0 / 9007199254740992.0);
}
struct Point { double x, y, z; };
inline void triangle(RoadRenderMesh& mesh, Point a, Point b, Point c,
    float shade) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto p : {a, b, c}) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(p.x);
        vertex.position[1] = static_cast<float>(p.y);
        vertex.position[2] = static_cast<float>(p.z);
        vertex.color[0] = shade * 1.035F;
        vertex.color[1] = shade;
        vertex.color[2] = shade * 0.94F;
        vertex.color[3] = 1.0F;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(terrain_rock_visual_code);
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1U, first + 2U});
}

// Three fracture rings form a cut block, not a perturbed sphere. Broad planar
// faces, unequal chamfers and a displaced crown preserve geological silhouettes.
inline void block(RoadRenderMesh& mesh, double x, double y, double z,
    double radius, double yaw, std::uint64_t seed) {
    constexpr std::array<std::array<double, 2>, 8> outline{{
        {{-.94, -.54}}, {{-.54, -.93}}, {{.57, -.84}}, {{.94, -.39}},
        {{.79, .63}}, {{.31, .91}}, {{-.66, .72}}, {{-.98, .18}}}};
    const auto variant = static_cast<unsigned>(hash(seed) % 4U);
    const double height = radius * (variant == 0U ? .48 : variant == 1U ? 1.15 : .78);
    const double stretch = variant == 2U ? 1.38 : 1.0;
    const double cosine = std::cos(yaw), sine = std::sin(yaw);
    std::array<std::array<Point, 8>, 3> rings{};
    for (unsigned level = 0; level < 3U; ++level) {
        for (unsigned i = 0; i < 8U; ++i) {
            const double taper = level == 0U ? .96 : level == 1U ? 1.0 : .57;
            const double fracture = .92 + .16 * unit(seed + i * 19U);
            const double px = radius * (outline[i][0] * taper * fracture +
                (level == 2U ? .17 : 0.0));
            const double pz = radius * stretch * (outline[i][1] * taper +
                (level == 2U ? -.13 : 0.0));
            // Crown heights lie on one cleavage plane; shoulder edges create
            // ledges, while the buried lower ring seals the ground contact.
            const double py = level == 0U ? -radius * .72 : level == 1U ?
                height * (.35 + .13 * outline[i][0]) :
                height * (.87 + .17 * outline[i][0] - .12 * outline[i][1]);
            rings[level][i] = {x + px * cosine - pz * sine, y + py,
                z + px * sine + pz * cosine};
        }
    }
    const float base = static_cast<float>(.29 + unit(seed + 61U) * .105);
    for (unsigned level = 0; level < 2U; ++level) {
        for (unsigned i = 0; i < 8U; ++i) {
            const unsigned j = (i + 1U) % 8U;
            const float tint = base * static_cast<float>(.94 + .10 * unit(seed + i));
            triangle(mesh, rings[level][i], rings[level + 1U][i], rings[level + 1U][j], tint);
            triangle(mesh, rings[level][i], rings[level + 1U][j], rings[level][j], tint);
        }
    }
    for (unsigned i = 1U; i < 7U; ++i)
        triangle(mesh, rings[2][0], rings[2][i + 1U], rings[2][i], base * 1.035F);
}

inline bool road_clear(const transport::RoadNetworkSource* roads,
    double x, double z, double radius) {
    if (!roads) return true;
    // This broad rejection includes sidewalks and avoids building frontage.
    const double clearance = 38.0 + radius;
    for (const auto id : roads->segments_in_bounds(
            {x - clearance, z - clearance}, {x + clearance, z + clearance})) {
        const auto* segment = roads->find_segment(id);
        if (!segment) continue;
        const auto* from = roads->find_node(segment->from_node);
        const auto* to = roads->find_node(segment->to_node);
        if (!from || !to) continue;
        const auto line = transport::segment_centerline(*segment, from->position, to->position);
        for (std::size_t i = 1; i < line.size(); ++i) {
            const double dx = line[i].x - line[i-1].x, dz = line[i].y - line[i-1].y;
            const double length2 = dx * dx + dz * dz;
            const double t = length2 > 1.0e-8 ? std::clamp(
                ((x-line[i-1].x)*dx + (z-line[i-1].y)*dz) / length2, 0.0, 1.0) : 0.0;
            if (std::hypot(x-line[i-1].x-t*dx, z-line[i-1].y-t*dz) < clearance)
                return false;
        }
    }
    return true;
}
inline bool parcel_clear(std::span<const MetroOverviewStructure> structures,
    double x, double z, double radius) {
    for (const auto& parcel : structures) {
        const double dx = x - parcel.center_x, dz = z - parcel.center_z;
        const double cosine = std::cos(parcel.rotation), sine = std::sin(parcel.rotation);
        if (std::abs(dx*cosine + dz*sine) < parcel.width * .5 + radius + 8.0 &&
            std::abs(-dx*sine + dz*cosine) < parcel.depth * .5 + radius + 8.0)
            return false;
    }
    return true;
}
} // namespace terrain_rock_detail

// Useful for asset inspection: four fracture forms are selected by the seed.
inline RoadRenderMesh build_terrain_rock_specimen(std::uint64_t seed) {
    RoadRenderMesh mesh;
    terrain_rock_detail::block(mesh, 0.0, 0.0, 0.0, 1.0, 0.0, seed);
    return mesh;
}

// Caller should invoke only for Close/Block landscape overlays and include
// terrain/road/structure revisions in the owning overlay's cache key.
inline std::size_t append_terrain_rocks(RoadRenderMesh& mesh,
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads,
    std::span<const MetroOverviewStructure> structures, RoadRenderBounds bounds,
    double focus_x, double focus_z, std::uint64_t seed,
    std::size_t maximum_rocks = 128U) {
    using namespace terrain_rock_detail;
    constexpr double range = 720.0, cell = 26.0;
    if (!std::isfinite(focus_x) || !std::isfinite(focus_z) ||
        !std::isfinite(bounds.minimum_x) || !std::isfinite(bounds.minimum_y) ||
        !std::isfinite(bounds.maximum_x) || !std::isfinite(bounds.maximum_y) ||
        std::abs(focus_x) > 1.0e9 || std::abs(focus_z) > 1.0e9) return 0U;
    bounds.minimum_x = std::max(bounds.minimum_x, focus_x - range);
    bounds.minimum_y = std::max(bounds.minimum_y, focus_z - range);
    bounds.maximum_x = std::min(bounds.maximum_x, focus_x + range);
    bounds.maximum_y = std::min(bounds.maximum_y, focus_z + range);
    if (bounds.minimum_x >= bounds.maximum_x || bounds.minimum_y >= bounds.maximum_y) return 0U;
    const auto first_x = static_cast<std::int64_t>(std::floor(bounds.minimum_x / cell));
    const auto first_z = static_cast<std::int64_t>(std::floor(bounds.minimum_y / cell));
    const auto last_x = static_cast<std::int64_t>(std::floor(bounds.maximum_x / cell));
    const auto last_z = static_cast<std::int64_t>(std::floor(bounds.maximum_y / cell));
    const auto first_vertex = mesh.vertices.size();
    std::size_t count = 0U;
    for (auto iz = first_z; iz <= last_z; ++iz) for (auto ix = first_x; ix <= last_x; ++ix) {
        if (count >= maximum_rocks || mesh.vertices.size() - first_vertex + 228U >
                terrain_rock_vertex_budget) return count;
        const auto stable = hash(seed ^ hash(static_cast<std::uint64_t>(ix)) ^
            (hash(static_cast<std::uint64_t>(iz)) << 1U));
        if (unit(stable) > .26) continue;
        const double x = (static_cast<double>(ix) + .14 + unit(stable + 1U)*.72)*cell;
        const double z = (static_cast<double>(iz) + .14 + unit(stable + 2U)*.72)*cell;
        if (x < bounds.minimum_x || x > bounds.maximum_x || z < bounds.minimum_y ||
            z > bounds.maximum_y || std::hypot(x-focus_x, z-focus_z) > range) continue;
        const auto authored = heightfield.sample_authored_surface(x, z);
        if (authored.available && (authored.water ||
            authored.land_cover == terrain::TerrainLandCover::Water ||
            authored.land_cover == terrain::TerrainLandCover::Wetland)) continue;
        const double y = heightfield.sample_render_height(x, z);
        const double dx = (heightfield.sample_render_height(x+3.0,z) -
            heightfield.sample_render_height(x-3.0,z))/6.0;
        const double dz = (heightfield.sample_render_height(x,z+3.0) -
            heightfield.sample_render_height(x,z-3.0))/6.0;
        const double slope = std::hypot(dx,dz);
        const bool exposed = authored.available && authored.land_cover == terrain::TerrainLandCover::Rock;
        if (!std::isfinite(y) || !std::isfinite(slope) || slope > 1.35 ||
            (slope < .28 && !exposed)) continue;
        const double radius = .65 + unit(stable+4U)*1.15;
        // Account for the long slab variant and the small adjacent broken chip.
        const double footprint = radius*1.8;
        if (!road_clear(roads,x,z,footprint) || !parcel_clear(structures,x,z,footprint)) continue;
        double minimum = y, maximum = y;
        bool wet = false;
        for (unsigned corner = 0U; corner < 8U; ++corner) {
            const double angle = static_cast<double>(corner)*.7853981633974483;
            const double px = x+std::cos(angle)*footprint, pz = z+std::sin(angle)*footprint;
            const auto surface = heightfield.sample_authored_surface(px,pz);
            const double h = heightfield.sample_render_height(px,pz);
            wet |= !std::isfinite(h) || (surface.available && surface.water) ||
                (!surface.available && terrain::terrain_has_standing_water(heightfield.config().fixture) &&
                 h < heightfield.config().water_level + .45);
            minimum = std::min(minimum,h); maximum = std::max(maximum,h);
        }
        // Embed the lower ring into the actual footprint, rejecting cliffs
        // whose height range cannot be sealed by this rock's buried body.
        if (wet || maximum-minimum > radius*1.05) continue;
        const double base = minimum + radius*.17;
        const double yaw = unit(stable+3U)*6.283185307179586;
        block(mesh,x,base,z,radius,yaw,stable);
        if ((stable & 3U) == 0U) {
            const double chip_x=x+std::cos(yaw)*radius*.95;
            const double chip_z=z+std::sin(yaw)*radius*.95;
            block(mesh,chip_x,heightfield.sample_render_height(chip_x,chip_z)-radius*.10,
                chip_z,radius*.34,yaw+.65,stable+173U);
        }
        ++count;
    }
    return count;
}

} // namespace metroplex::graphics
