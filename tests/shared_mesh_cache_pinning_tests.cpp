#include "engine/graphics/shared_mesh_cache.h"
#include <cstring>
#include <iostream>
#include <functional>

using namespace metroplex::graphics;
namespace {
std::uint64_t fingerprint(const RoadRenderMesh& mesh) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto add = [&hash](const auto& values) {
        for (const auto byte : std::as_bytes(std::span(values))) {
            hash = (hash ^ std::to_integer<unsigned char>(byte)) * 1099511628211ULL;
        }
    };
    add(mesh.vertices); add(mesh.indices); add(mesh.structural_values);
    add(mesh.rigid_height_groups);
    return hash;
}
}
int main() {
    RoadRenderMesh source;
    source.vertices.resize(3);
    source.vertices[0].position[0] = 12.5F;
    source.vertices[0].road_coordinates[0] = -0.25F;
    source.vertices[0].road_coordinates[1] = 0.75F;
    source.vertices[0].asset_material = foliage_normal_material_marker;
    source.vertices[1].road_flags = 0x12345678U;
    source.indices = {0, 1, 2};
    source.structural_values = {0, 127, 254};
    source.rigid_height_groups = {{0, 3, 7.5F}};
    const auto bytes = source.vertices.capacity()*sizeof(RoadRenderVertex) +
        source.indices.capacity()*sizeof(std::uint32_t) + source.structural_values.capacity() +
        source.rigid_height_groups.capacity()*sizeof(RigidHeightGroup);
    SharedMeshCache<int, std::hash<int>> cache(bytes);
    if (cache.find(1) != cache.end()) return 1;
    const auto expected = fingerprint(source);
    cache.emplace(1, source);
    std::shared_ptr<const RoadRenderMesh> pinned;
    {
        const auto hit = cache.find(1);
        if (hit == cache.end()) return 2;
        pinned = {hit.entry, &hit->second};
        if (fingerprint(*pinned) != expected) return 3;
        const auto warm = cache.find(1);
        if (&warm->second != pinned.get()) return 4;
    }
    // Exceed the entire cache budget: the pinned source must survive eviction.
    source.vertices[0].position[0] = 99.F;
    cache.emplace(2, source);
    if (cache.find(1) != cache.end() || fingerprint(*pinned) != expected) return 5;
    std::weak_ptr<const RoadRenderMesh> lifetime = pinned;
    pinned.reset();
    if (!lifetime.expired()) return 6;
    std::cout << "cold/warm attributes and eviction lifetime passed; avoided copy bytes="
              << bytes << " hash=" << expected << '\n';
}
