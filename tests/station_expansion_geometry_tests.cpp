#include "engine/graphics/rail_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

using namespace metroplex;

namespace {
constexpr double tolerance = .002;
using Point = std::array<double, 3>;
std::string context;
void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(context + ": " + message);
}
struct Bounds {
    Point low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
    void add(const Point& p) {
        for (unsigned axis=0; axis<3; ++axis) {
            low[axis]=std::min(low[axis],p[axis]);
            high[axis]=std::max(high[axis],p[axis]);
        }
    }
    double span(unsigned axis) const { return high[axis]-low[axis]; }
    double center(unsigned axis) const { return (high[axis]+low[axis])*.5; }
    bool overlaps(unsigned axis,double a,double b) const {
        return high[axis]>a+tolerance && low[axis]<b-tolerance;
    }
};
struct Component { Bounds bounds; std::uint32_t markers=0; std::size_t triangles=0; std::uint8_t code=0; };
struct MeshView {
    std::vector<Point> points;
    std::map<std::size_t,Component> components;
    MeshView(const graphics::RoadRenderMesh& mesh,const rail::RailStation& station,double heading)
        : points(mesh.vertices.size()) {
        require(!mesh.vertices.empty(),"empty station mesh");
        require(mesh.structural_values.size()==mesh.vertices.size(),"semantic size mismatch");
        require(mesh.indices.size()%3U==0U,"incomplete triangles");
        std::vector<std::size_t> parents(mesh.vertices.size());
        std::iota(parents.begin(),parents.end(),0U);
        const auto root=[&](std::size_t index) {
            while(parents[index]!=index) { parents[index]=parents[parents[index]]; index=parents[index]; }
            return index;
        };
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            for(float coordinate:v.position)require(std::isfinite(coordinate),"nonfinite vertex");
            const double x=v.position[0]-station.x,z=v.position[2]-station.z;
            points[i]={x*std::cos(heading)+z*std::sin(heading),v.position[1]-station.elevation,
                -x*std::sin(heading)+z*std::cos(heading)};
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
            const auto a=mesh.indices[t],b=mesh.indices[t+1U],c=mesh.indices[t+2U];
            require(a<mesh.vertices.size() && b<mesh.vertices.size() && c<mesh.vertices.size(),"invalid vertex index");
            parents[root(b)]=root(a);parents[root(c)]=root(a);
        }
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            auto& component=components[root(i)];component.bounds.add(points[i]);
            component.markers|=mesh.vertices[i].asset_material;component.code=mesh.structural_values[i];
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3U)
            ++components[root(mesh.indices[t])].triangles;
    }
};
bool close(double a,double b) { return std::abs(a-b)<tolerance; }

