#pragma once
// METROPLEX_EXPERIMENTAL_FAR_FACILITY prototype: overview-distance facility
// tiles drop connected parts whose bounding box is invisible at 1000 m. Kept
// triangles keep their vertex attributes bit-exact; only vertex/index
// storage is compacted.

#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/road_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
namespace far_facility_detail {

// Facility builders duplicate vertices per triangle, so parts connect
// through positions welded to a 1 cm grid rather than shared indices.
inline constexpr double weld_cell_size = 0.01;

// Bounds thresholds in metres. Parts shorter than 2.5 m on every axis, or
// thinner than 0.6 m on the second axis, are invisible at overview distance.
// Tall silhouettes (chimneys, long beams) still read as outlines and stay.
inline constexpr double drop_below_longest_edge = 2.5;
inline constexpr double drop_below_second_edge = 0.6;
inline constexpr double keep_silhouette_longest_edge = 12.0;
inline constexpr double keep_silhouette_second_edge = 0.3;

// Facility materials pack reflectivity/roughness/emission/texture into
// road_flags behind the authored marker; a nonzero emission byte means a
// lit or windowed surface.
inline constexpr std::uint32_t facility_material_marker = 1U << 31U;
inline constexpr std::uint32_t facility_emission_mask = 0xffU << 16U;

// authored_surface_tags treats structural tags 30/31/50/52 as meaningful.
inline bool far_part_keep_tag(std::uint8_t tag) noexcept {
    return tag == 30U || tag == 31U || tag == 50U || tag == 52U;
}

// Smoke and fire billboards plus the named renderer markers never simplify
// away; their shader meaning is not just silhouette.
inline bool far_part_marker_is_special(std::uint32_t asset_material) noexcept {
    if (asset_material == industrial_smoke_marker) return true;
    if (asset_material >= 0x46495210U && asset_material <= 0x46495212U) return true;
    return (asset_material & 0xFF800000U) != 0U;
}

inline bool far_part_vertex_is_special(const RoadRenderVertex& vertex,
    std::uint8_t tag) noexcept {
    if (far_part_marker_is_special(vertex.asset_material)) return true;
    if (far_part_keep_tag(tag)) return true;
    if (vertex.color[3] < 1.0F) return true;
    if ((vertex.road_flags & facility_material_marker) != 0U &&
        (vertex.road_flags & facility_emission_mask) != 0U) return true;
    return false;
}

struct WeldKey {
    std::int64_t x = 0, y = 0, z = 0;
    bool operator==(const WeldKey&) const noexcept = default;
};

struct WeldKeyHash {
    std::size_t operator()(const WeldKey& key) const noexcept {
        std::uint64_t value = 1469598103934665603ULL;
        const auto mix = [&value](std::uint64_t part) {
            value = (value ^ part) * 1099511628211ULL;
        };
        for (const std::int64_t part : {key.x, key.y, key.z})
            mix(static_cast<std::uint64_t>(part));
        return static_cast<std::size_t>(value);
    }
};

struct FarPart {
    float minimum[3]{std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    float maximum[3]{-std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    bool special = false;
    bool keep = false;
};

} // namespace far_facility_detail

// Removes small connected parts (shared-vertex connectivity over welded
// positions) from a facility mesh. Parts whose meaning cannot be judged, and
// meshes with index-addressed side arrays, are kept as-is.
[[nodiscard]] inline RoadRenderMesh remove_small_facility_parts(const RoadRenderMesh& mesh) {
    using namespace far_facility_detail;
    // Rigid sign groups and pole anchors address vertex ranges by index.
    if (!mesh.rigid_height_groups.empty() || !mesh.utility_anchors.empty()) return mesh;
    const std::size_t vertex_count = mesh.vertices.size();
    const bool structural_parallel = mesh.structural_values.size() == vertex_count;
    // Industrial smoke appends vertices without matching structural entries;
    // the tag consumers already treat that tail as the default. Refuse the
    // mesh instead of guessing when recorded values are not all default.
    const bool structural_truncated = !mesh.structural_values.empty() && !structural_parallel;
    if (structural_truncated && std::any_of(mesh.structural_values.begin(),
            mesh.structural_values.end(), [](std::uint8_t tag) { return tag != 0U; }))
        return mesh;
    const auto structural_tag = [&](std::size_t vertex) noexcept {
        return structural_parallel ? mesh.structural_values[vertex] :
            static_cast<std::uint8_t>(0U);
    };
    const std::size_t triangle_count = mesh.indices.size() / 3U;
    if (vertex_count == 0U || triangle_count == 0U) return mesh;
    for (const auto index : mesh.indices)
        if (index >= vertex_count) return mesh;

    std::vector<std::uint32_t> parent(vertex_count);
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t node) {
        while (parent[node] != node) {
            parent[node] = parent[parent[node]];
            node = parent[node];
        }
        return node;
    };
    const auto join = [&](std::uint32_t first, std::uint32_t second) {
        first = root(first);
        second = root(second);
        if (first == second) return;
        if (first > second) std::swap(first, second);
        parent[second] = first;
    };
    // Weld vertices that share a quantized position.
    {
        std::unordered_map<WeldKey, std::uint32_t, WeldKeyHash> welded;
        welded.reserve(vertex_count);
        for (std::size_t i = 0; i < vertex_count; ++i) {
            const auto& position = mesh.vertices[i].position;
            if (!std::isfinite(position[0]) || !std::isfinite(position[1]) ||
                !std::isfinite(position[2]) ||
                std::abs(static_cast<double>(position[0]) / weld_cell_size) > 1.0e15 ||
                std::abs(static_cast<double>(position[1]) / weld_cell_size) > 1.0e15 ||
                std::abs(static_cast<double>(position[2]) / weld_cell_size) > 1.0e15)
                continue;
            const WeldKey key{static_cast<std::int64_t>(std::llround(position[0] / weld_cell_size)),
                static_cast<std::int64_t>(std::llround(position[1] / weld_cell_size)),
                static_cast<std::int64_t>(std::llround(position[2] / weld_cell_size))};
            const auto [found, inserted] = welded.try_emplace(key, static_cast<std::uint32_t>(i));
            if (!inserted) join(static_cast<std::uint32_t>(i), found->second);
        }
    }
    // Every triangle joins its corners into one component.
    for (std::size_t t = 0; t < triangle_count; ++t) {
        const std::size_t base = t * 3U;
        join(mesh.indices[base], mesh.indices[base + 1U]);
        join(mesh.indices[base + 1U], mesh.indices[base + 2U]);
    }
    std::vector<std::uint32_t> part_of_triangle(triangle_count, 0U);
    std::unordered_map<std::uint32_t, std::uint32_t> part_index_by_root;
    std::vector<FarPart> parts;
    for (std::size_t t = 0; t < triangle_count; ++t) {
        const std::size_t base = t * 3U;
        const auto [entry, inserted] = part_index_by_root.try_emplace(
            root(mesh.indices[base]), static_cast<std::uint32_t>(parts.size()));
        if (inserted) parts.emplace_back();
        const auto part = entry->second;
        for (unsigned corner = 0U; corner < 3U; ++corner) {
            const std::uint32_t index = mesh.indices[base + corner];
            const auto& vertex = mesh.vertices[index];
            auto& bounds = parts[part];
            for (unsigned axis = 0U; axis < 3U; ++axis) {
                bounds.minimum[axis] = std::min(bounds.minimum[axis], vertex.position[axis]);
                bounds.maximum[axis] = std::max(bounds.maximum[axis], vertex.position[axis]);
            }
            bounds.special = bounds.special ||
                far_part_vertex_is_special(vertex, structural_tag(index));
        }
        part_of_triangle[t] = part;
    }
    std::size_t kept_triangles = 0U;
    for (auto& part : parts) {
        std::array<double, 3> extents{};
        for (unsigned axis = 0U; axis < 3U; ++axis)
            extents[axis] = static_cast<double>(part.maximum[axis]) -
                static_cast<double>(part.minimum[axis]);
        std::sort(extents.begin(), extents.end());
        const bool too_small = extents[2] < drop_below_longest_edge;
        const bool too_thin = extents[1] < drop_below_second_edge;
        const bool silhouette = extents[2] >= keep_silhouette_longest_edge &&
            extents[1] >= keep_silhouette_second_edge;
        part.keep = part.special || (!too_small && (!too_thin || silhouette));
    }
    for (std::size_t t = 0; t < triangle_count; ++t)
        if (parts[part_of_triangle[t]].keep) ++kept_triangles;
    if (kept_triangles == triangle_count) return mesh;
    if (kept_triangles == 0U) return mesh;

