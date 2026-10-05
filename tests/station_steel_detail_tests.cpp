#include "engine/graphics/rail_render.h"
#include "engine/ui/font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using namespace metroplex;

namespace {
using Point = std::array<double, 3>;
using Triangle = std::array<std::uint32_t, 3>;
constexpr double tolerance = .001;
constexpr auto column_marker = graphics::rail_station_h_column_marker;
constexpr auto bolt_marker = graphics::rail_station_bolt_head_marker;
constexpr auto guide_marker = graphics::rail_station_hanging_guide_marker;
constexpr auto detail_markers = column_marker | bolt_marker | guide_marker;
std::string context;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(context + ": " + message);
}
Point subtract(const Point& a, const Point& b) {
    return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
}
Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
double dot(const Point& a, const Point& b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
struct Bounds {
    Point low{1e9,1e9,1e9}, high{-1e9,-1e9,-1e9};
    void add(const Point& p) {
        for (unsigned axis=0; axis<3; ++axis) {
            low[axis]=std::min(low[axis],p[axis]);
            high[axis]=std::max(high[axis],p[axis]);
        }
    }
    double span(unsigned axis) const { return high[axis]-low[axis]; }
    bool overlaps(unsigned axis, double a, double b) const {
        return high[axis]>a+tolerance && low[axis]<b-tolerance;
    }
    bool contains(const Point& p) const {
        for (unsigned axis=0; axis<3; ++axis)
            if(p[axis]<low[axis]-tolerance || p[axis]>high[axis]+tolerance) return false;
        return true;
    }
};
struct Component {
    Bounds bounds;
    std::vector<Triangle> triangles;
    std::set<std::uint32_t> vertices;
    std::uint32_t markers=0;
};
struct MeshView {
    const graphics::RoadRenderMesh& mesh;
    std::vector<Point> points;
    std::map<std::size_t,Component> components;
    MeshView(const graphics::RoadRenderMesh& source, const rail::RailStation& station, double heading)
        : mesh(source), points(source.vertices.size()) {
        require(mesh.structural_values.size()==mesh.vertices.size(),"semantic count mismatch");
        require(mesh.indices.size()%3U==0U,"incomplete triangle");
        std::vector<std::size_t> parents(mesh.vertices.size());
        std::iota(parents.begin(),parents.end(),0U);
        const auto root=[&](std::size_t index) {
            while(parents[index]!=index) { parents[index]=parents[parents[index]]; index=parents[index]; }
            return index;
        };
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            for(float coordinate:v.position)require(std::isfinite(coordinate),"nonfinite position");
            const double x=v.position[0]-station.x,z=v.position[2]-station.z;
            points[i]={x*std::cos(heading)+z*std::sin(heading),v.position[1]-station.elevation,
                -x*std::sin(heading)+z*std::cos(heading)};
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
            const Triangle triangle{mesh.indices[t],mesh.indices[t+1],mesh.indices[t+2]};
            for(auto index:triangle)require(index<mesh.vertices.size(),"invalid vertex index");
            parents[root(triangle[1])]=root(triangle[0]);
            parents[root(triangle[2])]=root(triangle[0]);
        }
        // Some flat-shaded builders duplicate corners per face. Weld only
        // H/bolt corners for topology checks, never unrelated station fittings.
        std::map<std::tuple<std::uint32_t,float,float,float>,std::size_t> detail_corners;
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            if(mesh.structural_values[i]!=graphics::rail_station_visual_code || !(v.asset_material&(bolt_marker|column_marker)))continue;
            const auto key=std::tuple{v.asset_material&(bolt_marker|column_marker),v.position[0],v.position[1],v.position[2]};
            const auto [it,inserted]=detail_corners.emplace(key,i);
            if(!inserted)parents[root(i)]=root(it->second);
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3U) {
            const Triangle triangle{mesh.indices[t],mesh.indices[t+1],mesh.indices[t+2]};
            if(mesh.structural_values[triangle[0]]!=graphics::rail_station_visual_code)continue;
            auto& component=components[root(triangle[0])];
            component.triangles.push_back(triangle);
            for(auto index:triangle) {
                component.vertices.insert(index);
                component.bounds.add(points[index]);
                component.markers|=mesh.vertices[index].asset_material;
            }
        }
    }
    // A horizontal ray measures the actual side triangles, including a
    // concave H extrusion whose hidden top/bottom caps are intentionally absent.
    // Looking only for tagged flange vertices would let the old solid square
    // remain hidden inside the new outline, filling every purported recess.
    bool occupied(const Point& p, std::uint32_t ignored=0U, std::string* blocker=nullptr) const {
        constexpr Point direction{1.,0.,.217391};
        for(const auto& [id,component]:components) {
            (void)id;
            if(component.markers&(graphics::rail_name_text_marker|ignored) || !component.bounds.contains(p))continue;
            std::vector<double> hits;
            for(const auto& tri:component.triangles) {
                const auto edge1=subtract(points[tri[1]],points[tri[0]]);
                const auto edge2=subtract(points[tri[2]],points[tri[0]]);
                const auto h=cross(direction,edge2);
                const double determinant=dot(edge1,h);
                if(std::abs(determinant)<1e-12)continue;
                const double inverse=1./determinant;
                const auto from=subtract(p,points[tri[0]]);
                const double u=inverse*dot(from,h);
                if(u < -1e-7 || u > 1.+1e-7)continue;
                const auto q=cross(from,edge1);
                const double v=inverse*dot(direction,q);
                if(v < -1e-7 || u+v > 1.+1e-7)continue;
                const double distance=inverse*dot(edge2,q);
                if(distance>1e-7)hits.push_back(distance);
            }
            std::sort(hits.begin(),hits.end());
            hits.erase(std::unique(hits.begin(),hits.end(),[](double a,double b){return std::abs(a-b)<1e-6;}),hits.end());
            if(hits.size()%2U!=0U) {
                if(blocker)*blocker=" component="+std::to_string(id)+" markers="+std::to_string(component.markers)+
                    " bounds="+std::to_string(component.bounds.low[0])+","+std::to_string(component.bounds.low[1])+","+std::to_string(component.bounds.low[2])+
                    " to "+std::to_string(component.bounds.high[0])+","+std::to_string(component.bounds.high[1])+","+std::to_string(component.bounds.high[2]);
                return true;
            }
        }
        return false;
    }
};
terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture=terrain::TerrainFixture::Flat;
    config.water_level=-100.; config.amplitude=0.; config.sample_spacing=4.;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0.,0.,8U);
    return terrain;
}
void restore(rail::RailNetwork& network,const rail::RailPersistentState& state) {
    std::string error;
    require(network.restore_persistent_state(state,&error),"restore failed: "+error);
}
std::size_t marked_vertices(const graphics::RoadRenderMesh& mesh,std::uint32_t marker) {
    std::size_t count=0;
    for(std::size_t i=0;i<mesh.vertices.size();++i)
        if(mesh.structural_values[i]==graphics::rail_station_visual_code && (mesh.vertices[i].asset_material&marker))++count;
    return count;
}

