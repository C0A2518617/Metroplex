#include "engine/utilities/telecommunications.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace metroplex::utilities {
namespace {
bool position_valid(double x, double z) noexcept {
    return std::isfinite(x) && std::isfinite(z) && std::abs(x) <= 1.0e9 && std::abs(z) <= 1.0e9;
}

double demand_units(const TelecomDemandPoint& point, bool& stable) noexcept {
    const auto count = [&](double value) {
        if (!std::isfinite(value) || value < 0.0 || value > 1.0e9) {
            stable = false;
            return 0.0;
        }
        return value;
    };
    return count(point.residents) * 0.12 + count(point.commercial_jobs) * 0.35 +
        count(point.industrial_jobs) * 0.18 + count(point.office_jobs) * 0.50;
}

double signal_at(const TelecomFacility& facility, const TelecomDemandPoint& point,
    const TelecomTerrainHeight& terrain_height, bool& stable) {
    const auto spec = telecom_facility_spec(facility.kind);
    if (!facility.active || spec.radius_metres <= 0.0) return 0.0;
    const double distance = std::hypot(point.x - facility.x, point.z - facility.z);
    if (distance >= spec.radius_metres) return 0.0;
    // Strong reception in the inner quarter, then a gradual decline toward the edge.
    const double edge = std::clamp((distance / spec.radius_metres - 0.25) / 0.75, 0.0, 1.0);
    double signal = 1.0 - 0.85 * edge;
    if (terrain_height && distance > 1.0) {
        const double transmitter_ground = terrain_height(facility.x, facility.z);
        const double receiver_ground = terrain_height(point.x, point.z);
        if (!std::isfinite(transmitter_ground) || !std::isfinite(receiver_ground)) {
            stable = false;
            return signal;
        }
        const double transmitter = transmitter_ground + spec.antenna_height_metres;
        const double receiver = receiver_ground + 4.0;
        for (int sample = 1; sample <= 3; ++sample) {
            const double t = static_cast<double>(sample) * 0.25;
            const double terrain = terrain_height(facility.x + (point.x - facility.x) * t,
                facility.z + (point.z - facility.z) * t);
            if (!std::isfinite(terrain)) { stable = false; continue; }
            if (terrain > transmitter + (receiver - transmitter) * t) signal *= 0.55;
        }
    }
    return signal;
}
} // namespace

