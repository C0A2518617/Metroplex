#include "engine/land_use/zoning_placement.h"

#include <algorithm>
#include <cmath>

namespace metroplex::land_use {

void ZoningPlacementTool::set_cell_size(double size) noexcept {
    if (std::isfinite(size) && size > 0.05) cell_size_ = size;
}

void ZoningPlacementTool::set_frontage_depth(double depth) noexcept {
    if (std::isfinite(depth) && depth > 0.05) frontage_depth_ = std::clamp(depth, 0.25, 7.0);
}

double ZoningPlacementTool::snap(double value) const noexcept {
    return std::round(value / cell_size_) * cell_size_;
}

void ZoningPlacementTool::begin(double x, double z) noexcept {
    const auto anchor_x = mode_ == ZoningToolMode::Free ? x : snap(x);
    const auto anchor_z = mode_ == ZoningToolMode::Free ? z : snap(z);
    start_ = ZoningRect{anchor_x, anchor_z, anchor_x, anchor_z};
    cursor_x_ = x;
    cursor_z_ = z;
}

void ZoningPlacementTool::move(double x, double z) noexcept {
    if (!start_) return;
    cursor_x_ = x;
    cursor_z_ = z;
}

ZoningRect ZoningPlacementTool::normalized_area() const noexcept {
    if (!start_) return {};
    auto area = *start_;
    if (mode_ == ZoningToolMode::Free) {
        area.maximum_x = cursor_x_;
        area.maximum_z = cursor_z_;
    } else if (mode_ == ZoningToolMode::Brush || mode_ == ZoningToolMode::Fill) {
        const auto x = snap(cursor_x_);
        const auto z = snap(cursor_z_);
        area = {x, z, x + cell_size_, z + cell_size_};
    } else {
        area.maximum_x = snap(cursor_x_);
        area.maximum_z = snap(cursor_z_);
    }
    if (area.minimum_x > area.maximum_x) std::swap(area.minimum_x, area.maximum_x);
    if (area.minimum_z > area.maximum_z) std::swap(area.minimum_z, area.maximum_z);
    if (area.maximum_x - area.minimum_x < cell_size_) area.maximum_x = area.minimum_x + cell_size_;
    if (area.maximum_z - area.minimum_z < cell_size_) area.maximum_z = area.minimum_z + cell_size_;
    return area;
}

ZoningPlacementPreview ZoningPlacementTool::preview() const {
    ZoningPlacementPreview result{};
    if (!start_) return result;
    result.active = true;
    result.area = normalized_area();
    result.valid = result.area.maximum_x > result.area.minimum_x && result.area.maximum_z > result.area.minimum_z;
    result.reason = result.valid ? "Ready" : "InvalidArea";
    if (!result.valid) return result;

    const auto append_cell = [&result](double min_x, double min_z, double max_x, double max_z) {
        if (max_x > min_x && max_z > min_z) result.cells.push_back({min_x, min_z, max_x, max_z});
    };
    if (mode_ == ZoningToolMode::Free) {
        append_cell(result.area.minimum_x, result.area.minimum_z, result.area.maximum_x, result.area.maximum_z);
        return result;
    }
    if (mode_ == ZoningToolMode::Brush || mode_ == ZoningToolMode::Fill) {
        append_cell(result.area.minimum_x, result.area.minimum_z, result.area.maximum_x, result.area.maximum_z);
        return result;
    }
    // Grid uses the road-frontage cells supplied by the application. The same
    // cells are returned to the command path on mouse-up, so the preview never
    // lies about what will be painted. Fall back to a regular snapped grid for
    // maps without roads and for the existing marquee tool.
    if (mode_ == ZoningToolMode::Grid && !grid_cells_.empty()) {
        const auto selection_margin = road_frontage_ ? frontage_depth_ : cell_size_;
        const auto expanded = ZoningRect{
            result.area.minimum_x - selection_margin, result.area.minimum_z - selection_margin,
            result.area.maximum_x + selection_margin, result.area.maximum_z + selection_margin};
        for (const auto& cell : grid_cells_) {
            const auto center_x = (cell.minimum_x + cell.maximum_x) * 0.5;
            const auto center_z = (cell.minimum_z + cell.maximum_z) * 0.5;
            if (center_x >= expanded.minimum_x && center_x <= expanded.maximum_x &&
                center_z >= expanded.minimum_z && center_z <= expanded.maximum_z)
                result.cells.push_back(cell);
        }
        if (!result.cells.empty()) return result;
    }
    const auto depth = road_frontage_ ? frontage_depth_ : cell_size_;
    const auto count_x = std::min<std::size_t>(512U,
        static_cast<std::size_t>(std::ceil((result.area.maximum_x - result.area.minimum_x) / cell_size_)));
    const auto count_z = std::min<std::size_t>(512U,
        static_cast<std::size_t>(std::ceil((result.area.maximum_z - result.area.minimum_z) / cell_size_)));
    for (std::size_t ix = 0U; ix < std::max<std::size_t>(1U, count_x); ++ix) {
        const auto x = result.area.minimum_x + static_cast<double>(ix) * cell_size_;
        for (std::size_t iz = 0U; iz < std::max<std::size_t>(1U, count_z); ++iz) {
            const auto z = result.area.minimum_z + static_cast<double>(iz) * cell_size_;
            append_cell(x, z, x + cell_size_, z + depth);
        }
    }
    return result;
}

ZoningPlacementPreview ZoningPlacementTool::finish() {
    const auto result = preview();
    start_.reset();
    return result;
}

} // namespace metroplex::land_use
