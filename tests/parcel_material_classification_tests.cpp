#include "shaders/parcel_material.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/parcel_life_dressing.h"
using namespace metroplex::graphics;
int main() {
    for(const auto tag:{21U,29U,30U,254U})for(const auto texture:{1U,3U,40U,41U,42U,43U}) {
        const auto material=parcel_life_ground_material_marker|parcel_life_ground_patch_uv_marker|texture;
        if(!is_parcel_ground_surface(tag,0,material)||is_authored_clear_glazing(tag,0,material))return 1;
        if(is_parcel_ground_surface(tag,1,material)||is_authored_clear_glazing(tag,1,material))return 2;
    }
    for(const auto tag:{29U,254U}) {
        const auto pane=clear_glazing_material_marker|2U|(128U<<8U);
        if(!is_authored_clear_glazing(tag,0,pane)||is_parcel_ground_surface(tag,0,pane))return 3;
    }
    if(is_authored_clear_glazing(50,0,clear_glazing_material_marker))return 4;
    if(is_parcel_ground_surface(254,0,optional_city_prop_material_marker)||is_authored_clear_glazing(254,0,optional_city_prop_material_marker))return 5;
    // Authored material alpha flags (bits0/1), every 8-bit cutoff, and
    // existing high lighting/storefront/foliage fields cannot mean small prop.
    for(unsigned cutoff=0;cutoff<256;++cutoff)for(unsigned alpha=0;alpha<4;++alpha) {
        const auto base=(cutoff<<8U)|alpha;
        for(const auto existing:{0U,0xffc00000U,architectural_lighting_material_marker,
            public_glazing_material_marker|architectural_lighting_material_marker,
            clear_glazing_material_marker,storefront_glazing_material_marker|storefront_glazing_family_mask}) {
            if(is_optional_city_prop(254,0,base|existing))return 6;
        }
    }
    if(!is_optional_city_prop(254,0,optional_city_prop_material_marker))return 7;
    if(is_optional_city_prop(254,1,optional_city_prop_material_marker)||
       is_optional_city_prop(50,0,optional_city_prop_material_marker))return 8;
    return 0;
}