TelecomNetworkState evaluate_telecommunications(std::span<const TelecomFacility> facilities,
    std::span<const TelecomDemandPoint> demand_points, const TelecomTerrainHeight& terrain_height) {
    TelecomNetworkState result;
    result.facilities.resize(facilities.size());
    result.chunks.resize(demand_points.size());
    std::vector<bool> valid(facilities.size(), false);
    std::unordered_set<std::uint64_t> ids;
    double radio_capacity = 0.0;
    double server_capacity = 0.0;
    for (std::size_t i = 0; i < facilities.size(); ++i) {
        const auto& facility = facilities[i];
        auto& diagnostic = result.facilities[i];
        diagnostic.id = facility.id;
        const auto spec = telecom_facility_spec(facility.kind);
        if (!position_valid(facility.x, facility.z) || spec.capacity <= 0.0 ||
            !ids.insert(facility.id).second) { result.stable = false; continue; }
        valid[i] = true;
        if (!facility.active) continue;
        diagnostic.capacity = spec.capacity;
        if (facility.kind == TelecomFacilityKind::ServerFarm) server_capacity += spec.capacity;
        else radio_capacity += spec.capacity;
    }
    if (radio_capacity > 0.0) result.server_capacity_boost = std::min(1.0, server_capacity / radio_capacity);
    result.total_capacity = radio_capacity * (1.0 + result.server_capacity_boost);
    for (std::size_t i = 0; i < facilities.size(); ++i)
        if (facilities[i].kind != TelecomFacilityKind::ServerFarm)
            result.facilities[i].capacity *= 1.0 + result.server_capacity_boost;

    std::vector<double> weights(facilities.size(), 0.0);
    std::vector<double> signal_cache(facilities.size() * demand_points.size(), 0.0);
    // Pass one distributes demand among reachable transmitters proportionally to
    // strength and bandwidth. Identical overlapping masts therefore share load.
    for (std::size_t p = 0; p < demand_points.size(); ++p) {
        const auto& point = demand_points[p];
        auto& chunk = result.chunks[p];
        chunk.chunk = point.chunk;
        if (!position_valid(point.x, point.z)) { result.stable = false; continue; }
        chunk.demand = demand_units(point, result.stable);
        result.total_demand += chunk.demand;
        double weight_sum = 0.0;
        for (std::size_t i = 0; i < facilities.size(); ++i) {
            double signal = 0.0;
            if (valid[i] && facilities[i].active) {
                const auto spec = telecom_facility_spec(facilities[i].kind);
                if (std::abs(point.x - facilities[i].x) < spec.radius_metres &&
                    std::abs(point.z - facilities[i].z) < spec.radius_metres) {
                    signal = signal_at(facilities[i], point, terrain_height, result.stable);
                }
            }
            signal_cache[p * facilities.size() + i] = signal;
            chunk.signal_strength = std::max(chunk.signal_strength, signal);
            weights[i] = signal * result.facilities[i].capacity;
            weight_sum += weights[i];
        }
        if (weight_sum <= 0.0) continue;
        for (std::size_t i = 0; i < facilities.size(); ++i)
            result.facilities[i].requested += chunk.demand * (weights[i] / weight_sum);
    }
    for (auto& facility : result.facilities) {
        facility.supplied = std::min(facility.capacity, facility.requested);
        facility.utilization = facility.capacity > 0.0 ? facility.supplied / facility.capacity : 0.0;
    }

    double quality_sum = 0.0;
    double covered_demand = 0.0;
    for (std::size_t p = 0; p < demand_points.size(); ++p) {
        const auto& point = demand_points[p];
        auto& chunk = result.chunks[p];
        if (!position_valid(point.x, point.z)) continue;
        if (chunk.signal_strength > 0.0) covered_demand += chunk.demand;
        double weight_sum = 0.0;
        double supplied_quality = 0.0;
        for (std::size_t i = 0; i < facilities.size(); ++i) {
            const double signal = signal_cache[p * facilities.size() + i];
            weights[i] = signal * result.facilities[i].capacity;
            weight_sum += weights[i];
        }
        if (weight_sum > 0.0) {
            for (std::size_t i = 0; i < facilities.size(); ++i) {
                const auto& facility = result.facilities[i];
                if (weights[i] <= 0.0 || facility.requested <= 0.0) continue;
                const double supplied = chunk.demand * (weights[i] / weight_sum) *
                    std::min(1.0, facility.capacity / facility.requested);
                const double signal = weights[i] / facility.capacity;
                chunk.supplied += supplied;
                supplied_quality += supplied * signal;
            }
        }
        chunk.service_ratio = chunk.demand > 0.0 ? std::clamp(supplied_quality / chunk.demand, 0.0, 1.0)
            : chunk.signal_strength;
        chunk.congestion = chunk.demand > 0.0 ? std::clamp(1.0 - chunk.supplied / chunk.demand, 0.0, 1.0) : 0.0;
        chunk.household_wellbeing_bonus = 0.06 * chunk.service_ratio;
        chunk.company_productivity_multiplier = 1.0 + (0.08 + 0.04 * result.server_capacity_boost) * chunk.service_ratio;
        result.total_supplied += chunk.supplied;
        quality_sum += chunk.service_ratio * chunk.demand;
    }
    if (result.total_demand > 0.0) {
        result.average_service = std::clamp(quality_sum / result.total_demand, 0.0, 1.0);
        result.coverage = std::clamp(covered_demand / result.total_demand, 0.0, 1.0);
        result.congestion = std::clamp(1.0 - result.total_supplied / result.total_demand, 0.0, 1.0);
    }
    return result;
}
} // namespace metroplex::utilities
