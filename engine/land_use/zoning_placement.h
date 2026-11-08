#pragma once

#include "engine/land_use/zoning.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <future>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace metroplex::land_use {

enum class ZoningAlignmentMode : std::uint8_t { Grid, Free };
enum class ZoningToolMode : std::uint8_t { Brush, Marquee, Fill };

struct ZoningPlacementPreview {
    ZoningRect area{};
    std::vector<ZoningRect> cells;
    bool active = false;
    bool valid = false;
    const char* reason = "Idle";
};

struct RoadsideZoningGridConfig {
    double cell_size = 1.0;
    double frontage_depth = 4.0;
    double query_radius = 72.0;
    // When both values are positive the query is an axis-aligned camera
    // rectangle instead of a pointer-centred circle. This lets the renderer
    // cover the whole viewport without generating unseen corner cells.
    double query_half_width = 0.0;
    double query_half_depth = 0.0;
    // Distance the cached camera centre may move before rebuilding. Zero uses
    // the legacy radius-derived value.
    double refresh_distance = 0.0;
    std::size_t maximum_cells = 16'384U;
    // Reference mode for exact broad-phase regression comparisons.
    bool spatial_road_index = true;
};

// Builds a deterministic, road-aligned zoning lattice beside surface streets.
// Highways and grade-separated roads deliberately do not create developable
// frontage. Intersections are clipped against every road corridor so cells do
// not cover carriageways.
[[nodiscard]] std::vector<ZoningRect> build_roadside_zoning_grid(
    const transport::RoadNetworkSource& roads,
    double center_x,
    double center_z,
    RoadsideZoningGridConfig config = {});

// Persistent overlay variant. It covers every zoneable surface road; pointer
// interaction should continue using the bounded query above.
[[nodiscard]] std::vector<ZoningRect> build_complete_roadside_zoning_grid(
    const transport::RoadNetworkSource& roads,
    RoadsideZoningGridConfig config = {});

// Physical surface corridors, including non-zoneable roads. Used to subtract
// new roads from saved zoning display without discarding off-road designations.
[[nodiscard]] std::vector<ZoningRect> build_zoning_road_exclusions(
    const transport::RoadNetworkSource& roads);

// Player zoning cells may not occupy land already reserved by civic,
// utility or rail facilities. Both preview and authoritative command paths
// use this exact oriented-rectangle test.
[[nodiscard]] bool zoning_rectangles_overlap(
    const ZoningRect& left, const ZoningRect& right) noexcept;
[[nodiscard]] std::vector<ZoningRect> exclude_zoning_footprints(
    std::span<const ZoningRect> cells,
    std::span<const ZoningRect> excluded_footprints);

// The same padded lattice serves both rendering and pointer selection. Small
// pointer movements never regenerate road geometry or change cell ownership.
class RoadsideZoningGridCache {
public:
    [[nodiscard]] const std::vector<ZoningRect>& update(
        const transport::RoadNetworkSource& roads, double center_x, double center_z,
        RoadsideZoningGridConfig config = {});
    void invalidate() noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }

private:
    std::vector<ZoningRect> cells_;
    RoadsideZoningGridConfig config_{};
    double center_x_ = 0.0;
    double center_z_ = 0.0;
    std::uint64_t topology_version_ = 0U;
    std::uint64_t profile_version_ = 0U;
    std::uint64_t revision_ = 0U;
    bool valid_ = false;
};

// Builds camera-local zoning regions away from the frame thread. The active
// region remains drawable while a neighbouring region is prepared, but callers
// must check ready() before using the cells for an authoritative placement.
// Recently visited regions are retained so returning to an area does not repeat
// the full roadside scan.
class AsyncRoadsideZoningGridCache {
public:
    AsyncRoadsideZoningGridCache() = default;
    AsyncRoadsideZoningGridCache(const AsyncRoadsideZoningGridCache&) = delete;
    AsyncRoadsideZoningGridCache& operator=(const AsyncRoadsideZoningGridCache&) = delete;

    [[nodiscard]] const std::vector<ZoningRect>& update(
        const transport::RoadNetworkSource& roads, double center_x, double center_z,
        RoadsideZoningGridConfig config = {});
    void invalidate() noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] bool pending() const noexcept { return pending_.valid(); }
    [[nodiscard]] std::size_t cached_regions() const noexcept;
    [[nodiscard]] double active_center_x() const noexcept;
    [[nodiscard]] double active_center_z() const noexcept;
    [[nodiscard]] double last_build_ms() const noexcept { return last_build_ms_; }

