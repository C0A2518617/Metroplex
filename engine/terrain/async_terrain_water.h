#pragma once

#include "engine/terrain/water_geography.h"

#include <chrono>
#include <future>
#include <memory>
#include <utility>
#include <vector>

namespace metroplex::terrain {

// Main-thread owned. The worker only touches its private terrain and system copies.
// Integration must apply dependent cache updates whenever publication changes.
class AsyncTerrainWater {
public:
    struct State {
        HydrologySystem hydrology;
        WaterGeographySnapshot water;
    };

    explicit AsyncTerrainWater(State initial) : current_(std::move(initial)) {}
    AsyncTerrainWater(const AsyncTerrainWater&) = delete;
    AsyncTerrainWater& operator=(const AsyncTerrainWater&) = delete;

    const State& get_for_render() const noexcept { return current_; }

    // Return true if a new result was published. A stale result is discarded;
    // a replacement is started against the current input without blocking.
    bool poll(const TerrainHeightfield& terrain) {
        reap_retired();
        if (!job_.valid() || job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        auto result = job_.get();
        if (result.checksum != terrain.water_input_checksum()) {
            // This checksum also detects writes through retained page references
            // without a render-content notification. Such a retry must bypass
            // the render cache, otherwise it can repeatedly submit stale input.
            start_job(terrain, std::move(result.changed), true);
            return false;
        }
        current_ = std::move(result.state);
        ++publication_;
        return true;
    }

    // The caller can compare publication() before and after this call to apply
    // its main-thread cache updates, including on synchronous fallback.
    const State& get_for_logic(const TerrainHeightfield& terrain) {
        reap_retired();
        if (!job_.valid()) return current_;
        auto result = job_.get();
        if (result.checksum != terrain.water_input_checksum()) {
            auto hydrology = current_.hydrology;
            const auto& hydro = hydrology.rebuild_after_terrain_edit(terrain, result.changed);
            auto water = WaterGeographySnapshot::build(terrain, hydro);
            result.state = State{std::move(hydrology), std::move(water)};
        }
        current_ = std::move(result.state);
        ++publication_;
        return current_;
    }

    void start(const TerrainHeightfield& terrain, std::vector<TerrainPageCoord> changed) {
        start_job(terrain, std::move(changed), false);
    }

    // Invalidation never publishes an obsolete job. Futures remain owned until
    // they finish (and are joined at destruction).
    void invalidate() {
        if (job_.valid()) retired_.push_back(std::move(job_));
        reap_retired();
    }
    std::uint64_t publication() const noexcept { return publication_; }
    double input_copy_ms() const noexcept { return input_copy_ms_; }

private:
    void start_job(const TerrainHeightfield& terrain, std::vector<TerrainPageCoord> changed,
        bool fresh_snapshot) {
        // Keep invalidated workers alive without waiting for them here.
        if (job_.valid()) retired_.push_back(std::move(job_));
        reap_retired();
        const auto copy_start = std::chrono::steady_clock::now();
        std::shared_ptr<const TerrainHeightfield> input = fresh_snapshot ?
            std::make_shared<TerrainHeightfield>(terrain) : terrain.render_world_snapshot();
        const auto checksum = input->water_input_checksum();
        auto base = current_.hydrology;
        input_copy_ms_ = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - copy_start).count();
        job_ = std::async(std::launch::async,
            [input = std::move(input), checksum, base = std::move(base), changed = std::move(changed)]() mutable {
                const auto& hydro = base.rebuild_after_terrain_edit(*input, changed);
                auto water = WaterGeographySnapshot::build(*input, hydro);
                return Result{State{std::move(base), std::move(water)}, checksum, std::move(changed)};
            });
    }

    struct Result {
        State state;
        std::uint64_t checksum;
        std::vector<TerrainPageCoord> changed;
    };
    void reap_retired() {
        for (auto it = retired_.begin(); it != retired_.end();) {
            if (it->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                (void)it->get();
                it = retired_.erase(it);
            } else ++it;
        }
    }
    State current_;
    std::future<Result> job_;
    std::vector<std::future<Result>> retired_;
    std::uint64_t publication_ = 0;
    double input_copy_ms_ = 0.0;
};

} // namespace metroplex::terrain
