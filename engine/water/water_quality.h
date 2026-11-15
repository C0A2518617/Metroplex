#pragma once
#include "engine/terrain/water_geography.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

namespace metroplex::water {
// Equilibrium loads in game kg/day; concentration = kg/day / flow units/day.
struct QualityCell {
    int downstream = -1;
    double distance = 0, flow = 1, dilution = 1;
};
struct QualityLoad { std::size_t cell = 0; double load = 0; std::uint64_t source = 0; };
class WaterQuality {
public:
    void reset(std::vector<QualityCell> cells) {
        cells_ = std::move(cells); order_.clear();
        std::vector<unsigned> incoming(cells_.size());
        for (const auto& c : cells_) if (valid(c.downstream)) ++incoming[c.downstream];
        for (std::size_t i=0;i<cells_.size();++i) if (!incoming[i]) order_.push_back(i);
        for (std::size_t i=0;i<order_.size();++i) {
            const auto d=cells_[order_[i]].downstream;
            if (valid(d) && --incoming[d]==0) order_.push_back(static_cast<std::size_t>(d));
        }
        concentration.assign(cells_.size(),0); origin.assign(cells_.size(),0);
        inv_flow_dilution_.resize(cells_.size());
        for (std::size_t i=0;i<cells_.size();++i) {
            const double dilution=std::max(1.0,cells_[i].dilution);
            inv_flow_dilution_[i]=1.0/(std::max(1.0,cells_[i].flow)*dilution);
        }
        cached_cleansing_distance_=-1.0;
        decay_cache_.resize(cells_.size());
        load_scratch_.resize(cells_.size());
        dominant_scratch_.resize(cells_.size());
    }
    void update(std::span<const QualityLoad> sources, double cleansing_distance=2000) {
        const double clamped_cleansing=std::max(1.0,cleansing_distance);
        if (cached_cleansing_distance_!=clamped_cleansing) {
            cached_cleansing_distance_=clamped_cleansing;
            for (std::size_t i=0;i<cells_.size();++i) {
                const auto& c=cells_[i];
                if (valid(c.downstream)) {
                    const double dilution=std::max(1.0,c.dilution);
                    decay_cache_[i]=std::exp(-std::max(0.0,c.distance)/clamped_cleansing)/dilution;
                } else {
                    decay_cache_[i]=0.0;
                }
            }
        }
        load_scratch_.assign(cells_.size(),0.0);
        dominant_scratch_.assign(cells_.size(),0.0);
        std::fill(origin.begin(),origin.end(),0);
        std::fill(concentration.begin(),concentration.end(),0);
        for (const auto& s:sources) if(s.cell<load_scratch_.size() && std::isfinite(s.load) && s.load>0) {
            load_scratch_[s.cell]+=s.load;
            if(s.load>dominant_scratch_[s.cell]) {dominant_scratch_[s.cell]=s.load;origin[s.cell]=s.source;}
        }
        for (const auto i:order_) {
            const auto& c=cells_[i];
            concentration[i]=load_scratch_[i]*inv_flow_dilution_[i];
            if(valid(c.downstream)) {
                const double decay=decay_cache_[i];
                load_scratch_[c.downstream]+=load_scratch_[i]*decay;
                const double propagated=dominant_scratch_[i]*decay;
                if(propagated>dominant_scratch_[c.downstream]) {
                    dominant_scratch_[c.downstream]=propagated;origin[c.downstream]=origin[i];
                }
            }
        }
    }
    std::vector<double> concentration;
    std::vector<std::uint64_t> origin;
private:
    bool valid(int i) const {return i>=0 && static_cast<std::size_t>(i)<cells_.size();}
    std::vector<QualityCell> cells_;
    std::vector<std::size_t> order_;
    std::vector<double> inv_flow_dilution_;
    double cached_cleansing_distance_=-1.0;
    std::vector<double> decay_cache_;
    std::vector<double> load_scratch_;
    std::vector<double> dominant_scratch_;
};

// Compress dry drainage to its first water cell once per hydrology revision.
// The update itself visits only water cells and source records.
class RiverQuality {
public:
    WaterQuality model;
    void rebuild(const terrain::HydrologySnapshot& hydro,const terrain::WaterGeographySnapshot& geography,double spacing) {
        if(hash_==hydro.state_hash() && water_hash_==geography.state_hash() && spacing_==spacing) return;
        hash_=hydro.state_hash();water_hash_=geography.state_hash();spacing_=spacing;
        lookup_.clear();dense_lookup_.clear();dense_valid_=false;positions.clear();
        const auto cells=hydro.cells();
        std::vector<int> target(cells.size(),-1),indegree(cells.size(),0);
        std::vector<QualityCell> graph;
        std::int64_t min_x=std::numeric_limits<std::int64_t>::max(), max_x=std::numeric_limits<std::int64_t>::min();
        std::int64_t min_z=std::numeric_limits<std::int64_t>::max(), max_z=std::numeric_limits<std::int64_t>::min();
        for(std::size_t i=0;i<cells.size();++i) if(cells[i].valid) {
            const auto& c=cells[i];
            min_x=std::min(min_x,c.global_x); max_x=std::max(max_x,c.global_x);
            min_z=std::min(min_z,c.global_z); max_z=std::max(max_z,c.global_z);
            const auto* w=geography.find(c.global_x,c.global_z);
            if(w || c.accumulation>=hydro.config().stream_accumulation) {
                target[i]=static_cast<int>(graph.size());
                graph.push_back({-1,spacing,static_cast<double>(std::max<std::uint64_t>(1,c.accumulation))*10.0,
                    w && w->type==terrain::WaterBodyType::Ocean?20.0:w && w->type==terrain::WaterBodyType::Lake?5.0:1.0});
                positions.push_back({c.global_x,c.global_z});
            }
            if(c.downstream>=0 && static_cast<std::size_t>(c.downstream)<cells.size()) ++indegree[c.downstream];
        }
        std::vector<std::size_t> order;
        order.reserve(cells.size());
        for(std::size_t i=0;i<cells.size();++i) if(!indegree[i])order.push_back(i);
        for(std::size_t i=0;i<order.size();++i) {
            const auto d=cells[order[i]].downstream;
            if(d>=0 && static_cast<std::size_t>(d)<cells.size() && --indegree[d]==0)order.push_back(d);
        }
        if(min_x<=max_x && min_z<=max_z) {
            const std::uint64_t w=static_cast<std::uint64_t>(max_x-min_x)+1ULL;
            const std::uint64_t h=static_cast<std::uint64_t>(max_z-min_z)+1ULL;
            if(w<=8192ULL && h<=8192ULL && w*h<=4000000ULL) {
                dense_valid_=true;
                dense_min_x_=min_x; dense_min_z_=min_z;
                dense_w_=w; dense_h_=h;
                dense_lookup_.assign(static_cast<std::size_t>(w*h),{-1,0.0});
            }
        }
        if(!dense_valid_) lookup_.reserve(cells.size());
        std::vector<double> distance(cells.size(),0);
        for(auto it=order.rbegin();it!=order.rend();++it) {
            const auto i=*it;const auto& c=cells[i];const auto d=c.downstream;
            if(d>=0 && static_cast<std::size_t>(d)<cells.size() && c.watershed_id==cells[d].watershed_id) {
                const double length=spacing*std::hypot(double(c.global_x-cells[d].global_x),double(c.global_z-cells[d].global_z));
                if(target[i]>=0) {graph[target[i]].downstream=target[d];graph[target[i]].distance=length+distance[d];}
                else {target[i]=target[d];distance[i]=length+distance[d];}
            }
            if(c.valid && target[i]>=0) {
                const std::pair<int,double> entry{target[i],std::exp(-distance[i]/2000.0)};
                if(dense_valid_) {
                    const auto dx=static_cast<std::size_t>(c.global_x-dense_min_x_);
                    const auto dz=static_cast<std::size_t>(c.global_z-dense_min_z_);
                    dense_lookup_[dz*dense_w_+dx]=entry;
                } else {
                    lookup_[{c.global_x,c.global_z}]=entry;
                }
            }
        }
        model.reset(std::move(graph));
    }
    void add(std::vector<QualityLoad>& loads,double x,double z,double load,std::uint64_t source) const {
        if(const auto* found=find_entry(key(x,z)); found!=nullptr && found->first>=0)
            loads.push_back({static_cast<std::size_t>(found->first),load*found->second,source});
    }
    double sample(double x,double z) const {const auto i=index(x,z);return i>=0?model.concentration[i]:0;}
    std::uint64_t upstream_source(double x,double z) const {const auto i=index(x,z);return i>=0?model.origin[i]:0;}
    std::vector<terrain::WaterCellKey> positions;
private:
    terrain::WaterCellKey key(double x,double z) const {return {static_cast<std::int64_t>(std::floor(x/std::max(.001,spacing_))),static_cast<std::int64_t>(std::floor(z/std::max(.001,spacing_)))};}
    const std::pair<int,double>* find_entry(terrain::WaterCellKey k) const noexcept {
        if(dense_valid_) {
            if(k.x<dense_min_x_ || k.z<dense_min_z_) return nullptr;
            const auto dx=static_cast<std::uint64_t>(k.x-dense_min_x_);
            const auto dz=static_cast<std::uint64_t>(k.z-dense_min_z_);
            if(dx>=dense_w_ || dz>=dense_h_) return nullptr;
            const auto& entry=dense_lookup_[static_cast<std::size_t>(dz*dense_w_+dx)];
            return entry.first>=0?&entry:nullptr;
        }
        const auto f=lookup_.find(k);
        return f==lookup_.end()?nullptr:&f->second;
    }
    int index(double x,double z) const {const auto* f=find_entry(key(x,z));return f==nullptr?-1:f->first;}
    double spacing_=0;
    std::uint64_t hash_=0,water_hash_=0;
    std::unordered_map<terrain::WaterCellKey,std::pair<int,double>,terrain::WaterCellKeyHash> lookup_;
    bool dense_valid_=false;
    std::int64_t dense_min_x_=0,dense_min_z_=0;
    std::uint64_t dense_w_=0,dense_h_=0;
    std::vector<std::pair<int,double>> dense_lookup_;
};
inline double intake_capacity(std::uint64_t accumulation,terrain::RiverClass classification,terrain::WaterBodyType body) {
    if(body!=terrain::WaterBodyType::River)return 2500;
    const double cap=classification==terrain::RiverClass::MajorRiver?2500:classification==terrain::RiverClass::River?1500:500;
    return std::clamp(static_cast<double>(accumulation)*20.0,100.0,cap);
}
}
