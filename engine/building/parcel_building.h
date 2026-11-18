#pragma once
#include "engine/core/shared_lookup.h"

#include "engine/assets/asset_builder.h"
#include "engine/building/parcel_footprint.h"
#include "engine/building/private_development_ledger.h"
#include "engine/building/building_development.h"
#include "engine/regional/regional_system.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::assets { class GrowableBuildingCatalog; }

namespace metroplex::building {

using ParcelId = std::uint64_t;
using AssetId = std::uint64_t;
// Derived from saved economic tenants after reconciliation/load. Presentation
// metadata deliberately stays outside BuildingEntity and the save POD.
enum class TenantAppearance : std::uint8_t {
    Unspecified, Retail, Dining, Medical, Education, Office, Industrial, Logistics, Hospitality
};

enum class ParcelDevelopmentState : std::uint8_t {
    Vacant, Planned, UnderConstruction, Developed, RedevelopmentCandidate, Demolished,
};

enum class BuildingLifecycleState : std::uint8_t {
    Vacant, Planned, UnderConstruction, Active, Declining, Abandoned, RedevelopmentCandidate, Demolished,
};

enum class DevelopmentRejectionReason : std::uint8_t {
    None, InsufficientDevelopmentPressure, NoRoadAccess, UtilityShortage, LandValueTooLow, ZoningMismatch,
    ParcelTooSmall, FreightConstraint, RateLimited,
};
inline constexpr std::size_t DevelopmentRejectionReasonCount = 9;

// Whole physical dwellings used by new growth, redevelopment, mixed tenants,
// and authored settlements. Compact low-rise homes house one household.
[[nodiscard]] std::uint64_t physical_residential_dwelling_units(
    const ParcelFootprint& footprint, std::uint16_t floors,
    double residential_share = 1.0) noexcept;

// Authoritative ground-occupancy geometry shared by parcel formation and
// gameplay infrastructure tools. Edge-touching rectangular footprints are
// legal; a corridor contact includes its boundary because roads and rails
// require physical clearance from a building parcel.
[[nodiscard]] bool parcel_footprints_overlap(
    const ParcelFootprint& left, const ParcelFootprint& right) noexcept;
[[nodiscard]] bool parcel_footprint_intersects_segment(
    const ParcelFootprint& footprint, double first_x, double first_z,
    double second_x, double second_z, double expansion = 0.0) noexcept;
[[nodiscard]] bool parcel_footprint_intersects_polyline(
    const ParcelFootprint& footprint,
    std::span<const std::array<double, 2U>> points,
    double expansion = 0.0) noexcept;
// Visible building body fitted into a parcel. A developed lot is not itself a
// solid building: roads may legally meet its street edge as long as they clear
// the authored facade. Ground paving and the foundation plinth are not walls.
[[nodiscard]] ParcelFootprint fitted_building_occupancy_footprint(
    const ParcelFootprint& parcel, double authored_width, double authored_depth,
    double selected_scale, double offset_x = 0.0, double offset_z = 0.0) noexcept;

struct ParcelReference { ParcelId id = 0; std::uint32_t generation = 0; };
struct BuildingReference { BuildingId id = 0; std::uint32_t generation = 0; };
enum class ParcelSurfaceOverride : std::uint8_t { Auto, Concrete, Asphalt, Gravel, Grass };
struct BuildingAssetBinding {
    BuildingId building_id = 0;
    assets::AssetRevision revision{};
    float scale = 1.0F;
    // Authored local metres; +Z is the street-facing facade. Saved authority.
    float offset_x = 0.0F;
    float offset_z = 0.0F;
    ParcelSurfaceOverride surface_override = ParcelSurfaceOverride::Auto;
    // Explicit player choice: retain mesh and orientation through zoning/growth.
    bool player_placed = false;
};

struct ParcelRecord {
    ParcelId id = 0;
    std::uint32_t generation = 1;
    std::uint32_t chunk_index = 0;
    regional::MunicipalityId municipality = 0;
    ParcelFootprint footprint{};
    double area = 0.0;
    double road_access = 0.0;
    transport::RoadSegmentId road_id = 0;
    BuildingUse land_use = BuildingUse::Residential;
    ParcelDevelopmentState development_state = ParcelDevelopmentState::Vacant;
    BuildingReference building{};
    std::array<double, BuildingUseCount> development_pressure{};
    double terrain_suitability = 1.0;
    double water_exclusion = 0.0;
    // Zoning is a ceiling, not a promise of immediate high-rise demand.
    // Unzoned/legacy parcels keep their former unrestricted behavior.
    DevelopmentDensity maximum_density = DevelopmentDensity::High;
};

struct BuildingEntity {
    BuildingId id = 0;
    std::uint32_t generation = 1;
    ParcelReference parcel{};
    AssetId asset_id = 0;
    regional::MunicipalityId municipality = 0;
    BuildingUse land_use = BuildingUse::Residential;
    DevelopmentDensity development_level = DevelopmentDensity::Low;
    std::uint16_t floor_count = 1;
    double floor_area = 0.0;
    std::array<double, BuildingUseCount> use_shares{1.0, 0.0, 0.0, 0.0, 0.0};
    // Whole physical dwelling units (compact detached homes have one unit),
    // not resident/person capacity. Employment capacities are job slots.
    double residential_capacity = 0.0;
    double commercial_capacity = 0.0;
    double industrial_capacity = 0.0;
    double office_capacity = 0.0;
    double employment_capacity = 0.0;
    // Occupied dwelling-unit equivalent, not resident count.
    double residential_occupancy = 0.0;
    double commercial_occupancy = 0.0;
    double industrial_occupancy = 0.0;
    double office_occupancy = 0.0;
    double employment_occupancy = 0.0;
    double condition = 1.0;
    BuildingLifecycleState lifecycle = BuildingLifecycleState::Vacant;
    std::uint64_t age_ticks = 0;
    std::uint64_t variation_seed = 0;
    std::uint64_t construction_started_tick = 0;
    std::uint32_t construction_duration = 0;
    double construction_cost = 0.0;
    double operating_viability = 1.0;
    double tax_base_contribution = 0.0;
    // Last market-driven tenant floor conversion, independent of rebuilding.
    std::uint64_t last_tenant_conversion_tick = 0;
    // Civil calendar year captured at construction or redevelopment start.
    // Zero marks a building loaded from an older save without this datum.
    std::uint16_t construction_year = 0;
    // One-time first-home construction paid for with external private capital
    // and imported contractor resources, not the local monthly permit pool.
    bool external_bootstrap_financed = false;
    bool private_ledger_owned = false;
};

struct MunicipalLandHolding {
    ParcelId parcel_id = 0;
    std::uint32_t parcel_generation = 0;
    double acquisition_cost = 0.0;
    std::uint64_t acquired_tick = 0;
};

struct ParcelFormationInput {
    regional::MunicipalityId municipality = 1;
    double road_access = 0.0;
    transport::RoadSegmentId road_id = 0;
    double terrain_suitability = 1.0;
    double water_exclusion = 0.0;
    BuildingUse preferred_land_use = BuildingUse::Residential;
    double usable_fraction = 1.0;
    bool use_explicit_candidates = false;
    struct Candidate {
        ParcelFootprint footprint{};
        transport::RoadSegmentId road_id = 0;
        BuildingUse land_use = BuildingUse::Residential;
        regional::MunicipalityId municipality = 1;
        double road_access = 1.0;
        double terrain_suitability = 1.0;
        double water_exclusion = 0.0;
        DevelopmentDensity maximum_density = DevelopmentDensity::High;
    };
    std::vector<Candidate> candidates;
};

struct ParcelBuildingConfig {
    std::uint64_t seed = 0x50415243454C4255ULL;
    double chunk_world_size = 128.0;
    double minimum_area = 120.0;
    double minimum_frontage = 10.0;
    double maximum_frontage = 32.0;
    double usable_depth = 28.0;
    double road_access_threshold = 0.10;
    double terrain_suitability_threshold = 0.35;
    double maximum_water_exclusion = 0.50;
    std::uint32_t maximum_parcels_per_chunk = 16;
    // The authoritative simulation runs at 20 Hz. Natural development is
    // evaluated once per real-time second at x1 so a zoning action becomes a
    // readable permit stream instead of a frame-sized construction burst.
    std::uint32_t update_period = 20;
    std::uint32_t maximum_parcel_evaluations = 768;
    std::uint32_t maximum_building_evaluations = 512;
    // Construction permits are intentionally a small visual/economic stream.
    // Large synchronized waves make both the city and the frame time jump.
    std::uint32_t maximum_starts = 5;
    double development_threshold = 0.38;
    double redevelopment_threshold = 0.56;
    double minimum_utility_service = 0.35;
    double minimum_land_value = 0.06;
    double minimum_freight_access = 0.20;
    double pressure_smoothing = 0.20;
    double occupancy_smoothing = 0.15;
    double condition_decay = 0.0025;
    double condition_recovery = 0.0040;
    double decline_occupancy = 0.30;
    double abandonment_condition = 0.18;
    double recovery_occupancy = 0.48;
    // 10/20/40 seconds at x1. The existing 16-step construction proxy can now
    // show foundation, frame and fit-out progress instead of flashing by.
    std::uint32_t construction_duration_low = 200;
    std::uint32_t construction_duration_medium = 400;
    std::uint32_t construction_duration_high = 800;
};

struct ParcelDevelopmentInput {
    std::array<double, BuildingUseCount> demand{};
    std::array<double, BuildingUseCount> vacancy{};
    // Capacity that is already active or under construction. Development
    // permits must look at this committed market, not only completed floor
    // space, otherwise a long construction lead time produces a large wave of
    // permits before the first building appears in the vacancy statistics.
    std::array<double, BuildingUseCount> committed_capacity{};
    std::array<double, BuildingUseCount> committed_vacancy{};
    double land_value = 0.5;
    double accessibility = 0.5;
    double rail_accessibility = 0.0;
    std::array<double, 5> utility_service{1.0, 1.0, 1.0, 1.0, 1.0};
    double utility_capacity = 1.0;
    double civic_quality = 0.5;
    double freight_accessibility = 0.5;
    double construction_material_availability = 1.0;
    double tax_burden = 0.0;
    double office_tax_burden = 0.0;
    // Optional use-specific inputs; legacy callers keep the scalar behavior.
    // Mixed tax uses the same 65/35 residential/commercial floor shares as
    // mixed buildings, while mixed land value comes from its own market.
    std::optional<std::array<double, BuildingUseCount>> land_values;
    std::optional<std::array<double, BuildingUseCount>> tax_burdens;
    [[nodiscard]] double land_value_for(BuildingUse use) const noexcept {
        return land_values ? (*land_values)[static_cast<std::size_t>(use)] : land_value;
    }
    [[nodiscard]] double tax_burden_for(BuildingUse use) const noexcept {
        return tax_burdens ? (*tax_burdens)[static_cast<std::size_t>(use)] :
            use == BuildingUse::Office ? office_tax_burden : tax_burden;
    }
    double municipality_condition = 0.5;
    // Vacant space competes only with development of the same use. Keeping
    // this per-use prevents empty shops or factories from suppressing homes.
    std::array<double, BuildingUseCount> available_floor_space{};
    bool development_enabled = true;
    // Allows one viable residential project to break an empty-city deadlock.
    // Road access and core utility service remain mandatory.
    bool starter_bootstrap = false;
    double external_bootstrap_capital_index = 0.0;
    double external_bootstrap_import_index = 0.0;
    // Derived permit inputs; neither a reservation nor additional financing.
    bool private_investment_wait_for_residents = false;
    // Households are waiting to move in, so outside banks lend to buyers. The
    // home is paid for by that mortgage rather than the developer's credit line.
    bool mortgage_available = false;
    // Residents are looking for work, so outside banks lend to new businesses.
    bool business_loan_available = false;
    bool residential_credit_priority = false;
    // Derived municipal permission, applied after physical per-road service.
    // A runtime input only; it is never persisted as utility stock.
    double administrative_utility_ratio = 1.0;
};

[[nodiscard]] std::array<double, BuildingUseCount> mixed_tenant_shares(
    const ParcelDevelopmentInput& input) noexcept;

struct ParcelDevelopmentEvaluation {
    BuildingUse use = BuildingUse::Residential;
    double pressure = 0.0;
    DevelopmentRejectionReason rejection = DevelopmentRejectionReason::None;
};

struct ChunkBuildingAggregate {
    std::array<double, BuildingUseCount> floor_area{};
    std::array<double, BuildingUseCount> capacity{};
    std::array<double, BuildingUseCount> occupancy{};
    std::array<double, BuildingUseCount> vacancy{};
    double tax_base = 0.0;
    std::uint64_t buildings = 0;
};

struct CompletedJobCapacity {
    double commercial = 0.0;
    double industrial = 0.0;
    double office = 0.0;
};

struct CompletedBuildingCapacities {
    // Completed dwelling units by chunk. Convert to people only at a
    // population/migration boundary using the housing household-size config.
    std::vector<std::uint64_t> residential;
    std::vector<CompletedJobCapacity> jobs;
};

struct MunicipalityBuildingAggregate {
    regional::MunicipalityId municipality = 0;
    std::array<double, BuildingUseCount> floor_area{};
    double vacancy = 0.0;
    double development_activity = 0.0;
    std::uint64_t building_count = 0;
};

struct ParcelBuildingMetrics {
    bool stable = true;
    std::uint64_t parcel_count = 0;
    std::uint64_t developed_parcels = 0;
    std::uint64_t vacant_parcels = 0;
    std::uint64_t building_count = 0;
    std::array<std::uint64_t, BuildingUseCount> buildings_by_use{};
    std::array<std::uint64_t, 3> buildings_by_density{};
    double total_floor_area = 0.0;
    double residential_capacity = 0.0;
    double employment_capacity = 0.0;
    double residential_occupancy = 0.0;
    double employment_occupancy = 0.0;
    std::uint64_t buildings_under_construction = 0;
    std::uint64_t declining_buildings = 0;
    std::uint64_t abandoned_buildings = 0;
    std::uint64_t redevelopment_count = 0;
    std::uint64_t development_attempts = 0;
    std::uint64_t construction_starts = 0;
    std::uint64_t construction_completions = 0;
    std::array<std::uint64_t, DevelopmentRejectionReasonCount> rejected_reasons{};
    std::size_t parcel_state_bytes = 0;
    std::size_t building_state_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct BuildingName {
    BuildingId id = 0;
    std::uint32_t generation = 0;
    std::array<char, 192> text{};
};
enum class BuildingFirePhase : std::uint8_t {
    Ignition, Growing, FullyDeveloped, Dying, Burned,
};

// Sparse, authoritative fire state. Visual effects are derived from this record.
struct BuildingFireState {
    BuildingReference building{};
    BuildingFirePhase phase = BuildingFirePhase::Ignition;
    float intensity = 0.0F;
    std::uint32_t phase_ticks = 0;
    std::uint64_t last_tick = 0;
};
// Authoritative permit quote/connectivity snapshot. Delivery headroom is used
// only inside set_private_development_market and is never carried forward.
// One private building costs this share of its floor-area based price. At 1.0 a
// starter home costs about 3,000万円 (see workplace/money.js).
inline constexpr double private_building_cost_scale = 1.0;

struct PrivateDevelopmentMarketInput {
    bool enabled = false;
    std::uint64_t goods_update_tick = 0;
    double external_capital_index = 0.0;
    double external_import_index = 0.0;
    double package_price_index = 1.0;
    double annual_interest_rate = 0.035;
    std::vector<std::uint32_t> reachable_chunks;
};

struct ParcelBuildingPersistentState {
    ParcelBuildingConfig config{};
    std::vector<ParcelRecord> parcels;
    std::vector<BuildingEntity> buildings;
    std::vector<std::uint8_t> dirty_chunks;
    std::vector<std::uint32_t> parcel_begin_by_chunk;
    std::vector<std::uint32_t> parcel_count_by_chunk;
    ParcelBuildingMetrics metrics{};
    ParcelId next_parcel_id = 1;
    BuildingId next_building_id = 1;
    std::vector<ChunkBuildingAggregate> chunk_aggregates;
    std::vector<MunicipalityBuildingAggregate> municipality_aggregates;
    std::uint64_t parcel_cursor = 0;
    std::uint64_t building_cursor = 0;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
    std::vector<BuildingAssetBinding> asset_bindings;
    std::vector<BuildingName> names;
    std::vector<BuildingFireState> fires;
    std::vector<MunicipalLandHolding> municipal_land_holdings;
    bool private_construction_budget_enabled = false;
    std::uint64_t private_construction_budget_epoch = 0;
    double private_construction_budget_remaining = 0.0;
    PrivateDevelopmentLedgerState private_development_ledger{};
    PrivateDevelopmentMarketInput private_development_market{};
    bool private_development_dispatch_initialized = false;
    std::uint64_t private_development_last_dispatch_tick = 0;
};

struct BuildingCreationRequest {
    ParcelReference parcel{};
    BuildingEntity prototype{};
};

// A building and its lot as they stood immediately before demolition.
struct DemolishedBuilding {
    BuildingEntity building{};
    ParcelRecord parcel{};
    std::optional<BuildingAssetBinding> binding;
};

class ParcelBuildingSystem {
public:
    void set_current_calendar_year(std::uint16_t year) noexcept {
        if (current_calendar_year_ != year) invalidate_snapshot();
        current_calendar_year_ = year;
    }
    void set_road_utility_access(std::unordered_map<std::uint64_t, std::uint8_t> access, bool enabled) {
        invalidate_snapshot();
        if (road_utility_access_enabled_ != enabled || road_utility_access_ != access)
            road_utility_revision_ = next_derived_revision();
        road_utility_access_ = std::move(access); road_utility_access_enabled_ = enabled;
    }
    std::uint8_t road_utility_access(std::uint64_t road) const noexcept {
        if (!road_utility_access_enabled_) return 7;
        const auto found = road_utility_access_.find(road);
        return found == road_utility_access_.end() ? 0 : found->second;
    }
    void set_road_utility_rates(std::unordered_map<std::uint64_t,std::array<double,3>> rates) {
        invalidate_snapshot();
        if (road_utility_rates_ != rates) road_utility_revision_ = next_derived_revision();
        road_utility_rates_=std::move(rates);
    }
    [[nodiscard]] std::uint64_t road_utility_revision() const noexcept { return road_utility_revision_; }
    std::array<double,3> road_utility_service(std::uint64_t road, const std::array<double,5>& fallback) const noexcept {
        return road_utility_service(road,std::array<double,3>{fallback[0],fallback[1],fallback[2]});
    }
    std::array<double,3> road_utility_service(std::uint64_t road, std::array<double,3> fallback) const noexcept {
        if (!road_utility_access_enabled_) return fallback;
        if (const auto found=road_utility_rates_.find(road); found!=road_utility_rates_.end()) fallback=found->second;
        const auto mask=road_utility_access(road);
        for (unsigned i=0;i<3;++i) if (!(mask & (1U<<i))) fallback[i]=0;
        return fallback;
    }
    bool rename(BuildingReference reference, const std::string& name);
    [[nodiscard]] std::string custom_name(BuildingReference reference) const;
    explicit ParcelBuildingSystem(std::size_t chunk_count, ParcelBuildingConfig config = {});

