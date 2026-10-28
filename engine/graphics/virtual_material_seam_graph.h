#pragma once
#include "engine/graphics/virtual_material_coverage.h"
#include <bit>
#include <limits>
#include <memory>
#include <span>

namespace metroplex::graphics::virtual_material_cache {
struct SeamGraphOwner {
    std::shared_ptr<const Coverage> coverage;
    BoundsXZ bounds{};
    unsigned priority=0;
};
class SeamGraphCache {
public:
    const std::vector<std::array<int,4>>& neighbours() const noexcept {return neighbours_;}
    void clear() noexcept {owners_.clear();neighbours_.clear();valid_=false;}
    bool update(std::span<const SeamGraphOwner> current) {
        const auto same=[](const SeamGraphOwner& a,const SeamGraphOwner& b) {
            const auto bits=[](double value){return std::bit_cast<std::uint64_t>(value);};
            return a.coverage.get()==b.coverage.get() && a.priority==b.priority &&
                bits(a.bounds.min_x)==bits(b.bounds.min_x) && bits(a.bounds.min_z)==bits(b.bounds.min_z) &&
                bits(a.bounds.max_x)==bits(b.bounds.max_x) && bits(a.bounds.max_z)==bits(b.bounds.max_z);
        };
        if(valid_ && current.size()==owners_.size() && std::equal(current.begin(),current.end(),owners_.begin(),same))return false;
        // Retaining this immutable generation prevents pointer-reuse aliases.
        std::vector<SeamGraphOwner> owners(current.begin(),current.end());
        std::vector<std::array<int,4>> neighbours(owners.size(),std::array<int,4>{-1,-1,-1,-1});
        using EdgeAddress=std::array<double,4>;
        std::map<EdgeAddress,std::vector<std::pair<std::size_t,unsigned>>> edge_owners;
        for(std::size_t i=0;i<owners.size();++i) {
            if(owners[i].priority!=0 || !owners[i].coverage || !owners[i].coverage->valid)continue;
            const auto& bounds=owners[i].coverage->bounds;
            for(unsigned side=0;side<4;++side) {
                const bool vertical=side<2;
                const EdgeAddress address=vertical ? EdgeAddress{0,side==0?bounds.min_x:bounds.max_x,bounds.min_z,bounds.max_z}:
                    EdgeAddress{1,side==2?bounds.min_z:bounds.max_z,bounds.min_x,bounds.max_x};
                edge_owners[address].push_back({i,side});
            }
        }
        for(const auto& [address,edges]:edge_owners) {
            (void)address;if(edges.size()!=2)continue;
            const auto [a,sa]=edges[0];const auto [b,sb]=edges[1];
            if((sa^1U)!=sb || a==b || a>static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
                b>static_cast<std::size_t>(std::numeric_limits<int>::max()))continue;
            if(seams_match(*owners[a].coverage,sa,*owners[b].coverage,sb)) {
                neighbours[a][sa]=static_cast<int>(b);neighbours[b][sb]=static_cast<int>(a);
            }
        }
        owners_=std::move(owners);neighbours_=std::move(neighbours);valid_=true;
        return true;
    }
private:
    bool valid_=false;
    std::vector<SeamGraphOwner> owners_;
    std::vector<std::array<int,4>> neighbours_;
};
}
