#pragma once

#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <span>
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
};

struct SewageTreatment {
    std::uint64_t id = 0;
    std::uint64_t node = 0;
    double capacity = 0.0;
};

struct SewageMetrics {
    double generated = 0.0;
    double collected = 0.0;
    double treated = 0.0;
    double unhandled = 0.0;
    double solve_ms = 0.0;
    std::size_t memory_bytes = 0;
    double conservation_residual = 0.0;
};

class WaterNetwork {
public:
    bool add_node(UtilityNode node);
    bool add_pipe(UtilityPipe pipe);
    bool add_source(WaterSource source);
    bool add_demand(WaterDemand demand);
    void clear_demands() noexcept { demands_.clear(); }

    [[nodiscard]] std::span<const UtilityNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const UtilityPipe> pipes() const noexcept { return pipes_; }
    [[nodiscard]] std::span<const WaterSource> sources() const noexcept { return sources_; }
    [[nodiscard]] std::span<const WaterDemand> demands() const noexcept { return demands_; }
    [[nodiscard]] const WaterServiceMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] WaterServiceMetrics solve();
    [[nodiscard]] std::size_t memory_bytes() const noexcept;

private:
    std::vector<UtilityNode> nodes_;
    std::vector<UtilityPipe> pipes_;
    std::vector<WaterSource> sources_;
    std::vector<WaterDemand> demands_;
    WaterServiceMetrics metrics_{};
};

class SewageNetwork {
public:
    bool add_node(UtilityNode node);
    bool add_pipe(UtilityPipe pipe);
    bool add_treatment(SewageTreatment treatment);
    bool add_generation(std::uint64_t id, std::uint64_t node, double generated);
    void clear_generation() noexcept { generation_.clear(); }

    [[nodiscard]] const SewageMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] SewageMetrics solve();
    [[nodiscard]] std::size_t memory_bytes() const noexcept;

private:
    struct Generation { std::uint64_t id; std::uint64_t node; double generated; };
    std::vector<UtilityNode> nodes_;
    std::vector<UtilityPipe> pipes_;
    std::vector<SewageTreatment> treatments_;
    std::vector<Generation> generation_;
    SewageMetrics metrics_{};
};

[[nodiscard]] std::vector<WaterDemand> derive_population_water_demand(
    const world::ChunkWorld& world, double demand_per_person = 1.0);

} // namespace metroplex::water