    // Owner-thread only, like mutation. Shares a full, unmodified copy across
    // render consumers until ANY state may have changed, including runtime
    // inputs and tick timings. Tick/terrain remain separate worker inputs.
    // Escaped mutable pointers permanently disable reuse on this instance.
    [[nodiscard]] std::shared_ptr<const ParcelBuildingSystem> shared_snapshot() const;
    [[nodiscard]] std::optional<std::uint64_t> snapshot_revision() const noexcept {
        return external_mutable_access_ ? std::nullopt : std::optional{snapshot_revision_.value};
    }

    bool mark_chunk_dirty(std::uint32_t chunk_index) noexcept;
    // RegionalSystem validates the municipality identity. This changes only
    // administrative ownership; it never reforms lots or invalidates geometry.
    bool assign_chunk_municipality(std::uint32_t chunk_index, regional::MunicipalityId municipality);
    // Per-parcel ownership from painted territory, in parcels() order. Owners
    // must be non-zero and the span must cover every parcel. Returns parcels changed.
    std::size_t assign_parcel_municipalities(std::span<const regional::MunicipalityId> owners);
    std::uint64_t rebuild_dirty(std::span<const ParcelFormationInput> inputs,
        std::uint32_t maximum_chunks = 256);
    // Repair only missing occupied road references using validated current frontage.
    // Building/parcel identity and footprint are retained; valid roads are untouched.
    std::uint64_t reconcile_occupied_road_frontage(
        std::span<const ParcelFormationInput> inputs, const transport::RoadNetworkSource& roads);
    BuildingReference create_building(ParcelReference parcel, BuildingEntity prototype);
    // Freeze this seed with the direct-placement ghost. Intervening growth
    // must not change the palette when that preview is committed.
    [[nodiscard]] std::uint64_t direct_building_variation_seed(const assets::AssetRevision& revision) const;
    BuildingReference create_direct_building(std::uint32_t chunk, regional::MunicipalityId municipality,
        const ParcelFootprint& footprint, transport::RoadSegmentId road,
        const assets::AssetRevision& revision, double paid_cost, std::uint64_t tick,
        std::uint64_t visual_seed = 0);
    // Fixture/import paths may author thousands of completed buildings at
    // once. Refreshing whole-city metrics after every insertion is quadratic;
    // this batch preserves create_building validation and refreshes once.
    [[nodiscard]] std::vector<BuildingReference> create_buildings(
        std::span<const BuildingCreationRequest> requests);
    bool demolish(BuildingReference building);
    [[nodiscard]] std::optional<DemolishedBuilding> demolition_record(BuildingReference building) const;
    // Revives only the recorded building, on its lot or on the vacant parcel
    // later re-formed with the same footprint. Fails if that land is taken.
    bool restore_demolished(const DemolishedBuilding& record);
    bool damage(BuildingReference building, double fraction);
    bool ignite(BuildingReference building, std::uint64_t tick);
    bool extinguish(BuildingReference building);
    void advance_fires(std::uint64_t tick);
    [[nodiscard]] const BuildingFireState* fire_state(BuildingReference building) const noexcept;
    [[nodiscard]] std::span<const BuildingFireState> fires() const noexcept { return fires_; }
    ParcelBuildingMetrics tick(std::uint64_t tick, std::span<const ParcelDevelopmentInput> inputs,
        bool force = false);
    BuildingReference force_develop(ParcelReference parcel, const ParcelDevelopmentInput& input,
        std::uint64_t tick);
    void set_growable_asset_catalog(const assets::GrowableBuildingCatalog* catalog) noexcept;
    [[nodiscard]] const assets::GrowableBuildingCatalog* growable_asset_catalog() const noexcept { return growable_assets_; }
    // Bounded prepaid contractor commitments, accrued from each month's new
    // labor/material flow. Repeated calls for one epoch do not replenish them.
    void set_private_construction_budget(std::uint64_t period_tick,
        double cost_capacity) noexcept;
    // One citywide residual gateway capacity, dispatched once per goods tick.
    bool set_private_development_market(PrivateDevelopmentMarketInput market,
        double delivery_capacity);
    // Regional roads use exact frontage access in addition to the saved chunk
    // market. This is derived, transient data; on load it must be republished
    // from the current road graph before a regional market can deliver.
    void set_private_development_parcel_access(bool required,
        std::span<const ParcelReference> reachable);
    [[nodiscard]] const PrivateDevelopmentLedger& private_development_ledger() const noexcept {
        return private_development_ledger_;
    }
    [[nodiscard]] bool construction_is_externally_procured(BuildingId id) const noexcept;
    [[nodiscard]] std::vector<BuildingId> private_development_owned_building_ids() const;
    // Completed dwelling capacity owned by the private developer, per chunk.
    [[nodiscard]] std::vector<double> private_development_residential_capacity_by_chunk() const;
    // Economy bills before same-tick goods delivery: use [begin, end).
    [[nodiscard]] double private_development_supplier_paid_for_period(
        std::uint64_t begin_inclusive, std::uint64_t end_exclusive) const noexcept;
    // Caller supplies only finalized, already-debited owner business surplus.
    PrivateDevelopmentResult receive_private_development_surplus(
        std::uint64_t receipt, double amount, std::uint64_t month);
    PrivateDevelopmentResult repay_private_development_debt(
        std::uint64_t receipt, double maximum, std::uint64_t month);
    // Derived tenant-market signal, refreshed after monthly economy updates.
    void set_building_market_viability(BuildingId id, double viability);
    [[nodiscard]] double remaining_private_construction_budget() const noexcept {
        return private_construction_budget_remaining_;
    }
    [[nodiscard]] const BuildingAssetBinding* asset_binding(BuildingId building_id) const noexcept;
    bool set_asset_placement(BuildingId building_id, float offset_x, float offset_z);
    bool set_parcel_surface(BuildingId building_id, ParcelSurfaceOverride surface);
    bool set_tenant_appearance(BuildingId building_id,TenantAppearance appearance);
    [[nodiscard]] TenantAppearance tenant_appearance(BuildingId building_id) const noexcept;
    [[nodiscard]] std::uint64_t tenant_appearance_revision() const noexcept {return tenant_appearance_revision_;}

