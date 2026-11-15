#include "engine/graphics/city_detail_tuning.h"
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/contiguous_mesh_visibility.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <cmath>
#include <future>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace metroplex::graphics {
std::vector<BuildingDetailTile> building_detail_tiles(double x, double z, double radius) {
    std::vector<BuildingDetailTile> result;
    if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) > 1e9 || std::abs(z) > 1e9) return result;
    if (!std::isfinite(radius) || radius <= 0.0 || radius > 2048.0) return result;
    for (auto tz = static_cast<std::int32_t>(std::floor((z-radius)/128)); tz <= std::floor((z+radius)/128); ++tz)
        for (auto tx = static_cast<std::int32_t>(std::floor((x-radius)/128)); tx <= std::floor((x+radius)/128); ++tx) {
            const BuildingDetailTile tile{tx,tz};
            const auto b = tile.bounds();
            const double dx = x-std::clamp(x,b.minimum_x,b.maximum_x);
            const double dz = z-std::clamp(z,b.minimum_y,b.maximum_y);
            if (dx*dx+dz*dz <= radius*radius) result.push_back(tile);
        }
    std::sort(result.begin(), result.end(), [=](auto a, auto b) {
        const auto distance = [=](auto t) { return std::hypot((t.x+.5)*128-x,(t.z+.5)*128-z); };
        const auto da = distance(a), db = distance(b);
        return da == db ? a.key() < b.key() : da < db;
    });
    return result;
}
std::vector<BuildingDetailTile> building_detail_tiles(const RoadCamera& camera,
    std::uint32_t viewport_width, std::uint32_t viewport_height,
    const VisualTuningValues& tuning) {
    std::vector<BuildingDetailTile> result;
    if(viewport_width==0U || viewport_height==0U ||
        !std::isfinite(camera.center_x) || !std::isfinite(camera.center_y) ||
        !std::isfinite(camera.world_height) || camera.world_height<=0.0 ||
        !std::isfinite(camera.yaw) || !std::isfinite(camera.pitch) ||
        !std::isfinite(camera.distance) || !std::isfinite(camera.target_height) ||
        !std::isfinite(camera.vertical_fov) || camera.vertical_fov<=0.0 || camera.vertical_fov>=3.0)
        return result;
    constexpr double feature_size=.35;
    const auto eye=camera.eye_position();
    const bool perspective=camera.projection==CameraProjection::Perspective;
    // Orthographic scale is uniform. Perspective scale varies across depth:
    // the distant focus can be subpixel while near-eye ground stays legible.
    const double pixel_threshold = tuning.get(VisualTuningId::DetailPixelThreshold);
    // Near and Mid optional meshes remain active down to the Mid->Far
    // hysteresis floor. Demand must not discard all tiles at the Near boundary
    // while the layer selector still requests Near/Mid geometry.
    const float orthographic_prewarm_floor =
        tuning.get(VisualTuningId::DetailPixelThreshold) * .4F *
        (1.F - tuning.get(VisualTuningId::DetailHysteresis));
    if(!perspective && visual_detail_feature_pixels(feature_size, viewport_height,
        camera.distance, camera.vertical_fov, camera.world_height, false) < orthographic_prewarm_floor)
        return result;
    const double x=perspective?eye[0]:camera.center_x;
    const double z=perspective?eye[2]:camera.center_y;
    if(!std::isfinite(x)||!std::isfinite(z)||std::abs(x)>1e9||std::abs(z)>1e9) return result;
    const auto constants=camera_root_constants(camera,
        static_cast<double>(viewport_width)/viewport_height);
    // Extract the actual projection scale, including the camera's FOV clamp.
    const double focal_pixels=static_cast<double>(viewport_height)*.5*
        std::hypot(static_cast<double>(constants[4]),static_cast<double>(constants[5]),
            static_cast<double>(constants[6]));
    const double projected_reach=perspective?feature_size*focal_pixels/(pixel_threshold*3.0):
        camera.world_height*.75;
    const double radius=std::clamp(projected_reach,260.0,768.0)*
        tuning.get(VisualTuningId::DetailRadius)+128.0;
    const MeshVisibilityFrustum frustum(constants);
    struct Candidate { BuildingDetailTile tile; bool visible; double distance_squared; };
    std::vector<Candidate> candidates;
    candidates.reserve(225U);
    double nearest_candidate_depth=std::numeric_limits<double>::infinity();
    for(auto tz=static_cast<std::int32_t>(std::floor((z-radius)/128.0));tz<=std::floor((z+radius)/128.0);++tz)
    for(auto tx=static_cast<std::int32_t>(std::floor((x-radius)/128.0));tx<=std::floor((x+radius)/128.0);++tx) {
        const BuildingDetailTile tile{tx,tz};
        const auto bounds=tile.bounds();
        const double dx=x-std::clamp(x,bounds.minimum_x,bounds.maximum_x);
        const double dz=z-std::clamp(z,bounds.minimum_y,bounds.maximum_y);
        if(dx*dx+dz*dz>radius*radius) continue;
        // Demand has no terrain or tower-height metadata. Frustum intersection
        // only prioritizes work; this broad support envelope also bounds the
        // projected prewarm scale, without hard-culling individual tiles.
        const MeshVisibilityRange column{0U,0U,
            {static_cast<float>(bounds.minimum_x),static_cast<float>(camera.target_height-512.0),
                static_cast<float>(bounds.minimum_y)},
            {static_cast<float>(bounds.maximum_x),static_cast<float>(camera.target_height+1024.0),
                static_cast<float>(bounds.maximum_y)}};
        const double cx=(tx+.5)*128.0-x,cz=(tz+.5)*128.0-z;
        candidates.push_back({tile,frustum.visible(column),cx*cx+cz*cz});
        if(perspective) {
            // Clip W is camera-forward depth. Minimize this affine expression
            // over the entire column, including off-screen portions: this is a
            // conservative lower bound on every visible point's depth. Using
            // the eye-to-focus distance instead loses shallow-view foreground.
            double depth=constants[15];
            for(std::size_t axis=0U;axis<3U;++axis) {
                const double coefficient=constants[12U+axis];
                double coordinate=coefficient>=0.0?column.minimum[axis]:column.maximum[axis];
                if(axis==0U) coordinate-=constants[16];
                else if(axis==2U) coordinate-=constants[17];
                depth+=coefficient*coordinate;
            }
            // Protect the boundary from float camera constants/world position
            // roundoff. A column crossing the eye plane always keeps prewarm.
            nearest_candidate_depth=std::min(nearest_candidate_depth,depth-.25);
        }
    }
    if(perspective && nearest_candidate_depth>0.0 &&
        feature_size*focal_pixels/nearest_candidate_depth<pixel_threshold) return result;
    std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b) {
        if(a.visible!=b.visible) return a.visible>b.visible;
        if(a.distance_squared!=b.distance_squared) return a.distance_squared<b.distance_squared;
        return a.tile.key()<b.tile.key();
    });
    const auto count=std::min(candidates.size(),building_detail_maximum_requested_tiles);
    result.reserve(count);
    for(std::size_t index=0U;index<count;++index) result.push_back(candidates[index].tile);
    return result;
}
BuildingDetailRenderData prepare_building_detail_render_data(const RoadRenderMesh& mesh) {
    BuildingDetailRenderData data;
    bool has_smoke = false;
    data.surface_tags = authored_surface_tags(mesh, industrial_smoke_marker, &has_smoke);
    if (has_smoke) data.smoke_ranges = industrial_smoke_ranges(mesh.vertices, mesh.indices);
    data.bounds = mesh_vertex_bounds(mesh.vertices);
    data.colour_ranges = contiguous_mesh_visibility_ranges(mesh, 64U);
    data.overlay_bins = build_overlay_pass_bins(mesh, data.surface_tags, data.colour_ranges);
    data.texture_ids = requested_texture_ids(mesh);
    const auto upload_indices=data.overlay_bins.upload_indices.empty() ?
        std::span<const std::uint32_t>(mesh.indices) : std::span<const std::uint32_t>(data.overlay_bins.upload_indices);
    if (!mesh.vertices.empty()) {
        data.compact=compact_tile_mesh(mesh.vertices,upload_indices,data.surface_tags,false);
        const auto compact_bytes=data.compact.dictionary.vertices.size()*sizeof(TileDictionaryVertex)+
            data.compact.attribute_words.size()*sizeof(std::uint32_t)+
            data.compact.indices16.size()*sizeof(std::uint16_t)+data.compact.indices32.size()*sizeof(std::uint32_t);
        const auto ordinary_bytes=mesh.vertices.size()*(sizeof(RoadRenderVertex)+sizeof(std::uint8_t))+
            upload_indices.size()*sizeof(std::uint32_t);
        data.dictionary=data.compact.dictionary.surface_tags_packed && compact_bytes<ordinary_bytes;
        if (!data.dictionary) data.compact={};
    }
    return data;
}

