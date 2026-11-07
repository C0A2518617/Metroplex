#include "engine/graphics/async_rail_mesh.h"
#include "engine/transport/road_editing.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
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
void road_dependency_tests() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(50.0, 0.0, 8U);
    rail::RailNetwork rail;
    require(rail.build_track({0.0, 0.0, 100.0, 0.0}, terrain).success(), "road dependency track");
    transport::RoadNetworkSource roads;
    graphics::RailRoadVisualCache cache;
    graphics::RailMeshSchedule schedule;
    graphics::RoadRenderBounds bounds{-20.0, -20.0, 120.0, 20.0};
    auto lod = graphics::CorridorRenderLod::Near;
    std::uint64_t world = 1U;
    const auto input = [&] {
        const auto rail_signature = graphics::rail_static_visual_signature(rail);
        return graphics::RailMeshInput{world, rail_signature,
            cache.signature(rail, roads, world, rail_signature, bounds, lod),
            terrain.render_content_hash(), 0U, 0U, bounds, lod};
    };
    const auto add_road = [&](std::uint64_t id, double x0, double z0, double x1, double z1) {
        transport::RoadSourceNode from{}, to{};
        from.id = id * 2U - 1U; from.position = {x0, z0};
        to.id = id * 2U; to.position = {x1, z1};
        require(roads.add_node(from) && roads.add_node(to), "road dependency nodes");
        transport::RoadSourceSegment segment{};
        segment.id = id; segment.from_node = from.id; segment.to_node = to.id;
        require(roads.add_segment(segment), "road dependency segment");
    };
    const auto marker_present = [&](std::uint32_t marker, double left, double right) {
        const auto mesh = graphics::build_rail_mesh(rail, 0.0, &terrain, &bounds, &roads, lod, false);
        return std::any_of(mesh.vertices.begin(), mesh.vertices.end(), [&](const auto& vertex) {
            return (vertex.asset_material & graphics::rail_earthwork_ground_marker) == 0U &&
                (vertex.asset_material & marker) != 0U &&
                vertex.position[0] >= left && vertex.position[0] <= right;
        });
    };
    require(schedule.observe(input()), "initial road dependency");
    schedule.commit();
    require(marker_present(graphics::rail_perimeter_fence_marker, 45.0, 55.0),
        "initial track fence missing");
    require(!marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0),
        "unexpected crossing");

    // This road shares a spatial bucket with the track but is outside the
    // opening and crossing envelopes; it must not trigger a mesh publication.
    add_road(1U, 30.0, 55.0, 70.0, 55.0);
    require(!schedule.observe(input()) && !schedule.needs_request(),
        "unrelated road requested rail mesh");
    add_road(2U, 50.0, -80.0, 50.0, 80.0);
    require(schedule.observe(input()) && schedule.needs_request(),
        "new crossing did not request rail mesh");
    require(marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0) &&
        !marker_present(graphics::rail_perimeter_fence_marker, 45.0, 55.0) &&
        marker_present(graphics::rail_perimeter_fence_marker, 75.0, 90.0),
        "crossing or fence opening missing");
    schedule.commit();
    const auto crossing = roads.capture_persistent_state();
    require(roads.update_segment_profile(2U, transport::RoadProfile::Collector), "crossing upgrade");
    require(schedule.observe(input()), "crossing profile did not request rail mesh");
    schedule.commit();
    require(roads.remove_segment(2U), "crossing removal");
    require(schedule.observe(input()) &&
        !marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0) &&
        marker_present(graphics::rail_perimeter_fence_marker, 45.0, 55.0),
        "crossing removal did not restore fence");
    schedule.commit();
    require(roads.restore_persistent_state(crossing), "crossing undo");
    require(schedule.observe(input()) &&
        marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0),
        "restored crossing did not request rail mesh");
    schedule.commit();
    require(roads.update_segment_capacity(2U, 256.0), "crossing capacity update");
    require(!schedule.observe(input()), "traffic capacity requested rail mesh");
    auto separated = crossing;
    separated.segments.back().grade = transport::RoadGrade::GradeSeparated;
    require(roads.restore_persistent_state(separated), "grade separation restore");
    require(schedule.observe(input()) &&
        !marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0) &&
        marker_present(graphics::rail_perimeter_fence_marker, 45.0, 55.0),
        "grade separation did not remove crossing");
    schedule.commit();
    auto curved = crossing;
    curved.segments.back().geometry = {{50.0, -80.0}, {48.0, 0.0}, {50.0, 80.0}};
    require(roads.restore_persistent_state(curved), "crossing geometry restore");
    require(schedule.observe(input()) &&
        marker_present(graphics::rail_crossing_detail_marker, 0.0, 100.0),
        "road polyline crossing did not request rail mesh");
    schedule.commit();
    require(roads.restore_persistent_state(crossing), "straight crossing restore");
    require(schedule.observe(input()), "crossing geometry edit was not observed");
    schedule.commit();
    const auto near_signature = input().road_signature;
    bounds = {-20.0, -20.0, 10.0, 20.0};
    require(schedule.observe(input()) && input().road_signature != near_signature,
        "camera coverage did not recheck road dependencies");
    schedule.commit();
    bounds = {-20.0, -20.0, 120.0, 20.0};
    require(schedule.observe(input()) && input().road_signature == near_signature,
        "returning to crossing coverage missed road");
    schedule.commit();
    lod = graphics::CorridorRenderLod::Far;
    require(schedule.observe(input()), "far LOD change was not observed");
    schedule.commit();
    require(roads.remove_segment(2U), "far LOD crossing removal");
    require(!schedule.observe(input()), "road edit rebuilt road-independent far LOD");
    lod = graphics::CorridorRenderLod::Near;
    require(schedule.observe(input()) && input().road_signature != near_signature,
        "near LOD failed to observe crossing removal");
    schedule.commit();
    ++world;
    require(schedule.observe(input()), "world replacement did not request rail mesh");
}
void world_replacement_tests() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield first(config), second(config);
    (void)first.ensure_resident({0, 0});
    auto& changed_page = second.ensure_resident({0, 0});
    std::fill(changed_page.heights.begin(), changed_page.heights.end(), 8.0F);
    second.notify_render_content_changed();
    // Unedited resident heights are deliberately omitted from this hash.
    require(first.render_content_hash() == second.render_content_hash(),
        "world replacement fixture must share the render hash");
    rail::RailNetwork rail;
    transport::RoadNetworkSource roads;
    require(rail.build_track({8.0, 12.0, 24.0, 12.0}, first).success(), "world fixture track");
    const graphics::RoadRenderBounds bounds{0, 0, 32, 32};
    const auto lod = graphics::CorridorRenderLod::Near;
    const auto first_mesh = graphics::build_rail_mesh(rail, 0.0, &first, &bounds, &roads, lod, false);
    const auto second_mesh = graphics::build_rail_mesh(rail, 0.0, &second, &bounds, &roads, lod, false);
    const auto highest = [](const auto& mesh) {
        return std::max_element(mesh.vertices.begin(), mesh.vertices.end(),
            [](const auto& a, const auto& b) { return a.position[1] < b.position[1]; })->position[1];
    };
    require(!first_mesh.vertices.empty() && !second_mesh.vertices.empty() &&
        highest(second_mesh) > highest(first_mesh), "world fixture did not affect the rail mesh");

    graphics::AsyncRailMesh worker;
    require(worker.prepare(rail, roads, first, false), "first world prepare");
    require(worker.request(bounds, lod), "first world request");
    const auto old_request = worker.requested_generation();
    const auto old_epoch = worker.scene_epoch();
    // Do not poll until the world has changed: the old job may be queued,
    // executing, or already finished, and none of those outcomes may publish.
    worker.invalidate_world();
    require(worker.prepare(rail, roads, second, false), "replacement world prepare");
    require(!drain(worker), "previous world result published");
    require(worker.request(bounds, lod), "replacement world request");
    auto result = drain(worker);
    require(result.has_value(), "replacement world result missing");
    require(result->scene_epoch == worker.scene_epoch() && result->scene_epoch != old_epoch &&
        result->request_generation > old_request, "replacement world identity missing");
    require(!result->mesh.vertices.empty() && highest(result->mesh) > highest(first_mesh),
        "replacement world used the previous terrain snapshot");
}
void underground_visibility_tests() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(50.0, 0.0, 8U);
    const double ground = terrain.sample_render_height(50.0, 0.0);
    rail::RailNetwork rail;
    rail::RailTrackPlacementRequest request{0.0, 0.0, 100.0, 0.0,
        rail::RailElevationMode::Underground, false};
    request.start_elevation = ground - 6.0;
    request.end_elevation = ground - 6.0;
    request.ignore_environment_constraints = true;
    require(rail.build_track(request, terrain).success(), "underground fixture track");
    const auto saved = rail.capture_persistent_state();
    rail::RailNetwork restored;
    require(restored.restore_persistent_state(saved), "underground fixture restore");
    transport::RoadNetworkSource roads;
    const graphics::RoadRenderBounds bounds{-20, -20, 120, 20};
    const auto lod = graphics::CorridorRenderLod::Near;
    const auto contains_buried_track = [ground](const graphics::RoadRenderMesh& mesh) {
        return !mesh.indices.empty() && std::any_of(mesh.vertices.begin(), mesh.vertices.end(),
            [ground](const auto& vertex) {
                return vertex.position[0] >= 0.0F && vertex.position[0] <= 100.0F &&
                    std::abs(vertex.position[2]) < 3.0F && vertex.position[1] < ground - 4.0;
            });
    };
    const auto surface = graphics::build_rail_mesh(restored, 0.0, &terrain, &bounds,
        &roads, lod, false);
    const auto underground = graphics::build_rail_mesh(restored, 0.0, &terrain, &bounds,
        &roads, lod, false, true, false, nullptr, true);
    require(!contains_buried_track(surface), "surface view exposed buried rail");
    require(contains_buried_track(underground), "restored underground rail missing in underground view");

    graphics::AsyncRailMesh worker;
    graphics::RailMeshSchedule schedule;
    require(worker.prepare(restored, roads, terrain, false), "underground scene prepare");
    graphics::RailMeshInput input{worker.world_identity(), graphics::rail_static_visual_signature(restored),
        roads.committed_change_stamp(), terrain.render_content_hash(), 0, 0, bounds, lod, false};
    require(schedule.observe(input), "surface view observation");
    schedule.commit();

    // A completed worker result is stale if the user has toggled back while
    // it was in flight, regardless of how quickly the worker finished.
    input.include_underground = true;
    require(schedule.observe(input), "underground view was not observed");
    const auto stale_generation = schedule.begin(worker.scene_epoch());
    require(stale_generation && worker.request(bounds, lod, false, stale_generation, true),
        "underground worker request");
    input.include_underground = false;
    require(schedule.observe(input), "surface return was not observed");
    worker.wait();
    auto stale = worker.poll();
    require(stale && stale->include_underground && !schedule.finish(&*stale) &&
        schedule.needs_request(), "stale underground result was published");

    const auto surface_generation = schedule.begin(worker.scene_epoch());
    require(surface_generation && worker.request(bounds, lod, false, surface_generation, false),
        "surface worker request");
    worker.wait();
    auto returned_surface = worker.poll();
    require(returned_surface && schedule.finish(&*returned_surface) &&
        !contains_buried_track(returned_surface->mesh), "surface return exposed buried rail");
    schedule.commit();

    input.include_underground = true;
    require(schedule.observe(input), "second underground view was not observed");
    const auto underground_generation = schedule.begin(worker.scene_epoch());
    require(underground_generation && worker.request(bounds, lod, false, underground_generation, true),
        "second underground worker request");
    worker.wait();
    auto visible = worker.poll();
    require(visible && schedule.finish(&*visible) && contains_buried_track(visible->mesh),
        "underground worker did not publish buried rail");
    schedule.commit();
}
void latest_request_tests() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(64.0, 0.0, 8U);
    rail::RailNetwork rail;
    transport::RoadNetworkSource roads;
    require(rail.build_track({0.0, 0.0, 40.0, 0.0}, terrain).success(), "initial track");
    graphics::AsyncRailMesh worker;
    graphics::RailMeshSchedule schedule;
    const graphics::RoadRenderBounds bounds{-20, -20, 180, 20};
    const auto lod = graphics::CorridorRenderLod::Near;
    const auto input = [&] (std::uint64_t invalidation) {
        return graphics::RailMeshInput{worker.world_identity(), graphics::rail_static_visual_signature(rail),
            roads.change_stamp(), terrain.render_content_hash(), 0, invalidation, bounds, lod};
    };
    require(schedule.observe(input(0)), "initial observation missing");
    schedule.commit(); // Initial synchronous publication.
    const auto initial_commit = schedule.committed_generation();

    require(rail.build_track({40.0, 0.0, 80.0, 0.0}, terrain).success(), "first edit");
    require(schedule.observe(input(1)), "first edit not observed");
    require(worker.prepare(rail, roads, terrain, false, 1), "first edit scene");
    const auto old_generation = schedule.begin(worker.scene_epoch());
    require(old_generation != 0 && worker.request(bounds, lod, false, old_generation), "first edit request");

    // Do not poll the old request until the later edit is observed. This is
    // deterministic whether the worker is queued, running, or already done.
    require(rail.build_track({80.0, 0.0, 140.0, 0.0}, terrain).success(), "second edit");
    for (std::uint64_t version = 2; version < 202; ++version) {
        const auto latest = input(version);
        require(schedule.observe(latest), "edit was not observed");
        const auto generation = schedule.requested_generation();
        require(!schedule.observe(latest) && schedule.requested_generation() == generation,
            "unchanged input produced another request");
        require(schedule.outstanding_count() == 2 && !schedule.needs_request(),
            "pending edits accumulated or started an extra job");
    }
    const auto latest_generation = schedule.requested_generation();
    worker.wait();
    auto stale = worker.poll();
    require(stale && !schedule.finish(&*stale), "earlier edit published");
    require(schedule.committed_generation() == initial_commit && schedule.needs_request() &&
        schedule.outstanding_count() == 1, "latest edit was lost");

    require(worker.prepare(rail, roads, terrain, false, 201), "latest edit scene");
    require(schedule.begin(worker.scene_epoch()) == latest_generation &&
        worker.request(bounds, lod, false, latest_generation), "latest edit request");
    worker.wait();
    auto latest = worker.poll();
    require(latest && schedule.finish(&*latest), "latest edit was rejected");
    require(latest->request_generation == latest_generation &&
        std::any_of(latest->mesh.vertices.begin(), latest->mesh.vertices.end(),
            [](const auto& vertex) { return vertex.position[0] > 120.0F; }),
        "latest edit geometry missing");
    schedule.commit();
    require(schedule.committed_generation() == latest_generation && schedule.outstanding_count() == 0,
        "latest edit did not settle");

    // Exercise each publication guard through the same schedule used by the
    // frame loop. A rejected result leaves the desired input pending.
    require(schedule.observe(input(202)), "guard edit not observed");
    for (int mismatch = 0; mismatch < 5; ++mismatch) {
        const auto generation = schedule.begin(123);
        require(generation != 0, "guard request missing");
        graphics::RailMeshResult candidate{{}, bounds, lod};
        candidate.scene_epoch = 123;
        candidate.world_identity = worker.world_identity();
        candidate.request_generation = generation;
        if (mismatch == 0) ++candidate.scene_epoch;
        if (mismatch == 1) ++candidate.world_identity;
        if (mismatch == 2) candidate.bounds.maximum_x += 1.0;
        if (mismatch == 3) candidate.lod = graphics::CorridorRenderLod::Far;
        if (mismatch == 4) ++candidate.request_generation;
        require(!schedule.finish(&candidate) && schedule.needs_request() &&
            schedule.committed_generation() == latest_generation, "mismatched result published");
    }

    require(worker.prepare(rail, roads, terrain, false, 202), "explicit visual edit did not refresh scene");
    require(!worker.prepare(rail, roads, terrain, false, 202), "unchanged scene copied");
    const auto before_restore = schedule.begin(worker.scene_epoch());
    require(worker.request(bounds, lod, false, before_restore), "pre-restore request");
    const auto old_world = worker.world_identity();
    worker.invalidate_world();
    require(worker.world_identity() != old_world && schedule.observe(input(202)), "world change not observed");
    require(!schedule.has_committed_world(worker.world_identity()), "old world considered published");
    worker.wait();
    auto old_world_result = worker.poll();
    require(!old_world_result && !schedule.finish(nullptr), "pre-restore result published");
    require(schedule.needs_request(), "replacement world request lost");
}
void station_guide_cache_tests(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads) {
    rail::RailNetwork network;
    const auto first_edge = network.build_track({1.0, 1.0, 8.0, 1.0}, terrain).edge;
    const auto second_edge = network.build_track({8.0, 1.0, 15.0, 1.0}, terrain).edge;
    require(first_edge && second_edge, "guide fixture tracks");
    const std::array stations{
        network.add_station(1.0, 1.0, "First", terrain),
        network.add_station(8.0, 1.0, "Middle", terrain),
        network.add_station(15.0, 1.0, "Last", terrain)};
    const std::array route{first_edge, second_edge};
    const auto service = network.create_service("Local", rail::RailServiceType::Local,
        stations, route);
    const auto depot = network.add_depot(1.0, 1.0, terrain, 16U);
    require(service && depot && network.assign_depot(service, depot) &&
        network.assign_trainsets(service, 3U) &&
        network.set_service_state(service, rail::RailOperatingState::Active),
        "guide fixture service");
    network.tick(0U);

    graphics::AsyncRailMesh worker;
    const graphics::RoadRenderBounds bounds{-30.0, -30.0, 50.0, 30.0};
    const auto lod = graphics::CorridorRenderLod::Near;
    require(worker.prepare(network, roads, terrain), "guide initial scene");
    const auto edit = [&](const auto& mutate, const char* message,
                          bool display_only = false) {
        const auto signature = graphics::rail_static_visual_signature(network);
        const auto simulation_hash = network.state_hash();
        require(worker.request(bounds, lod), "guide old scene request");
        mutate();
        if (display_only) require(network.state_hash() == simulation_hash,
            "display-only edit changed simulation hash semantics");
        require(graphics::rail_static_visual_signature(network) != signature, message);
        require(worker.prepare(network, roads, terrain), message);
        require(!drain(worker), "stale station guide published after edit");
        require(worker.request(bounds, lod), "guide edited scene request");
        const auto current = drain(worker);
        require(current.has_value(), "edited guide result missing");
        equal(current->mesh, graphics::build_rail_mesh(network, 0.0, &terrain,
            &bounds, &roads, lod));
        require(!worker.prepare(network, roads, terrain), "unchanged guide scene copied");
    };
    edit([&] { require(network.set_service_name(service, "Airport"), "rename service"); },
        "service name did not invalidate", true);
    edit([&] { require(network.set_service_display_name(service, "Fast"), "rename type"); },
        "service display name did not invalidate", true);
    edit([&] { require(network.set_line_name(service, "Metro"), "rename line"); },
        "line name did not invalidate", true);
    edit([&] { require(network.set_service_color(service, .9, .2, .1), "service color"); },
        "service color did not invalidate", true);
    edit([&] { require(network.assign_trainsets(service, 4U), "trainset allocation"); },
        "assigned trainsets did not invalidate");
    edit([&] {
        const std::array<std::uint8_t, 3> pattern{1U, 0U, 1U};
        require(network.set_service_pattern(service, pattern), "stopping pattern");
    }, "stopping pattern did not invalidate");
    edit([&] { require(network.set_service_state(service,
        rail::RailOperatingState::Suspended), "suspend service"); },
        "service suspension did not invalidate");
    edit([&] { require(network.set_service_state(service,
        rail::RailOperatingState::Active), "activate service"); },
        "service activation did not invalidate");
    edit([&] {
        auto state = network.capture_persistent_state();
        state.stations.front().name = "First renamed";
        require(network.restore_persistent_state(state), "station rename restore");
    }, "station name did not invalidate", true);
    edit([&] {
        auto state = network.capture_persistent_state();
        state.stations.back().name = "Terminus renamed";
        require(network.restore_persistent_state(state), "adjacent rename restore");
    }, "adjacent station name did not invalidate", true);

    const auto headway = [&](double minutes) {
        auto state = network.capture_persistent_state();
        state.services.front().headway_minutes = minutes;
        require(network.restore_persistent_state(state), "headway restore");
    };
    edit([&] { headway(8.2); }, "advertised headway did not invalidate", true);
    const auto same_bucket = [&](double minutes) {
        const auto signature = graphics::rail_static_visual_signature(network);
        headway(minutes);
        require(graphics::rail_static_visual_signature(network) == signature,
            "same displayed interval changed signature");
        require(!worker.prepare(network, roads, terrain), "same interval copied scene");
    };
    same_bucket(8.9);
    same_bucket(9.0);
    edit([&] { headway(9.01); }, "integer interval boundary did not invalidate", true);
    edit([&] { headway(999.0); }, "maximum interval did not invalidate", true);
    same_bucket(1000.0);
    edit([&] { headway(0.0); }, "unknown interval did not invalidate", true);
    same_bucket(-1.0);
    same_bucket(std::numeric_limits<double>::infinity());
    same_bucket(std::numeric_limits<double>::quiet_NaN());

    // Passenger demand and elapsed simulation time do not own static signs.
    const auto signature = graphics::rail_static_visual_signature(network);
    auto state = network.capture_persistent_state();
    ++state.metrics.tick;
    state.stations.front().usage += 100.0;
    state.stations.front().waiting_passengers += 20.0;
    state.services.front().ridership_per_hour += 100.0;
    state.services.front().load_factor += .1;
    require(network.restore_persistent_state(state), "operating stats restore");
    require(graphics::rail_static_visual_signature(network) == signature,
        "operating statistics changed static guide signature");
    require(!worker.prepare(network, roads, terrain), "operating statistics copied scene");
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
        road_dependency_tests();
        station_guide_cache_tests(terrain, roads);
        world_replacement_tests();
        underground_visibility_tests();
        latest_request_tests();
        require(rail.build_track({0.0, 0.0, 100.0, 0.0}, terrain).success(), "track");
        graphics::RoadRenderBounds bounds{-20, -20, 120, 20};
        graphics::AsyncRailMesh worker;
        require(worker.prepare(rail, roads, terrain), "initial scene");
        {
            transport::RoadNetworkSource preview_roads;
            graphics::AsyncRailMesh preview_worker;
            require(preview_worker.prepare(rail, preview_roads, terrain), "road preview rail scene");
            transport::RoadPlacementRequest request{};
            request.points = {{1000.0, 1000.0}, {1100.0, 1000.0}};
            require(transport::preview_road(preview_roads, request).success, "road preview");
            require(!preview_worker.prepare(rail, preview_roads, terrain),
                "rolled-back preview rebuilt rail scene");
            require(transport::place_road(preview_roads, request).success, "road commit");
            require(preview_worker.prepare(rail, preview_roads, terrain),
                "committed road did not rebuild rail scene");
        }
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
        const auto before_edit = rail.capture_persistent_state();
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

        // Restore the pre-edit state as Undo would, then redo the edit. Polling
        // only after each restore makes the stale-result test independent of
        // whether the previous job was queued, running, or already complete.
        const auto after_edit = rail.capture_persistent_state();
        require(worker.request(bounds, lod), "pre-undo request");
        require(rail.restore_persistent_state(before_edit), "undo rail restore");
        worker.invalidate_world();
        require(worker.prepare(rail, roads, terrain), "undo scene missing");
        require(!drain(worker), "pre-undo result published");
        require(worker.request(bounds, lod), "undo request");
        auto undone = drain(worker);
        require(undone && !undone->mesh.vertices.empty(), "undo removed unchanged track");
        require(std::none_of(undone->mesh.vertices.begin(), undone->mesh.vertices.end(),
            [](const auto& vertex) { return vertex.position[0] > 150.0F; }),
            "undo restored removed track geometry");
        require(worker.request(bounds, lod), "pre-redo request");
        require(rail.restore_persistent_state(after_edit), "redo rail restore");
        worker.invalidate_world();
        require(worker.prepare(rail, roads, terrain), "redo scene missing");
        require(!drain(worker), "pre-redo result published");
        require(worker.request(bounds, lod), "redo request");
        auto redone = drain(worker);
        require(redone && std::any_of(redone->mesh.vertices.begin(), redone->mesh.vertices.end(),
            [](const auto& vertex) { return vertex.position[0] > 150.0F; }),
            "redo did not restore track geometry");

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
