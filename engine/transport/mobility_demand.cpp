#include "engine/transport/mobility_demand.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace metroplex::transport {
namespace {

double finite_clamp(double value, double minimum, double maximum, double fallback) noexcept {
    if (!std::isfinite(value)) return fallback;
    return std::clamp(value, minimum, maximum);
}

double chunk_distance(world::ChunkCoord origin, world::ChunkCoord destination) noexcept {
    const auto dx = std::abs(static_cast<std::int64_t>(origin.x) - static_cast<std::int64_t>(destination.x));
    const auto dy = std::abs(static_cast<std::int64_t>(origin.y) - static_cast<std::int64_t>(destination.y));
    return static_cast<double>(dx + dy);
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

double weighted_percentile(std::vector<std::pair<double, double>> samples, double percentile) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end(), [](const auto& left, const auto& right) {
        return left.first < right.first;
    });
    const auto total = std::accumulate(samples.begin(), samples.end(), 0.0, [](double sum, const auto& sample) {
        return sum + sample.second;
    });
    if (total <= 0.0) return 0.0;
    const auto target = total * percentile;
    double accumulated = 0.0;
    for (const auto& sample : samples) {
        accumulated += sample.second;
        if (accumulated >= target) return sample.first;
    }
    return samples.back().first;
}

} // namespace

AggregateMobilityDemand::AggregateMobilityDemand(MobilityConfig config, std::uint32_t region_columns)
    : config_(config), region_columns_(region_columns) {
    config_.candidate_radius = std::min<std::uint32_t>(64, config_.candidate_radius);
    config_.top_k_destinations = std::max<std::uint32_t>(1, config_.top_k_destinations);
    config_.major_center_count = std::min<std::uint32_t>(1024, config_.major_center_count);
    config_.refresh_period = std::max<std::uint32_t>(1, config_.refresh_period);
    config_.flow_interval_ticks = std::max<std::uint32_t>(1, config_.flow_interval_ticks);
    config_.local_assignment_ratio = finite_clamp(config_.local_assignment_ratio, 0.0, 1.0, 0.70);
    config_.distance_decay = finite_clamp(config_.distance_decay, 0.01, 8.0, 1.0);
    config_.minimum_flow = finite_clamp(config_.minimum_flow, 0.0, 1.0e6, 1.0e-9);
}

bool AggregateMobilityDemand::shock_active(const MobilityShock& shock, std::uint64_t tick) const noexcept {
    return shock.kind != MobilityShockKind::None && tick >= shock.first_tick && tick <= shock.last_tick;
}

double AggregateMobilityDemand::shock_multiplier(
    const MobilityShock& shock,
    std::uint64_t tick,
    ChunkIndex chunk_index) const noexcept {
    if (!shock_active(shock, tick) || shock.chunk_index != chunk_index) return 1.0;
    return finite_clamp(shock.multiplier, 0.0, 4.0, 1.0);
}

world::ChunkCoord AggregateMobilityDemand::region_coordinate(const world::ChunkWorld& world, ChunkIndex index) const noexcept {
    if(!region_columns_)return world.chunks()[index].coord();
    return {static_cast<std::int32_t>(index%region_columns_),static_cast<std::int32_t>(index/region_columns_)};
}

