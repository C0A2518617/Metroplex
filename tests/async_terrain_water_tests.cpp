#include "engine/terrain/async_terrain_water.h"
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <thread>

using namespace metroplex::terrain;

static bool same_double(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

static bool same(const AsyncTerrainWater::State& a, const AsyncTerrainWater::State& b) {
    const auto& x = a.hydrology.snapshot(); const auto& y = b.hydrology.snapshot();
    if (x.state_hash() != y.state_hash() || x.width() != y.width() || x.height() != y.height() ||
        x.origin_x() != y.origin_x() || x.origin_z() != y.origin_z() || x.sparse() != y.sparse() ||
        x.cells().size() != y.cells().size() || x.river_nodes().size() != y.river_nodes().size() ||
        x.river_segments().size() != y.river_segments().size()) return false;
    const auto& xc=x.config(); const auto& yc=y.config();
    if(xc.stream_accumulation!=yc.stream_accumulation||xc.river_accumulation!=yc.river_accumulation||xc.major_river_accumulation!=yc.major_river_accumulation)return false;
    const auto& xm=x.metrics(); const auto& ym=y.metrics();
    if(xm.cells!=ym.cells||xm.drainage_cells!=ym.drainage_cells||xm.sinks!=ym.sinks||xm.outlets!=ym.outlets||xm.watersheds!=ym.watersheds||xm.river_cells!=ym.river_cells||xm.river_segments!=ym.river_segments)return false;
    for (std::size_t i = 0; i < x.cells().size(); ++i) {
        const auto& p=x.cells()[i]; const auto& q=y.cells()[i];
        if (p.global_x!=q.global_x || p.global_z!=q.global_z || std::bit_cast<std::uint32_t>(p.height)!=std::bit_cast<std::uint32_t>(q.height) ||
            p.downstream!=q.downstream || std::bit_cast<std::uint32_t>(p.slope)!=std::bit_cast<std::uint32_t>(q.slope) ||
            p.accumulation!=q.accumulation || p.watershed_id!=q.watershed_id || p.sink!=q.sink || p.valid!=q.valid) return false;
    }
    for (std::size_t i=0;i<x.river_nodes().size();++i) { const auto& p=x.river_nodes()[i]; const auto& q=y.river_nodes()[i]; if(p.id!=q.id||p.global_x!=q.global_x||p.global_z!=q.global_z||p.accumulation!=q.accumulation)return false; }
    for (std::size_t i=0;i<x.river_segments().size();++i) { const auto& p=x.river_segments()[i]; const auto& q=y.river_segments()[i]; if(p.id!=q.id||p.from_node!=q.from_node||p.to_node!=q.to_node||p.accumulation!=q.accumulation||p.classification!=q.classification)return false; }
    const auto& w=a.water; const auto& v=b.water;
    if(w.state_hash()!=v.state_hash()||w.cells().size()!=v.cells().size()||w.bodies().size()!=v.bodies().size())return false;
    for(std::size_t i=0;i<w.cells().size();++i) {const auto& p=w.cells()[i];const auto& q=v.cells()[i];if(p.global_x!=q.global_x||p.global_z!=q.global_z||std::bit_cast<std::uint32_t>(p.surface_level)!=std::bit_cast<std::uint32_t>(q.surface_level)||p.body_id!=q.body_id||p.type!=q.type)return false;}
    for(std::size_t i=0;i<w.bodies().size();++i) {const auto& p=w.bodies()[i];const auto& q=v.bodies()[i];if(p.id!=q.id||p.type!=q.type||p.cell_count!=q.cell_count||!same_double(p.area,q.area)||!same_double(p.minimum_x,q.minimum_x)||!same_double(p.minimum_z,q.minimum_z)||!same_double(p.maximum_x,q.maximum_x)||!same_double(p.maximum_z,q.maximum_z))return false;}
    const auto& p=w.metrics();const auto& q=v.metrics();
    return p.cells==q.cells&&p.ocean_cells==q.ocean_cells&&p.lake_cells==q.lake_cells&&p.river_cells==q.river_cells&&p.bodies==q.bodies&&same_double(p.water_area,q.water_area);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--benchmark") {
        TerrainConfig c; c.fixture=TerrainFixture::Natural; c.generator_version=terrain_generator_natural_version; c.sample_spacing=16;
        TerrainHeightfield f(c);
        for (int z=0;z<32;++z) for(int x=0;x<32;++x) (void)f.ensure_resident({x,z});
        AsyncTerrainWater::State s; s.hydrology.rebuild(f); s.water=WaterGeographySnapshot::build(f,s.hydrology.snapshot());
        AsyncTerrainWater worker(std::move(s));
        for (int i=0;i<5;++i) {
            worker.start(f, {{7,7}});
            std::printf("input copy and checksum: %.3f ms\n", worker.input_copy_ms());
            (void)worker.get_for_logic(f);
        }
        return 0;
    }
    TerrainConfig config; config.fixture=TerrainFixture::RiverValley; config.resolution=17;
    TerrainHeightfield field(config);
    for(int z=0;z<4;++z)for(int x=0;x<4;++x)(void)field.ensure_resident({x,z});
    AsyncTerrainWater::State initial;
    initial.hydrology.rebuild(field);
    initial.water=WaterGeographySnapshot::build(field,initial.hydrology.snapshot());
    AsyncTerrainWater async(initial);
    const std::vector<TerrainPageCoord> changed{{0,0}};
    auto& page=field.ensure_resident({0,0});
    const auto old_checksum=field.water_input_checksum();
    page.heights[10]+=5;
    if(old_checksum==field.water_input_checksum())return 1;
    AsyncTerrainWater::State expected=initial;
    expected.hydrology.rebuild_after_terrain_edit(field,changed);
    expected.water=WaterGeographySnapshot::build(field,expected.hydrology.snapshot());
    async.start(field,changed);
    if(!same(async.get_for_render(),initial))return 2;
    if(!same(async.get_for_logic(field),expected))return 3;
    async.start(field,changed);
    page.heights[11]-=3; // An edit through an existing mutable reference invalidates the job.
    expected.hydrology.rebuild_after_terrain_edit(field,changed);
    expected.water=WaterGeographySnapshot::build(field,expected.hydrology.snapshot());
    if(!same(async.get_for_logic(field),expected))return 4;
    async.start(field,changed);
    async.invalidate();
    page.heights[12]+=7;
    const auto count=async.publication();
    if(!same(async.get_for_logic(field),expected)||async.publication()!=count)return 5;
    async.start(field,changed);
    page.heights[13]+=9;
    async.start(field,changed);
    expected.hydrology.rebuild_after_terrain_edit(field,changed);
    expected.water=WaterGeographySnapshot::build(field,expected.hydrology.snapshot());
    if(!same(async.get_for_logic(field),expected))return 6;
    const auto checksum=field.water_input_checksum();
    page.authored_flags.push_back(1);
    if(field.water_input_checksum()==checksum)return 7;
    async.start(field,changed);
    page.heights[14]-=4;
    expected.hydrology.rebuild_after_terrain_edit(field,changed);
    expected.water=WaterGeographySnapshot::build(field,expected.hydrology.snapshot());
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while (!async.poll(field)) {
        if (std::chrono::steady_clock::now()>deadline) return 8;
        std::this_thread::yield();
    }
    if (!same(async.get_for_render(),expected)) return 9;
    return 0;
}
