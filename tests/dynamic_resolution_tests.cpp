#include "engine/graphics/dynamic_resolution.h"

#include <cstdlib>
#include <iostream>

using metroplex::graphics::DynamicResolutionController;

namespace {
int failures = 0;
void check(bool value, const char* expression, int line) {
    if (!value) { std::cerr << "dynamic resolution test failed at line " << line << ": " << expression << '\n'; ++failures; }
}
#define CHECK(x) check((x), #x, __LINE__)

// Feeds a constant GPU cost for the given number of 16.7 ms frames.
float feed(DynamicResolutionController& controller, std::uint32_t frames, float gpu_ms, float target_ms) {
    for (std::uint32_t i = 0; i < frames; ++i) controller.observe(gpu_ms, target_ms, .5F, 1.F, 0.F, 1000.F / 60.F);
    return controller.scale();
}
}  // namespace

int main() {
    const float target = 16.F;
    {   // A scene that is a little too heavy lowers the scale.
        DynamicResolutionController controller;
        CHECK(feed(controller, 600U, 30.F, target) < 1.F);
    }
    {   // An extremely heavy scene (hundreds of milliseconds per frame) must also lower the scale. Samples above
        // the old 250 ms cut-off used to be discarded, so such a scene never adapted at all.
        DynamicResolutionController controller;
        CHECK(feed(controller, 600U, 280.F, target) < .8F);
    }
    {   // An old preset and sustained overload still respect the 65% floor.
        DynamicResolutionController controller;
        const float scale = feed(controller, 6000U, 280.F, target);
        CHECK(scale == DynamicResolutionController::minimum_scale);
    }
    {   // A higher user-configured floor also applies under heavy load.
        DynamicResolutionController controller;
        for (unsigned i = 0; i < 6000U; ++i) controller.observe(280.F, target, .8F, 1.F);
        CHECK(controller.scale() == .8F);
    }
    {   // A single stall far beyond anything a loaded frame takes is not a load measurement.
        DynamicResolutionController controller;
        feed(controller, 300U, 10.F, target);
        const float before = controller.scale();
        controller.observe(5000.F, target, .5F, 1.F, 0.F, 1000.F / 60.F);
        CHECK(controller.scale() == before);
    }
    std::cout << "metroplex_dynamic_resolution_tests: " << failures << " failure(s)\n";
    return failures ? 1 : 0;
}