void check_station(const graphics::RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,graphics::CorridorRenderLod lod,double length) {
    const MeshView view(mesh,station,heading);
    const auto spec=rail::rail_station_spec(station);
    const auto site=rail::rail_station_site_layout(station,heading);
    const bool civic=rail::rail_station_has_civic_concourse(station);
    const bool local=station.layout==rail::RailStationLayout::LocalThreeCar;
    const double half_width=rail::rail_station_platform_half_width(station.layout);
    const double deck=graphics::rail_station_boarding_surface_height(station.layout);
    const double canopy=std::min(length-4.,length*(civic?.72:.62));
    const bool paid_local=local && !civic && station.elevation_mode==rail::RailElevationMode::Surface &&
        !station.document_revision.bound();
    std::vector<std::array<double,2>> roof_segments;
    if(paid_local)roof_segments={{-canopy*.5,-17.85},{-5.00,canopy*.5}};
    else roof_segments={{-canopy*.5,canopy*.5}};
    std::vector<double> expected_supports;
    for(const auto& segment:roof_segments) {
        const unsigned bays=std::max(paid_local?1U:2U,
            static_cast<unsigned>(std::ceil((segment[1]-segment[0])/9.)));
        for(unsigned bay=0;bay<bays;++bay) {
            const double u=segment[0]+(segment[1]-segment[0])*(bay+.5)/bays;
            if(!civic || u<=-8.9 || u>=2.6)expected_supports.push_back(u);
        }
    }
    const double hall_side=(station.id&1U)?1.:-1.;
    std::array<Bounds,2> decks;
    std::array<std::vector<double>,2> posts,lights,fence_posts;
    std::array<std::vector<std::array<double,2>>,2> rear_top_rails;
    std::array<Bounds,2> number_guides;
    unsigned bolt_heads=0,light_count=0;
    std::size_t bolt_triangles=0;
    std::array<std::vector<double>,2> gantry_posts;
    std::size_t boundary_vertices=0;
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];
        if(mesh.structural_values[i]!=graphics::rail_station_visual_code)continue;
        const unsigned platform=view.points[i][2]<0.?0U:1U;
        if(v.asset_material&graphics::rail_station_boarding_deck_marker)decks[platform].add(view.points[i]);
        if(v.asset_material&graphics::rail_station_boundary_marker)++boundary_vertices;
        if(v.asset_material&graphics::rail_station_hanging_guide_marker)number_guides[platform].add(view.points[i]);
        constexpr auto protected_details=graphics::rail_station_boarding_deck_marker |
            graphics::rail_station_boundary_marker | graphics::rail_station_equipment_marker |
            graphics::rail_station_platform_furniture_marker;
        if(v.asset_material&protected_details)
            require(rail::rail_station_site_contains_point(site,v.position[0],v.position[2],tolerance),
                "resized station detail escaped the authoritative protected site");
    }
    for(unsigned platform=0;platform<2U;++platform) {
        const double offset=rail::rail_station_platform_offset(station.layout,platform);
        require(close(decks[platform].span(0),length),"deck length is still tied to layout enum");
        require(close(decks[platform].span(2),half_width*2.),"resizing changed platform width");
        require(close(decks[platform].center(2),offset),"resizing moved a platform laterally");
        require(close(decks[platform].high[1],deck),"resizing changed boarding height");
    }
    for(const auto& [id,component]:view.components) {
        (void)id;
        const auto& b=component.bounds;
        const unsigned platform=b.center(2)<0.?0U:1U;
        if(component.code==graphics::rail_track_visual_code && close(b.span(0),.14) &&
            close(b.span(2),.14) && close(b.span(1),5.20)) {
            gantry_posts[platform].push_back(b.center(0));
            for(unsigned p=0;p<2U;++p)for(double side:{-1.,1.}) {
                const double offset=rail::rail_station_platform_offset(station.layout,p);
                const double tactile=offset+side*(half_width-.45);
                require(!b.overlaps(2,tactile-.15,tactile+.15),"catenary mast obstructs tactile paving");
            }
        }
        if(component.code!=graphics::rail_station_visual_code)continue;
        if(component.markers&graphics::rail_station_bolt_head_marker) {
            ++bolt_heads;bolt_triangles+=component.triangles;
            require(component.triangles==16U,"hex bolt changed its capped topology");
        }
        if(close(b.span(0),.14) && close(b.span(2),half_width*1.60) &&
            close(b.span(1),.19) && close(b.low[1],deck-.08+3.12))
            posts[platform].push_back(b.center(0));
        if((component.markers&graphics::rail_station_equipment_marker) &&
            close(b.span(0),1.92) && close(b.span(2),.23) && close(b.span(1),.095)) {
            ++light_count;lights[platform].push_back(b.center(0));
            if(length>65. || paid_local)require(b.high[1]<deck-.08+3.075-tolerance,
                "long-roof light housing is pierced by a transverse lower flange");
        }
        if((component.markers&graphics::rail_station_boundary_marker) &&
            close(b.span(0),.12) && close(b.span(2),.12) && close(b.span(1),.075)) {
            const double offset=rail::rail_station_platform_offset(station.layout,platform);
            if(close(std::abs(b.center(2)-offset),half_width-.06))fence_posts[platform].push_back(b.center(0));
        }
        if((component.markers&graphics::rail_station_boundary_marker) &&
            b.span(0)>.15 && b.span(2)<.15 && b.low[1]>=deck+1.75-tolerance &&
            b.high[1]<=deck+1.83+tolerance) {
            const double offset=rail::rail_station_platform_offset(station.layout,platform);
            if(close(std::abs(b.center(2)-offset),half_width-.06))
                rear_top_rails[platform].push_back({b.low[0],b.high[0]});
        }
    }
    for(unsigned platform=0;platform<2U;++platform) {
        std::sort(posts[platform].begin(),posts[platform].end());
        std::sort(lights[platform].begin(),lights[platform].end());
        if(lod!=graphics::CorridorRenderLod::Far) {
            auto& gantries=gantry_posts[platform];std::sort(gantries.begin(),gantries.end());
            const double gantry_span=2.*(spec.half_track_length-std::min(13.,spec.half_track_length*.38));
            const unsigned expected_gantries=std::max(2U,1U+static_cast<unsigned>(std::ceil(gantry_span/45.)));
            require(gantries.size()==expected_gantries,"catenary gantry count did not follow station length");
            require(spec.half_track_length+gantries.front()<=13.+tolerance &&
                spec.half_track_length-gantries.back()<=13.+tolerance,
                "long station left contact wire unsupported at an end");
            for(std::size_t i=1;i<gantries.size();++i)
                require(gantries[i]-gantries[i-1]<=45.+tolerance,"catenary support gap exceeds 45 m");
            for(const double u:expected_supports) {
                require(std::any_of(posts[platform].begin(),posts[platform].end(),
                    [&](double post){return close(post,u);}),"missing modular roof support");
            }
            require(posts[platform].size()==expected_supports.size(),"wrong roof support count");
            for(std::size_t i=1;i<posts[platform].size();++i) {
                const double a=posts[platform][i-1],b=posts[platform][i];
                if(civic && a<2.6 && b>-8.9)continue;
                if(paid_local && a<-17.85 && b>-5.00)continue;
                require(b-a<=9.+tolerance,"long roof stretched structural bays beyond 9 m");
            }
            require(lights[platform].size()>=3U,"shortened station lost its roof lights");
            require(canopy*.5+lights[platform].front()<=8.+tolerance &&
                canopy*.5-lights[platform].back()<=8.+tolerance,
                "long roof stretched the unlit terminal sections");
            for(std::size_t i=1;i<lights[platform].size();++i) {
                const double a=lights[platform][i-1],b=lights[platform][i];
                if(civic && a<2.6 && b>-8.9)continue;
                if(paid_local && a<-17.85 && b>-5.00)continue;
                require(b-a<=12.+tolerance,"long roof stretched the lighting pitch");
            }
            if(paid_local)for(const auto& segment:roof_segments) {
                const auto first=std::lower_bound(lights[platform].begin(),lights[platform].end(),segment[0]);
                const auto last=std::upper_bound(lights[platform].begin(),lights[platform].end(),segment[1]);
                require(first!=last,"one surviving roof segment lost all lights");
                require(*first-segment[0]<=8.+tolerance && segment[1]-*(last-1)<=8.+tolerance,
                    "new stairwell roof edge has an overlong unlit section");
            }
        }
        if(local && lod==graphics::CorridorRenderLod::Near) {
            const auto& guide=number_guides[platform];
            require(guide.span(0)<.15 && guide.span(2)>.90,"transverse number guide missing or stretched");
            require(guide.low[1]>=deck+2.50-tolerance,"number guide lost head clearance");
            for(double post:posts[platform])
                require(!guide.overlaps(0,post-.30,post+.30),"resizing put the transverse guide through a support bay");
        }
        if(local) {
            auto& rear=fence_posts[platform];std::sort(rear.begin(),rear.end());
            require(!rear.empty(),"resized Local lost rear boundary posts");
            const double hall_u=(site.hall.center_x-station.x)*std::cos(heading)+
                (site.hall.center_z-station.z)*std::sin(heading);
            const double hall_v=-(site.hall.center_x-station.x)*std::sin(heading)+
                (site.hall.center_z-station.z)*std::cos(heading);
            for(std::size_t i=1;i<rear.size();++i) {
                const double a=rear[i-1],b=rear[i];
                if((platform==1U)==(hall_v>0.) &&
                    a<hall_u+site.hall.width*.5+.15 && b>hall_u-site.hall.width*.5-.15)continue;
                require(b-a<=(lod==graphics::CorridorRenderLod::Far?6.5:3.25)+tolerance,
                    "long rear fence stretched panels instead of repeating them");
            }
            auto& spans=rear_top_rails[platform];std::sort(spans.begin(),spans.end());
            double enclosed_until=4.75;
            for(const auto& span:spans) {
                if(span[0]>enclosed_until+tolerance)break;
                enclosed_until=std::max(enclosed_until,span[1]);
            }
            require(enclosed_until>=7.55-tolerance,
                "resized Local retained a public rear entrance around the ticket gates");
        }
    }
    require(boundary_vertices<=12000U+static_cast<std::size_t>(length)*160U,"boundary exceeded linear geometry budget");
    require(local?boundary_vertices>0U:boundary_vertices==0U,"side fence applied to wrong topology");
    require(bolt_heads==(local && lod==graphics::CorridorRenderLod::Near?32U:0U),"extension changed fixed hex bolt budget");
    require(bolt_triangles<=512U,"extension multiplied decorative bolt triangles");
    for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
        const auto first=mesh.indices[t];
        if(mesh.structural_values[first]!=graphics::rail_station_visual_code)continue;
        const auto markers=mesh.vertices[first].asset_material;
        Bounds b;for(unsigned corner=0;corner<3U;++corner)b.add(view.points[mesh.indices[t+corner]]);
        if(b.overlaps(0,-length*.5,length*.5) && b.overlaps(1,.23,5.08))
            for(unsigned track=0;track<spec.tracks;++track) {
                const double offset=rail::rail_station_track_offset(station.layout,track);
                require(!b.overlaps(2,offset-1.499,offset+1.499),"station triangle blocks a running-track envelope");
            }
        if(markers&graphics::rail_station_boundary_marker) {
            if(paid_local && b.overlaps(1,deck+.02,deck+2.20) &&
                b.overlaps(2,hall_side>0.?6.45:-7.10,hall_side>0.?7.10:-6.45))
                require(!b.overlaps(0,-3.60,-1.40),"boundary blocks the paid hall exit");
            for(unsigned platform=0;platform<2U;++platform) {
                const double offset=rail::rail_station_platform_offset(station.layout,platform);
                if(b.overlaps(0,-length*.5+.4,length*.5-.4) && b.overlaps(1,deck-.01,deck+1.45))
                    for(double side:{-1.,1.}) {
                        const double tactile=offset+side*(half_width-.45);
                        require(!b.overlaps(2,tactile-.15,tactile+.15),"fence reaches tactile paving");
                    }
            }
        }
        if(local && (markers&graphics::rail_station_platform_furniture_marker) &&
            b.overlaps(0,-3.60,-1.40) && b.overlaps(1,deck+.02,deck+2.20))
            for(unsigned platform=0;platform<2U;++platform) {
                const double offset=rail::rail_station_platform_offset(station.layout,platform);
                const double side=offset<0.?-1.:1.;
                if(side!=hall_side)continue;
                const double a=offset+side*.60,c=offset+side*half_width;
                require(!b.overlaps(2,std::min(a,c),std::max(a,c)),"furniture blocks the paid hall exit");
            }
        if(paid_local && (markers&(graphics::rail_station_platform_furniture_marker |
            graphics::rail_station_equipment_marker)) &&
            b.overlaps(0,-17.60,-5.60) && b.overlaps(1,deck+.001,8.319))
            for(double side:{-1.,1.})
                require(!b.overlaps(2,side*5.87-.60,side*5.87+.60),
                    "resized Local furniture or equipment blocks paid footbridge stairs: triangle="+
                    std::to_string(t/3U)+" markers="+std::to_string(markers)+
                    " u=["+std::to_string(b.low[0])+","+std::to_string(b.high[0])+
                    "] y=["+std::to_string(b.low[1])+","+std::to_string(b.high[1])+
                    "] v=["+std::to_string(b.low[2])+","+std::to_string(b.high[2])+"]");
        if(civic && (markers&(graphics::rail_station_platform_furniture_marker |
            graphics::rail_station_equipment_marker)) && b.overlaps(0,-8.9,2.6) && b.overlaps(1,deck+.001,5.739))
            for(unsigned platform=0;platform<2U;++platform) {
                const double offset=rail::rail_station_platform_offset(station.layout,platform);
                require(!b.overlaps(2,offset-.849,offset+.849),"short island station furniture blocks civic stair well");
            }
    }
    std::cout<<context<<" vertices="<<mesh.vertices.size()<<" lights="<<light_count
        <<" bolts="<<bolt_heads<<" boundary="<<boundary_vertices<<'\n';
}
void check_end_culling(const rail::RailNetwork& network,
    const terrain::TerrainHeightfield& terrain,graphics::CorridorRenderLod lod) {
    const auto& station=network.stations().front();
    const double angle=network.station_heading_radians(station.id);
    const double half_length=rail::rail_station_spec(station).platform_length*.5;
    const auto deck_vertices=[](const graphics::RoadRenderMesh& mesh) {
        return std::count_if(mesh.vertices.begin(),mesh.vertices.end(),[](const auto& vertex) {
            return (vertex.asset_material&graphics::rail_station_boarding_deck_marker)!=0U;
        });
    };
    const auto full_deck_count=deck_vertices(graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod));
    require(full_deck_count>=16,"unculled station lacks continuous boarding decks");
    for(double end:{-1.,1.}) {
        const double x=station.x+std::cos(angle)*end*(half_length-1.);
        const double z=station.z+std::sin(angle)*end*(half_length-1.);
        const graphics::RoadRenderBounds bounds{x-9.,z-9.,x+9.,z+9.};
        require(station.x<bounds.minimum_x || station.x>bounds.maximum_x ||
            station.z<bounds.minimum_y || station.z>bounds.maximum_y,"end-view fixture includes station center");
        const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,&bounds,nullptr,lod);
        require(deck_vertices(mesh)==full_deck_count,"visible 15-car station end vanished when center left render bounds");
    }
    const graphics::RoadRenderBounds distant{station.x+500.,station.z+500.,station.x+510.,station.z+510.};
    require(deck_vertices(graphics::build_rail_mesh(network,0.,&terrain,&distant,nullptr,lod))==0,
        "fully distant station escaped culling");
    const graphics::RoadRenderBounds invalid{10.,10.,-10.,-10.};
    require(deck_vertices(graphics::build_rail_mesh(network,0.,&terrain,&invalid,nullptr,lod))==0,
        "invalid render bounds accepted a station");
}

