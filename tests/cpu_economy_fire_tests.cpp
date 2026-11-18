#include "engine/building/parcel_building.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using namespace metroplex;
using building::BuildingFirePhase;
using building::BuildingLifecycleState;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class T> void emit(std::ostream& out, const T& value) {
    if constexpr (std::is_enum_v<T>) out << static_cast<unsigned>(value);
    else if constexpr (std::is_same_v<T, std::uint8_t>) out << static_cast<unsigned>(value);
    else out << value;
    out << ' ';
}
template<class T, std::size_t N> void emit(std::ostream& out, const std::array<T, N>& values) {
    for (const auto& value : values) emit(out, value);
}
template<class... T> void row(std::ostream& out, const T&... values) {
    (emit(out, values), ...);
    out << '\n';
}

// Member-wise output avoids padding bytes in POD save records. It includes
// metrics (including stable), all damage-sensitive fields, fire records, the
// unchanged spatial aggregates and private accounting/budget state.
std::string fire_snapshot(const building::ParcelBuildingSystem& system) {
    std::ostringstream out;
    out << std::hexfloat;
    const auto s = system.capture_persistent_state();
    const auto& m = s.metrics;
    row(out, m.stable, m.parcel_count, m.developed_parcels, m.vacant_parcels,
        m.building_count, m.buildings_by_use, m.buildings_by_density,
        m.total_floor_area, m.residential_capacity, m.employment_capacity,
        m.residential_occupancy, m.employment_occupancy, m.buildings_under_construction,
        m.declining_buildings, m.abandoned_buildings, m.redevelopment_count,
        m.development_attempts, m.construction_starts, m.construction_completions,
        m.rejected_reasons, m.parcel_state_bytes, m.building_state_bytes, m.state_hash);
    row(out, s.next_parcel_id, s.next_building_id, s.parcel_cursor,
        s.building_cursor, s.last_update_tick, s.has_update_tick);
    for (const auto& p : s.parcels) {
        row(out, p.id, p.generation, p.chunk_index, p.municipality,
            p.footprint.center_x, p.footprint.center_z, p.footprint.width,
            p.footprint.depth, p.footprint.rotation, p.area, p.road_access,
            p.road_id, p.land_use, p.development_state, p.building.id,
            p.building.generation, p.development_pressure, p.terrain_suitability,
            p.water_exclusion, p.maximum_density);
    }
    for (const auto& b : s.buildings) {
        row(out, b.id, b.generation, b.parcel.id, b.parcel.generation, b.asset_id,
            b.municipality, b.land_use, b.development_level, b.floor_count,
            b.floor_area, b.use_shares, b.residential_capacity, b.commercial_capacity,
            b.industrial_capacity, b.office_capacity, b.employment_capacity,
            b.residential_occupancy, b.commercial_occupancy, b.industrial_occupancy,
            b.office_occupancy, b.employment_occupancy, b.condition, b.lifecycle,
            b.age_ticks, b.variation_seed, b.construction_started_tick,
            b.construction_duration, b.construction_cost, b.operating_viability,
            b.tax_base_contribution, b.last_tenant_conversion_tick,
            b.construction_year, b.external_bootstrap_financed);
    }
    for (const auto& f : s.fires)
        row(out, f.building.id, f.building.generation, f.phase, f.intensity,
            f.phase_ticks, f.last_tick);
    for (const auto v : s.dirty_chunks) emit(out, v);
    out << '\n';
    for (const auto v : s.parcel_begin_by_chunk) emit(out, v);
    out << '\n';
    for (const auto v : s.parcel_count_by_chunk) emit(out, v);
    out << '\n';
    for (const auto& a : s.chunk_aggregates)
        row(out, a.floor_area, a.capacity, a.occupancy, a.vacancy, a.tax_base, a.buildings);
    for (const auto& a : s.municipality_aggregates)
        row(out, a.municipality, a.floor_area, a.vacancy, a.development_activity, a.building_count);
    row(out, s.private_construction_budget_enabled, s.private_construction_budget_epoch,
        s.private_construction_budget_remaining, system.private_development_ledger().state_hash(),
        s.private_development_dispatch_initialized, s.private_development_last_dispatch_tick,
        s.private_development_market.enabled, s.private_development_market.goods_update_tick,
        s.private_development_market.external_capital_index,
        s.private_development_market.external_import_index,
        s.private_development_market.package_price_index,
        s.private_development_market.annual_interest_rate);
    for (const auto v : s.private_development_market.reachable_chunks) emit(out, v);
    out << '\n';
    return out.str();
}

