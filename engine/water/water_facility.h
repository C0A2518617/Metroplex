#pragma once
#include "engine/ui/player_ui.h"
#include "engine/terrain/water_geography.h"
#include <cmath>
#include <limits>

namespace metroplex::water {
inline bool shore_facility(ui::UtilityFacilityKind k) {return k==ui::UtilityFacilityKind::WaterIntakePump || k==ui::UtilityFacilityKind::SewageOutfall;}
inline bool ground_facility(ui::UtilityFacilityKind k) {return k==ui::UtilityFacilityKind::WellPump || k==ui::UtilityFacilityKind::SewageLiftStation;}
inline bool water_facility(ui::UtilityFacilityKind k) {return ui::is_water_tower(k) || k==ui::UtilityFacilityKind::WaterPlant || k==ui::UtilityFacilityKind::WaterIntakePump || k==ui::UtilityFacilityKind::WellPump;}
inline bool sewage_facility(ui::UtilityFacilityKind k) {return ui::is_sewage_plant(k) || k==ui::UtilityFacilityKind::SewageOutfall || k==ui::UtilityFacilityKind::SewageLiftStation;}
template<class Facilities>
double sewage_pipe_cost_factor(ui::UtilityNetworkKind network,double ax,double az,double bx,double bz,const Facilities& facilities) {
    if(network!=ui::UtilityNetworkKind::Sewage)return 1.0;
    for(const auto& f:facilities) if(f.kind==ui::UtilityFacilityKind::SewageLiftStation &&
        std::hypot(f.x-(ax+bx)*.5,f.z-(az+bz)*.5)<=100.0)return .75;
    return 1.0;
}
struct FacilitySite {bool valid=true;const char* reason="";double rotation=0,water_x=0,water_z=0;};
// Shore distance is measured from the front edge of the dry building lot.
template<class Wet>
FacilitySite facility_site(ui::UtilityFacilityKind kind,double x,double z,double width,double depth,double rotation,bool groundwater,Wet wet) {
    FacilitySite result{true,"",rotation,x,z};
    if(!shore_facility(kind)&&!ground_facility(kind))return result;
    const auto fail=[&](const char* reason){result.valid=false;result.reason=reason;return result;};
    if(wet(x,z))return fail("WaterSiteSubmerged");
    double nearest=std::numeric_limits<double>::infinity();
    for(int r=1;r<=60 && !std::isfinite(nearest);++r) for(int a=0;a<64;++a) {
        const double angle=a*6.283185307179586/64,wx=x+std::sin(angle)*r,wz=z+std::cos(angle)*r;
        if(wet(wx,wz)) {
            double low=r-1.0,high=r;
            for(int i=0;i<12;++i) {const double mid=(low+high)*.5;
                if(wet(x+std::sin(angle)*mid,z+std::cos(angle)*mid))high=mid;else low=mid;}
            if(high<nearest) {nearest=high;result.water_x=x+std::sin(angle)*high;result.water_z=z+std::cos(angle)*high;}
        }
    }
    if(shore_facility(kind)) {
        if(nearest-depth*.5>10.0 || !std::isfinite(nearest))return fail("WaterSiteShoreRequired");
        // The shared render/placement convention rotates local +Z toward -X.
        result.rotation=std::atan2(x-result.water_x,result.water_z-z);
    } else {
        if(nearest<30.0+std::hypot(width,depth)*.5)return fail("WaterSiteInlandRequired");
        if(kind==ui::UtilityFacilityKind::WellPump&&!groundwater)return fail("WaterSiteNoGroundwater");
    }
    const auto s=std::sin(result.rotation),c=std::cos(result.rotation);
    for(double dz=-depth*.5;dz<=depth*.5+.01;dz+=1)for(double dx=-width*.5;dx<=width*.5+.01;dx+=1)
        if(wet(x+dx*c-dz*s,z+dx*s+dz*c))return fail("WaterSiteSubmerged");
    return result;
}
inline bool groundwater_available(const terrain::TerrainHeightfield& terrain,double x,double z) {
    const auto height=terrain.sample_render_height(x,z);
    return height>=terrain.config().water_level && height<terrain.config().water_level+80;
}
inline FacilitySite facility_site(ui::UtilityFacilityKind kind,double x,double z,double width,double depth,double rotation,
    const terrain::TerrainHeightfield& terrain,const terrain::HydrologySnapshot& hydro) {
    const double spacing=terrain.config().sample_spacing;
    return facility_site(kind,x,z,width,depth,rotation,groundwater_available(terrain,x,z),[&](double wx,double wz){
        const auto gx=static_cast<std::int64_t>(std::floor(wx/spacing)),gz=static_cast<std::int64_t>(std::floor(wz/spacing));
        const auto* cell=hydro.find(gx,gz);
        return terrain::classify_water_sample(terrain,wx,wz,terrain.sample_render_height(wx,wz),cell?cell->accumulation:0,
            terrain::water_accumulation_threshold(terrain.config().fixture,hydro.config()),gx).water;
    });
}
}
