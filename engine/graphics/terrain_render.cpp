#include "engine/graphics/terrain_render.h"

#include "engine/terrain/hydrology.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {
namespace {
std::uint64_t mix_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::int32_t align_down(std::int32_t value, std::uint32_t tile) noexcept {
    const auto size = static_cast<std::int32_t>(std::max(1U, tile));
    auto quotient = value / size;
    if (value < 0 && value % size != 0) --quotient;
    return quotient * size;
}

float sample_world_height(const terrain::TerrainHeightfield& heightfield, std::int64_t global_x,
    std::int64_t global_z) noexcept {
    const double spacing = heightfield.config().sample_spacing;
    const double world_x = static_cast<double>(global_x) * spacing;
    const double world_z = static_cast<double>(global_z) * spacing;
    if (const auto sample = heightfield.sample_height(world_x, world_z);
        sample.status == terrain::TerrainSampleStatus::Resident) {
        return static_cast<float>(sample.height);
    }
    return heightfield.sample_generated_height(world_x, world_z);
}

terrain::WaterClassification query_authoritative_water(const terrain::TerrainHeightfield& heightfield,
    std::int64_t global_x, std::int64_t global_z, const terrain::HydrologySnapshot* hydrology,
    const terrain::WaterGeographySnapshot* water) noexcept {
    if (water != nullptr && water->covers(global_x, global_z)) {
        if (const auto* cell = water->find(global_x, global_z)) {
            return {true, cell->type, cell->surface_level};
        }
        return {};
    }
    float height = sample_world_height(heightfield, global_x, global_z);
    std::uint64_t accumulation = 0;
    auto stream = terrain::HydrologyConfig{}.stream_accumulation;
    if (hydrology != nullptr) {
        stream = hydrology->config().stream_accumulation;
        if (const auto* cell = hydrology->find(global_x, global_z); cell != nullptr && cell->valid) {
            accumulation = cell->accumulation;
            height = cell->height;
        }
    }
    return terrain::classify_water_sample(heightfield.config().fixture, heightfield.config().water_level,
        height, accumulation, stream, global_x);
}

std::uint8_t encode_terrain_sample(const terrain::TerrainHeightfield& heightfield, const terrain::TerrainPage& source,
    std::uint32_t sample_x, std::uint32_t sample_z, const terrain::HydrologySnapshot* hydrology,
    const terrain::WaterGeographySnapshot* water) {
    const auto resolution = source.resolution;
    const auto stride = static_cast<std::int64_t>(resolution - 1U);
    const auto origin_x = static_cast<std::int64_t>(source.coord.x) * stride;
    const auto origin_z = static_cast<std::int64_t>(source.coord.z) * stride;
    const auto gx = origin_x + static_cast<std::int64_t>(sample_x);
    const auto gz = origin_z + static_cast<std::int64_t>(sample_z);
    const auto height = sample_world_height(heightfield, gx, gz);
    const auto n = sample_world_height(heightfield, gx, gz - 1);
    const auto s = sample_world_height(heightfield, gx, gz + 1);
    const auto w = sample_world_height(heightfield, gx - 1, gz);
    const auto e = sample_world_height(heightfield, gx + 1, gz);
    const float curvature = std::clamp((height - (n + s + w + e) * 0.25F) / 1.5F + 0.5F, 0.0F, 1.0F);
    constexpr int search_radius = 8;
    int water_distance = search_radius + 1;
    terrain::WaterBodyType water_type = terrain::WaterBodyType::Lake;
    for (int radius = 0; radius <= search_radius; ++radius) {
        for (int dz = -radius; dz <= radius; ++dz) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                const auto classified = query_authoritative_water(heightfield, gx + dx, gz + dz, hydrology, water);
                if (!classified.water) continue;
                water_distance = radius;
                water_type = classified.type;
                dz = radius;
                break;
            }
        }
        if (water_distance <= search_radius) break;
    }
    const bool near_water = water_distance <= search_radius;
    const float proximity = near_water ? static_cast<float>(water_distance) / static_cast<float>(search_radius) : 1.0F;
    return terrain::pack_terrain_visual(near_water, water_type, proximity, curvature);
}