void check_equipment_shader_route(const graphics::RoadRenderMesh& mesh) {
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];
        if(mesh.structural_values[i]!=graphics::rail_station_visual_code ||
            !(v.asset_material&graphics::rail_station_equipment_marker))continue;
        require(v.road_profile==0U && !(v.road_flags&(1U<<15U)),
            "station equipment entered the unsupported road/actor shader route");
    }
}

void check_materials_and_clearance(const MeshView& view,const rail::RailStation& station,double heading) {
    const auto site=rail::rail_station_site_layout(station,heading);
    const auto spec=rail::rail_station_layout_spec(station.layout);
    const double deck=graphics::rail_station_boarding_surface_height(station.layout);
    for(std::size_t i=0;i<view.mesh.vertices.size();++i) {
        const auto& v=view.mesh.vertices[i];
        if(view.mesh.structural_values[i]!=graphics::rail_station_visual_code)continue;
        if(!(v.asset_material&detail_markers))continue;
        require(v.road_profile==0U && !(v.road_flags&(1U<<15U)),"station detail carries unsupported actor packed-normal flags");
        const auto surface=(v.road_flags>>graphics::road_render_surface_shift)&255U;
        require(surface<graphics::rail_station_warm_light_surface || surface>graphics::rail_station_display_surface,
            "painted station steel/number plate is incorrectly emissive or LED");
        require(rail::rail_station_site_contains_point(site,v.position[0],v.position[2],tolerance),
            "steel detail escaped topology-owned station reservation");
    }
    for(std::size_t t=0;t<view.mesh.indices.size();t+=3U) {
        const Triangle triangle{view.mesh.indices[t],view.mesh.indices[t+1],view.mesh.indices[t+2]};
        if(view.mesh.structural_values[triangle[0]]!=graphics::rail_station_visual_code)continue;
        const auto marker=view.mesh.vertices[triangle[0]].asset_material&detail_markers;
        if(!marker)continue;
        Bounds b;
        for(auto index:triangle) {
            require((view.mesh.vertices[index].asset_material&detail_markers)==marker,
                "triangle mixes detail features");
            b.add(view.points[index]);
        }
        const auto normal=cross(subtract(view.points[triangle[1]],view.points[triangle[0]]),
            subtract(view.points[triangle[2]],view.points[triangle[0]]));
        require(dot(normal,normal)>1e-14,"degenerate detail triangle");
        if(b.overlaps(0,-spec.platform_length*.5,spec.platform_length*.5) && b.overlaps(1,.23,5.08))
            for(unsigned track=0;track<spec.tracks;++track) {
                const double center=rail::rail_station_track_offset(station.layout,track);
                require(!b.overlaps(2,center-1.499,center+1.499),"detail triangle crosses train clearance");
            }
        for(unsigned platform=0;platform<spec.platforms;++platform) {
            const double offset=rail::rail_station_platform_offset(station.layout,platform);
            if(!b.overlaps(2,offset-1.45,offset+1.45))continue;
            if(marker&guide_marker)
                require(!(b.overlaps(2,offset-.145,offset+.145) &&
                    b.overlaps(1,deck-.08+3.025,deck-.08+3.325)),
                    "hanging panel/lettering crosses the longitudinal I-beam");
            // The paid cross-track stair is now inside the rear half of
            // each platform. Both flights and their upper landing need
            // clearance, including where the old continuous roof stood.
            const double stair_center=offset<0.?-5.87:5.87;
            if(b.overlaps(0,-17.60,-5.60) && b.overlaps(1,deck+.02,8.32))
                require(!b.overlaps(2,stair_center-.60,stair_center+.60),
                    "steel detail blocks the paid footbridge stair route");
            if(b.overlaps(1,deck-.01,deck+1.45)) {
                const double tactile=rail::rail_station_platform_half_width(station.layout)-.45;
                for(double side:{-1.,1.})require(!b.overlaps(2,offset+side*tactile-.15,offset+side*tactile+.15),
                    "detail intrudes on tactile paving clearance");
            }
        }
        if(marker&guide_marker)require(b.low[1]>=deck+2.20-tolerance,"suspended number plate violates head clearance");
    }
}

