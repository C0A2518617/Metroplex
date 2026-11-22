#include "engine/terrain/terrain_edit.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <unordered_map>

namespace metroplex::terrain {
namespace {
constexpr std::size_t maximum_brush_samples = 4'000'000U;

std::int64_t floor_div(std::int64_t value, std::int64_t divisor) noexcept {
    const auto quotient = value / divisor;
    const auto remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

bool valid_operation(TerrainEditOperation operation) noexcept {
    return operation == TerrainEditOperation::RaiseLower ||
        operation == TerrainEditOperation::Flatten ||
        operation == TerrainEditOperation::Smooth ||
        operation == TerrainEditOperation::Slope ||
        operation == TerrainEditOperation::Raise ||
        operation == TerrainEditOperation::Lower ||
        operation == TerrainEditOperation::Level;
}

bool valid_brush(const TerrainBrush& brush) noexcept {
    if (!std::isfinite(brush.center_x) || !std::isfinite(brush.center_z) ||
        !std::isfinite(brush.radius) || brush.radius <= 0.0 ||
        !std::isfinite(brush.strength) || !std::isfinite(brush.target_height) ||
        !std::isfinite(brush.inner_radius) || brush.inner_radius < 0.0 ||
        brush.inner_radius > brush.radius ||
        !valid_operation(brush.operation)) return false;
    if (brush.operation != TerrainEditOperation::Slope) return true;
    return std::isfinite(brush.end_x) && std::isfinite(brush.end_z) &&
        std::isfinite(brush.end_height) &&
        std::hypot(brush.end_x - brush.center_x, brush.end_z - brush.center_z) > 1.0e-9;
}

struct BrushBounds { double minimum_x, minimum_z, maximum_x, maximum_z; };

BrushBounds brush_bounds(const TerrainBrush& brush) noexcept {
    if (brush.operation == TerrainEditOperation::Slope) {
        return {std::min(brush.center_x, brush.end_x) - brush.radius,
            std::min(brush.center_z, brush.end_z) - brush.radius,
            std::max(brush.center_x, brush.end_x) + brush.radius,
            std::max(brush.center_z, brush.end_z) + brush.radius};
    }
    return {brush.center_x - brush.radius, brush.center_z - brush.radius,
        brush.center_x + brush.radius, brush.center_z + brush.radius};
}

struct BrushInfluence { double distance = 0.0; double target = 0.0; };

std::optional<BrushInfluence> brush_influence(
    const TerrainBrush& brush, double world_x, double world_z) noexcept {
    if (brush.operation != TerrainEditOperation::Slope) {
        const auto distance = std::hypot(world_x - brush.center_x, world_z - brush.center_z);
        if (distance > brush.radius) return std::nullopt;
        return BrushInfluence{distance, brush.target_height};
    }
    const auto dx = brush.end_x - brush.center_x;
    const auto dz = brush.end_z - brush.center_z;
    const auto length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-18) return std::nullopt;
    const auto raw_t = ((world_x - brush.center_x) * dx +
        (world_z - brush.center_z) * dz) / length_squared;
    if (brush.clamp_to_segment_ends && (raw_t < 0.0 || raw_t > 1.0))
        return std::nullopt;
    const auto t = std::clamp(raw_t, 0.0, 1.0);
    const auto projected_x = brush.center_x + dx * t;
    const auto projected_z = brush.center_z + dz * t;
    const auto distance = std::hypot(world_x - projected_x, world_z - projected_z);
    if (distance > brush.radius) return std::nullopt;
    const auto blend = t * t * (3.0 - 2.0 * t);
    return BrushInfluence{distance,
        brush.target_height + (brush.end_height - brush.target_height) * blend};
}

double weight_for(const TerrainBrush& brush, double distance) noexcept {
    if (brush.falloff == TerrainBrushFalloff::Constant) return 1.0;
    if (distance <= brush.inner_radius) return 1.0;
    const auto falloff_width = brush.radius - brush.inner_radius;
    const double linear = falloff_width <= 1.0e-12 ? 0.0 :
        std::clamp(1.0 - (distance - brush.inner_radius) / falloff_width, 0.0, 1.0);
    return brush.falloff == TerrainBrushFalloff::Linear ? linear : linear * linear * (3.0 - 2.0 * linear);
}

struct SampleOwners {
    std::array<std::pair<TerrainPageCoord, std::uint32_t>, 4> values{};
    std::size_t count = 0;
    const auto* begin() const noexcept { return values.data(); }
    const auto* end() const noexcept { return values.data() + count; }
    const auto& front() const noexcept { return values.front(); }
};

SampleOwners owners(
    std::int64_t gx, std::int64_t gz, std::uint32_t resolution) {
    const auto cells = static_cast<std::int64_t>(resolution - 1U);
    const auto px = floor_div(gx, cells); const auto pz = floor_div(gz, cells);
    const bool edge_x = gx % cells == 0; const bool edge_z = gz % cells == 0;
    SampleOwners result;
    for (int oz = 0; oz <= (edge_z ? 1 : 0); ++oz) for (int ox = 0; ox <= (edge_x ? 1 : 0); ++ox) {
        const auto page_x = px - ox; const auto page_z = pz - oz;
        if (page_x < std::numeric_limits<std::int32_t>::min() || page_x > std::numeric_limits<std::int32_t>::max() ||
            page_z < std::numeric_limits<std::int32_t>::min() || page_z > std::numeric_limits<std::int32_t>::max()) continue;
        const auto local_x = static_cast<std::uint32_t>(gx - page_x * cells);
        const auto local_z = static_cast<std::uint32_t>(gz - page_z * cells);
        result.values[result.count++] = {{static_cast<std::int32_t>(page_x), static_cast<std::int32_t>(page_z)}, local_z * resolution + local_x};
    }
    return result;
}
}

std::size_t TerrainEditDelta::byte_size() const noexcept {
    std::size_t result = pages.capacity() * sizeof(TerrainPageDelta);
    for (const auto& page : pages) result += page.samples.capacity() * sizeof(TerrainSampleDelta);
    return result;
}

TerrainBrushPreview preview_terrain_brush(
    const TerrainHeightfield& terrain, const TerrainBrush& brush) {
    TerrainBrushPreview result{};
    if (!valid_brush(brush)) { result.error = "invalid terrain brush"; return result; }
    const auto bounds = brush_bounds(brush);
    result.minimum_x = bounds.minimum_x; result.minimum_z = bounds.minimum_z;
    result.maximum_x = bounds.maximum_x; result.maximum_z = bounds.maximum_z;
    result.target_height = brush.operation == TerrainEditOperation::Slope ?
        brush.end_height : brush.target_height;
    const auto spacing = terrain.config().sample_spacing;
    const auto raw_minimum_x = std::ceil(bounds.minimum_x / spacing);
    const auto raw_maximum_x = std::floor(bounds.maximum_x / spacing);
    const auto raw_minimum_z = std::ceil(bounds.minimum_z / spacing);
    const auto raw_maximum_z = std::floor(bounds.maximum_z / spacing);
    constexpr double int64_minimum = static_cast<double>(std::numeric_limits<std::int64_t>::min());
    constexpr double int64_maximum = static_cast<double>(std::numeric_limits<std::int64_t>::max());
    if (!std::isfinite(raw_minimum_x) || !std::isfinite(raw_maximum_x) ||
        !std::isfinite(raw_minimum_z) || !std::isfinite(raw_maximum_z) ||
        raw_minimum_x <= int64_minimum || raw_maximum_x >= int64_maximum ||
        raw_minimum_z <= int64_minimum || raw_maximum_z >= int64_maximum) {
        result.error = "terrain brush coordinate range is not representable";
        return result;
    }
    const double width = raw_maximum_x - raw_minimum_x + 1.0;
    const double height = raw_maximum_z - raw_minimum_z + 1.0;
    if (width <= 0.0 || height <= 0.0 || width > maximum_brush_samples ||
        height > maximum_brush_samples || width > maximum_brush_samples / height) {
        result.error = "terrain brush sample range is empty or too large";
        return result;
    }
    const auto minimum_x = static_cast<std::int64_t>(raw_minimum_x);
    const auto maximum_x = static_cast<std::int64_t>(raw_maximum_x);
    const auto minimum_z = static_cast<std::int64_t>(raw_minimum_z);
    const auto maximum_z = static_cast<std::int64_t>(raw_maximum_z);
    const auto cells = static_cast<std::int64_t>(terrain.config().resolution - 1U);
    if (floor_div(minimum_x - 1, cells) < std::numeric_limits<std::int32_t>::min() ||
        floor_div(maximum_x + 1, cells) > std::numeric_limits<std::int32_t>::max() ||
        floor_div(minimum_z - 1, cells) < std::numeric_limits<std::int32_t>::min() ||
        floor_div(maximum_z + 1, cells) > std::numeric_limits<std::int32_t>::max()) {
        result.error = "terrain brush page range is not representable";
        return result;
    }
    result.center_height = terrain.sample_render_height(brush.center_x, brush.center_z);
    const auto sample = [&terrain, spacing](std::int64_t x, std::int64_t z) {
        return static_cast<double>(terrain.sample_render_height(
            static_cast<double>(x) * spacing, static_cast<double>(z) * spacing));
    };
    // A smooth brush samples a 3x3 stencil at each point. Adjacent stencils
    // overlap almost completely, so read each lattice point once per row.
    std::array<std::vector<double>, 3> smooth_rows;
    const auto fill_row = [&](std::vector<double>& row, std::int64_t z) {
        for (std::size_t i = 0U; i < row.size(); ++i)
            row[i] = sample(minimum_x - 1 + static_cast<std::int64_t>(i), z);
    };
    if (brush.operation == TerrainEditOperation::Smooth) {
        for (auto& row : smooth_rows) row.resize(static_cast<std::size_t>(width) + 2U);
        for (std::size_t i = 0U; i < smooth_rows.size(); ++i)
            fill_row(smooth_rows[i], minimum_z - 1 + static_cast<std::int64_t>(i));
    }
    for (auto z = minimum_z; z <= maximum_z; ++z) {
        for (auto x = minimum_x; x <= maximum_x; ++x) {
            const auto world_x = static_cast<double>(x) * spacing;
            const auto world_z = static_cast<double>(z) * spacing;
            const auto influence = brush_influence(brush, world_x, world_z);
            if (!influence) continue;
            const auto column = static_cast<std::size_t>(x - minimum_x) + 1U;
            const auto old_value = brush.operation == TerrainEditOperation::Smooth ?
                smooth_rows[1][column] : sample(x, z);
            const auto weight = weight_for(brush, influence->distance);
            double new_value = old_value;
            if (brush.operation == TerrainEditOperation::RaiseLower)
                new_value += brush.strength * weight;
            else if (brush.operation == TerrainEditOperation::Raise)
                new_value += std::abs(brush.strength) * weight;
            else if (brush.operation == TerrainEditOperation::Lower)
                new_value -= std::abs(brush.strength) * weight;
            else if (brush.operation == TerrainEditOperation::Smooth) {
                double average = 0.0;
                for (std::size_t nz = 0U; nz < 3U; ++nz)
                    for (std::size_t nx = 0U; nx < 3U; ++nx)
                        average += smooth_rows[nz][column + nx - 1U];
                new_value += (average / 9.0 - new_value) *
                    std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
            } else {
                new_value += (influence->target - new_value) *
                    std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
            }
            const auto delta = new_value - old_value;
            if (std::abs(delta) <= 1.0e-12) continue;
            ++result.affected_samples;
            const auto volume = std::abs(delta) * spacing * spacing;
            if (delta > 0.0) result.fill_volume += volume;
            else result.cut_volume += volume;
        }
        if (brush.operation == TerrainEditOperation::Smooth && z < maximum_z) {
            smooth_rows[0].swap(smooth_rows[1]);
            smooth_rows[1].swap(smooth_rows[2]);
            fill_row(smooth_rows[2], z + 2);
        }
    }
    result.valid = result.affected_samples != 0U;
    if (!result.valid) result.error = "terrain brush changes no samples";
    return result;
}

const TerrainBrushPreview& TerrainBrushPreviewCache::evaluate(
    const TerrainHeightfield& terrain, const TerrainBrush& brush) {
    if (terrain_ != &terrain || render_revision_ != terrain.render_revision() || !(brush_ == brush)) {
        preview_ = preview_terrain_brush(terrain, brush);
        terrain_ = &terrain;
        render_revision_ = terrain.render_revision();
        brush_ = brush;
    }
    return preview_;
}

TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush) {
    return apply_terrain_brush(terrain, brush, nullptr);
}

TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush,
    TerrainBrushDiagnostics* diagnostics) {
    if (diagnostics != nullptr) *diagnostics = {};
    TerrainEditResult result{};
    if (!valid_brush(brush)) {
        result.error = "invalid terrain brush"; return result;
    }
    const auto spacing = terrain.config().sample_spacing;
    const auto bounds = brush_bounds(brush);
    const double raw_minimum_x = std::ceil(bounds.minimum_x / spacing);
    const double raw_maximum_x = std::floor(bounds.maximum_x / spacing);
    const double raw_minimum_z = std::ceil(bounds.minimum_z / spacing);
    const double raw_maximum_z = std::floor(bounds.maximum_z / spacing);
    constexpr double int64_minimum = static_cast<double>(std::numeric_limits<std::int64_t>::min());
    constexpr double int64_maximum = static_cast<double>(std::numeric_limits<std::int64_t>::max());
    if (!std::isfinite(raw_minimum_x) || !std::isfinite(raw_maximum_x) || !std::isfinite(raw_minimum_z) || !std::isfinite(raw_maximum_z) ||
        raw_minimum_x <= int64_minimum || raw_maximum_x >= int64_maximum || raw_minimum_z <= int64_minimum || raw_maximum_z >= int64_maximum) {
        result.error = "terrain brush coordinate range is not representable"; return result;
    }
    const auto minimum_x = static_cast<std::int64_t>(raw_minimum_x); const auto maximum_x = static_cast<std::int64_t>(raw_maximum_x);
    const auto minimum_z = static_cast<std::int64_t>(raw_minimum_z); const auto maximum_z = static_cast<std::int64_t>(raw_maximum_z);
    const auto cells = static_cast<std::int64_t>(terrain.config().resolution - 1U);
    const auto minimum_page_x = floor_div(minimum_x - 1, cells); const auto maximum_page_x = floor_div(maximum_x + 1, cells);
    const auto minimum_page_z = floor_div(minimum_z - 1, cells); const auto maximum_page_z = floor_div(maximum_z + 1, cells);
    if (minimum_page_x < std::numeric_limits<std::int32_t>::min() || maximum_page_x > std::numeric_limits<std::int32_t>::max() ||
        minimum_page_z < std::numeric_limits<std::int32_t>::min() || maximum_page_z > std::numeric_limits<std::int32_t>::max() ||
        maximum_x < minimum_x || maximum_z < minimum_z) {
        result.error = "terrain brush page range is not representable"; return result;
    }
    const auto width = static_cast<std::uint64_t>(maximum_x - minimum_x + 1);
    const auto height = static_cast<std::uint64_t>(maximum_z - minimum_z + 1);
    if (width > maximum_brush_samples || height > maximum_brush_samples || width > maximum_brush_samples / height) {
        result.error = "terrain brush sample range is empty or too large"; return result;
    }
    struct PageJournal {
        TerrainPageCoord coord{};
        TerrainPage* page = nullptr;
        TerrainPageDelta delta{};
        bool changed = false;
    };
    constexpr auto no_page = std::numeric_limits<std::size_t>::max();
    // Bound the lookup table for long, thin brushes; unusually large page
    // ranges use a sparse page lookup instead.
    constexpr std::uint64_t max_dense_page_slots = 1'000'000U;
    const auto pages_wide = static_cast<std::uint64_t>(maximum_page_x - minimum_page_x + 1);
    const auto pages_high = static_cast<std::uint64_t>(maximum_page_z - minimum_page_z + 1);
    const bool use_dense_pages = pages_wide <= max_dense_page_slots &&
        pages_high <= max_dense_page_slots / pages_wide;
    std::vector<std::size_t> page_slots;
    if (use_dense_pages)
        page_slots.assign(static_cast<std::size_t>(pages_wide * pages_high), no_page);
    std::unordered_map<TerrainPageCoord, std::size_t, TerrainPageCoordHash> sparse_page_slots;
    std::vector<PageJournal> pages;
    pages.reserve(use_dense_pages ? std::min(page_slots.size(), std::size_t{4096}) : 128U);
    std::vector<TerrainPageCoord> newly_resident;
    const auto resolve_page = [&](TerrainPageCoord coord) -> PageJournal& {
        std::size_t* slot = nullptr;
        if (use_dense_pages) {
            const auto x = static_cast<std::uint64_t>(static_cast<std::int64_t>(coord.x) - minimum_page_x);
            const auto z = static_cast<std::uint64_t>(static_cast<std::int64_t>(coord.z) - minimum_page_z);
            slot = &page_slots[static_cast<std::size_t>(z * pages_wide + x)];
        } else {
            slot = &sparse_page_slots.try_emplace(coord, no_page).first->second;
        }
        if (*slot == no_page) {
            const bool was_resident = terrain.find_page(coord) != nullptr;
            // Terrain pages are held in unordered-map nodes, so their
            // addresses survive later page insertions during this dab.
            auto& page = terrain.ensure_resident(coord, diagnostics ? &diagnostics->residency : nullptr);
            if (!was_resident) newly_resident.push_back(coord);
            *slot = pages.size();
            pages.push_back({coord, &page, {}, false});
        }
        return pages[*slot];
    };
    const auto read_global = [&](std::int64_t gx, std::int64_t gz) {
        const auto address = owners(gx, gz, terrain.config().resolution).front();
        return resolve_page(address.first).page->heights[address.second];
    };
    const auto mutation_start = std::chrono::steady_clock::now();
    std::size_t changed_samples = 0U;
    std::size_t changed_page_count = 0U;
    for (std::int64_t gz = minimum_z; gz <= maximum_z; ++gz) for (std::int64_t gx = minimum_x; gx <= maximum_x; ++gx) {
        const double world_x = static_cast<double>(gx) * spacing;
        const double world_z = static_cast<double>(gz) * spacing;
        const auto influence = brush_influence(brush, world_x, world_z);
        if (!influence) continue;
        const float old_value = read_global(gx, gz);
        const double weight = weight_for(brush, influence->distance);
        double new_value = old_value;
        if (brush.operation == TerrainEditOperation::RaiseLower) new_value += brush.strength * weight;
        else if (brush.operation == TerrainEditOperation::Raise)
            new_value += std::abs(brush.strength) * weight;
        else if (brush.operation == TerrainEditOperation::Lower)
            new_value -= std::abs(brush.strength) * weight;
        else if (brush.operation == TerrainEditOperation::Smooth) {
            double average = 0.0;
            for (std::int64_t nz = -1; nz <= 1; ++nz) for (std::int64_t nx = -1; nx <= 1; ++nx) average += read_global(gx + nx, gz + nz);
            average /= 9.0;
            new_value += (average - new_value) * std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
        } else {
            new_value += (influence->target - new_value) *
                std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
        }
        const float stored = static_cast<float>(new_value);
        if (stored == old_value) continue;
        const auto signed_delta = static_cast<double>(stored) - old_value;
        const auto volume = std::abs(signed_delta) * spacing * spacing;
        if (signed_delta > 0.0) result.fill_volume += volume;
        else result.cut_volume += volume;
        for (const auto [coord, index] : owners(gx, gz, terrain.config().resolution)) {
            auto& entry = resolve_page(coord);
            auto& page = *entry.page;
            if (!entry.changed) {
                entry.changed = true;
                ++changed_page_count;
                entry.delta.coord = coord;
                entry.delta.before_version = page.version;
                entry.delta.before_dirty = page.dirty;
                entry.delta.before_edited = page.edited;
                const auto page_x = static_cast<std::int64_t>(coord.x) * cells;
                const auto page_z = static_cast<std::int64_t>(coord.z) * cells;
                const auto count_x = std::min(maximum_x, page_x + cells) - std::max(minimum_x, page_x) + 1;
                const auto count_z = std::min(maximum_z, page_z + cells) - std::max(minimum_z, page_z) + 1;
                entry.delta.samples.reserve(static_cast<std::size_t>(count_x * count_z));
            }
            // Each global point is visited once in z/x order, so its local
            // indices are unique and already sorted within each owner page.
            // Separate dabs retain their first before-value when merged.
            entry.delta.samples.push_back({index, page.heights[index], stored});
            ++changed_samples;
        }
    }
    const auto sampling_end = diagnostics ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (diagnostics != nullptr)
        diagnostics->sampling_ms = std::chrono::duration<double, std::milli>(sampling_end - mutation_start).count();
    // Defer all writes until sampling is complete: Smooth must see the
    // original surface even when its neighbourhood crosses page borders.
    for (auto& entry : pages) {
        if (!entry.changed) continue;
        auto& page = *entry.page;
        for (const auto& sample : entry.delta.samples) page.heights[sample.index] = sample.after;
        page.version = entry.delta.before_version + 1U;
        page.dirty = true;
        page.edited = true;
        entry.delta.after_version = page.version;
        entry.delta.after_dirty = page.dirty;
        entry.delta.after_edited = page.edited;
        page.invalidate_state_hash();
    }
    const auto mutation_end = std::chrono::steady_clock::now();
    result.mutation_ms = std::chrono::duration<double, std::milli>(mutation_end - mutation_start).count();
    if (diagnostics != nullptr)
        diagnostics->write_ms = std::chrono::duration<double, std::milli>(mutation_end - sampling_end).count();
    const auto validation_start = std::chrono::steady_clock::now();
    bool valid = changed_samples != 0U;
    const auto resolution = terrain.config().resolution;
    for (const auto& entry : pages) {
        if (!entry.changed) continue;
        const auto coord = entry.coord;
        const auto& page = *entry.page;
        valid = valid && page.validate();
        if (const auto* right = terrain.find_page({coord.x + 1, coord.z})) {
            for (std::uint32_t z = 0; z < resolution; ++z) valid = valid &&
                page.heights[static_cast<std::size_t>(z) * resolution + resolution - 1U] == right->heights[static_cast<std::size_t>(z) * resolution];
        }
        if (const auto* left = terrain.find_page({coord.x - 1, coord.z})) {
            for (std::uint32_t z = 0; z < resolution; ++z) valid = valid &&
                left->heights[static_cast<std::size_t>(z) * resolution + resolution - 1U] == page.heights[static_cast<std::size_t>(z) * resolution];
        }
        if (const auto* lower = terrain.find_page({coord.x, coord.z + 1})) {
            for (std::uint32_t x = 0; x < resolution; ++x) valid = valid &&
                page.heights[static_cast<std::size_t>(resolution - 1U) * resolution + x] == lower->heights[x];
        }
        if (const auto* upper = terrain.find_page({coord.x, coord.z - 1})) {
            for (std::uint32_t x = 0; x < resolution; ++x) valid = valid &&
                upper->heights[static_cast<std::size_t>(resolution - 1U) * resolution + x] == page.heights[x];
        }
    }
    result.validation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - validation_start).count();
    if (!valid) {
        for (auto& entry : pages) {
            if (!entry.changed) continue;
            auto& page = *entry.page;
            for (const auto& sample : entry.delta.samples) page.heights[sample.index] = sample.before;
            page.version = entry.delta.before_version;
            page.dirty = entry.delta.before_dirty;
            page.edited = entry.delta.before_edited;
            page.invalidate_state_hash();
        }
        for (const auto coord : newly_resident) terrain.release(coord);
        result.error = changed_samples == 0U ? "terrain brush changed no samples" : "terrain edit validation failed and was rolled back";
        return result;
    }
    result.success = true;
    result.changed_samples = changed_samples;
    result.delta.pages.reserve(changed_page_count);
    for (auto& entry : pages)
        if (entry.changed) result.delta.pages.push_back(std::move(entry.delta));
    std::sort(result.delta.pages.begin(), result.delta.pages.end(), [](const auto& left, const auto& right) {
        return left.coord.z != right.coord.z ? left.coord.z < right.coord.z : left.coord.x < right.coord.x;
    });
    result.rollback_bytes = result.delta.byte_size();
    result.changed_pages.reserve(result.delta.pages.size());
    for (const auto& page : result.delta.pages) result.changed_pages.push_back(page.coord);
    terrain.notify_render_content_changed();
    return result;
}

