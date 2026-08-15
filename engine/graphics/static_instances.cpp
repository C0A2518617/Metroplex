#include "engine/graphics/static_instances.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t mix_float(std::uint64_t hash, float value) noexcept {
    return mix(hash, static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(value)));
}

struct Accumulator {
    std::vector<BuildingGpuInstance> instances;
    RoadRenderBounds bounds{};
    std::uint64_t content_hash = 0xC15A11CEULL;
    bool bounds_valid = false;
};

void expand_bounds(Accumulator& accumulator, float x, float z, float radius) noexcept {
    const double minimum_x = static_cast<double>(x) - static_cast<double>(radius);
    const double maximum_x = static_cast<double>(x) + static_cast<double>(radius);
    const double minimum_z = static_cast<double>(z) - static_cast<double>(radius);
    const double maximum_z = static_cast<double>(z) + static_cast<double>(radius);
    if (!accumulator.bounds_valid) {
        accumulator.bounds = {minimum_x, minimum_z, maximum_x, maximum_z};
        accumulator.bounds_valid = true;
        return;
    }
    accumulator.bounds.minimum_x = std::min(accumulator.bounds.minimum_x, minimum_x);
    accumulator.bounds.minimum_y = std::min(accumulator.bounds.minimum_y, minimum_z);
    accumulator.bounds.maximum_x = std::max(accumulator.bounds.maximum_x, maximum_x);
    accumulator.bounds.maximum_y = std::max(accumulator.bounds.maximum_y, maximum_z);
}

} // namespace

bool static_bounds_visible(const RoadRenderBounds& bounds, const StaticInstanceCulling& culling) noexcept {
    const double center_x = (bounds.minimum_x + bounds.maximum_x) * 0.5 - culling.center_x;
    const double center_z = (bounds.minimum_y + bounds.maximum_y) * 0.5 - culling.center_y;
    const double radius_x = (bounds.maximum_x - bounds.minimum_x) * 0.5;
    const double radius_z = (bounds.maximum_y - bounds.minimum_y) * 0.5;
    const double sin_yaw = std::sin(culling.yaw);
    const double cos_yaw = std::cos(culling.yaw);
    const double cos_pitch = std::cos(culling.pitch);
    const double right_center = center_x * cos_yaw - center_z * sin_yaw;
    const double up_center = (center_x * sin_yaw + center_z * cos_yaw) * cos_pitch;
    const double right_radius = radius_x * std::abs(cos_yaw) + radius_z * std::abs(sin_yaw);
    const double up_radius = (radius_x * std::abs(sin_yaw) + radius_z * std::abs(cos_yaw)) * std::abs(cos_pitch) + 8.0;
    const double distance = std::hypot(center_x, center_z);
    return std::abs(right_center) <= culling.half_width + right_radius &&
        std::abs(up_center) <= culling.half_height + up_radius &&
        distance <= culling.max_distance + std::hypot(radius_x, radius_z);
}

StaticInstanceUpdate build_static_instance_update(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets,
    std::span<const StaticInstanceDrawBatch> previous,
    const StaticInstanceCulling* culling) {
    StaticInstanceUpdate update{};
    std::unordered_map<StaticInstanceBatchKey, Accumulator, StaticInstanceBatchKeyHash> accumulators;
    const auto* fallback = assets.archetypes().empty() ? nullptr : &assets.archetypes().front();
    for (const auto& page : pages) {
        if (!page.resident) continue;
        const RoadRenderBounds page_bounds{page.minimum_x, page.minimum_z, page.maximum_x, page.maximum_z};
        const bool page_visible = culling == nullptr || static_bounds_visible(page_bounds, *culling);
        if (culling != nullptr && culling->filter_instances && !page_visible) {
            update.culled_instances += page.instances.size();
            update.total_instances += page.instances.size();
            continue;
        }
        for (const auto& instance : page.instances) {
            ++update.total_instances;
            if (culling != nullptr && culling->filter_instances) {
                const double dx = static_cast<double>(instance.position_x) - culling->center_x;
                const double dz = static_cast<double>(instance.position_z) - culling->center_y;
                if (std::hypot(dx, dz) > culling->max_distance) {
                    ++update.culled_instances;
                    continue;
                }
            }
            const auto* asset = assets.find(instance.asset_id);
            if (asset == nullptr) asset = fallback;
            if (asset == nullptr) continue;
            const auto lod = std::min<std::uint8_t>(instance.lod, 2U);
            const StaticInstanceBatchKey key{asset->id, asset->material_id, lod};
            auto& accumulator = accumulators[key];
            const float radius = std::max(asset->footprint_width, asset->footprint_depth) * std::max(instance.scale, 1.0F);
            expand_bounds(accumulator, instance.position_x, instance.position_z, radius);
            accumulator.content_hash = mix(accumulator.content_hash, instance.stable_id);
            accumulator.content_hash = mix(accumulator.content_hash, instance.asset_id);
            accumulator.content_hash = mix(accumulator.content_hash, lod);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.position_x);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.position_y);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.position_z);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.rotation);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.scale);
            accumulator.content_hash = mix_float(accumulator.content_hash, instance.foundation_depth);
            accumulator.content_hash = mix(accumulator.content_hash, pack_building_visual_flags(instance));
            accumulator.instances.push_back({instance.position_x, instance.position_y, instance.position_z,
                instance.rotation, instance.scale, asset->footprint_width, asset->height, asset->footprint_depth,
                asset->id, pack_building_visual_flags(instance), instance.foundation_depth, 0.0F});
        }
    }

    std::unordered_map<StaticInstanceBatchKey, std::uint64_t, StaticInstanceBatchKeyHash> previous_hashes;
    previous_hashes.reserve(previous.size());
    for (const auto& batch : previous) previous_hashes.emplace(batch.key, batch.content_hash);

    update.batches.reserve(accumulators.size());
    for (auto& [key, accumulator] : accumulators) {
        StaticInstanceDrawBatch batch{};
        batch.key = key;
        batch.instance_count = static_cast<std::uint32_t>(accumulator.instances.size());
        batch.bounds = accumulator.bounds;
        batch.content_hash = mix(accumulator.content_hash, batch.instance_count);
        const auto found = previous_hashes.find(key);
        batch.dirty = found == previous_hashes.end() || found->second != batch.content_hash;
        if (batch.dirty) {
            batch.instances = std::move(accumulator.instances);
            update.upload_bytes += batch.instances.size() * sizeof(BuildingGpuInstance);
            ++update.dirty_batches;
        } else {
            ++update.unchanged_batches;
        }
        update.visible_instances += batch.instance_count;
        update.batches.push_back(std::move(batch));
    }
    std::sort(update.batches.begin(), update.batches.end(), [](const auto& left, const auto& right) {
        if (left.key.prototype_id != right.key.prototype_id) return left.key.prototype_id < right.key.prototype_id;
        if (left.key.material_id != right.key.material_id) return left.key.material_id < right.key.material_id;
        return left.key.lod < right.key.lod;
    });
    return update;
}

} // namespace metroplex::graphics
