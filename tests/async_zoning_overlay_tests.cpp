#include "engine/graphics/async_zoning_overlay.h"
#include <chrono>
#include <cstring>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace metroplex;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    require(a.indices == b.indices && a.vertices.size() == b.vertices.size(), "mesh topology mismatch");
    require(a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(),
        a.vertices.size()*sizeof(graphics::RoadRenderVertex)) == 0, "vertex/layer/terrain mismatch");
}
std::optional<graphics::RoadRenderMesh> drain(graphics::AsyncZoningOverlay& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    std::optional<graphics::RoadRenderMesh> result;
    while (worker.metrics().running || worker.metrics().queued) {
        if (auto ready = worker.poll()) result = std::move(ready);
        require(worker.metrics().running <= 1 && worker.metrics().queued <= 1, "queue unbounded");
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return result;
}
}
int main() {
    try {
        terrain::TerrainConfig config;
        config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(config);
        // A saved large designation survives new perpendicular streets: road
        // interiors disappear while remote/off-road portions retain coverage.
        const std::vector<land_use::ZoningDesignation> original{
            {77,{-10,-10,10,10,0},land_use::ZoningDesignationType::Residential,2}};
        const std::vector<land_use::ZoningRect> crossing_roads{
            {-1,-12,1,12,0},{-12,-1,12,1,0}};
        const auto clipped=graphics::zoning_overlay_mesh(original,{},{},
            land_use::ZoningDesignationType::Unrestricted,0,false,nullptr,false,crossing_roads);
        double surviving_area=0;
        for(std::size_t i=0;i<clipped.indices.size();i+=3) {
            const auto& a=clipped.vertices[clipped.indices[i]];
            const auto& b=clipped.vertices[clipped.indices[i+1]];
            const auto& c=clipped.vertices[clipped.indices[i+2]];
            surviving_area+=std::abs((b.position[0]-a.position[0])*(c.position[2]-a.position[2])-
                (b.position[2]-a.position[2])*(c.position[0]-a.position[0]))*.5;
            // Check triangle interiors, not just vertices on clipping edges.
            for(int u=1;u<8;++u)for(int v=1;v<8-u;++v) {
                const auto x=(a.position[0]*u+b.position[0]*v+c.position[0]*(8-u-v))/8.;
                const auto z=(a.position[2]*u+b.position[2]*v+c.position[2]*(8-u-v))/8.;
                require(std::abs(x)>=.999 && std::abs(z)>=.999,"saved zoning crosses new intersection");
            }
        }
        require(std::abs(surviving_area-324.)<1e-5,"unrelated off-road zoning was lost");
        graphics::AsyncZoningOverlay road_worker;
        graphics::ZoningOverlayKey road_key{1,1,1,terrain.render_content_hash(),false};
        road_key.roads=1;
        require(road_worker.request(road_key,original,{},terrain),"initial saved designation");
        require(drain(road_worker).has_value(),"initial zoning absent");
        road_key.roads=2;
        require(road_worker.request(road_key,original,{},terrain,crossing_roads),"road revision ignored");
        const auto road_ready=drain(road_worker);
        require(road_ready.has_value(),"road revision not published");
        const auto road_reference=graphics::zoning_overlay_mesh(original,{},{},
            land_use::ZoningDesignationType::Unrestricted,0,false,&terrain,false,crossing_roads);
        equal(*road_ready,road_reference);
        auto& page = terrain.ensure_resident({0,0});
        std::fill(page.heights.begin(), page.heights.end(), 3.0F);
        page.edited = true; ++page.version; terrain.notify_render_content_changed();
        std::vector<land_use::ZoningRect> cells;
        for (int z=0; z<80; ++z) for (int x=0; x<80; ++x)
            cells.push_back({double(x),double(z),double(x+1),double(z+1),0.2});
        std::vector<land_use::ZoningDesignation> designations{
            {1,{2,2,7,7,0.3},land_use::ZoningDesignationType::Residential,2},
            {2,{8,8,10,10,0},land_use::ZoningDesignationType::Commercial,4}};
        auto reference = [&] {
            return graphics::zoning_overlay_mesh(designations,cells,{},
                land_use::ZoningDesignationType::Unrestricted,0,true,&terrain,false);
        };
        auto expected = reference();
        require(expected.vertices.size() == (cells.size()+designations.size())*4, "vacuous reference");
        graphics::AsyncZoningOverlay worker;
        graphics::ZoningOverlayKey key{1,1,1,terrain.render_content_hash(),true};
        require(worker.request(key,designations,cells,terrain), "first request");
        auto ready = drain(worker);
        require(ready.has_value(), "no result"); equal(*ready,expected);
        require(!worker.request(key,designations,cells,terrain), "unchanged data regenerated");

        // Camera residency does not invalidate the terrain's semantic key.
        terrain.update_residency(8000,8000,1);
        require(key.terrain == terrain.render_content_hash(), "residency altered content key");
        require(!worker.request(key,designations,cells,terrain), "camera residency rebuilt overlay");

        // Inputs remain owned after live vectors and edited terrain mutate.
        ++key.grid;
        worker.request(key,designations,cells,terrain);
        cells.clear(); designations.clear();
        auto owned = drain(worker);
        require(owned.has_value(), "owned result absent"); equal(*owned,expected);

        // Occupancy alone matters even when the source grid revision is unchanged.
        ++key.occupancy;
        worker.request(key,designations,cells,terrain);
        auto empty = drain(worker);
        require(empty && empty->vertices.empty(), "occupied cells retained");

        cells.push_back({0,0,2,2,0});
        ++key.grid;
        worker.request(key,designations,cells,terrain);
        auto& edited = terrain.ensure_resident({0,0});
        std::fill(edited.heights.begin(),edited.heights.end(),9.0F);
        edited.edited=true; ++edited.version; terrain.notify_render_content_changed();
        key.terrain=terrain.render_content_hash();
        worker.request(key,designations,cells,terrain);
        ++key.designation;
        designations.push_back({3,{0,0,2,2,0},land_use::ZoningDesignationType::Industrial,3});
        worker.request(key,designations,cells,terrain);
        auto latest=drain(worker);
        require(latest.has_value(), "latest result absent"); equal(*latest,reference());
        require(worker.metrics().discarded>0 && worker.metrics().coalesced>0,"stale/queued not checked");

        ++key.grid; worker.request(key,designations,cells,terrain);
        worker.invalidate(); require(!drain(worker), "invalidated world republished");
        require(worker.request(key,designations,cells,terrain), "same-key reload did not recover");
        require(drain(worker).has_value(), "recovery missing");
        { graphics::AsyncZoningOverlay closing; closing.request(key,designations,cells,terrain); }
        std::cout << "Async zoning ownership, parity, residency, occupancy, epochs and bounded queue PASS\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
