#include "engine/graphics/mesh_visibility.h"
#include <iostream>

int main() {
    using namespace metroplex::graphics;
    std::array<float, 20> identity{};
    identity[0] = identity[5] = identity[10] = identity[15] = 1;
    const auto box = [](float x, float y, float z, float size) {
        return MeshVisibilityRange{0, 3, {x,y,z}, {x+size,y+size,z+size}};
    };
    if (!mesh_range_visible(box(-.5f,-.5f,.1f,1), identity) ||
        mesh_range_visible(box(2,0,0,1), identity) ||
        mesh_range_visible(box(0,0,-2,.5f), identity) ||
        !mesh_range_visible(box(0,0,-2,.5f), identity, false) ||
        !mesh_range_visible(box(-2,-2,-2,4), identity)) return 1;
    identity[16] = 10000; identity[17] = 20000;
    if (!mesh_range_visible(box(10000,0,20000,.5f), identity)) return 2;
    RoadRenderMesh mesh;
    for (int i = 0; i < 2000; ++i) {
        RoadRenderVertex vertex;
        vertex.position[0] = static_cast<float>(i);
        mesh.vertices.push_back(vertex);
        mesh.indices.insert(mesh.indices.end(), {static_cast<unsigned>(i),static_cast<unsigned>(i),static_cast<unsigned>(i)});
    }
    const auto spatial = spatial_mesh_ranges(mesh);
    const auto& ranges = spatial.ranges;
    std::size_t total = 0;
    for (const auto& range : ranges) {
        if (range.first != total || range.count % 3 != 0) return 3;
        for (auto i = range.first; i < range.first + range.count; ++i) {
            const auto x = mesh.vertices[spatial.indices[i]].position[0];
            if (x < range.minimum[0] || x > range.maximum[0]) return 4;
        }
        total += range.count;
    }
    if (total != mesh.indices.size() || !spatial_mesh_ranges({}).ranges.empty()) return 5;
    // Reordering must preserve all complete triangles, including winding and duplicates.
    const auto triangles = [](const auto& indices) {
        std::vector<std::array<std::uint32_t,3>> result;
        for (std::size_t i=0; i<indices.size(); i+=3) result.push_back({indices[i],indices[i+1],indices[i+2]});
        std::sort(result.begin(),result.end());
        return result;
    };
    // Deliberately span tiles with nondegenerate triangles.
    for (std::size_t i=0; i<mesh.indices.size(); ++i) mesh.indices[i] = static_cast<std::uint32_t>((i*71)%mesh.vertices.size());
    const auto spanning = spatial_mesh_ranges(mesh);
    if (triangles(mesh.indices) != triangles(spanning.indices)) return 7;
    for (const auto& range : spanning.ranges) for (auto i=range.first; i<range.first+range.count; ++i) {
        const auto x = mesh.vertices[spanning.indices[i]].position[0];
        if (x<range.minimum[0] || x>range.maximum[0]) return 8;
    }
    // Real camera: every vertex known inside clip space must survive its range
    // test, including elevated geometry and perspective near-plane crossings.
    RoadCamera camera;
    for (const auto projection : {CameraProjection::Perspective, CameraProjection::Orthographic}) {
        camera.projection = projection;
        for (int turn = 0; turn < 12; ++turn) {
            camera.yaw = turn * .5;
            const auto constants = camera_root_constants(camera, 1.777);
            for (int i = 0; i < 2000; ++i) {
                const auto bounds = box(static_cast<float>((i*31)%1000-500),
                    static_cast<float>((i*17)%300),static_cast<float>((i*71)%1000-500), 25);
                for (int corner = 0; corner < 8; ++corner) {
                    double point[4]{}, clip[4]{};
                    for (int axis=0; axis<3; ++axis) point[axis] = (corner & (1<<axis)) ? bounds.maximum[axis] : bounds.minimum[axis];
                    point[0] -= constants[16]; point[2] -= constants[17]; point[3]=1;
                    for (int row=0; row<4; ++row) for(int axis=0; axis<4; ++axis) clip[row] += constants[row*4+axis]*point[axis];
                    if (clip[0]>=-clip[3] && clip[0]<=clip[3] && clip[1]>=-clip[3] && clip[1]<=clip[3] && clip[2]>=0 && clip[2]<=clip[3] && !mesh_range_visible(bounds,constants)) return 6;
                }
            }
        }
    }
    SpatialMeshCache cache;
    std::vector<std::byte> previous;
    // Multiple cache blocks; compare exact output with full repartition after
    // topology changes, moves, material edits, growth, shrink, and clear/rebuild.
    mesh.indices.resize(60000);
    for (std::size_t i=0; i<mesh.indices.size(); ++i) mesh.indices[i] = static_cast<std::uint32_t>(i % mesh.vertices.size());
    for (int step=0; step<12; ++step) {
        if (step == 2) mesh.vertices[1700].position[0] += 250;
        if (step == 3) mesh.indices[30000] = 1;
        if (step == 4) mesh.vertices[5].color[0] = .5f;
        if (step == 5) mesh.indices.resize(30000);
        if (step == 6) mesh.indices.insert(mesh.indices.end(), {1,2,3});
        if (step == 7) mesh.indices.clear();
        if (step == 8) mesh.indices = {0,1,2};
        if (step == 9) { cache.clear(); previous.clear(); }
        const auto cached = cache.update(mesh,previous);
        const auto full = spatial_mesh_ranges(mesh);
        if (cached.indices != full.indices || cached.keys != full.keys || cached.ranges.size() != full.ranges.size()) return 9;
        for (std::size_t i=0; i<full.ranges.size(); ++i) {
            const auto& a=cached.ranges[i]; const auto& b=full.ranges[i];
            if (a.first!=b.first || a.count!=b.count || a.minimum!=b.minimum || a.maximum!=b.maximum) return 10;
        }
        if (step == 1 && (cache.rebuilt != 0 || cache.reused != 3)) return 11;
        const auto bytes=std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
        previous.assign(bytes.begin(),bytes.end());
    }
    StableSpatialIndices stable;
    std::vector<std::uint32_t> prior_offsets;
    for (int step=0; step<100; ++step) {
        RoadRenderMesh changing;
        for (int tile=0; tile<40; ++tile) {
            if (step % 7 == 0 && tile == 3) continue;
            const unsigned first = static_cast<unsigned>(changing.vertices.size());
            RoadRenderVertex v;
            v.position[0] = float(tile * 128 - 2500); v.position[2] = float(tile * 512 - 8000);
            changing.vertices.push_back(v);
            const int copies = tile == 0 ? 1 + step * 40 : 30;
            for (int n=0; n<copies; ++n) changing.indices.insert(changing.indices.end(), {first,first,first});
        }
        const auto full = spatial_mesh_ranges(changing);
        auto allocated = full;
        const auto storage = stable.update(allocated);
        std::vector<std::uint32_t> drawn;
        draw_visible_mesh_ranges(allocated.ranges, identity, true, [&](auto first, auto count) {
            if (std::size_t(first) + count > storage.size()) std::abort();
            drawn.insert(drawn.end(),storage.begin()+first,storage.begin()+first+count);
        }, false);
        if (drawn != full.indices) return 12;
        // Capacity is bounded despite repeated group relocation/deletion.
        if (storage.size() > std::max<std::size_t>(131072, full.indices.size()*4)) return 13;
        if (step == 50) stable.clear();
    }
    // An edit inside one strip must not move another strip.
    StableSpatialIndices positions;
    SpatialMeshRanges strips;
    strips.keys = {{0,0},{1,0}};
    strips.indices = {0,1,2,3,4,5};
    strips.ranges = {{0,3},{3,3}};
    positions.update(strips);
    const auto unaffected = strips.ranges[1].first;
    strips.indices = {0,1,2,0,1,2,3,4,5};
    strips.ranges = {{0,6},{6,3}};
    positions.update(strips);
    if (strips.ranges[1].first != unaffected) return 14;
    strips = {}; positions.update(strips);
    std::cout << "mesh visibility passed\n";
}

\n