building::ParcelBuildingPersistentState fire_fixture() {
    building::ParcelBuildingSystem empty(2U);
    auto s = empty.capture_persistent_state();
    for (std::uint64_t id = 1U; id <= 10U; ++id) {
        building::ParcelRecord p;
        p.id = id; p.chunk_index = id <= 5U ? 0U : 1U; p.municipality = 1U;
        p.footprint = {static_cast<double>(id) * 20.0, 0.0, 16.0, 16.0, 0.0};
        p.area = 256.0; p.road_access = 1.0; p.building = {id, 1U};
        p.development_state = building::ParcelDevelopmentState::Developed;
        building::BuildingEntity b;
        b.id = id; b.parcel = {id, 1U}; b.asset_id = 1U; b.municipality = 1U;
        b.floor_area = 256.0; b.use_shares = {.4, .2, .2, 0.0, .2};
        b.residential_capacity = 4.0; b.residential_occupancy = 3.0;
        b.commercial_capacity = b.industrial_capacity = b.office_capacity = 2.0;
        b.employment_capacity = 6.0;
        b.commercial_occupancy = b.industrial_occupancy = b.office_occupancy = 1.0;
        b.employment_occupancy = 3.0; b.lifecycle = BuildingLifecycleState::Active;
        if (id == 2U) b.condition = .6001;
        if (id == 3U) b.condition = s.config.abandonment_condition + .0001;
        if (id == 5U || id == 7U) {
            b.condition = id == 5U ? .1 : 0.0;
            b.lifecycle = BuildingLifecycleState::Abandoned;
            b.residential_occupancy = b.commercial_occupancy = 0.0;
            b.industrial_occupancy = b.office_occupancy = b.employment_occupancy = 0.0;
        }
        s.parcels.push_back(p); s.buildings.push_back(b);
    }
    s.next_parcel_id = s.next_building_id = 11U;
    s.fires = {
        {{1U, 1U}, BuildingFirePhase::Ignition, .12F, 80U, 0U},
        {{2U, 1U}, BuildingFirePhase::Growing, .5F, 1180U, 0U},
        {{3U, 1U}, BuildingFirePhase::FullyDeveloped, 1.0F, 2380U, 0U},
        {{4U, 1U}, BuildingFirePhase::Dying, .01F, 0U, 0U},
        {{5U, 1U}, BuildingFirePhase::Dying, .01F, 0U, 0U},
        {{6U, 1U}, BuildingFirePhase::Dying, .8F, 0U, 0U},
        {{7U, 1U}, BuildingFirePhase::Burned, 0.0F, 0U, 0U},
        {{8U, 1U}, BuildingFirePhase::Ignition, .12F, 0U, 19U}};
    building::PrivateDevelopmentLedger ledger;
    require(static_cast<bool>(ledger.configure({1000.0, .035}, 0U)), "ledger configure");
    require(static_cast<bool>(ledger.receive_business_surplus(1U, 75.0, 0U)), "ledger surplus");
    s.private_development_ledger = ledger.capture_persistent_state();
    s.private_construction_budget_enabled = true;
    s.private_construction_budget_remaining = 123.0;
    s.metrics.state_hash = 0U;
    return s;
}

// Public-API reference for one due update: each building gets its own immediate
// damage publication, as before batching. Expected phase transitions are fixed
// by the fixture and checked separately below.
void reference_fire_step(building::ParcelBuildingSystem& system) {
    require(system.damage({1U, 1U}, static_cast<double>(.12F) * 20.0 / 3600.0), "reference ignition damage");
    require(system.damage({2U, 1U}, .5 * 20.0 / 3600.0), "reference growing damage");
    require(system.damage({3U, 1U}, 20.0 / 3600.0), "reference developed damage");
    require(system.damage({5U, 1U}, 1.0), "reference burnout damage");
    auto s = system.capture_persistent_state();
    s.fires[0] = {{1U, 1U}, BuildingFirePhase::Growing, .5F, 0U, 20U};
    s.fires[1] = {{2U, 1U}, BuildingFirePhase::FullyDeveloped, 1.0F, 0U, 20U};
    s.fires[2] = {{3U, 1U}, BuildingFirePhase::Dying, 1.0F, 0U, 20U};
    s.fires[4] = {{5U, 1U}, BuildingFirePhase::Burned, 0.0F, 0U, 20U};
    s.fires[5] = {{6U, 1U}, BuildingFirePhase::Dying, .8F - 20.0F / 400.0F, 20U, 20U};
    s.fires.erase(s.fires.begin() + 3);
    s.metrics.state_hash = 0U;
    require(system.restore_persistent_state(s), "reference fire restore");
}

