#include "engine/building/direct_construction.h"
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
    assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins();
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
