#include "engine/transport/goods_flow.h"

// Keep this translation unit coupled to transport-demand ABI changes.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numeric>

namespace metroplex::transport {
namespace {

double clamp01(double value, double fallback = 0.0) noexcept {
    return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback;
}

double nonnegative(double value) noexcept { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::uint32_t manhattan(const world::Chunk& left, const world::Chunk& right) noexcept {
    const auto dx = std::llabs(static_cast<long long>(left.coord().x) - right.coord().x);
    const auto dy = std::llabs(static_cast<long long>(left.coord().y) - right.coord().y);
    return static_cast<std::uint32_t>(std::min<long long>(std::numeric_limits<std::uint32_t>::max(), dx + dy));
}

double average_edge_cost(const RoadNetwork& network, bool congested) noexcept {
    double total = 0.0;
    std::size_t count = 0;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled) continue;
        const auto cost = congested ? edge.congested_cost : edge.free_flow_cost;
        if (!std::isfinite(cost) || cost <= 0.0) continue;
        total += cost;
        ++count;
    }
    return count > 0 ? total / static_cast<double>(count) : 1.0;
}

double route_cost_proxy(
    const world::Chunk& origin,
    const world::Chunk& destination,
    double base_cost,
    double sensitivity) noexcept {
    const auto distance = static_cast<double>(manhattan(origin, destination));
    return std::pow(1.0 + distance, std::clamp(std::isfinite(sensitivity) ? sensitivity : 1.0, 0.1, 8.0)) *
        std::max(0.01, base_cost);
}

} // namespace

AggregateGoodsFlow::AggregateGoodsFlow(std::size_t chunk_count, GoodsFlowConfig config)
    : config_(config), chunks_(chunk_count) {
    config_.update_period = std::max(1U, config_.update_period);
    config_.candidate_radius = std::max(1U, config_.candidate_radius);
    config_.top_k_suppliers = std::max(1U, config_.top_k_suppliers);
    config_.region_radius = std::max(1U, config_.region_radius);
    config_.production_per_industrial_job = std::max(0.0, std::isfinite(config_.production_per_industrial_job) ? config_.production_per_industrial_job : 1.0);
    config_.household_demand_per_person = std::max(0.0, std::isfinite(config_.household_demand_per_person) ? config_.household_demand_per_person : 0.18);
    config_.commercial_demand_per_job = std::max(0.0, std::isfinite(config_.commercial_demand_per_job) ? config_.commercial_demand_per_job : 0.35);
    config_.commercial_demand_per_space = std::max(0.0, std::isfinite(config_.commercial_demand_per_space) ? config_.commercial_demand_per_space : 0.015);
    config_.external_import_penalty = std::max(0.0, std::isfinite(config_.external_import_penalty) ? config_.external_import_penalty : 1.25);
    config_.external_export_penalty = std::max(0.0, std::isfinite(config_.external_export_penalty) ? config_.external_export_penalty : 1.10);
    config_.accessibility_smoothing = clamp01(config_.accessibility_smoothing, 0.25);
    config_.shortage_smoothing = clamp01(config_.shortage_smoothing, 0.25);
    config_.production_smoothing = clamp01(config_.production_smoothing, 0.25);
    config_.shipment_minimum = std::max(1.0e-12, std::isfinite(config_.shipment_minimum) ? config_.shipment_minimum : 1.0e-9);
    config_.external_demand_scale = std::max(0.0, std::isfinite(config_.external_demand_scale) ? config_.external_demand_scale : 1.0);
    config_.freight_distance_sensitivity = std::clamp(std::isfinite(config_.freight_distance_sensitivity) ? config_.freight_distance_sensitivity : 1.0, 0.1, 8.0);
    for (auto& state : chunks_) {
        state.industrial_logistics_accessibility = 1.0;
        state.commercial_goods_accessibility = 1.0;
        state.external_gateway_accessibility = 1.0;
    }
}

