#pragma once

namespace metroplex::rail {
// Continuous service, average city-day demand; capacity remains passengers/hour.
// Monetary values use the municipal ledger unit (300,000 yen). One fare unit is 100 yen.
inline constexpr double ledger_units_per_fare_unit = 100.0 / 300000.0;
// Preserve the input time unit so the same adjustment applies to hourly
// service displays and monthly municipal accounts.
inline constexpr double scaled_operating_cost(double cost, double maintenance_multiplier) noexcept {
    return cost * maintenance_multiplier;
}
struct RailEconomyCalibration {
    double commute_trips_per_worker_per_day = 2.0;
    double other_trips_per_resident_per_day = 0.20;
    double trainset_upkeep_per_month = 17.0;
    double cost_per_departure = 0.25;
    double track_upkeep_per_metre_per_month = 0.02;
    double station_upkeep_per_month = 10.0;
};
inline constexpr RailEconomyCalibration rail_economy_calibration{};
}