bool BuildingDetailResidency::update(const RoadCamera& source, std::uint32_t width,
    std::uint32_t height, const VisualTuningValues& tuning) {
    const double x=std::floor(source.center_x/128.0)*128.0+64.0;
    const double z=std::floor(source.center_y/128.0)*128.0+64.0;
    const std::array<double,14> residency_key{x,z,source.yaw,source.pitch,source.vertical_fov,
        static_cast<double>(source.projection),static_cast<double>(width),static_cast<double>(height),
        tuning.get(VisualTuningId::DetailRadius),tuning.get(VisualTuningId::DetailPixelThreshold),
        tuning.get(VisualTuningId::DetailHysteresis),double(source.allow_horizon),double(source.allow_capture_upward_pitch),
        double(source.high_resolution)};
    if (valid_ && key_==residency_key) return false;
    key_=residency_key;valid_=true;tiles_.clear();keys_.clear();
    for(auto& tiles:layer_tiles_)tiles.clear();
    for(auto& keys:layer_keys_)keys.clear();
    if (!width || !height || !std::all_of(residency_key.begin(),residency_key.end(),[](double value){return std::isfinite(value);}) ||
        std::abs(x)>1e9 || std::abs(z)>1e9) return true;
    const double threshold=tuning.get(VisualTuningId::DetailPixelThreshold);
    const double maximum_height=.35*height/(threshold*.4*(1.0-tuning.get(VisualTuningId::DetailHysteresis)));
    std::array<std::unordered_map<std::uint64_t,BuildingDetailTile>,2> selected;
    // Sample the actual bounded view demand along the eye sweep. A 32 m
    // height step moves the eye less than a tile at normal gameplay FOV;
    // neighboring tiles cover between-step and snapped-focus boundaries.
    auto camera=source;camera.center_x=x;camera.center_y=z;
    const double step=std::min(32.0,64.0*2.0*std::tan(std::clamp(source.vertical_fov,.05,3.0)*.5));
    for(double h=2.0;h<=maximum_height+step;h+=step) {
        camera.world_height=std::min(h,maximum_height);
        camera.distance=camera.world_height/(2.0*std::tan(std::clamp(camera.vertical_fov,.05,3.0)*.5));
        const auto near_band=visual_detail_band_for_camera(height,camera.distance,camera.vertical_fov,
            camera.world_height,camera.projection==CameraProjection::Perspective,VisualDetailBand::Near,tuning);
        const auto mid_band=visual_detail_band_for_camera(height,camera.distance,camera.vertical_fov,
            camera.world_height,camera.projection==CameraProjection::Perspective,VisualDetailBand::Mid,tuning);
        const auto demand=building_detail_tiles(camera,width,height,tuning);
        for(std::size_t layer=0;layer<2;++layer) {
            if(layer==0 ? near_band>VisualDetailBand::Near : mid_band!=VisualDetailBand::Mid) continue;
            for(auto tile:demand) for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
                const BuildingDetailTile guard{tile.x+dx,tile.z+dz};
                selected[layer].try_emplace(guard.key(),guard);
            }
        }
    }
    std::unordered_map<std::uint64_t,BuildingDetailTile> all;
    const auto nearer=[=](auto a,auto b) {
        const auto distance=[=](auto tile){return std::hypot((tile.x+.5)*128.0-x,(tile.z+.5)*128.0-z);};
        const auto da=distance(a),db=distance(b);
        return da==db?a.key()<b.key():da<db;
    };
    for(std::size_t layer=0;layer<2;++layer) {
        auto& tiles=layer_tiles_[layer];auto& keys=layer_keys_[layer];tiles.clear();keys.clear();
        for(auto [key,tile]:selected[layer]) {tiles.push_back(tile);all.try_emplace(key,tile);}
        std::sort(tiles.begin(),tiles.end(),nearer);
        for(auto tile:tiles)keys.push_back(tile.key());
    }
    for(auto [key,tile]:all)tiles_.push_back(tile);
    std::sort(tiles_.begin(),tiles_.end(),nearer);
    for(auto tile:tiles_)keys_.push_back(tile.key());
    return true;
}

