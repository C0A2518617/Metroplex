#include "engine/graphics/async_zoning_overlay.h"
#include "engine/jobs/job_system.h"
#include <algorithm>
#include <chrono>
#include <future>
#include <cmath>
#include <map>

namespace metroplex::graphics {
namespace {
using ZonePolygon = std::vector<land_use::ZoningPoint>;
// Retain one half-plane of a convex polygon. Intersections are evaluated in
// double precision so adjacent fragments share the exact same cut vertices.
ZonePolygon zone_half_plane(const ZonePolygon& input, land_use::ZoningPoint a,
    land_use::ZoningPoint b, bool inside) {
    ZonePolygon output;
    if (input.empty()) return output;
    const auto distance = [=](land_use::ZoningPoint p) {
        return ((b.x-a.x)*(p.z-a.z)-(b.z-a.z)*(p.x-a.x))*(inside ? 1.0 : -1.0);
    };
    auto previous = input.back();
    auto previous_distance = distance(previous);
    for (const auto current : input) {
        const auto current_distance = distance(current);
        if ((previous_distance >= 0) != (current_distance >= 0)) {
            const auto t = previous_distance/(previous_distance-current_distance);
            output.push_back({previous.x+(current.x-previous.x)*t,
                previous.z+(current.z-previous.z)*t});
        }
        if (current_distance >= 0) output.push_back(current);
        previous = current; previous_distance = current_distance;
    }
    return output;
}
}
std::array<float, 4> zoning_color(metroplex::land_use::ZoningDesignationType type,
    std::int32_t density, bool preview) noexcept {
    using metroplex::land_use::ZoningDesignationType;
    const auto shade = static_cast<float>(std::clamp(density, 0, 4)) / 4.0F;
    const auto alpha = preview ? 0.52F : 0.28F + shade * 0.14F;
    const auto tint = [shade, alpha](std::array<float, 3> base) {
        const auto light_mix = (1.0F - shade) * 0.36F;
        const auto dark_scale = 1.0F - shade * 0.22F;
        return std::array<float, 4>{
            std::clamp((base[0] + (1.0F - base[0]) * light_mix) * dark_scale, 0.0F, 1.0F),
            std::clamp((base[1] + (1.0F - base[1]) * light_mix) * dark_scale, 0.0F, 1.0F),
            std::clamp((base[2] + (1.0F - base[2]) * light_mix) * dark_scale, 0.0F, 1.0F), alpha};
    };
    switch (type) {
    case ZoningDesignationType::Residential: return tint({0.10F, 0.72F, 0.28F});
    case ZoningDesignationType::Commercial: return tint({0.08F, 0.42F, 0.92F});
    case ZoningDesignationType::Industrial: return tint({0.96F, 0.70F, 0.06F});
    case ZoningDesignationType::Office: return tint({0.56F, 0.22F, 0.88F});
    case ZoningDesignationType::Mixed: return tint({0.18F, 0.66F, 0.58F});
    case ZoningDesignationType::Auto: return tint({0.12F, 0.72F, 0.74F});
    case ZoningDesignationType::Civic: return tint({0.28F, 0.58F, 0.96F});
    case ZoningDesignationType::NoDevelopment: return {0.82F, 0.20F, 0.24F, preview ? 0.52F : 0.36F};
    case ZoningDesignationType::Unrestricted: return {0.46F, 0.47F, 0.49F, preview ? 0.46F : 0.24F};
    }
    return {0.46F, 0.47F, 0.49F, 0.24F};
}

metroplex::graphics::RoadRenderMesh zoning_overlay_mesh(
    std::span<const metroplex::land_use::ZoningDesignation> designations,
    std::span<const metroplex::land_use::ZoningRect> available_cells,
    std::span<const metroplex::land_use::ZoningRect> preview_cells,
    metroplex::land_use::ZoningDesignationType preview_type,
    std::int32_t preview_density,
    bool show_cell_boundaries,
    const metroplex::terrain::TerrainHeightfield* terrain, bool parallel,
    std::span<const land_use::ZoningRect> road_exclusions) {
    metroplex::graphics::RoadRenderMesh mesh;
    // Passive hover has no rectangles: avoid indexing every road for a mesh
    // that cannot emit geometry.
    if (designations.empty() && available_cells.empty() && preview_cells.empty()) return mesh;
    std::optional<metroplex::terrain::TerrainHeightfield::RenderSampler> height_sampler;
    if (terrain) height_sampler.emplace(*terrain);
    const auto rectangle_count = available_cells.size() + designations.size() + preview_cells.size();
    if (parallel && rectangle_count >= 4096U) {
        constexpr std::size_t workers=4;
        std::array<std::future<metroplex::graphics::RoadRenderMesh>,workers> jobs;
        const auto slice = [](auto values, std::size_t begin, std::size_t end, std::size_t offset) {
            const auto first=begin>offset?std::min(begin-offset,values.size()):0;
            const auto last=end>offset?std::min(end-offset,values.size()):0;
            return values.subspan(first,last-first);
        };
        for (std::size_t i=0; i<workers; ++i) {
            const auto begin=rectangle_count*i/workers, end=rectangle_count*(i+1)/workers;
            // Each job owns its sampler and mesh. Terrain is read-only until
            // all jobs join; merging in input order preserves alpha layering.
            jobs[i]=std::async(std::launch::async, [=] {
                return zoning_overlay_mesh(slice(designations,begin,end,available_cells.size()),
                    slice(available_cells,begin,end,0),
                    slice(preview_cells,begin,end,available_cells.size()+designations.size()),
                    preview_type,preview_density,show_cell_boundaries,terrain,false,road_exclusions);
            });
        }
        mesh.vertices.reserve(rectangle_count*4U); mesh.indices.reserve(rectangle_count*6U);
        for (auto& job : jobs) {
            auto part=job.get(); const auto offset=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
            for (auto index : part.indices) mesh.indices.push_back(index+offset);
        }
        return mesh;
    }
    mesh.vertices.reserve(rectangle_count * 4U);
    mesh.indices.reserve(rectangle_count * 6U);
    // Broad phase prevents a complete-city road scan for every painted cell.
    std::map<std::pair<int,int>,std::vector<std::size_t>> road_buckets;
    std::vector<std::size_t> broad_roads;
    constexpr double bucket_size = 32.0;
    for (std::size_t i=0;i<road_exclusions.size();++i) {
        const auto bounds=land_use::zoning_rect_bounds(road_exclusions[i]);
        const int x0=static_cast<int>(std::floor(bounds.minimum_x/bucket_size));
        const int z0=static_cast<int>(std::floor(bounds.minimum_z/bucket_size));
        const int x1=static_cast<int>(std::floor(bounds.maximum_x/bucket_size));
        const int z1=static_cast<int>(std::floor(bounds.maximum_z/bucket_size));
        if (double(x1-x0+1)*double(z1-z0+1)>4096) { broad_roads.push_back(i); continue; }
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x) road_buckets[{x,z}].push_back(i);
    }
    const auto append_rect = [&](const metroplex::land_use::ZoningRect& raw_area,
        metroplex::land_use::ZoningDesignationType type, std::int32_t density, int layer) {
        auto area = raw_area;
        if (area.minimum_x > area.maximum_x) std::swap(area.minimum_x, area.maximum_x);
        if (area.minimum_z > area.maximum_z) std::swap(area.minimum_z, area.maximum_z);
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return;
        const auto inset = show_cell_boundaries ? std::min({0.055, (area.maximum_x - area.minimum_x) * 0.12,
            (area.maximum_z - area.minimum_z) * 0.12}) : 0.0;
        area.minimum_x += inset; area.minimum_z += inset;
        area.maximum_x -= inset; area.maximum_z -= inset;
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return;
        const auto corners = metroplex::land_use::zoning_rect_corners(area);
        const auto color = layer == 0 ? std::array<float, 4>{0.46F, 0.47F, 0.49F, 0.22F} :
            zoning_color(type, density, layer == 2);
        const auto height = [&height_sampler, layer](double x, double z) {
            const auto ground = height_sampler ? static_cast<double>(height_sampler->sample(x, z)) : 0.0;
            // A centimetre was below visible terrain and parcel surfaces at
            // oblique camera angles. Keep each information layer clearly above
            // the ground and give painted/hovered cells their own depth.
            return static_cast<float>(ground + (layer == 0 ? 0.10 : layer == 1 ? 0.13 : 0.16));
        };
        std::vector<ZonePolygon> pieces{ZonePolygon(corners.begin(),corners.end())};
        const auto bounds=land_use::zoning_rect_bounds(area);
        auto candidates=broad_roads;
        const int x0=static_cast<int>(std::floor(bounds.minimum_x/bucket_size));
        const int z0=static_cast<int>(std::floor(bounds.minimum_z/bucket_size));
        const int x1=static_cast<int>(std::floor(bounds.maximum_x/bucket_size));
        const int z1=static_cast<int>(std::floor(bounds.maximum_z/bucket_size));
        if (double(x1-x0+1)*double(z1-z0+1)>4096) {
            candidates.resize(road_exclusions.size());
            for(std::size_t i=0;i<candidates.size();++i)candidates[i]=i;
        } else for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x) {
            const auto found=road_buckets.find({x,z});
            if(found!=road_buckets.end())candidates.insert(candidates.end(),found->second.begin(),found->second.end());
        }
        std::sort(candidates.begin(),candidates.end());
        candidates.erase(std::unique(candidates.begin(),candidates.end()),candidates.end());
        for(const auto index:candidates) {
            const auto exclusion_bounds=land_use::zoning_rect_bounds(road_exclusions[index]);
            if(exclusion_bounds.maximum_x<=bounds.minimum_x || exclusion_bounds.minimum_x>=bounds.maximum_x ||
                exclusion_bounds.maximum_z<=bounds.minimum_z || exclusion_bounds.minimum_z>=bounds.maximum_z)continue;
            const auto edges=land_use::zoning_rect_corners(road_exclusions[index]);
            std::vector<ZonePolygon> remaining;
            for(auto piece:pieces) {
                for(std::size_t edge=0;edge<4 && piece.size()>=3;++edge) {
                    auto outside=zone_half_plane(piece,edges[edge],edges[(edge+1)%4],false);
                    if(outside.size()>=3)remaining.push_back(std::move(outside));
                    piece=zone_half_plane(piece,edges[edge],edges[(edge+1)%4],true);
                }
            }
            pieces=std::move(remaining);
            if(pieces.empty())break;
        }
        for(const auto& piece:pieces) {
            double area_twice=0;
            for(std::size_t i=0;i<piece.size();++i) {
                const auto a=piece[i], b=piece[(i+1)%piece.size()];
                area_twice+=a.x*b.z-a.z*b.x;
            }
            if(std::abs(area_twice)<1e-9)continue;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto corner:piece)mesh.vertices.push_back({
                {static_cast<float>(corner.x),height(corner.x,corner.z),static_cast<float>(corner.z)},
                {color[0],color[1],color[2],color[3]}});
            for(std::uint32_t i=1;i+1<piece.size();++i)
                mesh.indices.insert(mesh.indices.end(),{base,base+i,base+i+1});
        }
    };
    // Draw the very same non-overlapping cells that selection uses. Merging
    // road-rotated squares inside world-axis buckets fabricated overlapping
    // rectangles around bends and made the unhovered grid look like static.
    for (const auto& cell : available_cells)
        append_rect(cell, metroplex::land_use::ZoningDesignationType::Unrestricted, 0, 0);
    for (const auto& designation : designations)
        append_rect(designation.area,
            designation.type == metroplex::land_use::ZoningDesignationType::Auto ?
                designation.resolved_type : designation.type, designation.priority, 1);
    for (const auto& cell : preview_cells) append_rect(cell, preview_type, preview_density, 2);
    return mesh;
}

