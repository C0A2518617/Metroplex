#include <cmath>
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <unordered_set>

namespace metroplex::graphics {
namespace {
std::uint64_t combine(std::uint64_t a, std::uint64_t b) {
    return (a ^ b) * 1099511628211ULL;
}
void accumulate(GrowableBuildingMeshMetrics& a, const GrowableBuildingMeshMetrics& b) {
#define ADD(field) a.field += b.field
    ADD(authored_buildings); ADD(body_vertices); ADD(compact_buildings); ADD(construction_proxies);
    ADD(missing_revisions); ADD(skipped_limits); ADD(skipped_steep_terrain); ADD(dressed_props);
    ADD(solar_panel_props); ADD(roof_fence_props); ADD(emergency_stair_props);
    ADD(facade_cornice_props); ADD(roof_coping_props); ADD(industrial_loading_yard_props);
    ADD(industrial_tank_props); ADD(industrial_stack_props); ADD(industrial_exhaust_props);
    ADD(industrial_activity_light_props); ADD(residential_balcony_props); ADD(commercial_sign_props);
    ADD(localized_sign_props); ADD(office_mullion_props); ADD(industrial_pipe_bridge_props);
#undef ADD
    a.rendered_building_ids.insert(a.rendered_building_ids.end(),
        b.rendered_building_ids.begin(), b.rendered_building_ids.end());
}
}
struct AsyncBuildingBase::State {
    struct Snapshot {
        building::ParcelBuildingSystem buildings{0U};
        assets::GrowableBuildingCatalog catalog;
        std::filesystem::path root;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::uint64_t tick = 0, epoch = 0, sequence = 0, reset_generation = 0;
        GrowableMeshLayer layer = GrowableMeshLayer::CompactBase;
        GrowableDetailFocus body_focus{};
    };
    struct Output { BuildingBaseResult result; std::uint64_t sequence = 0; };
    std::atomic<std::uint64_t> sequence{0};
    std::uint64_t reset_generation = 0;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot;
    std::shared_ptr<const Snapshot> pending;
    std::shared_ptr<const BuildingBaseScene> published;
    std::future<Output> running;
    // Only the worker accesses these. Completed tiles survive cancellation,
    // allowing a new request to continue without rebuilding unchanged tiles.
    std::unordered_map<std::uint64_t, std::shared_ptr<const BuildingBaseTile>> cache;
    std::uint64_t cache_epoch = 0, cache_reset_generation = 0;
    bool cache_valid = false;
    std::filesystem::path cache_root;
    GrowableRevisionCache grounding;
    jobs::JobSystem worker{1}; // joins before cache, snapshots and future die

