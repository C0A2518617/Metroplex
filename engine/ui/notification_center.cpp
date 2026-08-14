#include "engine/ui/notification_center.h"

#include <algorithm>

namespace metroplex::ui {
namespace {
int rank(NotificationSeverity severity) noexcept { return static_cast<int>(severity); }
} // namespace

NotificationCenter::NotificationCenter(std::uint64_t cooldown_ticks, std::size_t visible_limit, std::size_t history_limit)
    : cooldown_ticks_(cooldown_ticks), visible_limit_(std::max<std::size_t>(visible_limit, 1U)), history_limit_(std::max(history_limit, visible_limit_)) {
    notifications_.reserve(history_limit_);
}

AdvisorNotification* NotificationCenter::find_matching(std::string_view key, const NotificationTarget& target) noexcept {
    const auto found = std::find_if(notifications_.rbegin(), notifications_.rend(), [key, &target](const auto& notification) {
        return notification.signal.key == key && notification.signal.target == target;
    });
    return found == notifications_.rend() ? nullptr : &*found;
}

NotificationUpdateMetrics NotificationCenter::evaluate(std::uint64_t tick, std::span<const NotificationSignal> signals) {
    NotificationUpdateMetrics metrics{};
    for (auto& notification : notifications_) if (notification.state == NotificationState::Active) {
        const auto present = std::find_if(signals.begin(), signals.end(), [&notification](const auto& signal) {
            return signal.active && signal.key == notification.signal.key && signal.target == notification.signal.target;
        });
        if (present == signals.end()) { notification.state = NotificationState::Resolved; notification.last_tick = tick; ++metrics.resolved; }
    }
    for (const auto& signal : signals) {
        if (!signal.active || signal.key.empty()) continue;
        auto* existing = find_matching(signal.key, signal.target);
        if (existing != nullptr && existing->state == NotificationState::Active) {
            existing->last_tick = tick; ++existing->occurrences;
            if (rank(signal.severity) > rank(existing->signal.severity)) { existing->signal.severity = signal.severity; existing->escalated = true; }
            existing->signal.problem = signal.problem; existing->signal.cause = signal.cause; existing->signal.action = signal.action;
            ++metrics.updated; continue;
        }
        if (existing != nullptr && tick >= existing->last_tick && tick - existing->last_tick < cooldown_ticks_) { ++metrics.suppressed; continue; }
        notifications_.push_back({next_id_++, signal, NotificationState::Active, tick, tick, 1U, false}); ++metrics.created;
    }
    if (notifications_.size() > history_limit_) notifications_.erase(notifications_.begin(), notifications_.begin() + static_cast<std::ptrdiff_t>(notifications_.size() - history_limit_));
    return metrics;
}

bool NotificationCenter::acknowledge(std::uint64_t id) noexcept {
    auto* value = const_cast<AdvisorNotification*>(find(id));
    if (value == nullptr || value->state != NotificationState::Active) return false;
    value->state = NotificationState::Acknowledged; return true;
}
bool NotificationCenter::resolve(std::string_view key, const NotificationTarget& target, std::uint64_t tick) noexcept {
    auto* value = find_matching(key, target);
    if (value == nullptr || value->state != NotificationState::Active) return false;
    value->state = NotificationState::Resolved; value->last_tick = tick; return true;
}
const AdvisorNotification* NotificationCenter::find(std::uint64_t id) const noexcept {
    const auto found = std::find_if(notifications_.begin(), notifications_.end(), [id](const auto& value) { return value.id == id; });
    return found == notifications_.end() ? nullptr : &*found;
}
std::vector<const AdvisorNotification*> NotificationCenter::visible() const {
    std::vector<const AdvisorNotification*> result;
    for (const auto& notification : notifications_) if (notification.state == NotificationState::Active) result.push_back(&notification);
    std::stable_sort(result.begin(), result.end(), [](const auto* left, const auto* right) {
        return rank(left->signal.severity) != rank(right->signal.severity) ? rank(left->signal.severity) > rank(right->signal.severity) : left->last_tick > right->last_tick;
    });
    if (result.size() > visible_limit_) result.resize(visible_limit_);
    return result;
}
std::size_t NotificationCenter::active_warning_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(notifications_.begin(), notifications_.end(), [](const auto& value) {
        return value.state == NotificationState::Active && value.signal.severity != NotificationSeverity::Info;
    }));
}

} // namespace metroplex::ui
