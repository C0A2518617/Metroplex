#include "engine/graphics/async_building_details.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <cmath>
#include <future>
#include <stdexcept>

namespace metroplex::graphics {
std::vector<BuildingDetailTile> building_detail_tiles(double x, double z) {
    std::vector<BuildingDetailTile> result;
    if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) > 1e9 || std::abs(z) > 1e9) return result;
    constexpr double radius = 388.0;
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
struct AsyncBuildingDetails::State {
    struct Scene {
        building::ParcelBuildingSystem buildings;
        assets::GrowableBuildingCatalog catalog;
        std::filesystem::path root;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::uint64_t tick;
        Scene(const building::ParcelBuildingSystem& b, const assets::GrowableBuildingCatalog& c,
            const std::filesystem::path& r, std::shared_ptr<const terrain::TerrainHeightfield> t, std::uint64_t time)
            : buildings(b), catalog(c), root(r), terrain(std::move(t)), tick(time) {}
    };
    struct Output { BuildingDetailResult result; std::uint64_t epoch; };
    std::uint64_t epoch = 0;
    std::shared_ptr<const Scene> scene;
    std::future<Output> running;
    jobs::JobSystem worker{1}; // joins before snapshots/future are destroyed
};
AsyncBuildingDetails::AsyncBuildingDetails() : state_(std::make_unique<State>()) {}
AsyncBuildingDetails::~AsyncBuildingDetails() = default;
bool AsyncBuildingDetails::busy() const noexcept { return state_->running.valid(); }
void AsyncBuildingDetails::invalidate() { ++state_->epoch; state_->scene.reset(); }
void AsyncBuildingDetails::prepare(const building::ParcelBuildingSystem& b,
    const assets::GrowableBuildingCatalog& c, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& t, std::uint64_t tick) {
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
    auto scene = std::make_shared<State::Scene>(b,c,root,std::move(terrain_snapshot),tick);
    ++state_->epoch;
    state_->scene = std::move(scene);
}
bool AsyncBuildingDetails::request(BuildingDetailTile tile, bool compact_base) {
    auto& state = *state_;
    if (busy() || !state.scene) return false;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [scene=state.scene, epoch=state.epoch, tile, compact_base] {
            const auto start = std::chrono::steady_clock::now();
            BuildingDetailResult result;
            result.tile = tile;
            const auto bounds = tile.bounds();
            (void)build_growable_building_mesh(scene->buildings,scene->catalog,scene->root,
                scene->terrain.get(),scene->tick,result.mesh,&result.metrics,&result.error,
                {true,0,0,260},compact_base?GrowableMeshLayer::CompactBase:GrowableMeshLayer::NearDetails,
                compact_base?nullptr:&bounds);
            result.build_ms = std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-start).count();
            return State::Output{std::move(result),epoch};
        });
    state.running = task->get_future();
    state.worker.submit_named("building detail tile",[task] { (*task)(); });
    return true;
}
std::optional<BuildingDetailResult> AsyncBuildingDetails::poll() {
    auto& s = *state_;
    if (!s.running.valid() || s.running.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return {};
    auto out = s.running.get();
    if (!s.scene || out.epoch != s.epoch) return {};
    return std::move(out.result);
}
}
