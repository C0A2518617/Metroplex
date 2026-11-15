#pragma once
#include "engine/utilities/demand_distribution.h"

#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace metroplex::water {

enum class WaterSourceType : std::uint8_t { RiverIntake, Groundwater, Reservoir };
enum class WaterDemandCategory : std::uint8_t { Residential, Commercial, Industrial };
enum class UtilityNodeType : std::uint8_t { Junction, Source, Treatment, Storage, Outfall };

struct UtilityNode {
    std::uint64_t id = 0;
    double x = 0.0;
    double z = 0.0;
    UtilityNodeType type = UtilityNodeType::Junction;
};

struct UtilityPipe {
    std::uint64_t id = 0;
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    double capacity = 0.0;
    bool bidirectional = true;
    bool enabled = true;
};

struct WaterSource {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    WaterSourceType type = WaterSourceType::Reservoir;
    double capacity = 0.0;
    double quality = 1.0;
    bool active = true;
};

struct WaterTreatment {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double capacity = 0.0;
    bool active = true;
};

struct WaterDemand {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    std::uint64_t population = 0;
    double demand = 0.0;
    std::array<double, 3> category_demand{};
};

struct WaterDemandService {
    std::uint64_t id = 0;
    std::uint64_t population = 0;
    double demand = 0.0;
    double delivered = 0.0;
    std::array<double, 3> demand_by_category{};
    std::array<double, 3> delivered_by_category{};
    double quality = 1.0;
};

struct WaterSourceDelivery {
    std::uint64_t source_id = 0;
    double delivered = 0.0;
};

struct WaterServiceMetrics {
    double total_demand = 0.0;
    double available_supply = 0.0;
    double delivered = 0.0;
    double unmet_demand = 0.0;
    std::uint64_t served_population = 0;
    std::uint64_t unserved_population = 0;
    double max_pipe_utilization = 0.0;
    double solve_ms = 0.0;
    std::size_t memory_bytes = 0;
    double conservation_residual = 0.0;
    double treatment_cost_multiplier = 1.0;
    double raw_source_capacity = 0.0;
    double treatment_capacity = 0.0;
    double water_reserve_margin = 0.0;
    double service_reliability = 1.0;
    std::uint64_t disconnected_demands = 0;
    std::uint64_t overloaded_pipes = 0;
    std::uint64_t connected_components = 0;
    std::uint64_t topology_rebuild_count = 0;
    std::uint64_t state_hash = 0;
    std::array<double, 3> demand_by_category{};
    std::array<double, 3> delivered_by_category{};
    std::vector<WaterDemandService> demand_services;
    std::vector<WaterSourceDelivery> source_deliveries;
};

struct SewageTreatment {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double capacity = 0.0;
    double collection_capacity = -1.0;
    double treatment_capacity = -1.0;
    bool active = true;
};

struct SewageGenerationService {
    std::uint64_t id = 0;
    double generated = 0.0;
    double collected = 0.0;
    double treated = 0.0;
};

struct SewageGeneration {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double generated = 0.0;
    std::array<double, 3> category_generation{};
};

struct WaterNetworkPersistentState {
    std::vector<UtilityNode> nodes;
    std::vector<UtilityPipe> pipes;
    std::vector<WaterSource> sources;
    std::vector<WaterTreatment> treatments;
    std::vector<WaterDemand> demands;
    std::uint64_t network_generation = 1;
    std::uint64_t topology_rebuild_count = 0;
};

struct SewageNetworkPersistentState {
    std::vector<UtilityNode> nodes;
    std::vector<UtilityPipe> pipes;
    std::vector<SewageTreatment> treatments;
    std::vector<SewageGeneration> generation;
    std::uint64_t network_generation = 1;
    std::uint64_t topology_rebuild_count = 0;
};

struct SewageDischarge { std::uint64_t node=0; double treated=0; };