void check_h_columns(const MeshView& view,const rail::RailStation& station,bool near) {
    const auto spec=rail::rail_station_layout_spec(station.layout);
    const bool civic=rail::rail_station_has_civic_concourse(station);
    const double canopy=std::min(spec.platform_length-4.,spec.platform_length*(civic?.72:.62));
    const bool paid_local=station.layout==rail::RailStationLayout::LocalThreeCar && !civic &&
        station.elevation_mode==rail::RailElevationMode::Surface && !station.document_revision.bound();
    std::vector<double> supports;
    const auto add_segment=[&](double first,double last,unsigned minimum) {
        const unsigned bays=std::max(minimum,static_cast<unsigned>(std::ceil((last-first)/9.)));
        for(unsigned bay=0;bay<bays;++bay)
            supports.push_back(first+(last-first)*(bay+.5)/bays);
    };
    if(paid_local) {
        // Resample real roof segments, preserving the 9 m structural pitch
        // rather than requiring posts through the new open stairwell.
        add_segment(-canopy*.5,-17.85,1U);
        add_segment(-5.00,canopy*.5,1U);
    } else add_segment(-canopy*.5,canopy*.5,2U);
    const double deck=graphics::rail_station_boarding_surface_height(station.layout);
    const bool h_section=near && station.layout==rail::RailStationLayout::LocalThreeCar && !civic;
    for(unsigned platform=0;platform<spec.platforms;++platform) {
        const double offset=rail::rail_station_platform_offset(station.layout,platform);
        for(const double u:supports) {
            if(civic && u>-8.9 && u<2.6)continue;
            const double y=deck+1.55;
            require(view.occupied({u,y,offset}),"column web or original Central/Medium support missing");
            for(double along:{-.05,.05})for(double side:{-.032,.032})
                require(view.occupied({u+along,y,offset+side})!=h_section,
                    h_section?"H-column recess still contains solid square material":"Central/Medium square column changed");
            if(!h_section)continue;
            for(double along:{-.06,.06})for(double side:{-.068,.068})
                require(view.occupied({u+along,y,offset+side}),"H-column projecting flange missing");
            require(view.occupied({u,deck+.02,offset}),"H-column footplate is not grounded on boarding surface");
            // The replacement shaft/base retains the existing 16 cm footprint.
            for(const auto& [id,component]:view.components) {
                (void)id;
                if(!(component.markers&column_marker) || !component.bounds.overlaps(1,deck,deck+1.8) ||
                    !component.bounds.overlaps(0,u-.08,u+.08) || !component.bounds.overlaps(2,offset-.08,offset+.08))continue;
                require(component.bounds.low[0]>=u-.08-tolerance && component.bounds.high[0]<=u+.08+tolerance &&
                    component.bounds.low[2]>=offset-.08-tolerance && component.bounds.high[2]<=offset+.08+tolerance,
                    "H-column/base widens the previous pedestrian obstruction");
            }
        }
    }
}

