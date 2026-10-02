// Included inside make_new200k_blueprint. The actual bounded street faces
// supply local frames; no city-wide row/column grid authors these lanes.
{
    const auto cross_product=[](Point a,Point b){return a.x*b.y-a.y*b.x;};
    const auto base_count=strokes.size();
    for(std::size_t i=0;i<base_count;++i)for(std::size_t j=i+1;j<base_count;++j) {
        auto& a=strokes[i];auto& b=strokes[j];
        const Point u{a.b.x-a.a.x,a.b.y-a.a.y},v{b.b.x-b.a.x,b.b.y-b.a.y},d{b.a.x-a.a.x,b.a.y-a.a.y};
        const double denominator=cross_product(u,v);
        if(std::abs(denominator)<1.e-9)continue;
        const double t=cross_product(d,v)/denominator,s=cross_product(d,u)/denominator;
        if(t>=-1.e-8&&t<=1+1.e-8&&s>=-1.e-8&&s<=1+1.e-8) {
            a.cuts.push_back(std::clamp(t,0.0,1.0));b.cuts.push_back(std::clamp(s,0.0,1.0));
        }
    }
    std::vector<Point> vertices;
    std::vector<std::vector<std::size_t>> neighbours;
    const auto graph_node=[&](Point p) {
        for(std::size_t i=0;i<vertices.size();++i)
            if(std::hypot(vertices[i].x-p.x,vertices[i].y-p.y)<.015)return i;
        vertices.push_back(p);neighbours.emplace_back();return vertices.size()-1;
    };
    for(auto& stroke:strokes) {
        std::sort(stroke.cuts.begin(),stroke.cuts.end());
        stroke.cuts.erase(std::unique(stroke.cuts.begin(),stroke.cuts.end(),
            [](double a,double b){return std::abs(a-b)<1.e-7;}),stroke.cuts.end());
        for(std::size_t i=1;i<stroke.cuts.size();++i) {
            const auto point=[&](double t){return Point{stroke.a.x+(stroke.b.x-stroke.a.x)*t,stroke.a.y+(stroke.b.y-stroke.a.y)*t};};
            const auto a=graph_node(point(stroke.cuts[i-1])),b=graph_node(point(stroke.cuts[i]));
            if(a!=b) {neighbours[a].push_back(b);neighbours[b].push_back(a);}
        }
    }
    for(std::size_t i=0;i<vertices.size();++i) {
        auto& adjacent=neighbours[i];
        std::sort(adjacent.begin(),adjacent.end(),[&](auto a,auto b){
            return std::atan2(vertices[a].y-vertices[i].y,vertices[a].x-vertices[i].x)<
                std::atan2(vertices[b].y-vertices[i].y,vertices[b].x-vertices[i].x);});
        adjacent.erase(std::unique(adjacent.begin(),adjacent.end()),adjacent.end());
    }
    std::vector<std::vector<bool>> walked;
    for(const auto& adjacent:neighbours)walked.emplace_back(adjacent.size(),false);
    std::vector<Point> lane_endpoints=vertices;
    const auto station_reserve=central_station_layout_for(config);
    std::uint64_t block_ordinal=0;
    for(std::size_t origin=0;origin<vertices.size();++origin)for(std::size_t exit=0;exit<neighbours[origin].size();++exit) {
        if(walked[origin][exit])continue;
        std::vector<Point> polygon;
        auto from=origin,edge=exit;
        for(std::size_t step=0;step<vertices.size()*4;++step) {
            if(walked[from][edge])break;
            walked[from][edge]=true;polygon.push_back(vertices[from]);
            const auto to=neighbours[from][edge];const auto& adjacent=neighbours[to];
            const auto incoming=static_cast<std::size_t>(std::find(adjacent.begin(),adjacent.end(),from)-adjacent.begin());
            edge=(incoming+adjacent.size()-1)%adjacent.size();from=to;
            if(from==origin&&edge==exit)break;
        }
        double area=0,longest=0,heading=0;
        for(std::size_t i=0;i<polygon.size();++i) {
            const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];area+=cross_product(a,b);
            const double length=std::hypot(b.x-a.x,b.y-a.y);
            if(length>longest) {longest=length;heading=std::atan2(b.y-a.y,b.x-a.x);}
        }
        if(area<3500)continue;
        const auto random=mix(config.seed^++block_ordinal^0x424C4F434BULL);
        const Point tangent{std::cos(heading),std::sin(heading)},normal{-tangent.y,tangent.x};
        const auto dot=[](Point a,Point b){return a.x*b.x+a.y*b.y;};
        std::vector<Point> frame;
        double min_u=1.e9,max_u=-1.e9,min_v=1.e9,max_v=-1.e9,min_z=1.e9,max_z=-1.e9;
        for(const auto p:polygon) {
            const Point q{dot(p,tangent),dot(p,normal)};frame.push_back(q);
            min_u=std::min(min_u,q.x);max_u=std::max(max_u,q.x);
            min_v=std::min(min_v,q.y);max_v=std::max(max_v,q.y);
            min_z=std::min(min_z,p.y);max_z=std::max(max_z,p.y);
        }
        if(min_z<rail_z&&max_z>rail_z)continue;
        const auto world=[&](Point q){return Point{tangent.x*q.x+normal.x*q.y,tangent.y*q.x+normal.y*q.y};};
        const auto intersections=[&](double value,bool horizontal) {
            std::vector<double> cuts;
            for(std::size_t i=0;i<frame.size();++i) {
                const auto a=frame[i],b=frame[(i+1)%frame.size()];
                const double av=horizontal?a.y:a.x,bv=horizontal?b.y:b.x;
                if((av<=value&&bv>value)||(bv<=value&&av>value)) {
                    const double t=(value-av)/(bv-av);
                    cuts.push_back(horizontal?a.x+(b.x-a.x)*t:a.y+(b.y-a.y)*t);
                }
            }
            std::sort(cuts.begin(),cuts.end());return cuts;
        };
        const auto lane=[&](Point a,Point b) {
            if(std::hypot(b.x-a.x,b.y-a.y)<25)return;
            for(const auto p:lane_endpoints)
                if(std::hypot(a.x-p.x,a.y-p.y)<8||std::hypot(b.x-p.x,b.y-p.y)<8)return;
            for(unsigned i=0;i<=8;++i) {
                const double t=i/8.0,x=a.x+(b.x-a.x)*t,z=a.y+(b.y-a.y)*t;
                if(terrain::new200k_height(x,z)<-.01||std::abs(z-rail_z)<12)return;
            }
            if(line_intersects_expanded_footprint(station_reserve.street_plaza,a,b,3.3)||
                line_intersects_expanded_footprint(station_reserve.hall,a,b,3.3)||
                line_intersects_expanded_footprint(station_reserve.opposite_landing,a,b,3.3))return;
            // Ownership boundaries bend residential lanes gently. Preserve
            // both routable street endpoints, rather than drawing a cosmetic
            // curve over an unrelated straight simulation road.
            const double length=std::hypot(b.x-a.x,b.y-a.y);
            const auto bend_seed=mix(random^static_cast<std::uint64_t>(strokes.size()));
            if(length>65 && bend_seed%4!=0) {
                const double fraction=.38+unit(bend_seed>>8)*.24;
                const double offset=(unit(bend_seed>>20)-.5)*5.0;
                const Point middle{a.x+(b.x-a.x)*fraction-(b.y-a.y)/length*offset,
                    a.y+(b.y-a.y)*fraction+(b.x-a.x)/length*offset};
                strokes.push_back({a,middle,local});strokes.push_back({middle,b,local});
            } else strokes.push_back({a,b,local});
            lane_endpoints.push_back(a);lane_endpoints.push_back(b);
        };
        std::vector<double> residential_lanes;
        double v=min_v+26+unit(random)*4;
        unsigned lane_index=0;
        while(v<max_v-24) {
            const auto cuts=intersections(v,true);
            for(std::size_t i=1;i<cuts.size();i+=2)lane(world({cuts[i-1],v}),world({cuts[i],v}));
            residential_lanes.push_back(v);
            v+=24+unit(mix(random^++lane_index))*9;
        }
        unsigned connector=0;
        for(double u=min_u+59+unit(random>>9)*17;u<max_u-35;u+=66+unit(mix(random^++connector^0x43524FULL))*25) {
            const auto cuts=intersections(u,false);
            for(std::size_t i=1;i<cuts.size();i+=2) {
                double a=cuts[i-1],b=cuts[i];
                if(connector%3==1&&!residential_lanes.empty()) {
                    const double middle=(a+b)*.5;
                    const auto found=std::min_element(residential_lanes.begin(),residential_lanes.end(),
                        [&](double first,double second){return std::abs(first-middle)<std::abs(second-middle);});
                    if(*found>a+25&&*found<b-25)b=*found;
                }
                lane(world({u,a}),world({u,b}));
            }
        }
    }
}
