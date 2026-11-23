#include "engine/graphics/metro_view.h"
#include "engine/graphics/terrain_triangle_order.h"
#include "engine/graphics/metro_structure_clusters.h"
#include "engine/graphics/terrain_rocks.h"
#include "engine/graphics/hachiyo_surface_mesh.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/graphics/rail_render.h"

#include "engine/terrain/hydrology.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <numbers>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex { namespace {
// The Natural recipe interpolates a coarse distance grid, so a vertex far
// from the shore can carry a small distance and a wide cell paints a broad
// false beach. Height over the water datum divided by the slope is the exact
// distance for a planar bank and varies linearly across a cell.
double natural_planar_bank(const terrain::TerrainHeightfield& heightfield,
    const terrain::TerrainAuthoredSurfaceSample& bank, double height, double sx, double sz) {
    if(!bank.available || heightfield.config().generator_version!=terrain::terrain_generator_natural_version ||
        std::abs(bank.river_bank_distance)>=160.0) return bank.river_bank_distance;
    const double estimate=(height-bank.water_surface)/std::max(0.02,std::hypot(sx,sz));
    return std::abs(estimate)<240.0 ? std::clamp(estimate,-160.0,160.0) : bank.river_bank_distance;
}
} }

namespace metroplex::graphics {
namespace {

// Lower only the overlapping physical backdrop. Sampling happens while the
// mesh is built, never in the frame renderer; keep water planes untouched.
float conservative_landscape_height(const terrain::TerrainHeightfield& field,
    double x, double z, double cell_size, transport::RoadWorldPosition focus, float height) {
    const double distance = std::hypot(x - focus.x, z - focus.y);
    const double weight = std::clamp((4000.0 - distance) / 2000.0, 0.0, 1.0);
    if (weight <= 0.0) return height;
    const auto center = field.sample_authored_surface(x, z);
    // Keep the entire detailed bank corridor physical, including the bed.
    // Beyond it, return smoothly to the usual hill correction over 40 m.
    double shore_weight = 1.0;
    if (center.available) {
        const double t = std::clamp((center.river_bank_distance - 48.0) / 40.0, 0.0, 1.0);
        shore_weight = t * t * (3.0 - 2.0 * t);
        if (center.water || shore_weight <= 0.0) return height;
    }
    const double water_level = center.available ? center.water_surface : field.config().water_level;
    if (static_cast<double>(height) <= water_level + 3.0) return height;
    float low = height, high = height;
    for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
        if (dx == 0 && dz == 0) continue;
        const auto sample = field.sample_landscape_surface(
            x + static_cast<double>(dx) * cell_size * 0.5,
            z + static_cast<double>(dz) * cell_size * 0.5);
        const double nearby_water = sample.authored.available ?
            sample.authored.water_surface : field.config().water_level;
        if (sample.authored.water || static_cast<double>(sample.height) <= nearby_water) return height;
        low = std::min(low, sample.height);
        high = std::max(high, sample.height);
    }
    // Estimate horizontal distance to the 3 m water-level buffer on legacy
    // surfaces, which do not provide a signed bank distance.
    const double slope = static_cast<double>(high - low) / std::max(cell_size, 0.01);
    if (slope > 1.0e-6) {
        const double t = std::clamp((static_cast<double>(height) - water_level - 3.0) /
            (40.0 * slope), 0.0, 1.0);
        shore_weight = std::min(shore_weight, t * t * (3.0 - 2.0 * t));
    }
    const double margin = std::min(0.6, 0.5 * static_cast<double>(high - low) + 0.01);
    return static_cast<float>(height + weight * shore_weight * (static_cast<double>(low) - margin - height));
}

std::uint64_t mix_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

bool major_road_profile(transport::RoadProfile profile) noexcept {
    return profile == transport::RoadProfile::Arterial || profile == transport::RoadProfile::HighCapacity ||
        profile == transport::RoadProfile::Collector;
}

bool point_in_bounds(double x, double z, const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(x) && std::isfinite(z) && metro_bounds_valid(bounds) &&
        x >= bounds.minimum_x && x <= bounds.maximum_x &&
        z >= bounds.minimum_y && z <= bounds.maximum_y;
}

bool clip_segment_to_bounds(double x0, double z0, double x1, double z1,
    const RoadRenderBounds& bounds, double& first_t, double& last_t) noexcept {
    first_t = 0.0;
    last_t = 1.0;
    if (!std::isfinite(x0) || !std::isfinite(z0) || !std::isfinite(x1) || !std::isfinite(z1) ||
        !metro_bounds_valid(bounds)) return false;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const auto clip = [&first_t, &last_t](double p, double q) noexcept {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) first_t = std::max(first_t, ratio);
        else last_t = std::min(last_t, ratio);
        return first_t <= last_t;
    };
    return clip(-dx, x0 - bounds.minimum_x) &&
        clip(dx, bounds.maximum_x - x0) &&
        clip(-dz, z0 - bounds.minimum_y) &&
        clip(dz, bounds.maximum_y - z0);
}

void append_ribbon(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double half_width, std::uint8_t traffic, double layer_offset) {
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 1.0e-6) || !(half_width > 0.0) || !std::isfinite(x0) || !std::isfinite(z0) ||
        !std::isfinite(x1) || !std::isfinite(z1)) return;
    const double nx = -dz / length * half_width;
    const double nz = dx / length * half_width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float y0f = static_cast<float>(y0 + layer_offset);
    const float y1f = static_cast<float>(y1 + layer_offset);
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), y0f, static_cast<float>(z0 - nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), y0f, static_cast<float>(z0 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), y1f, static_cast<float>(z1 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), y1f, static_cast<float>(z1 - nz)}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
}

struct OverviewWaterRibbonPoint {
    double x = 0.0;
    double z = 0.0;
    double y = 0.0;
    double width = 0.0;
};

std::size_t append_water_strip(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    std::span<const OverviewWaterRibbonPoint> points, const terrain::TerrainHeightfield& heightfield,
    double overview_offset, std::uint32_t cross_sections = 16U, bool tributary = false,
    std::span<const terrain::TerrainAuthoredRiverPoint> main_channel = {},
    bool match_near_bank = false, double focus_x = 0.0, double focus_z = 0.0,
    std::stop_token stop = {}) {
    const auto check_stop = [&] { if (stop.stop_requested()) throw MetroOverviewCancelled{}; };
    check_stop();
    if (points.size() < 2U) return 0U;
    for (std::size_t index = 0U; index < points.size(); ++index) {
        check_stop();
        const auto& point = points[index];
        const auto& previous = points[index == 0U ? index : index - 1U];
        const auto& next = points[index + 1U < points.size() ? index + 1U : index];
        if (!std::isfinite(point.x) || !std::isfinite(point.z) || !std::isfinite(point.y) ||
            !(point.width > 0.0) ||
            std::hypot(next.x - previous.x, next.z - previous.z) <= 1.0e-6) return 0U;
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    // Points arrive at the resident +0.02 m water level. Move this fallback to
    // the public overview offset so detailed water wins depth in overlap.
    const float layer = static_cast<float>(overview_offset - 0.02);
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::River, 0.0F, 0.5F);
    cross_sections=std::clamp(cross_sections,2U,16U);
    // Only the final few hundred metres of a tributary can overlap its main
    // channel. Keep this list local to the mouth rather than searching the
    // entire river for each water triangle.
    std::vector<std::size_t> mouth_segments;
    if (tributary && heightfield.config().generator_version >=
            terrain::terrain_generator_confluence_blueprint_version &&
        main_channel.size() >= 2U) {
        const auto& mouth = points.back();
        for (std::size_t i = 1U; i < main_channel.size(); ++i) {
            check_stop();
            const auto& a = main_channel[i - 1U];
            const auto& b = main_channel[i];
            const double dx = b.world_x - a.world_x;
            const double dz = b.world_z - a.world_z;
            const double length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-12) continue;
            const double t = std::clamp(((mouth.x - a.world_x) * dx +
                (mouth.z - a.world_z) * dz) / length_squared, 0.0, 1.0);
            if (std::hypot(mouth.x - std::lerp(a.world_x, b.world_x, t),
                mouth.z - std::lerp(a.world_z, b.world_z, t)) < 320.0)
                mouth_segments.push_back(i);
        }
    }
    const auto main_bank_distance = [&](double x, double z) {
        double closest = std::numeric_limits<double>::infinity();
        for (const auto i : mouth_segments) {
            check_stop();
            const auto& a = main_channel[i - 1U];
            const auto& b = main_channel[i];
            const double dx = b.world_x - a.world_x;
            const double dz = b.world_z - a.world_z;
            const double t = std::clamp(((x - a.world_x) * dx + (z - a.world_z) * dz) /
                (dx * dx + dz * dz), 0.0, 1.0);
            const double radius = std::lerp(a.width, b.width, t) * 0.5;
            closest = std::min(closest,
                std::hypot(x - std::lerp(a.world_x, b.world_x, t),
                    z - std::lerp(a.world_z, b.world_z, t)) - radius);
        }
        return closest;
    };
    for (std::size_t index = 0U; index < points.size(); ++index) {
        check_stop();
        const auto& point = points[index];
        const auto& previous = points[index == 0U ? index : index - 1U];
        const auto& next = points[index + 1U < points.size() ? index + 1U : index];
        const double tangent_x = next.x - previous.x;
        const double tangent_z = next.z - previous.z;
        const double length = std::hypot(tangent_x, tangent_z);
        const double normal_x = -tangent_z / length;
        const double normal_z = tangent_x / length;
        const double half_width = point.width * 0.5;
        const bool near_main = !mouth_segments.empty() &&
            std::hypot(point.x - points.back().x,
                point.z - points.back().z) < 256.0;
        // Resident water replaces the detailed one-metre shoreline at zoom
        // transitions. Match its actual height/water intersection near the
        // camera, including edited banks, instead of always ending at the
        // authored centreline width. Fade to the cheap ribbon farther away.
        double bank_extent[2]{half_width, half_width};
        const double focus_distance = std::hypot(point.x - focus_x,
            point.z - focus_z);
        if (match_near_bank && !tributary && focus_distance < 1800.0) {
            const double surface = point.y - 0.02;
            const double search_limit = half_width * 1.5 + 8.0;
            const auto bank_field = [&](double signed_lateral) {
                return static_cast<double>(heightfield.sample_render_height(
                    point.x + normal_x * signed_lateral,
                    point.z + normal_z * signed_lateral)) - surface;
            };
            if (bank_field(0.0) < 0.0) {
                const double blend = 1.0 - std::clamp(
                    (focus_distance - 1200.0) / 600.0, 0.0, 1.0);
                for (int side = 0; side < 2; ++side) {
                    check_stop();
                    const double sign = side == 0 ? -1.0 : 1.0;
                    if (bank_field(sign * search_limit) <= 0.0) continue;
                    double low = 0.0, high = search_limit;
                    for (int iteration = 0; iteration < 11; ++iteration) {
                        check_stop();
                        const double middle = (low + high) * 0.5;
                        if (bank_field(sign * middle) <= 0.0) low = middle;
                        else high = middle;
                    }
                    bank_extent[side] = std::lerp(half_width,
                        (low + high) * 0.5, blend);
                }
            }
        }
        for (std::uint32_t cross = 0U; cross <= cross_sections; ++cross) {
            check_stop();
            // Cosine spacing gives shallow shelves more samples than the deep centre.
            const double fraction = std::cos(std::numbers::pi * cross / cross_sections);
            const double lateral = fraction * bank_extent[fraction < 0.0 ? 0 : 1];
            const double x = point.x + normal_x * lateral;
            const double z = point.z + normal_z * lateral;
            // At a confluence, the tributary strip overlaps the main river.
            // Its centreline elevation is correct at the mouth, but its side
            // vertices can sit a metre above the main sheet. Use the same
            // authored water owner as the ground at each overlap vertex.
            const auto authored = heightfield.config().generator_version >=
                terrain::terrain_generator_confluence_blueprint_version ?
                heightfield.sample_authored_surface(x, z) :
                terrain::TerrainAuthoredSurfaceSample{};
            double surface = authored.available && authored.water &&
                std::isfinite(authored.water_surface) ? authored.water_surface + 0.02 : point.y;
            if (tributary && authored.water &&
                (authored.water_surface < point.y - 0.08 ||
                    (near_main && main_bank_distance(x, z) <= 0.5)))
                surface -= 0.06;
            const float y = static_cast<float>(surface) + layer;
            const auto depth = static_cast<float>(std::max(0.0,
                surface - heightfield.sample_render_height(x, z)));
            mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)},
                {0.0F, 1.0F, 0.0F}, depth});
            visual.push_back(water_visual);
        }
    }
    for (std::uint32_t index = 0U; index + 1U < points.size(); ++index) {
        check_stop();
        const bool near_mouth = !mouth_segments.empty() &&
            std::hypot(points[index].x - points.back().x,
                points[index].z - points.back().z) < 256.0;
        const auto append_triangle = [&](std::array<std::uint32_t, 3U> triangle) {
            if (!near_mouth) {
                mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
                return;
            }
            // The main channel owns the union at the confluence. Trim the
            // tributary where it enters the main water polygon, so two
            // independently graded transparent sheets cannot draw there.
            // The 0.5 m inset tolerates their different longitudinal lattices.
            struct ClipVertex { std::uint32_t index; double distance; };
            std::array<ClipVertex, 4U> input{};
            for (std::size_t i = 0U; i < triangle.size(); ++i) {
                check_stop();
                const auto& p = mesh.vertices[triangle[i]].position;
                input[i] = {triangle[i], main_bank_distance(p[0], p[2]) + 0.5};
            }
            std::array<ClipVertex, 4U> output{};
            std::size_t count = 0U;
            auto previous = input[2];
            for (std::size_t i = 0U; i < triangle.size(); ++i) {
                check_stop();
                const auto current = input[i];
                const bool previous_outside = previous.distance >= 0.0;
                const bool current_outside = current.distance >= 0.0;
                if (previous_outside != current_outside) {
                    const auto& a = mesh.vertices[previous.index];
                    const auto& b = mesh.vertices[current.index];
                    double low = 0.0, high = 1.0;
                    for (unsigned iteration = 0U; iteration < 7U; ++iteration) {
                        check_stop();
                        const double mid = (low + high) * 0.5;
                        const double x = std::lerp(a.position[0], b.position[0], mid);
                        const double z = std::lerp(a.position[2], b.position[2], mid);
                        const bool mid_outside = main_bank_distance(x, z) + 0.5 >= 0.0;
                        if (mid_outside == previous_outside) low = mid;
                        else high = mid;
                    }
                    const double t = (low + high) * 0.5;
                    TerrainRenderVertex cut{};
                    for (std::size_t axis = 0U; axis < 3U; ++axis)
                        cut.position[axis] = static_cast<float>(
                            std::lerp(static_cast<double>(a.position[axis]),
                                static_cast<double>(b.position[axis]), t));
                    cut.normal[1] = 1.0F;
                    cut.water_depth = static_cast<float>(
                        std::lerp(static_cast<double>(a.water_depth),
                            static_cast<double>(b.water_depth), t));
                    const auto cut_index = static_cast<std::uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back(cut);
                    visual.push_back(water_visual);
                    output[count++] = {cut_index, 0.0};
                }
                if (current_outside) output[count++] = current;
                previous = current;
            }
            for (std::size_t i = 2U; i < count; ++i)
                mesh.indices.insert(mesh.indices.end(),
                    {output[0].index, output[i - 1U].index, output[i].index});
        };
        for (std::uint32_t cross = 0U; cross < cross_sections; ++cross) {
            check_stop();
            const auto first = base + index * (cross_sections + 1U) + cross;
            const auto second = first + cross_sections + 1U;
            append_triangle({first, second, first + 1U});
            append_triangle({first + 1U, second, second + 1U});
        }
    }
    return points.size() - 1U;
}

std::size_t append_lake_disc(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    const terrain::TerrainAuthoredLake& lake, double draw_height,
    std::uint32_t segment_count, const terrain::TerrainHeightfield& heightfield,
    double overview_offset, std::uint32_t ring_count = 24U) {
    if (!std::isfinite(lake.world_x) || !std::isfinite(lake.world_z) ||
        !std::isfinite(lake.major_radius) || !std::isfinite(lake.minor_radius) ||
        !std::isfinite(lake.rotation) || !std::isfinite(draw_height) ||
        lake.major_radius <= 0.0 || lake.minor_radius <= 0.0 || segment_count < 12U) return 0U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    // draw_height includes the resident +0.02 m offset; lakes follow the same
    // below-detail contract as river ribbons.
    const float y = static_cast<float>(draw_height +
        overview_offset - 0.02);
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::Lake, 0.0F, 0.5F);
    mesh.vertices.push_back({{static_cast<float>(lake.world_x), y,
        static_cast<float>(lake.world_z)}, {0.0F, 1.0F, 0.0F},
        static_cast<float>(std::max(0.0, draw_height -
            heightfield.sample_render_height(lake.world_x, lake.world_z)))});
    visual.push_back(water_visual);
    const double cosine = std::cos(lake.rotation);
    const double sine = std::sin(lake.rotation);
    const auto rings=std::clamp(ring_count,2U,24U);
    for (std::uint32_t ring = 1U; ring <= rings; ++ring) {
      const double radius = std::sin(std::numbers::pi * 0.5 * ring / rings);
      for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const double angle = std::numbers::pi * 2.0 *
            static_cast<double>(segment) / static_cast<double>(segment_count);
        const double local_x = std::cos(angle) * lake.major_radius * radius;
        const double local_z = std::sin(angle) * lake.minor_radius * radius;
        const double x = lake.world_x + local_x * cosine - local_z * sine;
        const double z = lake.world_z + local_x * sine + local_z * cosine;
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)},
            {0.0F, 1.0F, 0.0F}, static_cast<float>(std::max(0.0,
                draw_height - heightfield.sample_render_height(x, z)))});
        visual.push_back(water_visual);
      }
      for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const auto first = base + 1U + (ring - 1U) * segment_count + segment;
        const auto second = base + 1U + (ring - 1U) * segment_count + (segment + 1U) % segment_count;
        // X/Z angles advance counter-clockwise when viewed from above. D3D's
        // terrain pass expects the opposite index order for an upward-facing
        // triangle; the previous order made the map-scale lake disappear
        // under back-face culling even though its metrics were non-zero.
        if (ring == 1U) mesh.indices.insert(mesh.indices.end(), {base, second, first});
        else {
            const auto inner_first = first - segment_count;
            const auto inner_second = second - segment_count;
            mesh.indices.insert(mesh.indices.end(), {inner_first, second, first,
                inner_first, inner_second, second});
        }
      }
    }
    return segment_count * (2U * rings - 1U);
}