void append_terrain_source_mesh(TerrainRenderPage& dest, const terrain::TerrainHeightfield& heightfield,
    const terrain::TerrainPage& source, double extent, double spacing, std::uint32_t render_step,
    const terrain::HydrologySnapshot* hydrology, const terrain::WaterGeographySnapshot* water) {
    const auto resolution = source.resolution;
    const std::uint32_t step = std::max(1U, render_step);
    const std::uint32_t render_resolution = (resolution - 1U) / step + 1U;
    const auto vertex_offset = static_cast<std::uint32_t>(dest.mesh.vertices.size());
    dest.mesh.vertices.reserve(dest.mesh.vertices.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    dest.visual_values.reserve(dest.visual_values.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    dest.mesh.indices.reserve(dest.mesh.indices.size() +
        static_cast<std::size_t>(render_resolution - 1U) * (render_resolution - 1U) * 6U);
    const auto stride = static_cast<std::int64_t>(resolution - 1U);
    const auto origin_x = static_cast<std::int64_t>(source.coord.x) * stride;
    const auto origin_z = static_cast<std::int64_t>(source.coord.z) * stride;
    const float inv_span = static_cast<float>(1.0 / std::max(1.0e-6, 2.0 * spacing * static_cast<double>(step)));
    for (std::uint32_t z = 0; z < render_resolution; ++z) {
        for (std::uint32_t x = 0; x < render_resolution; ++x) {
            const auto sample_x = std::min(x * step, resolution - 1U);
            const auto sample_z = std::min(z * step, resolution - 1U);
            const auto gx = origin_x + static_cast<std::int64_t>(sample_x);
            const auto gz = origin_z + static_cast<std::int64_t>(sample_z);
            const auto height = source.heights[static_cast<std::size_t>(sample_z) * resolution + sample_x];
            const float world_x = static_cast<float>(static_cast<double>(source.coord.x) * extent + sample_x * spacing);
            const float world_z = static_cast<float>(static_cast<double>(source.coord.z) * extent + sample_z * spacing);
            const float west = sample_world_height(heightfield, gx - static_cast<std::int64_t>(step), gz);
            const float east = sample_world_height(heightfield, gx + static_cast<std::int64_t>(step), gz);
            const float north = sample_world_height(heightfield, gx, gz - static_cast<std::int64_t>(step));
            const float south = sample_world_height(heightfield, gx, gz + static_cast<std::int64_t>(step));
            const float dx = (east - west) * inv_span;
            const float dz = (south - north) * inv_span;
            const float inv = 1.0F / std::max(1.0e-5F, std::sqrt(dx * dx + 1.0F + dz * dz));
            dest.mesh.vertices.push_back({{world_x, height, world_z}, {-dx * inv, inv, -dz * inv}});
            dest.visual_values.push_back(encode_terrain_sample(heightfield, source, sample_x, sample_z, hydrology, water));
        }
    }
    for (std::uint32_t z = 0; z + 1U < render_resolution; ++z) {
        for (std::uint32_t x = 0; x + 1U < render_resolution; ++x) {
            const auto a = vertex_offset + z * render_resolution + x;
            const auto b = a + 1U;
            const auto c = a + render_resolution;
            const auto d = c + 1U;
            dest.mesh.indices.insert(dest.mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
}

std::uint64_t local_water_content(const terrain::TerrainHeightfield&, terrain::TerrainPageCoord tile,
    std::uint32_t tile_size, const terrain::HydrologySnapshot* hydrology, const terrain::WaterGeographySnapshot* water) {
    std::uint64_t hash = 0x4C4F43414C574154ULL;
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(tile.x)));
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(tile.z)));
    hash = mix_u64(hash, tile_size);
    if (hydrology != nullptr) hash = mix_u64(hash, hydrology->state_hash());
    if (water != nullptr) hash = mix_u64(hash, water->state_hash());
    return hash;
}

void append_terrain_source_visual(std::vector<std::uint8_t>& dest, const terrain::TerrainHeightfield& heightfield,
    const terrain::TerrainPage& source, std::uint32_t render_step, const terrain::HydrologySnapshot* hydrology,
    const terrain::WaterGeographySnapshot* water) {
    const auto resolution = source.resolution;
    const std::uint32_t step = std::max(1U, render_step);
    const std::uint32_t render_resolution = (resolution - 1U) / step + 1U;
    dest.reserve(dest.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    for (std::uint32_t z = 0; z < render_resolution; ++z) {
        for (std::uint32_t x = 0; x < render_resolution; ++x) {
            const auto sample_x = std::min(x * step, resolution - 1U);
            const auto sample_z = std::min(z * step, resolution - 1U);
            dest.push_back(encode_terrain_sample(heightfield, source, sample_x, sample_z, hydrology, water));
        }
    }
}

std::uint64_t water_page_content(const terrain::TerrainHeightfield& heightfield, terrain::TerrainPageCoord coord,
    const terrain::HydrologySnapshot& hydrology, const terrain::WaterGeographySnapshot* water) {
    const auto* source = heightfield.find_page(coord);
    if (source == nullptr) return 0;
    std::uint64_t hash = 0x5750474552454E44ULL;
    hash = mix_u64(hash, source->version);
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)));
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.z)));
    if (water != nullptr) hash = mix_u64(hash, water->state_hash());
    else hash = mix_u64(hash, hydrology.state_hash());
    return hash;
}

