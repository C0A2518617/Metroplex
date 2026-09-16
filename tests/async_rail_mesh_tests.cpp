#include "engine/graphics/async_rail_mesh.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace metroplex;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::optional<graphics::RailMeshResult> drain(graphics::AsyncRailMesh& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (worker.busy()) {
        auto result = worker.poll();
        if (result) return result;
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return {};
}
void equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    require(a.vertices.size() == b.vertices.size() && a.indices == b.indices &&
        a.structural_values == b.structural_values, "mesh structure differs");
    require(a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(),
        a.vertices.size() * sizeof(graphics::RoadRenderVertex)) == 0, "vertex bytes differ");
}
}
int main() {
    try {
        terrain::TerrainConfig config;
        config.fixture = terrain::TerrainFixture::Flat;
        config.water_level = -100.0;
        config.sample_spacing = 1.0;
        terrain::TerrainHeightfield terrain(config);
        (void)terrain.update_residency(100.0, 30.0, 8U);
        rail::RailNetwork rail;
        transport::RoadNetworkSource roads;
        require(rail.build_track({0.0, 0.0, 100.0, 0.0}, terrain).success(), "track");
        graphics::RoadRenderBounds bounds{-20, -20, 120, 20};
        graphics::AsyncRailMesh worker;
        require(worker.prepare(rail, roads, terrain), "initial scene");
        for (const auto lod : {graphics::CorridorRenderLod::Near,
                graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
            require(!worker.prepare(rail, roads, terrain), "unchanged scene copied");
            require(worker.request(bounds, lod), "request");
            require(!worker.request(bounds, lod), "unbounded job queue");
            const auto result = drain(worker);
            require(result && result->lod == lod, "result missing");
            equal(result->mesh, graphics::build_rail_mesh(rail, 0.0, &terrain, &bounds, &roads, lod));
        }
        const auto lod = graphics::CorridorRenderLod::Near;
        const auto old_mesh = graphics::build_rail_mesh(rail, 0.0, &terrain, &bounds, &roads, lod);
        worker.request(bounds, lod);
        require(rail.build_track({100.0, 0.0, 200.0, 0.0}, terrain).success(), "second track");
        const auto isolated = drain(worker);
        require(isolated.has_value(), "owned scene missing");
        equal(isolated->mesh, old_mesh);
        worker.request(bounds, lod);
        require(worker.prepare(rail, roads, terrain), "rail edit did not invalidate");
        require(!drain(worker), "old-world result published");
        bounds.maximum_x = 220;
        worker.request(bounds, lod);
        auto changed = drain(worker);
        require(changed.has_value(), "edited scene missing");
        equal(changed->mesh, graphics::build_rail_mesh(rail, 0.0, &terrain, &bounds, &roads, lod));
        worker.request(bounds, lod);
        auto& page = terrain.ensure_resident({0, 0});
        std::fill(page.heights.begin(), page.heights.end(), 3.0F);
        page.edited = true;
        ++page.version;
        require(worker.prepare(rail, roads, terrain), "terrain edit did not invalidate");
        require(!drain(worker), "stale terrain published");
        worker.request(bounds, lod);
        changed = drain(worker);
        require(changed.has_value(), "edited terrain missing");
        equal(changed->mesh, graphics::build_rail_mesh(rail, 0.0, &terrain, &bounds, &roads, lod));
        const auto same_id_roads = roads;
        roads = same_id_roads;
        require(worker.prepare(rail, roads, terrain), "same-ID world replacement");
        worker.request(bounds, lod);
        worker.invalidate();
        require(!drain(worker), "invalidated result published");

        // Retain covered views across old camera-cell boundaries. Long travel
        // has bounded storage rather than retaining every previously seen cell.
        graphics::RoadRenderBounds resident{1, 1, -1, -1};
        unsigned updates = 0;
        for (int x = 0; x < 20000; x += 10) {
            const graphics::RoadRenderBounds view{double(x), 0, double(x + 200), 200};
            const auto next = graphics::rail_mesh_coverage_bounds(view, resident, 1000, 256);
            require(graphics::metro_overview_covers_footprint(next, {{}, view, true}), "view missing");
            require(next.maximum_x - next.minimum_x <= 2712, "pan cache grew without bound");
            if (next.minimum_x != resident.minimum_x) ++updates;
            resident = next;
        }
        require(updates < 25, "coverage rebuilt at every camera-cell crossing");
        worker.prepare(rail, roads, terrain);
        worker.request(bounds, lod); // Destruction joins safely with an in-flight job.
        std::cout << "async rail mesh: all checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
