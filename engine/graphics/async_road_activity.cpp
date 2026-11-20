#include "engine/graphics/async_road_activity.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <future>
#include <stdexcept>
#include <algorithm>
#include <unordered_map>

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
bool same_actor_config(RoadActivityConfig a, RoadActivityConfig b) {
    // Camera-derived fades/query margins are not changes to the actor world.
    // Exact comparison of these continuously changing doubles starved every
    // completed job while zooming. Apply new values to the next bounded job.
    a.individual_visibility = b.individual_visibility = 0;
    a.flow_visibility = b.flow_visibility = 0;
    a.boundary_fade_distance = b.boundary_fade_distance = 0;
    a.origin_query_margin = b.origin_query_margin = 0;
    // The camera moves continuously while jobs are in flight. Use the latest
    // reference for the next job without invalidating a completed pose.
    a.camera_lod_x = b.camera_lod_x = 0;
    a.camera_lod_z = b.camera_lod_z = 0;
    a.camera_lod_eye_height = b.camera_lod_eye_height = 0;
    return a == b;
}
bool overlaps(const RoadRenderBounds& a, const RoadRenderBounds& b) {
    return a.maximum_x > b.minimum_x && b.maximum_x > a.minimum_x &&
        a.maximum_y > b.minimum_y && b.maximum_y > a.minimum_y;
}
}

struct AsyncRoadActivity::State {
    struct Scene {
        transport::RoadNetworkSource roads;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        Scene(const transport::RoadNetworkSource& source,
            const terrain::TerrainHeightfield& heightfield)
            : roads(source), terrain(heightfield.render_world_snapshot()) {}
    };
    struct PublishedTransform {
        std::array<float, 3> position;
        float yaw;
        std::uint16_t gait_phase;
        std::uint32_t yaw_basis;
        std::uint32_t gait_sin;
    };
    // Sorted by stable id. Built on the worker so the render thread only swaps a pointer.
    struct PublishedEntry { std::uint64_t id; PublishedTransform transform; };
    using TransformSnapshot = std::shared_ptr<const std::vector<PublishedEntry>>;
    struct Input {
        std::shared_ptr<const Scene> scene;
        std::vector<transport::RoadSegmentTrafficStats> statistics;
        RoadRenderBounds bounds;
        RoadActivityConfig config;
        std::uint64_t epoch, tick, cache_generation;
        Clock::time_point requested;
    };
    struct Output {
        RoadActivityResult result;
        std::uint64_t epoch;
        RoadRenderBounds bounds;
        Clock::time_point requested;
        double worker_ms;
        TransformSnapshot next_transforms;
    };
    std::uint64_t epoch = 1, source_stamp = 0, terrain_hash = 0;
    bool needs_request = true;
    std::shared_ptr<const Scene> scene;
    RoadRenderBounds bounds{};
    RoadActivityConfig config{};
    std::unique_ptr<Input> queued;
    std::future<Output> running;
    RoadActivityCache cache; // accessed only by this serial worker
    std::uint64_t cache_generation = 1U, worker_cache_generation = 0U;
    AsyncRoadActivityMetrics metrics;
    std::optional<Clock::time_point> published_requested;
    std::uint64_t published_topology_hash = 0U, published_actor_identity_signature = 0U;
    std::size_t published_vertex_count = 0U;
    TransformSnapshot published_actor_transforms;
    // Destruction joins before cache/futures/snapshots are destroyed.
    jobs::JobSystem worker{1};
};

AsyncRoadActivity::AsyncRoadActivity() : state_(std::make_unique<State>()) {}
AsyncRoadActivity::~AsyncRoadActivity() { shutdown(); }
void AsyncRoadActivity::shutdown() noexcept { state_.reset(); }
const AsyncRoadActivityMetrics& AsyncRoadActivity::metrics() const noexcept { return state_->metrics; }
bool AsyncRoadActivity::needs_request() const noexcept { return state_->needs_request; }

