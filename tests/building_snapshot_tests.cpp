#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"
#include "engine/persistence/building_save.h"
#include <bit>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
unsigned checks = 0;
void require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
template<class T> bool same_bits(const T& a, const T& b) {
    return std::bit_cast<std::array<std::byte, sizeof(T)>>(a) ==
        std::bit_cast<std::array<std::byte, sizeof(T)>>(b);
}
}

namespace metroplex::building {
// Compare the full saved payload (including all record fields), plus every
// non-persistent input, index and diagnostic. No mesh/hash golden values.
struct ParcelBuildingSnapshotTestAccess {
    static void equal(const ParcelBuildingSystem& a, const ParcelBuildingSystem& b) {
        auto left = a.capture_persistent_state(), right = b.capture_persistent_state();
        require(left.metrics.state_hash == right.metrics.state_hash, "snapshot state hash differs");
        // Mutable pointers can intentionally leave the derived hash stale.
        // Disable restore's hash validation only in these comparison inputs.
        left.metrics.state_hash = right.metrics.state_hash = 0;
        std::vector<std::uint8_t> lhs, rhs;
        require(persistence::encode_building_state(left, lhs) &&
            persistence::encode_building_state(right, rhs), "comparison state is invalid");
        require(lhs == rhs, "snapshot saved content differs from fresh copy");
        require(a.current_calendar_year_ == b.current_calendar_year_ &&
            a.growable_assets_ == b.growable_assets_ &&
            a.road_utility_access_enabled_ == b.road_utility_access_enabled_ &&
            a.tenant_appearances_ == b.tenant_appearances_ &&
            a.tenant_appearance_revision_ == b.tenant_appearance_revision_ &&
            a.completed_capacity_revision_ == b.completed_capacity_revision_ &&
            a.spatial_revision_ == b.spatial_revision_ &&
            a.road_utility_revision_ == b.road_utility_revision_ &&
            a.snapshot_revision_.value == b.snapshot_revision_.value &&
            bool(a.external_mutable_access_) == bool(b.external_mutable_access_) &&
            a.defer_metric_refresh_ == b.defer_metric_refresh_ &&
            a.dense_parcel_index_ == b.dense_parcel_index_ &&
            same_bits(a.tick_profile_ms_, b.tick_profile_ms_), "snapshot runtime content differs");
        require(a.building_market_viability_.size() == b.building_market_viability_.size(),
            "snapshot viability count differs");
        for (const auto& [id, value] : a.building_market_viability_) {
            const auto found = b.building_market_viability_.find(id);
            require(found != b.building_market_viability_.end() && same_bits(value, found->second),
                "snapshot viability differs");
        }
        require(a.parcel_index_by_id_.size() == a.parcels_.size() &&
            b.parcel_index_by_id_.size() == a.parcel_index_by_id_.size(), "snapshot parcel index size differs");
        for (const auto& parcel : a.parcels_) {
            const auto first = a.parcel_index_by_id_.find(parcel.id), second = b.parcel_index_by_id_.find(parcel.id);
            require(first != a.parcel_index_by_id_.end() && second != b.parcel_index_by_id_.end() &&
                first->second == second->second, "snapshot parcel lookup differs");
        }
        // These are the complete key sets used by this fixture, including a
        // road with no parcel. Count checks ensure no entries go unexamined.
        std::size_t access_count = 0, rates_count = 0;
        for (std::uint64_t road : {1ULL, 77ULL}) {
            const auto x = a.road_utility_access_.find(road), y = b.road_utility_access_.find(road);
            require((x == a.road_utility_access_.end()) == (y == b.road_utility_access_.end()),
                "snapshot road access key differs");
            if (x != a.road_utility_access_.end()) {
                ++access_count;
                require(x->second == y->second, "snapshot road access differs");
            }
            const auto u = a.road_utility_rates_.find(road), v = b.road_utility_rates_.find(road);
            require((u == a.road_utility_rates_.end()) == (v == b.road_utility_rates_.end()),
                "snapshot road rate key differs");
            if (u != a.road_utility_rates_.end()) {
                ++rates_count;
                require(same_bits(u->second, v->second), "snapshot road rate bits differ");
            }
        }
        require(access_count == a.road_utility_access_.size() && access_count == b.road_utility_access_.size() &&
            rates_count == a.road_utility_rates_.size() && rates_count == b.road_utility_rates_.size(),
            "unexamined snapshot road lookup entries");
    }
};
}

