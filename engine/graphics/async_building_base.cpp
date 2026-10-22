#include <cmath>
#include <ctime>
#include "engine/graphics/cpu_phase_timer.h"
#include "engine/graphics/geometry_checksum.h"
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
#include <cstring>
#include <limits>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <compressapi.h>
#pragma comment(lib, "Cabinet.lib")
#endif

namespace metroplex::graphics {
double current_thread_cpu_ms() noexcept {
#if defined(_WIN32)
    FILETIME created{},exited{},kernel{},user{};
    if(!GetThreadTimes(GetCurrentThread(),&created,&exited,&kernel,&user))return 0;
    const auto ticks=[](FILETIME t){return (static_cast<unsigned long long>(t.dwHighDateTime)<<32U)|t.dwLowDateTime;};
    return static_cast<double>(ticks(kernel)+ticks(user))*.0001;
#else
    timespec time{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&time)!=0)return 0;
    return static_cast<double>(time.tv_sec)*1000.+static_cast<double>(time.tv_nsec)*.000001;
#endif
}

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
std::vector<std::byte> BuildingBaseTile::detach_compression_input() {
    if(!compressed_geometry.empty())return {};
    source_geometry_capacity_bytes=cpu_geometry_bytes();
#if defined(_WIN32)
    const auto vb=std::as_bytes(std::span(mesh.vertices));
    const auto ib=std::as_bytes(std::span(mesh.indices));
    const auto sb=std::as_bytes(std::span(mesh.structural_values));
    if(vb.size()+ib.size()+sb.size()<65536U)return {};
    const auto started=std::chrono::steady_clock::now();const auto cpu=current_thread_cpu_ms();
    std::vector<std::byte> raw(vb.size()+ib.size()+sb.size());
    std::memcpy(raw.data(),vb.data(),vb.size());std::memcpy(raw.data()+vb.size(),ib.data(),ib.size());
    if(!sb.empty())std::memcpy(raw.data()+vb.size()+ib.size(),sb.data(),sb.size());
    packed_vertices=mesh.vertices.size();packed_indices=mesh.indices.size();packed_structural=mesh.structural_values.size();
    std::vector<RoadRenderVertex>().swap(mesh.vertices);std::vector<std::uint32_t>().swap(mesh.indices);
    std::vector<std::uint8_t>().swap(mesh.structural_values);
    prepare_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    prepare_cpu_ms=current_thread_cpu_ms()-cpu;
    return raw;
#else
    return {};
#endif
}
bool BuildingBaseTile::compress_detached_geometry(std::vector<std::byte> raw) {
    if(raw.empty())return !compressed_geometry.empty();
    if(packed_vertices>std::numeric_limits<std::size_t>::max()/sizeof(RoadRenderVertex) ||
        packed_indices>std::numeric_limits<std::size_t>::max()/sizeof(std::uint32_t))
        throw std::invalid_argument("Detached geometry size overflow");
    const auto expected_vertices=packed_vertices*sizeof(RoadRenderVertex),expected_indices=packed_indices*sizeof(std::uint32_t);
    if(expected_indices>std::numeric_limits<std::size_t>::max()-expected_vertices ||
        packed_structural>std::numeric_limits<std::size_t>::max()-expected_vertices-expected_indices ||
        raw.size()!=expected_vertices+expected_indices+packed_structural)
        throw std::invalid_argument("Detached geometry size mismatch");
#if defined(_WIN32)
    const auto started=std::chrono::steady_clock::now();const auto cpu=current_thread_cpu_ms();
    struct Charge {
        BuildingBaseTile& tile;std::chrono::steady_clock::time_point start;double cpu;
        ~Charge(){tile.compression_total_ms=tile.prepare_ms+std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            tile.compression_cpu_ms=tile.prepare_cpu_ms+current_thread_cpu_ms()-cpu;}
    } charge{*this,started,cpu};
    const auto restore=[&] {
        mesh.vertices.resize(packed_vertices);mesh.indices.resize(packed_indices);mesh.structural_values.resize(packed_structural);
        const auto vb=packed_vertices*sizeof(RoadRenderVertex),ib=packed_indices*sizeof(std::uint32_t);
        std::memcpy(mesh.vertices.data(),raw.data(),vb);std::memcpy(mesh.indices.data(),raw.data()+vb,ib);
        if(packed_structural)std::memcpy(mesh.structural_values.data(),raw.data()+vb+ib,packed_structural);
        return false;
    };
    COMPRESSOR_HANDLE handle=nullptr;
    if(!CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle))return restore();
    struct Close {COMPRESSOR_HANDLE h;~Close(){CloseCompressor(h);}} close{handle};
    const auto probe_started=std::chrono::steady_clock::now();SIZE_T required=0;
    if(Compress(handle,raw.data(),raw.size(),nullptr,0,&required) ||
        GetLastError()!=ERROR_INSUFFICIENT_BUFFER || required==0)return restore();
    compression_probe_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-probe_started).count();
    std::vector<std::byte> packed(required);SIZE_T written=0;
    const auto encode_started=std::chrono::steady_clock::now();
    if(!Compress(handle,raw.data(),raw.size(),packed.data(),packed.size(),&written)||written>=raw.size())return restore();
    compression_encode_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-encode_started).count();
    packed.resize(written);packed.shrink_to_fit();
    const auto hash_started=std::chrono::steady_clock::now();geometry_checksum=graphics::geometry_checksum(raw);
    compression_hash_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-hash_started).count();
    compressed_geometry=std::move(packed);return true;
