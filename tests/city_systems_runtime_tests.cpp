#include "engine/app/city_systems_runtime.h"

#include <cmath>
#include <iostream>

namespace {
using namespace metroplex;
#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "city systems runtime check failed line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)
}

int main() {
    using namespace metroplex;
    constexpr std::size_t Count = 4U;
    world::ChunkWorld world({4000U, Count, 7001U});
    economy::AggregateEconomy economy(world);
    app::CitySystemsRuntime runtime(Count);
    // The regional fixture's accounting coordinates are linear, but physical
    // ownership follows a rectangular map. Ordinary worlds retain their native
    // geographic chunk lookup, including nearest-edge behavior.
    world::ChunkWorld regional_world({0U,96U,17U});
    const app::CityServiceRegionGrid region{12U,2560.0,2304.0};
    CHECK(app::city_service_chunk_at(regional_world,10.0,10.0,128.0,region)==0U);
    CHECK(app::city_service_chunk_at(regional_world,2559.0,10.0,128.0,region)==11U);
    CHECK(app::city_service_chunk_at(regional_world,10.0,2303.0,128.0,region)==84U);
    CHECK(app::city_service_chunk_at(regional_world,2559.0,2303.0,128.0,region)==95U);
    CHECK(app::city_service_chunk_at(regional_world,-100.0,-100.0,128.0,region)==0U);
    CHECK(app::city_service_chunk_at(regional_world,5000.0,5000.0,128.0,region)==95U);
    CHECK(app::city_service_chunk_at(regional_world,320.0,64.0,128.0)==2U);
    CHECK(app::city_service_chunk_at(regional_world,320.0,2303.0,128.0)==2U);
    for (std::uint32_t row=0;row<8U;++row)
        for (std::uint32_t column=0;column<12U;++column)
            CHECK(app::city_service_chunk_at(regional_world,(column+.5)*2560.0/12.0,
                (row+.5)*2304.0/8.0,128.0,region)==row*12U+column);
    CHECK(runtime.chunk_telecom_service(0U) == 0.0);
    CHECK(runtime.chunk_telecom_productivity(0U) == 1.0);
    CHECK(runtime.utilities.config().update_period == 120U);
    CHECK(runtime.regional.ensure_default_municipality() == 1U);
    CHECK(runtime.regional.rename_municipality(1U, "Centre \"West\""));
    // Several buildings in one chunk contribute weighted bandwidth demand.
    // A large uncovered building cannot disappear behind one covered home.
    std::vector<utilities::TelecomFacility> radio{{15U, utilities::TelecomFacilityKind::RadioMast, 0.0, 0.0, true}};
    const std::vector<utilities::TelecomDemandPoint> demand_points{
        {0U, 0.0, 0.0, 100.0, 0.0, 0.0, 0.0},
        {0U, 100000.0, 0.0, 300.0, 0.0, 0.0, 0.0}};
    const std::vector<utilities::UtilityFacility> legacy_facilities{
        {15U, utilities::UtilityKind::Telecommunications, 0U, 0U, 2000.0, 0.0, 1800.0, 18.0, 0.0, true}};
    CHECK(runtime.update_services(0U, world, economy, radio, demand_points, legacy_facilities, {}));
    CHECK(std::abs(runtime.chunk_telecom_service(0U) - 0.25) < 1e-9);
    CHECK(std::abs(runtime.chunk_telecom_productivity(0U) - 1.02) < 1e-9);
    CHECK(runtime.chunk_telecom_service(1U) == 1.0);
    CHECK(runtime.shared_service_ratio(0U, regional::SharedServiceKind::Utilities) == 1.0);
    CHECK(runtime.utilities.facilities().size() == 1U);
    CHECK(runtime.utilities.facilities()[0].id == 15U);
    // Parent supplies the physical road/power outcome in the active flag.
    // Switching off that flag cuts actual radio service and business bonus.
    radio[0].active = false;
    CHECK(runtime.update_services(120U, world, economy, radio, demand_points, {}, {}));
    CHECK(runtime.chunk_telecom_service(0U) == 0.0);
    CHECK(runtime.chunk_telecom_productivity(0U) == 1.0);
    CHECK(runtime.utilities.facilities().empty());

    const auto east = runtime.regional.create_municipality("East\\Side");
    CHECK(east != 0U && east != 1U);
    CHECK(runtime.regional.assign_chunk(1U, east));
    CHECK(runtime.regional.set_tax_rates(east, 0.02, 0.012, 0.006));
    const std::vector<regional::RegionalServiceSupply> supplies{
        {1U, regional::SharedServiceKind::Utilities, 20.0, 100.0, 100.0},
        {east, regional::SharedServiceKind::Utilities, 40.0, 0.0, 0.0}};
    CHECK(runtime.update_services(240U, world, economy, radio, demand_points, {}, supplies));
    CHECK(runtime.shared_service_ratio(1U, regional::SharedServiceKind::Utilities) == 0.0);
    CHECK(runtime.shared_service_ratio(0U, regional::SharedServiceKind::Utilities) == 1.0);
    CHECK(runtime.regional.add_agreement({91U, 1U, east, regional::SharedServiceKind::Utilities, 0.5, true}));
    CHECK(runtime.update_services(360U, world, economy, radio, demand_points, {}, supplies));
    CHECK(runtime.shared_service_ratio(1U, regional::SharedServiceKind::Utilities) == 1.0);
    CHECK(runtime.sharing.transfers.size() == 1U);
    CHECK(runtime.sharing.transfers[0].capacity == 40.0);
    CHECK(runtime.sharing.transfers[0].monthly_payment > 0.0);
    double regional_transfer_balance = 0.0;
    for (const auto& allocation : runtime.sharing.allocations) regional_transfer_balance += allocation.net_monthly_transfer;
    CHECK(std::abs(regional_transfer_balance) < 1e-9);

    // A recovered supply must release a previous material shortage, and road
    // passenger figures must exclude the freight stored in trips_by_mode[0].
    app::CitySystemsRuntime reporting(Count);
    auto report_state=reporting.networks.capture_persistent_state();
    report_state.logistics.chunks[0].availability=.2;
    report_state.logistics.metrics.state_hash=0U;
    report_state.multimodal.zones[0].road_passenger_trips=12;
    report_state.multimodal.zones[1].road_passenger_trips=8;
    report_state.multimodal.metrics.trips_by_mode[0]=999;
    report_state.multimodal.metrics.state_hash=0U;
    CHECK(reporting.networks.restore_persistent_state(report_state));
    building::ParcelDevelopmentInput material_input;
    material_input.freight_accessibility=.8;
    reporting.apply_parcel_logistics(0U,material_input);
    CHECK(material_input.construction_material_availability==.2);
    report_state=reporting.networks.capture_persistent_state();
    report_state.logistics.chunks[0].availability=.9;
    report_state.logistics.metrics.state_hash=0U;
    CHECK(reporting.networks.restore_persistent_state(report_state));
    material_input.freight_accessibility=.8;
    reporting.apply_parcel_logistics(0U,material_input);
    CHECK(material_input.construction_material_availability==.9);
    CHECK(material_input.freight_accessibility==.8);
    reporting.apply_parcel_logistics(Count,material_input);
    CHECK(material_input.construction_material_availability==1.0);
    CHECK(reporting.snapshot_json(world).find("\"roadPassengers\":20,")!=std::string::npos);

    // Snapshot is a correctly escaped fragment with the keys consumed by both
    // management panels, including actual per-district planning observations.
    runtime.status = "Applied\n\"OK\"";
    std::vector<building::DevelopmentUnitState> units(2U);
    units[0].chunk_index = 0U; units[0].redevelopment_pressure[0] = 0.2;
    units[1].chunk_index = 1U; units[1].redevelopment_pressure[0] = 0.8;
    const auto json = runtime.snapshot_json(world, units);
    CHECK(json.starts_with(",\"cityNetworks\":{"));
    for (const auto* key : {"regionalNetwork", "roadFreight", "railFreight", "shortages", "roadPassengers",
        "railPassengers", "averageTravelMinutes", "freightRoadAllocation", "telecom", "development",
        "municipalities", "agreements", "transfers", "costShareFirst", "monthlyPayment"})
        CHECK(json.find(std::string("\"") + key + "\"") != std::string::npos);
    CHECK(json.find("Centre \\\"West\\\"") != std::string::npos);
    CHECK(json.find("East\\\\Side") != std::string::npos);
    CHECK(json.find("Applied\\u000a\\\"OK\\\"") != std::string::npos);
    CHECK(json.find("\"chunk\":1") < json.find("\"chunk\":0"));
    CHECK(json.find("\"chunks\":") == std::string::npos);
    // More than one unit can report the same district and redevelopment
    // pressure. Top-60 selection must preserve the old stable tie order and
    // exclude units outside the current world, even if their pressure is high.
    std::vector<building::DevelopmentUnitState> many_units(93U);
    for (std::size_t index = 0; index < many_units.size(); ++index) {
        auto& unit = many_units[index];
        unit.chunk_index = static_cast<std::uint32_t>(index % Count);
        unit.redevelopment_pressure[0] = static_cast<double>((index * 17U) % 11U) / 10.0;
        unit.average_condition = static_cast<double>(index) / 100.0;
    }
    many_units.back().chunk_index = Count;
    many_units.back().redevelopment_pressure[0] = 10.0;
    auto expected_units = many_units;
    expected_units.pop_back();
    std::stable_sort(expected_units.begin(), expected_units.end(), [](const auto& a, const auto& b) {
        const auto first = *std::max_element(a.redevelopment_pressure.begin(), a.redevelopment_pressure.end());
        const auto second = *std::max_element(b.redevelopment_pressure.begin(), b.redevelopment_pressure.end());
        return first != second ? first > second : a.chunk_index < b.chunk_index;
    });
    expected_units.resize(60U);
    CHECK(runtime.snapshot_json(world, many_units) == runtime.snapshot_json(world, expected_units));
    const auto before = runtime.capture();
    const auto bytes = persistence::encode_city_systems(before);
    persistence::CitySystemsPersistentState decoded;
    CHECK(persistence::decode_city_systems(bytes, decoded));
    app::CitySystemsRuntime restored(0U);
    CHECK(restored.restore(decoded));
    CHECK(restored.chunk_telecom_service(0U) == 0.0);
    CHECK(restored.chunk_telecom_productivity(0U) == 1.0);
    CHECK(restored.regional.agreements().size() == 1U);
    CHECK(restored.regional.chunk_municipalities()[1U] == east);
    const auto paused_state=persistence::encode_city_systems(restored.capture());
    auto paused_radio=radio;
    paused_radio[0].active=true;
    CHECK(restored.update_services(480U,world,economy,paused_radio,demand_points,legacy_facilities,supplies,{},false));
    CHECK(std::abs(restored.chunk_telecom_service(0U)-.25)<1e-9);
    CHECK(persistence::encode_city_systems(restored.capture())==paused_state);
    CHECK(restored.update_services(480U, world, economy, radio, demand_points, {}, supplies));
    CHECK(runtime.update_services(480U, world, economy, radio, demand_points, {}, supplies));
    CHECK(restored.regional.state_hash() == runtime.regional.state_hash());
    CHECK(restored.utilities.state_hash() == runtime.utilities.state_hash());
    CHECK(restored.shared_service_ratio(1U, regional::SharedServiceKind::Utilities) == 1.0);
    const auto service_hash = restored.utilities.state_hash();
    CHECK(!restored.update_services(120U, world, economy, radio, demand_points, {}, supplies));
    CHECK(restored.utilities.state_hash() == service_hash);
    auto invalid = decoded;
    invalid.regional.chunk_municipality.push_back(east);
    CHECK(!restored.restore(invalid));
    CHECK(restored.regional.chunk_municipalities().size() == Count);

    CHECK(restored.networks.set_policy({0.43, 0.7}));
    auto before_annexation = restored.capture();
    before_annexation.networks.logistics.chunks[0].inventory[0] = 77.0;
    before_annexation.networks.logistics.metrics.state_hash = 0U;
    CHECK(restored.restore(before_annexation));
    CHECK(restored.resize_chunks(8U));
    const auto expanded = restored.capture();
    CHECK(expanded.networks.logistics.chunks.size() == 8U);
    CHECK(expanded.networks.multimodal.zones.size() == 8U);
    CHECK(expanded.utilities.chunks.size() == 8U);
    CHECK(expanded.networks.policy.freight_road_allocation == 0.43);
    CHECK(expanded.networks.logistics.chunks[0].inventory[0] == 77.0);
    CHECK(expanded.utilities.chunks[0].waste_backlog == before_annexation.utilities.chunks[0].waste_backlog);
    CHECK(expanded.utilities.config.update_period == before_annexation.utilities.config.update_period);
    CHECK(expanded.networks.logistics.last_update_tick == before_annexation.networks.logistics.last_update_tick);
    CHECK(expanded.networks.logistics.has_update_tick == before_annexation.networks.logistics.has_update_tick);
    CHECK(expanded.regional.chunk_municipality[1U] == east);
    CHECK(expanded.regional.chunk_municipality[7U] == 1U);
    CHECK(expanded.regional.agreements.size() == 1U);
    CHECK(expanded.utilities.chunks[4U].chunk.x == 4);
    CHECK(expanded.networks.multimodal.zones[4U].chunk.x == 4);
    CHECK(persistence::validate_city_systems(expanded, 8U));
    CHECK(persistence::decode_city_systems(persistence::encode_city_systems(expanded), decoded));
    CHECK(restored.resize_chunks(8U));
    CHECK(!restored.resize_chunks(4U));
    CHECK(restored.utilities.chunks().size() == 8U);

    // Complementary ownership is common: one town owns power and sewage,
    // another owns the water plant. Agreements must share those physical
    // surpluses before taking the minimum usable utility service.
    app::CitySystemsRuntime complementary(2U);
    const auto partner = complementary.regional.create_municipality("Partner");
    CHECK(complementary.regional.assign_chunk(1U, partner));
    CHECK(complementary.regional.add_agreement({51U, 1U, partner, regional::SharedServiceKind::Civic, 0.5, true}));
    CHECK(complementary.regional.add_agreement({52U, 1U, partner, regional::SharedServiceKind::Transit, 0.5, true}));
    const std::vector<regional::RegionalServiceSupply> other_services{
        {1U, regional::SharedServiceKind::Civic, 10.0, 20.0, 20.0},
        {partner, regional::SharedServiceKind::Civic, 10.0, 0.0, 0.0},
        {1U, regional::SharedServiceKind::Transit, 10.0, 0.0, 0.0},
        {partner, regional::SharedServiceKind::Transit, 10.0, 20.0, 20.0}};
    complementary.sharing = complementary.regional.plan_shared_services(other_services);
    CHECK(complementary.sharing.transfers.size() == 2U);
    const std::array<std::vector<regional::RegionalServiceSupply>, 3> physical_supplies{{
        {{1U, regional::SharedServiceKind::Utilities, 100.0, 220.0, 220.0},
         {partner, regional::SharedServiceKind::Utilities, 100.0, 0.0, 0.0}},
        {{1U, regional::SharedServiceKind::Utilities, 100.0, 0.0, 0.0},
         {partner, regional::SharedServiceKind::Utilities, 100.0, 220.0, 440.0}},
        {{1U, regional::SharedServiceKind::Utilities, 100.0, 220.0, 330.0},
         {partner, regional::SharedServiceKind::Utilities, 100.0, 0.0, 0.0}}}};
    CHECK(complementary.share_physical_utilities(physical_supplies));
    CHECK(complementary.shared_service_ratio(0U, regional::SharedServiceKind::Utilities) == 0.0);
    CHECK(complementary.shared_service_ratio(1U, regional::SharedServiceKind::Utilities) == 0.0);
    CHECK(complementary.shared_service_ratio(1U, regional::SharedServiceKind::Civic) == 1.0);
    CHECK(complementary.shared_service_ratio(0U, regional::SharedServiceKind::Transit) == 1.0);
    CHECK(complementary.regional.add_agreement({53U, 1U, partner, regional::SharedServiceKind::Utilities, 0.5, true}));
    const auto municipal_hash = complementary.regional.state_hash();
    CHECK(complementary.share_physical_utilities(physical_supplies));
    CHECK(complementary.regional.state_hash() == municipal_hash);
    CHECK(complementary.shared_service_ratio(0U, regional::SharedServiceKind::Utilities) == 1.0);
    CHECK(complementary.shared_service_ratio(1U, regional::SharedServiceKind::Utilities) == 1.0);
    CHECK(complementary.sharing.transfers.size() == 5U);
    for (const auto& physical_plan : complementary.physical_utility_sharing) {
        double imported = 0.0, exported = 0.0, payment_balance = 0.0;
        double capacity_before = 0.0, capacity_after = 0.0;
        CHECK(physical_plan.valid);
        CHECK(physical_plan.transfers.size() == 1U);
        for (const auto& allocation : physical_plan.allocations) {
            imported += allocation.imported_capacity; exported += allocation.exported_capacity;
            payment_balance += allocation.net_monthly_transfer;
            capacity_before += allocation.local_capacity;
            const auto remaining = allocation.local_capacity + allocation.imported_capacity - allocation.exported_capacity;
            CHECK(remaining >= 0.0);
            capacity_after += remaining;
        }
        CHECK(imported == 100.0 && exported == 100.0);
        CHECK(std::abs(payment_balance) < 1e-9);
        CHECK(std::abs(capacity_before - capacity_after) < 1e-9);
    }
    double combined_balance = 0.0;
    for (const auto& allocation : complementary.sharing.allocations) combined_balance += allocation.net_monthly_transfer;
    CHECK(std::abs(combined_balance) < 1e-9);
    world::ChunkWorld partner_world({200U, 2U, 7U});
    const auto transfers_json = complementary.snapshot_json(partner_world);
    CHECK(transfers_json.find("\"fiscalBalance\":25") != std::string::npos);
    CHECK(transfers_json.find("\"fiscalBalance\":-25") != std::string::npos);
    CHECK(complementary.share_physical_utilities(physical_supplies));
    CHECK(complementary.snapshot_json(partner_world) == transfers_json);
    auto incomplete_supplies = physical_supplies;
    incomplete_supplies[1].pop_back();
    CHECK(!complementary.share_physical_utilities(incomplete_supplies));
    CHECK(complementary.snapshot_json(partner_world) == transfers_json);

    // ChunkWorld deliberately retains one geographic chunk for an empty city.
    world::ChunkWorld empty_world({0U, 1U, 0U});
    economy::AggregateEconomy empty_economy(empty_world);
    app::CitySystemsRuntime empty(1U);
    CHECK(empty.update_services(0U, empty_world, empty_economy, {}, {}, {}, {}));
    CHECK(persistence::validate_city_systems(empty.capture(), 1U));
    CHECK(empty.snapshot_json(empty_world).find("\"development\":[]") != std::string::npos);
    // A paused Load may rebuild ownership/derived plans repeatedly at tick zero.
    // Neither the layer cadence nor the last successful solve's updated flags
    // may change merely because the same save was opened again.
    const auto empty_saved = persistence::encode_city_systems(empty.capture());
    for (int reload = 0; reload < 2; ++reload) {
        app::CitySystemsRuntime paused_load(0U);
        CHECK(paused_load.restore(empty.capture()));
        CHECK(paused_load.update_services(0U, empty_world, empty_economy, {}, {}, {}, {}, {}, false));
        CHECK(paused_load.utilities.metrics().updated);
        CHECK(paused_load.regional.metrics().updated);
        CHECK(persistence::encode_city_systems(paused_load.capture()) == empty_saved);
        empty = std::move(paused_load);
    }

    return 0;
}
