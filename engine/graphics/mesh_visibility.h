#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <cstring>

namespace metroplex::graphics {
// Bounds include every triangle vertex, even for triangles crossing a tile edge.
struct MeshVisibilityRange {
    std::uint32_t first = 0, count = 0;
    std::array<float, 3> minimum{}, maximum{};
};

struct SpatialMeshRanges {
    std::vector<std::uint32_t> indices;
    std::vector<MeshVisibilityRange> ranges;
    std::vector<std::pair<int,int>> keys;
};
inline SpatialMeshRanges spatial_mesh_ranges(const RoadRenderMesh& mesh, std::size_t begin = 0,
    std::size_t count = std::numeric_limits<std::size_t>::max()) {
    struct Tile { std::vector<std::uint32_t> indices; MeshVisibilityRange bounds; };
    std::map<std::pair<int,int>, Tile> tiles;
    const auto end = begin + std::min(count, mesh.indices.size() - begin);
    for (std::size_t first = begin; first + 2 < end; first += 3) {
        double x = 0, z = 0;
        for (int corner=0; corner<3; ++corner) {
            const auto& v = mesh.vertices.at(mesh.indices[first+corner]);
            x += v.position[0]; z += v.position[2];
        }
        auto& tile = tiles[{static_cast<int>(std::floor(x / 384.0)), static_cast<int>(std::floor(z / 384.0))}];
        if (tile.indices.empty()) {
            tile.bounds.minimum.fill(std::numeric_limits<float>::infinity());
            tile.bounds.maximum.fill(-std::numeric_limits<float>::infinity());
        }
        for (int corner=0; corner<3; ++corner) {
            const auto index = mesh.indices[first+corner];
            tile.indices.push_back(index);
            for (int axis=0; axis<3; ++axis) {
                tile.bounds.minimum[axis] = std::min(tile.bounds.minimum[axis], mesh.vertices[index].position[axis]);
                tile.bounds.maximum[axis] = std::max(tile.bounds.maximum[axis], mesh.vertices[index].position[axis]);
            }
        }
    }
    SpatialMeshRanges result;
    result.indices.reserve(end - begin); result.ranges.reserve(tiles.size());
    for (auto& [key,tile] : tiles) {
        tile.bounds.first = static_cast<std::uint32_t>(result.indices.size());
        tile.bounds.count = static_cast<std::uint32_t>(tile.indices.size());
        result.ranges.push_back(tile.bounds);
        result.keys.push_back(key);
        result.indices.insert(result.indices.end(), tile.indices.begin(), tile.indices.end());
    }
    return result;
}

// Previous vertices are the renderer's existing upload mirror: no second full
// vertex copy is needed. Retain original index blocks to detect topology edits.
class SpatialMeshCache {
    struct Block {
        std::vector<std::uint32_t> source;
        std::uint32_t minimum_vertex = 0, maximum_vertex = 0;
        SpatialMeshRanges spatial;
    };
    std::vector<Block> blocks_;
public:
    std::size_t reused = 0, rebuilt = 0;
    void clear() { std::vector<Block>().swap(blocks_); reused = rebuilt = 0; }
    SpatialMeshRanges update(const RoadRenderMesh& mesh, std::span<const std::byte> previous_vertices,
        bool force = false) {
        constexpr std::size_t block_indices = 8192 * 3;
        reused = rebuilt = 0;
        blocks_.resize((mesh.indices.size() + block_indices - 1) / block_indices);
        const auto current = std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            auto& block = blocks_[b];
            const auto source = std::span<const std::uint32_t>(mesh.indices).subspan(
                b * block_indices, std::min(block_indices, mesh.indices.size() - b * block_indices));
            bool same = !force && block.source.size() == source.size() &&
                std::equal(source.begin(), source.end(), block.source.begin());
            if (same) {
                const auto offset = std::size_t(block.minimum_vertex) * sizeof(RoadRenderVertex);
                const auto end = (std::size_t(block.maximum_vertex) + 1) * sizeof(RoadRenderVertex);
                same = end <= previous_vertices.size() && end <= current.size() &&
                    std::memcmp(current.data() + offset, previous_vertices.data() + offset, end - offset) == 0;
            }
            if (same) { ++reused; continue; }
            block.source.assign(source.begin(), source.end());
            const auto limits = std::minmax_element(source.begin(), source.end());
            block.minimum_vertex = *limits.first; block.maximum_vertex = *limits.second;
            block.spatial = spatial_mesh_ranges(mesh, b * block_indices, source.size());
            ++rebuilt;
        }
        struct Tile { MeshVisibilityRange bounds; std::uint32_t cursor = 0; };
        std::map<std::pair<int,int>, Tile> tiles;
        for (const auto& block : blocks_) for (std::size_t i = 0; i < block.spatial.ranges.size(); ++i) {
            const auto& bounds = block.spatial.ranges[i];
            auto& tile = tiles[block.spatial.keys[i]];
            if (tile.bounds.count == 0) tile.bounds = bounds;
            else {
                tile.bounds.count += bounds.count;
                for (int axis = 0; axis < 3; ++axis) {
                    tile.bounds.minimum[axis] = std::min(tile.bounds.minimum[axis], bounds.minimum[axis]);
                    tile.bounds.maximum[axis] = std::max(tile.bounds.maximum[axis], bounds.maximum[axis]);
                }
            }
        }
        SpatialMeshRanges result;
        result.indices.resize(mesh.indices.size());
        std::uint32_t first = 0;
        for (auto& [key,tile] : tiles) {
            tile.bounds.first = first; tile.cursor = first; first += tile.bounds.count;
            result.keys.push_back(key); result.ranges.push_back(tile.bounds);
        }
        // Original block order within each tile preserves the uncached output
        // exactly, including coplanar/alpha-tested triangle ordering.
        for (const auto& block : blocks_) for (std::size_t i = 0; i < block.spatial.ranges.size(); ++i) {
            const auto& range = block.spatial.ranges[i];
            auto& tile = tiles.at(block.spatial.keys[i]);
            std::copy_n(block.spatial.indices.begin() + range.first, range.count,
                result.indices.begin() + tile.cursor);
            tile.cursor += range.count;
        }
        return result;
    }
};

