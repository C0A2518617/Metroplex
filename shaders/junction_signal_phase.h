#ifndef METROPLEX_JUNCTION_SIGNAL_PHASE_H
#define METROPLEX_JUNCTION_SIGNAL_PHASE_H

// One phase contract for both vehicle admission and visible LED aspects.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
#define JS_FUNCTION inline constexpr
#define JS_TIME double
#define JS_UINT std::uint32_t
#else
#define JS_FUNCTION
#define JS_TIME float
#define JS_UINT uint
#endif

static const JS_TIME junction_signal_cycle_seconds = 80.0;
static const JS_UINT junction_signal_material_marker = 0x4a530000U;
static const JS_UINT junction_signal_priority_bit = 1U << 8U;

// 0 red, 1 amber, 2 green. The opposing pair and pedestrian entries are
// mutually exclusive; actor reservations also protect bodies clearing a node.
JS_FUNCTION JS_UINT junction_signal_vehicle_stage(JS_TIME phase, bool priority) {
    if (!priority) phase -= 29.0;
    if (phase >= 0.0 && phase < 24.0) return 2U;
    if (phase >= 24.0 && phase < 27.0) return 1U;
    return 0U;
}

// Pedestrian state: 0 red, 1 flashing green (clearance), 2 steady green.
// Keep the established eight-second entry window and fourteen-second clearance.
JS_FUNCTION JS_UINT junction_signal_pedestrian_stage(JS_TIME phase) {
    if (phase >= 58.0 && phase < 66.0) return 2U;
    if (phase >= 66.0 && phase < 72.0) return 1U;
    return 0U;
}

JS_FUNCTION bool junction_signal_pedestrian_entry(JS_TIME phase) {
    return junction_signal_pedestrian_stage(phase) == 2U;
}

JS_FUNCTION bool junction_signal_pedestrian_green_lit(JS_TIME phase) {
    const JS_UINT stage = junction_signal_pedestrian_stage(phase);
    // One simulated second per flash, equal on/off halves. Cast only inside
    // the bounded clearance interval, for identical C++ and HLSL behavior.
    return stage == 2U || (stage == 1U &&
        (JS_UINT((phase - 66.0) * 2.0) % 2U) == 0U);
}

#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#undef JS_FUNCTION
#undef JS_TIME
#undef JS_UINT
#endif
