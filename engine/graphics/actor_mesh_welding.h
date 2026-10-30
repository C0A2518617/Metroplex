#pragma once
#include "engine/graphics/tile_mesh_compaction.h"

namespace metroplex::graphics {
// Stock actor templates do not address vertices by ID. Reuse the bit-exact
// tile welder, then expand its dictionary back to the shared render vertex ABI.
// Triangle order, semantic tags, UV seams and normal/material splits survive.
inline bool weld_actor_mesh_vertices(RoadRenderMesh& mesh) {
    if (mesh.vertices.empty() || mesh.structural_values.size()!=mesh.vertices.size() ||
        !mesh.rigid_height_groups.empty() || !mesh.utility_anchors.empty()) return false;
    auto compact=compact_tile_mesh(mesh,mesh.structural_values);
    if (compact.dictionary.vertices.size()>=mesh.vertices.size()) return false;
    std::vector<RoadRenderVertex> vertices;
    vertices.reserve(compact.dictionary.vertices.size());
    for (std::size_t i=0;i<compact.dictionary.vertices.size();++i)
        vertices.push_back(decode_tile_dictionary_vertex(compact.dictionary,i));
    if (compact.narrow_indices) mesh.indices.assign(compact.indices16.begin(),compact.indices16.end());
    else mesh.indices=std::move(compact.indices32);
    mesh.vertices=std::move(vertices);
    mesh.structural_values=std::move(compact.surface_tags);
    return true;
}
}
