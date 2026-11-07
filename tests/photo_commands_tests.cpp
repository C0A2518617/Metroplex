#include "engine/app/photo_commands.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}

int main() {
    try {
        using namespace metroplex;
        bool enabled = false, autofocus = true;
        std::array<float, 2> cursor{.5F, .5F};
        float depth = 250, range = 50, blur = 1, grade = 1;
        double hour = 8;
        std::optional<float> forced;
        graphics::WeatherState weather = graphics::WeatherState::Clear;
        graphics::RoadCamera camera{};
        app::PhotoCommandContext state{enabled, false, autofocus, cursor, depth, range, blur, grade, hour, forced, weather, camera};
        const auto send = [&](const char* json) {
            auto parsed = ui::validate_web_message(json);
            require(parsed.accepted && parsed.command.has_value(), "photo fixture did not pass native validation");
            return app::dispatch_photo_command(*parsed.command, state);
        };
        const double initial_yaw = camera.yaw;
        require(send(R"({"type":"photoCamera","key":"yaw","value":135})").handled && camera.yaw == initial_yaw,
            "camera changed outside photo mode");
        require(send(R"({"type":"photoMode","enabled":true})").handled && enabled, "photo mode command not routed");
        const auto moved = send(R"({"type":"photoCamera","key":"yaw","value":135})");
        require(moved.camera_changed && !moved.weather_changed && camera.allow_horizon &&
            std::abs(camera.yaw - 2.356194490192345) < 1e-12, "camera degree conversion or invalidation effect changed");
        state.train_cab_view = true;
        require(!send(R"({"type":"photoCamera","key":"height","value":999})").camera_changed,
            "photo camera overrode active train cab");
        state.train_cab_view = false;
        require(send(R"({"type":"photoFocus","u":0.25,"v":0.7})").handled &&
            cursor[0] == .25F && cursor[1] == .7F, "focus cursor command changed");
        (void)send(R"({"type":"photoSettings","autofocus":false,"depth":345,"range":72,"blur":0.65,"grade":0.4})");
        require(!autofocus && depth == 345 && range == 72 && blur == .65F && grade == .4F, "lens settings not applied together");
        (void)send(R"({"type":"photoTime","minutes":337,"running":false})");
        require(forced && *forced == static_cast<float>(337.0 / 60.0) && hour == *forced, "fixed photo time diverged from solar clock");
        (void)send(R"({"type":"photoTime","minutes":600,"running":true})");
        require(!forced && hour == 10, "photo clock did not resume");
        const auto rain = send(R"({"type":"photoWeather","weather":"Rain"})");
        require(rain.weather_changed && !rain.camera_changed && weather == graphics::WeatherState::Rain,
            "weather was not marked for renderer application");
        const auto snow = send(R"({"type":"photoWeather","weather":"Snow"})");
        require(snow.weather_changed && weather == graphics::WeatherState::Snow, "snow was not routed to renderer");
        (void)send(R"({"type":"photoDetail","enabled":true})");
        require(camera.high_resolution, "photo detail selection lost");
        require(!send(R"({"type":"ready"})").handled, "unrelated command consumed by photo router");
        std::cout << "photo command contracts passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
