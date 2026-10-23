#include "engine/transport/multimodal_transport.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_set>

namespace metroplex::transport {
namespace {
constexpr std::uint64_t Offset = 1469598103934665603ULL;
constexpr std::uint64_t Prime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { return (hash ^ value) * Prime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
double choice_weight(double generalized_minutes, double sensitivity) noexcept { return std::exp(-std::clamp(generalized_minutes * sensitivity, 0.0, 60.0)); }
bool valid_config(const MultimodalConfig& config) noexcept {
    if (config.update_period == 0U || config.feedback_iterations == 0U || config.feedback_iterations > 64U ||
        !finite_nonnegative(config.road_capacity) || !finite_nonnegative(config.road_free_flow_minutes) ||
        !finite_nonnegative(config.vehicle_occupancy) || config.vehicle_occupancy <= 0.0 ||
        !finite_nonnegative(config.feedback_smoothing) || config.feedback_smoothing <= 0.0 || config.feedback_smoothing > 1.0 ||
        !finite_nonnegative(config.rail_access_floor) || config.rail_access_floor > 1.0) return false;
    for (const auto value : {config.commute_trips_per_worker, config.service_trips_per_person,
        config.service_trips_per_commercial_activity, config.road_generalized_cost, config.rail_fare,
        config.transfer_penalty_minutes, config.station_stop_minutes, config.mode_choice_sensitivity,
        config.accessibility_decay_minutes}) if (!finite_nonnegative(value)) return false;
    return true;
}
}

MultimodalTransportSystem::MultimodalTransportSystem(std::size_t chunk_count, MultimodalConfig config)
    : config_(config), zones_(chunk_count) {
    if (config_.update_period == 0U) config_.update_period = 1U;
    if (config_.feedback_iterations == 0U) config_.feedback_iterations = 1U;
    config_.feedback_smoothing = std::clamp(config_.feedback_smoothing, 0.01, 1.0);
    config_.rail_access_floor = std::clamp(config_.rail_access_floor, 0.0, 1.0);
    recompute_hash();
}

bool MultimodalTransportSystem::set_config(const MultimodalConfig& config) noexcept {
    if (!valid_config(config)) return false;
    config_ = config; recompute_hash(); return true;
}

MultimodalMetrics MultimodalTransportSystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy, const rail::RailNetwork& rail_network, const freight::LogisticsSystem* logistics,
    std::span<const double> maximum_rail_shares) {
    metrics_.updated = false;
    if (world.chunks().size() != zones_.size() || economy.chunks().size() != zones_.size() ||
        (logistics != nullptr && logistics->chunks().size() != zones_.size()) ||
        (!maximum_rail_shares.empty() && maximum_rail_shares.size() != zones_.size())) { metrics_.stable = false; return metrics_; }
    if (has_update_tick_ && (tick_value <= last_update_tick_ || tick_value - last_update_tick_ < config_.update_period)) return metrics_;
    metrics_ = {}; metrics_.updated = true; metrics_.stable = true; metrics_.tick = tick_value;
    services_.clear(); stations_.clear();
    double passenger_demand = 0.0, freight_demand = 0.0;
    for (std::size_t i = 0; i < zones_.size(); ++i) {
        auto& zone = zones_[i]; zone.chunk = world.chunks()[i].coord();
        const auto population = static_cast<double>(world.chunks()[i].aggregate().population);
        const auto workers = static_cast<double>(world.chunks()[i].aggregate().employed);
        zone.demand[static_cast<std::size_t>(TripPurpose::Commute)] = workers * config_.commute_trips_per_worker;
        zone.demand[static_cast<std::size_t>(TripPurpose::CommercialService)] = population * config_.service_trips_per_person + economy.chunks()[i].commercial_activity * config_.service_trips_per_commercial_activity;
        zone.demand[static_cast<std::size_t>(TripPurpose::Freight)] = logistics != nullptr ? logistics->chunks()[i].production[0] + logistics->chunks()[i].production[2] : 0.0;
        passenger_demand += zone.demand[0] + zone.demand[1]; freight_demand += zone.demand[2];
        for (std::size_t p = 0; p < TripPurposeCount; ++p) metrics_.trips_by_purpose[p] += zone.demand[p];
    }
    double rail_capacity = 0.0, weighted_rail_time = 0.0,
        weighted_rail_fare = 0.0, frequency = 0.0,
        rail_access = config_.rail_access_floor;
    for (const auto& service : rail_network.services()) {
        if (service.state != rail::RailOperatingState::Active || service.type == rail::RailServiceType::Freight || service.capacity_per_hour <= 0.0) continue;
        const double effective_time = std::max(1.0, service.journey_minutes +
            service.waiting_time_minutes + (service.type == rail::RailServiceType::Rapid ? 0.0 : config_.transfer_penalty_minutes * 0.25));
        services_.push_back({service.id, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, service.operating_cost_per_hour,
            service.capacity_per_hour * 0.02, effective_time});
        rail_capacity += service.capacity_per_hour;
        weighted_rail_time += effective_time * service.capacity_per_hour;
        weighted_rail_fare += service.fare * service.capacity_per_hour;
        frequency += service.frequency_per_hour;
    }
    if (!rail_network.stations().empty()) {
        double access_sum = 0.0; for (const auto& station : rail_network.stations()) access_sum += station.access;
        rail_access = std::clamp(access_sum / static_cast<double>(rail_network.stations().size()), config_.rail_access_floor, 1.0);
    }
    const double rail_time = rail_capacity > 0.0 ? weighted_rail_time / rail_capacity + (frequency > 0.0 ? 30.0 / frequency : 60.0) : 1.0e6;
    const double average_rail_fare = rail_capacity > 0.0 ?
        weighted_rail_fare / rail_capacity : config_.rail_fare;
    double share = rail_capacity > 0.0 ? smoothed_rail_share_ : 0.0;
    double road_time = config_.road_free_flow_minutes;
    for (std::uint32_t iteration = 0; iteration < config_.feedback_iterations; ++iteration) {
        const double road_passengers = passenger_demand * (1.0 - share);
        const double road_vehicles = road_passengers / std::max(0.1, config_.vehicle_occupancy) + freight_demand;
        const double vc = road_vehicles / std::max(1.0, config_.road_capacity);
        road_time = config_.road_free_flow_minutes * (1.0 + 0.15 * std::pow(std::min(vc, 3.0), 4.0));
        const double road_weight = choice_weight(road_time + config_.road_generalized_cost, config_.mode_choice_sensitivity);
        const double rail_weight = choice_weight(rail_time + average_rail_fare +
            (1.0 - rail_access) * 30.0, config_.mode_choice_sensitivity) * rail_access;
        const double desired = rail_capacity > 0.0 ? rail_weight / std::max(1.0e-12, road_weight + rail_weight) : 0.0;
        share += (desired - share) * config_.feedback_smoothing;
        share = std::clamp(share, 0.0, 0.95);
    }
    const double previous_share = smoothed_rail_share_; smoothed_rail_share_ = share;
    std::vector<double> zone_desired_rail(zones_.size());
    double desired_rail = 0.0;
    for (std::size_t i = 0; i < zones_.size(); ++i) {
        const auto maximum = maximum_rail_shares.empty() ? 1.0 :
            (std::isfinite(maximum_rail_shares[i]) ? std::clamp(maximum_rail_shares[i], 0.0, 1.0) : 0.0);
        zone_desired_rail[i] = (zones_[i].demand[0] + zones_[i].demand[1]) * std::min(share, maximum);
        desired_rail += zone_desired_rail[i];
    }
    const double served_rail = std::min(desired_rail, rail_capacity);
    const double rail_unmet = std::max(0.0, desired_rail - served_rail);
    const double road_passenger = passenger_demand - served_rail;
    const double road_vehicles = road_passenger / std::max(0.1, config_.vehicle_occupancy) + freight_demand;
    metrics_.road_congestion = road_vehicles / std::max(1.0, config_.road_capacity);
    metrics_.trips_by_mode[0] = road_passenger + freight_demand;
    metrics_.trips_by_mode[1] = served_rail;
    metrics_.rail_ridership = served_rail; metrics_.unmet_demand = rail_unmet; metrics_.mode_choice_change = std::abs(share - previous_share);
    for (auto& service : services_) {
        const auto source = std::find_if(rail_network.services().begin(), rail_network.services().end(), [&](const auto& value) { return value.id == service.service_id; });
        if (source == rail_network.services().end()) continue;
        const double allocation = rail_capacity > 0.0 ? served_rail * source->capacity_per_hour / rail_capacity : 0.0;
        const double wanted = rail_capacity > 0.0 ? desired_rail * source->capacity_per_hour / rail_capacity : 0.0;
        service.boardings = allocation; service.alightings = allocation; service.passengers = allocation;
        service.capacity_utilization = allocation / std::max(1.0, source->capacity_per_hour); service.unmet_demand = std::max(0.0, wanted - allocation);
        service.fare_revenue = allocation * source->fare;
        metrics_.fare_revenue += service.fare_revenue; metrics_.operating_cost += service.operating_cost; metrics_.maintenance_cost += service.maintenance_cost;
    }
    double total_station_capacity = 0.0; for (const auto& station : rail_network.stations()) total_station_capacity += station.passenger_capacity;
    for (const auto& station : rail_network.stations()) {
        const double allocation = total_station_capacity > 0.0 ? served_rail * station.passenger_capacity / total_station_capacity : 0.0;
        const double wanted = total_station_capacity > 0.0 ? desired_rail * station.passenger_capacity / total_station_capacity : 0.0;
        stations_.push_back({station.id, allocation, allocation, allocation, allocation / std::max(1.0, station.passenger_capacity), std::max(0.0, wanted - allocation)});
    }
    double accessibility_sum = 0.0, time_weight = 0.0;
    for (std::size_t i = 0; i < zones_.size(); ++i) {
        auto& zone = zones_[i]; const double zone_passengers = zone.demand[0] + zone.demand[1];
        zone.rail_passenger_trips = desired_rail > 0.0 ? served_rail * zone_desired_rail[i] / desired_rail : 0.0;
        zone.road_passenger_trips = zone_passengers - zone.rail_passenger_trips;
        zone.road_freight = logistics != nullptr ? logistics->chunks()[i].production[0] + logistics->chunks()[i].production[2] : 0.0;
        zone.rail_freight = 0.0; zone.unmet_demand = desired_rail > 0.0 ? rail_unmet * zone_desired_rail[i] / desired_rail : 0.0;
        zone.average_travel_time = zone_passengers > 0.0 ? (zone.road_passenger_trips * road_time + zone.rail_passenger_trips * rail_time) / zone_passengers : 0.0;
        const double access = std::exp(-zone.average_travel_time / std::max(1.0, config_.accessibility_decay_minutes)) * (1.0 - zone.unmet_demand / std::max(1.0, zone_passengers));
        zone.jobs_accessibility = std::clamp(access, 0.0, 1.0); zone.resident_accessibility = std::clamp(access * 0.98 + 0.02, 0.0, 1.0);
        zone.commercial_accessibility = std::clamp(access * 0.95 + rail_access * 0.05, 0.0, 1.0);
        accessibility_sum += (zone.jobs_accessibility + zone.resident_accessibility + zone.commercial_accessibility) / 3.0;
        time_weight += zone.average_travel_time * zone_passengers;
    }
    metrics_.average_travel_time = passenger_demand > 0.0 ? time_weight / passenger_demand : 0.0;
    metrics_.average_accessibility = zones_.empty() ? 1.0 : accessibility_sum / static_cast<double>(zones_.size());
    metrics_.memory_bytes = zones_.capacity() * sizeof(ZoneTransportState) + services_.capacity() * sizeof(RailServiceRidership) + stations_.capacity() * sizeof(StationRidership);
    last_update_tick_ = tick_value; has_update_tick_ = true; recompute_hash(); metrics_.stable = validate_invariants(); return metrics_;
}

void MultimodalTransportSystem::apply_land_value_feedback(land_use::LandValueSystem& land_value) const {
    if (land_value.chunks().size() != zones_.size()) return;
    std::vector<land_use::LandValueExternalInput> inputs(land_value.external_inputs().begin(), land_value.external_inputs().end());
    if (inputs.size() != zones_.size()) inputs.resize(zones_.size());
    for (std::size_t i = 0; i < zones_.size(); ++i) { inputs[i].passenger_accessibility = zones_[i].resident_accessibility; inputs[i].customer_accessibility = zones_[i].commercial_accessibility; inputs[i].road_access = std::clamp(1.0 - metrics_.road_congestion * 0.25, 0.0, 1.0); inputs[i].congestion = std::clamp(metrics_.road_congestion, 0.0, 1.0); }
    land_value.set_external_inputs(inputs);
}

bool MultimodalTransportSystem::validate_invariants() const noexcept {
    if (!valid_config(config_) || !finite_nonnegative(smoothed_rail_share_) || smoothed_rail_share_ > 1.0) return false;
    for (const auto& zone : zones_) { for (const auto value : zone.demand) if (!finite_nonnegative(value)) return false; for (const auto value : {zone.road_passenger_trips, zone.rail_passenger_trips, zone.road_freight, zone.rail_freight, zone.unmet_demand, zone.average_travel_time, zone.jobs_accessibility, zone.resident_accessibility, zone.commercial_accessibility}) if (!finite_nonnegative(value)) return false; if (zone.jobs_accessibility > 1.0 || zone.resident_accessibility > 1.0 || zone.commercial_accessibility > 1.0) return false; }
    std::unordered_set<std::uint64_t> service_ids, station_ids;
    for (const auto& service : services_) if (service.service_id == 0U || !service_ids.insert(service.service_id).second || !finite_nonnegative(service.boardings) || !finite_nonnegative(service.alightings) || !finite_nonnegative(service.passengers) || !finite_nonnegative(service.capacity_utilization) || !finite_nonnegative(service.unmet_demand) || !finite_nonnegative(service.fare_revenue) || !finite_nonnegative(service.operating_cost) || !finite_nonnegative(service.maintenance_cost) || !finite_nonnegative(service.effective_travel_time)) return false;
    for (const auto& station : stations_) if (station.station_id == 0U || !station_ids.insert(station.station_id).second || !finite_nonnegative(station.boardings) || !finite_nonnegative(station.alightings) || !finite_nonnegative(station.passengers) || !finite_nonnegative(station.capacity_utilization) || !finite_nonnegative(station.unmet_demand)) return false;
    for (const auto& values : {metrics_.trips_by_purpose}) for (const auto value : values) if (!finite_nonnegative(value)) return false;
    for (const auto value : metrics_.trips_by_mode) if (!finite_nonnegative(value)) return false;
    for (const auto value : {metrics_.average_travel_time, metrics_.road_congestion, metrics_.rail_ridership,
        metrics_.unmet_demand, metrics_.average_accessibility, metrics_.fare_revenue, metrics_.operating_cost,
        metrics_.maintenance_cost, metrics_.mode_choice_change}) if (!finite_nonnegative(value)) return false;
    return metrics_.average_accessibility <= 1.0;
}

MultimodalPersistentState MultimodalTransportSystem::capture_persistent_state() const { return {config_, zones_, services_, stations_, metrics_, smoothed_rail_share_, last_update_tick_, has_update_tick_}; }
bool MultimodalTransportSystem::restore_persistent_state(const MultimodalPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    if (!valid_config(state.config)) return fail("invalid multimodal configuration");
    MultimodalTransportSystem candidate(state.zones.size(), state.config); candidate.config_ = state.config;
    candidate.zones_ = state.zones; candidate.services_ = state.services; candidate.stations_ = state.stations; candidate.metrics_ = state.metrics; candidate.smoothed_rail_share_ = state.smoothed_rail_share; candidate.last_update_tick_ = state.last_update_tick; candidate.has_update_tick_ = state.has_update_tick;
    if (!candidate.validate_invariants()) return fail("invalid multimodal transport persistent state"); candidate.recompute_hash(); if (state.metrics.state_hash != 0U && candidate.state_hash() != state.metrics.state_hash) return fail("multimodal transport state hash mismatch"); *this = std::move(candidate); return true;
}

void MultimodalTransportSystem::recompute_hash() noexcept {
    auto hash = Offset; hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U); hash = mix(hash, bits(smoothed_rail_share_));
    for (const auto& zone : zones_) { hash = mix(hash, static_cast<std::uint32_t>(zone.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(zone.chunk.y)); for (const auto value : zone.demand) hash = mix(hash, bits(value)); for (const auto value : {zone.road_passenger_trips, zone.rail_passenger_trips, zone.road_freight, zone.rail_freight, zone.unmet_demand, zone.average_travel_time, zone.jobs_accessibility, zone.resident_accessibility, zone.commercial_accessibility}) hash = mix(hash, bits(value)); }
    for (const auto& service : services_) { hash = mix(hash, service.service_id); hash = mix(hash, bits(service.boardings)); hash = mix(hash, bits(service.unmet_demand)); hash = mix(hash, bits(service.effective_travel_time)); }
    for (const auto& station : stations_) { hash = mix(hash, station.station_id); hash = mix(hash, bits(station.boardings)); hash = mix(hash, bits(station.unmet_demand)); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::transport
