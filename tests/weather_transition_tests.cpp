#include "engine/environment/weather_transition.h"
#include "engine/environment/snow_cover.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void close(double actual, double expected, double tolerance, const char* message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
}

int main() {
    try {
        using metroplex::environment::WeatherTransition;
        WeatherTransition dry;
        require(dry.advance(60.0, 0.0), "clear interval rejected");
        require(dry.rain_amount() == 0.0 && dry.surface_wetness() == 0.0,
            "clear weather created rain or moisture");

        // Analytic time constants verify units and asymmetric decay rather
        // than testing implementation statement-by-statement.
        WeatherTransition onset;
        require(onset.advance(5.0, 1.0), "rain onset rejected");
        close(onset.rain_amount(), 1.0 - std::exp(-1.0), 1e-14, "rain time constant wrong");
        close(onset.surface_wetness(), 1.0 - std::exp(-5.0 / 30.0), 1e-14,
            "wetting time constant wrong");
        require(onset.rain_amount() > onset.surface_wetness(), "surface wets instantaneously");

        // Frame partition invariance over dry/rain/partial-rain targets and
        // rising/falling initial states. All held-target intervals share dt.
        double maximum_partition_error = 0.0;
        for (const double target : {0.0, 0.35, 1.0}) {
            for (const double initial : {0.0, 0.6, 1.0}) {
                WeatherTransition whole, split;
                require(whole.reset(initial, initial) && split.reset(initial, initial), "reset failed");
                require(whole.advance(60.0, target), "whole interval rejected");
                for (unsigned frame = 0; frame < 600; ++frame)
                    require(split.advance(0.1, target), "split interval rejected");
                const double rain_error = std::abs(whole.rain_amount() - split.rain_amount());
                const double wet_error = std::abs(whole.surface_wetness() - split.surface_wetness());
                maximum_partition_error = std::max(maximum_partition_error, std::max(rain_error, wet_error));
                require(rain_error < 1e-12 && wet_error < 1e-12, "weather depends on frame partition");
            }
        }

        WeatherTransition aftermath;
        require(aftermath.reset(1.0, 1.0) && aftermath.advance(30.0, 0.0), "drying failed");
        close(aftermath.rain_amount(), std::exp(-6.0), 1e-14, "rain cessation response wrong");
        close(aftermath.surface_wetness(), std::exp(-1.0 / 6.0), 1e-14, "residual wetness missing");
        require(aftermath.surface_wetness() > 0.8 && aftermath.rain_amount() < 0.003,
            "surface moisture disappeared with visible rainfall");
        require(aftermath.advance(3600.0, 0.0) && aftermath.surface_wetness() < 1e-8,
            "surface never dries");

        // Target switches must be continuous and pause cannot advance either
        // channel. A tiny positive timestep creates only a tiny change.
        WeatherTransition change;
        require(change.reset(0.7, 0.8), "continuity fixture rejected");
        require(change.advance(0.0, 0.0), "pause rejected");
        require(change.rain_amount() == 0.7 && change.surface_wetness() == 0.8, "pause changed weather");
        require(change.advance(1e-6, 0.0), "tiny timestep rejected");
        require(change.rain_amount() < 0.7 && change.surface_wetness() < 0.8,
            "tiny timestep lost all response");
        require(std::abs(change.rain_amount() - 0.7) < 2e-7 &&
            std::abs(change.surface_wetness() - 0.8) < 1e-8, "target switch jumped state");

        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double infinity = std::numeric_limits<double>::infinity();
        const double saved_rain = change.rain_amount(), saved_wet = change.surface_wetness();
        for (const double bad_time : {-1.0, nan, infinity})
            require(!change.advance(bad_time, 1.0), "invalid time accepted");
        for (const double bad_target : {nan, infinity})
            require(!change.advance(1.0, bad_target), "invalid target accepted");
        require(!change.reset(0.0, nan) && !change.reset(infinity, 0.0), "invalid reset accepted");
        require(change.rain_amount() == saved_rain && change.surface_wetness() == saved_wet,
            "rejected inputs partially mutated weather");

        WeatherTransition extreme({nan, -1.0, 0.0});
        require(extreme.config().rain_response_seconds == 5.0 &&
            extreme.config().wetting_response_seconds == 30.0 &&
            extreme.config().drying_response_seconds == 180.0, "invalid tau fallback wrong");
        require(extreme.advance(std::numeric_limits<double>::max(), 9.0), "large finite interval rejected");
        require(extreme.rain_amount() == 1.0 && extreme.surface_wetness() == 1.0,
            "huge interval did not settle to saturated target");
        require(extreme.advance(std::numeric_limits<double>::max(), -9.0), "negative target saturation rejected");
        require(extreme.rain_amount() == 0.0 && extreme.surface_wetness() == 0.0,
            "large dry interval did not settle safely");

        using metroplex::environment::SnowCover;
        SnowCover snowfall, split_snowfall;
        require(snowfall.advance(24.0, true, false, 1.0), "snow interval rejected");
        close(snowfall.amount(), 1.0 - std::exp(-1.0), 1e-14, "snow accumulation time wrong");
        for (unsigned frame = 0; frame < 240U; ++frame)
            require(split_snowfall.advance(.1, true, false, 1.0), "snow frame rejected");
        close(split_snowfall.amount(), snowfall.amount(), 1e-12, "snow frame partition changed result");
        SnowCover clear_melt, rain_melt, winter_melt;
        require(clear_melt.reset(snowfall.amount()) && rain_melt.reset(snowfall.amount()) &&
            winter_melt.reset(snowfall.amount()), "snow restore rejected");
        require(clear_melt.advance(18.0, false, false, 0.0) &&
            rain_melt.advance(18.0, false, true, 0.0) &&
            winter_melt.advance(18.0, false, false, 1.0), "snow melt rejected");
        require(rain_melt.amount() < clear_melt.amount() && clear_melt.amount() < winter_melt.amount(),
            "rain or seasonal melt response wrong");
        const double before = rain_melt.amount();
        require(!rain_melt.advance(-1.0, true, false, 0.0) && !rain_melt.reset(nan) &&
            rain_melt.amount() == before, "invalid snow input changed state");

        std::cout << "weather_transition_tests PASS: analytic onset/decay, rain aftermath, "
            << "pause/continuity, partition_error=" << maximum_partition_error
            << ", invalid-input atomicity and extreme intervals\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