    // The copy keeps render diagnostics; only the geometry vectors change.
    RoadRenderMesh result = mesh;
    result.vertices.clear();
    result.indices.clear();
    result.structural_values.clear();
    // Unused vertices drop out; kept ones keep first-use order. The truncated
    // structural tail was verified all-default above, so defaulted entries
    // preserve what the tag consumers already read.
    std::vector<std::uint32_t> remap(vertex_count, std::numeric_limits<std::uint32_t>::max());
    const auto mapped = [&](std::uint32_t index) {
        auto& slot = remap[index];
        if (slot == std::numeric_limits<std::uint32_t>::max()) {
            slot = static_cast<std::uint32_t>(result.vertices.size());
            result.vertices.push_back(mesh.vertices[index]);
            if (structural_parallel || structural_truncated)
                result.structural_values.push_back(structural_parallel ?
                    mesh.structural_values[index] : static_cast<std::uint8_t>(0U));
        }
        return slot;
    };
    result.indices.reserve(kept_triangles * 3U);
    for (std::size_t t = 0; t < triangle_count; ++t) {
        if (!parts[part_of_triangle[t]].keep) continue;
        const std::size_t base = t * 3U;
        result.indices.insert(result.indices.end(),
            {mapped(mesh.indices[base]), mapped(mesh.indices[base + 1U]),
             mapped(mesh.indices[base + 2U])});
    }
    return result;
}

} // namespace metroplex::graphics