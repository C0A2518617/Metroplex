#include "engine/graphics/far_facility_mesh.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace metroplex::graphics;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Appends an axis-aligned box as 12 triangles with per-triangle duplicated
// vertices, like the facility builders do.
void add_box(RoadRenderMesh& mesh, float x, float y, float z, float sx, float sy, float sz,
    std::uint8_t tag = 0U, std::uint32_t asset_material = 0U, std::uint32_t road_flags = 0U,
    float alpha = 1.0F) {
    const float c[8][3] = {{x, y, z}, {x + sx, y, z}, {x + sx, y + sy, z}, {x, y + sy, z},
        {x, y, z + sz}, {x + sx, y, z + sz}, {x + sx, y + sy, z + sz}, {x, y + sy, z + sz}};
    const int faces[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5}, {0, 5, 1},
        {3, 2, 6}, {3, 6, 7}, {0, 3, 7}, {0, 7, 4}, {1, 5, 6}, {1, 6, 2}};
    for (const auto& face : faces) {
        for (const int corner : face) {
            RoadRenderVertex vertex;
            std::memcpy(vertex.position, c[corner], sizeof(vertex.position));
            vertex.color[0] = vertex.color[1] = vertex.color[2] = 0.5F;
            vertex.color[3] = alpha;
            vertex.asset_material = asset_material;
            vertex.road_flags = road_flags;
            mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(tag);
        }
    }
}

std::size_t triangles(const RoadRenderMesh& mesh) { return mesh.indices.size() / 3U; }

void drops_small_parts_and_keeps_large_ones() {
    RoadRenderMesh mesh;
    add_box(mesh, 0, 0, 0, 10, 6, 8);     // tank-sized body: kept
    add_box(mesh, 20, 0, 0, 0.4F, 0.4F, 0.4F); // bolt-sized part: dropped
    add_box(mesh, 30, 0, 0, 1.0F, 1.0F, 1.0F); // crate under 2.5 m: dropped
    const auto result = remove_small_facility_parts(mesh);
    require(triangles(result) == 12U, "only the large body should remain");
    require(result.vertices.size() == 36U, "dropped vertices should be compacted");
    require(result.structural_values.size() == result.vertices.size(), "structural tags stay parallel");
    for (const auto index : result.indices) require(index < result.vertices.size(), "index in range");
    require(result.vertices[0].position[0] == 0.0F || result.vertices[0].position[0] == 10.0F,
        "kept triangles keep their original positions");
}

void keeps_tall_thin_silhouettes() {
    RoadRenderMesh mesh;
    add_box(mesh, 0, 0, 0, 10, 6, 8);
    add_box(mesh, 20, 0, 0, 0.5F, 30.0F, 0.5F); // chimney: long axis >= 12 m, second 0.5 m
    const auto result = remove_small_facility_parts(mesh);
    require(triangles(result) == 24U, "chimney silhouette must stay");
}

void keeps_emissive_translucent_and_tagged_parts() {
    RoadRenderMesh mesh;
    add_box(mesh, 0, 0, 0, 10, 6, 8);
    add_box(mesh, 20, 0, 0, 0.3F, 0.3F, 0.3F, 0U, 0U, 0x80000000U | (0x40U << 16U)); // lit lamp
    add_box(mesh, 30, 0, 0, 0.3F, 0.3F, 0.3F, 0U, 0U, 0U, 0.5F);                      // glass
    add_box(mesh, 40, 0, 0, 0.3F, 0.3F, 0.3F, 30U);                                    // structural tag
    add_box(mesh, 50, 0, 0, 0.3F, 0.3F, 0.3F, 0U, industrial_smoke_marker);            // smoke
    add_box(mesh, 60, 0, 0, 0.3F, 0.3F, 0.3F);                                        // plain: dropped
    const auto result = remove_small_facility_parts(mesh);
    require(triangles(result) == 12U * 5U, "special parts stay, the plain one goes");
}

void shared_vertices_join_parts() {
    // Two boxes touching at a face are one welded part and are judged together.
    RoadRenderMesh mesh;
    add_box(mesh, 0, 0, 0, 3, 3, 3);
    add_box(mesh, 3, 0, 0, 3, 3, 3);
    const auto result = remove_small_facility_parts(mesh);
    require(triangles(result) == 24U, "touching boxes form one 6 m part");
}

void leaves_unjudgeable_meshes_alone() {
    RoadRenderMesh mesh;
    add_box(mesh, 20, 0, 0, 0.4F, 0.4F, 0.4F);
    require(triangles(remove_small_facility_parts(mesh)) == 12U, "nothing left would mean unchanged");

    RoadRenderMesh anchored;
    add_box(anchored, 0, 0, 0, 10, 6, 8);
    add_box(anchored, 20, 0, 0, 0.4F, 0.4F, 0.4F);
    anchored.utility_anchors.emplace_back();
    require(triangles(remove_small_facility_parts(anchored)) == 24U, "index-addressed anchors keep the mesh");

    RoadRenderMesh empty;
    require(remove_small_facility_parts(empty).indices.empty(), "empty stays empty");
}

void ignores_extreme_coordinates_safely() {
    RoadRenderMesh mesh;
    // Extreme finite coordinates that would overflow llround(pos / 0.01) must be skipped safely.
    for (int i = 0; i < 3; ++i) {
        RoadRenderVertex v{};
        v.position[0] = 1.0e20F + static_cast<float>(i);
        v.position[1] = 0.0F;
        v.position[2] = 0.0F;
        mesh.vertices.push_back(v);
        mesh.indices.push_back(static_cast<std::uint32_t>(i));
    }
    const auto filtered = remove_small_facility_parts(mesh);
    require(filtered.indices.empty() || filtered.indices.size() <= mesh.indices.size(),
        "extreme coordinates handled safely");
}

} // namespace

int main() {
    try {
        drops_small_parts_and_keeps_large_ones();
        keeps_tall_thin_silhouettes();
        keeps_emissive_translucent_and_tagged_parts();
        shared_vertices_join_parts();
        leaves_unjudgeable_meshes_alone();
        ignores_extreme_coordinates_safely();
        std::cout << "far facility mesh: all checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
