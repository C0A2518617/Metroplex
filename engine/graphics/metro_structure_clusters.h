#pragma once
#include "engine/graphics/metro_view.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <tuple>
namespace metroplex::graphics {
[[nodiscard]] inline std::vector<MetroOverviewStructure> cluster_metro_structures(
    std::span<const MetroOverviewStructure> source,
    const std::function<bool(double,double,double,double)>& crosses_road={},double cell_size=64.) {
    std::vector<MetroOverviewStructure> result;
    std::map<std::tuple<long long,long long,std::uint8_t>,std::vector<std::size_t>> buckets;
    std::vector<unsigned> counts;
    for(const auto& input:source) {
        if(!std::isfinite(input.center_x)||!std::isfinite(input.center_z)||input.width<=0||input.depth<=0)continue;
        const auto key=std::tuple{static_cast<long long>(std::floor(input.center_x/cell_size)),
            static_cast<long long>(std::floor(input.center_z/cell_size)),input.use};
        auto& bucket=buckets[key];bool merged=false;
        for(const auto index:bucket) {
            auto& cluster=result[index];
            if(counts[index]>=16||std::abs(cluster.rotation)>.001||std::abs(input.rotation)>.001||
                std::abs(cluster.height-input.height)>std::max(4.,std::min(cluster.height,input.height)*.3))continue;
            if(cluster.base_elevation.has_value()!=input.base_elevation.has_value())continue;
            if(cluster.base_elevation&&std::abs(*cluster.base_elevation-*input.base_elevation)>1.)continue;
            const double x0=std::min(cluster.center_x-cluster.width*.5,input.center_x-input.width*.5);
            const double x1=std::max(cluster.center_x+cluster.width*.5,input.center_x+input.width*.5);
            const double z0=std::min(cluster.center_z-cluster.depth*.5,input.center_z-input.depth*.5);
            const double z1=std::max(cluster.center_z+cluster.depth*.5,input.center_z+input.depth*.5);
            if(x1-x0>cell_size||z1-z0>cell_size||
                (x1-x0)*(z1-z0)>1.6*(cluster.width*cluster.depth+input.width*input.depth))continue;
            if(crosses_road&&crosses_road(x0,z0,x1,z1))continue;
            cluster.center_x=(x0+x1)*.5;cluster.center_z=(z0+z1)*.5;
            cluster.width=x1-x0;cluster.depth=z1-z0;cluster.height=std::max(cluster.height,input.height);
            cluster.visual_seed^=input.visual_seed;++counts[index];merged=true;break;
        }
        if(!merged){bucket.push_back(result.size());result.push_back(input);counts.push_back(1);}
    }
    return result;
}
}
