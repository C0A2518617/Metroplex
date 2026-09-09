#include "engine/graphics/terrain_vegetation.h"

#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t value) noexcept {
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double unit(std::uint64_t value) noexcept {
    return static_cast<double>((mix(value) >> 11U) & 0x1FFFFFULL) / 2097151.0;
}

void vertex(RoadRenderMesh& mesh, double x, double y, double z,
    std::array<float, 4> color) {
    RoadRenderVertex result{};
    result.position[0] = static_cast<float>(x);
    result.position[1] = static_cast<float>(y);
    result.position[2] = static_cast<float>(z);
    std::copy(color.begin(), color.end(), result.color);
    mesh.vertices.push_back(result);
    mesh.structural_values.push_back(254U);
}

void tree(RoadRenderMesh& mesh, double x, double y, double z,
    double scale, std::uint64_t random, terrain::TerrainLandCover cover) {
    constexpr double tau = 6.28318530717958647692;
    const auto trunk_base = static_cast<std::uint32_t>(mesh.vertices.size());
    const std::array<float, 4> trunk{0.20F, 0.13F, 0.075F, 1.0F};
    constexpr std::uint32_t sides = 6U;
    for (std::uint32_t level = 0; level < 2U; ++level) {
        for (std::uint32_t side = 0; side < sides; ++side) {
            const double angle = tau * side / sides;
            vertex(mesh, x + std::cos(angle) * scale * 0.10,
                y + level * scale * 1.55, z + std::sin(angle) * scale * 0.10, trunk);
        }
    }
    for (std::uint32_t side = 0; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {trunk_base + side,
            trunk_base + sides + side, trunk_base + sides + next,
            trunk_base + side, trunk_base + sides + next, trunk_base + next});
    }

    const float shade = static_cast<float>((unit(random >> 9U) - 0.5) * 0.08);
    std::array<float, 4> lower{0.075F + shade, 0.245F + shade,
        0.075F + shade * 0.5F, 1.0F};
    std::array<float, 4> upper{0.105F + shade, 0.325F + shade,
        0.095F + shade * 0.5F, 1.0F};
    if (cover == terrain::TerrainLandCover::RiparianForest ||
        cover == terrain::TerrainLandCover::Wetland) {
        lower = {0.08F + shade, 0.29F + shade, 0.12F + shade * 0.5F, 1.0F};
        upper = {0.13F + shade, 0.38F + shade, 0.15F + shade * 0.5F, 1.0F};
    } else if (cover == terrain::TerrainLandCover::Forest) {
        lower = {0.045F + shade, 0.18F + shade, 0.055F + shade * 0.5F, 1.0F};
        upper = {0.075F + shade, 0.255F + shade, 0.07F + shade * 0.5F, 1.0F};
    } else if (cover == terrain::TerrainLandCover::SparseForest) {
        lower = {0.10F + shade, 0.235F + shade, 0.07F + shade * 0.5F, 1.0F};
        upper = {0.15F + shade, 0.31F + shade, 0.09F + shade * 0.5F, 1.0F};
    }
    const auto crown_base = static_cast<std::uint32_t>(mesh.vertices.size());
    constexpr std::array<double, 3> levels{1.02, 1.78, 2.42};
    constexpr std::array<double, 3> radii{0.48, 0.76, 0.34};
    for (std::size_t ring = 0; ring < levels.size(); ++ring) {
        for (std::uint32_t side = 0; side < sides; ++side) {
            const double angle = tau * side / sides + unit(random) * 0.28;
            const double irregular = side % 2U == 0U ? 1.0 : 0.88;
            vertex(mesh, x + std::cos(angle) * scale * radii[ring] * irregular,
                y + scale * levels[ring], z + std::sin(angle) * scale * radii[ring] * irregular,
                ring == 0 ? lower : upper);
        }
    }
    const auto top = static_cast<std::uint32_t>(mesh.vertices.size());
    vertex(mesh, x, y + scale * 2.82, z, upper);
    for (std::uint32_t ring = 0; ring < 2U; ++ring) {
        for (std::uint32_t side = 0; side < sides; ++side) {
            const auto next = (side + 1U) % sides;
            const auto low = crown_base + ring * sides;
            const auto high = low + sides;
            mesh.indices.insert(mesh.indices.end(), {low + side, high + side, high + next,
                low + side, high + next, low + next});
        }
    }
    const auto last = crown_base + 2U * sides;
    for (std::uint32_t side = 0; side < sides; ++side) {
        mesh.indices.insert(mesh.indices.end(), {last + side, top, last + (side + 1U) % sides});
    }
}

double authored_cluster_density(const terrain::TerrainAuthoredSurfaceSample& sample) noexcept {
    if (!sample.available) return 0.22;
    switch (sample.land_cover) {
    case terrain::TerrainLandCover::Water: return 0.0;
    case terrain::TerrainLandCover::Wetland: return 0.16 + sample.moisture * 0.08;
    case terrain::TerrainLandCover::OpenLand: return 0.055 + sample.moisture * 0.035;
    case terrain::TerrainLandCover::Grassland: return 0.10 + sample.moisture * 0.04;
    case terrain::TerrainLandCover::RiparianForest: return 0.42 + sample.moisture * 0.12;
    case terrain::TerrainLandCover::Forest: return 0.56;
    case terrain::TerrainLandCover::SparseForest: return 0.31;
    case terrain::TerrainLandCover::Rock: return 0.025;
    }
    return 0.22;
}