void check_bolts(const MeshView& view,const rail::RailStation& station) {
    unsigned heads=0,base_heads=0,joint_heads=0;
    std::size_t triangles=0;
    const double deck=graphics::rail_station_boarding_surface_height(station.layout);
    for(const auto& [id,component]:view.components) {
        (void)id;
        if(!(component.markers&bolt_marker))continue;
        ++heads; triangles+=component.triangles.size();
        require(component.triangles.size()==16U,"hex bolt must use four cap and twelve skirt triangles");
        const unsigned axis=component.bounds.low[1]<deck+.10?1U:2U;
        axis==1U?++base_heads:++joint_heads;
        if(axis==2U)require(component.bounds.high[1]<deck-.08+3.025-tolerance,
            "joint bolt head is buried in the longitudinal I-beam lower flange");
        const auto& b=component.bounds;
        require(b.span(axis)>.005 && b.span(axis)<.025,"bolt has no bounded physical protrusion");
        const unsigned a=0U, c=axis==1U?2U:1U;
        require(b.span(a)>.015 && b.span(a)<.05 && b.span(c)>.015 && b.span(c)<.05,"bolt head dimensions out of scale");
        std::set<std::tuple<float,float,float>> unique;
        std::array<std::vector<Point>,2> rings;
        for(auto index:component.vertices) {
            const auto& v=view.mesh.vertices[index];
            if(!unique.emplace(v.position[0],v.position[1],v.position[2]).second)continue;
            const auto p=view.points[index];
            const bool high=std::abs(p[axis]-b.high[axis])<tolerance;
            require(high || std::abs(p[axis]-b.low[axis])<tolerance,"bolt is not a two-ring hexagonal extrusion");
            rings[high?1U:0U].push_back(p);
        }
        require(unique.size()==12U && rings[0].size()==6U && rings[1].size()==6U,"bolt lacks six distinct corners on each rim");
        const double center_a=(b.low[a]+b.high[a])*.5,center_c=(b.low[c]+b.high[c])*.5;
        for(auto& ring:rings) {
            std::vector<double> angles;double radius=0.;
            for(const auto& p:ring) {
                const double r=std::hypot(p[a]-center_a,p[c]-center_c);
                if(radius==0.)radius=r;
                require(std::abs(r-radius)<tolerance,"bolt corners do not form a regular hexagon");
                angles.push_back(std::atan2(p[c]-center_c,p[a]-center_a));
            }
            std::sort(angles.begin(),angles.end());
            for(unsigned i=0;i<6U;++i) {
                const double next=i==5U?angles[0]+2.*std::numbers::pi:angles[i+1];
                require(std::abs(next-angles[i]-std::numbers::pi/3.)<.08,"bolt head is square or irregular rather than hexagonal");
            }
        }
        unsigned cap=0,skirt=0;
        for(const auto& tri:component.triangles) {
            Bounds triangle;for(auto index:tri)triangle.add(view.points[index]);
            triangle.span(axis)<tolerance?++cap:++skirt;
        }
        require(cap==4U && skirt==12U,"bolt includes duplicate caps or lacks physical side faces");
        Point exposed{(b.low[0]+b.high[0])*.5,(b.low[1]+b.high[1])*.5,(b.low[2]+b.high[2])*.5};
        const unsigned platform=exposed[2]<0.?0U:1U;
        const double offset=rail::rail_station_platform_offset(station.layout,platform);
        const bool positive=axis==1U || exposed[2]>offset;
        exposed[axis]=positive?b.high[axis]+.002:b.low[axis]-.002;
        std::string blocker;
        const bool covered=view.occupied(exposed,bolt_marker,&blocker);
        require(!covered,"exposed bolt cap is hidden at "+std::to_string(exposed[0])+","+std::to_string(exposed[1])+","+std::to_string(exposed[2])+blocker);
    }
    require(heads>0U && heads<=32U && triangles<=512U,"Near bolt budget exceeded or no actual bolt mesh");
    require(base_heads==16U && joint_heads==16U,"four bounded base/joint connection groups not present");
}

