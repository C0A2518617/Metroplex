#include "engine/graphics/growable_building_mesh.h"
#include "engine/app/building_stats.h"
#include <sstream>
#include "engine/assets/metropolitan_buildings.h"
#include "engine/terrain/terrain_edit.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace metroplex;
void require(bool okay, const char* message) { if (!okay) throw std::runtime_error(message); }
void compare_body(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield* field, std::uint64_t tick, bool complete_bounds = false) {
    std::vector<graphics::GrowableBuildingPhysicalBounds> bounds;
    graphics::GrowablePhysicalBoundsMetrics metrics;
    std::string error;
    bool bounds_test_cancelled = true;
    if (!graphics::capture_growable_building_physical_bounds(system, catalog, root,
            field, tick, bounds, &metrics, &error, {}, &bounds_test_cancelled))
        throw std::runtime_error("physical bounds capture failed: " + error);
    require(!bounds_test_cancelled, "successful bounds capture reported cancellation");
    require(bounds.size() == 1U, "authored body bounds missing");
    const auto first = bounds.front();
    require(graphics::capture_growable_building_physical_bounds(system, catalog, root,
        field, tick, bounds, &metrics, &error), "warm physical bounds failed");
    require(metrics.cache_hits == 1U && metrics.template_builds == 0U && metrics.template_scans == 0U,
        "warm bounds rebuilt or rescanned an asset mesh");
    std::vector<graphics::BuildingDataOverlayChunk> colors(1);
    graphics::RoadRenderMesh body;
    if (!graphics::build_growable_building_data_overlay_mesh(system, catalog, root,
            field, tick, colors, std::nullopt, body, &error))
        throw std::runtime_error("reference body render failed: " + error);
    require(!body.vertices.empty(), "reference body was empty");
    double minimum_x = std::numeric_limits<double>::infinity(), minimum_z = minimum_x, minimum_y = minimum_x;
    double maximum_x = -minimum_x, maximum_z = -minimum_x, maximum_y = -minimum_x;
    const double c = std::cos(first.rotation), s = std::sin(first.rotation);
    for (const auto& vertex : body.vertices) {
        const double dx = vertex.position[0] - first.center_x, dz = vertex.position[2] - first.center_z;
        const double x = dx * c + dz * s, z = -dx * s + dz * c;
        minimum_x = std::min(minimum_x, x); maximum_x = std::max(maximum_x, x);
        minimum_z = std::min(minimum_z, z); maximum_z = std::max(maximum_z, z);
        minimum_y = std::min(minimum_y, double(vertex.position[1]));
        maximum_y = std::max(maximum_y, double(vertex.position[1]));
    }
    if (complete_bounds) {
        // The overlay intentionally omits near details; complete bounds must
        // contain it, while the full rendered mesh is checked below.
        require(minimum_x >= -first.width * .5 - .002 && maximum_x <= first.width * .5 + .002 &&
            minimum_z >= -first.depth * .5 - .002 && maximum_z <= first.depth * .5 + .002,
            "generated overlay extends outside physical bounds");
        require(minimum_y >= first.base_elevation - .0001 &&
            maximum_y <= first.base_elevation + first.height + .0001,
            "generated overlay extends outside physical height");
    } else {
        require(std::abs(minimum_x + first.width * .5) < .002 &&
            std::abs(maximum_x - first.width * .5) < .002 &&
            std::abs(minimum_z + first.depth * .5) < .002 &&
            std::abs(maximum_z - first.depth * .5) < .002,
            "oriented physical bounds differ from actual renderer vertices");
        require(std::abs(minimum_y - first.base_elevation) < .0001 &&
            std::abs(maximum_y - first.base_elevation - first.height) < .0001,
            "physical height/grounding differs from actual renderer vertices");
    }
}
}

