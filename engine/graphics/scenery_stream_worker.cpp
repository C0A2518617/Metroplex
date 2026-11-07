#include "engine/graphics/scenery_stream_worker.h"
#include "engine/jobs/job_system.h"
#include "engine/building/parcel_building.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <future>
#include <stdexcept>

namespace metroplex::graphics {
struct RiparianStreamWorker::State {
    jobs::JobSystem jobs{1U};
    std::future<RiparianStreamResult> pending;
    // Accessed only by the serial worker. Bounded patches survive camera reversals.
    std::deque<RiparianStreamResult> cache;
};
RiparianStreamWorker::RiparianStreamWorker() : state_(std::make_unique<State>()) {}
RiparianStreamWorker::~RiparianStreamWorker() {
    // The serial job owns references to the cache in State.
    if (state_->pending.valid()) state_->pending.wait();
}
bool RiparianStreamWorker::busy() const noexcept { return state_->pending.valid(); }
void RiparianStreamWorker::submit(RiparianStreamJob job) {
    if (busy() || !job.terrain || !job.roads) throw std::invalid_argument("invalid riparian job");
    auto task=std::make_shared<std::packaged_task<RiparianStreamResult()>>(
        [state=state_.get(),job=std::move(job)]() mutable {
        const auto started=std::chrono::steady_clock::now();
        for (const auto& cached:state->cache)
            if (cached.key==job.key && cached.x==job.x && cached.z==job.z) return cached;
        RiparianDressingRequest request;
        const double x=(job.x+.5)*256.0,z=(job.z+.5)*256.0;
        request.bounds={x-500.0,z-500.0,x+500.0,z+500.0};
        request.maximum_vertices=180'000U;
        RiparianDressingExclusions exclusions;
        exclusions.road=[&job](double x,double z,double radius) {
            const double reach=radius+transport::road_corridor_type(
                transport::RoadProfile::HighCapacity).total_width*.5;
            for (const auto id:job.roads->segments_in_bounds({x-reach,z-reach},{x+reach,z+reach})) {
                const auto* segment=job.roads->find_segment(id);
                if (!segment) continue;
                const auto* from=job.roads->find_node(segment->from_node);
                const auto* to=job.roads->find_node(segment->to_node);
                if (!from || !to) continue;
                const auto line=transport::segment_centerline(*segment,from->position,to->position);
                const double clearance=radius+transport::road_corridor_type(segment->profile).total_width*.5;
                for (std::size_t i=1;i<line.size();++i) {
                    const double dx=line[i].x-line[i-1].x,dz=line[i].y-line[i-1].y;
                    const double length=dx*dx+dz*dz;
                    const double t=length>1e-9?std::clamp(((x-line[i-1].x)*dx+(z-line[i-1].y)*dz)/length,0.0,1.0):0.0;
                    if (std::hypot(x-line[i-1].x-dx*t,z-line[i-1].y-dz*t)<=clearance) return true;
                }
            }
            return false;
        };
        exclusions.building=[&job](double x,double z,double radius) {
            const building::ParcelFootprint prop{x,z,radius*2,radius*2,0};
            return std::any_of(job.parcels.begin(),job.parcels.end(),[&](const auto& p) {
                return building::parcel_footprints_overlap(p,prop);
            }) || std::any_of(job.areas.begin(), job.areas.end(), [&](const auto& area) {
                return land_use::area_intersects_oriented_rect(area.boundary,
                    {x, z}, prop.width, prop.depth, 0.0);
            });
        };
        RiparianStreamResult result{job.key,job.x,job.z,
            std::make_shared<RoadRenderMesh>(build_riparian_dressing_mesh(*job.terrain,
                job.terrain->config().seed,request,exclusions)),
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()};
        state->cache.erase(std::remove_if(state->cache.begin(),state->cache.end(),
            [&](const auto& item){return item.key!=job.key;}),state->cache.end());
        state->cache.push_back(result);
        std::size_t bytes=0;
        for (const auto& item:state->cache) bytes+=item.mesh->vertices.size()*sizeof(RoadRenderVertex)+
            item.mesh->indices.size()*sizeof(std::uint32_t);
        while (state->cache.size()>1 && (state->cache.size()>8 || bytes>32U*1024U*1024U)) {
            bytes-=state->cache.front().mesh->vertices.size()*sizeof(RoadRenderVertex)+
                state->cache.front().mesh->indices.size()*sizeof(std::uint32_t);
            state->cache.pop_front();
        }
        return result;
    });
    state_->pending=task->get_future();
    state_->jobs.submit_named("riparian stream",[task]{(*task)();});
}
std::optional<RiparianStreamResult> RiparianStreamWorker::poll() {
    if (!busy() || state_->pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
    return state_->pending.get();
}
struct WaterStreamWorker::State {
    jobs::JobSystem jobs{1U};
    std::future<WaterStreamResult> pending;
};
WaterStreamWorker::WaterStreamWorker() : state_(std::make_unique<State>()) {}
WaterStreamWorker::~WaterStreamWorker() = default;
bool WaterStreamWorker::busy() const noexcept { return state_->pending.valid(); }
void WaterStreamWorker::submit(WaterStreamJob job) {
    if (busy() || !job.terrain) throw std::invalid_argument("invalid water stream job");
    auto task=std::make_shared<std::packaged_task<WaterStreamResult()>>([job=std::move(job)] {
        WaterRenderPageCache cache;
        for (const auto coord:job.coords) {
            std::vector<terrain::TerrainPageCoord> halo;
            for (int z=-1;z<=1;++z) for (int x=-1;x<=1;++x) {
                const terrain::TerrainPageCoord p{coord.x+x,coord.z+z};
                if (job.terrain->find_page(p)) halo.push_back(p);
            }
            if (halo.size()==9) cache.upsert_streamed(*job.terrain,coord,halo);
        }
        return WaterStreamResult{job.terrain,cache.release_pages(),job.epoch,job.content};
    });
    state_->pending=task->get_future();
    state_->jobs.submit_named("water stream",[task]{(*task)();});
}
std::optional<WaterStreamResult> WaterStreamWorker::poll() {
    if (!busy() || state_->pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
    return state_->pending.get();
}
}
