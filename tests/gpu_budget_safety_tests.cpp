#include "engine/graphics/visual_tuning.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool valid, const char* message) { if (!valid) throw std::runtime_error(message); }
}
int main() {
    using namespace metroplex;
    try {
        graphics::VisualTuningValues tuning;
        // Max / photo keep a 100 ms ceiling instead of "unlimited".
        require(tuning.set("renderPurpose", 5.0F), "renderPurpose rejected");
        const auto max_tuning = graphics::visual_tuning_for_purpose(tuning);
        require(max_tuning.get(graphics::VisualTuningId::GpuTimeBudgetMs) == 100.0F,
            "Max purpose lost its safety ceiling");
        // Frames of seconds (clamped to 250 ms) must step the quality down within a few frames.
        graphics::VisualGpuBudgetController ceiling;
        for (unsigned frame = 0; frame < 12U; ++frame) ceiling.observe(5000.0F, 100.0F);
        require(ceiling.status(max_tuning).tier == 3U, "extreme frames did not reach the lowest tier quickly");
        // A normal Max frame well under the ceiling keeps full quality.
        graphics::VisualGpuBudgetController calm;
        for (unsigned frame = 0; frame < 400U; ++frame) calm.observe(79.0F, 100.0F);
        require(calm.status(max_tuning).tier == 0U, "a 79 ms Max frame lowered quality");
        // The ordinary 16 ms budget still ignores isolated huge frames (streaming hitches).
        auto normal_tuning = graphics::visual_tuning_for_purpose(tuning);
        (void)normal_tuning.set(graphics::VisualTuningId::GpuTimeBudgetMs, 16.0F);
        graphics::VisualGpuBudgetController hitch;
        for (unsigned frame = 0; frame < 30U; ++frame) hitch.observe(14.0F, 16.0F);
        for (unsigned frame = 0; frame < 3U; ++frame) hitch.observe(400.0F, 16.0F);
        require(hitch.status(normal_tuning).tier == 0U, "streaming hitches lowered quality under the normal budget");
        std::cout << "gpu budget safety tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "gpu budget safety test failed: " << error.what() << '\n';
        return 1;
    }
}