std::vector<ChunkIndex> AggregateMobilityDemand::build_candidates(
    const world::ChunkWorld& world,
    ChunkIndex origin,
    const std::vector<ChunkIndex>& major_centers) const {
    const auto origin_coord = region_coordinate(world,origin);
    std::vector<ChunkIndex> candidates;
    const auto radius = static_cast<std::int64_t>(config_.candidate_radius);
    candidates.reserve(static_cast<std::size_t>((radius * 2 + 1) * (radius * 2 + 1)) + major_centers.size());
    const auto add_candidate = [&](ChunkIndex candidate) {
        if (candidate == origin || std::find(candidates.begin(), candidates.end(), candidate) != candidates.end()) return;
        candidates.push_back(candidate);
    };

    for (std::int64_t dx = -radius; dx <= radius; ++dx) {
        for (std::int64_t dy = -radius; dy <= radius; ++dy) {
            if (std::abs(dx) + std::abs(dy) > radius) continue;
            const auto x = static_cast<std::int64_t>(origin_coord.x) + dx;
            const auto y = static_cast<std::int64_t>(origin_coord.y) + dy;
            if(region_columns_) {
                if(x<0||x>=region_columns_||y<0)continue;
                const auto index=y*region_columns_+x;
                if(static_cast<std::uint64_t>(index)<world.chunks().size())add_candidate(static_cast<ChunkIndex>(index));
                continue;
            }
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                y < std::numeric_limits<std::int32_t>::min() || y > std::numeric_limits<std::int32_t>::max()) continue;
            const auto* chunk = world.find({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
            if (chunk == nullptr) continue;
            const auto index = static_cast<ChunkIndex>(chunk - world.chunks().data());
            add_candidate(index);
        }
    }
    if (config_.include_major_centers) {
        for (const auto center : major_centers) add_candidate(center);
    }
    std::sort(candidates.begin(), candidates.end());
    return candidates;
}

void AggregateMobilityDemand::generate_passenger(
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    std::uint64_t tick,
    const MobilityShock& shock) {
    const auto chunk_count = world.chunks().size();
    const auto interval_ticks = static_cast<double>(config_.flow_interval_ticks);
    std::vector<double> workers(chunk_count, 0.0);
    std::vector<double> remaining_jobs(chunk_count, 0.0);
    std::vector<ChunkIndex> major_centers(chunk_count);
    std::iota(major_centers.begin(), major_centers.end(), 0U);

    for (std::size_t index = 0; index < chunk_count; ++index) {
        const auto population_multiplier = shock.kind == MobilityShockKind::Population ? shock_multiplier(shock, tick, static_cast<ChunkIndex>(index)) : 1.0;
        const auto employment_multiplier = shock.kind == MobilityShockKind::Employment ? shock_multiplier(shock, tick, static_cast<ChunkIndex>(index)) : 1.0;
        const auto resident_employment = std::accumulate(
            economy.chunk_at(index).household_cohorts.begin(),
            economy.chunk_at(index).household_cohorts.end(), 0.0,
            [](double total, const auto& cohort) { return total + cohort.employed; });
        workers[index] = resident_employment * interval_ticks * population_multiplier;
        for (const auto& sector : economy.chunk_at(index).sectors) remaining_jobs[index] += sector.employment * interval_ticks * employment_multiplier;
        metrics_.employed_population += workers[index];
        metrics_.job_capacity += remaining_jobs[index];
    }
    std::sort(major_centers.begin(), major_centers.end(), [&remaining_jobs](ChunkIndex left, ChunkIndex right) {
        if (remaining_jobs[left] != remaining_jobs[right]) return remaining_jobs[left] > remaining_jobs[right];
        return left < right;
    });
    if (major_centers.size() > config_.major_center_count) major_centers.resize(config_.major_center_count);

    std::vector<std::pair<double, double>> distance_samples;
    distance_samples.reserve(chunk_count + config_.top_k_destinations);
    double cross_distance = 0.0;
    double maximum_distance = 0.0;
    double unmatched = 0.0;
    std::vector<double> residual_workers(chunk_count, 0.0);

    for (std::size_t origin_index = 0; origin_index < chunk_count; ++origin_index) {
        const auto local_workers = std::min(workers[origin_index], remaining_jobs[origin_index]) * config_.local_assignment_ratio;
        residual_workers[origin_index] = workers[origin_index] - local_workers;
        remaining_jobs[origin_index] -= local_workers;
        metrics_.local_worker_volume += local_workers;
        metrics_.commuter_volume += local_workers;
        if (local_workers > 0.0) distance_samples.emplace_back(0.0, local_workers);
    }

    for (std::size_t origin_index = 0; origin_index < chunk_count; ++origin_index) {
        const auto origin = static_cast<ChunkIndex>(origin_index);
        const auto candidate_start = std::chrono::steady_clock::now();
        const auto candidates = build_candidates(world, origin, major_centers);
        metrics_.candidate_generation_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - candidate_start).count();
        metrics_.candidate_pairs_evaluated += candidates.size();
        struct ScoredCandidate {
            ChunkIndex destination = 0;
            double weight = 0.0;
            double distance = 0.0;
        };
        std::vector<ScoredCandidate> scored;
        scored.reserve(candidates.size());
        const auto scoring_start = std::chrono::steady_clock::now();
        for (const auto destination : candidates) {
            const auto distance = chunk_distance(region_coordinate(world,origin),region_coordinate(world,destination));
            const auto denominator = std::pow(1.0 + distance, config_.distance_decay);
            const auto weight = denominator > 0.0 ? remaining_jobs[destination] / denominator : 0.0;
            if (weight > 0.0 && std::isfinite(weight)) scored.push_back({destination, weight, distance});
        }
        std::sort(scored.begin(), scored.end(), [](const ScoredCandidate& left, const ScoredCandidate& right) {
            if (left.weight != right.weight) return left.weight > right.weight;
            return left.destination < right.destination;
        });
        if (scored.size() > config_.top_k_destinations) scored.resize(config_.top_k_destinations);
        metrics_.candidate_scoring_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - scoring_start).count();

        std::vector<double> assigned(scored.size(), 0.0);
        const auto normalization_start = std::chrono::steady_clock::now();
        double remaining_workers = residual_workers[origin_index];
        double total_weight = 0.0;
        for (const auto& candidate : scored) total_weight += candidate.weight;
        if (total_weight > 0.0 && remaining_workers > 0.0) {
            for (std::size_t candidate_index = 0; candidate_index < scored.size(); ++candidate_index) {
                const auto& candidate = scored[candidate_index];
                const auto proposed = remaining_workers * candidate.weight / total_weight;
                const auto amount = std::min(remaining_jobs[candidate.destination], proposed);
                if (amount >= config_.minimum_flow) {
                    assigned[candidate_index] += amount;
                    remaining_workers -= amount;
                    remaining_jobs[candidate.destination] -= amount;
                }
            }
        }
        for (std::size_t candidate_index = 0; candidate_index < scored.size() && remaining_workers > config_.minimum_flow; ++candidate_index) {
            const auto& candidate = scored[candidate_index];
            const auto amount = std::min(remaining_jobs[candidate.destination], remaining_workers);
            if (amount < config_.minimum_flow) continue;
            assigned[candidate_index] += amount;
            remaining_workers -= amount;
            remaining_jobs[candidate.destination] -= amount;
        }
        residual_workers[origin_index] = remaining_workers;
        metrics_.normalization_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - normalization_start).count();
        unmatched += remaining_workers;
        const auto merging_start = std::chrono::steady_clock::now();
        for (std::size_t candidate_index = 0; candidate_index < scored.size(); ++candidate_index) {
            const auto amount = assigned[candidate_index];
            if (amount <= 0.0) continue;
            const auto& candidate = scored[candidate_index];
            passenger_.commuting.push_back({origin, candidate.destination, amount, candidate.distance});
            metrics_.cross_chunk_commuters += amount;
            metrics_.commuter_volume += amount;
            cross_distance += amount * candidate.distance;
            maximum_distance = std::max(maximum_distance, candidate.distance);
            distance_samples.emplace_back(candidate.distance, amount);
        }
        metrics_.merging_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - merging_start).count();
    }

    metrics_.unmatched_workers = unmatched;
    metrics_.unfilled_jobs = std::accumulate(remaining_jobs.begin(), remaining_jobs.end(), 0.0);
    metrics_.passenger_od_pairs = passenger_.commuting.size();
    metrics_.passenger_conservation_residual = std::abs(metrics_.employed_population - (metrics_.commuter_volume + metrics_.unmatched_workers));
    metrics_.destination_capacity_residual = std::abs(metrics_.job_capacity - (metrics_.commuter_volume + metrics_.unfilled_jobs));
    metrics_.mean_commute_distance = metrics_.commuter_volume > 0.0 ? (cross_distance / metrics_.commuter_volume) : 0.0;
    metrics_.p90_commute_distance = weighted_percentile(std::move(distance_samples), 0.90);
    metrics_.maximum_commute_distance = maximum_distance;
}

