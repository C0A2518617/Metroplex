#pragma once

#include "engine/building/parcel_building.h"
#include "engine/rail/rail_network.h"
#include "engine/regional/regional_system.h"
#include "engine/transport/road_network_source.h"
#include "engine/ui/player_ui.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::ui {

enum class SelectionKind : std::uint8_t {
    None, Building, Parcel, Road, RailTrack, Station, Depot, Service, Utility, Civic, Municipality,
    Vehicle, Pedestrian, Tree
};

struct SelectionRef {
    SelectionKind kind = SelectionKind::None;
    std::uint64_t id = 0;
    std::uint32_t generation = 0;
    friend bool operator==(const SelectionRef&, const SelectionRef&) = default;
    [[nodiscard]] explicit operator bool() const noexcept { return kind != SelectionKind::None && id != 0U; }
};

struct InspectionRow { std::string label; std::string value; };
struct DiagnosticReason {
    std::string problem;
    std::string cause;
    std::string action;
    NotificationSeverity severity = NotificationSeverity::Info;
};

struct InspectionModel {
    SelectionRef selection{};
    std::string title;
    std::string subtitle;
    std::vector<InspectionRow> rows;
    std::vector<DiagnosticReason> reasons;
    bool valid = false;
    // Optional simulation-facing values shown only when the player switches
    // the product inspector from the standard view to the analysis view.
    std::vector<InspectionRow> advanced_rows;
};

class SelectionState {
public:
    void select(SelectionRef selection) noexcept;
    void clear() noexcept;
    bool validate(const building::ParcelBuildingSystem& buildings,
        const transport::RoadNetworkSource& roads, const rail::RailNetwork& rail) noexcept;
    [[nodiscard]] SelectionRef current() const noexcept { return current_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }

private:
    SelectionRef current_{};
    std::uint64_t revision_ = 0;
};

// Stable player-facing identities derived from saved simulation data. Roads
// do not yet have authored names, so aligned segments share a geometry-derived
// street name while buildings use their persisted variation seed.
[[nodiscard]] std::string display_district_name(double x, double z,
    regional::MunicipalityId municipality);
[[nodiscard]] std::string display_road_name(
    const transport::RoadSourceSegment& segment,
    const transport::RoadNetworkSource& roads);
[[nodiscard]] std::string display_building_name(
    const building::BuildingEntity& building, std::string_view district,
    const assets::AssetDocument* authored = nullptr);

[[nodiscard]] InspectionModel inspect_building(const building::BuildingEntity& entity,
    const building::ParcelRecord* parcel = nullptr, const building::ParcelDevelopmentInput* environment = nullptr,
    std::uint8_t utility_access = 7, std::array<double,3> utility_rates = {-1,-1,-1},
    std::string_view language = "ja");
[[nodiscard]] InspectionModel inspect_parcel(const building::ParcelRecord& parcel);
[[nodiscard]] InspectionModel inspect_road(const transport::RoadSourceSegment& segment,
    double length, double passenger_flow, double freight_flow, double volume_capacity);
[[nodiscard]] InspectionModel inspect_station(const rail::RailStation& station,
    std::span<const rail::RailService> services, const rail::RailStationDemand* demand = nullptr);
[[nodiscard]] InspectionModel inspect_depot(const rail::RailDepot& depot,
    std::span<const rail::RailService> services);
[[nodiscard]] InspectionModel inspect_service(const rail::RailService& service);
[[nodiscard]] InspectionModel inspect_municipality(const regional::MunicipalityDefinition& municipality,
    const regional::MunicipalityDiagnostics* diagnostics);

} // namespace metroplex::ui