int main() try {
    using namespace metroplex;
    using namespace building;
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    ParcelBuildingConfig config;
    config.update_period = 1;
    config.construction_duration_low = 32;
    config.construction_duration_medium = 64;
    ParcelBuildingSystem city(1, config);
    auto verify = [&](const ParcelBuildingSystem& model) {
        auto snapshot = model.shared_snapshot();
        const ParcelBuildingSystem fresh(model);
        ParcelBuildingSnapshotTestAccess::equal(*snapshot, fresh);
        const auto repeat = model.shared_snapshot();
        require((repeat == snapshot) == model.snapshot_revision().has_value(),
            "snapshot reuse/fallback policy differs");
        ParcelBuildingSnapshotTestAccess::equal(*repeat, fresh);
        return snapshot;
    };
    auto step = [&](const char* name, auto operation) {
        try {
            const auto before = verify(city);
            const ParcelBuildingSystem frozen(*before);
            operation();
            const auto after = verify(city);
            require(before != after, "mutation reused a snapshot");
            ParcelBuildingSnapshotTestAccess::equal(*before, frozen);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string(name) + ": " + error.what());
        }
    };
    verify(city);
    step("calendar", [&] { city.set_current_calendar_year(2026); });
    const auto unchanged_year = verify(city);
    city.set_current_calendar_year(2026);
    require(city.shared_snapshot() == unchanged_year, "unchanged calendar invalidated snapshot");
    step("catalog", [&] { city.set_growable_asset_catalog(&catalog); });
    std::array<ParcelFormationInput, 1> formation{};
    formation[0].use_explicit_candidates = true;
    formation[0].candidates.push_back({{0, 0, 20, 20, 0}, 1});
    step("add parcel", [&] { require(city.rebuild_dirty(formation) == 1, "parcel not formed"); });
    const ParcelReference lot{city.parcels()[0].id, city.parcels()[0].generation};
    step("municipal purchase", [&] { require(city.purchase_municipal_land(lot, 100, 0), "purchase failed"); });
    step("municipal sale", [&] { require(city.sell_municipal_land(lot), "sale failed"); });
    BuildingEntity prototype;
    prototype.asset_id = 1;
    prototype.floor_area = 220;
    prototype.residential_capacity = 1;
    prototype.lifecycle = BuildingLifecycleState::Active;
    BuildingReference home;
    step("completed building", [&] {
        home = city.create_building(lot, prototype);
        require(home.id != 0, "building not created");
    });
    step("asset binding", [&] { city.set_growable_asset_catalog(&catalog); });
    require(city.asset_binding(home.id) != nullptr, "fixture has no asset binding");
    step("placement", [&] { require(city.set_asset_placement(home.id, 0.2F, 0.3F), "placement failed"); });
    step("surface", [&] { require(city.set_parcel_surface(home.id, ParcelSurfaceOverride::Gravel), "surface failed"); });
    step("tenant", [&] { require(city.set_tenant_appearance(home.id, TenantAppearance::Retail), "tenant failed"); });
    step("viability", [&] { city.set_building_market_viability(home.id, 0.3); });
    step("name", [&] { require(city.rename(home, "Snapshot home"), "rename failed"); });
    step("utility access", [&] { city.set_road_utility_access({{1ULL, std::uint8_t{7}}, {77ULL, std::uint8_t{3}}}, true); });
    step("utility rates", [&] { city.set_road_utility_rates({{1, {1., .5, .4}}, {77, {0., .2, .3}}}); });
    step("utility signed zero", [&] { city.set_road_utility_rates({{1, {1., .5, .4}}, {77, {-0., .2, .3}}}); });
    step("chunk ownership", [&] { require(city.assign_chunk_municipality(0, 2), "assign chunk failed"); });
    step("parcel ownership", [&] {
        const std::array<regional::MunicipalityId, 1> owners{3};
        require(city.assign_parcel_municipalities(owners) == 1, "assign parcel failed");
    });
    step("damage", [&] { require(city.damage(home, .01), "damage failed"); });
    step("ignite", [&] { require(city.ignite(home, 0), "ignite failed"); });
    step("advance fire", [&] { city.advance_fires(20); });
    step("extinguish", [&] { require(city.extinguish(home), "extinguish failed"); });
    step("private budget", [&] { city.set_private_construction_budget(0, 100000); });
    step("private market", [&] { require(city.set_private_development_market({}, 0), "market failed"); });
    // Rejected/idempotent mutators also conservatively invalidate the copy.
    step("surplus", [&] { (void)city.receive_private_development_surplus(1, 1, 0); });
    step("repayment", [&] { (void)city.repay_private_development_debt(2, 1, 0); });
    auto record = city.demolition_record(home);
    require(record.has_value(), "demolition record missing");
    step("demolish", [&] { require(city.demolish(home), "demolition failed"); });
    step("undo demolition", [&] { require(city.restore_demolished(*record), "undo failed"); });
    formation[0].candidates.push_back({{40, 0, 20, 20, 0}, 1});
    step("dirty chunk", [&] { require(city.mark_chunk_dirty(0), "mark failed"); });
    step("add construction lot", [&] { require(city.rebuild_dirty(formation) == 1, "rebuild failed"); });
    ParcelReference construction_lot;
    for (const auto& parcel : city.parcels()) if (!parcel.building.id) construction_lot = {parcel.id, parcel.generation};
    require(construction_lot.id != 0, "construction lot missing");
    // Exercise both natural force-development and batch completion entry points.
    ParcelDevelopmentInput demand;
    demand.demand[0] = 1;
    BuildingReference project;
    step("construction start", [&] {
        project = city.force_develop(construction_lot, demand, 21);
        require(project.id != 0, "construction not started");
    });
    std::array<ParcelDevelopmentInput, 1> inputs{};
    inputs[0].development_enabled = false;
    step("construction progress", [&] { city.tick(30, inputs, true); });
    require(std::as_const(city).find(project)->lifecycle == BuildingLifecycleState::UnderConstruction,
        "construction fixture completed too early");
    step("construction completion", [&] { city.tick(100, inputs, true); });
    require(std::as_const(city).find(project)->lifecycle != BuildingLifecycleState::UnderConstruction,
        "construction fixture did not complete");
    step("batch creation", [&] { (void)city.create_buildings({}); });
    step("direct creation rejection", [&] { (void)city.create_direct_building(0, 1, {}, 1, {}, 1, 100); });
    transport::RoadNetworkSource roads;
    step("frontage repair", [&] { (void)city.reconcile_occupied_road_frontage(formation, roads); });
    step("demolish completed project", [&] { require(city.demolish(project), "project demolition failed"); });
    formation[0].candidates.pop_back();
    step("dirty removed lot", [&] { require(city.mark_chunk_dirty(0), "remove mark failed"); });
    step("remove vacant parcel", [&] { require(city.rebuild_dirty(formation) == 1, "remove rebuild failed"); });
    require(city.parcels().size() == 1, "vacant parcel not removed");
    auto saved = city.capture_persistent_state();
    step("restore", [&] { require(city.restore_persistent_state(saved), "restore failed"); });
    step("catalog after restore", [&] { city.set_growable_asset_catalog(&catalog); });
    // Copy/move replacement at the same address must never match old content.
    ParcelBuildingSystem replacement(city);
    replacement.set_current_calendar_year(2030);
    auto replacement_snapshot = verify(replacement);
    step("copy assignment", [&] { city = replacement; });
    step("move assignment", [&] {
        ParcelBuildingSystem moved(1, config);
        city = std::move(moved);
    });
    const auto replacement_revision = replacement.snapshot_revision();
    step("copy back", [&] { city = replacement; });
    require(city.snapshot_revision() != replacement_revision,
        "copy assignment did not receive a distinct revision");
    ParcelBuildingSnapshotTestAccess::equal(*replacement_snapshot, replacement);
    {
        ParcelBuildingSystem source(replacement);
        const auto source_snapshot = verify(source);
        const auto old_revision = source.snapshot_revision();
        ParcelBuildingSystem moved(std::move(source));
        require(source.snapshot_revision() != old_revision, "move construction did not invalidate source");
        require(moved.shared_snapshot() == source_snapshot, "move lost an unchanged snapshot");
        verify(moved);
        const auto moved_revision = moved.snapshot_revision();
        auto& alias = moved;
        moved = std::move(alias);
        require(moved.snapshot_revision() != moved_revision && moved.shared_snapshot() != source_snapshot,
            "self-move reused an old snapshot");
    }
    require(city.find(BuildingReference{999999, 1}) == nullptr && city.snapshot_revision().has_value(),
        "failed mutable lookup disabled reuse");
    {
        ParcelBuildingSystem parcel_access(replacement);
        const auto before = verify(parcel_access);
        const auto parcel_ref = std::as_const(parcel_access).find(home)->parcel;
        auto* parcel = parcel_access.find(parcel_ref);
        require(parcel != nullptr && !parcel_access.snapshot_revision(), "parcel lookup did not disable reuse");
        const auto after_lookup = verify(parcel_access);
        require(before != after_lookup, "mutable parcel lookup reused a snapshot");
        parcel->development_pressure[0] = .8;
        const auto after_write = verify(parcel_access);
        require(after_write != after_lookup, "retained parcel pointer reused a snapshot");
    }
    BuildingEntity* escaped = nullptr;
    step("mutable building lookup", [&] {
        escaped = city.find(home);
        require(escaped != nullptr, "mutable building missing");
    });
    require(!city.snapshot_revision(), "mutable access still permits reuse");
    step("retained building pointer", [&] { escaped->condition = .6; escaped->residential_capacity = 2; });
    // Assignment can reuse vector storage. The unsafe flag must survive even
    // assignment from a safe model, regardless of allocator/storage choices.
    step("assignment after escape", [&] { city = replacement; });
    require(!city.snapshot_revision(), "assignment cleared mutable-access fallback");
    const auto current_lot = std::as_const(city).find(home)->parcel;
    step("mutable parcel lookup", [&] {
        auto* parcel = city.find(current_lot);
        require(parcel != nullptr, "mutable parcel missing");
        parcel->development_pressure[0] = .75;
    });
    ParcelRecord* retained = city.find(current_lot);
    step("retained parcel pointer", [&] { retained->footprint.center_x += .1; });
    saved = replacement.capture_persistent_state();
    step("restore after escape", [&] { require(city.restore_persistent_state(saved), "unsafe restore failed"); });
    require(!city.snapshot_revision(), "restore cleared mutable-access fallback");
    step("move after escape", [&] { city = ParcelBuildingSystem(replacement); });
    require(!city.snapshot_revision(), "move cleared mutable-access fallback");
    std::cout << "Building snapshot equivalence: " << checks << " checks passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
