#include "engine/graphics/empty_overlay_retention.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>

using metroplex::graphics::EmptyOverlayRetention;
namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
}

int main() {
    EmptyOverlayRetention retention;
    for (std::uint64_t frame = 0; frame < 300; ++frame)
        require(!retention.release_due(false, frame), "nonempty/paused mesh evicted");
    require(!retention.release_due(true, 300), "first empty frame evicted");
    require(!retention.release_due(true, 419), "short hide must retain buffers");
    require(retention.release_due(true, 420), "unchanged empty revision retained forever");
    require(retention.release_due(true, 500), "repeated empty revisions restarted grace");
    require(!retention.release_due(false, 501), "reappearing mesh evicted");
    require(!retention.release_due(true, 502), "second hide reused old deadline");
    require(!retention.release_due(true, 621), "second grace too short");
    require(retention.release_due(true, 622), "second grace did not expire");

    // Two independent frame-slot owners. At a slot's release point the other
    // slot remains retained until its own observation/deadline. The real DX12
    // caller additionally waits on each slot's fence before invoking this.
    std::array<EmptyOverlayRetention, 2> slots;
    std::array<bool, 2> retained{true, true};
    for (std::uint64_t frame = 10; frame <= 131; ++frame) {
        const auto index = static_cast<std::size_t>(frame % slots.size());
        if (slots[index].release_due(true, frame)) retained[index] = false;
        if (frame == 129) require(retained[0] && retained[1], "slot grace shortened");
        if (frame == 130) require(!retained[0] && retained[1], "other slot released early");
    }
    require(!retained[0] && !retained[1], "empty slots not reclaimed");
    require(!slots[0].release_due(false, 132), "slot cannot resume with new geometry");

    EmptyOverlayRetention restarted;
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    require(!restarted.release_due(true, maximum - 2), "first late frame evicted");
    require(!restarted.release_due(true, 0), "serial restart/wrap underflow");
    require(!restarted.release_due(true, 119), "restart lost grace");
    require(restarted.release_due(true, 120), "restart grace never expires");
    restarted = {};
    require(!restarted.release_due(true, 1000), "renderer reset retained old deadline");
    std::cout << "empty overlay retention: active, grace, reappearance, slots, reset passed\n";
}
