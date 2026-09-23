#include "engine/graphics/async_terrain_vegetation.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/hachiyo_region.h"
#include <chrono>
#include <future>
#include <iterator>
#include <set>

namespace metroplex::graphics {
namespace {
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}
void exclude_authored_landscape(std::vector<TerrainVegetationTile>& tiles,
    const terrain::TerrainHeightfield& terrain, const TerrainVegetationView& view) {
    if (!view.excluded_bounds) return;
    const auto& bounds = *view.excluded_bounds;
    const bool handoff = view.hachiyo_hillside_handoff &&
        terrain::terrain_generator_is_hachiyo(terrain.config().generator_version);
    for (auto& tile : tiles) std::erase_if(tile.instances, [&](const auto& instance) {
        const double x = instance.position[0], z = instance.position[2];
        if (!(x >= bounds.minimum_x && x < bounds.maximum_x &&
              z >= bounds.minimum_y && z < bounds.maximum_y)) return false;
        const auto cover = static_cast<terrain::TerrainLandCover>(instance.land_cover & 0xffU);
        const bool woodland = cover == terrain::TerrainLandCover::Forest ||
            cover == terrain::TerrainLandCover::SparseForest ||
            cover == terrain::TerrainLandCover::RiparianForest;
        // Original geography owns this decision, never camera LOD, page
        // residency or an edited height that could turn a city lot into forest.
        return !(handoff && woodland && (terrain.config().generator_version == terrain::terrain_generator_alpine_hachiyo_version ?
            terrain::hachiyo_alpine_height(x,z) : terrain.config().generator_version == terrain::terrain_generator_landform_hachiyo_version ?
            terrain::hachiyo_landform_height(x, z) : terrain::hachiyo_height(x, z)) > 1.0);
    });
    std::erase_if(tiles, [](const auto& tile) { return tile.instances.empty(); });
}
bool same_exclusion(const TerrainVegetationView& a, const TerrainVegetationView& b) {
    if (a.hachiyo_hillside_handoff != b.hachiyo_hillside_handoff ||
        a.excluded_bounds.has_value() != b.excluded_bounds.has_value()) return false;
    if (!a.excluded_bounds) return true;
    return a.excluded_bounds->minimum_x == b.excluded_bounds->minimum_x &&
        a.excluded_bounds->minimum_y == b.excluded_bounds->minimum_y &&
        a.excluded_bounds->maximum_x == b.excluded_bounds->maximum_x &&
        a.excluded_bounds->maximum_y == b.excluded_bounds->maximum_y;
}
}

TerrainVegetationResult build_terrain_vegetation_view(TerrainVegetationCanonicalCache& cache,
    const terrain::TerrainHeightfield& terrain, const transport::RoadNetworkSource& roads,
    const TerrainVegetationView& view) {
    TerrainVegetationResult result;
    result.view = view;
    const auto generated_before = cache.generated_tiles();
    const auto append = [&](TerrainVegetationLod lod, std::size_t tiles,
        std::size_t instances, double minimum, double maximum) {
        TerrainVegetationTileRequest request;
        request.bounds = view.bounds;
        request.priority_center = view.center;
        request.has_priority_center = true;
        request.tile_size = 512.0;
        request.maximum_resident_tiles = tiles;
        request.maximum_instances = instances;
        request.base_instances_per_tile = 4096U;
        request.lod = lod;
        request.minimum_distance = minimum;
        request.maximum_distance = maximum;
        TerrainVegetationMetrics metrics{};
        auto layer = cache.select_lod(terrain, roads, terrain.config().seed, request, &metrics);
        result.population.trees += metrics.trees;
        result.population.biome_rejected += metrics.biome_rejected;
        result.population.slope_rejected += metrics.slope_rejected;
        result.population.road_rejected += metrics.road_rejected;
        result.population.budget_rejected += metrics.budget_rejected;
        result.population.resident_tiles_omitted += metrics.resident_tiles_omitted;
        result.tiles.insert(result.tiles.end(), std::make_move_iterator(layer.begin()),
            std::make_move_iterator(layer.end()));
    };
    for(std::size_t lod=0U;lod<terrain_vegetation_lod_rings.size();++lod) {
        const auto& ring=terrain_vegetation_lod_rings[lod];
        append(static_cast<TerrainVegetationLod>(lod),ring.maximum_tiles,
            ring.maximum_instances,ring.resident_minimum,ring.resident_maximum);
    }
    exclude_authored_landscape(result.tiles, terrain, view);
    for (const auto& tile : result.tiles) result.instances += tile.instances.size();
    result.generated_tiles = cache.generated_tiles() - generated_before;
    return result;
}

