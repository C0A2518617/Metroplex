#include "station_geometry_probe.h"
#include "station_text_probe.h"

#include <iostream>
#include <numbers>
#include <numeric>

using namespace metroplex;
using namespace metroplex::station_geometry_test;
namespace {
constexpr double deck=graphics::rail_station_boarding_height;
constexpr double rise=(6.12-deck)/28.;
struct Primitive {Box bounds;std::vector<Point> points;};
std::vector<Primitive> primitives(const graphics::RoadRenderMesh&mesh,const rail::RailStation&s,double angle){
    std::vector<unsigned> parents(mesh.vertices.size());std::iota(parents.begin(),parents.end(),0U);
    const auto root=[&](unsigned i){while(parents[i]!=i){parents[i]=parents[parents[i]];i=parents[i];}return i;};
    for(std::size_t i=0;i<mesh.indices.size();i+=3){auto a=root(mesh.indices[i]);parents[root(mesh.indices[i+1])]=a;parents[root(mesh.indices[i+2])]=a;}
    std::map<unsigned,Primitive> groups;
    for(unsigned i=0;i<mesh.vertices.size();++i){const auto&v=mesh.vertices[i];if(!(v.asset_material&graphics::rail_station_access_marker))continue;
        const double x=v.position[0]-s.x,z=v.position[2]-s.z;
        const Point p{x*std::cos(angle)+z*std::sin(angle),v.position[1]-s.elevation,-x*std::sin(angle)+z*std::cos(angle)};
        auto&g=groups[root(i)];g.bounds.add(p);g.points.push_back(p);
    }
    std::vector<Primitive> result;for(auto&[id,g]:groups){(void)id;result.push_back(std::move(g));}return result;
}
bool same_bounds(const Box&a,const Box&b){for(unsigned k=0;k<3;++k)if(std::abs(a.low[k]-b.low[k])>.002||std::abs(a.high[k]-b.high[k])>.002)return false;return true;}
Primitive member(const std::vector<Primitive>&parts,Box bounds,std::string label){
    const Primitive* found=nullptr;for(const auto&p:parts)if(same_bounds(p.bounds,bounds)){require(!found,label+" is duplicated");found=&p;}
    require(found,label+" missing or does not have its physical cross-section");return *found;
}
void check_platform_route(const std::vector<Triangle>&ink,const std::string&text,bool stairs,int turn,
    unsigned horizontal_axis,double horizontal_sign,double center,double baseline,double unit,
    const std::string&label){
    std::vector<Triangle> glyphs,pictogram;std::vector<std::array<Point,3>> screen;
    for(const auto&t:ink){
        std::array<Point,3> points{};double maximum_x=-1e9;
        for(unsigned i=0;i<3;++i){
            points[i]={(t.p[i][horizontal_axis]-center)*horizontal_sign/unit,
                (t.p[i][1]-baseline)/unit,0.};maximum_x=std::max(maximum_x,points[i][0]);
            require(std::abs(points[i][0])<2.75&&points[i][1]>-.10&&points[i][1]<1.,
                label+" ink escaped its original sign inset");
        }
        if(maximum_x<.5)glyphs.push_back(t);
        else if(maximum_x<1.70)pictogram.push_back(t);
        screen.push_back(points);
    }
    // Preserve the source-atlas comparison, including asymmetric Japanese
    // strokes and counters, independently of the new pictogram columns.
    check_source_text(glyphs,text,horizontal_axis,horizontal_sign,label);
    const auto painted=[&](double x,double y){
        for(const auto&p:screen){
            const double ax=p[0][0],ay=p[0][1],bx=p[1][0],by=p[1][1],cx=p[2][0],cy=p[2][1];
            const double d=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy);if(std::abs(d)<1e-10)continue;
            const double a=((by-cy)*(x-cx)+(cx-bx)*(y-cy))/d,b=((cy-ay)*(x-cx)+(ax-cx)*(y-cy))/d;
            if(a>=-1e-4&&b>=-1e-4&&a+b<=1.0001)return true;
        }
        return false;
    };
    if(stairs){
        require(!pictogram.empty()&&painted(.76,.08)&&painted(1.02,.27)&&painted(1.26,.46)&&
            painted(1.49,.65)&&painted(.98,.84)&&painted(.95,.59)&&
            !painted(.70,.84)&&!painted(1.49,.30),label+" lost its upright walking/stair pictogram");
    }else require(pictogram.empty(),label+" falsely sends the direct platform route up stairs");
    constexpr double arrow_x=2.17;
    if(turn==0){
        require(painted(arrow_x,.20)&&painted(arrow_x,.88)&&painted(arrow_x+.18,.62)&&
            !painted(arrow_x+.18,.20)&&!painted(arrow_x+.25,.85),
            label+" forward/up arrow is missing, reversed or malformed");
    }else{
        const double direction=static_cast<double>(turn);
        require(painted(arrow_x-direction*.20,.20)&&painted(arrow_x-direction*.20,.64)&&
            painted(arrow_x+direction*.38,.64)&&!painted(arrow_x-direction*.38,.64)&&
            !painted(arrow_x+direction*.20,.20),
            label+" turn arrow does not pass through the portal then point toward the real stair mouth");
    }
}
void check_wayfinding(const MeshProbe&probe,const rail::RailStation&s,graphics::CorridorRenderLod lod){
    if(lod==graphics::CorridorRenderLod::Far)return;
    const double side=(s.id&1U)?1.:-1.;
    for(unsigned lane=0;lane<2;++lane){
        const double direction=lane==0?-1.:1.,v=side*(lane==0?8.25:9.55);
        std::vector<Triangle> paint;
        for(const auto&t:probe.triangles)if((t.markers&graphics::rail_station_interior_marker)&&
            std::abs(t.bounds.low[1]-deck-.004)<epsilon&&std::abs(t.bounds.high[1]-deck-.004)<epsilon&&
            t.bounds.low[0]>2.7&&t.bounds.high[0]<3.4&&t.bounds.low[2]>v-.15&&t.bounds.high[2]<v+.15)paint.push_back(t);
        require(paint.size()==3,"hall flow arrow lost its shaft/head or was duplicated");
        const auto painted=[&](double du,double dv){for(const auto&t:paint)if(t.surface(3.05+direction*du,v+dv,deck+.004)>deck)return true;return false;};
        require(painted(.24,0)&&painted(-.24,0)&&painted(.04,.10)&&!painted(-.04,.10)&&!painted(.20,.10),
            "IN/OUT floor arrow points away from its real paid hall/street destination");
    }
    if(lod!=graphics::CorridorRenderLod::Near)return;
    std::array<std::vector<Triangle>,2> portal,stairs;std::vector<Triangle> exit;
    for(const auto&t:probe.triangles){
        if((t.markers&(graphics::rail_station_sign_structure_marker|graphics::rail_name_text_marker))!=
            (graphics::rail_station_sign_structure_marker|graphics::rail_name_text_marker))continue;
        if(std::abs(t.bounds.low[2]-side*7.265)<epsilon&&std::abs(t.bounds.high[2]-side*7.265)<epsilon)
            portal[t.bounds.low[1]>deck+2.64?0:1].push_back(t);
        if(std::abs(t.bounds.low[0]-4.485)<epsilon&&std::abs(t.bounds.high[0]-4.485)<epsilon)exit.push_back(t);
        if(std::abs(t.bounds.low[0]+5.545)<epsilon&&std::abs(t.bounds.high[0]+5.545)<epsilon)
            stairs[t.bounds.low[2]<0?0:1].push_back(t);
    }
    check_platform_route(portal[0],side>0?"2番線":"1番線",false,0,0,-side,-2.50,deck+2.655,.115,
        "direct platform portal label");
    check_platform_route(portal[1],side>0?"1番線":"2番線",true,side>0?1:-1,0,-side,-2.50,deck+2.520,.115,
        "opposite platform portal label");
    check_source_text(exit,"EXIT",2,-1,"street exit label");
    check_platform_route(stairs[0],"2番線",true,0,2,1.,-5.87,deck+2.40,.18,
        "negative platform stair destination");
    check_platform_route(stairs[1],"1番線",true,0,2,1.,5.87,deck+2.40,.18,
        "positive platform stair destination");
}
void check_frame(const graphics::RoadRenderMesh&mesh,const rail::RailStation&s,double angle,graphics::CorridorRenderLod lod){
    const MeshProbe probe(mesh,s,angle);const auto parts=primitives(mesh,s,angle);check_wayfinding(probe,s,lod);
    if(lod==graphics::CorridorRenderLod::Far){
        // Its deliberately closed proxy has unchanged support surfaces; the
        // full paid-route test checks every flight and landing independently.
        for(double side:{-1.,1.})require(probe.obstructed({{-13.1,deck+.3,side*5.87+.595},{-12.9,deck+.6,side*5.87+.605}},graphics::rail_station_access_marker),"Far flight proxy lost its continuous closed side");
        return;
    }
    for(double side:{-1.,1.}){
        const double v=side*5.87;
        for(unsigned flight=0;flight<2;++flight){
            const double start=flight==0?-5.6:-11.2,base=deck+flight*14*rise,end=start-4.2;
            for(double edge:{-.62,.62}){
                const auto&stringer=member(parts,{{end,base-.24,v+edge-.06},{start,base+14*rise,v+edge+.06}},"continuous inclined 120x240 mm steel stringer");
                require(stringer.points.size()==8,"stringer should be a closed eight-corner section");
                // Each actual corner belongs to one of the two parallel slope
                // planes. An enclosing diagonal box cannot satisfy this test.
                for(const auto&p:stringer.points){const double top=base+(start-p[0])/4.2*(14*rise);require(std::min(std::abs(p[1]-top),std::abs(p[1]-(top-.24)))<epsilon,"stringer has a tall vertical fill instead of a constant-depth slope");}
            }
            for(double edge:{-.64,.64})for(unsigned post_number=1;post_number<4;++post_number){
                const double t=post_number/4.,guard_end=flight==0?end:-15.455;
                const double u=start+(guard_end-start)*t,foot=base+14*rise*t;
                const auto&post=member(parts,{{u-.0275,foot,v+edge-.0275},{u+.0275,foot+.96,v+edge+.0275}},"flight guard post");
                const double stringer_top=base+(start-u)/4.2*(14*rise);
                require(post.bounds.low[1]<=stringer_top+epsilon&&post.bounds.low[1]>=stringer_top-.24,
                    "flight guard post is not attached to the inclined stringer");
            }
            for(unsigned step=0;step<14;++step){
                const double top=base+rise*(step+1),u=start-(step+.5)*.3,seat_u=start-(step+.65)*.3;
                const auto&pan=member(parts,{{u-.15,top-.10,v-.60},{u+.15,top,v+.60}},"100 mm supported tread pan");
                const auto&seat=member(parts,{{seat_u-.06,top-.18,v-.66},{seat_u+.06,top-.10,v+.66}},"transverse tread seat");
                require(std::abs(seat.bounds.high[1]-pan.bounds.low[1])<epsilon,"seat does not meet tread underside");
                require(seat.bounds.low[2]>v-.68+.015&&seat.bounds.high[2]<v+.68-.015,
                    "exposed seat-end face is coplanar with the stringer exterior");
                const double front=start-step*.3;
                if(lod==graphics::CorridorRenderLod::Near){
                    (void)member(parts,{{front-.068,top+.004,v-.56},{front-.016,top+.004,v+.56}},
                        "inset non-slip tread strip with separated top face");
                    (void)member(parts,{{front,top+.002,v-.56},{front+.012,top+.002,v+.56}},
                        "metal nosing top face supported by the tread edge");
                    (void)member(parts,{{front+.012,top-.014,v-.56},{front+.012,top+.002,v+.56}},
                        "folded metal tread nose projecting beyond the front edge");
                }
                const auto&closed_riser=member(parts,{{front-.035,top-rise,v-.60},{front,top-.10,v+.60}},
                    "closed riser meeting pan underside without overlapping its exposed front");
                require(std::abs(closed_riser.bounds.high[1]-pan.bounds.low[1])<epsilon,
                    "same-facing riser and pan front faces overlap");
                const double stringer_top=base+(start-seat_u)/4.2*(14*rise);
                require(seat.bounds.low[1]<stringer_top-.01&&seat.bounds.high[1]>stringer_top-.24,"seat does not intersect either stringer");
                // Triangle SAT checks empty volume where the old full-height
                // stair masses stood, not merely the absence of a material ID.
                if(top-.32>deck+.12)probe.clear({{u-.08,deck+.10,v-.40},{u+.08,top-.30,v+.40}},"open volume beneath framed flight");
            }
        }
        const double landing=deck+14*rise;
        const auto&slab=member(parts,{{-11.2,landing-.12,v-.60},{-9.8,landing,v+.60}},"thin midlanding slab");
        for(double edge:{-.62,.62}){
            const auto&edge_beam=member(parts,{{-11.2,landing-.24,v+edge-.06},{-9.8,landing,v+edge+.06}},"midlanding edge beam");
            require(edge_beam.bounds.high[1]>=slab.bounds.low[1]&&edge_beam.bounds.low[1]<slab.bounds.low[1],"landing beam misses slab");
            for(double u:{-11.08,-9.92}){
                const auto&post=member(parts,{{u-.07,deck,v+edge-.06},{u+.07,landing-.24,v+edge+.06}},"floor-connected midlanding column");
                require(std::abs(post.bounds.high[1]-edge_beam.bounds.low[1])<epsilon,"column is detached from edge beam");
                for(double du:{-.055,.055})require(std::abs(probe.floor(u+du,v+edge,deck,graphics::rail_station_access_marker)-deck)<.026,"column base is not supported by platform");
            }
        }
        for(double u:{-11.08,-9.92}){
            const auto&crossbeam=member(parts,{{u-.07,landing-.24,v-.66},{u+.07,landing-.12,v+.66}},"inset landing crossbeam");
            require(crossbeam.bounds.low[2]>v-.68+.015&&crossbeam.bounds.high[2]<v+.68-.015,
                "exposed landing crossbeam end is coplanar with edge-beam exterior");
        }
        // Each shared guard junction has exactly one closed post, rather than
        // two same-facing shells causing depth fighting / raytrace self-shadow.
        for(double u:{-11.2,-10.5,-9.8})for(double edge:{-.64,.64})
            (void)member(parts,{{u-.0275,landing,v+edge-.0275},{u+.0275,landing+.96,v+edge+.0275}},"unique joined landing guard post");
        for(const auto junction:std::array<std::array<double,2>,2>{{{-17.545,side*6.55},{-15.455,side*5.23}}})
            (void)member(parts,{{junction[0]-.0275,6.12,junction[1]-.0275},{junction[0]+.0275,7.08,junction[1]+.0275}},"unique bridge/stair-mouth guard post");
        probe.clear({{-10.8,deck+.10,v-.40},{-10.2,landing-.30,v+.40}},"open volume beneath midlanding");
    }
}
}
int main(){try{
    terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;config.amplitude=0;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(24,16,12U);unsigned cases=0;
    for(double length:{65.,165.,205.,245.,305.})for(double angle:{0.,.63,std::numbers::pi*.5})for(unsigned parity:{1U,2U}){
        rail::RailNetwork n;if(parity==2){auto id=n.add_station(24,16,"Parity",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);require(id&&n.remove_station(id),"parity fixture failed");}
        auto id=n.add_station(24,16,"Polish QA",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,length);require(id!=0,"station fixture failed");
        const auto&station=n.stations().back();const double reach=length*.5+40;const graphics::RoadRenderBounds bounds{24-reach,16-reach,24+reach,16+reach};
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}){
            context="length="+std::to_string(length)+" angle="+std::to_string(angle)+" parity="+std::to_string(parity)+" lod="+std::to_string(int(lod));
            const auto hash=n.state_hash();const auto mesh=graphics::build_rail_mesh(n,0,&terrain,&bounds,nullptr,lod);check_frame(mesh,station,angle,lod);require(hash==n.state_hash(),"render changed simulation state");++cases;
        }
    }
    std::cout<<"Station polish structural geometry tests passed: "<<cases<<" length/rotation/parity/LOD cases; actual open volumes, constant-depth stringers, tread seats, landing beams and floor-connected columns.\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
