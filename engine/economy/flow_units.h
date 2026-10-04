#pragma once

namespace metroplex::economy {
// Economic flows are rates per city-month, sampled at the accounting boundary.
// Stocks (cash, debt, reserves and asset values) must never be annualized.
inline constexpr unsigned city_months_per_year = 12U;
inline constexpr double days_per_city_month = 30.0;
inline constexpr double hours_per_city_day = 24.0;
inline constexpr double service_hours_per_city_month = days_per_city_month * hours_per_city_day;
[[nodiscard]] constexpr double annualize(double monthly_flow) noexcept {
    return monthly_flow * city_months_per_year;
}
[[nodiscard]] constexpr double monthly_from_annual(double annual_flow) noexcept {
    return annual_flow / city_months_per_year;
}
[[nodiscard]] constexpr double monthly_from_hourly(double hourly_flow) noexcept {
    return hourly_flow * service_hours_per_city_month;
}
[[nodiscard]] constexpr double hourly_from_monthly(double monthly_flow) noexcept {
    return monthly_flow / service_hours_per_city_month;
}
[[nodiscard]] constexpr double hourly_from_daily(double daily_flow) noexcept {
    return daily_flow / hours_per_city_day;
}
}
