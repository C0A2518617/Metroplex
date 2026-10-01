#include "engine/graphics/rooftop_equipment.h"
#include <cmath>
using namespace metroplex;
int main() {
    graphics::RoadRenderMesh mesh;building::ParcelRecord parcel;
    parcel.footprint={100,200,12,12,0};
    if(!graphics::append_rooftop_equipment_core(mesh,parcel,0,20,0,2,1,3,0x80008000U))return 1;
    if(mesh.vertices.size()!=24||mesh.indices.size()!=36)return 2;
    for(const auto& vertex:mesh.vertices) {
        if(((vertex.road_flags>>24U)&127U)!=graphics::rooftop_equipment_atlas_texture)return 3;
        if(graphics::is_optional_city_prop(254,vertex.road_profile,vertex.asset_material))return 4;
        if(vertex.position[0]<99||vertex.position[0]>101||vertex.position[1]<20||vertex.position[1]>21||
            vertex.position[2]<198.5F||vertex.position[2]>201.5F)return 5;
        // Atlas panels remain inside their mip-safe gutters.
        const auto u=vertex.road_coordinates[0],v=vertex.road_coordinates[1];
        if(u<=0||u>=1||v<=0||v>=.5F||std::abs(u-.5F)<.007F)return 6;
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& b=mesh.vertices[mesh.indices[i+1]].position;
        const auto& c=mesh.vertices[mesh.indices[i+2]].position;
        const float nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]);
        const float ny=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        const float nz=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
        if(nx*(a[0]-100)+ny*(a[1]-20.5F)+nz*(a[2]-200)<=0)return 7;
    }
    graphics::RoadRenderMesh door;
    if(!graphics::append_rooftop_equipment_core(door,parcel,0,20,0,2,1,3,0,true))return 8;
    for(const auto& vertex:door.vertices)
        if(vertex.road_coordinates[0]<=.5F||vertex.road_coordinates[1]<=.5F)return 9;
    // A band-specific request may change raised detail density, never the
    // permanent layout setting or another worker's global snapshot.
    const auto baseline=graphics::city_detail_tuning();
    const auto revision=graphics::city_detail_tuning_revision();
    {
        const graphics::CityDetailTuningScope near_scope(.7F);
        const auto near=graphics::city_detail_tuning();
        if(near.service_density!=baseline.service_density||near.optional_density!=.7F)return 10;
        {const graphics::CityDetailTuningScope inherited;
            if(graphics::city_detail_tuning().optional_density!=.7F)return 11;}
    }
    if(graphics::city_detail_tuning().optional_density!=baseline.optional_density ||
       graphics::city_detail_tuning_revision()!=revision)return 12;
    return 0;
}
