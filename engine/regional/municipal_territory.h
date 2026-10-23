#pragma once

#include "engine/regional/regional_system.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::regional {

// One painted administrative cell. Cell (x, z) covers world
// [x * size, (x + 1) * size) x [z * size, (z + 1) * size).
struct TerritoryCell {
    std::int32_t x = 0;
    std::int32_t z = 0;
    MunicipalityId municipality = 0;
    friend bool operator==(const TerritoryCell&, const TerritoryCell&) = default;
};

struct TerritoryPersistentState {
    double cell_size = 32.0;
    std::vector<TerritoryCell> cells; // sorted by (z, x); painted cells only
};

// Where a municipality's name is drawn: the painted cell nearest the
// centroid, so a label stays inside L- or ring-shaped territory.
struct TerritoryLabel {
    MunicipalityId municipality = 0;
    double x = 0.0;
    double z = 0.0;
    std::size_t cells = 0;
};

// Player-painted municipal territory on a fixed world grid. Simulation chunks
// range from 128 m to several kilometres, far too coarse for a district
// brush, so ownership is painted here and parcels/chunks derive from it.
// Unpainted ground belongs to the default municipality and is not stored.
class MunicipalTerritory {
public:
    static constexpr double DefaultCellSize = 32.0;
    static constexpr double MinimumCellSize = 4.0;
    static constexpr double MaximumCellSize = 1024.0;
    static constexpr double MaximumBrushRadius = 512.0;
    static constexpr std::size_t MaximumCells = 4'000'000U;

    explicit MunicipalTerritory(double cell_size = DefaultCellSize) noexcept;

    [[nodiscard]] double cell_size() const noexcept { return cell_size_; }
    [[nodiscard]] std::size_t size() const noexcept { return cells_.size(); }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] bool empty() const noexcept { return cells_.empty(); }

    // Owner of the cell containing (x, z); `fallback` for unpainted ground.
    [[nodiscard]] MunicipalityId owner_at(double x, double z, MunicipalityId fallback) const noexcept;
    [[nodiscard]] MunicipalityId cell_owner(std::int32_t x, std::int32_t z) const noexcept;

    // Paints every cell whose centre lies within `radius` of segment a-b.
    // Municipality 0 erases back to the default. Cells that change are
    // appended to `previous` with their old owner (0 = unpainted) for undo.
    std::size_t paint_segment(double ax, double az, double bx, double bz, double radius,
        MunicipalityId municipality, std::vector<TerritoryCell>* previous = nullptr);
    // Writes cells back verbatim (owner 0 erases); used to undo a stroke.
    std::size_t restore_cells(std::span<const TerritoryCell> cells);
    // Moves every cell of `from` to `to` (0 erases). Returns cells changed.
    std::size_t reassign(MunicipalityId from, MunicipalityId to);

    [[nodiscard]] std::size_t cell_count(MunicipalityId municipality) const noexcept;
    [[nodiscard]] std::vector<TerritoryCell> cells() const;
    [[nodiscard]] std::vector<TerritoryLabel> labels() const;

    [[nodiscard]] TerritoryPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const TerritoryPersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] static std::uint64_t key(std::int32_t x, std::int32_t z) noexcept;
    [[nodiscard]] static TerritoryCell unpack(std::uint64_t key, MunicipalityId municipality) noexcept;
    bool write(std::int32_t x, std::int32_t z, MunicipalityId municipality,
        std::vector<TerritoryCell>* previous);

    double cell_size_ = DefaultCellSize;
    std::unordered_map<std::uint64_t, MunicipalityId> cells_;
    std::uint64_t revision_ = 0;
};

} // namespace metroplex::regional
