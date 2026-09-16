#include "engine/graphics/async_road_activity.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <future>
#include <stdexcept>
#include <algorithm>

namespace metroplex::graphics {
namespace {
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::duration value) {
    return std::chrono::duration<double, std::milli>(value).count();
}
bool same_bounds(const RoadRenderBounds& a, const RoadRenderBounds& b) {
    return a.minimum_x == b.minimum_x && a.minimum_y == b.minimum_y &&
        a.maximum_x == b.maximum_x && a.maximum_y == b.maximum_y;
}
}

struct AsyncRoadActivity::State {
    struct Scene {
        transport::RoadNetworkSource roads;
        terrain::TerrainHeightfield terrain;
        Scene(const transport::RoadNetworkSource& source,
            const terrain::TerrainHeightfield& heightfield) : roads(source), terrain(heightfield.config()) {
            std::string error;
            if (!terrain.restore_persistent_state(heightfield.capture_persistent_state(), &error))
                throw std::runtime_error("road activity terrain snapshot: " + error);
        }
    };
    struct Input {
        std::shared_ptr<const Scene> scene;
        std::vector<transport::RoadSegmentTrafficStats> statistics;
        RoadRenderBounds bounds;
        RoadActivityConfig config;
        std::uint64_t epoch, tick;
        Clock::time_point requested;
    };
    struct Output {
        RoadActivityResult result;
        std::uint64_t epoch;
        Clock::time_point requested;
        double worker_ms;
    };
    std::uint64_t epoch = 1, source_stamp = 0, terrain_hash = 0;
    bool needs_request = true;
    std::shared_ptr<const Scene> scene;
    RoadRenderBounds bounds{};
    RoadActivityConfig config{};
    std::unique_ptr<Input> queued;
    std::future<Output> running;
    RoadActivityCache cache; // accessed only by this serial worker
    AsyncRoadActivityMetrics metrics;
    // Destruction joins before cache/futures/snapshots are destroyed.
    jobs::JobSystem worker{1};
};

AsyncRoadActivity::AsyncRoadActivity() : state_(std::make_unique<State>()) {}
AsyncRoadActivity::~AsyncRoadActivity() = default;
const AsyncRoadActivityMetrics& AsyncRoadActivity::metrics() const noexcept { return state_->metrics; }
bool AsyncRoadActivity::needs_request() const noexcept { return state_->needs_request; }

void AsyncRoadActivity::invalidate() {
    auto& state = *state_;
    ++state.epoch;
    state.queued.reset();
    state.scene.reset();
    state.source_stamp = 0;
    // The next prepared world may restart its authoritative tick at zero.
    state.metrics.published_tick = 0;
    state.needs_request = true;
    state.metrics.queued = 0;
}

bool AsyncRoadActivity::prepare(const transport::RoadNetworkSource& source,
    const terrain::TerrainHeightfield& terrain, RoadRenderBounds bounds, RoadActivityConfig config) {
    auto& state = *state_;
    const auto started = Clock::now();
    const auto terrain_hash = terrain.render_content_hash();
    const bool scene_changed = !state.scene || state.source_stamp != source.change_stamp() ||
        state.terrain_hash != terrain_hash;
    const bool changed = scene_changed || !same_bounds(state.bounds, bounds) || state.config != config;
    if (changed) {
        ++state.epoch;
        state.needs_request = true;
        state.queued.reset();
        state.metrics.queued = 0;
        if (scene_changed) {
            auto scene = std::make_shared<State::Scene>(source, terrain);
            state.scene = std::move(scene);
            state.source_stamp = source.change_stamp();
            state.terrain_hash = terrain_hash;
            ++state.metrics.scene_snapshots;
            // Publication ordering is scoped to a scene.  Keeping the old
            // world's high-water mark would reject every result after loading
            // a save whose simulation tick is lower.
            state.metrics.published_tick = 0;
        }
        state.bounds = bounds;
        state.config = config;
    }
    state.metrics.snapshot_ms += milliseconds(Clock::now() - started);
    return scene_changed;
}

void AsyncRoadActivity::request(std::vector<transport::RoadSegmentTrafficStats> statistics,
    std::uint64_t tick) {
    auto& state = *state_;
    if (!state.scene) throw std::logic_error("road activity request without prepared scene");
    if (state.queued) ++state.metrics.coalesced;
    state.queued = std::make_unique<State::Input>(State::Input{
        state.scene, std::move(statistics), state.bounds, state.config, state.epoch, tick, Clock::now()});
    state.metrics.queued = 1;
    state.needs_request = false;
    launch();
}

void AsyncRoadActivity::launch() {
    auto& state = *state_;
    if (state.running.valid() || !state.queued) return;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [&state, input = std::move(state.queued)] {
            const auto started = Clock::now();
            RoadActivityResult result;
            result.tick = input->tick;
            result.mesh = build_representative_road_activity(input->scene->roads,
                input->statistics, static_cast<double>(input->tick) * 0.05,
                &input->scene->terrain, &input->bounds, input->config, &result.activity, &state.cache);
            return State::Output{std::move(result), input->epoch, input->requested,
                milliseconds(Clock::now() - started)};
        });
    state.running = task->get_future();
    state.worker.submit_named("road activity presentation", [task] { (*task)(); });
    ++state.metrics.submitted;
    state.metrics.running = 1;
    state.metrics.queued = 0;
}

std::optional<RoadActivityResult> AsyncRoadActivity::poll() {
    auto& state = *state_;
    if (!state.running.valid() ||
        state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return {};
    auto output = state.running.get(); // Ready only. Propagate errors, never silently freeze.
    state.metrics.running = 0;
    state.metrics.worker_ms += output.worker_ms;
    const auto age_ms = milliseconds(Clock::now() - output.requested);
    // Startup, window stalls and a long frame must not publish an ancient pose.
    // Retry even when paused; no new simulation tick is required to recover.
    const bool same_epoch = output.epoch == state.epoch && state.scene != nullptr;
    // A result can finish after a newer pose has already been published (for
    // example after a pause/seek or a view invalidation).  Never let that old
    // timestamp rewind the displayed actors.  Equal ticks remain valid so a
    // paused scene can recover from an expired build.
    const bool timestamp_current = output.result.tick >= state.metrics.published_tick;
    const bool valid = same_epoch && timestamp_current && age_ms <= 250.0;
    if (same_epoch && age_ms > 250.0) {
        ++state.metrics.expired;
        state.needs_request = !state.queued;
    }
    if (valid) {
        ++state.metrics.completed;
        state.metrics.published_tick = output.result.tick;
        state.metrics.last_vehicles = output.result.activity.vehicle_count;
        state.metrics.last_pedestrians = output.result.activity.pedestrian_count;
        state.metrics.last_vertices = output.result.mesh.vertices.size();
        if (output.result.mesh.vertices.empty()) ++state.metrics.empty_completed;
        else ++state.metrics.nonempty_completed;
        state.metrics.max_publication_age_ms = std::max(state.metrics.max_publication_age_ms,
            age_ms);
    } else ++state.metrics.discarded;
    launch();
    if (valid) return std::move(output.result);
    return {};
}

} // namespace metroplex::graphics
