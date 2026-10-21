#include <algorithm>
#include "engine/graphics/async_building_base.h"
#include "engine/terrain/terrain_heightfield.h"
#include <bit>
#include <chrono>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
using namespace metroplex;
namespace {
void require(bool okay, const char* message) { if (!okay) throw std::runtime_error(message); }
using Triangle = std::array<std::uint32_t,36>;
using Triangles = std::map<Triangle,std::size_t>;
void append_triangles(Triangles& result, const graphics::RoadRenderMesh& mesh) {
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        Triangle key{};
        for (std::size_t corner=0;corner<3;++corner) {
            const auto& vertex=mesh.vertices.at(mesh.indices.at(i+corner));
            auto offset=corner*12;
            for (auto x:vertex.position) key[offset++]=std::bit_cast<std::uint32_t>(x);
            for (auto x:vertex.color) key[offset++]=std::bit_cast<std::uint32_t>(x);
            for (auto x:vertex.road_coordinates) key[offset++]=std::bit_cast<std::uint32_t>(x);
            key[offset++]=vertex.road_profile; key[offset++]=vertex.road_flags; key[offset++]=vertex.asset_material;
        }
        ++result[key];
    }
}
std::shared_ptr<const graphics::BuildingBaseScene> drain(graphics::AsyncBuildingBase& worker) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    std::shared_ptr<const graphics::BuildingBaseScene> result;
    while (worker.busy()) {
        if (auto output=worker.poll()) {
            require(output->error.empty(),output->error.c_str());
            require(bool(output->scene),"current output lacks scene");
            result=std::move(output->scene);
        }
        require(std::chrono::steady_clock::now()<deadline,"base worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return result;
}
void geometry_equal(const graphics::BuildingBaseScene& scene, const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick) {
    graphics::RoadRenderMesh base;
    graphics::GrowableBuildingMeshMetrics metrics;
    std::string error;
    require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,tick,base,&metrics,
        &error,{true,0,0,260},graphics::GrowableMeshLayer::CompactBase),error.c_str());
    Triangles expected,actual;
    append_triangles(expected,base);
    std::set<building::BuildingId> ids;
    for (const auto& tile:scene.tiles) {
        append_triangles(actual,tile->mesh);
        require(tile->surface_tags.size()==tile->mesh.vertices.size(),"missing worker surface tags");
        require(tile->bounds.count==tile->mesh.indices.size(),"invalid worker draw range");
        for (const auto& vertex:tile->mesh.vertices) for (unsigned axis=0;axis<3;++axis)
            require(vertex.position[axis]>=tile->bounds.minimum[axis]&&
                vertex.position[axis]<=tile->bounds.maximum[axis],"tile culling clips crossing geometry");
        for (auto id:tile->metrics.rendered_building_ids)
            require(ids.insert(id).second,"building duplicated across tile boundary");
    }
    require(actual==expected,"tile scene differs from complete CompactBase geometry/materials");
    require(scene.metrics.authored_buildings==metrics.authored_buildings,"aggregate body count differs");
    require(scene.metrics.body_vertices==metrics.body_vertices,"aggregate body vertex count differs");
    require(ids.size()==metrics.rendered_building_ids.size(),"tile scene dropped building identity");
}
}
int main() {
    try {
        assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins();
        const auto root=std::filesystem::current_path()/"bin/assets";
        building::ParcelBuildingConfig config;
        config.chunk_world_size=16; config.minimum_area=20; config.minimum_frontage=4;
        config.maximum_frontage=16; config.usable_depth=10; config.update_period=1;
        config.maximum_parcel_evaluations=8; config.maximum_building_evaluations=8;
        config.construction_duration_low=32;
        building::ParcelBuildingSystem system(3,config); system.set_growable_asset_catalog(&catalog);
        std::vector<building::ParcelFormationInput> formation(3,
            {1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0});
        (void)system.rebuild_dirty(formation);
        std::vector<building::ParcelDevelopmentInput> inputs(3);
        for (auto& input:inputs) {
            input.demand[0]=1;input.land_value=.2;input.accessibility=.2;
            input.civic_quality=.5;input.freight_accessibility=.5;input.municipality_condition=.5;
        }
        for (std::uint64_t tick=0;tick<720;++tick) (void)system.tick(tick,inputs,true);
        auto initial=system.capture_persistent_state();
        require(initial.parcels.size()==3&&initial.buildings.size()==3,"fixture lacks three buildings");
        const std::array<double,3> positions{-128.0,0.0,128.0};
        for (std::size_t i=0;i<3;++i) {
            initial.parcels[i].footprint.center_x=positions[i];initial.parcels[i].footprint.center_z=16;
        }
        std::string error;
        auto restore=[&](auto state) {
            state.metrics.state_hash=0;
            require(system.restore_persistent_state(state,&error),error.c_str());
            system.set_growable_asset_catalog(&catalog);
        };
        restore(initial);
        terrain::TerrainConfig terrain_config;terrain_config.fixture=terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        graphics::AsyncBuildingBase worker;
        worker.request(system,catalog,root,terrain,720,1);
        auto first=drain(worker);
        require(first&&first->tiles.size()==3&&first->rebuilt_tiles==3,"initial tiles missing");
        geometry_equal(*first,system,catalog,root,terrain,720);
        worker.request(system,catalog,root,terrain,721,1);
        auto unchanged=drain(worker);
        require(unchanged&&unchanged->rebuilt_tiles==0&&unchanged->reused_tiles==3,"unchanged city rebuilt");
        for (std::size_t i=0;i<3;++i) require(first->tiles[i]==unchanged->tiles[i],"unchanged tile copied");
        auto constructing=initial;
        constructing.buildings[1].lifecycle=building::BuildingLifecycleState::UnderConstruction;
        constructing.buildings[1].construction_started_tick=720;
        constructing.buildings[1].construction_duration=160;
        constructing.parcels[1].development_state=building::ParcelDevelopmentState::UnderConstruction;
        restore(constructing);
        worker.request(system,catalog,root,terrain,720,1);
        auto started=drain(worker);
        require(started&&started->rebuilt_tiles==1&&started->reused_tiles==2,"one start rebuilt unrelated tiles");
        require(started->static_revision!=first->static_revision,"start failed to update static scene identity");
        geometry_equal(*started,system,catalog,root,terrain,720);
        worker.request(system,catalog,root,terrain,760,1);
        auto progress=drain(worker);
        require(progress&&progress->rebuilt_tiles==1&&progress->static_revision==started->static_revision,
            "progress rebuilt unchanged tile or invalidated static overview");
        geometry_equal(*progress,system,catalog,root,terrain,760);
        restore(initial);worker.request(system,catalog,root,terrain,900,1);
        auto finished=drain(worker);
        require(finished&&finished->rebuilt_tiles==1&&finished->static_revision==first->static_revision,
            "completion failed to replace only its construction tile");
        geometry_equal(*finished,system,catalog,root,terrain,900);
        restore(constructing);worker.request(system,catalog,root,terrain,760,1);
        require(bool(drain(worker)),"construction fixture restore failed");
        auto moved=constructing;moved.parcels[2].footprint.center_x=256;
        restore(moved);worker.request(system,catalog,root,terrain,760,1);
        auto relocated=drain(worker);
        require(relocated&&relocated->removed_tiles.size()==1&&relocated->removed_tiles[0].x==1,
            "moved building left old tile resident");
        require(relocated->rebuilt_tiles==1,"move rebuilt unrelated tiles");
        geometry_equal(*relocated,system,catalog,root,terrain,760);
        // Raise the complete footprint of the negative-coordinate building.
        // Terrain invalidation is conservative: actual fitted footprint probes
        // need not coincide with the parcel probes used in body revision hashes.
        for (std::int32_t x=-5;x<=-4;++x) {
            auto& page=terrain.ensure_resident({x,0});
            std::fill(page.heights.begin(),page.heights.end(),2.0F);page.edited=true;++page.version;
        }
        terrain.notify_render_content_changed();
        worker.request(system,catalog,root,terrain,760,1);
        auto raised=drain(worker);
        require(raised&&raised->rebuilt_tiles==3,"terrain edit retained potentially stale fitted grounding");
        geometry_equal(*raised,system,catalog,root,terrain,760);
        // Several queued snapshots resolve to the newest complete scene only;
        // mutating/destroying their caller-side system cannot affect the jobs.
        worker.request(system,catalog,root,terrain,780,1);
        restore(initial);worker.request(system,catalog,root,terrain,800,2);
        restore(moved);worker.request(system,catalog,root,terrain,810,3);
        system=building::ParcelBuildingSystem(0);
        auto latest=drain(worker);
        require(latest&&latest->epoch==3,"stale queued snapshot published");
        restore(moved);geometry_equal(*latest,system,catalog,root,terrain,810);
        worker.request(system,catalog,root,terrain,820,3);worker.invalidate();
        require(!drain(worker),"invalidated scene published");
        worker.request(system,catalog,root,terrain,820,3);
        auto reset=drain(worker);
        require(reset&&reset->rebuilt_tiles==3,"invalidate reused old cache generation");
        // Demolition publishes a complete empty scene plus all tombstones.
        auto demolished=moved;
        for(auto& entity:demolished.buildings) entity.lifecycle=building::BuildingLifecycleState::Demolished;
        for(auto& parcel:demolished.parcels) parcel.development_state=building::ParcelDevelopmentState::Demolished;
        restore(demolished);worker.request(system,catalog,root,terrain,830,3);
        auto cleared=drain(worker);
        require(cleared&&cleared->tiles.empty()&&cleared->removed_tiles.size()==3,
            "demolition retained old geometry or omitted tombstones");
        require(first->metrics.authored_buildings==3&&!first->tiles[0]->mesh.indices.empty(),
            "later changes mutated previously published immutable scene");
        // Camera-distance LOD retains every identity and the complete near
        // geometry; moving the focus replaces only tiles changing class.
        restore(initial);
        graphics::AsyncBuildingBase distance_worker;
        distance_worker.request(system,catalog,root,terrain,900,77);
        auto full=drain(distance_worker);
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{true,64,64,1});
        auto focused=drain(distance_worker);
        require(full&&focused&&focused->metrics.rendered_building_ids==full->metrics.rendered_building_ids,
            "distance LOD dropped authoritative building IDs");
        require(focused->metrics.body_vertices<full->metrics.body_vertices,"far bodies were not reduced");
        for (const auto& tile:focused->tiles) if(tile->tile.x==0) {
            const auto found=std::find_if(full->tiles.begin(),full->tiles.end(),[](auto& t){return t->tile.x==0;});
            require(found!=full->tiles.end()&&*found==tile,"near base geometry changed");
        }
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{true,192,64,1});
        auto panned=drain(distance_worker);
        require(panned&&panned->metrics.rendered_building_ids==full->metrics.rendered_building_ids,
            "panning dropped building IDs");
        require(panned->rebuilt_tiles==2&&panned->reused_tiles==1,
            "panning rebuilt unrelated distant tiles or retained a stale near/far class");
        std::cout<<"incremental building base geometry, reuse, terrain, deletion and async tests passed\n";
        return 0;
    } catch(const std::exception& exception) {std::cerr<<exception.what()<<'\n';return 1;}
}
