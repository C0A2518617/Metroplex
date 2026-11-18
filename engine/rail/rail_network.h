#pragma once
#include <cmath>

#include "engine/assets/asset_builder.h"
#include "engine/building/parcel_footprint.h"
#include "engine/rail/train_dimensions.h"
#include "engine/rail/rail_depot_site.h"
#include "engine/rail/rail_vehicle_catalog.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/network_grade.h"

#include <cstddef>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::rail {

using RailNodeId = std::uint64_t;
using RailEdgeId = std::uint64_t;
using RailBundleId = std::uint64_t;
using RailBuildOperationId = std::uint64_t;
using RailStationId = std::uint64_t;
using RailDepotId = std::uint64_t;
using RailServiceId = std::uint64_t;

// Metroplex compresses real railway scale, but curves below this radius make
// multi-car vehicles visibly fold through turnouts and platform approaches.
inline constexpr double rail_minimum_curve_radius_metres = 20.0;

struct RailAlignmentPoint {
    double x = 0.0;
    double z = 0.0;
};

[[nodiscard]] double rail_alignment_minimum_curve_radius(
    std::span<const RailAlignmentPoint> points) noexcept;

// Effective lateral acceleration includes the contribution balanced by cant.
inline constexpr double rail_curve_lateral_acceleration = 1.5;
[[nodiscard]] double rail_curve_speed_limit_kmh(double radius_metres, double class_limit_kmh) noexcept;
// One minimum radius per straight edge, estimated from the surrounding alignment.
[[nodiscard]] std::vector<double> rail_alignment_edge_curve_radii(
    std::span<const RailAlignmentPoint> points);

enum class RailElevationMode : std::uint8_t { Surface, Elevated, Underground, Bridge };
inline constexpr double rail_track_construction_cost_per_metre(
    RailElevationMode mode) noexcept {
    return mode == RailElevationMode::Underground ? 100.0 :
        mode == RailElevationMode::Elevated ? 50.0 :
        mode == RailElevationMode::Bridge ? 40.0 : 25.0;
}
// A placed station keeps the immutable authored recipe it was built from.
// `None` is the intentional compatibility spelling for pre-Asset-Builder
// stations, which continue to use the generic rail-station presentation.
enum class StationDocumentKind : std::uint8_t { None, SurfaceSidePlatform };
enum class RailServiceType : std::uint8_t { Local, Rapid, Express, Freight, Custom };
enum class RailOperatingState : std::uint8_t { Suspended, Active, Disconnected, DepotUnavailable };
// A player-facing preflight result for opening or reopening a service.  This
// is deliberately separate from RailOperatingState: a disconnected service
// can become ready again after track is rebuilt while remaining safely
// suspended until the player explicitly resumes it.
enum class RailServiceOpeningStatus : std::uint8_t {
    Ready,
    ServiceMissing,
    StopsInvalid,
    RouteMissing,
    RouteEdgeMissing,
    RouteEdgeDisabled,
    RouteDisconnected,
    RouteTooComplex,
    DepotMissing,
    DepotDisabled,
    DepotDisconnected,
    NoTrainsets,
    TooManyTrainsets,
    PlatformTooShortForFormation,
    RouteTooShortForFormation,
    InvalidFormation,
};

[[nodiscard]] std::string_view rail_service_opening_status_message(
    RailServiceOpeningStatus) noexcept;

// Operation warning (運航不能警告) shown on a route-sheet type column. Codes
// group the opening statuses: NoDepot, Unroutable, PlatformTooShortForFormation,
// RouteTooShortForFormation, StopsInvalid, TooManyTrainsets, InvalidFormation,
// NoTrainsets, ServiceMissing.
struct RailServiceIssueText {
    std::string_view code;
    std::string_view ja;
    std::string_view en;
};
[[nodiscard]] RailServiceIssueText rail_service_issue_text(RailServiceOpeningStatus) noexcept;

struct RailServiceOpeningResult {
    RailServiceOpeningStatus status = RailServiceOpeningStatus::ServiceMissing;
    RailServiceId service_id = 0U;
    RailEdgeId edge_id = 0U;
    RailStationId station_id = 0U;
    double available_metres = 0.0;
    double required_metres = 0.0;

    [[nodiscard]] constexpr bool ready() const noexcept {
        return status == RailServiceOpeningStatus::Ready;
    }
};
enum class RailConstructionStatus : std::uint8_t { Valid, InvalidCoordinate, InvalidGrade, RequiresBridge, RequiresTunnel, InvalidWaterCrossing };
enum class RailSnapKind : std::uint8_t {
    None, Node, StationPort, StationStop, DepotPort, EdgePoint
};

// Layout selects track/platform arrangement independently from platform length.
// Enum spellings retain save compatibility. LegacyCompact
// is retained only so pre-v6 saves and low-level fixtures keep their original
// 21 metre topology; it is never offered by the construction UI.
// CorridorThreeCar upgrades the fixture's narrow double-track corridor while
// retaining its running-track centres; it is not a third construction product.
enum class RailStationLayout : std::uint8_t {
    LegacyCompact, LocalThreeCar, CentralTenCar, CorridorThreeCar, IslandTwoTrack
};

struct RailStationLayoutSpec {
    std::uint32_t platforms = 2U;
    std::uint32_t tracks = 2U;
    std::uint32_t maximum_cars = 3U;
    double platform_length = 18.0;
    double half_track_length = 10.5;
    double track_spacing = 3.1;
    // Base operational reserve. Civil extensions are owned by
    // rail_station_site_layout; do not use these alone for placement or zoning.
    double footprint_length = 28.0;
    double footprint_width = 28.0;
};

[[nodiscard]] constexpr RailStationLayoutSpec rail_station_layout_spec(
    RailStationLayout layout) noexcept {
    switch (layout) {
    case RailStationLayout::LocalThreeCar:
        return {2U, 2U, 3U, 65.0, 34.0, 4.4, 75.0, 22.0};
    case RailStationLayout::CentralTenCar:
        return {2U, 4U, 10U, 205.0, 104.0, 4.4, 220.0, 38.0};
    case RailStationLayout::CorridorThreeCar:
        // Upgrade an existing 3.1 m centreline corridor without moving its
        // running tracks. Side platforms leave 1.5 m for the half-car envelope.
        return {2U, 2U, 3U, 65.0, 34.0, 3.1, 75.0, 28.0};
    case RailStationLayout::IslandTwoTrack:
        // The 30 m approaches at both ends and 5 m beyond each public port
        // belong to the station site. The original 75 m leaves only 3.5 m.
        return {1U, 2U, 3U, 65.0, 34.0, 0.0, 138.0, 22.0};
    case RailStationLayout::LegacyCompact:
    default:
        return {};
    }
}

[[nodiscard]] constexpr double rail_station_track_offset(
    RailStationLayout layout, std::uint32_t track_index) noexcept {
    const auto spec = rail_station_layout_spec(layout);
    // A 2-platform/4-track station is two island platforms, not four tracks
    // at one uniform 4.4 m pitch.  The outer tracks need a real platform bay
    // between them and the inner pair; otherwise the platform slab is drawn
    // over both rails.  The inner pair retain the ordinary double-track pitch.
    if (layout == RailStationLayout::IslandTwoTrack)
        return track_index == 0U ? -4.1 : 4.1;
    if (layout == RailStationLayout::CentralTenCar) {
        switch (track_index) {
        case 0U: return -10.4;
        case 1U: return -2.2;
        case 2U: return 2.2;
        default: return 10.4;
        }
    }
    return (static_cast<double>(track_index) -
        static_cast<double>(spec.tracks - 1U) * 0.5) * spec.track_spacing;
}

