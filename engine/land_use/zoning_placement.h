#pragma once

#include "engine/land_use/zoning.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <optional>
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
    std::size_t maximum_cells = 16'384U;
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

// Interaction-only state. It deliberately emits ordinary ZoningRect commands so
// simulation and save formats remain unchanged while the UI gets continuous paint.
class ZoningPlacementTool {
public:
    void set_mode(ZoningToolMode mode) noexcept { mode_ = mode; }
    void set_alignment_mode(ZoningAlignmentMode mode) noexcept { alignment_mode_ = mode; }
    void set_cell_size(double size) noexcept;
    void set_frontage_depth(double depth) noexcept;
    void set_road_frontage(bool enabled) noexcept { road_frontage_ = enabled; }
    void set_grid_cells(std::vector<ZoningRect> cells);
    [[nodiscard]] ZoningToolMode mode() const noexcept { return mode_; }
    [[nodiscard]] ZoningAlignmentMode alignment_mode() const noexcept { return alignment_mode_; }
    [[nodiscard]] bool active() const noexcept { return start_.has_value(); }

    void begin(double x, double z) noexcept;
    void move(double x, double z) noexcept;
    void cancel() noexcept;
    [[nodiscard]] ZoningPlacementPreview preview() const;
    [[nodiscard]] ZoningPlacementPreview finish();

private:
    [[nodiscard]] double snap(double value) const noexcept;
    [[nodiscard]] ZoningRect normalized_area() const noexcept;

    ZoningAlignmentMode alignment_mode_ = ZoningAlignmentMode::Grid;
    ZoningToolMode mode_ = ZoningToolMode::Brush;
    double cell_size_ = 1.0;
    double frontage_depth_ = 4.0;
    bool road_frontage_ = true;
    std::vector<ZoningRect> grid_cells_;
    std::vector<ZoningPoint> stroke_points_;
    std::optional<ZoningRect> start_;
    double cursor_x_ = 0.0;
    double cursor_z_ = 0.0;
    double selection_rotation_ = 0.0;
    bool selection_rotation_set_ = false;
};

} // namespace metroplex::land_use