TerrainVegetationResult build_terrain_vegetation_bootstrap(
    TerrainVegetationCanonicalCache& cache,const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,const TerrainVegetationView& view) {
    TerrainVegetationResult result;
    result.view=view;
    result.publication=TerrainVegetationResult::Publication::NearDelta;
    const auto generated_before=cache.generated_tiles();
    TerrainVegetationTileRequest request;
    request.bounds=view.bounds;request.priority_center=view.center;request.has_priority_center=true;
    request.tile_size=512.0;request.maximum_resident_tiles=9U;
    request.maximum_instances=std::numeric_limits<std::size_t>::max();
    request.base_instances_per_tile=4096U;
    request.lod=TerrainVegetationLod::Near;request.minimum_distance=0.0;
    request.maximum_distance=900.0;
    result.tiles=cache.select_lod(terrain,roads,terrain.config().seed,request,&result.population);
    exclude_authored_landscape(result.tiles, terrain, view);
    for(const auto& tile:result.tiles) result.instances+=tile.instances.size();
    result.generated_tiles=cache.generated_tiles()-generated_before;
    return result;
}

void apply_terrain_vegetation_publication(
    std::vector<TerrainVegetationTile>& resident,TerrainVegetationResult&& publication) {
    if(publication.publication==TerrainVegetationResult::Publication::Replace) {
        resident=std::move(publication.tiles);
        return;
    }
    const auto same_near_tile=[](const TerrainVegetationTile& left,
        const TerrainVegetationTile& right) {
        return left.id==right.id&&!left.instances.empty()&&!right.instances.empty()&&
            ((left.instances.front().land_cover>>8U)&3U)==0U&&
            ((right.instances.front().land_cover>>8U)&3U)==0U;
    };
    for(auto& tile:publication.tiles) {
        const auto found=std::find_if(resident.begin(),resident.end(),
            [&](const auto& current) { return same_near_tile(current,tile); });
        if(found==resident.end()) resident.push_back(std::move(tile));
        else *found=std::move(tile);
    }
}

void TerrainVegetationPublicationCache::clear() noexcept {
    entries_.clear();flattened_.clear();
}

void TerrainVegetationPublicationCache::apply(TerrainVegetationResult&& publication) {
    const std::array<std::int32_t,2U> region{
        static_cast<std::int32_t>(std::floor(publication.view.center.x/512.0)),
        static_cast<std::int32_t>(std::floor(publication.view.center.y/512.0))};
    auto found=std::find_if(entries_.begin(),entries_.end(),
        [&](const Entry& entry) { return entry.region==region; });
    if(found==entries_.end()) {
        if(entries_.size()==2U) entries_.erase(entries_.begin());
        entries_.push_back(Entry{region,{}});
        found=std::prev(entries_.end());
    } else if(std::next(found)!=entries_.end()) {
        Entry touched=std::move(*found);
        entries_.erase(found);entries_.push_back(std::move(touched));
        found=std::prev(entries_.end());
    }
    apply_terrain_vegetation_publication(found->tiles,std::move(publication));
    rebuild();
}

void TerrainVegetationPublicationCache::rebuild() {
    flattened_.clear();
    const auto lod_of=[](const TerrainVegetationTile& tile) {
        return tile.instances.empty()?3U:((tile.instances.front().land_cover>>8U)&3U);
    };
    std::set<std::array<std::int32_t,3U>> seen;
    std::size_t tile_count=0U;
    for(const auto& entry:entries_) tile_count+=entry.tiles.size();
    flattened_.reserve(tile_count);
    // Newest wins in overlap. Index tile identities instead of rescanning the
    // growing union for every Far tile (quadratic in the residency radius).
    for(auto entry=entries_.rbegin();entry!=entries_.rend();++entry)
        for(const auto& tile:entry->tiles) {
            if(tile.instances.empty()) continue;
            const auto lod=lod_of(tile);
            if(seen.insert({tile.id.x,tile.id.z,static_cast<std::int32_t>(lod)}).second)
                flattened_.push_back(tile);
        }
}

