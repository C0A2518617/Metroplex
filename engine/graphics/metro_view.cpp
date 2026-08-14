#include "engine/graphics/metro_view.h"

#include "engine/terrain/hydrology.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace metroplex::graphics {
namespace {

std::uint64_t mix_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

bool major_road_profile(transport::RoadProfile profile) noexcept {
    return profile == transport::RoadProfile::Arterial || profile == transport::RoadProfile::HighCapacity ||
        profile == transport::RoadProfile::Collector;
}

void append_ribbon(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double half_width, std::uint8_t traffic) {
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 1.0e-6) || !(half_width > 0.0) || !std::isfinite(x0) || !std::isfinite(z0) ||
        !std::isfinite(x1) || !std::isfinite(z1)) return;
    const double nx = -dz / length * half_width;
    const double nz = dx / length * half_width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float y0f = static_cast<float>(y0 + 8.0);
    const float y1f = static_cast<float>(y1 + 8.0);
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), y0f, static_cast<float>(z0 - nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), y0f, static_cast<float>(z0 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), y1f, static_cast<float>(z1 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), y1f, static_cast<float>(z1 - nz)}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
}

void append_marker(RoadRenderMesh& mesh, double x, double z, double y, double half_size, std::uint8_t traffic) {
    if (!std::isfinite(x) || !std::isfinite(z) || !(half_size > 0.0)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x - half_size);
    const float right = static_cast<float>(x + half_size);
    const float top = static_cast<float>(z - half_size);
    const float bottom = static_cast<float>(z + half_size);
    const float yf = static_cast<float>(y + 12.0);
    mesh.vertices.push_back({{left, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, bottom}, {}});
    mesh.vertices.push_back({{left, yf, bottom}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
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
    return world_height_for_visible_width(metro_minimum_visible_width_m, aspect);
}

MetroZoomBand metro_zoom_band(double world_height, double aspect) noexcept {
    const auto width = visible_world_width(world_height, aspect);
    if (!(width > 0.0)) return MetroZoomBand::Close;
    if (width >= 50000.0) return MetroZoomBand::Metropolitan;
    if (width >= 15000.0) return MetroZoomBand::City;
    if (width >= 3000.0) return MetroZoomBand::District;
    if (width >= 500.0) return MetroZoomBand::Block;
    return MetroZoomBand::Close;
}

const char* metro_zoom_band_name(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Block: return "BLOCK";
    case MetroZoomBand::District: return "DISTRICT";
    case MetroZoomBand::City: return "CITY";
    case MetroZoomBand::Metropolitan: return "METRO";
    default: return "CLOSE";
    }
}

bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_buildings(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::Block;
}

bool metro_draw_local_roads(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_overview(MetroZoomBand band) noexcept {
    (void)band;
    return true;
}

double metro_overview_extent(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Close: return 8192.0;
    case MetroZoomBand::Block: return 16384.0;
    case MetroZoomBand::District: return 32768.0;
    case MetroZoomBand::City: return 131072.0;
    case MetroZoomBand::Metropolitan: return metro_overview_extent_m;
    }
    return 8192.0;
}

transport::RoadWorldPosition metro_overview_center(double camera_x, double camera_z, MetroZoomBand band) noexcept {
    if (!std::isfinite(camera_x)) camera_x = 0.0;
    if (!std::isfinite(camera_z)) camera_z = 0.0;
    const double snap = metro_overview_extent(band) * 0.25;
    return {std::round(camera_x / snap) * snap, std::round(camera_z / snap) * snap};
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

MetroOverviewMesh build_metro_overview(
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads,
    const rail::RailNetwork* rails,
    MetroZoomBand band,
    const terrain::WaterGeographySnapshot* water,
    transport::RoadWorldPosition center) {
    MetroOverviewMesh result;
    result.resolution = metro_overview_resolution;
    result.extent = metro_overview_extent(band);
    const auto cells = result.resolution - 1U;
    const double spacing = result.extent / static_cast<double>(cells);
    const double origin_x = center.x - result.extent * 0.5;
    const double origin_z = center.y - result.extent * 0.5;
    result.bounds = {origin_x, origin_z, origin_x + result.extent, origin_z + result.extent};
    result.terrain.vertices.reserve(static_cast<std::size_t>(result.resolution) * result.resolution);
    result.terrain_visual.reserve(static_cast<std::size_t>(result.resolution) * result.resolution);
    result.terrain.indices.reserve(static_cast<std::size_t>(cells) * cells * 6U);

    std::vector<float> heights(static_cast<std::size_t>(result.resolution) * result.resolution);
    const auto& config = heightfield.config();
    const double water_level = config.water_level;
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            auto height = terrain::overview_height(config, world_x, world_z);
            if (const auto resident = heightfield.sample_height(world_x, world_z);
                resident.status == terrain::TerrainSampleStatus::Resident) {
                height = static_cast<float>(resident.height);
            }
            heights[static_cast<std::size_t>(z) * result.resolution + x] = height;
        }
    }

    std::vector<std::uint32_t> accumulation(heights.size(), 1U);
    std::vector<int> downstream(heights.size(), -1);
    std::vector<std::uint32_t> flow_order;
    flow_order.reserve(heights.size());
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            flow_order.push_back(static_cast<std::uint32_t>(index));
            if (terrain::terrain_has_standing_water(config.fixture) &&
                heights[index] <= static_cast<float>(water_level)) continue;
            float best = heights[index];
            int best_index = -1;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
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
    std::sort(flow_order.begin(), flow_order.end(), [&](std::uint32_t left, std::uint32_t right) {
        if (heights[left] != heights[right]) return heights[left] > heights[right];
        return left < right;
    });
    for (const auto index : flow_order) {
        if (downstream[index] >= 0) accumulation[static_cast<std::size_t>(downstream[index])] += accumulation[index];
    }

    const bool draw_aggregate_overlay = band >= MetroZoomBand::City;
    const auto stream_threshold = draw_aggregate_overlay ? terrain::water_accumulation_threshold(
        config.fixture, terrain::HydrologyConfig{}, true) : std::numeric_limits<std::uint32_t>::max();
    const double sample_spacing = std::max(1.0e-9, config.sample_spacing);
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto height = heights[index];
            const auto gx = static_cast<std::int64_t>(std::floor(world_x / sample_spacing));
            auto classified = terrain::classify_water_sample(config.fixture, water_level, height,
                accumulation[index], stream_threshold, gx);
            if (water != nullptr && draw_aggregate_overlay) {
                const auto sampled = water->sample(world_x, world_z, sample_spacing);
                if (sampled.status == terrain::WaterSampleStatus::Water) {
                    classified.water = true;
                    classified.type = sampled.type;
                    classified.surface_level = static_cast<float>(sampled.surface_level);
                }
            }
            // The overview always remains under detailed terrain as a continuous
            // backdrop. A small vertical separation avoids depth fighting while
            // preserving the same large-scale shape at every zoom band.
            const float draw_height = (classified.water ? classified.surface_level : height) -
                metro_overview_depth_separation_m;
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
            result.terrain.vertices.push_back({
                {static_cast<float>(world_x), draw_height, static_cast<float>(world_z)},
                {nx, ny, nz}});
            std::uint8_t visual = terrain::pack_terrain_visual(false, terrain::WaterBodyType::Lake, 1.0F, curvature);
            if (classified.water) {
                visual = terrain::pack_terrain_visual(true, classified.type, 0.0F, curvature);
                ++result.water_cells;
            }
            result.terrain_visual.push_back(visual);
        }
    }
    for (std::uint32_t z = 0; z + 1U < result.resolution; ++z) {
        for (std::uint32_t x = 0; x + 1U < result.resolution; ++x) {
            const auto a = z * result.resolution + x;
            const auto b = a + 1U;
            const auto c = a + result.resolution;
            const auto d = c + 1U;
            result.terrain.indices.insert(result.terrain.indices.end(), {a, c, b, b, c, d});
        }
    }

    const auto width_class = metro_overview_width_class(band);
    const double highway_width = width_class == 2U ? 1200.0 : width_class == 1U ? 400.0 : 80.0;
    const double arterial_width = width_class == 2U ? 700.0 : width_class == 1U ? 220.0 : 40.0;
    const double collector_width = width_class == 2U ? 400.0 : width_class == 1U ? 120.0 : 28.0;
    const double rail_width = width_class == 2U ? 800.0 : width_class == 1U ? 280.0 : 50.0;
    const double station_size = width_class == 2U ? 1600.0 : width_class == 1U ? 600.0 : 120.0;
    std::vector<float> urban(heights.size(), 0.0f);
    if (roads != nullptr && draw_aggregate_overlay) {
        for (const auto& segment : roads->segments()) {
            const bool keep_major = major_road_profile(segment.profile);
            if (!keep_major && band >= MetroZoomBand::City) continue;
            const auto* from = roads->find_node(segment.from_node);
            const auto* to = roads->find_node(segment.to_node);
            if (from == nullptr || to == nullptr) continue;
            const auto points = transport::segment_centerline(segment, from->position, to->position);
            if (keep_major || band <= MetroZoomBand::District) {
                const double half = segment.profile == transport::RoadProfile::HighCapacity ? highway_width * 0.5 :
                    segment.profile == transport::RoadProfile::Arterial ? arterial_width * 0.5 : collector_width * 0.5;
                const std::uint8_t traffic = segment.profile == transport::RoadProfile::HighCapacity ? 3U :
                    segment.profile == transport::RoadProfile::Arterial ? 2U : 0U;
                for (std::size_t i = 1; i < points.size(); ++i) {
                    const auto h0 = terrain::overview_height(config, points[i - 1U].x, points[i - 1U].y);
                    const auto h1 = terrain::overview_height(config, points[i].x, points[i].y);
                    append_ribbon(result.overlay, points[i - 1U].x, points[i - 1U].y, h0, points[i].x, points[i].y, h1,
                        half, traffic);
                }
                if (keep_major) ++result.major_road_segments;
            }
            const float splat = segment.profile == transport::RoadProfile::HighCapacity ? 1.4f :
                segment.profile == transport::RoadProfile::Arterial ? 0.9f : 0.35f;
            for (const auto& point : points) {
                const auto ix = static_cast<std::int64_t>(std::llround((point.x - origin_x) / spacing));
                const auto iz = static_cast<std::int64_t>(std::llround((point.y - origin_z) / spacing));
                if (ix < 0 || iz < 0 || ix >= static_cast<std::int64_t>(result.resolution) ||
                    iz >= static_cast<std::int64_t>(result.resolution)) continue;
                urban[static_cast<std::size_t>(iz) * result.resolution + static_cast<std::size_t>(ix)] += splat;
            }
        }
    }

    if (draw_aggregate_overlay) {
        for (std::uint32_t z = 0; z < result.resolution; ++z) {
            for (std::uint32_t x = 0; x < result.resolution; ++x) {
                const auto index = static_cast<std::size_t>(z) * result.resolution + x;
                if ((result.terrain_visual[index] >> 6) != 0U) continue;
                const double world_x = origin_x + static_cast<double>(x) * spacing;
                const double world_z = origin_z + static_cast<double>(z) * spacing;
                const double radius = std::hypot(world_x, world_z);
                urban[index] += static_cast<float>(1.15 * std::exp(-(radius * radius) / (2500.0 * 2500.0)));
                urban[index] += static_cast<float>(0.40 * std::exp(-(radius * radius) / (9000.0 * 9000.0)));
                if (urban[index] < 0.55f) continue;
                const std::uint8_t traffic = urban[index] >= 1.6f ? 3U : urban[index] >= 0.95f ? 2U : 1U;
                const double half = spacing * (traffic == 3U ? 0.46 : 0.38);
                append_marker(result.overlay, world_x, world_z, heights[index], half, traffic);
                ++result.urban_cells;
            }
        }
    }

    if (rails != nullptr && draw_aggregate_overlay) {
        for (const auto& edge : rails->edges()) {
            if (!edge.enabled || edge.elevation_mode == rail::RailElevationMode::Underground) continue;
            const auto from = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.from; });
            const auto to = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.to; });
            if (from == rails->nodes().end() || to == rails->nodes().end()) continue;
            append_ribbon(result.overlay, from->x, from->z, from->elevation, to->x, to->z, to->elevation,
                rail_width * 0.5, 21U);
            ++result.rail_edges;
        }
        for (const auto& station : rails->stations()) {
            append_marker(result.overlay, station.x, station.z, station.elevation, station_size * 0.5, 255U);
        }
    }

    result.content_hash = 0x4D4554524F564CULL;
    result.content_hash = mix_u64(result.content_hash, config.seed);
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(config.fixture));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(band));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(width_class));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.x)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.y)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.water_cells));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.urban_cells));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.major_road_segments));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.rail_edges));
    if (roads != nullptr) result.content_hash = mix_u64(result.content_hash, roads->state_hash());
    if (rails != nullptr) result.content_hash = mix_u64(result.content_hash, rails->state_hash());
    if (water != nullptr) result.content_hash = mix_u64(result.content_hash, water->state_hash());
    return result;
}

} // namespace metroplex::graphics
