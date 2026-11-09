#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/transport/road_network_source.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
static void require_generated_site_base(const graphics::ParcelDressingTileResult& tile,
    const building::BuildingEntity& entity) {
    using graphics::ParcelLifePropFamily;
    const bool residential = entity.land_use == building::BuildingUse::Residential;
    const bool industrial = entity.land_use == building::BuildingUse::Industrial;
    // Seed 12345 selects no base for commercial and office sites (salt 601).
    const bool has_base = residential || industrial;
    const auto family = residential ? ParcelLifePropFamily::ResidentialGravel : ParcelLifePropFamily::IndustrialYard;
    require(tile.metrics.props == (has_base ? 1U : 0U), "generated site has unexpected dressing count");
    require(tile.mesh.vertices.empty() == !has_base && tile.mesh.indices.empty() == !has_base,
        "generated site base is missing or unexpectedly present");
    require(tile.metrics.vertices == tile.mesh.vertices.size() && tile.metrics.indices == tile.mesh.indices.size(),
        "generated site mesh and metrics disagree");
    for (std::size_t i = 0; i < graphics::ParcelLifePropFamilyCount; ++i) {
        const bool base_family = has_base && i == static_cast<std::size_t>(family);
        require(tile.metrics.family_counts[i] == (base_family ? 1U : 0U) &&
            tile.metrics.family_vertices[i] == (base_family ? tile.mesh.vertices.size() : 0U) &&
            tile.metrics.family_indices[i] == (base_family ? tile.mesh.indices.size() : 0U),
            "generated site received non-base parcel dressing");
    }
    for (const auto& vertex : tile.mesh.vertices) {
        const auto material = vertex.asset_material;
        const auto texture = material & graphics::parcel_life_ground_texture_mask;
        const bool valid_texture = industrial ?
            texture == graphics::parcel_life_ground_asphalt_texture ||
            texture == graphics::parcel_life_ground_gravel_01_texture ||
            texture == graphics::parcel_life_ground_gravel_02_texture ||
            texture == graphics::parcel_life_ground_gravel_mixed_weeds_texture :
            entity.development_level == building::DevelopmentDensity::Low ?
                texture == graphics::parcel_life_ground_lawn_bright_texture ||
                texture == graphics::parcel_life_ground_lawn_patchy_texture ||
                texture == graphics::parcel_life_ground_yard_gravel_soil_texture ||
                texture == graphics::parcel_life_ground_soil_packed_dry_texture :
                texture == graphics::parcel_life_ground_yard_gravel_soil_texture ||
                texture == graphics::parcel_life_ground_lawn_patchy_texture ||
                texture == graphics::parcel_life_ground_gravel_mixed_weeds_texture ||
                texture == graphics::parcel_life_ground_concrete_weathered_texture;
        const bool valid_authored_texture = texture < 60U || texture > 65U ||
            vertex.authored_texture_id == 1310U + texture - 60U;
        require((material & graphics::parcel_life_ground_material_marker) != 0U &&
            (material & graphics::parcel_life_ground_patch_uv_marker) != 0U && valid_texture && valid_authored_texture,
            "generated site contains geometry other than its ground base");
    }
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
    const auto asset_root=std::filesystem::current_path()/"bin"/"assets";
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
        require_generated_site_base(generated_tile, entity);
        require(!legacy_tile.mesh.vertices.empty(), "legacy site lost parcel dressing");
        auto generated_state = state;
        generated_state.asset_bindings = {{ref.id,result.revision,result.scale}};
        building::ParcelBuildingSystem directly_generated(0);
        require(directly_generated.restore_persistent_state(generated_state,&error), "generated save fixture failed");
        graphics::parcel_ground::Plan generated_plan; generated_plan.prepare(directly_generated.parcels());
        const auto direct_tile=graphics::build_parcel_dressing_tile(directly_generated,current,terrain,generated_plan,ids,{}, {},tile);
        require_generated_site_base(direct_tile, entity);
        auto unbound_state=state; unbound_state.asset_bindings.clear();
        building::ParcelBuildingSystem unbound(0);
        require(unbound.restore_persistent_state(unbound_state,&error),"restore unbound save fixture failed");
        const auto* unbound_entity=unbound.find(building::BuildingReference{ref.id,ref.generation});
        require(unbound_entity!=nullptr,"unbound entity missing");
        const auto* unbound_parcel=unbound.find(unbound_entity->parcel);
        require(unbound_parcel!=nullptr,"unbound parcel missing");
        const auto selected=graphics::resolve_presentation_binding(current,*unbound_entity,*unbound_parcel,nullptr,true);
        require(selected && graphics::is_procedural_building(*current.resolve(selected->revision)),"unbound building was not resolved");
        graphics::RoadRenderMesh unbound_mesh; graphics::GrowableBuildingMeshMetrics unbound_metrics;
        if (!graphics::build_growable_building_mesh(unbound,current,asset_root,nullptr,0U,unbound_mesh,&unbound_metrics,&error))
            throw std::runtime_error("unbound mesh failed: "+error);
        require(unbound_metrics.rendered_building_ids.size()==1U && !unbound_mesh.vertices.empty(),"unbound building not emitted");
        std::vector<graphics::GrowableBuildingPhysicalBounds> unbound_bounds;
        require(graphics::capture_growable_building_physical_bounds(unbound,current,asset_root,nullptr,0U,unbound_bounds,nullptr,&error) && unbound_bounds.size()==1U,"unbound bounds missing");
        std::vector<graphics::BuildingDataOverlayChunk> colors(unbound.chunk_count());
        graphics::RoadRenderMesh overlay;
        require(graphics::build_growable_building_data_overlay_mesh(unbound,current,asset_root,nullptr,0U,colors,std::nullopt,overlay,&error) && !overlay.vertices.empty(),"unbound data overlay missing");
        graphics::ParcelBuildingProjectionMetrics projection;
        const auto pages=graphics::project_parcel_buildings(unbound,graphics::BuildingAssetCatalog::make_procedural_generalized(),0U,&projection,nullptr,&unbound_metrics.rendered_building_ids);
        (void)pages;
        require(projection.visual_buildings==0U && projection.authored_buildings==1U,"unbound authored body duplicated by fallback");
        graphics::parcel_ground::Plan unbound_plan; unbound_plan.prepare(unbound.parcels());
        const auto unbound_tile=graphics::build_parcel_dressing_tile(unbound,current,terrain,unbound_plan,ids,{}, {},tile);
        require_generated_site_base(unbound_tile, *unbound_entity);
        require(unbound.asset_binding(ref.id)==nullptr,"presentation persisted a binding");
        const assets::PublishedBuildingAsset* smallest=nullptr;
        for(const auto& item:current.assets()) {
            const auto& candidate=item.document.growable;
            if(!graphics::is_procedural_building(item.document) || candidate.use!=doc->growable.use ||
                candidate.density!=doc->growable.density || candidate.level!=doc->growable.level) continue;
            if(!smallest || candidate.footprint_width*candidate.footprint_depth <
                smallest->document.growable.footprint_width*smallest->document.growable.footprint_depth) smallest=&item;
        }
        require(smallest!=nullptr,"no candidate for scale rescue");
        auto snug=parcel;
        snug.footprint.width=smallest->document.growable.footprint_width*.78;
        snug.footprint.depth=smallest->document.growable.footprint_depth*.78;
        const auto rescued=graphics::resolve_presentation_binding(current,entity,snug,nullptr,true);
        require(rescued && rescued->scale>=.70F && rescued->scale<.85F,"slightly undersized lot was not rescued");
        const auto* rescued_doc=current.resolve(rescued->revision);
        require(rescued_doc && rescued_doc->growable.footprint_width*rescued->scale<=snug.footprint.width+.001 &&
            rescued_doc->growable.footprint_depth*rescued->scale<=snug.footprint.depth+.001,"rescued building exceeds lot");
        // Width just below a representable float exercises the frontage fit:
        // float-to-double rounding must not reject the same fitted footprint.
        snug.footprint.width=std::nextafter(static_cast<double>(smallest->document.growable.footprint_width*.78F),0.0);
        snug.footprint.depth=std::nextafter(static_cast<double>(smallest->document.growable.footprint_depth*.78F),0.0);
        const auto rounded=graphics::resolve_presentation_binding(current,entity,snug,nullptr,true);
        require(rounded && rounded->scale>=.70F,"frontage rounding rejected a fitting generated building");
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
