#include "engine/rail/rail_vehicle_runtime.h"

#include "engine/rail/train_builder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace metroplex::rail {
namespace {

constexpr double kilometre_per_hour_to_metres_per_second = 1.0 / 3.6;
constexpr double position_epsilon = 1.0e-8;
constexpr double station_elevation_epsilon = 0.25;

const RailService* find_service(const RailNetwork& network, RailServiceId id) noexcept {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const RailService& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

const RailStation* find_station(const RailNetwork& network, RailStationId id) noexcept {
    const auto found = std::find_if(network.stations().begin(), network.stations().end(),
        [id](const RailStation& station) { return station.id == id; });
    return found == network.stations().end() ? nullptr : &*found;
}

bool formation_fits_platform(const RailStation& station, double length) noexcept {
    // Compact legacy stations predate physical platform envelopes. Preserve
    // their existing save/fixture semantics, as the service opening check does.
    return (station.layout == RailStationLayout::LegacyCompact && station.platform_length_metres == 0.0) ||
        length <= rail_station_spec(station).platform_length + 1.0e-6;
}

const RailEdge* find_edge(const RailNetwork& network, RailEdgeId id) noexcept {
    const auto found = std::find_if(network.edges().begin(), network.edges().end(),
        [id](const RailEdge& edge) { return edge.id == id; });
    return found == network.edges().end() ? nullptr : &*found;
}

const RailNode* find_node(const RailNetwork& network, RailNodeId id) noexcept {
    const auto found = std::find_if(network.nodes().begin(), network.nodes().end(),
        [id](const RailNode& node) { return node.id == id; });
    return found == network.nodes().end() ? nullptr : &*found;
}

bool finite_positive(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

bool nearly_equal(double first, double second) noexcept {
    return std::abs(first - second) <= 1.0e-9;
}

double limited_speed_mps(double kilometres_per_hour) noexcept {
    return std::max(0.0, kilometres_per_hour) * kilometre_per_hour_to_metres_per_second;
}

} // namespace

struct RailVehicleRuntime::StationAnchor {
    RailStationId station_id = 0U;
    // `node_id` is deliberately the actual route vertex.  A station port
    // points at its platform stop for metadata purposes, but it is not itself
    // a place where a train may dwell.  Keeping the two IDs separate prevents
    // a service selected for track 1 from stopping at track 0's throat.
    RailNodeId node_id = 0U;
    RailNodeId stop_node_id = 0U;
    std::uint32_t track_index = 0U;
    double stop_x = 0.0;
    double stop_z = 0.0;
    double stop_elevation = 0.0;
    bool present = false;
};

// Exists only while building one route. The const network cannot change
// between stop/port resolution and the anchors that consume this topology.
struct RailVehicleRuntime::StationTopology {
    const RailStation* station = nullptr;
    std::vector<RailStationStop> stops;
    std::vector<RailStationPort> ports;

    [[nodiscard]] bool contains(RailNodeId node_id) const noexcept {
        return std::any_of(stops.begin(), stops.end(), [node_id](const auto& stop) {
            return stop.node_id == node_id;
        }) || std::any_of(ports.begin(), ports.end(), [node_id](const auto& port) {
            return port.node_id == node_id;
        });
    }
};

struct RailVehicleRuntime::RouteSegment {
    RailEdgeId edge_id = 0U;
    RailNodeId start_node = 0U;
    RailNodeId end_node = 0U;
    double length = 0.0;
    double maximum_speed_metres_per_second = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool starts_at_edge_from = true;
    // Old station-centre routes are connected to a real platform by a short,
    // invisible migration edge. It remains part of the route graph, but must
    // never drive a rendered train's position or heading.
    bool legacy_station_access = false;
    StationAnchor start_station{};
    StationAnchor end_station{};
    // The next segment (wrapping for a circular plan) runs back over this
    // same edge: the train must stop and change ends at end_node.
    bool reverses_after = false;
};

struct RailVehicleRuntime::RoutePlan {
    RailServiceId service_id = 0U;
    RailVehicleMotionSpec motion{};
    std::uint32_t trainsets = 0U;
    // Circular plans run forward only and wrap from the last segment (which
    // ends at the origin stop) to segment 0. source_* lists the origin again
    // as the final cycle visit.
    bool circular = false;
    // Scratch result overwritten for every plan at the start of each tick.
    // Never used by binding, persistence, or a later tick without validation.
    bool matches_service_this_tick = false;
    double total_length_metres = 0.0;
    // A legacy public edge is the centreline of the rendered two-track
    // corridor. Runtime poses must choose one of those two visible tracks.
    bool public_edges_are_double_track_centrelines = false;
    std::vector<RouteSegment> segments;
    std::vector<RailEdgeId> source_route_edges;
    std::vector<RailStationId> source_stops;
    std::vector<RailServiceStop> source_stop_points;
    std::vector<std::uint8_t> source_stopping_pattern;
    std::vector<double> stop_route_metres;
    std::vector<double> segment_start_metres;
    std::vector<double> segment_start_seconds;
    std::vector<double> stop_route_seconds;
    struct StationPassage {
        RailStationId station_id;
        std::uint32_t track_index;
        double route_metres, tail_clearance_metres;
        bool stopping;
    };
    std::vector<StationPassage> station_passages;
};

RailVehicleRuntime::StationAnchor RailVehicleRuntime::station_anchor_at(
    const RailNetwork& network, std::span<const StationTopology> topology,
    RailNodeId node_id, RailEdgeId edge_id) {
    RailVehicleRuntime::StationAnchor best{};
    int best_priority = std::numeric_limits<int>::max();

    const auto* node = find_node(network, node_id);
    if (node == nullptr) return best;

    const auto consider = [&](RailStationId station_id, std::uint32_t track_index,
        RailNodeId stop_node_id, double stop_x, double stop_z, double stop_elevation,
        int priority) {
        if (!best.present || priority < best_priority ||
            (priority == best_priority && station_id < best.station_id) ||
            (priority == best_priority && station_id == best.station_id &&
                track_index < best.track_index)) {
            best.station_id = station_id;
            best.node_id = node_id;
            best.stop_node_id = stop_node_id;
            best.track_index = track_index;
            best.stop_x = stop_x;
            best.stop_z = stop_z;
            best.stop_elevation = stop_elevation;
            best.present = true;
            best_priority = priority;
        }
    };

    for (const auto& physical : topology) {
        const auto& station = *physical.station;
        const auto& stops = physical.stops;
        const auto stop_for_track = [&](std::uint32_t track_index) {
            const auto matching = std::find_if(stops.begin(), stops.end(), [track_index](
                const RailStationStop& stop) { return stop.track_index == track_index; });
            if (matching != stops.end()) return *matching;
            if (!stops.empty()) return stops.front();
            return RailStationStop{station.id, 0U, track_index, station.x, station.z,
                station.elevation, station.elevation_mode};
        };

        for (const auto& stop : stops) {
            if (stop.node_id == node_id) {
                consider(station.id, stop.track_index, stop.node_id, stop.x, stop.z,
                    stop.elevation, 0);
            }
        }
        for (const auto& port : physical.ports) {
            if (port.node_id == node_id) {
                const auto stop = stop_for_track(port.track_index);
                consider(station.id, port.track_index, stop.node_id, stop.x, stop.z,
                    stop.elevation, 1);
            }
        }

        // Pre-port saves (and a few programmatic fixtures) connect a rail
        // edge at the station centre.  Preserve their gameplay semantics by
        // treating only a nearby endpoint of a known connected edge as a
        // station anchor.  Exact stop/port nodes always win above.
        const bool edge_is_connected = std::find(station.connected_edges.begin(),
            station.connected_edges.end(), edge_id) != station.connected_edges.end();
        if (edge_is_connected && std::hypot(node->x - station.x, node->z - station.z) <= 2.5 &&
            std::abs(node->elevation - station.elevation) <= station_elevation_epsilon) {
            const auto stop = stop_for_track(0U);
            consider(station.id, stop.track_index, stop.node_id, stop.x, stop.z,
                stop.elevation, 2);
        }
    }
    return best;
}

RailVehicleMotionSpec make_rail_vehicle_motion_spec(const TrainRuntimeSpec& train) noexcept {
    return {train.length, train.max_speed_kmh, train.acceleration, train.deceleration};
}

std::string_view rail_vehicle_bind_status_message(RailVehicleBindStatus status) noexcept {
    switch (status) {
    case RailVehicleBindStatus::Valid:
        return "Rail vehicle service bound.";
    case RailVehicleBindStatus::InvalidRuntimeConfig:
        return "Rail vehicle runtime configuration is invalid.";
    case RailVehicleBindStatus::ServiceMissing:
        return "The selected rail service does not exist.";
    case RailVehicleBindStatus::ServiceHasNoRoute:
        return "The selected rail service has no route edges.";
    case RailVehicleBindStatus::TooManyRouteEdges:
        return "The rail service route exceeds the runtime safety limit.";
    case RailVehicleBindStatus::InvalidStoppingPattern:
        return "The rail service stop pattern is invalid.";
    case RailVehicleBindStatus::InvalidMotionSpec:
        return "The train speed or acceleration specification is invalid.";
    case RailVehicleBindStatus::NoTrainsets:
        return "At least one trainset is required to run the service.";
    case RailVehicleBindStatus::TooManyTrainsets:
        return "The requested trainsets exceed the runtime safety limit.";
    case RailVehicleBindStatus::InsufficientBlockCapacity:
        return "The route is too short to keep the assigned trainsets safely separated.";
    case RailVehicleBindStatus::MissingRouteEdge:
        return "The rail service references a missing route edge.";
    case RailVehicleBindStatus::DisabledRouteEdge:
        return "The rail service references a disabled route edge.";
    case RailVehicleBindStatus::MissingRouteNode:
        return "A rail route edge references a missing node.";
    case RailVehicleBindStatus::InvalidRouteGeometry:
        return "A rail route edge has invalid geometry or a speed limit of zero.";
    case RailVehicleBindStatus::RouteDisconnected:
        return "The ordered rail route contains disconnected edges.";
    case RailVehicleBindStatus::PlatformTooShortForFormation:
        return "A station platform is too short for the train formation.";
    }
    return "Unknown rail vehicle binding error.";
}

RailVehicleRuntime::RailVehicleRuntime(RailVehicleRuntimeConfig config)
    : config_(config) {}

RailVehicleRuntime::~RailVehicleRuntime() = default;

std::shared_ptr<const RailVehicleRuntime> RailVehicleRuntime::clone_for_render() const {
    auto copy = std::make_shared<RailVehicleRuntime>(config_);
    copy->binding_revision_ = binding_revision_;
    copy->plans_ = plans_;
    copy->vehicle_plan_indices_ = vehicle_plan_indices_;
    copy->states_ = states_;
    copy->poses_ = poses_;
    copy->previous_visual_positions_ = previous_visual_positions_;
    copy->movement_authorities_ = movement_authorities_;
    copy->reversal_permissions_ = reversal_permissions_;
    return copy;
}

std::size_t RailVehicleRuntime::bound_service_count() const noexcept {
    return plans_.size();
}

RailVehicleRuntimePersistentState RailVehicleRuntime::capture_persistent_state() const {
    RailVehicleRuntimePersistentState result{};
    result.bindings.reserve(plans_.size());
    for (const auto& plan : plans_)
        result.bindings.push_back({plan.service_id, plan.motion, plan.trainsets});
    result.vehicles = states_;
    return result;
}

bool RailVehicleRuntime::restore_persistent_state(const RailNetwork& network,
    const RailVehicleRuntimePersistentState& persistent, std::string* error) {
    const auto fail_restore = [&](std::string message) {
        if (error != nullptr) *error = std::move(message);
        return false;
    };
    RailVehicleRuntime candidate(config_);
    for (const auto& binding : persistent.bindings) {
        if (binding.service_id == 0U || binding.trainsets == 0U)
            return fail_restore("invalid saved rail vehicle binding");
        const auto result = candidate.bind_service(network, binding.service_id,
            binding.motion, binding.trainsets);
        if (!result.success()) return fail_restore(
            "saved rail vehicle route is no longer valid: " +
            std::string(rail_vehicle_bind_status_message(result.status)));
    }
    if (candidate.states_.size() != persistent.vehicles.size())
        return fail_restore("saved rail vehicle count does not match its bindings");

    std::vector<std::uint8_t> used(persistent.vehicles.size(), 0U);
    for (std::size_t index = 0U; index < candidate.states_.size(); ++index) {
        auto& destination = candidate.states_[index];
        const auto found = std::find_if(persistent.vehicles.begin(),
            persistent.vehicles.end(), [&](const RailVehicleState& source) {
                const auto source_index = static_cast<std::size_t>(
                    &source - persistent.vehicles.data());
                return used[source_index] == 0U && source.service_id == destination.service_id;
            });
        if (found == persistent.vehicles.end())
            return fail_restore("saved rail vehicle identity is missing or duplicated");
        const auto source_index = static_cast<std::size_t>(
            found - persistent.vehicles.begin());
        if (found->trainset_index >= config_.maximum_trainsets_per_service)
            return fail_restore("saved rail vehicle identity is out of range");
        for (std::size_t prior = 0U; prior < persistent.vehicles.size(); ++prior) {
            if (used[prior] != 0U && persistent.vehicles[prior].service_id == found->service_id &&
                persistent.vehicles[prior].trainset_index == found->trainset_index)
                return fail_restore("saved rail vehicle identity is duplicated");
        }
        used[source_index] = 1U;
        const auto plan_index = candidate.vehicle_plan_indices_[index];
        if (plan_index >= candidate.plans_.size() ||
            found->route_index >= candidate.plans_[plan_index].segments.size())
            return fail_restore("saved rail vehicle route position is out of range");
        const auto segment_length =
            candidate.plans_[plan_index].segments[found->route_index].length;
        const auto valid_nonnegative = [](double value) {
            return std::isfinite(value) && value >= 0.0;
        };
        if (!std::isfinite(found->metres_along_route_edge) ||
            found->metres_along_route_edge < -position_epsilon ||
            found->metres_along_route_edge > segment_length + position_epsilon ||
            !valid_nonnegative(found->speed_metres_per_second) ||
            (!std::isfinite(found->movement_authority_metres) &&
                !std::isinf(found->movement_authority_metres)) ||
            found->movement_authority_metres < 0.0 ||
            !valid_nonnegative(found->dwell_remaining_seconds) ||
            !std::isfinite(found->dwelling_x) || !std::isfinite(found->dwelling_z) ||
            !std::isfinite(found->dwelling_elevation) ||
            static_cast<std::uint8_t>(found->status) >
                static_cast<std::uint8_t>(RailVehicleStatus::TransitionLimitReached))
            return fail_restore("saved rail vehicle state is invalid");
        destination = *found;
        destination.metres_along_route_edge = std::clamp(
            destination.metres_along_route_edge, 0.0, segment_length);
    }

    // Block occupancy is a deterministic projection of the restored physical
    // positions. Recomputing it prevents a tampered/stale authority value from
    // granting a train access to an occupied block after loading.
    candidate.compute_movement_authorities();
    for (std::size_t index = 0U; index < candidate.states_.size(); ++index) {
        candidate.states_[index].movement_authority_metres =
            candidate.movement_authorities_[index];
        candidate.update_pose(network,
            candidate.plans_[candidate.vehicle_plan_indices_[index]],
            candidate.states_[index], candidate.poses_[index]);
    }
    replace_fleet(std::move(candidate));
    if (error != nullptr) error->clear();
    return true;
}

void RailVehicleRuntime::replace_fleet(RailVehicleRuntime&& staged) noexcept {
    ++binding_revision_;
    plans_ = std::move(staged.plans_);
    vehicle_plan_indices_ = std::move(staged.vehicle_plan_indices_);
    states_ = std::move(staged.states_);
    poses_ = std::move(staged.poses_);
    previous_visual_positions_ = std::move(staged.previous_visual_positions_);
    movement_authorities_ = std::move(staged.movement_authorities_);
    reversal_permissions_ = std::move(staged.reversal_permissions_);
}

bool RailVehicleRuntime::valid_config() const noexcept {
    return finite_positive(config_.fixed_tick_seconds) && config_.fixed_tick_seconds <= 5.0 &&
        std::isfinite(config_.station_dwell_seconds) && config_.station_dwell_seconds >= 0.0 &&
        config_.station_dwell_seconds <= 600.0 &&
        finite_positive(config_.block_length_metres) && config_.block_length_metres <= 5'000.0 &&
        std::isfinite(config_.minimum_train_separation_metres) &&
        config_.minimum_train_separation_metres >= 0.0 &&
        config_.minimum_train_separation_metres <= 1'000.0 &&
        finite_positive(config_.station_stop_tolerance_metres) &&
        config_.station_stop_tolerance_metres <= 2.0 && config_.maximum_route_edges > 0U &&
        config_.maximum_route_edges <= 100'000U && config_.maximum_trainsets_per_service > 0U &&
        config_.maximum_trainsets_per_service <= 4'096U &&
        config_.maximum_segment_transitions_per_tick > 0U &&
        config_.maximum_segment_transitions_per_tick <= 65'536U;
}

RailVehicleBindResult RailVehicleRuntime::make_plan(const RailNetwork& network,
    RailServiceId service_id, RailVehicleMotionSpec motion,
    std::uint32_t requested_trainsets, RoutePlan& output) const {
    RailVehicleBindResult result{};
    result.service_id = service_id;
    if (!valid_config()) {
        result.status = RailVehicleBindStatus::InvalidRuntimeConfig;
        return result;
    }
    const auto* service = find_service(network, service_id);
    if (service == nullptr) {
        result.status = RailVehicleBindStatus::ServiceMissing;
        return result;
    }
    if (service->route_edges.empty()) {
        result.status = RailVehicleBindStatus::ServiceHasNoRoute;
        return result;
    }
    if (service->route_edges.size() > config_.maximum_route_edges) {
        result.status = RailVehicleBindStatus::TooManyRouteEdges;
        return result;
    }
    if (service->stops.size() < 2U || service->stopping_pattern.size() != service->stops.size()) {
        result.status = RailVehicleBindStatus::InvalidStoppingPattern;
        return result;
    }
    if (!std::isfinite(motion.train_length_metres) || motion.train_length_metres < 0.0 ||
        !finite_positive(motion.maximum_speed_kmh) || motion.maximum_speed_kmh > 500.0 ||
        !finite_positive(motion.acceleration_metres_per_second_squared) ||
        motion.acceleration_metres_per_second_squared > 30.0 ||
        !finite_positive(motion.deceleration_metres_per_second_squared) ||
        motion.deceleration_metres_per_second_squared > 30.0) {
        result.status = RailVehicleBindStatus::InvalidMotionSpec;
        return result;
    }
    const std::uint32_t trainsets = requested_trainsets == 0U ? service->assigned_trainsets :
        requested_trainsets;
    if (trainsets == 0U) {
        result.status = RailVehicleBindStatus::NoTrainsets;
        return result;
    }
    if (trainsets > config_.maximum_trainsets_per_service) {
        result.status = RailVehicleBindStatus::TooManyTrainsets;
        return result;
    }

    // Services saved before platform selection contain only `stops`.  Resolve
    // that spelling here rather than making an old save silently dwell on an
    // arbitrary throat.  New services carry the exact stop node and track.
    if (!service->stop_points.empty() && service->stop_points.size() != service->stops.size()) {
        result.status = RailVehicleBindStatus::InvalidStoppingPattern;
        return result;
    }
    std::vector<RailServiceStop> resolved_stop_points;
    const auto cycle_visits = rail_service_cycle_stop_count(*service);
    resolved_stop_points.reserve(cycle_visits);
    for (std::size_t visit = 0U; visit < cycle_visits; ++visit) {
        const auto index = rail_service_cycle_stop_index(*service, visit);
        RailServiceStop requested{};
        if (service->stop_points.empty()) {
            requested.station_id = service->stops[index];
        } else {
            requested = service->stop_points[index];
            if (requested.station_id != service->stops[index]) {
                result.status = RailVehicleBindStatus::InvalidStoppingPattern;
                return result;
            }
        }
        const auto resolved = network.resolve_service_stop(requested);
        if (!resolved) {
            result.status = RailVehicleBindStatus::InvalidStoppingPattern;
            return result;
        }
        const auto* station = find_station(network, resolved->station_id);
        if (station == nullptr) {
            result.status = RailVehicleBindStatus::InvalidStoppingPattern;
            return result;
        }
        if (service->stopping_pattern[index] &&
            !formation_fits_platform(*station, motion.train_length_metres)) {
            result.status = RailVehicleBindStatus::PlatformTooShortForFormation;
            result.station_id = station->id;
            result.required_metres = motion.train_length_metres;
            result.available_metres = rail_station_spec(*station).platform_length;
            return result;
        }
        resolved_stop_points.push_back(*resolved);
    }

    struct EdgeView {
        const RailEdge* edge = nullptr;
    };
    std::vector<EdgeView> edges;
    edges.reserve(service->route_edges.size());
    for (std::size_t index = 0U; index < service->route_edges.size(); ++index) {
        const auto edge_id = service->route_edges[index];
        const auto* edge = find_edge(network, edge_id);
        if (edge == nullptr) {
            result.status = RailVehicleBindStatus::MissingRouteEdge;
            result.route_index = index;
            result.edge_id = edge_id;
            return result;
        }
        if (!edge->enabled) {
            result.status = RailVehicleBindStatus::DisabledRouteEdge;
            result.route_index = index;
            result.edge_id = edge_id;
            return result;
        }
        const auto* from = find_node(network, edge->from);
        const auto* to = find_node(network, edge->to);
        if (from == nullptr || to == nullptr) {
            result.status = RailVehicleBindStatus::MissingRouteNode;
            result.route_index = index;
            result.edge_id = edge_id;
            return result;
        }
        if (!finite_positive(edge->length) || !finite_positive(edge->maximum_speed_kmh) ||
            !std::isfinite(edge->maximum_grade) || !std::isfinite(from->x) ||
            !std::isfinite(from->z) || !std::isfinite(from->elevation) ||
            !std::isfinite(to->x) || !std::isfinite(to->z) || !std::isfinite(to->elevation)) {
            result.status = RailVehicleBindStatus::InvalidRouteGeometry;
            result.route_index = index;
            result.edge_id = edge_id;
            return result;
        }
        if (std::hypot(to->x - from->x, to->z - from->z) <= position_epsilon) {
            result.status = RailVehicleBindStatus::InvalidRouteGeometry;
            result.route_index = index;
            result.edge_id = edge_id;
            return result;
        }
        edges.push_back({edge});
    }

    struct InternalConnection {
        bool valid = false;
        bool direct = false;
        std::vector<RailEdgeId> edges;
    };
    // A public RailService deliberately omits the station-internal track
    // halves.  Reconstruct only a real internal path at a station boundary;
    // never bridge two nearby but distinct platform tracks by metadata alone.
    const auto internal_connection = [&network](RailNodeId from, RailNodeId to) {
        InternalConnection result{};
        if (from == 0U || to == 0U) return result;
        if (from == to) {
            result.valid = true;
            result.direct = true;
            return result;
        }

        std::vector<RailStationId> station_candidates;
        for (const auto& edge : network.edges()) {
            if (!edge.enabled || !edge.station_internal || edge.station_id == 0U ||
                (edge.from != from && edge.to != from)) continue;
            station_candidates.push_back(edge.station_id);
        }
        std::sort(station_candidates.begin(), station_candidates.end());
        station_candidates.erase(std::unique(station_candidates.begin(), station_candidates.end()),
            station_candidates.end());

        struct Visit {
            RailNodeId node_id = 0U;
            std::size_t parent_index = static_cast<std::size_t>(-1);
            RailEdgeId edge_id = 0U;
        };
        for (const auto station_id : station_candidates) {
            std::vector<Visit> visited;
            visited.push_back({from, static_cast<std::size_t>(-1), 0U});
            for (std::size_t cursor = 0U; cursor < visited.size(); ++cursor) {
                const auto current = visited[cursor].node_id;
                for (const auto& edge : network.edges()) {
                    if (!edge.enabled || !edge.station_internal || edge.station_id != station_id)
                        continue;
                    const RailNodeId next = edge.from == current ? edge.to :
                        edge.to == current ? edge.from : 0U;
                    if (next == 0U || std::any_of(visited.begin(), visited.end(), [next](
                        const Visit& visit) { return visit.node_id == next; })) continue;
                    visited.push_back({next, cursor, edge.id});
                    if (next != to) continue;
                    result.valid = true;
                    for (std::size_t path = visited.size() - 1U;
                        visited[path].parent_index != static_cast<std::size_t>(-1);
                        path = visited[path].parent_index) {
                        result.edges.push_back(visited[path].edge_id);
                    }
                    std::reverse(result.edges.begin(), result.edges.end());
                    return result;
                }
            }
        }
        return result;
    };

    struct Choice {
        bool reachable = false;
        int score = std::numeric_limits<int>::min();
        std::uint8_t parent_orientation = 0U;
    };
    std::vector<std::array<Choice, 2U>> choices(edges.size());
    const auto start_node = [&edges](std::size_t edge_index, std::uint8_t orientation) {
        const auto& edge = *edges[edge_index].edge;
        return orientation == 0U ? edge.from : edge.to;
    };
    const auto end_node = [&edges](std::size_t edge_index, std::uint8_t orientation) {
        const auto& edge = *edges[edge_index].edge;
        return orientation == 0U ? edge.to : edge.from;
    };

    for (std::uint8_t orientation = 0U; orientation < 2U; ++orientation) {
        const auto connection = internal_connection(resolved_stop_points.front().stop_node_id,
            start_node(0U, orientation));
        if (!connection.valid) continue;
        auto& choice = choices.front()[orientation];
        choice.reachable = true;
        choice.score = connection.direct ? 4 : 2;
    }
    for (std::size_t index = 1U; index < edges.size(); ++index) {
        for (std::uint8_t previous_orientation = 0U; previous_orientation < 2U;
            ++previous_orientation) {
            const auto& previous = choices[index - 1U][previous_orientation];
            if (!previous.reachable) continue;
            for (std::uint8_t orientation = 0U; orientation < 2U; ++orientation) {
                const auto connection = internal_connection(end_node(index - 1U,
                    previous_orientation), start_node(index, orientation));
                if (!connection.valid) continue;
                const int connection_score = connection.direct ? 4 : 2;
                const int score = previous.score + connection_score;
                auto& candidate = choices[index][orientation];
                if (!candidate.reachable || score > candidate.score ||
                    (score == candidate.score && previous_orientation < candidate.parent_orientation)) {
                    candidate.reachable = true;
                    candidate.score = score;
                    candidate.parent_orientation = previous_orientation;
                }
            }
        }
    }

    std::uint8_t final_orientation = 0U;
    bool found_orientation = false;
    int final_score = std::numeric_limits<int>::min();
    const auto last_index = edges.size() - 1U;
    for (std::uint8_t orientation = 0U; orientation < 2U; ++orientation) {
        const auto& choice = choices[last_index][orientation];
        if (!choice.reachable) continue;
        const auto connection = internal_connection(end_node(last_index, orientation),
            resolved_stop_points.back().stop_node_id);
        if (!connection.valid) continue;
        const int score = choice.score + (connection.direct ? 4 : 2);
        if (!found_orientation || score > final_score ||
            (score == final_score && orientation < final_orientation)) {
            found_orientation = true;
            final_score = score;
            final_orientation = orientation;
        }
    }
    if (!found_orientation) {
        result.status = RailVehicleBindStatus::RouteDisconnected;
        return result;
    }

    std::vector<std::uint8_t> orientations(edges.size(), 0U);
    orientations[last_index] = final_orientation;
    for (std::size_t index = last_index; index > 0U; --index)
        orientations[index - 1U] = choices[index][orientations[index]].parent_orientation;

    RoutePlan candidate{};
    candidate.service_id = service_id;
    candidate.motion = motion;
    candidate.trainsets = trainsets;
    candidate.segments.reserve(std::min(config_.maximum_route_edges,
        service->route_edges.size() * 3U + 2U));
    candidate.circular = service->circular;
    candidate.source_route_edges = service->route_edges;
    candidate.source_stop_points = resolved_stop_points;
    candidate.source_stops.reserve(cycle_visits);
    candidate.source_stopping_pattern.reserve(cycle_visits);
    for (std::size_t visit = 0U; visit < cycle_visits; ++visit) {
        const auto index = rail_service_cycle_stop_index(*service, visit);
        candidate.source_stops.push_back(service->stops[index]);
        // The origin of a circular service is its timetable holding point.
        candidate.source_stopping_pattern.push_back(
            service->stopping_pattern[index] || (service->circular && index == 0U) ? 1U : 0U);
    }

    // Track the authored stop order while expanding the public route.  This
    // lets a legacy route whose two public edges merely meet at a station
    // centre take the legal centre -> platform -> centre detour, rather than
    // losing the intermediate platform because the endpoints happen to be
    // the same node.
    candidate.stop_route_metres.assign(candidate.source_stops.size(), 0.0);
    double expanded_metres = 0.0;
    std::size_t next_stop = 1U;
    const auto visit_node = [&](RailNodeId node_id) {
        while (next_stop < candidate.source_stop_points.size() &&
            candidate.source_stop_points[next_stop].stop_node_id == node_id) {
            candidate.stop_route_metres[next_stop++] = expanded_metres;
        }
    };
    std::vector<StationTopology> station_topology;
    station_topology.reserve(network.stations().size());
    for (const auto& station : network.stations()) {
        station_topology.push_back({&station, network.station_stops(station.id),
            network.station_ports(station.id)});
    }
    bool too_many_segments = false;
    const auto append_segment = [&](RailEdgeId edge_id, RailNodeId start_node_id,
        RailNodeId& current_node) {
        const auto* edge = find_edge(network, edge_id);
        if (edge == nullptr || !edge->enabled || candidate.segments.size() >=
            config_.maximum_route_edges) {
            too_many_segments = candidate.segments.size() >= config_.maximum_route_edges;
            return false;
        }
        const bool starts_at_edge_from = edge->from == start_node_id;
        if (!starts_at_edge_from && edge->to != start_node_id) return false;
        const RailNodeId end_node_id = starts_at_edge_from ? edge->to : edge->from;
        bool legacy_station_access = false;
        if (edge->station_internal && edge->station_id != 0U) {
            const auto physical = std::find_if(station_topology.begin(), station_topology.end(),
                [edge](const StationTopology& entry) { return entry.station->id == edge->station_id; });
            legacy_station_access = physical == station_topology.end() ||
                !network.is_station_topology_node(edge->station_id, edge->from) ||
                !network.is_station_topology_node(edge->station_id, edge->to);
        }
        candidate.public_edges_are_double_track_centrelines |= legacy_station_access;
        candidate.segments.push_back({edge->id, start_node_id, end_node_id, edge->length,
            limited_speed_mps(edge->maximum_speed_kmh), edge->elevation_mode,
            starts_at_edge_from, legacy_station_access,
            station_anchor_at(network, station_topology, start_node_id, edge->id),
            station_anchor_at(network, station_topology, end_node_id, edge->id)});
        expanded_metres += edge->length;
        current_node = end_node_id;
        visit_node(current_node);
        return true;
    };
    RailNodeId current_node = resolved_stop_points.front().stop_node_id;
    const auto append_connection = [&](RailNodeId destination) {
        // At an interior public-edge boundary, favour a real detour through
        // the next selected platform when the internal topology supports it.
        // This is intentionally not a geometric shortcut: both halves must
        // be station-internal paths, so different tracks cannot be confused.
        while (next_stop < candidate.source_stop_points.size()) {
            const auto via_node = candidate.source_stop_points[next_stop].stop_node_id;
            if (via_node == current_node || via_node == destination) break;
            const auto before = internal_connection(current_node, via_node);
            const auto after = internal_connection(via_node, destination);
            if (!before.valid || !after.valid) break;
            const auto previous_stop = next_stop;
            for (const auto edge_id : before.edges) {
                if (!append_segment(edge_id, current_node, current_node)) return false;
            }
            for (const auto edge_id : after.edges) {
                if (!append_segment(edge_id, current_node, current_node)) return false;
            }
            if (next_stop == previous_stop) break;
        }
        const auto connection = internal_connection(current_node, destination);
        if (!connection.valid) return false;
        for (const auto edge_id : connection.edges) {
            if (!append_segment(edge_id, current_node, current_node)) return false;
        }
        return current_node == destination;
    };
    for (std::size_t index = 0U; index < edges.size(); ++index) {
        if (!append_connection(start_node(index, orientations[index])) ||
            !append_segment(edges[index].edge->id, current_node, current_node)) {
            result.status = too_many_segments ? RailVehicleBindStatus::TooManyRouteEdges :
                RailVehicleBindStatus::RouteDisconnected;
            return result;
        }
    }
    if (!append_connection(resolved_stop_points.back().stop_node_id)) {
        result.status = too_many_segments ? RailVehicleBindStatus::TooManyRouteEdges :
            RailVehicleBindStatus::RouteDisconnected;
        return result;
    }

    // Every selected platform must occur in the ordered physical path.  This
    // rejects a line that happened to reach the right station but its other
    // track, rather than letting a renderer fake a dwell at that platform.
    if (next_stop != candidate.source_stop_points.size()) {
        result.status = RailVehicleBindStatus::RouteDisconnected;
        return result;
    }

    // Only a circular plan turns back mid-route (e.g. at a terminal-like stop
    // such as 東京→高尾→神田). Legacy shuttles keep their historic behaviour,
    // where a centre -> platform -> centre migration detour is not a reversal.
    for (std::size_t index = 0U; candidate.circular && index < candidate.segments.size(); ++index) {
        const bool last = index + 1U == candidate.segments.size();
        const auto& current = candidate.segments[index];
        const auto& next = candidate.segments[last ? 0U : index + 1U];
        candidate.segments[index].reverses_after = !current.legacy_station_access &&
            !next.legacy_station_access && next.edge_id == current.edge_id &&
            next.starts_at_edge_from != current.starts_at_edge_from;
    }

    double route_seconds = 0.0;
    for (const auto& segment : candidate.segments) {
        candidate.segment_start_metres.push_back(candidate.total_length_metres);
        candidate.segment_start_seconds.push_back(route_seconds);
        candidate.total_length_metres += segment.length;
        route_seconds += segment.length / std::min(segment.maximum_speed_metres_per_second,
            limited_speed_mps(candidate.motion.maximum_speed_kmh));
    }
    // Derive encounters from the physical path, not just passenger stops. A
    // through station omitted entirely from stop_points is still a hazard.
    const auto add_passage = [&](const StationAnchor& anchor, double metres) {
        if (!anchor.present) return;
        const auto* station = find_station(network, anchor.station_id);
        if (!station) return;
        if (anchor.node_id != anchor.stop_node_id) {
            // Pre-port routes may pass an unlisted station at its connected
            // centre node. Selected stops already have an exact physical
            // stop passage, so never duplicate their migration-link anchors.
            if (!candidate.public_edges_are_double_track_centrelines ||
                std::find(candidate.source_stops.begin(),candidate.source_stops.end(),anchor.station_id)!=candidate.source_stops.end()) return;
            const auto* node=find_node(network,anchor.node_id);
            if(!node || std::hypot(node->x-station->x,node->z-station->z)>2.5) return;
        }
        if (!candidate.station_passages.empty()) {
            const auto& previous = candidate.station_passages.back();
            if (previous.station_id == anchor.station_id && previous.track_index == anchor.track_index &&
                std::abs(previous.route_metres - metres) < position_epsilon) return;
        }
        candidate.station_passages.push_back({anchor.station_id, anchor.track_index, metres,
            (rail_station_spec(*station).platform_length + candidate.motion.train_length_metres) * .5,
            station_is_scheduled_stop(candidate, anchor)});
    };
    add_passage(candidate.segments.front().start_station, 0.0);
    for (std::size_t index = 0U; index < candidate.segments.size(); ++index)
        add_passage(candidate.segments[index].end_station,
            candidate.segment_start_metres[index] + candidate.segments[index].length);
    std::size_t timing_segment = 0U;
    for (const double metres : candidate.stop_route_metres) {
        while (timing_segment + 1U < candidate.segments.size() &&
            candidate.segment_start_metres[timing_segment + 1U] < metres)
            ++timing_segment;
        const auto& segment = candidate.segments[timing_segment];
        candidate.stop_route_seconds.push_back(candidate.segment_start_seconds[timing_segment] +
            (metres - candidate.segment_start_metres[timing_segment]) /
            std::min(segment.maximum_speed_metres_per_second,
                limited_speed_mps(candidate.motion.maximum_speed_kmh)));
    }
    if (!finite_positive(candidate.total_length_metres)) {
        result.status = RailVehicleBindStatus::InvalidRouteGeometry;
        return result;
    }
    // A route is a two-direction railway corridor. Odd/even trainsets are
    // placed on opposite directional tracks, so capacity is governed by the
    // busier direction. Reject an initial layout whose train centres could
    // not even retain one full formation plus the contractual clearance.
    // A circular plan runs every trainset in the same direction.
    const std::uint32_t busiest_direction = candidate.circular ? trainsets : (trainsets + 1U) / 2U;
    if (!candidate.public_edges_are_double_track_centrelines && candidate.circular &&
        candidate.total_length_metres + position_epsilon <
            motion.train_length_metres + config_.minimum_train_separation_metres) {
        result.status = RailVehicleBindStatus::InsufficientBlockCapacity;
        return result;
    }
    if (busiest_direction > 1U) {
        const double centre_interval = candidate.total_length_metres /
            static_cast<double>(busiest_direction);
        const double required_interval = motion.train_length_metres +
            config_.minimum_train_separation_metres;
        if (centre_interval + position_epsilon < required_interval) {
            result.status = RailVehicleBindStatus::InsufficientBlockCapacity;
            return result;
        }
    }

    output = std::move(candidate);
    result.status = RailVehicleBindStatus::Valid;
    result.trainsets = trainsets;
    return result;
}

// Test the entire fleet before changing anything. The old poses remain usable even
// when the network has already replaced the edges on which they were computed.
bool RailVehicleRuntime::preserve_plan_vehicles(const RailNetwork& network,
    std::size_t plan_index, RoutePlan& replacement) {
    const auto& old = plans_[plan_index];
    if (old.trainsets != replacement.trainsets || old.source_stops != replacement.source_stops ||
        old.source_stopping_pattern != replacement.source_stopping_pattern ||
        std::abs(old.total_length_metres - replacement.total_length_metres) > 0.5 ||
        replacement.segments.empty()) return false;

    std::vector<std::size_t> indices;
    std::vector<RailVehicleState> mapped_states;
    std::vector<RailVehiclePose> mapped_poses;
    for (std::size_t i = 0U; i < states_.size(); ++i) {
        if (vehicle_plan_indices_[i] != plan_index) continue;
        const auto& state = states_[i];
        if (state.route_index >= old.segments.size() || !poses_[i].valid ||
            state.status == RailVehicleStatus::RouteInvalid) return false;
        const double distance = old.segment_start_metres[state.route_index] +
            state.metres_along_route_edge;
        if (!std::isfinite(distance) || distance < 0.0 ||
            distance > replacement.total_length_metres) return false;
        auto mapped = state;
        std::size_t segment = 0U;
        while (segment + 1U < replacement.segments.size() &&
            distance > replacement.segment_start_metres[segment] + replacement.segments[segment].length)
            ++segment;
        mapped.route_index = segment;
        mapped.metres_along_route_edge = distance - replacement.segment_start_metres[segment];
        auto sampled = mapped;
        sampled.dwell_remaining_seconds = 0.0;
        RailVehiclePose sampled_pose{};
        update_pose(network, replacement, sampled, sampled_pose);
        if (!sampled_pose.valid ||
            std::hypot(sampled_pose.x - poses_[i].x, sampled_pose.z - poses_[i].z) > 0.25)
            return false;
        RailVehiclePose pose{};
        update_pose(network, replacement, mapped, pose);
        if (!pose.valid) return false;
        indices.push_back(i);
        mapped_states.push_back(mapped);
        mapped_poses.push_back(pose);
    }
    if (indices.empty()) return false;
    plans_[plan_index] = std::move(replacement);
    for (std::size_t n = 0U; n < indices.size(); ++n) {
        const auto i = indices[n];
        states_[i] = mapped_states[n];
        poses_[i] = mapped_poses[n];
        previous_visual_positions_[i] = {};
    }
    // The plan (speed limits, segments) was rebuilt even though the trains kept
    // their place, so consumers keyed on the binding revision must refresh.
    ++binding_revision_;
    return true;
}

RailVehicleBindResult RailVehicleRuntime::bind_service(const RailNetwork& network,
    RailServiceId service_id, RailVehicleMotionSpec motion, std::uint32_t trainsets) {
    RoutePlan candidate;
    auto result = make_plan(network, service_id, motion, trainsets, candidate);
    if (!result.success()) return result;

    const auto existing = std::find_if(plans_.begin(), plans_.end(), [service_id](
        const RoutePlan& plan) { return plan.service_id == service_id; });
    if (existing != plans_.end()) erase_plan(static_cast<std::size_t>(existing - plans_.begin()));

    const auto plan_index = plans_.size();
    ++binding_revision_;
    plans_.push_back(std::move(candidate));
    for (std::uint32_t trainset_index = 0U; trainset_index < plans_.back().trainsets;
        ++trainset_index) {
        RailVehicleState state{};
        state.service_id = plans_.back().service_id;
        state.trainset_index = trainset_index;
        state.status = RailVehicleStatus::Running;
        vehicle_plan_indices_.push_back(plan_index);
        states_.push_back(state);
        poses_.push_back({});
        previous_visual_positions_.push_back({});
        movement_authorities_.push_back(std::numeric_limits<double>::infinity());
        reversal_permissions_.push_back(1U);
    }
    reset_plan_vehicles(network, plan_index);
    // A newly bound fleet is immediately eligible for saving, before its
    // first simulation tick. Persist the same deterministic block authority
    // that restore computes so save -> load is byte-stable and a train cannot
    // briefly start with infinite authority.
    compute_movement_authorities();
    for (std::size_t index = 0U; index < states_.size(); ++index)
        states_[index].movement_authority_metres = movement_authorities_[index];
    return result;
}

RailVehicleBindResult RailVehicleRuntime::bind_train(const RailNetwork& network,
    const TrainRuntimeSpec& train) {
    return bind_service(network, train.service_id, make_rail_vehicle_motion_spec(train),
        train.trainsets);
}

std::optional<RailVehicleBindResult> RailVehicleRuntime::synchronize_services(
    const RailNetwork& network, RailVehicleMotionSpec motion,
    RailServiceId excluded_service_id) {
    const auto same_motion = [](const RailVehicleMotionSpec& a, const RailVehicleMotionSpec& b) {
        return nearly_equal(a.train_length_metres, b.train_length_metres) &&
            nearly_equal(a.maximum_speed_kmh, b.maximum_speed_kmh) &&
            nearly_equal(a.acceleration_metres_per_second_squared, b.acceleration_metres_per_second_squared) &&
            nearly_equal(a.deceleration_metres_per_second_squared, b.deceleration_metres_per_second_squared);
    };
    // Work backwards because erase_plan compacts both the plan and vehicle
    // arrays. A manually suspended service deliberately remains bound so
    // Start resumes the same consist instead of making it vanish and respawn.
    for (std::size_t index = plans_.size(); index > 0U; --index) {
        const auto plan_index = index - 1U;
        const auto* service = find_service(network, plans_[plan_index].service_id);
        const bool retain = plans_[plan_index].service_id != excluded_service_id &&
            service != nullptr && service->assigned_trainsets != 0U &&
            !service->route_edges.empty() &&
            (service->state == RailOperatingState::Active ||
                service->state == RailOperatingState::Suspended);
        if (!retain) erase_plan(plan_index);
    }

    std::optional<RailVehicleBindResult> first_failure;
    for (const auto& service : network.services()) {
        if (service.id == excluded_service_id || service.assigned_trainsets == 0U ||
            service.route_edges.empty() ||
            (service.state != RailOperatingState::Active &&
                service.state != RailOperatingState::Suspended)) continue;
        const auto existing = std::find_if(plans_.begin(), plans_.end(),
            [&service](const RoutePlan& plan) { return plan.service_id == service.id; });
        // The service owns its saved formation. The caller's default still
        // supplies stock for old services with no formation selection.
        const auto selected_motion = same_motion(service.motion, default_rail_service_motion_spec) ?
            motion : service.motion;
        if (existing != plans_.end() &&
            existing->trainsets == service.assigned_trainsets &&
            same_motion(existing->motion, selected_motion) &&
            plan_matches_service(network, *existing, service)) continue;

        if (existing != plans_.end()) {
            RoutePlan replacement;
            const auto rebuilt = make_plan(network, service.id, selected_motion,
                service.assigned_trainsets, replacement);
            if (rebuilt.success() && preserve_plan_vehicles(network,
                static_cast<std::size_t>(existing - plans_.begin()), replacement)) continue;
        }
        const auto result = bind_service(network, service.id, selected_motion,
            service.assigned_trainsets);
        if (result.success()) continue;
        // bind_service preserves an old valid plan when replacement validation
        // fails. That is useful for editors, but the live fleet must never draw
        // a ghost on geometry that no longer represents this service.
        (void)unbind_service(service.id);
        if (!first_failure) first_failure = result;
    }
    return first_failure;
}

bool RailVehicleRuntime::unbind_service(RailServiceId service_id) {
    const auto found = std::find_if(plans_.begin(), plans_.end(), [service_id](
        const RoutePlan& plan) { return plan.service_id == service_id; });
    if (found == plans_.end()) return false;
    erase_plan(static_cast<std::size_t>(found - plans_.begin()));
    return true;
}

bool RailVehicleRuntime::remove_trainset(RailNetwork& network,
    RailServiceId service_id, std::uint32_t trainset_index) {
    const auto* service = find_service(network, service_id);
    const auto found = std::find_if(states_.begin(), states_.end(), [&](const auto& state) {
        return state.service_id == service_id && state.trainset_index == trainset_index;
    });
    if (service == nullptr || found == states_.end() || service->assigned_trainsets == 0U)
        return false;
    const auto index = static_cast<std::size_t>(found - states_.begin());
    const auto plan_index = vehicle_plan_indices_[index];
    if (plan_index >= plans_.size() || plans_[plan_index].trainsets != service->assigned_trainsets ||
        !plan_matches_service(network, plans_[plan_index], *service)) return false;
    const auto remaining = service->assigned_trainsets - 1U;
    if (!network.assign_trainsets(service_id, remaining)) return false;
    if (remaining == 0U) {
        (void)network.set_service_state(service_id, RailOperatingState::Suspended);
        erase_plan(plan_index);
        return true;
    }
    ++binding_revision_;
    --plans_[plan_index].trainsets;
    const auto erase_index = [index](auto& values) {
        values.erase(values.begin() + static_cast<std::ptrdiff_t>(index));
    };
    erase_index(states_); erase_index(poses_); erase_index(previous_visual_positions_); erase_index(vehicle_plan_indices_);
    erase_index(movement_authorities_); erase_index(reversal_permissions_);
    // Keep sparse identities: legacy double-track poses use the ID parity to
    // select their physical running track. Renumbering changes real positions.
    // Rail v13 reuses the saved u32 identity; no additional fields are needed.
    compute_movement_authorities();
    for (std::size_t i = 0U; i < states_.size(); ++i) {
        states_[i].movement_authority_metres = movement_authorities_[i];
        update_pose(network, plans_[vehicle_plan_indices_[i]], states_[i], poses_[i]);
    }
    return true;
}

std::vector<RailVehicleStopEstimate> RailVehicleRuntime::station_timeline(
    const RailNetwork& network, std::size_t vehicle_index) const {
    std::vector<RailVehicleStopEstimate> result;
    if (vehicle_index >= states_.size() || vehicle_index >= poses_.size() ||
        !poses_[vehicle_index].valid) return result;
    const auto& state = states_[vehicle_index];
    const auto& pose = poses_[vehicle_index];
    const auto& plan = plans_[vehicle_plan_indices_[vehicle_index]];
    const auto* service = find_service(network, state.service_id);
    if (service == nullptr || service->state != RailOperatingState::Active ||
        state.route_index >= plan.segments.size() ||
        service->route_edges != plan.source_route_edges ||
        !plan_matches_service(network, plan, *service)) return result;
    const auto& segment = plan.segments[state.route_index];
    const double cap = std::min(limited_speed_mps(plan.motion.maximum_speed_kmh),
        segment.maximum_speed_metres_per_second);
    const double current_metres = plan.segment_start_metres[state.route_index] +
        state.metres_along_route_edge;
    const double current_seconds = plan.segment_start_seconds[state.route_index] +
        state.metres_along_route_edge / cap;
    double elapsed = std::max(0.0, state.dwell_remaining_seconds);
    double previous_seconds = current_seconds;
    double initial_speed = std::clamp(state.speed_metres_per_second, 0.0, cap);
    bool next = true;
    result.reserve(plan.source_stops.size());
    for (std::size_t ordinal = 0U; ordinal < plan.source_stops.size(); ++ordinal) {
        const auto i = state.travelling_forward ? ordinal : plan.source_stops.size() - 1U - ordinal;
        if (plan.source_stopping_pattern[i] == 0U) continue;
        RailVehicleStopEstimate row{};
        row.station_id = plan.source_stops[i];
        row.track_index = plan.public_edges_are_double_track_centrelines ?
            (state.travelling_forward ? 0U : 1U) : plan.source_stop_points[i].track_index;
        if (pose.dwelling && row.station_id == state.dwelling_station_id) {
            row.status = RailVehicleStopStatus::Current;
            row.eta_seconds = 0.0;
        } else if ((state.travelling_forward && plan.stop_route_metres[i] < current_metres - position_epsilon) ||
            (!state.travelling_forward && plan.stop_route_metres[i] > current_metres + position_epsilon) ||
            (std::abs(plan.stop_route_metres[i] - current_metres) <= position_epsilon &&
                row.station_id != pose.next_station_id)) {
            row.status = RailVehicleStopStatus::Past;
        } else {
            row.status = next ? RailVehicleStopStatus::Next : RailVehicleStopStatus::Future;
            next = false;
            // Route speed limits give the cruise component. Acceleration and
            // braking add the lost time relative to cruise, then known dwell.
            // This is deliberately an ETA approximation, not a second runtime
            // simulation or an absolute clock tied to the solar display.
            const double cruise = std::abs(plan.stop_route_seconds[i] - previous_seconds);
            const double acceleration = (cap - initial_speed) * (cap - initial_speed) /
                (2.0 * plan.motion.acceleration_metres_per_second_squared * cap);
            const double braking = cap / (2.0 * plan.motion.deceleration_metres_per_second_squared);
            elapsed += cruise + acceleration + braking;
            if (!pose.signal_held && std::isfinite(elapsed)) row.eta_seconds = elapsed;
            elapsed += config_.station_dwell_seconds;
            previous_seconds = plan.stop_route_seconds[i];
            initial_speed = 0.0;
        }
        result.push_back(row);
    }
    return result;
}

std::vector<RailVehicleStationApproach> RailVehicleRuntime::station_approaches(
    const RailNetwork& network, std::size_t vehicle_index,
    std::span<const RailStationId> station_targets, double maximum_distance_metres) const {
    std::vector<RailVehicleStationApproach> result;
    if (station_targets.empty() || !std::isfinite(maximum_distance_metres) || maximum_distance_metres < 0.0 ||
        vehicle_index >= states_.size() || vehicle_index >= poses_.size() || !poses_[vehicle_index].valid)
        return result;
    const auto& state = states_[vehicle_index];
    const auto& pose = poses_[vehicle_index];
    const auto& plan = plans_[vehicle_plan_indices_[vehicle_index]];
    const auto* service = find_service(network, state.service_id);
    if (!service || service->state != RailOperatingState::Active || service->assigned_trainsets == 0U ||
        plan.trainsets != service->assigned_trainsets || state.route_index >= plan.segments.size() ||
        state.status == RailVehicleStatus::RouteInvalid || state.status == RailVehicleStatus::ServiceInactive ||
        state.status == RailVehicleStatus::TransitionLimitReached)
        return result;
    const double current = plan.segment_start_metres[state.route_index] + state.metres_along_route_edge;
    const double direction = state.travelling_forward ? 1.0 : -1.0;
    double next_stop_distance = std::numeric_limits<double>::infinity();
    for (const auto& passage : plan.station_passages) {
        const double distance = (passage.route_metres - current) * direction;
        if (passage.stopping && distance > position_epsilon)
            next_stop_distance = std::min(next_stop_distance, distance);
    }
    for (const auto& passage : plan.station_passages) {
        const double distance = (passage.route_metres - current) * direction;
        if (!std::isfinite(distance)) continue;
        const bool stationary=pose.dwelling||state.terminal_stop_serviced;
        // Reversal happens before terminal dwell, so occupied platform
        // clearance is symmetric even though an approach is directional.
        if (stationary ? (passage.stopping || std::abs(distance)>passage.tail_clearance_metres) :
            (distance>maximum_distance_metres || distance>next_stop_distance+position_epsilon)) continue;
        if (std::find(station_targets.begin(), station_targets.end(), passage.station_id) == station_targets.end()) continue;
        // A stopped/starting terminal or any already-served stopping station
        // is never an arriving train. Through trains remain warned until the
        // rear of the formation clears the far end of the actual platform.
        if (passage.stopping ? distance <= position_epsilon : distance < -passage.tail_clearance_metres) continue;
        const auto track = plan.public_edges_are_double_track_centrelines ?
            (state.travelling_forward ? 0U : 1U) : passage.track_index;
        const auto existing = std::find_if(result.begin(), result.end(), [&](const auto& value) {
            return value.station_id == passage.station_id && value.track_index == track;
        });
        const RailVehicleStationApproach approach{passage.station_id, track, distance, passage.stopping};
        if (existing == result.end()) result.push_back(approach);
        else if (std::abs(distance) < std::abs(existing->distance_metres)) *existing = approach;
    }
    // Only a close encounter for a requested platform needs the expensive
    // graph/stop binding validation. Stale geometry is never returned, and
    // unrelated fleets allocate nothing or traverse their full route edges.
    if (!result.empty() && !plan_matches_service(network, plan, *service)) result.clear();
    return result;
}

void RailVehicleRuntime::clear() noexcept {
    ++binding_revision_;
    plans_.clear();
    vehicle_plan_indices_.clear();
    states_.clear();
    poses_.clear();
    previous_visual_positions_.clear();
    movement_authorities_.clear();
    reversal_permissions_.clear();
}

void RailVehicleRuntime::erase_plan(std::size_t index) {
    ++binding_revision_;
    std::size_t destination = 0U;
    for (std::size_t source = 0U; source < vehicle_plan_indices_.size(); ++source) {
        const auto source_plan_index = vehicle_plan_indices_[source];
        if (source_plan_index == index) continue;
        vehicle_plan_indices_[destination] = source_plan_index > index ? source_plan_index - 1U :
            source_plan_index;
        states_[destination] = states_[source];
        poses_[destination] = poses_[source];
        previous_visual_positions_[destination] = previous_visual_positions_[source];
        movement_authorities_[destination] = movement_authorities_[source];
        reversal_permissions_[destination] = reversal_permissions_[source];
        ++destination;
    }
    vehicle_plan_indices_.resize(destination);
    states_.resize(destination);
    poses_.resize(destination);
    previous_visual_positions_.resize(destination);
    movement_authorities_.resize(destination);
    reversal_permissions_.resize(destination);
    plans_.erase(plans_.begin() + static_cast<std::ptrdiff_t>(index));
}

void RailVehicleRuntime::reset_plan_vehicles(const RailNetwork& network,
    std::size_t plan_index) noexcept {
    if (plan_index >= plans_.size()) return;
    const auto& plan = plans_[plan_index];
    double total_length = 0.0;
    for (const auto& segment : plan.segments) total_length += segment.length;
    std::uint32_t ordinal = 0U;
    for (std::size_t vehicle_index = 0U; vehicle_index < states_.size(); ++vehicle_index) {
        if (vehicle_index >= vehicle_plan_indices_.size() ||
            vehicle_plan_indices_[vehicle_index] != plan_index) continue;
        const auto elapsed = states_[vehicle_index].fixed_ticks_elapsed;
        // Binding/topology rebuilds deliberately create a new dense fleet.
        // A deletion never calls this path, so its surviving IDs stay stable.
        const auto trainset_index = ordinal++;
        RailVehicleState state{};
        state.service_id = plan.service_id;
        state.trainset_index = trainset_index;
        state.fixed_ticks_elapsed = elapsed;
        state.status = RailVehicleStatus::Running;
        // A shuttle alternates directions; a circular cycle runs all forward.
        state.travelling_forward = plan.circular || (trainset_index & 1U) == 0U;
        const double phase = plan.trainsets > 1U ? static_cast<double>(trainset_index) /
            static_cast<double>(plan.trainsets) : 0.0;
        double remaining_distance = phase * total_length;
        for (std::size_t route_index = 0U; route_index < plan.segments.size(); ++route_index) {
            const auto& segment = plan.segments[route_index];
            if (remaining_distance > segment.length && route_index + 1U < plan.segments.size()) {
                remaining_distance -= segment.length;
                continue;
            }
            state.route_index = route_index;
            state.metres_along_route_edge = std::clamp(remaining_distance, 0.0, segment.length);
            break;
        }
        if (trainset_index == 0U && !plan.segments.empty()) {
            const auto& anchor = plan.segments.front().start_station;
            if (station_is_scheduled_stop(plan, anchor) &&
                config_.station_dwell_seconds > position_epsilon) {
                state.status = RailVehicleStatus::Dwelling;
                state.dwell_remaining_seconds = config_.station_dwell_seconds;
                state.dwelling_station_id = anchor.station_id;
                state.dwelling_x = anchor.stop_x;
                state.dwelling_z = anchor.stop_z;
                state.dwelling_elevation = anchor.stop_elevation;
            }
        }
        states_[vehicle_index] = state;
        previous_visual_positions_[vehicle_index] = {};
        update_pose(network, plan, states_[vehicle_index], poses_[vehicle_index]);
    }
}

bool RailVehicleRuntime::plan_matches_service(const RailNetwork& network,
    const RoutePlan& plan, const RailService& service) const noexcept {
    if (service.id != plan.service_id || service.circular != plan.circular ||
        service.route_edges.size() != plan.source_route_edges.size() ||
        rail_service_cycle_stop_count(service) != plan.source_stops.size() ||
        plan.source_stop_points.size() != plan.source_stops.size() ||
        service.stopping_pattern.size() != service.stops.size() ||
        (!service.stop_points.empty() && service.stop_points.size() != service.stops.size())) return false;
    for (std::size_t index = 0U; index < plan.source_route_edges.size(); ++index) {
        if (service.route_edges[index] != plan.source_route_edges[index]) return false;
    }
    for (const auto& segment : plan.segments) {
        const auto* edge = find_edge(network, segment.edge_id);
        if (edge == nullptr || !edge->enabled || edge->id != segment.edge_id ||
            !finite_positive(edge->length) || !finite_positive(edge->maximum_speed_kmh) ||
            !nearly_equal(edge->length, segment.length) ||
            !nearly_equal(limited_speed_mps(edge->maximum_speed_kmh),
                segment.maximum_speed_metres_per_second) ||
            edge->elevation_mode != segment.elevation_mode ||
            (segment.starts_at_edge_from && (edge->from != segment.start_node || edge->to != segment.end_node)) ||
            (!segment.starts_at_edge_from && (edge->to != segment.start_node || edge->from != segment.end_node)) ||
            find_node(network, edge->from) == nullptr || find_node(network, edge->to) == nullptr) return false;
    }
    for (std::size_t visit = 0U; visit < plan.source_stops.size(); ++visit) {
        const auto index = rail_service_cycle_stop_index(service, visit);
        const bool stopping = service.stopping_pattern[index] || (service.circular && index == 0U);
        if (service.stops[index] != plan.source_stops[visit] ||
            static_cast<std::uint8_t>(stopping ? 1U : 0U) !=
                plan.source_stopping_pattern[visit]) return false;
        RailServiceStop requested{};
        if (service.stop_points.empty()) {
            requested.station_id = service.stops[index];
        } else {
            requested = service.stop_points[index];
        }
        const auto resolved = network.resolve_service_stop(requested);
        if (!resolved || !(*resolved == plan.source_stop_points[visit])) return false;
        const auto* station = find_station(network, resolved->station_id);
        if (station == nullptr || (stopping &&
                !formation_fits_platform(*station, plan.motion.train_length_metres))) return false;
    }
    return true;
}

bool RailVehicleRuntime::station_is_scheduled_stop(const RoutePlan& plan,
    const StationAnchor& anchor) const noexcept {
    if (!anchor.present || anchor.station_id == 0U || anchor.node_id == 0U) return false;
    for (std::size_t index = 0U; index < plan.source_stop_points.size(); ++index) {
        const auto& stop = plan.source_stop_points[index];
        if (plan.source_stopping_pattern[index] != 0U &&
            stop.station_id == anchor.station_id && stop.track_index == anchor.track_index &&
            stop.stop_node_id == anchor.node_id)
            return true;
    }
    return false;
}

RailVehicleRuntime::ServiceTiming RailVehicleRuntime::estimate_service_timing(
    const RailNetwork& network, RailServiceId id, RailVehicleMotionSpec motion) const {
    ServiceTiming result;
    RoutePlan plan;
    if (!make_plan(network, id, motion, 1U, plan).success()) return result;
    RailVehicleState state{};
    state.service_id = id;
    state.status = RailVehicleStatus::Running;
    if (plan.circular) {
        // One loop from the origin back to the origin. forward_arrivals has
        // one entry per service stop (the origin is not repeated); a passed
        // stop keeps -1. backward_arrivals stays empty: there is no return
        // shuttle. The origin dwell is the timetable holding point.
        const auto stop_count = plan.source_stops.size() - 1U;
        result.forward_arrivals.assign(stop_count, -1.0);
        result.forward_arrivals.front() = 0.0;
        std::size_t next_visit = 1U;
        double elapsed = 0.0, dwell = 0.0;
        const auto limit = static_cast<std::uint64_t>(14400.0 / config_.fixed_tick_seconds);
        for (std::uint64_t tick = 0; tick < limit; ++tick) {
            const auto before = state;
            advance_vehicle(network, plan, state, std::numeric_limits<double>::infinity(), true, false);
            elapsed += config_.fixed_tick_seconds;
            if (before.status == RailVehicleStatus::Dwelling) dwell += config_.fixed_tick_seconds;
            // Circular trains only move forward, so the index decreases
            // exactly when the cycle wraps through the origin.
            const bool wrapped = state.route_index < before.route_index;
            if (wrapped) {
                result.journey_minutes = elapsed / 60.0;
                result.cycle_minutes = (elapsed + config_.station_dwell_seconds) / 60.0;
                result.dwell_minutes = dwell / 60.0;
                result.turnaround_minutes = config_.station_dwell_seconds / 60.0;
                result.running_minutes = result.cycle_minutes - result.dwell_minutes -
                    result.turnaround_minutes;
                result.valid = true;
                return result;
            }
            const bool arrival = state.status == RailVehicleStatus::Dwelling &&
                (before.status != RailVehicleStatus::Dwelling ||
                    before.dwelling_station_id != state.dwelling_station_id);
            if (arrival && state.route_index < plan.segment_start_metres.size()) {
                const double position = route_position(plan, state);
                for (std::size_t visit = next_visit; visit < stop_count; ++visit) {
                    if (plan.source_stopping_pattern[visit] == 0U ||
                        std::abs(plan.stop_route_metres[visit] - position) > 0.5) continue;
                    result.forward_arrivals[visit] = elapsed / 60.0;
                    next_visit = visit + 1U;
                    break;
                }
            }
            if (state.status == RailVehicleStatus::RouteInvalid ||
                state.status == RailVehicleStatus::TransitionLimitReached) return result;
        }
        return result;
    }
    const auto count = plan.source_stops.size();
    result.forward_arrivals.assign(count, -1.0);
    result.backward_arrivals.assign(count, -1.0);
    result.forward_arrivals.front() = 0.0;
    double elapsed = 0.0, reverse_start = 0.0, dwell = 0.0, terminal = 0.0;
    bool returned = false;
    const auto limit = static_cast<std::uint64_t>(14400.0 / config_.fixed_tick_seconds);
    for (std::uint64_t tick = 0; tick < limit; ++tick) {
        const auto before = state;
        advance_vehicle(network, plan, state, std::numeric_limits<double>::infinity(), true, false);
        elapsed += config_.fixed_tick_seconds;
        if (before.status == RailVehicleStatus::Dwelling) {
            if (before.dwelling_station_id == plan.source_stops.front() ||
                before.dwelling_station_id == plan.source_stops.back()) terminal += config_.fixed_tick_seconds;
            else dwell += config_.fixed_tick_seconds;
        }
        const bool arrival = state.status == RailVehicleStatus::Dwelling &&
            (before.status != RailVehicleStatus::Dwelling || before.dwelling_station_id != state.dwelling_station_id);
        if (arrival) {
            for (std::size_t i = 0; i < count; ++i) {
                if (plan.source_stops[i] != state.dwelling_station_id) continue;
                auto& times = returned ? result.backward_arrivals : result.forward_arrivals;
                if (times[i] < 0.0) times[i] = (elapsed - (returned ? reverse_start : 0.0)) / 60.0;
            }
        }
        if (before.travelling_forward && !state.travelling_forward) {
            returned = true;
            result.journey_minutes = elapsed / 60.0;
            result.forward_arrivals.back() = result.journey_minutes;
            result.backward_arrivals.back() = 0.0;
            reverse_start = elapsed + config_.station_dwell_seconds;
        } else if (returned && !before.travelling_forward && state.travelling_forward) {
            result.backward_arrivals.front() = (elapsed - reverse_start) / 60.0;
            // The arrival tick starts the final terminal dwell. Include it once.
            result.cycle_minutes = (elapsed + config_.station_dwell_seconds) / 60.0;
            result.dwell_minutes = dwell / 60.0;
            result.turnaround_minutes = (terminal + config_.station_dwell_seconds) / 60.0;
            result.running_minutes = result.cycle_minutes - result.dwell_minutes - result.turnaround_minutes;
            result.valid = true;
            return result;
        }
        if (state.status == RailVehicleStatus::RouteInvalid || state.status == RailVehicleStatus::TransitionLimitReached) return result;
    }
    return result;
}

double RailVehicleRuntime::route_position(const RoutePlan& plan,
    const RailVehicleState& state) noexcept {
    if (state.route_index >= plan.segments.size()) return 0.0;
    double position = 0.0;
    for (std::size_t index = 0U; index < state.route_index; ++index)
        position += plan.segments[index].length;
    return position + std::clamp(state.metres_along_route_edge, 0.0,
        plan.segments[state.route_index].length);
}

void RailVehicleRuntime::compute_movement_authorities() noexcept {
    std::fill(movement_authorities_.begin(), movement_authorities_.end(),
        std::numeric_limits<double>::infinity());
    std::fill(reversal_permissions_.begin(), reversal_permissions_.end(),
        static_cast<std::uint8_t>(1U));
    for (std::size_t vehicle = 0U; vehicle < states_.size(); ++vehicle) {
        if (vehicle >= vehicle_plan_indices_.size() ||
            vehicle_plan_indices_[vehicle] >= plans_.size()) continue;
        const auto plan_index = vehicle_plan_indices_[vehicle];
        const auto& plan = plans_[plan_index];
        const auto& follower = states_[vehicle];
        if (follower.status == RailVehicleStatus::RouteInvalid ||
            follower.status == RailVehicleStatus::ServiceInactive) continue;
        const double follower_position = route_position(plan, follower);
        const double follower_front = follower.travelling_forward ?
            follower_position + plan.motion.train_length_metres :
            follower_position - plan.motion.train_length_metres;
        if (plan.circular) {
            // Every train runs forward round the cycle: the leader is the
            // next train ahead modulo the loop length. No terminal reversal.
            for (std::size_t other = 0U; other < states_.size(); ++other) {
                if (other == vehicle || other >= vehicle_plan_indices_.size() ||
                    vehicle_plan_indices_[other] != plan_index ||
                    states_[other].status == RailVehicleStatus::RouteInvalid ||
                    states_[other].status == RailVehicleStatus::ServiceInactive) continue;
                double ahead = route_position(plan, states_[other]) - follower_position;
                if (ahead <= position_epsilon) ahead += plan.total_length_metres;
                if (ahead <= position_epsilon || ahead >= plan.total_length_metres - position_epsilon)
                    continue;
                // Moving block on the loop: the follower may close up to the
                // leader's rear plus the separation. Fixed blocks measured
                // from route metre 0 do not tile a loop whose length is not a
                // block multiple and could hold two trains on each other.
                const double authority = ahead - plan.motion.train_length_metres -
                    config_.minimum_train_separation_metres;
                movement_authorities_[vehicle] = std::min(movement_authorities_[vehicle],
                    std::max(0.0, authority));
            }
            continue;
        }
        for (std::size_t other = 0U; other < states_.size(); ++other) {
            if (other == vehicle || other >= vehicle_plan_indices_.size() ||
                vehicle_plan_indices_[other] != plan_index ||
                states_[other].travelling_forward != follower.travelling_forward ||
                states_[other].status == RailVehicleStatus::RouteInvalid ||
                states_[other].status == RailVehicleStatus::ServiceInactive) continue;
            const double leader_position = route_position(plan, states_[other]);
            double authority = std::numeric_limits<double>::infinity();
            if (follower.travelling_forward && leader_position > follower_position + position_epsilon) {
                const double occupied_block_start = std::floor(
                    leader_position / config_.block_length_metres) * config_.block_length_metres;
                authority = occupied_block_start - follower_front -
                    config_.minimum_train_separation_metres;
            } else if (!follower.travelling_forward &&
                leader_position < follower_position - position_epsilon) {
                const double occupied_block_end = (std::floor(
                    leader_position / config_.block_length_metres) + 1.0) *
                    config_.block_length_metres;
                authority = follower_front - occupied_block_end -
                    config_.minimum_train_separation_metres;
            }
            if (std::isfinite(authority)) {
                movement_authorities_[vehicle] = std::min(movement_authorities_[vehicle],
                    std::max(0.0, authority));
            }
        }

        // A terminal reversal enters the opposite directional track. Reserve
        // that track's terminal block before changing direction; otherwise a
        // train could be perfectly spaced on arrival and overlap a departing
        // consist as soon as its heading flips.
        const bool reversed_forward = !follower.travelling_forward;
        const double terminal_position = follower.travelling_forward ?
            plan.total_length_metres : 0.0;
        const double reversed_front = reversed_forward ?
            terminal_position + plan.motion.train_length_metres :
            terminal_position - plan.motion.train_length_metres;
        for (std::size_t other = 0U; other < states_.size(); ++other) {
            if (other == vehicle || other >= vehicle_plan_indices_.size() ||
                vehicle_plan_indices_[other] != plan_index ||
                states_[other].travelling_forward != reversed_forward ||
                states_[other].status == RailVehicleStatus::RouteInvalid ||
                states_[other].status == RailVehicleStatus::ServiceInactive) continue;
            const double leader_position = route_position(plan, states_[other]);
            double reversal_authority = 0.0;
            if (reversed_forward) {
                const double occupied_block_start = std::floor(
                    leader_position / config_.block_length_metres) * config_.block_length_metres;
                reversal_authority = occupied_block_start - reversed_front -
                    config_.minimum_train_separation_metres;
            } else {
                const double occupied_block_end = (std::floor(
                    leader_position / config_.block_length_metres) + 1.0) *
                    config_.block_length_metres;
                reversal_authority = reversed_front - occupied_block_end -
                    config_.minimum_train_separation_metres;
            }
            if (reversal_authority <= position_epsilon) {
                reversal_permissions_[vehicle] = 0U;
                break;
            }
        }
    }

    // Enforce physical edge occupancy across different services, suspended
    // consists blocking shared tracks, and single-track opposing approaches.
    for (std::size_t vehicle = 0U; vehicle < states_.size(); ++vehicle) {
        if (vehicle >= vehicle_plan_indices_.size() ||
            vehicle_plan_indices_[vehicle] >= plans_.size()) continue;
        const auto plan_index = vehicle_plan_indices_[vehicle];
        const auto& plan = plans_[plan_index];
        const auto& follower = states_[vehicle];
        if (follower.status == RailVehicleStatus::RouteInvalid ||
            follower.status == RailVehicleStatus::ServiceInactive ||
            follower.route_index >= plan.segments.size()) continue;

        const double lookahead = std::max(400.0,
            plan.motion.train_length_metres * 2.0 + config_.minimum_train_separation_metres * 2.0);
        const double single_track_corridor_lookahead = !plan.public_edges_are_double_track_centrelines ?
            std::max(lookahead, 3200.0) : lookahead;
        const auto& first_seg = plan.segments[follower.route_index];
        const double follower_offset = follower.travelling_forward ?
            follower.metres_along_route_edge :
            (first_seg.length - follower.metres_along_route_edge);
        double dist_to_seg_entry = -follower_offset;
        std::size_t seg_idx = follower.route_index;
        const std::size_t last_idx = plan.segments.size() - 1U;
        bool passed_station_turnout = false;
        for (std::size_t step = 0U; step < plan.segments.size(); ++step) {
            const auto& seg = plan.segments[seg_idx];
            const bool beyond_same_dir_lookahead =
                dist_to_seg_entry - plan.motion.train_length_metres * 0.5 > lookahead;
            if (!seg.legacy_station_access) {
                const bool seg_from_edge_origin =
                    (follower.travelling_forward == seg.starts_at_edge_from);
                for (std::size_t other = 0U; other < states_.size(); ++other) {
                    if (other == vehicle || other >= vehicle_plan_indices_.size() ||
                        other >= poses_.size() || !poses_[other].valid ||
                        states_[other].status == RailVehicleStatus::RouteInvalid) continue;
                    const auto other_plan_index = vehicle_plan_indices_[other];
                    if (other_plan_index >= plans_.size()) continue;
                    const auto& other_plan = plans_[other_plan_index];
                    const auto& other_state = states_[other];
                    const bool other_inactive =
                        other_state.status == RailVehicleStatus::ServiceInactive;
                    if (other_plan_index == plan_index && !other_inactive &&
                        (plan.public_edges_are_double_track_centrelines ||
                            other_state.travelling_forward == follower.travelling_forward)) continue;
                    if (other_state.route_index >= other_plan.segments.size()) continue;
                    const auto& other_seg = other_plan.segments[other_state.route_index];
                    if (other_seg.legacy_station_access || other_seg.edge_id != seg.edge_id)
                        continue;

                    if (plan.public_edges_are_double_track_centrelines &&
                        other_plan.public_edges_are_double_track_centrelines &&
                        (follower.travelling_forward != other_state.travelling_forward)) {
                        continue;
                    }

                    const bool other_from_edge_origin =
                        (other_state.travelling_forward == other_seg.starts_at_edge_from);
                    const double other_edge_u = other_seg.starts_at_edge_from ?
                        other_state.metres_along_route_edge :
                        (other_seg.length - other_state.metres_along_route_edge);
                    const double other_s_in_seg = seg_from_edge_origin ?
                        other_edge_u : (seg.length - other_edge_u);
                    const double center_ahead = dist_to_seg_entry + other_s_in_seg;
                    const double combined_half_lengths =
                        (plan.motion.train_length_metres + other_plan.motion.train_length_metres) * 0.5;

                    const bool opposing = !other_inactive &&
                        (seg_from_edge_origin != other_from_edge_origin);
                    if (!opposing || other_inactive) {
                        if (!beyond_same_dir_lookahead && center_ahead > position_epsilon) {
                            const double authority = center_ahead - combined_half_lengths -
                                config_.minimum_train_separation_metres;
                            movement_authorities_[vehicle] = std::min(
                                movement_authorities_[vehicle], std::max(0.0, authority));
                        }
                    } else if (!plan.public_edges_are_double_track_centrelines && !passed_station_turnout) {
                        if (step > 0U) {
                            const double dist_front_to_entry = dist_to_seg_entry -
                                plan.motion.train_length_metres * 0.5;
                            const double authority = dist_front_to_entry -
                                config_.minimum_train_separation_metres * 0.5;
                            movement_authorities_[vehicle] = std::min(
                                movement_authorities_[vehicle], std::max(0.0, authority));
                        } else if (center_ahead > -position_epsilon && vehicle > other) {
                            const double authority = center_ahead - combined_half_lengths -
                                config_.minimum_train_separation_metres * 0.5;
                            movement_authorities_[vehicle] = std::min(
                                movement_authorities_[vehicle], std::max(0.0, authority));
                        }
                    }
                }
            }
            const auto& exit_station = follower.travelling_forward ? seg.end_station : seg.start_station;
            if (exit_station.station_id != 0U) passed_station_turnout = true;
            dist_to_seg_entry += seg.length;
            if (dist_to_seg_entry - plan.motion.train_length_metres * 0.5 > single_track_corridor_lookahead ||
                (beyond_same_dir_lookahead && passed_station_turnout)) break;
            if (follower.travelling_forward) {
                if (seg_idx < last_idx) ++seg_idx;
                else if (plan.circular) seg_idx = 0U;
                else break;
            } else {
                if (seg_idx > 0U) --seg_idx;
                else if (plan.circular) seg_idx = last_idx;
                else break;
            }
        }
    }
}

void RailVehicleRuntime::advance_vehicle(const RailNetwork& network,
    const RoutePlan& plan, RailVehicleState& state,
    double movement_authority_metres, bool reversal_allowed, bool apply_timetable) const noexcept {
    if (state.route_index >= plan.segments.size()) {
        state.status = RailVehicleStatus::RouteInvalid;
        return;
    }
    double terminal_dwell = config_.station_dwell_seconds;
    if (apply_timetable) {
        const auto* service = find_service(network, plan.service_id);
        if (service && service->frequency_per_hour > 0.0) {
            const double scheduled_cycle = 60.0 * service->assigned_trainsets / service->frequency_per_hour;
            // A shuttle holds the spare time at both terminals; a circular
            // cycle holds it all at its origin.
            terminal_dwell += std::max(0.0, scheduled_cycle - service->cycle_time_minutes) *
                (plan.circular ? 60.0 : 30.0);
        }
    }
    const bool circular = plan.circular;
    const std::size_t last_index = plan.segments.size() - 1U;
    // Next segment index in a travel direction; a shuttle has none at its ends.
    const auto step_index = [&](std::size_t index, bool forward, std::size_t& next) noexcept {
        if (forward) {
            if (index < last_index) { next = index + 1U; return true; }
            if (!circular) return false;
            next = 0U;
            return true;
        }
        if (index > 0U) { next = index - 1U; return true; }
        if (!circular) return false;
        next = last_index;
        return true;
    };
    // The route turns back at the boundary reached from `index`: the train
    // must stop there and change ends, even at a passed station.
    const auto boundary_reverses = [&](std::size_t index, bool forward) noexcept {
        if (forward) return plan.segments[index].reverses_after;
        if (index > 0U) return plan.segments[index - 1U].reverses_after;
        return circular && plan.segments[last_index].reverses_after;
    };
    const auto must_stop_at = [&](std::size_t index, bool forward) noexcept {
        const auto& candidate = plan.segments[index];
        return station_is_scheduled_stop(plan, forward ? candidate.end_station : candidate.start_station) ||
            boundary_reverses(index, forward);
    };
    const auto set_dwell_location = [&](const StationAnchor& anchor,
        const RouteSegment& arrival_segment, bool forward_arrival) noexcept {
        if (anchor.present) {
            state.dwelling_station_id = anchor.station_id;
            state.dwelling_x = anchor.stop_x;
            state.dwelling_z = anchor.stop_z;
            state.dwelling_elevation = anchor.stop_elevation;
            return;
        }
        state.dwelling_station_id = 0U;
        if (const auto* node = find_node(network,
                forward_arrival ? arrival_segment.end_node : arrival_segment.start_node)) {
            state.dwelling_x = node->x;
            state.dwelling_z = node->z;
            state.dwelling_elevation = node->elevation;
        }
    };
    double seconds_remaining = config_.fixed_tick_seconds;
    double authority_remaining = movement_authority_metres;
    std::uint32_t transitions = 0U;
    if (state.status == RailVehicleStatus::TransitionLimitReached ||
        state.status == RailVehicleStatus::SignalHeld) state.status = RailVehicleStatus::Running;

    while (seconds_remaining > position_epsilon) {
        if (state.dwell_remaining_seconds > position_epsilon) {
            const double consumed = std::min(seconds_remaining, state.dwell_remaining_seconds);
            state.dwell_remaining_seconds = std::max(0.0, state.dwell_remaining_seconds - consumed);
            seconds_remaining -= consumed;
            state.speed_metres_per_second = 0.0;
            if (state.dwell_remaining_seconds > position_epsilon || seconds_remaining <= position_epsilon) {
                state.status = RailVehicleStatus::Dwelling;
                return;
            }
            state.dwelling_station_id = 0U;
            state.status = RailVehicleStatus::Running;
        }

        if (authority_remaining <= position_epsilon) {
            state.movement_authority_metres = 0.0;
            state.speed_metres_per_second = 0.0;
            state.status = RailVehicleStatus::SignalHeld;
            return;
        }

        if (transitions >= config_.maximum_segment_transitions_per_tick) {
            state.status = RailVehicleStatus::TransitionLimitReached;
            return;
        }
        const auto& segment = plan.segments[state.route_index];
        state.metres_along_route_edge = std::clamp(state.metres_along_route_edge, 0.0,
            segment.length);
        const double distance_to_boundary = state.travelling_forward ?
            segment.length - state.metres_along_route_edge : state.metres_along_route_edge;
        const auto& arrival_anchor = state.travelling_forward ? segment.end_station :
            segment.start_station;
        const bool stopping_here = must_stop_at(state.route_index, state.travelling_forward);

        if (distance_to_boundary <= position_epsilon) {
            const bool at_terminal = !circular && ((state.travelling_forward &&
                state.route_index + 1U >= plan.segments.size()) ||
                (!state.travelling_forward && state.route_index == 0U));
            if (at_terminal && !reversal_allowed) {
                state.speed_metres_per_second = 0.0;
                if (stopping_here && !state.terminal_stop_serviced &&
                    config_.station_dwell_seconds > position_epsilon) {
                    state.status = RailVehicleStatus::Dwelling;
                    state.dwell_remaining_seconds = config_.station_dwell_seconds;
                    set_dwell_location(arrival_anchor, segment, state.travelling_forward);
                    state.terminal_stop_serviced = true;
                } else {
                    state.status = RailVehicleStatus::SignalHeld;
                }
                return;
            }
            const bool dwell_required = stopping_here && !state.terminal_stop_serviced;
            const bool forward_arrival = state.travelling_forward;
            bool direction_reversed = false;
            bool cycle_end = false;
            if (state.travelling_forward) {
                if (state.route_index + 1U < plan.segments.size()) {
                    ++state.route_index;
                    state.metres_along_route_edge = 0.0;
                } else if (circular) {
                    state.route_index = 0U;
                    state.metres_along_route_edge = 0.0;
                    cycle_end = true;
                } else {
                    state.travelling_forward = false;
                    state.metres_along_route_edge = segment.length;
                    direction_reversed = true;
                }
            } else if (state.route_index > 0U) {
                --state.route_index;
                state.metres_along_route_edge = plan.segments[state.route_index].length;
            } else if (circular) {
                state.route_index = last_index;
                state.metres_along_route_edge = plan.segments[last_index].length;
            } else {
                state.travelling_forward = true;
                state.metres_along_route_edge = 0.0;
                direction_reversed = true;
            }
            if (dwell_required || direction_reversed)
                state.speed_metres_per_second = 0.0;
            ++transitions;
            state.terminal_stop_serviced = false;
            if (dwell_required && config_.station_dwell_seconds > position_epsilon) {
                state.status = RailVehicleStatus::Dwelling;
                state.dwell_remaining_seconds = at_terminal || cycle_end ? terminal_dwell :
                    config_.station_dwell_seconds;
                set_dwell_location(arrival_anchor, segment, forward_arrival);
                return;
            }
            // A terminal reversal changes directional track and invalidates
            // the movement authority calculated at the start of this tick.
            if (direction_reversed) return;
            continue;
        }

        double speed_limit = std::min(limited_speed_mps(plan.motion.maximum_speed_kmh),
            segment.maximum_speed_metres_per_second);
        // Check every lower limit within the vehicle's full stopping distance.
        const double curve_brake_rate = plan.motion.deceleration_metres_per_second_squared;
        const double vehicle_max_speed = limited_speed_mps(plan.motion.maximum_speed_kmh);
        const double lookahead_distance = vehicle_max_speed * vehicle_max_speed / (2.0 * curve_brake_rate);
        double distance_to_limit = distance_to_boundary;
        std::size_t limit_index = state.route_index;
        for (std::size_t guard = 0U; distance_to_limit <= lookahead_distance &&
            guard <= plan.segments.size(); ++guard) {
            if (!step_index(limit_index, state.travelling_forward, limit_index)) break;
            const auto& upcoming = plan.segments[limit_index];
            const double upcoming_limit = std::min(vehicle_max_speed, upcoming.maximum_speed_metres_per_second);
            if (upcoming_limit < std::min(vehicle_max_speed, segment.maximum_speed_metres_per_second)) {
                const double approach_limit = std::max(0.0, std::sqrt(upcoming_limit * upcoming_limit +
                    2.0 * curve_brake_rate * distance_to_limit) - curve_brake_rate * seconds_remaining);
                speed_limit = std::min(speed_limit, approach_limit);
            }
            distance_to_limit += upcoming.length;
        }
        // Look through intervening route segments to the next scheduled stop.
        // Limiting braking to the final segment made a short station throat
        // trigger an impossible last-moment speed drop at the platform.
        double distance_to_scheduled_stop = distance_to_boundary;
        bool scheduled_stop_ahead = false;
        std::size_t stop_search_index = state.route_index;
        for (std::size_t guard = 0U; guard <= plan.segments.size(); ++guard) {
            if (must_stop_at(stop_search_index, state.travelling_forward)) {
                scheduled_stop_ahead = true;
                break;
            }
            if (!step_index(stop_search_index, state.travelling_forward, stop_search_index)) break;
            distance_to_scheduled_stop += plan.segments[stop_search_index].length;
        }
        if (scheduled_stop_ahead) {
            // Target the speed at the end of this fixed step. Using the
            // instantaneous sqrt(2ad) curve delayed the first brake step and
            // left a small but visible residual speed to discard at the stop.
            const double braking_limit = std::max(0.0, std::sqrt(std::max(0.0,
                2.0 * plan.motion.deceleration_metres_per_second_squared *
                    distance_to_scheduled_stop)) -
                plan.motion.deceleration_metres_per_second_squared * seconds_remaining);
            speed_limit = std::min(speed_limit, braking_limit);
        }
        if (std::isfinite(authority_remaining)) {
            const double signal_braking_limit = std::max(0.0, std::sqrt(std::max(0.0,
                2.0 * plan.motion.deceleration_metres_per_second_squared *
                    authority_remaining)) -
                plan.motion.deceleration_metres_per_second_squared * seconds_remaining);
            speed_limit = std::min(speed_limit, signal_braking_limit);
        }
        // Never clamp the physical state directly to a newly lowered target;
        // approach it through the train's authored service-brake rate.
        const double previous_speed = std::max(0.0, state.speed_metres_per_second);
        const double rate = speed_limit >= previous_speed ?
            plan.motion.acceleration_metres_per_second_squared :
            plan.motion.deceleration_metres_per_second_squared;
        const double speed_delta = rate * seconds_remaining;
        const double next_speed = speed_limit >= previous_speed ?
            std::min(speed_limit, previous_speed + speed_delta) :
            std::max(speed_limit, previous_speed - speed_delta);
        const double average_speed = (previous_speed + next_speed) * 0.5;
        const double proposed_distance = average_speed * seconds_remaining;
        const bool signal_before_boundary = std::isfinite(authority_remaining) &&
            authority_remaining + config_.station_stop_tolerance_metres < distance_to_boundary;
        const double movement_limit = signal_before_boundary ? authority_remaining :
            distance_to_boundary;
        if (proposed_distance + position_epsilon < movement_limit) {
            state.metres_along_route_edge += state.travelling_forward ? proposed_distance :
                -proposed_distance;
            if (std::isfinite(authority_remaining))
                authority_remaining = std::max(0.0, authority_remaining - proposed_distance);
            state.movement_authority_metres = authority_remaining;
            state.speed_metres_per_second = next_speed;
            state.status = RailVehicleStatus::Running;
            return;
        }

        // The small fixed step makes this trapezoidal estimate stable while
        // preserving leftover time for a neighbouring segment or dwell.
        const double used_seconds = average_speed > position_epsilon ?
            std::min(seconds_remaining, movement_limit / average_speed) : seconds_remaining;
        seconds_remaining = std::max(0.0, seconds_remaining - used_seconds);
        state.metres_along_route_edge += state.travelling_forward ? movement_limit :
            -movement_limit;
        if (std::isfinite(authority_remaining))
            authority_remaining = std::max(0.0, authority_remaining - movement_limit);
        state.movement_authority_metres = authority_remaining;
        if (signal_before_boundary) {
            state.speed_metres_per_second = 0.0;
            state.status = RailVehicleStatus::SignalHeld;
            return;
        }
        state.metres_along_route_edge = state.travelling_forward ? segment.length : 0.0;
        state.speed_metres_per_second = stopping_here ? 0.0 : next_speed;
        ++transitions;
        const bool at_terminal = !circular && ((state.travelling_forward &&
            state.route_index + 1U >= plan.segments.size()) ||
            (!state.travelling_forward && state.route_index == 0U));
        if (at_terminal && !reversal_allowed) {
            state.speed_metres_per_second = 0.0;
            if (stopping_here && !state.terminal_stop_serviced &&
                config_.station_dwell_seconds > position_epsilon) {
                state.status = RailVehicleStatus::Dwelling;
                state.dwell_remaining_seconds = at_terminal ? terminal_dwell : config_.station_dwell_seconds;
                set_dwell_location(arrival_anchor, segment, state.travelling_forward);
                state.terminal_stop_serviced = true;
            } else {
                state.status = RailVehicleStatus::SignalHeld;
            }
            return;
        }
        const bool dwell_required = stopping_here && !state.terminal_stop_serviced;
        const bool forward_arrival = state.travelling_forward;
        bool direction_reversed = false;
        bool cycle_end = false;
        if (state.travelling_forward) {
            if (state.route_index + 1U < plan.segments.size()) {
                ++state.route_index;
                state.metres_along_route_edge = 0.0;
            } else if (circular) {
                state.route_index = 0U;
                state.metres_along_route_edge = 0.0;
                cycle_end = true;
            } else {
                state.travelling_forward = false;
                state.metres_along_route_edge = segment.length;
                direction_reversed = true;
            }
        } else if (state.route_index > 0U) {
            --state.route_index;
            state.metres_along_route_edge = plan.segments[state.route_index].length;
        } else if (circular) {
            state.route_index = last_index;
            state.metres_along_route_edge = plan.segments[last_index].length;
        } else {
            state.travelling_forward = true;
            state.metres_along_route_edge = 0.0;
            direction_reversed = true;
        }
        state.terminal_stop_serviced = false;
        if (dwell_required && config_.station_dwell_seconds > position_epsilon) {
            state.status = RailVehicleStatus::Dwelling;
            state.dwell_remaining_seconds = cycle_end ? terminal_dwell : config_.station_dwell_seconds;
            set_dwell_location(arrival_anchor, segment, forward_arrival);
            return;
        }
        if (direction_reversed) return;
    }
    if (state.status != RailVehicleStatus::Dwelling)
        state.status = RailVehicleStatus::Running;
}

void RailVehicleRuntime::update_pose(const RailNetwork& network, const RoutePlan& plan,
    RailVehicleState& state, RailVehiclePose& pose) const noexcept {
    pose = {};
    pose.service_id = state.service_id;
    pose.trainset_index = state.trainset_index;
    pose.station_id = state.dwell_remaining_seconds > position_epsilon ?
        state.dwelling_station_id : 0U;
    pose.speed_metres_per_second = state.speed_metres_per_second;
    pose.movement_authority_metres = state.movement_authority_metres;
    pose.dwelling = state.dwell_remaining_seconds > position_epsilon;
    pose.signal_held = state.status == RailVehicleStatus::SignalHeld;
    if (state.status == RailVehicleStatus::RouteInvalid || state.route_index >= plan.segments.size())
        return;
    const auto& segment = plan.segments[state.route_index];
    pose.speed_limit_kmh = std::min(plan.motion.maximum_speed_kmh,
        segment.maximum_speed_metres_per_second * 3.6);
    const auto* edge = find_edge(network, segment.edge_id);
    if (edge == nullptr) return;
    const auto* from = find_node(network, edge->from);
    const auto* to = find_node(network, edge->to);
    if (from == nullptr || to == nullptr || !finite_positive(edge->length)) return;
    const double segment_distance = std::clamp(state.metres_along_route_edge, 0.0,
        segment.length);
    pose.edge_id = edge->id;
    pose.metres_from_edge_origin = segment.starts_at_edge_from ? segment_distance :
        segment.length - segment_distance;
    const double edge_fraction = std::clamp(pose.metres_from_edge_origin / edge->length, 0.0, 1.0);
    pose.x = from->x + (to->x - from->x) * edge_fraction;
    pose.z = from->z + (to->z - from->z) * edge_fraction;
    pose.elevation = from->elevation + (to->elevation - from->elevation) * edge_fraction;
    const bool travelling_from_edge_from = state.travelling_forward == segment.starts_at_edge_from;
    pose.heading_radians = std::remainder(std::atan2(to->z - from->z, to->x - from->x) +
        (travelling_from_edge_from ? 0.0 : std::numbers::pi), 2.0 * std::numbers::pi);

    // Legacy city fixtures store a single public corridor centreline while
    // the rail renderer emits its two actual tracks at +/-1.55 m. Select the
    // same deterministic directional track for the authoritative vehicle.
    const std::uint32_t visual_track_index = state.travelling_forward ? 0U : 1U;
    if (plan.public_edges_are_double_track_centrelines && !edge->station_internal) {
        double axis_x = to->x - from->x;
        double axis_z = to->z - from->z;
        const double axis_length = std::hypot(axis_x, axis_z);
        if (axis_length > position_epsilon) {
            axis_x /= axis_length;
            axis_z /= axis_length;
            // Match RailNetwork's directionless station-axis
            // canonicalisation, so the running track meets its platform stop.
            if (axis_x < -1.0e-9 || (std::abs(axis_x) <= 1.0e-9 && axis_z < 0.0)) {
                axis_x = -axis_x;
                axis_z = -axis_z;
            }
            const double offset = visual_track_index == 0U ?
                -rail_standard_station_track_offset : rail_standard_station_track_offset;
            pose.x += -axis_z * offset;
            pose.z += axis_x * offset;
        }
    }

    const auto face_nearest_public_edge = [&]() {
        std::size_t heading_index = state.route_index;
        while (heading_index < plan.segments.size()) {
            const auto& heading_segment = plan.segments[heading_index];
            const auto* heading_edge = find_edge(network, heading_segment.edge_id);
            if (heading_edge != nullptr && !heading_edge->station_internal) {
                const auto* heading_from = find_node(network, heading_edge->from);
                const auto* heading_to = find_node(network, heading_edge->to);
                if (heading_from != nullptr && heading_to != nullptr) {
                    const bool heading_from_edge_from = state.travelling_forward ==
                        heading_segment.starts_at_edge_from;
                    pose.heading_radians = std::remainder(std::atan2(heading_to->z - heading_from->z,
                        heading_to->x - heading_from->x) + (heading_from_edge_from ? 0.0 :
                        std::numbers::pi), 2.0 * std::numbers::pi);
                }
                return;
            }
            if (state.travelling_forward) {
                if (heading_index + 1U >= plan.segments.size()) return;
                ++heading_index;
            } else {
                if (heading_index == 0U) return;
                --heading_index;
            }
        }
    };

    // The station-centre migration link is graph compatibility data, not a
    // visible piece of rail. Hold the train on its platform track while the
    // simulation crosses that tiny link and retain the public route heading.
    if (segment.legacy_station_access) {
        if (const auto stop = network.station_stop(edge->station_id, visual_track_index)) {
            pose.x = stop->x;
            pose.z = stop->z;
            pose.elevation = stop->elevation;
        }
        face_nearest_public_edge();
    }

    if (pose.dwelling) {
        pose.x = state.dwelling_x;
        pose.z = state.dwelling_z;
        pose.elevation = state.dwelling_elevation;
        if (plan.public_edges_are_double_track_centrelines) {
            if (const auto stop = network.station_stop(state.dwelling_station_id,
                    visual_track_index)) {
                pose.x = stop->x;
                pose.z = stop->z;
                pose.elevation = stop->elevation;
            }
        }
        // Legacy station access links run sideways from a former centre node
        // to the platform.  A stopped train should face its next real route
        // edge, not that migration-only link.
        face_nearest_public_edge();
    }
    // Derive the driver's operational display from the same ordered route
    // state that moves the train. It is not a separate timetable animation.
    double distance_to_stop = state.travelling_forward ?
        segment.length - segment_distance : segment_distance;
    std::size_t search_index = state.route_index;
    for (std::size_t guard = 0U; search_index < plan.segments.size() &&
        guard <= plan.segments.size(); ++guard) {
        const auto& search = plan.segments[search_index];
        const auto& arrival = state.travelling_forward ?
            search.end_station : search.start_station;
        if (station_is_scheduled_stop(plan, arrival) &&
            arrival.station_id != state.dwelling_station_id) {
            pose.next_station_id = arrival.station_id;
            pose.distance_to_next_station_metres = std::max(0.0, distance_to_stop);
            break;
        }
        if (state.travelling_forward) {
            if (plan.circular && search_index + 1U >= plan.segments.size()) search_index = static_cast<std::size_t>(-1);
            else if (search_index + 1U >= plan.segments.size()) break;
            ++search_index;
        } else {
            if (search_index == 0U) break;
            --search_index;
        }
        distance_to_stop += plan.segments[search_index].length;
    }
    if (pose.dwelling) {
        pose.station_stop_error_metres = std::hypot(
            pose.x - state.dwelling_x, pose.z - state.dwelling_z);
        // The compatibility centreline fixture replaces the stored centre
        // target with its exact selected platform track above.
        if (plan.public_edges_are_double_track_centrelines)
            pose.station_stop_error_metres = 0.0;
    }
    pose.valid = std::isfinite(pose.x) && std::isfinite(pose.z) &&
        std::isfinite(pose.elevation) && std::isfinite(pose.heading_radians);
}

double RailVehicleRuntime::visual_dwell_seconds(const RailNetwork& network,
    std::size_t vehicle_index) const noexcept {
    double duration=config_.station_dwell_seconds;
    if(vehicle_index>=states_.size() || vehicle_index>=vehicle_plan_indices_.size()) return duration;
    const auto plan_index=vehicle_plan_indices_[vehicle_index];
    if(plan_index>=plans_.size()) return duration;
    const auto& plan=plans_[plan_index];
    const auto station=states_[vehicle_index].dwelling_station_id;
    if(plan.source_stops.empty() || station==0 ||
        (station!=plan.source_stops.front() && station!=plan.source_stops.back())) return duration;
    const auto* service=find_service(network,plan.service_id);
    if(service && service->frequency_per_hour>0) {
        const double cycle=60.0*service->assigned_trainsets/service->frequency_per_hour;
        // A circular cycle holds all spare time at its origin.
        duration+=std::max(0.0,cycle-service->cycle_time_minutes)*(plan.circular?60.0:30.0);
    }
    return duration;
}

double RailVehicleRuntime::visual_route_metres(std::size_t vehicle_index) const noexcept {
    if(vehicle_index>=states_.size() || vehicle_index>=vehicle_plan_indices_.size()) return 0;
    const auto plan=vehicle_plan_indices_[vehicle_index];
    if(plan>=plans_.size() || states_[vehicle_index].route_index>=plans_[plan].segments.size()) return 0;
    return route_position(plans_[plan],states_[vehicle_index]);
}

std::optional<RailVehiclePose> RailVehicleRuntime::pose_at_formation_offset(
    const RailNetwork& network, std::size_t vehicle_index,
    double metres_ahead) const noexcept {
    if (vehicle_index >= states_.size() ||
        vehicle_index >= vehicle_plan_indices_.size() ||
        !std::isfinite(metres_ahead)) return std::nullopt;
    const auto plan_index = vehicle_plan_indices_[vehicle_index];
    if (plan_index >= plans_.size()) return std::nullopt;
    const auto& plan = plans_[plan_index];
    if (plan.segments.empty()) return std::nullopt;

    auto sampled_state = states_[vehicle_index];
    if (sampled_state.route_index >= plan.segments.size()) return std::nullopt;
    sampled_state.metres_along_route_edge = std::clamp(
        sampled_state.metres_along_route_edge, 0.0,
        plan.segments[sampled_state.route_index].length);
    const bool reference_direction = sampled_state.travelling_forward;
    const bool route_forward = metres_ahead >= 0.0 ?
        reference_direction : !reference_direction;
    double remaining = std::abs(metres_ahead);
    double terminal_excess = 0.0;
    std::size_t circular_steps = 0U;
    while (remaining > position_epsilon) {
        const auto& segment = plan.segments[sampled_state.route_index];
        // Migration-only links run sideways between the old station centre
        // and a platform. They occupy graph distance, but no physical length
        // along the visible train: consuming them compresses the consist.
        const double available = segment.legacy_station_access ? 0.0 : route_forward ?
            segment.length - sampled_state.metres_along_route_edge :
            sampled_state.metres_along_route_edge;
        if (remaining <= available + position_epsilon) {
            sampled_state.metres_along_route_edge += route_forward ?
                remaining : -remaining;
            remaining = 0.0;
            break;
        }
        remaining -= std::max(0.0, available);
        // A circular route has no terminal: cars behind the head wrap round
        // through the origin. Cars never fold back across a change of ends.
        if (plan.circular) {
            const auto last = plan.segments.size() - 1U;
            const auto previous = sampled_state.route_index == 0U ? last : sampled_state.route_index - 1U;
            const bool crosses_reversal = route_forward ? segment.reverses_after :
                plan.segments[previous].reverses_after;
            if (!crosses_reversal && ++circular_steps <= 4U * plan.segments.size()) {
                if (route_forward) {
                    sampled_state.route_index = sampled_state.route_index == last ? 0U :
                        sampled_state.route_index + 1U;
                    sampled_state.metres_along_route_edge = 0.0;
                } else {
                    sampled_state.route_index = previous;
                    sampled_state.metres_along_route_edge = plan.segments[previous].length;
                }
                continue;
            }
            sampled_state.metres_along_route_edge = route_forward ? segment.length : 0.0;
            terminal_excess = remaining;
            remaining = 0.0;
            break;
        }
        if (route_forward) {
            if (sampled_state.route_index + 1U >= plan.segments.size()) {
                sampled_state.metres_along_route_edge = segment.length;
                terminal_excess = remaining;
                remaining = 0.0;
                break;
            }
            ++sampled_state.route_index;
            sampled_state.metres_along_route_edge = 0.0;
        } else {
            if (sampled_state.route_index == 0U) {
                sampled_state.metres_along_route_edge = 0.0;
                terminal_excess = remaining;
                remaining = 0.0;
                break;
            }
            --sampled_state.route_index;
            sampled_state.metres_along_route_edge =
                plan.segments[sampled_state.route_index].length;
        }
    }
    sampled_state.travelling_forward = reference_direction;

    // At a terminal an offset can finish on an invisible access link. Use
    // the nearest physical tangent for both zero-offset and extrapolated cars.
    if(plan.segments[sampled_state.route_index].legacy_station_access) {
        const auto original=sampled_state.route_index;
        bool found=false;
        for(std::size_t distance=1U;distance<plan.segments.size() && !found;++distance) {
            for(const bool forward:{route_forward,!route_forward}) {
                if((forward && distance>=plan.segments.size()-original) ||
                   (!forward && distance>original))continue;
                const auto index=forward?original+distance:original-distance;
                if(plan.segments[index].legacy_station_access)continue;
                sampled_state.route_index=index;
                sampled_state.metres_along_route_edge=forward?0.:plan.segments[index].length;
                found=true;break;
            }
        }
    }

    // The reference may currently be dwelling, but offset car centres must
    // remain spread over the route instead of all inheriting the same stop
    // coordinate from update_pose's dwell correction.
    sampled_state.dwell_remaining_seconds = 0.0;
    sampled_state.dwelling_station_id = 0U;
    sampled_state.status = RailVehicleStatus::Running;
    RailVehiclePose pose{};
    update_pose(network, plan, sampled_state, pose);
    if (!pose.valid) return std::nullopt;
    // A formation can extend beyond its route reference at a terminal while
    // approaching or dwelling. Clamping every out-of-route car centre to the
    // same end node collapses those cars into one another for the last frame
    // before the dwelling layout takes over. Continue along the terminal
    // tangent so the requested spacing remains stable through that transition.
    if (terminal_excess > position_epsilon) {
        const double signed_excess = metres_ahead >= 0.0 ?
            terminal_excess : -terminal_excess;
        pose.x += std::cos(pose.heading_radians) * signed_excess;
        pose.z += std::sin(pose.heading_radians) * signed_excess;
    }
    return pose;
}

std::optional<RailVehiclePose> RailVehicleRuntime::leading_cab_pose(
    const RailNetwork& network, std::size_t vehicle_index,
    double train_length_metres) const noexcept {
    if (vehicle_index >= states_.size() || vehicle_index >= poses_.size() ||
        vehicle_index >= vehicle_plan_indices_.size() || !poses_[vehicle_index].valid)
        return std::nullopt;
    const auto plan_index = vehicle_plan_indices_[vehicle_index];
    if (plan_index >= plans_.size()) return std::nullopt;
    const auto& reference = poses_[vehicle_index];
    const double length = train_length_metres > 0.0 && std::isfinite(train_length_metres) ?
        train_length_metres : plans_[plan_index].motion.train_length_metres;
    const double cab_offset = std::max(0.0, length * 0.5 - 2.2);
    if (reference.dwelling || cab_offset <= position_epsilon) {
        auto cab = reference;
        cab.x += std::cos(cab.heading_radians) * cab_offset;
        cab.z += std::sin(cab.heading_radians) * cab_offset;
        return cab;
    }
    auto cab = pose_at_formation_offset(network, vehicle_index, cab_offset);
    if (!cab) return reference;
    cab->service_id = reference.service_id;
    cab->trainset_index = reference.trainset_index;
    cab->speed_metres_per_second = reference.speed_metres_per_second;
    cab->speed_limit_kmh = reference.speed_limit_kmh;
    cab->dwelling = reference.dwelling;
    cab->signal_held = reference.signal_held;
    cab->movement_authority_metres = reference.movement_authority_metres;
    cab->station_stop_error_metres = reference.station_stop_error_metres;
    cab->next_station_id = reference.next_station_id;
    cab->distance_to_next_station_metres = reference.distance_to_next_station_metres;
    return cab;
}

double rail_visual_interpolation_offset(const RailVisualPosition& previous,
    const RailVisualPosition& current, RailEdgeId route_edge_at_previous,
    double alpha, double maximum_tick_distance) noexcept {
    if (!previous.valid || !current.valid || previous.edge_id != route_edge_at_previous ||
        previous.travelling_forward != current.travelling_forward ||
        !std::isfinite(previous.route_metres) || !std::isfinite(current.route_metres) ||
        !std::isfinite(alpha) || !std::isfinite(maximum_tick_distance) || maximum_tick_distance < 0.0)
        return 0.0;
    const double distance = (current.route_metres - previous.route_metres) *
        (current.travelling_forward ? 1.0 : -1.0);
    if (distance < 0.0 || distance > maximum_tick_distance) return 0.0;
    return -distance * (1.0 - std::clamp(alpha, 0.0, 1.0));
}

double RailVehicleRuntime::visual_interpolation_offset(std::size_t vehicle_index,
    double alpha) const noexcept {
    if (vehicle_index >= states_.size() || vehicle_index >= previous_visual_positions_.size() ||
        vehicle_index >= vehicle_plan_indices_.size() || vehicle_plan_indices_[vehicle_index] >= plans_.size())
        return 0.0;
    const auto& plan = plans_[vehicle_plan_indices_[vehicle_index]];
    const auto& state = states_[vehicle_index];
    const auto& previous = previous_visual_positions_[vehicle_index];
    if (previous.route_index >= plan.segments.size() || state.route_index >= plan.segments.size() ||
        state.status == RailVehicleStatus::RouteInvalid || !poses_[vehicle_index].valid)
        return 0.0;
    // The formation sampler skips invisible legacy links, so their graph length
    // cannot be used as a physical rewind distance.
    const auto first = std::min(previous.route_index, state.route_index);
    const auto last = std::max(previous.route_index, state.route_index);
    for (auto index = first; index <= last; ++index)
        if (plan.segments[index].legacy_station_access) return 0.0;
    const RailVisualPosition current{state.route_index, plan.segments[state.route_index].edge_id,
        plan.segment_start_metres[state.route_index] + state.metres_along_route_edge,
        state.travelling_forward, true};
    return rail_visual_interpolation_offset(previous, current, plan.segments[previous.route_index].edge_id, alpha,
        plan.motion.maximum_speed_kmh / 3.6 * config_.fixed_tick_seconds + 0.01);
}

RailVehicleTickResult RailVehicleRuntime::tick(const RailNetwork& network) {
    RailVehicleTickResult result{};
    // Capture before any route rebuild or vehicle update. Rebuilds invalidate it.
    for (std::size_t index = 0U; index < states_.size(); ++index) {
        previous_visual_positions_[index] = {};
        if (index >= vehicle_plan_indices_.size() || vehicle_plan_indices_[index] >= plans_.size()) continue;
        const auto& plan = plans_[vehicle_plan_indices_[index]];
        const auto& state = states_[index];
        if (state.route_index >= plan.segments.size() || !poses_[index].valid ||
            state.status == RailVehicleStatus::RouteInvalid) continue;
        previous_visual_positions_[index] = {state.route_index, plan.segments[state.route_index].edge_id,
            plan.segment_start_metres[state.route_index] + state.metres_along_route_edge,
            state.travelling_forward, true};
    }
    // A service edit is rare, but must take effect as one deterministic tick
    // boundary.  Rebuild the physical (including station-internal) route
    // before advancing any of its trainsets, so a platform edit cannot leave
    // one train stopping on the previous track for an extra frame.
    for (std::size_t plan_index = 0U; plan_index < plans_.size(); ++plan_index) {
        const auto* service = find_service(network, plans_[plan_index].service_id);
        auto& plan = plans_[plan_index];
        plan.matches_service_this_tick = service != nullptr &&
            plan_matches_service(network, plan, *service);
        if (service == nullptr || plan.matches_service_this_tick)
            continue;
        RoutePlan replacement;
        const auto rebuilt = make_plan(network, plans_[plan_index].service_id,
            plans_[plan_index].motion, plans_[plan_index].trainsets, replacement);
        if (!rebuilt.success()) continue;
        if (!preserve_plan_vehicles(network, plan_index, replacement)) {
            ++binding_revision_;
            plans_[plan_index] = std::move(replacement);
            reset_plan_vehicles(network, plan_index);
        }
        plans_[plan_index].matches_service_this_tick =
            plan_matches_service(network, plans_[plan_index], *service);
    }
    compute_movement_authorities();
    for (std::size_t vehicle_index = 0U; vehicle_index < states_.size(); ++vehicle_index) {
        auto& state = states_[vehicle_index];
        auto& pose = poses_[vehicle_index];
        if (vehicle_index >= vehicle_plan_indices_.size() ||
            vehicle_plan_indices_[vehicle_index] >= plans_.size()) {
            state.status = RailVehicleStatus::RouteInvalid;
            pose = {};
            pose.service_id = state.service_id;
            pose.trainset_index = state.trainset_index;
            ++state.fixed_ticks_elapsed;
            ++result.invalid_vehicles;
            continue;
        }
        const auto& plan = plans_[vehicle_plan_indices_[vehicle_index]];
        const auto* service = find_service(network, plan.service_id);
        if (service == nullptr || !plan.matches_service_this_tick) {
            state.status = RailVehicleStatus::RouteInvalid;
            state.speed_metres_per_second = 0.0;
            update_pose(network, plan, state, pose);
            ++state.fixed_ticks_elapsed;
            ++result.invalid_vehicles;
            continue;
        }
        if (service->state != RailOperatingState::Active) {
            state.status = RailVehicleStatus::ServiceInactive;
            state.speed_metres_per_second = 0.0;
            update_pose(network, plan, state, pose);
            ++state.fixed_ticks_elapsed;
            ++result.inactive_vehicles;
            continue;
        }
        state.movement_authority_metres = movement_authorities_[vehicle_index];
        advance_vehicle(network, plan, state, movement_authorities_[vehicle_index],
            reversal_permissions_[vehicle_index] != 0U);
        update_pose(network, plan, state, pose);
        ++state.fixed_ticks_elapsed;
        switch (state.status) {
        case RailVehicleStatus::Running:
            ++result.running_vehicles;
            break;
        case RailVehicleStatus::Dwelling:
            ++result.dwelling_vehicles;
            break;
        case RailVehicleStatus::SignalHeld:
            ++result.signal_held_vehicles;
            break;
        case RailVehicleStatus::ServiceInactive:
            ++result.inactive_vehicles;
            break;
        case RailVehicleStatus::RouteInvalid:
            ++result.invalid_vehicles;
            break;
        case RailVehicleStatus::TransitionLimitReached:
            ++result.transition_limited_vehicles;
            break;
        }
    }
    double minimum_clearance = std::numeric_limits<double>::infinity();
    for (std::size_t first = 0U; first < states_.size(); ++first) {
        if (first >= vehicle_plan_indices_.size() ||
            vehicle_plan_indices_[first] >= plans_.size()) continue;
        const auto plan_index = vehicle_plan_indices_[first];
        const auto& plan = plans_[plan_index];
        if (states_[first].status == RailVehicleStatus::RouteInvalid ||
            states_[first].status == RailVehicleStatus::ServiceInactive) continue;
        for (std::size_t second = first + 1U; second < states_.size(); ++second) {
            if (second >= vehicle_plan_indices_.size() ||
                vehicle_plan_indices_[second] != plan_index ||
                states_[first].travelling_forward != states_[second].travelling_forward ||
                states_[second].status == RailVehicleStatus::RouteInvalid ||
                states_[second].status == RailVehicleStatus::ServiceInactive)
                continue;
            ++result.comparable_train_pairs;
            const double separation = std::abs(route_position(plan, states_[first]) -
                route_position(plan, states_[second])) - plan.motion.train_length_metres;
            minimum_clearance = std::min(minimum_clearance, separation);
        }
    }
    result.minimum_train_clearance_metres = std::isfinite(minimum_clearance) ?
        minimum_clearance : 0.0;
    return result;
}

} // namespace metroplex::rail