namespace {
using Clock = std::chrono::steady_clock;
double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
}
struct AsyncZoningOverlay::State {
    struct Input {
        ZoningOverlayKey key;
        std::uint64_t epoch;
        std::vector<land_use::ZoningDesignation> designations;
        std::vector<land_use::ZoningRect> available;
        std::vector<land_use::ZoningRect> roads;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    };
    struct Output {
        RoadRenderMesh mesh;
        std::uint64_t epoch;
        std::size_t cells;
        double ms;
    };
    std::optional<ZoningOverlayKey> key;
    std::uint64_t epoch = 0;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::unique_ptr<Input> queued;
    std::future<Output> running;
    AsyncZoningOverlayMetrics metrics;
    jobs::JobSystem worker{1}; // Join before inputs/future destruction.
};
AsyncZoningOverlay::AsyncZoningOverlay() : state_(std::make_unique<State>()) {}
AsyncZoningOverlay::~AsyncZoningOverlay() = default;
const AsyncZoningOverlayMetrics& AsyncZoningOverlay::metrics() const noexcept { return state_->metrics; }
bool AsyncZoningOverlay::request(ZoningOverlayKey key,
    std::span<const land_use::ZoningDesignation> designations,
    std::span<const land_use::ZoningRect> available, const terrain::TerrainHeightfield& terrain,
    std::span<const land_use::ZoningRect> road_exclusions) {
    auto& state = *state_;
    if (state.key == key) return false;
    const auto start = Clock::now();
    if (!state.key || state.key->terrain != key.terrain)
        state.terrain = terrain.render_world_snapshot();
    state.key = key;
    ++state.epoch;
    if (state.queued) ++state.metrics.coalesced;
    state.queued = std::make_unique<State::Input>(State::Input{key, state.epoch,
        {designations.begin(), designations.end()}, {available.begin(), available.end()},
        {road_exclusions.begin(),road_exclusions.end()}, state.terrain});
    state.metrics.queued = 1;
    const auto ms = elapsed_ms(start);
    state.metrics.snapshot_ms += ms;
    state.metrics.max_snapshot_ms = std::max(state.metrics.max_snapshot_ms, ms);
    launch();
    return true;
}
void AsyncZoningOverlay::launch() {
    auto& state = *state_;
    if (state.running.valid() || !state.queued) return;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [input = std::move(state.queued)] {
            const auto start = Clock::now();
            auto mesh = zoning_overlay_mesh(input->designations, input->available, {},
                land_use::ZoningDesignationType::Unrestricted, 0, input->key.boundaries, input->terrain.get(),true,input->roads);
            return State::Output{std::move(mesh), input->epoch,
                input->available.size() + input->designations.size(), elapsed_ms(start)};
        });
    state.running = task->get_future();
    state.worker.submit_named("zoning overlay", [task] { (*task)(); });
    ++state.metrics.submitted;
    state.metrics.running = 1;
    state.metrics.queued = 0;
}
bool AsyncZoningOverlay::ready() const {
    return state_->running.valid() &&
        state_->running.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
}
std::optional<RoadRenderMesh> AsyncZoningOverlay::poll() {
    if (!ready()) return {};
    auto& state = *state_;
    auto output = state.running.get();
    state.metrics.running = 0;
    state.metrics.worker_ms += output.ms;
    state.metrics.max_worker_ms = std::max(state.metrics.max_worker_ms, output.ms);
    const bool valid = state.key && output.epoch == state.epoch;
    if (valid) {
        ++state.metrics.completed;
        state.metrics.last_cells = output.cells;
    } else ++state.metrics.discarded;
    launch();
    if (valid) return std::move(output.mesh);
    return {};
}
void AsyncZoningOverlay::invalidate() {
    ++state_->epoch;
    state_->key.reset();
    state_->terrain.reset();
    state_->queued.reset();
    state_->metrics.queued = 0;
}

} // namespace metroplex::graphics
