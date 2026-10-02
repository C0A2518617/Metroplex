#include "engine/app/population_city_fixture.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <unordered_map>

namespace {
using namespace metroplex;
struct Projection { transport::RoadGeometryPoint point{}, tangent{}; double station=0, lateral=0; };
Projection project(const transport::RoadNetworkSource& roads,
    const transport::RoadSourceSegment& segment, transport::RoadGeometryPoint target) {
    const auto points=transport::segment_centerline(segment, roads.find_node(segment.from_node)->position,
        roads.find_node(segment.to_node)->position);
    Projection result;
    double nearest=std::numeric_limits<double>::max(), station=0;
    for(std::size_t i=1;i<points.size();++i) {
        const auto a=points[i-1],b=points[i];
        const double dx=b.x-a.x,dz=b.y-a.y,length=std::hypot(dx,dz);
        if(length<1e-9)continue;
        const double px=target.x-a.x,pz=target.y-a.y;
        const double t=std::clamp((px*dx+pz*dz)/(length*length),0.0,1.0);
        const double distance=std::hypot(px-t*dx,pz-t*dz);
        if(distance<nearest) {
            nearest=distance;
            result={{a.x+t*dx,a.y+t*dz},{dx/length,dz/length},station+t*length,(pz*dx-px*dz)/length};
        }
        station+=length;
    }
    return result;
}

bool low_sidewalk(const graphics::RoadRenderMesh& mesh, transport::RoadGeometryPoint point, double ground_y) {
    bool seen=false;
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        if(((a.road_flags>>graphics::road_render_element_shift)&0xffU)!=
                static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) ||
            (a.road_flags&(graphics::RoadRenderCurbFace|graphics::RoadRenderElementBoundary|
                graphics::RoadRenderRoadsideProp))!=0)continue;
        const double dx=b.position[0]-a.position[0],dz=b.position[2]-a.position[2];
        const double ex=c.position[0]-a.position[0],ez=c.position[2]-a.position[2];
        const double determinant=dx*ez-dz*ex;
        if(std::abs(determinant)<1e-8)continue;
        const double px=point.x-a.position[0],pz=point.y-a.position[2];
        const double u=(px*ez-pz*ex)/determinant,v=(dx*pz-dz*px)/determinant;
        if(u<-.0001||v<-.0001||u+v>1.0001)continue;
        const double height=a.position[1]+u*(b.position[1]-a.position[1])+v*(c.position[1]-a.position[1]);
        if(std::abs(height-(ground_y+graphics::road_surface_render_offset+.02))>.002) {
            std::cerr<<"Driveway surface y="<<height<<" at "<<point.x<<','<<point.y<<'\n';
            return false;
        }
        seen=true;
    }
    return seen;
}
}

