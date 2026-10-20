#include "engine/graphics/terrain_render.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

// Regression for truncated page coverage with non-divisor or oversized LOD steps.
// Link this standalone executable to metroplex_engine; no renderer/window is used.
int main() {
    using namespace metroplex;
    for (const auto resolution : {2U,18U,33U}) {
        terrain::TerrainConfig config{};
        config.resolution=resolution;
        config.fixture=terrain::TerrainFixture::Flat;
        config.generator_version=terrain::terrain_generator_current_version;
        terrain::TerrainHeightfield field(config);
        (void)field.ensure_resident({-1,0});
        (void)field.ensure_resident({0,0});
        for (const auto step : {1U,2U,3U,4U,8U,33U,std::numeric_limits<std::uint32_t>::max()}) {
            graphics::TerrainRenderPageCache cache;
            (void)cache.synchronize(field,nullptr,step,1U,0U);
            if (cache.pages().size()!=2U) return 1;
            for (const auto* page : cache.pages()) {
                if (!page || page->mesh.indices.empty() ||
                    page->visual_values.size()!=page->mesh.vertices.size()) return 2;
                double area=0;
                for (std::size_t i=0;i<page->mesh.indices.size();i+=3) {
                    const auto& a=page->mesh.vertices.at(page->mesh.indices[i]);
                    const auto& b=page->mesh.vertices.at(page->mesh.indices[i+1]);
                    const auto& c=page->mesh.vertices.at(page->mesh.indices[i+2]);
                    area+=std::abs((b.position[0]-a.position[0])*(c.position[2]-a.position[2])-
                        (b.position[2]-a.position[2])*(c.position[0]-a.position[0]))*.5;
                }
                const double extent=field.page_extent();
                if (std::abs(area-extent*extent)>1.e-6) {
                    std::cerr<<"missing page coverage: resolution="<<resolution<<" step="<<step
                             <<" area="<<area<<" expected="<<extent*extent<<'\n';
                    return 3;
                }
                bool east=false,north=false,west=false,south=false;
                for (const auto& vertex : page->mesh.vertices) {
                    east |= vertex.position[0]==page->bounds.maximum_x;
                    west |= vertex.position[0]==page->bounds.minimum_x;
                    north |= vertex.position[2]==page->bounds.minimum_y;
                    south |= vertex.position[2]==page->bounds.maximum_y;
                }
                if (!(east&&west&&north&&south)) return 4;
            }
        }
    }
    std::cout<<"terrain LOD page coverage: 42 pages passed\n";
}
