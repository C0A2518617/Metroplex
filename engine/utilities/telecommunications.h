#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace metroplex::utilities {

enum class TelecomFacilityKind : std::uint8_t { RadioMast, TelecomTower, ServerFarm };

struct TelecomFacilitySpec {
    double radius_metres = 0.0;
    double capacity = 0.0; // Bandwidth units; a server farm adds backbone bandwidth.
    double construction_cost = 0.0;
    double upkeep = 0.0;
    double width_metres = 0.0;
    double depth_metres = 0.0;
    double antenna_height_metres = 0.0;
};

[[nodiscard]] constexpr TelecomFacilitySpec telecom_facility_spec(TelecomFacilityKind kind) noexcept {
    switch (kind) {
    case TelecomFacilityKind::RadioMast: return {1200, 2000, 1800, 18, 25, 25, 28};
    case TelecomFacilityKind::TelecomTower: return {2800, 12000, 9000, 75, 60, 60, 64};
    case TelecomFacilityKind::ServerFarm: return {0, 10000, 18000, 180, 160, 110, 0};
    }
    return {};
}

struct TelecomFacility {
    std::uint64_t id = 0;
    TelecomFacilityKind kind = TelecomFacilityKind::RadioMast;
    double x = 0.0;
    double z = 0.0;
    bool active = true; // Caller combines road access, electricity and operational state.
};

struct TelecomDemandPoint {
    std::uint32_t chunk = 0;
    double x = 0.0;
    double z = 0.0;
    double residents = 0.0;
    double commercial_jobs = 0.0;
    double industrial_jobs = 0.0;
    double office_jobs = 0.0;
};

struct TelecomChunkService {
    std::uint32_t chunk = 0;
    double demand = 0.0;
    double supplied = 0.0;
    double signal_strength = 0.0;
    double service_ratio = 0.0; // Signal quality multiplied by bandwidth availability.
    double congestion = 0.0; // Unserved fraction of demand, excluding signal attenuation.
    double household_wellbeing_bonus = 0.0;
    double company_productivity_multiplier = 1.0;
};

struct TelecomFacilityDiagnostic {
    std::uint64_t id = 0;
    double capacity = 0.0;
    double requested = 0.0;
    double supplied = 0.0;
    double utilization = 0.0;
};

struct TelecomNetworkState {
    std::vector<TelecomChunkService> chunks; // Same order as input demand points.
    std::vector<TelecomFacilityDiagnostic> facilities; // Same order as input facilities.
    double total_demand = 0.0;
    double total_supplied = 0.0;
    double total_capacity = 0.0; // Usable radio bandwidth, including server-farm improvement.
    double average_service = 1.0;
    double coverage = 1.0; // Demand share within a transmitter's signal area.
    double congestion = 0.0;
    double server_capacity_boost = 0.0; // 0..1; server farms can double radio bandwidth.
    bool stable = true; // Invalid input is ignored and reported here.
};

using TelecomTerrainHeight = std::function<double(double, double)>;

// Deterministic, stateless recomputation. Distance, shared bandwidth and optional
// terrain obstruction determine service. No subscription fees or mail simulation.
// Without a terrain callback only distance attenuation is evaluated. The callback
// uses world metres, like facility and demand positions; three ray samples make
// a terrain ridge attenuate the signal without requiring a terrain dependency.
[[nodiscard]] TelecomNetworkState evaluate_telecommunications(
    std::span<const TelecomFacility> facilities,
    std::span<const TelecomDemandPoint> demand_points,
    const TelecomTerrainHeight& terrain_height = {});

} // namespace metroplex::utilities
