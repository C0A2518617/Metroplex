#include "engine/app/interchange_access.h"
int main() {
    using namespace metroplex;
    transport::RoadNetworkSource roads;
    for(unsigned i=0;i<6;++i)if(!roads.add_node({i+1,{static_cast<double>(i)*100,0},{}}))return 1;
    if(!roads.add_segment({1,1,2,transport::RoadProfile::Arterial}) ||
       !roads.add_segment({2,2,3,transport::RoadProfile::Local}) ||
       !roads.add_segment({3,3,4,transport::RoadProfile::Local}) ||
       !roads.add_segment({4,5,6,transport::RoadProfile::HighCapacity}))return 2;
    app::InterchangeAccess access;access.rebuild(roads);
    if(access.access(1)!=0||access.access(2)!=0||access.access(4)!=0)return 3;
    // Geometric proximity alone gives no access. A real shared-node link opens the IC.
    if(!roads.add_segment({5,4,5,transport::RoadProfile::Collector}))return 4;
    access.rebuild(roads);
    if(access.access(1)<=0||access.access(5)<=access.access(1))return 5;
    if(app::InterchangeAccess::profit_benefit(2,access.access(1),100)<=
       app::InterchangeAccess::profit_benefit(1,access.access(1),100) ||
       app::InterchangeAccess::profit_benefit(0,1,100)!=0)return 6;
    if(!roads.remove_segment(5))return 7;
    access.rebuild(roads);if(access.access(1)!=0)return 8;
    if(!roads.add_segment({5,4,5,transport::RoadProfile::Collector,transport::RoadDirectionality::OneWay}))return 9;
    access.rebuild(roads);if(access.access(1)!=0)return 10; // Entrance only, no return route.
    if(!roads.add_segment({6,5,4,transport::RoadProfile::Collector,transport::RoadDirectionality::OneWay}))return 11;
    access.rebuild(roads);if(access.access(1)<=0)return 12;
    return 0;
}
