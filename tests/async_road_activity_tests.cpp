#include "engine/graphics/async_road_activity.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <algorithm>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::optional<graphics::RoadActivityResult> drain(graphics::AsyncRoadActivity& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    std::optional<graphics::RoadActivityResult> result;
    while (worker.metrics().running || worker.metrics().queued) {
        if (auto ready = worker.poll()) result = std::move(ready);
        require(worker.metrics().running <= 1 && worker.metrics().queued <= 1, "queue exceeded bound");
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return result;
}
void equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    require(a.vertices.size() == b.vertices.size() && a.indices == b.indices &&
        a.structural_values == b.structural_values, "mesh structure differs");
    require(a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(),
        a.vertices.size() * sizeof(graphics::RoadRenderVertex)) == 0, "mesh vertex bytes differ");
}
}
int main() {
    try {
        transport::RoadNetworkSource source;
        require(source.add_node({61U, {0.0, 0.0}, {}}), "node");
        require(source.add_node({62U, {60.0, 0.0}, {}}), "node");
        require(source.add_node({63U, {60.0, 60.0}, {}}), "node");
        require(source.add_segment({71U, 61U, 62U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        require(source.add_segment({72U, 62U, 63U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        auto& page = terrain.ensure_resident({0, 0});
        std::fill(page.heights.begin(), page.heights.end(), 3.0F);
        page.edited = true;
        graphics::RoadRenderBounds bounds{-20, -20, 80, 80};
        graphics::RoadActivityConfig config;
        config.boundary_fade_distance = 0;
        config.origin_query_margin = 0;
        std::vector statistics{transport::RoadSegmentTrafficStats{
            71U, 1U, 62.0, 0.0, 62.0, 0.62, 0.0, 0.62}};
        const auto reference = [&](std::uint64_t tick) {
            return graphics::build_representative_road_activity(source, statistics,
                static_cast<double>(tick) * 0.05, &terrain, &bounds, config);
        };
        graphics::AsyncRoadActivity worker;
        require(worker.prepare(source, terrain, bounds, config), "initial scene");
        for (const auto tick : {0U, 31U, 97U}) {
            require(!worker.prepare(source, terrain, bounds, config), "unchanged scene invalidated");
            worker.request(statistics, tick);
            auto result = drain(worker);
            require(result && result->tick == tick, "result missing");
            equal(result->mesh, reference(tick));
            require(result->activity.vehicle_count > 0, "empty actor output");
        }
        require(worker.metrics().scene_snapshots == 1, "unchanged scene copied repeatedly");

        // Source mutation cannot leak into an already-owned job. Then prepare
        // rejects the old epoch, including same-ID source replacement.
        const auto old_reference = reference(120);
        worker.request(statistics, 120);
        require(source.update_segment_profile(71, transport::RoadProfile::Arterial), "edit");
        auto isolated = drain(worker);
        require(isolated.has_value(), "owned snapshot result");
        equal(isolated->mesh, old_reference);
        require(worker.prepare(source, terrain, bounds, config), "edit did not invalidate");
        worker.request(statistics, 121);
        auto replacement = source;
        source = replacement;
        require(worker.prepare(source, terrain, bounds, config), "same-ID replacement");
        const auto rejected_before = worker.metrics().discarded;
        worker.request(statistics, 122);
        worker.request(statistics, 123);
        auto latest = drain(worker);
        require(latest && latest->tick == 123, "latest request not retained");
        require(worker.metrics().discarded == rejected_before + 1 && worker.metrics().coalesced > 0,
            "stale result or queue coalescing");
        equal(latest->mesh, reference(123));

        // Terrain snapshots include edits, not mutable resident page pointers.
        worker.request(statistics, 130);
        std::fill(page.heights.begin(), page.heights.end(), 9.0F);
        ++page.version;
        require(worker.prepare(source, terrain, bounds, config), "terrain edit did not invalidate");
        worker.request(statistics, 131);
        auto edited = drain(worker);
        require(edited && edited->tick == 131, "terrain result");
        equal(edited->mesh, reference(131));

        worker.request(statistics, 140);
        bounds.maximum_x = 40;
        require(!worker.prepare(source, terrain, bounds, config), "view recopied scene");
        config.maximum_vehicles = 1;
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 141);
        auto view = drain(worker);
        require(view && view->tick == 141, "view result");
        equal(view->mesh, reference(141));

        worker.request(statistics, 150);
        worker.invalidate();
        require(!drain(worker), "invalidated world result published");
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "worker did not recover after invalidate");
        worker.request(statistics, 151);
        std::this_thread::sleep_for(std::chrono::milliseconds{275});
        require(!drain(worker) && worker.needs_request() && worker.metrics().expired > 0,
            "expired pose published or paused retry lost");
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "same-tick expired request did not recover");
        // Destruction during pending work joins safely without borrowing source.
        { graphics::AsyncRoadActivity closing;
          closing.prepare(source, terrain, bounds, config);
          closing.request(statistics, 200);
          closing.request(statistics, 201); }
        std::cout << "Async road activity ownership, equivalence, epochs and bounds passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
