#include "engine/graphics/road_render.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/terrain_heightfield.h"
#include "shaders/maintenance_cover_material.h"
#include "shaders/junction_signal_phase.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace metroplex;
namespace {
void require(bool b,const char* why){if(!b)throw std::runtime_error(why);}
unsigned element(const graphics::RoadRenderVertex& v){return (v.road_flags>>8)&255U;}
bool cover(const graphics::RoadRenderVertex& v){return graphics::maintenance_cover_element(element(v));}
double road_height(const graphics::RoadRenderMesh& m,double x,double z) {
    for(std::size_t i=0;i<m.indices.size();i+=3) {
        const auto& a=m.vertices[m.indices[i]];
        if(element(a)!=0 || !(a.road_flags&graphics::RoadRenderCorridorBand) ||
            (a.road_flags&(graphics::RoadRenderLaneMarking|graphics::RoadRenderElementBoundary)))continue;
        const auto& b=m.vertices[m.indices[i+1]];const auto& c=m.vertices[m.indices[i+2]];
        const double ax=a.position[0],az=a.position[2],bx=b.position[0],bz=b.position[2],cx=c.position[0],cz=c.position[2];
        const double den=(bz-cz)*(ax-cx)+(cx-bx)*(az-cz);if(std::abs(den)<1.e-10)continue;
        const double u=((bz-cz)*(x-cx)+(cx-bx)*(z-cz))/den;
        const double v=((cz-az)*(x-cx)+(ax-cx)*(z-cz))/den;
        if(u>=-1.e-5 && v>=-1.e-5 && u+v<=1.00001)return u*a.position[1]+v*b.position[1]+(1-u-v)*c.position[1];
    }
    return std::numeric_limits<double>::quiet_NaN();
}
void material() {
    using namespace graphics;
    for(unsigned e:{16U,23U,24U})for(float pixel:{.0005F,.003F,.03F})for(int i=-32;i<=32;++i)for(int j=-32;j<=32;++j) {
        const auto c=maintenance_cover_color(e,i*.01F,j*.01F,pixel,1.F);
        require(std::isfinite(c.r)&&c.r>=0&&c.r<=1&&c.g>=0&&c.g<=1&&c.b>=0&&c.b<=1,"invalid material");
        const auto far=maintenance_cover_color(e,i*.01F,j*.01F,pixel,0.F);
        require(far.r==.17F&&far.g==.185F&&far.b==.18F,"distant detail not faded");
    }
    const auto slot=maintenance_cover_color(16U,0.F,-.22F,.0005F,1.F);
    const auto rim=maintenance_cover_color(16U,.31F,0.F,.0005F,1.F);
    const auto seam=maintenance_cover_color(16U,.291F,0.F,.0005F,1.F);
    require(slot.r<.04F&&seam.r<.05F&&rim.r>.25F,"round recess/frame/seam");
    const auto blue=maintenance_cover_color(23U,.115F,0.F,.0005F,1.F);
    const auto yellow=maintenance_cover_color(24U,.185F,0.F,.0005F,1.F);
    require(blue.b>blue.r&&yellow.r>yellow.b,"existing frame colors changed meaning");
}
void mesh(double angle,bool curve,bool terrain_follow,bool fixed_slope,transport::RoadGrade grade,bool tunnel=false) {
    using namespace graphics;using namespace transport;
    RoadNetworkSource roads;
    const auto transform=[&](double x,double z){return RoadGeometryPoint{20.+x*std::cos(angle)-z*std::sin(angle),20.+x*std::sin(angle)+z*std::cos(angle)};};
    const auto begin=transform(0,0),end=transform(120,curve?20:0);
    require(roads.add_node({1,{begin.x,begin.y},{}})&&roads.add_node({2,{end.x,end.y},{}}),"nodes");
    RoadSourceSegment s;s.id=9;s.from_node=1;s.to_node=2;s.profile=RoadProfile::Collector;s.grade=grade;
    s.geometry=curve?std::vector<RoadGeometryPoint>{begin,transform(30,2),transform(60,7),transform(90,14),end}:
        std::vector<RoadGeometryPoint>{begin,end};
    if(fixed_slope){s.elevation_mode=RoadElevationMode::Fixed;s.fixed_elevation=3.;s.linear_vertical_profile=true;s.fixed_elevation_end=7.8;}
    if(grade==RoadGrade::GradeSeparated){s.elevation_mode=RoadElevationMode::Fixed;s.fixed_elevation=tunnel?-12.:40.;s.fixed_elevation_end=s.fixed_elevation;s.linear_vertical_profile=false;}
    require(roads.add_segment(s),"segment");
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Rolling;config.amplitude=18;config.sample_spacing=.5;config.water_level=-100;
    terrain::TerrainHeightfield land(config);land.update_residency(60,60,8);
    RoadSegmentCutbacks cuts;cuts.from.emplace();cuts.to.emplace();cuts.from->distance=8.;cuts.to->distance=8.;cuts.from->marking_clearance=5.;cuts.to->marking_clearance=5.;
    const auto m=build_road_segment_mesh(roads,*roads.find_segment(9),nullptr,terrain_follow?&land:nullptr,nullptr,CorridorRenderLod::Near,&cuts);
    unsigned round=0,water=0,fire=0;double min_gap=100,max_gap=-100;
    for(const auto& v:m.vertices)if(cover(v)) {
        const auto e=element(v);round+=e==16;water+=e==23;fire+=e==24;
        require((v.road_flags&(RoadRenderTrafficSignal|RoadRenderRoadsideProp))==0,"cover classified as lamp/prop");
        require((v.asset_material&0xffff0000U)!=junction_signal_material_marker,"cover collides with signal metadata");
        require((v.asset_material&0x80000000U)!=0,"parent lighting metadata missing");
        require(v.color[1]>13 && v.color[1]<112,"junction clearance lost");
        require(std::abs(v.road_coordinates[0])<.321F&&std::abs(v.road_coordinates[1])<.321F,"local metre coordinates lost");
    }
    if(grade!=RoadGrade::AtGrade){require(round+water+fire==0,"cover on bridge/tunnel");return;}
    require(round>0&&water>0&&fire>0,"missing cover type");
    for(std::size_t i=0;i<m.indices.size();i+=3) {
        const auto& a=m.vertices[m.indices[i]];if(!cover(a))continue;
        const auto& b=m.vertices[m.indices[i+1]];const auto& c=m.vertices[m.indices[i+2]];
        for(const auto weights: {std::array<double,3>{1,0,0},{0,1,0},{0,0,1},{.5,.5,0},{.5,0,.5},{0,.5,.5},{1./3,1./3,1./3}}) {
            double x=0,y=0,z=0;const graphics::RoadRenderVertex* vs[]{&a,&b,&c};
            for(unsigned j=0;j<3;++j){x+=weights[j]*vs[j]->position[0];y+=weights[j]*vs[j]->position[1];z+=weights[j]*vs[j]->position[2];}
            const auto base=road_height(m,x,z);require(std::isfinite(base),"cover outside asphalt footprint");
            min_gap=std::min(min_gap,y-base);max_gap=std::max(max_gap,y-base);
        }
    }
    std::cout<<"angle="<<angle<<" curved="<<curve<<" terrain="<<terrain_follow<<" slope="<<fixed_slope<<" gap_m="<<min_gap<<","<<max_gap<<'\n';
    require(min_gap>.0005&&max_gap<.025,"cover floats/intersects road triangles");
    for(auto lod:{CorridorRenderLod::Medium,CorridorRenderLod::Far}) {
        const auto far=build_road_segment_mesh(roads,*roads.find_segment(9),nullptr,terrain_follow?&land:nullptr,nullptr,lod,&cuts);
        require(std::none_of(far.vertices.begin(),far.vertices.end(),cover),"distant cover cost");
    }
}
}
int main(){try{material();for(double a:{0.,.37,1.5})for(bool curve:{false,true}){
    mesh(a,curve,false,false,transport::RoadGrade::AtGrade);
    mesh(a,curve,false,true,transport::RoadGrade::AtGrade);
    mesh(a,curve,true,false,transport::RoadGrade::AtGrade);
}
mesh(.37,true,true,true,transport::RoadGrade::GradeSeparated);
mesh(.37,true,true,true,transport::RoadGrade::GradeSeparated,true);
std::cout<<"maintenance covers passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