void append_marker(RoadRenderMesh& mesh, double x, double z, double y, double half_size,
    std::uint8_t traffic, double layer_offset) {
    if (!std::isfinite(x) || !std::isfinite(z) || !(half_size > 0.0)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x - half_size);
    const float right = static_cast<float>(x + half_size);
    const float top = static_cast<float>(z - half_size);
    const float bottom = static_cast<float>(z + half_size);
    const float yf = static_cast<float>(y + layer_offset);
    mesh.vertices.push_back({{left, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, bottom}, {}});
    mesh.vertices.push_back({{left, yf, bottom}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
}

void append_structure_box(RoadRenderMesh& mesh, const MetroOverviewStructure& structure,
    double base_y, double minimum_footprint, std::uint8_t visual) {
    if (!std::isfinite(structure.center_x) || !std::isfinite(structure.center_z) ||
        !std::isfinite(structure.rotation) || !std::isfinite(base_y)) return;
    const double width = std::max(minimum_footprint, structure.width);
    const double depth = std::max(minimum_footprint, structure.depth);
    const double height = structure.height;
    if (!std::isfinite(width) || !std::isfinite(depth) || !std::isfinite(height) ||
        !(width > 0.0) || !(depth > 0.0) || !(height > 0.0)) return;
    const double c = std::cos(structure.rotation);
    const double s = std::sin(structure.rotation);
    const auto corner = [&](double local_x, double local_z, double y) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(
            structure.center_x + local_x * c - local_z * s);
        vertex.position[1] = static_cast<float>(y);
        vertex.position[2] = static_cast<float>(
            structure.center_z + local_x * s + local_z * c);
        vertex.asset_material = static_cast<std::uint32_t>(
            structure.visual_seed ^ (structure.visual_seed >> 32U));
        return vertex;
    };
    const double half_width = width * 0.5;
    const double half_depth = depth * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back(corner(-half_width, -half_depth, base_y));
    mesh.vertices.push_back(corner( half_width, -half_depth, base_y));
    mesh.vertices.push_back(corner( half_width,  half_depth, base_y));
    mesh.vertices.push_back(corner(-half_width,  half_depth, base_y));
    mesh.vertices.push_back(corner(-half_width, -half_depth, base_y + height));
    mesh.vertices.push_back(corner( half_width, -half_depth, base_y + height));
    mesh.vertices.push_back(corner( half_width,  half_depth, base_y + height));
    mesh.vertices.push_back(corner(-half_width,  half_depth, base_y + height));
    constexpr std::array<std::uint32_t, 36U> box_indices{
        0U, 2U, 1U, 0U, 3U, 2U,
        4U, 5U, 6U, 4U, 6U, 7U,
        0U, 1U, 5U, 0U, 5U, 4U,
        1U, 2U, 6U, 1U, 6U, 5U,
        2U, 3U, 7U, 2U, 7U, 6U,
        3U, 0U, 4U, 3U, 4U, 7U};
    for (const auto index : box_indices) mesh.indices.push_back(base + index);
    mesh.structural_values.insert(mesh.structural_values.end(), 8U, visual);
}

void append_horizon_curtain_segment(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    std::uint32_t first, std::uint32_t second, float normal_x, float normal_z, float depth) {
    const auto first_top = mesh.vertices[first];
    const auto second_top = mesh.vertices[second];
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{first_top.position[0], first_top.position[1], first_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{second_top.position[0], second_top.position[1], second_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{first_top.position[0], first_top.position[1] - depth, first_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{second_top.position[0], second_top.position[1] - depth, second_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    visual.insert(visual.end(), {visual[first], visual[second], visual[first], visual[second]});

    // Emit both windings. The camera is inside the overview rectangle, while
    // debug/map cameras may inspect it from outside; neither view may expose
    // the finite edge when back-face culling is enabled.
    mesh.indices.insert(mesh.indices.end(), {
        base, base + 2U, base + 1U, base + 1U, base + 2U, base + 3U,
        base + 1U, base + 2U, base, base + 3U, base + 2U, base + 1U});
}

double maximum_ground_footprint_span_per_world_height(double aspect) noexcept {
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    const double tan_half_fov = std::tan(road_camera_default_vertical_fov * 0.5);
    const double distance = 1.0 / (2.0 * tan_half_fov);
    const double sin_pitch = std::sin(road_camera_distant_maximum_pitch);
    const double cos_pitch = std::cos(road_camera_distant_maximum_pitch);
    std::array<transport::RoadWorldPosition, 4> corners{};
    std::size_t index = 0U;
    for (const double ny : {-1.0, 1.0}) {
        for (const double nx : {-1.0, 1.0}) {
            const double denominator = cos_pitch - sin_pitch * ny * tan_half_fov;
            if (!(denominator > 1.0e-9)) return std::numeric_limits<double>::infinity();
            const double ray_distance = cos_pitch * distance / denominator;
            corners[index++] = {
                ray_distance * nx * tan_half_fov * safe_aspect,
                -sin_pitch * distance + ray_distance * (sin_pitch + cos_pitch * ny * tan_half_fov)};
        }
    }
    double maximum_span = 0.0;
    for (const auto& first : corners) {
        for (const auto& second : corners) {
            maximum_span = std::max(maximum_span, std::hypot(first.x - second.x, first.y - second.y));
        }
    }
    return maximum_span;
}

} // namespace

double visible_world_width(double world_height, double aspect) noexcept {
    if (!std::isfinite(world_height) || world_height <= 0.0) return 0.0;
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    return world_height * safe_aspect;
}

double world_height_for_visible_width(double visible_width, double aspect) noexcept {
    if (!std::isfinite(visible_width) || visible_width <= 0.0) return 2.0;
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    return visible_width / safe_aspect;
}

double metro_maximum_world_height(double aspect) noexcept {
    const double requested_height = world_height_for_visible_width(metro_minimum_visible_width_m, aspect);
    const double footprint_span = maximum_ground_footprint_span_per_world_height(aspect);
    const double extent_margin = metro_overview_extent_m * metro_overview_extent_margin_ratio;
    const double center_snap = metro_overview_extent_m * metro_overview_center_snap_ratio;
    const double fixed_margin_limit = footprint_span > 0.0 && std::isfinite(footprint_span) ?
        (metro_overview_extent_m - extent_margin * 2.0 - center_snap) / footprint_span : 2.0;
    const double camera_margin_limit = footprint_span > 0.0 && std::isfinite(footprint_span) ?
        (metro_overview_extent_m - center_snap) /
            (footprint_span + metro_overview_camera_margin_ratio * 2.0) : 2.0;
    const double coverage_height = std::max(2.0,
        std::min(fixed_margin_limit, camera_margin_limit) * (1.0 - 1.0e-9));
    return std::max(2.0, std::min(requested_height, coverage_height));
}

double metro_national_maximum_world_height(double aspect) noexcept {
    const double requested_height = world_height_for_visible_width(3200000.0, aspect);
    const double footprint_span = maximum_ground_footprint_span_per_world_height(aspect);
    const double extent = metro_national_overview_extent_m;
    const double fixed_margin = extent * metro_overview_extent_margin_ratio;
    const double center_snap = extent * metro_overview_center_snap_ratio;
    const double fixed_limit = (extent - fixed_margin * 2.0 - center_snap) / footprint_span;
    const double camera_limit = (extent - center_snap) /
        (footprint_span + metro_overview_camera_margin_ratio * 2.0);
    return std::max(2.0, std::min(requested_height,
        std::min(fixed_limit, camera_limit) * (1.0 - 1.0e-9)));
}

MetroZoomBand metro_zoom_band(double world_height, double aspect) noexcept {
    const auto width = visible_world_width(world_height, aspect);
    if (!(width > 0.0)) return MetroZoomBand::Close;
    if (width >= 160000.0) return MetroZoomBand::National;
    if (width >= 50000.0) return MetroZoomBand::Metropolitan;
    if (width >= 15000.0) return MetroZoomBand::City;
    if (width >= 3000.0) return MetroZoomBand::District;
    if (width >= 500.0) return MetroZoomBand::Block;
    return MetroZoomBand::Close;
}

MetroZoomBand metro_zoom_band(
    double world_height,double aspect,MetroZoomBand previous) noexcept {
    const auto raw=metro_zoom_band(world_height,aspect);
    const auto raw_value=static_cast<int>(raw);
    const auto previous_value=static_cast<int>(previous);
    if(previous_value<static_cast<int>(MetroZoomBand::Close)||
        previous_value>static_cast<int>(MetroZoomBand::National)||
        std::abs(raw_value-previous_value)>1) return raw;
    if(raw==previous) return previous;
    constexpr std::array<double,5U> boundaries{500.0,3000.0,15000.0,50000.0,160000.0};
    constexpr double hysteresis=.08;
    const auto width=visible_world_width(world_height,aspect);
    if(raw_value>previous_value) {
        const auto boundary=boundaries[static_cast<std::size_t>(previous_value)];
        return width>=boundary*(1.0+hysteresis)?raw:previous;
    }
    const auto boundary=boundaries[static_cast<std::size_t>(raw_value)];
    return width<boundary*(1.0-hysteresis)?raw:previous;
}

void MetroOverviewSurfaceSampler::clear() noexcept {
    bounds_={1.0,1.0,-1.0,-1.0};columns_=rows_=0U;
    triangles_.clear();cells_.clear();
}

void MetroOverviewSurfaceSampler::activate(const MetroOverviewMesh& mesh) {
    clear();
    const auto vertex_count=std::min(mesh.core_vertex_count,mesh.terrain.vertices.size());
    const auto index_count=std::min(mesh.core_index_count,mesh.terrain.indices.size());
    if(vertex_count==0U||index_count<3U||!metro_bounds_valid(mesh.bounds)) return;
    bounds_=mesh.bounds;
    columns_=rows_=std::clamp(mesh.resolution,16U,128U);
    cells_.resize(static_cast<std::size_t>(columns_)*rows_);
    const double width=bounds_.maximum_x-bounds_.minimum_x;
    const double depth=bounds_.maximum_y-bounds_.minimum_y;
    const auto cell_x=[&](double x) { return std::min(columns_-1U,static_cast<std::uint32_t>(
        std::clamp((x-bounds_.minimum_x)/width,0.0,1.0)*columns_)); };
    const auto cell_z=[&](double z) { return std::min(rows_-1U,static_cast<std::uint32_t>(
        std::clamp((z-bounds_.minimum_y)/depth,0.0,1.0)*rows_)); };
    triangles_.reserve(index_count/3U);
    for(std::size_t offset=0U;offset+2U<index_count;offset+=3U) {
        const std::array<std::uint32_t,3U> indices{mesh.terrain.indices[offset],
            mesh.terrain.indices[offset+1U],mesh.terrain.indices[offset+2U]};
        if(indices[0]>=vertex_count||indices[1]>=vertex_count||indices[2]>=vertex_count) continue;
        Triangle triangle{};
        for(std::size_t corner=0U;corner<3U;++corner) {
            const auto& position=mesh.terrain.vertices[indices[corner]].position;
            triangle.x[corner]=position[0];triangle.y[corner]=position[1];triangle.z[corner]=position[2];
        }
        const double area=(triangle.x[1]-triangle.x[0])*(triangle.z[2]-triangle.z[0])-
            (triangle.z[1]-triangle.z[0])*(triangle.x[2]-triangle.x[0]);
        if(std::abs(area)<=1.0e-9) continue;
        {
            // Barycentric epsilon 1e-6 reaches at most ~1e-6 of the edge span
            // outside the triangle; one millimetre plus 1e-4 of the span is
            // far wider, so the box never rejects a point sample() accepts.
            const double lo_x=std::min({triangle.x[0],triangle.x[1],triangle.x[2]});
            const double hi_x=std::max({triangle.x[0],triangle.x[1],triangle.x[2]});
            const double lo_z=std::min({triangle.z[0],triangle.z[1],triangle.z[2]});
            const double hi_z=std::max({triangle.z[0],triangle.z[1],triangle.z[2]});
            const double margin=1.0e-3+1.0e-4*std::max(hi_x-lo_x,hi_z-lo_z);
            // Round outward when narrowing to float.
            const auto down=[](double v){return std::nextafter(static_cast<float>(v),-std::numeric_limits<float>::infinity());};
            const auto up=[](double v){return std::nextafter(static_cast<float>(v),std::numeric_limits<float>::infinity());};
            triangle.minimum_x=down(lo_x-margin);triangle.maximum_x=up(hi_x+margin);
            triangle.minimum_z=down(lo_z-margin);triangle.maximum_z=up(hi_z+margin);
        }
        const auto triangle_index=static_cast<std::uint32_t>(triangles_.size());
        triangles_.push_back(triangle);
        const auto min_x=cell_x(std::min({triangle.x[0],triangle.x[1],triangle.x[2]}));
        const auto max_x=cell_x(std::max({triangle.x[0],triangle.x[1],triangle.x[2]}));
        const auto min_z=cell_z(std::min({triangle.z[0],triangle.z[1],triangle.z[2]}));
        const auto max_z=cell_z(std::max({triangle.z[0],triangle.z[1],triangle.z[2]}));
        for(auto z=min_z;z<=max_z;++z) for(auto x=min_x;x<=max_x;++x)
            cells_[static_cast<std::size_t>(z)*columns_+x].push_back(triangle_index);
    }
}

double MetroOverviewSurfaceSampler::sample(double x,double z) const noexcept {
    const auto missing=std::numeric_limits<double>::quiet_NaN();
    if(!std::isfinite(x)||!std::isfinite(z)||columns_==0U||!point_in_bounds(x,z,bounds_)) return missing;
    const auto column=std::min(columns_-1U,static_cast<std::uint32_t>(
        (x-bounds_.minimum_x)/(bounds_.maximum_x-bounds_.minimum_x)*columns_));
    const auto row=std::min(rows_-1U,static_cast<std::uint32_t>(
        (z-bounds_.minimum_y)/(bounds_.maximum_y-bounds_.minimum_y)*rows_));
    for(const auto index:cells_[static_cast<std::size_t>(row)*columns_+column]) {
        const auto& t=triangles_[index];
        if(x<t.minimum_x||x>t.maximum_x||z<t.minimum_z||z>t.maximum_z) continue;
        const double denominator=(t.z[1]-t.z[2])*(t.x[0]-t.x[2])+
            (t.x[2]-t.x[1])*(t.z[0]-t.z[2]);
        if(std::abs(denominator)<=1.0e-12) continue;
        const double a=((t.z[1]-t.z[2])*(x-t.x[2])+(t.x[2]-t.x[1])*(z-t.z[2]))/denominator;
        const double b=((t.z[2]-t.z[0])*(x-t.x[2])+(t.x[0]-t.x[2])*(z-t.z[2]))/denominator;
        const double c=1.0-a-b;
        constexpr double epsilon=1.0e-6;
        if(a>=-epsilon&&b>=-epsilon&&c>=-epsilon)
            return a*t.y[0]+b*t.y[1]+c*t.y[2];
    }
    return missing;
}

std::size_t MetroOverviewSurfaceSampler::sample_many(
    std::span<const transport::RoadWorldPosition> positions,
    std::span<double> heights) const noexcept {
    const auto count=std::min({positions.size(),heights.size(),
        metro_overview_maximum_surface_samples_per_batch});
    for(std::size_t index=0U;index<count;++index)
        heights[index]=sample(positions[index].x,positions[index].y);
    return count;
}

const char* metro_zoom_band_name(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Block: return "BLOCK";
    case MetroZoomBand::District: return "DISTRICT";
    case MetroZoomBand::City: return "CITY";
    case MetroZoomBand::Metropolitan: return "METRO";
    case MetroZoomBand::National: return "NATIONAL";
    default: return "CLOSE";
    }
}

bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_detailed_water(MetroZoomBand band) noexcept {
    // Water pages are generated at the resident heightfield resolution. Once
    // the camera footprint grows past Close, those pages cover only the local
    // detail island while the overview supplies the rest of the river/coast.
    // Drawing both exposes the resident-page outline because their shoreline
    // tessellation densities differ. Detailed terrain still carries the same
    // water classification/material in the overlap bands.
    return band == MetroZoomBand::Close;
}

bool metro_draw_buildings(MetroZoomBand band, bool overview_covers_view) noexcept {
    return band <= MetroZoomBand::Block || !overview_covers_view;
}

bool metro_draw_vegetation(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::City;
}

bool metro_draw_local_roads(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_overview(MetroZoomBand band) noexcept {
    (void)band;
    return true;
}

bool metro_draw_overview_overlay(MetroZoomBand band) noexcept {
    // Ground coverage is permanent, but coarse symbolic buildings are not.
    // A horizon-expanded or retained Metro mesh may contain 70 m-wide boxes;
    // drawing those over a close camera creates giant blocks behind the city.
    return !metro_draw_buildings(band);
}

double metro_overview_extent(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Close: return 8192.0;
    case MetroZoomBand::Block: return 16384.0;
    case MetroZoomBand::District: return 32768.0;
    case MetroZoomBand::City: return 131072.0;
    case MetroZoomBand::Metropolitan: return metro_overview_extent_m;
    case MetroZoomBand::National: return metro_national_overview_extent_m;
    }
    return 8192.0;
}

transport::RoadWorldPosition metro_overview_center(double camera_x, double camera_z, MetroZoomBand band) noexcept {
    if (!std::isfinite(camera_x)) camera_x = 0.0;
    if (!std::isfinite(camera_z)) camera_z = 0.0;
    const double snap = metro_overview_extent(band) * 0.25;
    return {std::round(camera_x / snap) * snap, std::round(camera_z / snap) * snap};
}

MetroGroundFootprint metro_camera_ground_footprint(const RoadCamera& camera, std::uint32_t viewport_width,
    std::uint32_t viewport_height, double target_plane_y, bool include_landscape_horizon) noexcept {
    MetroGroundFootprint result;
    if (viewport_width == 0U || viewport_height == 0U || !std::isfinite(target_plane_y)) return result;
    const std::array<std::array<double, 2>, 4> viewport_corners{{
        {0.0, 0.0}, {static_cast<double>(viewport_width), 0.0},
        {static_cast<double>(viewport_width), static_cast<double>(viewport_height)},
        {0.0, static_cast<double>(viewport_height)}}};
    RoadRenderBounds bounds{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
        std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    // An infinite ray/plane intersection tends to infinity at the horizon,
    // then becomes invalid. It must never drive mesh generation or residency.
    // Clip to finite detail depth, or the landscape projection when requested. With the
    // orbit camera's zero roll, a clipped corner lies on its vertical far edge.
    std::array<std::array<double, 3>, 4> far_corners{};
    std::array<double, 4> far_ray_distances{};
    const bool perspective = camera.projection == CameraProjection::Perspective;
    if (perspective) {
        double center_origin[3]{}, forward[3]{};
        camera.screen_ray(viewport_width * 0.5, viewport_height * 0.5,
            viewport_width, viewport_height, center_origin, forward);
        const double far_depth = include_landscape_horizon ? camera.far_clip_distance() :
            camera.detail_far_clip_distance();
        for (std::size_t index = 0; index < viewport_corners.size(); ++index) {
            double origin[3]{}, direction[3]{};
            camera.screen_ray(viewport_corners[index][0], viewport_corners[index][1],
                viewport_width, viewport_height, origin, direction);
            const double forward_component = direction[0] * forward[0] +
                direction[1] * forward[1] + direction[2] * forward[2];
            if (!std::isfinite(forward_component) || forward_component <= 1.0e-9) return result;
            far_ray_distances[index] = far_depth / forward_component;
            for (std::size_t axis = 0; axis < 3U; ++axis)
                far_corners[index][axis] = origin[axis] + direction[axis] * far_ray_distances[index];
        }
    }
    for (std::size_t index = 0; index < viewport_corners.size(); ++index) {
        double origin[3]{};
        double direction[3]{};
        camera.screen_ray(viewport_corners[index][0], viewport_corners[index][1], viewport_width, viewport_height,
            origin, direction);
        if (!std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2]) ||
            !std::isfinite(direction[0]) || !std::isfinite(direction[1]) || !std::isfinite(direction[2])) return result;
        const double distance = std::abs(direction[1]) > 1.0e-9 ?
            (target_plane_y - origin[1]) / direction[1] : std::numeric_limits<double>::infinity();
        double world_x = 0.0, world_z = 0.0;
        if (perspective && (!std::isfinite(distance) || distance < 0.0 ||
                distance > far_ray_distances[index])) {
            const auto& first = far_corners[index];
            const auto& second = far_corners[3U - index];
            const double dy = second[1] - first[1];
            if (std::abs(dy) <= 1.0e-9) return result;
            const double t = (target_plane_y - first[1]) / dy;
            if (!std::isfinite(t) || t < 0.0 || t > 1.0) return result;
            world_x = first[0] + (second[0] - first[0]) * t;
            world_z = first[2] + (second[2] - first[2]) * t;
        } else {
            if (!std::isfinite(distance) || distance < 0.0) return result;
            world_x = origin[0] + direction[0] * distance;
            world_z = origin[2] + direction[2] * distance;
        }
        if (!std::isfinite(world_x) || !std::isfinite(world_z)) return result;
        result.corners[index] = {world_x, world_z};
        bounds.minimum_x = std::min(bounds.minimum_x, world_x);
        bounds.minimum_y = std::min(bounds.minimum_y, world_z);
        bounds.maximum_x = std::max(bounds.maximum_x, world_x);
        bounds.maximum_y = std::max(bounds.maximum_y, world_z);
    }
    result.bounds = bounds;
    result.valid = metro_bounds_valid(bounds);
    return result;
}

transport::RoadWorldPosition metro_overview_center_for_footprint(const MetroGroundFootprint& footprint,
    MetroZoomBand band, double margin_m) noexcept {
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds)) return metro_overview_center(0.0, 0.0, band);
    const auto required = metro_expand_bounds(footprint.bounds, margin_m);
    const double extent = metro_overview_extent(band);
    const double half_extent = extent * 0.5;
    // Perspective footprints are asymmetric and rotate in world XZ. A coarse
    // grid can have no legal snapped center near maximum zoom even when the
    // footprint itself fits. Thirty-second-extent cells preserve a stable
    // rebuild interval while guaranteeing a center inside the safety slack.
    const double snap = extent * metro_overview_center_snap_ratio;
    const auto snapped_axis = [half_extent, snap](double minimum, double maximum) noexcept {
        const double desired = (minimum + maximum) * 0.5;
        const double lowest_center = maximum - half_extent;
        const double highest_center = minimum + half_extent;
        if (lowest_center > highest_center) return std::round(desired / snap) * snap;
        const double first = std::ceil(lowest_center / snap) * snap;
        const double last = std::floor(highest_center / snap) * snap;
        // The footprint can fit even when the legal center interval contains no
        // snapped grid point near maximum zoom. Use the closest legal center
        // instead of returning a snapped point outside the coverage interval.
        if (first > last) return std::clamp(desired, lowest_center, highest_center);
        return std::clamp(std::round(desired / snap) * snap, first, last);
    };
    return {snapped_axis(required.minimum_x, required.maximum_x),
        snapped_axis(required.minimum_y, required.maximum_y)};
}

