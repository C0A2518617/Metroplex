#include "engine/graphics/near_grass.h"
#include "engine/transport/road_corridor.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    using namespace metroplex;
    using namespace graphics;
    try {
        terrain::TerrainConfig config{};
        config.fixture = terrain::TerrainFixture::Flat;
        config.amplitude = 0.0;
        config.resolution = 129U;
        terrain::TerrainHeightfield flat(config);
        transport::RoadNetworkSource empty_roads;
        NearGrassRequest request;
        request.radius = 25.0;
        request.full_density_radius = 15.0;
        NearGrassMetrics metrics;
        const auto terrain_hash = flat.state_hash();
        const auto start = std::chrono::steady_clock::now();
        const auto grass = build_near_grass(flat,empty_roads,{},91U,request,&metrics);
        const auto repeat = build_near_grass(flat,empty_roads,{},91U,request);
        require(grass.tufts.size()>1800U && grass.tufts.size()<2700U,
            "short grass must densely fill valid local ground");
        require(metrics.tufts == grass.tufts.size() &&
                grass.mesh.vertices.size() == grass.tufts.size()*near_grass_vertices_per_tuft &&
                grass.mesh.indices.size() == grass.tufts.size()*24U &&
                grass.mesh.structural_values.size() == grass.mesh.vertices.size(),
            "tuft geometry must retain complete bounded material/index streams");
        require(flat.state_hash()==terrain_hash && flat.resident_pages().empty(),
            "grass generation must not mutate terrain or page residency");
        require(grass.tufts.size()==repeat.tufts.size() &&
                grass.mesh.vertices.size()==repeat.mesh.vertices.size(),
            "same request must produce the same population");
        bool faded=false, full=false, varied_height=false;
        for (std::size_t i=0U;i<grass.tufts.size();++i) {
            const auto& t=grass.tufts[i];
            require(std::hypot(t.x,t.z)<request.radius && t.y==0.0 && t.height>=.16 &&
                    t.height<=.34 && t.fade>0.0 && t.fade<=1.0,
                "tuft must remain in the local disk with short physical dimensions");
            require(t.stable_id==repeat.tufts[i].stable_id &&
                    t.x==repeat.tufts[i].x && t.z==repeat.tufts[i].z &&
                    t.height==repeat.tufts[i].height && t.yaw==repeat.tufts[i].yaw,
                "world-cell placements must be deterministic");
            faded |= t.fade<.5; full |= t.fade==1.0;
            varied_height |= std::abs(t.height-grass.tufts.front().height)>.06;
        }
        require(faded && full && varied_height,
            "grass needs a smooth outer fade and varied short silhouettes");
        for (std::size_t i=0U;i<grass.mesh.vertices.size();++i) {
            const auto& v=grass.mesh.vertices[i];
            require((v.asset_material&near_grass_material_mask)==near_grass_material_marker &&
                    v.road_profile==0U && grass.mesh.structural_values[i]==254U &&
                    std::isfinite(std::bit_cast<float>(v.road_flags)),
                "grass must use identifiable opaque foliage and local-root metadata");
            for (unsigned axis=0U;axis<3U;++axis)
                require(std::isfinite(v.position[axis]) &&
                        v.position[axis]==repeat.mesh.vertices[i].position[axis],
                    "generated mesh must remain finite and exactly repeatable");
        }
        for (std::size_t i=0U;i<grass.mesh.indices.size();i+=6U) {
            const auto a=grass.mesh.indices[i],b=grass.mesh.indices[i+1U],c=grass.mesh.indices[i+2U];
            require(a<grass.mesh.vertices.size() && b<grass.mesh.vertices.size() &&
                    c<grass.mesh.vertices.size() && grass.mesh.indices[i+3U]==c &&
                    grass.mesh.indices[i+4U]==b && grass.mesh.indices[i+5U]==a,
                "each tapered blade must be visible from either side");
            require(grass.mesh.vertices[c].position[1]>grass.mesh.vertices[a].position[1],
                "grass blades must stand above their buried root edge");
        }

        std::unordered_map<std::uint64_t,NearGrassTuft> previous;
        for (const auto& t:grass.tufts) previous.emplace(t.stable_id,t);
        auto moved_request=request;
        moved_request.focus={3.7,-2.1};
        const auto moved=build_near_grass(flat,empty_roads,{},91U,moved_request);
        std::size_t common=0U;
        for (const auto& t:moved.tufts) if (const auto old=previous.find(t.stable_id);old!=previous.end()) {
            ++common;
            require(t.x==old->second.x && t.z==old->second.z &&
                    t.height==old->second.height && t.width==old->second.width &&
                    t.yaw==old->second.yaw,
                "camera motion must select the same world grass without redistributing it");
        }
        require(common>1700U,"moving a few metres must retain most grass records");

        transport::RoadNetworkSource roads;
        require(roads.add_node({1U,{-40.0,0.0},{}}) && roads.add_node({2U,{40.0,0.0},{}}),
            "road fixture nodes failed");
        transport::RoadSourceSegment road{};
        road.id=1U;road.from_node=1U;road.to_node=2U;
        require(roads.add_segment(road),"road fixture segment failed");
        const std::array<building::ParcelFootprint,1U> buildings{{{8.0,12.0,16.0,9.0,.61}}};
        auto exclusion_request=request;
        exclusion_request.edge_weeds=false;
        exclusion_request.road_half_width=[](auto) { return 4.0; };
        exclusion_request.additional_exclusion=[](double x,double z) { return x< -12.0 && z>10.0; };
        NearGrassMetrics exclusions;
        const auto filtered=build_near_grass(flat,roads,buildings,91U,exclusion_request,&exclusions);
        require(exclusions.road_rejected>0U && exclusions.parcel_rejected>0U &&
                exclusions.additional_rejected>0U,"all occupied-ground exclusions must be exercised");
        for (const auto& t:filtered.tufts) {
            require(std::abs(t.z)>4.0+exclusion_request.road_clearance+.19,
                "grass must clear the complete authored road width");
            const double dx=t.x-8.0,dz=t.z-12.0;
            require(std::abs(dx*std::cos(.61)+dz*std::sin(.61))>8.0+request.parcel_clearance+.19 ||
                    std::abs(-dx*std::sin(.61)+dz*std::cos(.61))>4.5+request.parcel_clearance+.19,
                "rotated occupied building footprint must exclude grass");
            require(!(t.x< -12.0 && t.z>10.0),"additional paving callback must exclude grass");
        }

        auto seam_request=exclusion_request;
        seam_request.edge_weeds=true;
        NearGrassMetrics seam_metrics;
        const auto seam=build_near_grass(flat,roads,buildings,91U,seam_request,&seam_metrics);
        require(seam_metrics.edge_tufts>0U,"roadside seam must support sparse weeds");
        for(const auto& t:seam.tufts) {
            require(std::abs(t.z)>4.20,"seam weeds must keep every root outside the corridor");
            if(std::abs(t.z)<4.48) require(t.height<.20 && t.y==0.0,
                "seam weeds must remain short and grounded");
        }

        transport::RoadNetworkSource highway;
        require(highway.add_node({1U,{-80.0,0.0},{}}) && highway.add_node({2U,{80.0,0.0},{}}),
            "highway fixture nodes failed");
        auto expressway=road;
        expressway.profile=transport::RoadProfile::HighCapacity;
        require(highway.add_segment(expressway),"highway fixture segment failed");
        const auto& corridor=transport::road_corridor_type(expressway.profile);
        const double half_width=corridor.total_width*.5;
        auto guardrail_request=request;
        guardrail_request.radius=50.0;
        guardrail_request.edge_weeds=false;
        guardrail_request.crevice_weeds=true;
        guardrail_request.additional_exclusion=[](double,double z) { return z<0.0; };
        const auto highway_mesh=build_road_segment_mesh(highway,expressway,nullptr,&flat);
        append_near_grass_roadside_roots(guardrail_request,highway_mesh);
        bool left_posts=false,right_posts=false;
        for (const auto& root:guardrail_request.guardrail_roots) {
            require(std::abs(std::abs(root.z)-(half_width-.11))<.002 &&
                    std::abs(root.outward_x)<.001 && std::abs(root.outward_z-std::copysign(1.0,root.z))<.001,
                "only actual outer posts may export outward guardrail roots");
            left_posts |= root.z<0.0;
            right_posts |= root.z>0.0;
        }
        require(left_posts && right_posts,"at-grade highway must publish roots on both outer shoulders");
        const auto shoulder_grass=build_near_grass(flat,highway,{},91U,guardrail_request);
        bool guardrail_weeds=false;
        for (const auto& tuft:shoulder_grass.tufts) {
            if (!tuft.crevice) continue;
            guardrail_weeds=true;
            require(tuft.z>half_width+.20 && tuft.z<half_width+.35 && tuft.y==0.0 && tuft.height<=.25,
                "guardrail weeds must sit outside the full corridor on allowed ground");
        }
        require(guardrail_weeds,"outer posts must produce short guardrail weeds");
        NearGrassRequest no_posts;
        append_near_grass_roadside_roots(no_posts,build_road_segment_mesh(highway,expressway,nullptr,&flat,
            nullptr,CorridorRenderLod::Medium));
        require(no_posts.guardrail_roots.empty(),"medium LOD has no physical guardrail posts");
        expressway.grade=transport::RoadGrade::GradeSeparated;
        expressway.elevation_mode=transport::RoadElevationMode::Fixed;
        expressway.fixed_elevation=10.0;
        const auto bridge=build_road_segment_mesh(highway,expressway,nullptr,&flat);
        require(bridge.guardrail_sections>0U,"bridge fixture must contain a guardrail or parapet");
        append_near_grass_roadside_roots(no_posts,bridge);
        require(no_posts.guardrail_roots.empty(),"an elevated bridge must never seed terrain weeds");

        auto wet_config=config;
        wet_config.fixture=terrain::TerrainFixture::Coastal;
        wet_config.water_level=1000.0;
        terrain::TerrainHeightfield submerged(wet_config);
        NearGrassMetrics water_metrics;
        const auto wet_grass=build_near_grass(submerged,empty_roads,{},91U,request,&water_metrics);
        require(wet_grass.tufts.empty() && water_metrics.water_rejected>0U,
            "submerged and shoreline ground must not grow terrestrial grass");

        terrain::TerrainHeightfield slope(config);
        auto& page=slope.ensure_resident({0,0});
        for (std::uint32_t z=0U;z<page.resolution;++z)
            for (std::uint32_t x=0U;x<page.resolution;++x)
                page.heights[static_cast<std::size_t>(z)*page.resolution+x]=static_cast<float>(x)*.8F;
        page.edited=true;
        auto slope_request=request;
        slope_request.focus={50.0,50.0};
        slope_request.radius=18.0;
        slope_request.full_density_radius=10.0;
        NearGrassMetrics slope_metrics;
        const auto steep=build_near_grass(slope,empty_roads,{},91U,slope_request,&slope_metrics);
        require(steep.tufts.empty() && slope_metrics.slope_rejected>0U,
            "steep edited terrain must reject upright grass");
        slope_request.maximum_slope=.9;
        const auto gentle=build_near_grass(slope,empty_roads,{},91U,slope_request);
        require(!gentle.tufts.empty(),"caller slope policy should allow a valid dry incline");
        for (std::size_t i=0U;i<gentle.mesh.vertices.size();i+=3U) {
            for (unsigned p=0U;p<2U;++p) {
                const auto& v=gentle.mesh.vertices[i+p];
                require(std::abs(v.position[1]-(v.position[0]*.8F-.012F))<.0001F,
                    "each blade root must sit on actual sloping terrain");
            }
        }

        auto limited=request;
        limited.maximum_vertices=120U;
        limited.maximum_tufts=std::numeric_limits<std::size_t>::max();
        NearGrassMetrics budget_metrics;
        const auto budget=build_near_grass(flat,empty_roads,{},91U,limited,&budget_metrics);
        require(budget.tufts.size()==10U && budget.mesh.vertices.size()==120U && budget_metrics.budget_limited,
            "vertex budget must stop complete tufts without overflow");
        limited.radius=256.0;limited.full_density_radius=240.0;limited.cell_size=.25;
        limited.maximum_candidates=43U;limited.maximum_vertices=near_grass_hard_vertex_budget;
        NearGrassMetrics work_metrics;
        const auto bounded=build_near_grass(flat,empty_roads,{},91U,limited,&work_metrics);
        require(work_metrics.candidates<=43U && bounded.tufts.size()<=43U && work_metrics.budget_limited,
            "an excessive spatial request must retain a strict candidate workload limit");
        request.focus.x=std::numeric_limits<double>::infinity();
        require(build_near_grass(flat,empty_roads,{},91U,request).tufts.empty(),
            "invalid focus must fail before grid coordinate conversion");

        NearGrassRequest production;
        production.radius=75.0;production.full_density_radius=55.0;production.cell_size=.95;
        const auto production_start=std::chrono::steady_clock::now();
        const auto production_grass=build_near_grass(flat,empty_roads,{},91U,production);
        const double generation_ms=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-production_start).count();
        require(production_grass.tufts.size()>14000U &&
                production_grass.tufts.size()<=near_grass_hard_tuft_budget &&
                production_grass.mesh.vertices.size()<=near_grass_hard_vertex_budget,
            "production camera disk must remain dense inside its fixed memory budget");
        std::cout<<"near grass placement, exclusions, stable records, rooted mesh and budget contracts passed; "
            <<production_grass.tufts.size()<<" tufts / "<<production_grass.mesh.vertices.size()
            <<" vertices generated in "<<generation_ms<<" ms; total "
            <<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" ms\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
