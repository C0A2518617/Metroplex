#pragma once

#include "engine/assets/procgen/night_signage.h"
#include "engine/graphics/parcel_ground_plan.h"

namespace metroplex::graphics {

// Conservative clearance: a neighbouring parcel contains its entire fitted
// building, so its boundary is a safe lower bound on the building-to-wall gap.
// Vacant parcels also remain obstacles. No live roads/catalog pointers are
// retained; every worker builds this small index from its immutable snapshot.
class NightSignExposureIndex {
    parcel_ground::Plan::Bins bins_;
    std::vector<building::ParcelRecord> parcels_;
    std::optional<std::uint64_t> revision_;
    bool valid_ = false;
public:
    void prepare(const building::ParcelBuildingSystem& system) {
        const auto revision=system.spatial_revision();
        if (revision && revision==revision_) return;
        revision_=revision;
        valid_=!system.parcels().empty();
        bins_.cells.clear();
        parcels_.assign(system.parcels().begin(),system.parcels().end());
        for (std::size_t i=0; i<parcels_.size(); ++i) {
            const auto& f=parcels_[i].footprint;
            if (!std::isfinite(f.center_x) || !std::isfinite(f.center_z) ||
                !std::isfinite(f.rotation) || !std::isfinite(f.width) || !std::isfinite(f.depth) ||
                std::abs(f.center_x)>1e9 || std::abs(f.center_z)>1e9 ||
                f.width<=0 || f.depth<=0 || f.width>2048 || f.depth>2048) {
                valid_=false; continue;
            }
            parcel_ground::Point lo{1e30,1e30},hi{-1e30,-1e30};
            for (const auto p:parcel_ground::corners(f)) for (unsigned a=0; a<2; ++a) {
                lo[a]=std::min(lo[a],p[a]); hi[a]=std::max(hi[a],p[a]);
            }
            bins_.add(lo,hi,i);
        }
    }

    [[nodiscard]] assets::procgen::NightSignSideExposure exposure(
        const building::ParcelRecord& parcel, const assets::AssetDocument& doc,
        float scale, float offset_x, float offset_z) const {
        if (!valid_ || !(scale>0.F) || !std::isfinite(scale)) return {};
        // Include all boxes (even accessories) and arrays in the facade span.
        // This deliberately overestimates the wall envelope at stepped corners.
        double x1=doc.growable.footprint_width*scale*.5;
        double z0=-doc.growable.footprint_depth*scale*.5, z1=-z0;
        for (const auto& o:doc.objects) {
            if (o.kind!=assets::AssetObjectKind::Box) continue;
            const double ax=static_cast<double>(o.array_count[0] ? o.array_count[0]-1U : 0U)*o.array_spacing[0];
            const double az=static_cast<double>(o.array_count[2] ? o.array_count[2]-1U : 0U)*o.array_spacing[2];
            const bool rotated=o.rotation_degrees[0]!=0.F || o.rotation_degrees[1]!=0.F || o.rotation_degrees[2]!=0.F;
            const double radius=.5*std::hypot(o.dimensions[0],o.dimensions[1],o.dimensions[2]);
            const double hx=rotated ? radius : o.dimensions[0]*.5;
            const double hz=rotated ? radius : o.dimensions[2]*.5;
            x1=std::max(x1,(o.position[0]+std::max(0.,ax)+hx)*scale);
            z0=std::min(z0,(o.position[2]+std::min(0.,az)-hz)*scale);
            z1=std::max(z1,(o.position[2]+std::max(0.,az)+hz)*scale);
        }
        if (!std::isfinite(x1) || !std::isfinite(z0) || !std::isfinite(z1) ||
            x1<=0 || x1>1024 || z0 < -1024 || z1>1024) return {};
        const auto fitted=building::fitted_building_occupancy_footprint(parcel.footprint,
            doc.growable.footprint_width,doc.growable.footprint_depth,scale,offset_x,offset_z);
        const double c=std::cos(fitted.rotation),s=std::sin(fitted.rotation);
        // Blades and their 15cm shell extend a little past the facade ends.
        z0-=.3; z1+=.3;
        double until=x1+8.; // only the first 3m (flat) / 1.5m (blade) matter
        const double radius=std::hypot(until,std::max(std::abs(z0),std::abs(z1)));
        for (const auto i:bins_.query({fitted.center_x,fitted.center_z},radius)) {
            if (parcels_[i].id==parcel.id) continue;
            auto polygon=parcel_ground::corners(parcels_[i].footprint);
            for (auto& p:polygon) {
                const double dx=p[0]-fitted.center_x,dz=p[1]-fitted.center_z;
                p={dx*c+dz*s,-dx*s+dz*c};
            }
            polygon=parcel_ground::clip(std::move(polygon),{0,-1},-z0);
            polygon=parcel_ground::clip(std::move(polygon),{0,1},z1);
            polygon=parcel_ground::clip(std::move(polygon),{-1,0},0);
            for (const auto p:polygon) until=std::min(until,p[0]);
        }
        // Round toward the wall so float conversion cannot open a marginal gap.
        const float rounded=static_cast<float>(until);
        return {rounded>until ? std::nextafter(rounded,-std::numeric_limits<float>::infinity()) : rounded,true};
    }
};

inline NightSignExposureIndex& night_sign_exposure_index(const building::ParcelBuildingSystem& system) {
    thread_local NightSignExposureIndex index;
    index.prepare(system);
    return index;
}
} // namespace metroplex::graphics
