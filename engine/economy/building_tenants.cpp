#include "engine/economy/aggregate_economy.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace metroplex::economy {
namespace {
constexpr std::array<double, FirmSectorCount> FloorPerWorker{32.0, 55.0, 38.0};
std::size_t use_for_sector(FirmSector sector) noexcept {
    return sector == FirmSector::Commercial ? 1U :
        sector == FirmSector::Industrial ? 2U : 4U;
}
bool has_valid_floor(const BuildingTenantInput& building,
    std::size_t chunk_count) noexcept {
    if (building.building_id == 0U || building.chunk_index >= chunk_count ||
        !std::isfinite(building.floor_area) || building.floor_area <= 0.0)
        return false;
    double shares = 0.0;
    for (const auto value : building.use_shares) {
        if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        shares += value;
    }
    return shares <= 1.000001;
}
bool profitable_private_tenant(FirmIndustry industry,
    const FirmAggregateState& firm) noexcept {
    if (industry == FirmIndustry::PrivateHealthcare ||
        industry == FirmIndustry::PrivateEducation)
        return firm.profitability > 0.0;
    return true;
}
} // namespace

std::vector<BuildingTenantState> allocate_building_tenants(
    std::span<const BuildingTenantInput> buildings,
    std::span<const EconomyChunkState> chunks) {
    std::vector<BuildingTenantInput> sorted;
    sorted.reserve(buildings.size());
    for (const auto& building : buildings)
        if (has_valid_floor(building, chunks.size())) sorted.push_back(building);
    std::sort(sorted.begin(), sorted.end(), [](const auto& left, const auto& right) {
        return left.building_id < right.building_id;
    });
    sorted.erase(std::unique(sorted.begin(), sorted.end(), [](const auto& left,
        const auto& right) { return left.building_id == right.building_id; }),
        sorted.end());
    std::vector<std::array<double, FirmSectorCount>> floors(chunks.size());
    for (const auto& building : sorted)
        for (std::size_t sector = 0; sector < FirmSectorCount; ++sector)
            floors[building.chunk_index][sector] += building.floor_area *
                building.use_shares[use_for_sector(static_cast<FirmSector>(sector))];
    std::vector<std::array<double, FirmIndustryCount>> target(chunks.size());
    std::vector<std::array<double, FirmSectorCount>> desired(chunks.size());
    for (std::size_t chunk = 0; chunk < chunks.size(); ++chunk)
        for (std::size_t industry = 0; industry < FirmIndustryCount; ++industry) {
            const auto& firm = chunks[chunk].firms[industry];
            if (!profitable_private_tenant(static_cast<FirmIndustry>(industry), firm))
                continue;
            const auto sector = static_cast<std::size_t>(firm.sector);
            if (sector >= FirmSectorCount) continue;
            target[chunk][industry] = std::max(0.0, firm.jobs_filled) *
                FloorPerWorker[sector];
            desired[chunk][sector] += target[chunk][industry];
        }
    std::vector<BuildingTenantState> result;
    result.reserve(sorted.size());
    for (const auto& building : sorted) {
        BuildingTenantState tenant{};
        tenant.building_id = building.building_id;
        tenant.chunk_index = building.chunk_index;
        tenant.residential_floor_area = building.floor_area * building.use_shares[0];
        auto business_floor = 0.0;
        auto occupied_floor = 0.0;
        for (std::size_t sector = 0; sector < FirmSectorCount; ++sector)
            business_floor += building.floor_area *
                building.use_shares[use_for_sector(static_cast<FirmSector>(sector))];
        for (std::size_t industry = 0; industry < FirmIndustryCount; ++industry) {
            const auto& firm = chunks[building.chunk_index].firms[industry];
            const auto sector = static_cast<std::size_t>(firm.sector);
            if (sector >= FirmSectorCount || target[building.chunk_index][industry] <= 0.0)
                continue;
            const auto total_floor = floors[building.chunk_index][sector];
            const auto total_desired = desired[building.chunk_index][sector];
            if (total_floor <= 0.0 || total_desired <= 0.0) continue;
            const auto realized_share = std::min(1.0, total_floor / total_desired);
            const auto building_share = building.floor_area *
                building.use_shares[use_for_sector(firm.sector)] / total_floor;
            const auto contribution = target[building.chunk_index][industry] *
                realized_share * building_share;
            tenant.floor_area[industry] = contribution;
            tenant.employment[industry] = std::max(0.0, firm.jobs_filled) *
                realized_share * building_share;
            tenant.revenue[industry] = std::max(0.0, firm.revenue) *
                realized_share * building_share;
            occupied_floor += contribution;
        }
        tenant.vacant_business_floor_area = std::max(0.0,
            business_floor - occupied_floor);
        result.push_back(tenant);
    }
    return result;
}

} // namespace metroplex::economy
