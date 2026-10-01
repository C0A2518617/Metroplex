#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_edit.h"
#include <algorithm>
#include <iostream>
using namespace metroplex;
int main() {
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;
    config.resolution=33;config.water_level=-100;
    terrain::TerrainHeightfield field(config);field.update_residency(20,0,2);
    terrain::TerrainBrush slope;slope.operation=terrain::TerrainEditOperation::Slope;
    slope.center_x=0;slope.end_x=40;slope.target_height=-4;slope.end_height=4;
    slope.radius=20;slope.inner_radius=20;slope.strength=1;
    slope.falloff=terrain::TerrainBrushFalloff::Constant;
    if(!terrain::apply_terrain_brush(field,slope).success)return 1;
    transport::RoadNetworkSource roads;
    if(!roads.add_node({1,{0,0},{}})||!roads.add_node({2,{40,0},{}}))return 2;
    transport::RoadSourceSegment segment{1,1,2,transport::RoadProfile::Local};
    segment.elevation_mode=transport::RoadElevationMode::Fixed;segment.fixed_elevation=0;
    segment.linear_vertical_profile=true;segment.fixed_elevation_end=0;
    if(!roads.add_segment(segment))return 3;
    const auto mesh=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,&field,
        nullptr,graphics::CorridorRenderLod::Near);
    // The sampled 18.52..19.26m transition has 0.296m and 0.148m ends.
    // Both-end threshold culling used to leave this whole shoulder interval bare.
    bool transition=false;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        if(((a.road_flags>>graphics::road_render_element_shift)&0xffU)!=graphics::road_render_exposed_earth_element)continue;
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        const auto lo=std::min({a.position[0],b.position[0],c.position[0]});
        const auto hi=std::max({a.position[0],b.position[0],c.position[0]});
        transition=transition||(lo<18.8F&&hi>18.8F);
    }
    if(!transition) {std::cerr<<"earthwork daylight transition has a gap";return 4;}
    return 0;
}