RoadRenderBounds metro_overview_bounds(transport::RoadWorldPosition center, MetroZoomBand band) noexcept {
    const double extent = metro_overview_extent(band);
    const double half_extent = extent * 0.5;
    return {center.x - half_extent, center.y - half_extent, center.x + half_extent, center.y + half_extent};
}

bool metro_bounds_valid(const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(bounds.minimum_x) && std::isfinite(bounds.maximum_x) &&
        std::isfinite(bounds.minimum_y) && std::isfinite(bounds.maximum_y) &&
        bounds.maximum_x >= bounds.minimum_x && bounds.maximum_y >= bounds.minimum_y;
}

RoadRenderBounds metro_expand_bounds(const RoadRenderBounds& bounds, double margin_m) noexcept {
    RoadRenderBounds result = bounds;
    if (!metro_bounds_valid(result)) return result;
    const double margin = std::isfinite(margin_m) && margin_m > 0.0 ? margin_m : 0.0;
    result.minimum_x -= margin;
    result.minimum_y -= margin;
    result.maximum_x += margin;
    result.maximum_y += margin;
    return result;
}

RoadRenderBounds metro_union_bounds(std::span<const RoadRenderBounds> bounds) noexcept {
    RoadRenderBounds result{1.0, 1.0, -1.0, -1.0};
    bool any = false;
    for (const auto& box : bounds) {
        if (!metro_bounds_valid(box)) continue;
        if (!any) {
            result = box;
            any = true;
            continue;
        }
        result.minimum_x = std::min(result.minimum_x, box.minimum_x);
        result.minimum_y = std::min(result.minimum_y, box.minimum_y);
        result.maximum_x = std::max(result.maximum_x, box.maximum_x);
        result.maximum_y = std::max(result.maximum_y, box.maximum_y);
    }
    return result;
}

bool metro_overview_covers_footprint(const RoadRenderBounds& overview_bounds,
    const MetroGroundFootprint& footprint, double margin_m) noexcept {
    if (!metro_bounds_valid(overview_bounds) || !footprint.valid || !metro_bounds_valid(footprint.bounds)) return false;
    const auto required = metro_expand_bounds(footprint.bounds, margin_m);
    if (!metro_bounds_valid(required)) return false;
    return required.minimum_x >= overview_bounds.minimum_x && required.minimum_y >= overview_bounds.minimum_y &&
        required.maximum_x <= overview_bounds.maximum_x && required.maximum_y <= overview_bounds.maximum_y;
}

MetroOverviewCoverage metro_overview_coverage(MetroZoomBand minimum_band,
    const MetroGroundFootprint& footprint, double camera_world_height,
    MetroZoomBand maximum_band) noexcept {
    MetroOverviewCoverage result{};
    result.band = minimum_band;
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds)) return result;

    const double safe_world_height = std::isfinite(camera_world_height) && camera_world_height > 0.0 ?
        camera_world_height : 0.0;
    const auto first_band = static_cast<unsigned>(minimum_band);
    const auto last_band = static_cast<unsigned>(std::max(minimum_band, maximum_band));
    for (auto candidate_index = first_band; candidate_index <= last_band; ++candidate_index) {
        const auto candidate = static_cast<MetroZoomBand>(candidate_index);
        const double margin = std::max(
            metro_overview_extent(candidate) * metro_overview_extent_margin_ratio,
            safe_world_height * metro_overview_camera_margin_ratio);
        const auto center = metro_overview_center_for_footprint(footprint, candidate, margin);
        result = {candidate, center, margin,
            metro_overview_covers_footprint(metro_overview_bounds(center, candidate), footprint, margin)};
        if (result.covers) return result;
    }
    return result;
}

MetroOverviewCoverage metro_landscape_coverage(const RoadCamera& camera,
    std::uint32_t width, std::uint32_t height, bool allow_national) noexcept {
    const auto footprint = metro_camera_ground_footprint(camera, width, height, camera.target_height, true);
    const double aspect = height > 0U ? static_cast<double>(width) / height : metro_design_aspect;
    const auto visual_band = metro_zoom_band(camera.world_height, aspect);
    // A stable geographic grid, not a different mountain mesh at each local
    // zoom band. Detailed terrain still owns the nearby pixels via stencil.
    const auto minimum_band = camera.projection == CameraProjection::Perspective ?
        std::max(visual_band, MetroZoomBand::City) : visual_band;
    auto coverage = metro_overview_coverage(minimum_band, footprint, camera.world_height,
        allow_national ? MetroZoomBand::National : MetroZoomBand::Metropolitan);
    const auto anchored_center = camera.projection == CameraProjection::Perspective ?
        transport::RoadWorldPosition{std::round(camera.center_x / 1024.0) * 1024.0,
            std::round(camera.center_y / 1024.0) * 1024.0} :
        metro_overview_center(camera.center_x, camera.center_y, coverage.band);
    if (metro_overview_covers_footprint(metro_overview_bounds(anchored_center, coverage.band),
            footprint, coverage.margin_m)) coverage.center = anchored_center;
    return coverage;
}

bool metro_surface_coverage_valid(const MetroSurfaceCoverageState& coverage) noexcept {
    return coverage.detailed_valid || coverage.overview_valid || coverage.fallback_valid;
}

MetroGroundRepresentation metro_active_ground_representation(const MetroSurfaceCoverageState& coverage) noexcept {
    if (coverage.detailed_valid) return MetroGroundRepresentation::Detailed;
    if (coverage.overview_valid) return MetroGroundRepresentation::Overview;
    if (coverage.fallback_valid) return MetroGroundRepresentation::Fallback;
    return MetroGroundRepresentation::None;
}

double metro_horizon_skirt_depth(double overview_extent) noexcept {
    if (!std::isfinite(overview_extent) || overview_extent <= 0.0) return metro_horizon_skirt_minimum_depth_m;
    return std::clamp(overview_extent * metro_horizon_skirt_depth_ratio,
        metro_horizon_skirt_minimum_depth_m, metro_horizon_skirt_maximum_depth_m);
}

std::uint8_t metro_overview_width_class(MetroZoomBand band) noexcept {
    if (band >= MetroZoomBand::Metropolitan) return 2U;
    if (band >= MetroZoomBand::City) return 1U;
    return 0U;
}

double adaptive_zoom_input_scale(double world_height) noexcept {
    const double safe = std::isfinite(world_height) && world_height > 1.0 ? world_height : 16.0;
    const double ratio = std::max(1.0, safe / 16.0);
    return std::clamp(1.6 * std::pow(ratio, 0.42), 1.6, 12.0);
}

double apply_adaptive_zoom(double world_height, double input, double zoom_multiplier) noexcept {
    const double safe_height = std::isfinite(world_height) && world_height > 0.0 ? world_height : 2.0;
    if (!std::isfinite(input) || input == 0.0) return safe_height;
    const double multiplier = std::isfinite(zoom_multiplier) && zoom_multiplier > 0.0 ? zoom_multiplier : 1.0;
    return safe_height * std::exp(-input * 0.08 * multiplier * adaptive_zoom_input_scale(safe_height));
}

