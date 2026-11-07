#include "engine/app/photo_commands.h"

namespace metroplex::app {

PhotoCommandEffects dispatch_photo_command(const ui::ValidatedWebCommand& command, PhotoCommandContext state) {
    const auto type = command.string("type");
    if (!type) return {};
    if (*type == "photoMode") {
        state.enabled = command.boolean("enabled").value_or(false);
    } else if (*type == "photoFocus") {
        state.cursor_uv = {static_cast<float>(*command.number("u")), static_cast<float>(*command.number("v"))};
    } else if (*type == "photoSettings") {
        state.autofocus = *command.boolean("autofocus");
        state.manual_depth = static_cast<float>(*command.number("depth"));
        state.sharp_range = static_cast<float>(*command.number("range"));
        state.blur = static_cast<float>(*command.number("blur"));
        state.grade = static_cast<float>(*command.number("grade"));
    } else if (*type == "photoTime") {
        const auto hour = static_cast<float>(*command.number("minutes") / 60.0);
        state.solar_hour = hour;
        if (*command.boolean("running")) state.forced_hour.reset();
        else state.forced_hour = hour;
    } else if (*type == "photoWeather") {
        const auto weather = *command.string("weather");
        state.weather = weather == "Snow" ? graphics::WeatherState::Snow :
            weather == "Rain" ? graphics::WeatherState::Rain : graphics::WeatherState::Clear;
        return {.handled = true, .weather_changed = true};
    } else if (*type == "photoDetail") {
        state.camera.high_resolution = *command.boolean("enabled");
    } else if (*type == "photoCamera") {
        if (!state.enabled || state.train_cab_view) return {.handled = true};
        const auto key = *command.string("key");
        const auto value = *command.number("value");
        constexpr double radians_per_degree = 0.017453292519943295;
        state.camera.allow_horizon = true;
        if (key == "fov") state.camera.vertical_fov = value * radians_per_degree;
        else if (key == "yaw") state.camera.yaw = value * radians_per_degree;
        else if (key == "pitch") state.camera.pitch = value * radians_per_degree;
        else if (key == "height") state.camera.world_height = value;
        return {.handled = true, .camera_changed = true};
    } else {
        return {};
    }
    return {.handled = true};
}

} // namespace metroplex::app
