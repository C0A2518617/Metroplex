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
    // Acknowledgement hides the current incident; it does not mean the
    // underlying condition has resolved. Continue tracking it so a persistent
    // problem cannot reappear as a new notification merely because its
    // cooldown elapsed.
    for (auto& notification : notifications_) if (notification.state != NotificationState::Resolved) {
        const auto present = std::find_if(signals.begin(), signals.end(), [&notification](const auto& signal) {
            return signal.active && signal.key == notification.signal.key && signal.target == notification.signal.target;
        });
        if (present == signals.end()) { notification.state = NotificationState::Resolved; notification.last_tick = tick; ++metrics.resolved; }
    }
    for (const auto& signal : signals) {
        if (!signal.active || signal.key.empty()) continue;
        auto* existing = find_matching(signal.key, signal.target);
        if (existing != nullptr && existing->state != NotificationState::Resolved) {
            const auto previous_severity = existing->signal.severity;
            existing->last_tick = tick;
            ++existing->occurrences;
            existing->signal = signal;
            if (rank(signal.severity) > rank(previous_severity)) {
                existing->escalated = true;
                // Acknowledgement applies to the severity the player saw.
                // A worsening condition is a material new fact and must be
                // visible again without creating a duplicate history row.
                if (existing->state == NotificationState::Acknowledged)
                    existing->state = NotificationState::Active;
            }
            ++metrics.updated; continue;
        }
        if (existing != nullptr && tick >= existing->last_tick && tick - existing->last_tick < cooldown_ticks_) { ++metrics.suppressed; continue; }
        notifications_.push_back({next_id_++, signal, NotificationState::Active, tick, tick, 1U, false}); ++metrics.created;
    }
    // Retention order protects actionable live warnings. Resolved entries are
    // disposable first, followed by acknowledged incidents and active low
    // severity messages. Only an all-active overflow may evict a warning, and
    // then the lowest severity/oldest item goes first.
    while (notifications_.size() > history_limit_) {
        const auto retention = [](const AdvisorNotification& notification) {
            if (notification.state == NotificationState::Resolved) return 0;
            if (notification.state == NotificationState::Acknowledged) return 1;
            return 2 + rank(notification.signal.severity);
        };
        const auto discard = std::min_element(notifications_.begin(), notifications_.end(),
            [&](const auto& left, const auto& right) {
                const auto left_retention = retention(left);
                const auto right_retention = retention(right);
                if (left_retention != right_retention)
                    return left_retention < right_retention;
                if (left.last_tick != right.last_tick)
                    return left.last_tick < right.last_tick;
                return left.first_tick < right.first_tick;
            });
        notifications_.erase(discard);
    }
    return metrics;
}

bool NotificationCenter::acknowledge(std::uint64_t id) noexcept {
    auto* value = const_cast<AdvisorNotification*>(find(id));
    if (value == nullptr || value->state != NotificationState::Active) return false;
    value->state = NotificationState::Acknowledged; return true;
}
bool NotificationCenter::resolve(std::string_view key, const NotificationTarget& target, std::uint64_t tick) noexcept {
    auto* value = find_matching(key, target);
    if (value == nullptr || value->state == NotificationState::Resolved) return false;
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
