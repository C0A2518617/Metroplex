#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_boarding_marks.h"
#include "engine/graphics/rail_station_static_equipment.h"
#include "shaders/station_lighting.h"

#include <algorithm>
#include <array>
#include <cmath>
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
using Point=std::array<double,3>;
constexpr double tolerance=.002;
std::string context;
void require(bool value,const std::string& message) {
    if(!value)throw std::runtime_error(context+": "+message);
}
Point subtract(const Point&a,const Point&b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
Point cross(const Point&a,const Point&b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
double dot(const Point&a,const Point&b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
struct Box {
    Point low{1e9,1e9,1e9},high{-1e9,-1e9,-1e9};
    void add(const Point&p){for(unsigned a=0;a<3;++a){low[a]=std::min(low[a],p[a]);high[a]=std::max(high[a],p[a]);}}
    double span(unsigned a)const{return high[a]-low[a];}
    double center(unsigned a)const{return (high[a]+low[a])*.5;}
    bool contains(const Point&p,double margin=0.)const{for(unsigned a=0;a<3;++a)if(p[a]<low[a]-margin||p[a]>high[a]+margin)return false;return true;}
    Box expanded(double by)const{auto b=*this;for(unsigned a=0;a<3;++a){b.low[a]-=by;b.high[a]+=by;}return b;}
    bool overlaps(const Box&b)const{for(unsigned a=0;a<3;++a)if(high[a]<b.low[a]||low[a]>b.high[a])return false;return true;}
};
struct Triangle {
    std::array<Point,3> p;
    Box bounds;
    unsigned surface=0,code=0;std::uint32_t marker=0;
    bool intersects(const Box&box)const {
        if(!bounds.overlaps(box))return false;
        Point mid{},half{};for(unsigned a=0;a<3;++a){mid[a]=box.center(a);half[a]=box.span(a)*.5;}
        const std::array<Point,3> v{subtract(p[0],mid),subtract(p[1],mid),subtract(p[2],mid)};
        const std::array<Point,3> axes{{{1,0,0},{0,1,0},{0,0,1}}};
        const std::array<Point,3> edges{subtract(v[1],v[0]),subtract(v[2],v[1]),subtract(v[0],v[2])};
        const auto separated=[&](const Point&a){const double r=half[0]*std::abs(a[0])+half[1]*std::abs(a[1])+half[2]*std::abs(a[2]);
            const double x=dot(a,v[0]),y=dot(a,v[1]),z=dot(a,v[2]);return std::min({x,y,z})>r||std::max({x,y,z})<-r;};
        if(separated(cross(edges[0],edges[1])))return false;
        for(const auto&e:edges)for(const auto&a:axes)if(separated(cross(e,a)))return false;
        return true;
    }
    double surface_at(double u,double v)const{
        const auto&a=p[0];const auto&b=p[1];const auto&c=p[2];
        const double d=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2]);
        if(std::abs(d)<1e-12)return -1e9;
        const double x=((b[2]-c[2])*(u-c[0])+(c[0]-b[0])*(v-c[2]))/d;
        const double y=((c[2]-a[2])*(u-c[0])+(a[0]-c[0])*(v-c[2]))/d;
        return x>=-1e-6&&y>=-1e-6&&x+y<=1.000001?x*a[1]+y*b[1]+(1-x-y)*c[1]:-1e9;
    }
};
struct Component {Box box;unsigned surface=0,code=0;std::uint32_t marker=0;std::size_t vertex_count=0;};
struct Probe {
    const graphics::RoadRenderMesh& mesh;
    std::vector<Point> points;
    std::vector<Triangle> triangles;
    std::map<std::size_t,Component> components;
    std::array<std::size_t,256> station_surfaces{};
    std::size_t station_triangles=0,track_triangles=0;
    Probe(const graphics::RoadRenderMesh&m,const rail::RailStation&s,double heading):mesh(m){
        require(m.structural_values.size()==m.vertices.size(),"semantic stream mismatch");
        require(m.indices.size()%3==0,"incomplete triangle");
        std::vector<std::size_t> parent(m.vertices.size());std::iota(parent.begin(),parent.end(),0U);
        const auto root=[&](std::size_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
        for(std::size_t i=0;i<m.vertices.size();++i){const auto&v=m.vertices[i];
            for(float p:v.position)require(std::isfinite(p),"nonfinite coordinate");
            for(float c:v.color)require(std::isfinite(c),"nonfinite color");
            for(float uv:v.road_coordinates)require(std::isfinite(uv),"nonfinite construction UV");
            const double x=v.position[0]-s.x,z=v.position[2]-s.z;
            points.push_back({x*std::cos(heading)+z*std::sin(heading),v.position[1]-s.elevation,-x*std::sin(heading)+z*std::cos(heading)});
            if(m.structural_values[i]==graphics::rail_station_visual_code)++station_surfaces[(v.road_flags>>graphics::road_render_surface_shift)&255U];
            if(m.structural_values[i]==graphics::rail_station_visual_code && v.road_profile==0U &&
                (v.road_flags&0x80000000U)==0U && (v.asset_material&0x40000000U)==0U &&
                (v.road_flags&graphics::rail_station_fixture_bounce_flag)!=0U) {
                const auto surface=(v.road_flags>>graphics::road_render_surface_shift)&255U;
                require(m.structural_values[i]==graphics::rail_station_visual_code&&v.road_profile==0U,
                    "fixture bounce tagged a track/actor/road");
                require(surface==9U||surface==10U||surface==17U||surface==20U,
                    "fixture bounce tagged a floor, glass, emitter or sign surface");
                require(!(v.asset_material&(graphics::rail_name_text_marker|graphics::rail_station_sign_structure_marker)),
                    "fixture bounce tagged sign ink or sign structure");
                require(v.color[3]>=1.f&&v.color[3]<=1.18001f,"fixture bounce alpha payload exceeded bounds");
            }
        }
        for(std::size_t i=0;i<m.indices.size();i+=3){Triangle t;const auto first=m.indices[i];require(first<m.vertices.size(),"invalid triangle index");
            t.code=m.structural_values[first];t.surface=(m.vertices[first].road_flags>>graphics::road_render_surface_shift)&255U;t.marker=m.vertices[first].asset_material;
            for(unsigned c=0;c<3;++c){const auto index=m.indices[i+c];require(index<m.vertices.size(),"invalid triangle index");t.p[c]=points[index];t.bounds.add(t.p[c]);parent[root(index)]=root(first);
                if(t.surface>=12&&t.surface<=16&&t.code==graphics::rail_station_visual_code)
                    require(((m.vertices[index].road_flags>>graphics::road_render_surface_shift)&255U)==t.surface&&m.structural_values[index]==t.code,"triangle mixes photo-material meanings");}
            if(t.code==graphics::rail_station_visual_code)++station_triangles;
            if(t.code==graphics::rail_track_visual_code)++track_triangles;
            if(t.code==graphics::rail_station_visual_code)triangles.push_back(t);
        }
        // UV seams duplicate timber corners without disconnecting the physical
        // slat. Weld coincident timber corners for attachment/component probes.
        std::map<std::array<float,3>,std::size_t> timber_corners;
        for(std::size_t i=0;i<m.vertices.size();++i) {
            const auto& v=m.vertices[i];
            if(m.structural_values[i]!=graphics::rail_station_visual_code ||
                ((v.road_flags>>graphics::road_render_surface_shift)&255U)!=graphics::rail_station_wood_surface)continue;
            const std::array<float,3> position{v.position[0],v.position[1],v.position[2]};
            const auto [it,inserted]=timber_corners.emplace(position,i);
            if(!inserted)parent[root(i)]=root(it->second);
        }
        for(std::size_t i=0;i<m.vertices.size();++i){if(m.structural_values[i]!=graphics::rail_station_visual_code)continue;
            auto&part=components[root(i)];part.box.add(points[i]);part.surface=(m.vertices[i].road_flags>>graphics::road_render_surface_shift)&255U;
            part.marker=m.vertices[i].asset_material;part.code=m.structural_values[i];++part.vertex_count;}
    }
    bool floor_at(double u,double v,double height)const{
        for(const auto&t:triangles) {
            if((t.marker&graphics::rail_station_boarding_deck_marker)&&std::abs(t.surface_at(u,v)-height)<tolerance)return true;
        }
        return false;
    }
    bool metal_touches(const Box&b,std::uint32_t marker)const{
        const auto expanded=b.expanded(.003);
        for(const auto&t:triangles)if(t.surface==graphics::rail_station_painted_metal_surface&&(t.marker&marker)&&t.intersects(expanded))return true;
        return false;
    }
    const Component* part(double u,double v,double y,double du,double dv,double dy,std::uint32_t marker)const{
        for(const auto&[id,p]:components){(void)id;if(!(p.marker&marker))continue;
            if(std::abs(p.box.center(0)-u)<tolerance&&std::abs(p.box.center(2)-v)<tolerance&&std::abs(p.box.low[1]-y)<tolerance&&
                std::abs(p.box.span(0)-du)<tolerance&&std::abs(p.box.span(2)-dv)<tolerance&&std::abs(p.box.span(1)-dy)<tolerance)return &p;}
        return nullptr;
    }
};

void verify_material_locations(const Probe&p,const rail::RailStation&s,double heading,graphics::CorridorRenderLod lod){
    const auto site=rail::rail_station_site_layout(s,heading);const auto spec=rail::rail_station_spec(s);
    const double deck=graphics::rail_station_boarding_surface_height(s.layout),half=rail::rail_station_platform_half_width(s.layout);
    for(std::size_t i=0;i<p.mesh.vertices.size();++i){const auto&v=p.mesh.vertices[i];if(p.mesh.structural_values[i]!=graphics::rail_station_visual_code)continue;
        const unsigned surface=(v.road_flags>>graphics::road_render_surface_shift)&255U;if(surface<12||surface>16)continue;
        require(v.road_profile==0&&!(v.road_flags&0x80008000U)&&!(v.asset_material&0x40000000U),"photo finish routed as authored/actor material");
        require(rail::rail_station_site_contains_point(site,v.position[0],v.position[2],tolerance),"photo finish escaped protected footprint");
        const auto&q=p.points[i];const double offset=rail::rail_station_platform_offset(s.layout,q[2]<0?0:1,spec.platforms);
        const double actual_offset=q[2]<0?-std::abs(offset):std::abs(offset),side=q[2]<0?-1.:1.;
        if(surface==graphics::rail_station_edge_plate_surface){
            const double inset=side*(q[2]-(actual_offset-side*half));
            require(inset>=.014&&inset<=.271&&std::abs(q[1]-deck-.006)<tolerance,"coping leaves safe platform nose strip");
            require(std::abs(q[0])<=spec.platform_length*.5-.399,"coping crosses end barrier");
            require(std::abs(v.road_coordinates[0]-q[0])<tolerance&&std::abs(v.road_coordinates[1]-(inset-.015))<tolerance,"edge grooves do not follow station-local metres");
        }else if(surface==graphics::rail_station_weathered_concrete_surface){
            require(q[1]>=-.041&&q[1]<=deck+tolerance,"weathering escaped real slab fascia");
            require(std::abs(v.road_coordinates[1]-(deck-q[1]))<tolerance,"wall streaks not anchored below coping");
        }else if(surface==graphics::rail_station_asphalt_surface){
            require(std::abs(q[1]-deck)<tolerance,"asphalt changed boarding datum");
            require(std::abs(v.road_coordinates[0]-(q[2]-actual_offset))<tolerance&&
                std::abs(v.road_coordinates[1]-(q[0]+spec.platform_length*.5))<tolerance,"asphalt lost local light-pool/finish coordinates");
        }else if(surface==graphics::rail_station_mirror_surface){
            require(lod!=graphics::CorridorRenderLod::Far,"mirror face survived Far LOD");
            require(std::abs(q[0]-side*(spec.platform_length*.5-1.65-.081))<tolerance&&q[1]>=deck+2.069&&q[1]<=deck+2.561&&
                side*(q[2]-actual_offset)>=.664&&side*(q[2]-actual_offset)<=1.336,
                "mirror face is not on its actual terminal equipment panel");
        }else if(surface==graphics::rail_station_roof_panel_surface){
            require(lod!=graphics::CorridorRenderLod::Far,"roof insert survived Far LOD");
            require(std::abs(v.road_coordinates[0]-q[0])<tolerance&&std::abs(v.road_coordinates[1]-(q[2]-actual_offset))<tolerance,
                "roof ribs lost along/across construction coordinates");
            require(q[1]>=deck+3.269&&q[1]<=deck+3.346,"roof insert detached from roof datum");
        }
    }
    if(lod!=graphics::CorridorRenderLod::Far){
        unsigned tactile_strips=0;
        for(const auto&[id,part]:p.components){(void)id;if(part.surface!=graphics::rail_station_tactile_dot_surface)continue;
            ++tactile_strips;const auto&b=part.box;const double side=b.center(2)<0?-1.:1.;
            const double offset=side*std::abs(rail::rail_station_platform_offset(s.layout,0,spec.platforms));
            require(std::abs(b.center(2)-(offset-side*(half-.45)))<tolerance&&std::abs(b.span(2)-.30)<tolerance,
                "Local tactile paving follows fenced rear furniture area instead of real track-facing edge");
            require(std::abs(b.span(0)-(spec.platform_length-.8))<tolerance&&std::abs(b.low[1]-deck-.005)<tolerance,
                "track-facing tactile strip lost its platform length or boarding datum");
            require(p.floor_at(b.center(0),b.center(2),deck),"tactile strip is not supported by platform slab");
        }
        require(tactile_strips==2&&p.station_surfaces[graphics::rail_station_tactile_dot_surface]==8,
            "ordinary Local must have exactly two actual track-facing tactile strips");
        require(p.station_surfaces[12]==8,"expected one thin edge face on each platform");
        require(p.station_surfaces[13]==48&&p.station_surfaces[14]==8,"slab no longer has separated fascia/top faces");
        require(p.station_surfaces[15]==8,"expected one real mirror face at each relevant platform end");
    }else require(p.station_surfaces[12]==0&&p.station_surfaces[15]==0,"close detail leaked into Far silhouette");
}

void verify_terminal_supports(const Probe&p,const rail::RailStation&s,graphics::CorridorRenderLod lod){
    if(lod==graphics::CorridorRenderLod::Far)return;
    const auto spec=rail::rail_station_spec(s);const double deck=graphics::rail_station_boarding_surface_height(s.layout);
    const double half=rail::rail_station_platform_half_width(s.layout);const auto marker=graphics::rail_station_boarding_deck_marker;
    for(unsigned platform=0;platform<spec.platforms;++platform){const double offset=rail::rail_station_platform_offset(s.layout,platform,spec.platforms);
        for(double end:{-1.,1.}){const double bay=end*(spec.platform_length*.5-3.0);
            for(double side:{-1.,1.}){const double v=offset+side*(half-.16);
                const auto*beam=p.part(bay,v,deck-.48,6.,.32,.26,marker);
                require(beam!=nullptr,"terminal deck has no continuous load-bearing fascia beam");
                for(double along:{-2.6,0.,2.6}){
                    const auto*foot=p.part(bay+along,v,-.04,.48,.30,.17,marker);
                    const auto*pier=p.part(bay+along,v,.13,.15,.15,deck-.61,marker);
                    require(foot&&pier,"terminal support lost foundation or pier");
                    require(foot->box.expanded(.003).overlaps(pier->box)&&pier->box.expanded(.003).overlaps(beam->box),"terminal deck support chain has a gap");
                    require(p.floor_at(bay+along,v,deck),"terminal support has no continuous boarding slab above");
                }
            }
            for(double along:{-2.6,0.,2.6})require(p.part(bay+along,offset,deck-.30,.17,half*2.-.16,.08,marker),"terminal deck missing transverse supporting joist");
        }
    }
}

void verify_equipment_attachments(const Probe&p,const rail::RailStation&s,graphics::CorridorRenderLod lod){
    if(lod==graphics::CorridorRenderLod::Far)return;
    const auto spec=rail::rail_station_spec(s);const double deck=graphics::rail_station_boarding_surface_height(s.layout);
    const auto equipment=graphics::rail_station_equipment_marker,furniture=graphics::rail_station_platform_furniture_marker;
    unsigned wood_count=0,roof_count=0,column_clamps=0;
    if(lod==graphics::CorridorRenderLod::Near)for(const auto&[id,part]:p.components){(void)id;const auto&b=part.box;
        if(!(part.marker&equipment)||std::abs(b.span(0)-.10)>tolerance||std::abs(b.span(2)-.18)>tolerance||std::abs(b.span(1)-.035)>tolerance)continue;
        ++column_clamps;require(p.metal_touches(b,graphics::rail_station_h_column_marker),"roof conduit clamp does not actually reach its H-column");
    }
    if(lod==graphics::CorridorRenderLod::Near)require(column_clamps>=4,"roof conduit column attachments missing");
    for(const auto&[id,part]:p.components){(void)id;if(part.surface!=graphics::rail_station_roof_panel_surface)continue;
        ++roof_count;require(p.metal_touches(part.box,equipment),"roof insert floats without a purlin/frame connection");}
    require(roof_count==2,"one bounded roof insert per platform is missing");
    for(const auto&[id,part]:p.components){(void)id;if(part.surface!=graphics::rail_station_wood_surface||!(part.marker&furniture))continue;
        ++wood_count;require(part.box.low[1]>=deck+.399&&part.box.high[1]<=deck+.99,"bench timber not in usable seat/back envelope");
        require(p.metal_touches(part.box,furniture),"bench slat floats without a metal-frame connection");
    }
    require(wood_count==(lod==graphics::CorridorRenderLod::Near?14U:4U),"linked bench slat reduction/identity changed");
    for(unsigned platform=0;platform<spec.platforms;++platform){const double offset=rail::rail_station_platform_offset(s.layout,platform,spec.platforms),side=offset<0?-1.:1.;
        const double u=side*(spec.platform_length*.5-1.65),v=offset+side*.73;
        const auto*foot=p.part(u,v,deck,.24,.24,.06,equipment);const auto*mast=p.part(u,v,deck+.06,.085,.085,2.10,equipment);
        const double panel_v=offset+side*1.0;
        const auto*body=p.part(u,panel_v,deck+2.02,.16,.78,.60,equipment);
        const auto*bracket=p.part(u,(v+panel_v)*.5,deck+2.10,.12,.39,.07,equipment);
        require(foot&&mast&&body&&bracket,"mirror lacks physical foot/mast/cantilever/panel support chain");
        require(side>0?body->box.low[2]>=offset+.609:body->box.high[2]<=offset-.609,"transverse mirror intrudes into central walking aisle");
        require(p.floor_at(u,v,deck),"mirror base is not grounded on actual platform face");
        require(foot->box.expanded(.003).overlaps(mast->box)&&mast->box.expanded(.003).overlaps(bracket->box)&&bracket->box.expanded(.003).overlaps(body->box),"mirror support chain is disconnected");
        const double cabinet=u-side*.87;
        if(lod==graphics::CorridorRenderLod::Near){
            const auto*base=p.part(cabinet,v,deck,.59,.43,.08,equipment);const auto*box=p.part(cabinet,v,deck+.08,.51,.35,1.03,equipment);
            require(base&&box&&base->box.expanded(.003).overlaps(box->box)&&p.floor_at(cabinet,v,deck),"terminal cabinet is not physically grounded");
        }else require(p.part(cabinet,v,deck,.51,.35,1.11,equipment)!=nullptr,"Medium dropped cabinet silhouette");
        const double bench_v=offset+side*.66;
        for(double foot_u:{-.69,.69})require(p.part(foot_u,bench_v,deck,.17,.48,.025,furniture)&&p.floor_at(foot_u,bench_v,deck),"bench footplate does not bear on platform");
        if(lod==graphics::CorridorRenderLod::Near){
            const double edge=offset-side*rail::rail_station_platform_half_width(s.layout);
            std::vector<double> clamps,grates;
            for(const auto&[id,part]:p.components){(void)id;if(!(part.marker&equipment))continue;const auto&b=part.box;
                if(std::abs(b.center(2)-(edge-side*.012))<tolerance&&std::abs(b.low[1]-(deck-.45))<tolerance&&
                    std::abs(b.span(0)-.055)<tolerance&&std::abs(b.span(2)-.032)<tolerance&&std::abs(b.span(1)-.14)<tolerance)clamps.push_back(b.center(0));
                if(std::abs(b.center(2)-(edge+side*.78))<tolerance&&std::abs(b.low[1]-(deck+.003))<tolerance&&
                    std::abs(b.span(0)-.38)<tolerance&&std::abs(b.span(2)-.22)<tolerance)grates.push_back(b.center(0));
            }
            require(clamps.size()>=2&&grates.size()>=1,"wall cable supports or platform drain grates missing");
            std::sort(clamps.begin(),clamps.end());std::sort(grates.begin(),grates.end());
            require(std::abs(clamps.front()+spec.platform_length*.5-.6)<tolerance&&std::abs(clamps.back()-spec.platform_length*.5+.6)<tolerance,"cable ends have no wall clamps");
            for(std::size_t i=1;i<clamps.size();++i)require(clamps[i]-clamps[i-1]<=6.001,"wall cable clamp spacing grows with platform length");
            for(std::size_t i=1;i<grates.size();++i)require(grates[i]-grates[i-1]<=24.001,"drain spacing grows with platform length");
            for(double g:grates){require(p.floor_at(g,edge+side*.78,deck),"grate has no load-bearing slab below it");
                require(p.part(g,edge-side*.010,deck-.26,.17,.028,.14,equipment),"grate lacks paired wall scupper");}
        }
    }
}

terrain::TerrainHeightfield terrain_fixture(){terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;
    terrain::TerrainHeightfield t(c);(void)t.update_residency(24,16,12U);return t;}
void geometry_cases(const terrain::TerrainHeightfield&t){
    unsigned cases=0;
    for(double length:{65.,165.,205.,245.,305.})for(double angle:{0.,.63,std::numbers::pi*.5})for(unsigned parity:{1U,2U}){
        rail::RailNetwork n;auto state=n.capture_persistent_state();state.next_station_id=parity;require(n.restore_persistent_state(state),"parity restore failed");
        const auto id=n.add_station(24,16,"Photo details",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,length);
        require(id!=0,"station creation failed");const auto&s=n.stations().front();std::array<std::size_t,3> counts{};
        std::size_t near_text=0,near_access_nontext=0,near_other_nontext=0;
        std::size_t near_new_text=0,near_new_nontext=0;
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}){
            context="length="+std::to_string(length)+" heading="+std::to_string(angle)+" side="+std::to_string(parity)+" LOD="+std::to_string(int(lod));
            const auto hash=n.state_hash();const auto m=graphics::build_rail_mesh(n,0,&t,nullptr,nullptr,lod);require(n.state_hash()==hash,"photo details changed simulation state");
            const Probe p(m,s,angle);verify_material_locations(p,s,angle,lod);verify_terminal_supports(p,s,lod);verify_equipment_attachments(p,s,lod);counts[static_cast<unsigned>(lod)]=p.station_triangles;
            if(lod==graphics::CorridorRenderLod::Near)for(const auto&triangle:p.triangles){
                if(triangle.code!=graphics::rail_station_visual_code)continue;
                if(triangle.marker&graphics::station_static_equipment::marker) {
                    if(triangle.marker&graphics::rail_name_text_marker)++near_new_text;
                    else ++near_new_nontext;
                } else if(triangle.marker&graphics::rail_name_text_marker)++near_text;
                else if(triangle.marker&graphics::rail_station_access_marker)++near_access_nontext;
                else ++near_other_nontext;
            }
            std::cout<<context<<" station_triangles="<<p.station_triangles<<" track_triangles="<<p.track_triangles<<'\n';++cases;
        }
        require(counts[0]>counts[1]&&counts[1]>counts[2],"Near/Medium/Far station geometry does not progressively simplify");
        // The close-source-font pass is intentionally finer than the former
        // 2x2 text. Bound it independently so extra label quads cannot conceal
        // uncontrolled platform/structural growth. Measured 305 m fixture:
        // 24,980 text + 5,570 access framing/hardware + 90,396 other triangles.
        context="length="+std::to_string(length)+" heading="+std::to_string(angle)+" side="+std::to_string(parity)+" Near budgets";
        const auto equipment=graphics::station_static_equipment::layout(s);
        const auto nameplates=static_cast<std::size_t>(std::count_if(equipment.begin(),equipment.end(),[](const auto& item) {
            return item.kind==graphics::station_static_equipment::Kind::VerticalNameplate;
        }));
        // Keep every old budget unchanged. Only the explicitly tagged new
        // equipment enters these separately bounded categories. This fixture's
        // added fixed labels measure2,336 triangles plus1,120 per nameplate;
        // shells/reused vending measure3,537 plus168 per mounted plate/bands.
        require(near_new_text<=2400U+1200U*nameplates,
            "new static-equipment source-font text exceeded per-panel budget");
        require(near_new_nontext<=3600U+168U*nameplates,
            "new static-equipment bodies exceeded per-module triangle budget");
        require(near_text<=26000,"Near legacy source-font text triangle budget exceeded");
        require(near_access_nontext<=6000,"Near access framing/hardware triangle budget exceeded");
        require(near_other_nontext<=91000,"Near non-access/non-text station triangle budget exceeded");
        require(near_text+near_access_nontext+near_other_nontext+near_new_text+near_new_nontext==counts[0],"Near geometry budget categories do not reconcile");
        require(counts[1]<50000&&counts[2]<6000,"Medium/Far station geometry budget exceeded");
    }
    std::cout<<"Photo detail geometry cases="<<cases<<" (counts are not FPS measurements)\n";
}
void live_boarding_mark_cases(const terrain::TerrainHeightfield&){
    auto t=terrain_fixture();(void)t.update_residency(300,0,16U);
    for(double length:{65.,165.,205.,245.,305.}){
        context="live generic markers length="+std::to_string(length);
        rail::RailNetwork n;
        const auto a=n.add_station(0,0,"A",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0,length);
        const auto b=n.add_station(600,0,"B",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0,length);
        require(a&&b,"generic marker stations missing");
        const auto ap=n.station_port(a,0,1),bp=n.station_port(b,0,0);const auto as=n.station_stop(a,0),bs=n.station_stop(b,0);
        require(ap&&bp&&as&&bs,"generic marker ports/stops missing");
        rail::RailTrackPlacementRequest request{};request.start_x=ap->x;request.start_z=ap->z;request.end_x=bp->x;request.end_z=bp->z;
        const auto edge=n.build_track(request,t);require(edge.success(),"generic marker approach missing");
        const std::array<rail::RailServiceStop,2> stops{{{a,as->node_id,0,0},{b,bs->node_id,0,0}}};
        const std::array<rail::RailEdgeId,1> route{edge.edge};const auto service=n.create_service("Generic",rail::RailServiceType::Local,stops,route);
        const auto depot=n.add_depot(ap->x,ap->z,t,4);
        require(service&&depot&&n.assign_depot(service,depot)&&n.assign_trainsets(service,1)&&n.set_service_state(service,rail::RailOperatingState::Active),"generic marker fleet failed");
        rail::RailVehicleRuntime runtime;require(runtime.bind_service(n,service,rail::default_rail_service_motion_spec).success(),"live generic train bind failed");
        require(!runtime.poses().empty()&&runtime.poses()[0].valid&&runtime.poses()[0].dwelling,"live generic train is not actually stopped");
        const double train_center=runtime.poses()[0].x;const auto original=n.capture_persistent_state();
        const graphics::RoadRenderBounds bounds{-length*.5-6,-20,length*.5+6,20};
        std::vector<std::array<long long,6>> drainage_snapshot;
        const auto verify=[&](bool eligible,graphics::CorridorRenderLod lod){
            const auto&s=n.stations().front();const auto m=graphics::build_rail_mesh(n,0,&t,&bounds,nullptr,lod);const Probe p(m,s,0);
            const double deck=graphics::rail_station_boarding_surface_height(s.layout),offset=rail::rail_station_platform_offset(s.layout,0),side=offset<0?-1.:1.;
            const double edge_v=offset-side*rail::rail_station_platform_half_width(s.layout);
            std::vector<double> centers,posts;std::vector<Box> grates,paint_strokes;unsigned text=0;
            for(const auto&[id,part]:p.components){(void)id;const auto&q=part.box;
                if((part.marker&graphics::rail_station_equipment_marker)&&std::abs(q.span(0)-.38)<tolerance&&
                    std::abs(q.span(2)-.22)<tolerance&&std::abs(q.low[1]-deck-.003)<tolerance)grates.push_back(q);
                if((part.marker&graphics::rail_station_platform_furniture_marker)&&part.surface==graphics::rail_station_matte_sign_surface&&
                    std::abs(q.low[1]-deck-.012)<tolerance&&std::abs(q.span(1)-.002)<tolerance&&
                    ((std::abs(q.span(0)-.035)<tolerance&&std::abs(q.span(2)-.27)<tolerance)||
                     (std::abs(q.span(0)-.755)<tolerance&&std::abs(q.span(2)-.035)<tolerance)))paint_strokes.push_back(q);
                if((part.marker&graphics::rail_station_platform_furniture_marker)&&part.surface==graphics::rail_station_matte_sign_surface&&
                    std::abs(q.span(0)-.755)<tolerance&&std::abs(q.span(2)-.035)<tolerance&&std::abs(q.span(1)-.002)<tolerance){
                    require(std::abs(q.center(2)-(edge_v+side*.945))<tolerance,"boarding box is on an unserved track or wrong side of tactile band");
                    require(std::abs(q.low[1]-deck-.012)<tolerance,"boarding paint is a raised obstacle");centers.push_back(q.center(0));
                }
                if((part.marker&graphics::rail_station_equipment_marker)&&std::abs(q.span(0)-.12)<tolerance&&
                    std::abs(q.span(2)-.10)<tolerance&&std::abs(q.span(1)-.055)<tolerance&&std::abs(q.low[1]-deck)<tolerance){
                    require(std::abs(q.center(2)-(offset+side*1.23))<tolerance,"stop target appears on unserved platform");
                    require(p.floor_at(q.center(0),q.center(2),deck),"stop target foot is not supported by real platform");
                    require(p.part(q.center(0),q.center(2),deck+.055,.046,.046,2.325,graphics::rail_station_equipment_marker),"stop target has no continuous post");
                    posts.push_back(q.center(0));
                }
            }
            for(std::size_t i=0;i<m.vertices.size();++i){const auto&v=m.vertices[i];if(m.structural_values[i]!=graphics::rail_station_visual_code)continue;
                if((v.asset_material&(graphics::rail_name_text_marker|graphics::rail_station_equipment_marker))!=
                    (graphics::rail_name_text_marker|graphics::rail_station_equipment_marker))continue;
                const auto&q=p.points[i];if(std::abs(std::abs(q[0]-train_center)-29.931)>.005||q[1]<deck+2.29||q[1]>deck+2.51)continue;
                require(((v.road_flags>>graphics::road_render_surface_shift)&255U)==graphics::rail_station_matte_sign_surface,"numeric stop target is incorrectly emissive");++text;
            }
            if(lod==graphics::CorridorRenderLod::Near){
                require(grates.size()==2U*static_cast<unsigned>(std::ceil(length/24.0)),"service state changed the physical drain count");
                std::vector<std::array<long long,6>> current_drainage;
                for(const auto&grate:grates){
                    const double platform_side=grate.center(2)<0?-1.:1.;
                    const double nose=platform_side*(std::abs(offset)-rail::rail_station_platform_half_width(s.layout));
                    const auto*scupper=p.part(grate.center(0),nose-platform_side*.010,deck-.26,.17,.028,.14,graphics::rail_station_equipment_marker);
                    require(scupper,"service state separated a grate from its wall scupper");
                    current_drainage.push_back({std::llround(grate.center(0)*10000),std::llround(grate.center(2)*10000),std::llround(grate.low[1]*10000),
                        std::llround(scupper->box.center(0)*10000),std::llround(scupper->box.center(2)*10000),std::llround(scupper->box.low[1]*10000)});
                }
                std::sort(current_drainage.begin(),current_drainage.end());
                if(drainage_snapshot.empty())drainage_snapshot=current_drainage;
                else require(current_drainage==drainage_snapshot,"physical drainage relocates when train eligibility or service state changes");
            }
            if(eligible&&lod!=graphics::CorridorRenderLod::Far){
                require(paint_strokes.size()==36,"door boxes lost their three real paint strokes");
                if(lod==graphics::CorridorRenderLod::Near){
                    require(grates.size()==2U*static_cast<unsigned>(std::ceil(length/24.0)),"live station lost a platform drain module");
                    for(double platform_side:{-1.,1.}){
                        std::vector<double> drain_positions;
                        const double platform_offset=platform_side*std::abs(offset);
                        const double nose=platform_offset-platform_side*rail::rail_station_platform_half_width(s.layout);
                        for(const auto&grate:grates)if(grate.center(2)*platform_side>0.){
                            drain_positions.push_back(grate.center(0));
                            require(p.part(grate.center(0),nose-platform_side*.010,deck-.26,.17,.028,.14,graphics::rail_station_equipment_marker),
                                "relocated drain grate lost its paired wall scupper");
                        }
                        require(!drain_positions.empty(),"served or opposite platform lost all drains");
                        std::sort(drain_positions.begin(),drain_positions.end());
                        for(std::size_t i=1;i<drain_positions.size();++i)require(drain_positions[i]-drain_positions[i-1]<=24.001,
                            "door clearance moved drain modules farther than 24 m apart");
                    }
                    const double first_v=edge_v+side*.675,last_v=edge_v+side*.945;
                    for(double door:centers)for(const auto&grate:grates)
                        require(!(grate.high[0]>door-.36+.001&&grate.low[0]<door+.36-.001&&
                            grate.high[2]>std::min(first_v,last_v)+.001&&grate.low[2]<std::max(first_v,last_v)-.001),
                            "drain grate occupies the actual door waiting-box interior");
                }
                for(const auto&grate:grates)for(const auto&stroke:paint_strokes)
                    require(!(grate.high[0]>stroke.low[0]+.001&&grate.low[0]<stroke.high[0]-.001&&
                        grate.high[2]>stroke.low[2]+.001&&grate.low[2]<stroke.high[2]-.001),
                        "drain grate overlaps actual door waiting-box paint footprint");
                require(centers.size()==12&&posts.size()==2,"actual mesh lacks exactly 12 door boxes and 2 direction stop targets");
                std::sort(centers.begin(),centers.end());std::sort(posts.begin(),posts.end());std::vector<double> actual_doors;
                for(unsigned car=0;car<rail::default_rail_car_count;++car)for(double door:rail::commuter_door_offsets_metres)
                    actual_doors.push_back(train_center+(static_cast<double>(car)-1.)*(rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres)+door);
                std::sort(actual_doors.begin(),actual_doors.end());for(unsigned i=0;i<12;++i)require(std::abs(centers[i]-actual_doors[i])<tolerance,"drawn boarding box differs from actual stopped generic doorway");
                require(std::abs(posts[0]-(train_center-29.96))<tolerance&&std::abs(posts[1]-(train_center+29.96))<tolerance,"stop targets inferred from platform end rather than actual train envelope");
                require(lod==graphics::CorridorRenderLod::Near?text>0:text==0,"numeric detail LOD reduction changed");
                if(lod==graphics::CorridorRenderLod::Near)for(double end:{-1.,1.}){
                    double ink_area=0.,weighted_right=0.,left=1e9,right=-1e9;
                    const double face=train_center+end*29.96-end*.029,sign_v=offset+side*1.23;
                    for(const auto&triangle:p.triangles){
                        if((triangle.marker&(graphics::rail_name_text_marker|graphics::rail_station_equipment_marker))!=
                            (graphics::rail_name_text_marker|graphics::rail_station_equipment_marker))continue;
                        bool target=true;std::array<double,3> horizontal{},height{};
                        for(unsigned c=0;c<3;++c){const auto&q=triangle.p[c];
                            target&=std::abs(q[0]-face)<.004&&q[1]>deck+2.20&&q[1]<deck+2.60&&std::abs(q[2]-sign_v)<.16;
                            horizontal[c]=-end*(q[2]-sign_v);height[c]=q[1];}
                        if(!target)continue;
                        const double area=std::abs((horizontal[1]-horizontal[0])*(height[2]-height[0])-(horizontal[2]-horizontal[0])*(height[1]-height[0]))*.5;
                        ink_area+=area;weighted_right+=area*(horizontal[0]+horizontal[1]+horizontal[2])/3.;
                        for(double x:horizontal){left=std::min(left,x);right=std::max(right,x);}
                    }
                    // The asymmetric 3 has more ink on viewer-right. Measuring
                    // actual glyph triangles catches a reversed face baseline
                    // that a text count or heading-arithmetic check misses.
                    require(ink_area>1e-5&&weighted_right/ink_area>(left+right)*.5+.001,
                        "numeric 3 is mirrored when viewed from its platform approach");
                }
            }else require(centers.empty()&&posts.empty()&&text==0,"stale boarding marks survive unknown/ineligible service or Far LOD");
        };
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far})verify(true,lod);
        const auto negative=[&](auto change){auto state=original;change(state);require(n.restore_persistent_state(state),"marker negative restore failed");verify(false,graphics::CorridorRenderLod::Near);};
        negative([](auto&state){state.services.front().vehicle_asset={assets::make_test_asset_uuid(42),1};});
        negative([](auto&state){state.services.front().motion.train_length_metres=60.51;});
        negative([](auto&state){auto mixed=state.services.front();mixed.id=state.next_service_id++;mixed.line_id=mixed.id;mixed.motion.train_length_metres=60.51;state.services.push_back(mixed);});
        negative([](auto&state){state.services.front().assigned_trainsets=0;});
        require(n.restore_persistent_state(original),"marker recovery restore failed");verify(true,graphics::CorridorRenderLod::Near);
        std::cout<<context<<" drawn_door_boxes=12 stop_targets=2 actual_train_center="<<train_center<<" unknown_stock_suppression=passed\n";
    }
}


