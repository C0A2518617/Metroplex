#include "engine/graphics/shadow_debounce.h"

#include <cstdlib>
#include <iostream>
#include <initializer_list>

using metroplex::graphics::ShadowDebounce;
using metroplex::graphics::ShadowDebounceDecision;
namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
}

int main() {
    constexpr auto reuse = ShadowDebounceDecision::reuse;
    constexpr auto defer = ShadowDebounceDecision::defer;
    constexpr auto redraw = ShadowDebounceDecision::redraw;
    constexpr auto forced = ShadowDebounceDecision::forced_redraw;
    constexpr unsigned geometry = 1U << 3U, foliage = 1U << 4U, buildings = 1U << 5U;
    ShadowDebounce state;
    require(state.update(0, false, 12, 90) == reuse, "clean cache");
    for (unsigned reason : {geometry, foliage, buildings}) {
        require(state.update(reason, false, 2, 90) == defer, "delayable reason");
        require(state.update(reason, false, 2, 90) == defer, "quiet interval too short");
        require(state.update(reason, false, 2, 90) == redraw, "quiet interval did not expire");
    }
    require(state.update(geometry, false, 2, 90) == defer, "start pending");
    require(state.update(geometry, false, 2, 90) == defer, "first quiet frame");
    require(state.update(buildings, true, 2, 90) == defer, "changed key did not restart");
    require(state.update(buildings, false, 2, 90) == defer, "restart quiet interval too short");
    require(state.update(buildings, false, 2, 90) == redraw, "restart did not expire");
    require(state.update(geometry, false, 12, 3) == defer, "forced start");
    require(state.update(geometry, true, 12, 3) == defer, "forced early 1");
    require(state.update(geometry, true, 12, 3) == defer, "forced early 2");
    require(state.update(geometry, true, 12, 3) == forced, "maximum age not enforced");
    for (unsigned immediate : {1U, 2U, 4U}) {
        require(state.update(geometry, false, 12, 90) == defer, "immediate setup");
        require(state.update(immediate | geometry, true, 12, 90) == redraw, "immediate reason deferred");
        require(!state.pending(), "immediate redraw retained pending state");
    }
    require(state.update(1U, false, 12, 90) == redraw, "cold cache deferred");
    require(state.update(geometry, false, 0, 90) == redraw, "disabled debounce");
    require(state.update(geometry, false, 12, 90) == defer, "reversion setup");
    require(state.update(0, true, 12, 90) == reuse && !state.pending(), "reversion did not cancel");
    require(state.update(geometry, false, 12, 90) == defer, "new episode after reversion");
    std::cout << "shadow debounce transitions passed\n";
}