private:
    struct RegionKey {
        RoadsideZoningGridConfig config{};
        double center_x = 0.0;
        double center_z = 0.0;
        std::uint64_t topology_version = 0U;
        std::uint64_t profile_version = 0U;
        // Versions may coincide after replacing/restoring a different source.
        std::uint64_t source_stamp = 0U;
        friend bool operator==(const RegionKey& left, const RegionKey& right) noexcept {
            const auto& a = left.config;
            const auto& b = right.config;
            return left.center_x == right.center_x && left.center_z == right.center_z &&
                left.topology_version == right.topology_version &&
                left.profile_version == right.profile_version &&
                left.source_stamp == right.source_stamp &&
                a.cell_size == b.cell_size && a.frontage_depth == b.frontage_depth &&
                a.query_radius == b.query_radius &&
                a.query_half_width == b.query_half_width &&
                a.query_half_depth == b.query_half_depth &&
                a.refresh_distance == b.refresh_distance &&
                a.maximum_cells == b.maximum_cells &&
                a.spatial_road_index == b.spatial_road_index;
        }
    };
    struct Region {
        RegionKey key{};
        std::vector<ZoningRect> cells;
        std::uint64_t epoch = 0U;
        double build_ms = 0.0;
    };

    [[nodiscard]] static RegionKey region_key(const transport::RoadNetworkSource& roads,
        double center_x, double center_z, RoadsideZoningGridConfig config) noexcept;
    void activate(Region region);

    std::optional<Region> active_;
    std::vector<Region> cached_;
    std::future<Region> pending_;
    std::uint64_t epoch_ = 1U;
    std::uint64_t revision_ = 0U;
    double last_build_ms_ = 0.0;
    bool ready_ = false;
};

// Interaction-only state. It deliberately emits ordinary ZoningRect commands so
// simulation and save formats remain unchanged while the UI gets continuous paint.
class ZoningPlacementTool {
public:
    void set_mode(ZoningToolMode mode) noexcept {
        if (mode_ == mode) return;
        cancel();
        mode_ = mode;
    }
    void set_alignment_mode(ZoningAlignmentMode mode) noexcept {
        if (alignment_mode_ == mode) return;
        cancel();
        alignment_mode_ = mode;
    }
    void set_cell_size(double size) noexcept;
    void set_frontage_depth(double depth) noexcept;
    void set_road_frontage(bool enabled) noexcept { road_frontage_ = enabled; }
    void set_grid_cells(std::vector<ZoningRect> cells);
    void set_existing_zones(std::span<const ZoningDesignation> zones) {
        existing_zones_.assign(zones.begin(), zones.end());
        fill_selection_valid_ = false;
    }
    [[nodiscard]] ZoningToolMode mode() const noexcept { return mode_; }
    [[nodiscard]] ZoningAlignmentMode alignment_mode() const noexcept { return alignment_mode_; }
    [[nodiscard]] bool active() const noexcept { return start_.has_value(); }

    void begin(double x, double z) noexcept;
    // A single-pointer preview retains its lattice and cached fill component.
    void hover(double x, double z) noexcept;
    void move(double x, double z) noexcept;
    void cancel() noexcept;
    [[nodiscard]] ZoningPlacementPreview preview() const;
    [[nodiscard]] ZoningPlacementPreview finish();

private:
    [[nodiscard]] double snap(double value) const noexcept;
    [[nodiscard]] ZoningRect normalized_area() const noexcept;

    ZoningAlignmentMode alignment_mode_ = ZoningAlignmentMode::Grid;
    // Zone painting starts as a bucket fill on every path (tray, native menu, smart zones).
    ZoningToolMode mode_ = ZoningToolMode::Fill;
    double cell_size_ = 1.0;
    double frontage_depth_ = 4.0;
    bool road_frontage_ = true;
    std::vector<ZoningRect> grid_cells_;
    std::vector<ZoningDesignation> existing_zones_;
    std::vector<ZoningPoint> stroke_points_;
    std::optional<ZoningRect> start_;
    double cursor_x_ = 0.0;
    double cursor_z_ = 0.0;
    double selection_rotation_ = 0.0;
    bool selection_rotation_set_ = false;
    mutable std::vector<bool> fill_selection_;
    mutable bool fill_selection_valid_ = false;
};

} // namespace metroplex::land_use
