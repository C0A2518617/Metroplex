#include "engine/building/parcel_building.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <atomic>
#include <optional>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>
#include <unordered_set>

namespace metroplex::building {
namespace {
constexpr std::uint64_t Offset = 1469598103934665603ULL;
constexpr std::uint64_t Prime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { return (hash ^ value) * Prime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
std::uint64_t splitmix64(std::uint64_t value) noexcept { value += 0x9E3779B97F4A7C15ULL; value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL; value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL; return value ^ (value >> 31U); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
double administrative_utility_ratio(const ParcelDevelopmentInput& input) noexcept {
    return std::isfinite(input.administrative_utility_ratio) ?
        std::clamp(input.administrative_utility_ratio, 0.0, 1.0) : 0.0;
}
auto capacity_key(const BuildingEntity& building) noexcept {
    const bool completed = building.lifecycle != BuildingLifecycleState::UnderConstruction &&
        building.lifecycle != BuildingLifecycleState::Demolished && building.condition > 0.0;
    const bool employment = completed && building.lifecycle != BuildingLifecycleState::Abandoned;
    // The public legacy job-capacity projection also counts condition-zero
    // buildings. Its presentation cache must observe those changes too.
    const bool reported_employment = building.lifecycle != BuildingLifecycleState::UnderConstruction &&
        building.lifecycle != BuildingLifecycleState::Abandoned && building.lifecycle != BuildingLifecycleState::Demolished;
    return std::tuple{completed, employment,
        building.residential_capacity > 0.0 && building.lifecycle != BuildingLifecycleState::Demolished,
        completed ? bits(building.residential_capacity) : 0U,
        employment ? bits(building.commercial_capacity) : 0U,
        employment ? bits(building.industrial_capacity) : 0U,
        employment ? bits(building.office_capacity) : 0U,
        reported_employment,
        reported_employment ? bits(building.commercial_capacity) : 0U,
        reported_employment ? bits(building.industrial_capacity) : 0U,
        reported_employment ? bits(building.office_capacity) : 0U};
}
auto spatial_key(const BuildingEntity& building) noexcept {
    return std::tuple{building.asset_id, building.land_use, building.development_level,
        building.floor_count, bits(building.floor_area), building.lifecycle, building.variation_seed};
}
std::uint8_t body_condition_band(const BuildingEntity& building) noexcept {
    if (building.lifecycle == BuildingLifecycleState::Abandoned) {
        if (building.condition <= 0.0) return 4U;
        return building.condition < 0.08 ? 3U : 2U;
    }
    return (building.lifecycle == BuildingLifecycleState::Declining || building.condition < 0.55) ? 1U : 0U;
}
auto body_key(const BuildingEntity& building) noexcept {
    return std::tuple{building.asset_id, building.land_use, building.development_level,
        building.floor_count, bits(building.floor_area), building.lifecycle, building.variation_seed,
        building.construction_started_tick, building.construction_duration, body_condition_band(building)};
}
bool valid_parcel_record(const ParcelRecord& parcel, std::size_t chunk_count, double minimum_area,
    const BuildingAssetBinding* binding = nullptr) noexcept {
    // Preset exceptions can only lower the minimum. Ordinary lots need none
    // of the asset UUID/footprint work, and still receive every check below.
    if (parcel.area < minimum_area) {
    // Explicit compact preset only. Its vacant demolition remnant must remain
    // loadable/undoable; natural development still applies config.minimum_area.
    const bool compact = parcel.footprint.width == 8.2 && parcel.footprint.depth == 8.2 &&
        std::abs(parcel.area - 8.2 * 8.2) < 1e-8 && parcel.land_use == BuildingUse::Residential &&
        (parcel.building.id == 0 || (binding && binding->player_placed &&
         binding->revision.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL + 44ULL) &&
         binding->scale == 1.F && binding->offset_x == -1.15F && binding->offset_z == .4F));
    if (compact) minimum_area = std::min(minimum_area, 8.2 * 8.2);
    const bool piloti = parcel.footprint.width == assets::piloti_house::lot_width &&
        parcel.footprint.depth == assets::piloti_house::lot_depth &&
        std::abs(parcel.area-assets::piloti_house::lot_width*assets::piloti_house::lot_depth)<1e-8 &&
        parcel.land_use == BuildingUse::Residential &&
        (parcel.building.id==0 || (binding && binding->player_placed &&
            binding->revision.id==assets::piloti_house::id() && binding->scale==1.F &&
            binding->offset_x==0.F && binding->offset_z==0.F));
    if(piloti)minimum_area=std::min(minimum_area,assets::piloti_house::lot_width*assets::piloti_house::lot_depth);
    for(std::size_t i=0;i<assets::photo_building_sites::indices.size();++i) {
        const auto size=assets::photo_building_sites::footprints[i];
        const auto id=assets::make_test_asset_uuid(0x47524F5741424C45ULL+assets::photo_building_sites::indices[i]);
        const auto site_use=assets::photo_building_sites::use(static_cast<int>(assets::photo_building_sites::indices[i]));
        const bool photo=parcel.footprint.width==size[0] && parcel.footprint.depth==size[1] &&
            std::abs(parcel.area-size[0]*size[1])<1e-8 &&
            parcel.land_use==(site_use==assets::GrowableBuildingUse::Industrial?BuildingUse::Industrial:
                site_use==assets::GrowableBuildingUse::Commercial?BuildingUse::Commercial:
                site_use==assets::GrowableBuildingUse::Office?BuildingUse::Office:BuildingUse::Residential) &&
            (parcel.building.id==0 || (binding && binding->player_placed &&
                binding->revision.id==id && binding->revision.revision>=assets::photo_building_sites::minimum_revision(static_cast<int>(assets::photo_building_sites::indices[i])) && binding->scale==1.F &&
                binding->offset_x==0.F && binding->offset_z==0.F));
        if(photo)minimum_area=std::min(minimum_area,size[0]*size[1]);
    }
    }
    return parcel.id != 0U && parcel.generation != 0U && parcel.chunk_index < chunk_count && parcel.municipality != 0U &&
        finite_nonnegative(parcel.area) && parcel.area >= minimum_area &&
        finite_nonnegative(parcel.road_access) && parcel.road_access <= 1.0 &&
        finite_nonnegative(parcel.terrain_suitability) && parcel.terrain_suitability <= 1.0 &&
        finite_nonnegative(parcel.water_exclusion) && parcel.water_exclusion <= 1.0 &&
        static_cast<std::uint8_t>(parcel.land_use) < BuildingUseCount &&
        static_cast<std::uint8_t>(parcel.development_state) <= static_cast<std::uint8_t>(ParcelDevelopmentState::Demolished) &&
        parcel.maximum_density <= DevelopmentDensity::High;
}
bool valid_building_record(const BuildingEntity& building) noexcept {
    if (building.id == 0U || building.generation == 0U || building.parcel.id == 0U || building.asset_id == 0U || building.municipality == 0U ||
        building.floor_count == 0U || !finite_nonnegative(building.floor_area) || building.floor_area <= 0.0 || static_cast<std::uint8_t>(building.land_use) >= BuildingUseCount ||
        static_cast<std::uint8_t>(building.development_level) > static_cast<std::uint8_t>(DevelopmentDensity::High) || static_cast<std::uint8_t>(building.lifecycle) > static_cast<std::uint8_t>(BuildingLifecycleState::Demolished) ||
        !finite_nonnegative(building.condition) || building.condition > 1.0 || !finite_nonnegative(building.residential_capacity) || !finite_nonnegative(building.commercial_capacity) ||
        !finite_nonnegative(building.industrial_capacity) || !finite_nonnegative(building.employment_capacity) || !finite_nonnegative(building.residential_occupancy) ||
        !finite_nonnegative(building.commercial_occupancy) || !finite_nonnegative(building.industrial_occupancy) || !finite_nonnegative(building.employment_occupancy) ||
        building.residential_occupancy > building.residential_capacity + 1.0e-6 || building.commercial_occupancy > building.commercial_capacity + 1.0e-6 ||
        building.industrial_occupancy > building.industrial_capacity + 1.0e-6 || building.employment_occupancy > building.employment_capacity + 1.0e-6) return false;
    double share = 0.0;
    for (const auto value : building.use_shares) {
        if (!finite_nonnegative(value) || value > 1.0) return false;
        share += value;
    }
    return std::abs(share - 1.0) <= 1.0e-6 &&
        (!building.external_bootstrap_financed ||
            (finite_nonnegative(building.construction_cost) &&
             building.construction_cost > 0.0));
}
double healthy_committed_vacancy(BuildingUse use) noexcept {
    switch (use) {
    case BuildingUse::Residential: return 0.18;
    case BuildingUse::Commercial: return 0.16;
    case BuildingUse::Industrial: return 0.20;
    case BuildingUse::Mixed: return 0.16;
    case BuildingUse::Office: return 0.16;
    default: return 0.16;
    }
}
double development_intensity(const ParcelDevelopmentInput& input, BuildingUse use) noexcept {
    const double demand = std::clamp(input.demand[static_cast<std::size_t>(use)], 0.0, 1.0);
    return std::clamp(input.land_value_for(use) * 0.35 + input.accessibility * 0.30 +
        demand * 0.25 + input.rail_accessibility * 0.15, 0.0, 1.0);
}
bool committed_market_can_expand(const ParcelDevelopmentInput& input,
    BuildingUse use) noexcept {
    if (use == BuildingUse::Mixed) {
        return committed_market_can_expand(input, BuildingUse::Residential) &&
            (committed_market_can_expand(input, BuildingUse::Commercial) ||
                committed_market_can_expand(input, BuildingUse::Industrial) ||
                committed_market_can_expand(input, BuildingUse::Office));
    }
    const auto index = static_cast<std::size_t>(use);
    if (index >= BuildingUseCount || input.committed_capacity[index] <= 0.0)
        return true;
    return std::clamp(input.committed_vacancy[index], 0.0, 1.0) <=
        healthy_committed_vacancy(use);
}
double rectangular_orientation_delta(double left, double right) noexcept {
    constexpr double pi = 3.14159265358979323846;
    // A rectangular lot occupies the same ground after a half turn. Treat that
    // as the same parcel so a frontage-direction migration can rotate an
    // occupied building instead of producing a second overlapping parcel.
    return std::abs(std::remainder(left - right, pi));
}
} // namespace

std::uint64_t physical_residential_dwelling_units(const ParcelFootprint& footprint,
    std::uint16_t floors, double residential_share) noexcept {
    if (!std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
        footprint.width <= 0.0 || footprint.depth <= 0.0 || floors == 0U ||
        !std::isfinite(residential_share) || residential_share <= 0.0) return 0U;
    residential_share = std::min(1.0, residential_share);
    if (floors <= 3U && footprint.width <= 10.5 && footprint.depth <= 13.1) return 1U;
    const double raw_units = floors <= 3U ?
        std::floor(footprint.width / 5.5 * residential_share) :
        std::max(1.0, std::floor(footprint.width * footprint.depth * .72 *
            residential_share / 65.0)) * floors;
    if (raw_units >= static_cast<double>(std::numeric_limits<std::uint64_t>::max()))
        return std::numeric_limits<std::uint64_t>::max();
    return std::max<std::uint64_t>(1U, static_cast<std::uint64_t>(raw_units));
}

bool parcel_footprints_overlap(const ParcelFootprint& left,
    const ParcelFootprint& right) noexcept {
    const auto left_x = std::array{std::cos(left.rotation), std::sin(left.rotation)};
    const auto left_z = std::array{-std::sin(left.rotation), std::cos(left.rotation)};
    const auto right_x = std::array{std::cos(right.rotation), std::sin(right.rotation)};
    const auto right_z = std::array{-std::sin(right.rotation), std::cos(right.rotation)};
    const auto delta = std::array{right.center_x - left.center_x,
        right.center_z - left.center_z};
    const std::array axes{left_x, left_z, right_x, right_z};
    for (const auto& axis : axes) {
        const auto left_radius = std::abs(left_x[0] * axis[0] + left_x[1] * axis[1]) *
                left.width * 0.5 +
            std::abs(left_z[0] * axis[0] + left_z[1] * axis[1]) * left.depth * 0.5;
        const auto right_radius = std::abs(right_x[0] * axis[0] + right_x[1] * axis[1]) *
                right.width * 0.5 +
            std::abs(right_z[0] * axis[0] + right_z[1] * axis[1]) * right.depth * 0.5;
        const auto separation = std::abs(delta[0] * axis[0] + delta[1] * axis[1]);
        // Edge touching is legal; only suppress candidates that occupy the
        // interior of an already-developed legacy parcel.
        if (separation >= left_radius + right_radius - 1.0e-5) return false;
    }
    return true;
}

bool parcel_footprint_intersects_segment(const ParcelFootprint& footprint,
    double first_x, double first_z, double second_x, double second_z,
    double expansion) noexcept {
    if (!std::isfinite(first_x) || !std::isfinite(first_z) ||
        !std::isfinite(second_x) || !std::isfinite(second_z) ||
        !std::isfinite(expansion) || expansion < 0.0 ||
        !std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
        !std::isfinite(footprint.rotation) || footprint.width < 0.0 ||
        footprint.depth < 0.0) return false;

    const double cosine = std::cos(footprint.rotation);
    const double sine = std::sin(footprint.rotation);
    const auto local = [&](double x, double z) {
        const double dx = x - footprint.center_x;
        const double dz = z - footprint.center_z;
        return std::array<double, 2U>{dx * cosine + dz * sine,
            -dx * sine + dz * cosine};
    };
    const auto first = local(first_x, first_z);
    const auto second = local(second_x, second_z);
    const double dx = second[0] - first[0];
    const double dz = second[1] - first[1];
    const double half_x = footprint.width * 0.5 + expansion;
    const double half_z = footprint.depth * 0.5 + expansion;
    double minimum = 0.0;
    double maximum = 1.0;
    const auto clip = [&](double p, double q) {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) minimum = std::max(minimum, ratio);
        else maximum = std::min(maximum, ratio);
        return minimum <= maximum;
    };
    return clip(-dx, first[0] + half_x) &&
        clip(dx, half_x - first[0]) &&
        clip(-dz, first[1] + half_z) &&
        clip(dz, half_z - first[1]);
}

bool parcel_footprint_intersects_polyline(const ParcelFootprint& footprint,
    std::span<const std::array<double, 2U>> points, double expansion) noexcept {
    if (points.size() < 2U) return false;
    for (std::size_t index = 1U; index < points.size(); ++index) {
        if (parcel_footprint_intersects_segment(footprint,
                points[index - 1U][0], points[index - 1U][1],
                points[index][0], points[index][1], expansion)) return true;
    }
    return false;
}

namespace {
std::size_t use_index(BuildingUse use) noexcept { return static_cast<std::size_t>(use); }
assets::GrowableBuildingUse growable_use(BuildingUse use) noexcept {
    switch (use) {
    case BuildingUse::Residential: return assets::GrowableBuildingUse::Residential;
    case BuildingUse::Commercial: return assets::GrowableBuildingUse::Commercial;
    case BuildingUse::Industrial: return assets::GrowableBuildingUse::Industrial;
    case BuildingUse::Office: return assets::GrowableBuildingUse::Office;
    case BuildingUse::Mixed: return assets::GrowableBuildingUse::Commercial; // shop-houses: mixed parcels use the commercial templates
    }
    return assets::GrowableBuildingUse::None;
}
assets::GrowableBuildingDensity growable_density(DevelopmentDensity density) noexcept {
    switch (density) {
    case DevelopmentDensity::Low: return assets::GrowableBuildingDensity::Low;
    case DevelopmentDensity::Medium: return assets::GrowableBuildingDensity::Medium;
    case DevelopmentDensity::High: return assets::GrowableBuildingDensity::High;
    }
    return assets::GrowableBuildingDensity::Unspecified;
}
std::uint16_t floors_for(DevelopmentDensity density) noexcept {
    return density == DevelopmentDensity::High ? 12U :
        density == DevelopmentDensity::Medium ? 5U : 2U;
}

template <std::size_t Size>
AssetId select_fallback_candidate(const std::array<AssetId, Size>& candidates,
    std::uint64_t deterministic_seed) noexcept {
    static_assert(Size > 0U);
    return candidates[static_cast<std::size_t>(deterministic_seed % Size)];
}

AssetId fallback_asset_for(BuildingUse use, DevelopmentDensity density,
    std::uint64_t deterministic_seed) noexcept {
    // Keep this table in the same stable ID order as the generalized fallback
    // catalog.  A fallback is selected from the exact use/density intersection;
    // density is never inferred from an ID band after the fact.
    constexpr std::array<AssetId, 3U> residential_low{1U, 2U, 5U};
    constexpr std::array<AssetId, 3U> residential_medium{2U, 3U, 6U};
    constexpr std::array<AssetId, 3U> residential_high{3U, 4U, 7U};
    constexpr std::array<AssetId, 1U> commercial_low{10U};
    constexpr std::array<AssetId, 3U> commercial_medium{10U, 11U, 14U};
    constexpr std::array<AssetId, 3U> commercial_high{11U, 12U, 13U};
    constexpr std::array<AssetId, 1U> industrial_low{20U};
    constexpr std::array<AssetId, 3U> industrial_medium{20U, 21U, 23U};
    constexpr std::array<AssetId, 2U> industrial_high{22U, 23U};
    constexpr std::array<AssetId, 1U> mixed_low{30U};
    constexpr std::array<AssetId, 3U> mixed_medium{30U, 31U, 33U};
    constexpr std::array<AssetId, 2U> mixed_high{31U, 32U};
    constexpr std::array<AssetId, 1U> office_low{40U};
    constexpr std::array<AssetId, 2U> office_medium{40U, 41U};
    constexpr std::array<AssetId, 2U> office_high{41U, 42U};

    switch (use) {
    case BuildingUse::Residential:
        if (density == DevelopmentDensity::Low)
            return select_fallback_candidate(residential_low, deterministic_seed);
        if (density == DevelopmentDensity::Medium)
            return select_fallback_candidate(residential_medium, deterministic_seed);
        return select_fallback_candidate(residential_high, deterministic_seed);
    case BuildingUse::Commercial:
        if (density == DevelopmentDensity::Low)
            return select_fallback_candidate(commercial_low, deterministic_seed);
        if (density == DevelopmentDensity::Medium)
            return select_fallback_candidate(commercial_medium, deterministic_seed);
        return select_fallback_candidate(commercial_high, deterministic_seed);
    case BuildingUse::Industrial:
        if (density == DevelopmentDensity::Low)
            return select_fallback_candidate(industrial_low, deterministic_seed);
        if (density == DevelopmentDensity::Medium)
            return select_fallback_candidate(industrial_medium, deterministic_seed);
        return select_fallback_candidate(industrial_high, deterministic_seed);
    case BuildingUse::Mixed:
        if (density == DevelopmentDensity::Low)
            return select_fallback_candidate(mixed_low, deterministic_seed);
        if (density == DevelopmentDensity::Medium)
            return select_fallback_candidate(mixed_medium, deterministic_seed);
        return select_fallback_candidate(mixed_high, deterministic_seed);
    case BuildingUse::Office:
        if (density == DevelopmentDensity::Low)
            return select_fallback_candidate(office_low, deterministic_seed);
        if (density == DevelopmentDensity::Medium)
            return select_fallback_candidate(office_medium, deterministic_seed);
        return select_fallback_candidate(office_high, deterministic_seed);
    }
    return residential_low.front();
}

}

std::uint64_t ParcelBuildingSystem::next_derived_revision() noexcept {
    static std::atomic<std::uint64_t> sequence{1U};
    return sequence.fetch_add(1U, std::memory_order_relaxed);
}

std::uint64_t ParcelBuildingSystem::next_snapshot_revision() noexcept {
    // Do not perturb existing capacity/spatial/utility revision sequences.
    static std::atomic<std::uint64_t> sequence{1U};
    return sequence.fetch_add(1U, std::memory_order_relaxed);
}

std::array<double, BuildingUseCount> mixed_tenant_shares(
    const ParcelDevelopmentInput& input) noexcept {
    std::array<double, BuildingUseCount> shares{};
    const auto weight = [&](BuildingUse use) {
        const auto value = input.demand[static_cast<std::size_t>(use)] *
            (1.0 - std::clamp(input.vacancy[static_cast<std::size_t>(use)], 0.0, 1.0));
        return std::isfinite(value) ? std::max(0.0, value) : 0.0;
    };
    const auto residential = weight(BuildingUse::Residential);
    const auto commercial = weight(BuildingUse::Commercial);
    const auto industrial = weight(BuildingUse::Industrial);
    const auto office = weight(BuildingUse::Office);
    const auto jobs = commercial + industrial + office;
    const auto residential_share = std::clamp(
        (residential + 1.0) / (residential + jobs + 2.0), 0.45, 0.75);
    shares[static_cast<std::size_t>(BuildingUse::Residential)] = residential_share;
    const auto employment_share = 1.0 - residential_share;
    shares[static_cast<std::size_t>(BuildingUse::Commercial)] =
        employment_share * (commercial + 1.0) / (jobs + 3.0);
    shares[static_cast<std::size_t>(BuildingUse::Industrial)] =
        employment_share * (industrial + 1.0) / (jobs + 3.0);
    shares[static_cast<std::size_t>(BuildingUse::Office)] =
        employment_share - shares[static_cast<std::size_t>(BuildingUse::Commercial)] -
        shares[static_cast<std::size_t>(BuildingUse::Industrial)];
    return shares;
}

ParcelBuildingSystem::ParcelBuildingSystem(std::size_t chunk_count, ParcelBuildingConfig config)
    : config_(config), dirty_chunks_(chunk_count, 1U), parcel_begin_by_chunk_(chunk_count), parcel_count_by_chunk_(chunk_count),
      chunk_aggregates_(chunk_count) {
    config_.maximum_parcels_per_chunk = std::max(1U, config_.maximum_parcels_per_chunk);
    config_.update_period = std::max(1U, config_.update_period);
    config_.maximum_parcel_evaluations = std::max(1U, config_.maximum_parcel_evaluations);
    config_.maximum_building_evaluations = std::max(1U, config_.maximum_building_evaluations);
    config_.pressure_smoothing = std::clamp(config_.pressure_smoothing, 0.0, 1.0);
    config_.occupancy_smoothing = std::clamp(config_.occupancy_smoothing, 0.0, 1.0);
    refresh_metrics();
}

std::shared_ptr<const ParcelBuildingSystem> ParcelBuildingSystem::shared_snapshot() const {
    if (!external_mutable_access_) {
        if (auto cached = snapshot_.lock(); cached && cached->snapshot_revision_.value == snapshot_revision_.value)
            return cached;
    }
    auto snapshot = std::make_shared<const ParcelBuildingSystem>(*this);
    if (!external_mutable_access_) snapshot_ = snapshot;
    return snapshot;
}

void ParcelBuildingSystem::set_growable_asset_catalog(
    const assets::GrowableBuildingCatalog* catalog) noexcept {
    invalidate_snapshot();
    growable_assets_ = catalog;
    spatial_revision_ = next_derived_revision();
    body_revision_ = next_derived_revision();
    if (growable_assets_ == nullptr) return;
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::Demolished ||
            asset_binding(building.id) != nullptr) continue;
        if (const auto* parcel = std::as_const(*this).find(building.parcel)) bind_asset(building, *parcel);
    }
    recompute_hash();
}

