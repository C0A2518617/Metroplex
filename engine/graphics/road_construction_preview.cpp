#include "engine/graphics/road_render.h"
#include "engine/transport/road_editing.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <limits>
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

bool append_road_frontage_ribbon(RoadRenderMesh& mesh,
    const terrain::TerrainHeightfield& terrain,
    transport::RoadWorldPosition start, transport::RoadWorldPosition end,
    transport::RoadWorldPosition normal, double side, double road_edge,
    double depth, std::size_t along_sections, std::size_t depth_sections,
    const std::array<float, 4>& color) {
    if (along_sections == 0U || depth_sections == 0U ||
        along_sections == std::numeric_limits<std::size_t>::max() ||
        depth_sections == std::numeric_limits<std::size_t>::max()) return false;
    const auto row_size = depth_sections + 1U;
    if (along_sections + 1U > std::numeric_limits<std::size_t>::max() / row_size) return false;
    const auto vertex_count = (along_sections + 1U) * row_size;
    constexpr auto max_index = std::numeric_limits<std::uint32_t>::max();
    if (mesh.vertices.size() > max_index || vertex_count > max_index - mesh.vertices.size()) return false;

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.reserve(mesh.vertices.size() + vertex_count);
    mesh.structural_values.reserve(mesh.structural_values.size() + vertex_count);
    for (std::size_t along = 0U; along <= along_sections; ++along) {
        const auto t = static_cast<double>(along) / static_cast<double>(along_sections);
        for (std::size_t across = 0U; across <= depth_sections; ++across) {
            const auto offset = side * (road_edge + depth * static_cast<double>(across) /
                static_cast<double>(depth_sections));
            const auto x = start.x + (end.x - start.x) * t + normal.x * offset;
            const auto z = start.y + (end.y - start.y) * t + normal.y * offset;
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(x);
            vertex.position[1] = static_cast<float>(terrain.sample_render_height(x, z) + 0.34);
            vertex.position[2] = static_cast<float>(z);
            std::copy(color.begin(), color.end(), vertex.color);
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        }
    }
    for (std::size_t along = 0U; along < along_sections; ++along) {
        for (std::size_t across = 0U; across < depth_sections; ++across) {
            const auto p00 = base + static_cast<std::uint32_t>(along * row_size + across);
            const auto p10 = p00 + static_cast<std::uint32_t>(row_size);
            const auto p11 = p10 + 1U;
            const auto p01 = p00 + 1U;
            mesh.indices.insert(mesh.indices.end(), {p00, p10, p11, p00, p11, p01});
        }
    }
    return true;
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
