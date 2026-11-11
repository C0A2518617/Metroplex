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
    }
    void update(std::span<const QualityLoad> sources, double cleansing_distance=2000) {
        std::vector<double> load(cells_.size(),0), dominant(cells_.size(),0);
        std::fill(origin.begin(),origin.end(),0);
        std::fill(concentration.begin(),concentration.end(),0);
        for (const auto& s:sources) if(s.cell<load.size() && std::isfinite(s.load) && s.load>0) {
            load[s.cell]+=s.load;
            if(s.load>dominant[s.cell]) {dominant[s.cell]=s.load;origin[s.cell]=s.source;}
        }
        for (const auto i:order_) {
            const auto& c=cells_[i];
            const auto dilution=std::max(1.0,c.dilution);
            concentration[i]=load[i]/(std::max(1.0,c.flow)*dilution);
            if(valid(c.downstream)) {
                const double decay=std::exp(-std::max(0.0,c.distance)/std::max(1.0,cleansing_distance))/dilution;
                load[c.downstream]+=load[i]*decay;
                if(dominant[i]*decay>dominant[c.downstream]) {
                    dominant[c.downstream]=dominant[i]*decay;origin[c.downstream]=origin[i];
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
};

// Compress dry drainage to its first water cell once per hydrology revision.
// The update itself visits only water cells and source records.
class RiverQuality {
public:
    WaterQuality model;
    void rebuild(const terrain::HydrologySnapshot& hydro,const terrain::WaterGeographySnapshot& geography,double spacing) {
        if(hash_==hydro.state_hash() && water_hash_==geography.state_hash() && spacing_==spacing) return;
        hash_=hydro.state_hash();water_hash_=geography.state_hash();spacing_=spacing;
        lookup_.clear();positions.clear();
        const auto cells=hydro.cells();
        std::vector<int> target(cells.size(),-1),indegree(cells.size(),0);
        std::vector<QualityCell> graph;
        for(std::size_t i=0;i<cells.size();++i) if(cells[i].valid) {
            const auto& c=cells[i];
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
        for(std::size_t i=0;i<cells.size();++i) if(!indegree[i])order.push_back(i);
        for(std::size_t i=0;i<order.size();++i) {
            const auto d=cells[order[i]].downstream;
            if(d>=0 && static_cast<std::size_t>(d)<cells.size() && --indegree[d]==0)order.push_back(d);
        }
        std::vector<double> distance(cells.size(),0);
        for(auto it=order.rbegin();it!=order.rend();++it) {
            const auto i=*it;const auto& c=cells[i];const auto d=c.downstream;
            if(d>=0 && static_cast<std::size_t>(d)<cells.size() && c.watershed_id==cells[d].watershed_id) {
                const double length=spacing*std::hypot(double(c.global_x-cells[d].global_x),double(c.global_z-cells[d].global_z));
                if(target[i]>=0) {graph[target[i]].downstream=target[d];graph[target[i]].distance=length+distance[d];}
                else {target[i]=target[d];distance[i]=length+distance[d];}
            }
            if(c.valid)lookup_[{c.global_x,c.global_z}]={target[i],std::exp(-distance[i]/2000.0)};
        }
        model.reset(std::move(graph));
    }
    void add(std::vector<QualityLoad>& loads,double x,double z,double load,std::uint64_t source) const {
        const auto found=lookup_.find(key(x,z));
        if(found!=lookup_.end() && found->second.first>=0)
            loads.push_back({static_cast<std::size_t>(found->second.first),load*found->second.second,source});
    }
    double sample(double x,double z) const {const auto i=index(x,z);return i>=0?model.concentration[i]:0;}
    std::uint64_t upstream_source(double x,double z) const {const auto i=index(x,z);return i>=0?model.origin[i]:0;}
    std::vector<terrain::WaterCellKey> positions;
private:
    terrain::WaterCellKey key(double x,double z) const {return {static_cast<std::int64_t>(std::floor(x/std::max(.001,spacing_))),static_cast<std::int64_t>(std::floor(z/std::max(.001,spacing_)))};}
    int index(double x,double z) const {const auto f=lookup_.find(key(x,z));return f==lookup_.end()?-1:f->second.first;}
    double spacing_=0;
    std::uint64_t hash_=0,water_hash_=0;
    std::unordered_map<terrain::WaterCellKey,std::pair<int,double>,terrain::WaterCellKeyHash> lookup_;
};
inline double intake_capacity(std::uint64_t accumulation,terrain::RiverClass classification,terrain::WaterBodyType body) {
    if(body!=terrain::WaterBodyType::River)return 2500;
    const double cap=classification==terrain::RiverClass::MajorRiver?2500:classification==terrain::RiverClass::River?1500:500;
    return std::clamp(static_cast<double>(accumulation)*20.0,100.0,cap);
}
}
