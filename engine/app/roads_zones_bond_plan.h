#pragma once
#include <algorithm>
#include <cmath>

namespace metroplex::tenk_gate {
// Capacity includes the finance model's credit, debt-service and per-issue limits.
inline double facility_bond_amount(double cash, double required, double capacity,
    double period_limit, double period_borrowing) noexcept {
    if (!std::isfinite(cash) || !std::isfinite(required) || !std::isfinite(capacity) ||
        !std::isfinite(period_limit) || !std::isfinite(period_borrowing) || cash >= required) return 0.0;
    return std::max(0.0, std::min({(required - cash) * 1.1, capacity,
        std::max(0.0, period_limit - period_borrowing)}));
}
inline bool facility_funded_after_bond(double cash, double required, bool issued) noexcept {
    return issued && std::isfinite(cash) && cash >= required;
}
} // namespace metroplex::tenk_gate