// Compare real source-font raster cells with the sign as seen by the engine's
// left-handed camera: +along viewers have +lateral as screen-right. Comparing
// the two faces only to each other would accept two equally mirrored digits.
void check_upright_digit(const MeshView& view, unsigned platform, double offset,
    double center, unsigned face, const Bounds& actual) {
    auto& font=ui::UiFontSystem::thread_instance();
    const auto* glyph=font.find(static_cast<std::uint32_t>('1')+platform);
    const auto atlas=font.atlas();
    require(glyph && glyph->drawable,"platform digit missing from source font");
    const int width=static_cast<int>(glyph->width),height=static_cast<int>(glyph->height);
    const int origin_x=static_cast<int>(std::lround(static_cast<double>(glyph->u0)*atlas->width));
    const int origin_y=static_cast<int>(std::lround(static_cast<double>(glyph->v0)*atlas->height));
    struct Cell {double x,y;bool filled;};
    std::vector<Cell> cells;
    Bounds source;
    // Hanging number plates are Near-only: verify their one-pixel source
    // silhouette, including counters, independently of the mesh helper.
    for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        const auto index=static_cast<std::size_t>(origin_y+y)*atlas->width+
            static_cast<std::size_t>(origin_x+x);
        require(index<atlas->pixels.size(),"source glyph escaped its atlas");
        const bool filled=atlas->pixels[index]>=128U;
        cells.push_back({x+.5,-y-.5,filled});
        if(filled) {
            source.add({double(x),-y-1.,0.});source.add({x+1.,double(-y),0.});
        }
    }
    require(source.span(0)>0. && source.span(1)>0.,"source digit raster is empty");
    const double screen_low=face==1U?actual.low[2]-offset:offset-actual.high[2];
    for(const auto& cell:cells) {
        if(cell.x<source.low[0] || cell.x>source.high[0] || cell.y<source.low[1] || cell.y>source.high[1])continue;
        const double screen_x=screen_low+(cell.x-source.low[0])/source.span(0)*actual.span(2);
        const double y=actual.low[1]+(cell.y-source.low[1])/source.span(1)*actual.span(1);
        const Point sample{actual.low[0],y,offset+(face==1U?screen_x:-screen_x)};
        bool ink=false;
        for(const auto& [id,component]:view.components) {
            (void)id;
            if((component.markers&(guide_marker|graphics::rail_name_text_marker))!=
                (guide_marker|graphics::rail_name_text_marker))continue;
            if((component.bounds.low[0]>center)!=(face==1U))continue;
            ink|=component.bounds.contains(sample);
        }
        require(ink==cell.filled,"platform "+std::to_string(platform+1U)+
            " number is mirrored, wrong, or differs from the actual upright source glyph");
    }
}

