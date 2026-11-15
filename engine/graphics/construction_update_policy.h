#pragma once
#include "engine/graphics/async_parcel_dressing.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::graphics {
// Only independent updates may publish one body+ground pair at a time.
// Geography, fitted asset footprints, membership, construction/completion,
// fire and HDR ownership changes retain the whole-scene transaction.
inline std::uint64_t construction_layout_identity(const building::ParcelBuildingSystem& model,
    const ParcelDressingGroundSupport& support,std::uint64_t terrain_hash) {
    std::uint64_t hash=terrain_hash;
    const auto mix=[&](std::uint64_t value){hash=(hash^value)*1099511628211ULL;};
    mix(model.parcels().size());mix(model.buildings().size());mix(model.asset_bindings().size());
    for(const auto& parcel:model.parcels()) {
        mix(parcel.id);mix(parcel.generation);
        const auto& f=parcel.footprint;
        for(const double value:{f.center_x,f.center_z,f.width,f.depth,f.rotation})mix(std::bit_cast<std::uint64_t>(value));
    }
    for(const auto& entity:model.buildings()) {
        mix(entity.id);mix(entity.generation);mix(entity.parcel.id);mix(entity.parcel.generation);mix(entity.floor_count);
        mix(static_cast<unsigned>(entity.land_use));mix(entity.variation_seed);
        mix(entity.lifecycle==building::BuildingLifecycleState::UnderConstruction);
        mix(entity.lifecycle==building::BuildingLifecycleState::Demolished);
        mix(entity.condition<=0.0);
        // Conservatively keep any city with fire records on the old path.
        if(model.fire_state({entity.id,entity.generation}))return 0;
    }
    for(const auto& binding:model.asset_bindings()) {
        mix(binding.building_id);
        for(auto word:binding.revision.id.words)mix(word);
        mix(binding.revision.revision);
        for(const float value:{binding.scale,binding.offset_x,binding.offset_z})mix(std::bit_cast<std::uint32_t>(value));
        mix(static_cast<unsigned>(binding.surface_override));
    }
    mix(support.corridors.size());mix(support.reserved_surfaces.size());
    for(const auto& c:support.corridors)
        for(const double value:{c.from[0],c.from[1],c.to[0],c.to[1],c.half_width})mix(std::bit_cast<std::uint64_t>(value));
    for(const auto& polygon:support.reserved_surfaces) {
        mix(polygon.size());
        for(const auto& p:polygon)for(const double value:p)mix(std::bit_cast<std::uint64_t>(value));
    }
    return hash;
}

inline double construction_tile_distance(std::uint64_t key, double focus_x, double focus_z) noexcept {
    const auto x = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(key >> 32U));
    const auto z = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(key));
    const double dx = (static_cast<double>(x) + 0.5) * 128.0 - focus_x;
    const double dz = (static_cast<double>(z) + 0.5) * 128.0 - focus_z;
    const double distance = dx * dx + dz * dz;
    return std::isfinite(distance) ? distance : std::numeric_limits<double>::infinity();
}

template<class Entry>
std::vector<std::size_t> construction_spatial_groups(std::vector<Entry>& uploads,
    const std::unordered_map<std::uint64_t,std::uint64_t>& groups,
    double focus_x = 0.0, double focus_z = 0.0, bool prioritize_focus = false,
    const std::unordered_set<std::uint64_t>* initial_groups = nullptr) {
    std::stable_sort(uploads.begin(),uploads.end(),[&](const auto& a,const auto& b){
        const auto x=groups.find(a.first),y=groups.find(b.first);
        if (initial_groups) {
            const bool xp=x==groups.end() || initial_groups->contains(x->second);
            const bool yp=y==groups.end() || initial_groups->contains(y->second);
            if (xp!=yp) return xp;
        }
        if(x==groups.end() || y==groups.end()) {
            if (initial_groups) return x==groups.end() && y!=groups.end();
            return x!=groups.end() && y==groups.end();
        }
        if (x->second == y->second) return false;
        if (prioritize_focus) {
            const auto dx = construction_tile_distance(x->second,focus_x,focus_z);
            const auto dy = construction_tile_distance(y->second,focus_x,focus_z);
            if (dx != dy) return dx < dy;
        }
        return x->second<y->second;
    });
    std::vector<std::size_t> ends;
    for(std::size_t i=0;i<uploads.size();++i) {
        if(i+1U==uploads.size()) {ends.push_back(i+1U);break;}
        const auto a=groups.find(uploads[i].first),b=groups.find(uploads[i+1U].first);
        if ((a==groups.end()) != (b==groups.end()) ||
            (a!=groups.end() && b!=groups.end() && a->second!=b->second)) ends.push_back(i+1U);
    }
    return ends;
}
}
