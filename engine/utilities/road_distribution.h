#pragma once
#include "engine/transport/road_network_source.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/building/parcel_building.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::utilities {
// Saved ownership of generated network records. Never infer ownership from
// coordinates: an automatic attachment and a player pipe may overlap.
struct RoadDistributionState {
    bool enabled = false;
    bool import_enabled = false;
    std::uint64_t import_node = 0;
    std::array<std::uint64_t, 4> import_sources{};
    std::vector<std::uint64_t> generated_nodes;
    std::array<std::vector<std::uint64_t>, 3> generated_edges; // power, water, sewage
};
inline constexpr double starter_import_capacity = 600.0;
inline constexpr double starter_import_monthly_fee = 150.0;

struct RoadUtilityDistrict {
    std::uint64_t id = 0;
    transport::RoadWorldPosition anchor{};
    std::vector<std::uint64_t> roads;
};
class RoadDistributionLayout {
public:
    void rebuild(const transport::RoadNetworkSource& source);
    const std::vector<RoadUtilityDistrict>& districts() const noexcept { return districts_; }
    std::size_t district_for(std::uint64_t road) const noexcept {
        const auto found = lookup_.find(road);
        return found == lookup_.end() ? districts_.size() : found->second;
    }
private:
    std::vector<RoadUtilityDistrict> districts_;
    std::unordered_map<std::uint64_t, std::size_t> lookup_;
};
struct DistrictDiagnostic {
    std::uint64_t id = 0;
    std::array<double, 3> demand{};
    std::array<double, 3> supplied{};
};
std::vector<DistrictDiagnostic> district_diagnostics(const RoadDistributionLayout&,
    const RoadDistributionState&, const power::PowerNetwork&,
    const water::WaterNetwork&, const water::SewageNetwork&);
DemandDistribution road_demand_distribution(const RoadDistributionLayout&, const RoadDistributionState&,
    const building::ParcelBuildingSystem&, const world::ChunkWorld&);
std::unordered_map<std::uint64_t,std::uint8_t> road_distribution_access(
    const RoadDistributionLayout&, const RoadDistributionState&, const power::PowerNetwork&,
    const water::WaterNetwork&, const water::SewageNetwork&, const world::ChunkWorld&);
std::unordered_map<std::uint64_t,std::array<double,3>> road_distribution_rates(
    const RoadDistributionLayout&, const std::vector<DistrictDiagnostic>&);
std::unordered_map<std::uint64_t,std::array<double,3>> road_distribution_rates(
    const RoadDistributionLayout&, const RoadDistributionState&, const power::PowerNetwork&,
    const water::WaterNetwork&, const water::SewageNetwork&);
} // namespace metroplex::utilities
