#pragma once

namespace metroplex::tenk_gate {
enum class WaterFacilityChoice { Source, Treatment };

// Equal capacity selects a source: adding treatment alone cannot raise supply.
constexpr WaterFacilityChoice water_facility_choice(double source, double treatment) {
    return source <= treatment ? WaterFacilityChoice::Source : WaterFacilityChoice::Treatment;
}
}
