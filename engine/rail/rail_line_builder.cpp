#include "engine/rail/rail_line_builder.h"

#include <algorithm>
#include <utility>

namespace metroplex::rail {
namespace {

constexpr std::size_t unknown_index = static_cast<std::size_t>(-1);
constexpr std::size_t maximum_line_name_bytes = 96U;

const RailStation* find_station(const RailNetwork& network, RailStationId id) noexcept {
    const auto found = std::find_if(network.stations().begin(), network.stations().end(),
        [id](const RailStation& station) { return station.id == id; });
    return found == network.stations().end() ? nullptr : &*found;
}

const RailEdge* find_edge(const RailNetwork& network, RailEdgeId id) noexcept {
    const auto found = std::find_if(network.edges().begin(), network.edges().end(),
        [id](const RailEdge& edge) { return edge.id == id; });
    return found == network.edges().end() ? nullptr : &*found;
}

bool has_control_character(std::string_view value) noexcept {
    return std::any_of(value.begin(), value.end(), [](unsigned char character) {
        return character < 0x20U || character == 0x7fU;
    });
}

bool valid_service_type(RailServiceType type) noexcept {
    switch (type) {
    case RailServiceType::Local:
    case RailServiceType::Rapid:
    case RailServiceType::Express:
    case RailServiceType::Freight:
    case RailServiceType::Custom:
        return true;
    }
    return false;
}

RailLineIssueCode stop_status_issue(RailLineStopStatus status) noexcept {
    switch (status) {
    case RailLineStopStatus::StationMissing:
        return RailLineIssueCode::StationMissing;
    case RailLineStopStatus::StopPointMissing:
        return RailLineIssueCode::StopPointMissing;
    case RailLineStopStatus::StopPointUnsupported:
        return RailLineIssueCode::StopPointUnsupported;
    case RailLineStopStatus::Valid:
        break;
    }
    return RailLineIssueCode::StationMissing;
}

RailLineIssueCode path_status_issue(RailLinePathStatus status) noexcept {
    switch (status) {
    case RailLinePathStatus::FromStopInvalid:
    case RailLinePathStatus::ToStopInvalid:
        return RailLineIssueCode::StopPointMissing;
    case RailLinePathStatus::SameStation:
        return RailLineIssueCode::ConsecutiveStopsUseSameStation;
    case RailLinePathStatus::IncompatibleElevation:
        return RailLineIssueCode::StopsHaveIncompatibleElevation;
    case RailLinePathStatus::Disconnected:
        return RailLineIssueCode::StopsAreDisconnected;
    case RailLinePathStatus::EmptyPath:
        return RailLineIssueCode::ResolvedLegIsEmpty;
    case RailLinePathStatus::Valid:
        break;
    }
    return RailLineIssueCode::StopsAreDisconnected;
}

RailLineIssueCode path_resolution_issue(
    const RailLinePathResolution& resolution) noexcept {
    if (resolution.status == RailLinePathStatus::Valid && resolution.route_edges.empty())
        return RailLineIssueCode::ResolvedLegIsEmpty;
    return path_status_issue(resolution.status);
}

void append_issue(RailLineValidation& result, RailLineIssueCode code,
    std::size_t stop_index = unknown_index, std::size_t leg_index = unknown_index,
    RailStationId station_id = 0U, RailEdgeId edge_id = 0U,
    RailLineIssueSeverity severity = RailLineIssueSeverity::Error) {
    result.issues.push_back({severity, code, stop_index, leg_index, station_id, edge_id});
}

bool append_validation(RailLineValidation& destination, const RailLineValidation& source) {
    if (source.issues.empty()) return false;
    destination.issues.insert(destination.issues.end(), source.issues.begin(), source.issues.end());
    return true;
}

} // namespace

RailLineStopResolution StationLevelRailLinePathResolver::validate_stop(
    const RailNetwork& network, const RailStationStopRef& stop) const {
    if (find_station(network, stop.station_id) == nullptr)
        return {RailLineStopStatus::StationMissing};
    return network.resolve_service_stop(stop) ?
        RailLineStopResolution{RailLineStopStatus::Valid} :
        RailLineStopResolution{RailLineStopStatus::StopPointMissing};
}

RailLinePathResolution StationLevelRailLinePathResolver::resolve_leg(
    const RailNetwork& network, const RailStationStopRef& from,
    const RailStationStopRef& to) const {
    const auto from_status = validate_stop(network, from);
    if (!from_status.success()) return {RailLinePathStatus::FromStopInvalid, {}};
    const auto to_status = validate_stop(network, to);
    if (!to_status.success()) return {RailLinePathStatus::ToStopInvalid, {}};
    if (from.station_id == to.station_id) return {RailLinePathStatus::SameStation, {}};
    auto route = network.route_between_stops(from, to);
    if (route.empty()) return {RailLinePathStatus::Disconnected, {}};
    return {RailLinePathStatus::Valid, std::move(route)};
}

std::string_view rail_line_issue_message(RailLineIssueCode code) noexcept {
    switch (code) {
    case RailLineIssueCode::NoActiveDraft:
        return "Start a rail line before editing stops.";
    case RailLineIssueCode::NameRequired:
        return "A line name is required.";
    case RailLineIssueCode::NameTooLong:
        return "A line name must be at most 96 bytes.";
    case RailLineIssueCode::NameHasControlCharacter:
        return "A line name cannot contain control characters.";
    case RailLineIssueCode::InvalidServiceType:
        return "The selected rail service type is not supported.";
    case RailLineIssueCode::AtLeastTwoStopsRequired:
        return "Add at least two stops before finalizing the line.";
    case RailLineIssueCode::StationMissing:
        return "The selected station no longer exists.";
    case RailLineIssueCode::StopPointMissing:
        return "The selected station stop point no longer exists.";
    case RailLineIssueCode::StopPointUnsupported:
        return "This station has no connected stop-point topology yet.";
    case RailLineIssueCode::ConsecutiveStopsUseSameStation:
        return "Consecutive stops must use different stations.";
    case RailLineIssueCode::StopsHaveIncompatibleElevation:
        return "The selected station stops use incompatible rail levels.";
    case RailLineIssueCode::StopsAreDisconnected:
        return "No connected rail path exists between these stops.";
    case RailLineIssueCode::ResolvedLegIsEmpty:
        return "The resolved rail leg did not contain any track.";
    case RailLineIssueCode::LegCountMismatch:
        return "The draft has an incomplete set of rail legs.";
    case RailLineIssueCode::LegEndpointsMismatch:
        return "A rail leg no longer matches its selected stops.";
    case RailLineIssueCode::RouteEdgeMissing:
        return "A rail leg references track that no longer exists.";
    case RailLineIssueCode::RouteEdgeDisabled:
        return "A rail leg references disabled track.";
    case RailLineIssueCode::ServiceCreationRejected:
        return "The rail network rejected the completed line.";
    }
    return "Unknown rail line validation error.";
}

bool RailLineValidation::has_errors() const noexcept {
    return std::any_of(issues.begin(), issues.end(), [](const RailLineDraftIssue& issue) {
        return issue.severity == RailLineIssueSeverity::Error;
    });
}

bool RailLineValidation::can_finalize() const noexcept {
    return !has_errors();
}

RailLineBuilder::RailLineBuilder(const RailLinePathResolver& resolver) noexcept
    : resolver_(&resolver) {}

void RailLineBuilder::begin(std::string name, RailServiceType type) {
    draft_.emplace();
    draft_->name = std::move(name);
    draft_->type = type;
}

void RailLineBuilder::clear() noexcept {
    draft_.reset();
}

bool RailLineBuilder::active() const noexcept {
    return draft_.has_value();
}

const RailLineDraft* RailLineBuilder::draft() const noexcept {
    return draft_ ? &*draft_ : nullptr;
}

void RailLineBuilder::set_name(std::string name) {
    if (draft_) draft_->name = std::move(name);
}

void RailLineBuilder::set_service_type(RailServiceType type) noexcept {
    if (draft_) draft_->type = type;
}

RailLineValidation RailLineBuilder::validate_stop(const RailNetwork& network,
    const RailStationStopRef& stop, std::size_t stop_index) const {
    RailLineValidation result;
    if (resolver_ == nullptr) {
        append_issue(result, RailLineIssueCode::NoActiveDraft, stop_index, unknown_index, stop.station_id);
        return result;
    }
    const auto resolved = resolver_->validate_stop(network, stop);
    if (!resolved.success())
        append_issue(result, stop_status_issue(resolved.status), stop_index, unknown_index, stop.station_id);
    return result;
}

RailLineValidation RailLineBuilder::validate_leg_edges(const RailNetwork& network,
    const RailLineLeg& leg, std::size_t leg_index) const {
    RailLineValidation result;
    if (leg.route_edges.empty()) {
        append_issue(result, RailLineIssueCode::ResolvedLegIsEmpty, unknown_index, leg_index);
        return result;
    }
    for (const auto edge_id : leg.route_edges) {
        const auto* edge = find_edge(network, edge_id);
        if (edge == nullptr) {
            append_issue(result, RailLineIssueCode::RouteEdgeMissing, unknown_index,
                leg_index, 0U, edge_id);
        } else if (!edge->enabled) {
            append_issue(result, RailLineIssueCode::RouteEdgeDisabled, unknown_index,
                leg_index, 0U, edge_id);
        }
    }
    return result;
}

RailLineDraftMutationResult RailLineBuilder::append_stop(const RailNetwork& network,
    RailStationStopRef stop) {
    RailLineDraftMutationResult result;
    if (!draft_) {
        append_issue(result.validation, RailLineIssueCode::NoActiveDraft);
        return result;
    }

    const auto stop_index = draft_->stops.size();
    if (append_validation(result.validation, validate_stop(network, stop, stop_index))) return result;
    if (draft_->stops.empty()) {
        draft_->stops.push_back(stop);
        result.changed = true;
        result.stop_index = 0U;
        return result;
    }

    const auto& previous = draft_->stops.back();
    if (previous.station_id == stop.station_id) {
        append_issue(result.validation, RailLineIssueCode::ConsecutiveStopsUseSameStation,
            stop_index, unknown_index, stop.station_id);
        return result;
    }

    const auto resolved = resolver_->resolve_leg(network, previous, stop);
    if (!resolved.success()) {
        const auto issue_stop_index = resolved.status == RailLinePathStatus::FromStopInvalid ?
            stop_index - 1U : stop_index;
        append_issue(result.validation, path_resolution_issue(resolved), issue_stop_index,
            draft_->legs.size(), draft_->stops[issue_stop_index].station_id);
        return result;
    }
    RailLineLeg candidate{previous, stop, resolved.route_edges};
    if (append_validation(result.validation,
            validate_leg_edges(network, candidate, draft_->legs.size()))) return result;
    draft_->legs.push_back(std::move(candidate));
    draft_->stops.push_back(stop);
    result.changed = true;
    result.stop_index = stop_index;
    result.leg_index = draft_->legs.size() - 1U;
    return result;
}

RailLineDraftMutationResult RailLineBuilder::remove_last_stop() {
    RailLineDraftMutationResult result;
    if (!draft_) {
        append_issue(result.validation, RailLineIssueCode::NoActiveDraft);
        return result;
    }
    if (draft_->stops.empty()) return result;
    result.stop_index = draft_->stops.size() - 1U;
    if (!draft_->legs.empty()) {
        result.leg_index = draft_->legs.size() - 1U;
        draft_->legs.pop_back();
    }
    draft_->stops.pop_back();
    // Public consumers cannot mutate a draft, but make undo defensive if a
    // future migration loads an incomplete one.
    if (draft_->legs.size() >= draft_->stops.size()) draft_->legs.clear();
    result.changed = true;
    return result;
}

RailLineDraftMutationResult RailLineBuilder::refresh_legs(const RailNetwork& network) {
    RailLineDraftMutationResult result;
    if (!draft_) {
        append_issue(result.validation, RailLineIssueCode::NoActiveDraft);
        return result;
    }

    std::vector<RailLineLeg> candidate;
    if (draft_->stops.size() >= 2U) candidate.reserve(draft_->stops.size() - 1U);
    for (std::size_t index = 0U; index < draft_->stops.size(); ++index) {
        if (append_validation(result.validation, validate_stop(network, draft_->stops[index], index))) return result;
    }
    for (std::size_t index = 1U; index < draft_->stops.size(); ++index) {
        const auto& from = draft_->stops[index - 1U];
        const auto& to = draft_->stops[index];
        if (from.station_id == to.station_id) {
            append_issue(result.validation, RailLineIssueCode::ConsecutiveStopsUseSameStation,
                index, index - 1U, to.station_id);
            return result;
        }
        const auto resolved = resolver_->resolve_leg(network, from, to);
        if (!resolved.success()) {
            const auto issue_stop_index = resolved.status == RailLinePathStatus::FromStopInvalid ?
                index - 1U : index;
            append_issue(result.validation, path_resolution_issue(resolved), issue_stop_index,
                index - 1U, draft_->stops[issue_stop_index].station_id);
            return result;
        }
        RailLineLeg leg{from, to, resolved.route_edges};
        if (append_validation(result.validation, validate_leg_edges(network, leg, index - 1U))) return result;
        candidate.push_back(std::move(leg));
    }
    if (candidate == draft_->legs) return result;
    draft_->legs = std::move(candidate);
    result.changed = true;
    if (!draft_->stops.empty()) result.stop_index = draft_->stops.size() - 1U;
    if (!draft_->legs.empty()) result.leg_index = draft_->legs.size() - 1U;
    return result;
}

RailLineValidation RailLineBuilder::validate(const RailNetwork& network) const {
    RailLineValidation result;
    if (!draft_) {
        append_issue(result, RailLineIssueCode::NoActiveDraft);
        return result;
    }
    if (draft_->name.empty()) append_issue(result, RailLineIssueCode::NameRequired);
    if (draft_->name.size() > maximum_line_name_bytes)
        append_issue(result, RailLineIssueCode::NameTooLong);
    if (has_control_character(draft_->name))
        append_issue(result, RailLineIssueCode::NameHasControlCharacter);
    if (!valid_service_type(draft_->type)) append_issue(result, RailLineIssueCode::InvalidServiceType);
    if (draft_->stops.size() < 2U) append_issue(result, RailLineIssueCode::AtLeastTwoStopsRequired);

    for (std::size_t index = 0U; index < draft_->stops.size(); ++index)
        (void)append_validation(result, validate_stop(network, draft_->stops[index], index));

    const auto expected_legs = draft_->stops.empty() ? 0U : draft_->stops.size() - 1U;
    if (draft_->legs.size() != expected_legs)
        append_issue(result, RailLineIssueCode::LegCountMismatch);
    const auto checked_legs = std::min(draft_->legs.size(), expected_legs);
    for (std::size_t index = 0U; index < checked_legs; ++index) {
        const auto& leg = draft_->legs[index];
        if (!(leg.from == draft_->stops[index]) || !(leg.to == draft_->stops[index + 1U])) {
            append_issue(result, RailLineIssueCode::LegEndpointsMismatch, unknown_index, index);
            continue;
        }
        const auto resolved = resolver_->resolve_leg(network, leg.from, leg.to);
        if (!resolved.success()) {
            const auto stop_index = resolved.status == RailLinePathStatus::FromStopInvalid ?
                index : index + 1U;
            append_issue(result, path_resolution_issue(resolved), stop_index, index,
                draft_->stops[stop_index].station_id);
        }
        (void)append_validation(result, validate_leg_edges(network, leg, index));
    }
    for (std::size_t index = 1U; index < draft_->stops.size(); ++index) {
        if (draft_->stops[index - 1U].station_id == draft_->stops[index].station_id)
            append_issue(result, RailLineIssueCode::ConsecutiveStopsUseSameStation,
                index, index - 1U, draft_->stops[index].station_id);
    }
    return result;
}

RailLineFinalizeResult RailLineBuilder::finalize(RailNetwork& network) {
    RailLineFinalizeResult result;
    result.validation = validate(network);
    if (!result.validation.can_finalize() || !draft_) return result;

    std::vector<RailEdgeId> route_edges;
    for (const auto& leg : draft_->legs)
        route_edges.insert(route_edges.end(), leg.route_edges.begin(), leg.route_edges.end());

    const auto service = network.create_service(draft_->name, draft_->type,
        draft_->stops, route_edges);
    if (service == 0U) {
        append_issue(result.validation, RailLineIssueCode::ServiceCreationRejected);
        return result;
    }
    result.service_id = service;
    clear();
    return result;
}

RailLineFinalizeResult RailLineBuilder::finalize_circular(RailNetwork& network) {
    RailLineFinalizeResult result;
    if (!draft_) {
        append_issue(result.validation, RailLineIssueCode::NoActiveDraft);
        return result;
    }
    auto saved_draft = *draft_;
    // Picking the origin again as the last stop means "close here".
    if (draft_->stops.size() >= 3U &&
        draft_->stops.back().station_id == draft_->stops.front().station_id) {
        draft_->stops.pop_back();
        if (!draft_->legs.empty()) draft_->legs.pop_back();
    }
    result.validation = validate(network);
    if (!result.validation.can_finalize()) {
        *draft_ = std::move(saved_draft);
        return result;
    }
    if (draft_->stops.back().station_id == draft_->stops.front().station_id) {
        append_issue(result.validation, RailLineIssueCode::ConsecutiveStopsUseSameStation,
            draft_->stops.size() - 1U, draft_->legs.size(), draft_->stops.front().station_id);
        *draft_ = std::move(saved_draft);
        return result;
    }
    const auto closing = resolver_->resolve_leg(network, draft_->stops.back(), draft_->stops.front());
    if (!closing.success()) {
        append_issue(result.validation, path_resolution_issue(closing), 0U,
            draft_->legs.size(), draft_->stops.front().station_id);
        *draft_ = std::move(saved_draft);
        return result;
    }

    std::vector<RailEdgeId> route_edges;
    for (const auto& leg : draft_->legs)
        route_edges.insert(route_edges.end(), leg.route_edges.begin(), leg.route_edges.end());
    route_edges.insert(route_edges.end(), closing.route_edges.begin(), closing.route_edges.end());

    const auto service = network.create_circular_service(draft_->name, draft_->type,
        draft_->stops, route_edges);
    if (service == 0U) {
        append_issue(result.validation, RailLineIssueCode::ServiceCreationRejected);
        *draft_ = std::move(saved_draft);
        return result;
    }
    result.service_id = service;
    clear();
    return result;
}

} // namespace metroplex::rail
