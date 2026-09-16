#include "engine/graphics/async_building_details.h"
#include "engine/graphics/asset_preview.h"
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
void require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
// Compare oriented triangles INCLUDING material, UV, tint and lighting bits;
// multiplicity catches duplicated outward panels / z-fighting as well as holes.
using Triangle = std::array<std::uint32_t,36>;
std::map<Triangle,int> triangles(const graphics::RoadRenderMesh& mesh) {
    std::map<Triangle,int> result;
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        Triangle key{};
        for (std::size_t c=0;c<3;++c) {
            const auto& v=mesh.vertices.at(mesh.indices.at(i+c));
            std::size_t p=c*12;
            for (float x:v.position) key[p++]=std::bit_cast<std::uint32_t>(x);
            for (float x:v.color) key[p++]=std::bit_cast<std::uint32_t>(x);
            for (float x:v.road_coordinates) key[p++]=std::bit_cast<std::uint32_t>(x);
            key[p++]=v.road_profile; key[p++]=v.road_flags; key[p++]=v.asset_material;
        }
        ++result[key];
    }
    return result;
}
void combined_equal(const graphics::RoadRenderMesh& full, const graphics::RoadRenderMesh& base,
    const graphics::RoadRenderMesh& details) {
    auto sum=triangles(base);
    for (const auto& [t,n]:triangles(details)) sum[t]+=n;
    require(sum==triangles(full),"base + details differs from original geometry/materials");
}
std::optional<graphics::BuildingDetailResult> drain(graphics::AsyncBuildingDetails& worker) {
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while (worker.busy()) {
        auto result=worker.poll();
        if (result) return result;
        require(std::chrono::steady_clock::now()<limit,"worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return {};
}
}
int main() {
    try {
        const auto root=std::filesystem::current_path()/"bin/assets";
        assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins();
        std::string error;
        for (const auto& asset:catalog.assets()) {
            graphics::RoadRenderMesh full,base,detail;
            graphics::AssetPreviewLimits compact,extra;
            compact.compact_facade_panels=true; extra.facade_detail_only=true;
            require(graphics::build_asset_preview_mesh(root,asset.document,full,&error),error.c_str());
            require(graphics::build_asset_preview_mesh(root,asset.document,base,&error,compact),error.c_str());
            require(graphics::build_asset_preview_mesh(root,asset.document,detail,&error,extra),error.c_str());
            combined_equal(full,base,detail);
        }
        // Tile ownership and bounded working set across positive/negative edges.
        for (double x:{-5000.1,-128.0,-.001,0.,127.99,5000.1}) {
            const auto tiles=graphics::building_detail_tiles(x,x);
            require(tiles.size()<64,"working set is not bounded");
            std::set<std::uint64_t> keys;
            for (auto t:tiles) require(keys.insert(t.key()).second,"duplicate tile");
            for (double dx=-260;dx<=260;dx+=20)
                for (double dz=-260;dz<=260;dz+=20) {
                    if (std::hypot(dx,dz)>260) continue;
                    const auto owners=std::count_if(tiles.begin(),tiles.end(),[&](auto t) {
                        const auto b=t.bounds();
                        return x+dx>=b.minimum_x && x+dx<b.maximum_x && x+dz>=b.minimum_y && x+dz<b.maximum_y;
                    });
                    require(owners==1,"near detail hole or duplicate at tile boundary");
                }
        }
        building::ParcelBuildingConfig config{};
        config.chunk_world_size=16; config.minimum_area=20; config.minimum_frontage=4;
        config.maximum_frontage=16; config.usable_depth=10; config.update_period=1;
        config.maximum_parcel_evaluations=8; config.maximum_building_evaluations=8;
        config.construction_duration_low=32;
        building::ParcelBuildingSystem system(1,config);
        system.set_growable_asset_catalog(&catalog);
        std::vector<building::ParcelFormationInput> formation(1);
        formation[0]={1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0};
        (void)system.rebuild_dirty(formation);
        std::vector<building::ParcelDevelopmentInput> inputs(1);
        inputs[0].demand[0]=1; inputs[0].land_value=.2; inputs[0].accessibility=.2;
        inputs[0].civic_quality=.5; inputs[0].freight_accessibility=.5; inputs[0].municipality_condition=.5;
        for (std::uint64_t t=0;t<720;++t) (void)system.tick(t,inputs,true);
        require(!system.buildings().empty(),"fixture has no buildings");
        terrain::TerrainConfig tc; tc.fixture=terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(tc);
        graphics::RoadRenderMesh full,base,detail;
        const graphics::GrowableDetailFocus focus{true,0,0,1e9};
        auto build=[&](auto layer,auto& mesh,const graphics::RoadRenderBounds* bounds=nullptr) {
            require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,720,mesh,nullptr,&error,focus,layer,bounds),error.c_str());
        };
        build(graphics::GrowableMeshLayer::Combined,full);
        build(graphics::GrowableMeshLayer::CompactBase,base);
        graphics::RoadRenderMesh cached_base;
        build(graphics::GrowableMeshLayer::CompactBase,cached_base);
        require(triangles(base)==triangles(cached_base),"cached transformed bodies changed geometry/materials");
        build(graphics::GrowableMeshLayer::NearDetails,detail);
        require(!detail.indices.empty(),"fixture lacks near details");
        combined_equal(full,base,detail);
        const auto* parcel=system.find(system.buildings().front().parcel);
        const graphics::BuildingDetailTile tile{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128)),
            static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128))};
        graphics::AsyncBuildingDetails worker;
        worker.prepare(system,catalog,root,terrain,720);
        require(worker.request(tile),"request failed");
        require(!worker.request(tile),"unbounded worker queue");
        const auto state=system.capture_persistent_state();
        system=building::ParcelBuildingSystem(0); // running job owns its source
        auto ready=drain(worker);
        require(ready && ready->error.empty(),"no ready tile");
        require(triangles(ready->mesh)==triangles(detail),"snapshot tile changed");
        require(system.restore_persistent_state(state,&error),error.c_str());
        worker.prepare(system,catalog,root,terrain,720);
        require(worker.request({},true),"compact base request failed");
        auto base_ready=drain(worker);
        require(base_ready && base_ready->error.empty(),"no ready compact base");
        require(triangles(base_ready->mesh)==triangles(base),"worker compact base changed geometry/materials");
        require(!base_ready->metrics.rendered_building_ids.empty(),"worker lost building ownership metrics");
        worker.request(tile);
        worker.prepare(system,catalog,root,terrain,721); // changed world rejects stale result
        require(!drain(worker),"stale world published");
        worker.request(tile);
        worker.invalidate();
        require(!drain(worker),"invalidated world published");
        { graphics::AsyncBuildingDetails exiting; exiting.prepare(system,catalog,root,terrain,720); exiting.request(tile); }
        std::cout<<"building detail geometry, tiles and async tests passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