void replace_mini_japan_overview_ground(MetroOverviewMesh& result,
    const terrain::TerrainHeightfield& heightfield, MetroZoomBand band) {
    // The 48 km archipelago occupies only a small fraction of the City/Metro
    // overview. A uniform 97x97 mesh makes its coastline one giant pixel and
    // reveals the adaptive fallback as a rectangular island. Keep DEM-scale
    // samples over Japan and span the remaining extent with flat ocean cells.
    const double step = band <= MetroZoomBand::Close ? 32.0 :
        band <= MetroZoomBand::District ? 64.0 : 128.0;
    const auto axis = [step](double minimum, double maximum) {
        std::vector<double> values{minimum};
        const double inner_min = std::max(minimum, -32'000.0);
        const double inner_max = std::min(maximum, 32'000.0);
        if (inner_min > minimum + 0.001) values.push_back(inner_min);
        if (inner_min < inner_max) {
            for (double value = std::ceil(inner_min / step) * step;
                 value < inner_max; value += step)
                if (value > values.back() + 0.001) values.push_back(value);
            if (inner_max > values.back() + 0.001) values.push_back(inner_max);
        }
        if (maximum > values.back() + 0.001) values.push_back(maximum);
        return values;
    };
    const auto xs = axis(result.bounds.minimum_x, result.bounds.maximum_x);
    const auto zs = axis(result.bounds.minimum_y, result.bounds.maximum_y);
    result.terrain.vertices.clear();
    result.terrain_visual.clear();
    result.terrain.indices.clear();
    result.terrain.vertices.reserve(xs.size() * zs.size());
    result.terrain_visual.reserve(xs.size() * zs.size());
    result.terrain.indices.reserve((xs.size() - 1U) * (zs.size() - 1U) * 6U);
    result.water_cells = 0U;
    for (const double z : zs) for (const double x : xs) {
        const auto surface = heightfield.sample_landscape_surface(x, z);
        const bool water = surface.authored.available && surface.authored.water;
        const auto y = water ? static_cast<float>(surface.authored.water_surface) :
            surface.height;
        const float dx = (heightfield.sample_render_height(x + 16.0, z) -
            heightfield.sample_render_height(x - 16.0, z)) / 32.0F;
        const float dz = (heightfield.sample_render_height(x, z + 16.0) -
            heightfield.sample_render_height(x, z - 16.0)) / 32.0F;
        const float inverse = 1.0F / std::sqrt(1.0F + dx * dx + dz * dz);
        result.terrain.vertices.push_back({
            {static_cast<float>(x), y - result.depth_separation, static_cast<float>(z)},
            {-dx * inverse, inverse, -dz * inverse}, -1.0F});
        result.terrain_visual.push_back(water ? terrain::pack_terrain_visual(
            true, terrain::WaterBodyType::Ocean, 0.0F, 0.5F) :
            terrain::pack_terrain_visual_land_cover(surface.authored.land_cover,
                heightfield.macro_curvature(x, z)));
        if (water) ++result.water_cells;
    }
    const auto width = static_cast<std::uint32_t>(xs.size());
    for (std::uint32_t z = 0U; z + 1U < zs.size(); ++z)
        for (std::uint32_t x = 0U; x + 1U < width; ++x) {
            const auto a = z * width + x;
            const auto b = a + 1U;
            const auto c = a + width;
            const auto d = c + 1U;
            result.terrain.indices.insert(result.terrain.indices.end(),
                {a, c, b, b, c, d});
        }
    result.core_vertex_count = result.terrain.vertices.size();
    result.core_index_count = result.terrain.indices.size();
    result.resolution = 128U;
    result.horizon_skirt_vertex_count = 0U;
    result.horizon_skirt_index_count = 0U;
}

MetroOverviewMesh build_metro_overview(
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads,
    const rail::RailNetwork* rails,
    MetroZoomBand band,
    const terrain::WaterGeographySnapshot* water,
    transport::RoadWorldPosition center,
    bool aggregate_overlay,
    std::span<const MetroOverviewStructure> structures,
    bool coarse_only,
    std::optional<transport::RoadWorldPosition> rock_focus, std::stop_token stop, bool shutdown_diagnostic) {
    const auto check_stop = [&] { if (stop.stop_requested()) throw MetroOverviewCancelled{}; };
    check_stop();
    const auto stage = [shutdown_diagnostic](const char* name) {
        if (shutdown_diagnostic) { std::fprintf(stderr, "Shutdown landscape overview: %s\n", name); std::fflush(stderr); }
    };
    stage("grid begin");
    MetroOverviewMesh result;
    // Near-city backdrop needs enough samples to preserve physical river
    // banks. The former 85-170 m cells could miss an entire 60 m channel.
    result.resolution = heightfield.config().fixture == terrain::TerrainFixture::JapanFull ?
        (band == MetroZoomBand::National ? 1281U : 257U) :
        terrain::terrain_generator_is_blueprint(heightfield.config().generator_version) ?
        (coarse_only ? 65U : band <= MetroZoomBand::Block ? 257U : 193U) : metro_overview_resolution;
    result.extent = metro_overview_extent(band);
    const auto cells = result.resolution - 1U;
    const double spacing = result.extent / static_cast<double>(cells);
    const double origin_x = center.x - result.extent * 0.5;
    const double origin_z = center.y - result.extent * 0.5;
    result.bounds = metro_overview_bounds(center, band);
    result.horizon_skirt_depth = metro_horizon_skirt_depth(result.extent);
    const auto core_vertices = static_cast<std::size_t>(result.resolution) * result.resolution;
    const auto core_indices = static_cast<std::size_t>(cells) * cells * 6U;
    const auto skirt_segments = static_cast<std::size_t>(cells) * 4U;
    result.terrain.vertices.reserve(core_vertices + skirt_segments * 4U);
    result.terrain_visual.reserve(core_vertices + skirt_segments * 4U);
    result.terrain.indices.reserve(core_indices + skirt_segments * 12U);

    std::vector<float> heights(static_cast<std::size_t>(result.resolution) * result.resolution);
    std::vector<terrain::TerrainAuthoredSurfaceSample> authored_samples(heights.size());
    const auto& config = heightfield.config();
    // Stencil now owns the overlap; a lowered near backdrop creates an actual
    // ledge (and an AO line) at every detailed tile boundary.
    const float depth_separation = (terrain::terrain_generator_is_blueprint(config.generator_version) ||
        terrain::terrain_generator_is_hachiyo(config.generator_version) ||
        terrain::terrain_fixture_is_japan(config.fixture) || config.fixture == terrain::TerrainFixture::Natural)
        ? 0.0F : metro_overview_depth_separation_m;
    result.depth_separation = depth_separation;
    const double water_level = config.water_level;
    // Ridged V18 ranges carry crests far finer than a 100-250 m backdrop cell;
    // point sampling them aliases into triangle sawtooth on every ridge. Those
    // mountain cells use a five-tap filtered height instead (plains, water and
    // authored banks keep the exact single sample).
    const bool filter_ridges = config.generator_version ==
        terrain::terrain_generator_dramatic_blueprint_version;
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        check_stop();
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            check_stop();
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const auto surface = heightfield.sample_landscape_surface(world_x, world_z);
            heights[index] = surface.height;
            authored_samples[index] = surface.authored;
            if (filter_ridges && (!surface.authored.available ||
                    surface.authored.landform == terrain::TerrainLandform::Mountain) &&
                surface.height > static_cast<float>(water_level) + 40.0F) {
                const double tap = spacing * 0.32;
                float sum = surface.height * 0.40F;
                for (const auto [dx, dz] : {std::pair{tap, tap}, std::pair{-tap, tap},
                        std::pair{tap, -tap}, std::pair{-tap, -tap}})
                    sum += heightfield.sample_landscape_surface(world_x + dx, world_z + dz).height * 0.15F;
                heights[index] = sum;
            }
        }
    }

    std::vector<std::uint32_t> accumulation(heights.size(), 1U);
    std::vector<int> downstream(heights.size(), -1);
    std::vector<std::uint32_t> flow_order;
    flow_order.reserve(heights.size());
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        check_stop();
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            check_stop();
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            flow_order.push_back(static_cast<std::uint32_t>(index));
            const auto& authored = authored_samples[index];
            if ((authored.available && authored.water) ||
                (!authored.available && terrain::terrain_has_standing_water(config.fixture) &&
                    heights[index] <= static_cast<float>(water_level))) continue;
            float best = heights[index];
            int best_index = -1;
            for (int dz = -1; dz <= 1; ++dz) {
                check_stop();
                for (int dx = -1; dx <= 1; ++dx) {
                    check_stop();
                    if (dx == 0 && dz == 0) continue;
                    const int nx = static_cast<int>(x) + dx;
                    const int nz = static_cast<int>(z) + dz;
                    if (nx < 0 || nz < 0 || nx >= static_cast<int>(result.resolution) ||
                        nz >= static_cast<int>(result.resolution)) continue;
                    const auto neighbor_index = static_cast<std::size_t>(nz) * result.resolution + static_cast<std::size_t>(nx);
                    const auto neighbor = heights[neighbor_index];
                    if (neighbor < best || (neighbor == best &&
                        (best_index < 0 || static_cast<int>(neighbor_index) < best_index))) {
                        best = neighbor;
                        best_index = static_cast<int>(neighbor_index);
                    }
                }
            }
            downstream[index] = best_index;
        }
    }
    check_stop();
    std::sort(flow_order.begin(), flow_order.end(), [&](std::uint32_t left, std::uint32_t right) {
        if (heights[left] != heights[right]) return heights[left] > heights[right];
        return left < right;
    });
    check_stop();
    for (const auto index : flow_order) {
        check_stop();
        if (downstream[index] >= 0) accumulation[static_cast<std::size_t>(downstream[index])] += accumulation[index];
    }

    const bool draw_aggregate_overlay = !coarse_only && aggregate_overlay && band >= MetroZoomBand::City;
    const bool draw_structure_overlay = !coarse_only && aggregate_overlay && band >= MetroZoomBand::District;
    // Water LOD must not change its predicate at the edge of the resident
    // hydrology snapshot. The snapshot includes ordinary RiverValley channels;
    // suppressing Overview accumulation in the near bands made the channel
    // abruptly narrow outside that rectangle. Use the detailed threshold while
    // detailed terrain overlaps and retain the major-channel threshold for the
    // low-draw City/Metropolitan representation.
    const auto stream_threshold = terrain::water_accumulation_threshold(
        config.fixture, terrain::HydrologyConfig{}, draw_aggregate_overlay);
    const double sample_spacing = std::max(1.0e-9, config.sample_spacing);
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        check_stop();
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            check_stop();
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto height = heights[index];
            const auto gx = static_cast<std::int64_t>(std::floor(world_x / sample_spacing));
            const auto& authored = authored_samples[index];
            auto classified = authored.available ? terrain::WaterClassification{} :
                terrain::classify_water_sample(config.fixture, config.water_level, height,
                    accumulation[index], stream_threshold, gx);
            if (authored.available && authored.water &&
                static_cast<double>(height) <= authored.water_surface + 0.25) {
                classified = {true,
                    authored.water_kind == terrain::TerrainWaterKind::Ocean ?
                        terrain::WaterBodyType::Ocean :
                    authored.water_kind == terrain::TerrainWaterKind::Lake ?
                        terrain::WaterBodyType::Lake : terrain::WaterBodyType::River,
                    static_cast<float>(authored.water_surface + 0.02)};
            }
            if (water != nullptr) {
                const auto sampled = water->sample(world_x, world_z, sample_spacing);
                if (sampled.status == terrain::WaterSampleStatus::Water) {
                    classified.water = true;
                    classified.type = sampled.type;
                    classified.surface_level = static_cast<float>(sampled.surface_level);
                } else if (sampled.status == terrain::WaterSampleStatus::Dry) {
                    // Inside the authoritative snapshot extent, Dry is as
                    // meaningful as Water. Honouring it in overlap bands keeps
                    // the Overview material beneath a detailed page identical
                    // at river/lake boundaries instead of exposing a dark page
                    // rectangle during LOD replacement.
                    classified = {};
                }
            }
            if (terrain::terrain_generator_is_blueprint(config.generator_version)) {
                // Physical ribbons/discs own V4 water at every distance. A wet
                // coarse vertex must not tint kilometre-wide ground triangles.
                classified = {};
            }
            // The shared classifier owns the RiverValley shoreline. Do not
            // override authoritative dry samples solely at overview distances.
            if (classified.water && !water_body_renderable(config.fixture, classified.type)) classified = {};
            // The overview always remains under detailed terrain as a continuous
            // backdrop. A small vertical separation avoids depth fighting while
            // preserving the same large-scale shape at every zoom band.
            // Water is a material classification on this coarse mesh; retaining
            // the underlying terrain height guarantees ground coverage beneath
            // every wet sample even before a detailed water page is GPU-ready.
            // V5 uses one material-classified water surface in both coarse
            // and adaptive terrain; its sea must not fall back to the -18m
            // bed outside the city. V6 retains separate ground/water meshes.
            const float physical_height = ((terrain::terrain_generator_is_hachiyo(config.generator_version) ||
                terrain::terrain_fixture_is_japan(config.fixture)) &&
                authored.water && height<=authored.water_surface+.25 ?
                static_cast<float>(authored.water_surface):height);
            const float draw_height = (classified.water || authored.water ? physical_height :
                conservative_landscape_height(heightfield, world_x, world_z, spacing,
                    rock_focus.value_or(center), physical_height)) - depth_separation;
            float nx = 0.0F;
            float ny = 1.0F;
            float nz = 0.0F;
            float curvature = 0.5F;
            if (x > 0U && z > 0U && x + 1U < result.resolution && z + 1U < result.resolution) {
                const float n = heights[static_cast<std::size_t>(z - 1U) * result.resolution + x];
                const float s = heights[static_cast<std::size_t>(z + 1U) * result.resolution + x];
                const float w = heights[static_cast<std::size_t>(z) * result.resolution + (x - 1U)];
                const float e = heights[static_cast<std::size_t>(z) * result.resolution + (x + 1U)];
                curvature = std::clamp((height - (n + s + w + e) * 0.25F) / 80.0F + 0.5F, 0.0F, 1.0F);
                const float dx = (e - w) / static_cast<float>(2.0 * spacing);
                const float dz = (s - n) / static_cast<float>(2.0 * spacing);
                const float inv = 1.0F / std::max(1.0e-5F, std::sqrt(dx * dx + 1.0F + dz * dz));
                nx = -dx * inv;
                ny = inv;
                nz = -dz * inv;
            }
            if (terrain::terrain_generator_is_blueprint(config.generator_version)) {
                // Lighting must not measure slopes over kilometres outside
                // the refined patch and 16 m inside it. Use the same physical
                // normal baseline as refined and resident V6 terrain.
                const float dx = (heightfield.sample_render_height(world_x+8.0,world_z)-
                    heightfield.sample_render_height(world_x-8.0,world_z))/16.0F;
                const float dz = (heightfield.sample_render_height(world_x,world_z+8.0)-
                    heightfield.sample_render_height(world_x,world_z-8.0))/16.0F;
                const float inv=1.0F/std::sqrt(1.0F+dx*dx+dz*dz);
                nx=-dx*inv; ny=inv; nz=-dz*inv;
            }
            result.terrain.vertices.push_back({
                {static_cast<float>(world_x), draw_height, static_cast<float>(world_z)},
                {nx, ny, nz}, -1.0F, terrain::terrain_generator_is_blueprint(config.generator_version) &&
                    authored.available && !authored.water ?
                    static_cast<float>(std::max(0.0, authored.river_bank_distance)) : -1.0F});
            std::uint8_t visual = terrain::pack_terrain_visual(false, terrain::WaterBodyType::Lake, 1.0F, curvature);
            if (classified.water) {
                visual = terrain::pack_terrain_visual(true, classified.type, 0.0F, curvature);
                ++result.water_cells;
            } else {
                if (authored.available && !authored.water) {
                    visual = terrain::pack_terrain_visual_land_cover(authored.land_cover, curvature);
                }
            }
            result.terrain_visual.push_back(visual);
        }
    }
    stage("grid end; refinement begin");
    // Retain coarse horizon cells away from authored geography. Hachiyo uses
    // one bounded adaptive surface for the city and its continuing waterways;
    // V6 retains its existing geographic-cell refinement.
    const bool blueprint_patch=!coarse_only && terrain::terrain_generator_is_blueprint(config.generator_version) &&
        band>=MetroZoomBand::District;
    // This finite authored region is also the physical depth surface beneath
    // roads outside resident pages. A Metropolitan 97x97 grid has 2.7 km cells:
    // interpolating its foothills across the zero-height city terrace buries
    // roads and pavement. Keep the bounded regional surface in the permanent
    // coarse fallback as well as the visual overview.
    const bool regional_patch=terrain::terrain_generator_is_hachiyo(config.generator_version);
    const auto snap_cell=[&](double v,double origin,bool upper) {
        const double cell=(v-origin)/spacing;
        return static_cast<std::uint32_t>(std::clamp(upper ? std::ceil(cell) : std::floor(cell),0.0,static_cast<double>(cells)));
    };
    // Refine the geographic water corridor itself, rather than lifting a blue
    // ribbon above an undersampled valley. A one-cell dry collar permits a
    // continuous transition to the horizon grid without moving the shoreline.
    std::vector<bool> geographic_cells(static_cast<std::size_t>(cells)*cells, false);
    if (terrain::terrain_generator_is_blueprint(config.generator_version)) {
        const auto mark=[&](double x,double z,double radius) {
            const auto x0=snap_cell(x-radius,origin_x,false),x1=snap_cell(x+radius,origin_x,true);
            const auto z0=snap_cell(z-radius,origin_z,false),z1=snap_cell(z+radius,origin_z,true);
            for (auto iz=z0;iz<z1;++iz) for(auto ix=x0;ix<x1;++ix) {
                check_stop();
                geographic_cells[static_cast<std::size_t>(iz)*cells+ix]=true;
            }
        };
        if (blueprint_patch) mark(center.x,center.y,4096.0);
        for(const auto& waterway:heightfield.authored_waterways()) {
            check_stop();
            for(std::size_t i=1;i<waterway.centerline.size();++i) {
                check_stop();
                const auto& a=waterway.centerline[i-1];const auto& b=waterway.centerline[i];
                const auto count=std::max(1U,static_cast<unsigned>(std::ceil(
                    std::hypot(b.world_x-a.world_x,b.world_z-a.world_z)/(spacing*.5))));
                for(unsigned j=0;j<=count;++j) {
                    check_stop();
                    const double t=static_cast<double>(j)/count;
                    mark(a.world_x+(b.world_x-a.world_x)*t,a.world_z+(b.world_z-a.world_z)*t,
                        std::max(a.width,b.width)*.5+(coarse_only?192.0:spacing));
                }
            }
        }
        for(const auto& lake:heightfield.authored_lakes())
            mark(lake.world_x,lake.world_z,std::max(lake.major_radius,lake.minor_radius)+
                (coarse_only?128.0:spacing));
    }
    // V7 drainage channels are tens of metres wide. Preserve their physical
    // silhouette in the overview instead of interpolating a whole mountain
    // from 256-2000 m grid corners. The authored landform selects a bounded
    // geographic patch; the same sampler and mixed-LOD edge contract used by
    // river patches below keeps neighboring cells watertight.
    std::vector<bool> mountain_cells(geographic_cells.size(), false);
    if (config.generator_version == terrain::terrain_generator_landform_blueprint_version ||
        terrain::terrain_generator_is_alpine_blueprint(config.generator_version)) {
        for (std::uint32_t iz=0;iz<cells;++iz) for (std::uint32_t ix=0;ix<cells;++ix) {
            check_stop();
            const auto corner=[&](std::uint32_t x,std::uint32_t z) {
                const auto& sample=authored_samples[static_cast<std::size_t>(z)*result.resolution+x];
                return sample.available &&
                    (sample.landform==terrain::TerrainLandform::Mountain ||
                     sample.landform==terrain::TerrainLandform::Ridge);
            };
            const bool mountain=corner(ix,iz) || corner(ix+1U,iz) ||
                corner(ix,iz+1U) || corner(ix+1U,iz+1U);
            if (mountain) {
                const auto index=static_cast<std::size_t>(iz)*cells+ix;
                mountain_cells[index]=true;
                geographic_cells[index]=true;
            }
        }
    }
    for (std::uint32_t z = 0; z + 1U < result.resolution; ++z) {
        check_stop();
        for (std::uint32_t x = 0; x + 1U < result.resolution; ++x) {
            check_stop();
            if (regional_patch) continue;
            if (geographic_cells[static_cast<std::size_t>(z)*cells+x]) continue;
            const auto a = z * result.resolution + x;
            const auto b = a + 1U;
            const auto c = a + result.resolution;
            const auto d = c + 1U;
            result.terrain.indices.insert(result.terrain.indices.end(), {a, c, b, b, c, d});
        }
    }
    std::vector<std::array<std::uint32_t,2U>> regional_horizon_edges;
    if (regional_patch) {
        // Keep the city, river and coast on one shared adaptive surface. A
        // rectangular fine patch merely moves the geographic cutoff outward.
        // Integer subdivisions keep all neighboring leaves on the same grid.
        // All V5 representations use the same world-anchored quadtree. Neither
        // the overview centre nor its extent can move the shoreline lattice.
        constexpr double root_extent=2048.0;
        const auto divisions=std::max(1U,static_cast<std::uint32_t>(std::ceil(root_extent/
            std::min(32.0,config.sample_spacing))));
        const double step=root_extent/divisions;
        const double grid_origin_x=std::floor(result.bounds.minimum_x/root_extent)*root_extent;
        const double grid_origin_z=std::floor(result.bounds.minimum_y/root_extent)*root_extent;
        const auto columns_count=static_cast<std::uint32_t>(std::ceil((result.bounds.maximum_x-grid_origin_x)/root_extent));
        const auto rows_count=static_cast<std::uint32_t>(std::ceil((result.bounds.maximum_y-grid_origin_z)/root_extent));
        const auto world_x=[&](double x) {return std::clamp(grid_origin_x+x*step,result.bounds.minimum_x,result.bounds.maximum_x);};
        const auto world_z=[&](double z) {return std::clamp(grid_origin_z+z*step,result.bounds.minimum_y,result.bounds.maximum_y);};
        const auto edited_pages=heightfield.edited_page_coords();
        const double page_extent=heightfield.page_extent();
        struct Leaf { std::uint32_t x,z,width,depth; };
        std::vector<Leaf> leaves;
        std::function<void(std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t)> subdivide;
        subdivide=[&](std::uint32_t x,std::uint32_t z,std::uint32_t width,std::uint32_t depth) {
            check_stop();
            const double wx=world_x(x),wz=world_z(z);
            const double w=world_x(x+width)-wx,d=world_z(z+depth)-wz;
            if(w<=0.0 || d<=0.0)return;
            const double cx=wx+w*.5,cz=wz+d*.5;
            const double distance=std::hypot(std::max({-512.0-(wx+w),
                wx-(terrain::hachiyo_width+512.0),0.0}),std::max({-512.0-(wz+d),
                wz-(terrain::hachiyo_depth+512.0),0.0}));
            // Increase spacing gradually outside the finite city instead of
            // switching its entire perimeter straight from 32 m to 2.7 km.
            double target=std::clamp(distance*.25,32.0,root_extent);
            // Hachiyo's outer alpine drainage has 29-105 m shoulders. A
            // distance-only 512-2048 m leaf erases those ridges at the skyline.
            // Bound this refinement to the western/northern mountain collar;
            // keep the same world-anchored tree in overview AND fallback, and
            // sample only physical heights. Fine wrinkles are shaded in the
            // terrain PS, so no global full-resolution horizon is necessary.
            const bool mountain_collar = (wx < 660.0 || wz < 350.0) && distance < 8192.0;
            if (mountain_collar)
                target = std::min(target, distance < 4096.0 ? 64.0 : 128.0);
            // Conservative derivative bounds cover each whole rectangle,
            // including curves passing between its sample points.
            if (std::abs(cx-terrain::hachiyo_river_x(cz))<=w*.5+d*.5*.48+112.0)
                target=std::min(target,32.0);
            if (std::abs(cx-terrain::hachiyo_coast_x(cz))<=w*.5+d*.5*.45+160.0)
                target=std::min(target,32.0);
            if(!edited_pages.empty()) {
                const auto first_z=static_cast<std::int32_t>(std::floor(wz/page_extent));
                const auto last_z=static_cast<std::int32_t>(std::floor((wz+d)/page_extent));
                auto it=std::lower_bound(edited_pages.begin(),edited_pages.end(),first_z,
                    [](auto coord,auto value){return coord.z<value;});
                for(;it!=edited_pages.end() && it->z<=last_z;++it) {
                    check_stop();
                    const double px=it->x*page_extent;
                    if(px<=wx+w && px+page_extent>=wx) {target=step;break;}
                }
            }
            bool sufficiently_flat=true;
            if(std::max(w,d)<=target && std::max(w,d)>32.0) {
                // A geographic error budget (not camera distance) also keeps
                // nearby foothills from replacing 32m slopes with 2km wedges.
                const double tolerance=.35+distance*.002;
                const double nw=heightfield.sample_render_height(wx,wz);
                const double ne=heightfield.sample_render_height(wx+w,wz);
                const double sw=heightfield.sample_render_height(wx,wz+d);
                const double se=heightfield.sample_render_height(wx+w,wz+d);
                const auto close=[&](double x,double z,double approximate) {
                    return std::abs(heightfield.sample_render_height(x,z)-approximate)<=tolerance;
                };
                sufficiently_flat=close(cx,cz,(nw+ne+sw+se)*.25) && close(cx,wz,(nw+ne)*.5) &&
                    close(cx,wz+d,(sw+se)*.5) && close(wx,cz,(nw+sw)*.5) && close(wx+w,cz,(ne+se)*.5);
            }
            if ((std::max(w,d)<=target && sufficiently_flat) || (width==1U && depth==1U)) {
                leaves.push_back({x,z,width,depth});return;
            }
            const auto left=width/2U,top=depth/2U;
            if (left==0U) {
                subdivide(x,z,width,top);subdivide(x,z+top,width,depth-top);
            } else if (top==0U) {
                subdivide(x,z,left,depth);subdivide(x+left,z,width-left,depth);
            } else {
                subdivide(x,z,left,top);subdivide(x+left,z,width-left,top);
                subdivide(x,z+top,left,depth-top);subdivide(x+left,z+top,width-left,depth-top);
            }
        };
        for (std::uint32_t z=0U;z<rows_count;++z) for (std::uint32_t x=0U;x<columns_count;++x)
            subdivide(x*divisions,z*divisions,divisions,divisions);

        // Every coarse perimeter contains the exact corner knots of its fine
        // neighbors. Triangulating that polygon gives matching edges without
        // lowering fine terrain onto an unrelated coarse edge or opening a T
        // junction. Shared vertices also give both sides identical normals.
        std::unordered_map<std::uint32_t,std::vector<std::uint32_t>> rows,columns;
        for (const auto& leaf:leaves) {
            check_stop();
            for (const auto z:{leaf.z,leaf.z+leaf.depth}) {
                check_stop();
                rows[z].push_back(leaf.x);rows[z].push_back(leaf.x+leaf.width);
            }
            for (const auto x:{leaf.x,leaf.x+leaf.width}) {
                check_stop();
                columns[x].push_back(leaf.z);columns[x].push_back(leaf.z+leaf.depth);
            }
        }
        const auto sort_knots=[&](auto& lines) {
            for (auto& [coordinate,knots]:lines) {
                check_stop();
                (void)coordinate;
                std::sort(knots.begin(),knots.end());
                check_stop();
                knots.erase(std::unique(knots.begin(),knots.end()),knots.end());
            }
        };
        sort_knots(rows);sort_knots(columns);
        std::unordered_map<std::uint64_t,std::uint32_t> vertex_indices;
        vertex_indices.reserve(leaves.size()*2U);
        constexpr double regional_water_level=HachiyoSurfaceMesh::water_level;
        HachiyoSurfaceMesh shoreline(result.terrain,result.terrain_visual,heightfield, check_stop);
        const auto vertex=[&](std::uint32_t doubled_x,std::uint32_t doubled_z) {
            const auto key=(static_cast<std::uint64_t>(doubled_x)<<32U)|doubled_z;
            if (const auto found=vertex_indices.find(key);found!=vertex_indices.end()) return found->second;
            const double wx=world_x(doubled_x*.5),wz=world_z(doubled_z*.5);
            const auto surface=heightfield.sample_landscape_surface(wx,wz);
            const bool wet=surface.height<=regional_water_level &&
                (!heightfield.has_edited_surface(wx,wz) || surface.authored.water);
            const double h=wet?regional_water_level:conservative_landscape_height(
                heightfield,wx,wz,step,rock_focus.value_or(center),surface.height);
            const double dx=wet?0.0:(heightfield.sample_render_height(wx+8.0,wz)-
                heightfield.sample_render_height(wx-8.0,wz))/16.0;
            const double dz=wet?0.0:(heightfield.sample_render_height(wx,wz+8.0)-
                heightfield.sample_render_height(wx,wz-8.0))/16.0;
            const double inv=1.0/std::sqrt(1.0+dx*dx+dz*dz);
            const auto index=static_cast<std::uint32_t>(result.terrain.vertices.size());
            result.terrain.vertices.push_back({{static_cast<float>(wx),static_cast<float>(h-depth_separation),
                static_cast<float>(wz)},{static_cast<float>(-dx*inv),static_cast<float>(inv),
                static_cast<float>(-dz*inv)}});
            result.terrain_visual.push_back(wet?terrain::pack_terrain_visual(true,terrain::WaterBodyType::River,0.0F,.5F):
                terrain::pack_terrain_visual_land_cover(surface.authored.land_cover,.5F));
            shoreline.set_height(index,surface.height);
            vertex_indices.emplace(key,index);
            return index;
        };
        std::vector<std::uint32_t> perimeter;
        perimeter.reserve(32U);
        for (const auto& leaf:leaves) {
            check_stop();
            perimeter.clear();
            const auto append_edge=[&](const auto& knots,std::uint32_t begin,std::uint32_t end,
                std::uint32_t fixed,bool vertical,bool reverse) {
                const auto first=std::lower_bound(knots.begin(),knots.end(),begin);
                const auto last=std::upper_bound(first,knots.end(),end);
                const auto append=[&](auto coordinate) {
                    perimeter.push_back(vertical?vertex(fixed*2U,coordinate*2U):vertex(coordinate*2U,fixed*2U));
                };
                if (!reverse) {
                    for (auto it=first;it!=last && *it<end;++it) {
                        check_stop();
                        append(*it);
                    }
                } else {
                    for (auto it=last;it!=first;) {
                        check_stop();
                        --it;
                        if (*it>begin) append(*it);
                    }
                }
            };
            append_edge(columns.at(leaf.x),leaf.z,leaf.z+leaf.depth,leaf.x,true,false);
            append_edge(rows.at(leaf.z+leaf.depth),leaf.x,leaf.x+leaf.width,leaf.z+leaf.depth,false,false);
            append_edge(columns.at(leaf.x+leaf.width),leaf.z,leaf.z+leaf.depth,leaf.x+leaf.width,true,true);
            append_edge(rows.at(leaf.z),leaf.x,leaf.x+leaf.width,leaf.z,false,true);
            if (world_x(leaf.x)==result.bounds.minimum_x || world_z(leaf.z)==result.bounds.minimum_y ||
                world_x(leaf.x+leaf.width)==result.bounds.maximum_x || world_z(leaf.z+leaf.depth)==result.bounds.maximum_y) {
                for (std::size_t i=0U;i<perimeter.size();++i) {
                    check_stop();
                    const auto a=perimeter[i],b=perimeter[(i+1U)%perimeter.size()];
                    const auto& p=result.terrain.vertices[a].position;
                    const auto& q=result.terrain.vertices[b].position;
                    if(p[0]==q[0] && p[2]==q[2])continue;
                    const bool boundary=(p[0]==q[0] && (p[0]==static_cast<float>(result.bounds.minimum_x) ||
                        p[0]==static_cast<float>(result.bounds.maximum_x))) ||
                        (p[2]==q[2] && (p[2]==static_cast<float>(result.bounds.minimum_y) ||
                        p[2]==static_cast<float>(result.bounds.maximum_y)));
                    if (boundary) {
                        const bool aw=shoreline.wet(a),bw=shoreline.wet(b);
                        if(aw==bw)regional_horizon_edges.push_back({a,b});
                        else {
                            const auto split=shoreline.intersection(a,b);
                            regional_horizon_edges.push_back({a,split[aw?1U:0U]});
                            regional_horizon_edges.push_back({split[bw?1U:0U],b});
                        }
                    }
                }
            }
            if (perimeter.size()==4U) {
                shoreline.append_triangle({perimeter[0],perimeter[1],perimeter[3]});
                shoreline.append_triangle({perimeter[3],perimeter[1],perimeter[2]});
            } else {
                const auto center_vertex=vertex(leaf.x*2U+leaf.width,leaf.z*2U+leaf.depth);
                for (std::size_t i=0U;i<perimeter.size();++i)
                    shoreline.append_triangle({center_vertex,perimeter[i],perimeter[(i+1U)%perimeter.size()]});
            }
        }
    }
    const auto refined=[&](int x,int z) {
        return x>=0 && z>=0 && x<static_cast<int>(cells) && z<static_cast<int>(cells) &&
            geographic_cells[static_cast<std::size_t>(z)*cells+x];
    };
    const auto landscape_visual = [&](const terrain::TerrainOverviewSurfaceSample& surface) {
        const auto& bank = surface.authored;
        if (terrain::terrain_generator_is_blueprint(config.generator_version) &&
            bank.available && !bank.water && bank.landform == terrain::TerrainLandform::Floodplain &&
            bank.river_bank_distance >= 0.0 && bank.river_bank_distance < 36.0)
            return terrain::pack_terrain_visual(true, terrain::WaterBodyType::River,
                static_cast<float>(0.30 + 0.70 * bank.river_bank_distance / 36.0), .5F);
        return terrain::pack_terrain_visual_land_cover(bank.land_cover, .5F);
    };
    // Refinement is deliberately bounded.  The former global 32 m grid plus
    // 3 m stream patches could turn a City overview into millions of vertices.
    // Power-of-two levels are nested, deterministic, and cheap far from the
    // current focus; canonical water ribbons below retain the exact waterline.
    std::vector<unsigned> cell_divisions(static_cast<std::size_t>(cells) * cells, 0U);
    for (unsigned cz=0;cz<cells;++cz) for (unsigned cx=0;cx<cells;++cx) {
        check_stop();
        if (!refined(cx,cz)) continue;
        const double wx=origin_x+(cx+.5)*spacing,wz=origin_z+(cz+.5)*spacing;
        const double focus_distance=std::hypot(wx-center.x,wz-center.y);
        // A retained overview must never be less faithful than the permanent
        // base it covers. In particular a one-kilometre dry triangle cannot
        // replace a 128 m carved river valley merely because its focus moved.
        const auto geographic_floor = std::max(1U, static_cast<unsigned>(std::ceil(spacing / 128.0)));
        const auto cell_index=static_cast<std::size_t>(cz)*cells+cx;
        const bool mountain_detail=mountain_cells[cell_index];
        const unsigned mountain_divisions=mountain_detail ?
            std::max(1U,static_cast<unsigned>(std::ceil(spacing/
                (terrain::terrain_generator_is_alpine_blueprint(config.generator_version) ?
                    (focus_distance<=4096.0?32.0:64.0) : (coarse_only ? 128.0 : 64.0))))) : 1U;
        cell_divisions[cell_index]=coarse_only ?
            std::max(mountain_divisions,std::max(1U,static_cast<unsigned>(std::ceil(spacing/
                (focus_distance<=4096.0?64.0:128.0))))) :
            std::max(mountain_divisions,std::max(geographic_floor,
                focus_distance<=1536.0 ? 64U : 8U));
    }
    const bool alpine_mesh=terrain::terrain_generator_is_alpine_blueprint(config.generator_version);
    const std::size_t maximum_mid_refined_core_vertices=alpine_mesh?220'000U:60'000U;
    const std::size_t maximum_near_refined_core_vertices=alpine_mesh?320'000U:140'000U;
    for(unsigned cz=0;cz<cells;++cz) for(unsigned cx=0;cx<cells;++cx) {
        check_stop();
        if(!refined(cx,cz)) continue;
        const auto divisions=cell_divisions[static_cast<std::size_t>(cz)*cells+cx];
        const auto first=static_cast<std::uint32_t>(result.terrain.vertices.size());
        const auto neighbor_level=[&](int nx,int nz) {
            return nx>=0 && nz>=0 && nx<static_cast<int>(cells) && nz<static_cast<int>(cells) ?
                cell_divisions[static_cast<std::size_t>(nz)*cells+static_cast<std::size_t>(nx)] : 0U;
        };
        const auto shared_edge_height=[&](double fixed,double begin,double length,
            double t,unsigned other_level,bool vertical) {
            const auto shared=std::max(1U,std::min(divisions,other_level));
            const double scaled=std::clamp(t,0.0,1.0)*shared;
            const auto lo=std::min(shared-1U,static_cast<unsigned>(std::floor(scaled)));
            const auto hi=lo+1U;
            const double local=scaled-lo;
            const double p0=begin+length*static_cast<double>(lo)/shared;
            const double p1=begin+length*static_cast<double>(hi)/shared;
            const auto edge_height=[&](double point) {
                const double px=vertical?fixed:point, pz=vertical?point:fixed;
                const auto sample=heightfield.sample_landscape_surface(px,pz);
                return conservative_landscape_height(heightfield,px,pz,length/shared,
                    rock_focus.value_or(center),sample.height);
            };
            const double h0=edge_height(p0);
            const double h1=edge_height(p1);
            return h0+(h1-h0)*local;
        };
        for(unsigned z=0;z<=divisions;++z) for(unsigned x=0;x<=divisions;++x) {
            check_stop();
            const double tx=static_cast<double>(x)/divisions,tz=static_cast<double>(z)/divisions;
            const double wx=origin_x+(cx+tx)*spacing,wz=origin_z+(cz+tz)*spacing;
            const auto surface=heightfield.sample_landscape_surface(wx,wz);
            // Ground stays ground; the canonical ribbons/discs below own water.
            double h=conservative_landscape_height(heightfield,wx,wz,spacing/divisions,
                rock_focus.value_or(center),surface.height);
            // Both sides evaluate a mixed-LOD edge from the same coarser set
            // of actual landscape knots. Dense intermediate vertices are
            // therefore collinear with the neighbor's real edge, not with the
            // unrelated 97x97 parent grid.
            if(x==0U && neighbor_level(static_cast<int>(cx)-1,cz)!=divisions)
                h=shared_edge_height(wx,origin_z+cz*spacing,spacing,tz,
                    neighbor_level(static_cast<int>(cx)-1,cz),true);
            if(x==divisions && neighbor_level(cx+1,cz)!=divisions)
                h=shared_edge_height(wx,origin_z+cz*spacing,spacing,tz,
                    neighbor_level(cx+1,cz),true);
            if(z==0U && neighbor_level(cx,static_cast<int>(cz)-1)!=divisions)
                h=shared_edge_height(wz,origin_x+cx*spacing,spacing,tx,
                    neighbor_level(cx,static_cast<int>(cz)-1),false);
            if(z==divisions && neighbor_level(cx,cz+1)!=divisions)
                h=shared_edge_height(wz,origin_x+cx*spacing,spacing,tx,
                    neighbor_level(cx,cz+1),false);
            const double dx=
                (heightfield.sample_render_height(wx+8,wz)-heightfield.sample_render_height(wx-8,wz))/16;
            const double dz=
                (heightfield.sample_render_height(wx,wz+8)-heightfield.sample_render_height(wx,wz-8))/16;
            const double length=std::sqrt(1+dx*dx+dz*dz);
            result.terrain.vertices.push_back({{static_cast<float>(wx),static_cast<float>(h-depth_separation),static_cast<float>(wz)},
                {static_cast<float>(-dx/length),static_cast<float>(1/length),static_cast<float>(-dz/length)},
                -1.0F, surface.authored.available && !surface.authored.water ?
                    static_cast<float>(std::max(0.0, surface.authored.river_bank_distance)) : -1.0F});
            result.terrain_visual.push_back(landscape_visual(surface));
        }
        for(unsigned z=0;z<divisions;++z) for(unsigned x=0;x<divisions;++x) {
            check_stop();
            const auto a=first+z*(divisions+1)+x,b=a+1,c=a+divisions+1,d=c+1;
            const double tile=spacing/divisions;
            const double wx=origin_x+(cx+(x+.5)/divisions)*spacing;
            const double wz=origin_z+(cz+(z+.5)/divisions)*spacing;
            const double focus_distance=std::hypot(wx-center.x,wz-center.y);
            const auto middle=heightfield.sample_landscape_surface(wx,wz);
            const bool near_shore=!coarse_only && middle.authored.available &&
                std::abs(middle.authored.river_bank_distance)<=48.0+tile*.72;
            const double target=focus_distance<=1600.0 ? 3.0 :
                focus_distance<=8192.0 ? 8.0 : tile;
            const auto n=std::max(1U,static_cast<unsigned>(std::ceil(tile/target)));
            const std::size_t patch_vertices=static_cast<std::size_t>(n+1U)*(n+1U);
            const auto refinement_limit=focus_distance<=1600.0 ?
                maximum_near_refined_core_vertices:maximum_mid_refined_core_vertices;
            if(near_shore && n>1U && result.terrain.vertices.size()+patch_vertices<=
                refinement_limit) {
                const auto patch=static_cast<std::uint32_t>(result.terrain.vertices.size());
                const auto va=result.terrain.vertices[a],vb=result.terrain.vertices[b];
                const auto vc=result.terrain.vertices[c],vd=result.terrain.vertices[d];
                for(unsigned iz=0;iz<=n;++iz) for(unsigned ix=0;ix<=n;++ix) {
                    check_stop();
                    const double tx=static_cast<double>(ix)/n,tz=static_cast<double>(iz)/n;
                    const double sx=origin_x+(cx+(x+tx)/divisions)*spacing;
                    const double sz=origin_z+(cz+(z+tz)/divisions)*spacing;
                    const auto surface=heightfield.sample_landscape_surface(sx,sz);
                    double h=conservative_landscape_height(heightfield,sx,sz,tile/n,
                        rock_focus.value_or(center),surface.height)-depth_separation;
                    // The patch boundary is the exact parent edge, so adjacent
                    // ordinary tiles cannot expose a crack. Shore detail is
                    // needed in the interior where the canonical water lies.
                    if(ix==0U) h=va.position[1]+(vc.position[1]-va.position[1])*tz;
                    if(ix==n) h=vb.position[1]+(vd.position[1]-vb.position[1])*tz;
                    if(iz==0U) h=va.position[1]+(vb.position[1]-va.position[1])*tx;
                    if(iz==n) h=vc.position[1]+(vd.position[1]-vc.position[1])*tx;
                    std::array<float,3> normal{};
                    for(std::size_t axis=0;axis<3;++axis)
                        normal[axis]=static_cast<float>((1-tz)*((1-tx)*va.normal[axis]+tx*vb.normal[axis])+
                            tz*((1-tx)*vc.normal[axis]+tx*vd.normal[axis]));
                    result.terrain.vertices.push_back({{static_cast<float>(sx),static_cast<float>(h),
                        static_cast<float>(sz)},{normal[0],normal[1],normal[2]},-1.0F,
                        surface.authored.available&&!surface.authored.water ?
                            static_cast<float>(std::max(0.0,surface.authored.river_bank_distance)):-1.0F});
                    result.terrain_visual.push_back(landscape_visual(surface));
                }
                for(unsigned iz=0;iz<n;++iz) for(unsigned ix=0;ix<n;++ix) {
                    check_stop();
                    const auto p=patch+iz*(n+1)+ix,q=p+1,r=p+n+1,s=r+1;
                    result.terrain.indices.insert(result.terrain.indices.end(),{p,r,q,q,r,s});
                }
                continue;
            }
            result.terrain.indices.insert(result.terrain.indices.end(),{a,c,b,b,c,d});
        }
    }
    stage("refinement end; triangle sort begin");
    check_stop();
    sort_triangles_spatially(result.terrain.vertices,result.terrain.indices);
    check_stop();
    stage("triangle sort end; water begin");
    result.core_vertex_count = result.terrain.vertices.size();
    result.core_index_count = result.terrain.indices.size();
    const auto skirt_vertex_begin = result.terrain.vertices.size();
    const auto skirt_index_begin = result.terrain.indices.size();
    const auto curtain_depth = static_cast<float>(result.horizon_skirt_depth);
    if (regional_patch) {
        // Continue the exact adaptive outer edge down to the horizon curtain;
        // reusing the old coarse edge would reopen cracks at refined coasts.
        for (const auto& edge:regional_horizon_edges) {
            check_stop();
            const auto& p=result.terrain.vertices[edge[0]].position;
            const auto& q=result.terrain.vertices[edge[1]].position;
            const float nx=p[0]==q[0] ? (p[0]==static_cast<float>(result.bounds.minimum_x)?-1.0F:1.0F):0.0F;
            const float nz=p[2]==q[2] ? (p[2]==static_cast<float>(result.bounds.minimum_y)?-1.0F:1.0F):0.0F;
            append_horizon_curtain_segment(result.terrain,result.terrain_visual,
                edge[0],edge[1],nx,nz,curtain_depth);
        }
    } else if (!terrain::terrain_generator_is_blueprint(config.generator_version))
    for (std::uint32_t offset = 0; offset < cells; ++offset) {
        check_stop();
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            offset, offset + 1U, 0.0F, -1.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            offset * result.resolution + cells, (offset + 1U) * result.resolution + cells,
            1.0F, 0.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            cells * result.resolution + cells - offset, cells * result.resolution + cells - offset - 1U,
            0.0F, 1.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            (cells - offset) * result.resolution, (cells - offset - 1U) * result.resolution,
            -1.0F, 0.0F, curtain_depth);
    }
    result.horizon_skirt_vertex_count = result.terrain.vertices.size() - skirt_vertex_begin;
    result.horizon_skirt_index_count = result.terrain.indices.size() - skirt_index_begin;

    // The 97x97 overview grid cannot reliably hit a physical 40-100 m river.
    // Add the canonical V4 centerline as a water-material ribbon. This keeps
    // the authored course and downstream elevation instead of widening coarse
    // grid cells into kilometre-scale blocks.
    if (terrain::terrain_generator_is_blueprint(config.generator_version)) {
        const auto waterways = heightfield.authored_waterways();
        const auto lakes = heightfield.authored_lakes();
        const std::span<const terrain::TerrainAuthoredRiverPoint> main_channel =
            waterways.empty() ? std::span<const terrain::TerrainAuthoredRiverPoint>{} :
                waterways.front().centerline;
        const double overview_water_offset=coarse_only?-0.06:
            metro_overview_water_surface_offset_m;
        const auto interpolate = [](double a, double b, double t) {
            return a + (b - a) * t;
        };
        for (const auto& waterway : waterways) {
            check_stop();
            const auto& river = waterway.centerline;
            const double minimum_width = 0.0;
            std::vector<OverviewWaterRibbonPoint> strip;
            const auto flush_strip = [&] {
                const auto segments = append_water_strip(result.terrain, result.terrain_visual,
                    strip, heightfield, overview_water_offset, 16U,
                    !waterway.main_channel, main_channel, false, 0.0, 0.0, stop);
                result.authored_river_segments += segments;
                if (!waterway.main_channel) result.authored_tributary_segments += segments;
                strip.clear();
            };
            for (std::size_t index = 1U; index < river.size(); ++index) {
                check_stop();
                const auto& first = river[index - 1U];
                const auto& second = river[index];
                double first_t = 0.0;
                double last_t = 1.0;
                if (!clip_segment_to_bounds(first.world_x, first.world_z,
                    second.world_x, second.world_z, result.bounds, first_t, last_t)) {
                    flush_strip();
                    continue;
                }
                const double x0 = interpolate(first.world_x, second.world_x, first_t);
                const double z0 = interpolate(first.world_z, second.world_z, first_t);
                const double x1 = interpolate(first.world_x, second.world_x, last_t);
                const double z1 = interpolate(first.world_z, second.world_z, last_t);
                const double width0 = std::max(minimum_width,
                    interpolate(first.width, second.width, first_t));
                const double width1 = std::max(minimum_width,
                    interpolate(first.width, second.width, last_t));
                const double segment_x = x1 - x0;
                const double segment_z = z1 - z0;
                const double segment_length = std::hypot(segment_x, segment_z);
                if (!(segment_length > 1.0e-6)) continue;
                const double midpoint_distance=std::hypot((x0+x1)*.5-center.x,
                    (z0+z1)*.5-center.y);
                // Four metres is retained where the camera can inspect the
                // bank. Distant ribbons need the exact authored centerline and
                // water level, not thousands of sub-pixel longitudinal cuts.
                const double maximum_segment_length=coarse_only ? std::min(spacing,128.0) :
                    midpoint_distance<=2048.0 ? 4.0 :
                    midpoint_distance<=8192.0 ? 24.0 : 128.0;
                const auto subdivisions = std::max(1U, static_cast<std::uint32_t>(
                    std::ceil(segment_length / maximum_segment_length)));
                const auto append_sample = [&](double local) {
                    const double x = interpolate(x0, x1, local);
                    const double z = interpolate(z0, z1, local);
                    const bool final_endpoint=index+1U==river.size() && local>=1.0;
                    if((coarse_only||maximum_segment_length>4.0) && !strip.empty() && !final_endpoint &&
                        std::hypot(strip.back().x-x,strip.back().z-z)<maximum_segment_length)
                        return;
                    for (const auto& lake : lakes) {
                        check_stop();
                        const double dx=x-lake.world_x,dz=z-lake.world_z;
                        const double cosine=std::cos(lake.rotation),sine=std::sin(lake.rotation);
                        const double lx=dx*cosine+dz*sine,lz=-dx*sine+dz*cosine;
                        if ((lx*lx)/(lake.major_radius*lake.major_radius)+
                            (lz*lz)/(lake.minor_radius*lake.minor_radius)<=1.0) {
                            flush_strip();
                            return;
                        }
                    }
                    const double width = interpolate(width0, width1, local);
                    const double source_t = interpolate(first_t, last_t, local);
                    const double water_height = interpolate(first.water_surface,
                        second.water_surface, source_t);
                    if (!strip.empty() &&
                        std::hypot(strip.back().x - x, strip.back().z - z) < 1.0e-4) return;
                    strip.push_back({x, z, water_height + 0.02, width});
                };
                const bool continues = !strip.empty();
                if (!continues) {
                    flush_strip();
                    append_sample(0.0);
                }
                for (std::uint32_t subdivision = 1U; subdivision <= subdivisions; ++subdivision) {
                    check_stop();
                    append_sample(static_cast<double>(subdivision) / subdivisions);
                }
            }
            flush_strip();
        }
        for (const auto& lake : lakes) {
            check_stop();
            if (lake.world_x + lake.major_radius < result.bounds.minimum_x ||
                lake.world_x - lake.major_radius > result.bounds.maximum_x ||
                lake.world_z + lake.major_radius < result.bounds.minimum_y ||
                lake.world_z - lake.major_radius > result.bounds.maximum_y) continue;
            const auto segments = coarse_only ? 32U : 128U;
            const double draw_height = lake.water_surface + 0.02;
            result.authored_lake_triangles += append_lake_disc(result.terrain,
                result.terrain_visual, lake, draw_height, segments, heightfield,
                overview_water_offset);
        }
    }

    stage("water end; transport begin");
    const auto width_class = metro_overview_width_class(band);
    // These are minimum screen-readable widths, not kilometre-wide map
    // symbols. They stay close enough to physical infrastructure scale to read
    // as an aerial image while retaining a one-to-two pixel line at City/Metro.
    const double highway_width = width_class == 2U ? 90.0 : width_class == 1U ? 38.0 : 22.0;
    const double arterial_width = width_class == 2U ? 60.0 : width_class == 1U ? 24.0 : 16.0;
    const double collector_width = width_class == 2U ? 32.0 : width_class == 1U ? 15.0 : 10.0;
    const double rail_width = width_class == 2U ? 30.0 : width_class == 1U ? 12.0 : 7.0;
    const double station_size = width_class == 2U ? 100.0 : width_class == 1U ? 45.0 : 24.0;
    if (roads != nullptr && draw_aggregate_overlay) {
        const auto segment_ids = roads->segments_in_bounds(
            {result.bounds.minimum_x, result.bounds.minimum_y},
            {result.bounds.maximum_x, result.bounds.maximum_y});
        for (const auto segment_id : segment_ids) {
            check_stop();
            const auto* segment = roads->find_segment(segment_id);
            if (segment == nullptr) continue;
            const bool keep_major = major_road_profile(segment->profile);
            const auto* from = roads->find_node(segment->from_node);
            const auto* to = roads->find_node(segment->to_node);
            if (from == nullptr || to == nullptr) continue;
            const auto points = transport::segment_centerline(*segment, from->position, to->position);
            std::vector<double> point_distances(points.size(), 0.0);
            for (std::size_t i = 1U; i < points.size(); ++i)
                point_distances[i] = point_distances[i - 1U] + std::hypot(
                    points[i].x - points[i - 1U].x, points[i].y - points[i - 1U].y);
            const bool engineered = segment->elevation_mode == transport::RoadElevationMode::Fixed ||
                segment->grade == transport::RoadGrade::GradeSeparated;
            // Only engineered roads need structural classification. Keep the
            // ordinary surface-road path bounded at overview sample spacing.
            const auto elevation_profile = engineered ?
                terrain::build_road_elevation_profile(heightfield, *roads, *segment) :
                terrain::RoadElevationProfile{};
            const auto structural_profile = engineered ?
                terrain::build_road_structural_profile(heightfield, *roads, *segment, elevation_profile) :
                terrain::RoadStructuralProfile{};
            const auto elevation_at = [&](double x, double z, double distance) {
                double elevation = segment->elevation_mode == transport::RoadElevationMode::Fixed ?
                    segment->fixed_elevation : static_cast<double>(heightfield.sample_render_height(x, z));
                if (segment->elevation_mode == transport::RoadElevationMode::Fixed &&
                    segment->linear_vertical_profile && point_distances.back() > 1.0e-12)
                    elevation += (segment->fixed_elevation_end - segment->fixed_elevation) *
                        transport::road_vertical_profile_blend(distance / point_distances.back());
                if (segment->grade == transport::RoadGrade::GradeSeparated) elevation += 0.18;
                return elevation;
            };
            bool intersects_bounds = false;
            {
                // Resident road pages hand off after District, so every road
                // profile needs a successor. Local streets retain their actual
                // corridor width instead of becoming arterial-sized symbols.
                const double half = segment->profile == transport::RoadProfile::Local ?
                    transport::road_corridor_type(segment->profile).total_width * 0.5 :
                    segment->profile == transport::RoadProfile::HighCapacity ? highway_width * 0.5 :
                    segment->profile == transport::RoadProfile::Arterial ? arterial_width * 0.5 : collector_width * 0.5;
                for (std::size_t i = 1; i < points.size(); ++i) {
                    check_stop();
                    const auto& first = points[i - 1U];
                    const auto& second = points[i];
                    double first_t = 0.0;
                    double last_t = 1.0;
                    if (!clip_segment_to_bounds(first.x, first.y, second.x, second.y,
                        result.bounds, first_t, last_t)) continue;
                    const double clipped_x0 = first.x + (second.x - first.x) * first_t;
                    const double clipped_z0 = first.y + (second.y - first.y) * first_t;
                    const double clipped_x1 = first.x + (second.x - first.x) * last_t;
                    const double clipped_z1 = first.y + (second.y - first.y) * last_t;
                    const double length = std::hypot(clipped_x1 - clipped_x0, clipped_z1 - clipped_z0);
                    if (!(length > 1.0e-6) || !std::isfinite(length)) continue;
                    intersects_bounds = true;
                    const double requested_subdivisions = std::ceil(length /
                        metro_overview_transport_sample_spacing_m);
                    const auto subdivisions = requested_subdivisions >=
                        static_cast<double>(metro_overview_transport_max_segments) ?
                        metro_overview_transport_max_segments : std::max<std::size_t>(1U,
                            static_cast<std::size_t>(requested_subdivisions));
                    for (std::size_t part = 1U; part <= subdivisions; ++part) {
                        check_stop();
                        const double t0 = static_cast<double>(part - 1U) / static_cast<double>(subdivisions);
                        const double t1 = static_cast<double>(part) / static_cast<double>(subdivisions);
                        const double x0 = clipped_x0 + (clipped_x1 - clipped_x0) * t0;
                        const double z0 = clipped_z0 + (clipped_z1 - clipped_z0) * t0;
                        const double x1 = clipped_x0 + (clipped_x1 - clipped_x0) * t1;
                        const double z1 = clipped_z0 + (clipped_z1 - clipped_z0) * t1;
                        const double segment_length = point_distances[i] - point_distances[i - 1U];
                        const double d0 = point_distances[i - 1U] + segment_length *
                            (first_t + (last_t - first_t) * t0);
                        const double d1 = point_distances[i - 1U] + segment_length *
                            (first_t + (last_t - first_t) * t1);
                        const auto append_visible = [&](double start, double end) {
                            if (!(end > start + 1.0e-9)) return;
                            const double a = (start - d0) / (d1 - d0);
                            const double b = (end - d0) / (d1 - d0);
                            const double ax = x0 + (x1 - x0) * a, az = z0 + (z1 - z0) * a;
                            const double bx = x0 + (x1 - x0) * b, bz = z0 + (z1 - z0) * b;
                            append_ribbon(result.overlay, ax, az, elevation_at(ax, az, start),
                                bx, bz, elevation_at(bx, bz, end), half,
                                metro_overview_road_visual_code, metro_overview_road_layer_m);
                        };
                        if (structural_profile.complete) {
                            // Clip at actual portal boundaries; classifying a
                            // whole 64 m chord by its midpoint loses entrances.
                            const auto first_span = std::lower_bound(structural_profile.spans.begin(),
                                structural_profile.spans.end(), d0, [](const auto& span, double distance) {
                                    return span.end_distance <= distance;
                                });
                            for (auto span = first_span; span != structural_profile.spans.end() &&
                                    span->start_distance < d1; ++span) {
                                if (span->type != transport::RoadStructuralType::Tunnel)
                                    append_visible(std::max(d0, span->start_distance),
                                        std::min(d1, span->end_distance));
                            }
                        } else append_visible(d0, d1);
                    }
                }
                if (intersects_bounds) {
                    ++result.road_segments;
                    if (keep_major) ++result.major_road_segments;
                }
            }
        }
    }

    result.rock_index_first = static_cast<std::uint32_t>(result.overlay.indices.size());
    if (!coarse_only && (rock_focus.has_value() || band <= MetroZoomBand::Block)) {
        const auto focus = rock_focus.value_or(center);
        append_terrain_rocks(result.overlay,heightfield,roads,structures,result.bounds,
            focus.x,focus.y,heightfield.config().seed);
    }
    result.rock_index_count = static_cast<std::uint32_t>(
        result.overlay.indices.size() - result.rock_index_first);
    result.structure_index_first=static_cast<std::uint32_t>(result.overlay.indices.size());
    if (draw_structure_overlay) {
        const auto clustered=band>=MetroZoomBand::City?cluster_metro_structures(structures,
            [&](double x0,double z0,double x1,double z1) {
                if(roads==nullptr)return false;
                // Conservative carriageway clearance also protects sidewalks.
                const RoadRenderBounds bounds{x0-8,z0-8,x1+8,z1+8};
                for(const auto id:roads->segments_in_bounds({x0-16,z0-16},{x1+16,z1+16})) {
                    check_stop();
                    const auto* road=roads->find_segment(id);if(!road)continue;
                    const auto* from=roads->find_node(road->from_node);const auto* to=roads->find_node(road->to_node);
                    if(!from||!to)continue;
                    double px=from->position.x,pz=from->position.y;
                    const auto crosses=[&](double x,double z) {
                        double first=0,last=1;const bool hit=clip_segment_to_bounds(px,pz,x,z,bounds,first,last);
                        px=x;pz=z;return hit;
                    };
                    for(const auto& point:road->geometry)if(crosses(point.x,point.y))return true;
                    if(crosses(to->position.x,to->position.y))return true;
                }
                return false;
            }):std::vector<MetroOverviewStructure>{};
        const auto visible_structures=band>=MetroZoomBand::City?
            std::span<const MetroOverviewStructure>{clustered}:structures;
        // Coverage/zoom must not widen a physical building into its streets.
        // These are world silhouettes, not minimum-pixel map symbols.
        constexpr double minimum_footprint = 0.0;
        for (const auto& structure : visible_structures) {
            check_stop();
            if (!point_in_bounds(structure.center_x, structure.center_z, result.bounds)) continue;
            const auto use = std::min<std::uint8_t>(structure.use, 4U);
            const auto visual = static_cast<std::uint8_t>(42U + use);
            const double base_height = (structure.base_elevation.has_value() ?
                *structure.base_elevation : heightfield.sample_render_height(
                    structure.center_x, structure.center_z)) + metro_overview_structure_base_offset_m;
            append_structure_box(result.overlay, structure, base_height,
                minimum_footprint, visual);
            ++result.urban_cells;
        }
    }

    result.structure_index_count=static_cast<std::uint32_t>(result.overlay.indices.size())-result.structure_index_first;
    result.structure_range_known=true;

    if (rails != nullptr && draw_aggregate_overlay) {
        for (const auto& edge : rails->edges()) {
            check_stop();
            // Station track halves are authoritative topology, but the
            // station asset owns their overview depiction.  Counting them
            // here would inflate the player's rail total after v1-save
            // topology repair and double-render each station track.
            if (!edge.enabled || edge.station_internal ||
                edge.elevation_mode == rail::RailElevationMode::Underground) continue;
            const auto from = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.from; });
            const auto to = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.to; });
            if (from == rails->nodes().end() || to == rails->nodes().end()) continue;
            double first_t = 0.0;
            double last_t = 1.0;
            if (!clip_segment_to_bounds(from->x, from->z, to->x, to->z,
                result.bounds, first_t, last_t)) continue;
            const double length = std::hypot(to->x - from->x, to->z - from->z) * (last_t - first_t);
            if (!(length > 1.0e-6) || !std::isfinite(length)) continue;
            const double requested_segments = std::ceil(length /
                metro_overview_transport_sample_spacing_m);
            const auto segment_count = requested_segments >=
                static_cast<double>(metro_overview_transport_max_segments) ?
                metro_overview_transport_max_segments : std::max<std::size_t>(1U,
                    static_cast<std::size_t>(requested_segments));
            for (std::size_t index = 1U; index <= segment_count; ++index) {
                check_stop();
                const double local_t0 = static_cast<double>(index - 1U) / static_cast<double>(segment_count);
                const double local_t1 = static_cast<double>(index) / static_cast<double>(segment_count);
                const double t0 = first_t + (last_t - first_t) * local_t0;
                const double t1 = first_t + (last_t - first_t) * local_t1;
                const double x0 = from->x + (to->x - from->x) * t0;
                const double z0 = from->z + (to->z - from->z) * t0;
                const double x1 = from->x + (to->x - from->x) * t1;
                const double z1 = from->z + (to->z - from->z) * t1;
                // Surface edges follow the edited render surface. Bridges and
                // elevated edges remain the authoritative endpoint line.
                const double y0 = edge.elevation_mode == rail::RailElevationMode::Surface ?
                    heightfield.sample_render_height(x0, z0) :
                    from->elevation + (to->elevation - from->elevation) * t0;
                const double y1 = edge.elevation_mode == rail::RailElevationMode::Surface ?
                    heightfield.sample_render_height(x1, z1) :
                    from->elevation + (to->elevation - from->elevation) * t1;
                append_ribbon(result.overlay, x0, z0, y0, x1, z1, y1, rail_width * 0.5,
                    metro_overview_rail_visual_code, metro_overview_rail_layer_m);
            }
            ++result.rail_edges;
        }
        for (const auto& station : rails->stations()) {
            check_stop();
            if (!point_in_bounds(station.x, station.z, result.bounds)) continue;
            const double elevation = station.elevation_mode == rail::RailElevationMode::Surface ?
                heightfield.sample_render_height(station.x, station.z) : station.elevation;
            append_marker(result.overlay, station.x, station.z, elevation, station_size * 0.5,
                metro_overview_station_visual_code, metro_overview_station_layer_m);
        }
    }

    if (config.fixture == terrain::TerrainFixture::Japan)
        replace_mini_japan_overview_ground(result, heightfield, band);
    result.content_hash = 0x4D4554524F564CULL;
    result.content_hash = mix_u64(result.content_hash, config.seed);
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(config.fixture));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(band));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(width_class));
    result.content_hash = mix_u64(result.content_hash, coarse_only ? 1U : 0U);
    result.content_hash = mix_u64(result.content_hash, result.rock_index_first);
    result.content_hash = mix_u64(result.content_hash, result.rock_index_count);
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.x)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.y)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.core_vertex_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.core_index_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.horizon_skirt_vertex_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.horizon_skirt_index_count));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(std::llround(result.horizon_skirt_depth * 1000.0)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.water_cells));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_river_segments));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_tributary_segments));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_lake_triangles));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.urban_cells));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.major_road_segments));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.road_segments));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.rail_edges));
    result.content_hash=mix_u64(result.content_hash,result.structure_index_first);
    result.content_hash=mix_u64(result.content_hash,result.structure_index_count);
    result.content_hash=mix_u64(result.content_hash,result.structure_range_known?1U:0U);
    if (draw_structure_overlay) {
        for (const auto& structure : structures) {
            check_stop();
            if (!point_in_bounds(structure.center_x, structure.center_z, result.bounds)) continue;
            result.content_hash = mix_u64(result.content_hash, structure.visual_seed);
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.center_x));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.center_z));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.width));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.depth));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.rotation));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.height));
            result.content_hash = mix_u64(result.content_hash, structure.base_elevation.has_value());
            if (structure.base_elevation)
                result.content_hash = mix_u64(result.content_hash,
                    std::bit_cast<std::uint64_t>(*structure.base_elevation));
            result.content_hash = mix_u64(result.content_hash, structure.use);
        }
    }
    stage("transport and structures end; hash begin");
    // The renderer uses this hash as its upload revision. Include the actual
    // terrain payload, not just configuration and aggregate counts, so a dry
    // resident height edit with unchanged topology cannot leave City/Metro
    // showing stale GPU vertices or material bytes.
    for (std::size_t index = 0; index < result.terrain.vertices.size(); ++index) {
        check_stop();
        const auto& vertex = result.terrain.vertices[index];
        for (const float component : vertex.position) {
            check_stop();
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        for (const float component : vertex.normal) {
            check_stop();
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        result.content_hash = mix_u64(result.content_hash,
            std::bit_cast<std::uint32_t>(vertex.water_depth));
        result.content_hash = mix_u64(result.content_hash,
            std::bit_cast<std::uint32_t>(vertex.shore_distance));
        if (index < result.terrain_visual.size()) {
            result.content_hash = mix_u64(result.content_hash, result.terrain_visual[index]);
        }
    }
    // The transport source can be much larger than the current Overview. Hash
    // only the clipped GPU payload so out-of-bounds topology neither triggers
    // an upload nor hides an in-bounds render-height edit behind unchanged
    // road/rail state hashes.
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.vertices.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.indices.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.structural_values.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.bridge_deck_vertices));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.pier_count));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.tunnel_portal_count));
    for (const auto& vertex : result.overlay.vertices) {
        check_stop();
        for (const float component : vertex.position) {
            check_stop();
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        for (const float component : vertex.color) {
            check_stop();
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
    }
    for (const auto index : result.overlay.indices) {
        check_stop();
        result.content_hash = mix_u64(result.content_hash, index);
    }
    for (const auto structural : result.overlay.structural_values) {
        check_stop();
        result.content_hash = mix_u64(result.content_hash, structural);
    }
    check_stop();
    if (water != nullptr) result.content_hash = mix_u64(result.content_hash, water->state_hash());
    check_stop();
    stage("hash end");
    return result;
}

MetroOverviewMesh build_metro_resident_landscape(
    const terrain::TerrainHeightfield& heightfield,
    const RoadRenderBounds& requested_bounds,
    transport::RoadWorldPosition focus,
    bool include_water) {
    MetroOverviewMesh result;
    if (!metro_bounds_valid(requested_bounds) || !std::isfinite(focus.x) ||
        !std::isfinite(focus.y)) return result;
    const double root_size = std::max(
        requested_bounds.maximum_x - requested_bounds.minimum_x,
        requested_bounds.maximum_y - requested_bounds.minimum_y) > 300000.0 ? 4096.0 : 2048.0;
    const bool editable_coast=terrain::terrain_generator_is_japanese_coast(heightfield.config().generator_version);
    const auto edited_coast_pages=editable_coast ? heightfield.edited_page_coords() :
        std::vector<terrain::TerrainPageCoord>{};
    // Inland road/rail cuts do not change the ocean. Replacing the entire
    // analytic sea with a differently tessellated, ground-clipped surface on
    // every such edit makes the distant shoreline jump during terrain work.
    // A connected new inlet must cross a page touching the original coast;
    // reclaimed seabed can occur anywhere on its seaward side.
    const bool edited_ocean = std::any_of(edited_coast_pages.begin(), edited_coast_pages.end(),
        [&](terrain::TerrainPageCoord page) {
            const double extent = heightfield.page_extent();
            const double z = static_cast<double>(page.z) * extent;
            const auto& config = heightfield.config();
            const double coast = std::max({terrain::japanese_coast_x_for_config(config,z),
                terrain::japanese_coast_x_for_config(config,z+extent*.5),
                terrain::japanese_coast_x_for_config(config,z+extent)});
            return static_cast<double>(page.x)*extent <= coast + extent;
        });
    const double minimum_size=editable_coast ? std::min(4.0,heightfield.config().sample_spacing) :
        terrain::terrain_generator_is_alpine_blueprint(heightfield.config().generator_version)?1.0:4.0;
    result.bounds={std::floor(requested_bounds.minimum_x/root_size)*root_size,
        std::floor(requested_bounds.minimum_y/root_size)*root_size,
        std::ceil(requested_bounds.maximum_x/root_size)*root_size,
        std::ceil(requested_bounds.maximum_y/root_size)*root_size};
    result.extent=std::max(result.bounds.maximum_x-result.bounds.minimum_x,
        result.bounds.maximum_y-result.bounds.minimum_y);
    result.resolution=64U;
    // Bounds describe the locally refined sampling region and remain a valid
    // readiness/collision hint. They are not a rectangular ownership mask:
    // every resident detail page may replace this complete physical fallback.
    result.detail_ready_bounds={focus.x-352.0,focus.y-352.0,focus.x+352.0,focus.y+352.0};
    result.detail_pages_unrestricted=true;

    struct StreamSegment { double ax,az,bx,bz,radius,cell_size; };
    std::vector<StreamSegment> streams;
    for(const auto& waterway:heightfield.authored_waterways())
        for(std::size_t i=1;i<waterway.centerline.size();++i) {
            const auto& a=waterway.centerline[i-1U];const auto& b=waterway.centerline[i];
            const double radius=std::max(a.width,b.width)*.5+8.0;
            if(std::max(a.world_x,b.world_x)+radius<result.bounds.minimum_x||
                std::min(a.world_x,b.world_x)-radius>result.bounds.maximum_x||
                std::max(a.world_z,b.world_z)+radius<result.bounds.minimum_y||
                std::min(a.world_z,b.world_z)-radius>result.bounds.maximum_y) continue;
            streams.push_back({a.world_x,a.world_z,b.world_x,b.world_z,radius,
                std::clamp(std::min(a.width,b.width)*.25,16.0,64.0)});
        }
    auto lakes=heightfield.authored_lakes();
    std::erase_if(lakes,[&](const auto& lake) {
        const double radius=std::max(lake.major_radius,lake.minor_radius)+lake.shoreline_width;
        return lake.world_x+radius<result.bounds.minimum_x||lake.world_x-radius>result.bounds.maximum_x||
            lake.world_z+radius<result.bounds.minimum_y||lake.world_z-radius>result.bounds.maximum_y;
    });
    const auto distance_to_box=[](double x,double z,double x0,double z0,double size) {
        return std::hypot(std::max({x0-x,0.0,x-(x0+size)}),
            std::max({z0-z,0.0,z-(z0+size)}));
    };
    const auto water_cell_size=[&](double x,double z,double size) {
        const double half_diagonal=size*.7071067811865476;
        const double cx=x+size*.5,cz=z+size*.5;
        double required=root_size;
        const double bank_collar=distance_to_box(focus.x,focus.y,x,z,size)<=1024.0?40.0:0.0;
        for(const auto& stream:streams) {
            const double dx=stream.bx-stream.ax,dz=stream.bz-stream.az;
            const double t=std::clamp(((cx-stream.ax)*dx+(cz-stream.az)*dz)/
                std::max(1.e-9,dx*dx+dz*dz),0.0,1.0);
            if(std::hypot(cx-stream.ax-dx*t,cz-stream.az-dz*t)<=
                stream.radius+bank_collar+half_diagonal) required=std::min(required,stream.cell_size);
        }
        for(const auto& lake:lakes)
            if(std::hypot(cx-lake.world_x,cz-lake.world_z)<=
                std::max(lake.major_radius,lake.minor_radius)+lake.shoreline_width+half_diagonal)
                required=std::min(required,32.0);
        return required;
    };
    struct Leaf { double x,z,size; };
    const bool alpine_landscape=terrain::terrain_generator_is_alpine_blueprint(
        heightfield.config().generator_version) || heightfield.config().generator_version==
        terrain::terrain_generator_alpine_hachiyo_version;
    const bool natural_landscape=heightfield.config().fixture==terrain::TerrainFixture::Natural ||
        terrain::terrain_generator_is_japanese_coast(heightfield.config().generator_version);
    const bool landform_blueprint=natural_landscape || heightfield.config().generator_version==terrain::terrain_generator_new200k_version || heightfield.config().generator_version==
        terrain::terrain_generator_landform_blueprint_version ||
        terrain::terrain_generator_is_alpine_blueprint(heightfield.config().generator_version);
    const bool japan_surface=terrain::terrain_fixture_is_japan(heightfield.config().fixture);
    std::vector<Leaf> leaves;
    std::function<void(double,double,double)> subdivide;
    subdivide=[&](double x,double z,double size) {
        const double focus_distance=distance_to_box(focus.x,focus.y,x,z,size);
        const double water_step=water_cell_size(x,z,size);
        const bool water=water_step<root_size;
        double target=root_size;
        if(focus_distance<=512.0) target=water?4.0:16.0;
        else if(focus_distance<=2048.0) target=64.0;
        for(const auto& page:edited_coast_pages) {
            const double extent=heightfield.page_extent();
            const double px=page.x*extent,pz=page.z*extent;
            if(x<px+extent && x+size>px && z<pz+extent && z+size>pz) {
                target=minimum_size;break;
            }
        }
        const double coast_min_step =
            (natural_landscape && !japan_surface && focus_distance > 65536.0) ?
            (focus_distance > 114688.0 ? 1024.0 : 512.0) : 64.0;
        if((japan_surface || natural_landscape) && size>coast_min_step) {
            const bool middle_water=heightfield.sample_authored_surface(
                x+size*.5,z+size*.5).water;
            bool coast=false;
            for(const auto& point:std::array<std::array<double,2>,4>{{
                    {{x,z}},{{x+size,z}},{{x,z+size}},{{x+size,z+size}}}}) {
                if(heightfield.sample_authored_surface(point[0],point[1]).water!=
                    middle_water) { coast=true; break; }
            }
            if(coast) target=std::min(target,coast_min_step);
        }
        if(landform_blueprint && focus_distance<=8192.0) {
            // The two authored terrace scarps are only 75-110 m wide. A 64 m
            // face can still turn their forest material into a visible stair.
            const double scarp_step=focus_distance<=2048.0?16.0:
                focus_distance<=4096.0?32.0:64.0;
            if(size>scarp_step && target>scarp_step) {
                const auto is_scarp=[&](double px,double pz) {
                    const auto sample=heightfield.sample_authored_surface(px,pz);
                    return sample.available && !sample.water &&
                        sample.landform==terrain::TerrainLandform::TerraceScarp;
                };
                bool scarp=is_scarp(x+size*.5,z+size*.5);
                for(const auto& point:std::array<std::array<double,2>,8>{{
                        {{x,z}},{{x+size,z}},{{x,z+size}},{{x+size,z+size}},
                        {{x+size*.5,z}},{{x+size*.5,z+size}},
                        {{x,z+size*.5}},{{x+size,z+size*.5}}}}) {
                    if(scarp) break;
                    scarp=is_scarp(point[0],point[1]);
                }
                if(scarp) target=scarp_step;
            }
        }
        // This permanent surface is visible beneath the streamed pages, even
        // at street height. Distance alone used to leave 2 km triangles across
        // the neighboring mountain, flattening valleys and producing wedges
        // whenever a detailed page replaced only part of the slope.
        if(size>(alpine_landscape?32.0:64.0) && (landform_blueprint || alpine_landscape ||
                heightfield.config().generator_version ==
                    terrain::terrain_generator_landform_hachiyo_version)) {
            const auto middle=heightfield.sample_landscape_surface(x+size*.5,z+size*.5);
            const double a=heightfield.sample_render_height(x,z);
            const double b=heightfield.sample_render_height(x+size,z);
            const double c=heightfield.sample_render_height(x,z+size);
            const double d=heightfield.sample_render_height(x+size,z+size);
            const double error=std::abs(middle.height-(a+b+c+d)*.25);
            const auto [low,high]=std::minmax({a,b,c,d,double(middle.height)});
            const bool mountain=middle.authored.available &&
                (middle.authored.landform==terrain::TerrainLandform::Mountain ||
                 middle.authored.landform==terrain::TerrainLandform::Ridge);
            if(mountain || (high-low>12.0 && error>3.0)) {
                // The 16 km resident fallback must retain its vertex budget.
                // Keep detailed shoulders near the focus and reduce distant
                // mountain cells progressively; water retains its own rule.
                const double geomorphic_step=alpine_landscape ?
                    (focus_distance<=4096.0?32.0:focus_distance<=8192.0?64.0:128.0) :
                    (focus_distance<=2048.0?64.0:focus_distance<=8192.0?128.0:256.0);
                target=std::min(target,geomorphic_step);
            }
            if(landform_blueprint && focus_distance<=8192.0) {
                const double cover_step=focus_distance<=4096.0?128.0:256.0;
                if(size>cover_step && target>cover_step) {
                    const auto forest=[](const terrain::TerrainAuthoredSurfaceSample& sample) {
                        return sample.available && !sample.water &&
                            (sample.land_cover==terrain::TerrainLandCover::Forest ||
                             sample.land_cover==terrain::TerrainLandCover::SparseForest ||
                             sample.land_cover==terrain::TerrainLandCover::RiparianForest);
                    };
                    bool cover_transition=false;
                    bool wooded=forest(middle.authored);
                    for(const auto& point:std::array<std::array<double,2>,8>{{
                            {{x,z}},{{x+size,z}},{{x,z+size}},{{x+size,z+size}},
                            {{x+size*.5,z}},{{x+size*.5,z+size}},
                            {{x,z+size*.5}},{{x+size,z+size*.5}}}}) {
                        if(wooded || cover_transition) break;
                        const auto corner=heightfield.sample_authored_surface(point[0],point[1]);
                        wooded|=forest(corner);
                        cover_transition|=corner.available!=middle.authored.available ||
                            (corner.available && middle.authored.available &&
                             corner.land_cover!=middle.authored.land_cover);
                    }
                    if(wooded || cover_transition) target=cover_step;
                }
            }
        }
        // Waterways must survive even when the camera focus is elsewhere.
        // A 128 m triangle can entirely bridge over a narrow carved channel.
        target=std::min(target,water_step);
        if(minimum_size==1.0 && focus_distance<=512.0 && size<=64.0 && size>1.0) {
            // Resident pages meet this permanent surface at arbitrary 16 m
            // page edges. Four-metre bank triangles can miss the continuous
            // tributary apron by several metres between their vertices,
            // exposing a rectangular cliff when a detailed page arrives.
            const auto bank=heightfield.sample_authored_surface(x+size*.5,z+size*.5);
            const double reach=size*.7071067811865476;
            if(bank.available && bank.river_bank_distance>=-16.0-reach &&
                bank.river_bank_distance<=56.0+reach)
                target=std::min(target,1.0);
        }
        if(size<=target||size<=minimum_size) {leaves.push_back({x,z,size});return;}
        const double half=size*.5;
        subdivide(x,z,half);subdivide(x+half,z,half);
        subdivide(x,z+half,half);subdivide(x+half,z+half,half);
    };
    for(double z=result.bounds.minimum_y;z<result.bounds.maximum_y;z+=root_size)
        for(double x=result.bounds.minimum_x;x<result.bounds.maximum_x;x+=root_size)
            subdivide(x,z,root_size);
    const bool conforming_v7=landform_blueprint || japan_surface;

    struct LeafKey { std::int64_t x,z;std::uint16_t level;
        bool operator==(const LeafKey&)const noexcept=default; };
    struct LeafKeyHash { std::size_t operator()(const LeafKey& key)const noexcept {
        auto h=static_cast<std::uint64_t>(key.x)*0x9E3779B185EBCA87ULL;
        h^=static_cast<std::uint64_t>(key.z)+0xC2B2AE3D27D4EB4FULL+(h<<6U)+(h>>2U);
        return static_cast<std::size_t>(h^key.level);
    }};
    const auto level_of=[minimum_size](double size) {return static_cast<std::uint16_t>(
        std::llround(std::log2(size/minimum_size)));};
    std::unordered_map<LeafKey,std::size_t,LeafKeyHash> leaf_map;
    if(!conforming_v7) {
        leaf_map.reserve(leaves.size()*2U);
        for(std::size_t i=0;i<leaves.size();++i)
            leaf_map.emplace(LeafKey{static_cast<std::int64_t>(std::llround(leaves[i].x/minimum_size)),
                static_cast<std::int64_t>(std::llround(leaves[i].z/minimum_size)),level_of(leaves[i].size)},i);
    }
    const auto find_leaf=[&](double x,double z)->const Leaf* {
        for(double size=root_size;size>=minimum_size;size*=.5) {
            const double ox=std::floor(x/size)*size,oz=std::floor(z/size)*size;
            const LeafKey key{static_cast<std::int64_t>(std::llround(ox/minimum_size)),
                static_cast<std::int64_t>(std::llround(oz/minimum_size)),level_of(size)};
            if(const auto found=leaf_map.find(key);found!=leaf_map.end()) return &leaves[found->second];
        }
        return nullptr;
    };
    struct SampleKey { std::int64_t x,z;bool operator==(const SampleKey&)const noexcept=default; };
    struct SampleKeyHash { std::size_t operator()(const SampleKey& key)const noexcept {
        return static_cast<std::size_t>(static_cast<std::uint64_t>(key.x)*0x9E3779B185EBCA87ULL^
            static_cast<std::uint64_t>(key.z)); }};
    struct CachedSample { float height;terrain::TerrainAuthoredSurfaceSample authored; };
    struct ThreadSampleCache {
        std::uint64_t content_hash{};
        bool initialized{};
        std::unordered_map<SampleKey,CachedSample,SampleKeyHash> samples;
    };
    static thread_local ThreadSampleCache thread_sample_cache;
    constexpr std::size_t maximum_cached_samples=600000U;
    const std::uint64_t content_hash=heightfield.render_content_hash();
    if(!thread_sample_cache.initialized||thread_sample_cache.content_hash!=content_hash) {
        thread_sample_cache.samples.clear();
        thread_sample_cache.content_hash=content_hash;
        thread_sample_cache.initialized=true;
    }
    if(thread_sample_cache.samples.bucket_count()<leaves.size()*2U)
        thread_sample_cache.samples.reserve(std::min(maximum_cached_samples,leaves.size()*2U));
    const auto sample_at=[&](double x,double z)->CachedSample {
        const SampleKey key{static_cast<std::int64_t>(std::llround(x/minimum_size)),
            static_cast<std::int64_t>(std::llround(z/minimum_size))};
        if(const auto found=thread_sample_cache.samples.find(key);
            found!=thread_sample_cache.samples.end()) return found->second;
        const auto sampled=heightfield.sample_landscape_surface(x,z);
        const CachedSample result{japan_surface && sampled.authored.water ?
            static_cast<float>(sampled.authored.water_surface) : sampled.height,
            sampled.authored};
        if(thread_sample_cache.samples.size()<maximum_cached_samples)
            thread_sample_cache.samples.emplace(key,result);
        return result;
    };
    std::unordered_map<SampleKey,double,SampleKeyHash> vertex_cell_sizes;
    vertex_cell_sizes.reserve(std::min<std::size_t>(leaves.size()*2U,20000U));
    for(const auto& leaf:leaves) {
        for(const double z:{leaf.z,leaf.z+leaf.size}) for(const double x:{leaf.x,leaf.x+leaf.size}) {
            if(std::hypot(x-focus.x,z-focus.y)>=4000.0) continue;
            const SampleKey key{static_cast<std::int64_t>(std::llround(x/minimum_size)),
                static_cast<std::int64_t>(std::llround(z/minimum_size))};
            auto [it,inserted]=vertex_cell_sizes.try_emplace(key,leaf.size);
            if(!inserted) it->second=std::max(it->second,leaf.size);
        }
    }
    const auto lowered_height=[&](double x,double z,double fallback_size) {
        const auto sampled=sample_at(x,z);
        if(japan_surface && sampled.authored.water) return sampled.height;
        const SampleKey key{static_cast<std::int64_t>(std::llround(x/minimum_size)),
            static_cast<std::int64_t>(std::llround(z/minimum_size))};
        const auto found=vertex_cell_sizes.find(key);
        const double size=found==vertex_cell_sizes.end()?fallback_size:found->second;
        return conservative_landscape_height(heightfield,x,z,size,focus,sampled.height);
    };
    std::unordered_map<SampleKey,float,SampleKeyHash> stitched_samples;
    if(!conforming_v7) stitched_samples.reserve(leaves.size()*2U);
    const auto stitched_height=[&](const Leaf& leaf,double x,double z) {
        const SampleKey point_key{static_cast<std::int64_t>(std::llround(x/minimum_size)),
            static_cast<std::int64_t>(std::llround(z/minimum_size))};
        if(const auto found=stitched_samples.find(point_key);found!=stitched_samples.end())
            return found->second;
        double height=lowered_height(x,z,leaf.size);
        constexpr double epsilon=.01;
        const std::array<std::array<double,2>,4> probes{{{leaf.x-epsilon,z},
            {leaf.x+leaf.size+epsilon,z},{x,leaf.z-epsilon},{x,leaf.z+leaf.size+epsilon}}};
        const Leaf* governing=nullptr;
        std::size_t governing_side=0U;
        for(std::size_t side=0;side<4U;++side) {
            const bool on_edge=side==0U?x==leaf.x:side==1U?x==leaf.x+leaf.size:
                side==2U?z==leaf.z:z==leaf.z+leaf.size;
            if(!on_edge) continue;
            const auto* neighbor=find_leaf(probes[side][0],probes[side][1]);
            if(neighbor==nullptr||neighbor->size<=leaf.size) continue;
            if(governing==nullptr||neighbor->size>governing->size) {
                governing=neighbor;governing_side=side;
            }
        }
        if(governing!=nullptr) {
            const bool vertical=governing_side<2U;
            const double coordinate=vertical?z:x;
            const double begin=vertical?governing->z:governing->x;
            const double t=std::clamp((coordinate-begin)/governing->size,0.0,1.0);
            const double fixed=vertical?x:z;
            const double h0=vertical?lowered_height(fixed,begin,governing->size):
                lowered_height(begin,fixed,governing->size);
            const double h1=vertical?lowered_height(fixed,begin+governing->size,governing->size):
                lowered_height(begin+governing->size,fixed,governing->size);
            height=std::lerp(h0,h1,t);
        }
        const auto value=static_cast<float>(height);
        stitched_samples.emplace(point_key,value);
        return value;
    };
    if(conforming_v7) {
        // A height-only stitch leaves a material T junction: a fine forest
        // midpoint meets a coarse grass edge with no vertex at that midpoint.
        // Give both leaves the same boundary knots and canonical attributes.
        using GridCoordinate=std::int64_t;
        std::unordered_map<GridCoordinate,std::vector<GridCoordinate>> rows,columns;
        rows.reserve(leaves.size());columns.reserve(leaves.size());
        const auto grid=[minimum_size](double coordinate) {
            return static_cast<GridCoordinate>(std::llround(coordinate/minimum_size));
        };
        for(const auto& leaf:leaves) {
            const auto left=grid(leaf.x),right=grid(leaf.x+leaf.size);
            const auto top=grid(leaf.z),bottom=grid(leaf.z+leaf.size);
            for(const auto row:{top,bottom}) {
                rows[row].push_back(left);rows[row].push_back(right);
            }
            for(const auto column:{left,right}) {
                columns[column].push_back(top);columns[column].push_back(bottom);
            }
        }
        const auto sort_knots=[](auto& lines) {
            for(auto& [coordinate,knots]:lines) {
                (void)coordinate;
                std::sort(knots.begin(),knots.end());
                knots.erase(std::unique(knots.begin(),knots.end()),knots.end());
            }
        };
        sort_knots(rows);sort_knots(columns);
        std::unordered_map<SampleKey,std::uint32_t,SampleKeyHash> vertex_indices;
        vertex_indices.reserve(leaves.size()*2U);
        result.terrain.vertices.reserve(leaves.size()*3U);
        result.terrain_visual.reserve(leaves.size()*3U);
        result.terrain.indices.reserve(leaves.size()*6U);
        const auto vertex=[&](SampleKey point, double cell_size) {
            if(const auto found=vertex_indices.find(point);found!=vertex_indices.end())
                return found->second;
            const double x=point.x*minimum_size,z=point.z*minimum_size;
            const auto sampled=sample_at(x,z);
            const float east=sample_at(x+8.0,z).height;
            const float west=sample_at(x-8.0,z).height;
            const float south=sample_at(x,z+8.0).height;
            const float north=sample_at(x,z-8.0).height;
            const double sx=(east-west)/16.0;
            const double sz=(south-north)/16.0;
            const double ny=1.0/std::sqrt(1.0+sx*sx+sz*sz);
            const auto index=static_cast<std::uint32_t>(result.terrain.vertices.size());
            result.terrain.vertices.push_back({{static_cast<float>(x),lowered_height(x,z,cell_size),
                static_cast<float>(z)},{static_cast<float>(-sx*ny),static_cast<float>(ny),
                static_cast<float>(-sz*ny)},-2.0F});
            const auto& bank=sampled.authored;
            const float curvature=heightfield.config().generator_version==
                terrain::terrain_generator_erosion_blueprint_version && bank.available &&
                (bank.landform==terrain::TerrainLandform::Mountain ||
                 bank.landform==terrain::TerrainLandform::Ridge) ?
                std::clamp((sampled.height-(north+south+west+east)*.25F)/1.5F+.5F,
                    0.0F,1.0F) : japan_surface ? heightfield.macro_curvature(x,z) : .5F;
            const double bank_distance=natural_planar_bank(heightfield,bank,sampled.height,sx,sz);
            if(bank.available) result.terrain.vertices.back().shore_distance=
                static_cast<float>(std::max(0.0,bank_distance));
            if(bank.available && bank.water_kind==terrain::TerrainWaterKind::Ocean &&
                bank_distance<110.0) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::Ocean,static_cast<float>(std::max(0.0,bank_distance)/
                    terrain::terrain_shore_width(heightfield.config().fixture,terrain::WaterBodyType::Ocean)),curvature));
            } else if(japan_surface && bank.water) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::Ocean,0.0F,curvature));
            } else if(bank.available && bank.landform==terrain::TerrainLandform::Floodplain &&
                bank.river_bank_distance<36.0) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::River,
                    static_cast<float>(std::clamp(.30+.70*bank.river_bank_distance/36.0,0.0,1.0)),curvature));
            } else {
                const auto cover=bank.available&&!bank.water?bank.land_cover:
                    terrain::TerrainLandCover::OpenLand;
                result.terrain_visual.push_back(terrain::pack_terrain_visual_land_cover(cover,curvature));
            }
            vertex_indices.emplace(point,index);
            return index;
        };
        std::vector<std::uint32_t> perimeter;
        perimeter.reserve(16U);
        for(const auto& leaf:leaves) {
            const auto left=grid(leaf.x),right=grid(leaf.x+leaf.size);
            const auto top=grid(leaf.z),bottom=grid(leaf.z+leaf.size);
            perimeter.clear();
            const auto append_edge=[&](const auto& knots,GridCoordinate begin,
                GridCoordinate end,GridCoordinate fixed,bool vertical,bool reverse) {
                const auto first=std::lower_bound(knots.begin(),knots.end(),begin);
                const auto last=std::upper_bound(first,knots.end(),end);
                const auto append=[&](GridCoordinate coordinate) {
                    perimeter.push_back(vertical?vertex({fixed,coordinate},leaf.size):
                        vertex({coordinate,fixed},leaf.size));
                };
                if(!reverse) {
                    for(auto it=first;it!=last && *it<end;++it)append(*it);
                } else {
                    for(auto it=last;it!=first;) {--it;if(*it>begin)append(*it);}
                }
            };
            append_edge(columns.at(left),top,bottom,left,true,false);
            append_edge(rows.at(bottom),left,right,bottom,false,false);
            append_edge(columns.at(right),top,bottom,right,true,true);
            append_edge(rows.at(top),left,right,top,false,true);
            if(perimeter.size()==4U) {
                result.terrain.indices.insert(result.terrain.indices.end(),
                    {perimeter[0],perimeter[1],perimeter[3],
                     perimeter[3],perimeter[1],perimeter[2]});
            } else {
                const auto center=vertex({(left+right)/2,(top+bottom)/2},leaf.size);
                for(std::size_t i=0U;i<perimeter.size();++i)
                    result.terrain.indices.insert(result.terrain.indices.end(),
                        {center,perimeter[i],perimeter[(i+1U)%perimeter.size()]});
            }
        }
    } else {
    result.terrain.vertices.reserve(leaves.size()*4U);
    result.terrain.indices.reserve(leaves.size()*6U);
    result.terrain_visual.reserve(leaves.size()*4U);
    for(const auto& leaf:leaves) {
        const std::array<std::array<double,2>,4> points{{{leaf.x,leaf.z},
            {leaf.x+leaf.size,leaf.z},{leaf.x,leaf.z+leaf.size},
            {leaf.x+leaf.size,leaf.z+leaf.size}}};
        std::array<float,4> h{};
        for(std::size_t i=0;i<4U;++i) h[i]=stitched_height(leaf,points[i][0],points[i][1]);
        const double dx=((h[1]-h[0])+(h[3]-h[2]))/(2.0*leaf.size);
        const double dz=((h[2]-h[0])+(h[3]-h[1]))/(2.0*leaf.size);
        const double inv=1.0/std::sqrt(1.0+dx*dx+dz*dz);
        const auto base=static_cast<std::uint32_t>(result.terrain.vertices.size());
        for(std::size_t i=0;i<4U;++i) {
            const auto& sampled=sample_at(points[i][0],points[i][1]);
            double nx=-dx*inv,ny=inv,nz=-dz*inv;
            if(terrain::terrain_generator_is_blueprint(heightfield.config().generator_version) ||
                terrain::terrain_generator_is_hachiyo(heightfield.config().generator_version) ||
                std::hypot(points[i][0]-focus.x,points[i][1]-focus.y)<=2048.0) {
                const double sx=(sample_at(points[i][0]+8.0,points[i][1]).height-
                    sample_at(points[i][0]-8.0,points[i][1]).height)/16.0;
                const double sz=(sample_at(points[i][0],points[i][1]+8.0).height-
                    sample_at(points[i][0],points[i][1]-8.0).height)/16.0;
                ny=1.0/std::sqrt(1.0+sx*sx+sz*sz);nx=-sx*ny;nz=-sz*ny;
            }
            result.terrain.vertices.push_back({{static_cast<float>(points[i][0]),h[i],
                static_cast<float>(points[i][1])},{static_cast<float>(nx),
                static_cast<float>(ny),static_cast<float>(nz)},-2.0F});
            const auto cover=sampled.authored.available&&!sampled.authored.water?
                sampled.authored.land_cover:terrain::TerrainLandCover::OpenLand;
            const auto& bank=sampled.authored;
            const double bank_distance=natural_planar_bank(heightfield,bank,sampled.height,
                (sample_at(points[i][0]+8.0,points[i][1]).height-sample_at(points[i][0]-8.0,points[i][1]).height)/16.0,
                (sample_at(points[i][0],points[i][1]+8.0).height-sample_at(points[i][0],points[i][1]-8.0).height)/16.0);
            if(bank.available) result.terrain.vertices.back().shore_distance=
                static_cast<float>(std::max(0.0,bank_distance));
            if(bank.available && bank.water_kind==terrain::TerrainWaterKind::Ocean &&
                bank_distance<110.0) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::Ocean,static_cast<float>(std::max(0.0,bank_distance)/
                    terrain::terrain_shore_width(heightfield.config().fixture,terrain::WaterBodyType::Ocean)),.5F));
            } else if(japan_surface && bank.water) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::Ocean,0.0F,.5F));
            } else if(bank.available&&bank.landform==terrain::TerrainLandform::Floodplain&&
                bank.river_bank_distance<36.0) {
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,terrain::WaterBodyType::River,
                    static_cast<float>(std::clamp(.30+.70*bank.river_bank_distance/36.0,0.0,1.0)),.5F));
            } else result.terrain_visual.push_back(terrain::pack_terrain_visual_land_cover(cover,
                japan_surface ? heightfield.macro_curvature(points[i][0],points[i][1]) : .5F));
        }
        result.terrain.indices.insert(result.terrain.indices.end(),
            {base,base+2U,base+1U,base+1U,base+2U,base+3U});
    }
    }
    result.core_vertex_count=result.terrain.vertices.size();
    sort_triangles_spatially(result.terrain.vertices,result.terrain.indices);
    result.core_index_count=result.terrain.indices.size();
    if(include_water && editable_coast && !edited_ocean) {
        // The sea is one plane with a known shoreline. Do not copy every
        // underground terrain triangle into it: the water does not need
        // the seabed's terrain tessellation in the metropolitan fallback.
        result.continuous_water_surface=true;
        constexpr std::array<double,8> offsets{0.0,1.0,4.0,16.0,64.0,256.0,2048.0,1.e9};
        std::uint32_t previous=0;
        bool first=true;
        const auto coast_at = [&](double z) {
            return std::clamp(terrain::japanese_coast_x_for_config(heightfield.config(),z),
                result.bounds.minimum_x,result.bounds.maximum_x);
        };
        const auto emit_row = [&](double z, double edge) {
            const auto base=static_cast<std::uint32_t>(result.terrain.vertices.size());
            for(const auto offset:offsets) {
                const double x=std::max(result.bounds.minimum_x,edge-offset);
                const double ground=heightfield.sample_render_height(x,z);
                const float surface=static_cast<float>(heightfield.config().water_level+.02);
                result.terrain.vertices.push_back({{static_cast<float>(x),surface,static_cast<float>(z)},
                    {0.F,1.F,0.F},static_cast<float>(std::max(0.0,double(surface)-ground))});
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,
                    terrain::WaterBodyType::Ocean,0.F,.5F));
            }
            if(!first) for(std::uint32_t i=0;i+1<offsets.size();++i)
                result.terrain.indices.insert(result.terrain.indices.end(),
                    {previous+i,previous+i+1,base+i,previous+i+1,base+i+1,base+i});
            first=false;previous=base;
        };
        // The previous focus-relative 8/64/256 m rows changed the actual
        // shoreline as the camera moved. Refine world-aligned cells by their
        // geographic curvature instead. Include quarter points so a narrow
        // inlet cannot hide between a cell's endpoints and midpoint.
        const auto subdivide_coast = [&](const auto& self, double a, double b, double ca, double cb) -> void {
            const double middle=(a+b)*.5;
            const double cm=coast_at(middle);
            const double c1=coast_at((a+middle)*.5),c3=coast_at((middle+b)*.5);
            const double error=std::max({std::abs(cm-(ca+cb)*.5),
                std::abs(c1-(ca*3.0+cb)*.25),std::abs(c3-(ca+cb*3.0)*.25)});
            const double min_span = std::abs(middle - focus.y) > 98304.0 ? 128.0 : 4.0;
            if (error>.20 && b-a>min_span) {
                self(self,a,middle,ca,cm);
                self(self,middle,b,cm,cb);
            } else emit_row(b,cb);
        };
        double z=result.bounds.minimum_y;
        double coast=coast_at(z);
        emit_row(z,coast);
        while(z<result.bounds.maximum_y) {
            constexpr double root=256.0;
            const double next=std::min(result.bounds.maximum_y,(std::floor(z/root)+1.0)*root);
            if (!(next>z)) break;
            const double next_coast=coast_at(next);
            subdivide_coast(subdivide_coast,z,next,coast,next_coast);
            z=next;coast=next_coast;
        }
    } else if (include_water && natural_landscape) {
        // Natural V1 owns an entire drainage field, including irregular lakes
        // and ocean. Clip one water sheet against the conforming ground mesh;
        // independent ribbons would overlap at every branch and omit basins.
        result.continuous_water_surface = true;
        struct WaterVertex { double x, z, surface, depth; terrain::WaterBodyType type; bool wet; };
        const auto water_at = [&](double x, double z) {
            const auto authored = heightfield.sample_authored_surface(x, z);
            const double ground = heightfield.sample_render_height(x, z);
            return WaterVertex{x, z, authored.water_surface,
                std::max(0.0, authored.water_surface - ground),
                authored.water_kind == terrain::TerrainWaterKind::Ocean ? terrain::WaterBodyType::Ocean :
                authored.water_kind == terrain::TerrainWaterKind::Lake ? terrain::WaterBodyType::Lake : terrain::WaterBodyType::River,
                authored.available && authored.water && ground <= authored.water_surface};
        };
        const auto crossing = [&](WaterVertex a, WaterVertex b) {
            // Work from the wet side: a dry sample has no local water datum.
            WaterVertex wet = a.wet ? a : b, dry = a.wet ? b : a;
            for (int iteration=0; iteration<16; ++iteration) {
                const auto middle = water_at((wet.x+dry.x)*.5, (wet.z+dry.z)*.5);
                if (middle.wet) wet=middle; else dry=middle;
            }
            return wet;
        };
        for (std::size_t i=0; i<result.core_index_count; i+=3) {
            std::array<WaterVertex,3> triangle;
            for (std::size_t j=0; j<3; ++j) {
                const auto& p=result.terrain.vertices[result.terrain.indices[i+j]].position;
                triangle[j]=water_at(p[0],p[2]);
            }
            std::array<WaterVertex,4> clipped{}; std::size_t count=0;
            for (std::size_t j=0; j<3; ++j) {
                const auto& a=triangle[j]; const auto& b=triangle[(j+1)%3];
                if (a.wet) clipped[count++]=a;
                if (a.wet!=b.wet) clipped[count++]=crossing(a,b);
            }
            if (count<3) continue;
            const auto base=static_cast<std::uint32_t>(result.terrain.vertices.size());
            for (std::size_t j=0; j<count; ++j) {
                const auto& v=clipped[j];
                result.terrain.vertices.push_back({{static_cast<float>(v.x),static_cast<float>(v.surface+.02),
                    static_cast<float>(v.z)},{0.F,1.F,0.F},static_cast<float>(v.depth)});
                result.terrain_visual.push_back(terrain::pack_terrain_visual(true,v.type,0.F,.5F));
            }
            for (std::uint32_t j=1; j+1<count; ++j)
                result.terrain.indices.insert(result.terrain.indices.end(),{base,base+j,base+j+1});
        }
    }
    if(include_water && (terrain::terrain_generator_is_blueprint(heightfield.config().generator_version) ||
        heightfield.config().generator_version==terrain::terrain_generator_new200k_version)) {
        result.continuous_water_surface=true;
        constexpr double water_offset=0.02;
        const auto waterways=heightfield.authored_waterways();
        const std::span<const terrain::TerrainAuthoredRiverPoint> main_channel =
            waterways.empty() ? std::span<const terrain::TerrainAuthoredRiverPoint>{} :
                waterways.front().centerline;
        for(const auto& waterway:waterways) {
            std::vector<OverviewWaterRibbonPoint> strip;
            std::uint32_t strip_cross_sections=8U;
            const auto flush=[&] {
                const auto count=append_water_strip(result.terrain,result.terrain_visual,
                    strip,heightfield,water_offset,strip_cross_sections,
                    !waterway.main_channel,main_channel,true,focus.x,focus.y);
                result.authored_river_segments+=count;
                if(!waterway.main_channel) result.authored_tributary_segments+=count;
                strip.clear();
            };
            for(std::size_t i=1;i<waterway.centerline.size();++i) {
                const auto& a=waterway.centerline[i-1U];const auto& b=waterway.centerline[i];
                double t0=0.0,t1=1.0;
                if(!clip_segment_to_bounds(a.world_x,a.world_z,b.world_x,b.world_z,
                    result.bounds,t0,t1)) {flush();continue;}
                const auto lerp=[](double x,double y,double t){return std::lerp(x,y,t);};
                const double x0=lerp(a.world_x,b.world_x,t0),z0=lerp(a.world_z,b.world_z,t0);
                const double x1=lerp(a.world_x,b.world_x,t1),z1=lerp(a.world_z,b.world_z,t1);
                // A centreline endpoint exactly on the coverage boundary can
                // clip to one point. It must not poison a continuous strip
                // with duplicate initial vertices and a zero tangent.
                if(std::hypot(x1-x0,z1-z0)<1.e-6)continue;
                // Optical depth and bank intersections must be independent of
                // camera focus. This sparse water-only mesh is cheap enough to
                // keep a fixed longitudinal lattice across the whole river.
                constexpr double step=16.0;
                // Keep one continuous strip across the near/far boundary.
                // Splitting here gave the shared cross-section two different
                // tangents, opening a visible transverse seam in curved rivers.
                const std::uint32_t cross_sections=8U;
                if(!strip.empty()&&cross_sections!=strip_cross_sections) {
                    if(std::hypot(strip.back().x-x0,strip.back().z-z0)>1.e-4)
                        strip.push_back({x0,z0,lerp(a.water_surface,b.water_surface,t0)+.02,
                            lerp(a.width,b.width,t0)});
                    flush();
                }
                strip_cross_sections=cross_sections;
                if(strip.empty()) strip.push_back({x0,z0,lerp(a.water_surface,b.water_surface,t0)+.02,
                    lerp(a.width,b.width,t0)});
                const double length=std::hypot(x1-x0,z1-z0);
                const auto subdivisions=std::max(1U,static_cast<std::uint32_t>(std::ceil(length/step)));
                for(std::uint32_t part=1U;part<=subdivisions;++part) {
                    const double local=static_cast<double>(part)/subdivisions;
                    const double x=lerp(x0,x1,local),z=lerp(z0,z1,local);
                    const double source_t=lerp(t0,t1,local);
                    strip.push_back({x,z,lerp(a.water_surface,b.water_surface,source_t)+.02,
                        lerp(a.width,b.width,source_t)});
                }
            }
            flush();
        }
        for(const auto& lake:heightfield.authored_lakes()) {
            if(lake.world_x+lake.major_radius<result.bounds.minimum_x||
                lake.world_x-lake.major_radius>result.bounds.maximum_x||
                lake.world_z+lake.major_radius<result.bounds.minimum_y||
                lake.world_z-lake.major_radius>result.bounds.maximum_y) continue;
            result.authored_lake_triangles+=append_lake_disc(result.terrain,
                result.terrain_visual,lake,lake.water_surface+.02,128U,
                heightfield,water_offset,16U);
        }
    }
    result.content_hash=0x5245534C414E4401ULL;
    result.content_hash=mix_u64(result.content_hash,heightfield.state_hash());
    result.content_hash=mix_u64(result.content_hash,result.core_vertex_count);
    result.content_hash=mix_u64(result.content_hash,include_water?1U:0U);
    for(const auto& vertex:result.terrain.vertices)
        for(const auto value:vertex.position)
            result.content_hash=mix_u64(result.content_hash,std::bit_cast<std::uint32_t>(value));
    return result;
}