std::uint8_t water_traffic_for_type(terrain::WaterBodyType type) noexcept {
    if (type == terrain::WaterBodyType::Ocean) return water_traffic_ocean;
    if (type == terrain::WaterBodyType::River) return water_traffic_river;
    return water_traffic_lake;
}
} // namespace

std::uint32_t terrain_zoom_visual_step(std::uint32_t quality_step, double world_height) noexcept {
    const auto base = std::max(1U, quality_step == 0U ? 2U : quality_step);
    if (!std::isfinite(world_height)) return base;
    if (world_height >= 96.0) return std::max(base, 8U);
    if (world_height >= 48.0) return std::max(base, 4U);
    return base;
}

std::uint32_t terrain_zoom_tile_size(double world_height) noexcept {
    if (!std::isfinite(world_height)) return 1U;
    if (world_height >= 96.0) return 4U;
    if (world_height >= 48.0) return 2U;
    return 1U;
}

std::uint32_t camera_residency_radius(double world_height, double page_extent, double aspect,
    std::uint32_t minimum_radius, std::uint32_t maximum_radius) noexcept {
    if (minimum_radius == 0U) minimum_radius = 1U;
    if (maximum_radius < minimum_radius) maximum_radius = minimum_radius;
    if (!std::isfinite(world_height) || !std::isfinite(page_extent) || page_extent <= 0.0 ||
        !std::isfinite(aspect) || aspect <= 0.0) return minimum_radius;
    const auto view_radius = std::hypot(world_height * 0.5 * aspect, world_height * 0.5);
    const auto required = static_cast<std::uint32_t>(std::ceil(view_radius / page_extent)) + 1U;
    return std::clamp(required, minimum_radius, maximum_radius);
}

