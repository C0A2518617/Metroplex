#include "engine/environment/environment.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <limits>

namespace metroplex::environment {
namespace {
bool valid(double v) { return std::isfinite(v) && std::abs(v)<1e10; }
double clean(double v) { return std::isfinite(v) ? std::clamp(v,0.0,1000.0):0.0; }
double index(double v) { return -std::expm1(-std::max(0.0,v)); }
Cell cell(double x,double z) { return {static_cast<std::int32_t>(std::floor(x/Environment::cell_size)),static_cast<std::int32_t>(std::floor(z/Environment::cell_size))}; }
}
void Environment::rebuild(std::span<const Source> sources,const Heights& height) {
    field_.clear(); truncated_routes_=0; ++revision_;
    std::map<std::pair<int,int>,Exposure> emissions;
    for(const auto& s:sources) {
        if(!valid(s.x)||!valid(s.z)) continue;
        if(!(clean(s.air)+clean(s.noise)+clean(s.water)>0)) continue;
        const auto c=cell(s.x,s.z);
        auto& e=emissions[{c.x,c.z}]; e.air+=clean(s.air); e.noise+=clean(s.noise); e.water+=clean(s.water);
    }
    // Aggregate emitters first: cost scales with occupied tiles, not residents.
    for(const auto& [key,e]:emissions) {
        const Cell origin{key.first,key.second};
        if(e.air>0 || e.noise>0) for(int dz=-3;dz<=3;++dz) for(int dx=-3;dx<=5;++dx) {
            const double r2=static_cast<double>(dx*dx+dz*dz);
            // Prevailing west -> east wind. Fixed and documented for v1.
            const double air_weight=std::exp(-((dx-1.0)*(dx-1.0)/6.0+dz*dz/3.0))*.18;
            const double noise_weight=r2<=4 ? .7/(1+3*r2):0;
            if(e.air<=0 && noise_weight==0) continue;
            auto& target=field_[{origin.x+dx,origin.z+dz}];
            target.air+=e.air*air_weight; target.noise+=e.noise*noise_weight;
        }
    }
    // Downhill surface runoff, one-way only. Local minima retain pollution;
    // they never spill across a ridge or contaminate the upstream intake.
    // Cache terrain samples and routes across emitters within this rebuild.
    std::unordered_map<Cell,double,CellHash> elevations;
    std::unordered_map<Cell,Cell,CellHash> downstream;
    const auto elevation=[&](Cell c) {
        auto [it,inserted]=elevations.try_emplace(c,0);
        if(inserted) it->second=height((c.x+.5)*cell_size,(c.z+.5)*cell_size);
        return it->second;
    };
    for(const auto& [key,e]:emissions) {
        if(e.water<=0) continue;
        Cell current{key.first,key.second}; double mass=e.water;
        for(int step=0;step<96 && mass>1e-5;++step) {
            field_[current].water+=mass*.35;
            auto [it,inserted]=downstream.try_emplace(current,current);
            if(inserted) {
                const auto h=elevation(current);
                double best_slope=0;
                if(std::isfinite(h)) for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
                    if(dx==0 && dz==0) continue;
                    const Cell candidate{current.x+dx,current.z+dz};
                    const auto next_h=elevation(candidate);
                    const auto slope=(h-next_h)/std::sqrt(static_cast<double>(dx*dx+dz*dz));
                    if(std::isfinite(next_h) && slope>best_slope+1e-6) { best_slope=slope; it->second=candidate; }
                }
            }
            if(it->second==current) break;
            current=it->second; mass*=.94;
            if(step==95) ++truncated_routes_;
        }
    }
    for(auto& [key,e]:field_) { e.air=index(e.air); e.noise=index(e.noise); e.water=index(e.water); }
}
Exposure Environment::sample(double x,double z) const {
    if(!valid(x)||!valid(z)) return {};
    return sample_field(x,z,[&](Cell c) {
        const auto found=field_.find(c);
        return found==field_.end() ? Exposure{} : found->second;
    });
}
std::vector<std::pair<Cell,Exposure>> Environment::cells() const {
    std::vector<std::pair<Cell,Exposure>> out(field_.begin(),field_.end());
    std::sort(out.begin(),out.end(),[](const auto& a,const auto& b) { return a.first.z==b.first.z ? a.first.x<b.first.x:a.first.z<b.first.z; });
    return out;
}
}