RoadRenderMesh metro_continuous_water_surface(const MetroOverviewMesh& mesh) {
    RoadRenderMesh result;
    if(!mesh.continuous_water_surface) return result;
    if(mesh.core_vertex_count>mesh.terrain.vertices.size()||
        mesh.horizon_skirt_vertex_count>
            mesh.terrain.vertices.size()-mesh.core_vertex_count||
        mesh.core_index_count>mesh.terrain.indices.size()||
        mesh.horizon_skirt_index_count>
            mesh.terrain.indices.size()-mesh.core_index_count) return result;
    const auto first_vertex=mesh.core_vertex_count+mesh.horizon_skirt_vertex_count;
    const auto first_index=mesh.core_index_count+mesh.horizon_skirt_index_count;
    if(first_vertex>mesh.terrain_visual.size()) return result;
    const auto vertex_count=mesh.terrain.vertices.size()-first_vertex;
    const auto index_count=mesh.terrain.indices.size()-first_index;
    if(vertex_count==0U||index_count==0U||index_count%3U!=0U||
        mesh.terrain_visual.size()<mesh.terrain.vertices.size()||
        vertex_count>std::numeric_limits<std::uint32_t>::max()) return result;
    for(std::size_t index=first_index;index<mesh.terrain.indices.size();++index) {
        const auto source=static_cast<std::size_t>(mesh.terrain.indices[index]);
        if(source<first_vertex||source>=mesh.terrain.vertices.size()) return {};
    }
    result.vertices.reserve(vertex_count);
    result.structural_values.reserve(vertex_count);
    for(std::size_t index=first_vertex;index<mesh.terrain.vertices.size();++index) {
        const auto& source=mesh.terrain.vertices[index];
        bool near_water=false;
        terrain::WaterBodyType type=terrain::WaterBodyType::River;
        float proximity=0.0F,curvature=0.0F;
        terrain::unpack_terrain_visual(mesh.terrain_visual[index],near_water,type,
            proximity,curvature);
        if(!near_water) return {};
        RoadRenderVertex vertex{};
        std::copy(std::begin(source.position),std::end(source.position),
            std::begin(vertex.position));
        vertex.color[0]=0.07F;
        vertex.color[1]=0.22F;
        vertex.color[2]=0.40F;
        vertex.color[3]=1.0F;
        vertex.road_coordinates[0]=std::max(0.0F,source.water_depth);
        result.vertices.push_back(vertex);
        result.structural_values.push_back(type==terrain::WaterBodyType::Ocean?20U:
            type==terrain::WaterBodyType::Lake?22U:23U);
    }
    result.indices.reserve(index_count);
    for(std::size_t index=first_index;index<mesh.terrain.indices.size();++index)
        result.indices.push_back(static_cast<std::uint32_t>(
            static_cast<std::size_t>(mesh.terrain.indices[index])-first_vertex));
    return result;
}

