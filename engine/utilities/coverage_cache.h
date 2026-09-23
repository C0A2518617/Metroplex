#pragma once
#include "engine/building/parcel_building.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace metroplex::utilities {
// Exact topology comparison deliberately excludes demands and solver results.
// A load can reuse IDs and generation counters, so counters alone are unsafe.
struct CoverageTopologyKey {
    std::vector<std::uint64_t> words;
    void integer(std::uint64_t value) { words.push_back(value); }
    void real(double value) { integer(std::bit_cast<std::uint64_t>(value)); }
    template<class Nodes,class Edges> void network(Nodes nodes,Edges edges) {
        integer(nodes.size());
        for(const auto& node:nodes) {integer(node.id);real(node.x);real(node.z);}
        integer(edges.size());
        for(const auto& edge:edges) {
            integer(edge.id);integer(edge.from);integer(edge.to);real(edge.capacity);
            integer(edge.bidirectional);integer(edge.enabled);
        }
    }
    bool operator==(const CoverageTopologyKey&) const = default;
};

class CoverageParcelIndex {
public:
    struct Entry {
        building::ParcelFootprint footprint;
        std::uint32_t chunk = 0;
        double extent_x = 0, extent_z = 0;
        bool conductive = false;
    };
    bool refresh(std::span<const building::ParcelRecord> parcels,
        std::optional<std::uint64_t> revision) {
        if(valid_ && revision && revision_==revision) return false;
        CoverageTopologyKey key;
        key.integer(parcels.size());
        for(const auto& parcel:parcels) {
            const auto& p=parcel.footprint;
            key.real(p.center_x);key.real(p.center_z);key.real(p.width);key.real(p.depth);key.real(p.rotation);
            key.integer(parcel.chunk_index);key.integer(conducts(parcel));
        }
        revision_=revision;
        if(valid_ && key==key_) return false;
        key_=std::move(key);valid_=true;entries_.clear();buckets_.clear();overflow_.clear();
        for(const auto& parcel:parcels) {
            const auto& p=parcel.footprint;
            const double c=std::abs(std::cos(p.rotation)),s=std::abs(std::sin(p.rotation));
            Entry entry{p,parcel.chunk_index,(c*p.width+s*p.depth)*.5,
                (s*p.width+c*p.depth)*.5,conducts(parcel)};
            const bool finite=std::isfinite(p.center_x)&&std::isfinite(p.center_z)&&
                std::isfinite(p.width)&&std::isfinite(p.depth)&&std::isfinite(p.rotation)&&
                p.width>=0&&p.depth>=0&&std::isfinite(entry.extent_x)&&std::isfinite(entry.extent_z);
            entry.conductive=entry.conductive&&finite;
            const auto index=entries_.size();entries_.push_back(entry);
            const auto minx=cell(p.center_x-entry.extent_x),maxx=cell(p.center_x+entry.extent_x);
            const auto minz=cell(p.center_z-entry.extent_z),maxz=cell(p.center_z+entry.extent_z);
            if(!finite||!minx||!maxx||!minz||!maxz||
                (static_cast<double>(*maxx)-static_cast<double>(*minx)+1.)*
                (static_cast<double>(*maxz)-static_cast<double>(*minz)+1.)>4096.) {
                overflow_.push_back(index);continue;
            }
            for(auto z=*minz;z<=*maxz;++z) for(auto x=*minx;x<=*maxx;++x)
                buckets_[{x,z}].push_back(index);
        }
        return true;
    }
    void clear() {valid_=false;revision_.reset();key_.words.clear();entries_.clear();buckets_.clear();overflow_.clear();}
    const std::vector<Entry>& entries() const {return entries_;}
    std::vector<std::size_t> segment_candidates(double ax,double az,double bx,double bz,double radius) const {
        if(!std::isfinite(ax)||!std::isfinite(az)||!std::isfinite(bx)||!std::isfinite(bz)||
            !std::isfinite(radius)||radius<0)return all_candidates();
        // The exact predicate expands both local OBB axes, so its world-axis
        // envelope grows by up to sqrt(2)*radius at 45 degrees.
        const double margin=radius*1.4142135623730952;
        return candidates(std::min(ax,bx)-margin,std::min(az,bz)-margin,
            std::max(ax,bx)+margin,std::max(az,bz)+margin);
    }
    std::vector<std::size_t> candidates(double minx,double minz,double maxx,double maxz) const {
        std::vector<std::size_t> result=overflow_;
        const auto x0=cell(minx),x1=cell(maxx),z0=cell(minz),z1=cell(maxz);
        if(!x0||!x1||!z0||!z1||minx>maxx||minz>maxz)return all_candidates();
        // Long diagonal corridors should not enumerate a mostly empty rectangle.
        if((static_cast<double>(*x1)-static_cast<double>(*x0)+1.)*
            (static_cast<double>(*z1)-static_cast<double>(*z0)+1.)>buckets_.size()*2.) {
            for(const auto& [key,indices]:buckets_) if(key.first>=*x0&&key.first<=*x1&&key.second>=*z0&&key.second<=*z1)
                result.insert(result.end(),indices.begin(),indices.end());
        } else for(auto z=*z0;z<=*z1;++z) for(auto x=*x0;x<=*x1;++x) {
            const auto found=buckets_.find({x,z});
            if(found!=buckets_.end())result.insert(result.end(),found->second.begin(),found->second.end());
        }
        std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());
        return result;
    }
private:
    static bool conducts(const building::ParcelRecord& p) {
        return p.building.id!=0 && p.development_state!=building::ParcelDevelopmentState::Vacant &&
            p.development_state!=building::ParcelDevelopmentState::Demolished;
    }
    static std::optional<std::int64_t> cell(double value) {
        const double coordinate=std::floor(value/32.);
        // Keep conversion, differences and loop increments far from int64
        // limits. More distant coordinates use the exact fallback candidates.
        if(!std::isfinite(coordinate)||coordinate < -1.e12||coordinate > 1.e12)return {};
        return static_cast<std::int64_t>(coordinate);
    }
    std::vector<std::size_t> all_candidates() const {
        std::vector<std::size_t> result(entries_.size());
        for(std::size_t i=0;i<result.size();++i)result[i]=i;
        return result;
    }
    bool valid_=false;
    std::optional<std::uint64_t> revision_;
    CoverageTopologyKey key_;
    std::vector<Entry> entries_;
    std::vector<std::size_t> overflow_;
    std::map<std::pair<std::int64_t,std::int64_t>,std::vector<std::size_t>> buckets_;
};
}