bool AggregateGoodsFlow::add_gateway(GoodsGateway gateway) {
    if (gateway.id == 0 || gateway.chunk_index >= chunks_.size() ||
        std::any_of(gateways_.begin(), gateways_.end(), [&](const auto& existing) { return existing.id == gateway.id; })) return false;
    gateway.import_capacity = nonnegative(gateway.import_capacity);
    gateway.export_capacity = nonnegative(gateway.export_capacity);
    gateway.external_import_demand = nonnegative(gateway.external_import_demand);
    gateway.external_export_demand = nonnegative(gateway.external_export_demand);
    gateway.import_cost = std::max(0.0, std::isfinite(gateway.import_cost) ? gateway.import_cost : 1.0);
    gateway.export_cost = std::max(0.0, std::isfinite(gateway.export_cost) ? gateway.export_cost : 1.0);
    gateways_.push_back(gateway);
    std::sort(gateways_.begin(), gateways_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    return true;
}

bool AggregateGoodsFlow::set_gateway_enabled(std::uint64_t id, bool enabled) noexcept {
    for (auto& gateway : gateways_) if (gateway.id == id) { gateway.enabled = enabled; return true; }
    return false;
}

GoodsFlowMetrics AggregateGoodsFlow::tick(
    std::uint64_t tick_value,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    land_use::GeneralizedLandUseSystem& land_use,
    AggregateTransportDemand& transport,
    RoadNetwork& network,
    const ChunkAccessMapping& mapping) {
    const auto previous_metrics = metrics_;
    metrics_ = {};
    metrics_.tick = tick_value;
    if (!config_.enabled || tick_value % config_.update_period != 0U || chunks_.size() != world.chunks().size() ||
        economy.chunk_count() != chunks_.size() || land_use.chunks().size() != chunks_.size() ||
        mapping.access_nodes.size() != chunks_.size()) {
        metrics_ = previous_metrics;
        metrics_.tick = tick_value;
        metrics_.updated = false;
        return metrics_;
    }
    const auto production_start = std::chrono::steady_clock::now();
    std::vector<double> available(chunks_.size(), 0.0);
    std::vector<double> residual_demand(chunks_.size(), 0.0);
    std::vector<double> local_supply(chunks_.size(), 0.0);
    std::vector<double> internal_received(chunks_.size(), 0.0);
    std::vector<double> internal_shipped(chunks_.size(), 0.0);
    std::vector<double> flow_cost(chunks_.size(), 0.0);
    std::vector<double> gateway_access(chunks_.size(), 0.0);
    std::vector<double> gateway_imported(gateways_.size(), 0.0);
    std::vector<double> gateway_exported(gateways_.size(), 0.0);
    const auto previous_transport_cost = transport.metrics().average_commute_cost;
    const auto congested_base_cost = previous_transport_cost > 0.0 ? previous_transport_cost : average_edge_cost(network, true);
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& state = chunks_[index];
        const auto& property = land_use.chunks()[index].industrial;
        const auto& commercial = land_use.chunks()[index].commercial;
        const auto& manufacturing = economy.chunk_at(index).sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)];
        const auto infrastructure = clamp01(economy.chunk_at(index).infrastructure_condition, 1.0);
        state.goods_production_potential = nonnegative(property.realized_employment) *
            std::max(0.0, manufacturing.effective_productivity) * config_.production_per_industrial_job * (0.80 + 0.20 * infrastructure);
        state.goods_production = state.goods_production_potential * (0.55 + 0.45 * clamp01(state.industrial_logistics_accessibility, 1.0));
        state.household_goods_demand = static_cast<double>(world.chunks()[index].aggregate().population) * config_.household_demand_per_person;
        state.commercial_goods_demand = nonnegative(commercial.realized_employment) * config_.commercial_demand_per_job +
            nonnegative(commercial.occupied_space) * config_.commercial_demand_per_space;
        state.goods_demand = state.household_goods_demand + state.commercial_goods_demand;
        state.goods_supplied = state.goods_unmet_demand = state.goods_surplus = 0.0;
        state.imported_goods = state.exported_goods = 0.0;
        state.freight_generated = state.freight_received = 0.0;
        state.freight_transport_cost = 0.0;
        available[index] = state.goods_production;
        residual_demand[index] = state.goods_demand;
        metrics_.total_potential_production += state.goods_production_potential;
        metrics_.total_production += state.goods_production;
        metrics_.total_demand += state.goods_demand;
    }
    metrics_.production_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - production_start).count();

    const auto allocation_start = std::chrono::steady_clock::now();
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto amount = std::min(available[index], residual_demand[index]);
        local_supply[index] = amount;
        available[index] -= amount;
        residual_demand[index] -= amount;
        chunks_[index].goods_supplied += amount;
    }
    std::vector<std::size_t> destinations(chunks_.size());
    std::iota(destinations.begin(), destinations.end(), 0U);
    std::sort(destinations.begin(), destinations.end(), [&](std::size_t left, std::size_t right) {
        if (residual_demand[left] != residual_demand[right]) return residual_demand[left] > residual_demand[right];
        return left < right;
    });
    last_freight_od_.clear();
    for (const auto destination : destinations) {
        if (residual_demand[destination] <= config_.shipment_minimum) continue;
        std::vector<std::size_t> candidates;
        for (std::size_t supplier = 0; supplier < chunks_.size(); ++supplier) {
            if (supplier == destination || available[supplier] <= config_.shipment_minimum) continue;
            if (manhattan(world.chunks()[supplier], world.chunks()[destination]) <= config_.candidate_radius) candidates.push_back(supplier);
        }
        std::vector<std::size_t> top_suppliers(chunks_.size());
        std::iota(top_suppliers.begin(), top_suppliers.end(), 0U);
        std::sort(top_suppliers.begin(), top_suppliers.end(), [&](std::size_t left, std::size_t right) {
            if (available[left] != available[right]) return available[left] > available[right];
            return left < right;
        });
        for (const auto supplier : top_suppliers) {
            if (available[supplier] <= config_.shipment_minimum || supplier == destination) continue;
            if (std::find(candidates.begin(), candidates.end(), supplier) == candidates.end()) candidates.push_back(supplier);
            if (candidates.size() >= config_.candidate_radius + config_.top_k_suppliers) break;
        }
        std::sort(candidates.begin(), candidates.end(), [&](std::size_t left, std::size_t right) {
            const auto left_cost = route_cost_proxy(world.chunks()[left], world.chunks()[destination], congested_base_cost, config_.freight_distance_sensitivity);
            const auto right_cost = route_cost_proxy(world.chunks()[right], world.chunks()[destination], congested_base_cost, config_.freight_distance_sensitivity);
            if (left_cost != right_cost) return left_cost < right_cost;
            return left < right;
        });
        for (const auto supplier : candidates) {
            if (residual_demand[destination] <= config_.shipment_minimum) break;
            const auto amount = std::min(available[supplier], residual_demand[destination]);
            if (amount <= config_.shipment_minimum) continue;
            const auto cost = route_cost_proxy(world.chunks()[supplier], world.chunks()[destination], congested_base_cost, config_.freight_distance_sensitivity);
            last_freight_od_.push_back({static_cast<ChunkIndex>(supplier), static_cast<ChunkIndex>(destination), economy::Sector::Manufacturing, amount, cost});
            available[supplier] -= amount;
            residual_demand[destination] -= amount;
            internal_shipped[supplier] += amount;
            internal_received[destination] += amount;
            flow_cost[destination] += amount * cost;
            chunks_[supplier].freight_generated += amount;
            chunks_[destination].freight_received += amount;
            const auto regional = manhattan(world.chunks()[supplier], world.chunks()[destination]) <= config_.region_radius;
            if (regional) metrics_.intra_region_freight += amount;
            else metrics_.inter_region_freight += amount;
            metrics_.internal_freight += amount;
        }
    }
    const auto gateway_connected = [&](const GoodsGateway& gateway) {
        return gateway.enabled && gateway.chunk_index < chunks_.size() && gateway.chunk_index < mapping.access_nodes.size() &&
            mapping.access_nodes[gateway.chunk_index] < network.nodes().size();
    };
    for (const auto& gateway : gateways_) {
        if (gateway_connected(gateway)) {
            ++metrics_.connected_gateways;
            for (std::size_t index = 0; index < chunks_.size(); ++index) {
                const auto cost = route_cost_proxy(world.chunks()[gateway.chunk_index], world.chunks()[index], congested_base_cost,
                    config_.freight_distance_sensitivity) + gateway.import_cost + config_.external_import_penalty;
                gateway_access[index] = std::max(gateway_access[index], 1.0 / (1.0 + cost));
            }
        }
    }
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        auto& gateway = gateways_[gateway_index];
        const bool connected = gateway_connected(gateway);
        double import_remaining = connected ? gateway.import_capacity : 0.0;
        double external_demand_remaining = gateway.external_import_demand > 0.0 ? gateway.external_import_demand : import_remaining;
        for (std::size_t destination = 0; destination < chunks_.size() && import_remaining > config_.shipment_minimum; ++destination) {
            if (residual_demand[destination] <= config_.shipment_minimum) continue;
            const auto amount = std::min({residual_demand[destination], import_remaining, external_demand_remaining});
            if (amount <= config_.shipment_minimum) continue;
            const auto cost = route_cost_proxy(world.chunks()[gateway.chunk_index], world.chunks()[destination], congested_base_cost, config_.freight_distance_sensitivity) + gateway.import_cost + config_.external_import_penalty;
            if (gateway.chunk_index != destination) last_freight_od_.push_back({static_cast<ChunkIndex>(gateway.chunk_index), static_cast<ChunkIndex>(destination), economy::Sector::Manufacturing, amount, cost});
            residual_demand[destination] -= amount;
            import_remaining -= amount;
            external_demand_remaining -= amount;
            gateway_imported[gateway_index] += amount;
            chunks_[destination].imported_goods += amount;
            chunks_[destination].freight_received += amount;
            flow_cost[destination] += amount * cost;
            metrics_.imports += amount;
        }
    }
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        auto& gateway = gateways_[gateway_index];
        const bool connected = gateway_connected(gateway);
        double export_remaining = connected ? gateway.export_capacity : 0.0;
        double external_demand_remaining = gateway.external_export_demand * config_.external_demand_scale;
        for (std::size_t origin = 0; origin < chunks_.size() && export_remaining > config_.shipment_minimum; ++origin) {
            if (available[origin] <= config_.shipment_minimum) continue;
            const auto amount = std::min({available[origin], export_remaining, external_demand_remaining});
            if (amount <= config_.shipment_minimum) continue;
            const auto cost = route_cost_proxy(world.chunks()[origin], world.chunks()[gateway.chunk_index], congested_base_cost, config_.freight_distance_sensitivity) + gateway.export_cost + config_.external_export_penalty;
            if (origin != gateway.chunk_index) last_freight_od_.push_back({static_cast<ChunkIndex>(origin), static_cast<ChunkIndex>(gateway.chunk_index), economy::Sector::Manufacturing, amount, cost});
            available[origin] -= amount;
            export_remaining -= amount;
            external_demand_remaining -= amount;
            gateway_exported[gateway_index] += amount;
            chunks_[origin].exported_goods += amount;
            chunks_[origin].freight_generated += amount;
            flow_cost[origin] += amount * cost;
            metrics_.exports += amount;
        }
    }
    metrics_.allocation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - allocation_start).count();
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& state = chunks_[index];
        state.goods_supplied = local_supply[index] + internal_received[index] + state.imported_goods;
        state.goods_unmet_demand = std::max(0.0, state.goods_demand - state.goods_supplied);
        state.goods_surplus = std::max(0.0, available[index]);
        state.local_supply_share = state.goods_demand > 0.0 ? local_supply[index] / state.goods_demand : 1.0;
        state.intra_region_supply_share = (internal_received[index] + local_supply[index]) > 0.0 ?
            (internal_received[index] + local_supply[index]) / std::max(1.0e-9, state.goods_supplied) : 0.0;
        state.commercial_goods_accessibility += config_.accessibility_smoothing *
            (clamp01(state.goods_demand > 0.0 ? state.goods_supplied / state.goods_demand : 1.0) - state.commercial_goods_accessibility);
        const auto market_access = state.goods_production > 0.0 ?
            clamp01((local_supply[index] + internal_shipped[index] + state.exported_goods) / state.goods_production) : 0.5;
        const auto cost_access = flow_cost[index] > 0.0 ? 1.0 / (1.0 + flow_cost[index] / std::max(1.0, state.freight_generated + state.freight_received)) : 1.0;
        const auto raw_industrial = clamp01(0.45 * market_access + 0.35 * gateway_access[index] + 0.20 * cost_access);
        state.industrial_logistics_accessibility += config_.accessibility_smoothing * (raw_industrial - state.industrial_logistics_accessibility);
        state.external_gateway_accessibility += config_.accessibility_smoothing * (gateway_access[index] - state.external_gateway_accessibility);
        state.freight_transport_cost = state.freight_generated + state.freight_received > 0.0 ?
            flow_cost[index] / (state.freight_generated + state.freight_received) : 0.0;
        metrics_.total_supplied += state.goods_supplied;
        metrics_.total_unmet_demand += state.goods_unmet_demand;
        metrics_.total_surplus += state.goods_surplus;
        metrics_.local_supply_share += state.goods_demand > 0.0 ? local_supply[index] : 0.0;
        metrics_.demand_accounting_residual += std::abs(state.goods_demand - state.goods_supplied - state.goods_unmet_demand);
        metrics_.supply_capacity_residual += std::max(0.0, local_supply[index] + internal_shipped[index] + state.exported_goods + state.goods_surplus - state.goods_production);
    }
    const auto total_internal_shipped = std::accumulate(internal_shipped.begin(), internal_shipped.end(), 0.0);
    const auto total_internal_received = std::accumulate(internal_received.begin(), internal_received.end(), 0.0);
    metrics_.internal_flow_conservation_residual = std::abs(total_internal_shipped - total_internal_received);
    metrics_.local_supply_share = metrics_.total_demand > 0.0 ? metrics_.local_supply_share / metrics_.total_demand : 1.0;
    metrics_.average_freight_cost = metrics_.internal_freight + metrics_.imports + metrics_.exports > 0.0 ?
        std::accumulate(chunks_.begin(), chunks_.end(), 0.0, [](double sum, const auto& state) { return sum + state.freight_transport_cost * (state.freight_generated + state.freight_received); }) /
        (metrics_.internal_freight + metrics_.imports + metrics_.exports) : 0.0;
    metrics_.freight_od_pairs = last_freight_od_.size();
    metrics_.gateway_count = gateways_.size();
    metrics_.import_capacity_residual = 0.0;
    metrics_.export_capacity_residual = 0.0;
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        metrics_.import_capacity_residual += std::max(0.0, gateway_imported[gateway_index] - gateways_[gateway_index].import_capacity);
        metrics_.export_capacity_residual += std::max(0.0, gateway_exported[gateway_index] - gateways_[gateway_index].export_capacity);
    }
    const auto assignment_start = std::chrono::steady_clock::now();
    const auto transport_metrics = transport.tick(tick_value, world, economy, network, mapping, last_freight_od_);
    metrics_.assignment_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - assignment_start).count();
    // The shared assignment reports combined passenger/freight path searches;
    // expose the freight OD count as the bounded freight-search lower bound.
    metrics_.freight_route_searches = last_freight_od_.size();
    metrics_.freight_road_equivalent_flow = transport_metrics.total_freight_road_equivalent_volume;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || !std::isfinite(edge.capacity) || edge.capacity <= 0.0) continue;
        metrics_.max_freight_vc_contribution = std::max(metrics_.max_freight_vc_contribution,
            std::max(0.0, edge.freight_road_equivalent_flow) / edge.capacity);
    }
    std::vector<land_use::LandUseLogisticsInput> logistics_inputs(chunks_.size());
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        logistics_inputs[index] = {chunks_[index].industrial_logistics_accessibility, chunks_[index].commercial_goods_accessibility,
            std::clamp(1.0 + chunks_[index].freight_transport_cost / 20.0, 0.25, 4.0), 0.0, 0.0};
    }
    land_use.set_logistics_inputs(logistics_inputs);
    metrics_.stable = transport_metrics.stable &&
        metrics_.internal_flow_conservation_residual < 1.0e-5 && metrics_.demand_accounting_residual < 1.0e-5 &&
        metrics_.supply_capacity_residual < 1.0e-5 && metrics_.import_capacity_residual < 1.0e-5 && metrics_.export_capacity_residual < 1.0e-5;
    metrics_.updated = true;
    last_update_tick_ = tick_value;
    has_update_tick_ = true;
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& state : chunks_) for (const auto value : {state.goods_production_potential, state.goods_production, state.goods_demand,
        state.household_goods_demand, state.commercial_goods_demand, state.goods_supplied, state.goods_unmet_demand, state.goods_surplus,
        state.imported_goods, state.exported_goods, state.local_supply_share, state.intra_region_supply_share,
        state.industrial_logistics_accessibility, state.commercial_goods_accessibility, state.external_gateway_accessibility,
        state.freight_transport_cost, state.freight_generated, state.freight_received}) hash = mix(hash, double_bits(value));
    for (const auto& flow : last_freight_od_) { hash = mix(hash, flow.origin); hash = mix(hash, flow.destination); hash = mix(hash, double_bits(flow.quantity)); hash = mix(hash, double_bits(flow.distance)); }
    for (const auto& gateway : gateways_) { hash = mix(hash, gateway.id); hash = mix(hash, gateway.chunk_index); hash = mix(hash, double_bits(gateway.import_capacity)); hash = mix(hash, double_bits(gateway.export_capacity)); hash = mix(hash, gateway.enabled ? 1U : 0U); }
    metrics_.state_hash = hash;
    return metrics_;
}

