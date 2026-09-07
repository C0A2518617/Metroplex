#pragma once

#include <utility>

namespace metroplex::shipping {

enum class LeaveChoice {
    Save,
    Discard,
    Cancel,
};

struct LeaveResolution {
    bool allow_leave = false;
    bool save_attempted = false;
    bool save_failed = false;
};

template <typename SaveOperation>
[[nodiscard]] LeaveResolution resolve_leave_request(bool city_active,
    LeaveChoice choice, SaveOperation&& save_operation) {
    if (!city_active) return {true, false, false};
    if (choice == LeaveChoice::Cancel) return {false, false, false};
    if (choice == LeaveChoice::Discard) return {true, false, false};
    const bool saved = std::forward<SaveOperation>(save_operation)();
    return {saved, true, !saved};
}

} // namespace metroplex::shipping
