#include "engine/environment/environment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace metroplex::environment {
namespace {
bool valid(double v) { return std::isfinite(v) && std::abs(v)<1e10; }
double clean(double v) { return std::isfinite(v) ? std::clamp(v,0.0,1000.0):0.0; }
double index(double v) { return -std::expm1(-std::max(0.0,v)); }
Cell cell(double x,double z) { return {static_cast<std::int32_t>(std::floor(x/Environment::cell_size)),static_cast<std::int32_t>(std::floor(z/Environment::cell_size))}; }
struct DispersionTap { int dx, dz; double air_weight, noise_weight; };
const std::array<DispersionTap, 63>& air_noise_taps() {
    static const auto table = [] {
        std::array<DispersionTap, 63> taps{};
        std::size_t out = 0;
        for(int dz=-3;dz<=3;++dz) for(int dx=-3;dx<=5;++dx) {
            const double r2=static_cast<double>(dx*dx+dz*dz);
            const double air_weight=std::exp(-((dx-1.0)*(dx-1.0)/6.0+dz*dz/3.0))*.18;
            const double noise_weight=r2<=4 ? .7/(1+3*r2):0;
            taps[out++]={dx,dz,air_weight,noise_weight};
        }
        return taps;
    }();
    return table;
}
const std::array<DispersionTap, 13>& noise_only_taps() {
    static const auto table = [] {
        std::array<DispersionTap, 13> taps{};
        std::size_t out = 0;
        for(const auto& tap : air_noise_taps())
            if(tap.noise_weight>0) taps[out++]=tap;
        return taps;
    }();
    return table;
}
}
void Environment::rebuild(std::span<const Source> sources,const Heights& height) {
    field_.clear(); dense_grid_.clear(); dense_valid_=false; truncated_routes_=0; ++revision_;
    std::unordered_map<Cell,Exposure,CellHash> emission_map;
    emission_map.reserve(sources.size()/2U + 64U);
    for(const auto& s:sources) {
        if(!valid(s.x)||!valid(s.z)) continue;
        const double sa=clean(s.air), sn=clean(s.noise), sw=clean(s.water);
        if(!(sa+sn+sw>0)) continue;
        const auto c=cell(s.x,s.z);
        auto& e=emission_map[c]; e.air+=sa; e.noise+=sn; e.water+=sw;
    }
    if(emission_map.empty()) {
        dense_width_=0; dense_height_=0; dense_valid_=true;
        return;
    }
    std::vector<std::pair<Cell,Exposure>> emissions;
    emissions.reserve(emission_map.size());
    std::int32_t min_x=std::numeric_limits<std::int32_t>::max(), max_x=std::numeric_limits<std::int32_t>::min();
    std::int32_t min_z=min_x, max_z=max_x;
    for(const auto& [c,e]:emission_map) {
        emissions.emplace_back(c,e);
        min_x=std::min(min_x,c.x); max_x=std::max(max_x,c.x);
        min_z=std::min(min_z,c.z); max_z=std::max(max_z,c.z);
    }
    std::sort(emissions.begin(),emissions.end(),[](const auto& a,const auto& b) {
        return a.first.x!=b.first.x ? a.first.x<b.first.x : a.first.z<b.first.z;
    });
    const auto g_min_x=static_cast<std::int64_t>(min_x)-16;
    const auto g_max_x=static_cast<std::int64_t>(max_x)+16;
    const auto g_min_z=static_cast<std::int64_t>(min_z)-16;
    const auto g_max_z=static_cast<std::int64_t>(max_z)+16;
    const auto g_w=g_max_x-g_min_x+1;
    const auto g_h=g_max_z-g_min_z+1;
    const bool use_dense=g_w>0 && g_h>0 && g_w<=2048 && g_h<=2048 && (g_w*g_h)<=262144 &&
        g_min_x>=std::numeric_limits<std::int32_t>::min() && g_max_x<=std::numeric_limits<std::int32_t>::max() &&
        g_min_z>=std::numeric_limits<std::int32_t>::min() && g_max_z<=std::numeric_limits<std::int32_t>::max();
    std::vector<Exposure> grid;
    if(use_dense) {
        dense_min_x_=static_cast<std::int32_t>(g_min_x);
        dense_min_z_=static_cast<std::int32_t>(g_min_z);
        dense_width_=static_cast<std::int32_t>(g_w);
        dense_height_=static_cast<std::int32_t>(g_h);
        grid.assign(static_cast<std::size_t>(g_w)*static_cast<std::size_t>(g_h), Exposure{});
    } else {
        field_.reserve(emissions.size()*6U+64U);
    }
    const auto add_target=[&](std::int32_t cx,std::int32_t cz) -> Exposure& {
        if(use_dense) {
            const auto rx=static_cast<std::int64_t>(cx)-dense_min_x_;
            const auto rz=static_cast<std::int64_t>(cz)-dense_min_z_;
            if(rx>=0 && rz>=0 && rx<dense_width_ && rz<dense_height_)
                return grid[static_cast<std::size_t>(rz)*static_cast<std::size_t>(dense_width_)+static_cast<std::size_t>(rx)];
        }
        return field_[{cx,cz}];
    };
    const auto& all_taps=air_noise_taps();
    const auto& noise_taps=noise_only_taps();
    // Aggregate emitters first: cost scales with occupied tiles, not residents.
    for(const auto& [origin,e]:emissions) {
        if(e.air>0) {
            if(use_dense) {
                const auto ox=static_cast<std::int64_t>(origin.x)-dense_min_x_;
                const auto oz=static_cast<std::int64_t>(origin.z)-dense_min_z_;
                if(ox>=3 && ox+5<dense_width_ && oz>=3 && oz+3<dense_height_) {
                    for(const auto& tap:all_taps) {
                        auto& target=grid[static_cast<std::size_t>(oz+tap.dz)*static_cast<std::size_t>(dense_width_)+
                            static_cast<std::size_t>(ox+tap.dx)];
                        target.air+=e.air*tap.air_weight;
                        target.noise+=e.noise*tap.noise_weight;
                    }
                    continue;
                }
            }
            for(const auto& tap:all_taps) {
                auto& target=add_target(origin.x+tap.dx,origin.z+tap.dz);
                target.air+=e.air*tap.air_weight; target.noise+=e.noise*tap.noise_weight;
            }
        } else if(e.noise>0) {
            for(const auto& tap:noise_taps) {
                auto& target=add_target(origin.x+tap.dx,origin.z+tap.dz);
                target.noise+=e.noise*tap.noise_weight;
            }
        }
    }
    // Downhill surface runoff, one-way only. Local minima retain pollution;
    // they never spill across a ridge or contaminate the upstream intake.
    // Cache terrain samples and routes across emitters within this rebuild.
    std::unordered_map<Cell,double,CellHash> elevations;
    std::unordered_map<Cell,Cell,CellHash> downstream;
    elevations.reserve(emissions.size()*4U+64U);
    downstream.reserve(emissions.size()*2U+64U);
    const auto elevation=[&](Cell c) {
        auto [it,inserted]=elevations.try_emplace(c,0);
        if(inserted) it->second=height((c.x+.5)*cell_size,(c.z+.5)*cell_size);
        return it->second;
    };
    for(const auto& [origin,e]:emissions) {
        if(e.water<=0) continue;
        Cell current=origin; double mass=e.water;
        for(int step=0;step<96 && mass>1e-5;++step) {
            add_target(current.x,current.z).water+=mass*.35;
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
    if(use_dense) {
        const bool no_overflow=field_.empty();
        std::size_t non_zero=0;
        for(auto& e:grid) {
            if(e.air>0 || e.noise>0 || e.water>0) {
                e.air=index(e.air); e.noise=index(e.noise); e.water=index(e.water);
                ++non_zero;
            }
        }
        field_.reserve(field_.size()+non_zero+16U);
        for(std::int32_t rz=0;rz<dense_height_;++rz) {
            const auto row=static_cast<std::size_t>(rz)*static_cast<std::size_t>(dense_width_);
            for(std::int32_t rx=0;rx<dense_width_;++rx) {
                const auto& e=grid[row+static_cast<std::size_t>(rx)];
                if(e.air>0 || e.noise>0 || e.water>0)
                    field_.emplace(Cell{dense_min_x_+rx,dense_min_z_+rz},e);
            }
        }
        if(no_overflow) {
            dense_grid_=std::move(grid);
            dense_valid_=true;
        }
    }
}
Exposure Environment::sample(double x,double z) const {
    if(!valid(x)||!valid(z)) return {};
    if(dense_valid_) {
        const auto min_x=dense_min_x_, min_z=dense_min_z_, width=dense_width_, height=dense_height_;
        const auto* data=dense_grid_.data();
        return sample_field(x,z,[=](Cell c) -> Exposure {
            const auto rx=static_cast<std::int64_t>(c.x)-min_x;
            const auto rz=static_cast<std::int64_t>(c.z)-min_z;
            if(rx<0 || rz<0 || rx>=width || rz>=height) return {};
            return data[static_cast<std::size_t>(rz)*static_cast<std::size_t>(width)+static_cast<std::size_t>(rx)];
        });
    }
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