void fire_regressions(bool dump) {
    const auto fixture = fire_fixture();
    building::ParcelBuildingSystem system(2U), reference(2U);
    require(system.restore_persistent_state(fixture), "fire fixture restore");
    require(reference.restore_persistent_state(fixture), "reference fixture restore");
    const auto initial = fire_snapshot(system);
    const auto capacity_revision = system.completed_capacity_revision();
    const auto spatial_revision = system.spatial_revision();
    system.advance_fires(19U);
    require(initial == fire_snapshot(system), "idle fire advance mutated state");
    require(capacity_revision == system.completed_capacity_revision(), "idle capacity revision");
    system.advance_fires(20U);
    reference_fire_step(reference);
    require(system.validate_invariants(), "fire batch invariant failure");
    require(fire_snapshot(system) == fire_snapshot(reference), "batched fire differs from immediate damage reference");
    require(capacity_revision != system.completed_capacity_revision(), "missing fire capacity revision");
    require(spatial_revision != system.spatial_revision(), "missing fire spatial revision");
    require(system.spatial_revision().has_value() && system.completed_capacity_revision().has_value() &&
        *system.spatial_revision() == *system.completed_capacity_revision() + 1U,
        "fire damage revision order changed");
    if (dump) row(std::cout, "fire-revisions", capacity_revision.value_or(0U), spatial_revision.value_or(0U),
        *system.completed_capacity_revision(), *system.spatial_revision());
    const auto& view = std::as_const(system);
    require(view.find(building::BuildingReference{2U, 1U})->lifecycle == BuildingLifecycleState::Declining, "declining threshold");
    const auto* abandoned = view.find(building::BuildingReference{3U, 1U});
    require(abandoned->lifecycle == BuildingLifecycleState::Abandoned &&
        abandoned->residential_occupancy == 0.0 && abandoned->commercial_occupancy == 0.0 &&
        abandoned->industrial_occupancy == 0.0 && abandoned->office_occupancy == 0.0 &&
        abandoned->employment_occupancy == 0.0, "abandonment did not clear all occupancy");
    require(view.fire_state({4U, 1U}) == nullptr, "repairable dying fire not removed");
    require(view.fire_state({5U, 1U})->phase == BuildingFirePhase::Burned, "severe fire did not leave burned shell");
    require(view.find(building::BuildingReference{5U, 1U})->condition == 0.0, "burned shell damage");
    require(system.private_development_ledger().state_hash() == reference.private_development_ledger().state_hash(), "fire changed private accounting");
    if (dump) std::cout << "mixed-fire\n" << fire_snapshot(system);
    const auto once = fire_snapshot(system);
    system.advance_fires(20U);
    require(once == fire_snapshot(system), "duplicate fire tick changed state");

    const auto before_damage = system.metrics();
    require(system.damage({9U, 1U}, 1.0), "standalone damage rejected");
    require(system.metrics().abandoned_buildings == before_damage.abandoned_buildings + 1U &&
        system.metrics().residential_occupancy == before_damage.residential_occupancy - 3.0 &&
        system.metrics().employment_occupancy == before_damage.employment_occupancy - 3.0,
        "standalone damage left stale metrics");
    const auto before_invalid = fire_snapshot(system);
    require(!system.damage({9U, 2U}, .1) && !system.damage({999U, 1U}, .1) &&
        !system.damage({10U, 1U}, std::numeric_limits<double>::quiet_NaN()), "invalid damage reference accepted");
    require(before_invalid == fire_snapshot(system), "invalid standalone damage mutated state");
    if (dump) std::cout << "standalone-damage\n" << fire_snapshot(system);

    auto invalid = fixture;
    invalid.fires.front().building.generation = 2U;
    building::ParcelBuildingSystem rejected(2U);
    require(!rejected.restore_persistent_state(invalid), "load accepted stale fire reference");
    invalid = fixture;
    invalid.fires.front().building.id = 999U;
    require(!rejected.restore_persistent_state(invalid), "load accepted absent fire reference");
    // Mutable access can replace a building generation while retaining a stale
    // fire. Earlier damage must still report that invalid intermediate fire,
    // even when its removal leaves fully valid final records.
    building::ParcelBuildingSystem stale(2U);
    auto dying_fixture = fixture;
    dying_fixture.fires = {
        {{1U, 1U}, BuildingFirePhase::Ignition, .12F, 0U, 0U},
        {{4U, 1U}, BuildingFirePhase::Dying, .01F, 0U, 0U}};
    require(stale.restore_persistent_state(dying_fixture), "dying fixture restore");
    stale.find(building::BuildingReference{4U, 1U})->generation = 2U;
    stale.find(building::ParcelReference{4U, 1U})->building.generation = 2U;
    stale.advance_fires(20U);
    require(stale.fire_state({4U, 1U}) == nullptr, "stale dying fire not removed");
    require(stale.validate_invariants(), "stale fire removal did not repair final references");
    require(!stale.metrics().stable, "invalid fire fallback lost intermediate validation result");
    if (dump) std::cout << "stale-dying-fire\n" << fire_snapshot(stale);

    // Normal demolition removes its fire atomically and never damages the old
    // generation during a later batch.
    building::ParcelBuildingSystem demolished(2U);
    require(demolished.restore_persistent_state(fixture), "demolition fixture restore");
    require(demolished.demolish({1U, 1U}), "burning building demolition");
    demolished.advance_fires(20U);
    require(demolished.validate_invariants() && demolished.fire_state({1U, 1U}) == nullptr,
        "demolition retained invalid fire reference");
    if (dump) std::cout << "demolished-fire\n" << fire_snapshot(demolished);
}

