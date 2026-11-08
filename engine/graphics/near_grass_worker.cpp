#include "engine/graphics/near_grass_worker.h"
#include "engine/jobs/job_system.h"
#include "engine/transport/road_corridor.h"
#include <chrono>
#include <future>
#include <stdexcept>
#include <utility>

namespace metroplex::graphics {
struct NearGrassWorker::State {
    jobs::JobSystem jobs{1U};
    std::future<NearGrassCompleted> pending;
};
NearGrassWorker::NearGrassWorker() : state_(std::make_unique<State>()) {}
NearGrassWorker::~NearGrassWorker() = default;
bool NearGrassWorker::busy() const noexcept { return state_->pending.valid(); }
void NearGrassWorker::submit(NearGrassJob job) {
    if (busy() || !job.terrain || !job.roads)
        throw std::invalid_argument("near grass job is busy or lacks immutable inputs");
    auto task = std::make_shared<std::packaged_task<NearGrassCompleted()>>(
        [job = std::move(job)]() mutable {
            const auto started = std::chrono::steady_clock::now();
            job.request.road_half_width = [&job](transport::RoadSegmentId id) {
                const auto found = job.road_widths.find(id);
                return found == job.road_widths.end() ? 0.0 : found->second;
            };
            job.request.additional_exclusion = [&job](double x,double z) {
                return job.surfaces.contains(x,z);
            };
            job.request.crevice_exclusion = [&job](double x,double z) {
                return job.crevice_surfaces.contains(x,z);
            };
            job.request.road_seams = [&job](transport::RoadSegmentId id) {
                if (const auto found=job.road_seams.find(id);found!=job.road_seams.end()) return found->second;
                const auto* segment=job.roads->find_segment(id);
                return segment ? near_grass_road_seams(transport::road_corridor_type(segment->profile)) :
                    std::vector<NearGrassSeam>{};
            };
            NearGrassCompleted result{};
            result.x=job.x; result.z=job.z; result.key=job.key;
            result.grass=build_near_grass(*job.terrain,*job.roads,job.occupied,
                job.seed,job.request,&result.metrics);
            result.generation_ms=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
            return result;
        });
    state_->pending=task->get_future();
    state_->jobs.submit_named("near grass",[task] { (*task)(); });
}
std::optional<NearGrassCompleted> NearGrassWorker::poll() {
    if (!busy() || state_->pending.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    return state_->pending.get();
}
}
