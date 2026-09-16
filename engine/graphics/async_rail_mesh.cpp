#include "engine/graphics/async_rail_mesh.h"
#include "engine/graphics/metro_view.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <cmath>
#include <future>
#include <stdexcept>

namespace metroplex::graphics {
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

struct AsyncRailMesh::State {
    struct Scene {
        rail::RailNetwork rail;
        transport::RoadNetworkSource roads;
        terrain::TerrainHeightfield terrain;
        Scene(const rail::RailNetwork& network, const transport::RoadNetworkSource& source,
            const terrain::TerrainHeightfield& heightfield)
            : rail(network), roads(source), terrain(heightfield.config()) {
            std::string error;
            if (!terrain.restore_persistent_state(heightfield.capture_persistent_state(), &error))
                throw std::runtime_error("rail mesh terrain snapshot: " + error);
        }
    };
    struct Output { RailMeshResult result; std::uint64_t epoch; };
    std::uint64_t epoch = 1, rail_hash = 0, road_stamp = 0, terrain_hash = 0;
    std::shared_ptr<const Scene> scene;
    std::future<Output> running;
    // Join before destroying snapshots and futures, including on shutdown.
    jobs::JobSystem worker{1};
};

AsyncRailMesh::AsyncRailMesh() : state_(std::make_unique<State>()) {}
AsyncRailMesh::~AsyncRailMesh() = default;
bool AsyncRailMesh::busy() const noexcept { return state_->running.valid(); }
void AsyncRailMesh::invalidate() {
    ++state_->epoch;
    state_->scene.reset();
}
bool AsyncRailMesh::prepare(const rail::RailNetwork& rail,
    const transport::RoadNetworkSource& roads, const terrain::TerrainHeightfield& terrain) {
    auto& state = *state_;
    const auto rail_hash = rail.state_hash();
    const auto terrain_hash = terrain.render_content_hash();
    if (state.scene && state.rail_hash == rail_hash && state.road_stamp == roads.change_stamp() &&
        state.terrain_hash == terrain_hash) return false;
    auto scene = std::make_shared<State::Scene>(rail, roads, terrain);
    ++state.epoch;
    state.rail_hash = rail_hash;
    state.road_stamp = roads.change_stamp();
    state.terrain_hash = terrain_hash;
    state.scene = std::move(scene);
    return true;
}
bool AsyncRailMesh::request(RoadRenderBounds bounds, CorridorRenderLod lod) {
    auto& state = *state_;
    if (busy()) return false;
    if (!state.scene || !metro_bounds_valid(bounds))
        throw std::logic_error("rail mesh request without a scene or valid bounds");
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [scene = state.scene, epoch = state.epoch, bounds, lod] {
            const auto started = std::chrono::steady_clock::now();
            auto mesh = build_rail_mesh(scene->rail, 0.0, &scene->terrain, &bounds, &scene->roads, lod);
            const double elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            return State::Output{RailMeshResult{std::move(mesh), bounds, lod, elapsed}, epoch};
        });
    state.running = task->get_future();
    state.worker.submit_named("static rail presentation", [task] { (*task)(); });
    return true;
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