#else
    return false;
#endif
}
bool BuildingBaseTile::compress_geometry() {
    if(!compressed_geometry.empty())return true;
    return compress_detached_geometry(detach_compression_input());
}
RoadRenderMesh BuildingBaseTile::decoded_geometry() const {
    if(compressed_geometry.empty())return mesh;
#if defined(_WIN32)
    if(packed_vertices>std::numeric_limits<std::size_t>::max()/sizeof(RoadRenderVertex) ||
        packed_indices>std::numeric_limits<std::size_t>::max()/sizeof(std::uint32_t))
        throw std::runtime_error("Compressed building geometry size overflow");
    const auto vb=packed_vertices*sizeof(RoadRenderVertex),ib=packed_indices*sizeof(std::uint32_t);
    if(ib>std::numeric_limits<std::size_t>::max()-vb ||
        packed_structural>std::numeric_limits<std::size_t>::max()-vb-ib)
        throw std::runtime_error("Compressed building geometry size overflow");
    std::vector<std::byte> raw(vb+ib+packed_structural);
    DECOMPRESSOR_HANDLE handle=nullptr;
    if(!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle))
        throw std::runtime_error("Cannot create building geometry decompressor");
    struct Close {DECOMPRESSOR_HANDLE h;~Close(){CloseDecompressor(h);}} close{handle};
    SIZE_T written=0;
    if(!Decompress(handle,compressed_geometry.data(),compressed_geometry.size(),raw.data(),raw.size(),&written) ||
        written!=raw.size() || graphics::geometry_checksum(raw)!=geometry_checksum)
        throw std::runtime_error("Compressed building geometry failed integrity check");
    auto result=mesh;result.vertices.resize(packed_vertices);result.indices.resize(packed_indices);
    result.structural_values.resize(packed_structural);
    std::memcpy(result.vertices.data(),raw.data(),vb);
    std::memcpy(result.indices.data(),raw.data()+vb,ib);
    if(packed_structural)std::memcpy(result.structural_values.data(),raw.data()+vb+ib,packed_structural);
    return result;
#else
    throw std::runtime_error("Compressed building geometry is not supported on this platform");
#endif
}
struct AsyncBuildingBase::State {
    struct Snapshot {
        std::shared_ptr<const building::ParcelBuildingSystem> buildings;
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
    bool overlap_compression=true;
    jobs::JobSystem compressor{1};
    jobs::JobSystem worker{1}; // joins before compressor, cache and snapshots die
    explicit State(bool overlap):overlap_compression(overlap) {}