void AggregateMobilityDemand::generate_freight(
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    std::uint64_t tick,
    const MobilityShock& shock) {
    struct FreightNode {
        ChunkIndex chunk = 0;
        double quantity = 0.0;
    };
    const auto interval_ticks = static_cast<double>(config_.flow_interval_ticks);
    for (std::size_t sector_index = 0; sector_index < economy::SectorCount; ++sector_index) {
        std::vector<FreightNode> exporters;
        std::vector<FreightNode> importers;
        for (std::size_t chunk_index = 0; chunk_index < world.chunks().size(); ++chunk_index) {
            const auto export_multiplier = shock.kind == MobilityShockKind::Trade ? shock_multiplier(shock, tick, static_cast<ChunkIndex>(chunk_index)) : 1.0;
            const auto& sector = economy.chunk_at(chunk_index).sectors[sector_index];
            const auto exports = sector.exports * interval_ticks * export_multiplier;
            const auto imports = sector.imports * interval_ticks * export_multiplier;
            if (exports > config_.minimum_flow) exporters.push_back({static_cast<ChunkIndex>(chunk_index), exports});
            if (imports > config_.minimum_flow) importers.push_back({static_cast<ChunkIndex>(chunk_index), imports});
            metrics_.economic_trade_volume += exports;
        }

        std::size_t exporter_index = 0;
        std::size_t importer_index = 0;
        while (exporter_index < exporters.size() && importer_index < importers.size()) {
            auto& exporter = exporters[exporter_index];
            auto& importer = importers[importer_index];
            const auto amount = std::min(exporter.quantity, importer.quantity);
            ++metrics_.freight_matching_pairs_evaluated;
            if (amount > 0.0) {
                const auto distance = chunk_distance(world.chunks()[exporter.chunk].coord(), world.chunks()[importer.chunk].coord());
                if (amount >= config_.minimum_flow) {
                    freight_.trade.push_back({exporter.chunk, importer.chunk, static_cast<economy::Sector>(sector_index), amount, distance});
                    metrics_.freight_volume += amount;
                    metrics_.mean_freight_distance += amount * distance;
                    metrics_.largest_freight_flow = std::max(metrics_.largest_freight_flow, amount);
                } else {
                    metrics_.dropped_freight_quantity += amount;
                }
            }
            exporter.quantity -= amount;
            importer.quantity -= amount;
            if (exporter.quantity <= config_.minimum_flow) ++exporter_index;
            if (importer.quantity <= config_.minimum_flow) ++importer_index;
        }
        for (; exporter_index < exporters.size(); ++exporter_index) metrics_.freight_unmatched += exporters[exporter_index].quantity;
        for (; importer_index < importers.size(); ++importer_index) metrics_.freight_unmatched += importers[importer_index].quantity;
    }
    metrics_.freight_od_pairs = freight_.trade.size();
    if (metrics_.freight_volume > 0.0) metrics_.mean_freight_distance /= metrics_.freight_volume;
    metrics_.freight_conservation_residual = std::abs(metrics_.economic_trade_volume - metrics_.freight_volume);
}

