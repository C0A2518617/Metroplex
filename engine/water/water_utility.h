#pragma once

#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace metroplex::water {

enum class WaterSourceType : std::uint8_t { RiverIntake, Groundwater, Reservoir };

struct UtilityNode {
    std::uint64_t id = 0;
    double x = 0.0;
    double z = 0.0;
};

struct UtilityPipe {
    std::uint64_t id = 0;
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    double capacity = 0.0;
    bool bidirectional = true;
};

struct WaterSource {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    WaterSourceType type = WaterSourceType::Reservoir;
    double capacity = 0.0;
    double quality = 1.0;
};

struct WaterDemand {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    std::uint64_t population = 0;
    double demand = 0.0;
};

struct WaterDemandService {
    std::uint64_t id = 0;
    std::uint64_t population = 0;
    double demand = 0.0;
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
    std::vector<WaterDemandService> demand_services;
};

struct SewageTreatment {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double capacity = 0.0;
};

struct SewageGenerationService {
    std::uint64_t id = 0;
    double generated = 0.0;
    double collected = 0.0;
};

struct SewageGeneration {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double generated = 0.0;
};

struct WaterNetworkPersistentState {
    std::vector<UtilityNode> nodes;
    std::vector<UtilityPipe> pipes;
    std::vector<WaterSource> sources;
    std::vector<WaterDemand> demands;
    std::uint64_t network_generation = 1;
};

struct SewageNetworkPersistentState {
    std::vector<UtilityNode> nodes;
    std::vector<UtilityPipe> pipes;
    std::vector<SewageTreatment> treatments;
    std::vector<SewageGeneration> generation;
    std::uint64_t network_generation = 1;
};

struct SewageMetrics {
    double generated = 0.0;
    double collected = 0.0;
    double treated = 0.0;
    double unhandled = 0.0;
    double solve_ms = 0.0;
    std::size_t memory_bytes = 0;
    double conservation_residual = 0.0;
    std::vector<SewageGenerationService> generation_services;
};

class WaterNetwork {
public:
    bool add_node(UtilityNode node);
    bool add_pipe(UtilityPipe pipe);
    bool add_source(WaterSource source);
    bool add_demand(WaterDemand demand);
    void clear_demands() noexcept { demands_.clear(); demand_ids_.clear(); ++network_generation_; }

    [[nodiscard]] std::span<const UtilityNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const UtilityPipe> pipes() const noexcept { return pipes_; }
    [[nodiscard]] std::span<const WaterSource> sources() const noexcept { return sources_; }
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

private:
    std::vector<UtilityNode> nodes_;
    std::vector<UtilityPipe> pipes_;
    std::vector<WaterSource> sources_;
    std::vector<WaterDemand> demands_;
    std::unordered_set<std::uint64_t> node_ids_;
    std::unordered_set<std::uint64_t> pipe_ids_;
    std::unordered_set<std::uint64_t> source_ids_;
    std::unordered_set<std::uint64_t> demand_ids_;
    WaterServiceMetrics metrics_{};
    std::uint64_t network_generation_ = 1;
};

class SewageNetwork {
public:
    bool add_node(UtilityNode node);
    bool add_pipe(UtilityPipe pipe);
    bool add_treatment(SewageTreatment treatment);
    bool add_generation(std::uint64_t id, std::uint64_t node, double generated);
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
};

[[nodiscard]] std::vector<WaterDemand> derive_population_water_demand(
    const world::ChunkWorld& world, double demand_per_person = 1.0);

[[nodiscard]] std::uint64_t chunk_utility_node_id(world::ChunkCoord coord) noexcept;

enum class WaterServiceCategory : std::uint8_t { Unserved, PartiallyServed, Served };

struct ChunkUtilityService {
    world::ChunkCoord chunk{};
    std::uint64_t population = 0;
    double water_demand = 0.0;
    double water_delivered = 0.0;
    double water_service_ratio = 0.0;
    WaterServiceCategory water_category = WaterServiceCategory::Unserved;
    double sewage_generated = 0.0;
    double sewage_collected = 0.0;
    double sewage_treated = 0.0;
    double sewage_unhandled = 0.0;
    double sewage_service_ratio = 1.0;
};

struct PopulationUtilityConfig {
    double water_per_person = 1.0;
    double sewage_return_fraction = 0.8;
    std::uint32_t solve_period_ticks = 8;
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
    PopulationUtilityMetrics metrics{};
    std::uint64_t last_demand_hash = 0;
    std::uint64_t last_water_network_generation = 0;
    std::uint64_t last_sewage_network_generation = 0;
};

class PopulationUtilityLoop {
public:
    PopulationUtilityLoop(world::ChunkWorld& world, WaterNetwork& water, SewageNetwork& sewage,
        PopulationUtilityConfig config = {});

    [[nodiscard]] bool update(std::uint64_t tick, bool force = false);
    [[nodiscard]] std::span<const ChunkUtilityService> services() const noexcept { return services_; }
    [[nodiscard]] const PopulationUtilityMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] const PopulationUtilityConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] PopulationUtilityPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const PopulationUtilityPersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] std::uint64_t demand_hash() const noexcept;
    void solve(std::uint64_t tick, std::uint64_t demand_hash);

    world::ChunkWorld& world_;
    WaterNetwork& water_;
    SewageNetwork& sewage_;
    PopulationUtilityConfig config_{};
    std::vector<ChunkUtilityService> services_;
    PopulationUtilityMetrics metrics_{};
    std::uint64_t last_demand_hash_ = 0;
    std::uint64_t last_water_network_generation_ = 0;
    std::uint64_t last_sewage_network_generation_ = 0;
};

} // namespace metroplex::water