[[nodiscard]] constexpr double rail_station_platform_offset(
    RailStationLayout layout, std::uint32_t platform_index,
    std::uint32_t platform_count = 2U) noexcept {
    // Both tracks share the single platform at the station centre.
    if (layout == RailStationLayout::IslandTwoTrack) return 0.0;
    if (layout == RailStationLayout::CentralTenCar)
        return platform_index == 0U ? -6.3 : 6.3;
    if (layout == RailStationLayout::LocalThreeCar)
        return platform_index == 0U ? -5.2 : 5.2;
    if (layout == RailStationLayout::CorridorThreeCar)
        return platform_index == 0U ? -4.5 : 4.5;
    const double spacing = platform_count == 2U ? 6.4 : 3.0;
    return (static_cast<double>(platform_index) -
        static_cast<double>(platform_count - 1U) * 0.5) * spacing;
}

// Signed local lateral direction from each physical track into its platform.
[[nodiscard]] constexpr double rail_station_boarding_side(RailStationLayout layout,unsigned track) noexcept {
    if(layout==RailStationLayout::CentralTenCar || layout==RailStationLayout::IslandTwoTrack)
        return track%2U==0U?1.:-1.;
    return track==0U?-1.:1.;
}

// `oriented_platform` consumes a half-width. Keep that unit explicit here so
// a seemingly harmless full-width value cannot cover a station track again.
[[nodiscard]] constexpr double rail_station_platform_half_width(
    RailStationLayout layout) noexcept {
    return layout == RailStationLayout::CentralTenCar || layout == RailStationLayout::IslandTwoTrack ? 2.55 : 1.45;
}

// Compatibility geometry for old saves and low-level fixtures. New gameplay
// topology uses rail_station_layout_spec; placement uses rail_station_site_layout.
inline constexpr std::uint32_t rail_standard_station_track_count = 2U;
inline constexpr double rail_standard_station_track_offset = 1.55;
// Centre of either running rail from one track's centreline. A 70 mm rail
// head leaves 1.067 m between the inner faces.
inline constexpr double rail_head_center_offset = 0.5685;
inline constexpr double rail_standard_station_half_length = 10.5;
inline constexpr std::uint32_t rail_surface_side_platform_recipe_revision = 1U;

// This is deliberately a compact immutable reference rather than an embedded
// editable StationDocument.  The fixed vertical slice can deterministically
// regenerate its known recipe from this record, while future builders can add
// new kinds without making every placed station share mutable editor state.
struct StationDocumentRevision {
    StationDocumentKind kind = StationDocumentKind::None;
    std::uint32_t recipe_revision = 0U;
    assets::AssetRevision source_asset{};
    std::uint64_t layout_hash = 0U;

    [[nodiscard]] constexpr bool bound() const noexcept {
        return kind != StationDocumentKind::None;
    }

    friend constexpr bool operator==(const StationDocumentRevision&,
        const StationDocumentRevision&) = default;
};

struct RailNode {
    RailNodeId id = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};

// Distances are measured along the bundle centreline in its stored direction.
// A lane can contain a different number of edges from its neighbours.
struct RailBundleEdge {
    RailEdgeId edge_id = 0;
    double s_begin = 0.0;
    double s_end = 0.0;
    // Whether the edge's from-to direction follows increasing s.
    bool forward = true;
};

struct RailAllowedConnection {
    std::uint32_t lane;
    double x;
    double z;
    double tolerance_metres = 0.25;
};

// Optional player construction metadata; request_lanes parallels the request list.
struct RailPlayerBundleRequest {
    std::vector<RailAlignmentPoint> centreline;
    std::vector<std::uint8_t> request_lanes;
    std::size_t lane_count = 1;
    std::vector<RailAllowedConnection> allowed_connections;
};

struct RailConstructionEdgeRecord {
    std::map<RailEdgeId, std::uint8_t> lanes;
    std::uint8_t current_lane = 0;
};

struct RailBundleLane {
    std::uint8_t lane_index = 0;
    double lateral_offset_metres = 0.0;
    std::vector<RailBundleEdge> edges;
};

inline constexpr double rail_bundle_spacing_metres = 4.4;

struct RailBundle {
    RailBundleId id = 0;
    RailBuildOperationId build_operation_id = 0;
    // The point order defines the reference direction and increasing s.
    std::vector<RailAlignmentPoint> centreline;
    double spacing_metres = rail_bundle_spacing_metres;
    std::vector<RailBundleLane> lanes; // One to four, ordered laterally.
};

// Fraction follows edge from-to; the unit tangent follows increasing bundle s.
struct RailBundleLanePoint {
    std::uint32_t lane_index;
    RailEdgeId edge_id;
    double edge_fraction;
    double x, z;
    double tangent_x, tangent_z;
};

struct RailBundleEnd {
    RailBundleId bundle_id;
    double s; // Mean of the lane-end centreline distances (spread <= 1e-3 m).
    bool at_start;
    std::vector<RailBundleLanePoint> lanes; // Actual lane endpoints, in bundle order.
    std::vector<double> elevations;
    double outward_tangent_x, outward_tangent_z; // Normalized mean lane tangent, pointing out.
};

struct RailEdge {
    RailEdgeId id = 0;
    RailNodeId from = 0;
    RailNodeId to = 0;
    double length = 0.0;
    double maximum_grade = 0.0;
    double maximum_speed_kmh = 120.0;
    double capacity_paths_per_hour = 24.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool crosses_water = false;
    bool enabled = true;
    double service_usage = 0.0;
    double volume_capacity_ratio = 0.0;
    // Derived deterministically for old saves by RailNetwork.  Kept trailing
    // so the existing binary save schema and aggregate initializers remain
    // compatible.
    bool station_internal = false;
    RailStationId station_id = 0;
    std::uint8_t station_track_index = 0;
    // Zero denotes a programmatically created or station-owned edge.
    RailBundleId bundle_id = 0;
    std::uint8_t lane_index = 0;
    RailBuildOperationId build_operation_id = 0;
};

// Author-defined, versioned station accessories. Enum/slot values are persisted;
// never renumber them. An ElevatorSet is the complete three-lift access system,
// not an individual cabin. Empty slots describe choices, never reserved land.
using RailStationModuleId = std::uint64_t;
using RailStationModuleSlotId = std::uint32_t;
enum class RailStationModuleKind : std::uint8_t { Shop = 0U, ElevatorSet = 1U };
enum class RailStationModuleAccess : std::uint8_t { Unpaid, Paid, Both };
enum class RailStationModulePartRole : std::uint8_t {
    ShopShell, PublicApproach, PlatformLift, EntranceLift, PaidLink
};
inline constexpr RailStationModuleSlotId rail_station_shop_slot = 1U;
inline constexpr RailStationModuleSlotId rail_station_elevator_slot = 2U;
inline constexpr std::uint32_t rail_station_module_definition_revision = 1U;
inline constexpr std::size_t rail_station_module_slot_count = 2U;

// Metre-space authoring data consumed directly by the stock layout resolver.
// Component offsets are relative to the slot anchor. Mirrored components follow
// the authored hall side; two-platform components keep their signed side.
struct RailStationModuleLocalPart {
    RailStationModulePartRole role = RailStationModulePartRole::ShopShell;
    double along_metres = 0.0, lateral_metres = 0.0;
    double length_metres = 0.0, depth_metres = 0.0;
    double clearance_metres = 0.0;
    RailStationModuleAccess access = RailStationModuleAccess::Unpaid;
    double base_height_metres = 0.0, top_height_metres = 0.0;
    bool mirror_with_hall = false;
};

