#include "engine/terrain/terrain_edit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::terrain {
namespace {
constexpr std::size_t maximum_brush_samples = 4'000'000U;

std::int64_t floor_div(std::int64_t value, std::int64_t divisor) noexcept {
    const auto quotient = value / divisor;
    const auto remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

struct SampleAddress {
    TerrainPageCoord page{};
    std::uint32_t index = 0;
    friend bool operator==(const SampleAddress&, const SampleAddress&) = default;
};
struct SampleAddressHash {
    std::size_t operator()(const SampleAddress& value) const noexcept {
        return TerrainPageCoordHash{}(value.page) ^ (static_cast<std::size_t>(value.index) * 0x9E3779B1U);
    }
};
struct UndoEntry { SampleAddress address{}; float old_value = 0.0f; float new_value = 0.0f; };
struct PageState { std::uint64_t version = 0; bool dirty = false; bool edited = false; };

double weight_for(const TerrainBrush& brush, double distance) noexcept {
    if (brush.falloff == TerrainBrushFalloff::Constant) return 1.0;
    const double linear = std::clamp(1.0 - distance / brush.radius, 0.0, 1.0);
    return brush.falloff == TerrainBrushFalloff::Linear ? linear : linear * linear * (3.0 - 2.0 * linear);
}

std::vector<std::pair<TerrainPageCoord, std::uint32_t>> owners(
    std::int64_t gx, std::int64_t gz, std::uint32_t resolution) {
    const auto cells = static_cast<std::int64_t>(resolution - 1U);
    const auto px = floor_div(gx, cells); const auto pz = floor_div(gz, cells);
    const bool edge_x = gx % cells == 0; const bool edge_z = gz % cells == 0;
    std::vector<std::pair<TerrainPageCoord, std::uint32_t>> result;
    for (int oz = 0; oz <= (edge_z ? 1 : 0); ++oz) for (int ox = 0; ox <= (edge_x ? 1 : 0); ++ox) {
        const auto page_x = px - ox; const auto page_z = pz - oz;
        if (page_x < std::numeric_limits<std::int32_t>::min() || page_x > std::numeric_limits<std::int32_t>::max() ||
            page_z < std::numeric_limits<std::int32_t>::min() || page_z > std::numeric_limits<std::int32_t>::max()) continue;
        const auto local_x = static_cast<std::uint32_t>(gx - page_x * cells);
        const auto local_z = static_cast<std::uint32_t>(gz - page_z * cells);
        result.push_back({{static_cast<std::int32_t>(page_x), static_cast<std::int32_t>(page_z)}, local_z * resolution + local_x});
    }
    return result;
}
}

TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush) {
    TerrainEditResult result{};
    if (!std::isfinite(brush.center_x) || !std::isfinite(brush.center_z) || !std::isfinite(brush.radius) ||
        brush.radius <= 0.0 || !std::isfinite(brush.strength) || !std::isfinite(brush.target_height) ||
        (brush.operation != TerrainEditOperation::RaiseLower && brush.operation != TerrainEditOperation::Flatten &&
            brush.operation != TerrainEditOperation::Smooth)) {
        result.error = "invalid terrain brush"; return result;
    }
    const auto spacing = terrain.config().sample_spacing;
    const double raw_minimum_x = std::ceil((brush.center_x - brush.radius) / spacing);
    const double raw_maximum_x = std::floor((brush.center_x + brush.radius) / spacing);
    const double raw_minimum_z = std::ceil((brush.center_z - brush.radius) / spacing);
    const double raw_maximum_z = std::floor((brush.center_z + brush.radius) / spacing);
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
    std::unordered_set<TerrainPageCoord, TerrainPageCoordHash> initially_resident;
    for (const auto* page : terrain.resident_pages()) initially_resident.insert(page->coord);
    std::unordered_map<SampleAddress, UndoEntry, SampleAddressHash> journal;
    std::unordered_map<TerrainPageCoord, PageState, TerrainPageCoordHash> page_states;
    const auto read_global = [&](std::int64_t gx, std::int64_t gz) {
        const auto address = owners(gx, gz, terrain.config().resolution).front();
        return terrain.ensure_resident(address.first).heights[address.second];
    };
    const auto mutation_start = std::chrono::steady_clock::now();
    for (std::int64_t gz = minimum_z; gz <= maximum_z; ++gz) for (std::int64_t gx = minimum_x; gx <= maximum_x; ++gx) {
        const double world_x = static_cast<double>(gx) * spacing;
        const double world_z = static_cast<double>(gz) * spacing;
        const double distance = std::hypot(world_x - brush.center_x, world_z - brush.center_z);
        if (distance > brush.radius) continue;
        const float old_value = read_global(gx, gz);
        const double weight = weight_for(brush, distance);
        double new_value = old_value;
        if (brush.operation == TerrainEditOperation::RaiseLower) new_value += brush.strength * weight;
        else if (brush.operation == TerrainEditOperation::Flatten) {
            new_value += (brush.target_height - new_value) * std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
        } else {
            double average = 0.0;
            for (std::int64_t nz = -1; nz <= 1; ++nz) for (std::int64_t nx = -1; nx <= 1; ++nx) average += read_global(gx + nx, gz + nz);
            average /= 9.0;
            new_value += (average - new_value) * std::clamp(std::abs(brush.strength), 0.0, 1.0) * weight;
        }
        const float stored = static_cast<float>(new_value);
        if (stored == old_value) continue;
        for (const auto [coord, index] : owners(gx, gz, terrain.config().resolution)) {
            auto& page = terrain.ensure_resident(coord);
            page_states.try_emplace(coord, PageState{page.version, page.dirty, page.edited});
            const SampleAddress key{coord, index};
            const auto [entry, inserted] = journal.try_emplace(key, UndoEntry{key, page.heights[index], stored});
            if (!inserted) entry->second.new_value = stored;
        }
    }
    for (const auto& [key, entry] : journal) terrain.ensure_resident(key.page).heights[key.index] = entry.new_value;
    for (const auto& [coord, state] : page_states) {
        auto& page = terrain.ensure_resident(coord); page.version = state.version + 1U; page.dirty = true; page.edited = true;
    }
    result.mutation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mutation_start).count();
    const auto validation_start = std::chrono::steady_clock::now();
    bool valid = !journal.empty();
    const auto resolution = terrain.config().resolution;
    for (const auto& [coord, state] : page_states) {
        (void)state;
        const auto& page = terrain.ensure_resident(coord); valid = valid && page.validate();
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
        for (const auto& [key, entry] : journal) terrain.ensure_resident(key.page).heights[key.index] = entry.old_value;
        for (const auto& [coord, state] : page_states) {
            auto& page = terrain.ensure_resident(coord); page.version = state.version; page.dirty = state.dirty; page.edited = state.edited;
        }
        std::vector<TerrainPageCoord> generated;
        for (const auto* page : terrain.resident_pages()) if (!initially_resident.contains(page->coord)) generated.push_back(page->coord);
        for (const auto coord : generated) terrain.release(coord);
        result.error = journal.empty() ? "terrain brush changed no samples" : "terrain edit validation failed and was rolled back";
        return result;
    }
    result.success = true;
    result.changed_samples = journal.size();
    result.rollback_bytes = journal.size() * sizeof(UndoEntry) + page_states.size() * sizeof(PageState);
    result.changed_pages.reserve(page_states.size());
    for (const auto& [coord, state] : page_states) { (void)state; result.changed_pages.push_back(coord); }
    std::sort(result.changed_pages.begin(), result.changed_pages.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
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