struct SewageMetrics {
    double generated = 0.0;
    double collected = 0.0;
    double treated = 0.0;
    double unhandled = 0.0;
    double solve_ms = 0.0;
    std::size_t memory_bytes = 0;
    double conservation_residual = 0.0;
    double uncollected = 0.0;
    double untreated = 0.0;
    double service_reliability = 1.0;
    std::uint64_t disconnected_generators = 0;
    std::uint64_t overloaded_pipes = 0;
    std::uint64_t connected_components = 0;
    std::uint64_t topology_rebuild_count = 0;
    std::uint64_t state_hash = 0;
    std::array<double, 3> generated_by_category{};
    std::array<double, 3> treated_by_category{};
    std::vector<SewageGenerationService> generation_services;
    std::vector<SewageDischarge> discharges;
};

class WaterNetwork {
public:
    bool add_node(UtilityNode node);
    bool set_node_type(std::uint64_t id, UtilityNodeType type);
    bool add_pipe(UtilityPipe pipe);
    bool add_source(WaterSource source);
    bool add_treatment(WaterTreatment treatment);
    bool add_demand(WaterDemand demand);
    bool remove_node(std::uint64_t node_id);
    bool remove_pipe(std::uint64_t pipe_id);
    bool remove_source(std::uint64_t source_id);
    bool remove_treatment(std::uint64_t treatment_id);
    void clear_demands() noexcept { demands_.clear(); demand_ids_.clear(); ++network_generation_; }

    [[nodiscard]] std::span<const UtilityNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const UtilityPipe> pipes() const noexcept { return pipes_; }
    [[nodiscard]] std::span<const WaterSource> sources() const noexcept { return sources_; }
    [[nodiscard]] std::span<const WaterTreatment> treatments() const noexcept { return treatments_; }
    [[nodiscard]] std::span<const WaterDemand> demands() const noexcept { return demands_; }
    [[nodiscard]] const WaterServiceMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] WaterServiceMetrics solve();
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
    [[nodiscard]] std::uint64_t network_generation() const noexcept { return network_generation_; }
    [[nodiscard]] WaterNetworkPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const WaterNetworkPersistentState& state, std::string* error = nullptr);
    void set_persistent_generation(std::uint64_t generation) noexcept { network_generation_ = std::max<std::uint64_t>(1U, generation); }
    bool set_source_capacity(std::uint64_t source_id, double capacity);
    bool set_source_active(std::uint64_t source_id, bool active);
    bool set_source_quality(std::uint64_t source_id, double quality);
    bool set_treatment_capacity(std::uint64_t treatment_id, double capacity);
    bool set_treatment_active(std::uint64_t treatment_id, bool active);

private:
    std::vector<UtilityNode> nodes_;
    std::vector<UtilityPipe> pipes_;
    std::vector<WaterSource> sources_;
    std::vector<WaterTreatment> treatments_;
    std::vector<WaterDemand> demands_;
    std::unordered_set<std::uint64_t> node_ids_;
    std::unordered_set<std::uint64_t> pipe_ids_;
    std::unordered_set<std::uint64_t> source_ids_;
    std::unordered_set<std::uint64_t> treatment_ids_;
    std::unordered_set<std::uint64_t> demand_ids_;
    WaterServiceMetrics metrics_{};
    std::uint64_t network_generation_ = 1;
    std::uint64_t topology_rebuild_count_ = 0;
    std::uint64_t last_topology_generation_ = 0;
};

class SewageNetwork {
public:
    bool add_node(UtilityNode node);
    bool set_node_type(std::uint64_t id, UtilityNodeType type);
    bool add_pipe(UtilityPipe pipe);
    bool add_treatment(SewageTreatment treatment);
    bool add_generation(std::uint64_t id, std::uint64_t node, double generated);
    bool add_generation(std::uint64_t id, std::uint64_t node, double generated, std::array<double, 3> category_generation);
    bool remove_node(std::uint64_t node_id);
    bool remove_pipe(std::uint64_t pipe_id);
    bool remove_treatment(std::uint64_t treatment_id);
    bool remove_generation(std::uint64_t generation_id);
    void clear_generation() noexcept { generation_.clear(); generation_ids_.clear(); ++network_generation_; }