void AsyncRoadActivity::invalidate() {
    auto& state = *state_;
    ++state.epoch;
    ++state.cache_generation;
    state.queued.reset();
    state.scene.reset();
    state.source_stamp = 0;
    // The next prepared world may restart its authoritative tick at zero.
    state.metrics.published_tick = 0;
    state.published_requested.reset();
    state.published_topology_hash = state.published_actor_identity_signature = 0U;
    state.published_vertex_count = 0U;
    state.published_actor_transforms.reset();
    state.needs_request = true;
    state.metrics.queued = 0;
}

bool AsyncRoadActivity::prepare(const transport::RoadNetworkSource& source,
    const terrain::TerrainHeightfield& terrain, RoadRenderBounds bounds, RoadActivityConfig config) {
    auto& state = *state_;
    const auto started = Clock::now();
    const auto terrain_hash = terrain.render_content_hash();
    const bool scene_changed = !state.scene || state.source_stamp != source.committed_change_stamp() ||
        state.terrain_hash != terrain_hash;
    const bool invalidated = scene_changed || !same_actor_config(state.config, config);
    const bool changed = invalidated || !same_bounds(state.bounds, bounds) || state.config != config;
    if (changed) {
        state.needs_request = true;
        if (invalidated) {
            ++state.epoch;
            state.queued.reset();
            state.metrics.queued = 0;
            if(!config.persistent_local_traffic || !state.config.persistent_local_traffic) {
                state.published_requested.reset();
                state.published_topology_hash = state.published_actor_identity_signature = 0U;
                state.published_vertex_count = 0U;
                state.published_actor_transforms.reset();
            }
            if(config.persistent_local_traffic!=state.config.persistent_local_traffic)
                ++state.cache_generation;
        }
        if (scene_changed) {
            auto scene = std::make_shared<State::Scene>(source, terrain);
            state.scene = std::move(scene);
            state.source_stamp = source.committed_change_stamp();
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
        state.scene, std::move(statistics), state.bounds, state.config, state.epoch, tick,
        state.cache_generation,Clock::now()});
    state.metrics.queued = 1;
    state.needs_request = false;
    launch();
}

