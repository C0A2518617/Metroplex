#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/residential_housing.h"
#include "engine/transport/road_network.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace metroplex::civic {

enum class CivicServiceType : std::uint8_t {
    Fire = 0,
    Police = 1,
    Healthcare = 2,
    Education = 3,
};

inline constexpr std::size_t CivicServiceTypeCount = 4;

enum class CivicFacilityArchetype : std::uint8_t {
    Standard = 0,
    Major = 1,
    Small = 2,
};

constexpr double civic_archetype_multiplier(CivicFacilityArchetype archetype) noexcept {
    return archetype == CivicFacilityArchetype::Small ? 0.2 : archetype == CivicFacilityArchetype::Major ? 4.0 : 1.0;
}

using CivicFacilityId = std::uint64_t;

struct CivicFacility {
    CivicFacilityId id = 0;
    CivicServiceType service = CivicServiceType::Fire;
    world::ChunkCoord chunk{};
    double capacity = 0.0;
    bool enabled = true;
    CivicFacilityArchetype archetype = CivicFacilityArchetype::Standard;
    // The simulation service anchor remains `chunk`, while these fields own
    // the exact player-facing building pose.  Keep them at the end so legacy
    // aggregate initialization remains source-compatible.
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
};

struct CivicServiceDemandConfig {
    double fire_population = 0.010;
    double fire_developed_land = 24.0;
    double fire_built_capacity = 0.0015;
    double fire_industrial_share = 0.004;
    double police_population = 0.006;
    double police_commercial_activity = 0.025;
    double police_developed_land = 16.0;
    double healthcare_population = 0.009;
    double education_child_population = 1.0;
    double education_fallback_child_fraction = 0.18;
};

struct CivicServiceConfig {
    bool enabled = true;
    std::uint32_t update_period = 8;
    std::uint32_t max_access_labels_per_node = 8;
    std::array<double, CivicServiceTypeCount> maximum_travel_cost{8.0, 12.0, 16.0, 24.0};
    std::array<double, CivicServiceTypeCount> impedance_scale{4.0, 7.0, 9.0, 14.0};
    std::array<double, CivicServiceTypeCount> impedance_exponent{1.25, 1.0, 1.10, 0.85};
    // Funding changes effective output, while reachability/coverage remains
    // determined by facility location and the road network.
    std::array<double, CivicServiceTypeCount> funding_level{1.0, 1.0, 1.0, 1.0};
    CivicServiceDemandConfig demand{};
    std::uint64_t seed = 0xC1A1C5EEDULL;
};

struct CivicChunkServiceState {
    std::array<double, CivicServiceTypeCount> demand{};
    std::array<double, CivicServiceTypeCount> delivered{};
    std::array<double, CivicServiceTypeCount> unmet{};
    std::array<double, CivicServiceTypeCount> service_ratio{};
    // Coverage is independent of capacity: it is the combined reachable,
    // distance-weighted fraction of a chunk's demand opportunity.
    std::array<double, CivicServiceTypeCount> coverage_ratio{};
    // Effective capacity is capacity after travel impedance, before demand allocation.
    std::array<double, CivicServiceTypeCount> accessible_capacity{};
    std::array<CivicFacilityId, CivicServiceTypeCount> primary_facility{};
};

struct CivicFacilityDiagnostic {
    CivicFacilityId id = 0;
    CivicServiceType service = CivicServiceType::Fire;
    std::uint64_t reachable_chunks = 0;
    double allocated_capacity = 0.0;
    double unused_capacity = 0.0;
    double mean_travel_cost = 0.0;
    double max_served_travel_cost = 0.0;
};

struct CivicServiceSummary {
    double total_demand = 0.0;
    double total_capacity = 0.0;
    double total_accessible_capacity = 0.0;
    double total_delivered = 0.0;
    double total_unmet = 0.0;
    double mean_service_ratio = 0.0;
    double minimum_service_ratio = 1.0;
    double maximum_service_ratio = 0.0;
    double mean_coverage_ratio = 0.0;
    double allocated_capacity = 0.0;
    double unused_capacity = 0.0;
    double capacity_conservation_residual = 0.0;
    double demand_accounting_residual = 0.0;
    std::uint64_t facility_count = 0;
    std::uint64_t reachable_chunks = 0;
};

