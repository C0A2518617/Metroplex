#pragma once

#include "engine/land_use/zoning.h"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace metroplex::land_use {

enum class ZoningToolMode : std::uint8_t { Grid, Free, Brush, Marquee, Fill };

struct ZoningPlacementPreview {
    ZoningRect area{};
    std::vector<ZoningRect> cells;
    bool active = false;
    bool valid = false;
    const char* reason = "Idle";
};

// Interaction-only state. It deliberately emits ordinary ZoningRect commands so
// simulation and save formats remain unchanged while the UI gets continuous paint.
class ZoningPlacementTool {
public:
    void set_mode(ZoningToolMode mode) noexcept { mode_ = mode; }
    void set_cell_size(double size) noexcept;
    void set_frontage_depth(double depth) noexcept;
    void set_road_frontage(bool enabled) noexcept { road_frontage_ = enabled; }
    void set_grid_cells(std::vector<ZoningRect> cells) { grid_cells_ = std::move(cells); }
    [[nodiscard]] ZoningToolMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool active() const noexcept { return start_.has_value(); }

    void begin(double x, double z) noexcept;
    void move(double x, double z) noexcept;
    void cancel() noexcept { start_.reset(); }
    [[nodiscard]] ZoningPlacementPreview preview() const;
    [[nodiscard]] ZoningPlacementPreview finish();

private:
    [[nodiscard]] double snap(double value) const noexcept;
    [[nodiscard]] ZoningRect normalized_area() const noexcept;

    ZoningToolMode mode_ = ZoningToolMode::Grid;
    double cell_size_ = 1.0;
    double frontage_depth_ = 4.0;
    bool road_frontage_ = true;
    std::vector<ZoningRect> grid_cells_;
    std::optional<ZoningRect> start_;
    double cursor_x_ = 0.0;
    double cursor_z_ = 0.0;
};

} // namespace metroplex::land_use