void check_hanging_guides(const MeshView& view,const rail::RailStation& station) {
    const double deck=graphics::rail_station_boarding_surface_height(station.layout);
    const double length=rail::rail_station_spec(station).platform_length;
    const double canopy=std::min(length-4.,length*.62);
    for(unsigned platform=0;platform<2U;++platform) {
        const double offset=rail::rail_station_platform_offset(station.layout,platform);
        Bounds body, paint;
        std::array<Bounds,2> faces;
        std::array<unsigned,2> text_vertices{};
        std::array<std::vector<std::array<double,2>>,2> glyph_points;
        unsigned hangers=0;
        for(const auto& [id,component]:view.components) {
            (void)id;
            if(!(component.markers&guide_marker) || !component.bounds.overlaps(2,offset-.7,offset+.7))continue;
            if(!(component.markers&graphics::rail_name_text_marker)) {
                for(auto index:component.vertices) {
                    body.add(view.points[index]);
                    const auto surface=(view.mesh.vertices[index].road_flags>>graphics::road_render_surface_shift)&255U;
                    if(surface==graphics::rail_station_matte_sign_surface)paint.add(view.points[index]);
                }
                if(component.bounds.span(1)>.15 && component.bounds.span(0)<.10 && component.bounds.span(2)<.10 &&
                    component.bounds.high[1]>=deck+3.27-tolerance && component.bounds.low[1]<=deck+3.02+tolerance)++hangers;
            }
        }
        require(body.span(2)>.90 && body.span(2)<1.15 && body.span(0)<.15,
            "number plate is not perpendicular to the platform/rail direction");
        require(body.low[1]>=deck+2.5-tolerance && body.high[1]<=deck+3.27+tolerance,
            "hanging number plate left its intended roof-to-headroom band");
        require(hangers==2U,"number plate lacks two actual roof-connected hangers");
        const double center=(body.low[0]+body.high[0])*.5;
        require(body.low[0]>=-canopy*.5-tolerance && body.high[0]<=canopy*.5+tolerance &&
            !body.overlaps(0,-17.85,-5.00),"hanging number plate is outside a surviving roof segment");
        for(const auto& [id,component]:view.components) {
            (void)id;const auto& b=component.bounds;
            if(std::abs(b.span(0)-.14)>tolerance ||
                std::abs(b.span(2)-rail::rail_station_platform_half_width(station.layout)*1.60)>tolerance ||
                std::abs(b.low[1]-(deck-.08+3.12))>tolerance ||
                !b.overlaps(2,offset-.7,offset+.7))continue;
            const double post=(b.low[0]+b.high[0])*.5;
            require(!body.overlaps(0,post-.30,post+.30),"hanging number plate intersects its support/brace bay");
        }
        for(std::size_t i=0;i<view.mesh.vertices.size();++i) {
            const auto& v=view.mesh.vertices[i];
            if(view.mesh.structural_values[i]!=graphics::rail_station_visual_code ||
                (v.asset_material&(guide_marker|graphics::rail_name_text_marker))!=(guide_marker|graphics::rail_name_text_marker))continue;
            const auto& p=view.points[i];
            if(std::abs(p[2]-offset)>.7)continue;
            const unsigned face=p[0]>center?1U:0U;
            ++text_vertices[face];faces[face].add(p);
            glyph_points[face].push_back({(p[2]-offset)*(face==0U?1.:-1.),p[1]-deck});
        }
        for(unsigned face=0;face<2U;++face) {
            require(text_vertices[face]>0U && faces[face].span(0)<tolerance,"actual number lettering missing on one longitudinal-facing side");
            require(faces[face].span(1)>.07 && faces[face].span(2)>.015,"number lettering is degenerate");
            require(faces[face].low[1]>paint.low[1] && faces[face].high[1]<paint.high[1] &&
                faces[face].low[2]>paint.low[2] && faces[face].high[2]<paint.high[2],
                "number lettering is outside its painted panel");
            require(face==0U?faces[face].high[0]<paint.low[0]:faces[face].low[0]>paint.high[0],
                "number lettering is embedded inside the housing");
            check_upright_digit(view,platform,offset,center,face,faces[face]);
        }
        require(text_vertices[0]==text_vertices[1],"number plate faces have different lettering");
        for(auto& points:glyph_points)std::sort(points.begin(),points.end());
        for(std::size_t i=0;i<glyph_points[0].size();++i)
            require(std::abs(glyph_points[0][i][0]-glyph_points[1][i][0])<tolerance &&
                std::abs(glyph_points[0][i][1]-glyph_points[1][i][1])<tolerance,
                "opposite number face is mirrored or carries different glyphs");
    }
}