const BuildingAssetBinding* ParcelBuildingSystem::asset_binding(BuildingId building_id) const noexcept {
    const auto found = std::lower_bound(asset_bindings_.begin(), asset_bindings_.end(), building_id,
        [](const BuildingAssetBinding& binding, BuildingId id) { return binding.building_id < id; });
    return found != asset_bindings_.end() && found->building_id == building_id ? &*found : nullptr;
}

TenantAppearance ParcelBuildingSystem::tenant_appearance(BuildingId building_id) const noexcept {
    const auto found=tenant_appearances_.find(building_id);
    return found==tenant_appearances_.end()?TenantAppearance::Unspecified:found->second;
}

void ParcelBuildingSystem::set_private_construction_budget(
    std::uint64_t period_tick, double cost_capacity) noexcept {
    invalidate_snapshot();
    if (!std::isfinite(cost_capacity)) return;
    if (private_construction_budget_enabled_ &&
        period_tick == private_construction_budget_epoch_) return;
    const auto maximum_project_cost = std::clamp(
        config_.maximum_frontage * config_.usable_depth * 0.55 *
            static_cast<double>(floors_for(DevelopmentDensity::High)) *
            1.70 / 0.25,
        0.0, 1.0e9);
    const bool first_epoch = !private_construction_budget_enabled_ ||
        period_tick < private_construction_budget_epoch_;
    private_construction_budget_enabled_ = true;
    private_construction_budget_epoch_ = period_tick;
    private_construction_budget_remaining_ = std::min(maximum_project_cost,
        (first_epoch ? 0.0 : private_construction_budget_remaining_) +
            std::max(0.0, cost_capacity));
    if (first_epoch) {
        // Old saves did not persist permit escrow. Reconstruct current-month
        // commitments once; v12 saves keep the already-debited balance.
        for (const auto& building : buildings_)
            if (!building.external_bootstrap_financed &&
                !construction_is_externally_procured(building.id) &&
                building.lifecycle != BuildingLifecycleState::Demolished &&
                building.construction_started_tick >= period_tick)
                private_construction_budget_remaining_ = std::max(0.0,
                    private_construction_budget_remaining_ -
                        building.construction_cost);
    }
}

bool ParcelBuildingSystem::construction_is_externally_procured(BuildingId id) const noexcept {
    const auto* order = private_development_ledger_.find_order(id);
    if (!order) return false;
    const auto* building = find(BuildingReference{id, order->owner.building_generation});
    // Later ordinary medium/high redevelopment uses the local contractor pool.
    return building && building->development_level == DevelopmentDensity::Low;
}

std::vector<BuildingId> ParcelBuildingSystem::private_development_owned_building_ids() const {
    std::vector<BuildingId> result;
    result.reserve(private_development_ledger_.state().orders.size());
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::Demolished) continue;
        const auto* order = private_development_ledger_.find_order(building.id);
        if (building.private_ledger_owned ||
            (order && order->owner.building_generation == building.generation)) {
            result.push_back(building.id);
        }
    }
    return result;
}

std::vector<double> ParcelBuildingSystem::private_development_residential_capacity_by_chunk() const {
    std::vector<double> capacity(dirty_chunks_.size(), 0.0);
    for (const auto id : private_development_owned_building_ids()) {
        const auto found = std::find_if(buildings_.begin(), buildings_.end(),
            [id](const BuildingEntity& building) { return building.id == id; });
        if (found == buildings_.end() || found->lifecycle == BuildingLifecycleState::UnderConstruction ||
            found->condition <= 0.0) continue;
        const auto* parcel = find(found->parcel);
        if (parcel != nullptr && parcel->chunk_index < capacity.size())
            capacity[parcel->chunk_index] += found->residential_capacity;
    }
    return capacity;
}

double ParcelBuildingSystem::private_development_supplier_paid_for_period(
    std::uint64_t begin_inclusive, std::uint64_t end_exclusive) const noexcept {
    double result = 0.0;
    for (const auto& receipt : private_development_ledger_.state().receipts)
        if (receipt.kind == PrivateDevelopmentReceiptKind::Delivery &&
            receipt.observed_tick >= begin_inclusive && receipt.observed_tick < end_exclusive)
            result += receipt.amount;
    return result;
}

PrivateDevelopmentResult ParcelBuildingSystem::receive_private_development_surplus(
    std::uint64_t receipt, double amount, std::uint64_t month) {
    invalidate_snapshot();
    auto result = private_development_ledger_.receive_business_surplus(receipt, amount, month);
    if (result.applied) recompute_hash();
    return result;
}
PrivateDevelopmentResult ParcelBuildingSystem::repay_private_development_debt(
    std::uint64_t receipt, double maximum, std::uint64_t month) {
    invalidate_snapshot();
    auto result = private_development_ledger_.repay(receipt, maximum, month);
    if (result.applied) recompute_hash();
    return result;
}

void ParcelBuildingSystem::set_private_development_parcel_access(bool required,
    std::span<const ParcelReference> reachable) {
    if (private_development_parcel_access_required_ == required &&
        private_development_parcel_access_.empty() && (!required || reachable.empty())) return;
    invalidate_snapshot();
    private_development_parcel_access_required_ = required;
    private_development_parcel_access_.clear();
    if (!required) return;
    private_development_parcel_access_.reserve(reachable.size());
    for (const auto reference : reachable) {
        const auto* parcel = std::as_const(*this).find(reference);
        if (parcel) private_development_parcel_access_.push_back({reference, parcel->road_id, parcel->chunk_index,
            parcel->footprint.center_x, parcel->footprint.center_z});
    }
    const auto less = [](const auto& left, const auto& right) {
        return left.parcel.id < right.parcel.id || (left.parcel.id == right.parcel.id &&
            left.parcel.generation < right.parcel.generation);
    };
    std::sort(private_development_parcel_access_.begin(), private_development_parcel_access_.end(), less);
    private_development_parcel_access_.erase(std::unique(private_development_parcel_access_.begin(),
        private_development_parcel_access_.end(), [&](const auto& left, const auto& right) {
            return !less(left, right) && !less(right, left);
        }), private_development_parcel_access_.end());
}

bool ParcelBuildingSystem::private_development_reachable(const ParcelRecord& parcel) const noexcept {
    if (!std::binary_search(private_development_market_.reachable_chunks.begin(),
        private_development_market_.reachable_chunks.end(), parcel.chunk_index)) return false;
    if (!private_development_parcel_access_required_) return true;
    const auto it = std::lower_bound(private_development_parcel_access_.begin(),
        private_development_parcel_access_.end(), ParcelReference{parcel.id, parcel.generation},
        [](const auto& entry, const ParcelReference& reference) {
            return entry.parcel.id < reference.id || (entry.parcel.id == reference.id &&
                entry.parcel.generation < reference.generation);
        });
    return it != private_development_parcel_access_.end() && it->parcel.id == parcel.id &&
        it->parcel.generation == parcel.generation && it->road_id == parcel.road_id && it->chunk == parcel.chunk_index &&
        it->x == parcel.footprint.center_x && it->z == parcel.footprint.center_z;
}

bool ParcelBuildingSystem::set_private_development_market(
    PrivateDevelopmentMarketInput market, double delivery_capacity) {
    invalidate_snapshot();
    if (!std::isfinite(delivery_capacity) || delivery_capacity < 0.0 ||
        !std::isfinite(market.external_capital_index) || market.external_capital_index < 0.0 || market.external_capital_index > 1.0 ||
        !std::isfinite(market.external_import_index) || market.external_import_index < 0.0 || market.external_import_index > 1.0 ||
        !std::isfinite(market.package_price_index) || market.package_price_index <= 0.0 ||
        !std::isfinite(market.annual_interest_rate) || market.annual_interest_rate < 0.0 || market.annual_interest_rate > 1.0)
        return false;
    std::sort(market.reachable_chunks.begin(), market.reachable_chunks.end());
    market.reachable_chunks.erase(std::unique(market.reachable_chunks.begin(),
        market.reachable_chunks.end()), market.reachable_chunks.end());
    if (!market.reachable_chunks.empty() && market.reachable_chunks.back() >= dirty_chunks_.size()) return false;
    // Replayed/same-tick setters cannot replace the authoritative snapshot or
    // mint a second allocation, including after save/load.
    if (private_development_dispatch_initialized_ &&
        market.goods_update_tick <= private_development_last_dispatch_tick_) return false;
    // Allocate a conservative receipt-ID budget before any authoritative
    // mutation. A rejected epoch must leave snapshot, ledger and hashes intact.
    std::uint64_t greatest_receipt_id = 0U;
    for (const auto& receipt : private_development_ledger_.state().receipts)
        greatest_receipt_id = std::max(greatest_receipt_id, receipt.id);
    if (greatest_receipt_id == std::numeric_limits<std::uint64_t>::max() ||
        buildings_.size() > std::numeric_limits<std::uint64_t>::max() - greatest_receipt_id)
        return false;
    auto next_receipt_id = greatest_receipt_id + 1U;
    const auto& ledger_state = private_development_ledger_.state();
    if (ledger_state.initialized && ledger_state.interest_epoch != market.goods_update_tick / 2400U) {
        auto accrued_ledger = private_development_ledger_;
        if (!accrued_ledger.accrue(market.goods_update_tick / 2400U)) return false;
        private_development_ledger_ = std::move(accrued_ledger);
    }
    private_development_market_ = std::move(market);
    private_development_dispatch_initialized_ = true;
    private_development_last_dispatch_tick_ = private_development_market_.goods_update_tick;
    const auto tick = private_development_market_.goods_update_tick;
    const auto month = tick / 2400U;
    if (private_development_market_.enabled) {
        // Building order is stable ID order. The one residual citywide budget
        // is depleted here, never copied into each parcel/chunk input.
        for (auto& building : buildings_) {
            if (building.lifecycle != BuildingLifecycleState::UnderConstruction) continue;
            const auto* order = private_development_ledger_.find_order(building.id);
            const auto* parcel = std::as_const(*this).find(building.parcel);
            if (!order || order->cancelled || order->owner.building_generation != building.generation ||
                building.lifecycle != BuildingLifecycleState::UnderConstruction || !parcel ||
                !private_development_reachable(*parcel) ||
                tick < order->owner.delivery_ready_tick ||
                order->consumed_units >= order->requested_units) continue;
            const auto units = std::min(delivery_capacity,
                std::max(0.0, order->requested_units - order->delivered_units));
            if (units <= 0.0) continue;
            auto staged = private_development_ledger_;
            const auto receipt_id = next_receipt_id;
            const auto delivered = staged.deliver(building.id, receipt_id, units, month, tick);
            if (!delivered || !delivered.applied) continue;
            const auto* updated = staged.find_order(building.id);
            bool started = false;
            if (updated->delivered_units >= updated->requested_units) {
                const auto consumed = staged.consume(building.id, receipt_id,
                    updated->requested_units, month);
                if (!consumed || !consumed.applied) continue;
                started = true;
            }
            private_development_ledger_ = std::move(staged);
            if (next_receipt_id != std::numeric_limits<std::uint64_t>::max()) ++next_receipt_id;
            delivery_capacity = std::max(0.0, delivery_capacity - units);
            if (started) building.construction_started_tick = tick;
        }
    }
    refresh_metrics();
    return true;
}

std::uint64_t ParcelBuildingSystem::private_development_hash(std::uint64_t hash) const noexcept {
    if (private_development_ledger_.state().initialized)
        hash = mix(hash, private_development_ledger_.state_hash());
    if (private_development_dispatch_initialized_) {
        hash = mix(hash, 0x505249564D41524BULL);
        hash = mix(hash, private_development_last_dispatch_tick_);
        const auto& m = private_development_market_;
        hash = mix(hash, m.enabled); hash = mix(hash, m.goods_update_tick);
        hash = mix(hash, bits(m.external_capital_index)); hash = mix(hash, bits(m.external_import_index));
        hash = mix(hash, bits(m.package_price_index)); hash = mix(hash, bits(m.annual_interest_rate));
        hash = mix(hash, m.reachable_chunks.size());
        for (auto chunk : m.reachable_chunks) hash = mix(hash, chunk);
    }
    return hash;
}

void ParcelBuildingSystem::set_building_market_viability(
    BuildingId id, double viability) {
    invalidate_snapshot();
    if (id == 0U || !std::isfinite(viability)) return;
    const auto clamped = std::clamp(viability, 0.0, 1.0);
    if (clamped >= 1.0) building_market_viability_.erase(id);
    else building_market_viability_[id] = clamped;
}

bool ParcelBuildingSystem::set_tenant_appearance(BuildingId building_id,TenantAppearance appearance) {
    invalidate_snapshot();
    if(appearance>TenantAppearance::Hospitality)return false;
    if(!find_building_id(building_id)||tenant_appearance(building_id)==appearance)return false;
    if(appearance==TenantAppearance::Unspecified)tenant_appearances_.erase(building_id);
    else tenant_appearances_[building_id]=appearance;
    ++tenant_appearance_revision_;
    return true;
}

bool ParcelBuildingSystem::set_parcel_surface(BuildingId building_id,ParcelSurfaceOverride surface) {
    invalidate_snapshot();
    if(surface>ParcelSurfaceOverride::Grass)return false;
    const auto found=std::lower_bound(asset_bindings_.begin(),asset_bindings_.end(),building_id,
        [](const auto& binding,auto id){return binding.building_id<id;});
    if(found==asset_bindings_.end()||found->building_id!=building_id)return false;
    found->surface_override=surface;recompute_hash();return true;
}

bool ParcelBuildingSystem::set_asset_placement(BuildingId building_id,float offset_x,float offset_z) {
    invalidate_snapshot();
    if(!std::isfinite(offset_x)||!std::isfinite(offset_z)||!growable_assets_)return false;
    const auto found=std::lower_bound(asset_bindings_.begin(),asset_bindings_.end(),building_id,
        [](const auto& binding,auto id){return binding.building_id<id;});
    if(found==asset_bindings_.end()||found->building_id!=building_id)return false;
    const auto* entity=find_building_id(building_id);
    if(!entity)return false;
    const auto* parcel=std::as_const(*this).find(entity->parcel);
    const auto* document=growable_assets_->resolve(found->revision);
    if(!parcel||!document)return false;
    const auto fitted=fitted_building_occupancy_footprint(parcel->footprint,
        document->growable.footprint_width,document->growable.footprint_depth,found->scale);
    found->offset_x=static_cast<float>(std::clamp(static_cast<double>(offset_x),
        -(parcel->footprint.width-fitted.width)*.5,(parcel->footprint.width-fitted.width)*.5));
    found->offset_z=static_cast<float>(std::clamp(static_cast<double>(offset_z),
        -(parcel->footprint.depth-fitted.depth)*.5,(parcel->footprint.depth-fitted.depth)*.5));
    recompute_hash();return true;
}

