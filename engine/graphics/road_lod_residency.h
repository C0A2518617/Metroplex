#pragma once

#include "engine/graphics/road_render.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {

// GPU ownership is fixed in world space. A moving camera must never change
// the membership/order of an overlapping arena and force its retransmission.
inline constexpr std::int32_t retained_road_chunk_pages = 4;

[[nodiscard]] inline RoadRenderPageId retained_road_chunk_id(RoadRenderPageId page) noexcept {
    const auto divide = [](std::int32_t coordinate) {
        return coordinate / retained_road_chunk_pages - (coordinate % retained_road_chunk_pages < 0);
    };
    return {divide(page.x), divide(page.y)};
}

[[nodiscard]] inline double retained_road_distance_squared(const RoadRenderBounds& bounds,
    double x, double z) noexcept {
    const auto dx = std::max({bounds.minimum_x - x, 0.0, x - bounds.maximum_x});
    const auto dz = std::max({bounds.minimum_y - z, 0.0, z - bounds.maximum_y});
    return dx * dx + dz * dz;
}

[[nodiscard]] inline RoadRenderBounds retained_road_chunk_bounds(RoadRenderPageId chunk,
    double page_size) noexcept {
    const auto size = page_size * retained_road_chunk_pages;
    return {chunk.x * size, chunk.y * size, (double(chunk.x) + 1.0) * size,
        (double(chunk.y) + 1.0) * size};
}

[[nodiscard]] inline std::vector<const RoadRenderPage*> select_retained_road_pages(
    std::span<const RoadRenderPage* const> source, double x, double z, double radius,
    double page_size) {
    // Segments belong to their endpoint-midpoint page, but a long road or
    // curve can extend well beyond that cell. Request its entire owner chunk
    // when the actual geometry intersects the view as well.
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> selected_chunks;
    for (const auto* page : source) {
        if (!page || !page->index_count()) continue;
        const auto chunk = retained_road_chunk_id(page->id);
        if (retained_road_distance_squared(retained_road_chunk_bounds(chunk, page_size), x, z) <= radius * radius ||
            retained_road_distance_squared(page->bounds, x, z) <= radius * radius)
            selected_chunks.insert(chunk);
    }
    std::vector<const RoadRenderPage*> pages;
    for (const auto* page : source)
        if (page && page->index_count() && selected_chunks.contains(retained_road_chunk_id(page->id)))
            pages.push_back(page);
    std::sort(pages.begin(), pages.end(), [&](const auto* a, const auto* b) {
        const auto ca = retained_road_chunk_id(a->id), cb = retained_road_chunk_id(b->id);
        if (ca != cb) {
            const auto da = retained_road_distance_squared(retained_road_chunk_bounds(ca, page_size), x, z);
            const auto db = retained_road_distance_squared(retained_road_chunk_bounds(cb, page_size), x, z);
            if (da != db) return da < db;
            return ca.x != cb.x ? ca.x < cb.x : ca.y < cb.y;
        }
        return a->id.x != b->id.x ? a->id.x < b->id.x : a->id.y < b->id.y;
    });
    return pages;
}

} // namespace metroplex::graphics
