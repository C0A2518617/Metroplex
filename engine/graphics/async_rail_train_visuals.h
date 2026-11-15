#pragma once

#include "engine/graphics/rail_render.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace metroplex::graphics {

struct AsyncRailTrainRequest {
    std::shared_ptr<const rail::RailNetwork> network;
    std::shared_ptr<const rail::RailVehicleRuntime> runtime;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    RoadRenderBounds bounds{};
    rail::RailServiceId authored_service = 0U;
    rail::RailServiceId hidden_service = 0U;
    std::uint32_t hidden_trainset = ~0U;
    double interpolation = 1.0;
    rail::RailServiceId selected_service = 0U;
    std::uint32_t selected_trainset = ~0U;
    rail::RailServiceId hovered_service = 0U;
    std::uint32_t hovered_trainset = ~0U;
    RoadCamera camera{};
    bool manage_stations = false;
};

struct AsyncRailTrainResult {
    RoadRenderMesh mesh;
    std::vector<IndividualVisualRange> ambient_people;
    std::uint64_t epoch = 0U;
};

// Single-worker latest-wins builder for generic rail train visuals. The worker
// reads immutable network/runtime/terrain snapshots so the main thread avoids
// blocking on multi-millisecond spline and car geometry generation every frame.
class AsyncRailTrainVisuals {
public:
    AsyncRailTrainVisuals() = default;
    ~AsyncRailTrainVisuals() { shutdown(); }
    AsyncRailTrainVisuals(const AsyncRailTrainVisuals&) = delete;
    AsyncRailTrainVisuals& operator=(const AsyncRailTrainVisuals&) = delete;

    void request(const rail::RailNetwork& network,
        const rail::RailVehicleRuntime& runtime,
        const terrain::TerrainHeightfield& terrain_heightfield,
        const RoadRenderBounds& bounds,
        rail::RailServiceId authored_service,
        rail::RailServiceId hidden_service,
        std::uint32_t hidden_trainset,
        double interpolation,
        rail::RailServiceId selected_service,
        std::uint32_t selected_trainset,
        rail::RailServiceId hovered_service,
        std::uint32_t hovered_trainset,
        const RoadCamera& camera,
        bool manage_stations) {
        ensure_started();
        const auto net_hash = network.state_hash();
        const auto edge_count = network.edges().size();
        const auto station_count = network.stations().size();
        const auto service_count = network.services().size();
        if (!cached_network_ || cached_network_hash_ != net_hash ||
            cached_edge_count_ != edge_count || cached_station_count_ != station_count ||
            cached_service_count_ != service_count) {
            cached_network_ = std::make_shared<rail::RailNetwork>(network);
            cached_network_hash_ = net_hash;
            cached_edge_count_ = edge_count;
            cached_station_count_ = station_count;
            cached_service_count_ = service_count;
        }
        if (!cached_terrain_ || cached_terrain_hash_ != terrain_heightfield.render_content_hash()) {
            cached_terrain_ = terrain_heightfield.render_world_snapshot();
            cached_terrain_hash_ = terrain_heightfield.render_content_hash();
        }
        AsyncRailTrainRequest req{};
        req.network = cached_network_;
        req.runtime = runtime.clone_for_render();
        req.terrain = cached_terrain_;
        req.bounds = bounds;
        req.authored_service = authored_service;
        req.hidden_service = hidden_service;
        req.hidden_trainset = hidden_trainset;
        req.interpolation = interpolation;
        req.selected_service = selected_service;
        req.selected_trainset = selected_trainset;
        req.hovered_service = hovered_service;
        req.hovered_trainset = hovered_trainset;
        req.camera = camera;
        req.manage_stations = manage_stations;
        {
            std::lock_guard lock(mutex_);
            pending_ = std::move(req);
            in_flight_.store(true, std::memory_order_release);
        }
        cv_.notify_one();
    }

    [[nodiscard]] bool in_flight() const noexcept {
        return in_flight_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::optional<AsyncRailTrainResult> poll() {
        std::lock_guard lock(mutex_);
        if (!completed_) return std::nullopt;
        auto out = std::move(completed_);
        completed_.reset();
        return out;
    }

    void invalidate() {
        std::lock_guard lock(mutex_);
        ++epoch_;
        pending_.reset();
        completed_.reset();
        in_flight_.store(false, std::memory_order_release);
    }

    void shutdown() noexcept {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
            pending_.reset();
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard lock(mutex_);
        completed_.reset();
        stopping_ = false;
    }

private:
    void ensure_started() {
        if (worker_.joinable()) return;
        worker_ = std::thread([this] { run(); });
    }

    void run() {
        for (;;) {
            AsyncRailTrainRequest job;
            std::uint64_t job_epoch = 0U;
            {
                std::unique_lock lock(mutex_);
                if (!stopping_ && !pending_.has_value()) {
                    in_flight_.store(false, std::memory_order_release);
                }
                cv_.wait(lock, [this] { return stopping_ || pending_.has_value(); });
                if (stopping_) {
                    in_flight_.store(false, std::memory_order_release);
                    return;
                }
                in_flight_.store(true, std::memory_order_release);
                job = std::move(*pending_);
                pending_.reset();
                job_epoch = epoch_;
            }
            if (!job.network || !job.runtime) continue;
            std::vector<IndividualVisualRange> ambient;
            auto mesh = build_rail_service_train_visuals(
                *job.network, *job.runtime, job.terrain.get(), &job.bounds,
                job.authored_service, job.hidden_service, job.hidden_trainset,
                job.interpolation, job.selected_service, job.selected_trainset,
                nullptr, nullptr, job.hovered_service, job.hovered_trainset,
                nullptr, &ambient, &job.camera, job.manage_stations);
            std::lock_guard lock(mutex_);
            if (stopping_ || job_epoch != epoch_) continue;
            completed_ = AsyncRailTrainResult{std::move(mesh), std::move(ambient), job_epoch};
        }
    }

    std::shared_ptr<const rail::RailNetwork> cached_network_;
    std::uint64_t cached_network_hash_ = 0U;
    std::size_t cached_edge_count_ = 0U;
    std::size_t cached_station_count_ = 0U;
    std::size_t cached_service_count_ = 0U;
    std::shared_ptr<const terrain::TerrainHeightfield> cached_terrain_;
    std::uint64_t cached_terrain_hash_ = 0U;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<AsyncRailTrainRequest> pending_;
    std::optional<AsyncRailTrainResult> completed_;
    std::uint64_t epoch_ = 1U;
    bool stopping_ = false;
    std::atomic<bool> in_flight_{false};
};

} // namespace metroplex::graphics