const TerrainRenderMetrics& TerrainRenderPageCache::synchronize(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot* hydrology, std::uint32_t requested_step, std::uint32_t tile_size,
    std::uint32_t max_rebuilds, const terrain::WaterGeographySnapshot* water) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    const auto resolution = heightfield.config().resolution;
    const std::uint32_t default_step = resolution >= 33U ? 2U : 1U;
    const std::uint32_t render_step = requested_step == 0U ? default_step : std::max(1U, requested_step);
    tile_size = std::max(1U, tile_size);
    const auto spacing = heightfield.config().sample_spacing;
    const auto extent = heightfield.page_extent();
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> tiles;
    tiles.reserve(heightfield.resident_pages().size());
    for (const auto* source : heightfield.resident_pages()) {
        tiles.insert({align_down(source->coord.x, tile_size), align_down(source->coord.z, tile_size)});
    }
    std::uint32_t rebuilt = 0;
    for (const auto tile : tiles) {
        std::uint64_t geometry = 0x54494C4547454F4DULL;
        geometry = mix_u64(geometry, render_step);
        geometry = mix_u64(geometry, tile_size);
        const auto visual = local_water_content(heightfield, tile, tile_size, hydrology, water);
        RoadRenderBounds bounds{
            static_cast<double>(tile.x) * extent, static_cast<double>(tile.z) * extent,
            static_cast<double>(tile.x + static_cast<std::int32_t>(tile_size)) * extent,
            static_cast<double>(tile.z + static_cast<std::int32_t>(tile_size)) * extent};
        bool any_source = false;
        for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
            for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                const terrain::TerrainPageCoord coord{tile.x + static_cast<std::int32_t>(dx), tile.z + static_cast<std::int32_t>(dz)};
                const auto* source = heightfield.find_page(coord);
                geometry = mix_u64(geometry, source == nullptr ? 0U : source->version);
                if (source != nullptr) any_source = true;
            }
        }
        const auto content = mix_u64(geometry, visual);
        if (!any_source) continue;
        const auto found = pages_.find(tile);
        if (found != pages_.end() && found->second.source_version == content &&
            found->second.visual_step == render_step && found->second.tile_size == tile_size) continue;
        if (max_rebuilds != 0U && rebuilt >= max_rebuilds) continue;
        if (found != pages_.end() && found->second.geometry_version == geometry &&
            found->second.visual_step == render_step && found->second.tile_size == tile_size &&
            !found->second.mesh.vertices.empty()) {
            auto& page = found->second;
            page.visual_values.clear();
            for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
                for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                    const terrain::TerrainPageCoord coord{tile.x + static_cast<std::int32_t>(dx), tile.z + static_cast<std::int32_t>(dz)};
                    const auto* source = heightfield.find_page(coord);
                    if (source == nullptr) continue;
                    append_terrain_source_visual(page.visual_values, heightfield, *source, render_step, hydrology, water);
                }
            }
            if (page.visual_values.size() == page.mesh.vertices.size()) {
                page.source_version = content;
                page.visual_version = visual;
                metrics_.gpu_upload_bytes += page.visual_values.size();
                ++metrics_.pages_updated;
                ++rebuilt;
                continue;
            }
        }
        TerrainRenderPage page{};
        page.id = tile;
        page.source_version = content;
        page.geometry_version = geometry;
        page.visual_version = visual;
        page.visual_step = render_step;
        page.tile_size = tile_size;
        page.bounds = bounds;
        for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
            for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                const terrain::TerrainPageCoord coord{tile.x + static_cast<std::int32_t>(dx), tile.z + static_cast<std::int32_t>(dz)};
                const auto* source = heightfield.find_page(coord);
                if (source == nullptr) continue;
                append_terrain_source_mesh(page, heightfield, *source, extent, spacing, render_step, hydrology, water);
            }
        }
        pages_[tile] = std::move(page);
        const auto& created = pages_.at(tile);
        metrics_.gpu_upload_bytes += created.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            created.mesh.indices.size() * sizeof(std::uint32_t) + created.visual_values.size();
        ++metrics_.pages_created;
        ++rebuilt;
    }
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!tiles.contains(iterator->first) || iterator->second.tile_size != tile_size) {
            iterator = pages_.erase(iterator);
            ++metrics_.pages_destroyed;
        } else ++iterator;
    }
    publish_pages();
    metrics_.pages = pages_.size();
    for (const auto* page : page_views_) {
        metrics_.vertices += page->mesh.vertices.size(); metrics_.indices += page->mesh.indices.size();
        metrics_.cpu_bytes += page->mesh.vertices.capacity() * sizeof(TerrainRenderVertex) +
            page->mesh.indices.capacity() * sizeof(std::uint32_t) + page->visual_values.capacity();
        metrics_.gpu_bytes += page->mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            page->mesh.indices.size() * sizeof(std::uint32_t) + page->visual_values.size();
    }
    metrics_.mesh_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

