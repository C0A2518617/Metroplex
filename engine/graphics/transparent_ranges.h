#pragma once
#include "engine/graphics/mesh_visibility.h"
#include <cstring>
#include <optional>
#include <string_view>

namespace metroplex::graphics {
// Automatic preserves exact glass ordering in photo/cinematic captures.
// Explicit enable remains available for visual A/B captures.
enum class GlassFarUnsortedMode { automatic, disabled, forced };
inline constexpr GlassFarUnsortedMode glass_far_unsorted_mode(std::wstring_view setting) noexcept {
    return setting.empty() ? GlassFarUnsortedMode::automatic :
        setting == L"1" ? GlassFarUnsortedMode::forced : GlassFarUnsortedMode::disabled;
}
inline constexpr bool glass_far_unsorted_enabled(GlassFarUnsortedMode mode, bool cinematic,
    bool photo, bool deterministic_capture) noexcept {
    return mode == GlassFarUnsortedMode::forced || (mode == GlassFarUnsortedMode::automatic &&
        !cinematic && !photo && !deterministic_capture);
}
inline constexpr bool max_distant_glass_allowed(bool enabled, GlassFarUnsortedMode mode,
    bool photo, bool deterministic_capture, bool perspective) noexcept {
    return enabled && mode == GlassFarUnsortedMode::automatic && perspective &&
        !photo && !deterministic_capture;
}
// Metadata only: slots retain their original order and index offsets.
inline constexpr std::size_t glass_range_block_size = 128;
struct GlassRangeBlock {
    MeshVisibilityRange bounds{};
    std::size_t first = 0, count = 0;
    bool all_cull_safe = true, valid_bounds = true, strictly_increasing_first = true;
};
enum class GlassBlockVisibility { partial, outside, inside };
struct GlassIndexRange { std::uint32_t first = 0, count = 0; };
// Validate once when the index buffer is built, not during frame enumeration.
inline std::optional<GlassIndexRange> glass_block_contiguous_range(
    const GlassRangeBlock& block, std::span<const MeshVisibilityRange> ranges,
    std::size_t index_count) noexcept {
    if (!block.count || !block.all_cull_safe || !block.valid_bounds ||
        !block.strictly_increasing_first || block.first>ranges.size() ||
        block.count>ranges.size()-block.first) return std::nullopt;
    const auto first=ranges[block.first].first;
    std::uint64_t end=first;
    for (std::size_t i=block.first;i<block.first+block.count;++i) {
        const auto& range=ranges[i];
        if (!range.count || range.first!=end) return std::nullopt;
        end+=range.count;
        if (end>index_count || end>std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
    }
    return GlassIndexRange{first,static_cast<std::uint32_t>(end-first)};
}
inline std::optional<double> glass_block_min_depth(const GlassRangeBlock& block,
    double center_x, double center_y, std::span<const float,4> row) noexcept {
    if (!block.count || !block.valid_bounds || !std::isfinite(center_x) || !std::isfinite(center_y))
        return std::nullopt;
    double depth=row[3];
    for (unsigned axis=0;axis<3;++axis) {
        const double lo=block.bounds.minimum[axis], hi=block.bounds.maximum[axis];
        if (!std::isfinite(lo) || !std::isfinite(hi) || lo>hi || !std::isfinite(row[axis]))
            return std::nullopt;
        const double center=axis==0 ? center_x : axis==2 ? center_y : 0.0;
        depth+=row[axis]*((row[axis]>=0 ? lo : hi)-center);
    }
    return std::isfinite(depth) ? std::optional<double>(depth) : std::nullopt;
}
inline std::vector<GlassRangeBlock> glass_range_blocks(std::span<const MeshVisibilityRange> ranges) {
    constexpr std::size_t block_size = glass_range_block_size;
    std::vector<GlassRangeBlock> blocks;
    blocks.reserve((ranges.size()+block_size-1)/block_size);
    for (std::size_t first=0; first<ranges.size(); first+=block_size) {
        GlassRangeBlock block;
        block.first=first; block.count=std::min(block_size,ranges.size()-first);
        block.bounds.minimum.fill(std::numeric_limits<float>::infinity());
        block.bounds.maximum.fill(-std::numeric_limits<float>::infinity());
        for (std::size_t i=first;i<first+block.count;++i) {
            const auto& range=ranges[i];
            block.all_cull_safe &= range.glass_cull_safe;
            if (i>first && range.first<=ranges[i-1].first) block.strictly_increasing_first=false;
            for (unsigned axis=0;axis<3;++axis) {
                const float lo=range.minimum[axis], hi=range.maximum[axis];
                if (!std::isfinite(lo) || !std::isfinite(hi) || lo>hi) block.valid_bounds=false;
                else {
                    block.bounds.minimum[axis]=std::min(block.bounds.minimum[axis],lo);
                    block.bounds.maximum[axis]=std::max(block.bounds.maximum[axis],hi);
                }
            }
        }
        blocks.push_back(block);
    }
    return blocks;
}
template<class Index>
void pack_glass_indices(std::span<const Index> indices, std::span<MeshVisibilityRange> ranges,
    std::vector<std::byte>& storage) {
    std::size_t index_count = 0;
    for (const auto& range : ranges) index_count += range.count;
    storage.resize(index_count * sizeof(Index));
    std::size_t offset = 0;
    for (auto& range : ranges) {
        const auto bytes = std::as_bytes(indices.subspan(range.first, range.count));
        std::memcpy(storage.data() + offset * sizeof(Index), bytes.data(), bytes.size());
        range.first = static_cast<std::uint32_t>(offset);
        offset += range.count;
    }
}
inline GlassBlockVisibility glass_block_visibility(const GlassRangeBlock& block,
    const MeshVisibilityFrustum& frustum) noexcept {
    if (!block.all_cull_safe || !block.valid_bounds) return GlassBlockVisibility::partial;
    // The frustum uses the same fixed plane margin for parent and children.
    if (!frustum.visible(block.bounds)) return GlassBlockVisibility::outside;
    if (frustum.fully_visible(block.bounds)) return GlassBlockVisibility::inside;
    return GlassBlockVisibility::partial;
}
// A sufficient numeric envelope, not a changed depth key or visibility rule.
// Every original double midpoint/subtraction/product/sum stays below 1e20.
inline bool glass_block_depth_proven(const GlassRangeBlock& block, double center_x,
    double center_y, std::span<const float,4> row) noexcept {
    if (!block.count || !block.valid_bounds || !block.all_cull_safe ||
        !std::isfinite(center_x) || !std::isfinite(center_y) ||
        std::abs(center_x)>1.e12 || std::abs(center_y)>1.e12) return false;
    for (unsigned axis=0;axis<3;++axis) {
        const double lo=block.bounds.minimum[axis], hi=block.bounds.maximum[axis];
        if (!std::isfinite(lo) || !std::isfinite(hi) || lo>hi ||
            std::abs(lo)>1.e12 || std::abs(hi)>1.e12) return false;
    }
    for (float coefficient:row)
        if (!std::isfinite(coefficient) || std::abs(coefficient)>1.e6F) return false;
    return true;
}
// Keep each contiguous coplanar pane together, but split different faces even
// when the source mesh stores all glazing consecutively. Original index offsets
// remain valid for packed dictionaries and shared-shape tiles.
template<class IsTransparent>
std::vector<MeshVisibilityRange> transparent_mesh_ranges(const RoadRenderMesh& mesh,
    std::span<const std::uint32_t> indices, IsTransparent transparent) {
    std::vector<MeshVisibilityRange> ranges;
    std::array<double,3> previous_normal{};
    double previous_plane=0;
    for (std::size_t first=0; first+2<indices.size(); first+=3) {
        if (indices[first]>=mesh.vertices.size() || indices[first+1]>=mesh.vertices.size() ||
            indices[first+2]>=mesh.vertices.size() || !transparent(indices[first])) continue;
        const auto& a=mesh.vertices[indices[first]];
        const auto& b=mesh.vertices[indices[first+1]];
        const auto& c=mesh.vertices[indices[first+2]];
        std::array<double,3> u{},v{},n{};
        for(unsigned axis=0;axis<3;++axis) {
            u[axis]=double(b.position[axis])-a.position[axis];
            v[axis]=double(c.position[axis])-a.position[axis];
        }
        n={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
        const double length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
        if (!(length>1.e-12)) continue;
        for(auto& value:n)value/=length;
        double plane=0,alignment=0;
        for(unsigned axis=0;axis<3;++axis) {
            plane+=n[axis]*a.position[axis];alignment+=n[axis]*previous_normal[axis];
        }
        if (ranges.empty() || ranges.back().first+ranges.back().count!=first ||
            alignment<.99999 || std::abs(plane-previous_plane)>.002) {
            MeshVisibilityRange range;
            range.first=static_cast<std::uint32_t>(first);
            range.minimum.fill(std::numeric_limits<float>::infinity());
            range.maximum.fill(-std::numeric_limits<float>::infinity());
            ranges.push_back(range);
            ranges.back().glass_cull_safe = true;
            previous_normal=n;previous_plane=plane;
        }
        auto& range=ranges.back();range.count+=3;
        for(unsigned corner=0;corner<3;++corner) {
            const auto& vertex=mesh.vertices[indices[first+corner]];
            const auto material=vertex.asset_material;
            // basic.hlsl moves wires, fire, smoke, grass and foliage. Reject
            // broadly even where their other predicates would currently fail.
            if ((material & (1U<<27U)) != 0U || material==0x57495245U ||
                material==0x534d4b45U || (material>=0x46495210U && material<=0x46495212U))
                range.glass_cull_safe=false;
            for (float value : vertex.position)
                if (!std::isfinite(value)) range.glass_cull_safe=false;
        }
        for(unsigned corner=0;corner<3;++corner) for(unsigned axis=0;axis<3;++axis) {
            const float value=mesh.vertices[indices[first+corner]].position[axis];
            range.minimum[axis]=std::min(range.minimum[axis],value);
            range.maximum[axis]=std::max(range.maximum[axis],value);
        }
    }
    return ranges;
}
}
