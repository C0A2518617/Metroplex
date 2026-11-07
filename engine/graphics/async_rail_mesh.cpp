#include "engine/graphics/async_rail_mesh.h"
#include "engine/graphics/metro_view.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <future>
#include <stdexcept>
#include <string_view>

namespace metroplex::graphics {
std::uint64_t rail_static_visual_signature(const rail::RailNetwork& network) noexcept {
    auto hash = network.state_hash();
    const auto add = [&hash](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    const auto text = [&add](std::string_view value) {
        add(value.size());
        for (const unsigned char byte : value) add(byte);
    };
    add(network.stations().size());
    for (const auto& station : network.stations()) {
        add(station.id);
        text(station.name);
    }
    add(network.services().size());
    for (const auto& service : network.services()) {
        add(service.id);
        text(service.name);
        text(service.display_name);
        add(std::bit_cast<std::uint64_t>(service.color_r));
        add(std::bit_cast<std::uint64_t>(service.color_g));
        add(std::bit_cast<std::uint64_t>(service.color_b));
        // Match rail_station_service_guide: this is a static advertised
        // interval, never a simulation tick, countdown, or arrival estimate.
        const auto interval = service.state == rail::RailOperatingState::Active &&
            service.assigned_trainsets > 0U && std::isfinite(service.headway_minutes) &&
            service.headway_minutes > 0.0 ? static_cast<unsigned>(
                std::clamp(std::ceil(service.headway_minutes), 1.0, 999.0)) : 0U;
        add(interval);
    }
    return hash;
}

RoadRenderBounds rail_mesh_coverage_bounds(RoadRenderBounds required,
    RoadRenderBounds resident, double guard, double snap) noexcept {
    if (!metro_bounds_valid(required)) return required;
    if (metro_bounds_valid(resident) &&
        resident.minimum_x <= required.minimum_x && resident.minimum_y <= required.minimum_y &&
        resident.maximum_x >= required.maximum_x && resident.maximum_y >= required.maximum_y)
        return resident;
    auto result = metro_expand_bounds(required, guard);
    if (std::isfinite(snap) && snap > 0.0) {
        result.minimum_x = std::floor(result.minimum_x / snap) * snap;
        result.minimum_y = std::floor(result.minimum_y / snap) * snap;
        result.maximum_x = std::ceil(result.maximum_x / snap) * snap;
        result.maximum_y = std::ceil(result.maximum_y / snap) * snap;
    }
    return result;
}

std::uint64_t RailRoadVisualCache::signature(const rail::RailNetwork& rail,
    const transport::RoadNetworkSource& roads, std::uint64_t world_identity,
    std::uint64_t rail_signature, RoadRenderBounds bounds, CorridorRenderLod lod) {
    const auto road_stamp = roads.committed_change_stamp();
    if (initialized_ && world_identity_ == world_identity && rail_signature_ == rail_signature &&
        road_stamp_ == road_stamp && lod_ == lod &&
        bounds_.minimum_x == bounds.minimum_x && bounds_.minimum_y == bounds.minimum_y &&
        bounds_.maximum_x == bounds.maximum_x && bounds_.maximum_y == bounds.maximum_y)
        return signature_;
    signature_ = rail_road_visual_signature(rail, roads, bounds, lod);
    initialized_ = true;
    world_identity_ = world_identity;
    rail_signature_ = rail_signature;
    road_stamp_ = road_stamp;
    bounds_ = bounds;
    lod_ = lod;
    return signature_;
}

bool RailMeshInput::operator==(const RailMeshInput& other) const noexcept {
    return world_identity == other.world_identity && rail_signature == other.rail_signature &&
        road_signature == other.road_signature && terrain_hash == other.terrain_hash &&
        static_slice_revision == other.static_slice_revision &&
        visual_invalidation == other.visual_invalidation && lod == other.lod &&
        include_underground == other.include_underground &&
        bounds.minimum_x == other.bounds.minimum_x && bounds.minimum_y == other.bounds.minimum_y &&
        bounds.maximum_x == other.bounds.maximum_x && bounds.maximum_y == other.bounds.maximum_y;
}
bool RailMeshSchedule::observe(const RailMeshInput& input) noexcept {
    if (requested_ && *requested_ == input) return false;
    requested_ = input;
    ++requested_generation_;
    return true;
}
bool RailMeshSchedule::needs_request() const noexcept {
    return requested_ && running_generation_ == 0 && requested_generation_ != committed_generation_;
}
bool RailMeshSchedule::has_committed_world(std::uint64_t identity) const noexcept {
    return committed_ && committed_->world_identity == identity;
}
std::uint64_t RailMeshSchedule::begin(std::uint64_t scene_epoch) noexcept {
    if (!needs_request()) return 0;
    running_ = requested_;
    running_generation_ = requested_generation_;
    running_epoch_ = scene_epoch;
    return running_generation_;
}
bool RailMeshSchedule::finish(const RailMeshResult* result) noexcept {
    const bool current = result && running_ && requested_ &&
        running_generation_ == requested_generation_ && running_generation_ != committed_generation_ &&
        *running_ == *requested_ && result->request_generation == running_generation_ &&
        result->scene_epoch == running_epoch_ && result->world_identity == running_->world_identity &&
        result->lod == running_->lod && result->include_underground == running_->include_underground &&
        result->bounds.minimum_x == running_->bounds.minimum_x &&
        result->bounds.minimum_y == running_->bounds.minimum_y &&
        result->bounds.maximum_x == running_->bounds.maximum_x &&
        result->bounds.maximum_y == running_->bounds.maximum_y;
    running_.reset();
    running_generation_ = 0;
    running_epoch_ = 0;
    return current;
}
void RailMeshSchedule::commit() noexcept {
    committed_ = requested_;
    committed_generation_ = requested_generation_;
}
std::size_t RailMeshSchedule::outstanding_count() const noexcept {
    const auto running = running_generation_ != 0 ? 1U : 0U;
    const auto pending = requested_ && requested_generation_ != committed_generation_ &&
        requested_generation_ != running_generation_ ? 1U : 0U;
    return running + pending;
}

struct AsyncRailMesh::State {
    struct Scene {
        rail::RailNetwork rail;
        transport::RoadNetworkSource roads;
        // An immutable copy shared between scenes while the terrain content is unchanged. It replaces the
        // former capture/restore of the persistent state, which took about half a second on the main thread
        // for every rail or road change.
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        bool static_station_information = true;
        Scene(const rail::RailNetwork& network, const transport::RoadNetworkSource& source,
            std::shared_ptr<const terrain::TerrainHeightfield> heightfield, bool information)
            : rail(network), roads(source), terrain(std::move(heightfield)), static_station_information(information) {}
    };
    struct Output { RailMeshResult result; std::uint64_t epoch; };
    std::uint64_t epoch = 1, world_identity = 1, rail_hash = 0, road_stamp = 0, terrain_hash = 0;
    std::uint64_t requested_generation = 0;
    std::uint64_t visual_invalidation = 0;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot;
    std::uint64_t terrain_snapshot_hash = 0;
    std::shared_ptr<const Scene> scene;
    std::future<Output> running;
    // Join before destroying snapshots and futures, including on shutdown.
    jobs::JobSystem worker{1};
};

AsyncRailMesh::AsyncRailMesh() : state_(std::make_unique<State>()) {}
AsyncRailMesh::~AsyncRailMesh() = default;
bool AsyncRailMesh::busy() const noexcept { return state_->running.valid(); }
std::uint64_t AsyncRailMesh::scene_epoch() const noexcept { return state_->epoch; }
std::uint64_t AsyncRailMesh::world_identity() const noexcept { return state_->world_identity; }
std::uint64_t AsyncRailMesh::requested_generation() const noexcept { return state_->requested_generation; }
void AsyncRailMesh::invalidate() {
    ++state_->epoch;
    state_->scene.reset();
}
void AsyncRailMesh::invalidate_world() {
    invalidate();
    ++state_->world_identity;
    state_->terrain_snapshot.reset();
    state_->terrain_snapshot_hash = 0;
}
bool AsyncRailMesh::prepare(const rail::RailNetwork& rail,
    const transport::RoadNetworkSource& roads, const terrain::TerrainHeightfield& terrain,
    bool static_station_information, std::uint64_t visual_invalidation) {
    auto& state = *state_;
    const auto rail_hash = rail_static_visual_signature(rail);
    const auto terrain_hash = terrain.render_content_hash();
    if (state.scene && state.rail_hash == rail_hash && state.road_stamp == roads.committed_change_stamp() &&
        state.terrain_hash == terrain_hash && state.visual_invalidation == visual_invalidation &&
        state.scene->static_station_information == static_station_information) return false;
    if (!state.terrain_snapshot || state.terrain_snapshot_hash != terrain_hash) {
        state.terrain_snapshot = terrain.render_world_snapshot();
        state.terrain_snapshot_hash = terrain_hash;
    }
    auto scene = std::make_shared<State::Scene>(rail, roads, state.terrain_snapshot, static_station_information);
    ++state.epoch;
    state.rail_hash = rail_hash;
    state.road_stamp = roads.committed_change_stamp();
    state.terrain_hash = terrain_hash;
    state.visual_invalidation = visual_invalidation;
    state.scene = std::move(scene);
    return true;
}
bool AsyncRailMesh::request(RoadRenderBounds bounds, CorridorRenderLod lod, bool prepare_presentation,
    std::uint64_t generation, bool include_underground) {
    auto& state = *state_;
    if (busy()) return false;
    if (!state.scene || !metro_bounds_valid(bounds))
        throw std::logic_error("rail mesh request without a scene or valid bounds");
    if (generation != 0 && generation < state.requested_generation)
        throw std::logic_error("rail mesh generation cannot move backwards");
    const auto request_generation = generation != 0 ? generation : state.requested_generation + 1U;
    state.requested_generation = request_generation;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [scene = state.scene, epoch = state.epoch, world_identity = state.world_identity,
            request_generation, bounds, lod, prepare_presentation, include_underground] {
            const auto started = std::chrono::steady_clock::now();
            std::vector<RailObjectRenderRange> object_ranges;
            auto mesh = build_rail_mesh(scene->rail, 0.0, scene->terrain.get(), &bounds, &scene->roads,
                lod, scene->static_station_information, true, false, &object_ranges, include_underground);
            RailMeshResult result{std::move(mesh), bounds, lod};
            result.object_ranges=std::move(object_ranges);
            result.scene_epoch = epoch;
            result.world_identity = world_identity;
            result.request_generation = request_generation;
            result.include_underground = include_underground;
            if (prepare_presentation) {
                const auto presentation_started = std::chrono::steady_clock::now();
                result.presentation.emplace(std::move(result.mesh));
                result.presentation_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - presentation_started).count();
            }
            const double elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            result.build_ms = elapsed;
            return State::Output{std::move(result), epoch};
        });
    state.running = task->get_future();
    state.worker.submit_named("static rail presentation", [task] { (*task)(); });
    return true;
}
void AsyncRailMesh::wait() const {
    if (state_->running.valid()) state_->running.wait();
}
std::optional<RailMeshResult> AsyncRailMesh::poll() {
    auto& state = *state_;
    if (!state.running.valid() ||
        state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return {};
    auto output = state.running.get();
    if (!state.scene || output.epoch != state.epoch) return {};
    return std::move(output.result);
}
}
