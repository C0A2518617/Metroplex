#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::land_use {

struct AreaPoint {
    double x = 0.0, z = 0.0;
    bool operator==(const AreaPoint&) const = default;
};
enum class AreaKind : std::uint8_t { Parking, Waste };

struct PlacedArea {
    std::uint64_t id = 0;
    AreaKind kind = AreaKind::Parking;
    std::vector<AreaPoint> boundary;
};

struct AreaBounds { double min_x = 0.0, min_z = 0.0, max_x = 0.0, max_z = 0.0; };

inline constexpr std::size_t maximum_area_vertices = 64U;
inline constexpr std::size_t maximum_placed_areas = 10'000U;

// Boundaries are open rings: the final vertex must not repeat the first.
// Touching or overlapping edges, self-intersections, and degenerate rings are
// rejected. A bounded extent also keeps procedural geometry and cost bounded.
[[nodiscard]] bool validate_area(std::span<const AreaPoint> boundary) noexcept;
// Triangles reference the original boundary, and have counter-clockwise X/Z
// winding. Invalid input returns no triangles.
[[nodiscard]] std::vector<std::array<std::size_t, 3>> triangulate_area(
    std::span<const AreaPoint> boundary);
[[nodiscard]] double area_square_metres(std::span<const AreaPoint> boundary) noexcept;
[[nodiscard]] AreaBounds area_bounds(std::span<const AreaPoint> boundary) noexcept;
[[nodiscard]] bool area_contains_point(std::span<const AreaPoint> boundary, AreaPoint point) noexcept;
[[nodiscard]] bool areas_overlap(std::span<const AreaPoint> a, std::span<const AreaPoint> b) noexcept;
[[nodiscard]] bool area_intersects_segment(std::span<const AreaPoint> boundary,
    AreaPoint from, AreaPoint to, double clearance = 0.0) noexcept;
[[nodiscard]] bool area_intersects_oriented_rect(std::span<const AreaPoint> boundary,
    AreaPoint center, double width, double depth, double rotation) noexcept;
[[nodiscard]] double area_construction_cost(AreaKind kind, std::span<const AreaPoint> boundary) noexcept;

} // namespace metroplex::land_use