// Compatibility layouts share independent longitudinal dimensions, while
// LegacyCompact intentionally keeps its old ground-level boarding contract.
// Smoke their entire preset/LOD matrix without claiming modern train clearance.
void compatibility_cases(const terrain::TerrainHeightfield& terrain) {
    for(auto layout:{rail::RailStationLayout::LegacyCompact,rail::RailStationLayout::CorridorThreeCar})
        for(double length:{65.,165.,205.,245.,305.}) {
            rail::RailNetwork network;
            const auto id=network.add_station(24.,16.,"Compatibility",terrain,2U,
                rail::RailElevationMode::Surface,{},layout,.63,length);
            require(id!=0U,"could not construct compatibility layout preset");
            const auto& station=network.stations().front();
            const auto spec=rail::rail_station_spec(station);
            const auto site=rail::rail_station_site_layout(station,.63);
            const double half_width=rail::rail_station_platform_half_width(layout);
            const double deck=graphics::rail_station_boarding_surface_height(layout);
            const double canopy=std::min(length-4.,length*.62);
            const unsigned bays=std::max(2U,static_cast<unsigned>(std::ceil(canopy/9.)));
            for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
                context="compatibility layout="+std::to_string(int(layout))+" length="+
                    std::to_string(length)+" lod="+std::to_string(int(lod));
                const auto hash=network.state_hash();
                const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod);
                const MeshView view(mesh,station,.63);
                std::array<unsigned,2> decks{},roof_posts{};
                std::array<std::vector<double>,2> gantries;
                for(std::size_t i=0;i<mesh.vertices.size();++i)
                    if(mesh.structural_values[i]==graphics::rail_station_visual_code)
                        require(rail::rail_station_site_contains_point(site,mesh.vertices[i].position[0],
                            mesh.vertices[i].position[2],tolerance),"compatibility geometry escaped site reservation");
                for(const auto& [component_id,component]:view.components) {
                    (void)component_id;const auto& b=component.bounds;
                    const unsigned platform=b.center(2)<0.?0U:1U;
                    if(component.code==graphics::rail_station_visual_code &&
                        close(b.span(0),length) && close(b.span(2),half_width*2.) && close(b.high[1],deck)) {
                        ++decks[platform];
                        require(close(b.center(2),rail::rail_station_platform_offset(layout,platform)),
                            "compatibility resizing changed platform centre");
                    }
                    if(component.code==graphics::rail_station_visual_code && close(b.span(0),.14) &&
                        close(b.span(2),half_width*1.60) && close(b.span(1),.19) &&
                        close(b.low[1],deck-.08+3.12)) {
                        ++roof_posts[platform];
                        require(std::abs(b.center(0))<=canopy*.5+tolerance,"roof support escaped canopy");
                    }
                    if(component.code==graphics::rail_track_visual_code && close(b.span(0),.14) &&
                        close(b.span(2),.14) && close(b.span(1),5.20)) {
                        gantries[platform].push_back(b.center(0));
                        if(layout==rail::RailStationLayout::CorridorThreeCar)
                            require(std::abs(b.center(2))-.07>=
                                std::abs(rail::rail_station_platform_offset(layout,platform))+half_width,
                                "Corridor catenary mast obstructs platform/tactile edge");
                    }
                }
                for(unsigned platform=0;platform<2U;++platform) {
                    require(decks[platform]==1U,"compatibility deck did not honor independent length");
                    require(roof_posts[platform]==(lod==graphics::CorridorRenderLod::Far?0U:bays),
                        "compatibility roof modules did not follow length/LOD");
                    if(lod==graphics::CorridorRenderLod::Far)continue;
                    auto& supports=gantries[platform];std::sort(supports.begin(),supports.end());
                    require(supports.size()>=2U,"compatibility catenary supports missing");
                    require(spec.half_track_length+supports.front()<=13.+tolerance &&
                        spec.half_track_length-supports.back()<=13.+tolerance,"compatibility unsupported wire end");
                    for(std::size_t i=1;i<supports.size();++i)
                        require(supports[i]-supports[i-1]<=45.+tolerance,"compatibility catenary span too long");
                }
                require(hash==network.state_hash(),"compatibility render changed persistent state");
                std::cout<<context<<" vertices="<<mesh.vertices.size()<<'\n';
            }
        }
}

} // namespace

