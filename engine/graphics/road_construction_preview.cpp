#include "engine/graphics/road_render.h"
#include "engine/transport/road_editing.h"
#include <algorithm>
#include <set>

namespace metroplex::graphics {
void style_road_construction_preview(RoadRenderMesh& mesh,
    const std::array<float, 4>& color) {
    for (auto& vertex : mesh.vertices) {
        std::copy(color.begin(), color.end(), vertex.color);
        vertex.road_profile = 0U;
        vertex.road_flags = 0U;
        vertex.asset_material = data_overlay_material_marker;
        vertex.authored_texture_id = 0U;
    }
    mesh.structural_values.assign(mesh.vertices.size(), 0U);
}

RoadRenderMesh build_road_construction_preview(const transport::RoadEditResult& edit,
    const terrain::TerrainHeightfield* terrain, const corridor::RuntimeCorridorType* placed_runtime,
    std::span<const transport::RoadSegmentCorridorBinding> existing_bindings) {
    RoadRenderMesh mesh;
    if (!edit.success || edit.preview_nodes.empty()) return mesh;
    transport::RoadNetworkSource source;
    for (const auto& node : edit.preview_nodes) if (!source.add_node(node)) return {};
    for (const auto& segment : edit.preview_segments) if (!source.add_segment(segment)) return {};
    const auto runtime_for = [&](transport::RoadSegmentId id) {
        if (std::find(edit.placed_segments.begin(),edit.placed_segments.end(),id)!=edit.placed_segments.end())
            return placed_runtime;
        for (std::size_t depth=0;depth<=edit.replacement_map.size();++depth) {
            const auto found=std::lower_bound(existing_bindings.begin(),existing_bindings.end(),id,
                [](const auto& binding,auto key){return binding.segment_id<key;});
            if(found!=existing_bindings.end() && found->segment_id==id) return found->runtime;
            bool replaced=false;
            for(const auto& replacement:edit.replacement_map)
                if(std::find(replacement.replacement_segments.begin(),replacement.replacement_segments.end(),id)!=replacement.replacement_segments.end()) {
                    id=replacement.source_segment; replaced=true; break;
                }
            if(!replaced) break;
        }
        return static_cast<const corridor::RuntimeCorridorType*>(nullptr);
    };
    std::vector<transport::RoadSegmentCorridorBinding> bindings;
    for(const auto& segment:source.segments()) if(const auto* runtime=runtime_for(segment.id))
        bindings.push_back({segment.id,runtime});
    RoadNodeRenderCache nodes;
    nodes.set_terrain(terrain);
    nodes.set_corridor_bindings(bindings);
    nodes.mark_all_dirty(source);
    (void)nodes.rebuild(source);
    const auto append=[&](const RoadRenderMesh& part) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
        for(auto index:part.indices) mesh.indices.push_back(base+index);
        mesh.structural_values.insert(mesh.structural_values.end(),part.structural_values.begin(),part.structural_values.end());
        mesh.pier_count += part.pier_count;
        mesh.cantilever_pier_count += part.cantilever_pier_count;
        mesh.portal_pier_count += part.portal_pier_count;
    };
    std::set<transport::RoadSourceNodeId> junctions;
    for(const auto id:edit.placed_segments) if(const auto* segment=source.find_segment(id)) {
        append(build_road_segment_mesh(source,*segment,nullptr,terrain,runtime_for(id),
            CorridorRenderLod::Near,nodes.find_segment_cutbacks(id)));
        junctions.insert(segment->from_node); junctions.insert(segment->to_node);
    }
    for(const auto id:junctions) if(const auto* junction=nodes.find(id)) append(junction->mesh);
    return mesh;
}
}
