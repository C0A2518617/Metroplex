#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/freight/logistics_system.h"
#include "engine/land_use/land_value.h"
#include "engine/rail/rail_network.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::transport {

enum class TripPurpose : std::uint8_t { Commute, CommercialService, Freight };
inline constexpr std::size_t TripPurposeCount = 3;
enum class TravelMode : std::uint8_t { PrivateRoad, RailTransit, Bus, Tram, Metro, Walking, Cycling, Ferry, Air };
inline constexpr std::size_t ActiveTravelModeCount = 2;

struct MultimodalConfig {
    std::uint32_t update_period = 8;
    std::uint32_t feedback_iterations = 4;
    double commute_trips_per_worker = 1.0;
    double service_trips_per_person = 0.20;
    double service_trips_per_commercial_activity = 0.30;
    double road_capacity = 1.0e6;
    double road_free_flow_minutes = 18.0;
    double vehicle_occupancy = 1.35;
    double road_generalized_cost = 2.0;
    double rail_fare = 2.5;
    double transfer_penalty_minutes = 6.0;
    double station_stop_minutes = 1.5;
    double rail_access_floor = 0.05;
    double mode_choice_sensitivity = 0.08;
    double feedback_smoothing = 0.35;
    double accessibility_decay_minutes = 45.0;
};

struct ZoneTransportState {
    world::ChunkCoord chunk{};
    std::array<double, TripPurposeCount> demand{};
    double road_passenger_trips = 0.0;
    double rail_passenger_trips = 0.0;
    double road_freight = 0.0;
    double rail_freight = 0.0;
    double unmet_demand = 0.0;
    double average_travel_time = 0.0;
    double jobs_accessibility = 0.0;
    double resident_accessibility = 0.0;
    double commercial_accessibility = 0.0;
};

struct RailServiceRidership {
    rail::RailServiceId service_id = 0;
    double boardings = 0.0;
    double alightings = 0.0;
    double passengers = 0.0;
    double capacity_utilization = 0.0;
    double unmet_demand = 0.0;
    double fare_revenue = 0.0;
    double operating_cost = 0.0;
    double maintenance_cost = 0.0;
    double effective_travel_time = 0.0;
};

struct StationRidership {
    rail::RailStationId station_id = 0;
    double boardings = 0.0;
    double alightings = 0.0;
    double passengers = 0.0;
    double capacity_utilization = 0.0;
    double unmet_demand = 0.0;
};

struct MultimodalMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::array<double, TripPurposeCount> trips_by_purpose{};
    std::array<double, ActiveTravelModeCount> trips_by_mode{};
    double average_travel_time = 0.0;
    double road_congestion = 0.0;
    double rail_ridership = 0.0;
    double unmet_demand = 0.0;
    double average_accessibility = 0.0;
    double fare_revenue = 0.0;
    double operating_cost = 0.0;
    double maintenance_cost = 0.0;
    double mode_choice_change = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct MultimodalPersistentState {
    MultimodalConfig config{};
    std::vector<ZoneTransportState> zones;
    std::vector<RailServiceRidership> services;
    std::vector<StationRidership> stations;
    MultimodalMetrics metrics{};
    double smoothed_rail_share = 0.0;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class MultimodalTransportSystem {
public:
    explicit MultimodalTransportSystem(std::size_t chunk_count, MultimodalConfig config = {});
    bool set_config(const MultimodalConfig& config) noexcept;
    MultimodalMetrics tick(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, const rail::RailNetwork& rail,
        const freight::LogisticsSystem* logistics = nullptr,
        std::span<const double> maximum_rail_shares = {});
    void apply_land_value_feedback(land_use::LandValueSystem& land_value) const;

    [[nodiscard]] const MultimodalConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const ZoneTransportState> zones() const noexcept { return zones_; }
    [[nodiscard]] std::span<const RailServiceRidership> services() const noexcept { return services_; }
    [[nodiscard]] std::span<const StationRidership> stations() const noexcept { return stations_; }
    [[nodiscard]] const MultimodalMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] MultimodalPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const MultimodalPersistentState& state, std::string* error = nullptr);

private:
    void recompute_hash() noexcept;
    MultimodalConfig config_{};
    std::vector<ZoneTransportState> zones_;
    std::vector<RailServiceRidership> services_;
    std::vector<StationRidership> stations_;
    MultimodalMetrics metrics_{};
    double smoothed_rail_share_ = 0.0;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::transport
