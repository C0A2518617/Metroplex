#include "engine/graphics/road_activity.h"
#include "engine/graphics/road_wire_animation.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/terrain_material_field.h"
#include "engine/terrain/terrain_material.h"
#include "engine/transport/road_corridor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* what) {if(!value)throw std::runtime_error(what);}
std::array<double,2> project(const graphics::RoadCamera& camera,const graphics::RoadRenderVertex& v) {
    const auto rows=camera.clip_rows(16./9.);
    const double p[]{v.position[0]-camera.center_x,v.position[1],v.position[2]-camera.center_y,1.};
    std::array<double,4> clip{};
    for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=rows[r*4+c]*p[c];
    return {clip[0]/clip[3],-clip[1]/clip[3]};
}
void plates() {
    // Exercise the actual common parked/moving vehicle generators, including
    // each caller's curved fascia projection. A normal-only test misses text
    // that faces the observer correctly while every digit is mirrored.
    for(unsigned style=0;style<7;++style)for(unsigned lod=0;lod<2;++lod)
        for(double heading:{0.,.73,2.21}) {
            const auto mesh=graphics::build_parked_road_vehicle_visual(static_cast<std::uint8_t>(style),0,0,0,heading,{.4F,.4F,.4F,1},lod);
            std::array<unsigned,2> count{};
            for(std::size_t i=0;i+3<mesh.vertices.size();) {
                const auto& a=mesh.vertices[i];
                if(std::abs(a.color[0]-.055F)>1e-5F || std::abs(a.color[1]-.13F)>1e-5F ||
                    std::abs(a.color[2]-.10F)>1e-5F) {++i;continue;}
                const double local_x=a.position[0]*std::cos(heading)+a.position[2]*std::sin(heading);
                const bool rear=local_x<0;
                graphics::RoadCamera camera{};camera.allow_horizon=true;
                camera.yaw=(rear?std::numbers::pi/2:-std::numbers::pi/2)-heading;
                camera.pitch=1.42;camera.target_height=a.position[1];camera.world_height=5.;
                const auto left=project(camera,a),right=project(camera,mesh.vertices[i+1]);
                require(left[0]<right[0],"actual registration ink reads right-to-left");
                require(project(camera,mesh.vertices[i+2])[1]<right[1],"registration ink upside down");
                ++count[rear?1:0];i+=4;
            }
            require(count[0]>30 && count[1]>30,"front/rear registration audit did not find glyphs");
        }
}
void sign_faces() {
    // Storefront/utility/park sign atlas helper, each outward-facing board
    // independently oriented. Existing road artwork has its own 96-case test.
    for(double heading:{0.,.63,1.7,3.14}) {
        graphics::RoadRenderMesh mesh;
        graphics::append_japanese_sign_face(mesh,0,1,0,4,1,heading,58);
        graphics::RoadCamera camera{};camera.allow_horizon=true;camera.pitch=1.3;
        camera.yaw=std::numbers::pi-heading;camera.world_height=8;camera.target_height=1.5;
        require(mesh.vertices.size()==4,"sign atlas face absent");
        const graphics::RoadRenderVertex* left=nullptr;const graphics::RoadRenderVertex* right=nullptr;
        for(const auto& v:mesh.vertices)if(v.road_coordinates[1]==0) {
            if(v.road_coordinates[0]==0)left=&v;else right=&v;
        }
        require(left && right && project(camera,*left)[0]<project(camera,*right)[0],"storefront/utility atlas text mirrored");
    }
}
void shore_material() {
    for(auto type:{terrain::WaterBodyType::Ocean,terrain::WaterBodyType::Lake,terrain::WaterBodyType::River}) {
        terrain::TerrainMaterialInput in{};in.near_water=true;in.water_type=type;
        in.fixture=terrain::TerrainFixture::Coastal;in.height=70.2F;in.water_level=70.F;
        in.water_proximity=.1F;in.seed=99;
        const auto beach=terrain::evaluate_terrain_material(in);
        require(beach.shore>.65F,"low gentle shore must form sand/alluvium even at elevated lake");
        for(float slope:{30.F,55.F,89.F}) {
            auto cliff=in;const float angle=slope*std::numbers::pi_v<float>/180;
            cliff.normal_x=std::sin(angle);cliff.normal_y=std::cos(angle);
            require(terrain::evaluate_terrain_material(cliff).shore==0,"sand leaked onto cliff");
        }
        auto inland=in;inland.near_water=false;
        require(terrain::evaluate_terrain_material(inland).shore==0,"water altitude alone painted inland sand");
        auto raised=in;raised.height=78;
        require(terrain::evaluate_terrain_material(raised).shore==0,"raised shore retained sand");
        for(float camera:{12.F,80.F,400.F}) {auto lod=in;lod.camera_world_height=camera;
            require(std::abs(terrain::evaluate_terrain_material(lod).shore-beach.shore)<1e-6F,"beach moved with camera LOD");}
        float smallest=1,largest=0;
        for(unsigned x=0;x<20;++x) {auto patch=in;patch.world_x=x*17.F;patch.water_proximity=.6F;
            const auto material=terrain::evaluate_terrain_material(patch);
            smallest=std::min(smallest,material.shore);largest=std::max(largest,material.shore);
            require(std::abs(material.grass+material.soil+material.rock+material.shore-1)<1e-5F,"shore material weights not normalized");
            require(material.soil>0,"beach-to-grass soil apron missing");}
        require(largest-smallest>.03F,"beach width has no spatial variation");
    }
}
using Grid=std::map<std::pair<int,int>,std::uint8_t>;
Grid terrain_visuals(const graphics::TerrainRenderPageCache& cache) {
    Grid result;
    for(const auto* page:cache.pages())for(std::size_t i=0;i<page->mesh.vertices.size();++i) {
        const auto& p=page->mesh.vertices[i].position;
        result[{static_cast<int>(std::lround(p[0])),static_cast<int>(std::lround(p[2]))}]=page->visual_values[i];
    }
    return result;
}
void shore_streaming() {
    terrain::TerrainConfig config{};config.resolution=33;config.sample_spacing=1;
    config.fixture=terrain::TerrainFixture::Coastal;config.water_level=0;
    terrain::TerrainHeightfield field(config);
    // A continuous shallow coast crosses a page edge at x=0. Keep identical
    // heights in both copies of the shared edge, just as the edit journal does.
    for(int px=-1;px<=0;++px)for(int pz=-1;pz<=0;++pz) {
        auto& page=field.ensure_resident({px,pz});
        for(unsigned z=0;z<33;++z)for(unsigned x=0;x<33;++x)
            page.heights[z*33+x]=static_cast<float>(px*32+static_cast<int>(x))*.08F;
        ++page.version;
    }
    graphics::TerrainRenderPageCache near,far;
    near.synchronize(field,nullptr,1);far.synchronize(field,nullptr,8);
    const auto high=terrain_visuals(near),low=terrain_visuals(far);
    unsigned dry_beaches=0;
    for(const auto& [point,visual]:low) {
        require(high.at(point)==visual,"LOD changed physical shore material classification");
        bool water;terrain::WaterBodyType type;float proximity,curvature;
        terrain::unpack_terrain_visual(visual,water,type,proximity,curvature);
        if(point.first>0 && point.first<=8 && water && proximity<1)++dry_beaches;
    }
    require(dry_beaches>0,"coarse terrain lost dry shoreline classification");
    auto& raised=field.ensure_resident({0,0});
    for(auto& h:raised.heights)h+=12.F;++raised.version;raised.edited=true;
    const auto& rebuilt=near.synchronize(field,nullptr,1);
    require(rebuilt.pages_updated+rebuilt.pages_created>0,"terrain edit did not invalidate beach");
    const auto after=terrain_visuals(near);
    bool water;terrain::WaterBodyType type;float proximity,curvature;
    terrain::unpack_terrain_visual(after.at({8,8}),water,type,proximity,curvature);
    require(!water || proximity==1,"raised terrain kept former beach");
}
void restored_shore_cache() {
    terrain::TerrainConfig config{};config.generator_version=terrain::terrain_generator_new200k_version;
    config.fixture=terrain::TerrainFixture::RiverValley;
    terrain::TerrainHeightfield source(config);
    const auto field=graphics::build_terrain_material_field(source,392,0,2,1);
    bool wet;terrain::WaterBodyType body;float proximity,curvature;
    terrain::unpack_terrain_visual(static_cast<std::uint8_t>(field[8+12*3]),wet,body,proximity,curvature);
    require(wet && body==terrain::WaterBodyType::River && proximity<1,
        "world material field overrode New200K dry shore with inland cover");
    auto& page=source.ensure_resident({11,0});page.heights[7]+=3.F;++page.version;page.edited=true;
    require(page.authored_water_surfaces.size()==page.heights.size(),"authored water datum cache missing");
    require(page.height_bytes()>=page.heights.size()*(sizeof(float)*3+2),"cached shoreline memory unaccounted");
    auto state=source.capture_persistent_state();
    // Serialized TerrainPage records contain only height/edit state. Simulate
    // their derived arrays being absent and demand regeneration on restore.
    for(auto& saved:state.edited_pages) {saved.authored_bank_distances.clear();saved.authored_water_surfaces.clear();
        saved.authored_flags.clear();saved.authored_land_covers.clear();}
    terrain::TerrainHeightfield restored(config);require(restored.restore_persistent_state(state),"edited terrain restore failed");
    const auto& loaded=restored.ensure_resident({11,0});
    require(loaded.heights==page.heights && loaded.version==page.version,"rebuilding shore cache changed saved edit");
    require(loaded.authored_water_surfaces==page.authored_water_surfaces && loaded.authored_flags==page.authored_flags,
        "restored shore cache differs from generated metadata");
    terrain::TerrainHeightfield legacy(terrain::TerrainConfig{});
    require(legacy.ensure_resident({0,0}).authored_water_surfaces.empty(),"non-authored pages allocate water cache");
}
bool carriageway(const graphics::RoadRenderVertex& v) {
    const auto mask=graphics::RoadRenderJunction|graphics::RoadRenderCorridorBand|(255U<<graphics::road_render_surface_shift);
    return (v.road_flags&~mask)==0 && (v.road_flags&graphics::RoadRenderCorridorBand)!=0;
}
double cross(const graphics::RoadRenderVertex& a,const graphics::RoadRenderVertex& b,double x,double z) {
    return (b.position[0]-a.position[0])*(z-a.position[2])-(b.position[2]-a.position[2])*(x-a.position[0]);
}
unsigned floor_coverage(const graphics::RoadRenderMesh& mesh,double x,double z) {
    unsigned count=0;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];if(!carriageway(a))continue;
        const auto& b=mesh.vertices[mesh.indices[i+1]];const auto& c=mesh.vertices[mesh.indices[i+2]];
        const auto ab=cross(a,b,x,z),bc=cross(b,c,x,z),ca=cross(c,a,x,z);
        if((ab>1e-5 && bc>1e-5 && ca>1e-5)||(ab< -1e-5 && bc< -1e-5 && ca< -1e-5))++count;
    }
    return count;
}
void junctions() {
    using transport::RoadProfile;
    for(auto profile:{RoadProfile::Local,RoadProfile::Collector,RoadProfile::Arterial,RoadProfile::HighCapacity})
        for(double skew:{0.,.29,.61}) for(bool mixed:{false,true}) {
            transport::RoadNetworkSource roads;require(roads.add_node({1,{0,0},{}}),"junction root");
            for(unsigned i=0;i<4;++i) {
                const double angle=i*std::numbers::pi/2+(i%2?skew:0);
                require(roads.add_node({i+2,{120*std::cos(angle),120*std::sin(angle)}, {}}),"junction endpoint");
                require(roads.add_segment({i+1,1,i+2,mixed?static_cast<RoadProfile>(i):profile}),"junction approach");
            }
            const auto junction=graphics::build_road_junction_geometry(roads,*roads.find_node(1));
            require(junction.approaches.size()==4,"four-way junction absent");
            std::vector<graphics::RoadRenderMesh> approaches;
            for(const auto& a:junction.approaches) {
                graphics::RoadSegmentCutbacks trim{};trim.from=a.cutback;
                approaches.push_back(graphics::build_road_segment_mesh(roads,*roads.find_segment(a.segment_id),nullptr,nullptr,nullptr,
                    graphics::CorridorRenderLod::Near,&trim));
            }
            unsigned triangles=0;
            for(std::size_t i=0;i<junction.mesh.indices.size();i+=3) {
                const auto& a=junction.mesh.vertices[junction.mesh.indices[i]];if(!carriageway(a))continue;
                const auto& b=junction.mesh.vertices[junction.mesh.indices[i+1]];const auto& c=junction.mesh.vertices[junction.mesh.indices[i+2]];
                require(a.road_profile==graphics::road_visual_profile_code(mixed?RoadProfile::Arterial:profile),"junction overwrote approach profile");
                const auto expected_surface=(mixed || profile==RoadProfile::Arterial)?
                    corridor::CorridorSurface::Concrete:corridor::CorridorSurface::Asphalt;
                require(((a.road_flags>>graphics::road_render_surface_shift)&255U)==static_cast<unsigned>(expected_surface),
                    "junction replaced authored Concrete/Asphalt surface");
                require(std::abs(a.position[1]-graphics::road_surface_render_offset)<1e-6,"junction depth plane differs from road");
                require(a.position[1]==b.position[1] && b.position[1]==c.position[1],"flat asphalt normal differs");
                const double x=(a.position[0]+b.position[0]+c.position[0])/3.,z=(a.position[2]+b.position[2]+c.position[2])/3.;
                require(floor_coverage(junction.mesh,x,z)==1,"junction duplicates coplanar floor triangles");
                for(const auto& approach:approaches)require(floor_coverage(approach,x,z)==0,"road and junction floors overlap");
                ++triangles;
            }
            require(triangles>0,"junction asphalt absent");
        }
}
void wires() {
    graphics::RoadRenderMesh mesh;
    std::array<graphics::RoadUtilityPoleAnchor,2> anchors{{{1,{-10,3},{0,1},9.2,1},{1,{10,3},{0,1},9.2,1}}};
    for(auto& a:anchors)a.road_corridor.push_back({{{-12,-4},{12,-4},{12,4},{-12,4}}});
    graphics::append_road_junction_wires(mesh,anchors);
    require(mesh.utility_wire_span_count==1,"junction span fixture absent");
    std::set<float> phases;
    unsigned fixed=0,moving=0;
    for(const auto& v:mesh.vertices) {
        require(v.asset_material==graphics::road_wire_animation_marker,"cable payload absent");
        const float t=v.road_coordinates[0];require(t>=0 && t<=1,"span parameter outside supports");
        phases.insert(v.road_coordinates[1]);
        if(t==0 || t==1) {require(graphics::road_wire_endpoint_envelope(t)==0,"wire support moved");++fixed;}
        else {require(graphics::road_wire_endpoint_envelope(t)>0,"wire midpoint frozen");++moving;}
    }
    require(fixed==40 && moving>0 && phases.size()==5,"wires share phase or missing exact supports");
    require(graphics::road_wire_endpoint_envelope(.5F)==1,"wire maximum not at midpoint");
    transport::RoadNetworkSource roads;roads.add_node({1,{0,0},{}});roads.add_node({2,{120,0},{}});
    roads.add_segment({1,1,2,transport::RoadProfile::Local});
    const auto segment=graphics::build_road_segment_mesh(roads,roads.segments().front());
    unsigned tagged=0,static_poles=0;
    for(const auto& v:segment.vertices) {
        if(v.asset_material==graphics::road_wire_animation_marker)++tagged;
        else if(v.position[1]>2 && (v.road_flags&graphics::RoadRenderRoadsideProp))++static_poles;
    }
    require(segment.utility_wire_span_count>0 && tagged>0,"segment lighting metadata erased wire payload");
    require(static_poles>0,"poles were marked as wind-deformed wires");
}
}
int main() {try {plates();sign_faces();shore_material();shore_streaming();restored_shore_cache();junctions();wires();
    std::cout<<"World visual geometry: plate/sign projection, shore/LOD/edit, junction overlap and wire payload passed\n";
    return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