void AsyncRoadActivity::launch() {
    auto& state = *state_;
    if (state.running.valid() || !state.queued) return;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [&state, input = std::move(state.queued), previous_transforms = state.published_actor_transforms] {
            const auto started = Clock::now();
            RoadActivityResult result;
            if(state.worker_cache_generation!=input->cache_generation) {
                state.cache.reset();state.worker_cache_generation=input->cache_generation;
            }
            result.tick = input->tick;
            result.mesh = build_representative_road_activity(input->scene->roads,
                input->statistics, static_cast<double>(input->tick) * 0.05,
                input->scene->terrain.get(), &input->bounds, input->config, &result.activity,
                &state.cache, input->config.compact_instances ? &result.instances : nullptr,
                &result.instances.diagnostic_context);
            result.instances.diagnostic_context.tick=input->tick;
            result.instances.diagnostic_context.tick_known=true;
            result.topology_hash = road_activity_topology_hash(result.mesh);
            result.actor_identity_signature = result.activity.actor_identity_signature;
            for (auto& group : result.instances.groups) {
                group.packed_instances.resize(group.instances.size());
                for (std::size_t i = 0; i < group.instances.size(); ++i) {
                    const auto& src = group.instances[i];
                    auto& dst = group.packed_instances[i];
                    std::copy(src.position.begin(), src.position.end(), dst.position);
                    dst.yaw_basis = pack_road_actor_yaw(src.yaw);
                    std::copy(src.position.begin(), src.position.end(), dst.previous_position);
                    dst.previous_yaw_basis = dst.yaw_basis;
                    std::copy(src.tint.begin(), src.tint.end(), dst.tint);
                    dst.stable_id[0] = static_cast<std::uint32_t>(src.stable_id);
                    dst.stable_id[1] = static_cast<std::uint32_t>(src.stable_id >> 32U);
                    dst.template_key = group.template_key;
                    const auto cur_phase = static_cast<std::uint16_t>(src.gait_phases >> 16U);
                    const auto cur_sin = pack_road_actor_gait_sine(cur_phase);
                    dst.gait_sines = cur_sin | (cur_sin << 16U);
                }
            }
            // Carry each actor's previous pose forward for interpolation. This only reads
            // the last published snapshot (captured at launch, which follows the previous
            // poll), so it can run here instead of on the render thread.
            auto next_transforms = std::make_shared<std::vector<State::PublishedEntry>>();
            next_transforms->reserve(result.instances.actor_count);
            for (auto& group : result.instances.groups) {
                const bool has_packed = group.packed_instances.size() == group.instances.size();
                for (std::size_t i = 0; i < group.instances.size(); ++i) {
                    auto& actor = group.instances[i];
                    const auto current_gait_phase = static_cast<std::uint16_t>(actor.gait_phases >> 16U);
                    const std::uint32_t yaw_basis = has_packed ?
                        group.packed_instances[i].yaw_basis : pack_road_actor_yaw(actor.yaw);
                    const std::uint32_t current_gait_sin = has_packed ?
                        (group.packed_instances[i].gait_sines >> 16U) :
                        pack_road_actor_gait_sine(current_gait_phase);
                    const State::PublishedEntry* previous = nullptr;
                    if (previous_transforms) {
                        const auto found = std::lower_bound(previous_transforms->begin(), previous_transforms->end(),
                            actor.stable_id, [](const State::PublishedEntry& entry, std::uint64_t id) { return entry.id < id; });
                        if (found != previous_transforms->end() && found->id == actor.stable_id) previous = &*found;
                    }
                    if (previous != nullptr) {
                        actor.previous_position = previous->transform.position;
                        actor.previous_yaw = previous->transform.yaw;
                        actor.gait_phases = static_cast<std::uint32_t>(previous->transform.gait_phase) |
                            (static_cast<std::uint32_t>(current_gait_phase) << 16U);
                        if (has_packed) {
                            auto& packed = group.packed_instances[i];
                            std::copy(previous->transform.position.begin(), previous->transform.position.end(),
                                packed.previous_position);
                            packed.previous_yaw_basis = previous->transform.yaw_basis;
                            packed.gait_sines = (current_gait_sin == 0U && previous->transform.gait_sin == 0U) ? 0U :
                                (previous->transform.gait_sin | (current_gait_sin << 16U));
                        }
                    } else {
                        actor.previous_position = actor.position;
                        actor.previous_yaw = actor.yaw;
                        actor.gait_phases = static_cast<std::uint32_t>(current_gait_phase) |
                            (static_cast<std::uint32_t>(current_gait_phase) << 16U);
                    }
                    next_transforms->push_back({actor.stable_id,
                        State::PublishedTransform{actor.position, actor.yaw,
                            current_gait_phase, yaw_basis, current_gait_sin}});
                }
            }
            std::stable_sort(next_transforms->begin(), next_transforms->end(),
                [](const State::PublishedEntry& a, const State::PublishedEntry& b) { return a.id < b.id; });
            // Match unordered_map::emplace: the first entry for an id wins.
            next_transforms->erase(std::unique(next_transforms->begin(), next_transforms->end(),
                [](const State::PublishedEntry& a, const State::PublishedEntry& b) { return a.id == b.id; }),
                next_transforms->end());
            return State::Output{std::move(result), input->epoch, input->bounds, input->requested,
                milliseconds(Clock::now() - started), std::move(next_transforms)};
        });
    state.running = task->get_future();
    state.worker.submit_named("road activity presentation", [task] { (*task)(); });
    ++state.metrics.submitted;
    state.metrics.running = 1;
    state.metrics.queued = 0;
}

