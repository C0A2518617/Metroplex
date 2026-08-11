#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::land_use {

class ZoningSystem;
class LandValueSystem;

enum class LandUseComponent : std::uint8_t {
    Residential = 0,
    Commercial = 1,
    Industrial = 2,
    Civic = 3,
};

inline constexpr std::size_t LandUseComponentCount = 4;
using LandUseShares = std::array<double, LandUseComponentCount>;

struct LandUseComposition {
    LandUseShares shares{0.0, 0.0, 0.0, 0.0};

    [[nodiscard]] double& operator[](LandUseComponent component) noexcept { return shares[static_cast<std::size_t>(component)]; }
    [[nodiscard]] double operator[](LandUseComponent component) const noexcept { return shares[static_cast<std::size_t>(component)]; }
    [[nodiscard]] double total() const noexcept;
    [[nodiscard]] double undeveloped() const noexcept;
    [[nodiscard]] bool is_mixed(double minimum_share = 0.10) const noexcept;
    void normalize(double maximum_total = 1.0) noexcept;
};

struct LandUseSuitabilityInput {
    double terrain_suitability = 1.0;
    double road_access = 1.0;
    double structural_exclusion = 0.0;
};

struct GeneralizedLandUseConfig {
    bool enabled = true;
    std::uint32_t update_period = 32;
    std::uint64_t base_non_residential_capacity_per_chunk = 192;
    double max_developable_fraction = 0.90;
    double development_rate = 0.08;
    double conversion_rate = 0.025;
    double pressure_smoothing = 0.20;
    double pressure_threshold = 0.15;
    double civic_reserve_share = 0.05;
    double residential_weight = 1.0;
    double commercial_weight = 1.0;
    double industrial_weight = 1.0;
    double civic_weight = 0.35;
    double land_value_density_rate = 0.05;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
};

struct GeneralizedLandUseChunkState {
    LandUseComposition desired{};
    LandUseComposition existing{};
    std::array<double, LandUseComponentCount> capacity{};
    std::array<double, LandUseComponentCount> occupied{};
    std::array<double, LandUseComponentCount> development_pressure{};
    double developed_fraction = 0.0;
    double max_developable_fraction = 0.90;
    double suitability = 1.0;
    double zoned_fraction = 0.0;
    double no_development_fraction = 0.0;
    std::array<double, LandUseComponentCount> blocked_development_pressure{};
    double unused_zoned_fraction = 0.0;
    double zoning_saturation = 0.0;
    double land_value_density_feedback = 1.0;
    std::uint64_t development_update_count = 0;
    std::uint64_t conversion_update_count = 0;
};

struct GeneralizedLandUseTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    std::uint64_t converted_chunks = 0;
    double maximum_residential_pressure = 0.0;
    double maximum_commercial_pressure = 0.0;
    double maximum_industrial_pressure = 0.0;
    std::array<double, LandUseComponentCount> blocked_development_pressure{};
    double unused_zoned_fraction = 0.0;
    double update_ms = 0.0;
};

struct GeneralizedLandUsePersistentState {
    GeneralizedLandUseConfig config{};
    std::vector<GeneralizedLandUseChunkState> states;
    std::vector<LandUseSuitabilityInput> suitability_inputs;
};

class GeneralizedLandUseSystem {
public:
    GeneralizedLandUseSystem(
        const world::ChunkWorld& world,
        const ResidentialHousingSystem& housing,
        const economy::AggregateEconomy& economy,
        GeneralizedLandUseConfig config = {});

    [[nodiscard]] const GeneralizedLandUseConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const GeneralizedLandUseChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<GeneralizedLandUseChunkState> chunks() noexcept { return states_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(GeneralizedLandUseChunkState); }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return states_.capacity() * sizeof(GeneralizedLandUseChunkState); }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] bool dirty(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::size_t dirty_chunk_count() const noexcept;

    void set_zoning_system(const ZoningSystem* zoning) noexcept;
    void set_land_value_system(const LandValueSystem* land_value) noexcept;
    [[nodiscard]] const LandValueSystem* land_value_system() const noexcept { return land_value_; }
    [[nodiscard]] const ZoningSystem* zoning_system() const noexcept { return zoning_; }
    [[nodiscard]] GeneralizedLandUsePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const GeneralizedLandUsePersistentState& state, std::string* error = nullptr);

    void set_suitability_inputs(std::span<const LandUseSuitabilityInput> inputs);
    bool set_composition(std::size_t chunk_index, LandUseComposition composition);
    GeneralizedLandUseTickMetrics update(std::uint64_t tick);
    void clear_dirty() noexcept;

private:
    [[nodiscard]] double density_multiplier(DensityClass density) const noexcept;
    [[nodiscard]] double pressure_signal(std::size_t chunk_index, LandUseComponent component) const noexcept;
    void refresh_capacity(std::size_t chunk_index) noexcept;

    const world::ChunkWorld& world_;
    const ResidentialHousingSystem& housing_;
    const economy::AggregateEconomy& economy_;
    GeneralizedLandUseConfig config_{};
    std::vector<GeneralizedLandUseChunkState> states_;
    std::vector<LandUseSuitabilityInput> suitability_inputs_;
    std::vector<std::uint8_t> dirty_chunks_;
    const ZoningSystem* zoning_ = nullptr;
    const LandValueSystem* land_value_ = nullptr;
};

} // namespace metroplex::land_use
