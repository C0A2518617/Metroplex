#pragma once

#include "engine/land_use/generalized_land_use.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::land_use {

enum class ZoningDesignationType : std::uint8_t {
    Unrestricted,
    Residential,
    Commercial,
    Industrial,
    Mixed,
    Civic,
    NoDevelopment,
    Office,
    Auto,
};

struct ZoningRect {
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
    // Rotation around the rectangle centre in world X/Z radians. Zero keeps
    // legacy axis-aligned zoning and old save behavior.
    double rotation = 0.0;
};

struct ZoningPoint { double x = 0.0; double z = 0.0; };

[[nodiscard]] ZoningPoint zoning_rect_center(const ZoningRect& area) noexcept;
[[nodiscard]] std::array<ZoningPoint, 4> zoning_rect_corners(const ZoningRect& area) noexcept;
[[nodiscard]] ZoningRect zoning_rect_bounds(const ZoningRect& area) noexcept;
[[nodiscard]] bool zoning_rect_contains(const ZoningRect& area, double x, double z) noexcept;

struct ZoningDesignation {
    std::uint64_t id = 0;
    ZoningRect area{};
    ZoningDesignationType type = ZoningDesignationType::Unrestricted;
    std::int32_t priority = 0;
    ZoningDesignationType resolved_type = ZoningDesignationType::Residential;
    ZoningDesignationType auto_candidate = ZoningDesignationType::Residential;
    std::uint64_t auto_candidate_since = 0;
    std::uint64_t auto_next_review_tick = 0;
    std::uint8_t auto_allowed_mask = 0x1fU;
};

struct AutoZoningInput {
    std::uint64_t designation_id = 0;
    // Projected profit per square metre for R/C/I/O/Mixed respectively.
    std::array<double, 5> profit{};
    double construction_cost = 0.0;
    double utility_reliability = 1.0;
    double accessibility = 1.0;
    std::uint8_t allowed_mask = 0x1fU;
};

struct ZoningChunkPolicy {
    std::array<double, LandUseComponentCount> allowed_fraction{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, LandUseComponentCount> preferred_shares{};
    double designated_fraction = 0.0;
    double unrestricted_fraction = 1.0;
    double no_development_fraction = 0.0;
    double civic_reservation_fraction = 0.0;
    std::uint64_t policy_hash = 0;
};

struct ZoningEditMetrics {
    // Independent of aggregate chunk overlap: authored zoning may be outside
    // the compact simulation chunk strip.
    std::uint64_t changed_designations = 0;
    std::uint64_t affected_chunks = 0;
    std::uint64_t coverage_intersections = 0;
    double coverage_update_ms = 0.0;
};

struct ZoningPersistentState;

class ZoningSystem {
public:
    struct Config {
        double chunk_world_size = 128.0;
        std::uint64_t seed = 0x5A4F4E494E47504FULL;
    };

    explicit ZoningSystem(const world::ChunkWorld& world);
    ZoningSystem(const world::ChunkWorld& world, Config config);

    [[nodiscard]] const Config& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const ZoningDesignation> designations() const noexcept { return designations_; }
    [[nodiscard]] std::uint64_t designation_revision() const noexcept { return designation_revision_; }
    [[nodiscard]] std::span<const ZoningChunkPolicy> policies() const noexcept { return policies_; }
    [[nodiscard]] std::span<const double> residential_development_permissions() const noexcept { return residential_permissions_; }
    [[nodiscard]] const ZoningEditMetrics& last_edit_metrics() const noexcept { return last_edit_metrics_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(ZoningChunkPolicy); }
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] bool dirty(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::size_t dirty_chunk_count() const noexcept;
    [[nodiscard]] ZoningPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const ZoningPersistentState& state, std::string* error = nullptr);

    std::uint64_t create_rectangle(
        ZoningRect area, ZoningDesignationType type, std::int32_t priority = 0);
    [[nodiscard]] std::vector<std::uint64_t> create_rectangles(
        std::span<const ZoningRect> areas, ZoningDesignationType type, std::int32_t priority = 0);
    // Player painting is single-valued per grid cell: repainting the same
    // geometry changes its type/density instead of layering another record.
    std::uint64_t paint_rectangle(
        ZoningRect area, ZoningDesignationType type, std::int32_t priority = 0);
    [[nodiscard]] std::vector<std::uint64_t> paint_rectangles(
        std::span<const ZoningRect> areas, ZoningDesignationType type, std::int32_t priority = 0);
    bool modify_rectangle(
        std::uint64_t id, ZoningRect area, ZoningDesignationType type, std::int32_t priority = 0);
    bool remove(std::uint64_t id);
    bool remove_at(double x, double z);
    bool remove_at_points(std::span<const ZoningPoint> points);
    void rebuild_all();
    void clear_dirty() noexcept;
    std::uint64_t update_auto(std::uint64_t tick,
        std::span<const AutoZoningInput> inputs);
    bool set_auto_allowed_mask(std::uint64_t id, std::uint8_t allowed_mask);

private:
    [[nodiscard]] static std::uint64_t next_designation_revision() noexcept;
    [[nodiscard]] std::vector<std::size_t> affected_chunks(const ZoningRect& area) const;
    void refresh_chunks(std::span<const std::size_t> chunk_indices);
    void refresh_chunk(std::size_t chunk_index);
    void mark_dirty(std::span<const std::size_t> chunk_indices) noexcept;

    const world::ChunkWorld& world_;
    Config config_{};
    std::vector<ZoningDesignation> designations_;
    std::uint64_t designation_revision_ = next_designation_revision();
    std::vector<ZoningChunkPolicy> policies_;
    std::vector<double> residential_permissions_;
    std::vector<std::uint8_t> dirty_chunks_;
    std::uint64_t next_serial_ = 1;
    ZoningEditMetrics last_edit_metrics_{};
};

} // namespace metroplex::land_use

namespace metroplex::land_use {

struct ZoningPersistentState {
    ZoningSystem::Config config{};
    std::vector<ZoningDesignation> designations;
    std::uint64_t next_serial = 1;
};

} // namespace metroplex::land_use