MetroOverviewMesh build_metro_ground_fallback(
    const MetroGroundFootprint& footprint, double plane_y, double margin_m) {
    MetroOverviewMesh result;
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds) ||
        !std::isfinite(plane_y)) return result;
    const double safe_margin = std::isfinite(margin_m) ? std::max(0.0, margin_m) : 0.0;
    transport::RoadWorldPosition center{};
    for (const auto& corner : footprint.corners) {
        center.x += corner.x * 0.25;
        center.y += corner.y * 0.25;
    }
    result.bounds = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
        std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    const float y = static_cast<float>(plane_y);
    for (const auto& corner : footprint.corners) {
        const double dx = corner.x - center.x;
        const double dz = corner.y - center.y;
        const double length = std::hypot(dx, dz);
        const double scale = length > 1.0e-9 ? (length + safe_margin) / length : 1.0;
        const double x = center.x + dx * scale;
        const double z = center.y + dz * scale;
        result.terrain.vertices.push_back(
            {{static_cast<float>(x), y, static_cast<float>(z)}, {0.0F, 1.0F, 0.0F}});
        result.bounds.minimum_x = std::min(result.bounds.minimum_x, x);
        result.bounds.minimum_y = std::min(result.bounds.minimum_y, z);
        result.bounds.maximum_x = std::max(result.bounds.maximum_x, x);
        result.bounds.maximum_y = std::max(result.bounds.maximum_y, z);
    }
    // Footprint corners follow screen order: top-left, top-right,
    // bottom-right, bottom-left. Preserve their convex perspective shape so
    // no axis-aligned corner can rotate behind the camera and be clipped.
    result.terrain.indices = {0U, 1U, 3U, 1U, 2U, 3U};
    const auto visual = terrain::pack_terrain_visual(false,
        terrain::WaterBodyType::Lake, 1.0F, 0.5F);
    result.terrain_visual.assign(4U, visual);
    result.resolution = 2U;
    result.extent = std::max(result.bounds.maximum_x - result.bounds.minimum_x,
        result.bounds.maximum_y - result.bounds.minimum_y);
    result.core_vertex_count = result.terrain.vertices.size();
    result.core_index_count = result.terrain.indices.size();
    result.content_hash = 0x46414C4C4241434BULL;
    for (const auto& vertex : result.terrain.vertices) {
        for (const auto component : vertex.position)
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint32_t>(component));
    }
    return result;
}

} // namespace metroplex::graphics
