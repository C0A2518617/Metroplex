#pragma once
#include <cmath>
#include <format>
#include <limits>
#include <string>

namespace metroplex::ui {

// Money is stored in units of about one worker's monthly pay. Keep in step with
// workplace/money.js.
inline constexpr double yen_per_money_unit = 300000.0;
inline constexpr double infinite_money_unit_threshold = 5.0e8;

[[nodiscard]] inline std::string format_yen(double value, bool english = false) {
    if (std::isnan(value) || value <= -std::numeric_limits<double>::infinity()) {
        return english ? "¥0" : "0円";
    }
    if (value >= infinite_money_unit_threshold) {
        return english ? "∞ Unlimited" : "∞ 無限";
    }
    const auto yen = value * yen_per_money_unit;
    if (!std::isfinite(yen)) {
        return english ? "¥0" : "0円";
    }
    const auto size = std::abs(yen);
    const auto trim = [](double shown) {
        auto text = shown >= 100.0 ? std::format("{:.0f}", shown) :
            shown >= 10.0 ? std::format("{:.1f}", shown) : std::format("{:.2f}", shown);
        if (text.find('.') != std::string::npos) {
            text.erase(text.find_last_not_of('0') + 1);
            if (text.back() == '.') text.pop_back();
        }
        return text;
    };
    const std::string sign = yen < 0.0 ? "-" : "";
    if (english) {
        if (size >= 1.0e12) return sign + "¥" + trim(size / 1.0e12) + "T";
        if (size >= 1.0e9) return sign + "¥" + trim(size / 1.0e9) + "B";
        if (size >= 1.0e6) return sign + "¥" + trim(size / 1.0e6) + "M";
        return sign + std::format("¥{:.0f}", size);
    }
    if (size >= 1.0e12) return sign + trim(size / 1.0e12) + "兆円";
    if (size >= 1.0e8) return sign + trim(size / 1.0e8) + "億円";
    if (size >= 1.0e4) return sign + trim(size / 1.0e4) + "万円";
    return sign + std::format("{:.0f}円", size);
}

}  // namespace metroplex::ui
