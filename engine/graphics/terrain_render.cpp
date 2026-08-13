#include "engine/graphics/terrain_render.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_set>

namespace metroplex::graphics {

const TerrainRenderMetrics& TerrainRenderPageCache::synchronize(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot* hydrology, std::uint32_t requested_step) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> active;
    active.reserve(heightfield.resident_pages().size());
    const auto resolution = heightfield.config().resolution;
    // The simulation keeps the full heightfield resolution for picking and
    // hydrology, but far terrain does not need one rendered vertex per sample.
    // Graphics quality may request a coarser visual step without changing
    // the authoritative heightfield.
    const std::uint32_t default_step = resolution >= 33U ? 2U : 1U;
    const std::uint32_t render_step = requested_step == 0U ? default_step : std::max(1U, requested_step);
    const std::uint32_t render_resolution = (resolution - 1U) / render_step + 1U;
    const auto spacing = heightfield.config().sample_spacing;
    const auto extent = heightfield.page_extent();
    for (const auto* source : heightfield.resident_pages()) {
        active.insert(source->coord);
        const auto found = pages_.find(source->coord);
        if (found != pages_.end() && found->second.source_version == source->version) continue;
        TerrainRenderPage page{};
        page.id = source->coord;
        page.source_version = source->version;
        page.bounds = {static_cast<double>(source->coord.x) * extent, static_cast<double>(source->coord.z) * extent,
            static_cast<double>(source->coord.x + 1) * extent, static_cast<double>(source->coord.z + 1) * extent};
        page.mesh.vertices.reserve(static_cast<std::size_t>(render_resolution) * render_resolution);
        page.visual_values.reserve(static_cast<std::size_t>(render_resolution) * render_resolution);
        page.mesh.indices.reserve(static_cast<std::size_t>(render_resolution - 1U) * (render_resolution - 1U) * 6U);
        for (std::uint32_t z = 0; z < render_resolution; ++z) {
            for (std::uint32_t x = 0; x < render_resolution; ++x) {
                const auto sample_x = std::min(x * render_step, resolution - 1U);
                const auto sample_z = std::min(z * render_step, resolution - 1U);
                const auto height = source->heights[static_cast<std::size_t>(sample_z) * resolution + sample_x];
                const float world_x = static_cast<float>(static_cast<double>(source->coord.x) * extent + sample_x * spacing);
                const float world_z = static_cast<float>(static_cast<double>(source->coord.z) * extent + sample_z * spacing);
                page.mesh.vertices.push_back({{world_x, height, world_z}});
                auto shade = static_cast<std::uint8_t>(10U + std::clamp(static_cast<int>(std::lround(height * 0.35f)) + 3, 0, 6));
                if (hydrology != nullptr) {
                    const auto global_x = static_cast<std::int64_t>(source->coord.x) * static_cast<std::int64_t>(resolution - 1U) + sample_x;
                    const auto global_z = static_cast<std::int64_t>(source->coord.z) * static_cast<std::int64_t>(resolution - 1U) + sample_z;
                    if (const auto* cell = hydrology->find(global_x, global_z)) {
                        if (cell->sink != terrain::HydrologySinkKind::Draining) shade = 31U;
                        else if (cell->accumulation >= hydrology->config().major_river_accumulation) shade = 30U;
                        else if (cell->accumulation >= hydrology->config().stream_accumulation) shade = 29U;
                    }
                }
                page.visual_values.push_back(shade);
            }
        }
        for (std::uint32_t z = 0; z + 1U < render_resolution; ++z) {
            for (std::uint32_t x = 0; x + 1U < render_resolution; ++x) {
                const auto a = z * render_resolution + x;
                const auto b = a + 1U;
                const auto c = a + render_resolution;
                const auto d = c + 1U;
                page.mesh.indices.insert(page.mesh.indices.end(), {a, c, b, b, c, d});
            }
        }
        pages_[source->coord] = std::move(page);
        const auto& created = pages_.at(source->coord);
        metrics_.gpu_upload_bytes += created.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            created.mesh.indices.size() * sizeof(std::uint32_t) + created.visual_values.size();
        ++metrics_.pages_created;
    }
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!active.contains(iterator->first)) { iterator = pages_.erase(iterator); ++metrics_.pages_destroyed; }
        else ++iterator;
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
    for (std::uint32_t iteration = 0; iteration < max_iterations; ++iteration) {
        const auto sample = heightfield.sample_height(projected_x, world_z);
        result.status = sample.status;
        result.iterations = iteration + 1U;
        if (!sample) return result;
        const double next = projected_z - sample.height * 0.03 * camera_world_height * 0.5;
        result.height = sample.height;
        if (std::abs(next - world_z) < 1.0e-6) { world_z = next; break; }
        world_z = next;
    }
    result.world_z = world_z;
    const auto final_sample = heightfield.sample_height(projected_x, world_z);
    result.status = final_sample.status;
    if (final_sample) result.height = final_sample.height;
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