void lighting_cases(){
    for(float length:{18.f,65.f,165.f,305.f})for(unsigned mode:{0U,1U,2U}){
        const float roof=graphics::station_light_canopy(length,mode);
        for(unsigned index=0;index<graphics::station_light_count(roof,mode);++index){
            const float position=graphics::station_light_position(roof,mode,index);
            if(!graphics::station_light_present(position,mode))continue;
            require(position>=-roof*.5f&&position<=roof*.5f,"fixture outside canopy");
            require(graphics::station_platform_light_pool(position,.57f,length,mode)>.999f,
                "floor illumination not centered below actual fixture");
            require(graphics::station_platform_light_pool(position,3.0f,length,mode)==0.f,
                "platform light spilled across the track");
            const float bounce=graphics::station_platform_fixture_bounce(position,.57f,2.5f,length,mode);
            require(bounce>0.f&&bounce<=.18001f,"fixture bounce lost its bounded local response");
            require(graphics::station_platform_fixture_bounce(position,3.f,2.5f,length,mode)==0.f,
                "fixture bounce leaked across platform boundary");
            require(graphics::station_platform_fixture_bounce(position,.57f,-1.f,length,mode)==0.f,
                "fixture bounce leaked into buried structures");
            if(mode==2U)require(position<=-17.85f||position>=-5.f,"light inside open stair well");
        }
        require(graphics::station_platform_light_pool(length*.5f+6.f,.57f,length,mode)==0.f,
            "light continued beyond platform end");
    }
}

