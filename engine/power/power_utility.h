#pragma once
#include "engine/utilities/demand_distribution.h"

#include "engine/economy/aggregate_economy.h"
#include "engine/game/game_session.h"
#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace metroplex::power {

// Append types: these values are persisted in city saves.
enum class PowerGeneratorType : std::uint8_t { Generic, Baseload, Variable, Nuclear };
enum class PowerServiceCategory : std::uint8_t { Unpowered, PartiallyServed, Powered };

struct PowerNode {
    std::uint64_t id = 0;
    double x = 0.0;
    double z = 0.0;
};

struct PowerLine {
    std::uint64_t id = 0;
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    double capacity = 0.0;
    bool bidirectional = true;
    bool enabled = true;
};

struct PowerGenerator {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    PowerGeneratorType type = PowerGeneratorType::Generic;
    double capacity = 0.0;
    bool enabled = true;
    std::uint64_t age_ticks = 0;
    double condition = 1.0;
    bool failed = false;
    double minimum_output_fraction = 0.35;
};

struct GeneratorAgeingConfig {
    std::uint64_t service_life_ticks = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 12ULL * 30ULL;
    double minimum_output_fraction = 0.35;
    double failure_condition = 0.15;
};

struct PowerDemand {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    std::uint64_t population = 0;
    double residential = 0.0;
    double services = 0.0;
    double manufacturing = 0.0;
    double demand = 0.0;
};

struct PowerDemandService {
    std::uint64_t id = 0;
    std::uint64_t population = 0;
    double residential = 0.0;
    double services = 0.0;
    double manufacturing = 0.0;
    double demand = 0.0;
    double delivered = 0.0;
    double unserved = 0.0;
    double service_ratio = 1.0;
    std::uint64_t island_id = 0;
    PowerServiceCategory category = PowerServiceCategory::Powered;
};

struct PowerIslandMetrics {
    std::uint64_t id = 0;
    std::uint64_t node_count = 0;
    double available_generation = 0.0;
    double demand = 0.0;
    double dispatched_generation = 0.0;
    double delivered = 0.0;
    double unserved = 0.0;
};

struct PowerServiceMetrics {
    struct GeneratorDispatch { std::uint64_t id = 0; double capacity = 0.0; double dispatched = 0.0; };
    std::vector<GeneratorDispatch> generator_dispatch;
    double total_demand = 0.0;
    double available_generation = 0.0;
    double dispatched_generation = 0.0;
    double delivered = 0.0;
    double unserved = 0.0;
    double unused_generation = 0.0;
    double max_line_utilization = 0.0;
    double solve_ms = 0.0;
    std::size_t memory_bytes = 0;
    double generation_residual = 0.0;
    double demand_residual = 0.0;
    std::uint64_t served_population = 0;
    std::uint64_t unserved_population = 0;
    std::vector<PowerDemandService> demand_services;
    std::vector<PowerIslandMetrics> islands;
    std::uint64_t state_hash = 0;
};

struct PowerNetworkPersistentState {
    std::vector<PowerNode> nodes;
    std::vector<PowerLine> lines;
    std::vector<PowerGenerator> generators;
    std::vector<PowerDemand> demands;
    std::uint64_t network_generation = 1;
};

class PowerNetwork {
public:
    bool add_node(PowerNode node);
    bool add_line(PowerLine line);
    bool add_generator(PowerGenerator generator);
    bool add_demand(PowerDemand demand);
    bool remove_node(std::uint64_t node_id);
    bool remove_line(std::uint64_t line_id);
    bool remove_generator(std::uint64_t generator_id);
    void clear_demands() noexcept { demands_.clear(); demand_ids_.clear(); ++network_generation_; }

    [[nodiscard]] std::span<const PowerNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const PowerLine> lines() const noexcept { return lines_; }
    [[nodiscard]] std::span<const PowerGenerator> generators() const noexcept { return generators_; }
    [[nodiscard]] std::span<const PowerDemand> demands() const noexcept { return demands_; }
    [[nodiscard]] const PowerServiceMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] PowerServiceMetrics solve();
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
    [[nodiscard]] std::uint64_t network_generation() const noexcept { return network_generation_; }
    [[nodiscard]] PowerNetworkPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const PowerNetworkPersistentState& state, std::string* error = nullptr);
    void set_persistent_generation(std::uint64_t generation) noexcept { network_generation_ = std::max<std::uint64_t>(1U, generation); }

    bool set_generator_capacity(std::uint64_t generator_id, double capacity);
    bool set_generator_enabled(std::uint64_t generator_id, bool enabled);
    bool advance_generator_age(std::uint64_t elapsed_ticks, GeneratorAgeingConfig config = {});
    bool repair_generator(std::uint64_t generator_id);
    bool fail_generator(std::uint64_t generator_id);
    bool set_line_enabled(std::uint64_t line_id, bool enabled);

