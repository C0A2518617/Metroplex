#include "engine/building/direct_construction.h"
#include "engine/graphics/townhouse_lot.h"
#include "engine/app/direct_construction_tool.h"
#include "engine/placement/placement_solver.h"
#include "engine/persistence/building_save.h"
#include "engine/finance/municipal_finance.h"
#include "engine/ui/web_message_contract.h"
#include <array>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <vector>
#include <iostream>
#include <numbers>
#include <limits>
#include <stdexcept>
#include <set>
using namespace metroplex;
void require(bool value, const char* label) { if (!value) throw std::runtime_error(label); }
// v12 wrote the historical POD prefix in this exact order. It predates the
// player pin and procurement suffix; never derive it by trimming latest bytes.
struct LegacyBindingV12 {
    building::BuildingId building_id = 0;
    assets::AssetRevision revision{};
    float scale = 1.0F;
    float offset_x = 0.0F;
    float offset_z = 0.0F;
    building::ParcelSurfaceOverride surface_override = building::ParcelSurfaceOverride::Auto;
};
using CurrentBinding = building::BuildingAssetBinding;
static_assert(std::is_standard_layout_v<LegacyBindingV12> &&
    std::is_standard_layout_v<CurrentBinding> && std::is_trivially_copyable_v<LegacyBindingV12>);
static_assert(alignof(LegacyBindingV12) == alignof(CurrentBinding));
static_assert(offsetof(LegacyBindingV12, building_id) == offsetof(CurrentBinding, building_id));
static_assert(offsetof(LegacyBindingV12, revision) == offsetof(CurrentBinding, revision));
static_assert(offsetof(LegacyBindingV12, scale) == offsetof(CurrentBinding, scale));
static_assert(offsetof(LegacyBindingV12, offset_x) == offsetof(CurrentBinding, offset_x));
static_assert(offsetof(LegacyBindingV12, offset_z) == offsetof(CurrentBinding, offset_z));
static_assert(offsetof(LegacyBindingV12, surface_override) == offsetof(CurrentBinding, surface_override));
static_assert(sizeof(LegacyBindingV12) ==
    (offsetof(CurrentBinding, player_placed) + alignof(CurrentBinding) - 1) /
        alignof(CurrentBinding) * alignof(CurrentBinding));