bool AggregateGoodsFlow::validate_invariants() const noexcept {
    if (!std::isfinite(metrics_.demand_accounting_residual) || metrics_.demand_accounting_residual > 1.0e-5 ||
        !std::isfinite(metrics_.supply_capacity_residual) || metrics_.supply_capacity_residual > 1.0e-5 ||
        !std::isfinite(metrics_.internal_flow_conservation_residual) || metrics_.internal_flow_conservation_residual > 1.0e-5) return false;
    for (const auto& state : chunks_) {
        for (const auto value : {state.goods_production_potential, state.goods_production, state.goods_demand, state.household_goods_demand,
            state.commercial_goods_demand, state.goods_supplied, state.goods_unmet_demand, state.goods_surplus, state.imported_goods,
            state.exported_goods, state.local_supply_share, state.intra_region_supply_share, state.industrial_logistics_accessibility,
            state.commercial_goods_accessibility, state.external_gateway_accessibility, state.freight_transport_cost,
            state.freight_generated, state.freight_received}) if (!std::isfinite(value) || value < 0.0) return false;
        if (state.local_supply_share > 1.0 || state.intra_region_supply_share > 1.0 || state.industrial_logistics_accessibility > 1.0 ||
            state.commercial_goods_accessibility > 1.0 || state.external_gateway_accessibility > 1.0 || state.goods_supplied > state.goods_demand + 1.0e-5) return false;
    }
    for (const auto& gateway : gateways_) {
        if (gateway.id == 0 || gateway.chunk_index >= chunks_.size() || gateway.import_capacity < 0.0 || gateway.export_capacity < 0.0 ||
            !std::isfinite(gateway.import_capacity) || !std::isfinite(gateway.export_capacity)) return false;
    }
    for (const auto& flow : last_freight_od_) if (flow.origin >= chunks_.size() || flow.destination >= chunks_.size() ||
        !std::isfinite(flow.quantity) || flow.quantity <= 0.0 || !std::isfinite(flow.distance) || flow.distance < 0.0) return false;
    return true;
}

GoodsFlowPersistentState AggregateGoodsFlow::capture_persistent_state() const {
    auto persistent_metrics = metrics_;
    persistent_metrics.production_ms = persistent_metrics.allocation_ms = persistent_metrics.assignment_ms = 0.0;
    return {config_, chunks_, gateways_, last_freight_od_, persistent_metrics, last_update_tick_, has_update_tick_};
}

bool AggregateGoodsFlow::restore_persistent_state(const GoodsFlowPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if (state.chunks.size() != chunks_.size()) return fail("goods chunk count mismatch");
    config_ = state.config;
    chunks_ = state.chunks;
    gateways_ = state.gateways;
    last_freight_od_ = state.last_freight_od;
    metrics_ = state.metrics;
    last_update_tick_ = state.last_update_tick;
    has_update_tick_ = state.has_update_tick;
    return validate_invariants() ? true : fail("goods state invariant failure");
}

} // namespace metroplex::transport