    void start() {
        if (running.valid() || !pending) return;
        auto input = std::move(pending);
        auto task = std::make_shared<std::packaged_task<Output()>>([this, queued=std::move(input)]() mutable {
            auto input = std::move(queued); // destroy the model on the worker, before promise readiness
            Output output; output.sequence = input->sequence;
            const auto started = std::chrono::steady_clock::now();
            try {
                if (!cache_valid || cache_epoch != input->epoch || cache_root != input->root ||
                    cache_reset_generation != input->reset_generation) {
                    cache.clear(); cache_epoch = input->epoch; cache_root = input->root; cache_valid = true;
                    cache_reset_generation = input->reset_generation;
                }
                const auto revisions = growable_building_tile_revisions(input->buildings,
                    input->terrain.get(), input->tick, &grounding);
                std::unordered_set<std::uint64_t> active;
                active.reserve(revisions.size());
                for (const auto& item : revisions) active.insert(BuildingDetailTile{item.x,item.z}.key());
                // Cancelled requests cannot accumulate historical tiles.
                std::erase_if(cache, [&](const auto& item) { return !active.contains(item.first); });
                auto scene = std::make_shared<BuildingBaseScene>();
                scene->epoch = input->epoch;
                // The legacy body hash samples parcel grounding, whereas mesh
                // grounding can use the smaller fitted asset footprint. A
                // terrain edit between those probes must still invalidate it.
                const auto identity = combine(combine(input->epoch, input->reset_generation),
                    combine(input->terrain->render_content_hash(),static_cast<unsigned>(input->layer)));
                scene->revision = combine(1469598103934665603ULL, identity);
                scene->static_revision = combine(growable_building_body_revision(input->buildings,
                    input->terrain.get(), 0U, &grounding), identity);
                scene->tiles.reserve(revisions.size());
                for (const auto& item : revisions) {
                    if (sequence.load() != input->sequence) return output;
                    const BuildingDetailTile coordinate{item.x,item.z};
                    auto tile_layer=input->layer;
                    if (input->body_focus.enabled && tile_layer==GrowableMeshLayer::CompactBase) {
                        const double dx=(coordinate.x+.5)*128.-input->body_focus.x;
                        const double dz=(coordinate.z+.5)*128.-input->body_focus.z;
                        // Include the tile diagonal so foreground bodies never
                        // lose their authored base at a residency boundary.
                        if (std::hypot(dx,dz)>input->body_focus.radius+91.)
                            tile_layer=GrowableMeshLayer::FarBase;
                    }
                    const auto revision = combine(combine(item.revision, identity),static_cast<unsigned>(tile_layer));
                    const auto found = cache.find(coordinate.key());
                    std::shared_ptr<const BuildingBaseTile> tile;
                    if (found != cache.end() && found->second->revision == revision) {
                        tile = found->second;
                        ++scene->reused_tiles;
                    } else {
                        auto replacement = std::make_shared<BuildingBaseTile>();
                        replacement->tile = coordinate; replacement->revision = revision;
                        const auto region = coordinate.bounds();
                        if (!build_growable_building_mesh(input->buildings, input->catalog, input->root,
                            input->terrain.get(), input->tick, replacement->mesh, &replacement->metrics,
                            &output.result.error, {true,0,0,260}, tile_layer, &region)) {
                            if (output.result.error.empty()) output.result.error = "building base tile build failed";
                            return output;
                        }
                        if (replacement->metrics.skipped_limits != 0U)
                            throw std::runtime_error("building base tile exceeds geometry addressability limits");
                        replacement->bounds = mesh_vertex_bounds(replacement->mesh.vertices);
                        replacement->bounds.count = static_cast<std::uint32_t>(replacement->mesh.indices.size());
                        bool has_smoke = false;
                        replacement->surface_tags = authored_surface_tags(replacement->mesh,
                            industrial_smoke_marker, &has_smoke);
                        if (has_smoke) replacement->smoke_ranges = industrial_smoke_ranges(
                            replacement->mesh.vertices, replacement->mesh.indices);
                        tile = std::move(replacement);
                        cache[coordinate.key()] = tile;
                        ++scene->rebuilt_tiles;
                    }
                    scene->revision = combine(combine(scene->revision, coordinate.key()), revision);
                    accumulate(scene->metrics, tile->metrics);
                    scene->tiles.push_back(std::move(tile));
                }
                std::sort(scene->metrics.rendered_building_ids.begin(), scene->metrics.rendered_building_ids.end());
                scene->build_ms = std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count();
                output.result.scene = std::move(scene);
            } catch (const std::exception& exception) {
                output.result.error = exception.what();
            }
            return output;
        });
        running = task->get_future();
        worker.submit_named("building base tiles", [task] { (*task)(); });
    }
};
AsyncBuildingBase::AsyncBuildingBase() : state_(std::make_unique<State>()) {}
AsyncBuildingBase::~AsyncBuildingBase() { ++state_->sequence; }
bool AsyncBuildingBase::busy() const noexcept { return state_->running.valid() || bool(state_->pending); }
void AsyncBuildingBase::invalidate() {
    ++state_->sequence;
    ++state_->reset_generation;
    state_->pending.reset(); state_->published.reset(); state_->terrain_snapshot.reset();
    if (!state_->running.valid()) { state_->cache.clear(); state_->cache_valid = false; }
}
void AsyncBuildingBase::request(const building::ParcelBuildingSystem& buildings,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick, std::uint64_t scene_epoch, GrowableMeshLayer layer, GrowableDetailFocus body_focus) {
    auto& state = *state_;
    if (!state.terrain_snapshot || state.terrain_snapshot->render_content_hash()!=terrain.render_content_hash()) {
        state.terrain_snapshot = terrain.render_world_snapshot();
    }
    auto snapshot = std::make_shared<State::Snapshot>();
    snapshot->buildings = buildings; snapshot->catalog = catalog; snapshot->root = root;
    snapshot->terrain = state.terrain_snapshot; snapshot->tick = tick; snapshot->epoch = scene_epoch;
    snapshot->layer = layer==GrowableMeshLayer::FarBase?layer:GrowableMeshLayer::CompactBase;
    snapshot->body_focus=body_focus;
    snapshot->reset_generation = state.reset_generation;
    snapshot->sequence = ++state.sequence;
    state.pending = std::move(snapshot);
    state.start();
}
std::optional<BuildingBaseResult> AsyncBuildingBase::poll() {
    auto& state = *state_;
    if (!state.running.valid() || state.running.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
    auto output = state.running.get();
    const bool current = output.sequence == state.sequence.load();
    if (!current && !state.pending) { state.cache.clear(); state.cache_valid = false; }
    if (current && output.result.scene) {
        // Only pointer/coordinate metadata moves here; never merge or copy city geometry.
        auto scene = std::const_pointer_cast<BuildingBaseScene>(output.result.scene);
        std::unordered_set<std::uint64_t> active;
        active.reserve(scene->tiles.size());
        for (const auto& tile : scene->tiles) active.insert(tile->tile.key());
        if (state.published) for (const auto& tile : state.published->tiles)
            if (!active.contains(tile->tile.key())) scene->removed_tiles.push_back(tile->tile);
        state.published = output.result.scene;
    }
    state.start();
    if (!current) return {};
    return std::move(output.result);
}
}