std::optional<RoadActivityResult> AsyncRoadActivity::poll() {
    auto& state = *state_;
    // Poll-only clients can drain pending work. The application normally
    // refreshes it with request() after the previous frame's completion.
    if (!state.running.valid()) launch();
    if (!state.running.valid() ||
        state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return {};
    auto output = state.running.get(); // Ready only. Propagate errors, never silently freeze.
    state.metrics.running = 0;
    state.metrics.worker_ms += output.worker_ms;
    state.metrics.candidate_ms += output.result.activity.candidate_ms;
    state.metrics.separation_ms += output.result.activity.separation_ms;
    state.metrics.geometry_ms += output.result.activity.geometry_ms;
    state.metrics.route_builds += output.result.activity.route_builds;
    state.metrics.route_cache_hits += output.result.activity.route_cache_hits;
    state.metrics.centerline_builds += output.result.activity.centerline_builds;
    state.metrics.centerline_cache_hits += output.result.activity.centerline_cache_hits;
    const auto age_ms = milliseconds(Clock::now() - output.requested);
    // Startup, window stalls and a long frame must not publish an ancient pose.
    // Retry even when paused; no new simulation tick is required to recover.
    const bool same_epoch = output.epoch == state.epoch && state.scene != nullptr;
    // A result can finish after a newer pose has already been published (for
    // example after a pause/seek or a view invalidation).  Never let that old
    // timestamp rewind the displayed actors.  Equal ticks remain valid so a
    // paused scene can recover from an expired build.
    const bool timestamp_current = output.result.tick >= state.metrics.published_tick;
    const bool view_current = overlaps(output.bounds, state.bounds);
    // A busy worker can consistently exceed the freshness budget. Dropping
    // every advancing pose in that case freezes the display indefinitely even
    // though simulation and the serial actor cache keep advancing. A newer
    // pose of this same world/view is always progress over the displayed one.
    const bool advances_display = !state.published_requested ||
        output.result.tick > state.metrics.published_tick;
    const bool valid = same_epoch && timestamp_current && view_current &&
        (age_ms <= 250.0 || advances_display);
    if (same_epoch && age_ms > 250.0) {
        ++state.metrics.expired;
        state.needs_request = !state.queued;
    }
    if (valid) {
        state.published_actor_transforms = std::move(output.next_transforms);
        if (state.published_requested && output.result.tick > state.metrics.published_tick) {
            output.result.interpolation_seconds = std::clamp(
                std::chrono::duration<double>(output.requested - *state.published_requested).count(),
                1.0 / 240.0, 0.25);
        }
        state.published_requested = output.requested;
        if (state.published_vertex_count != 0U && !output.result.mesh.vertices.empty()) {
            ++state.metrics.interpolation_candidates;
            if (state.published_vertex_count == output.result.mesh.vertices.size() &&
                state.published_topology_hash == output.result.topology_hash &&
                state.published_actor_identity_signature == output.result.actor_identity_signature)
                ++state.metrics.interpolation_eligible;
        }
        state.published_vertex_count = output.result.mesh.vertices.size();
        state.published_topology_hash = output.result.topology_hash;
        state.published_actor_identity_signature = output.result.actor_identity_signature;
        ++state.metrics.completed;
        state.metrics.published_tick = output.result.tick;
        state.metrics.last_vehicles = output.result.activity.vehicle_count;
        state.metrics.last_pedestrians = output.result.activity.pedestrian_count;
        state.metrics.last_vertices = output.result.mesh.vertices.size();
        if (state.metrics.last_vehicles || state.metrics.last_pedestrians)
            ++state.metrics.actor_completed;
        state.metrics.max_published_vehicles = std::max(state.metrics.max_published_vehicles,
            state.metrics.last_vehicles);
        state.metrics.max_published_pedestrians = std::max(state.metrics.max_published_pedestrians,
            state.metrics.last_pedestrians);
        if (output.result.mesh.vertices.empty()) ++state.metrics.empty_completed;
        else ++state.metrics.nonempty_completed;
        state.metrics.max_publication_age_ms = std::max(state.metrics.max_publication_age_ms,
            age_ms);
    } else {
        ++state.metrics.discarded;
        if (!same_epoch) ++state.metrics.scene_discarded;
        else if (!view_current) ++state.metrics.view_discarded;
        else if (!timestamp_current) ++state.metrics.timestamp_discarded;
        state.needs_request = !state.queued;
    }
    // Give the caller a chance to supply this frame's tick and traffic before
    // launching the successor. Launching here used the previous queued tick,
    // consuming up to 50 ms of its 250 ms freshness window before work began.
    // request() launches immediately; a poll-only caller launches next poll.
    if (state.queued) state.needs_request = true;
    if (valid) return std::move(output.result);
    return {};
}

} // namespace metroplex::graphics