    void start() {
        if (running.valid() || !pending) return;
        auto input = std::move(pending);
        auto task = std::make_shared<std::packaged_task<Output()>>([this, queued=std::move(input)]() mutable {
            auto input = std::move(queued); // destroy the model on the worker, before promise readiness
            Output output; output.sequence = input->sequence;
            const auto started = std::chrono::steady_clock::now();
            const auto worker_cpu_started=current_thread_cpu_ms();
            try {
                if (!cache_valid || cache_epoch != input->epoch || cache_root != input->root ||
                    cache_reset_generation != input->reset_generation) {
                    cache.clear(); cache_epoch = input->epoch; cache_root = input->root; cache_valid = true;
                    cache_reset_generation = input->reset_generation;
                }
                const auto revisions = growable_building_tile_revisions(*input->buildings,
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
                scene->static_revision = combine(growable_building_body_revision(*input->buildings,
                    input->terrain.get(), 0U, &grounding), identity);
                scene->tiles.resize(revisions.size());
                std::unordered_map<std::uint64_t,std::vector<const building::BuildingEntity*>> members;
                for(const auto& entity:input->buildings->buildings()) {
                    const auto* parcel=input->buildings->find(entity.parcel);if(!parcel)continue;
                    const BuildingDetailTile coordinate{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.)),
                        static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.))};
                    members[coordinate.key()].push_back(&entity);
                }
                struct Pending {
                    std::future<void> work;std::shared_ptr<BuildingBaseTile> tile;
                    std::uint64_t key=0;std::size_t slot=0;
                    ~Pending(){if(work.valid())work.wait();}
                } pending_compression;
                const auto finish_pending=[&] {
                    if(!pending_compression.work.valid())return;
                    const auto wait_started=std::chrono::steady_clock::now();
                    pending_compression.work.get();
                    scene->compression_wait_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-wait_started).count();
                    const auto& tile=pending_compression.tile;
                    scene->compression_ms+=tile->compression_total_ms;scene->compression_cpu_ms+=tile->compression_cpu_ms;
                    scene->compression_probe_ms+=tile->compression_probe_ms;scene->compression_encode_ms+=tile->compression_encode_ms;
                    scene->compression_hash_ms+=tile->compression_hash_ms;
                    cache[pending_compression.key]=tile;scene->tiles[pending_compression.slot]=tile;
                    pending_compression.tile.reset();
                };
                std::size_t slot=0;
                for (const auto& item : revisions) {
                    if (sequence.load() != input->sequence) return output;
                    const BuildingDetailTile coordinate{item.x,item.z};
                    auto tile_layer=input->layer;
                    if (input->body_focus.enabled && tile_layer==GrowableMeshLayer::CompactBase) {
                        const double dx=(coordinate.x+.5)*128.-input->body_focus.x;
                        const double dz=(coordinate.z+.5)*128.-input->body_focus.z;
                        if (std::hypot(dx,dz)>input->body_focus.radius+91.)tile_layer=GrowableMeshLayer::FarBase;
                    }
                    const auto revision=combine(combine(item.revision,identity),static_cast<unsigned>(tile_layer));
                    const auto found=cache.find(coordinate.key());
                    if(found!=cache.end() && found->second->revision==revision) {
                        scene->tiles[slot]=found->second;++scene->reused_tiles;
                    } else {
                        auto replacement=std::make_shared<BuildingBaseTile>();
                        replacement->tile=coordinate;replacement->revision=revision;
                        const auto region=coordinate.bounds();
                        const auto geometry_started=std::chrono::steady_clock::now();const auto geometry_cpu=current_thread_cpu_ms();
                        if(!build_growable_building_mesh(*input->buildings,input->catalog,input->root,input->terrain.get(),
                            input->tick,replacement->mesh,&replacement->metrics,&output.result.error,{true,0,0,260},
                            tile_layer,&region,0,false,members.at(coordinate.key()))) {
                            if(output.result.error.empty())output.result.error="building base tile build failed";
                            return output;
                        }
                        if(replacement->metrics.skipped_limits!=0U)throw std::runtime_error("building base tile exceeds geometry addressability limits");
                        scene->geometry_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-geometry_started).count();
                        scene->geometry_cpu_ms+=current_thread_cpu_ms()-geometry_cpu;
                        const auto tags_started=std::chrono::steady_clock::now();
                        replacement->bounds=mesh_vertex_bounds(replacement->mesh.vertices);
                        replacement->bounds.count=static_cast<std::uint32_t>(replacement->mesh.indices.size());
                        bool has_smoke=false;replacement->surface_tags=authored_surface_tags(replacement->mesh,industrial_smoke_marker,&has_smoke);
                        if(has_smoke)replacement->smoke_ranges=industrial_smoke_ranges(replacement->mesh.vertices,replacement->mesh.indices);
                        scene->tags_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-tags_started).count();
                        // Only one compression block can overlap this generated
                        // mesh. Drain it BEFORE allocating the next raw block.
                        finish_pending();
                        std::vector<std::byte> raw;
                        raw=replacement->detach_compression_input();
                        if(!raw.empty() && overlap_compression) {
                            auto task=std::make_shared<std::packaged_task<void()>>(
                                [tile=replacement,bytes=std::move(raw)]() mutable {(void)tile->compress_detached_geometry(std::move(bytes));});
                            pending_compression.work=task->get_future();pending_compression.tile=replacement;
                            pending_compression.key=coordinate.key();pending_compression.slot=slot;
                            compressor.submit_named("bounded building compression",[task]{(*task)();});
                        } else {
                            if(!raw.empty())(void)replacement->compress_detached_geometry(std::move(raw));
                            scene->compression_ms+=replacement->compression_total_ms;scene->compression_cpu_ms+=replacement->compression_cpu_ms;
                            scene->compression_probe_ms+=replacement->compression_probe_ms;scene->compression_encode_ms+=replacement->compression_encode_ms;
                            scene->compression_hash_ms+=replacement->compression_hash_ms;
                            cache[coordinate.key()]=replacement;scene->tiles[slot]=std::move(replacement);
                        }
                        ++scene->rebuilt_tiles;
                    }
                    scene->revision=combine(combine(scene->revision,coordinate.key()),revision);++slot;
                }
                finish_pending();
                scene->content_hash=1469598103934665603ULL;
                for(const auto& tile:scene->tiles) {
                    accumulate(scene->metrics,tile->metrics);
                    const auto checksum=tile->compressed_geometry.empty() ?
                        combine(graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.vertices))),
                            graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.indices)))) : tile->geometry_checksum;
                    scene->content_hash=combine(combine(scene->content_hash,tile->tile.key()),checksum);
                }
                scene->worker_cpu_ms=current_thread_cpu_ms()-worker_cpu_started;
                std::sort(scene->metrics.rendered_building_ids.begin(), scene->metrics.rendered_building_ids.end());
                scene->build_ms = std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count();
                output.result.scene = std::move(scene);
            } catch (const std::exception& exception) {
                cache.clear();cache_valid=false;
                output.result.error = exception.what();
            }
            return output;
        });
        running = task->get_future();
        worker.submit_named("building base tiles", [task] { (*task)(); });
    }
};
AsyncBuildingBase::AsyncBuildingBase(bool overlap) : state_(std::make_unique<State>(overlap)) {}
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
    request_shared(std::make_shared<const building::ParcelBuildingSystem>(buildings),
        catalog,root,terrain,tick,scene_epoch,layer,body_focus);
}
void AsyncBuildingBase::request_shared(std::shared_ptr<const building::ParcelBuildingSystem> buildings,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick, std::uint64_t scene_epoch,
    GrowableMeshLayer layer, GrowableDetailFocus body_focus,
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot) {
    if (!buildings) throw std::invalid_argument("building snapshot is null");
    auto& state = *state_;
    if (terrain_snapshot) state.terrain_snapshot=std::move(terrain_snapshot);
    if (!state.terrain_snapshot || state.terrain_snapshot->render_content_hash()!=terrain.render_content_hash()) {
        state.terrain_snapshot = terrain.render_world_snapshot();
    }
    auto snapshot = std::make_shared<State::Snapshot>();
    snapshot->buildings = std::move(buildings); snapshot->catalog = catalog; snapshot->root = root;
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
