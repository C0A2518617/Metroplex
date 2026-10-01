// Finish large vacant interiors by bisecting their largest empty street
// distances. Candidate sampling is an acceleration aid, not road alignment:
// each accepted line follows a neighbouring real street and ends on two roads.
{
    struct VoidCandidate { Point point; double distance; std::size_t nearest; };
    const auto cross_product=[](Point a,Point b){return a.x*b.y-a.y*b.x;};
    const auto station_reserve=central_station_layout_for(config);
    for(unsigned iteration=0;iteration<200;++iteration) {
        std::vector<VoidCandidate> candidates;
        for(double z=65;z<1205;z+=17)for(double x=65;x<1235;x+=17) {
            if(std::abs(z-rail_z)<25||std::abs(x-terrain::new200k_river_x(z))<48)continue;
            double minimum=1.e9;std::size_t nearest=0;
            for(std::size_t i=0;i<strokes.size();++i) {
                const auto& stroke=strokes[i];
                const double dx=stroke.b.x-stroke.a.x,dz=stroke.b.y-stroke.a.y;
                const double t=std::clamp(((x-stroke.a.x)*dx+(z-stroke.a.y)*dz)/(dx*dx+dz*dz),0.0,1.0);
                const double distance=std::hypot(x-stroke.a.x-t*dx,z-stroke.a.y-t*dz);
                if(distance<minimum) {minimum=distance;nearest=i;}
            }
            if(minimum>22)candidates.push_back({{x,z},minimum,nearest});
        }
        std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.distance>b.distance;});
        bool accepted=false;
        for(const auto& candidate:candidates) {
            const auto base=strokes[candidate.nearest];
            const double heading=std::atan2(base.b.y-base.a.y,base.b.x-base.a.x);
            for(double turn:{0.0,.10,-.10,.18,-.18}) {
                const Point direction{std::cos(heading+turn),std::sin(heading+turn)};
                double before=-1.e9,after=1.e9;
                for(const auto& stroke:strokes) {
                    const Point edge{stroke.b.x-stroke.a.x,stroke.b.y-stroke.a.y};
                    const Point delta{stroke.a.x-candidate.point.x,stroke.a.y-candidate.point.y};
                    const double denominator=cross_product(direction,edge);
                    if(std::abs(denominator)<1.e-8)continue;
                    const double t=cross_product(delta,edge)/denominator;
                    const double s=cross_product(delta,direction)/denominator;
                    if(s<0||s>1)continue;
                    if(t<-.01)before=std::max(before,t);
                    if(t>.01)after=std::min(after,t);
                }
                if(before< -1100||after>1100||after-before<55||after-before>1100)continue;
                const Point a{candidate.point.x+before*direction.x,candidate.point.y+before*direction.y};
                const Point b{candidate.point.x+after*direction.x,candidate.point.y+after*direction.y};
                bool clear=true;
                for(const auto& stroke:strokes)for(const double t:stroke.cuts) {
                    const Point endpoint{stroke.a.x+(stroke.b.x-stroke.a.x)*t,stroke.a.y+(stroke.b.y-stroke.a.y)*t};
                    if(std::hypot(a.x-endpoint.x,a.y-endpoint.y)<7||std::hypot(b.x-endpoint.x,b.y-endpoint.y)<7)clear=false;
                }
                for(unsigned sample=0;sample<=24&&clear;++sample) {
                    const double t=sample/24.0,x=a.x+(b.x-a.x)*t,z=a.y+(b.y-a.y)*t;
                    if(terrain::new200k_height(x,z)<-.01||std::abs(z-rail_z)<12||
                        x<35||x>1240||z<35||z>1220)clear=false;
                }
                for(const auto footprint:std::array<building::ParcelFootprint,5>{{
                    station_reserve.street_plaza,station_reserve.hall,station_reserve.opposite_landing,
                    {640,685.15,21,7.2,0},{640,630.625,3.4,14.75,0}}})
                    if(line_intersects_expanded_footprint(footprint,a,b,3.3))clear=false;
                for(double x:{230.4,640.0,1049.6})
                    if(line_intersects_expanded_footprint({x,rail_z,75,28,0},a,b,3.3))clear=false;
                if(!clear)continue;
                strokes.push_back({a,b,local});accepted=true;break;
            }
            if(accepted)break;
        }
        if(!accepted)break;
    }
}
