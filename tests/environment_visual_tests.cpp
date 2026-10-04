#include "engine/graphics/smart_color_filter.h"

#include <iostream>
#include <cmath>
#include <limits>

using namespace metroplex::graphics;

#define REQUIRE(condition) do { if (!(condition)) { \
    std::cerr << "Failed at line " << __LINE__ << ": " #condition << "\n"; return 1; \
} } while (false)

int main() {
    const auto difference = [](const SmartColorFilter& a, const SmartColorFilter& b) {
        float result = std::abs(a.saturation - b.saturation);
        for (unsigned i = 0; i != 3; ++i) result = std::max(result, std::abs(a.gain[i] - b.gain[i]));
        return result;
    };
    for (int minute = 0; minute != 1440; ++minute) {
        for (int day = 0; day != 366; ++day) {
            const float hour = static_cast<float>(minute) / 60;
            const float year = static_cast<float>(day) / 365;
            const auto value = smart_color_filter(hour, year);
            for (float gain : value.gain) REQUIRE(std::isfinite(gain) && gain >= .966F && gain <= 1.035F);
            REQUIRE(value.saturation >= .961F && value.saturation <= 1.019F);
            REQUIRE(difference(value, smart_color_filter(hour + .001F, year)) < .00002F);
            REQUIRE(difference(value, smart_color_filter(hour, year + .00001F)) < .00002F);
            REQUIRE(difference(value, smart_color_filter(hour + 24, year + 1)) < .000001F);
        }
    }
    for (int month = 0; month <= 12; ++month)
        REQUIRE(difference(smart_color_filter(17.5F, month / 12.0F - .00001F),
            smart_color_filter(17.5F, month / 12.0F + .00001F)) < .00002F);
    const auto summer = smart_color_filter(12, .5F), winter = smart_color_filter(12, 0);
    REQUIRE(summer.gain[0] > summer.gain[2] && winter.gain[0] < winter.gain[2]);
    REQUIRE(summer.saturation > winter.saturation);
    const auto night = smart_color_filter(0, .25F), noon = smart_color_filter(12, .25F);
    REQUIRE(night.gain[2] > night.gain[0] && night.saturation < noon.saturation);
    REQUIRE(difference(smart_color_filter(18, .5F, SmartColorFilterMode::Off), {}) == 0);
    REQUIRE(difference(smart_color_filter(std::numeric_limits<float>::infinity(), 0), {}) == 0);
    REQUIRE(difference(smart_color_filter(12, std::numeric_limits<float>::quiet_NaN()), {}) == 0);
    for (float extreme : {std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()}) {
        const auto value=smart_color_filter(extreme, extreme);
        for (float gain : value.gain) REQUIRE(std::isfinite(gain) && gain >= .966F && gain <= 1.035F);
        REQUIRE(std::isfinite(value.saturation));
    }
    REQUIRE(environment_post_scale(0, false) == .40F);
    REQUIRE(environment_post_scale(1, false) == .60F);
    REQUIRE(environment_post_scale(2, false) == .80F);
    REQUIRE(environment_post_scale(2, true) == 1.0F);
}