void excluded_cases(const terrain::TerrainHeightfield&t){
    struct Case{rail::RailStationLayout layout;bool civic,bound;rail::RailElevationMode mode;};
    for(auto c:{Case{rail::RailStationLayout::CentralTenCar,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,true,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::CorridorThreeCar,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LegacyCompact,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,false,true,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,false,false,rail::RailElevationMode::Elevated},
        Case{rail::RailStationLayout::LocalThreeCar,false,false,rail::RailElevationMode::Underground}}){
        rail::RailNetwork n;rail::StationDocumentRevision d{};
        if(c.bound){d.kind=rail::StationDocumentKind::SurfaceSidePlatform;d.recipe_revision=rail::rail_surface_side_platform_recipe_revision;d.source_asset={assets::make_test_asset_uuid(42),1};d.layout_hash=1;}
        require(n.add_station(24,16,"Excluded",t,2,c.mode,d,c.layout,.63)!=0,"excluded station failed");auto state=n.capture_persistent_state();state.stations.front().civic_concourse=c.civic;require(n.restore_persistent_state(state),"excluded restore failed");
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}){
            context="excluded layout="+std::to_string(int(c.layout))+" mode="+std::to_string(int(c.mode))+" civic="+std::to_string(c.civic)+" bound="+std::to_string(c.bound);
            const auto m=graphics::build_rail_mesh(n,0,&t,nullptr,nullptr,lod);const Probe p(m,n.stations().front(),.63);
            for(unsigned surface=12;surface<=16;++surface)require(p.station_surfaces[surface]==0,"Local photo material leaked into excluded scope");
        }
    }
}
}
int main(){try{lighting_cases();const auto t=terrain_fixture();geometry_cases(t);live_boarding_mark_cases(t);excluded_cases(t);std::cout<<"Station photo detail tests passed\n";}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