struct RailStationModuleDefinition {
    RailStationModuleKind kind = RailStationModuleKind::Shop;
    std::string_view key;
    std::uint32_t revision = rail_station_module_definition_revision;
    double length_metres = 0.0;
    double depth_metres = 0.0;
    double clearance_metres = 0.0;
    RailStationModuleAccess access = RailStationModuleAccess::Unpaid;
    bool unique_per_station = false;
    double entry_heading_offset_radians = 0.0;
    std::span<const RailStationModuleLocalPart> parts;
};

struct RailStationModuleSlot {
    RailStationModuleSlotId id = 0U;
    RailStationModuleKind kind = RailStationModuleKind::Shop;
    // Fixed station-local metre coordinates, independent of platform length.
    double along_metres = 0.0;
    double lateral_metres = 0.0;
    double heading_offset_radians = 0.0;
    std::string_view key;
    std::string_view definition_key;
    std::uint32_t definition_revision = rail_station_module_definition_revision;
    double length_metres = 0.0, depth_metres = 0.0;
    RailStationModuleAccess access = RailStationModuleAccess::Unpaid;
};

struct RailStationModuleInstance {
    RailStationModuleId id = 0U;
    RailStationModuleKind kind = RailStationModuleKind::Shop;
    RailStationModuleSlotId slot_id = 0U;
    std::uint32_t definition_revision = rail_station_module_definition_revision;
    friend constexpr bool operator==(const RailStationModuleInstance&,
        const RailStationModuleInstance&) = default;
};

struct RailStationModulePart {
    RailStationModulePartRole role = RailStationModulePartRole::ShopShell;
    building::ParcelFootprint footprint{};
    building::ParcelFootprint protected_footprint{};
    RailStationModuleAccess access = RailStationModuleAccess::Unpaid;
    // Heights above station rail grade. Paid links may share an x/z footprint
    // at platform and bridge levels; the protected union remains conservative.
    double base_height_metres = 0.0;
    double top_height_metres = 0.0;
};

struct RailStationModuleLayout {
    std::array<RailStationModulePart, 12U> components{};
    std::size_t component_count = 0U;
    [[nodiscard]] std::span<const RailStationModulePart> parts() const noexcept {
        return {components.data(), component_count};
    }
};

[[nodiscard]] std::span<const RailStationModuleDefinition>
    rail_station_module_definitions() noexcept;
[[nodiscard]] bool rail_station_valid_module_definition(
    const RailStationModuleDefinition& definition) noexcept;
[[nodiscard]] bool rail_station_valid_module_slot(const RailStationModuleSlot& slot,
    const RailStationModuleDefinition& definition) noexcept;

struct RailStation {
    RailStationId id = 0;
    std::string name;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    std::uint32_t platforms = 2;
    double platform_capacity = 600.0;
    double passenger_capacity = 2400.0;
    double access = 0.5;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    std::vector<RailEdgeId> connected_edges;
    double waiting_passengers = 0.0;
    double usage = 0.0;
    // Trailing to preserve existing aggregate initializers and binary v1/v2
    // migration defaults.  A zero record denotes the generic station asset.
    StationDocumentRevision document_revision{};
    // Appended in Rail save v6. Old saves deliberately restore as
    // LegacyCompact so their existing approach nodes never move.
    RailStationLayout layout = RailStationLayout::LegacyCompact;
    // Appended in Rail save v7.  New fixed-layout stations own their authored
    // transform; connecting track must never rotate the already placed asset.
    double heading_radians = 0.0;
    // Rail save v14: authored civic presentation survives renaming without
    // changing track topology. New long surface island stations use this flag
    // for their raised concourse; older island sites keep their original access.
    bool civic_concourse = false;
    // Rail save v15. Zero preserves the exact historical layout dimensions.
    // A supported nonzero preset changes longitudinal geometry only.
    double platform_length_metres = 0.0;
    // Rail save v16. IDs are local to this station and never reused, including
    // after removal. Historical stations migrate to no installed accessories.
    std::vector<RailStationModuleInstance> modules;
    RailStationModuleId next_module_id = 1U;
};

enum class RailStationModuleStatus : std::uint8_t {
    Valid, StationMissing, UnsupportedStation, UnknownDefinition, InvalidSlot,
    SlotOccupied, UniqueAlreadyInstalled, ModuleMissing, InvalidModuleState,
    IdExhausted
};
struct RailStationModuleResult {
    RailStationModuleStatus status = RailStationModuleStatus::StationMissing;
    RailStationId station_id = 0U;
    RailStationModuleId module_id = 0U;
    std::string error;
    std::optional<RailStation> candidate;
    [[nodiscard]] bool success() const noexcept {
        return status == RailStationModuleStatus::Valid;
    }
};
[[nodiscard]] bool rail_station_supports_modules(const RailStation& station) noexcept;
[[nodiscard]] std::vector<RailStationModuleSlot> rail_station_module_slots(
    const RailStation& station);
[[nodiscard]] bool rail_station_has_module(const RailStation& station,
    RailStationModuleKind kind) noexcept;
[[nodiscard]] bool rail_station_validate_modules(const RailStation& station) noexcept;
// Resolves validated author metadata without registering or installing it.
// The stock instance path below consumes the same transform and component data.
[[nodiscard]] RailStationModuleLayout rail_station_resolve_module_layout(
    const RailStation& station, double heading_radians,
    const RailStationModuleDefinition& definition, const RailStationModuleSlot& slot) noexcept;
[[nodiscard]] RailStationModuleLayout rail_station_module_layout(
    const RailStation& station, double heading_radians,
    const RailStationModuleInstance& module) noexcept;

[[nodiscard]] constexpr double rail_station_platform_length_for_cars(
    std::uint32_t cars) noexcept {
    switch (cars) {
    case 3U: return 65.0;
    case 8U: return 165.0;
    case 10U: return 205.0;
    case 12U: return 245.0;
    case 15U: return 305.0;
    default: return 0.0;
    }
}

[[nodiscard]] constexpr bool rail_station_valid_platform_length(double length) noexcept {
    return length == 0.0 || length == 65.0 || length == 165.0 ||
        length == 205.0 || length == 245.0 || length == 305.0;
}

// Preserve the layout's throat and civil end margins, track centres, platform
// count and width. Callers use the layout-only helper only before an instance
// exists. Construction/restore validate the override before consuming it.
[[nodiscard]] constexpr RailStationLayoutSpec rail_station_spec(
    const RailStation& station) noexcept {
    auto spec = rail_station_layout_spec(station.layout);
    if (station.platform_length_metres != 0.0) {
        const double difference = station.platform_length_metres - spec.platform_length;
        spec.platform_length = station.platform_length_metres;
        spec.half_track_length += difference * 0.5;
        spec.footprint_length += difference;
        spec.maximum_cars = station.platform_length_metres == 65.0 ? 3U :
            station.platform_length_metres == 165.0 ? 8U :
            station.platform_length_metres == 205.0 ? 10U :
            station.platform_length_metres == 245.0 ? 12U : 15U;
    }
    return spec;
}

enum class RailStationExtensionStatus : std::uint8_t {
    Valid,
    StationMissing,
    InvalidLength,
    UnsupportedDocument,
    NotLonger,
    InvalidTopology,
    SharedAsset,
    ApproachTooShort,
    UnsafeApproach,
    TrackOccupied,
    ActiveService,
    InvalidModules,
};