TerrainEditResult apply_terrain_slope_brushes_batch(
    TerrainHeightfield& terrain, std::span<const TerrainBrush> brushes) {
    TerrainEditResult result{};
    struct Point { std::int64_t x, z; bool operator==(const Point&) const = default; };
    struct PointHash {
        std::size_t operator()(const Point& p) const noexcept {
            const auto a = std::hash<std::int64_t>{}(p.x);
            const auto b = std::hash<std::int64_t>{}(p.z);
            return a ^ (b + 0x9e3779b9U + (a << 6U) + (a >> 2U));
        }
    };
    struct Candidate { bool core; double distance, weight, target, inner_radius; };
    std::unordered_map<Point, Candidate, PointHash> candidates;
    const auto spacing = terrain.config().sample_spacing;
    const auto cells = static_cast<std::int64_t>(terrain.config().resolution - 1U);
    const auto start = std::chrono::steady_clock::now();
    for (const auto& brush : brushes) {
        if (brush.operation != TerrainEditOperation::Slope || !valid_brush(brush)) {
            result.error = "invalid terrain slope brush"; return result;
        }
        const auto bounds = brush_bounds(brush);
        const double x0 = std::ceil(bounds.minimum_x / spacing), x1 = std::floor(bounds.maximum_x / spacing);
        const double z0 = std::ceil(bounds.minimum_z / spacing), z1 = std::floor(bounds.maximum_z / spacing);
        // Check page representability before converting to integers, including seam owners.
        const double limit = static_cast<double>(std::numeric_limits<std::int32_t>::max() - 2) * cells;
        if (!std::isfinite(x0) || !std::isfinite(x1) || !std::isfinite(z0) || !std::isfinite(z1) ||
            x0 < -limit || x1 > limit || z0 < -limit || z1 > limit || x1 < x0 || z1 < z0 ||
            x1 - x0 + 1 > maximum_brush_samples || z1 - z0 + 1 > maximum_brush_samples ||
            (x1 - x0 + 1) * (z1 - z0 + 1) > maximum_brush_samples) {
            result.error = "terrain brush sample range is empty or too large"; return result;
        }
        for (auto z = static_cast<std::int64_t>(z0); z <= static_cast<std::int64_t>(z1); ++z)
            for (auto x = static_cast<std::int64_t>(x0); x <= static_cast<std::int64_t>(x1); ++x) {
                const auto influence = brush_influence(brush, x * spacing, z * spacing);
                if (!influence) continue;
                const Candidate candidate{influence->distance <= brush.inner_radius, influence->distance,
                    weight_for(brush, influence->distance) * std::clamp(std::abs(brush.strength), 0.0, 1.0), influence->target, brush.inner_radius};
                auto [it, inserted] = candidates.try_emplace({x, z}, candidate);
                if (inserted) continue;
                const auto& old = it->second;
                // Explicit tie breakers keep crossings deterministic in either brush order.
                const bool better = candidate.core != old.core ? candidate.core :
                    candidate.core ? (candidate.distance < old.distance ||
                        (candidate.distance == old.distance && candidate.target < old.target)) :
                    (candidate.weight > old.weight || (candidate.weight == old.weight &&
                        (candidate.distance < old.distance || (candidate.distance == old.distance && (candidate.target < old.target ||
                            (candidate.target == old.target && candidate.inner_radius < old.inner_radius))))));
                if (better) it->second = candidate;
            }
    }
    TerrainEditDelta delta;
    std::unordered_map<TerrainPageCoord, std::size_t, TerrainPageCoordHash> page_slots;
    std::vector<TerrainPageCoord> newly_resident;
    const auto resolve = [&](TerrainPageCoord coord) -> TerrainPage& {
        const bool was_resident = terrain.find_page(coord) != nullptr;
        auto& page = terrain.ensure_resident(coord);
        if (!was_resident) newly_resident.push_back(coord);
        return page;
    };
    for (const auto& [point, candidate] : candidates) {
        const auto addresses = owners(point.x, point.z, terrain.config().resolution);
        const auto first = addresses.front();
        const auto before = resolve(first.first).heights[first.second];
        // Limit the cut/fill face itself, rather than interpolating against a
        // sloping original ground (which can produce a steeper face).
        const double run = std::max(0.0, candidate.distance - candidate.inner_radius);
        const double face = before >= candidate.target ? candidate.target + run / 1.5 :
            candidate.target - run / 2.0;
        const auto after = static_cast<float>(before >= candidate.target ?
            std::min(static_cast<double>(before), face) : std::max(static_cast<double>(before), face));
        if (before == after) continue;
        const auto volume = std::abs(static_cast<double>(after) - before) * spacing * spacing;
        if (after > before) result.fill_volume += volume; else result.cut_volume += volume;
        for (const auto [coord, index] : addresses) {
            auto& page = resolve(coord);
            auto [slot, inserted] = page_slots.try_emplace(coord, delta.pages.size());
            if (inserted) {
                TerrainPageDelta change{};
                change.coord = coord; change.before_version = page.version; change.after_version = page.version + 1U;
                change.before_dirty = page.dirty; change.before_edited = page.edited;
                delta.pages.push_back(std::move(change));
            }
            delta.pages[slot->second].samples.push_back({index, page.heights[index], after});
        }
    }
    for (auto& page : delta.pages)
        std::sort(page.samples.begin(), page.samples.end(), [](const auto& a, const auto& b) { return a.index < b.index; });
    std::sort(delta.pages.begin(), delta.pages.end(), [](const auto& a, const auto& b) {
        return a.coord.z != b.coord.z ? a.coord.z < b.coord.z : a.coord.x < b.coord.x;
    });
    if (delta.empty()) {
        for (const auto coord : newly_resident) terrain.release(coord);
        result.error = "terrain brush changed no samples"; return result;
    }
    const auto cut = result.cut_volume, fill = result.fill_volume;
    result = apply_terrain_delta(terrain, delta, true);
    if (!result.success) {
        for (const auto coord : newly_resident) terrain.release(coord);
        return result;
    }
    result.cut_volume = cut; result.fill_volume = fill;
    result.mutation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

TerrainEditResult apply_terrain_delta(
    TerrainHeightfield& terrain, const TerrainEditDelta& delta, bool forward) {
    TerrainEditResult result{};
    if (delta.empty()) { result.error = "terrain edit delta is empty"; return result; }
    const auto start = std::chrono::steady_clock::now();
    std::vector<TerrainPage*> targets;
    targets.reserve(delta.pages.size());
    std::unordered_map<TerrainPageCoord, TerrainPage*, TerrainPageCoordHash> resolved;
    resolved.reserve(delta.pages.size());
    std::vector<TerrainPageCoord> newly_resident;
    const auto release_new_pages = [&] {
        for (const auto coord : newly_resident) terrain.release(coord);
    };
    for (const auto& change : delta.pages) {
        auto [slot, inserted] = resolved.try_emplace(change.coord, nullptr);
        if (inserted) {
            const bool was_resident = terrain.find_page(change.coord) != nullptr;
            slot->second = &terrain.ensure_resident(change.coord);
            if (!was_resident) newly_resident.push_back(change.coord);
        }
        auto& page = *slot->second;
        if (page.resolution != terrain.config().resolution ||
            page.heights.size() != static_cast<std::size_t>(page.resolution) * page.resolution) {
            release_new_pages();
            result.error = "terrain edit delta targets an invalid page";
            return result;
        }
        for (const auto& sample : change.samples) {
            if (sample.index >= page.heights.size()) {
                release_new_pages();
                result.error = "terrain edit delta sample is out of range";
                return result;
            }
        }
        targets.push_back(&page);
    }
    struct PageUndo {
        TerrainPage* page;
        std::uint64_t version;
        bool dirty;
        bool edited;
        std::vector<float> values;
    };
    std::vector<PageUndo> undo;
    undo.reserve(delta.pages.size());
    result.changed_pages.reserve(delta.pages.size());
    for (std::size_t i = 0; i < delta.pages.size(); ++i) {
        const auto& change = delta.pages[i];
        auto& page = *targets[i];
        undo.push_back({&page, page.version, page.dirty, page.edited, {}});
        auto& values = undo.back().values;
        values.reserve(change.samples.size());
        for (const auto& sample : change.samples) {
            values.push_back(page.heights[sample.index]);
            page.heights[sample.index] = forward ? sample.after : sample.before;
        }
        page.version = forward ? change.after_version : change.before_version;
        page.dirty = forward ? change.after_dirty : change.before_dirty;
        page.edited = forward ? change.after_edited : change.before_edited;
        page.invalidate_state_hash();
        result.changed_samples += change.samples.size();
        result.changed_pages.push_back(change.coord);
    }
    result.mutation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    result.rollback_bytes = delta.byte_size();
    result.delta = delta;
    if (!validate_terrain_seams(terrain)) {
        // Restore the actual entry state, including repeated pages or sample
        // indices in a corrupt external delta, before removing new residents.
        for (std::size_t i = undo.size(); i-- > 0U;) {
            auto& saved = undo[i];
            const auto& samples = delta.pages[i].samples;
            for (std::size_t j = samples.size(); j-- > 0U;)
                saved.page->heights[samples[j].index] = saved.values[j];
            saved.page->version = saved.version;
            saved.page->dirty = saved.dirty;
            saved.page->edited = saved.edited;
            saved.page->invalidate_state_hash();
        }
        release_new_pages();
        result.changed_pages.clear();
        result.changed_samples = 0U;
        result.error = "terrain edit delta validation failed";
        return result;
    }
    result.success = true;
    terrain.notify_render_content_changed();
    return result;
}

void merge_terrain_deltas(TerrainEditDelta& stroke, const TerrainEditDelta& dab) {
    const auto page_less = [](const TerrainPageDelta& left, TerrainPageCoord right) {
        return left.coord.z != right.z ? left.coord.z < right.z : left.coord.x < right.x;
    };
    for (const auto& incoming : dab.pages) {
        auto page = std::lower_bound(stroke.pages.begin(), stroke.pages.end(), incoming.coord, page_less);
        if (page == stroke.pages.end() || !(page->coord == incoming.coord)) {
            page = stroke.pages.insert(page, incoming);
            continue;
        }
        page->after_version = incoming.after_version;
        page->after_dirty = incoming.after_dirty;
        page->after_edited = incoming.after_edited;
        // Both lists are sorted. Merging them in one pass is important for a
        // dragged brush: inserting every newly covered sample into the middle
        // of an ever-growing stroke made long strokes approach quadratic time.
        std::vector<TerrainSampleDelta> merged;
        merged.reserve(page->samples.size() + incoming.samples.size());
        std::size_t existing_index = 0U;
        std::size_t incoming_index = 0U;
        while (existing_index < page->samples.size() ||
            incoming_index < incoming.samples.size()) {
            if (incoming_index >= incoming.samples.size() ||
                (existing_index < page->samples.size() &&
                    page->samples[existing_index].index < incoming.samples[incoming_index].index)) {
                merged.push_back(page->samples[existing_index++]);
                continue;
            }
            if (existing_index >= page->samples.size() ||
                incoming.samples[incoming_index].index < page->samples[existing_index].index) {
                merged.push_back(incoming.samples[incoming_index++]);
                continue;
            }
            auto combined = page->samples[existing_index++];
            combined.after = incoming.samples[incoming_index++].after;
            merged.push_back(combined);
        }
        page->samples = std::move(merged);
    }
}

void TerrainEditHistory::clear() noexcept {
    undo_.clear();
    redo_.clear();
}

void TerrainEditHistory::push(TerrainEditDelta delta) {
    if (delta.empty() || capacity_ == 0U) return;
    redo_.clear();
    undo_.push_back(std::move(delta));
    if (undo_.size() > capacity_)
        undo_.erase(undo_.begin(), undo_.begin() +
            static_cast<std::ptrdiff_t>(undo_.size() - capacity_));
}

TerrainEditResult TerrainEditHistory::undo(TerrainHeightfield& terrain) {
    TerrainEditResult result{};
    if (undo_.empty()) { result.error = "terrain undo history is empty"; return result; }
    auto delta = std::move(undo_.back());
    undo_.pop_back();
    result = apply_terrain_delta(terrain, delta, false);
    if (result.success) redo_.push_back(std::move(delta));
    else undo_.push_back(std::move(delta));
    return result;
}

TerrainEditResult TerrainEditHistory::redo(TerrainHeightfield& terrain) {
    TerrainEditResult result{};
    if (redo_.empty()) { result.error = "terrain redo history is empty"; return result; }
    auto delta = std::move(redo_.back());
    redo_.pop_back();
    result = apply_terrain_delta(terrain, delta, true);
    if (result.success) undo_.push_back(std::move(delta));
    else redo_.push_back(std::move(delta));
    return result;
}

std::size_t TerrainEditHistory::retained_bytes() const noexcept {
    std::size_t result = 0U;
    for (const auto& delta : undo_) result += delta.byte_size();
    for (const auto& delta : redo_) result += delta.byte_size();
    return result;
}

bool validate_terrain_seams(const TerrainHeightfield& terrain) noexcept {
    const auto resolution = terrain.config().resolution;
    for (const auto* page : terrain.resident_pages()) {
        if (!page->validate()) return false;
        if (const auto* right = terrain.find_page({page->coord.x + 1, page->coord.z})) {
            for (std::uint32_t z = 0; z < resolution; ++z) if (page->heights[static_cast<std::size_t>(z) * resolution + resolution - 1U] != right->heights[static_cast<std::size_t>(z) * resolution]) return false;
        }
        if (const auto* lower = terrain.find_page({page->coord.x, page->coord.z + 1})) {
            for (std::uint32_t x = 0; x < resolution; ++x) if (page->heights[static_cast<std::size_t>(resolution - 1U) * resolution + x] != lower->heights[x]) return false;
        }
    }
    return true;
}

} // namespace metroplex::terrain
