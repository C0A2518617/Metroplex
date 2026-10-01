#include "engine/graphics/disaster_water_mesh.h"
#include <limits>
int main() {
    using namespace metroplex::graphics;
    DisasterWaterMeshOptions options;options.front_radius=100;options.crest_height=4;
    const auto mesh=build_disaster_water_mesh(options);
    if(mesh.vertices.empty()||mesh.vertices.size()>options.maximum_vertices||mesh.structural_values.size()!=mesh.vertices.size())return 1;
    float highest=-100;std::array<bool,4> quadrants{};
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];highest=std::max(highest,v.position[1]);
        quadrants[(v.position[0]>=0?1U:0U)+(v.position[2]>=0?2U:0U)]=true;
        if(mesh.structural_values[i]!=20||v.road_profile!=0||v.road_coordinates[0]<0)return 2;
    }
    if(std::abs(highest-4)>1e-5F||!std::all_of(quadrants.begin(),quadrants.end(),[](bool value){return value;}))return 3;
    // A linear coast crosses individual triangles: wet portions remain, and
    // interpolated shoreline points lie on the terrain rather than under it.
    const auto coast=build_disaster_water_mesh(options,[](double x,double){return x*.1;});
    if(coast.vertices.empty()||coast.vertices.size()>=mesh.vertices.size())return 4;
    for(const auto& v:coast.vertices)if(v.position[1]+1e-5F<v.position[0]*.1F)return 5;
    if(!build_disaster_water_mesh(options,[](double,double){return 20.;}).vertices.empty())return 6;
    options.maximum_vertices=300;
    const auto coarse=build_disaster_water_mesh(options);
    if(coarse.vertices.empty()||coarse.vertices.size()>300)return 7;
    quadrants={};for(const auto& v:coarse.vertices)quadrants[(v.position[0]>=0?1U:0U)+(v.position[2]>=0?2U:0U)]=true;
    if(!std::all_of(quadrants.begin(),quadrants.end(),[](bool value){return value;}))return 8;
    options.front_radius=std::numeric_limits<double>::quiet_NaN();
    if(!build_disaster_water_mesh(options).vertices.empty())return 9;
    return 0;
}