    [[nodiscard]] const SewageMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] SewageMetrics solve();
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
    [[nodiscard]] std::uint64_t network_generation() const noexcept { return network_generation_; }
    [[nodiscard]] std::span<const UtilityNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const UtilityPipe> pipes() const noexcept { return pipes_; }
    [[nodiscard]] std::span<const SewageTreatment> treatments() const noexcept { return treatments_; }
    [[nodiscard]] std::span<const SewageGeneration> generation() const noexcept { return generation_; }
    [[nodiscard]] SewageNetworkPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const SewageNetworkPersistentState& state, std::string* error = nullptr);
    void set_persistent_generation(std::uint64_t generation) noexcept { network_generation_ = std::max<std::uint64_t>(1U, generation); }
    bool set_treatment_capacity(std::uint64_t treatment_id, double capacity);
    bool set_treatment_active(std::uint64_t treatment_id, bool active);

private:
    std::vector<UtilityNode> nodes_;
    std::vector<UtilityPipe> pipes_;
    std::vector<SewageTreatment> treatments_;
    std::vector<SewageGeneration> generation_;
    std::unordered_set<std::uint64_t> node_ids_;
    std::unordered_set<std::uint64_t> pipe_ids_;
    std::unordered_set<std::uint64_t> treatment_ids_;
    std::unordered_set<std::uint64_t> generation_ids_;
    SewageMetrics metrics_{};
    std::uint64_t network_generation_ = 1;
    std::uint64_t topology_rebuild_count_ = 0;
    std::uint64_t last_topology_generation_ = 0;
};

[[nodiscard]] std::vector<WaterDemand> derive_population_water_demand(
    const world::ChunkWorld& world, double demand_per_person = 1.0);

[[nodiscard]] std::uint64_t chunk_utility_node_id(world::ChunkCoord coord) noexcept;

enum class WaterServiceCategory : std::uint8_t { Unserved, PartiallyServed, Served };

struct ChunkUtilityService {
    world::ChunkCoord chunk{};
    std::uint64_t population = 0;
    double water_demand = 0.0;
    std::array<double, 3> water_demand_by_category{};
    double water_delivered = 0.0;
    std::array<double, 3> water_delivered_by_category{};
    double water_service_ratio = 0.0;
    double water_service_reliability = 0.0;
    std::uint64_t water_shortage_duration = 0;
    WaterServiceCategory water_category = WaterServiceCategory::Unserved;
    double sewage_generated = 0.0;
    double drinking_water_quality = 1.0;
    std::array<double, 3> sewage_generated_by_category{};
    double sewage_collected = 0.0;
    double sewage_treated = 0.0;
    std::array<double, 3> sewage_treated_by_category{};
    double sewage_unhandled = 0.0;
    double sewage_service_ratio = 1.0;
    double sewage_service_reliability = 1.0;
    std::uint64_t sewage_shortage_duration = 0;
    double combined_reliability = 1.0;
    double health_stress = 0.0;
};

struct PopulationUtilityConfig {
    double water_per_person = 1.0;
    double sewage_return_fraction = 0.8;
    std::uint32_t solve_period_ticks = 8;
    double commercial_water_per_activity = 0.20;
    double industrial_water_per_activity = 0.35;
    double office_water_per_activity = 0.18;
    double reliability_smoothing = 0.20;
    double shortage_health_stress_rate = 0.015;
    std::uint64_t maximum_shortage_duration = 1000000;
};

struct PopulationUtilityDemandInput {
    double commercial_activity = 0.0;
    double industrial_activity = 0.0;
    double industrial_production = 0.0;
    double office_activity = 0.0;
};

// Why the population utility loop will perform its next full network solve.
// `Reused` means the last solved service state remains valid until the bounded
// cadence period expires. This is intentionally a diagnostic/policy surface:
// callers should use update_if_needed() rather than duplicating its checks.
enum class PopulationUtilityUpdateReason : std::uint8_t {
    Reused,
    Initial,
    DemandChanged,
    NetworkChanged,
    Cadence,
    Forced,
};

