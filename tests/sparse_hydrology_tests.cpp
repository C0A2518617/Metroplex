#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "tests/hydrology_reference.inc"
#include <bit>
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>
int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--benchmark") {
        using namespace metroplex::terrain;
        TerrainConfig config; config.fixture = TerrainFixture::Natural; config.generator_version = terrain_generator_natural_version; config.seed = 1000; config.sample_spacing = 16;
        TerrainHeightfield terrain(config);
        for (int z = 0; z < 16; ++z) for (int x = 0; x < 16; ++x)
            (void)terrain.ensure_resident({x, z});
        HydrologySystem system; system.rebuild(terrain);
        std::array<TerrainPageCoord, 9> changed{};
        for (int i = 0; i < 9; ++i) changed[i] = {7 + i % 3, 7 + i / 3};
        for (int i = 0; i < 5; ++i) {
            auto& page = terrain.ensure_resident(changed[i % 9]);
            page.heights[16 * config.resolution + 16] += 0.01F;
            const auto& hydro = system.rebuild_after_terrain_edit(terrain, changed);
            const auto start = std::chrono::steady_clock::now();
            const auto water = WaterGeographySnapshot::build(terrain, hydro);
            const auto water_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            const auto& m = system.update_metrics();
            std::printf("update %.3f build %.3f flow %.3f accumulation %.3f watershed %.3f river %.3f water %.3f cells %zu water_cells %zu\n", m.update_ms, m.derived.total_ms, m.derived.flow_direction_ms, m.derived.accumulation_ms, m.derived.watershed_ms, m.derived.river_extraction_ms, water_ms, m.recomputed_cells, water.cells().size());
        }
        return 0;
    }
    using namespace metroplex::terrain;
    for (const auto fixture : {TerrainFixture::Natural, TerrainFixture::RiverValley, TerrainFixture::Coastal})
    for (const auto seed : {1000ULL, 2731ULL, 9001ULL}) {
        TerrainConfig c; c.fixture = fixture; c.generator_version = fixture == TerrainFixture::Natural ? terrain_generator_natural_version : terrain_generator_current_version;
        c.seed = seed; c.resolution = 17; c.sample_spacing = 16;
        TerrainHeightfield field(c);
        for (int z = -2; z <= 2; ++z) for (int x = -2; x <= 2; ++x) (void)field.ensure_resident({x,z});
        HydrologySystem actual; ReferenceHydrologySystem reference;
        actual.rebuild(field); reference.rebuild(field);
        for (int edit = 0; edit < 4; ++edit) {
            auto& page = field.ensure_resident({edit - 2, 0});
            for (int z = 7; z <= 9; ++z) for (int x = 7; x <= 9; ++x)
                page.heights[z * c.resolution + x] += edit % 2 ? 8.0F : -8.0F;
            const std::array<TerrainPageCoord, 1> changed{{{edit - 2, 0}}};
            const auto& a = actual.rebuild_after_terrain_edit(field, changed);
            const auto& b = reference.rebuild_after_terrain_edit(field, changed);
            if (a.state_hash()!=b.state_hash() || a.width()!=b.width() || a.height()!=b.height() || a.origin_x()!=b.origin_x() || a.origin_z()!=b.origin_z() || a.sparse()!=b.sparse() || a.cells().size()!=b.cells().size() || a.river_nodes().size()!=b.river_nodes().size() || a.river_segments().size()!=b.river_segments().size()) return 11;
            for (size_t i=0; i<a.cells().size(); ++i) {
                const auto& x=a.cells()[i]; const auto& y=b.cells()[i];
                if (x.global_x!=y.global_x || x.global_z!=y.global_z || std::bit_cast<std::uint32_t>(x.height)!=std::bit_cast<std::uint32_t>(y.height) || x.downstream!=y.downstream || std::bit_cast<std::uint32_t>(x.slope)!=std::bit_cast<std::uint32_t>(y.slope) || x.accumulation!=y.accumulation || x.watershed_id!=y.watershed_id || x.sink!=y.sink || x.valid!=y.valid) return 12;
            }
            for (size_t i=0;i<a.river_nodes().size();++i) { const auto& x=a.river_nodes()[i]; const auto& y=b.river_nodes()[i]; if(x.id!=y.id||x.global_x!=y.global_x||x.global_z!=y.global_z||x.accumulation!=y.accumulation)return 13; }
            for (size_t i=0;i<a.river_segments().size();++i) { const auto& x=a.river_segments()[i]; const auto& y=b.river_segments()[i]; if(x.id!=y.id||x.from_node!=y.from_node||x.to_node!=y.to_node||x.accumulation!=y.accumulation||x.classification!=y.classification)return 14; }
            const auto& x=actual.update_metrics(); const auto& y=reference.update_metrics();
            if(x.changed_pages!=y.changed_pages||x.affected_cells!=y.affected_cells||x.downstream_cells!=y.downstream_cells||x.recomputed_cells!=y.recomputed_cells||x.resident_pages!=y.resident_pages||x.derived.cells!=y.derived.cells||x.derived.drainage_cells!=y.derived.drainage_cells||x.derived.sinks!=y.derived.sinks||x.derived.outlets!=y.derived.outlets||x.derived.watersheds!=y.derived.watersheds||x.derived.river_cells!=y.derived.river_cells||x.derived.river_segments!=y.derived.river_segments)return 15;
        }
    }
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