void geometry_cases(const terrain::TerrainHeightfield& terrain) {
    for(double requested_heading:{0.,.63,std::numbers::pi*.5})for(unsigned id:{1U,2U}) {
        rail::RailNetwork network;
        auto state=network.capture_persistent_state();state.next_station_id=id;restore(network,state);
        require(network.add_station(24.,16.,"Plain",terrain,2U,rail::RailElevationMode::Surface,{},
            rail::RailStationLayout::LocalThreeCar,requested_heading)==id,"Local station creation failed");
        const auto& station=network.stations().front();
        const double heading=network.station_heading_radians(id);
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            context="Local heading="+std::to_string(heading)+" id="+std::to_string(id)+" lod="+std::to_string(int(lod));
            const auto before=network.state_hash();
            const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod);
            require(before==network.state_hash(),"detail rendering mutated persistent station state");
            check_equipment_shader_route(mesh);
            const MeshView view(mesh,station,heading);
            if(lod==graphics::CorridorRenderLod::Near) {
                require(marked_vertices(mesh,column_marker)>0U,"H-column geometry missing");
                require(marked_vertices(mesh,column_marker)<=1024U && marked_vertices(mesh,bolt_marker)<=1536U &&
                    marked_vertices(mesh,guide_marker)<=1024U,"Local steel detail vertex budget exceeded");
                check_materials_and_clearance(view,station,heading);
                check_h_columns(view,station,true);check_bolts(view,station);check_hanging_guides(view,station);
            } else {
                require(marked_vertices(mesh,detail_markers)==0U,"Near-only steel, bolts, or number plate survived Medium/Far");
                if(lod==graphics::CorridorRenderLod::Medium)check_h_columns(view,station,false);
            }
            std::cout<<context<<" H="<<marked_vertices(mesh,column_marker)<<" bolt="<<marked_vertices(mesh,bolt_marker)
                <<" hanging="<<marked_vertices(mesh,guide_marker)<<'\n';
        }
    }
}

void excluded_and_central_cases(const terrain::TerrainHeightfield& terrain) {
    struct Case {rail::RailStationLayout layout;bool civic;bool bound;rail::RailElevationMode mode;};
    const std::array cases{
        Case{rail::RailStationLayout::CentralTenCar,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::CentralTenCar,true,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,true,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::CorridorThreeCar,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LegacyCompact,false,false,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,false,true,rail::RailElevationMode::Surface},
        Case{rail::RailStationLayout::LocalThreeCar,false,false,rail::RailElevationMode::Underground}};
    for(const auto& test:cases)for(double angle:{0.,.63,std::numbers::pi*.5}) {
        rail::RailNetwork network;
        rail::StationDocumentRevision document{};
        if(test.bound) {
            document.kind=rail::StationDocumentKind::SurfaceSidePlatform;
            document.recipe_revision=rail::rail_surface_side_platform_recipe_revision;
            document.source_asset={assets::make_test_asset_uuid(42U),1U};document.layout_hash=1U;
        }
        const auto id=network.add_station(24.,16.,"Plain",terrain,2U,test.mode,document,test.layout,angle);
        require(id!=0U,"excluded station creation failed");
        auto state=network.capture_persistent_state();state.stations.front().civic_concourse=test.civic;restore(network,state);
        const double heading=network.station_heading_radians(id);
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            context="excluded layout="+std::to_string(int(test.layout))+" civic="+std::to_string(test.civic)+
                " bound="+std::to_string(test.bound)+" mode="+std::to_string(int(test.mode))+
                " heading="+std::to_string(heading)+" lod="+std::to_string(int(lod));
            const auto mesh=graphics::build_rail_mesh(network,0.,&terrain,nullptr,nullptr,lod);
            if(!test.bound)check_equipment_shader_route(mesh);
            require(marked_vertices(mesh,detail_markers)==0U,"Local steel experiment leaked into an excluded layout");
            if(test.layout==rail::RailStationLayout::CentralTenCar && lod!=graphics::CorridorRenderLod::Far) {
                const MeshView view(mesh,network.stations().front(),heading);
                check_h_columns(view,network.stations().front(),false);
                // Existing parallel platform boards retain two grounded posts;
                // do not snapshot fonts, equipment, or unrelated civic fittings.
                unsigned board_posts=0;
                for(const auto& [component_id,component]:view.components) {
                    (void)component_id;
                    if(!(component.markers&graphics::rail_station_sign_structure_marker) ||
                        component.markers&graphics::rail_name_text_marker)continue;
                    const auto& b=component.bounds;
                    if(std::abs(b.span(0)-.07)<tolerance && std::abs(b.span(2)-.09)<tolerance &&
                        std::abs(b.span(1)-1.44)<tolerance)++board_posts;
                }
                require(board_posts==4U,"Central parallel two-post nameboard layout changed");
            }
        }
    }
}
} // namespace
int main() {
    try {
        const auto terrain=flat_terrain();
        geometry_cases(terrain);excluded_and_central_cases(terrain);
        std::cout<<"Station steel detail tests passed\n";
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<'\n';return 1;
    }
}
