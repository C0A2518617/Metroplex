#pragma once
#include "engine/corridor/corridor_save.h"
#include <memory>
#include <optional>

namespace metroplex::transport {
struct RoadCompileResult {
    std::uint64_t generation = 0;
    RoadNetwork network;
    double build_ms = 0;
    std::string error;
};

// One active compile and one latest request. All source records and corridor
// definitions are immutable owned copies; no game-thread pointers cross over.
class AsyncRoadNetworkCompiler {
public:
    AsyncRoadNetworkCompiler();
    ~AsyncRoadNetworkCompiler();
    AsyncRoadNetworkCompiler(const AsyncRoadNetworkCompiler&) = delete;
    AsyncRoadNetworkCompiler& operator=(const AsyncRoadNetworkCompiler&) = delete;
    void request(RoadNetworkSourcePersistentState roads, corridor::CorridorSaveState corridors,
        std::uint64_t generation);
    void invalidate();
    [[nodiscard]] bool busy() const;
    [[nodiscard]] std::optional<RoadCompileResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