bool ParcelBuildingSystem::authored_asset_available(BuildingId building_id) const noexcept {
    const auto* binding = asset_binding(building_id);
    return binding != nullptr && growable_assets_ != nullptr &&
        growable_assets_->resolve(binding->revision) != nullptr;
}

void ParcelBuildingSystem::bind_asset(const BuildingEntity& building, const ParcelRecord& parcel) {
    if (growable_assets_ == nullptr) return;
    const auto found = std::lower_bound(asset_bindings_.begin(), asset_bindings_.end(), building.id,
        [](const BuildingAssetBinding& value, BuildingId id) { return value.building_id < id; });
    const auto clear_stale_binding = [&] {
        if (found != asset_bindings_.end() && found->building_id == building.id)
            asset_bindings_.erase(found);
    };
    const auto use = growable_use(building.land_use);
    if (use == assets::GrowableBuildingUse::None) {
        clear_stale_binding();
        return;
    }
    const auto selected = growable_assets_->select(use, growable_density(building.development_level),
        static_cast<std::uint8_t>(building.development_level) + 1U,
        static_cast<float>(parcel.footprint.width), static_cast<float>(parcel.footprint.depth),
        building.variation_seed, static_cast<float>(parcel.footprint.center_x),
        static_cast<float>(parcel.footprint.center_z));
    if (!selected) {
        clear_stale_binding();
        return;
    }
    BuildingAssetBinding binding{building.id, selected->revision, selected->scale};
    if(const auto* document=growable_assets_->resolve(selected->revision)) {
        const auto fitted=fitted_building_occupancy_footprint(parcel.footprint,
            document->growable.footprint_width,document->growable.footprint_depth,selected->scale);
        const auto gap_x=static_cast<float>((parcel.footprint.width-fitted.width)*.5);
        const auto gap_z=static_cast<float>((parcel.footprint.depth-fitted.depth)*.5);
        if(found!=asset_bindings_.end()&&found->building_id==building.id) {
            binding.surface_override=found->surface_override;
            binding.offset_x=std::clamp(found->offset_x,-gap_x,gap_x);
            binding.offset_z=std::clamp(found->offset_z,-gap_z,gap_z);
        } else if(parcel.road_id!=0) {
            binding.offset_z=gap_z;
        }
    }
    if (found != asset_bindings_.end() && found->building_id == building.id) *found = binding;
    else asset_bindings_.insert(found, binding);
}

bool ParcelBuildingSystem::mark_chunk_dirty(std::uint32_t chunk_index) noexcept {
    invalidate_snapshot();
    if (chunk_index >= dirty_chunks_.size()) return false; dirty_chunks_[chunk_index] = 1U; return true;
}

bool ParcelBuildingSystem::assign_chunk_municipality(std::uint32_t chunk_index,
    regional::MunicipalityId municipality) {
    invalidate_snapshot();
    if (chunk_index >= dirty_chunks_.size() || municipality == 0U) return false;
    bool changed = false;
    const auto begin = parcel_begin_by_chunk_[chunk_index], count = parcel_count_by_chunk_[chunk_index];
    for (std::size_t i = begin; i < static_cast<std::size_t>(begin) + count; ++i) {
        auto& parcel = parcels_[i];
        if (parcel.municipality == municipality) continue;
        parcel.municipality = municipality;
        if (auto* building = find_mutable(parcel.building)) building->municipality = municipality;
        changed = true;
    }
    if (changed) refresh_metrics(true);
    return true;
}

std::size_t ParcelBuildingSystem::assign_parcel_municipalities(
    std::span<const regional::MunicipalityId> owners) {
    invalidate_snapshot();
    if (owners.size() != parcels_.size() ||
        std::find(owners.begin(), owners.end(), regional::MunicipalityId{0}) != owners.end()) return 0U;
    std::size_t changed = 0U;
    for (std::size_t i = 0; i < parcels_.size(); ++i) {
        auto& parcel = parcels_[i];
        if (parcel.municipality == owners[i]) continue;
        parcel.municipality = owners[i];
        if (auto* building = find_mutable(parcel.building)) building->municipality = owners[i];
        ++changed;
    }
    if (changed != 0U) refresh_metrics(true);
    return changed;
}

std::vector<ParcelRecord> ParcelBuildingSystem::form_chunk(std::uint32_t chunk_index, const ParcelFormationInput& input) const {
    std::vector<ParcelRecord> result;
    if (input.use_explicit_candidates) {
        result.reserve(input.candidates.size());
        for (const auto& candidate : input.candidates) {
            const auto& footprint = candidate.footprint;
            const double area = footprint.width * footprint.depth;
            if (candidate.municipality == 0U || candidate.road_id == 0U ||
                !finite_nonnegative(candidate.road_access) || candidate.road_access < config_.road_access_threshold ||
                !finite_nonnegative(candidate.terrain_suitability) || candidate.terrain_suitability < config_.terrain_suitability_threshold ||
                !finite_nonnegative(candidate.water_exclusion) || candidate.water_exclusion > config_.maximum_water_exclusion ||
                !std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
                !std::isfinite(footprint.rotation) || !finite_nonnegative(footprint.width) ||
                !finite_nonnegative(footprint.depth) || area < config_.minimum_area ||
                footprint.width < config_.minimum_frontage || footprint.width > config_.maximum_frontage + 1.0e-6 ||
                static_cast<std::size_t>(candidate.land_use) >= BuildingUseCount ||
                candidate.maximum_density > DevelopmentDensity::High) continue;
            ParcelRecord parcel{};
            parcel.chunk_index = chunk_index;
            parcel.municipality = candidate.municipality;
            parcel.footprint = footprint;
            parcel.area = area;
            parcel.road_access = std::clamp(candidate.road_access, 0.0, 1.0);
            parcel.road_id = candidate.road_id;
            parcel.land_use = candidate.land_use;
            parcel.terrain_suitability = candidate.terrain_suitability;
            parcel.water_exclusion = candidate.water_exclusion;
            parcel.maximum_density = candidate.maximum_density;
            result.push_back(parcel);
        }
        return result;
    }
    if (!finite_nonnegative(input.road_access) || input.road_access < config_.road_access_threshold ||
        !finite_nonnegative(input.terrain_suitability) || input.terrain_suitability < config_.terrain_suitability_threshold ||
        !finite_nonnegative(input.water_exclusion) || input.water_exclusion > config_.maximum_water_exclusion ||
        !finite_nonnegative(input.usable_fraction) || input.usable_fraction <= 0.0 || input.municipality == 0U) return result;
    const double usable_width = config_.chunk_world_size * std::clamp(input.usable_fraction, 0.0, 1.0);
    const auto target_count = static_cast<std::uint32_t>(std::clamp(std::floor(usable_width / config_.maximum_frontage), 1.0,
        static_cast<double>(config_.maximum_parcels_per_chunk)));
    const double frontage = std::clamp(usable_width / static_cast<double>(target_count), config_.minimum_frontage, config_.maximum_frontage);
    const double depth = config_.usable_depth * input.terrain_suitability * (1.0 - input.water_exclusion);
    if (frontage * depth < config_.minimum_area) return result;
    const double chunk_x = static_cast<double>(chunk_index % 1024U) * config_.chunk_world_size;
    const double chunk_z = static_cast<double>(chunk_index / 1024U) * config_.chunk_world_size;
    result.reserve(target_count);
    for (std::uint32_t slot = 0; slot < target_count; ++slot) {
        const auto seed = splitmix64(config_.seed ^ (static_cast<std::uint64_t>(chunk_index) << 32U) ^ slot);
        const double jitter = (static_cast<double>(seed & 0xFFFFU) / 65535.0 - 0.5) * std::min(2.0, frontage * 0.1);
        ParcelRecord parcel{}; parcel.chunk_index = chunk_index; parcel.municipality = input.municipality;
        parcel.footprint = {chunk_x + (static_cast<double>(slot) + 0.5) * frontage + jitter, chunk_z + depth * 0.5 + 4.0,
            frontage * 0.92, depth, 0.0};
        parcel.area = parcel.footprint.width * parcel.footprint.depth; parcel.road_access = std::clamp(input.road_access, 0.0, 1.0);
        parcel.road_id = input.road_id; parcel.land_use = input.preferred_land_use; parcel.terrain_suitability = input.terrain_suitability;
        parcel.water_exclusion = input.water_exclusion; result.push_back(parcel);
    }
    return result;
}

std::uint64_t ParcelBuildingSystem::rebuild_dirty(std::span<const ParcelFormationInput> inputs, std::uint32_t maximum_chunks) {
    invalidate_snapshot();
    if (inputs.size() != dirty_chunks_.size() || maximum_chunks == 0U) return 0U;
    std::uint64_t rebuilt = 0U;
    for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size() && rebuilt < maximum_chunks; ++chunk) {
        if (dirty_chunks_[chunk] == 0U) continue;
        const auto begin = parcel_begin_by_chunk_[chunk]; const auto count = parcel_count_by_chunk_[chunk];
        bool occupied = false; for (std::uint32_t i = 0; i < count; ++i)
            if (parcels_[begin + i].building.id != 0U ||
                can_sell_municipal_land({parcels_[begin + i].id,
                    parcels_[begin + i].generation})) occupied = true;
        if (inputs[chunk].use_explicit_candidates) {
            auto formed = form_chunk(chunk, inputs[chunk]);
            std::vector<ParcelRecord> replacement;
            replacement.reserve(static_cast<std::size_t>(count) + formed.size());
            for (std::uint32_t i = 0; i < count; ++i) {
                auto& existing = parcels_[begin + i];
                if (existing.building.id == 0U &&
                    !can_sell_municipal_land({existing.id,
                        existing.generation})) continue;
                std::optional<DevelopmentDensity> ceiling;
                for (const auto& candidate : formed) {
                    if (candidate.land_use == existing.land_use &&
                        parcel_footprints_overlap(candidate.footprint, existing.footprint))
                        ceiling = ceiling ? std::min(*ceiling, candidate.maximum_density) : candidate.maximum_density;
                }
                // Existing buildings are grandfathered, but subsequent
                // redevelopment must respect a repaint even if lot sizes change.
                if (ceiling) existing.maximum_density = *ceiling;
                const auto match = std::find_if(formed.begin(), formed.end(), [&](const ParcelRecord& candidate) {
                    return candidate.road_id == existing.road_id && candidate.land_use == existing.land_use &&
                        std::hypot(candidate.footprint.center_x - existing.footprint.center_x,
                            candidate.footprint.center_z - existing.footprint.center_z) <= 1.0 &&
                        rectangular_orientation_delta(candidate.footprint.rotation,
                            existing.footprint.rotation) <= 0.10;
                });
                if (match != formed.end()) {
                    // Keep the building/reference identity, but adopt the
                    // newly derived road-facing orientation immediately.
                    const auto* binding = asset_binding(existing.building.id);
                    if (!binding || !binding->player_placed)
                        existing.footprint.rotation = match->footprint.rotation;
                    formed.erase(match);
                }
                replacement.push_back(existing);
            }
            std::erase_if(formed, [&](const ParcelRecord& candidate) {
                return std::any_of(replacement.begin(), replacement.end(),
                    [&](const ParcelRecord& existing) {
                        return parcel_footprints_overlap(candidate.footprint, existing.footprint);
                    });
            });
            for (auto& parcel : formed) {
                parcel.id = next_parcel_id_++;
                parcel.generation = 1U;
                replacement.push_back(parcel);
            }
            std::sort(replacement.begin(), replacement.end(), [](const auto& left, const auto& right) {
                return left.id < right.id;
            });
            parcels_.erase(parcels_.begin() + begin, parcels_.begin() + begin + count);
            parcels_.insert(parcels_.begin() + begin, replacement.begin(), replacement.end());
            const auto new_count = static_cast<std::uint32_t>(replacement.size());
            const auto delta = static_cast<std::int64_t>(new_count) - static_cast<std::int64_t>(count);
            parcel_count_by_chunk_[chunk] = new_count;
            if (delta != 0) for (std::uint32_t later = chunk + 1U; later < parcel_begin_by_chunk_.size(); ++later)
                parcel_begin_by_chunk_[later] = static_cast<std::uint32_t>(static_cast<std::int64_t>(parcel_begin_by_chunk_[later]) + delta);
        } else if (!occupied) {
            parcels_.erase(parcels_.begin() + begin, parcels_.begin() + begin + count);
            auto formed = form_chunk(chunk, inputs[chunk]);
            for (auto& parcel : formed) { parcel.id = next_parcel_id_++; parcel.generation = 1U; }
            parcels_.insert(parcels_.begin() + begin, formed.begin(), formed.end());
            const auto new_count = static_cast<std::uint32_t>(formed.size()); const auto delta = static_cast<std::int64_t>(new_count) - static_cast<std::int64_t>(count); parcel_count_by_chunk_[chunk] = new_count;
            if (delta != 0) for (std::uint32_t later = chunk + 1U; later < parcel_begin_by_chunk_.size(); ++later) parcel_begin_by_chunk_[later] = static_cast<std::uint32_t>(static_cast<std::int64_t>(parcel_begin_by_chunk_[later]) + delta);
        }
        dirty_chunks_[chunk] = 0U; ++rebuilt;
    }
    if (rebuilt > 0U) {
        rebuild_chunk_index();
        completed_capacity_revision_ = next_derived_revision(); spatial_revision_ = next_derived_revision(); body_revision_ = next_derived_revision();
        refresh_metrics();
    }
    return rebuilt;
}

std::uint64_t ParcelBuildingSystem::reconcile_occupied_road_frontage(
    std::span<const ParcelFormationInput> inputs, const transport::RoadNetworkSource& roads) {
    invalidate_snapshot();
    if (inputs.size() != dirty_chunks_.size()) return 0U;
    std::uint64_t repaired = 0U;
    for (std::uint32_t chunk = 0U; chunk < dirty_chunks_.size(); ++chunk) {
        if (!inputs[chunk].use_explicit_candidates) continue;
        std::optional<std::vector<ParcelRecord>> formed;
        const auto begin = parcel_begin_by_chunk_[chunk];
        const auto count = parcel_count_by_chunk_[chunk];
        for (std::uint32_t index = 0U; index < count; ++index) {
            auto& existing = parcels_[begin + index];
            // A live road attachment is authoritative. Only a removed/split road
            // on an occupied lot can be reconciled; never relocate the building.
            if (existing.building.id == 0U || existing.road_id == 0U ||
                roads.find_segment(existing.road_id) != nullptr ||
                std::as_const(*this).find(existing.building) == nullptr) continue;
            if (!formed) formed = form_chunk(chunk, inputs[chunk]);
            const ParcelRecord* replacement = nullptr;
            bool ambiguous = false;
            for (const auto& candidate : *formed) {
                if (candidate.land_use != existing.land_use ||
                    candidate.municipality != existing.municipality ||
                    std::hypot(candidate.footprint.center_x - existing.footprint.center_x,
                        candidate.footprint.center_z - existing.footprint.center_z) > 1.0 ||
                    rectangular_orientation_delta(candidate.footprint.rotation,
                        existing.footprint.rotation) > 0.10 ||
                    !parcel_footprints_overlap(candidate.footprint, existing.footprint)) continue;
                const auto* road = roads.find_segment(candidate.road_id);
                if (road == nullptr || road->grade != transport::RoadGrade::AtGrade ||
                    road->profile == transport::RoadProfile::HighCapacity) continue;
                const auto* from = roads.find_node(road->from_node);
                const auto* to = roads.find_node(road->to_node);
                if (from == nullptr || to == nullptr) continue;
                const auto& corridor = transport::road_corridor_type(road->profile);
                const auto points = transport::segment_centerline(*road, from->position, to->position);
                bool frontage = false;
                for (std::size_t piece = 1U; piece < points.size(); ++piece) {
                    const auto& a = points[piece - 1U]; const auto& b = points[piece];
                    const double dx = b.x - a.x, dz = b.y - a.y;
                    const double length_squared = dx * dx + dz * dz;
                    if (length_squared <= 1.0e-12) continue;
                    const double t = ((existing.footprint.center_x - a.x) * dx +
                        (existing.footprint.center_z - a.y) * dz) / length_squared;
                    if (t < 0.0 || t > 1.0) continue;
                    const double ox = existing.footprint.center_x - (a.x + dx * t);
                    const double oz = existing.footprint.center_z - (a.y + dz * t);
                    const bool left = ox * -dz + oz * dx >= 0.0;
                    if ((left && !corridor.supports_zoning_left) ||
                        (!left && !corridor.supports_zoning_right)) continue;
                    const double expected_distance = corridor.total_width * 0.5 +
                        existing.footprint.depth * 0.5;
                    if (std::abs(std::hypot(ox, oz) - expected_distance) > 1.25) continue;
                    const double tangent_rotation = std::atan2(dz, dx) +
                        (left ? 3.14159265358979323846 : 0.0);
                    if (rectangular_orientation_delta(tangent_rotation,
                        existing.footprint.rotation) > 0.10) continue;
                    frontage = true; break;
                }
                if (!frontage) continue;
                if (replacement != nullptr && replacement->road_id != candidate.road_id) {
                    ambiguous = true; break;
                }
                replacement = &candidate;
            }
            if (replacement == nullptr || ambiguous) continue;
            existing.road_id = replacement->road_id;
            existing.road_access = replacement->road_access;
            ++repaired;
        }
    }
    if (repaired != 0U) recompute_hash();
    return repaired;
}

bool ParcelBuildingSystem::can_purchase_municipal_land(
    ParcelReference reference) const noexcept {
    const auto* parcel = find(reference);
    if (parcel == nullptr || parcel->building.id != 0U ||
        parcel->development_state == ParcelDevelopmentState::Demolished)
        return false;
    const auto holding = std::lower_bound(municipal_land_holdings_.begin(),
        municipal_land_holdings_.end(), reference.id,
        [](const MunicipalLandHolding& item, ParcelId id) {
            return item.parcel_id < id;
        });
    return holding == municipal_land_holdings_.end() ||
        holding->parcel_id != reference.id;
}

bool ParcelBuildingSystem::can_sell_municipal_land(
    ParcelReference reference) const noexcept {
    if (municipal_land_holdings_.empty()) return false;
    const auto* parcel = find(reference);
    if (parcel == nullptr || parcel->building.id != 0U) return false;
    const auto holding = std::lower_bound(municipal_land_holdings_.begin(),
        municipal_land_holdings_.end(), reference.id,
        [](const MunicipalLandHolding& item, ParcelId id) {
            return item.parcel_id < id;
        });
    return holding != municipal_land_holdings_.end() &&
        holding->parcel_id == reference.id &&
        holding->parcel_generation == reference.generation;
}

