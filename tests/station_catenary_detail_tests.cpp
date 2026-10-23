#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_local_access.h"
#include "station_geometry_probe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace metroplex;
namespace {
using Point=std::array<double,3>;
constexpr double epsilon=.002;
std::string context;
void require(bool condition,const std::string& message) {
    if(!condition)throw std::runtime_error(context+": "+message);
}
bool close(double a,double b) {return std::abs(a-b)<epsilon;}
struct Bounds {
    Point low{1e9,1e9,1e9},high{-1e9,-1e9,-1e9};
    void add(const Point& p) {for(unsigned i=0;i<3U;++i){low[i]=std::min(low[i],p[i]);high[i]=std::max(high[i],p[i]);}}
    double span(unsigned i)const{return high[i]-low[i];}
    double middle(unsigned i)const{return (high[i]+low[i])*.5;}
    bool overlaps(unsigned i,double a,double b)const{return high[i]>a+epsilon && low[i]<b-epsilon;}
};
struct Component {Bounds bounds;std::vector<std::uint32_t> vertices;std::uint8_t code=0;std::uint32_t marker=0;};
struct Probe {
    const graphics::RoadRenderMesh& mesh;
    std::vector<Point> points;
    std::map<std::size_t,Component> components;
    Probe(const graphics::RoadRenderMesh& input,const rail::RailStation& station,double heading):mesh(input) {
        require(mesh.vertices.size()==mesh.structural_values.size(),"semantic count mismatch");
        require(mesh.indices.size()%3U==0U,"incomplete triangle");
        std::vector<std::size_t> parents(mesh.vertices.size());std::iota(parents.begin(),parents.end(),0U);
        const auto root=[&](std::size_t i){while(parents[i]!=i){parents[i]=parents[parents[i]];i=parents[i];}return i;};
        for(const auto& v:mesh.vertices) {
            for(float p:v.position)require(std::isfinite(p),"nonfinite coordinate");
            const double x=v.position[0]-station.x,z=v.position[2]-station.z;
            points.push_back({x*std::cos(heading)+z*std::sin(heading),v.position[1]-station.elevation,
                -x*std::sin(heading)+z*std::cos(heading)});
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
            const auto a=mesh.indices[t],b=mesh.indices[t+1U],c=mesh.indices[t+2U];
            require(a<points.size() && b<points.size() && c<points.size(),"out-of-range index");
            parents[root(b)]=root(a);parents[root(c)]=root(a);
            if(mesh.structural_values[a]==graphics::rail_track_visual_code &&
                (mesh.vertices[a].asset_material&graphics::rail_catenary_detail_marker)) {
                const Point ab{points[b][0]-points[a][0],points[b][1]-points[a][1],points[b][2]-points[a][2]};
                const Point ac{points[c][0]-points[a][0],points[c][1]-points[a][1],points[c][2]-points[a][2]};
                const Point cross{ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
                require(cross[0]*cross[0]+cross[1]*cross[1]+cross[2]*cross[2]>1.e-14,"degenerate catenary face");
            }
        }
        for(std::size_t i=0;i<points.size();++i) {
            auto& c=components[root(i)];c.bounds.add(points[i]);c.vertices.push_back(static_cast<std::uint32_t>(i));
            c.code=mesh.structural_values[i];c.marker|=mesh.vertices[i].asset_material;
        }
    }
    Point end(const Component& c,unsigned end_index)const {
        require(c.vertices.size()==8U,"member is not an eight-corner solid");
        Point p{};for(unsigned k=0;k<4U;++k)for(unsigned axis=0;axis<3U;++axis)
            p[axis]+=points[c.vertices[end_index*4U+k]][axis]*.25;
        return p;
    }
};
terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;
    config.water_level=-100.;config.amplitude=0.;config.sample_spacing=4.;
    terrain::TerrainHeightfield result(config);(void)result.update_residency(0.,0.,8U);return result;
}
std::size_t marked_vertices(const graphics::RoadRenderMesh& mesh) {
    std::size_t count=0U;for(std::size_t i=0;i<mesh.vertices.size();++i)
        if(mesh.structural_values[i]==graphics::rail_track_visual_code &&
            (mesh.vertices[i].asset_material&graphics::rail_catenary_detail_marker))++count;
    return count;
}
double actual_pantograph_peak() {
    rail::TrainDocument train{"Catenary interface",{}};
    rail::TrainCar car{};car.asset={assets::make_test_asset_uuid(42U),1U};car.motor=true;car.length=19.35;
    train.cars.push_back(car);
    const auto mesh=graphics::build_commuter_train_visual(train,std::array<graphics::RailPresetPlacement,1>{{{0,0,0,0}}});
    double peak=0.;for(const auto& vertex:mesh.vertices)peak=std::max(peak,double(vertex.position[1]));
    require(close(peak,5.079),"existing raised pantograph envelope changed");return peak;
}

void check_geometry(const graphics::RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,graphics::CorridorRenderLod lod,double pantograph_peak) {
    const bool fine=lod==graphics::CorridorRenderLod::Near;
    const Probe probe(mesh,station,heading);
    const auto count=marked_vertices(mesh);
    if(lod==graphics::CorridorRenderLod::Far){require(count==0U,"Far gained close catenary hardware");return;}
    require(count>0U,"reference catenary is absent");
    const auto spec=rail::rail_station_spec(station);
    const double extent=2.*(spec.half_track_length-std::min(13.,spec.half_track_length*.38));
    const unsigned gantries=std::max(2U,1U+static_cast<unsigned>(std::ceil(extent/45.)));
    const unsigned segments=std::clamp(static_cast<unsigned>(std::ceil((extent/(gantries-1U))/(fine?6.:12.))),2U,8U);
    require(count<=(fine?950U:450U)*gantries+(fine?50U:16U)*segments*(gantries-1U),"catenary exceeded bounded linear budget");
    const auto site=rail::rail_station_site_layout(station,heading);
    require(close(site.footprint.depth,22.),"catenary widened station reservation");
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];
        if(mesh.structural_values[i]!=graphics::rail_track_visual_code ||
            !(v.asset_material&graphics::rail_catenary_detail_marker))continue;
        require(v.asset_material==graphics::rail_catenary_detail_marker && v.road_flags==0U && v.road_profile==0U,
            "catenary entered authored, road, emissive or smooth-normal shader route");
        require(probe.points[i][1]>=5.05-epsilon && probe.points[i][1]<=6.02+epsilon,"catenary exceeded explicit height envelope");
        require(rail::rail_station_site_contains_point(site,v.position[0],v.position[2],epsilon),"catenary escaped protected site");
    }
    using Segment=std::array<Point,2>;
    std::array<std::vector<Segment>,2> messengers;
    std::array<std::vector<Point>,2> dropper_tops;
    std::array<std::set<long long>,2> base_masts,extensions,hangers;
    unsigned sheds=0U,contact_clamps=0U,upper_clamps=0U,contacts=0U,crossarms=0U;
    std::vector<const Component*> tall_members;
    double highest=0.;
    for(const auto& [id,c]:probe.components) {
        (void)id;const auto& b=c.bounds;
        if(c.code!=graphics::rail_track_visual_code)continue;
        const unsigned side=b.middle(2)<0.?0U:1U;
        const auto ukey=std::llround(b.middle(0)*1000.);
        if(!(c.marker&graphics::rail_catenary_detail_marker)) {
            if(close(b.span(0),.14) && close(b.span(2),.14) && close(b.span(1),5.20))base_masts[side].insert(ukey);
            if(c.vertices.size()==4U && close(b.low[1],5.05) && close(b.high[1],5.05) &&
                close(b.span(0),spec.half_track_length*2.) && close(b.span(2),.036))++contacts;
            // The old transverse slab is replaced, never concealed in a truss.
            require(!(close(b.low[1],5.15) && close(b.span(1),.13) && b.span(2)>13.),"duplicate old crossbeam survives");
            continue;
        }
        highest=std::max(highest,b.high[1]);
        if(b.high[1]>5.30+epsilon) {
            // Entire solid bounds, not its centre, must miss the protected
            // bridge/stair interval. This includes the tight 205 m preset.
            require(!b.overlaps(0,graphics::local_station_access::roof_well_first,
                graphics::local_station_access::roof_well_last),"tall portal intersects bridge/stair well");
            tall_members.push_back(&c);
        }
        if(close(b.span(0),.14) && close(b.span(2),.14) && close(b.low[1],5.28) && close(b.high[1],6.02))
            extensions[side].insert(ukey);
        if(c.vertices.size()==24U) {
            ++sheds;require(close(b.span(0),.17) && close(b.span(2),.17) && close(b.span(1),.035),"insulator shed lost tapered profile");
            require(b.low[1]>=5.235-epsilon && b.high[1]<=5.400+epsilon,"shed detached from hanger zone");
        }
        if(c.vertices.size()==8U && close(b.span(0),fine?.029:.045) &&
            close(b.span(2),fine?.029:.045) && close(b.low[1],5.20) && close(b.high[1],5.46))
            hangers[side].insert(ukey);
        if(c.vertices.size()==8U && close(b.span(0),.50) && close(b.span(2),.055) && close(b.middle(1),5.46))++crossarms;
        if(close(b.span(0),.07) && close(b.span(2),.05) && close(b.low[1],5.05) && close(b.span(1),.02))++contact_clamps;
        if(close(b.span(0),.075) && close(b.span(2),.048) && close(b.span(1),.024))++upper_clamps;
        if(close(b.span(0),.014) && close(b.span(2),.014) && close(b.low[1],5.05) && b.high[1]<=5.20+epsilon) {
            dropper_tops[side].push_back({b.middle(0),b.high[1],b.middle(2)});
            require(b.span(1)>=.08-epsilon,"dropper has no messenger separation");
        }
        if(c.vertices.size()==8U && b.span(0)>1. && b.low[1]>5.11 && b.high[1]<5.22 && close(b.span(2),.018)) {
            const auto a=probe.end(c,0U),d=probe.end(c,1U);messengers[side].push_back({a,d});
            require(b.low[1]>pantograph_peak+.025,"messenger enters actual pantograph envelope");
        }
        if(b.low[1]<pantograph_peak+.005) {
            require(b.span(0)<=.075+epsilon && b.span(2)<=.05+epsilon && b.low[1]>=5.05-epsilon,
                "rigid support intrudes into collector contact region");
        }
    }
    require(close(highest,6.02),"reference portal depth disappeared");
    require(contacts==2U,"physical contact ribbons moved or duplicated");
    require(crossarms==gantries*2U,"crossarms fail to meet both truss faces");
    const unsigned droppers=fine?(gantries+(gantries-1U)*(segments-1U))*2U:0U;
    require(sheds==(fine?gantries*6U:0U),"wrong insulator shed LOD/count");
    require(contact_clamps==droppers && upper_clamps==droppers,"dropper is missing an endpoint clamp");
    for(unsigned side=0U;side<2U;++side) {
        require(base_masts[side].size()==gantries,"original mast grid changed");
        require(extensions[side]==base_masts[side],"tall truss is not carried by each existing mast");
        require(hangers[side]==base_masts[side],"messenger support not anchored at every portal");
        require(dropper_tops[side].size()==droppers/2U,"wrong physical dropper count");
        auto& wires=messengers[side];
        require(wires.size()==(gantries-1U)*segments,"messenger polyline has missing spans");
        std::sort(wires.begin(),wires.end(),[](const Segment&a,const Segment&b){return a[0][0]<b[0][0];});
        require(close(wires.front()[0][0],-extent*.5) && close(wires.back()[1][0],extent*.5),"messenger does not reach outer supports");
        for(std::size_t i=1;i<wires.size();++i)for(unsigned axis=0;axis<3U;++axis)
            require(close(wires[i-1U][1][axis],wires[i][0][axis]),"messenger endpoints do not meet");
        for(const auto& top:dropper_tops[side]) {
            require(std::any_of(wires.begin(),wires.end(),[&](const Segment& segment){
                for(const auto& endpoint:segment)if(close(top[0],endpoint[0]) && close(top[1],endpoint[1]) && close(top[2],endpoint[2]))return true;
                return false;}),"dropper terminates in air rather than at messenger endpoint");
            require(close(top[2],rail::rail_station_track_offset(station.layout,side)),"dropper misses contact ribbon laterally");
        }
    }
    // A pitched roof's enclosing box fills the air beside its slope. Test its
    // actual faces against each complete portal-member box; checking only the
    // component boxes falsely turns that empty air into a collision.
    for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
        const auto first=mesh.indices[t];
        if(mesh.structural_values[first]!=graphics::rail_station_visual_code ||
            !(mesh.vertices[first].asset_material&graphics::rail_station_access_marker))continue;
        station_geometry_test::Triangle triangle{};
        for(unsigned c=0;c<3U;++c){triangle.p[c]=probe.points[mesh.indices[t+c]];triangle.bounds.add(triangle.p[c]);}
        for(const auto* member:tall_members)
            require(!triangle.intersects({member->bounds.low,member->bounds.high}),
                "tall catenary member intersects actual paid-access geometry");
    }
    std::cout<<context<<" catenary_vertices="<<count<<" portals="<<gantries<<" droppers="<<droppers<<'\n';
}
void geometry_cases(const terrain::TerrainHeightfield& terrain,double pantograph_peak) {
    for(double length:{65.,165.,205.,245.,305.})for(double angle:{0.,.63,std::numbers::pi*.5}) {
        rail::RailNetwork network;
        const auto id=network.add_station(24.,16.,"Catenary",terrain,2U,rail::RailElevationMode::Surface,{},
            rail::RailStationLayout::LocalThreeCar,angle,length);
        require(id!=0U,"fixture creation failed");
        const auto& station=network.stations().front();const double heading=network.station_heading_radians(id);
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            context="length="+std::to_string(length)+" heading="+std::to_string(heading)+" lod="+std::to_string(int(lod));
            const auto hash=network.state_hash();const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod);
            require(hash==network.state_hash(),"catenary mutated station state");check_geometry(mesh,station,heading,lod,pantograph_peak);
        }
    }
}
void excluded_cases(const terrain::TerrainHeightfield& terrain) {
    struct Case{rail::RailStationLayout layout;rail::RailElevationMode mode;bool civic;bool bound;};
    const std::array cases{
        Case{rail::RailStationLayout::LocalThreeCar,rail::RailElevationMode::Surface,true,false},
        Case{rail::RailStationLayout::LocalThreeCar,rail::RailElevationMode::Surface,false,true},
        Case{rail::RailStationLayout::LocalThreeCar,rail::RailElevationMode::Elevated,false,false},
        Case{rail::RailStationLayout::LocalThreeCar,rail::RailElevationMode::Underground,false,false},
        Case{rail::RailStationLayout::CentralTenCar,rail::RailElevationMode::Surface,false,false},
        Case{rail::RailStationLayout::CorridorThreeCar,rail::RailElevationMode::Surface,false,false},
        Case{rail::RailStationLayout::LegacyCompact,rail::RailElevationMode::Surface,false,false}};
    for(const auto& test:cases) {
        rail::RailNetwork network;rail::StationDocumentRevision document{};
        if(test.bound){document.kind=rail::StationDocumentKind::SurfaceSidePlatform;
            document.recipe_revision=rail::rail_surface_side_platform_recipe_revision;
            document.source_asset={assets::make_test_asset_uuid(42U),1U};document.layout_hash=1U;}
        const auto id=network.add_station(24.,16.,"Excluded",terrain,2U,test.mode,document,test.layout,.63);
        require(id!=0U,"excluded fixture creation failed");
        auto state=network.capture_persistent_state();state.stations.front().civic_concourse=test.civic;
        require(network.restore_persistent_state(state),"excluded fixture restore failed");
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            context="excluded layout="+std::to_string(int(test.layout))+" mode="+std::to_string(int(test.mode));
            require(marked_vertices(graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod))==0U,
                "photo catenary leaked into an excluded station variant");
        }
    }
}
} // namespace
int main() {
    try {const auto terrain=flat_terrain();geometry_cases(terrain,actual_pantograph_peak());excluded_cases(terrain);
        std::cout<<"Station catenary detail tests passed\n";
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
