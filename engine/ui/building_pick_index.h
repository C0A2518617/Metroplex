#pragma once
#include "engine/building/parcel_building.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace metroplex::ui {
struct BuildingPickProxy {
    building::BuildingReference building;
    building::ParcelFootprint footprint;
    double height = 0;
};
// Exact oriented-box picking after a conservative BVH broad phase. Proxy
// comparison avoids terrain sampling/trigonometry/rebuilding for unchanged
// buildings, including changes to unrelated occupancy/finances.
class BuildingPickIndex {
    struct Entry {
        BuildingPickProxy proxy;
        double ground=0,cosine=1,sine=0;
        std::array<double,3> minimum{},maximum{};
    };
    struct Node {
        std::array<double,3> minimum{},maximum{};
        std::size_t first=0,count=0,left=0,right=0;
    };
    std::vector<Entry> entries_;
    std::vector<std::size_t> order_;
    std::vector<Node> nodes_;
    std::uint64_t terrain_revision_=0;
    bool valid_=false;
    static bool same(const BuildingPickProxy& a,const BuildingPickProxy& b) {
        return a.building.id==b.building.id&&a.building.generation==b.building.generation&&a.height==b.height&&
            a.footprint.center_x==b.footprint.center_x&&a.footprint.center_z==b.footprint.center_z&&
            a.footprint.width==b.footprint.width&&a.footprint.depth==b.footprint.depth&&a.footprint.rotation==b.footprint.rotation;
    }
    static std::optional<double> intersect(const double* origin,const double* direction,
        const std::array<double,3>& minimum,const std::array<double,3>& maximum,double nearest) {
        double enter=0,leave=nearest;
        for(unsigned axis=0;axis<3;++axis) {
            if(std::abs(direction[axis])<=1e-9) {
                if(origin[axis]<minimum[axis]||origin[axis]>maximum[axis])return {};
            } else {
                auto first=(minimum[axis]-origin[axis])/direction[axis];
                auto second=(maximum[axis]-origin[axis])/direction[axis];
                if(first>second)std::swap(first,second);
                enter=std::max(enter,first);leave=std::min(leave,second);
                if(leave<enter)return {};
            }
        }
        return enter;
    }
    std::size_t build(std::size_t first,std::size_t count) {
        Node node;node.first=first;node.count=count;
        node.minimum.fill(std::numeric_limits<double>::infinity());
        node.maximum.fill(-std::numeric_limits<double>::infinity());
        for(std::size_t i=first;i<first+count;++i)for(unsigned axis=0;axis<3;++axis) {
            node.minimum[axis]=std::min(node.minimum[axis],entries_[order_[i]].minimum[axis]);
            node.maximum[axis]=std::max(node.maximum[axis],entries_[order_[i]].maximum[axis]);
        }
        const auto index=nodes_.size();nodes_.push_back(node);
        if(count>8) {
            const unsigned axis=node.maximum[0]-node.minimum[0]>=node.maximum[2]-node.minimum[2]?0:2;
            const auto middle=first+count/2;
            std::nth_element(order_.begin()+first,order_.begin()+middle,order_.begin()+first+count,[&](auto a,auto b) {
                return entries_[a].minimum[axis]+entries_[a].maximum[axis]<entries_[b].minimum[axis]+entries_[b].maximum[axis];
            });
            const auto left=build(first,count/2),right=build(middle,count-count/2);
            nodes_[index].left=left;nodes_[index].right=right;nodes_[index].count=0;
        }
        return index;
    }
    void visit(std::size_t node_index,const double* origin,const double* direction,double& nearest,
        std::size_t& winner) const {
        const auto& node=nodes_[node_index];
        if(!intersect(origin,direction,node.minimum,node.maximum,nearest))return;
        if(!node.count) {visit(node.left,origin,direction,nearest,winner);visit(node.right,origin,direction,nearest,winner);return;}
        for(std::size_t i=node.first;i<node.first+node.count;++i) {
            const auto index=order_[i];const auto& entry=entries_[index];const auto& f=entry.proxy.footprint;
            const double dx=origin[0]-f.center_x,dz=origin[2]-f.center_z;
            const double local_origin[]{dx*entry.cosine+dz*entry.sine,origin[1],-dx*entry.sine+dz*entry.cosine};
            const double local_direction[]{direction[0]*entry.cosine+direction[2]*entry.sine,direction[1],
                -direction[0]*entry.sine+direction[2]*entry.cosine};
            const auto hit=intersect(local_origin,local_direction,{-f.width*.5,entry.ground,-f.depth*.5},
                {f.width*.5,entry.ground+entry.proxy.height,f.depth*.5},nearest);
            if(hit&&(*hit<nearest||(*hit==nearest&&index<winner))){nearest=*hit;winner=index;}
        }
    }
public:
    template<class GroundSampler>
    bool update(std::span<const BuildingPickProxy> proxies,std::uint64_t terrain_revision,GroundSampler&& ground) {
        bool changed=!valid_||entries_.size()!=proxies.size();
        const bool terrain_changed=!valid_||terrain_revision_!=terrain_revision;
        const auto old_size=entries_.size();entries_.resize(proxies.size());
        for(std::size_t i=0;i<proxies.size();++i) {
            auto& entry=entries_[i];if(!terrain_changed&&i<old_size&&same(entry.proxy,proxies[i]))continue;
            changed=true;entry.proxy=proxies[i];const auto& f=entry.proxy.footprint;
            entry.ground=ground(f.center_x,f.center_z);entry.cosine=std::cos(f.rotation);entry.sine=std::sin(f.rotation);
            const auto x=std::abs(entry.cosine)*f.width*.5+std::abs(entry.sine)*f.depth*.5;
            const auto z=std::abs(entry.sine)*f.width*.5+std::abs(entry.cosine)*f.depth*.5;
            entry.minimum={f.center_x-x,entry.ground,f.center_z-z};entry.maximum={f.center_x+x,entry.ground+entry.proxy.height,f.center_z+z};
        }
        if(changed) {nodes_.clear();order_.resize(proxies.size());for(std::size_t i=0;i<order_.size();++i)order_[i]=i;if(!order_.empty())build(0,order_.size());}
        terrain_revision_=terrain_revision;valid_=true;return changed;
    }
    [[nodiscard]] std::optional<building::BuildingReference> pick(const double* origin,const double* direction) const {
        for(unsigned i=0;i<3;++i)if(!std::isfinite(origin[i])||!std::isfinite(direction[i]))return {};
        auto nearest=std::numeric_limits<double>::infinity();auto winner=std::numeric_limits<std::size_t>::max();
        if(!nodes_.empty())visit(0,origin,direction,nearest,winner);
        return winner<entries_.size()?std::optional(entries_[winner].proxy.building):std::nullopt;
    }
};
// The legacy parcel fallback returns the first overlapping parcel in source
// order. A vertical ray gives every hit equal depth, preserving that tie rule.
class ParcelPickIndex {
    BuildingPickIndex index_;
    std::vector<BuildingPickProxy> proxies_;
    std::optional<std::uint64_t> revision_;
public:
    void update(std::span<const building::ParcelRecord> parcels,std::optional<std::uint64_t> revision) {
        if(revision&&revision_==revision)return;
        proxies_.clear();proxies_.reserve(parcels.size());
        for(const auto& parcel:parcels) {
            auto footprint=parcel.footprint;footprint.width+=.7;footprint.depth+=.7;
            proxies_.push_back({{parcel.id,parcel.generation},footprint,2});
        }
        index_.update(proxies_,0,[](double,double){return -1.;});revision_=revision;
    }
    [[nodiscard]] std::optional<building::ParcelReference> pick(double x,double z) const {
        const double origin[]{x,2,z},direction[]{0,-1,0};const auto result=index_.pick(origin,direction);
        return result?std::optional(building::ParcelReference{result->id,result->generation}):std::nullopt;
    }
};
}