struct CivicTickMetrics {
    bool updated = false;
    bool accessibility_cache_hit = false;
    std::uint64_t chunks_processed = 0;
    std::uint64_t facilities_processed = 0;
    std::array<CivicServiceSummary, CivicServiceTypeCount> services{};
    double demand_derivation_ms = 0.0;
    double accessibility_ms = 0.0;
    double allocation_ms = 0.0;
    double statistics_ms = 0.0;
    double solve_ms = 0.0;
    std::uint64_t service_state_age = 0;
    std::uint64_t civic_facility_generation = 0;
    std::uint64_t civic_demand_generation = 0;
    std::uint64_t civic_accessibility_generation = 0;
    std::uint64_t civic_solve_generation = 0;
    std::size_t memory_bytes = 0;
    bool stable = true;
};

struct CivicPersistentState {
    CivicServiceConfig config{};
    std::vector<CivicFacility> facilities;
    std::vector<CivicChunkServiceState> chunks;
    std::vector<CivicFacilityDiagnostic> facility_diagnostics;
    std::array<CivicServiceSummary, CivicServiceTypeCount> services{};
    std::uint64_t next_facility_id = 1;
    std::uint64_t facility_generation = 0;
    std::uint64_t demand_generation = 0;
    std::uint64_t accessibility_generation = 0;
    std::uint64_t solve_generation = 0;
    std::uint64_t last_demand_fingerprint = 0;
    std::uint64_t last_network_revision = 0;
    std::uint64_t last_cost_revision = 0;
    std::uint64_t last_solve_tick = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t service_state_age = 0;
    bool dirty = true;
};

class CivicServiceSystem {
public:
    CivicServiceSystem(
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        const land_use::ResidentialHousingSystem& housing,
        const land_use::GeneralizedLandUseSystem& land_use,
        CivicServiceConfig config = {});

    [[nodiscard]] const CivicServiceConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const CivicFacility> facilities() const noexcept { return facilities_; }
    [[nodiscard]] std::span<const CivicChunkServiceState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] std::span<const CivicFacilityDiagnostic> facility_diagnostics() const noexcept { return facility_diagnostics_; }
    [[nodiscard]] const std::array<CivicServiceSummary, CivicServiceTypeCount>& services() const noexcept { return services_; }
    [[nodiscard]] const CivicTickMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t solve_generation() const noexcept { return solve_generation_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(CivicChunkServiceState); }
    [[nodiscard]] std::size_t bytes_per_facility() const noexcept { return sizeof(CivicFacility) + sizeof(CivicFacilityDiagnostic); }
    [[nodiscard]] std::size_t state_bytes() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;

    void set_road_network(const transport::RoadNetwork* network) noexcept;
    // Zero restores legacy index-based mapping for authored regional cities.
    void set_chunk_world_size(double size) noexcept;
    // Copies reachability inputs into owned, immutable storage. Call again on
    // road/terrain edits. The borrowed API above still observes mutable edges.
    void set_road_network_snapshot(const transport::RoadNetwork& network);
    // Derived epidemic pressure, one normalized value per world chunk. The
    // authoritative epidemic event is persisted by DisasterSystem and this
    // input is reconstructed before each civic update.
    bool set_epidemic_healthcare_pressure(std::span<const double> pressure);
    [[nodiscard]] const transport::RoadNetwork* road_network() const noexcept { return road_network_; }

    CivicFacilityId create_facility(CivicServiceType service, world::ChunkCoord chunk, double capacity,
        CivicFacilityArchetype archetype = CivicFacilityArchetype::Standard, bool enabled = true);
    CivicFacilityId create_facility(CivicServiceType service, world::ChunkCoord chunk, double capacity,
        CivicFacilityArchetype archetype, bool enabled, double x, double z,
        double rotation);
    bool add_facility(CivicFacility facility);
    bool remove_facility(CivicFacilityId id);
    bool set_capacity(CivicFacilityId id, double capacity);
    bool set_enabled(CivicFacilityId id, bool enabled);
    bool set_funding_level(CivicServiceType service, double funding);
    bool move_facility(CivicFacilityId id, world::ChunkCoord chunk);
    [[nodiscard]] const CivicFacility* find_facility(CivicFacilityId id) const noexcept;

    CivicTickMetrics update(std::uint64_t tick);
    // Reference mode for equivalence/performance verification; not simulation state.
    void set_accessibility_cache_enabled(bool enabled) noexcept {
        accessibility_cache_enabled_ = enabled;
        accessibility_cache_valid_ = false;
    }

    [[nodiscard]] CivicPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const CivicPersistentState& state, std::string* error = nullptr);

