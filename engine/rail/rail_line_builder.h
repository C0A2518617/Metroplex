#pragma once

#include "engine/rail/rail_network.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::rail {

// A reference to a passenger boarding point.  The station id is always
// required.  The remaining fields are deliberately optional metadata for a
// future station-port topology: current saves can use a station-level stop,
// while a station implementation with real platform/track ports can pin a
// service to the exact RailNodeId that owns the stop.
struct RailStationStopRef {
    RailStationId station_id = 0;
    RailNodeId port_node_id = 0;
    std::uint32_t platform_index = 0;
    std::uint32_t track_index = 0;

    [[nodiscard]] constexpr bool has_explicit_port() const noexcept {
        return port_node_id != 0U || platform_index != 0U || track_index != 0U;
    }

    friend constexpr bool operator==(const RailStationStopRef&,
        const RailStationStopRef&) noexcept = default;
};

enum class RailLineStopStatus : std::uint8_t {
    Valid,
    StationMissing,
    StopPointMissing,
    StopPointUnsupported,
};

struct RailLineStopResolution {
    RailLineStopStatus status = RailLineStopStatus::StationMissing;

    [[nodiscard]] constexpr bool success() const noexcept {
        return status == RailLineStopStatus::Valid;
    }
};

enum class RailLinePathStatus : std::uint8_t {
    Valid,
    FromStopInvalid,
    ToStopInvalid,
    SameStation,
    IncompatibleElevation,
    Disconnected,
    EmptyPath,
};

struct RailLinePathResolution {
    RailLinePathStatus status = RailLinePathStatus::Disconnected;
    std::vector<RailEdgeId> route_edges;

    [[nodiscard]] bool success() const noexcept {
        return status == RailLinePathStatus::Valid && !route_edges.empty();
    }
};

// The builder owns draft semantics only.  Pathfinding remains in RailNetwork
// (or in a later station-port-aware adapter), so constructing a line cannot
// accidentally fork an independent topology implementation.
class RailLinePathResolver {
public:
    virtual ~RailLinePathResolver() = default;

    [[nodiscard]] virtual RailLineStopResolution validate_stop(
        const RailNetwork&, const RailStationStopRef&) const = 0;
    [[nodiscard]] virtual RailLinePathResolution resolve_leg(
        const RailNetwork&, const RailStationStopRef& from,
        const RailStationStopRef& to) const = 0;
};

// Compatibility adapter for the current RailNetwork API.  It only accepts a
// station-level stop and delegates every path query to
// RailNetwork::route_between_stations.  A future port resolver can be passed
// to RailLineBuilder without changing its draft/save-facing API.
class StationLevelRailLinePathResolver final : public RailLinePathResolver {
public:
    [[nodiscard]] RailLineStopResolution validate_stop(
        const RailNetwork&, const RailStationStopRef&) const override;
    [[nodiscard]] RailLinePathResolution resolve_leg(
        const RailNetwork&, const RailStationStopRef& from,
        const RailStationStopRef& to) const override;
};

enum class RailLineIssueSeverity : std::uint8_t { Warning, Error };

enum class RailLineIssueCode : std::uint8_t {
    NoActiveDraft,
    NameRequired,
    NameTooLong,
    NameHasControlCharacter,
    InvalidServiceType,
    AtLeastTwoStopsRequired,
    StationMissing,
    StopPointMissing,
    StopPointUnsupported,
    ConsecutiveStopsUseSameStation,
    StopsHaveIncompatibleElevation,
    StopsAreDisconnected,
    ResolvedLegIsEmpty,
    LegCountMismatch,
    LegEndpointsMismatch,
    RouteEdgeMissing,
    RouteEdgeDisabled,
    ServiceCreationRejected,
};

struct RailLineDraftIssue {
    RailLineIssueSeverity severity = RailLineIssueSeverity::Error;
    RailLineIssueCode code = RailLineIssueCode::NoActiveDraft;
    std::size_t stop_index = static_cast<std::size_t>(-1);
    std::size_t leg_index = static_cast<std::size_t>(-1);
    RailStationId station_id = 0;
    RailEdgeId edge_id = 0;
};

[[nodiscard]] std::string_view rail_line_issue_message(RailLineIssueCode) noexcept;

struct RailLineLeg {
    RailStationStopRef from{};
    RailStationStopRef to{};
    std::vector<RailEdgeId> route_edges;

    friend bool operator==(const RailLineLeg&, const RailLineLeg&) = default;
};

struct RailLineDraft {
    std::string name;
    RailServiceType type = RailServiceType::Local;
    std::vector<RailStationStopRef> stops;
    std::vector<RailLineLeg> legs;
};

struct RailLineValidation {
    std::vector<RailLineDraftIssue> issues;

    [[nodiscard]] bool can_finalize() const noexcept;
    [[nodiscard]] bool has_errors() const noexcept;
};

struct RailLineDraftMutationResult {
    bool changed = false;
    std::size_t stop_index = static_cast<std::size_t>(-1);
    std::size_t leg_index = static_cast<std::size_t>(-1);
    RailLineValidation validation;
};

struct RailLineFinalizeResult {
    RailServiceId service_id = 0;
    RailLineValidation validation;

    [[nodiscard]] bool success() const noexcept {
        return service_id != 0U && validation.can_finalize();
    }
};

// Transactional multi-stop draft builder.  A rejected append and a failed
// refresh leave the old draft untouched.  Finalize consumes a valid draft so
// a repeated UI click cannot create duplicate services.
class RailLineBuilder {
public:
    explicit RailLineBuilder(const RailLinePathResolver& resolver) noexcept;

    void begin(std::string name, RailServiceType type);
    void clear() noexcept;
    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] const RailLineDraft* draft() const noexcept;

    void set_name(std::string name);
    void set_service_type(RailServiceType type) noexcept;
    [[nodiscard]] RailLineDraftMutationResult append_stop(
        const RailNetwork&, RailStationStopRef stop);
    [[nodiscard]] RailLineDraftMutationResult remove_last_stop();
    [[nodiscard]] RailLineDraftMutationResult refresh_legs(const RailNetwork&);
    [[nodiscard]] RailLineValidation validate(const RailNetwork&) const;
    [[nodiscard]] RailLineFinalizeResult finalize(RailNetwork&);

private:
    [[nodiscard]] RailLineValidation validate_stop(
        const RailNetwork&, const RailStationStopRef&, std::size_t stop_index) const;
    [[nodiscard]] RailLineValidation validate_leg_edges(
        const RailNetwork&, const RailLineLeg&, std::size_t leg_index) const;

    const RailLinePathResolver* resolver_ = nullptr;
    std::optional<RailLineDraft> draft_;
};

} // namespace metroplex::rail