int main() {
    using namespace metroplex;
    std::size_t total_checked=0, total_failed=0;
    const auto defaults=app::new200k_city_config();
    for(auto seed : {defaults.seed, std::uint64_t{200000}}) {
        auto config=defaults;config.seed=seed;
        const auto city=app::make_population_city_blueprint(config);
        terrain::TerrainConfig ground_config;
        ground_config.fixture=terrain::TerrainFixture::RiverValley;
        ground_config.generator_version=terrain::terrain_generator_new200k_version;
        ground_config.water_level=-1;
        terrain::TerrainHeightfield ground(ground_config);
        // Semantic accesses are independent of mesh budget. Avoid allocating
        // the entire city to verify its road/parcel ownership contract.
        const auto landscape=app::build_population_city_landscape_mesh(city,nullptr,false,0U,0U);
        const auto parking_count=static_cast<std::size_t>(std::count_if(city.parcels.begin(),city.parcels.end(),
            [](const auto& p){return !p.buildable&&!p.civic_site&&p.open_space==app::OpenSpaceType::ParkingLot;}));
        if(landscape.driveway_accesses.size()!=parking_count) {
            std::cerr<<"Missing parking access metadata seed="<<seed<<" lots="<<parking_count
                <<" accesses="<<landscape.driveway_accesses.size()<<'\n';++total_failed;
        }
        graphics::RoadNodeRenderCache nodes;
        nodes.set_terrain(&ground);
        std::unordered_map<transport::RoadSegmentId,std::vector<graphics::RoadDrivewayAccess>> by_road;
        for(const auto& access:landscape.driveway_accesses)by_road[access.segment_id].push_back(access);
        for(const auto& [id,accesses]:by_road){(void)accesses;nodes.mark_segment_created(id);}
        nodes.rebuild(city.roads);
        for(const auto& [id,accesses]:by_road) {
            const auto* segment=city.roads.find_segment(id);
            if(!segment){++total_failed;continue;}
            const auto* cutbacks=nodes.find_segment_cutbacks(id);
            const auto mesh=graphics::build_road_segment_mesh(city.roads,*segment,nullptr,&ground,nullptr,
                graphics::CorridorRenderLod::Near,cutbacks,accesses);
            const auto& runtime=transport::road_corridor_type(segment->profile);
            for(const auto& access:accesses) {
                const auto p=project(city.roads,*segment,access.center);
                const double sign=p.lateral<0?-1.0:1.0;
                const double extent=p.lateral<0?runtime.left_extent:runtime.right_extent;
                const double lateral=sign*(extent-.30);
                const transport::RoadGeometryPoint sample{p.point.x-p.tangent.y*lateral,
                    p.point.y+p.tangent.x*lateral};
                ++total_checked;
                if(!low_sidewalk(mesh,sample,ground.sample_render_height(sample.x,sample.y))) {
                    if(total_failed<20)std::cerr<<"Uncut driveway seed="<<seed<<" road="<<id
                        <<" x="<<access.center.x<<" z="<<access.center.y<<" width="<<access.width
                        <<" station="<<p.station<<" from="<<(cutbacks&&cutbacks->from?cutbacks->from->distance:0)
                        <<" to="<<(cutbacks&&cutbacks->to?cutbacks->to->distance:0)<<'\n';
                    ++total_failed;
                }
                bool obstructed=false;
                for(const auto& v:mesh.vertices) {
                    if((v.road_flags&(graphics::RoadRenderRoadsideProp|graphics::RoadRenderStreetLight))==0 ||
                        v.position[1]<.22 || v.position[1]>1.80)continue;
                    const double dx=v.position[0]-p.point.x,dz=v.position[2]-p.point.y;
                    const double along=dx*p.tangent.x+dz*p.tangent.y;
                    const double across=sign*(-dx*p.tangent.y+dz*p.tangent.x);
                    if(std::abs(along)<access.width*.5-.10 && across>extent-.70 && across<extent+.05) {
                        obstructed=true;break;
                    }
                }
                if(obstructed){std::cerr<<"Furniture blocks driveway seed="<<seed<<" road="<<id<<'\n';++total_failed;}
            }
        }
        {
            unsigned shown=0;
            for(const auto& parcel:city.parcels) {
                const auto& f=parcel.formation.footprint;
                if(parcel.buildable||parcel.civic_site||parcel.open_space!=app::OpenSpaceType::ParkingLot||
                    f.width>4.0||f.depth>10.5)continue;
                std::cout<<"Parking capture seed="<<seed<<" x="<<f.center_x<<" z="<<f.center_z<<" rotation="<<f.rotation
                    <<" width="<<f.width<<" depth="<<f.depth<<" road="<<parcel.formation.road_id<<'\n';
                if(++shown>=(seed==200000?4U:2U))break;
            }
        }
        std::cout<<"New200K parking seed="<<seed<<" parking_lots="<<parking_count
            <<" road_accesses="<<landscape.driveway_accesses.size()<<'\n';
    }
    std::cout<<"Parking driveway checks="<<total_checked<<" failures="<<total_failed<<'\n';
    return total_failed?1:0;
}