    [[nodiscard]] std::span<const BuildingAssetBinding> asset_bindings() const noexcept { return asset_bindings_; }
    [[nodiscard]] bool authored_asset_available(BuildingId building_id) const noexcept;

    [[nodiscard]] const ParcelRecord* find(ParcelReference reference) const noexcept;
    [[nodiscard]] const BuildingEntity* find(BuildingReference reference) const noexcept;
    [[nodiscard]] const BuildingEntity* find_building_id(BuildingId id) const noexcept;
    [[nodiscard]] ParcelRecord* find(ParcelReference reference) noexcept;
    [[nodiscard]] BuildingEntity* find(BuildingReference reference) noexcept;
    [[nodiscard]] std::span<const ParcelRecord> parcels() const noexcept { return parcels_; }
    [[nodiscard]] const ParcelBuildingConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const BuildingEntity> buildings() const noexcept { return buildings_; }
    [[nodiscard]] std::span<const MunicipalLandHolding> municipal_land_holdings() const noexcept {
        return municipal_land_holdings_;
    }
    [[nodiscard]] bool can_purchase_municipal_land(ParcelReference parcel) const noexcept;
    [[nodiscard]] bool can_sell_municipal_land(ParcelReference parcel) const noexcept;
    [[nodiscard]] double municipal_land_value(ParcelReference parcel,
        double price_per_square_metre) const noexcept;
    bool purchase_municipal_land(ParcelReference parcel, double cost,
        std::uint64_t tick);
    bool sell_municipal_land(ParcelReference parcel) noexcept;
    // These queries consider only parcels which currently contain a real,
    // non-demolished BuildingEntity. They are the game-side occupancy gate
    // used by road, rail and station placement.
    [[nodiscard]] bool occupied_footprint_intersects(
        const ParcelFootprint& footprint) const noexcept;
    [[nodiscard]] bool occupied_corridor_intersects(
        std::span<const std::array<double, 2U>> points,
        double half_width) const noexcept;
    [[nodiscard]] std::span<const ParcelRecord> parcels_for_chunk(std::uint32_t chunk_index) const noexcept;
    [[nodiscard]] std::vector<std::uint64_t> completed_residential_capacity_by_chunk() const;
    [[nodiscard]] std::vector<CompletedJobCapacity> completed_job_capacity_by_chunk() const;
    // Both projections in one building-order traversal. Abandoned housing still
    // counts, whereas abandoned employment does not, matching the separate APIs.
    [[nodiscard]] CompletedBuildingCapacities completed_capacities_by_chunk() const;
    // Runtime-unique semantic revisions, not save hashes. Copies initially
    // share a revision, but independent mutations receive distinct values.
    // A mutable reference may
    // outlive its lookup; in that case consumers must use their uncached path.
    [[nodiscard]] std::optional<std::uint64_t> completed_capacity_revision() const noexcept {
        return external_mutable_access_ ? std::nullopt : std::optional{completed_capacity_revision_};
    }
    [[nodiscard]] std::optional<std::uint64_t> spatial_revision() const noexcept {
        return external_mutable_access_ ? std::nullopt : std::optional{spatial_revision_};
    }
    [[nodiscard]] std::optional<std::uint64_t> body_revision() const noexcept {
        return external_mutable_access_ ? std::nullopt : std::optional{body_revision_};
    }
    [[nodiscard]] ParcelDevelopmentEvaluation evaluate_development(
        ParcelReference parcel, const ParcelDevelopmentInput& input) const noexcept;
    [[nodiscard]] ParcelDevelopmentEvaluation evaluate_development_record(
        const ParcelRecord& parcel, const ParcelDevelopmentInput& input) const noexcept;
    [[nodiscard]] const ParcelBuildingMetrics& metrics() const noexcept { return metrics_; }
    // Transient timings, never serialized or hashed. Reset even on a skipped tick.
    // Parcel evaluation, building evaluation, aggregate setup, metrics (including
    // fused aggregates/record validation), hash tail, relational validation.
    [[nodiscard]] const std::array<double, 6>& tick_profile_ms() const noexcept { return tick_profile_ms_; }
    [[nodiscard]] std::span<const ChunkBuildingAggregate> chunk_aggregates() const noexcept { return chunk_aggregates_; }
    [[nodiscard]] std::span<const MunicipalityBuildingAggregate> municipality_aggregates() const noexcept { return municipality_aggregates_; }
    [[nodiscard]] std::size_t chunk_count() const noexcept { return dirty_chunks_.size(); }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] ParcelBuildingPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const ParcelBuildingPersistentState& state, std::string* error = nullptr);

private:
    friend struct ParcelBuildingSnapshotTestAccess;
    [[nodiscard]] static std::uint64_t next_snapshot_revision() noexcept;
    struct SnapshotRevision {
        std::uint64_t value = next_snapshot_revision();
        SnapshotRevision() = default;
        SnapshotRevision(const SnapshotRevision&) noexcept = default;
        SnapshotRevision& operator=(const SnapshotRevision&) noexcept {
            value = next_snapshot_revision();
            return *this;
        }
        // Moving also changes the source model. Self-move may empty its vectors.
        SnapshotRevision(SnapshotRevision&& other) noexcept : value(other.value) {
            other.value = next_snapshot_revision();
        }
        SnapshotRevision& operator=(SnapshotRevision&& other) noexcept {
            value = this == &other ? next_snapshot_revision() : other.value;
            if (this != &other) other.value = next_snapshot_revision();
            return *this;
        }
    } snapshot_revision_; // FIRST: invalidate even if a later copy assignment throws.
    // Every public mutator must invalidate before its first possible write,
    // including derived inputs, skipped-tick diagnostics and partial failures.
    // Private mutators are reached only within those owner-thread operations.
    void invalidate_snapshot() noexcept { snapshot_revision_.value = next_snapshot_revision(); }
    std::uint16_t current_calendar_year_ = 0;
    bool private_construction_budget_enabled_ = false;
    std::uint64_t private_construction_budget_epoch_ = 0;
    double private_construction_budget_remaining_ = 0.0;
    PrivateDevelopmentLedger private_development_ledger_{};
    PrivateDevelopmentMarketInput private_development_market_{};
    struct PrivateDevelopmentParcelAccess {
        ParcelReference parcel{};
        transport::RoadSegmentId road_id = 0;
        std::uint32_t chunk = 0;
        double x = 0.0, z = 0.0;
    };
    bool private_development_parcel_access_required_ = false;
    std::vector<PrivateDevelopmentParcelAccess> private_development_parcel_access_;
    [[nodiscard]] bool private_development_reachable(const ParcelRecord& parcel) const noexcept;
    bool private_development_dispatch_initialized_ = false;
    std::uint64_t private_development_last_dispatch_tick_ = 0;
    [[nodiscard]] std::uint64_t private_development_hash(std::uint64_t hash) const noexcept;
    std::unordered_map<BuildingId, double> building_market_viability_;
    std::vector<MunicipalLandHolding> municipal_land_holdings_;
    [[nodiscard]] static std::uint64_t next_derived_revision() noexcept;
    // Derived topology input, rebuilt from saved roads/networks after loading.
    core::SharedLookup<std::uint64_t, std::uint8_t> road_utility_access_;
    bool road_utility_access_enabled_ = false;
    core::SharedLookup<std::uint64_t,std::array<double,3>> road_utility_rates_;
    [[nodiscard]] std::vector<ParcelRecord> form_chunk(std::uint32_t chunk_index,
        const ParcelFormationInput& input) const;
    void rebuild_chunk_index();
    void refresh_metrics(bool update_aggregates = false);
    // Applies authoritative damage/revisions without publishing derived metrics.
    // Callers must refresh after a successful mutation before returning.
    bool apply_damage(BuildingReference building, double fraction);
    [[nodiscard]] bool validate_invariants_impl(bool records_checked) const noexcept;
    [[nodiscard]] ParcelRecord* find_mutable(ParcelReference reference) noexcept;
    [[nodiscard]] BuildingEntity* find_mutable(BuildingReference reference) noexcept;
    void recompute_hash() noexcept;
    [[nodiscard]] std::array<double, BuildingUseCount> pressure_for(const ParcelRecord& parcel,
        const ParcelDevelopmentInput& input) const noexcept;
    [[nodiscard]] DevelopmentRejectionReason rejection_for(const ParcelRecord& parcel,
        const ParcelDevelopmentInput& input, BuildingUse use, double pressure) const noexcept;
    BuildingReference start_development(ParcelRecord& parcel, BuildingUse use,
        const ParcelDevelopmentInput& input, std::uint64_t tick,
        double residential_credit_floor = 0.0);
    void update_building(BuildingEntity& building, const ParcelDevelopmentInput& input,
        std::uint64_t tick);
    void bind_asset(const BuildingEntity& building, const ParcelRecord& parcel);
    bool start_redevelopment(BuildingEntity& building, const ParcelDevelopmentInput& input,
        std::uint64_t tick);