struct RailStationExtensionResult {
    RailStationExtensionStatus status = RailStationExtensionStatus::StationMissing;
    RailStationId station_id = 0U;
    RailEdgeId edge_id = 0U;
    double old_platform_length_metres = 0.0;
    double platform_length_metres = 0.0;
    std::string error;
    // Includes station-internal edges and approaches whose endpoint moves.
    // A runtime caller checks physical train occupancy on these edges before
    // applying, even after every affected service has been suspended.
    std::vector<RailEdgeId> affected_edges;

    [[nodiscard]] bool success() const noexcept {
        return status == RailStationExtensionStatus::Valid;
    }
};

[[nodiscard]] constexpr bool rail_station_has_civic_concourse(const RailStation& station) noexcept {
    return station.layout == RailStationLayout::CentralTenCar ||
        (station.layout != RailStationLayout::IslandTwoTrack && station.civic_concourse);
}

// Civil geometry is independent of the displayed station name and the saved
// track topology. The component union protects the forecourt without claiming
// an empty strip along the entire railway. `footprint` is its conservative
// oriented envelope, used by the rectangular placement/snap preview.
struct RailStationSiteLayout {
    building::ParcelFootprint hall{};
    building::ParcelFootprint street_plaza{};
    building::ParcelFootprint opposite_landing{};
    building::ParcelFootprint entrance_canopy{};
    building::ParcelFootprint footprint{};
    std::array<building::ParcelFootprint, 32U> reservations{};
    std::size_t reservation_count = 0U;

    [[nodiscard]] std::span<const building::ParcelFootprint> protected_footprints() const noexcept {
        return {reservations.data(), reservation_count};
    }
};

[[nodiscard]] constexpr double rail_station_civic_scale(double passenger_capacity) noexcept {
    return passenger_capacity >= 5000.0 ? 1.35 : 1.0;
}

[[nodiscard]] RailStationSiteLayout central_station_site_layout(
    double station_x, double station_z, double heading_radians,
    double hall_side = 1.0, double civic_scale = 1.0,
    RailStationLayout layout = RailStationLayout::CentralTenCar) noexcept;

[[nodiscard]] RailStationSiteLayout rail_station_site_layout(
    const RailStation& station, double heading_radians) noexcept;

[[nodiscard]] bool rail_station_site_contains_point(const RailStationSiteLayout& site,
    double x, double z, double padding = 0.0) noexcept;

// A physical endpoint of a station track.  There are always two endpoints
// for each standard station track; they are backed by ordinary RailNode IDs
// so approach tracks can snap and route through them.
struct RailStationPort {
    RailStationId station_id = 0;
    RailNodeId node_id = 0;
    std::uint32_t track_index = 0;
    std::uint32_t end_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
};

// The actual stop location for one station track.  It is also a real node,
// allowing route selection to refer to a platform rather than a vague station
// centre point.
struct RailStationStop {
    RailStationId station_id = 0;
    RailNodeId node_id = 0;
    std::uint32_t track_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
};

struct RailSnapQuery {
    double x = 0.0;
    double z = 0.0;
    double radius = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool include_nodes = true;
    bool include_station_ports = true;
    bool include_station_stops = false;
};

struct RailSnapTarget {
    RailSnapKind kind = RailSnapKind::None;
    RailNodeId node_id = 0;
    RailStationId station_id = 0;
    std::uint32_t track_index = 0;
    std::uint32_t end_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double distance = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    // Only populated for DepotPort. Kept trailing so existing aggregate
    // initializers and the binary save schema remain compatible.
    RailDepotId depot_id = 0;
    // Only populated for EdgePoint. Construction projects this point onto the
    // same edge again, splits it, and reuses the resulting junction node.
    RailEdgeId edge_id = 0;
};

struct RailDepot {
    RailDepotId id = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    std::uint32_t trainset_capacity = 8;
    std::uint32_t assigned_trainsets = 0;
    std::vector<RailEdgeId> connected_edges;
    bool enabled = true;
    // Appended in Rail save v7. The depot throat remains x/z; this heading
    // points from the yard towards that throat and fixes the visible site.
    double heading_radians = 0.0;
};

struct RailTrackPlacementRequest {
    double start_x = 0.0;
    double start_z = 0.0;
    double end_x = 0.0;
    double end_z = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool allow_automatic_bridge = true;
    double max_grade = transport::network_maximum_average_grade;
    // Anarchy remains bounded by finite coordinates and non-zero length, but
    // deliberately permits surface track through steep terrain or water.
    bool ignore_environment_constraints = false;
    // Absolute railhead heights for a sampled vertical alignment. Persisted
    // as ordinary node elevations; no second render-only rail geometry.
    std::optional<double> start_elevation;
    std::optional<double> end_elevation;
    // Classify each sampled section from its actual railhead / ground clearance.
    // Use build_tracks_with_earthworks_atomic to commit open cuts alongside
    // surface, viaduct and sufficiently covered tunnel sections.
    bool automatic_structure = false;
    // Preclassified shared profile; retain automatic earthworks without reclassifying each lane.
    std::optional<RailElevationMode> shared_structure;
};

// Classify a sampled, explicit-height rail segment using the same terrain
// clearance rules as the committed construction request.
[[nodiscard]] RailElevationMode classify_rail_structure(
    const RailTrackPlacementRequest& request, const terrain::TerrainHeightfield& terrain);

// Shared by physical soil grading and both construction occupancy checks.
inline constexpr double rail_earthwork_half_width = 3.25;
inline constexpr double rail_earthwork_core_half_width = 2.20;
inline constexpr double rail_portal_pocket_length = 2.0;
struct RailConstructionFootprint {
    double start_x, start_z, end_x, end_z, half_width;
};
// Deep covered track has no surface occupancy, but a connected portal's real
// excavation always does. The extra sample-cell diagonal protects buildings
// from bilinear interpolation beyond the last soil sample touched by a brush.
[[nodiscard]] std::vector<RailConstructionFootprint> rail_construction_footprints(
    const RailTrackPlacementRequest& request, RailElevationMode applied_mode,
    const terrain::TerrainHeightfield& terrain,
    bool start_surface_connection = false, bool end_surface_connection = false);
using RailConstructionOccupancy = std::function<bool(const RailConstructionFootprint&)>;

struct RailConstructionResult {
    RailConstructionStatus status = RailConstructionStatus::InvalidCoordinate;
    RailNodeId from = 0;
    RailNodeId to = 0;
    RailEdgeId edge = 0;
    double length = 0.0;
    double maximum_grade = 0.0;
    double estimated_cost = 0.0;
    bool crosses_water = false;
    RailElevationMode applied_mode = RailElevationMode::Surface;
    [[nodiscard]] bool success() const noexcept { return status == RailConstructionStatus::Valid; }
};

// A construction transaction.  On failure the network is returned to its
// exact pre-call topology and edge_ids is empty; callers can therefore build a
// curve or a double-track pair without leaving orphaned fragments behind.
struct RailBatchConstructionResult {
    RailConstructionStatus status = RailConstructionStatus::InvalidCoordinate;
    std::vector<RailConstructionResult> segments;
    std::vector<RailEdgeId> edge_ids;
    std::size_t failed_segment = static_cast<std::size_t>(-1);
    std::string error;
    [[nodiscard]] bool success() const noexcept {
        return status == RailConstructionStatus::Valid && failed_segment == static_cast<std::size_t>(-1);
    }
};