double ParcelBuildingSystem::municipal_land_value(ParcelReference reference,
    double price_per_square_metre) const noexcept {
    const auto* parcel = find(reference);
    if (parcel == nullptr || !std::isfinite(price_per_square_metre) ||
        price_per_square_metre <= 0.0) return 0.0;
    const auto value = parcel->area * price_per_square_metre;
    return std::isfinite(value) && value > 0.0 ? value : 0.0;
}

bool ParcelBuildingSystem::purchase_municipal_land(
    ParcelReference reference, double cost, std::uint64_t tick) {
    invalidate_snapshot();
    if (!can_purchase_municipal_land(reference) ||
        !std::isfinite(cost) || cost <= 0.0) return false;
    const auto position = std::lower_bound(municipal_land_holdings_.begin(),
        municipal_land_holdings_.end(), reference.id,
        [](const MunicipalLandHolding& item, ParcelId id) {
            return item.parcel_id < id;
        });
    municipal_land_holdings_.insert(position,
        {reference.id, reference.generation, cost, tick});
    recompute_hash();
    return true;
}

bool ParcelBuildingSystem::sell_municipal_land(
    ParcelReference reference) noexcept {
    invalidate_snapshot();
    if (!can_sell_municipal_land(reference)) return false;
    const auto position = std::lower_bound(municipal_land_holdings_.begin(),
        municipal_land_holdings_.end(), reference.id,
        [](const MunicipalLandHolding& item, ParcelId id) {
            return item.parcel_id < id;
        });
    municipal_land_holdings_.erase(position);
    recompute_hash();
    return true;
}

BuildingReference ParcelBuildingSystem::create_building(ParcelReference parcel_reference, BuildingEntity prototype) {
    invalidate_snapshot();
    auto* parcel = find_mutable(parcel_reference);
    if (parcel == nullptr || parcel->building.id != 0U ||
        can_sell_municipal_land(parcel_reference) ||
        parcel->development_state == ParcelDevelopmentState::Demolished ||
        prototype.floor_count == 0U || !finite_nonnegative(prototype.floor_area) || prototype.floor_area <= 0.0 || prototype.asset_id == 0U) return {};
    prototype.id = next_building_id_++; prototype.generation = 1U; prototype.parcel = parcel_reference;
    prototype.municipality = parcel->municipality; prototype.land_use = parcel->land_use;
    if (prototype.construction_year == 0U)
        prototype.construction_year = current_calendar_year_;
    if (prototype.variation_seed == 0U) prototype.variation_seed = splitmix64(config_.seed ^ prototype.id);
    if (!buildings_.empty() && buildings_.back().id >= prototype.id) buildings_ordered_ = false;
    buildings_.push_back(prototype);
    completed_capacity_revision_ = next_derived_revision(); spatial_revision_ = next_derived_revision(); body_revision_ = next_derived_revision();
    parcel->building = {prototype.id, prototype.generation};
    parcel->development_state = prototype.lifecycle == BuildingLifecycleState::UnderConstruction ? ParcelDevelopmentState::UnderConstruction : ParcelDevelopmentState::Developed;
    if (!defer_metric_refresh_) refresh_metrics(); return parcel->building;
}

std::uint64_t ParcelBuildingSystem::direct_building_variation_seed(const assets::AssetRevision& revision) const {
    if(!growable_assets_)return 0;
    const auto spec=find_direct_building(*growable_assets_,direct_building_key(revision));
    return spec ? building::direct_building_variation_seed(*spec,next_building_id_) : 0;
}

BuildingReference ParcelBuildingSystem::create_direct_building(std::uint32_t chunk,
    regional::MunicipalityId municipality, const ParcelFootprint& footprint,
    transport::RoadSegmentId road, const assets::AssetRevision& revision,
    double paid_cost, std::uint64_t tick, std::uint64_t visual_seed) {
    invalidate_snapshot();
    if (!growable_assets_ || chunk >= dirty_chunks_.size() || municipality == 0 ||
        !std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.rotation) || !std::isfinite(paid_cost) || paid_cost <= 0) return {};
    const auto spec = find_direct_building(*growable_assets_, direct_building_key(revision));
    if (!spec || footprint.width != spec->width || footprint.depth != spec->depth ||
        (!spec->completed_townhouse && !spec->completed_piloti && spec->completed_photo_detached<0 &&
            footprint.width * footprint.depth < config_.minimum_area)) return {};
    for (const auto& parcel : parcels_) {
        if ((parcel.building.id != 0 || can_sell_municipal_land({parcel.id, parcel.generation})) &&
            parcel_footprints_overlap(parcel.footprint, footprint)) return {};
    }
    // Vacant zone-derived lots are replaced by the paid lot; occupied lots and
    // municipal purchases cannot be overwritten, including in Anarchy mode.
    std::erase_if(parcels_, [&](const ParcelRecord& p) {
        return parcel_footprints_overlap(p.footprint, footprint);
    });
    ParcelRecord parcel{};
    parcel.id = next_parcel_id_++; parcel.chunk_index = chunk; parcel.municipality = municipality;
    parcel.footprint = footprint; parcel.area = footprint.width * footprint.depth;
    parcel.road_id = road; parcel.road_access = road ? 1.0 : 0.0;
    parcel.land_use = spec->use; parcel.maximum_density = spec->density;
    parcels_.push_back(parcel); rebuild_chunk_index();
    BuildingEntity entity{};
    entity.asset_id = fallback_asset_for(spec->use, spec->density, next_building_id_);
    entity.land_use = spec->use; entity.development_level = spec->density;
    entity.floor_count = spec->floors; entity.floor_area = parcel.area * .55 * spec->floors;
    entity.use_shares = {}; entity.use_shares[static_cast<std::size_t>(spec->use)] = 1.0;
    entity.residential_capacity = double(physical_residential_dwelling_units(footprint,
        entity.floor_count, entity.use_shares[0]));
    entity.commercial_capacity = entity.floor_area * entity.use_shares[1] / 20.0;
    entity.industrial_capacity = entity.floor_area * entity.use_shares[2] / 28.0;
    entity.office_capacity = entity.floor_area * entity.use_shares[static_cast<std::size_t>(BuildingUse::Office)] / 22.0;
    entity.employment_capacity = entity.commercial_capacity + entity.industrial_capacity + entity.office_capacity;
    entity.variation_seed = spec->photo_palette_variation && visual_seed!=0 ? visual_seed :
        building::direct_building_variation_seed(*spec,next_building_id_);
    entity.lifecycle = BuildingLifecycleState::Active; entity.construction_cost = paid_cost;
    entity.construction_started_tick = tick; entity.last_tenant_conversion_tick = tick;
    const auto result = create_building({parcel.id, parcel.generation}, entity);
    if (result.id) {
        BuildingAssetBinding binding{result.id, revision, 1.0F, spec->offset_x, spec->offset_z};
        binding.player_placed = true; asset_bindings_.push_back(binding);
        refresh_metrics();
    }
    return result;
}

std::vector<BuildingReference> ParcelBuildingSystem::create_buildings(
    std::span<const BuildingCreationRequest> requests) {
    invalidate_snapshot();
    std::vector<BuildingReference> results;
    results.reserve(requests.size());
    const bool previous_defer = defer_metric_refresh_;
    defer_metric_refresh_ = true;
    try {
        for (const auto& request : requests)
            results.push_back(create_building(request.parcel, request.prototype));
    } catch (...) {
        defer_metric_refresh_ = previous_defer;
        if (!previous_defer) refresh_metrics();
        throw;
    }
    defer_metric_refresh_ = previous_defer;
    if (!previous_defer) refresh_metrics();
    return results;
}

std::array<double, BuildingUseCount> ParcelBuildingSystem::pressure_for(const ParcelRecord& parcel,
    const ParcelDevelopmentInput& input) const noexcept {
    std::array<double, BuildingUseCount> result{};
    const auto utilities=road_utility_service(parcel.road_id,input.utility_service);
    const auto administrative_service = administrative_utility_ratio(input);
    const double utility_core = std::min({utilities[0],utilities[1],utilities[2],road_utility_access_enabled_ ? 1.0 : input.utility_capacity, administrative_service});
    for (std::size_t use = 0; use < result.size(); ++use) {
        const double access = std::clamp(input.accessibility * 0.65 + input.rail_accessibility * 0.35, 0.0, 1.0);
        const double utility = std::min(administrative_service, std::clamp(utility_core + (use == static_cast<std::size_t>(BuildingUse::Commercial) ? input.utility_service[4] * 0.10 : 0.0), 0.0, 1.0));
        const double freight = use == static_cast<std::size_t>(BuildingUse::Industrial) || use == static_cast<std::size_t>(BuildingUse::Commercial) || use == static_cast<std::size_t>(BuildingUse::Mixed)
            ? input.freight_accessibility : 0.5;
        const double vacancy_penalty = std::max(
            std::clamp(input.vacancy[use], 0.0, 1.0),
            input.committed_capacity[use] > 0.0 ?
                std::clamp(input.committed_vacancy[use], 0.0, 1.0) : 0.0) * 0.30;
        const double space_penalty = std::clamp(input.available_floor_space[use] /
            std::max(1.0, parcel.area * 8.0), 0.0, 1.0) * 0.12;
        const auto building_use = static_cast<BuildingUse>(use);
        const double signal = input.demand[use] * 0.30 + input.land_value_for(building_use) * 0.12 + access * 0.14 + parcel.road_access * 0.08 +
            utility * 0.12 + input.civic_quality * 0.05 + freight * 0.06 + input.municipality_condition * 0.05 +
            input.construction_material_availability * 0.04 - input.tax_burden_for(building_use) * 0.10 - vacancy_penalty - space_penalty;
        result[use] = std::clamp(signal, 0.0, 1.0);
    }
    return result;
}

ParcelDevelopmentEvaluation ParcelBuildingSystem::evaluate_development_record(
    const ParcelRecord& parcel, const ParcelDevelopmentInput& input) const noexcept {
    if (parcel.building.id != 0U ||
        parcel.development_state == ParcelDevelopmentState::Demolished)
        return {};
    if (!municipal_land_holdings_.empty()) {
        const auto holding = std::lower_bound(municipal_land_holdings_.begin(),
            municipal_land_holdings_.end(), parcel.id,
            [](const MunicipalLandHolding& item, ParcelId id) {
                return item.parcel_id < id;
            });
        if (holding != municipal_land_holdings_.end() &&
            holding->parcel_id == parcel.id &&
            holding->parcel_generation == parcel.generation)
            return {};
    }
    const auto mixed_index = static_cast<std::size_t>(BuildingUse::Mixed);
    const auto use_index = parcel.land_use == BuildingUse::Mixed ?
        (input.demand[mixed_index] > 0.0 ? mixed_index :
            static_cast<std::size_t>(std::max_element(parcel.development_pressure.begin(),
                parcel.development_pressure.end()) - parcel.development_pressure.begin())) :
        static_cast<std::size_t>(parcel.land_use);
    const auto use = static_cast<BuildingUse>(use_index);
    const auto pressure = parcel.development_pressure[use_index];
    return {use, pressure, rejection_for(parcel, input, use, pressure)};
}

ParcelDevelopmentEvaluation ParcelBuildingSystem::evaluate_development(
    ParcelReference parcel_reference, const ParcelDevelopmentInput& input) const noexcept {
    const auto* parcel = find(parcel_reference);
    return parcel == nullptr ? ParcelDevelopmentEvaluation{} :
        evaluate_development_record(*parcel, input);
}

DevelopmentRejectionReason ParcelBuildingSystem::rejection_for(const ParcelRecord& parcel,
    const ParcelDevelopmentInput& input, BuildingUse use, double pressure) const noexcept {
    const bool starter_home = input.starter_bootstrap &&
        next_building_id_ == 1U && buildings_.empty() &&
        (use == BuildingUse::Residential || use == BuildingUse::Mixed);
    if (!input.development_enabled)
        return DevelopmentRejectionReason::InsufficientDevelopmentPressure;
    if (parcel.road_access < config_.road_access_threshold) return DevelopmentRejectionReason::NoRoadAccess;
    if (parcel.area < config_.minimum_area) return DevelopmentRejectionReason::ParcelTooSmall;
    if (parcel.land_use != use && parcel.land_use != BuildingUse::Mixed) return DevelopmentRejectionReason::ZoningMismatch;
    const auto utilities=road_utility_service(parcel.road_id,input.utility_service);
    const double utility_core = std::min({utilities[0],utilities[1],utilities[2],road_utility_access_enabled_ ? 1.0 : input.utility_capacity, administrative_utility_ratio(input)});
    if (utility_core < config_.minimum_utility_service) return DevelopmentRejectionReason::UtilityShortage;
    if (!starter_home && input.land_value_for(use) < config_.minimum_land_value)
        return DevelopmentRejectionReason::LandValueTooLow;
    if ((use == BuildingUse::Industrial || use == BuildingUse::Commercial) && input.freight_accessibility < config_.minimum_freight_access) return DevelopmentRejectionReason::FreightConstraint;
    // A permit is a supply commitment. Do not issue another one while the
    // active + construction pipeline already leaves more than a healthy
    // market buffer vacant. The starter home is the only exception needed to
    // bootstrap an empty city.
    if (!starter_home && !committed_market_can_expand(input, use))
        return DevelopmentRejectionReason::InsufficientDevelopmentPressure;
    if (!starter_home && pressure < config_.development_threshold)
        return DevelopmentRejectionReason::InsufficientDevelopmentPressure;
    return DevelopmentRejectionReason::None;
}

BuildingReference ParcelBuildingSystem::start_development(ParcelRecord& parcel, BuildingUse use,
    const ParcelDevelopmentInput& input, std::uint64_t tick_value,
    double residential_credit_floor) {
    if (administrative_utility_ratio(input) < config_.minimum_utility_service) return {};
    if (can_sell_municipal_land({parcel.id, parcel.generation})) return {};
    // The citywide contractor pool includes imported manufacturing inputs and
    // is not an inventory already delivered to this particular parcel.
    if (private_development_parcel_access_required_ && !private_development_reachable(parcel)) return {};
    BuildingEntity building{}; building.asset_id = 1U + static_cast<std::uint64_t>(use) * 10U;
    building.variation_seed = splitmix64(config_.seed ^ next_building_id_);
    const double intensity = development_intensity(input, use);
    auto target_density = intensity >= 0.72 ? DevelopmentDensity::High : intensity >= 0.45 ? DevelopmentDensity::Medium : DevelopmentDensity::Low;
    target_density = std::min(target_density, parcel.maximum_density);
    const bool first_starter_home = input.starter_bootstrap &&
        next_building_id_ == 1U && buildings_.empty() &&
        (use == BuildingUse::Residential || use == BuildingUse::Mixed);
    if (first_starter_home)
        target_density = DevelopmentDensity::Low;
    const auto apply_density = [&](DevelopmentDensity level) {
        building.development_level = level;
        building.asset_id = fallback_asset_for(use, building.development_level,
            building.variation_seed);
        const std::uint16_t floors = floors_for(building.development_level);
        building.floor_count = floors; building.floor_area = parcel.area * 0.55 * static_cast<double>(floors); building.land_use = use;
        building.use_shares = {};
        if (use == BuildingUse::Mixed) building.use_shares = mixed_tenant_shares(input);
        else building.use_shares[static_cast<std::size_t>(use)] = 1.0;
        building.residential_capacity = static_cast<double>(physical_residential_dwelling_units(
            parcel.footprint, building.floor_count, building.use_shares[0]));
        building.commercial_capacity = building.floor_area * building.use_shares[1] / 20.0;
        building.industrial_capacity = building.floor_area * building.use_shares[2] / 28.0;
        building.office_capacity = building.floor_area * building.use_shares[static_cast<std::size_t>(BuildingUse::Office)] / 22.0;
        building.employment_capacity = building.commercial_capacity + building.industrial_capacity + building.office_capacity;
        building.construction_duration = building.development_level == DevelopmentDensity::High ? config_.construction_duration_high : building.development_level == DevelopmentDensity::Medium ? config_.construction_duration_medium : config_.construction_duration_low;
        building.construction_cost = private_building_cost_scale * building.floor_area * (1.0 + static_cast<double>(building.development_level) * 0.35) / std::max(0.25, input.construction_material_availability);
    };
    building.lifecycle = BuildingLifecycleState::UnderConstruction; building.condition = 1.0; building.construction_started_tick = tick_value;
    building.construction_year = current_calendar_year_;
    building.last_tenant_conversion_tick = tick_value;
    apply_density(target_density);
    const bool needs_external_bootstrap = private_construction_budget_enabled_ &&
        building.construction_cost > private_construction_budget_remaining_ + 1.0e-6;
    const bool mortgage_home = input.mortgage_available &&
        (use == BuildingUse::Residential || use == BuildingUse::Mixed);
    const bool business_loan = input.business_loan_available &&
        use != BuildingUse::Residential && use != BuildingUse::Mixed;
    if (needs_external_bootstrap && !private_development_parcel_access_required_ &&
        (first_starter_home || mortgage_home || business_loan)) {
        // The off-map contractor imports its own materials and labor. Its
        // private credit line scales with the established lot-size ceiling,
        // so an oversized explicit parcel cannot mint unbounded resources.
        const auto capital = std::clamp(input.external_bootstrap_capital_index,
            0.0, 1.0);
        const auto imports = std::clamp(input.external_bootstrap_import_index,
            0.0, 1.0);
        const auto credit = private_building_cost_scale * config_.maximum_frontage * config_.usable_depth *
            0.55 * static_cast<double>(floors_for(DevelopmentDensity::Low)) *
            1.25 * std::min(capital, imports);
        const auto imported_cost = private_building_cost_scale * building.floor_area;
        if (std::isfinite(credit) && imported_cost <= credit + 1.0e-6) {
            building.construction_cost = imported_cost;
            building.external_bootstrap_financed = true;
        }
    }
    std::optional<PrivateDevelopmentLedger> staged_ledger;
    bool privately_procured = false;
    if (needs_external_bootstrap && !building.external_bootstrap_financed) {
        if (building.development_level != DevelopmentDensity::Low) {
            // Finite external credit finances starter low-density builds first;
            // later density upgrades use the local contractor pool once funded.
            apply_density(DevelopmentDensity::Low);
        }
        const auto& market = private_development_market_;
        const auto units = building.floor_area *
            (1.0 + static_cast<double>(building.development_level) * 0.35);
        const auto price = building.construction_cost / units * market.package_price_index;
        const auto credit = private_building_cost_scale * config_.maximum_frontage * config_.usable_depth * 0.55 *
            static_cast<double>(floors_for(DevelopmentDensity::Low)) * 1.25 *
            std::min(market.external_capital_index, market.external_import_index);
        const bool housing_project = use == BuildingUse::Residential || use == BuildingUse::Mixed;
        if (input.private_investment_wait_for_residents && !first_starter_home) return {};
        if (!market.enabled || !private_development_dispatch_initialized_ ||
            building.development_level != DevelopmentDensity::Low ||
            !private_development_reachable(parcel) ||
            !std::isfinite(units) || units <= 0.0 || !std::isfinite(price) || price <= 0.0 ||
            !std::isfinite(credit) || credit <= 0.0 || units * price > credit ||
            tick_value == std::numeric_limits<std::uint64_t>::max()) return {};
        staged_ledger = private_development_ledger_;
        if (!staged_ledger->state().initialized &&
            !staged_ledger->configure({credit, market.annual_interest_rate}, tick_value / 2400U)) return {};
        // A falling current external credit index blocks new exposure without
        // rewriting the contract or deleting old principal/reservations.
        if (staged_ledger->state().principal + staged_ledger->state().reserved + units * price > credit) return {};
        const auto allocation_credit = std::min(credit,
            staged_ledger->state().terms.principal_limit);
        if (!housing_project && staged_ledger->state().principal +
            staged_ledger->state().reserved + units * price +
            residential_credit_floor > allocation_credit) return {};
        const PrivateDevelopmentOwner owner{parcel.id, parcel.generation,
            next_building_id_, 1U, tick_value + 1U};
        const auto reserved = staged_ledger->reserve(next_building_id_, owner, units, price, tick_value / 2400U);
        if (!reserved || !reserved.applied) return {};
        privately_procured = true;
        building.private_ledger_owned = true;
        building.construction_cost = units * price;
        // Existing visual progress guards future starts. Completion below also
        // explicitly checks delivery; no free elapsed work accrues while waiting.
        building.construction_started_tick = std::numeric_limits<std::uint64_t>::max();
    }
    building.tax_base_contribution = building.floor_area * input.land_value_for(use); parcel.land_use = use;
    const auto result = create_building({parcel.id, parcel.generation}, building);
    if (result.id != 0U) {
        if (privately_procured && staged_ledger) private_development_ledger_ = std::move(*staged_ledger);
        if (private_construction_budget_enabled_ &&
            !building.external_bootstrap_financed && !privately_procured)
            private_construction_budget_remaining_ = std::max(0.0,
                private_construction_budget_remaining_ - building.construction_cost);
        ++metrics_.construction_starts;
        parcel.development_state = ParcelDevelopmentState::UnderConstruction;
        if (const auto* created = std::as_const(*this).find(result)) bind_asset(*created, parcel);
        if (!defer_metric_refresh_) refresh_metrics();
    }
    return result;
}