    ParcelBuildingConfig config_{};
    std::vector<ParcelRecord> parcels_;
    std::vector<BuildingEntity> buildings_;
    bool buildings_ordered_ = true;
    std::vector<std::uint8_t> dirty_chunks_;
    std::vector<std::uint32_t> parcel_begin_by_chunk_;
    std::vector<std::uint32_t> parcel_count_by_chunk_;
    core::SharedLookup<ParcelId, std::size_t> parcel_index_by_id_;
    // Dense IDs remain common even after chunk-order sorting. Bounded by the
    // live parcel count; sparse imported IDs retain the existing hash index.
    std::vector<std::uint32_t> dense_parcel_index_;
    ParcelBuildingMetrics metrics_{};
    std::array<double, 6> tick_profile_ms_{};
    ParcelId next_parcel_id_ = 1;
    BuildingId next_building_id_ = 1;
    std::vector<ChunkBuildingAggregate> chunk_aggregates_;
    std::vector<MunicipalityBuildingAggregate> municipality_aggregates_;
    std::uint64_t parcel_cursor_ = 0;
    std::uint64_t building_cursor_ = 0;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
    bool defer_metric_refresh_ = false;
    // Vector copy assignment can retain storage and therefore escaped pointers.
    // Never clear this flag, even on copy/move assignment or restore/load.
    struct MutableAccessFlag {
        bool value = false;
        MutableAccessFlag() = default;
        MutableAccessFlag(const MutableAccessFlag&) noexcept = default;
        operator bool() const noexcept { return value; }
        MutableAccessFlag& operator=(bool access) noexcept { value = value || access; return *this; }
        MutableAccessFlag& operator=(const MutableAccessFlag& other) noexcept {
            return *this = other.value;
        }
    } external_mutable_access_;
    // Weak ownership avoids keeping a second whole city alive just for reuse.
    mutable std::weak_ptr<const ParcelBuildingSystem> snapshot_;
    std::uint64_t completed_capacity_revision_ = next_derived_revision();
    std::uint64_t spatial_revision_ = next_derived_revision();
    std::uint64_t body_revision_ = next_derived_revision();
    std::uint64_t road_utility_revision_ = next_derived_revision();
    const assets::GrowableBuildingCatalog* growable_assets_ = nullptr;
    std::vector<BuildingAssetBinding> asset_bindings_;
    std::unordered_map<BuildingId,TenantAppearance> tenant_appearances_;
    std::uint64_t tenant_appearance_revision_=0;
    std::vector<BuildingName> names_;
    std::vector<BuildingFireState> fires_;
};

} // namespace metroplex::building