int main() {
    try {
        terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;
        config.water_level=-100.;config.amplitude=0.;
        terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(0.,0.,8U);
        for(auto layout:{rail::RailStationLayout::LocalThreeCar,rail::RailStationLayout::CentralTenCar})
            for(double length:{65.,165.,205.,245.,305.})for(double angle:{0.,.63,std::numbers::pi*.5}) {
                rail::RailNetwork network;
                const auto id=network.add_station(24.,16.,"Expansion",terrain,2U,
                    rail::RailElevationMode::Surface,{},layout,angle,length);
                require(id!=0U,"could not create independently sized station");
                const auto& station=network.stations().front();
                const double heading=network.station_heading_radians(id);
                const auto spec=rail::rail_station_spec(station);
                require(spec.platforms==2U && spec.tracks==(layout==rail::RailStationLayout::LocalThreeCar?2U:4U),
                    "station length changed side/island topology");
                for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
                    context="layout="+std::to_string(int(layout))+" length="+std::to_string(length)+
                        " angle="+std::to_string(angle)+" lod="+std::to_string(int(lod));
                    const auto hash=network.state_hash();
                    const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod);
                    check_station(mesh,station,heading,lod,length);
                    if(length==305.)check_end_culling(network,terrain,lod);
                    require(hash==network.state_hash(),"render mutated station state");
                }
            }
        compatibility_cases(terrain);
        std::cout<<"Independent station length geometry tests passed\n";
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
}