struct PopulationUtilityMetrics {
    double demand_derivation_ms = 0.0;
    double water_solve_ms = 0.0;
    double sewage_generation_ms = 0.0;
    double sewage_solve_ms = 0.0;
    double full_solve_ms = 0.0;
    std::uint64_t solve_count = 0;
    std::uint64_t last_solve_tick = 0;
    std::uint64_t service_state_age = 0;
    std::uint64_t max_service_state_age = 0;
    std::uint64_t demand_generation = 0;
    std::uint64_t water_solve_generation = 0;
    std::uint64_t sewage_solve_generation = 0;
    std::uint64_t state_hash = 0;
};

struct PopulationUtilityPersistentState {
    PopulationUtilityConfig config{};
    std::vector<ChunkUtilityService> services;
    std::vector<PopulationUtilityDemandInput> demand_inputs;
    PopulationUtilityMetrics metrics{};
    std::uint64_t last_demand_hash = 0;
    std::uint64_t last_water_network_generation = 0;
    std::uint64_t last_sewage_network_generation = 0;
    double average_reliability = 1.0;
};

class PopulationUtilityLoop {
public:
    void set_distribution(utilities::DemandDistribution distribution, bool invalidate = true) {
        if (distribution_ != distribution) { distribution_ = std::move(distribution); distribution_dirty_ = invalidate; }
        else if (!invalidate) distribution_dirty_=false;
    }
    PopulationUtilityLoop(world::ChunkWorld& world, WaterNetwork& water, SewageNetwork& sewage,
        PopulationUtilityConfig config = {});

    // Compatibility entry point. Passing force=true deliberately bypasses the
    // deterministic dirty/cadence policy and performs a full solve.
    [[nodiscard]] bool update(std::uint64_t tick, bool force = false);
    // Preferred fixed-tick entry point. Solves immediately after population,
    // demand input, or utility-network changes; otherwise reuses service state
    // for at most config().solve_period_ticks ticks.
    [[nodiscard]] bool update_if_needed(std::uint64_t tick);
    [[nodiscard]] PopulationUtilityUpdateReason update_reason(std::uint64_t tick, bool force = false) const noexcept;
    void set_solve_period_ticks(std::uint32_t ticks) noexcept {
        config_.solve_period_ticks = std::max(1U, ticks);
    }
    [[nodiscard]] std::span<const ChunkUtilityService> services() const noexcept { return services_; }
    [[nodiscard]] const PopulationUtilityMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] const PopulationUtilityConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] PopulationUtilityPersistentState capture_persistent_state() const;
    // Recompute derived routing on load without advancing reliability history.
    void refresh_routes_preserving_reliability(std::uint64_t tick);
    bool restore_persistent_state(const PopulationUtilityPersistentState& state, std::string* error = nullptr);
    void set_demand_inputs(std::span<const PopulationUtilityDemandInput> inputs);
    [[nodiscard]] std::span<const PopulationUtilityDemandInput> demand_inputs() const noexcept { return demand_inputs_; }
    [[nodiscard]] std::vector<double> health_stress() const;
    [[nodiscard]] double average_reliability() const noexcept { return average_reliability_; }

private:
    struct UpdateDecision {
        PopulationUtilityUpdateReason reason = PopulationUtilityUpdateReason::Reused;
        std::uint64_t demand_hash = 0;
    };

    [[nodiscard]] UpdateDecision evaluate_update(std::uint64_t tick, bool force) const noexcept;
    [[nodiscard]] std::uint64_t demand_hash() const noexcept;
    void solve(std::uint64_t tick, std::uint64_t demand_hash);

    world::ChunkWorld& world_;
    WaterNetwork& water_;
    SewageNetwork& sewage_;
    PopulationUtilityConfig config_{};
    utilities::DemandDistribution distribution_;
    bool distribution_dirty_ = false;
    std::vector<ChunkUtilityService> services_;
    std::vector<PopulationUtilityDemandInput> demand_inputs_;
    PopulationUtilityMetrics metrics_{};
    std::uint64_t last_demand_hash_ = 0;
    std::uint64_t last_water_network_generation_ = 0;
    std::uint64_t last_sewage_network_generation_ = 0;
    double average_reliability_ = 1.0;
};

} // namespace metroplex::water
