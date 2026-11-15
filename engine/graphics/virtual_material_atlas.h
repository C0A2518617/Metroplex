#pragma once
#include "engine/graphics/virtual_material_cache.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>
#include <utility>
#include <unordered_map>

namespace metroplex::graphics::virtual_material_atlas {
struct Layout {
    static constexpr unsigned interior=256,gutter=32,extent=320,mips=3;
    static constexpr std::array<double,3> metres{16,32,64};
    // All levels share physical slices; metadata already stores absolute slot + 1.
    // Capacity-isolation candidate: 256 shared slices bound packed texture storage
    // to 412,876,800 bytes; excess requests retain the original-material fallback.
    static constexpr unsigned slot_count=256,metadata_extent=64;
    static constexpr double filter_radius(unsigned level) noexcept {
        return double(gutter)*metres[level]/interior;
    }
    static constexpr std::uint64_t allocation_bytes=16ULL*slot_count*(320ULL*320+160ULL*160+80ULL*80);
};
inline double bounds_epsilon(virtual_material_cache::BoundsXZ b) noexcept {
    return std::max(.01,4.*std::numeric_limits<float>::epsilon()*
        std::max({std::abs(b.min_x),std::abs(b.max_x),std::abs(b.min_z),std::abs(b.max_z)}));
}
inline bool valid_base(double base) noexcept {
    if(!std::isfinite(base) || base<.5 || base>1024.)return false;
    int exponent=0;return std::frexp(base,&exponent)==.5;
}
inline double select_base(double camera_height,double current=16.) noexcept {
    if(!valid_base(current))current=16.;
    if(!std::isfinite(camera_height) || camera_height<=0.)return current;
    const double target=camera_height*(16./145.);
    if(target>=current*.65 && target<=current*1.55)return current;
    // Prefer the largest power of two within the existing density tolerance.
    // This selects 4/16/128 m at heights 30/145/1800; per-range proof remains authoritative.
    const double exponent=std::clamp(std::floor(std::log2(target*1.25)),-1.,10.);
    return std::exp2(exponent);
}
struct Tile { int x=0,z=0; unsigned level=0; bool operator==(const Tile&) const = default; };
struct TileHash {
    std::size_t operator()(Tile tile) const noexcept {
        std::uint64_t value=(std::uint64_t(static_cast<std::uint32_t>(tile.x))<<32U) |
            static_cast<std::uint32_t>(tile.z);
        value^=std::uint64_t(tile.level)*0x9e3779b97f4a7c15ULL;
        value=(value^(value>>30U))*0xbf58476d1ce4e5b9ULL;
        value=(value^(value>>27U))*0x94d049bb133111ebULL;
        return static_cast<std::size_t>(value^(value>>31U));
    }
};
struct Slot { Tile tile{}; bool assigned=false,ready=false; std::vector<std::uint64_t> geometry_key; };
struct TileRequest { Tile tile{}; double priority=0; };
class Atlas {
public:
    Atlas() {lookup_.max_load_factor(.5F);lookup_.reserve(Layout::slot_count);}
    // Identity is mutated only by plan/set_base; readers may inspect slots.
    std::array<Slot,Layout::slot_count> slots{};
    double base_metres() const noexcept {return base_metres_;}
    double metres(unsigned level) const noexcept {return level<3 ? base_metres_*double(1U<<level) : 0.;}
    double filter_radius(unsigned level) const noexcept {return metres(level)*Layout::gutter/Layout::interior;}
    bool set_base(double base) {
        if(!valid_base(base) || base==base_metres_)return false;
        for(auto& slot:slots)slot=Slot{};
        lookup_.clear();base_metres_=base;return true;
    }
    std::optional<std::size_t> find(Tile t) const noexcept {
        if(t.level>=3)return std::nullopt;
        const auto found=lookup_.find(t);
        if(found==lookup_.end())return std::nullopt;
        return found->second;
    }
    std::vector<std::size_t> plan(std::span<const TileRequest> requests,unsigned max_fills=2) {
        std::array<bool,Layout::slot_count> selected{};
        std::vector<Tile> unique;
        for(const auto& r:requests) {
            if(r.tile.level>=3 || unique.size()>=Layout::slot_count ||
                std::find(unique.begin(),unique.end(),r.tile)!=unique.end())continue;
            unique.push_back(r.tile);
        }
        // Protect every retained request before assigning any new tile, including
        // requests later in priority order or at a different level.
        for(const auto& tile:unique)if(const auto i=find(tile))selected[*i]=true;
        for(const auto& tile:unique) {
            if(find(tile))continue;
            constexpr unsigned begin=0,end=Layout::slot_count;
            unsigned index=begin;
            while(index<end && (selected[index] || slots[index].assigned))++index;
            if(index==end) { index=begin;while(index<end && selected[index])++index; }
            if(index==end)continue;
            // Insert first: allocation failure cannot leave a published new
            // identity without its index. Exact Tile equality resolves collisions.
            lookup_.emplace(tile,index);
            if(slots[index].assigned)lookup_.erase(slots[index].tile);
            slots[index]=Slot{tile,true,false,{}}; selected[index]=true;
        }
        std::vector<std::size_t> fills;
        for(const auto& tile:unique) {
            if(fills.size()>=max_fills)break;
            const auto i=find(tile);
            if(i && !slots[*i].ready)fills.push_back(*i);
        }
        return fills;
    }
    void invalidate(std::size_t i) { if(i<slots.size()) { slots[i].ready=false;slots[i].geometry_key.clear(); } }
    void publish(std::size_t i,std::vector<std::uint64_t> key) {
        if(i<slots.size() && slots[i].assigned) {slots[i].geometry_key=std::move(key);slots[i].ready=true;}
    }
    static std::optional<int> coordinate(double v,unsigned level,double base) noexcept {
        if(level>=3 || !std::isfinite(v) || !valid_base(base))return std::nullopt;
        const double c=std::floor(v/(base*double(1U<<level)));
        if(c<double(std::numeric_limits<int>::min()) || c>double(std::numeric_limits<int>::max()))return std::nullopt;
        return static_cast<int>(c);
    }
    bool in_metadata_window(virtual_material_cache::BoundsXZ b,unsigned level,double camera_x,double camera_z) const noexcept {
        const auto x0=coordinate(b.min_x,level,base_metres_),x1=coordinate(b.max_x,level,base_metres_),
            z0=coordinate(b.min_z,level,base_metres_),z1=coordinate(b.max_z,level,base_metres_),
            cx=coordinate(camera_x,level,base_metres_),cz=coordinate(camera_z,level,base_metres_);
        if(!x0 || !x1 || !z0 || !z1 || !cx || !cz || *x0>*x1 || *z0>*z1)return false;
        return std::int64_t(*x0)>=std::int64_t(*cx)-32 && std::int64_t(*x1)<std::int64_t(*cx)+32 &&
            std::int64_t(*z0)>=std::int64_t(*cz)-32 && std::int64_t(*z1)<std::int64_t(*cz)+32;
    }
    std::vector<std::uint32_t> metadata(unsigned level,double camera_x,double camera_z) const {
        std::vector<std::uint32_t> out(Layout::metadata_extent*Layout::metadata_extent,0U);
        const auto x=coordinate(camera_x,level,base_metres_),z=coordinate(camera_z,level,base_metres_);
        if(!x || !z)return out;
        for(unsigned i=0;i<Layout::slot_count;++i) {
            const auto& s=slots[i];if(!s.assigned || !s.ready || s.tile.level!=level)continue;
            const auto dx=std::int64_t(s.tile.x)-*x+32,dz=std::int64_t(s.tile.z)-*z+32;
            if(dx>=0 && dx<64 && dz>=0 && dz<64)out[std::size_t(dz)*64+std::size_t(dx)]=i+1;
        }
        return out;
    }
    bool ready_level(virtual_material_cache::BoundsXZ b,unsigned level) const noexcept {
        if(b.min_x>b.max_x || b.min_z>b.max_z)return false;
        const auto x0=coordinate(b.min_x,level,base_metres_),x1=coordinate(b.max_x,level,base_metres_),
            z0=coordinate(b.min_z,level,base_metres_),z1=coordinate(b.max_z,level,base_metres_);
        if(!x0 || !x1 || !z0 || !z1)return false;
        const auto w=std::int64_t(*x1)-*x0+1,h=std::int64_t(*z1)-*z0+1;
        if(w<=0 || h<=0 || w>64 || h>64 || w*h>4096)return false;
        for(std::int64_t z=*z0;z<=*z1;++z)for(std::int64_t x=*x0;x<=*x1;++x) {
            const auto i=find(Tile{int(x),int(z),level});
            if(!i || !slots[*i].ready)return false;
        }
        return true;
    }
private:
    std::unordered_map<Tile,std::size_t,TileHash> lookup_;
    double base_metres_=16.;
};
}
