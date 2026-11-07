#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/mesh_visibility.h"
#include "shaders/retail_operations.h"
#include "shaders/station_lighting.h"
#include "shaders/vehicle_material.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace metroplex::graphics {

enum class OverlayPass : std::uint8_t { opaque, transparent };

struct OverlayIndexRange {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

struct OverlayPassRanges {
    std::vector<OverlayIndexRange> opaque;
    std::vector<OverlayIndexRange> transparent;
    std::uint32_t index_count = 0;
    bool usable = false;
    std::size_t opaque_only_triangles = 0;
    std::size_t transparent_only_triangles = 0;
    std::size_t uncertain_triangles = 0;
};

namespace overlay_pass_detail {
enum class Membership { opaque, transparent, both };

inline bool finite_vertex(const RoadRenderVertex& vertex) noexcept {
    for (const auto value : vertex.position) if (!std::isfinite(value)) return false;
    for (const auto value : vertex.color) if (!std::isfinite(value)) return false;
    for (const auto value : vertex.road_coordinates) if (!std::isfinite(value)) return false;
    return true;
}

// This mirrors only main(VertexInput)'s fields consumed by
// trueOverlayTransparency (basic.hlsl). It does not classify instanced entry
// points: their tint may change alpha before main(). Material alpha tests,
// distance cutouts and pedestrian coverage remain entirely in the shaders.
inline Membership classify(const RoadRenderMesh& mesh,
    std::span<const std::uint8_t> traffic, std::size_t first) noexcept {
    const RoadRenderVertex* vertices[3]{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
        const auto index = mesh.indices[first + corner];
        if (index >= mesh.vertices.size()) return Membership::both;
        vertices[corner] = &mesh.vertices[index];
        if (!finite_vertex(*vertices[corner])) return Membership::both;
    }
    const auto& vertex = *vertices[0];
    const auto tag = traffic[mesh.indices[first]];
    // Do not rely on a particular provoking vertex for flat metadata, or on
    // interpolation proving an alpha interval when the endpoints differ.
    for (std::size_t corner = 1; corner < 3; ++corner) {
        const auto& other = *vertices[corner];
        if (traffic[mesh.indices[first + corner]] != tag ||
            other.color[3] != vertex.color[3] ||
            other.road_profile != vertex.road_profile ||
            other.road_flags != vertex.road_flags ||
            other.asset_material != vertex.asset_material) return Membership::both;
    }
    const auto material = vertex.asset_material;
    if (material == 0x534d4b45U) return Membership::transparent;
    // Fire opacity is animated in main(), rather than read from source alpha.
    if (material >= 0x46495210U && material <= 0x46495212U) return Membership::both;

    auto profile = vertex.road_profile;
    auto flags = vertex.road_flags;
    // Keep VS profile decoding before the shared glazing and alpha predicates.
    if (tag == 254U && (profile == 0xe5000000U ||
        (profile & 0xfe000000U) == 0xe6000000U)) profile = 0U;
    const bool authored = tag == 254U && (flags & 0x80000000U) != 0U;
    const bool reference_house_or_cafe = authored && (material & (1U << 25U)) != 0U &&
        ((profile & 0xc0000000U) == 0xc0000000U ||
         (profile & 0xc0000000U) == 0x80000000U);
    const bool reference_retail = authored && retail_profile(profile, material);
    const bool reference_workshop = authored && (material & (1U << 31U)) != 0U &&
        (profile & 0xc0000000U) == 0x40000000U && !retail_profile(profile, material);
    const bool reference_industrial = authored && (material & (1U << 31U)) != 0U &&
        (profile & 0xf0000000U) == 0x20000000U;
    if (reference_house_or_cafe || reference_retail || reference_workshop ||
        reference_industrial) profile = 0U;

    const bool authored_color = tag == 254U || tag == 21U || tag == 29U ||
        tag == 30U || tag == 31U || (tag >= 50U && tag <= 53U) ||
        (tag >= 60U && tag <= 69U);
    float alpha = authored_color ? vertex.color[3] : 1.0F;
    if ((reference_retail && vertex.color[3] >= 1.99F) ||
        is_station_fixture_bounce(tag, profile, flags, material)) alpha = 1.0F;
    if ((tag == 30U || tag == 31U || tag == 50U) && (flags & (1U << 15U)) != 0U)
        profile = 0U;
    if (tag == 254U && profile == 0U && (material & 0xffff0000U) == 0x08040000U)
        flags = 0U;

    if (is_authored_clear_glazing(tag, profile, material) ||
        is_vehicle_clear_glazing(tag, flags)) return Membership::transparent;
    if (tag == 50U && material == 0x4e504346U) return Membership::opaque;
    // A small guard band avoids treating values close to the shader's .999
    // boundary as proof about rasterizer interpolation and floating point.
    constexpr float threshold = .999F;
    constexpr float guard = .00001F;
    if (alpha < threshold - guard) return Membership::transparent;
    if (alpha > threshold + guard) return Membership::opaque;
    return Membership::both;
}

inline void append(std::vector<OverlayIndexRange>& ranges, std::uint32_t first) {
    if (!ranges.empty() && ranges.back().first + ranges.back().count == first)
        ranges.back().count += 3U;
    else ranges.push_back({first, 3U});
}
} // namespace overlay_pass_detail

// Pass exactly the traffic bytes uploaded with these vertices. Classification
// never rewrites indices, vertices, structural values or any mesh metadata.
// The cap bounds CPU storage and additional draw fragmentation; exceeding it
// makes the whole result fall back to the original two-pass draw.
[[nodiscard]] inline OverlayPassRanges build_overlay_pass_ranges(
    const RoadRenderMesh& mesh, std::span<const std::uint8_t> effective_traffic,
    std::size_t maximum_ranges = 256U) {
    OverlayPassRanges result;
    if (mesh.indices.size() > std::numeric_limits<std::uint32_t>::max()) return result;
    result.index_count = static_cast<std::uint32_t>(mesh.indices.size());
    if (mesh.indices.size() % 3U != 0U || effective_traffic.size() != mesh.vertices.size())
        return result;
    using overlay_pass_detail::Membership;
    for (std::size_t first = 0; first < mesh.indices.size(); first += 3U) {
        const auto membership = overlay_pass_detail::classify(mesh, effective_traffic, first);
        const auto offset = static_cast<std::uint32_t>(first);
        if (membership != Membership::transparent) overlay_pass_detail::append(result.opaque, offset);
        if (membership != Membership::opaque) overlay_pass_detail::append(result.transparent, offset);
        if (membership == Membership::opaque) ++result.opaque_only_triangles;
        else if (membership == Membership::transparent) ++result.transparent_only_triangles;
        else ++result.uncertain_triangles;
        if (result.opaque.size() + result.transparent.size() > maximum_ranges) {
            result.opaque.clear();
            result.transparent.clear();
            return result;
        }
    }
    result.usable = true;
    return result;
}

[[nodiscard]] inline OverlayPassRanges build_overlay_pass_ranges(
    const RoadRenderMesh& mesh, std::size_t maximum_ranges = 256U) {
    return build_overlay_pass_ranges(mesh, mesh.structural_values, maximum_ranges);
}

// Each existing culling draw is intersected independently, so caller ordering
// and multiplicity survive even for overlapping or repeated source draws.
// Binary search avoids scanning all runs for every existing culling range.
template <class Emit>
inline void for_each_overlay_pass_range(const OverlayPassRanges& ranges, OverlayPass pass,
    std::uint32_t first, std::uint32_t count, Emit&& emit) {
    if (count == 0U) return;
    if (!ranges.usable || first % 3U != 0U || count % 3U != 0U ||
        first > ranges.index_count || count > ranges.index_count - first) {
        emit(first, count);
        return;
    }
    const auto& selected = pass == OverlayPass::opaque ? ranges.opaque : ranges.transparent;
    const auto end = first + count;
    auto range = std::lower_bound(selected.begin(), selected.end(), first,
        [](const OverlayIndexRange& candidate, std::uint32_t offset) {
            return candidate.first + candidate.count <= offset;
        });
    for (; range != selected.end() && range->first < end; ++range) {
        const auto clipped_first = std::max(first, range->first);
        const auto clipped_end = std::min(end, range->first + range->count);
        emit(clipped_first, clipped_end - clipped_first);
    }
}

// A compact index stream for each colour pass, with one entry for each
// original visibility range. Triangles stay in their original order within
// each pass. The original prefix is retained for shadows and smoke, whose
// coverage and ordering have different contracts from the colour shaders.
struct OverlayPassBin {
    std::array<std::uint32_t, 2> first{}, count{};
};
struct OverlayPassBins {
    std::vector<OverlayPassBin> ranges;
    // Empty when both passes can refer directly to the original indices.
    // Otherwise starts with the original indices and appends compact bins.
    std::vector<std::uint32_t> upload_indices;
    bool usable = false;
};

[[nodiscard]] inline OverlayPassBins build_overlay_pass_bins(const RoadRenderMesh& mesh,
    std::span<const std::uint8_t> traffic, std::span<const MeshVisibilityRange> ranges) {
    OverlayPassBins result;
    if (mesh.indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.indices.size() % 3U != 0U || traffic.size() != mesh.vertices.size()) return result;
    result.ranges.resize(ranges.size());
    std::array<std::vector<std::uint32_t>, 2> selected;
    std::size_t expected_first = 0;
    using overlay_pass_detail::Membership;
    for (std::size_t r = 0; r < ranges.size(); ++r) {
        const auto& range = ranges[r];
        if (range.first != expected_first || range.count % 3U != 0U ||
            range.count > mesh.indices.size() - expected_first) return {};
        expected_first += range.count;
        for (std::size_t first = range.first; first < expected_first; first += 3U) {
            const auto membership = overlay_pass_detail::classify(mesh, traffic, first);
            for (std::size_t pass = 0; pass < 2U; ++pass) {
                if ((pass == 0U && membership == Membership::transparent) ||
                    (pass == 1U && membership == Membership::opaque)) continue;
                selected[pass].insert(selected[pass].end(), mesh.indices.begin() + first,
                    mesh.indices.begin() + first + 3U);
                result.ranges[r].count[pass] += 3U;
            }
        }
    }
    if (expected_first != mesh.indices.size()) return {};
    std::size_t total = mesh.indices.size();
    for (const auto& pass : selected) {
        if (!pass.empty() && pass.size() != mesh.indices.size()) {
            if (pass.size() > std::numeric_limits<std::uint32_t>::max() - total) return {};
            total += pass.size();
        }
    }
    if (total != mesh.indices.size()) {
        result.upload_indices.reserve(total);
        result.upload_indices.insert(result.upload_indices.end(), mesh.indices.begin(), mesh.indices.end());
    }
    for (std::size_t pass = 0; pass < 2U; ++pass) {
        std::uint32_t cursor = selected[pass].size() == mesh.indices.size() ? 0U :
            static_cast<std::uint32_t>(result.upload_indices.size());
        for (auto& range : result.ranges) {
            range.first[pass] = cursor;
            cursor += range.count[pass];
        }
        if (!selected[pass].empty() && selected[pass].size() != mesh.indices.size())
            result.upload_indices.insert(result.upload_indices.end(), selected[pass].begin(), selected[pass].end());
    }
    result.usable = true;
    return result;
}

// Adjacent accepted bins are coalesced; rejected source ranges cannot disturb
// the stable order or make the draw include another range's triangles.
template<class Accept, class Emit>
void draw_overlay_pass_bins(const OverlayPassBins& bins, std::span<const MeshVisibilityRange> ranges,
    OverlayPass pass, Accept accept, Emit emit) {
    const auto p = pass == OverlayPass::opaque ? 0U : 1U;
    std::uint32_t first = 0U, count = 0U;
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        const auto& bin = bins.ranges[i];
        if (!accept(ranges[i])) {
            if (count) emit(first, count);
            count = 0U;
            continue;
        }
        if (!bin.count[p]) continue;
        if (count && first + count != bin.first[p]) { emit(first, count); count = 0U; }
        if (!count) first = bin.first[p];
        count += bin.count[p];
    }
    if (count) emit(first, count);
}

} // namespace metroplex::graphics