bool ParcelBuildingSystem::start_redevelopment(BuildingEntity& building,
    const ParcelDevelopmentInput& input, std::uint64_t tick_value) {
    if (administrative_utility_ratio(input) < config_.minimum_utility_service) return false;
    if (const auto* binding = asset_binding(building.id); binding && binding->player_placed) return false;
    if (building.development_level == DevelopmentDensity::High ||
        !input.development_enabled || input.construction_material_availability < 0.25 ||
        !committed_market_can_expand(input, building.land_use)) return false;
    auto* parcel = find_mutable(building.parcel);
    if (parcel == nullptr) return false;
    if (private_development_parcel_access_required_ && !private_development_reachable(*parcel)) return false;
    if (road_utility_access(parcel->road_id) != 7) return false;
    const auto services=road_utility_service(parcel->road_id,input.utility_service);
    if (road_utility_access_enabled_ && *std::min_element(services.begin(),services.end())<config_.minimum_utility_service) return false;
    if (building.development_level >= parcel->maximum_density) return false;
    const auto next_density = building.development_level == DevelopmentDensity::Low ?
        DevelopmentDensity::Medium : DevelopmentDensity::High;
    const auto next_cost = private_building_cost_scale * parcel->area * 0.55 *
        static_cast<double>(floors_for(next_density)) *
        (1.0 + static_cast<double>(next_density) * 0.35) /
        std::max(0.25, input.construction_material_availability);
    if (private_construction_budget_enabled_ &&
        next_cost > private_construction_budget_remaining_ + 1.0e-6)
        return false;
    building.development_level = building.development_level == DevelopmentDensity::Low ?
        DevelopmentDensity::Medium : DevelopmentDensity::High;
    building.asset_id = fallback_asset_for(building.land_use,
        building.development_level, building.variation_seed);
    building.floor_count = floors_for(building.development_level);
    building.floor_area = parcel->area * 0.55 * static_cast<double>(building.floor_count);
    if (building.land_use == BuildingUse::Mixed)
        building.use_shares = mixed_tenant_shares(input);
    building.residential_capacity = static_cast<double>(physical_residential_dwelling_units(
        parcel->footprint, building.floor_count, building.use_shares[0]));
    building.commercial_capacity = building.floor_area * building.use_shares[1] / 20.0;
    building.industrial_capacity = building.floor_area * building.use_shares[2] / 28.0;
    building.office_capacity = building.floor_area *
        building.use_shares[static_cast<std::size_t>(BuildingUse::Office)] / 22.0;
    building.employment_capacity = building.commercial_capacity +
        building.industrial_capacity + building.office_capacity;
    building.residential_occupancy = std::min(building.residential_occupancy,
        building.residential_capacity);
    building.commercial_occupancy = std::min(building.commercial_occupancy,
        building.commercial_capacity);
    building.industrial_occupancy = std::min(building.industrial_occupancy,
        building.industrial_capacity);
    building.office_occupancy = std::min(building.office_occupancy, building.office_capacity);
    building.employment_occupancy = building.commercial_occupancy +
        building.industrial_occupancy + building.office_occupancy;
    building.lifecycle = BuildingLifecycleState::UnderConstruction;
    building.construction_started_tick = tick_value;
    building.construction_year = current_calendar_year_;
    building.last_tenant_conversion_tick = tick_value;
    building.construction_duration = building.development_level == DevelopmentDensity::High ?
        config_.construction_duration_high : config_.construction_duration_medium;
    building.construction_cost = private_building_cost_scale * building.floor_area *
        (1.0 + static_cast<double>(building.development_level) * 0.35) /
        std::max(0.25, input.construction_material_availability);
    if (private_construction_budget_enabled_)
        private_construction_budget_remaining_ = std::max(0.0,
            private_construction_budget_remaining_ - building.construction_cost);
    building.tax_base_contribution = building.floor_area * input.land_value_for(building.land_use);
    parcel->development_state = ParcelDevelopmentState::UnderConstruction;
    bind_asset(building, *parcel);
    ++metrics_.redevelopment_count;
    ++metrics_.construction_starts;
    return true;
}

