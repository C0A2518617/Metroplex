#include "engine/graphics/terrain_render.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_edit.h"
#include <cstring>
#include <iostream>

int main() {
    using namespace metroplex;
    // The same RiverValley sample must not become wet just by switching LOD
    // thresholds or entering the resident hydrology window.
    for (int step = -20; step <= 40; ++step) {
        const float height = static_cast<float>(step) * .1F;
        const auto near = terrain::classify_water_sample(terrain::TerrainFixture::RiverValley, 0, height, 0, 32, 100);
        const auto far = terrain::classify_water_sample(terrain::TerrainFixture::RiverValley, 0, height, 1000000, 256, 100);
        if (near.water != far.water || near.type != far.type || near.surface_level != far.surface_level) return 8;
        if (near.water != (height <= 2.5F)) return 9;
    }
    std::size_t wet_cases=0,dry_cases=0;
    double reference_ms=0,streamed_ms=0;
    for (const auto version : {terrain::terrain_generator_current_version,
        terrain::terrain_generator_blueprint_version,
        terrain::terrain_generator_hachiyo_version}) {
        for (double spacing : {1.0,4.0,8.0}) for (int location=0;location<6;++location) {
            terrain::TerrainConfig config;
            config.generator_version=version;
            config.fixture=terrain::TerrainFixture::RiverValley;
            config.sample_spacing=spacing;
            config.water_level=terrain::hachiyo_water_level;
            terrain::TerrainHeightfield field(config);
            const double z=location%2?3000.0:700.0;
            const double x=location<2?terrain::hachiyo_river_x(z):
                location<4?terrain::hachiyo_coast_x(z):3840.0;
            const auto coord=field.page_coord(x,z);
            std::vector<terrain::TerrainPageCoord> halo;
            for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
                halo.push_back({coord.x+dx,coord.z+dz});
                field.ensure_resident(halo.back());
            }
            graphics::WaterRenderPageCache reference,streamed;
            for(int edit=0;edit<3;++edit) {
                if(edit!=0) {
                    const auto result=terrain::apply_terrain_brush(field,
                        {terrain::TerrainEditOperation::Flatten,x,z,spacing*3,1.0,
                            edit==1?8.0:-12.0,terrain::TerrainBrushFalloff::Constant});
                    if(!result.success)return 1;
                }
                auto start=std::chrono::steady_clock::now();
                const auto hydro=terrain::HydrologySnapshot::build(field,halo);
                reference.upsert(field,coord,hydro);
                reference_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                start=std::chrono::steady_clock::now();
                streamed.upsert_streamed(field,coord,halo);
                streamed_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                if(reference.pages().size()!=1||streamed.pages().size()!=1)return 2;
                const auto& a=*reference.pages().front(); const auto& b=*streamed.pages().front();
                if(a.mesh.indices!=b.mesh.indices || a.traffic_values!=b.traffic_values ||
                    a.mesh.structural_values!=b.mesh.structural_values ||
                    a.mesh.vertices.size()!=b.mesh.vertices.size())return 3;
                // Compare every complete vertex, including heights, colours,
                // material defaults, triangle order and shore edge envelopes.
                if(!a.mesh.vertices.empty() && std::memcmp(a.mesh.vertices.data(),b.mesh.vertices.data(),
                    a.mesh.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0)return 4;
                if(a.mesh.vertices.empty())++dry_cases;else ++wet_cases;
                const auto stable=b.source_version;
                streamed.upsert_streamed(field,coord,halo);
                if(streamed.pages().front()->source_version!=stable || streamed.metrics().pages_updated!=0)return 5;
                // A neighbor-only version change must refresh shoreline data,
                // even though the central page did not change.
                ++field.ensure_resident({coord.x+1,coord.z}).version;
                streamed.upsert_streamed(field,coord,halo);
                if(streamed.pages().front()->source_version==stable)return 6;
            }
        }
    }
    if(wet_cases==0||dry_cases==0)return 7;
    std::cout<<"water streaming parity: "<<wet_cases<<" wet, "<<dry_cases<<" dry; reference "
        <<reference_ms<<" ms, streamed "<<streamed_ms<<" ms\n";
}