struct LegacyV12Writer {
    std::vector<std::uint8_t> bytes;
    template<class T> void pod(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* data = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), data, data + sizeof(T));
    }
    template<class T> void vector(const std::vector<T>& values) {
        static_assert(std::is_trivially_copyable_v<T>);
        pod(static_cast<std::uint64_t>(values.size()));
        if (!values.empty()) {
            const auto* data = reinterpret_cast<const std::uint8_t*>(values.data());
            bytes.insert(bytes.end(), data, data + sizeof(T) * values.size());
        }
    }
    void binding(const CurrentBinding& value) {
        // Historical padding is deterministic and does not contain player_placed.
        std::array<std::uint8_t, sizeof(LegacyBindingV12)> wire{};
        const auto field = [&]<class T>(std::size_t offset, const T& member) {
            std::memcpy(wire.data() + offset, &member, sizeof(member));
        };
        field(offsetof(LegacyBindingV12, building_id), value.building_id);
        field(offsetof(LegacyBindingV12, revision), value.revision);
        field(offsetof(LegacyBindingV12, scale), value.scale);
        field(offsetof(LegacyBindingV12, offset_x), value.offset_x);
        field(offsetof(LegacyBindingV12, offset_z), value.offset_z);
        field(offsetof(LegacyBindingV12, surface_override), value.surface_override);
        bytes.insert(bytes.end(), wire.begin(), wire.end());
    }
};
std::vector<std::uint8_t> historical_v12_fixture(const building::ParcelBuildingPersistentState& state) {
    require(!state.private_development_ledger.initialized &&
        state.private_development_ledger.orders.empty() && state.private_development_ledger.receipts.empty() &&
        !state.private_development_market.enabled && !state.private_development_dispatch_initialized,
        "legacy fixture cannot discard procurement obligations");
    LegacyV12Writer writer;
    writer.pod(state.config);
    writer.vector(state.parcels);
    writer.vector(state.buildings);
    writer.vector(state.dirty_chunks);
    writer.vector(state.parcel_begin_by_chunk);
    writer.vector(state.parcel_count_by_chunk);
    writer.pod(state.metrics);
    writer.pod(state.next_parcel_id);
    writer.pod(state.next_building_id);
    writer.vector(state.chunk_aggregates);
    writer.vector(state.municipality_aggregates);
    writer.pod(state.parcel_cursor);
    writer.pod(state.building_cursor);
    writer.pod(state.last_update_tick);
    writer.pod(state.has_update_tick);
    writer.pod(static_cast<std::uint64_t>(state.asset_bindings.size()));
    for (const auto& binding : state.asset_bindings) writer.binding(binding);
    writer.vector(state.names);
    writer.vector(state.fires);
    writer.vector(state.municipal_land_holdings);
    writer.pod(state.private_construction_budget_enabled);
    writer.pod(state.private_construction_budget_epoch);
    writer.pod(state.private_construction_budget_remaining);
    return writer.bytes;
}
void verify_photo_direct_variation(const assets::GrowableBuildingCatalog& catalog) {
    for(const auto slot:assets::photo_detached_houses::indices) {
        const auto id=assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot);
        const auto asset=std::find_if(catalog.assets().begin(),catalog.assets().end(),
            [&](const auto& candidate){return candidate.revision.id==id;});
        require(asset!=catalog.assets().end(),"photo direct asset exists");
        const auto spec=*building::direct_building_spec(*asset);
        require(spec.revision.revision>=3 && spec.photo_palette_variation && spec.household_seed==slot,
            "only current photo palettes opt into per-placement visual identity");
        const auto* old_document=catalog.resolve({id,2});
        require(old_document!=nullptr,"revision2 photo archive resolves");
        const auto old_spec=*building::direct_building_spec({{id,2},*old_document});
        require(!old_spec.photo_palette_variation && old_spec.completed_photo_detached==static_cast<int>(slot) &&
            building::direct_building_variation_seed(old_spec,1)==slot &&
            building::direct_building_variation_seed(old_spec,99)==slot,"revision2 retains fixed household seed");
        require(old_spec.width==spec.width && old_spec.depth==spec.depth && old_spec.base_cost==spec.base_cost &&
            old_spec.floors==spec.floors,"palette revision keeps dimensions floors and price");
        require(!building::find_direct_building(catalog,building::direct_building_key({id,2})),
            "archived charcoal revision is not an extra direct palette card");
        const auto* original=catalog.resolve({id,1});
        require(original!=nullptr,"revision1 photo archive resolves");
        require(!building::direct_building_spec({{id,1},*original})->photo_palette_variation,
            "original legacy house excluded from palette seed changes");

        building::ParcelBuildingSystem sequence(1);sequence.set_growable_asset_catalog(&catalog);
        std::set<std::uint64_t> seeds;std::set<std::string> appearances;
        double residential_capacity=0;
        for(unsigned i=0;i<24;++i) {
            const auto seed=sequence.direct_building_variation_seed(spec.revision);
            require(seed!=0 && seed==sequence.direct_building_variation_seed(spec.revision),
                "palette seed read is deterministic and side-effect free");
            const auto ref=sequence.create_direct_building(0,1,{30.*i,0,spec.width,spec.depth,0},1,
                spec.revision,spec.base_cost,1);
            require(ref.id && sequence.find(ref)->variation_seed==seed,"default direct placement uses next identity seed");
            seeds.insert(seed);
            const auto* appearance=assets::select_asset_appearance(asset->document,seed);
            require(appearance!=nullptr,"weighted photo appearance selected");appearances.insert(appearance->id);
            const auto& entity=*sequence.find(ref);
            if(i==0)residential_capacity=entity.residential_capacity;
            require(entity.residential_capacity==residential_capacity && entity.construction_cost==spec.base_cost &&
                entity.floor_count==spec.floors,"palette leaves capacity price and floors unchanged");
        }
        require(seeds.size()==24 && appearances.size()>1,"repeated placements produce distinct seeds and multiple palettes");
        require(sequence.validate_invariants(),"palette placements preserve parcel invariants");

        // A genuine natural start advances the ID after the card/ghost freezes
        // its seed; the paid building must still use the already shown palette.
        building::ParcelBuildingSystem pending(1);pending.set_growable_asset_catalog(&catalog);
        const auto frozen=pending.direct_building_variation_seed(spec.revision);
        const auto ghost=assets::resolve_asset_appearance(asset->document,frozen);
        std::array<building::ParcelFormationInput,1> formation{};
        formation[0].use_explicit_candidates=true;
        formation[0].candidates.push_back({{300,200,20,20,0},1,building::BuildingUse::Residential,1,1,1,0,
            building::DevelopmentDensity::Low});
        pending.rebuild_dirty(formation);
        std::array<building::ParcelDevelopmentInput,1> growth{};
        growth[0].demand.fill(1);growth[0].starter_bootstrap=true;
        pending.tick(20,growth,true);
        require(pending.buildings().size()==1 && pending.direct_building_variation_seed(spec.revision)!=frozen,
            "natural growth advances prospective visual identity");
        const auto before=pending.capture_persistent_state();
        const auto next_seed=pending.direct_building_variation_seed(spec.revision);
        const building::ParcelFootprint footprint{0,0,spec.width,spec.depth,.37};
        int charges=0;
        const auto commit=[&](bool paid) {
            return building::commit_direct_building(pending,catalog,building::direct_building_key(spec.revision),
                footprint,0,1,1,1,spec.base_cost,10000,40,[]{return true;},
                [&](double cost){++charges;return paid && cost==spec.base_cost;},frozen);
        };
        require(!commit(false).id && pending.metrics().state_hash==before.metrics.state_hash &&
            pending.direct_building_variation_seed(spec.revision)==next_seed,"failed payment consumes no palette identity");
        const auto placed=commit(true);
        require(placed.id && charges==2 && pending.find(placed)->variation_seed==frozen,
            "commit retains frozen ghost seed after intervening natural growth");
        const auto finished=assets::resolve_asset_appearance(asset->document,pending.find(placed)->variation_seed);
        require(finished.id==ghost.id && assets::deterministic_hash(finished.document)==assets::deterministic_hash(ghost.document),
            "ghost and committed material palette match exactly");
        const auto built_state=pending.capture_persistent_state();
        std::vector<std::uint8_t> encoded;building::ParcelBuildingPersistentState decoded;
        require(persistence::encode_building_state(built_state,encoded) && persistence::decode_building_state(encoded,decoded),
            "photo palette seed uses existing save format");
        building::ParcelBuildingSystem loaded(1);
        require(loaded.restore_persistent_state(decoded) && loaded.find(placed)->variation_seed==frozen,
            "save load preserves selected palette seed");
        require(loaded.restore_persistent_state(before) && !loaded.find(placed) &&
            loaded.restore_persistent_state(built_state) && loaded.find(placed)->variation_seed==frozen,
            "undo and redo preserve frozen palette identity");
        auto archived=built_state;
        for(auto& binding:archived.asset_bindings)if(binding.building_id==placed.id)binding.revision.revision=2;
        for(auto& entity:archived.buildings)if(entity.id==placed.id)entity.variation_seed=slot;
        archived.metrics.state_hash=0;
        require(loaded.restore_persistent_state(archived) && loaded.find(placed)->variation_seed==slot &&
            loaded.asset_binding(placed.id)->revision.revision==2,"existing revision2 seed and binding survive restore");
    }
    // The optional frozen seed cannot alter legacy or unrelated households.
    for(const auto slot:std::array<std::size_t,3>{0,44,81}) {
        const auto spec=*building::direct_building_spec(catalog.assets()[slot]);
        require(!spec.photo_palette_variation,"unrelated asset remains outside palette feature");
        building::ParcelBuildingSystem normal(1),frozen(1);
        normal.set_growable_asset_catalog(&catalog);frozen.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint footprint{0,0,spec.width,spec.depth,0};
        const auto a=normal.create_direct_building(0,1,footprint,1,spec.revision,spec.base_cost,1);
        const auto b=frozen.create_direct_building(0,1,footprint,1,spec.revision,spec.base_cost,1,123456);
        require(a.id && b.id && normal.find(a)->variation_seed==frozen.find(b)->variation_seed,
            "frozen seed override ignored for untouched assets");
    }
}
int main() { try {
    for (const auto previous : {ui::UiControlId::RailStationLocal, ui::UiControlId::RailStationCentral, ui::UiControlId::RailStationIsland,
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
    assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    verify_photo_direct_variation(catalog);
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
    require(!persistence::decode_building_state(bytes,loaded,nullptr,12),"v14 payload cannot masquerade as v12");
    require(loaded.asset_bindings.front().player_placed,"rejected version disguise leaves destination unchanged");
    const auto legacy_bytes = historical_v12_fixture(world.capture_persistent_state());
    require(persistence::decode_building_state(legacy_bytes,loaded,nullptr,12),"legacy v12");
    require(loaded.asset_bindings.front().revision == spec.revision &&
        loaded.asset_bindings.front().building_id == built.id,"legacy binding identity");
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