// A scheduled passenger boarding point.  `stops` on RailService remains the
// station-level compatibility projection used by existing UI and operations
// code; this record keeps the physical platform/track selected by a line.
//
// A zero `stop_node_id` is accepted only as a legacy station-level input and
// is deterministically resolved to track zero by RailNetwork.  Persisted
// services always contain the resolved real node.  `port_node_id` and
// `platform_index` are source-compatibility fields from the first line-draft
// prototype; new callers use track_index for either supported station layout.
struct RailServiceStop {
    RailStationId station_id = 0;
    union {
        RailNodeId stop_node_id = 0;
        RailNodeId port_node_id;
    };
    std::uint32_t platform_index = 0;
    std::uint32_t track_index = 0;

    [[nodiscard]] constexpr bool has_explicit_stop() const noexcept {
        return stop_node_id != 0U || platform_index != 0U || track_index != 0U;
    }
    [[nodiscard]] constexpr bool has_explicit_port() const noexcept {
        return has_explicit_stop();
    }

    friend constexpr bool operator==(const RailServiceStop& first,
        const RailServiceStop& second) noexcept {
        return first.station_id == second.station_id &&
            first.stop_node_id == second.stop_node_id &&
            first.platform_index == second.platform_index &&
            first.track_index == second.track_index;
    }
};

// Shared by the physical fleet and timetable estimator.
struct RailVehicleMotionSpec {
    double train_length_metres = 0.0;
    double maximum_speed_kmh = 0.0;
    double acceleration_metres_per_second_squared = 0.0;
    double deceleration_metres_per_second_squared = 0.0;
};
inline constexpr std::uint32_t default_rail_car_count = 3U;
inline constexpr std::uint32_t default_rail_capacity_per_car = 80U;
inline constexpr double default_rail_service_body_span = 58.89;
inline constexpr RailVehicleMotionSpec default_rail_service_motion_spec{
    default_rail_service_body_span + 2.0 * train_end_overhang_metres, 100.0, 1.0, 1.3};

// Motion of a catalog formation. The generic three-car stock resolves to the
// exact historic default (bit-identical), so legacy services stay "default".
[[nodiscard]] constexpr RailVehicleMotionSpec rail_vehicle_motion(
    const RailVehicleTypeSpec& spec, std::uint32_t cars) noexcept {
    RailVehicleMotionSpec motion{rail_vehicle_formation_length(spec, cars),
        spec.maximum_speed_kmh, spec.acceleration_metres_per_second_squared,
        spec.deceleration_metres_per_second_squared};
    const auto same_value = [](double first, double second) {
        return first - second < 1.0e-9 && second - first < 1.0e-9;
    };
    if (same_value(motion.train_length_metres, default_rail_service_motion_spec.train_length_metres) &&
        same_value(motion.maximum_speed_kmh, default_rail_service_motion_spec.maximum_speed_kmh) &&
        same_value(motion.acceleration_metres_per_second_squared,
            default_rail_service_motion_spec.acceleration_metres_per_second_squared) &&
        same_value(motion.deceleration_metres_per_second_squared,
            default_rail_service_motion_spec.deceleration_metres_per_second_squared))
        return default_rail_service_motion_spec;
    return motion;
}

inline constexpr double mtpx_car_pitch_metres = 20.20;
inline constexpr double mtpx_car_body_metres = 19.70;
[[nodiscard]] constexpr bool mtpx_formation_supported(std::uint32_t cars) noexcept {
    const auto* spec = find_rail_vehicle_type(mtpx_1326_vehicle_type_id);
    return spec != nullptr && rail_vehicle_supports_cars(*spec, cars);
}
[[nodiscard]] constexpr RailVehicleMotionSpec mtpx_formation_motion(std::uint32_t cars) noexcept {
    return rail_vehicle_motion(*find_rail_vehicle_type(mtpx_1326_vehicle_type_id), cars);
}

// Track reservation factor (線路確保係数): an integer priority weight of a
// service type when several services compete for the same track. RailNetwork
// uses it when the summed demand for paths on a shared edge exceeds that
// edge's capacity: the paths are divided by weighted max-min fair share, so a
// type with factor 3 receives three times the paths of a factor-1 type while
// both still want more than they get. The runtime has no cross-service block
// arbitration, so the factor has no other effect.
inline constexpr std::uint32_t minimum_rail_reservation_factor = 1U;
inline constexpr std::uint32_t maximum_rail_reservation_factor = 10U;
inline constexpr std::uint32_t default_rail_reservation_factor = 1U;

struct RailService {
    RailServiceId id = 0;
    std::string name;
    RailServiceType type = RailServiceType::Local;
    // Independent passenger-facing type label; empty means the legacy type label.
    std::string display_name;
    RailOperatingState state = RailOperatingState::Suspended;
    RailDepotId depot_id = 0;
    std::vector<RailEdgeId> route_edges;
    // Compatibility projection for systems that currently operate at
    // station granularity.  It is kept in lockstep with stop_points.
    std::vector<RailStationId> stops;
    // Exact boarding points, one for every entry in stops.
    std::vector<RailServiceStop> stop_points;
    std::vector<bool> stopping_pattern;
    std::uint32_t assigned_trainsets = 0;
    double color_r = 0.25;
    double color_g = 0.75;
    double color_b = 1.0;
    // Resolved formation is persisted; timing data below is rebuilt from topology.
    RailVehicleMotionSpec motion = default_rail_service_motion_spec;
    std::uint32_t vehicle_capacity = default_rail_car_count * default_rail_capacity_per_car;
    std::uint64_t timing_signature = 0U;
    double running_minutes = 0.0;
    double intermediate_dwell_minutes = 0.0;
    double turnaround_minutes = 0.0;
    double journey_minutes = 0.0;
    std::vector<double> forward_arrivals;
    std::vector<double> backward_arrivals;
    double cycle_time_minutes = 0.0;
    double headway_minutes = 0.0;
    double frequency_per_hour = 0.0;
    double capacity_per_hour = 0.0;
    double ridership_per_hour = 0.0;
    double waiting_time_minutes = 0.0;
    double load_factor = 0.0;
    double operating_cost_per_hour = 0.0;
    // Immutable Asset Builder revision used to reconstruct the generated
    // train after loading a city.  Empty is the compatibility value for
    // Rail v1-v3 services and preserves their historic state hash.
    assets::AssetRevision vehicle_asset{};
    // A physical passenger line may expose several stopping patterns.  Each
    // pattern remains an independently operated service, while line_id lets
    // the player UI manage several named types in one authoritative sheet.
    // Old saves migrate to line_id == id.
    std::uint64_t line_id = 0U;
    // Fare paid once for boarding this service.  It participates in both
    // passenger choice and municipal rail revenue.
    double fare = 2.5;
    // A circular service (made by the route-sheet line tool) runs every
    // train forward through stop_points and wraps from the last stop back to
    // the origin (stop_points.front()); the origin is NOT repeated at the end.
    // A station may appear twice (outbound and return visits). Trains reverse
    // only where the route itself turns back at a stop. A non-circular
    // (legacy) service shuttles between its first and last stop.
    bool circular = false;
    // Catalog vehicle (rail_vehicle_catalog.h) and car count. motion and
    // vehicle_capacity are derived from them by set_service_vehicle; an
    // authored/custom formation keeps its own motion.
    std::string vehicle_type{generic_commuter_vehicle_type_id};
    std::uint32_t car_count = default_rail_car_count;
    std::uint32_t reservation_factor = default_rail_reservation_factor;
};

[[nodiscard]] inline std::uint32_t mtpx_formation_cars(const RailService& service) noexcept {
    return service.car_count == 0U ? default_rail_car_count : service.car_count;
}

// Adopts the catalog vehicle whose formation motion equals service.motion
// (length and speed), leaving vehicle_type/car_count untouched otherwise.
// Returns whether a catalog formation matched.
bool adopt_catalog_vehicle_for_motion(RailService& service) noexcept;