int main() {
    using namespace metroplex;
    try {
        {
            building::ParcelBuildingSystem cancel_bounds_system(1);
            assets::GrowableBuildingCatalog cancel_bounds_catalog;
            std::vector<graphics::GrowableBuildingPhysicalBounds> cancel_bounds_output(1);
            cancel_bounds_output.front().building_id = 123U;
            cancel_bounds_output.front().height = 42.0;
            graphics::GrowablePhysicalBoundsMetrics cancel_bounds_metrics{7U, 8U, 9U};
            std::string cancel_bounds_error = "sentinel";
            bool cancel_bounds_status = false;
            std::stop_source cancel_bounds_stop;
            (void)cancel_bounds_stop.request_stop();
            require(!graphics::capture_growable_building_physical_bounds(cancel_bounds_system, cancel_bounds_catalog, {},
                nullptr, 0U, cancel_bounds_output, &cancel_bounds_metrics, &cancel_bounds_error, cancel_bounds_stop.get_token(), &cancel_bounds_status), "preissued stop was ignored");
            require(cancel_bounds_status, "preissued stop did not report cancellation");
            require(cancel_bounds_output.size() == 1U && cancel_bounds_output.front().building_id == 123U && cancel_bounds_output.front().height == 42.0 &&
                cancel_bounds_metrics.template_builds == 7U && cancel_bounds_metrics.template_scans == 8U && cancel_bounds_metrics.cache_hits == 9U &&
                cancel_bounds_error == "sentinel", "cancelled capture modified caller state");
            require(graphics::capture_growable_building_physical_bounds(cancel_bounds_system, cancel_bounds_catalog, {},
                nullptr, 0U, cancel_bounds_output, &cancel_bounds_metrics, &cancel_bounds_error, {}, &cancel_bounds_status), "default capture failed");
            require(!cancel_bounds_status, "completed capture did not reset cancellation status");
            require(cancel_bounds_output.empty() && cancel_bounds_metrics.template_builds == 0U && cancel_bounds_metrics.template_scans == 0U &&
                cancel_bounds_metrics.cache_hits == 0U && cancel_bounds_error == "sentinel", "default capture returned unexpected state");
        }
        std::ostringstream stats;
        app::write_building_stats_line(stats, 42, "residential", "low", 2, 4, 10, 7);
        require(stats.str().find("\"width_m\":10,\"depth_m\":4,\"w\":10,\"d\":4,\"area_m2\":40") != std::string::npos,
            "building stats dimensions or JSON fields incorrect");
        require(stats.str().find("\"height_incl_attachments_m\":7") != std::string::npos && stats.str().back() == '\n',
            "building stats height or JSONL terminator incorrect");
        const auto root = std::filesystem::temp_directory_path() /
            ("metroplex-physical-bounds-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        struct Cleanup { std::filesystem::path path; ~Cleanup() {
            std::error_code ignored; std::filesystem::remove_all(path, ignored);
        } } cleanup{root};
        // The CPU preview builder resolves declared textures against this
        // isolated manifest. It does not decode images or initialize a GPU.
        // Construction proxies additionally reference concrete001 and totan.
        std::filesystem::create_directories(root / "textures/buildings");
        std::ofstream(root / "textures/buildings/fixture.png") << "CPU mesh fixture";
        std::ofstream(root / "textures/buildings/textures.manifest")
            << "texture|1|sign_office|fixture.png|BaseColor|test|generated|project\n"
            << "texture|2|concrete001|fixture.png|BaseColor|test|generated|project\n"
            << "texture|3|totan|fixture.png|BaseColor|test|generated|project\n";
        assets::AssetDocument document;
        document.id = assets::make_test_asset_uuid(0x424F554E4453ULL);
        document.name = "Offset body and rigid rooftop sign";
        document.growable = {true, assets::GrowableBuildingUse::Commercial,
            assets::GrowableBuildingDensity::High, std::uint8_t{3}, 20.0F, 16.0F, 20.0F, .5F, 2.0F};
        document.transform.ground_offset = .7F;
        document.transform.orientation_degrees = 17.0F;
        document.materials = {{"Body", ""}, {"Sign", "sign_office"}};
        assets::AssetObject mass;
        mass.position = {3.0F, 6.0F, -2.0F}; mass.dimensions = {8.0F, 12.0F, 6.0F};
        document.objects.push_back(mass);
        mass.id = 2U; mass.name = "Roof sign"; mass.position = {5.0F, 15.0F, -2.0F};
        mass.dimensions = {3.0F, 4.0F, .5F}; mass.face_materials.fill(std::uint16_t{1});
        document.objects.push_back(mass);
        auto plain_panel=document.materials[1];
        plain_panel.texture.clear();
        document.appearances={
            {"lit-sign","Lit sign",1.0F,{{1U,document.materials[1]}}},
            {"plain-panel","Plain panel",1.0F,{{1U,plain_panel}}}};
        assets::PublishedAssetCatalog published;
        assets::AssetRevision revision;
        std::string error;
        require(published.publish(document, root, revision, &error), "publish bounds fixture failed");
        assets::GrowableBuildingCatalog catalog; catalog.append(published);
        building::ParcelBuildingSystem base(1);
        building::ParcelFormationInput formation;
        formation.use_explicit_candidates = true;
        formation.candidates.push_back({{100.0, 200.0, 32.0, 24.0, 0.0}, 1U,
            building::BuildingUse::Commercial});
        require(base.rebuild_dirty(std::span{&formation, 1U}) == 1U && base.parcels().size() == 1U,
            "bounds parcel fixture failed");
        building::BuildingEntity prototype;
        prototype.asset_id = 1U; prototype.land_use = building::BuildingUse::Commercial;
        prototype.floor_area = 240.0; prototype.floor_count = 3U;
        prototype.lifecycle = building::BuildingLifecycleState::Active;
        const auto& parcel = base.parcels().front();
        const auto id = base.create_building({parcel.id, parcel.generation}, prototype);
        require(id.id != 0U, "bounds building fixture failed");
        auto saved = base.capture_persistent_state();
        saved.asset_bindings = {{id.id, revision, 2.0F}};
        saved.metrics.state_hash = 0U; // Deliberately authored synthetic save fixture.
        terrain::TerrainConfig terrain_config; terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield field(terrain_config);
        field.update_residency(100.0, 200.0, 2U);
        for (const bool construction : {false, true}) for (const double rotation : {0.0, .37, 1.2})
            for (const std::uint16_t floors : {std::uint16_t{3}, std::uint16_t{56}, std::uint16_t{72}}) {
                saved.parcels.front().footprint.rotation = rotation;
                auto& entity = saved.buildings.front();
                entity.floor_count = floors; entity.variation_seed = 9U + floors;
                entity.lifecycle = construction ? building::BuildingLifecycleState::UnderConstruction : building::BuildingLifecycleState::Active;
                entity.construction_started_tick = 0U; entity.construction_duration = 1600U;
                building::ParcelBuildingSystem system(0);
                require(system.restore_persistent_state(saved, &error), "bounds synthetic restore failed");
                compare_body(system, catalog, root, &field, construction ? 800U : 0U);
                if (construction) compare_body(system, catalog, root, &field, 1200U);
            }
        std::array<bool,2U> tested_appearances{};
        saved.buildings.front().lifecycle=building::BuildingLifecycleState::Active;
        for(std::uint64_t seed=1U;seed<128U &&
            !std::all_of(tested_appearances.begin(),tested_appearances.end(),
                [](bool tested){return tested;});++seed) {
            const auto* selected=assets::select_asset_appearance(document,seed);
            require(selected!=nullptr,"bounds fixture appearance selection failed");
            const auto index=selected->id=="lit-sign" ? 0U : 1U;
            if(tested_appearances[index]) continue;
            saved.buildings.front().variation_seed=seed;
            building::ParcelBuildingSystem variant_system(0);
            require(variant_system.restore_persistent_state(saved,&error),
                "variant bounds synthetic restore failed");
            compare_body(variant_system,catalog,root,&field,0U);
            tested_appearances[index]=true;
        }
        require(tested_appearances[0] && tested_appearances[1],
            "bounds fixture did not exercise both sign material appearances");
        building::ParcelBuildingSystem system(0);
        saved.buildings.front().lifecycle = building::BuildingLifecycleState::Active;
        require(system.restore_persistent_state(saved, &error), "edited terrain fixture failed");
        const auto edit = terrain::apply_terrain_brush(field,
            {terrain::TerrainEditOperation::Flatten, 100.0, 200.0, 40.0, 1.0, 8.0, terrain::TerrainBrushFalloff::Constant});
        require(edit.success, "bounds terrain edit failed");
        compare_body(system, catalog, root, &field, 0U);
        std::vector<graphics::GrowableBuildingPhysicalBounds> bounds;
        require(graphics::capture_growable_building_physical_bounds(system, catalog, root,
            &field, 0U, bounds), "edited bounds capture failed");
        require(bounds.front().base_elevation > 8.0 && bounds.front().width < 32.0 && bounds.front().depth < 24.0,
            "overview retained parcel size or ignored edited grounding");
        // Real metre-authored tenant and crown families must retain their
        // storey proportions even when a saved landmark has 72 floors and a
        // stale oversized binding. Exercise all four render/bounds paths.
        std::array<double,4> metropolitan_heights{};
        assets::GrowableBuildingCatalog builtin_catalog;
        builtin_catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
        const auto* saved_market=builtin_catalog.resolve({
            assets::make_test_asset_uuid(0x47524F5741424C45ULL+33U),1U});
        require(saved_market!=nullptr,"saved civic market revision1 retained");
        for (std::size_t family=0;family<4;++family) {
            auto metropolitan=family<2 ? assets::make_metropolitan_building(family==0?74U:78U) :
                family==2?builtin_catalog.assets()[28U].document:*saved_market;
            for (auto& material:metropolitan.materials) material.texture.clear();
            metropolitan.appearances.clear();
            assets::PublishedAssetCatalog metro_published;
            assets::AssetRevision metro_revision;
            require(metro_published.publish(metropolitan,root,metro_revision,&error),"publish metropolitan bounds fixture");
            assets::GrowableBuildingCatalog metro_catalog;metro_catalog.append(metro_published);
            auto metro_state=saved;
            // Widened stable IDs loaded from an old 13.5x10 / 15x11 parcel
            // must still fit while retaining metre-authored storey ratios.
            if(family>=2) {
                metro_state.parcels.front().footprint.width=family==2?13.5:15.0;
                metro_state.parcels.front().footprint.depth=family==2?10.0:11.0;
            }
            metro_state.parcels.front().footprint.rotation=.37;
            metro_state.buildings.front().floor_count=72U;
            metro_state.buildings.front().variation_seed=0x123456789abcdef0ULL;
            metro_state.buildings.front().lifecycle=building::BuildingLifecycleState::Active;
            metro_state.asset_bindings={{id.id,metro_revision,2.F}};
            metro_state.metrics.state_hash=0U;
            building::ParcelBuildingSystem metro_system(0);
            require(metro_system.restore_persistent_state(metro_state,&error),"restore metropolitan bounds fixture");
            compare_body(metro_system,metro_catalog,root,nullptr,0U);
            require(graphics::capture_growable_building_physical_bounds(metro_system,metro_catalog,
                root,nullptr,0U,bounds),"capture metropolitan physical bounds");
            metropolitan_heights[family]=bounds.front().height;
            constexpr std::array<double,4> height_limits{55.3,114.1,33.0,23.0};
            require(bounds.front().height<=height_limits[family],
                "metropolitan authored storeys stretched into legacy landmark height");
            require(bounds.front().width<=metro_state.parcels.front().footprint.width+.01 &&
                bounds.front().depth<=metro_state.parcels.front().footprint.depth+.01,
                "widened saved facility extends beyond original parcel");
            graphics::RoadRenderMesh full,compact,detail;
            const auto build=[&](auto layer,auto& mesh) {
                require(graphics::build_growable_building_mesh(metro_system,metro_catalog,root,
                    nullptr,0U,mesh,nullptr,&error,{true,100,200,10000},layer),"metropolitan layer build failed");
            };
            build(graphics::GrowableMeshLayer::Combined,full);
            build(graphics::GrowableMeshLayer::CompactBase,compact);
            build(graphics::GrowableMeshLayer::NearDetails,detail);
            require(!full.vertices.empty() && !detail.vertices.empty() &&
                full.vertices.size()==compact.vertices.size()+detail.vertices.size(),
                "proportional metropolitan body/detail partition changed");
            const auto expected_top=bounds.front().base_elevation+bounds.front().height;
            for (const auto* mesh:{&full,&compact,&detail}) {
                double top=-std::numeric_limits<double>::infinity();
                for (const auto& vertex:mesh->vertices) top=std::max(top,double(vertex.position[1]));
                require(top<=expected_top+.001,"metropolitan detail exceeded corrected picking height");
                if (mesh!=&detail) require(std::abs(top-expected_top)<.001,
                    "metropolitan rendered body disagrees with overlay/picking height");
            }
        }
        // Exercise generated bodies across density tiers without pinning a
        // particular design or its dimensions.
        assets::GrowableBuildingCatalog generated_catalog;
        generated_catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current,
            assets::GeneratedBuildingMode::Only);
        for (const auto density : {assets::GrowableBuildingDensity::Low,
                assets::GrowableBuildingDensity::Medium, assets::GrowableBuildingDensity::High}) {
            const auto found=std::find_if(generated_catalog.assets().begin(), generated_catalog.assets().end(),
                [density](const auto& asset) {
                    return asset.document.provenance.starts_with("Metroplex procedural building: ") &&
                        asset.document.growable.density==density;
                });
            require(found!=generated_catalog.assets().end(), "generated density has no fixture");
            auto generated=found->document;
            for (auto& material:generated.materials) {
                material.texture.clear();
                material.alpha_mode=assets::AssetAlphaMode::Opaque;
            }
            generated.appearances.clear();
            assets::PublishedAssetCatalog published_generated;
            assets::AssetRevision generated_revision;
            require(published_generated.publish(generated,root,generated_revision,&error), "publish generated bounds fixture");
            assets::GrowableBuildingCatalog fixture_catalog; fixture_catalog.append(published_generated);
            auto state=saved;
            state.parcels.front().footprint.width=generated.growable.footprint_width;
            state.parcels.front().footprint.depth=generated.growable.footprint_depth;
            state.buildings.front().lifecycle=building::BuildingLifecycleState::Active;
            state.buildings.front().floor_count=12U;
            state.asset_bindings={{id.id,generated_revision,1.F}};
            state.metrics.state_hash=0U;
            building::ParcelBuildingSystem generated_system(0);
            require(generated_system.restore_persistent_state(state,&error), "restore generated bounds fixture");
            compare_body(generated_system,fixture_catalog,root,nullptr,0U,true);
            require(graphics::capture_growable_building_physical_bounds(generated_system,fixture_catalog,
                root,nullptr,0U,bounds), "capture generated physical bounds");
            require(bounds.front().width<=state.parcels.front().footprint.width+.01 &&
                bounds.front().depth<=state.parcels.front().footprint.depth+.01,
                "generated body exceeds parcel");
            graphics::RoadRenderMesh mesh;
            require(graphics::build_growable_building_mesh(generated_system,fixture_catalog,root,
                nullptr,0U,mesh,nullptr,&error,{true,100,200,10000},graphics::GrowableMeshLayer::Combined),
                "generated mesh build failed");
            double rendered_top=-std::numeric_limits<double>::infinity();
            for (const auto& vertex:mesh.vertices)
                rendered_top=std::max(rendered_top,double(vertex.position[1]));
            if (rendered_top>bounds.front().base_elevation+bounds.front().height+.001)
                std::cerr<<"generated density="<<static_cast<int>(density)
                    <<" rendered_top="<<rendered_top<<" picking_top="
                    <<bounds.front().base_elevation+bounds.front().height<<'\n';
            require(rendered_top<=bounds.front().base_elevation+bounds.front().height+.001,
                "generated detail exceeded picking height");
            if (density==assets::GrowableBuildingDensity::High) {
                const auto authored_height=bounds.front().height;
                state.buildings.front().floor_count=64U;
                require(generated_system.restore_persistent_state(state,&error),
                    "restore tall procedural binding");
                compare_body(generated_system,fixture_catalog,root,nullptr,0U,true);
                require(graphics::capture_growable_building_physical_bounds(generated_system,
                    fixture_catalog,root,nullptr,0U,bounds), "capture tall procedural binding");
                require(std::abs(bounds.front().height-authored_height)<.001,
                    "simulation floors stretched the authored tower");
            }
        }
        require(metropolitan_heights[1]>metropolitan_heights[0]*1.7,
            "proportion correction flattened distinct authored skyline families");
        std::cout << "Physical authored bounds match renderer transforms and warm cache reuse\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