void AggregateMobilityDemand::recompute_metrics(const world::ChunkWorld& world) {
    metrics_.population = world.total_population();
    metrics_.passenger_memory_bytes = passenger_.commuting.capacity() * sizeof(PassengerODFlow);
    metrics_.freight_memory_bytes = freight_.trade.capacity() * sizeof(FreightODFlow);
    metrics_.candidate_index_memory_bytes = config_.include_major_centers ? static_cast<std::size_t>(config_.major_center_count) * sizeof(ChunkIndex) : 0;

    std::uint64_t hash = 1469598103934665603ULL;
    hash = mix(hash, config_.candidate_radius);
    hash = mix(hash, config_.top_k_destinations);
    hash = mix(hash, config_.major_center_count);
    hash = mix(hash, config_.flow_interval_ticks);
    hash = mix(hash, double_bits(config_.local_assignment_ratio));
    for (const auto& flow : passenger_.commuting) {
        hash = mix(hash, flow.origin);
        hash = mix(hash, flow.destination);
        hash = mix(hash, double_bits(flow.quantity));
        hash = mix(hash, double_bits(flow.distance));
    }
    for (const auto& flow : freight_.trade) {
        hash = mix(hash, flow.origin);
        hash = mix(hash, flow.destination);
        hash = mix(hash, static_cast<std::uint8_t>(flow.sector));
        hash = mix(hash, double_bits(flow.quantity));
        hash = mix(hash, double_bits(flow.distance));
    }
    metrics_.state_hash = hash;
}

bool AggregateMobilityDemand::generate(
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    std::uint64_t tick,
    const MobilityShock& shock) {
    if (world.chunks().size() != economy.chunk_count()) throw std::invalid_argument("mobility and economy worlds must have the same chunk count");
    if (generated_ && tick % config_.refresh_period != 0) {
        metrics_.tick = tick;
        metrics_.refreshed = false;
        return false;
    }

    const auto start = std::chrono::steady_clock::now();
    const auto generation_count = metrics_.generation_count + 1;
    passenger_.commuting.clear();
    freight_.trade.clear();
    metrics_ = {};
    metrics_.tick = tick;
    metrics_.generation_count = generation_count;
    metrics_.refreshed = true;
    generate_passenger(world, economy, tick, shock);
    generate_freight(world, economy, tick, shock);
    recompute_metrics(world);
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    metrics_.generation_ms_per_tick = metrics_.generation_ms / static_cast<double>(config_.refresh_period);
    generated_ = true;
    return true;
}

bool AggregateMobilityDemand::validate_invariants() const noexcept {
    constexpr double conservation_epsilon = 1.0e-5;
    if (!std::isfinite(metrics_.passenger_conservation_residual) || !std::isfinite(metrics_.destination_capacity_residual) ||
        metrics_.passenger_conservation_residual > conservation_epsilon || metrics_.destination_capacity_residual > conservation_epsilon) return false;
    for (const auto& flow : passenger_.commuting) {
        if (!std::isfinite(flow.quantity) || !std::isfinite(flow.distance) || flow.quantity <= 0.0 || flow.distance < 0.0 || flow.origin == flow.destination) return false;
    }
    for (const auto& flow : freight_.trade) {
        if (!std::isfinite(flow.quantity) || !std::isfinite(flow.distance) || flow.quantity <= 0.0 || flow.distance < 0.0) return false;
    }
    return true;
}

} // namespace metroplex::transport