// Number of stop visits a runtime plan walks: a circular route returns to
// its origin, so the origin is visited again at the end of the cycle.
[[nodiscard]] inline std::size_t rail_service_cycle_stop_count(const RailService& service) noexcept {
    return service.stops.size() + (service.circular && !service.stops.empty() ? 1U : 0U);
}
// Maps a cycle visit index (see rail_service_cycle_stop_count) back to the
// service's stop index.
[[nodiscard]] inline std::size_t rail_service_cycle_stop_index(const RailService& service,
    std::size_t visit) noexcept {
    return visit < service.stops.size() ? visit : 0U;
}

// Result of RailNetwork::set_service_vehicle.
enum class RailServiceVehicleStatus : std::uint8_t {
    Applied,
    ServiceMissing,
    UnknownVehicleType,
    UnsupportedCarCount,
    // Only for a running service: a stopping platform is shorter than the
    // requested formation, so the live fleet could not be rebound safely.
    PlatformTooShortWhileRunning,
};

// Result of RailNetwork::set_stop_platform.
enum class RailStopPlatformStatus : std::uint8_t {
    Applied,
    ServiceMissing,
    StopMissing,
    // The station has a single track, or no other track can be routed from
    // the adjacent stops.
    NoRoutableTrack,
};

struct RailOperationsMetrics {
    std::uint64_t tick = 0;
    std::uint64_t passenger_trips = 0;
    std::uint64_t unserved_passengers = 0;
    double mean_headway_minutes = 0.0;
    double mean_waiting_time_minutes = 0.0;
    double mean_travel_time_minutes = 0.0;
    double mean_load_factor = 0.0;
    double rail_mode_share = 0.0;
    double road_relief = 0.0;
    double accessibility = 0.0;
    std::size_t overloaded_services = 0;
    std::size_t overloaded_stations = 0;
    std::size_t congested_edges = 0;
    std::uint64_t evaluated_station_candidates = 0;
    std::uint64_t transfer_candidates = 0;
    double operations_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct RailPersistentState {
    std::vector<RailNode> nodes;
    std::vector<RailEdge> edges;
    std::vector<RailStation> stations;
    std::vector<RailDepot> depots;
    std::vector<RailService> services;
    RailOperationsMetrics metrics{};
    RailNodeId next_node_id = 1;
    RailEdgeId next_edge_id = 1;
    RailStationId next_station_id = 1;
    RailDepotId next_depot_id = 1;
    RailServiceId next_service_id = 1;
    std::vector<RailBundle> bundles;
    RailBundleId next_bundle_id = 1;
    RailBuildOperationId next_build_operation_id = 1;
};

// Derived hourly demand inputs. Population/jobs are supplied by the live city,
// never inferred from train capacity. Distances are in metres.
struct RailDemandLocation {
    double x = 0.0, z = 0.0;
    double residents = 0.0, workers = 0.0, jobs = 0.0, customers = 0.0;
    std::size_t chunk = 0;
};
struct RailStationDemand {
    RailStationId id = 0;
    double boardings = 0.0, alightings = 0.0, waiting = 0.0, denied_per_hour = 0.0;
};
struct RailDemandSummary {
    // All trips and station boardings are hourly average flows, not populations.
    double trips = 0.0, served = 0.0, denied = 0.0;
    double commute_trips = 0.0, diverted_commute_trips = 0.0, accessible_trips = 0.0;
    double fare_per_hour = 0.0, operating_per_hour = 0.0;
    std::vector<double> chunk_share;
    std::vector<RailStationDemand> stations;
};
class RailNetwork {
public:
    RailNetwork() = default;