private:
    struct Reachability {
        std::size_t facility_index = 0;
        double travel_cost = 0.0;
        double effectiveness = 0.0;
    };

    [[nodiscard]] static double clamp01(double value) noexcept;
    [[nodiscard]] static std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept;
    [[nodiscard]] std::uint64_t demand_fingerprint() const noexcept;
    [[nodiscard]] std::uint64_t accessibility_fingerprint() const;
    [[nodiscard]] std::size_t chunk_index(world::ChunkCoord chunk) const noexcept;
    [[nodiscard]] double demand_for(std::size_t chunk_index, CivicServiceType service) const noexcept;
    [[nodiscard]] double effectiveness(CivicServiceType service, double travel_cost) const noexcept;
    [[nodiscard]] std::vector<std::vector<Reachability>> build_accessibility(
        CivicServiceType service, const std::vector<std::size_t>& service_facilities) const;
    void derive_demand();
    void solve_service(CivicServiceType service, const std::vector<std::size_t>& service_facilities,
        const std::vector<std::vector<Reachability>>& access);
    void rebuild_summary();
    void sync_dirty_facility_diagnostics();
    void mark_dirty() noexcept;

    const world::ChunkWorld& world_;
    const economy::AggregateEconomy& economy_;
    const land_use::ResidentialHousingSystem& housing_;
    const land_use::GeneralizedLandUseSystem& land_use_;
    CivicServiceConfig config_{};
    double chunk_world_size_ = 0.0;
    const transport::RoadNetwork* road_network_ = nullptr;
    std::shared_ptr<const transport::RoadNetwork> road_network_snapshot_;
    const transport::RoadNetwork* road_snapshot_source_ = nullptr;
    std::vector<CivicFacility> facilities_;
    std::vector<CivicChunkServiceState> chunks_;
    std::vector<double> epidemic_healthcare_pressure_;
    std::vector<CivicFacilityDiagnostic> facility_diagnostics_;
    std::array<CivicServiceSummary, CivicServiceTypeCount> services_{};
    CivicTickMetrics metrics_{};
    std::uint64_t next_facility_id_ = 1;
    std::uint64_t facility_generation_ = 0;
    std::uint64_t demand_generation_ = 0;
    std::uint64_t accessibility_generation_ = 0;
    std::uint64_t solve_generation_ = 0;
    std::uint64_t last_demand_fingerprint_ = 0;
    std::uint64_t last_network_revision_ = 0;
    std::uint64_t last_cost_revision_ = 0;
    std::uint64_t last_solve_tick_ = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t service_state_age_ = 0;
    bool dirty_ = true;
    std::array<std::vector<std::vector<Reachability>>, CivicServiceTypeCount> accessibility_cache_;
    std::uint64_t accessibility_cache_fingerprint_ = 0U;
    bool accessibility_cache_valid_ = false;
    bool accessibility_cache_enabled_ = true;
    // Runtime-only exact copy of the road inputs used by the fingerprint.
    // Equality checks avoid rehashing unchanged topology on every demand tick;
    // direct mutable-edge edits still invalidate without relying on revisions.
    mutable std::vector<std::uint64_t> accessibility_road_values_;
    mutable std::uint64_t accessibility_road_prefix_ = 0U;
    mutable std::uint64_t accessibility_road_fingerprint_ = 0U;
    mutable bool accessibility_road_values_valid_ = false;
};

} // namespace metroplex::civic
