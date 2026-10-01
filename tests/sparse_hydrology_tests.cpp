#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include <array>
#include <algorithm>
int main() {
    using namespace metroplex::terrain;
    TerrainConfig config;config.fixture=TerrainFixture::Flat;config.resolution=9;config.sample_spacing=1;
    TerrainHeightfield terrain(config);
    (void)terrain.ensure_resident({0,0});(void)terrain.ensure_resident({1,0});
    (void)terrain.ensure_resident({10000,-10000});
    const std::array<TerrainPageCoord,2> first{{{0,0},{1,0}}};
    const std::array<TerrainPageCoord,1> second{{{10000,-10000}}};
    const auto a=HydrologySnapshot::build(terrain,first),b=HydrologySnapshot::build(terrain,second);
    const auto combined=HydrologySnapshot::build(terrain);
    if(!combined.sparse()||combined.cells().size()!=234||!combined.validate())return 1;
    if(combined.find(40000,-40000)!=nullptr)return 2;
    for(const auto* original:{&a,&b})for(const auto& cell:original->cells()) {
        const auto* actual=combined.find(cell.global_x,cell.global_z);
        if(!actual||actual->height!=cell.height||actual->accumulation!=cell.accumulation||
            actual->watershed_id!=cell.watershed_id||actual->sink!=cell.sink)return 3;
        if(cell.downstream>=0) {
            if(actual->downstream<0)return 4;
            const auto& expected=original->cells()[static_cast<std::size_t>(cell.downstream)];
            const auto& downstream=combined.cells()[static_cast<std::size_t>(actual->downstream)];
            if(expected.global_x!=downstream.global_x||expected.global_z!=downstream.global_z)return 5;
        }
    }
    const auto water=WaterGeographySnapshot::build(terrain,combined);
    if(!water.covers(0,0)||!water.covers(80000,-80000)||water.covers(40000,-40000)||
        water.sample(40000,-40000,1).status!=WaterSampleStatus::NotResident)return 6;
    // DEM quantisation/interpolation may produce sub-micrometre differences.
    // Epsilon-height ties formerly allowed A->C->B->A and unbounded watershed
    // path growth: each tiny uphill step passed the coordinate tie rule.
    TerrainHeightfield quantized(config);
    auto& page=quantized.ensure_resident({0,0});
    std::fill(page.heights.begin(),page.heights.end(),10.F);
    page.heights[2U*9U+2U]=1.5e-6F; // A
    page.heights[2U*9U+3U]=.75e-6F; // B
    page.heights[3U*9U+2U]=0.F; // C
    const auto exact=HydrologySnapshot::build(quantized);
    if(!exact.validate()||exact.cells().size()!=81)return 7;
    const auto* sink=exact.find(2,3);
    if(!sink||sink->downstream!=-1||sink->accumulation<3)return 8;
    for(const auto& cell:exact.cells())if(cell.downstream>=0) {
        const auto& downstream=exact.cells()[static_cast<std::size_t>(cell.downstream)];
        if(downstream.height>cell.height || (downstream.height==cell.height &&
            !(downstream.global_z<cell.global_z ||
              (downstream.global_z==cell.global_z&&downstream.global_x<cell.global_x))))return 9;
    }
    if(HydrologySnapshot::build(quantized).state_hash()!=exact.state_hash())return 10;
    return 0;
}
