#include "engine/building/direct_construction.h"
#include "engine/graphics/townhouse_lot.h"
#include "engine/app/direct_construction_tool.h"
#include "engine/placement/placement_solver.h"
#include "engine/persistence/building_save.h"
#include "engine/finance/municipal_finance.h"
#include "engine/ui/web_message_contract.h"
#include <iostream>
#include <numbers>
#include <limits>
#include <stdexcept>
using namespace metroplex;
void require(bool value, const char* label) { if (!value) throw std::runtime_error(label); }
int main() { try {
    for (const auto previous : {ui::UiControlId::RailStationLocal, ui::UiControlId::RailStationCentral,
        ui::UiControlId::RailStationSurface, ui::UiControlId::RailStationElevated,
        ui::UiControlId::RailStationUnderground, ui::UiControlId::RailDepot}) {
        ui::PlayerUiState state;
        state.category = ui::BuildCategory::Rail; state.active_option = previous;
        state.tool = ui::PlayerTool::Rail;
        // Mirrors InspectTool: retaining the old category/option exposed the
        // old native assist branch before the next frame synchronized them.
        state.tool = ui::PlayerTool::Inspect;
        bool civic_mode = false, ghost_dirty = false;
        double direct_rotation = .8;
        app::activate_direct_construction_tool(state,civic_mode,direct_rotation,ghost_dirty);
        require(state.category == ui::BuildCategory::Civic && state.tool == ui::PlayerTool::Civic &&
            state.active_option == ui::UiControlId::CaptureOnly && civic_mode && direct_rotation == 0,
            "rail-inspect-direct activation leaves stale tool state");
        require(ghost_dirty,"direct activation invalidates ghost");
        ghost_dirty = false;
        // Rotate button and R both supply one quarter turn; right-drag supplies
        // pixels * .010. This is the shared native implementation used by all.
        app::rotate_direct_construction(std::numbers::pi*.5,direct_rotation,ghost_dirty);
        require(ghost_dirty && std::abs(direct_rotation-std::numbers::pi*.5)<1e-12,"Rotate button targets direct ghost");
        placement::PlacementRequest request{0,0,direct_rotation,10,30,132,0,0,0,3,false,false,false};
        const auto ghost = placement::solve(request,transport::RoadNetworkSource{});
        require(ghost.valid && ghost.footprint.rotation == direct_rotation,"rotated direct preview footprint");
        app::rotate_direct_construction(std::numbers::pi*.5,direct_rotation,ghost_dirty);
        require(std::abs(direct_rotation-std::numbers::pi)<1e-12,"R matches button rotation");
        app::rotate_direct_construction(25*.010,direct_rotation,ghost_dirty);
        require(std::abs(direct_rotation-std::remainder(std::numbers::pi+.25,2*std::numbers::pi))<1e-12,
            "right-drag matches direct rotation convention");
        require(state.category != ui::BuildCategory::Rail && state.category != ui::BuildCategory::Utilities &&
            state.category != ui::BuildCategory::Zoning,"stale rail/utility/zoning assists remain active");
    }
    assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins();
    const auto house_asset = std::find_if(catalog.assets().begin(),catalog.assets().end(),[](const auto& a) {
        return a.revision.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL+44ULL);
    });
    require(house_asset != catalog.assets().end(),"house44 exists");
    const auto house = *building::direct_building_spec(*house_asset);
    require(house.completed_townhouse && house.width == 8.2 && house.depth == 8.2 &&
        std::abs(house.base_cost-73.964)<1e-6,"finished property pricing");
    for (double rotation : {0.,std::numbers::pi*.5,std::numbers::pi,.37}) {
        building::ParcelBuildingSystem lots(1); lots.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint property{20,30,house.width,house.depth,rotation};
        int paid=0;
        const auto place=[&] { return building::commit_direct_building(lots,catalog,
            building::direct_building_key(house.revision),property,0,1,1,1,house.base_cost,1000,1,
            [] {return true;},[&](double cost){++paid;return cost==house.base_cost;}); };
        const auto ref=place(); require(ref.id && paid==1 && lots.validate_invariants(),"compact commit");
        require(!place().id && paid==1,"whole property duplicate rejection");
        const auto entity=*lots.find(ref); const auto parcel=*lots.find(entity.parcel);
        const auto binding=*lots.asset_binding(ref.id);
        require(binding.scale==1 && binding.offset_x==-1.15F && binding.offset_z==.4F &&
            entity.variation_seed==45,"finished layout identity");
        graphics::ParcelLifeDressingContext ctx; ctx.building_mesh_present=true;
        ctx.building_occupancy=building::fitted_building_occupancy_footprint(property,4.6,7.4,
            binding.scale,binding.offset_x,binding.offset_z);
        ctx.ground_boundary=graphics::parcel_ground::corners(property);
        ctx.sample_ground_height=[](double,double){return 0.F;}; ctx.townhouse_house_height=0.F;
        require(std::abs(ctx.building_occupancy->width-4.6)<1e-6,"unit scale house");
        const auto plan=graphics::plan_townhouse_lot(parcel,ctx);
        require(plan.approach && plan.shed && plan.shed_access && !plan.boundaries.empty() && !plan.parking,
            "finished normal-game lot without fake vehicle access");
        const auto r=*plan.shed;
        const auto family=graphics::townhouse_household::plan(parcel,ctx,entity.variation_seed,
            std::array<double,4>{r.x0,r.z0,r.x1,r.z1});
        require(std::any_of(family.begin(),family.end(),[](const auto& p){
            return p.kind==graphics::townhouse_household::Kind::Bicycle;}),"cycling household inside rotated property");
        ctx.surface_only=true;
        require(graphics::townhouse_household::plan(parcel,ctx,45,{}).empty(),"distance LOD preserved");
        std::vector<std::uint8_t> encoded; building::ParcelBuildingPersistentState decoded;
        require(persistence::encode_building_state(lots.capture_persistent_state(),encoded) &&
            persistence::decode_building_state(encoded,decoded),"compact serialization");
        building::ParcelBuildingSystem roundtrip(1);
        require(roundtrip.restore_persistent_state(decoded) && roundtrip.validate_invariants() &&
            roundtrip.asset_binding(ref.id)->offset_x==binding.offset_x &&
            roundtrip.find(ref)->variation_seed==45 &&
            roundtrip.find(roundtrip.find(ref)->parcel)->footprint.rotation==rotation,"compact save identity");
        auto forged=decoded; forged.asset_bindings.front().player_placed=false; forged.metrics.state_hash=0;
        require(!roundtrip.restore_persistent_state(forged),"compact exception requires paid binding");
        require(roundtrip.demolish(ref) && roundtrip.validate_invariants(),"compact demolition");
        const auto demolished=roundtrip.capture_persistent_state();
        require(roundtrip.restore_persistent_state(demolished) && roundtrip.restore_persistent_state(decoded),
            "compact demolished save and undo");
    }
    const auto spec = *building::direct_building_spec(catalog.assets().front());
    const auto key = building::direct_building_key(spec.revision);
    building::ParcelBuildingSystem world(1); world.set_growable_asset_catalog(&catalog);
    finance::MunicipalFinanceConfig config; config.initial_cash = 1e8;
    finance::MunicipalFinanceSystem finance(1,config);
    const auto opening = finance.capture_persistent_state();
    const auto empty = world.capture_persistent_state();
    const building::ParcelFootprint footprint{10,20,spec.width,spec.depth,std::numbers::pi*.5};
    const auto price = spec.base_cost * 1.25;
    int charges = 0;
    const auto commit = [&](std::string id, double quote, double cash, bool valid, bool pay,
        building::ParcelFootprint location) {
        return building::commit_direct_building(world,catalog,id,location,0,1,1,1.25,quote,cash,100,
            [&] { return valid; }, [&](double cost) { ++charges; return pay && finance.record_capital_expenditure(cost,"直接建築"); });
    };
    const auto cash = finance.available_construction_cash();
    require(!commit("invalid",price,cash,true,true,footprint).id,"invalid ID");
    require(!commit(key,price-1,cash,true,true,footprint).id,"stale price");
    require(!commit(key,price,price-1,true,true,footprint).id,"funds");
    require(!commit(key,price,cash,false,true,footprint).id,"invalid terrain/road callback");
    auto wrong = footprint; wrong.width += 1;
    require(!commit(key,price,cash,true,true,wrong).id,"forged footprint");
    require(charges == 0 && world.metrics().state_hash == empty.metrics.state_hash && finance.cash_balance() == cash,"failures mutate nothing");
    require(!commit(key,price,cash,true,false,footprint).id,"charge failure");
    require(world.metrics().state_hash == empty.metrics.state_hash,"charge rollback"); charges = 0;
    finance.set_construction_frozen(true);
    require(!commit(key,price,finance.available_construction_cash(),true,true,footprint).id,"construction freeze");
    finance.set_construction_frozen(false);
    auto nonfinite=footprint; nonfinite.rotation=std::numeric_limits<double>::quiet_NaN();
    require(!commit(key,price,cash,true,true,nonfinite).id,"nonfinite orientation");
    const auto built = commit(key,price,cash,true,true,footprint);
    require(built.id && charges == 1 && std::abs(finance.cash_balance()-(cash-price))<1e-6,"exactly one charge");
    require(world.validate_invariants(),"world invariants");
    require(world.asset_binding(built.id)->revision == spec.revision && world.asset_binding(built.id)->player_placed,"chosen binding");
    require(!commit(key,price,finance.cash_balance(),true,true,footprint).id && charges == 1,"repeat/collision must not charge");
    std::vector<std::uint8_t> bytes; building::ParcelBuildingPersistentState loaded;
    require(persistence::encode_building_state(world.capture_persistent_state(),bytes),"encode");
    require(persistence::decode_building_state(bytes,loaded),"decode");
    building::ParcelBuildingSystem restored(1); require(restored.restore_persistent_state(loaded),"restore");
    restored.set_growable_asset_catalog(&catalog);
    require(restored.asset_binding(built.id)->revision == spec.revision && restored.asset_binding(built.id)->player_placed,"save choice");
    const auto* entity = restored.find(built);
    require(entity && restored.find(entity->parcel)->footprint.rotation == footprint.rotation,"save orientation");
    finance::MunicipalFinanceSystem restored_finance(1,config);
    require(restored_finance.restore_persistent_state(finance.capture_persistent_state()) && restored_finance.cash_balance() == finance.cash_balance(),"finance restore");
    require(persistence::decode_building_state(bytes,loaded,nullptr,12),"legacy v12");
    require(!loaded.asset_bindings.front().player_placed,"legacy pin initialization");
    std::array<building::ParcelFormationInput,1> formation{};
    formation[0].use_explicit_candidates = true;
    formation[0].candidates.push_back({footprint,1,spec.use,1,1,1,0,building::DevelopmentDensity::High});
    formation[0].candidates.front().footprint.rotation += .01;
    restored.mark_chunk_dirty(0); restored.rebuild_dirty(formation);
    std::array<building::ParcelDevelopmentInput,1> inputs{};
    inputs[0].demand.fill(1); inputs[0].utility_service.fill(1);
    for (std::uint64_t tick=200;tick<2000;tick+=20) restored.tick(tick,inputs,true);
    entity = restored.find(built);
    require(entity && restored.asset_binding(built.id)->revision == spec.revision &&
        restored.find(entity->parcel)->footprint.rotation == footprint.rotation,"growth/rebuild pin");
    // More than 256 *evaluations*, under enough pressure to redevelop a
    // normal low/medium building. A pinned asset must keep receiving market
    // and condition updates rather than getting stuck as a candidate.
    for (const auto density : {building::DevelopmentDensity::Low, building::DevelopmentDensity::Medium}) {
        std::optional<building::DirectBuildingSpec> chosen;
        for (const auto& asset : catalog.assets()) {
            const auto candidate = building::direct_building_spec(asset);
            if (candidate && candidate->density == density && candidate->use == building::BuildingUse::Residential) {
                chosen = candidate; break;
            }
        }
        require(chosen.has_value(),"long-run fixture catalog");
        building::ParcelBuildingSystem aged(1); aged.set_growable_asset_catalog(&catalog);
        const auto ref = aged.create_direct_building(0,1,{0,0,chosen->width,chosen->depth,.7},1,
            chosen->revision,chosen->base_cost,0);
        require(ref.id != 0,"long-run placement");
        std::array<building::ParcelDevelopmentInput,1> pressure{};
        pressure[0].demand.fill(1); pressure[0].vacancy.fill(0);
        pressure[0].land_value = pressure[0].accessibility = pressure[0].rail_accessibility = 1;
        pressure[0].utility_service.fill(1);
        for (std::uint64_t evaluation=1;evaluation<=600;++evaluation) aged.tick(evaluation*20,pressure,true);
        const auto healthy = *aged.find(ref);
        require(healthy.age_ticks == 600 && healthy.lifecycle == building::BuildingLifecycleState::Active,
            "paid building stuck in redevelopment after 256 evaluations");
        require(healthy.residential_occupancy > 0 && healthy.condition > .99,"healthy market update");
        pressure[0].vacancy.fill(1); pressure[0].utility_service.fill(0);
        for (std::uint64_t evaluation=601;evaluation<=680;++evaluation) aged.tick(evaluation*20,pressure,true);
        const auto declining = *aged.find(ref);
        require(declining.residential_occupancy < healthy.residential_occupancy*.01 &&
            declining.condition < healthy.condition && declining.operating_viability < healthy.operating_viability,
            "paid building occupancy/condition/viability froze under changed market");
        require(declining.lifecycle == building::BuildingLifecycleState::Declining,"paid building must still decline");
        // Repair a pinned candidate saved by the initial implementation and
        // continue ordinary simulation on the very next evaluation.
        auto stuck = aged.capture_persistent_state();
        stuck.buildings.front().lifecycle = building::BuildingLifecycleState::RedevelopmentCandidate;
        stuck.parcels.front().development_state = building::ParcelDevelopmentState::RedevelopmentCandidate;
        stuck.metrics.state_hash = 0;
        require(aged.restore_persistent_state(stuck),"restore old pinned candidate");
        aged.tick(681*20,pressure,true);
        require(aged.find(ref)->condition < declining.condition &&
            aged.find(ref)->lifecycle == building::BuildingLifecycleState::Declining,
            "saved pinned candidate must resume ordinary updates immediately");
        pressure[0].vacancy.fill(0); pressure[0].utility_service.fill(1);
        for (std::uint64_t evaluation=682;evaluation<=900;++evaluation) aged.tick(evaluation*20,pressure,true);
        require(aged.find(ref)->condition > declining.condition &&
            aged.find(ref)->residential_occupancy > declining.residential_occupancy &&
            aged.find(ref)->lifecycle == building::BuildingLifecycleState::Active,"paid building recovery");
        require(aged.asset_binding(ref.id)->revision == chosen->revision &&
            aged.find(aged.find(ref)->parcel)->footprint.rotation == .7 &&
            aged.find(ref)->development_level == density && aged.metrics().redevelopment_count == 0,
            "long-run choice/orientation/density retention");
    }
    require(restored.restore_persistent_state(empty),"undo buildings");
    require(restored_finance.restore_persistent_state(opening),"undo finance");
    require(restored.buildings().empty() && restored_finance.cash_balance() == cash,"undo cannot leave free building");
    const building::ParcelFootprint long_lot{0,0,10,30,0}, neighbor{18,0,10,10,0};
    require(!building::parcel_footprints_overlap(long_lot,neighbor),"unrotated clearance");
    auto rotated=long_lot; rotated.rotation=std::numbers::pi*.5;
    require(building::parcel_footprints_overlap(rotated,neighbor),"rotated collision");
    require(ui::validate_web_message(R"({"type":"directConstruction","id":"chosen:1","price":123.5})").accepted,"UI contract");
    require(!ui::validate_web_message(R"({"type":"directConstruction","id":"chosen:1","price":-1})").accepted,"invalid quote contract");
    std::cout << "Direct construction validation, payment, collision, rotation, save/load, legacy and growth passed\n";
    return 0;
} catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; } }
