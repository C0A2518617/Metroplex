#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/photo_effects.h"
#include <limits>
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
    camera = RoadCamera{};
    camera.world_height=30; camera.pitch=1.4; camera.allow_horizon=true;
    const auto landscape=camera_root_constants(camera,16.0/9.0);
    const auto normal=camera_root_constants(camera,16.0/9.0,true);
    camera.high_resolution=true;
    const auto extended=camera_root_constants(camera,16.0/9.0,true);
    if (camera_root_constants(camera,16.0/9.0)!=landscape) return 23;
    // Forward building beyond the old near-camera 1km clip must be retained;
    // the back of the camera and horizontal field of view remain culled.
    bool gained=false;
    for(int z=-3500;z<=3500;z+=100) {
        const auto b=box(-5,0,static_cast<float>(z),10);
        gained |= !mesh_range_visible(b,normal) && mesh_range_visible(b,extended);
    }
    if (!gained || camera.detail_distance_scale()!=4.0) return 15;
    camera.high_resolution=false;
    if (camera_root_constants(camera,16.0/9.0,true)!=normal) return 16;
    std::cout << "mesh visibility and Hi-Res passed\n";
    camera=RoadCamera{};
    camera.world_height=100; camera.pitch=1.15; camera.allow_horizon=true;
    const std::array<double,3> focus{0,0,0};
    const auto photo=photo_focus_parameters(camera,focus,true);
    if (photo[0]<=0 || photo[1]!=1 || photo[2]!=1 ||
        photo_focus_parameters(camera,focus,false)!=std::array<float,3>{}) return 17;
    // Moving a subject sideways in the focal plane does not change view depth.
    const auto sideways=photo_focus_parameters(camera,{30,0,0},true);
    if (std::abs(sideways[0]-photo[0])>.001F) return 18;
    if (photo_focus_parameters(camera,{std::numeric_limits<double>::quiet_NaN(),0,0},true)!=std::array<float,3>{}) return 19;
    camera.projection=CameraProjection::Orthographic;
    if (photo_focus_parameters(camera,focus,true)!=std::array<float,3>{}) return 20;
    // Frozen pre-optimization reference; prepared planes must make exactly
    // the same decision for both color and depth-unclipped shadow passes.
    const auto reference_visible = [](const MeshVisibilityRange& bounds,
        const std::array<float,20>& c, bool depth) {
        for (int plane=0;plane<(depth?6:4);++plane) {
            const int row=plane/2; const double sign=plane%2==0?1.0:-1.0;
            std::array<double,4> e{};
            for(int axis=0;axis<4;++axis) e[axis]=(plane==4?0.0:c[12+axis])+sign*c[row*4+axis];
            double maximum=e[3];
            for(int axis=0;axis<3;++axis) {
                double value=e[axis]>=0?bounds.maximum[axis]:bounds.minimum[axis];
                if(axis==0)value-=c[16]; if(axis==2)value-=c[17];
                maximum+=value*e[axis];
            }
            const double margin=.1*(std::abs(e[0])+std::abs(e[1])+std::abs(e[2]))+1e-5;
            if(std::isfinite(maximum)&&maximum < -margin)return false;
        }
        return true;
    };
    for(int view=0;view<48;++view) {
        camera.projection=view%2?CameraProjection::Perspective:CameraProjection::Orthographic;
        camera.center_x=3840; camera.center_y=3072;
        camera.world_height=20+view*30; camera.pitch=.3+(view%10)*.12;
        camera.yaw=view*.3; camera.allow_horizon=true;
        auto constants=camera_root_constants(camera,16.0/9.0);
        // Include jittered color transforms used by the high-quality path.
        for(int axis=0;axis<4;++axis) constants[axis]+=.0007F*constants[12+axis];
        for(bool depth:{false,true}) {
            const MeshVisibilityFrustum prepared(constants,depth);
            for(int i=0;i<2000;++i) {
                const auto bounds=box(float((i*97)%12000-2000),float((i*17)%1000-100),
                    float((i*151)%10000-2000),float(i%120+1));
                if(prepared.visible(bounds)!=reference_visible(bounds,constants,depth))return 21;
            }
        }
    }
    RoadRenderMesh elevated;
    for(const auto position:std::array<std::array<float,3>,4>{{{-20,-40,60},{100,80,0},{0,200,-100},{500,0,40}}}) {
        RoadRenderVertex vertex{}; std::copy(position.begin(),position.end(),vertex.position);
        elevated.vertices.push_back(vertex);
    }
    const auto bounds=mesh_vertex_bounds(elevated.vertices);
    if(bounds.minimum!=std::array<float,3>{-20,-40,-100}||bounds.maximum!=std::array<float,3>{500,200,60})return 22;
    elevated.vertices.front().position[1]=std::numeric_limits<float>::quiet_NaN();
    if(!mesh_range_visible(mesh_vertex_bounds(elevated.vertices),identity))return 23;
    std::cout << "prepared frustum equivalence: 192000 bounds passed\n";
}