// Keep strips of 16 tiles at stable offsets. Tiles within a strip remain
// contiguous for draw coalescing; growth does not shift unrelated strips.
class StableSpatialIndices {
    struct Slot { std::size_t first = 0, capacity = 0; };
    std::map<std::pair<int,int>, Slot> slots_;
    std::vector<std::uint32_t> storage_;
public:
    void clear() { slots_.clear(); std::vector<std::uint32_t>().swap(storage_); }
    std::span<const std::uint32_t> update(SpatialMeshRanges& spatial) {
        struct Group { std::size_t count = 0, cursor = 0; };
        std::map<std::pair<int,int>, Group> groups;
        const auto key_for = [](auto key) {
            return std::pair{key.first, static_cast<int>(std::floor(key.second / 16.0))};
        };
        for (std::size_t i = 0; i < spatial.ranges.size(); ++i)
            groups[key_for(spatial.keys[i])].count += spatial.ranges[i].count;
        // Repack only after substantial deletion/fragmentation; this bounds
        // retained CPU/GPU storage during repeated construction and demolition.
        if (storage_.size() > std::max<std::size_t>(65536, spatial.indices.size() * 2)) clear();
        for (auto it = slots_.begin(); it != slots_.end();) {
            if (!groups.contains(it->first)) it = slots_.erase(it); else ++it;
        }
        for (auto& [key, group] : groups) {
            auto& slot = slots_[key];
            if (slot.capacity < group.count) {
                slot.first = storage_.size();
                slot.capacity = ((group.count + group.count / 4 + 767) / 768) * 768;
                storage_.resize(slot.first + slot.capacity);
            }
            group.cursor = slot.first;
        }
        for (std::size_t i = 0; i < spatial.ranges.size(); ++i) {
            auto& range = spatial.ranges[i];
            auto& group = groups.at(key_for(spatial.keys[i]));
            std::copy_n(spatial.indices.begin() + range.first, range.count, storage_.begin() + group.cursor);
            range.first = static_cast<std::uint32_t>(group.cursor);
            group.cursor += range.count;
        }
        return storage_;
    }
};

inline bool mesh_range_visible(const MeshVisibilityRange& bounds,
    const std::array<float, 20>& camera, bool clip_depth = true) noexcept {
    // Same camera-relative XZ and row-major clip transform as basic.hlsl.
    // Reject only when the entire box is outside a single clip plane.
    for (int plane = 0; plane < (clip_depth ? 6 : 4); ++plane) {
        const int row = plane / 2;
        const double sign = plane % 2 == 0 ? 1.0 : -1.0;
        std::array<double, 4> equation{};
        for (int axis = 0; axis < 4; ++axis)
            equation[axis] = (plane == 4 ? 0.0 : camera[12 + axis]) + sign * camera[row * 4 + axis];
        double maximum = equation[3];
        for (int axis = 0; axis < 3; ++axis) {
            double value = equation[axis] >= 0 ? bounds.maximum[axis] : bounds.minimum[axis];
            if (axis == 0) value -= camera[16];
            if (axis == 2) value -= camera[17];
            maximum += value * equation[axis];
        }
        // A small world-space expansion protects edge geometry from roundoff.
        const double margin = 0.1 * (std::abs(equation[0]) + std::abs(equation[1]) + std::abs(equation[2])) + 1e-5;
        if (std::isfinite(maximum) && maximum < -margin) return false;
    }
    return true;
}

template<class Draw>
void draw_visible_mesh_ranges(const std::vector<MeshVisibilityRange>& ranges,
    const std::array<float, 20>& camera, bool clip_depth, Draw draw, bool cull = true) {
    std::uint32_t first = 0, count = 0;
    for (const auto& range : ranges) {
        if (!cull || mesh_range_visible(range, camera, clip_depth)) {
            if (count != 0 && first + count != range.first) { draw(first, count); count = 0; }
            if (count == 0) first = range.first;
            count += range.count;
        } else if (count != 0) {
            draw(first, count);
            count = 0;
        }
    }
    if (count != 0) draw(first, count);
}
} // namespace metroplex::graphics