void ParcelBuildingSystem::update_building(BuildingEntity& building, const ParcelDevelopmentInput& input,
    std::uint64_t tick_value) {
    if (building.lifecycle == BuildingLifecycleState::Demolished) return;
    // Fire-destroyed shells stay unusable until the player clears/rebuilds them.
    if (const auto* fire = fire_state({building.id, building.generation});
        fire && (fire->phase == BuildingFirePhase::Burned || fire->intensity >= 0.5F)) return;
    ++building.age_ticks;
    if (building.lifecycle == BuildingLifecycleState::UnderConstruction) {
        const auto* order = construction_is_externally_procured(building.id)
            ? private_development_ledger_.find_order(building.id) : nullptr;
        const bool paid_package = order && !order->cancelled &&
            order->consumed_units >= order->requested_units;
        if (order && !paid_package) return;
        if (tick_value >= building.construction_started_tick &&
            tick_value - building.construction_started_tick >= building.construction_duration &&
            (paid_package || input.construction_material_availability >= 0.25)) {
            building.lifecycle = BuildingLifecycleState::Active; ++metrics_.construction_completions;
            if (auto* parcel = find_mutable(building.parcel)) parcel->development_state = ParcelDevelopmentState::Developed;
        }
        return;
    }
    const auto* binding = asset_binding(building.id);
    const bool player_placed = binding && binding->player_placed;
    if (building.lifecycle == BuildingLifecycleState::RedevelopmentCandidate) {
        if (!player_placed && start_redevelopment(building, input, tick_value)) return;
        // A blocked redevelopment must keep receiving market/condition updates.
        // A pinned candidate can also exist in an older save. Resume ordinary
        // operation while demand, regulation or construction resources prevent
        // rebuilding; neither case freezes occupancy or economic health.
        building.lifecycle = building.condition <= config_.abandonment_condition ?
            BuildingLifecycleState::Abandoned : BuildingLifecycleState::Active;
        if (auto* parcel = find_mutable(building.parcel))
            parcel->development_state = ParcelDevelopmentState::Developed;
    }
    if (building.land_use == BuildingUse::Mixed &&
        (building.lifecycle == BuildingLifecycleState::Active ||
            building.lifecycle == BuildingLifecycleState::Declining)) {
        if (tick_value > building.last_tenant_conversion_tick) {
            constexpr double year_ticks = 28'800.0;
            const auto elapsed = std::min<std::uint64_t>(
                tick_value - building.last_tenant_conversion_tick, 5U * 28'800U);
            const auto turnover = std::min(0.40, 1.0 -
                std::exp(-static_cast<double>(elapsed) / (2.0 * year_ticks)));
            const auto desired = mixed_tenant_shares(input);
            for (std::size_t use = 0; use < BuildingUseCount; ++use)
                building.use_shares[use] += (desired[use] - building.use_shares[use]) * turnover;
            const auto office = static_cast<std::size_t>(BuildingUse::Office);
            building.use_shares[office] = std::max(0.0, 1.0 -
                building.use_shares[0] - building.use_shares[1] -
                building.use_shares[2] - building.use_shares[3]);
            const auto* residential_parcel = std::as_const(*this).find(building.parcel);
            building.residential_capacity = residential_parcel ?
                static_cast<double>(physical_residential_dwelling_units(
                    residential_parcel->footprint, building.floor_count, building.use_shares[0])) : 0.0;
            building.commercial_capacity = building.floor_area * building.use_shares[1] / 20.0;
            building.industrial_capacity = building.floor_area * building.use_shares[2] / 28.0;
            building.office_capacity = building.floor_area * building.use_shares[office] / 22.0;
            building.employment_capacity = building.commercial_capacity +
                building.industrial_capacity + building.office_capacity;
            building.residential_occupancy = std::min(building.residential_occupancy,
                building.residential_capacity);
            building.commercial_occupancy = std::min(building.commercial_occupancy,
                building.commercial_capacity);
            building.industrial_occupancy = std::min(building.industrial_occupancy,
                building.industrial_capacity);
            building.office_occupancy = std::min(building.office_occupancy,
                building.office_capacity);
            building.last_tenant_conversion_tick = tick_value;
        }
    }
    const auto smooth = config_.occupancy_smoothing;
    // Demand decides whether new development starts. Occupancy is an outcome of
    // the authoritative household/job markets, represented here by vacancy.
    // Multiplying by demand a second time made visible buildings disagree with
    // actual households and workers and produced artificial 80%+ vacancy.
    const auto target_residential = building.residential_capacity *
        std::clamp(1.0 - input.vacancy[0], 0.0, 1.0);
    const auto market_found = building_market_viability_.find(building.id);
    const auto market_viability = market_found == building_market_viability_.end() ?
        1.0 : market_found->second;
    const auto target_commercial = building.commercial_capacity *
        std::clamp(1.0 - input.vacancy[1], 0.0, 1.0) * market_viability;
    const auto target_industrial = building.industrial_capacity *
        std::clamp(1.0 - input.vacancy[2], 0.0, 1.0) * market_viability;
    const auto target_office = building.office_capacity * std::clamp(
        1.0 - input.vacancy[static_cast<std::size_t>(BuildingUse::Office)], 0.0, 1.0) * market_viability;
    building.residential_occupancy += (target_residential - building.residential_occupancy) * smooth;
    building.commercial_occupancy += (target_commercial - building.commercial_occupancy) * smooth;
    building.industrial_occupancy += (target_industrial - building.industrial_occupancy) * smooth;
    building.office_occupancy += (target_office - building.office_occupancy) * smooth;
    building.employment_occupancy = building.commercial_occupancy + building.industrial_occupancy + building.office_occupancy;
    const double total_capacity = building.residential_capacity + building.employment_capacity;
    const double total_occupancy = building.residential_occupancy + building.employment_occupancy;
    const double occupancy_ratio = total_capacity > 0.0 ? total_occupancy / total_capacity : 1.0;
    // The first privately financed dwelling is the region's settlement
    // invitation. A zero-population city cannot fill it before it exists, so
    // ordinary vacancy decay would erase the only receiving capacity before
    // the first household arrives. Keep that one building market-ready for
    // two in-game years; fire/damage paths above remain authoritative.
    if (building.external_bootstrap_financed &&
        building.lifecycle == BuildingLifecycleState::Active &&
        building.condition >= 0.95 &&
        building.residential_occupancy < 0.5 &&
        tick_value >= building.construction_started_tick &&
        tick_value - building.construction_started_tick <= 2U * 28'800U) {
        return;
    }
    const auto* service_parcel = std::as_const(*this).find(building.parcel);
    const auto utilities = service_parcel ? road_utility_service(service_parcel->road_id,input.utility_service) : std::array<double,3>{};
    const double service = std::min({utilities[0],utilities[1],utilities[2],administrative_utility_ratio(input)});
    building.operating_viability = std::clamp(occupancy_ratio * 0.55 + service * 0.20 + input.accessibility * 0.15 + input.land_value_for(building.land_use) * 0.10 - input.tax_burden_for(building.land_use) * 0.10 -
        (1.0 - market_viability) * 0.35, 0.0, 1.0);
    if (occupancy_ratio < config_.decline_occupancy || building.operating_viability < 0.28) {
        building.condition = std::max(0.0, building.condition -
            config_.condition_decay * (1.0 +
                (1.0 - market_viability) * 3.0));
        if (building.lifecycle == BuildingLifecycleState::Active) building.lifecycle = BuildingLifecycleState::Declining;
        if (building.condition <= config_.abandonment_condition) building.lifecycle = BuildingLifecycleState::Abandoned;
    } else {
        building.condition = std::min(1.0, building.condition + config_.condition_recovery);
        if ((building.lifecycle == BuildingLifecycleState::Declining || building.lifecycle == BuildingLifecycleState::Abandoned) && occupancy_ratio >= config_.recovery_occupancy) building.lifecycle = BuildingLifecycleState::Active;
    }
    const double demand_pressure = std::clamp(
        input.demand[static_cast<std::size_t>(building.land_use)] * occupancy_ratio, 0.0, 1.0);
    const double redevelopment = input.land_value_for(building.land_use) * 0.35 +
        input.accessibility * 0.30 + demand_pressure * 0.25 +
        input.rail_accessibility * 0.15 + (1.0 - building.condition) * 0.05;
    if (!player_placed && redevelopment >= config_.redevelopment_threshold && building.development_level != DevelopmentDensity::High && building.age_ticks > 256U) {
        building.lifecycle = BuildingLifecycleState::RedevelopmentCandidate;
        if (auto* parcel = find_mutable(building.parcel)) parcel->development_state = ParcelDevelopmentState::RedevelopmentCandidate;
    }
}

ParcelBuildingMetrics ParcelBuildingSystem::tick(std::uint64_t tick_value,
    std::span<const ParcelDevelopmentInput> inputs, bool force) {
    invalidate_snapshot();
    tick_profile_ms_ = {};
    auto phase_start = std::chrono::steady_clock::now();
    const auto finish_phase = [&](std::size_t phase) {
        const auto now = std::chrono::steady_clock::now();
        tick_profile_ms_[phase] = std::chrono::duration<double, std::milli>(now - phase_start).count();
        phase_start = now;
    };
    if (inputs.size() != dirty_chunks_.size()) { metrics_.stable = false; return metrics_; }
    if (!force && has_update_tick_ && tick_value - last_update_tick_ < config_.update_period) return metrics_;
    if (private_development_ledger_.state().initialized &&
        !private_development_ledger_.accrue(tick_value / 2400U)) {
        metrics_.stable = false;
        return metrics_;
    }
    std::uint32_t evaluated = 0U, starts = 0U;
    // Scale permit throughput slowly with the developed map rather than
    // allowing every eligible lot to break ground in the same update. Four
    // deterministic permit cohorts spread a zoning wave over several updates
    // without persisting another timer in every parcel.
    const auto natural_start_limit = static_cast<std::uint32_t>(std::clamp<std::size_t>(
        2U + parcels_.size() / 128U, 2U, 8U));
    const auto start_limit = std::min(config_.maximum_starts, natural_start_limit);
    constexpr std::uint64_t permit_cohorts = 4U;
    const auto permit_cohort = (tick_value / std::max<std::uint64_t>(1U,
        config_.update_period)) % permit_cohorts;
    // Protect one feasible housing quote inside the EXISTING unused line.
    // This is derived allocation, never a ledger reservation/cash/debt entry.
    // Scan a bounded set, in stable chunk/parcel order; do not issue a permit
    // or relax smoothed pressure, utility, land, vacancy or delivery checks.
    const bool full_housing_market = std::any_of(inputs.begin(), inputs.end(),
        [](const auto& input) { return input.residential_credit_priority; });
    std::array<bool, BuildingUseCount> business_credit_wait{};
    if (full_housing_market) {
        std::array<double, BuildingUseCount> capacity{}, vacant{};
        for (const auto& input : inputs) {
            for (const auto use : {BuildingUse::Residential, BuildingUse::Commercial, BuildingUse::Industrial, BuildingUse::Office}) {
                const auto index = static_cast<std::size_t>(use);
                capacity[index] += input.committed_capacity[index];
                vacant[index] += input.committed_capacity[index] * input.committed_vacancy[index];
            }
        }
        for (const auto use : {BuildingUse::Residential, BuildingUse::Commercial, BuildingUse::Industrial, BuildingUse::Office}) {
            const auto index = static_cast<std::size_t>(use);
            business_credit_wait[index] = capacity[index] > 0.0 &&
                vacant[index] > capacity[index] * healthy_committed_vacancy(use);
        }
        business_credit_wait[static_cast<std::size_t>(BuildingUse::Mixed)] = business_credit_wait[0];
    }
    double residential_credit_floor = std::numeric_limits<double>::infinity();
    std::uint32_t housing_evaluations = 0U;
    for (std::size_t chunk = 0; chunk < inputs.size(); ++chunk) {
        const auto& input = inputs[chunk];
        if (!input.residential_credit_priority) continue;
        for (const auto& parcel : parcels_for_chunk(static_cast<std::uint32_t>(chunk))) {
            if (housing_evaluations++ >= config_.maximum_parcel_evaluations) break;
            if (parcel.building.id != 0U || parcel.land_use != BuildingUse::Residential ||
                can_sell_municipal_land({parcel.id, parcel.generation}) ||
                parcel.development_state == ParcelDevelopmentState::Demolished) continue;
            const auto raw = pressure_for(parcel, input)[0];
            if (rejection_for(parcel, input, BuildingUse::Residential, raw) !=
                DevelopmentRejectionReason::None) continue;
            const auto intensity = development_intensity(input, BuildingUse::Residential);
            const auto density = std::min(intensity >= 0.72 ? DevelopmentDensity::High :
                intensity >= 0.45 ? DevelopmentDensity::Medium : DevelopmentDensity::Low,
                parcel.maximum_density);
            if (density != DevelopmentDensity::Low || !private_development_market_.enabled ||
                !private_development_dispatch_initialized_ ||
                !private_development_reachable(parcel)) continue;
            const auto quote = parcel.area * 0.55 * static_cast<double>(floors_for(density)) /
                std::max(0.25, input.construction_material_availability) *
                private_development_market_.package_price_index;
            const auto& ledger = private_development_ledger_.state();
            const auto current_credit = config_.maximum_frontage * config_.usable_depth *
                0.55 * static_cast<double>(floors_for(DevelopmentDensity::Low)) * 1.25 *
                std::min(private_development_market_.external_capital_index,
                    private_development_market_.external_import_index);
            const auto available_credit = std::min(current_credit,
                ledger.initialized ? ledger.terms.principal_limit : current_credit) -
                ledger.principal - ledger.reserved;
            if (std::isfinite(quote) && quote > 0.0 && quote <= available_credit)
                residential_credit_floor = std::min(residential_credit_floor, quote);
        }
        if (housing_evaluations >= config_.maximum_parcel_evaluations) break;
    }
    if (!std::isfinite(residential_credit_floor)) residential_credit_floor = 0.0;
    defer_metric_refresh_ = true;
    for (; evaluated < config_.maximum_parcel_evaluations && !parcels_.empty(); ++evaluated) {
        const auto index = static_cast<std::size_t>(parcel_cursor_++ % parcels_.size()); auto& parcel = parcels_[index];
        if (parcel.building.id != 0U ||
            can_sell_municipal_land({parcel.id, parcel.generation}) ||
            parcel.development_state == ParcelDevelopmentState::Demolished) continue;
        ++metrics_.development_attempts; const auto pressures = pressure_for(parcel, inputs[parcel.chunk_index]);
        for (std::size_t use = 0; use < BuildingUseCount; ++use) parcel.development_pressure[use] += (pressures[use] - parcel.development_pressure[use]) * config_.pressure_smoothing;
        const auto mixed_index = static_cast<std::size_t>(BuildingUse::Mixed);
        // A specifically zoned parcel must evaluate that use. Picking the global
        // maximum pressure first made (for example) residential parcels repeatedly
        // reject themselves as ZoningMismatch when commercial pressure was higher.
        const auto best = parcel.land_use == BuildingUse::Mixed ?
            (inputs[parcel.chunk_index].demand[mixed_index] > 0.0 ? mixed_index :
                static_cast<std::size_t>(std::max_element(parcel.development_pressure.begin(),
                    parcel.development_pressure.end()) - parcel.development_pressure.begin())) :
            static_cast<std::size_t>(parcel.land_use);
        const auto use = static_cast<BuildingUse>(best); auto reason = rejection_for(parcel, inputs[parcel.chunk_index], use, parcel.development_pressure[best]);
        if (reason == DevelopmentRejectionReason::None &&
            inputs[parcel.chunk_index].starter_bootstrap && starts > 0U)
            reason = DevelopmentRejectionReason::RateLimited;
        if (reason == DevelopmentRejectionReason::None && parcels_.size() >= 32U &&
            !inputs[parcel.chunk_index].starter_bootstrap &&
            splitmix64(config_.seed ^ parcel.id) % permit_cohorts != permit_cohort)
            reason = DevelopmentRejectionReason::RateLimited;
        if (reason == DevelopmentRejectionReason::None && starts >= start_limit)
            reason = DevelopmentRejectionReason::RateLimited;
        if (reason != DevelopmentRejectionReason::None) { ++metrics_.rejected_reasons[static_cast<std::size_t>(reason)]; continue; }
        auto financed_input = inputs[parcel.chunk_index];
        // A shared credit line must not pre-finance the same unfilled business
        // market in several chunks while occupied homes await expansion.
        financed_input.private_investment_wait_for_residents =
            financed_input.private_investment_wait_for_residents || business_credit_wait[best];
        if (start_development(parcel, use, financed_input, tick_value,
                residential_credit_floor).id != 0U) {
            ++starts;
            if (use == BuildingUse::Residential || use == BuildingUse::Mixed) {
                residential_credit_floor = 0.0; // the real project now owns its reservation
                if (full_housing_market) {
                    business_credit_wait[0] = true;
                    business_credit_wait[static_cast<std::size_t>(BuildingUse::Mixed)] = true;
                }
            } else if (full_housing_market) business_credit_wait[best] = true;
        }
    }
    defer_metric_refresh_ = false;
    finish_phase(0);
    // Visit each building at most once per update. Reusing the cursor after
    // wrapping used to age a one-building town hundreds of times per tick.
    const auto building_evaluations = std::min<std::size_t>(
        config_.maximum_building_evaluations, buildings_.size());
    for (std::size_t evaluated_buildings = 0; evaluated_buildings < building_evaluations; ++evaluated_buildings) {
        auto& building = buildings_[static_cast<std::size_t>(building_cursor_++ % buildings_.size())];
        const auto* parcel = std::as_const(*this).find(building.parcel);
        if (parcel != nullptr) {
            const auto previous_capacity = capacity_key(building);
            const auto previous_spatial = spatial_key(building);
            const auto previous_body = body_key(building);
            update_building(building, inputs[parcel->chunk_index], tick_value);
            if (previous_capacity != capacity_key(building)) completed_capacity_revision_ = next_derived_revision();
            if (previous_spatial != spatial_key(building)) spatial_revision_ = next_derived_revision();
            if (previous_body != body_key(building)) body_revision_ = next_derived_revision();
        }
    }
    finish_phase(1);
    last_update_tick_ = tick_value; has_update_tick_ = true;
    finish_phase(2);
    // Preserve building-order floating-point sums and the legacy save hash,
    // while sharing the record/parcel reads with metrics instead of walking
    // the entire city a second time for aggregates.
    refresh_metrics(true);
    finish_phase(3);
    // Nested durations can round a few ulps above their parent when converted
    // independently to milliseconds. Timing telemetry must remain nonnegative.
    tick_profile_ms_[3] = std::max(0.0, tick_profile_ms_[3] -
        (tick_profile_ms_[4] + tick_profile_ms_[5]));
    return metrics_;
}

BuildingReference ParcelBuildingSystem::force_develop(ParcelReference parcel_reference,
    const ParcelDevelopmentInput& input, std::uint64_t tick_value) {
    invalidate_snapshot();
    auto* parcel = find_mutable(parcel_reference); if (parcel == nullptr || parcel->building.id != 0U) return {};
    const auto pressure = pressure_for(*parcel, input);
    const auto mixed_index = static_cast<std::size_t>(BuildingUse::Mixed);
    const auto best = parcel->land_use == BuildingUse::Mixed && input.demand[mixed_index] > 0.0
        ? mixed_index
        : static_cast<std::size_t>(std::max_element(pressure.begin(), pressure.end()) - pressure.begin());
    return start_development(*parcel, static_cast<BuildingUse>(best), input, tick_value);
}

bool ParcelBuildingSystem::demolish(BuildingReference reference) {
    invalidate_snapshot();
    auto* building = find_mutable(reference); if (building == nullptr || building->lifecycle == BuildingLifecycleState::Demolished) return false;
    auto* parcel = find_mutable(building->parcel); if (parcel == nullptr || parcel->building.id != building->id || parcel->building.generation != building->generation) return false;
    if (const auto* order = private_development_ledger_.find_order(building->id);
        order && !order->cancelled) {
        const auto month = std::max(private_development_ledger_.state().interest_epoch,
            std::max(last_update_tick_, private_development_market_.goods_update_tick) / 2400U);
        if (order->delivered_units > order->consumed_units) {
            std::uint64_t next_receipt_id = 1U;
            for (const auto& receipt : private_development_ledger_.state().receipts)
                if (receipt.id >= next_receipt_id) next_receipt_id = receipt.id + 1U;
            if (!private_development_ledger_.consume(order->id, next_receipt_id,
                    order->delivered_units - order->consumed_units, month))
                return false;
        }
        if (!private_development_ledger_.cancel(order->id, month)) return false;
    }
    building->private_ledger_owned = false;
    building->lifecycle = BuildingLifecycleState::Demolished; building->residential_occupancy = 0.0; building->commercial_occupancy = 0.0;
    building->industrial_occupancy = 0.0; building->office_occupancy = 0.0; building->employment_occupancy = 0.0; ++building->generation;
    parcel->building = {}; parcel->development_state = ParcelDevelopmentState::Vacant; ++parcel->generation;
    std::erase_if(asset_bindings_, [&](const BuildingAssetBinding& binding) {
        return binding.building_id == reference.id;
    });
    std::erase_if(fires_, [&](const BuildingFireState& fire) {
        return fire.building.id == reference.id;
    });
    completed_capacity_revision_ = next_derived_revision(); spatial_revision_ = next_derived_revision(); body_revision_ = next_derived_revision();
    refresh_metrics(); return true;
}

std::optional<DemolishedBuilding> ParcelBuildingSystem::demolition_record(BuildingReference reference) const {
    const auto* building = find(reference);
    if (building == nullptr || building->lifecycle == BuildingLifecycleState::Demolished) return std::nullopt;
    const auto* parcel = find(building->parcel);
    if (parcel == nullptr) return std::nullopt;
    DemolishedBuilding record{*building, *parcel, std::nullopt};
    if (const auto* binding = asset_binding(building->id)) record.binding = *binding;
    return record;
}

bool ParcelBuildingSystem::restore_demolished(const DemolishedBuilding& record) {
    invalidate_snapshot();
    const auto& original = record.building;
    const auto& lot = record.parcel;
    if (const auto* order = private_development_ledger_.find_order(original.id);
        order && order->cancelled) {
        // Fully paid/completed construction can use ordinary demolition Undo.
        // Its cancelled order, delivered inventory, consumption and debt remain
        // untouched; unfinished cancelled work must never be resurrected.
        if (order->owner.building_id != original.id ||
            order->owner.building_generation != original.generation ||
            original.parcel.id != lot.id || original.parcel.generation != lot.generation ||
            original.lifecycle == BuildingLifecycleState::UnderConstruction ||
            order->delivered_units != order->requested_units ||
            order->consumed_units != order->requested_units) return false;
    }
    if (original.lifecycle == BuildingLifecycleState::Demolished ||
        lot.chunk_index >= parcel_begin_by_chunk_.size()) return false;
    auto* tombstone = find_mutable(BuildingReference{original.id, original.generation + 1U});
    if (tombstone == nullptr || tombstone->lifecycle != BuildingLifecycleState::Demolished) return false;
    // Zoning refreshes re-form vacant lots under new IDs; accept the lot that
    // reproduces the recorded footprint.
    ParcelRecord* parcel = nullptr;
    const auto begin = parcel_begin_by_chunk_[lot.chunk_index];
    for (std::uint32_t i = 0U; i < parcel_count_by_chunk_[lot.chunk_index]; ++i) {
        auto& candidate = parcels_[begin + i];
        if (candidate.building.id != 0U || candidate.development_state != ParcelDevelopmentState::Vacant ||
            candidate.land_use != lot.land_use || candidate.municipality != lot.municipality ||
            can_sell_municipal_land({candidate.id, candidate.generation})) continue;
        const auto& from = candidate.footprint;
        const auto& to = lot.footprint;
        if (candidate.id == lot.id || (
                std::hypot(from.center_x - to.center_x, from.center_z - to.center_z) <= 1.0 &&
                std::abs(from.width - to.width) <= 0.5 && std::abs(from.depth - to.depth) <= 0.5 &&
                rectangular_orientation_delta(from.rotation, to.rotation) <= 0.10)) {
            parcel = &candidate;
            break;
        }
    }
    if (parcel == nullptr) return false;
    *tombstone = original;
    tombstone->parcel = {parcel->id, parcel->generation};
    parcel->building = {original.id, original.generation};
    parcel->development_state = lot.development_state;
    if (record.binding) {
        const auto found = std::lower_bound(asset_bindings_.begin(), asset_bindings_.end(), original.id,
            [](const BuildingAssetBinding& binding, BuildingId id) { return binding.building_id < id; });
        if (found != asset_bindings_.end() && found->building_id == original.id) *found = *record.binding;
        else asset_bindings_.insert(found, *record.binding);
    }
    completed_capacity_revision_ = next_derived_revision(); spatial_revision_ = next_derived_revision(); body_revision_ = next_derived_revision();
    refresh_metrics(); return true;
}

bool ParcelBuildingSystem::damage(BuildingReference reference, double fraction) {
    invalidate_snapshot();
    if (!apply_damage(reference, fraction)) return false;
    refresh_metrics();
    return true;
}

bool ParcelBuildingSystem::apply_damage(BuildingReference reference, double fraction) {
    if (!std::isfinite(fraction) || fraction <= 0.0) return false;
    auto* damaged = find_mutable(reference);
    if (!damaged || damaged->lifecycle == BuildingLifecycleState::Demolished) return false;
    const auto previous = damaged->condition;
    damaged->condition = std::max(0.0, previous - std::min(fraction, 1.0));
    if (damaged->condition == previous) return false;
    if (damaged->condition <= config_.abandonment_condition) {
        damaged->lifecycle = BuildingLifecycleState::Abandoned;
        damaged->residential_occupancy = damaged->commercial_occupancy = 0.0;
        damaged->industrial_occupancy = damaged->office_occupancy = 0.0;
        damaged->employment_occupancy = 0.0;
    } else if (damaged->condition < 0.6) damaged->lifecycle = BuildingLifecycleState::Declining;
    completed_capacity_revision_ = next_derived_revision();
    spatial_revision_ = next_derived_revision();
    body_revision_ = next_derived_revision();
    return true;
}

const BuildingFireState* ParcelBuildingSystem::fire_state(BuildingReference reference) const noexcept {
    const auto it = std::lower_bound(fires_.begin(), fires_.end(), reference.id,
        [](const BuildingFireState& fire, BuildingId id) { return fire.building.id < id; });
    return it != fires_.end() && it->building.id == reference.id &&
        it->building.generation == reference.generation ? &*it : nullptr;
}

bool ParcelBuildingSystem::ignite(BuildingReference reference, std::uint64_t tick_value) {
    invalidate_snapshot();
    const auto* building = std::as_const(*this).find(reference);
    if (building == nullptr || building->lifecycle == BuildingLifecycleState::Demolished ||
        building->lifecycle == BuildingLifecycleState::UnderConstruction ||
        fire_state(reference) != nullptr) return false;
    const auto it = std::lower_bound(fires_.begin(), fires_.end(), reference.id,
        [](const BuildingFireState& fire, BuildingId id) { return fire.building.id < id; });
    fires_.insert(it, BuildingFireState{reference, BuildingFirePhase::Ignition, 0.12F, 0U, tick_value});
    recompute_hash();
    return true;
}

bool ParcelBuildingSystem::extinguish(BuildingReference reference) {
    invalidate_snapshot();
    const auto* current = fire_state(reference);
    if (current == nullptr || current->phase == BuildingFirePhase::Dying ||
        current->phase == BuildingFirePhase::Burned) return false;
    auto& fire = fires_[static_cast<std::size_t>(current - fires_.data())];
    fire.phase = BuildingFirePhase::Dying;
    fire.phase_ticks = 0U;
    recompute_hash();
    return true;
}

void ParcelBuildingSystem::advance_fires(std::uint64_t tick_value) {
    invalidate_snapshot();
    bool changed = false;
    bool damaged = false;
    // Public mutable building/parcel access can leave stale fire references.
    // Keep the original publication points for that invalid input: a dying
    // stale fire may be removed after the last damage validation, and moving
    // that validation would otherwise change the observable stable metric.
    std::optional<bool> batch_damage;
    const auto fire_damage = [&](BuildingReference reference, double fraction) {
        // Decide once, before the first building mutation. Idle and phase-only
        // updates retain their previous cost without any target lookups.
        if (!batch_damage.has_value())
            batch_damage = std::all_of(fires_.begin(), fires_.end(),
                [&](const BuildingFireState& fire) {
                    const auto* source = std::as_const(*this).find(fire.building);
                    return source != nullptr && source->lifecycle != BuildingLifecycleState::Demolished;
                });
        if (*batch_damage) damaged = apply_damage(reference, fraction) || damaged;
        else (void)damage(reference, fraction);
    };
    for (auto& fire : fires_) {
        // Fire advances once per simulated second; hashing every city building
        // for a visual-only change on all 20 simulation ticks is unnecessary.
        if (tick_value <= fire.last_tick || tick_value - fire.last_tick < 20U ||
            fire.phase == BuildingFirePhase::Burned) continue;
        const auto delta = std::min<std::uint64_t>(tick_value - fire.last_tick, 100'000U);
        if (fire.phase != BuildingFirePhase::Dying)
            fire_damage(fire.building, static_cast<double>(fire.intensity) *
                static_cast<double>(delta) / 3600.0);
        fire.last_tick = tick_value;
        fire.phase_ticks = static_cast<std::uint32_t>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(fire.phase_ticks) + delta, 100'000U));
        switch (fire.phase) {
        case BuildingFirePhase::Ignition:
            fire.intensity = 0.12F + 0.38F * std::min(1.0F, fire.phase_ticks / 100.0F);
            if (fire.phase_ticks >= 100U) { fire.phase = BuildingFirePhase::Growing; fire.phase_ticks = 0U; }
            break;
        case BuildingFirePhase::Growing:
            fire.intensity = 0.5F + 0.5F * std::min(1.0F, fire.phase_ticks / 1200.0F);
            if (fire.phase_ticks >= 1200U) { fire.phase = BuildingFirePhase::FullyDeveloped; fire.phase_ticks = 0U; }
            break;
        case BuildingFirePhase::FullyDeveloped:
            fire.intensity = 1.0F;
            if (fire.phase_ticks >= 2400U) { fire.phase = BuildingFirePhase::Dying; fire.phase_ticks = 0U; }
            break;
        case BuildingFirePhase::Dying:
            fire.intensity = std::max(0.0F, fire.intensity - static_cast<float>(delta) / 400.0F);
            if (fire.intensity <= 0.0F) {
                const auto* source = std::as_const(*this).find(fire.building);
                if (source != nullptr && source->condition <= config_.abandonment_condition) {
                    fire_damage(fire.building, 1.0);
                    fire.phase = BuildingFirePhase::Burned;
                }
                fire.phase_ticks = 0U;
            }
            break;
        case BuildingFirePhase::Burned: break;
        }
        changed = true;
    }
    // A prompt response leaves a usable building with repairable condition.
    // Only severe damage remains as a persistent burned shell.
    std::erase_if(fires_, [&](const BuildingFireState& fire) {
        if (fire.phase != BuildingFirePhase::Dying || fire.intensity > 0.0F) return false;
        const auto* source = std::as_const(*this).find(fire.building);
        return source == nullptr || source->condition > config_.abandonment_condition;
    });
    // No callbacks or metric observers run within this loop. Preserve every
    // damage operation and revision, then publish/validate the completed batch.
    if (damaged) refresh_metrics();
    if (changed) recompute_hash();
}

ParcelFootprint fitted_building_occupancy_footprint(
    const ParcelFootprint& parcel, double authored_width, double authored_depth,
    double selected_scale, double offset_x, double offset_z) noexcept {
    if (!std::isfinite(parcel.width) || !std::isfinite(parcel.depth) ||
        !std::isfinite(authored_width) || !std::isfinite(authored_depth) ||
        !std::isfinite(selected_scale) || parcel.width <= 0.0 || parcel.depth <= 0.0 ||
        authored_width <= 0.0 || authored_depth <= 0.0 || selected_scale <= 0.0)
        return parcel;
    const auto parcel_fit_scale = std::min(parcel.width / authored_width,
        parcel.depth / authored_depth);
    const auto scale = std::max(0.05, std::min(selected_scale, parcel_fit_scale));
    const auto building_width = std::min(parcel.width,
        std::max(1.0, authored_width * scale));
    const auto building_depth = std::min(parcel.depth,
        std::max(1.0, authored_depth * scale));
    auto occupied = parcel;
    occupied.width = building_width;
    occupied.depth = building_depth;
    const auto local_x=std::clamp(std::isfinite(offset_x)?offset_x:0.0,
        -(parcel.width-building_width)*.5,(parcel.width-building_width)*.5);
    const auto local_z=std::clamp(std::isfinite(offset_z)?offset_z:0.0,
        -(parcel.depth-building_depth)*.5,(parcel.depth-building_depth)*.5);
    occupied.center_x+=std::cos(parcel.rotation)*local_x-std::sin(parcel.rotation)*local_z;
    occupied.center_z+=std::sin(parcel.rotation)*local_x+std::cos(parcel.rotation)*local_z;
    return occupied;
}

const ParcelRecord* ParcelBuildingSystem::find(ParcelReference reference) const noexcept {
    // Initial city construction commonly produces dense IDs in storage order.
    // Verify the live record, not a cached assumption: chunk rebuilds may reorder
    // parcels and saved worlds may have gaps. Those cases retain the index lookup.
    if (reference.id != 0U && reference.id <= parcels_.size()) {
        const auto& parcel = parcels_[static_cast<std::size_t>(reference.id - 1U)];
        if (parcel.id == reference.id)
            return parcel.generation == reference.generation ? &parcel : nullptr;
    }
    if (reference.id < dense_parcel_index_.size()) {
        const auto index = dense_parcel_index_[static_cast<std::size_t>(reference.id)];
        if (index < parcels_.size() && parcels_[index].id == reference.id) {
            const auto& parcel = parcels_[index];
            return parcel.generation == reference.generation ? &parcel : nullptr;
        }
    }
    const auto it = parcel_index_by_id_.find(reference.id);
    if (it == parcel_index_by_id_.end() || it->second >= parcels_.size()) return nullptr;
    const auto& parcel = parcels_[it->second];
    return parcel.generation == reference.generation ? &parcel : nullptr;
}
const BuildingEntity* ParcelBuildingSystem::find_building_id(BuildingId id) const noexcept {
    if (id != 0U && id <= buildings_.size()) {
        const auto& building = buildings_[static_cast<std::size_t>(id - 1U)];
        if (building.id == id) return &building;
    }
    const auto it = buildings_ordered_ && !external_mutable_access_ ?
        std::lower_bound(buildings_.begin(), buildings_.end(), id,
            [](const auto& value, BuildingId target) { return value.id < target; }) :
        std::find_if(buildings_.begin(), buildings_.end(),
            [id](const auto& value) { return value.id == id; });
    return it != buildings_.end() && it->id == id ? &*it : nullptr;
}
const BuildingEntity* ParcelBuildingSystem::find(BuildingReference reference) const noexcept {
    const auto* building = find_building_id(reference.id);
    return building && building->generation == reference.generation ? building : nullptr;
}
ParcelRecord* ParcelBuildingSystem::find_mutable(ParcelReference reference) noexcept { return const_cast<ParcelRecord*>(std::as_const(*this).find(reference)); }
BuildingEntity* ParcelBuildingSystem::find_mutable(BuildingReference reference) noexcept { return const_cast<BuildingEntity*>(std::as_const(*this).find(reference)); }
ParcelRecord* ParcelBuildingSystem::find(ParcelReference reference) noexcept {
    auto* result = find_mutable(reference);
    if (result) external_mutable_access_ = true;
    return result;
}
BuildingEntity* ParcelBuildingSystem::find(BuildingReference reference) noexcept {
    auto* result = find_mutable(reference);
    if (result) external_mutable_access_ = true;
    return result;
}

std::span<const ParcelRecord> ParcelBuildingSystem::parcels_for_chunk(std::uint32_t chunk_index) const noexcept {
    if (chunk_index >= parcel_begin_by_chunk_.size()) return {}; return std::span<const ParcelRecord>(parcels_).subspan(parcel_begin_by_chunk_[chunk_index], parcel_count_by_chunk_[chunk_index]);
}

bool ParcelBuildingSystem::occupied_footprint_intersects(
    const ParcelFootprint& footprint) const noexcept {
    return std::any_of(parcels_.begin(), parcels_.end(), [&](const ParcelRecord& parcel) {
        return parcel.building.id != 0U &&
            parcel_footprints_overlap(parcel.footprint, footprint);
    });
}

bool ParcelBuildingSystem::occupied_corridor_intersects(
    std::span<const std::array<double, 2U>> points, double half_width) const noexcept {
    if (!std::isfinite(half_width) || half_width < 0.0 || points.size() < 2U)
        return false;
    return std::any_of(parcels_.begin(), parcels_.end(), [&](const ParcelRecord& parcel) {
        return parcel.building.id != 0U &&
            parcel_footprint_intersects_polyline(parcel.footprint, points, half_width);
    });
}

void ParcelBuildingSystem::rebuild_chunk_index() {
    std::sort(parcels_.begin(), parcels_.end(), [](const auto& a, const auto& b) { return a.chunk_index != b.chunk_index ? a.chunk_index < b.chunk_index : a.id < b.id; });
    constexpr auto missing = std::numeric_limits<std::uint32_t>::max();
    const auto dense_size = std::min<std::size_t>(parcels_.size(), 500'000U) * 2U + 1U;
    dense_parcel_index_.assign(dense_size, missing);
    for (std::size_t i = 0; i < parcels_.size(); ++i) {
        const auto id = parcels_[i].id;
        if (id < dense_size && dense_parcel_index_[static_cast<std::size_t>(id)] == missing)
            dense_parcel_index_[static_cast<std::size_t>(id)] = static_cast<std::uint32_t>(i);
    }
    std::fill(parcel_begin_by_chunk_.begin(), parcel_begin_by_chunk_.end(), 0U); std::fill(parcel_count_by_chunk_.begin(), parcel_count_by_chunk_.end(), 0U); std::unordered_map<ParcelId,std::size_t> parcel_lookup; parcel_lookup.reserve(parcels_.size());
    std::uint32_t cursor = 0U; for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size(); ++chunk) { parcel_begin_by_chunk_[chunk] = cursor; while (cursor < parcels_.size() && parcels_[cursor].chunk_index == chunk) { parcel_lookup.emplace(parcels_[cursor].id, cursor); ++parcel_count_by_chunk_[chunk]; ++cursor; } }
    parcel_index_by_id_=std::move(parcel_lookup);
}

void ParcelBuildingSystem::refresh_metrics(bool update_aggregates) {
    bool records_valid = true;
    std::unordered_map<regional::MunicipalityId, std::size_t> municipality_indices;
    if (update_aggregates) {
        chunk_aggregates_.assign(dirty_chunks_.size(), {});
        municipality_aggregates_.clear();
    }
    const auto attempts = metrics_.development_attempts; const auto starts = metrics_.construction_starts; const auto completions = metrics_.construction_completions;
    const auto redevelopments = metrics_.redevelopment_count; const auto rejected = metrics_.rejected_reasons;
    metrics_ = {}; metrics_.stable = true; metrics_.development_attempts = attempts; metrics_.construction_starts = starts;
    metrics_.construction_completions = completions; metrics_.redevelopment_count = redevelopments; metrics_.rejected_reasons = rejected;
    metrics_.parcel_count = parcels_.size(); metrics_.building_count = 0U;
    // Metrics and the authoritative hash consume the same parcel/building order.
    // Keep their independent operation order intact while sharing each cold
    // record load. The standalone recompute_hash() remains for rename/restore.
    auto hash = Offset; hash = mix(hash, next_parcel_id_); hash = mix(hash, next_building_id_); hash = mix(hash, parcel_cursor_); hash = mix(hash, building_cursor_); hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U);
    for (const auto& parcel : parcels_) {
        records_valid = valid_parcel_record(parcel, dirty_chunks_.size(), config_.minimum_area,
            parcel.area < config_.minimum_area ? asset_binding(parcel.building.id) : nullptr) && records_valid;
        if (parcel.building.id == 0U) ++metrics_.vacant_parcels; else ++metrics_.developed_parcels;
        hash = mix(hash, parcel.id); hash = mix(hash, parcel.generation); hash = mix(hash, parcel.chunk_index); hash = mix(hash, parcel.municipality); hash = mix(hash, bits(parcel.footprint.center_x)); hash = mix(hash, bits(parcel.footprint.center_z)); hash = mix(hash, bits(parcel.footprint.width)); hash = mix(hash, bits(parcel.footprint.depth)); hash = mix(hash, bits(parcel.area)); hash = mix(hash, bits(parcel.road_access)); hash = mix(hash, parcel.road_id); hash = mix(hash, static_cast<std::uint8_t>(parcel.land_use)); hash = mix(hash, static_cast<std::uint8_t>(parcel.development_state)); hash = mix(hash, parcel.building.id); hash = mix(hash, parcel.building.generation);
    }
    for (const auto& building : buildings_) {
        records_valid = valid_building_record(building) && records_valid;
        hash = mix(hash, building.id); hash = mix(hash, building.generation); hash = mix(hash, building.parcel.id); hash = mix(hash, building.parcel.generation); hash = mix(hash, building.asset_id); hash = mix(hash, building.municipality); hash = mix(hash, static_cast<std::uint8_t>(building.land_use)); hash = mix(hash, static_cast<std::uint8_t>(building.development_level)); hash = mix(hash, building.floor_count); hash = mix(hash, bits(building.floor_area)); for (const auto value : building.use_shares) hash = mix(hash, bits(value)); for (const auto value : {building.residential_capacity, building.commercial_capacity, building.industrial_capacity, building.employment_capacity, building.residential_occupancy, building.commercial_occupancy, building.industrial_occupancy, building.employment_occupancy, building.condition}) hash = mix(hash, bits(value)); hash = mix(hash, static_cast<std::uint8_t>(building.lifecycle)); hash = mix(hash, building.age_ticks); hash = mix(hash, building.variation_seed);
        if (building.lifecycle == BuildingLifecycleState::Demolished) continue; ++metrics_.building_count;
        ++metrics_.buildings_by_use[use_index(building.land_use)]; ++metrics_.buildings_by_density[static_cast<std::size_t>(building.development_level)];
        metrics_.total_floor_area += building.floor_area;
        if (building.condition > 0.0) {
            metrics_.residential_capacity += building.residential_capacity;
            metrics_.employment_capacity += building.employment_capacity;
        }
        metrics_.residential_occupancy += building.residential_occupancy;
        metrics_.employment_occupancy += building.employment_occupancy;
        if (building.lifecycle == BuildingLifecycleState::UnderConstruction) ++metrics_.buildings_under_construction;
        if (building.lifecycle == BuildingLifecycleState::Declining) ++metrics_.declining_buildings;
        if (building.lifecycle == BuildingLifecycleState::Abandoned) ++metrics_.abandoned_buildings;
        if (update_aggregates) {
            const auto* parcel = std::as_const(*this).find(building.parcel);
            if (parcel == nullptr) continue;
            auto& chunk = chunk_aggregates_[parcel->chunk_index];
            ++chunk.buildings;
            if (building.condition > 0.0) chunk.tax_base += building.tax_base_contribution;
            const double usable = building.condition > 0.0 ? 1.0 : 0.0;
            const std::array<double, BuildingUseCount> capacity{building.residential_capacity * usable,
                building.commercial_capacity * usable, building.industrial_capacity * usable, 0.0,
                building.office_capacity * usable};
            const std::array<double, BuildingUseCount> occupancy{building.residential_occupancy, building.commercial_occupancy, building.industrial_occupancy, 0.0, building.office_occupancy};
            for (std::size_t use = 0; use < BuildingUseCount; ++use) { chunk.floor_area[use] += building.floor_area * building.use_shares[use]; chunk.capacity[use] += capacity[use]; chunk.occupancy[use] += occupancy[use]; }
            const auto [found, inserted] = municipality_indices.try_emplace(
                building.municipality, municipality_aggregates_.size());
            if (inserted) municipality_aggregates_.push_back({building.municipality});
            auto& municipality = municipality_aggregates_[found->second];
            ++municipality.building_count;
            for (std::size_t use = 0; use < BuildingUseCount; ++use)
                municipality.floor_area[use] += building.floor_area * building.use_shares[use];
            const double total_capacity = building.condition > 0.0 ?
                building.residential_capacity + building.employment_capacity : 0.0;
            const double total_occupancy = building.residential_occupancy + building.employment_occupancy;
            municipality.vacancy += total_capacity > 0.0 ? 1.0 - total_occupancy / total_capacity : 0.0;
            if (building.lifecycle == BuildingLifecycleState::UnderConstruction)
                municipality.development_activity += building.floor_area;
        }
    }
    if (update_aggregates) {
        // No consumer observes the partial sums. Divide once per chunk/use,
        // using exactly the same final sums and floating-point expression.
        for (auto& chunk : chunk_aggregates_)
            for (std::size_t use = 0; use < BuildingUseCount; ++use)
                chunk.vacancy[use] = chunk.capacity[use] > 0.0 ?
                    1.0 - chunk.occupancy[use] / chunk.capacity[use] : 0.0;
        for (auto& value : municipality_aggregates_) if (value.building_count > 0U)
            value.vacancy /= static_cast<double>(value.building_count);
        std::sort(municipality_aggregates_.begin(), municipality_aggregates_.end(),
            [](const auto& a, const auto& b) { return a.municipality < b.municipality; });
    }
    for (const auto& building : buildings_)
        hash = mix(hash, building.last_tenant_conversion_tick);
    for (const auto& building : buildings_)
        if (building.construction_year != 0U)
            hash = mix(hash, building.construction_year);
    for (const auto& building : buildings_)
        if (building.external_bootstrap_financed)
            hash = mix(hash, 0x4558544253545250ULL);
    for (const auto& building : buildings_)
        if (building.private_ledger_owned &&
            private_development_ledger_.find_order(building.id) == nullptr)
            hash = mix(hash, 0x50564C44474F574EULL);
    for (const auto& holding : municipal_land_holdings_) {
        hash = mix(hash, holding.parcel_id);
        hash = mix(hash, holding.parcel_generation);
        hash = mix(hash, bits(holding.acquisition_cost));
        hash = mix(hash, holding.acquired_tick);
    }
    metrics_.parcel_state_bytes = parcels_.capacity() * sizeof(ParcelRecord) + parcel_begin_by_chunk_.capacity() * sizeof(std::uint32_t) + parcel_count_by_chunk_.capacity() * sizeof(std::uint32_t) + dirty_chunks_.capacity() + parcel_index_by_id_.size() * (sizeof(ParcelId) + sizeof(std::size_t));
    metrics_.building_state_bytes = buildings_.capacity() * sizeof(BuildingEntity) +
        asset_bindings_.capacity() * sizeof(BuildingAssetBinding);
    metrics_.parcel_state_bytes += dense_parcel_index_.capacity() * sizeof(std::uint32_t);
    metrics_.parcel_state_bytes += municipal_land_holdings_.capacity() *
        sizeof(MunicipalLandHolding);
    const auto hash_start = std::chrono::steady_clock::now();
    for (const auto& parcel : parcels_) if (parcel.maximum_density != DevelopmentDensity::High) {
        hash = mix(hash, 0x44454e5349545943ULL);
        hash = mix(hash, parcel.id);
        hash = mix(hash, static_cast<std::uint8_t>(parcel.maximum_density));
    }
    for (const auto& entry : names_) {
        hash = mix(hash, entry.id); hash = mix(hash, entry.generation);
        for (unsigned char c : entry.text) hash = mix(hash, c);
    }
    for (const auto& binding : asset_bindings_) {
        hash = mix(hash, binding.building_id);
        for (const auto word : binding.revision.id.words) hash = mix(hash, word);
        hash = mix(hash, binding.revision.revision);
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.scale));
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.offset_x));
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.offset_z));
        hash = mix(hash, static_cast<std::uint8_t>(binding.surface_override));
        if (binding.player_placed) hash = mix(hash, 0x504C41594552ULL);
    }
    for (const auto& fire : fires_) {
        hash = mix(hash, fire.building.id);
        hash = mix(hash, fire.building.generation);
        hash = mix(hash, static_cast<std::uint8_t>(fire.phase));
        hash = mix(hash, std::bit_cast<std::uint32_t>(fire.intensity));
        hash = mix(hash, fire.phase_ticks);
        hash = mix(hash, fire.last_tick);
    }
    metrics_.state_hash = private_development_hash(hash);
    const auto validation_start = std::chrono::steady_clock::now();
    metrics_.stable = records_valid && validate_invariants_impl(true);
    tick_profile_ms_[4] = std::chrono::duration<double, std::milli>(validation_start - hash_start).count();
    tick_profile_ms_[5] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - validation_start).count();
}