struct AsyncTerrainVegetation::State {
    struct Scene {
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::shared_ptr<const transport::RoadNetworkSource> roads;
    };
    struct Input {
        enum class Kind : std::uint8_t { Bootstrap, Full };
        std::shared_ptr<const Scene> scene;
        TerrainVegetationView view;
        std::uint64_t epoch;
        std::uint64_t serial;
        Kind kind=Kind::Full;
    };
    struct Output {
        TerrainVegetationResult result;
        std::uint64_t epoch;
        std::uint64_t serial;
        Input::Kind kind;
        double worker_ms;
    };
    std::uint64_t epoch = 0, terrain_revision = 0, road_revision = 0;
    std::uint64_t residency_revision = 0;
    std::uint64_t next_serial=1U;
    std::shared_ptr<const Scene> scene;
    std::unique_ptr<Input> queued;
    std::unique_ptr<Input> latest;
    std::optional<std::array<std::int32_t,2U>> bootstrap_region;
    unsigned bootstrap_streak=0U;
    bool full_due=false;
    std::future<Output> running;
    TerrainVegetationCanonicalCache cache; // only the serial worker touches it
    TerrainVegetationPublicationCache publications; // also worker-only
    std::shared_ptr<const PreparedVegetationScene> prepared_scene;
    std::uint64_t prepared_epoch=std::numeric_limits<std::uint64_t>::max();
    AsyncTerrainVegetationMetrics metrics;
    // Last member: joins before any captured state is destroyed.
    jobs::JobSystem worker{1};
};

AsyncTerrainVegetation::AsyncTerrainVegetation() : state_(std::make_unique<State>()) {}
AsyncTerrainVegetation::~AsyncTerrainVegetation() = default;
const AsyncTerrainVegetationMetrics& AsyncTerrainVegetation::metrics() const noexcept { return state_->metrics; }

bool AsyncTerrainVegetation::request(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, std::uint64_t road_revision, TerrainVegetationView view) {
    auto& state = *state_;
    const auto revision = terrain.render_content_hash();
    const bool changed = !state.scene || revision != state.terrain_revision || road_revision != state.road_revision ||
        (state.latest && !same_exclusion(state.latest->view, view));
    if(changed) {
        state.bootstrap_region.reset();
        state.bootstrap_streak=0U;
        state.full_due=false;
    }
    if (changed || terrain.render_revision() != state.residency_revision) {
        const auto started = Clock::now();
        auto scene = std::make_shared<State::Scene>();
        scene->terrain = terrain.render_world_snapshot();
        scene->roads = changed ? std::make_shared<const transport::RoadNetworkSource>(roads) : state.scene->roads;
        state.scene = std::move(scene);
        state.terrain_revision = revision;
        state.road_revision = road_revision;
        state.residency_revision = terrain.render_revision();
        // A streamed page refresh changes the worker's owned sample storage,
        // not the canonical world or cached tree identity.
        if (changed) ++state.epoch;
        ++state.metrics.scene_snapshots;
        const auto elapsed = milliseconds(Clock::now() - started);
        state.metrics.snapshot_ms += elapsed;
        state.metrics.maximum_snapshot_ms = std::max(state.metrics.maximum_snapshot_ms, elapsed);
    }
    auto latest=std::make_unique<State::Input>(State::Input{state.scene,std::move(view),state.epoch,
        state.next_serial++,State::Input::Kind::Full});
    const std::array<std::int32_t,2U> region{
        static_cast<std::int32_t>(std::floor(latest->view.center.x/512.0)),
        static_cast<std::int32_t>(std::floor(latest->view.center.y/512.0))};
    const bool needs_bootstrap=changed||!state.bootstrap_region||*state.bootstrap_region!=region;
    state.latest=std::make_unique<State::Input>(*latest);
    if(needs_bootstrap) {
        state.bootstrap_region=region;
        latest->kind=State::Input::Kind::Bootstrap;
        if(state.queued) ++state.metrics.coalesced;
        state.queued=std::move(latest);
    } else if(!state.running.valid()&&!state.queued) {
        state.queued=std::move(latest);
    }
    state.metrics.queued=state.queued?1U:0U;
    launch();
    return changed;
}