private:
    std::vector<PowerNode> nodes_;
    std::vector<PowerLine> lines_;
    std::vector<PowerGenerator> generators_;
    std::vector<PowerDemand> demands_;
    std::unordered_set<std::uint64_t> node_ids_;
    std::unordered_set<std::uint64_t> line_ids_;
    std::unordered_set<std::uint64_t> generator_ids_;
    std::unordered_set<std::uint64_t> demand_ids_;
    PowerServiceMetrics metrics_{};
    std::uint64_t network_generation_ = 1;
};

[[nodiscard]] std::uint64_t chunk_power_node_id(world::ChunkCoord coord) noexcept;

struct PowerDemandConfig {
    double residential_per_person = 1.0;
    double services_per_employment = 0.25;
    double office_per_employment = 0.22;
    double manufacturing_per_employment = 0.30;
    std::uint32_t solve_period_ticks = 8;
};

struct PowerDemandMetrics {
    double demand_derivation_ms = 0.0;
    double power_solve_ms = 0.0;
    double full_solve_ms = 0.0;
    std::uint64_t solve_count = 0;
    std::uint64_t last_solve_tick = 0;
    std::uint64_t service_state_age = 0;
    std::uint64_t max_service_state_age = 0;
    std::uint64_t demand_generation = 0;
    std::uint64_t power_solve_generation = 0;
    std::uint64_t state_hash = 0;
};

struct ChunkPowerService {
    world::ChunkCoord chunk{};
    std::uint64_t population = 0;
    double residential_demand = 0.0;
    double services_demand = 0.0;
    double manufacturing_demand = 0.0;
    double demand = 0.0;
    double delivered = 0.0;
    double unserved = 0.0;
    double service_ratio = 1.0;
    std::uint64_t island_id = 0;
    PowerServiceCategory category = PowerServiceCategory::Powered;
};

struct PopulationPowerPersistentState {
    PowerDemandConfig config{};
    std::vector<ChunkPowerService> services;
    PowerDemandMetrics metrics{};
    std::uint64_t last_demand_hash = 0;
    std::uint64_t last_power_network_generation = 0;
};

class PopulationPowerLoop {
public:
    void set_distribution(utilities::DemandDistribution distribution, bool invalidate = true) {
        if (distribution_ != distribution) { distribution_ = std::move(distribution); distribution_dirty_ = invalidate; }
        else if (!invalidate) distribution_dirty_=false;
    }
    PopulationPowerLoop(world::ChunkWorld& world, PowerNetwork& power,
        const economy::AggregateEconomy* economy = nullptr, PowerDemandConfig config = {});

    // Derived from placed facilities after loading; deliberately outside the save
    // schema. IDs use the high bit and must not equal a chunk's demand ID. Loads
    // have population/residential/manufacturing zero and services == demand > 0.
    // Unknown nodes receive no service. Equal inputs preserve the cached solve.
    bool set_facility_demands(std::span<const PowerDemand> demands);
    [[nodiscard]] std::span<const PowerDemand> facility_demands() const noexcept { return facility_demands_; }
    [[nodiscard]] bool update(std::uint64_t tick, bool force = false);
    void set_solve_period_ticks(std::uint32_t ticks) noexcept {
        config_.solve_period_ticks = std::max(1U, ticks);
    }
    [[nodiscard]] std::span<const ChunkPowerService> services() const noexcept { return services_; }
    [[nodiscard]] const PowerDemandMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] const PowerDemandConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] PopulationPowerPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const PopulationPowerPersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] std::uint64_t demand_hash() const noexcept;
    void solve(std::uint64_t tick, std::uint64_t demand_hash);

    world::ChunkWorld& world_;
    PowerNetwork& power_;
    const economy::AggregateEconomy* economy_ = nullptr;
    PowerDemandConfig config_{};
    std::vector<ChunkPowerService> services_;
    PowerDemandMetrics metrics_{};
    std::uint64_t last_demand_hash_ = 0;
    std::uint64_t last_power_network_generation_ = 0;
    utilities::DemandDistribution distribution_;
    bool distribution_dirty_ = false;
    std::vector<PowerDemand> facility_demands_;
    bool facility_demands_dirty_ = false;
};

} // namespace metroplex::power