void economy_regressions(bool dump) {
    world::ChunkWorld world({20'000U, 4U, 0xC175EEDU});
    economy::EconomyConfig config;
    config.infrastructure_feedback.enabled = true;
    economy::AggregateEconomy system(world, config);
    for (std::uint64_t t = 0U; t < 16U; ++t)
        require(system.tick(t, economy::EconomyMode::Lod).stable, "economy warmup");
    std::vector<economy::BuildingTenantInput> inputs;
    for (std::uint32_t i = 0U; i < 64U; ++i)
        inputs.push_back({i + 1U, i % 4U, 256.0, {.4, .2, .2, 0.0, .2}});
    system.reconcile_building_tenants(inputs);
    require(system.validate_invariants(), "reconciled tenant invariants");
    const auto saved = system.capture_persistent_state();
    auto copy = system;
    auto moved = std::move(copy);
    for (std::uint64_t t : {16U, 17U, 31U, 32U, 2399U, 2400U, 2401U, 4800U}) {
        const auto m = system.tick(t, economy::EconomyMode::Lod);
        require(m.stable && moved.tick(t, economy::EconomyMode::Lod).stable,
            "cached tenant tick/copy/move invariant failure");
        require(system.state_hash() == moved.state_hash(), "copy/move changed economy state");
        require(system.validate_invariants(), "explicit economy validation");
        if (dump) {
            const auto totals = system.totals();
            row(std::cout, "economy", t, system.state_hash(), m.stable,
                m.local_chunks_processed, m.sectors_processed, m.trade_conservation_error,
                totals.population, totals.employment, totals.labor_force, totals.employed,
                totals.unemployed, totals.production, totals.inventory, totals.sales,
                totals.imports, totals.exports, totals.household_income, totals.firm_revenue,
                totals.firm_costs, totals.economic_output, totals.tax_base);
        }
    }
    // Reconciliation owns its result: caller-side input mutation cannot alter it.
    const auto hash = system.state_hash();
    inputs.front().building_id = 999U;
    require(system.state_hash() == hash, "tenant input was retained by reference");
    system.reconcile_building_tenants({});
    require(system.building_tenants().empty() && system.tick(4801U, economy::EconomyMode::Lod).stable,
        "clearing tenant snapshot retained stale validation");
    require(system.restore_persistent_state(saved), "economy valid restore after clear");

    for (unsigned fault = 0U; fault < 10U; ++fault) {
        auto bad = saved;
        auto& tenant = bad.building_tenants.front();
        switch (fault) {
        case 0U: tenant.building_id = 0U; break;
        case 1U: bad.building_tenants[1].building_id = tenant.building_id; break;
        case 2U: tenant.chunk_index = 4U; break;
        case 3U: tenant.residential_floor_area = -1.0; break;
        case 4U: tenant.vacant_business_floor_area = std::numeric_limits<double>::infinity(); break;
        case 5U: tenant.floor_area.back() = -1.0; break;
        case 6U: tenant.employment.back() = std::numeric_limits<double>::quiet_NaN(); break;
        case 7U: tenant.revenue.back() = -1.0; break;
        case 8U: bad.gpu_markets.front().sales = bad.gpu_markets.front().demand + 1.0; break;
        case 9U: bad.residual_services.front().potable_water_produced += 1.0; break;
        default: throw std::runtime_error("unknown fault");
        }
        require(!system.restore_persistent_state(bad), "load accepted invalid tenant/accounting state");
        require(!system.validate_invariants(), "explicit validation skipped corrupted state");
        require(!system.tick(17U, economy::EconomyMode::Lod).stable,
            "tick reused stale tenant or dynamic accounting validation after failed load");
        require(system.restore_persistent_state(saved), "valid restore failed after invalid load");
        require(system.tick(17U, economy::EconomyMode::Lod).stable, "valid restore retained failure cache");
    }
    // A mutable chunk element remains dynamically validated on every tick.
    system.chunk_at(0U).sectors.front().productivity = std::numeric_limits<double>::quiet_NaN();
    require(!system.tick(18U, economy::EconomyMode::Lod).stable, "tick skipped mutable dynamic sector validation");
    require(system.restore_persistent_state(saved), "economy reset by restore");

    // Active building fires must hash identically across refresh_metrics() and restore_persistent_state().
    auto fire_state = fire_fixture();
    building::ParcelBuildingSystem fire_sys(2U);
    require(fire_sys.restore_persistent_state(fire_state), "fire hash test restore");
    const auto initial_fire_hash = fire_sys.metrics().state_hash;
    require(fire_sys.extinguish({8U, 1U}), "extinguish triggers refresh/hash update");
    const auto updated_fire_hash = fire_sys.metrics().state_hash;
    require(updated_fire_hash != initial_fire_hash, "fire extinguish changes state_hash");
    auto saved_fires = fire_sys.capture_persistent_state();
    building::ParcelBuildingSystem reloaded_fires(2U);
    require(reloaded_fires.restore_persistent_state(saved_fires), "reloaded fire state accepted");
    require(reloaded_fires.metrics().state_hash == updated_fire_hash, "fire state hash matches across capture/restore");

    // Live world replacement can resize districts before economy restore.
    // Keep a tenant pointing at the former last district to detect stale checks.
    world::ChunkWorld smaller({10'000U, 2U, 0x51A11U});
    economy::AggregateEconomy small_economy(smaller, config);
    require(small_economy.tick(0U, economy::EconomyMode::Lod).stable, "small economy fixture");
    auto small_state = small_economy.capture_persistent_state();
    require(world.restore_persistent_state(smaller.capture_persistent_state()), "world resize");
    small_state.building_tenants = saved.building_tenants;
    require(!system.restore_persistent_state(small_state), "resize accepted out-of-range tenants");
    require(!system.tick(1U, economy::EconomyMode::Lod).stable, "resize reused old tenant certificate");
    small_state.building_tenants.clear();
    require(system.restore_persistent_state(small_state), "valid resized economy restore");
    require(system.tick(2U, economy::EconomyMode::Lod).stable, "resized empty snapshot tick");
    if (dump) row(std::cout, "resized-economy", system.state_hash(), system.validate_invariants());
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool dump = argc == 2 && std::string(argv[1]) == "--dump-equivalence";
        if (dump) std::cout << std::hexfloat;
        economy_regressions(dump);
        fire_regressions(dump);
        if (!dump) std::cout << "CPU economy validation and fire batch regressions passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