std::vector<std::uint64_t> ParcelBuildingSystem::completed_residential_capacity_by_chunk() const {
    std::vector<double> capacity(dirty_chunks_.size(), 0.0);
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::UnderConstruction ||
            building.lifecycle == BuildingLifecycleState::Demolished || building.condition <= 0.0) {
            continue;
        }
        const auto* parcel = find(building.parcel);
        if (parcel == nullptr || parcel->chunk_index >= capacity.size()) continue;
        capacity[parcel->chunk_index] += building.residential_capacity;
    }
    std::vector<std::uint64_t> result(capacity.size(), 0U);
    for (std::size_t index = 0; index < capacity.size(); ++index) {
        result[index] = static_cast<std::uint64_t>(std::llround(capacity[index]));
    }
    return result;
}

CompletedBuildingCapacities ParcelBuildingSystem::completed_capacities_by_chunk() const {
    CompletedBuildingCapacities result;
    std::vector<double> residential(dirty_chunks_.size(), 0.0);
    result.jobs.resize(dirty_chunks_.size());
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::UnderConstruction ||
            building.lifecycle == BuildingLifecycleState::Demolished || building.condition <= 0.0) continue;
        const auto* parcel = find(building.parcel);
        if (parcel == nullptr || parcel->chunk_index >= residential.size()) continue;
        const auto index = parcel->chunk_index;
        residential[index] += building.residential_capacity;
        if (building.lifecycle != BuildingLifecycleState::Abandoned) {
            auto& jobs = result.jobs[index];
            jobs.commercial += building.commercial_capacity;
            jobs.industrial += building.industrial_capacity;
            jobs.office += building.office_capacity;
        }
    }
    result.residential.resize(residential.size());
    for (std::size_t i = 0; i < residential.size(); ++i)
        result.residential[i] = static_cast<std::uint64_t>(std::llround(residential[i]));
    return result;
}

