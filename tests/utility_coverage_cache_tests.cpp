#include "engine/utilities/coverage_cache.h"
#include "engine/persistence/world_save.h"
#include "engine/app/matsuzaki_region.h"
#include "engine/app/new_world_setup.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <limits>
#include <stdexcept>
namespace {
void require(bool okay,const char* message){if(!okay)throw std::runtime_error(message);}
}
int main() {
    using namespace metroplex;
    try {
        std::vector<building::ParcelRecord> parcels(1000);
        for(std::size_t i=0;i<parcels.size();++i) {
            auto& p=parcels[i];p.id=i+1;p.chunk_index=static_cast<std::uint32_t>(i);
            p.footprint={static_cast<double>(i%40)*80-1600,static_cast<double>(i/40)*80-960,18,28,i%7*.19};
            p.building.id=i+1;p.development_state=building::ParcelDevelopmentState::Developed;
        }
        // This wide parcel crosses many cells although its centre is far away.
        parcels[0].footprint={-400,0,600,18,.24};
        parcels[1].footprint={-16,0,20,20,.7853981633974483};
        utilities::CoverageParcelIndex index;
        require(index.refresh(parcels,1),"initial parcel index missing");
        require(!index.refresh(parcels,1),"unchanged revision rebuilt index");
        require(!index.refresh(parcels,std::nullopt),"exact unchanged fallback rebuilt index");
        for(const auto& line:std::array<std::array<double,5>,5>{{
            {-250,-35,-100,25,24},{-2000,-1100,2000,1100,20},
            {25,-1200,25,1200,24},{-10000,5000,-9900,5010,20},{26,0,26,0,20}}}) {
            const auto candidates=index.segment_candidates(line[0],line[1],line[2],line[3],line[4]);
            require(std::adjacent_find(candidates.begin(),candidates.end())==candidates.end(),"duplicate broad-phase candidates");
            for(std::size_t i=0;i<parcels.size();++i) {
                const bool exact=building::parcel_footprint_intersects_segment(parcels[i].footprint,
                    line[0],line[1],line[2],line[3],line[4]);
                require(!exact || std::binary_search(candidates.begin(),candidates.end(),i),
                    "spatial index omitted an actual corridor contact");
            }
        }
        require(index.candidates(15000,15000,15020,15020).empty(),"distant line scanned unrelated parcels");
        parcels[0].development_state=building::ParcelDevelopmentState::Demolished;
        require(index.refresh(parcels,std::nullopt),"external demolition failed to invalidate conductivity");
        require(!index.entries()[0].conductive,"demolished parcel still conducts");
        parcels[0].footprint.center_x=9000;
        require(index.refresh(parcels,2),"moved parcel failed to invalidate geometry");
        const auto moved=index.candidates(8900,-100,9100,100);
        require(std::find(moved.begin(),moved.end(),0)!=moved.end(),"moved parcel missing");
        index.clear();require(index.entries().empty(),"restore retained old parcel records");
        require(index.refresh(parcels,2),"restored reused revision accepted old index");
        {
            auto extreme=parcels;
            extreme[0].footprint.width=1.e300;
            extreme[1].footprint.center_x=std::numeric_limits<double>::infinity();
            extreme[2].footprint.rotation=std::numeric_limits<double>::quiet_NaN();
            extreme[3].footprint.center_z=1.e300;
            extreme[4].footprint.depth=std::numeric_limits<double>::infinity();
            utilities::CoverageParcelIndex bounded;
            require(bounded.refresh(extreme,1),"extreme geometry index failed");
            const auto local=bounded.candidates(0,0,1,1);
            for(std::size_t i=0;i<5;++i)require(std::binary_search(local.begin(),local.end(),i),
                "overflow geometry was discarded instead of retained for exact testing");
            require(!bounded.entries()[1].conductive&&!bounded.entries()[2].conductive&&!bounded.entries()[4].conductive,
                "nonfinite geometry can conduct through NaN gap comparisons");
            require(bounded.candidates(-1.e300,-1.e300,1.e300,1.e300).size()==extreme.size(),
                "huge query lost conservative candidates");
            require(bounded.segment_candidates(std::numeric_limits<double>::quiet_NaN(),0,0,0,20).size()==extreme.size(),
                "nonfinite segment failed to use conservative fallback");
            bounded.clear();require(bounded.candidates(0,0,1,1).empty(),"overflow candidates survived clear");
        }
        struct Node{std::uint64_t id;double x,z;};
        struct Edge{std::uint64_t id,from,to;double capacity;bool bidirectional,enabled;};
        std::array<Node,2> nodes{{{1,0,0},{2,10,0}}};
        std::array<Edge,1> edges{{{3,1,2,50,true,true}}};
        utilities::CoverageTopologyKey a,b;a.network(nodes,edges);b.network(nodes,edges);
        require(a==b,"identical topology did not reuse");
        edges[0].enabled=false;b.words.clear();b.network(nodes,edges);require(a!=b,"disabled line reused topology");
        edges[0].enabled=true;edges[0].capacity=2;b.words.clear();b.network(nodes,edges);require(a!=b,"capacity edit reused topology");
        edges[0].capacity=50;nodes[1].z=15;b.words.clear();b.network(nodes,edges);require(a!=b,"same-ID restored geometry reused topology");
        auto saved=std::make_unique<persistence::WorldSaveState>();
        saved->power.nodes={{1,0,0},{2,20,0}};
        saved->water.nodes={{1,0,0},{2,20,0}};
        saved->sewage.nodes={{1,0,0},{2,20,0}};
        saved->power.lines={{17,1,2,10,true,true}};
        saved->water.pipes={{18,1,2,10,true,true}};
        saved->sewage.pipes={{19,1,2,10,true,true}};
        saved->road_distribution.generated_edges={std::vector<std::uint64_t>{17},
            std::vector<std::uint64_t>{18},std::vector<std::uint64_t>{19}};
        const auto path=std::filesystem::temp_directory_path()/
            ("metroplex-coverage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
        struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ignored;std::filesystem::remove(path,ignored);}} cleanup{path};
        persistence::SaveError error;
        require(persistence::save_world(path,*saved,nullptr,&error),"ordinary coverage ownership save failed");
        auto loaded=std::make_unique<persistence::WorldSaveState>();
        require(persistence::load_world(path,*loaded,nullptr,&error),"ordinary coverage ownership load failed");
        require(!loaded->road_distribution.enabled && loaded->road_distribution.generated_nodes.empty() &&
            loaded->road_distribution.generated_edges==saved->road_distribution.generated_edges,
            "ordinary coverage lost exact attachment ownership on round trip");
        saved->road_distribution.generated_edges[0].push_back(17);
        require(!persistence::save_world(path,*saved,nullptr,&error),"duplicate owned edge accepted");
        saved->road_distribution.generated_edges[0]={999};
        require(!persistence::save_world(path,*saved,nullptr,&error),"missing owned edge accepted");
        saved->road_distribution.generated_edges[0]={17};saved->power.lines[0].to=999;
        require(!persistence::save_world(path,*saved,nullptr,&error),"owned edge with missing endpoint accepted");
        saved->power.lines[0].to=2;
        for(auto& owned:saved->road_distribution.generated_edges)owned.clear();
        require(persistence::save_world(path,*saved,nullptr,&error),"legacy empty ownership save rejected");
        {
            // The Connections new-world mode creates the real coastal roads
            // before a player builds a single parcel. A save must include the
            // automatic utility ownership for those existing road districts.
            terrain::TerrainConfig config;
            require(app::new_world::select_terrain_preset(config,"JapaneseCoast",1000),"coast preset");
            config.map_content=terrain::TerrainMapContent::Connections;
            const auto region=app::make_matsuzaki_region(config);
            auto coast=std::make_unique<persistence::WorldSaveState>();
            coast->terrain.config=config;
            coast->roads=region.roads.capture_persistent_state();
            coast->rail=region.railway;
            coast->regional_transport.connections=region.connections;
            coast->regional_transport.next_id=7;
            coast->road_distribution.enabled=true;
            coast->road_distribution.import_enabled=true;
            utilities::RoadDistributionLayout districts;
            districts.rebuild(region.roads);
            require(!districts.districts().empty(),"coast road district fixture");
            require(!persistence::save_world(path,*coast,nullptr,&error),
                "a coast with missing generated utility ownership was accepted");
            power::PowerNetwork power_net;
            water::WaterNetwork water_net;
            water::SewageNetwork sewage_net;
            std::uint64_t node=100;
            for (const auto& district:districts.districts()) {
                require(power_net.add_node({node,district.anchor.x,district.anchor.y}) &&
                    water_net.add_node({node,district.anchor.x,district.anchor.y}) &&
                    sewage_net.add_node({node,district.anchor.x,district.anchor.y}),"coast district nodes");
                coast->road_distribution.generated_nodes.push_back(node++);
            }
            const auto import_node=node;
            const auto anchor=districts.districts().front().anchor;
            require(power_net.add_node({node,anchor.x,anchor.y}) && water_net.add_node({node,anchor.x,anchor.y}) &&
                sewage_net.add_node({node,anchor.x,anchor.y}),"coast import node");
            require(power_net.add_generator({1,node,power::PowerGeneratorType::Generic,600,true}) &&
                water_net.add_source({2,node,water::WaterSourceType::Reservoir,600,1,true}) &&
                water_net.add_treatment({3,node,600,true}) && sewage_net.add_treatment({4,node,600,600,600,true}),
                "coast imported utility sources");
            const auto first=coast->road_distribution.generated_nodes.front();
            require(power_net.add_line({11,node,first,600,true,true}) &&
                water_net.add_pipe({12,node,first,600,true,true}) &&
                sewage_net.add_pipe({13,node,first,600,true,true}),"coast utility attachments");
            coast->road_distribution.import_node=import_node;
            coast->road_distribution.import_sources={1,2,3,4};
            coast->road_distribution.generated_edges={std::vector<std::uint64_t>{11},
                std::vector<std::uint64_t>{12},std::vector<std::uint64_t>{13}};
            coast->power=power_net.capture_persistent_state();
            coast->water=water_net.capture_persistent_state();
            coast->sewage=sewage_net.capture_persistent_state();
            require(persistence::save_world(path,*coast,nullptr,&error),"connected coast utility save");
            auto coast_loaded=std::make_unique<persistence::WorldSaveState>();
            require(persistence::load_world(path,*coast_loaded,nullptr,&error),"connected coast utility load");
            require(coast_loaded->roads.segments.size()==region.roads.segments().size() &&
                coast_loaded->road_distribution.generated_nodes==coast->road_distribution.generated_nodes &&
                coast_loaded->road_distribution.generated_edges==coast->road_distribution.generated_edges &&
                coast_loaded->road_distribution.import_node==import_node &&
                coast_loaded->road_distribution.import_sources==coast->road_distribution.import_sources,
                "connected coast lost road utility ownership during real save/load");
        }
        std::cout<<"Utility topology identity and retained parcel broad phase passed\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
