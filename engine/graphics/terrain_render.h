#pragma once

#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hydrology.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {

struct TerrainRenderVertex {
    float position[3]{};
};

struct TerrainRenderMesh {
    std::vector<TerrainRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct TerrainRenderPage {
    terrain::TerrainPageCoord id{};
    RoadRenderBounds bounds{};
    TerrainRenderMesh mesh;
    std::vector<std::uint8_t> visual_values;
    std::uint64_t source_version = 0;
};

struct TerrainRenderMetrics {
    std::size_t pages = 0;
    std::size_t pages_created = 0;
    std::size_t pages_destroyed = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t cpu_bytes = 0;
    std::size_t gpu_bytes = 0;
    std::size_t gpu_upload_bytes = 0;
    double mesh_generation_ms = 0.0;
};

class TerrainRenderPageCache {
public:
    const TerrainRenderMetrics& synchronize(const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot* hydrology = nullptr, std::uint32_t render_step = 0U);
    [[nodiscard]] std::span<const TerrainRenderPage* const> pages() const noexcept { return page_views_; }
    [[nodiscard]] const TerrainRenderMetrics& metrics() const noexcept { return metrics_; }

private:
    void publish_pages();
    std::unordered_map<terrain::TerrainPageCoord, TerrainRenderPage, terrain::TerrainPageCoordHash> pages_;
    std::vector<const TerrainRenderPage*> page_views_;
    TerrainRenderMetrics metrics_{};
};

struct TerrainPickResult {
    terrain::TerrainSampleStatus status = terrain::TerrainSampleStatus::NotResident;
    double world_x = 0.0;
    double world_z = 0.0;
    double height = 0.0;
    std::uint32_t iterations = 0;
};

[[nodiscard]] TerrainPickResult pick_projected_terrain(
    const terrain::TerrainHeightfield& heightfield,
    double projected_x,
    double projected_z,
    double camera_world_height,
    std::uint32_t max_iterations = 8U) noexcept;

[[nodiscard]] TerrainPickResult pick_terrain_ray(
    const terrain::TerrainHeightfield& heightfield,
    const double origin[3], const double direction[3],
    std::uint32_t max_iterations = 12U) noexcept;

} // namespace metroplex::graphics
