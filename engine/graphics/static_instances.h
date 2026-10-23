#pragma once

#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/road_render.h"

#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

struct StaticInstancePrototype {
    std::uint32_t id = 0;
    std::uint16_t material_id = 0;
    float bounds_radius = 1.0F;
};

struct StaticInstanceBatchKey {
    std::uint32_t prototype_id = 0;
    std::uint16_t material_id = 0;
    std::uint8_t lod = 0;
    std::uint32_t page_id = 0; // Renderer partitions updates by source page.

    [[nodiscard]] bool operator==(const StaticInstanceBatchKey& other) const noexcept {
        return prototype_id == other.prototype_id && material_id == other.material_id && lod == other.lod && page_id == other.page_id;
    }
};

struct StaticInstanceBatchKeyHash {
    [[nodiscard]] std::size_t operator()(const StaticInstanceBatchKey& key) const noexcept {
        return (static_cast<std::size_t>(key.prototype_id) << 20) ^
            (static_cast<std::size_t>(key.material_id) << 8) ^ static_cast<std::size_t>(key.lod) ^ (static_cast<std::size_t>(key.page_id) * 0x9e3779b9U);
    }
};

struct StaticInstanceCulling {
    double center_x = 0.0;
    double center_y = 0.0;
    double half_width = 1.0e9;
    double half_height = 1.0e9;
    double yaw = 0.0;
    double pitch = 0.0;
    double max_distance = 1.0e9;
    bool filter_instances = false;
};

struct StaticInstanceDrawBatch {
    StaticInstanceBatchKey key{};
    std::vector<BuildingGpuInstance> instances;
    std::uint32_t instance_count = 0;
    RoadRenderBounds bounds{};
    std::uint64_t content_hash = 0;
    bool dirty = true;
};

struct StaticInstanceUpdate {
    std::vector<StaticInstanceDrawBatch> batches;
    std::size_t total_instances = 0;
    std::size_t visible_instances = 0;
    std::size_t culled_instances = 0;
    std::size_t dirty_batches = 0;
    std::size_t unchanged_batches = 0;
    std::size_t upload_bytes = 0;
};

[[nodiscard]] bool static_bounds_visible(const RoadRenderBounds& bounds, const StaticInstanceCulling& culling) noexcept;

[[nodiscard]] StaticInstanceUpdate build_static_instance_update(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets,
    std::span<const StaticInstanceDrawBatch> previous = {},
    const StaticInstanceCulling* culling = nullptr);

} // namespace metroplex::graphics
