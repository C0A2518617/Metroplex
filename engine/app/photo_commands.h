#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/weather_visual.h"
#include "engine/ui/web_message_contract.h"

#include <array>
#include <optional>

namespace metroplex::app {

// References to the existing authoritative presentation state, borrowed for one
// validated command. No renderer, platform host or persistent state is owned here.
struct PhotoCommandContext {
    bool& enabled;
    bool train_cab_view;
    bool& autofocus;
    std::array<float, 2>& cursor_uv;
    float& manual_depth;
    float& sharp_range;
    float& blur;
    float& grade;
    double& solar_hour;
    std::optional<float>& forced_hour;
    graphics::WeatherState& weather;
    graphics::RoadCamera& camera;
};

struct PhotoCommandEffects {
    bool handled = false;
    bool weather_changed = false;
    // The caller sanitizes against its viewport-dependent height limit, stops
    // camera inertia and invalidates its render/preview caches in that order.
    bool camera_changed = false;
};

[[nodiscard]] PhotoCommandEffects dispatch_photo_command(
    const ui::ValidatedWebCommand& command, PhotoCommandContext state);

} // namespace metroplex::app
