#include "engine/regional/municipal_territory.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace metroplex::regional {
namespace {
// Cell indices stay well inside int32 so x * size never overflows a double's
// exact integer range and negative coordinates keep their own cells.
constexpr double MaximumCellIndex = 1'073'741'823.0;

bool valid_coordinate(double value, double cell_size) noexcept {
    return std::isfinite(value) && std::abs(value / cell_size) < MaximumCellIndex;
}

bool cell_order(const TerritoryCell& a, const TerritoryCell& b) noexcept {
    return a.z != b.z ? a.z < b.z : a.x < b.x;
}
} // namespace

MunicipalTerritory::MunicipalTerritory(double cell_size) noexcept
    : cell_size_(std::isfinite(cell_size) ?
        std::clamp(cell_size, MinimumCellSize, MaximumCellSize) : DefaultCellSize) {}

std::uint64_t MunicipalTerritory::key(std::int32_t x, std::int32_t z) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) << 32U) |
        static_cast<std::uint32_t>(x);
}

TerritoryCell MunicipalTerritory::unpack(std::uint64_t key, MunicipalityId municipality) noexcept {
    return {static_cast<std::int32_t>(static_cast<std::uint32_t>(key & 0xFFFF'FFFFULL)),
        static_cast<std::int32_t>(static_cast<std::uint32_t>(key >> 32U)), municipality};
}

MunicipalityId MunicipalTerritory::cell_owner(std::int32_t x, std::int32_t z) const noexcept {
    const auto found = cells_.find(key(x, z));
    return found == cells_.end() ? 0U : found->second;
}

MunicipalityId MunicipalTerritory::owner_at(double x, double z, MunicipalityId fallback) const noexcept {
    if (cells_.empty() || !valid_coordinate(x, cell_size_) || !valid_coordinate(z, cell_size_)) return fallback;
    const auto owner = cell_owner(static_cast<std::int32_t>(std::floor(x / cell_size_)),
        static_cast<std::int32_t>(std::floor(z / cell_size_)));
    return owner == 0U ? fallback : owner;
}

bool MunicipalTerritory::write(std::int32_t x, std::int32_t z, MunicipalityId municipality,
    std::vector<TerritoryCell>* previous) {
    const auto cell = key(x, z);
    const auto found = cells_.find(cell);
    const auto old = found == cells_.end() ? 0U : found->second;
    if (old == municipality) return false;
    if (municipality == 0U) cells_.erase(found);
    else if (found != cells_.end()) found->second = municipality;
    else if (cells_.size() >= MaximumCells) return false;
    else cells_.emplace(cell, municipality);
    if (previous) previous->push_back({x, z, old});
    return true;
}

std::size_t MunicipalTerritory::paint_segment(double ax, double az, double bx, double bz, double radius,
    MunicipalityId municipality, std::vector<TerritoryCell>* previous) {
    if (!std::isfinite(radius) || !valid_coordinate(ax, cell_size_) || !valid_coordinate(az, cell_size_) ||
        !valid_coordinate(bx, cell_size_) || !valid_coordinate(bz, cell_size_)) return 0U;
    // At least the cell under the cursor is always painted.
    radius = std::clamp(radius, cell_size_ * 0.5, MaximumBrushRadius);
    const auto first = [&](double value) { return static_cast<std::int32_t>(std::floor(value / cell_size_)); };
    const auto x0 = first(std::min(ax, bx) - radius), x1 = first(std::max(ax, bx) + radius);
    const auto z0 = first(std::min(az, bz) - radius), z1 = first(std::max(az, bz) + radius);
    const double dx = bx - ax, dz = bz - az, length_squared = dx * dx + dz * dz;
    std::size_t changed = 0U;
    for (auto z = z0; z <= z1; ++z) {
        for (auto x = x0; x <= x1; ++x) {
            const double cx = (static_cast<double>(x) + 0.5) * cell_size_;
            const double cz = (static_cast<double>(z) + 0.5) * cell_size_;
            const double t = length_squared > 0.0 ?
                std::clamp(((cx - ax) * dx + (cz - az) * dz) / length_squared, 0.0, 1.0) : 0.0;
            const double px = ax + dx * t - cx, pz = az + dz * t - cz;
            // The cell under each brush end point is always included, even
            // when the radius is half a cell and the centre is just outside.
            const bool under_end = (x == first(ax) && z == first(az)) || (x == first(bx) && z == first(bz));
            if ((px * px + pz * pz <= radius * radius || under_end) && write(x, z, municipality, previous)) ++changed;
        }
    }
    if (changed != 0U) ++revision_;
    return changed;
}

std::size_t MunicipalTerritory::restore_cells(std::span<const TerritoryCell> cells) {
    std::size_t changed = 0U;
    // Undo lists may name a cell more than once; the earliest entry is the
    // value before the stroke, so apply in reverse.
    for (auto it = cells.rbegin(); it != cells.rend(); ++it)
        if (write(it->x, it->z, it->municipality, nullptr)) ++changed;
    if (changed != 0U) ++revision_;
    return changed;
}

std::size_t MunicipalTerritory::reassign(MunicipalityId from, MunicipalityId to) {
    if (from == 0U || from == to) return 0U;
    std::size_t changed = 0U;
    for (auto it = cells_.begin(); it != cells_.end();) {
        if (it->second != from) { ++it; continue; }
        ++changed;
        if (to == 0U) it = cells_.erase(it);
        else { it->second = to; ++it; }
    }
    if (changed != 0U) ++revision_;
    return changed;
}

std::size_t MunicipalTerritory::cell_count(MunicipalityId municipality) const noexcept {
    return static_cast<std::size_t>(std::count_if(cells_.begin(), cells_.end(),
        [municipality](const auto& value) { return value.second == municipality; }));
}

std::vector<TerritoryCell> MunicipalTerritory::cells() const {
    std::vector<TerritoryCell> result;
    result.reserve(cells_.size());
    for (const auto& [cell, municipality] : cells_) result.push_back(unpack(cell, municipality));
    std::sort(result.begin(), result.end(), cell_order);
    return result;
}

std::vector<TerritoryLabel> MunicipalTerritory::labels() const {
    struct Sum { double x = 0.0, z = 0.0; std::size_t cells = 0; };
    std::map<MunicipalityId, Sum> sums;
    const auto sorted = cells();
    for (const auto& cell : sorted) {
        auto& sum = sums[cell.municipality];
        sum.x += cell.x + 0.5; sum.z += cell.z + 0.5; ++sum.cells;
    }
    std::map<MunicipalityId, std::pair<double, TerritoryCell>> nearest;
    for (const auto& cell : sorted) {
        const auto& sum = sums[cell.municipality];
        const double dx = cell.x + 0.5 - sum.x / sum.cells, dz = cell.z + 0.5 - sum.z / sum.cells;
        const double distance = dx * dx + dz * dz;
        const auto found = nearest.find(cell.municipality);
        if (found == nearest.end() || distance < found->second.first)
            nearest[cell.municipality] = {distance, cell};
    }
    std::vector<TerritoryLabel> result;
    result.reserve(nearest.size());
    for (const auto& [municipality, entry] : nearest)
        result.push_back({municipality, (entry.second.x + 0.5) * cell_size_,
            (entry.second.z + 0.5) * cell_size_, sums[municipality].cells});
    return result;
}

TerritoryPersistentState MunicipalTerritory::capture_persistent_state() const {
    return {cell_size_, cells()};
}

bool MunicipalTerritory::restore_persistent_state(const TerritoryPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error) *error = message; return false; };
    if (!std::isfinite(state.cell_size) || state.cell_size < MinimumCellSize || state.cell_size > MaximumCellSize)
        return fail("territory cell size is invalid");
    if (state.cells.size() > MaximumCells) return fail("territory has too many cells");
    std::unordered_map<std::uint64_t, MunicipalityId> candidate;
    candidate.reserve(state.cells.size());
    for (const auto& cell : state.cells) {
        if (cell.municipality == 0U) return fail("territory cell has no municipality");
        if (std::abs(static_cast<double>(cell.x)) >= MaximumCellIndex ||
            std::abs(static_cast<double>(cell.z)) >= MaximumCellIndex) return fail("territory cell is out of range");
        if (!candidate.emplace(key(cell.x, cell.z), cell.municipality).second)
            return fail("territory cell is duplicated");
    }
    cell_size_ = state.cell_size;
    cells_ = std::move(candidate);
    ++revision_;
    return true;
}

} // namespace metroplex::regional
