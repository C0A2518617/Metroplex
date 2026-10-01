#pragma once
#include "engine/transport/road_network_source.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_map>
#include <vector>

namespace metroplex::app {
// RoadProfile::HighCapacity maps exclusively to the Highway corridor preset;
// Arterial and Collector are ordinary roads and never become IC seeds.
class InterchangeAccess {
public:
    void rebuild(const transport::RoadNetworkSource& source) {
        values_.clear();
        const auto nodes=source.nodes();
        std::unordered_map<transport::RoadSourceNodeId,std::size_t> indices;
        for(std::size_t i=0;i<nodes.size();++i)indices.emplace(nodes[i].id,i);
        using Edge=std::pair<std::size_t,double>;
        std::vector<std::vector<Edge>> forward(nodes.size()),reverse(nodes.size());
        std::vector<bool> entrance(nodes.size()),exit(nodes.size()),local(nodes.size());
        struct Street {transport::RoadSegmentId id;std::size_t from,to;double length;bool both;};
        std::vector<Street> streets;
        for(const auto& segment:source.segments()) {
            const auto from=indices.find(segment.from_node),to=indices.find(segment.to_node);
            if(from==indices.end()||to==indices.end()||segment.capacity<=0)continue;
            const auto a=from->second,b=to->second;
            const bool both=segment.directionality==transport::RoadDirectionality::TwoWay;
            if(segment.profile==transport::RoadProfile::HighCapacity) {
                entrance[a]=true;exit[b]=true;
                if(both){entrance[b]=true;exit[a]=true;}
                continue;
            }
            double length=0,px=nodes[a].position.x,pz=nodes[a].position.y;
            if(segment.curve) {
                const auto& c=*segment.curve;
                for(unsigned sample=1;sample<=16;++sample) {
                    const double t=static_cast<double>(sample)/16,u=1-t;
                    const double x=u*u*u*c.p0.x+3*u*u*t*c.p1.x+3*u*t*t*c.p2.x+t*t*t*c.p3.x;
                    const double z=u*u*u*c.p0.y+3*u*u*t*c.p1.y+3*u*t*t*c.p2.y+t*t*t*c.p3.y;
                    length+=std::hypot(x-px,z-pz);px=x;pz=z;
                }
            } else for(const auto& point:segment.geometry) {
                length+=std::hypot(point.x-px,point.y-pz);px=point.x;pz=point.y;
            }
            length+=std::hypot(nodes[b].position.x-px,nodes[b].position.y-pz);
            length=std::max(1.,length);
            local[a]=true;local[b]=true;
            forward[a].emplace_back(b,length);reverse[b].emplace_back(a,length);
            if(both){forward[b].emplace_back(a,length);reverse[a].emplace_back(b,length);}
            streets.push_back({segment.id,a,b,length,both});
        }
        const auto distances=[&](const auto& graph,const std::vector<bool>& seeds) {
            std::vector<double> distance(nodes.size(),std::numeric_limits<double>::infinity());
            using QueueItem=std::pair<double,std::size_t>;
            std::priority_queue<QueueItem,std::vector<QueueItem>,std::greater<QueueItem>> queue;
            for(std::size_t i=0;i<nodes.size();++i)if(seeds[i]&&local[i]){distance[i]=0;queue.emplace(0.,i);}
            while(!queue.empty()) {
                const auto [cost,node]=queue.top();queue.pop();
                if(cost!=distance[node])continue;
                for(const auto& [next,length]:graph[node])if(cost+length<distance[next]) {
                    distance[next]=cost+length;queue.emplace(distance[next],next);
                }
            }
            return distance;
        };
        // Reverse traversal measures travel TO an entrance, forward traversal
        // measures travel FROM an exit. A one-way trap cannot earn freight access.
        const auto outbound=distances(reverse,entrance),inbound=distances(forward,exit);
        for(const auto& street:streets) {
            const double out=street.both?std::min(outbound[street.from],outbound[street.to]):outbound[street.to];
            const double in=street.both?std::min(inbound[street.from],inbound[street.to]):inbound[street.from];
            const double distance=std::max(out,in)+street.length*.5;
            values_[street.id]=std::isfinite(distance)?1./(1.+distance/1200.):0.;
        }
    }
    [[nodiscard]] double access(transport::RoadSegmentId road) const noexcept {
        const auto found=values_.find(road);return found==values_.end()?0.:found->second;
    }
    // Positive operating benefit, in the same price-scaled units as Auto profit.
    // Residential does not receive a freight premium; RCIO/Mixed order matches Auto.
    [[nodiscard]] static double profit_benefit(std::size_t use,double access,double price) noexcept {
        constexpr double coefficients[]{0.,.012,.030,.004,.008};
        if(use>=5||!std::isfinite(access)||!std::isfinite(price))return 0.;
        return coefficients[use]*std::clamp(access,0.,1.)*std::max(0.,price);
    }
private:
    std::unordered_map<transport::RoadSegmentId,double> values_;
};
}
