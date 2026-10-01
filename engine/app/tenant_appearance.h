#pragma once
#include "engine/building/parcel_building.h"
#include "engine/economy/aggregate_economy.h"
#include <algorithm>

namespace metroplex::app {
// Exterior identity follows the largest occupied business floor allocation.
// The economic tenant record remains the saved source of truth.
[[nodiscard]] inline building::TenantAppearance tenant_appearance(
    const economy::BuildingTenantState* tenants) noexcept {
    using I = economy::FirmIndustry;
    using A = building::TenantAppearance;
    if (!tenants) return A::Unspecified;
    const auto dominant = std::max_element(tenants->floor_area.begin(), tenants->floor_area.end());
    if (dominant == tenants->floor_area.end() || *dominant <= 0.0) return A::Unspecified;
    switch (static_cast<I>(std::distance(tenants->floor_area.begin(), dominant))) {
    case I::Retail: case I::GpuRetail: return A::Retail;
    case I::FoodServices: return A::Dining;
    case I::PrivateHealthcare: return A::Medical;
    case I::PrivateEducation: return A::Education;
    case I::Tourism: return A::Hospitality;
    case I::Logistics: return A::Logistics;
    case I::ResourceExtraction: case I::HeavyIndustry: case I::GpuComponents:
    case I::GpuManufacturing: case I::PrivateWaste: case I::PrivateWater:
    case I::PrivateSanitation: return A::Industrial;
    default: return A::Office;
    }
}
} // namespace metroplex::app
