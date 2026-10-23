#include "engine/graphics/near_grass_surface_mask.h"

#include <iostream>
#include <stdexcept>

namespace {
using namespace metroplex;
void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
void quad(graphics::RoadRenderMesh& mesh,double x,double z,double y,double width,double depth,
    std::uint32_t texture,double rotation=0.) {
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    for(const auto& p:graphics::parcel_ground::corners({x,z,width,depth,rotation})) {
        graphics::RoadRenderVertex vertex{};
        vertex.position[0]=static_cast<float>(p[0]); vertex.position[1]=static_cast<float>(y);
        vertex.position[2]=static_cast<float>(p[1]);
        vertex.color[0]=.45F; vertex.color[1]=.46F; vertex.color[2]=.44F; vertex.color[3]=1.F;
        vertex.asset_material=texture ? graphics::parcel_life_ground_material_marker|texture : 0U;
        mesh.vertices.push_back(vertex); mesh.structural_values.push_back(254U);
    }
    mesh.indices.insert(mesh.indices.end(),{first,first+1U,first+2U,first,first+2U,first+3U});
}
}

int main() {
    try {
        using namespace metroplex;
        graphics::RoadRenderMesh landscape;
        quad(landscape,0,0,0,16,16,graphics::parcel_life_ground_asphalt_texture);
        quad(landscape,25,0,0,12,8,graphics::parcel_life_ground_concrete_texture,.6);
        quad(landscape,0,30,0,8,8,graphics::parcel_life_ground_gravel_01_texture);
        quad(landscape,15,30,0,8,8,graphics::parcel_life_ground_gravel_02_texture);
        quad(landscape,30,30,0,8,8,graphics::parcel_life_ground_weedy_soil_texture);
        quad(landscape,45,30,0,8,8,graphics::parcel_life_ground_compacted_earth_texture);
        quad(landscape,1000,1000,0,8,8,graphics::parcel_life_ground_concrete_texture);
        graphics::NearGrassSurfaceMask surfaces;
        surfaces.rebuild(landscape);
        require(surfaces.contains(0,0) && surfaces.contains(-8,0) && surfaces.contains(8,8),
            "asphalt interior, shared triangle diagonal and exact outer borders are blocked");
        require(!surfaces.contains(8.1,8.1) && !surfaces.contains(-8.1,0),"outside triangle stays plantable");
        require(surfaces.contains(25,0) && !surfaces.contains(31,4),"rotated paving uses actual triangles, not bounding rectangle");
        require(surfaces.contains(0,30) && surfaces.contains(15,30),"both hard gravel materials are blocked");
        require(!surfaces.contains(30,30) && !surfaces.contains(45,30),"meadow, weeds and soil remain plantable");
        const auto nearby=surfaces.local(0,0,60);
        require(nearby.triangle_count()<surfaces.triangle_count() && !nearby.contains(1000,1000),
            "local disk omits distant triangle storage and queries");
        require(nearby.contains(25,0) && !nearby.contains(30,30),"local index preserves material distinctions");

        // A raised planted bed overlays the concrete public base. The top
        // ground material wins, preserving vegetation within an actual lawn.
        quad(landscape,0,0,.08,4,4,graphics::parcel_life_ground_weedy_soil_texture);
        surfaces.rebuild(landscape);
        require(!surfaces.contains(0,0) && surfaces.contains(3,0),"visible meadow overrides underlying concrete/asphalt");
        quad(landscape,0,0,.12,1,4,graphics::parcel_life_ground_concrete_texture);
        surfaces.rebuild(landscape);
        require(surfaces.contains(0,0) && !surfaces.contains(1,0),"paved path above meadow is excluded precisely");

        graphics::RoadRenderMesh old_paths;
        quad(old_paths,0,0,.12,5,5,0U);
        quad(old_paths,10,0,2.,5,5,0U);
        surfaces.rebuild(old_paths,[](double,double){return 0.;});
        require(surfaces.contains(0,0) && !surfaces.contains(10,0),"plain grey park paths are blocked without turning furniture roofs into ground");
        surfaces.rebuild(old_paths);
        require(!surfaces.contains(0,0),"untagged objects need a ground-height proof");

        graphics::NearGrassSurfaceMask property;
        const auto boundary=graphics::parcel_ground::corners({-20,-20,12,8,.7});
        property.reserve_polygon(boundary);
        require(property.contains(-20,-20) && !property.contains(-13,-15),"actual extended private polygon is respected");
        const auto property_local=property.local(-20,-20,12);
        require(property_local.contains(-20,-20),"reserved property polygons retain exclusion in local index");
        graphics::NearGrassSurfaceMask large;
        large.reserve_polygon(graphics::parcel_ground::corners({0,0,1.0e8,1.0e8,0}));
        require(large.triangle_count()==2U && large.contains(0,0) && large.local(0,0,80).contains(0,0),
            "oversized valid surfaces use a bounded fallback without losing exclusion");
        require(large.local(0,0,1.0e30).triangle_count()==0U && !large.contains(1.0e30,0),
            "unbounded query radii and coordinates are rejected before integer conversion");
        large.reserve_polygon(graphics::parcel_ground::corners({0,0,1.0e30,1.0e30,0}));
        require(large.triangle_count()==2U,"invalid surface coordinates cannot allocate grid cells");
        std::cout<<"near_grass_surface_mask_tests passed\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<'\n';return 1;
    }
}