namespace {
RoadRenderMesh make_water_page_mesh(const terrain::TerrainHeightfield& heightfield,
    terrain::TerrainPageCoord coord, const terrain::HydrologySnapshot& hydrology,
    const terrain::WaterGeographySnapshot* water) {
    RoadRenderMesh mesh;
    const auto* page = heightfield.find_page(coord);
    if (page == nullptr || page->resolution < 2U) return mesh;
    const auto spacing = heightfield.config().sample_spacing;
    const auto stride = static_cast<std::int64_t>(page->resolution - 1U);
    const auto min_x = static_cast<std::int64_t>(coord.x) * stride;
    const auto min_z = static_cast<std::int64_t>(coord.z) * stride;
    const auto max_x = min_x + stride;
    const auto max_z = min_z + stride;
    const auto& config = heightfield.config();
    const auto stream = hydrology.cells().empty() ? terrain::HydrologyConfig{}.stream_accumulation :
        hydrology.config().stream_accumulation;
    struct WaterSample {
        std::int64_t x = 0;
        std::int64_t z = 0;
        float level = 0.0F;
        bool river = false;
        std::uint8_t traffic = water_traffic_lake;
    };
    std::vector<WaterSample> samples;
    samples.reserve(static_cast<std::size_t>(stride) * static_cast<std::size_t>(stride));
    if (water != nullptr) {
        for (const auto& cell : water->cells()) {
            if (cell.global_x < min_x || cell.global_x >= max_x || cell.global_z < min_z || cell.global_z >= max_z) continue;
            samples.push_back({cell.global_x, cell.global_z, cell.surface_level,
                cell.type == terrain::WaterBodyType::River, water_traffic_for_type(cell.type)});
        }
    } else {
        for (std::uint32_t z = 0; z + 1U < page->resolution; ++z) {
            for (std::uint32_t x = 0; x + 1U < page->resolution; ++x) {
                const auto gx = min_x + static_cast<std::int64_t>(x);
                const auto gz = min_z + static_cast<std::int64_t>(z);
                float height = page->heights[static_cast<std::size_t>(z) * page->resolution + x];
                std::uint64_t accumulation = 0;
                if (const auto* cell = hydrology.find(gx, gz); cell != nullptr && cell->valid) {
                    accumulation = cell->accumulation;
                    height = cell->height;
                }
                const auto classified = terrain::classify_water_sample(config.fixture, config.water_level,
                    height, accumulation, stream, gx);
                if (!classified.water) continue;
                samples.push_back({gx, gz, classified.surface_level,
                    classified.type == terrain::WaterBodyType::River, water_traffic_for_type(classified.type)});
            }
        }
    }
    std::sort(samples.begin(), samples.end(), [](const WaterSample& left, const WaterSample& right) {
        if (left.z != right.z) return left.z < right.z;
        if (left.x != right.x) return left.x < right.x;
        return left.river && !right.river;
    });
    samples.erase(std::unique(samples.begin(), samples.end(), [](const WaterSample& left, const WaterSample& right) {
        return left.x == right.x && left.z == right.z;
    }), samples.end());
    std::int64_t last_x = std::numeric_limits<std::int64_t>::min();
    std::int64_t last_z = std::numeric_limits<std::int64_t>::min();
    float last_level = 0.0F;
    std::uint32_t last_base = 0U;
    std::uint8_t last_traffic = 0U;
    for (const auto& sample : samples) {
        const float x = static_cast<float>(static_cast<double>(sample.x) * spacing);
        const float z = static_cast<float>(static_cast<double>(sample.z) * spacing);
        const float y = sample.level;
        if (sample.z == last_z && sample.x == last_x + 1 && sample.traffic == last_traffic &&
            std::abs(sample.level - last_level) <= 0.001F && last_base + 2U < mesh.vertices.size()) {
            mesh.vertices[last_base + 1U].position[0] = x + static_cast<float>(spacing);
            mesh.vertices[last_base + 2U].position[0] = x + static_cast<float>(spacing);
            last_x = sample.x;
            continue;
        }
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {0.07F, 0.22F, 0.40F, 0.94F}});
        mesh.vertices.push_back({{x + static_cast<float>(spacing), y, z}, {0.07F, 0.22F, 0.40F, 0.94F}});
        mesh.vertices.push_back({{x + static_cast<float>(spacing), y, z + static_cast<float>(spacing)}, {0.07F, 0.22F, 0.40F, 0.94F}});
        mesh.vertices.push_back({{x, y, z + static_cast<float>(spacing)}, {0.07F, 0.22F, 0.40F, 0.94F}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
        mesh.structural_values.insert(mesh.structural_values.end(), 4U, sample.traffic);
        last_x = sample.x;
        last_z = sample.z;
        last_level = sample.level;
        last_base = base;
        last_traffic = sample.traffic;
    }
    return mesh;
}
} // namespace