    RailConstructionResult build_track(const RailTrackPlacementRequest& request,
        const terrain::TerrainHeightfield& terrain, const terrain::WaterGeographySnapshot* water = nullptr,
        RailConstructionEdgeRecord* record = nullptr);
    [[nodiscard]] RailConstructionResult validate_track(
        const RailTrackPlacementRequest& request,
        const terrain::TerrainHeightfield& terrain,
        const terrain::WaterGeographySnapshot* water = nullptr) const;
    [[nodiscard]] RailBatchConstructionResult build_tracks_atomic(
        std::span<const RailTrackPlacementRequest> requests,
        const terrain::TerrainHeightfield& terrain,
        const terrain::WaterGeographySnapshot* water = nullptr);
    // Commits graph plus local, reversible cut earthworks as one transaction.
    // Full terrain copies are unnecessary: only affected sample deltas survive.
    [[nodiscard]] RailBatchConstructionResult build_tracks_with_earthworks_atomic(
        std::span<const RailTrackPlacementRequest> requests,
        terrain::TerrainHeightfield& terrain, terrain::TerrainEditResult& earthwork,
        const terrain::WaterGeographySnapshot* water = nullptr,
        const RailConstructionOccupancy& occupied = {},
        const RailPlayerBundleRequest* bundle_request = nullptr);
    RailStationId add_station(double x, double z, std::string name,
        const terrain::TerrainHeightfield& terrain, std::uint32_t platforms = 2,
        RailElevationMode elevation_mode = RailElevationMode::Surface,
        StationDocumentRevision document_revision = {},
        RailStationLayout layout = RailStationLayout::LegacyCompact,
        double heading_radians = 0.0, double platform_length_metres = 0.0,
        bool civic_concourse = false);
    // Network-only preflight. The caller must validate the prospective station
    // site against land, terrain, buildings/roads and physical train occupancy.
    // Successful extension preserves every station/stop/node/edge/service ID;
    // only station port positions and adjacent edge lengths change. Unsafe
    // approaches and active services are rejected without changing the graph.
    [[nodiscard]] RailStationExtensionResult preview_station_extension(
        RailStationId station, double platform_length_metres) const;
    [[nodiscard]] RailStationExtensionResult extend_station(
        RailStationId station, double platform_length_metres);
    // Network-only transactions: the app validates land, terrain, collision and
    // finances on the returned candidate, then rechecks before commit. Anarchy
    // may bypass spatial collision only; these structural rules always apply.
    [[nodiscard]] RailStationModuleResult preview_station_module_add(
        RailStationId station, RailStationModuleKind kind,
        RailStationModuleSlotId slot) const;
    [[nodiscard]] RailStationModuleResult add_station_module(
        RailStationId station, RailStationModuleKind kind,
        RailStationModuleSlotId slot);
    [[nodiscard]] RailStationModuleResult preview_station_module_remove(
        RailStationId station, RailStationModuleId module) const;
    [[nodiscard]] RailStationModuleResult remove_station_module(
        RailStationId station, RailStationModuleId module);
    // Retargeting is intentionally explicit and revision-valued: callers
    // cannot mutate the document behind already-placed stations.
    bool set_station_document(RailStationId station, StationDocumentRevision document_revision);
    RailDepotId add_depot(double x, double z, const terrain::TerrainHeightfield& terrain,
        std::uint32_t trainset_capacity = 8, double heading_radians = 0.0);
    bool set_service_formation(RailServiceId, RailVehicleMotionSpec, std::uint32_t capacity);
    bool remove_edge(RailEdgeId id);
    // Removes the section containing `id`. Bundles stop at stations, endpoints,
    // junctions and bundle changes across any lane; edge_fraction locates the
    // click along the edge's from-to direction. Unbundled tracks retain the
    // existing corner and elevation boundaries.
    [[nodiscard]] std::size_t remove_track_section(RailEdgeId id, double edge_fraction = 0.5);
    // Player-built edges from the same nonzero operation, across all lanes.
    [[nodiscard]] std::vector<RailEdgeId> edges_in_build_operation(RailEdgeId id) const;
    [[nodiscard]] std::size_t remove_build_operation(RailEdgeId id);
    bool remove_station(RailStationId id);
    bool remove_depot(RailDepotId id);
    RailServiceId create_service(std::string name, RailServiceType type,
        std::span<const RailStationId> stops, std::span<const RailEdgeId> route_edges);
    // Creates a service pinned to real station stop nodes.  The legacy
    // station-only overload above remains valid and deterministically maps
    // each station to its track-zero stop before delegating here.
    RailServiceId create_service(std::string name, RailServiceType type,
        std::span<const RailServiceStop> stops, std::span<const RailEdgeId> route_edges);
    // Creates a closed-cycle service: `stops` lists the origin first and the
    // origin is NOT repeated at the end; `route_edges` must include the
    // closing leg from the last stop back to the origin.
    RailServiceId create_circular_service(std::string name, RailServiceType type,
        std::span<const RailServiceStop> stops, std::span<const RailEdgeId> route_edges);
    // Adds another stopping pattern to an existing physical line.  The new
    // service shares the source route and station/platform sequence, starts
    // suspended with no assigned trainsets, and receives a deterministic
    // endpoint-only pattern for rapid/express operation.
    RailServiceId create_service_variant(RailServiceId source,
        RailServiceType type);
    // Route-sheet 複製: a new Custom type on the same line copying the stop
    // pattern, platforms, vehicle, fare and reservation factor. It takes as
    // many trainsets as the source has and the source depot can still hold
    // (possibly zero) and starts suspended.
    RailServiceId duplicate_service(RailServiceId source);
    // Physical route through ordered stop points; a circular route also
    // includes the closing leg back to the first stop. Empty when any leg is
    // unroutable.
    [[nodiscard]] std::vector<RailEdgeId> route_for_stop_points(
        std::span<const RailServiceStop> stops, bool circular) const;
    // Cycles the platform track of one stop visit to the next (delta > 0) or
    // previous (delta < 0) routable track of that station, wrapping around and
    // skipping tracks whose adjacent legs cannot be routed. The route is
    // rebuilt; stops/stop_points/stopping_pattern stay in lockstep.
    RailStopPlatformStatus set_stop_platform(RailServiceId id, std::size_t stop_index, int delta);
    // Stop (true) or pass (false) every visit of `station`. The origin of a
    // circular service always stops; at least two visits must stop.
    bool set_station_stop(RailServiceId id, RailStationId station, bool stop);
    // Selects a catalog vehicle; motion and capacity derive from the catalog.
    RailServiceVehicleStatus set_service_vehicle(RailServiceId id,
        std::string_view vehicle_type, std::uint32_t cars);
    // Clamped to [minimum, maximum]_rail_reservation_factor.
    bool set_service_reservation_factor(RailServiceId id, std::uint32_t factor);
    bool remove_service(RailServiceId id);
    [[nodiscard]] std::size_t remove_line(std::uint64_t line_id);
    // Returns the shortest enabled physical rail path between station
    // connection points.  An empty result means the stations are not joined
    // by snapped rail nodes, so callers must not present a fictional route.
    [[nodiscard]] std::vector<RailEdgeId> route_between_stations(
        RailStationId from, RailStationId to) const;
    // Resolves the shortest enabled physical path from one exact station
    // stop node to another.  Structural station-internal edges participate
    // in the graph but are omitted from the returned player-built route,
    // matching route_between_stations' long-standing contract.
    [[nodiscard]] std::vector<RailEdgeId> route_between_stops(
        const RailServiceStop& from, const RailServiceStop& to) const;
    // Station topology is derived from the legacy station centre on restore,
    // so these accessors are safe for both new games and v1 saves.
    [[nodiscard]] std::vector<RailStationPort> station_ports(RailStationId station) const;
    [[nodiscard]] std::vector<RailStationStop> station_stops(RailStationId station) const;
    [[nodiscard]] bool is_station_topology_node(RailStationId station, RailNodeId node) const;
    // Generic stations normally face east-west.  A restored legacy station
    // whose centre is an endpoint of an authored approach instead inherits
    // that approach tangent, keeping its physical ports and render asset on
    // the same axis as the railway.
    [[nodiscard]] double station_heading_radians(RailStationId station) const noexcept;
    // Selection covers the visible station site instead of a tiny radius at
    // its topology centre. This includes platforms, canopies and the ticket
    // hall while remaining rotation-aware for road-aligned placement.
    [[nodiscard]] bool station_contains_point(RailStationId station,
        double x, double z, double padding = 0.75) const noexcept;
    [[nodiscard]] std::optional<RailStationStop> station_stop(RailStationId station,
        std::uint32_t track_index) const;
    // Validates an explicit platform stop, or resolves a legacy station-only
    // request to its deterministic track-zero stop.
    [[nodiscard]] std::optional<RailServiceStop> resolve_service_stop(
        const RailServiceStop& stop) const;
    // Chooses a deterministic platform for a broad station click. With a
    // previous stop, the shortest connected platform wins; direct stop-point
    // clicks may still bypass this helper to explicitly select a track.
    [[nodiscard]] std::optional<RailServiceStop> preferred_service_stop(
        RailStationId station,
        const std::optional<RailServiceStop>& previous = std::nullopt) const;
    // Resolve a canonical endpoint of the fixed two-track station.  The
    // parallel helper returns the other track at the same throat; the
    // opposite helper stays on the same track and returns its other throat.
    // Together they let construction submit a true two-track approach as one
    // atomic batch, rather than offsetting a snapped endpoint away from its
    // real rail node.
    [[nodiscard]] std::optional<RailStationPort> station_port(RailStationId station,
        std::uint32_t track_index, std::uint32_t end_index) const;
    [[nodiscard]] std::optional<RailStationPort> parallel_station_port(
        RailStationId station, std::uint32_t track_index, std::uint32_t end_index) const;
    [[nodiscard]] std::optional<RailStationPort> opposite_station_port(
        RailStationId station, std::uint32_t track_index, std::uint32_t end_index) const;
    // Convenience overload for a fresh StationPort snap target.  A stale or
    // non-port target is rejected instead of guessing a different endpoint.
    [[nodiscard]] std::optional<RailStationPort> parallel_station_port(
        const RailSnapTarget& target) const;
    // Resolves the other physical rail beside a snapped public track. This is
    // used by double-track construction so snapping one member never silently
    // downgrades the requested pair to a single track.
    [[nodiscard]] std::optional<RailSnapTarget> parallel_track_target(
        const RailSnapTarget& target, double nominal_spacing = 4.4) const;
    [[nodiscard]] std::optional<RailSnapTarget> find_snap_target(const RailSnapQuery& query) const;
    bool set_service_pattern(RailServiceId id, std::span<const bool> stopping_pattern);
    bool set_service_pattern(RailServiceId id, std::span<const std::uint8_t> stopping_pattern);
    bool set_service_name(RailServiceId id, std::string name);
    bool set_service_display_name(RailServiceId id, std::string name);
    bool set_service_color(RailServiceId id, double red, double green, double blue);
    bool set_line_name(std::uint64_t line_id, std::string name);
    bool set_service_fare(RailServiceId id, double fare);
    bool assign_depot(RailServiceId id, RailDepotId depot);
    bool assign_trainsets(RailServiceId id, std::uint32_t trainsets);
    bool set_service_vehicle_asset(RailServiceId id,
        assets::AssetRevision vehicle_asset);
    // A nonzero `trainsets_override` evaluates the service as if it had that
    // many trainsets (the route sheet warns about a type with zero trainsets
    // that still could not operate once trains are assigned).
    [[nodiscard]] RailServiceOpeningResult service_opening_status(
        RailServiceId id, std::uint32_t trainsets_override = 0U) const;
    // Rebuilds the stop-to-stop route for services invalidated by track
    // editing. Repaired services become Suspended rather than silently
    // launching trains; the player can inspect the preflight result and
    // explicitly resume them. Track construction calls this automatically.
    [[nodiscard]] std::size_t repair_disconnected_services();
    bool set_service_state(RailServiceId id, RailOperatingState state);
    void tick(std::uint64_t tick);
    // Disabling reuse retains the original exhaustive algorithm for deterministic
    // regression/performance comparisons. It never changes the demand model.
    void update_passenger_demand(std::span<const RailDemandLocation> locations,
        std::size_t chunk_count, bool reuse_static_work = true);
    // Reconcile modal choice against the latest physically solved demand.
    // Caps origin-chunk rail shares and actual fares/ridership without changing
    // train supply or upkeep. Repeated calls use the same raw baseline.
    bool apply_modal_demand_limits(std::span<const double> max_chunk_shares);
    struct DemandWorkMetrics {
        std::size_t station_distance_tests = 0, location_cache_hits = 0;
        std::size_t route_searches = 0, route_cache_hits = 0;
    };
    [[nodiscard]] const DemandWorkMetrics& demand_work_metrics() const noexcept { return demand_work_metrics_; }
    [[nodiscard]] const RailDemandSummary& demand() const noexcept { return demand_; }

