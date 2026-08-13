#pragma once

#include "engine/ui/data_visualization.h"
#include "engine/ui/inspection.h"
#include "engine/ui/production_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::ui {

enum class NotificationCategory : std::uint8_t { Utilities, Traffic, Rail, Employment, Housing, Freight, Finance, Development, General };
enum class NotificationState : std::uint8_t { Active, Resolved, Acknowledged };

struct NotificationTarget {
    std::optional<world::ChunkCoord> chunk;
    SelectionRef selection{};
    std::optional<DataMetric> data_view;
    std::optional<UiScreen> screen;
    friend bool operator==(const NotificationTarget&, const NotificationTarget&) = default;
};

struct NotificationSignal {
    std::string key;
    NotificationCategory category = NotificationCategory::General;
    NotificationSeverity severity = NotificationSeverity::Info;
    std::string problem;
    std::string cause;
    std::string action;
    NotificationTarget target{};
    bool active = true;
};

struct AdvisorNotification {
    std::uint64_t id = 0;
    NotificationSignal signal{};
    NotificationState state = NotificationState::Active;
    std::uint64_t first_tick = 0;
    std::uint64_t last_tick = 0;
    std::uint32_t occurrences = 1;
    bool escalated = false;
};

struct NotificationUpdateMetrics { std::size_t created = 0; std::size_t updated = 0; std::size_t resolved = 0; std::size_t suppressed = 0; };

class NotificationCenter {
public:
    explicit NotificationCenter(std::uint64_t cooldown_ticks = 64U, std::size_t visible_limit = 8U, std::size_t history_limit = 256U);
    NotificationUpdateMetrics evaluate(std::uint64_t tick, std::span<const NotificationSignal> signals);
    bool acknowledge(std::uint64_t id) noexcept;
    bool resolve(std::string_view key, const NotificationTarget& target, std::uint64_t tick) noexcept;
    [[nodiscard]] const AdvisorNotification* find(std::uint64_t id) const noexcept;
    [[nodiscard]] std::vector<const AdvisorNotification*> visible() const;
    [[nodiscard]] std::span<const AdvisorNotification> history() const noexcept { return notifications_; }
    [[nodiscard]] std::size_t active_warning_count() const noexcept;

private:
    [[nodiscard]] AdvisorNotification* find_matching(std::string_view key, const NotificationTarget& target) noexcept;
    std::uint64_t cooldown_ticks_ = 64U;
    std::size_t visible_limit_ = 8U;
    std::size_t history_limit_ = 256U;
    std::uint64_t next_id_ = 1U;
    std::vector<AdvisorNotification> notifications_;
};

struct CityAlertInputs {
    std::array<double, 5> utility_service{1.0, 1.0, 1.0, 1.0, 1.0};
    double maximum_road_volume_capacity = 0.0;
    std::size_t overloaded_rail_services = 0U;
    std::size_t overloaded_rail_stations = 0U;
    double unemployment = 0.0;
    double housing_vacancy = 0.0;
    double freight_unmet_ratio = 0.0;
    double fiscal_stress = 0.0;
    double cash = 0.0;
};

[[nodiscard]] std::vector<NotificationSignal> diagnose_city_alerts(const CityAlertInputs& inputs);

} // namespace metroplex::ui