const WaterRenderMetrics& WaterRenderPageCache::upsert(const terrain::TerrainHeightfield& heightfield,
    terrain::TerrainPageCoord coord, const terrain::HydrologySnapshot& hydrology,
    const terrain::WaterGeographySnapshot* water) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    const auto* source = heightfield.find_page(coord);
    if (source == nullptr) return retain(heightfield);
    const auto extent = heightfield.page_extent();
    const auto content = water_page_content(heightfield, coord, hydrology, water);
    const auto existing = pages_.find(coord);
    if (existing != pages_.end() && existing->second.source_version == content) {
        publish_pages();
        metrics_.pages = pages_.size();
        metrics_.vertices = existing->second.mesh.vertices.size();
        metrics_.indices = existing->second.mesh.indices.size();
        metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }
    const bool created = existing == pages_.end();
    auto& page = pages_[coord];
    page.id = coord;
    page.source_version = content;
    page.bounds = {static_cast<double>(coord.x) * extent, static_cast<double>(coord.z) * extent,
        static_cast<double>(coord.x + 1) * extent, static_cast<double>(coord.z + 1) * extent};
    page.mesh = make_water_page_mesh(heightfield, coord, hydrology, water);
    page.traffic_values = page.mesh.structural_values;
    if (page.traffic_values.size() != page.mesh.vertices.size()) {
        page.traffic_values.assign(page.mesh.vertices.size(), water_traffic_lake);
    }
    if (created) ++metrics_.pages_created;
    else ++metrics_.pages_updated;
    publish_pages();
    metrics_.pages = pages_.size();
    metrics_.vertices = page.mesh.vertices.size();
    metrics_.indices = page.mesh.indices.size();
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

const WaterRenderMetrics& WaterRenderPageCache::retain(const terrain::TerrainHeightfield& heightfield) {
    metrics_ = {};
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> active;
    active.reserve(heightfield.resident_pages().size());
    for (const auto* page : heightfield.resident_pages()) active.insert(page->coord);
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!active.contains(iterator->first)) {
            iterator = pages_.erase(iterator);
            ++metrics_.pages_destroyed;
        } else ++iterator;
    }
    publish_pages();
    metrics_.pages = pages_.size();
    for (const auto* page : page_views_) {
        metrics_.vertices += page->mesh.vertices.size();
        metrics_.indices += page->mesh.indices.size();
    }
    return metrics_;
}

