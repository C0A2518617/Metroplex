#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/transport/road_network_source.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main() try {
#ifdef _MSC_VER
    _putenv_s("METROPLEX_GENERATED_BUILDINGS", "only");
#else
    setenv("METROPLEX_GENERATED_BUILDINGS", "only", 1);
#endif
    assets::GrowableBuildingCatalog current, old_catalog;
    current.reset_to_builtins();
    old_catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    building::BuildingEntity entity; entity.id = 9; entity.variation_seed = 12345;
    building::ParcelRecord parcel; parcel.footprint = {101.0, 205.0, 30.0, 24.0, 0.0};
    bool checked = false;
    for (const auto& old : old_catalog.assets()) {
        if (!current.resolve(old.revision)) continue;
        const auto& g = old.document.growable;
        switch (g.use) {
        case assets::GrowableBuildingUse::Residential: entity.land_use = building::BuildingUse::Residential; break;
        case assets::GrowableBuildingUse::Commercial: entity.land_use = building::BuildingUse::Commercial; break;
        case assets::GrowableBuildingUse::Industrial: entity.land_use = building::BuildingUse::Industrial; break;
        case assets::GrowableBuildingUse::Office: entity.land_use = building::BuildingUse::Office; break;
        default: continue;
        }
        if (g.level < 1U || g.level > 3U) continue;
        entity.development_level = static_cast<building::DevelopmentDensity>(g.level - 1U);
        building::BuildingAssetBinding binding{entity.id, old.revision, 1.F};
        const auto result = graphics::resolve_presentation_revision(current, entity, parcel, binding, true);
        if (result.revision == binding.revision) continue;
        const auto* doc = current.resolve(result.revision);
        require(doc && doc->provenance.starts_with("Metroplex procedural building: "), "replacement must be generated");
        require(doc->growable.use == old.document.growable.use &&
            doc->growable.density == old.document.growable.density &&
            doc->growable.level == old.document.growable.level, "replacement cell differs");
        require(doc->growable.footprint_width * result.scale <= parcel.footprint.width &&
            doc->growable.footprint_depth * result.scale <= parcel.footprint.depth, "replacement does not fit");
        const auto repeat = graphics::resolve_presentation_revision(current, entity, parcel, binding, true);
        require(repeat.revision == result.revision && repeat.scale == result.scale, "selection is not deterministic");
        const auto off = graphics::resolve_presentation_revision(current, entity, parcel, binding, false);
        require(off.revision == binding.revision && off.scale == binding.scale, "off changed the binding");
        require(binding.revision == old.revision && binding.scale == 1.F, "saved binding changed");
        // Exercise the same parcel tile builder used by the asynchronous worker.
        building::ParcelBuildingSystem initial(1);
        building::ParcelFormationInput formation; formation.use_explicit_candidates = true;
        formation.candidates.push_back({parcel.footprint, 1U, entity.land_use});
        require(initial.rebuild_dirty(std::span{&formation, 1U}) == 1U && initial.parcels().size()==1U, "parcel fixture failed");
        entity.lifecycle = building::BuildingLifecycleState::Active;
        entity.asset_id = 1U; entity.floor_count = 2U; entity.floor_area = 200.;
        const auto& initial_parcel = initial.parcels().front();
        const auto ref = initial.create_building({initial_parcel.id, initial_parcel.generation}, entity);
        require(ref.id != 0U, "building fixture failed");
        auto state = initial.capture_persistent_state();
        state.asset_bindings = {{ref.id, binding.revision, binding.scale}};
        state.metrics.state_hash = 0U;
        building::ParcelBuildingSystem restored(0); std::string error;
        require(restored.restore_persistent_state(state, &error), "save fixture failed");
        restored.set_growable_asset_catalog(&current);
        const auto frozen_catalog = current;
        const auto snapshot = restored.shared_snapshot();
        const auto frozen_revision = graphics::growable_building_body_revision(*snapshot, nullptr, 0U, nullptr, &frozen_catalog);
        auto changed_catalog = current;
        current = old_catalog;
        require(graphics::growable_building_body_revision(*snapshot, nullptr, 0U, nullptr, &frozen_catalog) == frozen_revision,
            "worker revision used the mutable owner catalog");
        require(graphics::growable_building_body_revision(*snapshot, nullptr, 0U, nullptr, &current) != frozen_revision,
            "catalog snapshot change did not affect revision");
        current = changed_catalog;
        terrain::TerrainConfig config; config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(config); terrain.update_residency(101., 205., 2U);
        graphics::parcel_ground::Plan plan; plan.prepare(restored.parcels());
        const std::array<building::BuildingId, 1> ids{ref.id};
        const graphics::BuildingDetailTile tile{0, 1};
        const auto generated_tile = graphics::build_parcel_dressing_tile(restored, current, terrain, plan, ids, {}, {}, tile);
        const auto legacy_tile = graphics::build_parcel_dressing_tile(restored, old_catalog, terrain, plan, ids, {}, {}, tile);
        require(generated_tile.mesh.vertices.empty() && generated_tile.metrics.props == 0U,
            "remapped generated site received parcel dressing");
        require(!legacy_tile.mesh.vertices.empty(), "legacy site lost parcel dressing");
        auto generated_state = state;
        generated_state.asset_bindings = {{ref.id,result.revision,result.scale}};
        building::ParcelBuildingSystem directly_generated(0);
        require(directly_generated.restore_persistent_state(generated_state,&error), "generated save fixture failed");
        graphics::parcel_ground::Plan generated_plan; generated_plan.prepare(directly_generated.parcels());
        const auto direct_tile=graphics::build_parcel_dressing_tile(directly_generated,current,terrain,generated_plan,ids,{}, {},tile);
        require(direct_tile.mesh.vertices.empty() && direct_tile.metrics.props == 0U,
            "direct generated site received parcel dressing");
        require(restored.asset_binding(ref.id)->revision == binding.revision, "tile builder changed saved binding");
        parcel.footprint.width = .01; parcel.footprint.depth = .01;
        require(graphics::resolve_presentation_revision(current, entity, parcel, binding, true).revision == binding.revision,
            "no fitting replacement must retain the original");
        checked = true; break;
    }
    require(checked, "no compatible generated and legacy fixture");
    bool shop_checked = false;
    for (const auto& old : old_catalog.assets()) {
        if (old.document.growable.use != assets::GrowableBuildingUse::Commercial ||
            !current.resolve(old.revision) || !graphics::storefront_route(current, old.revision, old.document)) continue;
        building::BuildingEntity shop; shop.id=1U; shop.variation_seed=91U;
        shop.land_use=building::BuildingUse::Commercial;
        if (old.document.growable.level < 1U || old.document.growable.level > 3U) continue;
        shop.development_level=static_cast<building::DevelopmentDensity>(old.document.growable.level-1U);
        building::ParcelRecord lot; lot.footprint={0.,0.,30.,24.,0.};
        building::BuildingAssetBinding binding{shop.id,old.revision,1.F};
        if (graphics::resolve_presentation_revision(current,shop,lot,binding,true).revision == binding.revision) continue;
        building::ParcelBuildingSystem initial(1);
        building::ParcelFormationInput formation; formation.use_explicit_candidates=true;
        formation.candidates.push_back({lot.footprint,1U,shop.land_use});
        require(initial.rebuild_dirty(std::span{&formation,1U})==1U && initial.parcels().size()==1U,"shop parcel fixture failed");
        shop.lifecycle=building::BuildingLifecycleState::Active; shop.asset_id=1U; shop.floor_area=200.;
        const auto& p=initial.parcels().front();
        const auto ref=initial.create_building({p.id,p.generation},shop);
        require(ref.id!=0U,"shop fixture failed");
        auto state=initial.capture_persistent_state(); state.asset_bindings={{ref.id,old.revision,1.F}}; state.metrics.state_hash=0U;
        building::ParcelBuildingSystem restored(0); std::string error;
        require(restored.restore_persistent_state(state,&error),"shop save fixture failed");
        terrain::TerrainConfig cfg; cfg.fixture=terrain::TerrainFixture::Flat; cfg.water_level=-100.;
        terrain::TerrainHeightfield terrain(cfg);
        transport::RoadNetworkSource roads; graphics::StorefrontPedestrians pedestrians;
        pedestrians.synchronize(restored,old_catalog,roads,terrain,0.,0.,true,0U);
        require(pedestrians.statistics().candidates==1U,"legacy store was not considered");
        pedestrians.synchronize(restored,current,roads,terrain,0.,0.,true,0U);
        require(pedestrians.statistics().candidates==0U && pedestrians.visits().empty(),
            "legacy store route survived generated replacement");
        pedestrians.synchronize(restored,old_catalog,roads,terrain,0.,0.,true,0U);
        require(pedestrians.statistics().candidates==1U,"legacy store route did not return");
        shop_checked=true; break;
    }
    require(shop_checked,"no compatible storefront fixture");
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
