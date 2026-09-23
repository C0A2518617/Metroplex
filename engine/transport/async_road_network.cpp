#include "engine/transport/async_road_network.h"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <stdexcept>

namespace metroplex::transport {
struct AsyncRoadNetworkCompiler::State {
    struct Request {
        RoadNetworkSourcePersistentState roads;
        corridor::CorridorSaveState corridors;
        std::uint64_t generation = 0, epoch = 0;
    };
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::optional<Request> pending;
    std::optional<RoadCompileResult> ready;
    std::uint64_t epoch = 0;
    bool active = false, stopping = false;
    std::thread worker;

    State() : worker([this] { run(); }) {}
    ~State() {
        { std::scoped_lock lock(mutex); stopping = true; pending.reset(); }
        cv.notify_one();
        worker.join();
    }
    void run() {
        RoadNetworkCompileWorkspace workspace;
        for (;;) {
            Request request;
            {
                std::unique_lock lock(mutex);
                cv.wait(lock, [&] { return stopping || pending.has_value(); });
                if (stopping) return;
                request = std::move(*pending); pending.reset(); active = true;
            }
            RoadCompileResult result;
            result.generation = request.generation;
            const auto started = std::chrono::steady_clock::now();
            try {
                RoadNetworkSource source;
                corridor::CorridorRuntimeState corridors;
                if (!source.restore_persistent_state(request.roads, &result.error) ||
                    !corridors.restore(request.corridors, source, {}, &result.error))
                    throw std::runtime_error(result.error);
                result.network = RoadNetwork::compile_with_corridors(source, corridors.bindings(), nullptr, &workspace);
            } catch (const std::exception& error) { result.error = error.what(); }
            result.build_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            {
                std::scoped_lock lock(mutex);
                active = false;
                if (!stopping && request.epoch == epoch) ready = std::move(result);
            }
        }
    }
};
AsyncRoadNetworkCompiler::AsyncRoadNetworkCompiler() : state_(std::make_unique<State>()) {}
AsyncRoadNetworkCompiler::~AsyncRoadNetworkCompiler() = default;
void AsyncRoadNetworkCompiler::request(RoadNetworkSourcePersistentState roads,
    corridor::CorridorSaveState corridors, std::uint64_t generation) {
    {
        std::scoped_lock lock(state_->mutex);
        ++state_->epoch;
        state_->ready.reset();
        state_->pending = State::Request{std::move(roads), std::move(corridors), generation, state_->epoch};
    }
    state_->cv.notify_one();
}
void AsyncRoadNetworkCompiler::invalidate() {
    std::scoped_lock lock(state_->mutex);
    ++state_->epoch; state_->pending.reset(); state_->ready.reset();
}
bool AsyncRoadNetworkCompiler::busy() const {
    std::scoped_lock lock(state_->mutex);
    return state_->active || state_->pending.has_value();
}
std::optional<RoadCompileResult> AsyncRoadNetworkCompiler::poll() {
    std::scoped_lock lock(state_->mutex);
    auto result = std::move(state_->ready); state_->ready.reset(); return result;
}
}