struct AsyncBuildingDetails::State {
    struct Scene {
        std::shared_ptr<const building::ParcelBuildingSystem> buildings;
        assets::GrowableBuildingCatalog catalog;
        std::filesystem::path root;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::uint64_t tick, city_epoch;
        // Built once on a detail worker. The immutable building
        // snapshot keeps membership pointers valid for the scene's lifetime.
        std::once_flag membership_ready;
        std::unordered_map<std::uint64_t,std::vector<const building::BuildingEntity*>> members_by_tile;
        Scene(std::shared_ptr<const building::ParcelBuildingSystem> b, const assets::GrowableBuildingCatalog& c,
            const std::filesystem::path& r, std::shared_ptr<const terrain::TerrainHeightfield> t, std::uint64_t time, std::uint64_t epoch)
            : buildings(std::move(b)), catalog(c), root(r), terrain(std::move(t)), tick(time), city_epoch(epoch) {}
    };
    struct Output { BuildingDetailResult result; std::uint64_t epoch; };
    std::uint64_t epoch = 0;
    std::uint64_t requests = 0;
    std::shared_ptr<Scene> scene;
    struct Running {
        std::uint64_t tile, epoch;
        GrowableMeshLayer layer;
        std::future<Output> result;
    };
    std::vector<Running> running;
    jobs::JobSystem worker{4}; // joins before snapshots/futures are destroyed
};
AsyncBuildingDetails::AsyncBuildingDetails() : state_(std::make_unique<State>()) {}
AsyncBuildingDetails::~AsyncBuildingDetails() = default;
bool AsyncBuildingDetails::busy() const noexcept { return !state_->running.empty(); }
std::uint64_t AsyncBuildingDetails::requests() const noexcept { return state_->requests; }
void AsyncBuildingDetails::invalidate() { ++state_->epoch; state_->scene.reset(); }
void AsyncBuildingDetails::prepare(const building::ParcelBuildingSystem& b,
    const assets::GrowableBuildingCatalog& c, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& t, std::uint64_t tick, std::uint64_t city_epoch) {
    // A construction step changes buildings, not the terrain. Reconstructing
    // the entire heightfield here made every step a foreground streaming job.
    // Immutable snapshots may safely be shared by both the old running task
    // and the new scene; genuine terrain edits still create a new snapshot.
    auto terrain_snapshot = state_->scene ? state_->scene->terrain : nullptr;
    if (!terrain_snapshot || terrain_snapshot->render_content_hash()!=t.render_content_hash()) {
        auto replacement=std::make_shared<terrain::TerrainHeightfield>(t.config());
        std::string error;
        if (!replacement->restore_persistent_state(t.capture_persistent_state(), &error))
            throw std::runtime_error("building detail snapshot: " + error);
        terrain_snapshot=std::move(replacement);
    }
    prepare_shared(b.shared_snapshot(),c,root,
        std::move(terrain_snapshot),tick,city_epoch);
}
void AsyncBuildingDetails::prepare_shared(std::shared_ptr<const building::ParcelBuildingSystem> buildings,
    const assets::GrowableBuildingCatalog& catalog,const std::filesystem::path& root,
    std::shared_ptr<const terrain::TerrainHeightfield> terrain,std::uint64_t tick, std::uint64_t city_epoch) {
    if (!buildings || !terrain) throw std::invalid_argument("detail snapshot is null");
    auto scene=std::make_shared<State::Scene>(std::move(buildings),catalog,root,std::move(terrain),tick,city_epoch);
    ++state_->epoch;
    state_->scene = std::move(scene);
}
bool AsyncBuildingDetails::request(BuildingDetailTile tile, bool compact_base, float detail_density,
    GrowableMeshLayer layer, bool parallel) {
    auto& state = *state_;
    if (!state.scene || state.running.size() >= (parallel ? 4U : 1U)) return false;
    if (std::any_of(state.running.begin(), state.running.end(), [&](const auto& running) {
        return running.epoch == state.epoch && running.tile == tile.key() && running.layer == layer;
    })) return false;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [scene=state.scene, epoch=state.epoch, tile, compact_base, detail_density, layer] {
            const CityDetailTuningScope quality_scope(compact_base?1.F:detail_density);
            const auto start = std::chrono::steady_clock::now();
            BuildingDetailResult result;
            result.tile = tile;
            result.city_epoch = scene->city_epoch;
            result.layer = layer;
            const auto bounds = tile.bounds();
            std::span<const building::BuildingEntity* const> members;
            if (!compact_base) {
                std::call_once(scene->membership_ready, [&] {
                    decltype(scene->members_by_tile) index;
                    for (const auto& building : scene->buildings->buildings()) {
                        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                        const auto* parcel = scene->buildings->find(building.parcel);
                        if (!parcel) continue;
                        const auto x = std::floor(parcel->footprint.center_x / 128.0);
                        const auto z = std::floor(parcel->footprint.center_z / 128.0);
                        if (!std::isfinite(x) || !std::isfinite(z) ||
                            x < std::numeric_limits<std::int32_t>::min() ||
                            x > std::numeric_limits<std::int32_t>::max() ||
                            z < std::numeric_limits<std::int32_t>::min() ||
                            z > std::numeric_limits<std::int32_t>::max()) continue;
                        const BuildingDetailTile owner{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
                        index[owner.key()].push_back(&building);
                    }
                    scene->members_by_tile = std::move(index);
                });
                const auto found = scene->members_by_tile.find(tile.key());
                if (found == scene->members_by_tile.end()) {
                    result.build_ms = std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-start).count();
                    return State::Output{std::move(result),epoch};
                }
                members = found->second;
            }
            (void)build_growable_building_mesh(*scene->buildings,scene->catalog,scene->root,
                scene->terrain.get(),scene->tick,result.mesh,&result.metrics,&result.error,
                {true,0,0,260},compact_base?(layer==GrowableMeshLayer::FarBase?layer:GrowableMeshLayer::CompactBase):layer,
                compact_base?nullptr:&bounds, 0, false, members);
            if (result.error.empty()) {
                result.render_data = prepare_building_detail_render_data(result.mesh);
            }
            result.build_ms = std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-start).count();
            return State::Output{std::move(result),epoch};
        });
    state.running.push_back({tile.key(), state.epoch, layer, task->get_future()});
    ++state.requests;
    state.worker.submit_named("building detail tile",[task] { (*task)(); });
    return true;
}
std::optional<BuildingDetailResult> AsyncBuildingDetails::poll() {
    auto& s = *state_;
    for (auto it = s.running.begin(); it != s.running.end();) {
        if (it->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        auto task = std::move(it->result);
        it = s.running.erase(it);
        auto out = task.get();
        if (s.scene && out.epoch == s.epoch) return std::move(out.result);
    }
    return {};
}
}
