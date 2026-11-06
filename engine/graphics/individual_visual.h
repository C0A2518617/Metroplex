#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {
// A bounded part of a published dynamic/landscape mesh. IDs belong to the
// presentation source; source distinguishes independent identity domains.
struct IndividualVisualRange {
    std::uint64_t id=0U;
    std::uint32_t source=0U;
    std::array<float,3> position{},minimum{},maximum{};
    std::size_t first_vertex=0U,vertex_count=0U,first_index=0U,index_count=0U;
};
struct IndividualVisualBatch {
    RoadRenderMesh mesh;
    std::vector<IndividualVisualRange> vehicles, people, trees;
};
inline IndividualVisualRange make_individual_visual_range(const RoadRenderMesh& mesh,
    std::uint64_t id,std::uint32_t source,std::array<float,3> position,
    std::size_t first_vertex,std::size_t first_index) {
    IndividualVisualRange range{id,source,position,position,position,first_vertex,
        mesh.vertices.size()-first_vertex,first_index,mesh.indices.size()-first_index};
    if(range.vertex_count) {
        for(unsigned axis=0;axis<3;++axis)
            range.minimum[axis]=range.maximum[axis]=mesh.vertices[first_vertex].position[axis];
        for(std::size_t i=first_vertex;i<mesh.vertices.size();++i) for(unsigned axis=0;axis<3;++axis) {
            range.minimum[axis]=std::min(range.minimum[axis],mesh.vertices[i].position[axis]);
            range.maximum[axis]=std::max(range.maximum[axis],mesh.vertices[i].position[axis]);
        }
    }
    return range;
}
inline RoadRenderMesh individual_visual_mesh(const RoadRenderMesh& source,const IndividualVisualRange& range) {
    RoadRenderMesh result;
    if(range.first_vertex>source.vertices.size() || range.vertex_count>source.vertices.size()-range.first_vertex ||
        range.first_index>source.indices.size() || range.index_count>source.indices.size()-range.first_index) return result;
    const auto end=range.first_vertex+range.vertex_count;
    for(std::size_t i=range.first_index;i<range.first_index+range.index_count;++i)
        if(source.indices[i]<range.first_vertex || source.indices[i]>=end)return {};
    result.vertices.insert(result.vertices.end(),source.vertices.begin()+range.first_vertex,source.vertices.begin()+end);
    if(source.structural_values.size()>=end)
        result.structural_values.insert(result.structural_values.end(),source.structural_values.begin()+range.first_vertex,
            source.structural_values.begin()+end);
    else result.structural_values.assign(range.vertex_count,0U);
    result.indices.reserve(range.index_count);
    for(std::size_t i=range.first_index;i<range.first_index+range.index_count;++i)
        result.indices.push_back(source.indices[i]-static_cast<std::uint32_t>(range.first_vertex));
    return result;
}
// Keep only selectable bodies beside a published tile. The ordinary tile may
// be compressed, flattened or evicted independently after this extraction.
inline void append_individual_visual(IndividualVisualBatch& batch,std::vector<IndividualVisualRange>& ranges,
    const RoadRenderMesh& source,const IndividualVisualRange& visual) {
    auto part=individual_visual_mesh(source,visual);
    if(part.vertices.empty() || part.indices.empty()) return;
    const auto first_vertex=batch.mesh.vertices.size(),first_index=batch.mesh.indices.size();
    batch.mesh.vertices.insert(batch.mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
    batch.mesh.structural_values.insert(batch.mesh.structural_values.end(),part.structural_values.begin(),part.structural_values.end());
    for(const auto index:part.indices)batch.mesh.indices.push_back(static_cast<std::uint32_t>(first_vertex)+index);
    ranges.push_back(make_individual_visual_range(batch.mesh,visual.id,visual.source,visual.position,first_vertex,first_index));
}
} // namespace metroplex::graphics
