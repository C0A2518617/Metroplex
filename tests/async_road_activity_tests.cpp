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

        // A statistics refresh at the same presentation timestamp may change
        // speed, but it must not recompute distance as time*new_speed.  That
        // used to jump every representative backwards or forwards at once.
        graphics::AsyncRoadActivity motion_worker;
        require(motion_worker.prepare(source, terrain, bounds, config),
            "motion worker initial scene");
        motion_worker.request(statistics, 100);
        auto before_speed_change = drain(motion_worker);
        require(before_speed_change.has_value(), "baseline motion result missing");
        auto congested = statistics;
        congested.front().combined_vc = 0.63;
        motion_worker.request(congested, 100);
        auto paused_speed_change = drain(motion_worker);
        require(paused_speed_change.has_value(), "paused speed refresh missing");
        equal(paused_speed_change->mesh, before_speed_change->mesh);
        motion_worker.request(congested, 101);
        auto advanced_after_speed_change = drain(motion_worker);
        require(advanced_after_speed_change.has_value(), "updated-speed motion result missing");
        require(!advanced_after_speed_change->mesh.vertices.empty() &&
            advanced_after_speed_change->mesh.vertices.size() ==
                paused_speed_change->mesh.vertices.size(),
            "motion comparison mesh structure changed");
        require(std::memcmp(advanced_after_speed_change->mesh.vertices.data(),
            paused_speed_change->mesh.vertices.data(),
            advanced_after_speed_change->mesh.vertices.size() *
                sizeof(graphics::RoadRenderVertex)) != 0,
            "motion did not advance after timestamp increased");

        // An out-of-order async result must not replace a newer published pose.
        const auto discarded_before_rewind = motion_worker.metrics().discarded;
        motion_worker.request(congested, 99);
        require(!drain(motion_worker), "older timestamp rewound published motion");
        require(motion_worker.metrics().published_tick == 101 &&
            motion_worker.metrics().discarded == discarded_before_rewind + 1,
            "older timestamp publication accounting");

        // Publication ordering belongs to one world. Loading/replacing the
        // scene commonly restarts simulation ticks at zero.
        graphics::AsyncRoadActivity reset_worker;
        require(reset_worker.prepare(source, terrain, bounds, config),
            "reset worker initial scene");
        reset_worker.request(statistics, 500);
        require(drain(reset_worker).has_value(), "high-tick baseline missing");
        auto reset_source = source;
        require(reset_source.update_segment_profile(71,
            transport::RoadProfile::Arterial), "reset scene mutation");
        require(reset_worker.prepare(reset_source, terrain, bounds, config),
            "replacement scene not detected");
        reset_worker.request(statistics, 0);
        auto reset_result = drain(reset_worker);
        require(reset_result && reset_result->tick == 0 &&
            reset_worker.metrics().published_tick == 0,
            "new-world tick reset rejected");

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