std::vector<CompletedJobCapacity> ParcelBuildingSystem::completed_job_capacity_by_chunk() const {
    std::vector<CompletedJobCapacity> result(dirty_chunks_.size());
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::UnderConstruction ||
            building.lifecycle == BuildingLifecycleState::Abandoned ||
            building.lifecycle == BuildingLifecycleState::Demolished) {
            continue;
        }
        const auto* parcel = find(building.parcel);
        if (parcel == nullptr || parcel->chunk_index >= result.size()) continue;
        auto& capacity = result[parcel->chunk_index];
        capacity.commercial += building.commercial_capacity;
        capacity.industrial += building.industrial_capacity;
        capacity.office += building.office_capacity;
    }
    return result;
}

bool ParcelBuildingSystem::validate_invariants() const noexcept {
    return validate_invariants_impl(false);
}

bool ParcelBuildingSystem::validate_invariants_impl(bool records_checked) const noexcept {
    if (!finite_nonnegative(config_.chunk_world_size) || config_.chunk_world_size <= 0.0 || config_.maximum_parcels_per_chunk == 0U || parcel_begin_by_chunk_.size() != dirty_chunks_.size() || parcel_count_by_chunk_.size() != dirty_chunks_.size()) return false;
    if (!finite_nonnegative(private_construction_budget_remaining_) ||
        private_construction_budget_remaining_ > 1.0e9) return false;
    if (!private_development_ledger_.validate_invariants()) return false;
    const auto& market = private_development_market_;
    if (!std::isfinite(market.external_capital_index) || market.external_capital_index < 0.0 || market.external_capital_index > 1.0 ||
        !std::isfinite(market.external_import_index) || market.external_import_index < 0.0 || market.external_import_index > 1.0 ||
        !std::isfinite(market.package_price_index) || market.package_price_index <= 0.0 ||
        !std::isfinite(market.annual_interest_rate) || market.annual_interest_rate < 0.0 || market.annual_interest_rate > 1.0 ||
        !std::is_sorted(market.reachable_chunks.begin(), market.reachable_chunks.end()) ||
        std::adjacent_find(market.reachable_chunks.begin(), market.reachable_chunks.end()) != market.reachable_chunks.end() ||
        (!market.reachable_chunks.empty() && market.reachable_chunks.back() >= dirty_chunks_.size())) return false;
    if (private_development_dispatch_initialized_) {
        if (market.goods_update_tick != private_development_last_dispatch_tick_) return false;
    } else if (market.enabled || market.goods_update_tick != 0U || !market.reachable_chunks.empty() ||
        private_development_last_dispatch_tick_ != 0U || market.external_capital_index != 0.0 ||
        market.external_import_index != 0.0 || market.package_price_index != 1.0 ||
        market.annual_interest_rate != 0.035) return false;
    for (const auto& order : private_development_ledger_.state().orders) {
        const auto* historical = find_building_id(order.owner.building_id);
        if (order.id != order.owner.building_id || !historical ||
            historical->generation < order.owner.building_generation) return false;
        if (!order.cancelled && order.consumed_units < order.requested_units) {
            if (historical->generation != order.owner.building_generation ||
                historical->lifecycle != BuildingLifecycleState::UnderConstruction ||
                historical->construction_started_tick != std::numeric_limits<std::uint64_t>::max() ||
                historical->parcel.id != order.owner.parcel_id || historical->parcel.generation != order.owner.parcel_generation ||
                !find(historical->parcel)) return false;
        }
    }
    // A verified existing index proves uniqueness without allocating one hash
    // node per parcel every simulation update. If mutable access made the
    // index stale, retain the original set-based check rather than trusting it.
    bool indexed_parcels = parcel_index_by_id_.size() == parcels_.size();
    if (indexed_parcels) {
        for (std::size_t i = 0; i < parcels_.size(); ++i) {
            const auto id = parcels_[i].id;
            if (id < dense_parcel_index_.size() &&
                dense_parcel_index_[static_cast<std::size_t>(id)] == i) continue;
            const auto found = parcel_index_by_id_.find(parcels_[i].id);
            if (found == parcel_index_by_id_.end() || found->second != i) {
                indexed_parcels = false;
                break;
            }
        }
    }
    const bool ordered_buildings = std::adjacent_find(buildings_.begin(), buildings_.end(),
        [](const auto& a, const auto& b) { return a.id >= b.id; }) == buildings_.end();
    std::unordered_set<ParcelId> parcel_ids; std::unordered_set<BuildingId> building_ids;
    std::uint32_t previous_chunk = 0U; ParcelId previous_parcel = 0U;
    for (const auto& parcel : parcels_) {
        if ((!records_checked && !valid_parcel_record(parcel, dirty_chunks_.size(), config_.minimum_area, asset_binding(parcel.building.id))) ||
            (!indexed_parcels && !parcel_ids.insert(parcel.id).second) ||
            (parcel.chunk_index == previous_chunk && parcel.id <= previous_parcel)) return false;
        previous_chunk = parcel.chunk_index; previous_parcel = parcel.id;
    }
    std::vector<std::uint8_t> parcel_matched(parcels_.size(), 0U);
    for (const auto& building : buildings_) {
        if ((!records_checked && !valid_building_record(building)) ||
            (!ordered_buildings && !building_ids.insert(building.id).second)) return false;
        if (building.lifecycle != BuildingLifecycleState::Demolished) { const auto* parcel = find(building.parcel); if (parcel == nullptr || parcel->building.id != building.id || parcel->building.generation != building.generation || parcel->municipality != building.municipality) return false; parcel_matched[static_cast<std::size_t>(parcel - parcels_.data())] = 1U; }
    }
    for (std::size_t i = 0; i < parcels_.size(); ++i)
        if (parcels_[i].building.id != 0U && !parcel_matched[i] &&
            find(parcels_[i].building) == nullptr)
            return false;
    ParcelId previous_holding = 0U;
    for (const auto& holding : municipal_land_holdings_) {
        const auto* parcel = find(ParcelReference{holding.parcel_id,
            holding.parcel_generation});
        if (holding.parcel_id <= previous_holding || parcel == nullptr ||
            parcel->building.id != 0U ||
            parcel->development_state == ParcelDevelopmentState::Demolished ||
            !std::isfinite(holding.acquisition_cost) ||
            holding.acquisition_cost <= 0.0) return false;
        previous_holding = holding.parcel_id;
    }
    BuildingId previous_fire = 0U;
    for (const auto& fire : fires_) {
        const auto* building = find(fire.building);
        if (fire.building.id <= previous_fire || building == nullptr ||
            building->lifecycle == BuildingLifecycleState::Demolished ||
            static_cast<std::uint8_t>(fire.phase) > static_cast<std::uint8_t>(BuildingFirePhase::Burned) ||
            !std::isfinite(fire.intensity) || fire.intensity < 0.0F || fire.intensity > 1.0F ||
            fire.phase_ticks > 100'000U ||
            (fire.phase == BuildingFirePhase::Burned && fire.intensity != 0.0F)) return false;
        previous_fire = fire.building.id;
    }
    BuildingId previous_binding = 0U;
    auto binding_building = buildings_.begin();
    for (const auto& binding : asset_bindings_) {
        if (ordered_buildings) {
            while (binding_building != buildings_.end() && binding_building->id < binding.building_id)
                ++binding_building;
        } else {
            binding_building = std::find_if(buildings_.begin(), buildings_.end(),
                [&](const BuildingEntity& value) { return value.id == binding.building_id; });
        }
        const auto found = binding_building;
        if (binding.building_id == 0U || binding.building_id <= previous_binding ||
            found == buildings_.end() || found->id != binding.building_id ||
            binding.revision.id == assets::AssetUuid{} || binding.revision.revision == 0U ||
            binding.surface_override>ParcelSurfaceOverride::Grass ||
            !std::isfinite(binding.offset_x) || !std::isfinite(binding.offset_z) ||
            !std::isfinite(binding.scale) || binding.scale < 0.5F || binding.scale > 2.0F) return false;
        previous_binding = binding.building_id;
    }
    for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size(); ++chunk) { const auto begin = parcel_begin_by_chunk_[chunk]; const auto count = parcel_count_by_chunk_[chunk]; if (begin > parcels_.size() || count > parcels_.size() - begin) return false; for (std::uint32_t i = 0; i < count; ++i) if (parcels_[begin + i].chunk_index != chunk) return false; }
    return true;
}

bool ParcelBuildingSystem::rename(BuildingReference reference, const std::string& name) {
    invalidate_snapshot();
    if (!std::as_const(*this).find(reference) || name.empty() || name.size() >= 192U ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32U; })) return false;
    auto it = std::find_if(names_.begin(), names_.end(), [&](const auto& item) {
        return item.id == reference.id && item.generation == reference.generation;
    });
    BuildingName entry{};
    entry.id = reference.id;
    entry.generation = reference.generation;
    std::copy(name.begin(), name.end(), entry.text.begin());
    if (it == names_.end()) names_.push_back(entry); else *it = entry;
    recompute_hash();
    return true;
}
std::string ParcelBuildingSystem::custom_name(BuildingReference reference) const {
    for (const auto& item : names_)
        if (item.id == reference.id && item.generation == reference.generation)
            return std::string(item.text.data());
    return {};
}
ParcelBuildingPersistentState ParcelBuildingSystem::capture_persistent_state() const {
    return {config_, parcels_, buildings_, dirty_chunks_, parcel_begin_by_chunk_,
        parcel_count_by_chunk_, metrics_, next_parcel_id_, next_building_id_,
        chunk_aggregates_, municipality_aggregates_, parcel_cursor_, building_cursor_,
        last_update_tick_, has_update_tick_, asset_bindings_, names_, fires_,
        municipal_land_holdings_, private_construction_budget_enabled_,
        private_construction_budget_epoch_,
        private_construction_budget_remaining_, private_development_ledger_.capture_persistent_state(),
        private_development_market_, private_development_dispatch_initialized_,
        private_development_last_dispatch_tick_};
}
bool ParcelBuildingSystem::restore_persistent_state(const ParcelBuildingPersistentState& state, std::string* error) {
    invalidate_snapshot();
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    auto restored_config = state.config;
    // Frontage is a formation/validation ceiling rather than authored city
    // state. Adopt a wider current executable ceiling so v17 saves made before
    // density-aware lot assembly can create new medium/high-density parcels.
    restored_config.maximum_frontage = std::max(
        restored_config.maximum_frontage, config_.maximum_frontage);
    // Saves made before permit staggering stored the former 64-start default.
    // Adopt the executable's safer ceiling while preserving stricter custom
    // configurations and all authoritative building/parcel state.
    restored_config.maximum_starts = std::min(
        restored_config.maximum_starts, config_.maximum_starts);
    // Pre-reform saves evaluated development every tick and completed a
    // building in 32/64/96 ticks. Migrate only those known fast defaults so
    // intentional custom configurations remain authoritative.
    if (restored_config.update_period <= 8U && config_.update_period >= 20U)
        restored_config.update_period = config_.update_period;
    if (restored_config.construction_duration_low <= 32U &&
        restored_config.construction_duration_medium <= 64U &&
        restored_config.construction_duration_high <= 96U &&
        config_.construction_duration_low >= 400U) {
        restored_config.construction_duration_low = config_.construction_duration_low;
        restored_config.construction_duration_medium = config_.construction_duration_medium;
        restored_config.construction_duration_high = config_.construction_duration_high;
    }
    ParcelBuildingSystem candidate(state.dirty_chunks.size(), restored_config); candidate.parcels_ = state.parcels; candidate.buildings_ = state.buildings; candidate.dirty_chunks_ = state.dirty_chunks; candidate.parcel_begin_by_chunk_ = state.parcel_begin_by_chunk; candidate.parcel_count_by_chunk_ = state.parcel_count_by_chunk; candidate.metrics_ = state.metrics; candidate.next_parcel_id_ = state.next_parcel_id; candidate.next_building_id_ = state.next_building_id; candidate.chunk_aggregates_ = state.chunk_aggregates; candidate.municipality_aggregates_ = state.municipality_aggregates; candidate.parcel_cursor_ = state.parcel_cursor; candidate.building_cursor_ = state.building_cursor; candidate.last_update_tick_ = state.last_update_tick; candidate.has_update_tick_ = state.has_update_tick; candidate.asset_bindings_ = state.asset_bindings; candidate.names_ = state.names; candidate.fires_ = state.fires; candidate.municipal_land_holdings_ = state.municipal_land_holdings; candidate.private_construction_budget_enabled_ = state.private_construction_budget_enabled; candidate.private_construction_budget_epoch_ = state.private_construction_budget_epoch; candidate.private_construction_budget_remaining_ = state.private_construction_budget_remaining;
    if (!candidate.private_development_ledger_.restore_persistent_state(state.private_development_ledger, error)) return false;
    candidate.private_development_market_ = state.private_development_market;
    candidate.private_development_dispatch_initialized_ = state.private_development_dispatch_initialized;
    candidate.private_development_last_dispatch_tick_ = state.private_development_last_dispatch_tick;
    for (const auto& entry : candidate.names_) if (entry.text.back() != 0) return fail("invalid building name");
    for (auto& building : candidate.buildings_) {
        if (!building.private_ledger_owned) {
            if (const auto* order = candidate.private_development_ledger_.find_order(building.id);
                order && !order->cancelled && order->owner.building_generation == building.generation)
                building.private_ledger_owned = true;
        }
        if (building.lifecycle != BuildingLifecycleState::UnderConstruction ||
            building.construction_duration > 96U) continue;
        building.construction_duration = building.development_level == DevelopmentDensity::High ?
            restored_config.construction_duration_high :
            building.development_level == DevelopmentDensity::Medium ?
                restored_config.construction_duration_medium :
                restored_config.construction_duration_low;
    }
    candidate.buildings_ordered_ = std::is_sorted(candidate.buildings_.begin(), candidate.buildings_.end(),
        [](const auto& a, const auto& b) { return a.id < b.id; });
    candidate.rebuild_chunk_index(); if (!candidate.validate_invariants()) return fail("invalid parcel/building persistent state"); candidate.recompute_hash(); if (state.metrics.state_hash != 0U && candidate.metrics_.state_hash != state.metrics.state_hash) return fail("parcel/building state hash mismatch");
    *this = std::move(candidate); return true;
}

void ParcelBuildingSystem::recompute_hash() noexcept {
    auto hash = Offset; hash = mix(hash, next_parcel_id_); hash = mix(hash, next_building_id_); hash = mix(hash, parcel_cursor_); hash = mix(hash, building_cursor_); hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U);
    for (const auto& parcel : parcels_) { hash = mix(hash, parcel.id); hash = mix(hash, parcel.generation); hash = mix(hash, parcel.chunk_index); hash = mix(hash, parcel.municipality); hash = mix(hash, bits(parcel.footprint.center_x)); hash = mix(hash, bits(parcel.footprint.center_z)); hash = mix(hash, bits(parcel.footprint.width)); hash = mix(hash, bits(parcel.footprint.depth)); hash = mix(hash, bits(parcel.area)); hash = mix(hash, bits(parcel.road_access)); hash = mix(hash, parcel.road_id); hash = mix(hash, static_cast<std::uint8_t>(parcel.land_use)); hash = mix(hash, static_cast<std::uint8_t>(parcel.development_state)); hash = mix(hash, parcel.building.id); hash = mix(hash, parcel.building.generation); }
    for (const auto& building : buildings_) { hash = mix(hash, building.id); hash = mix(hash, building.generation); hash = mix(hash, building.parcel.id); hash = mix(hash, building.parcel.generation); hash = mix(hash, building.asset_id); hash = mix(hash, building.municipality); hash = mix(hash, static_cast<std::uint8_t>(building.land_use)); hash = mix(hash, static_cast<std::uint8_t>(building.development_level)); hash = mix(hash, building.floor_count); hash = mix(hash, bits(building.floor_area)); for (const auto value : building.use_shares) hash = mix(hash, bits(value)); for (const auto value : {building.residential_capacity, building.commercial_capacity, building.industrial_capacity, building.employment_capacity, building.residential_occupancy, building.commercial_occupancy, building.industrial_occupancy, building.employment_occupancy, building.condition}) hash = mix(hash, bits(value)); hash = mix(hash, static_cast<std::uint8_t>(building.lifecycle)); hash = mix(hash, building.age_ticks); hash = mix(hash, building.variation_seed); }
    for (const auto& building : buildings_)
        hash = mix(hash, building.last_tenant_conversion_tick);
    for (const auto& building : buildings_)
        if (building.construction_year != 0U)
            hash = mix(hash, building.construction_year);
    for (const auto& building : buildings_)
        if (building.external_bootstrap_financed)
            hash = mix(hash, 0x4558544253545250ULL);
    for (const auto& building : buildings_)
        if (building.private_ledger_owned &&
            private_development_ledger_.find_order(building.id) == nullptr)
            hash = mix(hash, 0x50564C44474F574EULL);
    for (const auto& holding : municipal_land_holdings_) {
        hash = mix(hash, holding.parcel_id);
        hash = mix(hash, holding.parcel_generation);
        hash = mix(hash, bits(holding.acquisition_cost));
        hash = mix(hash, holding.acquired_tick);
    }
    // Keep unrestricted legacy hashes stable; explicit zoning limits are truth.
    for (const auto& parcel : parcels_) if (parcel.maximum_density != DevelopmentDensity::High) {
        hash = mix(hash, 0x44454e5349545943ULL);
        hash = mix(hash, parcel.id);
        hash = mix(hash, static_cast<std::uint8_t>(parcel.maximum_density));
    }
    for (const auto& entry : names_) {
        hash = mix(hash, entry.id); hash = mix(hash, entry.generation);
        for (unsigned char c : entry.text) hash = mix(hash, c);
    }
    for (const auto& binding : asset_bindings_) {
        hash = mix(hash, binding.building_id);
        for (const auto word : binding.revision.id.words) hash = mix(hash, word);
        hash = mix(hash, binding.revision.revision);
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.scale));
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.offset_x));
        hash = mix(hash, std::bit_cast<std::uint32_t>(binding.offset_z));
        hash = mix(hash, static_cast<std::uint8_t>(binding.surface_override));
        if (binding.player_placed) hash = mix(hash, 0x504C41594552ULL);
    }
    for (const auto& fire : fires_) {
        hash = mix(hash, fire.building.id);
        hash = mix(hash, fire.building.generation);
        hash = mix(hash, static_cast<std::uint8_t>(fire.phase));
        hash = mix(hash, std::bit_cast<std::uint32_t>(fire.intensity));
        hash = mix(hash, fire.phase_ticks);
        hash = mix(hash, fire.last_tick);
    }
    metrics_.state_hash = private_development_hash(hash);
    body_revision_ = next_derived_revision();
}

} // namespace metroplex::building