const WaterRenderMetrics& WaterRenderPageCache::rebuild_resident(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot& hydrology, const terrain::WaterGeographySnapshot* water) {
    const auto start = std::chrono::steady_clock::now();
    std::size_t created = 0;
    std::size_t updated = 0;
    const auto resident = heightfield.resident_pages();
    std::vector<terrain::TerrainPageCoord> coords;
    coords.reserve(resident.size());
    for (const auto* source : resident) coords.push_back(source->coord);
    for (const auto coord : coords) {
        const auto metrics = upsert(heightfield, coord, hydrology, water);
        created += metrics.pages_created;
        updated += metrics.pages_updated;
    }
    retain(heightfield);
    metrics_.pages_created = created;
    metrics_.pages_updated = updated;
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

void WaterRenderPageCache::publish_pages() {
    page_views_.clear();
    page_views_.reserve(pages_.size());
    std::vector<terrain::TerrainPageCoord> ids;
    ids.reserve(pages_.size());
    for (const auto& [id, page] : pages_) { (void)page; ids.push_back(id); }
    std::sort(ids.begin(), ids.end(), [](auto left, auto right) {
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    for (const auto id : ids) page_views_.push_back(&pages_.at(id));
}

void TerrainRenderPageCache::publish_pages() {
    page_views_.clear(); page_views_.reserve(pages_.size());
    std::vector<terrain::TerrainPageCoord> ids; ids.reserve(pages_.size());
    for (const auto& [id, page] : pages_) { (void)page; ids.push_back(id); }
    std::sort(ids.begin(), ids.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    for (const auto id : ids) page_views_.push_back(&pages_.at(id));
}

TerrainPickResult pick_projected_terrain(const terrain::TerrainHeightfield& heightfield, double projected_x,
    double projected_z, double camera_world_height, std::uint32_t max_iterations) noexcept {
    TerrainPickResult result{terrain::TerrainSampleStatus::InvalidCoordinate, projected_x, projected_z, 0.0, 0U};
    if (!std::isfinite(projected_x) || !std::isfinite(projected_z) || !std::isfinite(camera_world_height) ||
        camera_world_height <= 0.0 || max_iterations == 0U) return result;
    double world_z = projected_z;
    double last_resident_z = projected_z;
    double last_resident_height = 0.0;
    bool had_resident = false;
    const double step_limit = std::max(1.0, heightfield.page_extent() * 0.5);
    for (std::uint32_t iteration = 0; iteration < max_iterations; ++iteration) {
        const auto sample = heightfield.sample_height(projected_x, world_z);
        result.iterations = iteration + 1U;
        if (!sample) {
            if (!had_resident) {
                result.status = sample.status;
                return result;
            }
            break;
        }
        had_resident = true;
        last_resident_z = world_z;
        last_resident_height = sample.height;
        result.status = sample.status;
        result.height = sample.height;
        const double delta = std::clamp(sample.height * 0.03 * camera_world_height * 0.5, -step_limit, step_limit);
        const double next = projected_z - delta;
        if (std::abs(next - world_z) < 1.0e-6) { world_z = next; break; }
        world_z = next;
    }
    result.world_z = had_resident ? last_resident_z : world_z;
    const auto final_sample = heightfield.sample_height(projected_x, result.world_z);
    if (final_sample) {
        result.status = final_sample.status;
        result.height = final_sample.height;
    } else if (had_resident) {
        result.status = terrain::TerrainSampleStatus::Resident;
        result.world_z = last_resident_z;
        result.height = last_resident_height;
    } else {
        result.status = final_sample.status;
    }
    return result;
}

TerrainPickResult pick_terrain_ray(const terrain::TerrainHeightfield& heightfield,
    const double origin[3], const double direction[3], std::uint32_t max_iterations) noexcept {
    TerrainPickResult result{};
    result.status = terrain::TerrainSampleStatus::InvalidCoordinate;
    if (origin == nullptr || direction == nullptr || max_iterations == 0U) return result;
    result.world_x = origin[0]; result.world_z = origin[2];
    if (!std::isfinite(origin[0]) ||
        !std::isfinite(origin[1]) || !std::isfinite(origin[2]) || !std::isfinite(direction[0]) ||
        !std::isfinite(direction[1]) || !std::isfinite(direction[2]) || std::abs(direction[1]) <= 1.0e-9) return result;
    double distance = std::max(0.0, -origin[1] / direction[1]);
    for (std::uint32_t iteration = 0; iteration < max_iterations; ++iteration) {
        const double x = origin[0] + direction[0] * distance;
        const double z = origin[2] + direction[2] * distance;
        const auto sample = heightfield.sample_height(x, z);
        result.status = sample.status; result.iterations = iteration + 1U;
        if (!sample) return result;
        const double next = (sample.height - origin[1]) / direction[1];
        if (!std::isfinite(next) || next < 0.0) return result;
        result.world_x = origin[0] + direction[0] * next;
        result.world_z = origin[2] + direction[2] * next;
        result.height = sample.height;
        if (std::abs(next - distance) < 1.0e-6) { distance = next; break; }
        distance = next;
    }
    const auto final_sample = heightfield.sample_height(result.world_x, result.world_z);
    result.status = final_sample.status;
    if (final_sample) result.height = final_sample.height;
    return result;
}

} // namespace metroplex::graphics
