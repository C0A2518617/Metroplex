#pragma once
#include "engine/graphics/contiguous_mesh_visibility.h"
#include "engine/graphics/rail_render.h"
#include "shaders/vehicle_material.h"

#include <utility>

namespace metroplex::graphics {

// Shared with the legacy composition path. Validate before changing any array.
inline bool append_rail_visual_mesh(RoadRenderMesh& destination, const RoadRenderMesh& source) {
    if (source.vertices.empty()) return source.indices.empty();
    constexpr auto maximum = static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
    if (source.structural_values.size() != source.vertices.size() ||
        destination.structural_values.size() != destination.vertices.size() ||
        source.vertices.size() > maximum || destination.vertices.size() > maximum - source.vertices.size() ||
        source.indices.size() > destination.indices.max_size() - destination.indices.size()) return false;
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    if (std::any_of(source.indices.begin(), source.indices.end(), [&](std::uint32_t index) {
        return index >= source.vertices.size() || index > std::numeric_limits<std::uint32_t>::max() - base;
    })) return false;
    destination.vertices.reserve(destination.vertices.size() + source.vertices.size());
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    destination.structural_values.reserve(destination.structural_values.size() + source.structural_values.size());
    destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
    destination.structural_values.insert(destination.structural_values.end(),
        source.structural_values.begin(), source.structural_values.end());
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    return true;
}

// Ranges travel with the exact async rail publication. Copy only the matched
// station/depot triangles; no ray-time rail-network or whole-mesh traversal.
[[nodiscard]] inline RoadRenderMesh rail_object_render_mesh(const RoadRenderMesh& source,
    std::span<const RailObjectRenderRange> ranges,RailObjectKind kind,std::uint64_t id) {
    RoadRenderMesh result;
    for(const auto& range:ranges) {
        if(range.kind!=kind || range.id!=id || range.first_vertex>source.vertices.size() ||
            range.vertex_count>source.vertices.size()-range.first_vertex ||
            range.first_index>source.indices.size() || range.index_count>source.indices.size()-range.first_index)
            continue;
        const auto end_vertex=range.first_vertex+range.vertex_count;
        const auto first=source.indices.begin()+range.first_index;
        const auto last=first+range.index_count;
        if(std::any_of(first,last,[&](std::uint32_t index){return index<range.first_vertex || index>=end_vertex;}))
            continue;
        const auto base=static_cast<std::uint32_t>(result.vertices.size());
        result.vertices.insert(result.vertices.end(),source.vertices.begin()+range.first_vertex,
            source.vertices.begin()+end_vertex);
        if(source.structural_values.size()>=end_vertex)
            result.structural_values.insert(result.structural_values.end(),source.structural_values.begin()+range.first_vertex,
                source.structural_values.begin()+end_vertex);
        else result.structural_values.insert(result.structural_values.end(),range.vertex_count,0U);
        for(auto it=first;it!=last;++it)
            result.indices.push_back(base+*it-static_cast<std::uint32_t>(range.first_vertex));
    }
    return result;
}

inline std::vector<std::uint32_t> vehicle_glazing_indices(const RoadRenderMesh& mesh,
    std::size_t first = 0U) {
    std::vector<std::uint32_t> indices;
    if (mesh.structural_values.size() != mesh.vertices.size()) return indices;
    // Ordinary rail has no vehicle (50) tags. Avoid fetching a large vertex
    // stream for every triangle just to establish that all glazing is absent.
    if (first == 0U && std::find(mesh.structural_values.begin(), mesh.structural_values.end(), 50U) ==
        mesh.structural_values.end()) return indices;
    for (std::size_t i = first; i + 2U < mesh.indices.size(); i += 3U) {
        const auto vertex = mesh.indices[i];
        if (vertex >= mesh.vertices.size() || !is_vehicle_clear_glazing(
            mesh.structural_values[vertex], mesh.vertices[vertex].road_flags)) continue;
        indices.insert(indices.end(), {mesh.indices[i], mesh.indices[i + 1U], mesh.indices[i + 2U]});
    }
    return indices;
}

inline std::span<const std::uint8_t> rail_upload_structural_values(
    const RoadRenderMesh& mesh, std::vector<std::uint8_t>& scratch) {
    if (mesh.structural_values.size() == mesh.vertices.size()) return mesh.structural_values;
    scratch = mesh.structural_values;
    scratch.resize(mesh.vertices.size(), rail_track_visual_code);
    return scratch;
}

struct RailMeshUploadData {
    RoadRenderMesh mesh;
    std::vector<MeshVisibilityRange> ranges;
    std::vector<std::uint32_t> glazing;
};

// The mesh and its derived arrays have one owner. Only const mesh access is
// exposed: same-size edits cannot leave a stale attachment, and consuming the
// packet transfers all three together. No main-thread O(vertices) hash needed.
class RailMeshPresentation {
    RailMeshUploadData data_;
    static constexpr std::size_t block_indices = 128U * 3U;
public:
    RailMeshPresentation() = default;
    explicit RailMeshPresentation(RoadRenderMesh mesh) {
        data_.mesh = std::move(mesh);
        data_.ranges = contiguous_mesh_visibility_ranges(data_.mesh, 128U, false, 0U, true);
        data_.glazing = vehicle_glazing_indices(data_.mesh);
    }
    RailMeshPresentation(RailMeshPresentation&&) = default;
    RailMeshPresentation& operator=(RailMeshPresentation&&) = default;
    [[nodiscard]] const RoadRenderMesh& mesh() const noexcept { return data_.mesh; }
    [[nodiscard]] const auto& ranges() const noexcept { return data_.ranges; }
    [[nodiscard]] const auto& glazing() const noexcept { return data_.glazing; }

    // Append-only composition preserves every complete prefix range. Rebuild
    // the partial boundary block and suffix using the original global indices.
    bool append(const RoadRenderMesh& tail) {
        const auto old_indices = data_.mesh.indices.size();
        if (!append_rail_visual_mesh(data_.mesh, tail)) return false;
        if (old_indices == data_.mesh.indices.size()) return true;
        const auto first = old_indices / block_indices * block_indices;
        data_.ranges.resize(first / block_indices);
        auto ranges = contiguous_mesh_visibility_ranges(data_.mesh, 128U, false, first, true);
        data_.ranges.insert(data_.ranges.end(), ranges.begin(), ranges.end());
        // A non-triangle-aligned prefix changes the first suffix triangle.
        // Preserve legacy behavior by recomputing all glazing in that case.
        if (old_indices % 3U != 0U) data_.glazing = vehicle_glazing_indices(data_.mesh);
        else {
            auto glazing = vehicle_glazing_indices(data_.mesh, old_indices);
            data_.glazing.insert(data_.glazing.end(), glazing.begin(), glazing.end());
        }
        return true;
    }
    [[nodiscard]] RailMeshUploadData release() && { return std::exchange(data_, {}); }
};

} // namespace metroplex::graphics
