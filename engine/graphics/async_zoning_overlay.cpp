#include "engine/graphics/async_zoning_overlay.h"
#include "engine/jobs/job_system.h"
#include <algorithm>
#include <chrono>
#include <future>

namespace metroplex::graphics {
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
    const metroplex::terrain::TerrainHeightfield* terrain, bool parallel) {
    metroplex::graphics::RoadRenderMesh mesh;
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
                    preview_type,preview_density,show_cell_boundaries,terrain,false);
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
    const auto append_rect = [&mesh, &height_sampler, show_cell_boundaries](const metroplex::land_use::ZoningRect& raw_area,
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
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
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
        for (const auto corner : corners) mesh.vertices.push_back({
            {static_cast<float>(corner.x), height(corner.x, corner.z), static_cast<float>(corner.z)},
            {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };
    // Draw the very same non-overlapping cells that selection uses. Merging
    // road-rotated squares inside world-axis buckets fabricated overlapping
    // rectangles around bends and made the unhovered grid look like static.
    for (const auto& cell : available_cells)
        append_rect(cell, metroplex::land_use::ZoningDesignationType::Unrestricted, 0, 0);
    for (const auto& designation : designations)
        append_rect(designation.area, designation.type, designation.priority, 1);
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
    std::span<const land_use::ZoningRect> available, const terrain::TerrainHeightfield& terrain) {
    auto& state = *state_;
    if (state.key == key) return false;
    const auto start = Clock::now();
    if (!state.key || state.key->terrain != key.terrain)
        state.terrain = terrain.render_world_snapshot();
    state.key = key;
    ++state.epoch;
    if (state.queued) ++state.metrics.coalesced;
    state.queued = std::make_unique<State::Input>(State::Input{key, state.epoch,
        {designations.begin(), designations.end()}, {available.begin(), available.end()}, state.terrain});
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
                land_use::ZoningDesignationType::Unrestricted, 0, input->key.boundaries, input->terrain.get());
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