void AsyncTerrainVegetation::launch() {
    auto& state = *state_;
    if (state.running.valid() || !state.queued) return;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [&state, pending_input = std::move(state.queued)]() mutable {
            // packaged_task retains its callable in the future's shared state.
            // Empty that capture before working so the last input/snapshot
            // reference is released here, not by the main thread's future.get().
            // Local destruction also precedes publication of ready/exception.
            auto input=std::move(pending_input);
            const auto started = Clock::now();
            const auto& terrain = *input->scene->terrain;
            state.cache.invalidate(terrain.config().seed, input->epoch, 0U);
            if(state.prepared_epoch!=input->epoch) {
                state.publications.clear();
                state.prepared_scene.reset();
                state.prepared_epoch=input->epoch;
            }
            auto result=input->kind==State::Input::Kind::Bootstrap?
                build_terrain_vegetation_bootstrap(state.cache,terrain,*input->scene->roads,input->view):
                build_terrain_vegetation_view(state.cache,terrain,*input->scene->roads,input->view);
            // Transfer only the small scene handle through the future. Raw
            // population merging, ready-ID lookup and chunk bounds all happen
            // on this serial worker, never on the frame's publication path.
            TerrainVegetationResult publication;
            publication.view=result.view;publication.publication=result.publication;
            publication.tiles=std::move(result.tiles);
            state.publications.apply(std::move(publication));
            state.prepared_scene=prepare_vegetation_render_scene(
                state.publications.tiles(),state.prepared_scene);
            result.render_scene=state.prepared_scene;
            result.instances=state.prepared_scene->instance_count;
            return State::Output{std::move(result),input->epoch,input->serial,input->kind,
                milliseconds(Clock::now()-started)};
        });
    state.running = task->get_future();
    state.worker.submit_named("terrain vegetation population", [task] { (*task)(); });
    ++state.metrics.submitted;
    state.metrics.running = 1;
    state.metrics.queued = 0;
}

std::optional<TerrainVegetationResult> AsyncTerrainVegetation::poll() {
    auto& state = *state_;
    if (!state.running.valid() || state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    auto output = state.running.get(); // Ready only; surface worker failures.
    state.metrics.running = 0;
    state.metrics.worker_ms += output.worker_ms;
    state.metrics.maximum_worker_ms = std::max(state.metrics.maximum_worker_ms, output.worker_ms);
    state.metrics.generated_tiles += output.result.generated_tiles;
    const bool valid = state.scene && output.epoch == state.epoch;
    if (valid) {
        ++state.metrics.completed;
        state.metrics.last_instances = output.result.instances;
    } else ++state.metrics.discarded;
    if(valid&&output.kind==State::Input::Kind::Bootstrap) {
        state.full_due=true;++state.bootstrap_streak;
    } else if(valid) {
        state.full_due=false;state.bootstrap_streak=0U;
    }
    if(state.full_due&&(!state.queued||state.bootstrap_streak>=2U)&&state.latest) {
        if(state.queued&&state.queued->kind==State::Input::Kind::Bootstrap&&state.bootstrap_streak<2U) {
            // Preserve the latest fast-move bootstrap before the full refresh.
        } else {
            if(state.queued&&state.queued->kind==State::Input::Kind::Bootstrap)
                state.bootstrap_region.reset();
            state.queued=std::make_unique<State::Input>(*state.latest);
            state.queued->kind=State::Input::Kind::Full;
            state.metrics.queued=1U;
        }
    } else if(!state.queued&&state.latest&&state.latest->serial>output.serial) {
        state.queued=std::make_unique<State::Input>(*state.latest);
        state.queued->kind=State::Input::Kind::Full;
        state.metrics.queued=1U;
    }
    launch();
    if (valid) return std::move(output.result);
    return {};
}

void AsyncTerrainVegetation::invalidate() {
    auto& state = *state_;
    ++state.epoch;
    state.scene.reset();
    state.queued.reset();
    state.latest.reset();
    state.bootstrap_region.reset();
    state.bootstrap_streak=0U;state.full_due=false;
    state.metrics.queued = 0;
}

} // namespace metroplex::graphics