    // Allocate an operation before creating one or more bundles. Zero means exhaustion.
    [[nodiscard]] RailBuildOperationId allocate_build_operation_id() noexcept;
    // Each lane supplies ordered centreline intervals and edge directions.
    [[nodiscard]] RailBundleId create_bundle(RailBuildOperationId operation,
        std::span<const RailAlignmentPoint> centreline, double spacing,
        const std::vector<std::vector<RailBundleEdge>>& edges_per_lane,
        std::string* error = nullptr);
    [[nodiscard]] std::span<const RailBundle> bundles() const noexcept { return bundles_; }
    [[nodiscard]] const RailBundle* bundle(RailBundleId id) const noexcept;
    // Returns one point per lane, or nullopt if s cannot be resolved for every lane.
    // At a shared interval endpoint, the lower edge ID is selected.
    [[nodiscard]] std::optional<std::vector<RailBundleLanePoint>> resolve_bundle_station(
        RailBundleId bundle, double s) const;
    // Resolves a free end of a multi-lane bundle from any of its end nodes.
    [[nodiscard]] std::optional<RailBundleEnd> find_bundle_end_at_node(RailNodeId node) const;
    [[nodiscard]] bool validate_bundles(std::string* error = nullptr) const;

    [[nodiscard]] std::span<const RailNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const RailEdge> edges() const noexcept { return edges_; }
    [[nodiscard]] std::span<const RailStation> stations() const noexcept { return stations_; }
    // Read-only preview identity; deleted IDs are not reused.
    [[nodiscard]] RailStationId next_station_id() const noexcept { return next_station_id_; }
    [[nodiscard]] std::span<const RailDepot> depots() const noexcept { return depots_; }
    [[nodiscard]] std::span<const RailService> services() const noexcept { return services_; }
    [[nodiscard]] bool depot_has_physical_connection(RailDepotId depot) const noexcept;
    [[nodiscard]] bool depot_reaches_route(RailDepotId depot,
        std::span<const RailEdgeId> route_edges) const;
    [[nodiscard]] const RailOperationsMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] RailPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const RailPersistentState& state, std::string* error = nullptr);

private:
    struct DemandLink {
        std::size_t to = 0, service = 0;
        double minutes = 0;
        bool operator==(const DemandLink&) const = default;
    };
    struct DemandPath {
        std::vector<double> distance;
        std::vector<std::size_t> previous, via;
    };
    struct DemandLocationAccess {
        double x = 0, z = 0, distance = 500;
        std::size_t station = 0;
        bool valid = false;
    };
    // Derived-only, value-owned caches: network copies and restored games cannot
    // alias mutable workspaces. Exact ordered keys avoid hash collision hazards.
    struct DemandCache {
        std::vector<std::array<std::uint64_t, 3>> station_keys;
        std::map<std::pair<std::int64_t, std::int64_t>, std::vector<std::size_t>> station_cells;
        std::vector<DemandLocationAccess> locations;
        std::vector<std::vector<DemandLink>> graph;
        std::vector<DemandPath> paths;
        std::size_t service_count = 0;
        bool grid_valid = false;
    } demand_cache_;
    DemandWorkMetrics demand_work_metrics_{};
    RailDemandSummary demand_{};
    struct ModalDemandJourney {
        std::size_t from = 0, to = 0;
        double wanted = 0.0, fare = 0.0;
        std::vector<DemandLink> legs;
        double served = 0.0, denied = 0.0;
    };
    struct ModalDemandOrigin {
        std::size_t station = 0, chunk = 0;
        double trips = 0.0, commute = 0.0;
    };
    // Derived, value-owned ledgers. RailPersistentState remains unchanged;
    // loading or topology edits require a fresh physical demand solve.
    [[nodiscard]] RailNode* find_node(RailNodeId id) noexcept;
    [[nodiscard]] RailEdge* find_edge(RailEdgeId id) noexcept;
    [[nodiscard]] RailStation* find_station(RailStationId id) noexcept;
    [[nodiscard]] RailDepot* find_depot(RailDepotId id) noexcept;
    [[nodiscard]] RailService* find_service(RailServiceId id) noexcept;
    [[nodiscard]] const RailNode* find_node(RailNodeId id) const noexcept;
    [[nodiscard]] const RailEdge* find_edge(RailEdgeId id) const noexcept;
    [[nodiscard]] const RailStation* find_station(RailStationId id) const noexcept;
    [[nodiscard]] const RailDepot* find_depot(RailDepotId id) const noexcept;
    [[nodiscard]] const RailService* find_service(RailServiceId id) const noexcept;
    [[nodiscard]] RailNodeId split_edge_at(RailEdgeId edge, double x, double z,
        RailConstructionEdgeRecord* record = nullptr);
    void reroute_services_after_split(std::span<const RailServiceId> services);
    void ensure_station_topology();
    // A depot can exist before its approach track. Its throat is backed by an
    // isolated surface node which later construction snaps to and reuses.
    void ensure_depot_topology();
    void recount_depot_trainsets() noexcept;
    void remove_bundle_edge(RailEdgeId id);
    void recompute_hash() noexcept;
    void recompute_connectivity();

    std::vector<RailNode> nodes_;
    std::vector<RailEdge> edges_;
    std::vector<RailBundle> bundles_;
    RailBundleId next_bundle_id_ = 1;
    RailBuildOperationId next_build_operation_id_ = 1;
    std::vector<RailStation> stations_;
    std::vector<RailDepot> depots_;
    std::vector<RailService> services_;
    RailOperationsMetrics metrics_{};
    RailNodeId next_node_id_ = 1;
    RailEdgeId next_edge_id_ = 1;
    RailStationId next_station_id_ = 1;
    RailDepotId next_depot_id_ = 1;
    RailServiceId next_service_id_ = 1;
    RailDemandSummary modal_raw_demand_{};
    std::vector<ModalDemandJourney> modal_journeys_;
    std::vector<ModalDemandOrigin> modal_origin_points_;
    std::vector<double> modal_station_origins_, modal_station_served_;
    std::uint64_t modal_baseline_hash_ = 0;
    bool has_modal_baseline_ = false;
};

} // namespace metroplex::rail