double point_segment_distance(transport::RoadWorldPosition point,
    transport::RoadWorldPosition a, transport::RoadWorldPosition b) noexcept {
    const double dx = b.x - a.x, dz = b.y - a.y;
    const double length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-9) return std::hypot(point.x - a.x, point.y - a.y);
    const double t = std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dz) /
        length_squared, 0.0, 1.0);
    return std::hypot(point.x - (a.x + dx * t), point.y - (a.y + dz * t));
}

bool close_to_road(const transport::RoadNetworkSource& roads,
    transport::RoadWorldPosition point, double clearance) {
    const transport::RoadWorldPosition minimum{point.x - clearance, point.y - clearance};
    const transport::RoadWorldPosition maximum{point.x + clearance, point.y + clearance};
    for (const auto segment_id : roads.segments_in_bounds(minimum, maximum)) {
        const auto* segment = roads.find_segment(segment_id);
        if (!segment) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (!from || !to) continue;
        const auto line = transport::segment_centerline(*segment, from->position, to->position);
        for (std::size_t index = 1; index < line.size(); ++index) {
            if (point_segment_distance(point, {line[index - 1].x, line[index - 1].y},
                    {line[index].x, line[index].y}) < clearance) return true;
        }
    }
    return false;
}

} // namespace

RoadRenderMesh build_terrain_vegetation_mesh(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, std::uint64_t seed,
    TerrainVegetationMetrics* output_metrics) {
    TerrainVegetationMetrics local{};
    RoadRenderMesh mesh;
    double min_x = -700.0, max_x = 700.0, min_z = -700.0, max_z = 700.0;
    if (!roads.nodes().empty()) {
        min_x = min_z = std::numeric_limits<double>::max();
        max_x = max_z = std::numeric_limits<double>::lowest();
        for (const auto& node : roads.nodes()) {
            min_x = std::min(min_x, node.position.x); max_x = std::max(max_x, node.position.x);
            min_z = std::min(min_z, node.position.y); max_z = std::max(max_z, node.position.y);
        }
        min_x -= 380.0; max_x += 380.0; min_z -= 380.0; max_z += 380.0;
        const double center_x = (min_x + max_x) * 0.5;
        const double center_z = (min_z + max_z) * 0.5;
        min_x = std::max(min_x, center_x - 1200.0); max_x = std::min(max_x, center_x + 1200.0);
        min_z = std::max(min_z, center_z - 1200.0); max_z = std::min(max_z, center_z + 1200.0);
    }
    constexpr double cell = 34.0;
    for (std::int64_t iz = static_cast<std::int64_t>(std::floor(min_z / cell));
         iz <= static_cast<std::int64_t>(std::ceil(max_z / cell)); ++iz) {
        for (std::int64_t ix = static_cast<std::int64_t>(std::floor(min_x / cell));
             ix <= static_cast<std::int64_t>(std::ceil(max_x / cell)); ++ix) {
            const auto random = mix(seed ^ static_cast<std::uint64_t>(ix) * 0x9E3779B97F4A7C15ULL ^
                static_cast<std::uint64_t>(iz) * 0xD1B54A32D192ED03ULL);
            const double x = (static_cast<double>(ix) + 0.16 + unit(random >> 7U) * 0.68) * cell;
            const double z = (static_cast<double>(iz) + 0.16 + unit(random >> 19U) * 0.68) * cell;
            const auto gradient = terrain.sample_gradient(x, z);
            const double slope = gradient ? std::hypot(gradient.dx, gradient.dz) : 0.0;
            const double ground = terrain.sample_render_height(x, z);
            const auto authored = terrain.sample_authored_surface(x, z);
            if (unit(random) > authored_cluster_density(authored)) {
                ++local.biome_rejected; continue;
            }
            const bool water_margin = authored.available ?
                ground <= authored.water_surface + 1.1 &&
                    (authored.water || std::abs(authored.terrain_height - ground) < 4.0) :
                ground <= terrain.config().water_level + 1.1;
            if (slope > 0.75 || water_margin) {
                ++local.slope_rejected; continue;
            }
            if (close_to_road(roads, {x, z}, 18.0)) { ++local.road_rejected; continue; }
            ++local.clusters;
            const bool forest = authored.available &&
                (authored.land_cover == terrain::TerrainLandCover::Forest ||
                 authored.land_cover == terrain::TerrainLandCover::RiparianForest);
            if (forest) ++local.forest_clusters;
            else ++local.open_clusters;
            const std::size_t count = (forest ? 4U : 2U) +
                static_cast<std::size_t>(random % (forest ? 4U : 3U));
            for (std::size_t item = 0; item < count; ++item) {
                const auto item_random = mix(random ^ (item + 1U) * 0x94D049BB133111EBULL);
                const double px = x + (unit(item_random) - 0.5) * 17.0;
                const double pz = z + (unit(item_random >> 15U) - 0.5) * 17.0;
                const double py = terrain.sample_render_height(px, pz);
                const auto cover = authored.available ? authored.land_cover :
                    terrain::TerrainLandCover::SparseForest;
                tree(mesh, px, py, pz, 1.25 + unit(item_random >> 31U) * 1.25,
                    item_random, cover);
                ++local.trees;
            }
        }
    }
    if (output_metrics) *output_metrics = local;
    return mesh;
}

} // namespace metroplex::graphics
