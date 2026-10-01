#include "engine/graphics/terrain_render.h"
#include <cmath>
#include <iostream>
using namespace metroplex;
double area(const graphics::TerrainRenderPageCache& cache,const graphics::TerrainRenderCutout* hole) {
    double result=0;
    for(const auto* page:cache.pages()) {
        if(page->visual_values.size()!=page->mesh.vertices.size())return -1;
        for(std::size_t i=0;i<page->mesh.indices.size();i+=3) {
            const auto& a=page->mesh.vertices[page->mesh.indices[i]].position;
            const auto& b=page->mesh.vertices[page->mesh.indices[i+1]].position;
            const auto& c=page->mesh.vertices[page->mesh.indices[i+2]].position;
            result+=std::abs(static_cast<double>(b[0]-a[0])*(c[2]-a[2])-static_cast<double>(b[2]-a[2])*(c[0]-a[0]))*.5;
            if(hole)for(int u=1;u<8;++u)for(int v=1;v<8-u;++v) {
                const double x=(static_cast<double>(a[0])*u+static_cast<double>(b[0])*v+static_cast<double>(c[0])*(8-u-v))/8-8;
                const double z=(static_cast<double>(a[2])*u+static_cast<double>(b[2])*v+static_cast<double>(c[2])*(8-u-v))/8-8;
                if(std::abs(x*hole->tangent_x+z*hole->tangent_z)<2.3-1e-5 &&
                   std::abs(-x*hole->tangent_z+z*hole->tangent_x)<1.7-1e-5)return -2;
            }
        }
    }
    return result;
}
int main() {
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;
    config.resolution=17;config.sample_spacing=1;
    terrain::TerrainHeightfield field(config);field.ensure_resident({0,0});
    const auto state=field.state_hash();
    for(const auto step:{1U,2U,4U,8U})for(const double angle:{0.0,0.37}) {
        graphics::TerrainRenderCutout hole{8,8,std::cos(angle),std::sin(angle),2.3,1.7,1e9};
        graphics::TerrainRenderPageCache cache;
        cache.synchronize(field,nullptr,step,1,0,nullptr,std::span(&hole,1));
        if(std::abs(area(cache,&hole)-(256-4*2.3*1.7))>.001) {
            std::cerr<<"exterior lost or portal covered at LOD "<<step;return 1;
        }
        hole.maximum_height=-1e9;
        cache.synchronize(field,nullptr,step,1,0,nullptr,std::span(&hole,1));
        if(std::abs(area(cache,nullptr)-256)>.001)return 2;
    }
    if(field.state_hash()!=state)return 3;
    graphics::TerrainRenderPageCache ordinary;
    ordinary.synchronize(field,nullptr,8,1);
    if(ordinary.pages().empty() || ordinary.pages().front()->contains_edited_terrain)return 4;
    // Unedited neighbours stay inexpensive when owning the Block backdrop.
    if(ordinary.pages().front()->mesh.vertices.size()!=9U ||
       ordinary.pages().front()->mesh.indices.size()!=24U)return 7;
    auto& edited=field.ensure_resident({0,0});
    edited.edited=true; ++edited.version;
    graphics::TerrainRenderPageCache earthwork;
    earthwork.synchronize(field,nullptr,8,1);
    if(earthwork.pages().empty() || !earthwork.pages().front()->contains_edited_terrain)return 5;
    // Edited pages retain source geometry despite the requested overview step.
    if(earthwork.pages().front()->mesh.vertices.size()<=ordinary.pages().front()->mesh.vertices.size())return 6;
    return 0;
}
