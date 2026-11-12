#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/building/parcel_building.h"
#include "engine/corridor/corridor_save.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/utility_facility_render.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_builder.h"
#include "engine/transport/regional_transport.h"
#include "engine/world/placed_props.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::app::keyart {
inline constexpr double pi = 3.14159265358979323846;
inline constexpr std::uint64_t seed = 0x4b455941525431ULL;
using Point = transport::RoadGeometryPoint;
using Footprint = building::ParcelFootprint;
// All metres. North is +Z. The inhabited square is [0,1000]^2;
// a 1200 m terrain apron carries the northern/western low ridges.
inline constexpr Footprint school{565, 642, 126, 108, 0};
inline constexpr Footprint grove{730, 650, 115, 122, 0};
inline constexpr Footprint park{690, 444, 56, 52, 0};
inline constexpr Footprint parking{626, 373, 56, 34, 0};
inline constexpr Footprint rotary{500, 361, 77, 55, 0};
inline constexpr std::array<Footprint,3> apartments{{
    {590, 476, 18, 17, -.10}, {790, 506, 24, 21, .13}, {380, 529, 18, 18, -.08}}};
inline constexpr std::array reserved{school,grove,park,parking,rotary,
    apartments[0],apartments[1],apartments[2]};

struct Street { std::vector<Point> knots; bool shops = false; };
// Knots are junctions, not a grid. Adjacent spans are cubic Beziers. Side
// streets deliberately stop short, bend and meet the continuous spines at T's.
inline const std::vector<Street>& streets() {
    static const std::vector<Street> data{
        {{{500,388},{476,440},{443,500},{414,557},{391,620},{368,690},{344,767},{326,846}},true},
        {{{90,400},{180,410},{267,422},{369,432},{476,440},{563,458},{640,468},{722,477},{810,488},{920,508}}},
        {{{80,514},{177,512},{263,522},{356,516},{443,500},{535,524},{615,540},{702,550},{803,554},{932,569}}},
        {{{90,603},{172,606},{263,612},{340,596},{414,557}}},
        {{{391,620},{451,712},{544,722},{632,739},{724,754},{810,767},{916,790}}},
        {{{100,730},{181,740},{269,725},{368,690}}},
        {{{344,767},{429,792},{523,803},{619,821},{722,841},{820,850},{940,872}}},
        {{{180,410},{177,512},{172,606},{181,740}}},
        {{{267,422},{263,522},{263,612},{269,725}}},
        {{{640,468},{615,540},{641,584},{650,643},{632,739},{619,821}}},
        {{{810,488},{803,554},{807,630},{810,699},{810,767},{820,850}}},
        // Intermediate narrow lanes fill the deep blocks without long four-way axes.
        {{{177,460},{264,467},{354,476},{456,475}}},
        {{{88,458},{177,460}}}, {{{264,467},{267,422}}},
        {{{177,562},{264,565},{344,560},{429,528}}}, {{{93,559},{177,562}}},
        {{{264,565},{263,522}}}, {{{172,651},{263,658},{356,644},{391,620}}},
        {{{91,651},{172,651}}}, {{{263,658},{263,612}}},
        {{{172,695},{263,696},{378,657}}}, {{{172,695},{172,651}}},
        {{{181,782},{265,777},{344,767}}}, {{{94,776},{181,782}}},
        {{{181,782},{181,740}}}, {{{91,823},{178,826},{261,828},{326,846}}},
        {{{178,826},{181,782}}},
        {{{535,524},{540,487},{570,410},{563,378},{538.5,361}}},
        {{{566,486},{640,504},{722,520},{803,554}}}, {{{722,520},{722,477}}},
        {{{702,550},{691,586}}}, {{{803,554},{878,606},{929,627}}},
        {{{810,699},{891,704},{937,733}}},
        {{{451,712},{453,757},{523,764},{632,782},{724,797},{817,807},{926,831}}},
        {{{523,764},{523,803}}}, {{{724,797},{724,754}}},
        // Near-side neighbourhood, kept south of the rail corridor.
        {{{90,177},{183,185},{276,197},{374,213},{465,231},{564,245},{662,265},{766,281},{919,307}}},
        {{{183,185},{186,134},{276,145},{374,159},{465,174},{562,191},{666,210},{766,226},{923,253}}},
        {{{276,145},{276,197}}}, {{{465,174},{465,231}}}, {{{666,210},{662,265}}},
        {{{564,245},{562,191},{570,124}}}, {{{810,488},{877,455},{939,441}}},
    };
    return data;
}
inline std::uint64_t hash(std::uint64_t n) {
    n += seed; n = (n^(n>>30))*0xbf58476d1ce4e5b9ULL;
    n = (n^(n>>27))*0x94d049bb133111ebULL; return n^(n>>31);
}
inline double random(std::uint64_t n) { return double(hash(n)>>11)*0x1.0p-53; }
inline double rail_z(double x) { return 300 + (x-530)*.18; }
inline Point bezier(const transport::RoadCubicBezier& c, double t) {
    const double u=1-t;
    return {u*u*u*c.p0.x+3*u*u*t*c.p1.x+3*u*t*t*c.p2.x+t*t*t*c.p3.x,
        u*u*u*c.p0.y+3*u*u*t*c.p1.y+3*u*t*t*c.p2.y+t*t*t*c.p3.y};
}
struct Layout { transport::RoadNetworkSource roads; std::vector<bool> shops; };
inline Layout make_layout() {
    Layout result;
    const auto node = [&](Point p) {
        for(const auto& n:result.roads.nodes()) if(std::hypot(n.position.x-p.x,n.position.y-p.y)<.01) return n.id;
        const auto id=result.roads.next_node_id();
        if(!result.roads.add_node({id,{p.x,p.y},{}})) throw std::runtime_error("Keyart road node");
        return id;
    };
    const auto span = [&](Point a,Point b,Point ca,Point cb,bool shops) {
        const auto first=node(a),last=node(b);
        transport::RoadSourceSegment s{result.roads.next_segment_id(),first,last,transport::RoadProfile::Local};
        s.curve=transport::RoadCubicBezier{a,ca,cb,b};
        if(!result.roads.add_segment(std::move(s))) throw std::runtime_error("Keyart road span");
        result.shops.push_back(shops);
    };
    for(const auto& street:streets()) for(std::size_t i=1;i<street.knots.size();++i) {
        const auto a=street.knots[i-1],b=street.knots[i];
        const auto prev=i>1?street.knots[i-2]:a;
        const auto next=i+1<street.knots.size()?street.knots[i+1]:b;
        std::vector<std::pair<double,Point>> cuts{{0,a},{1,b}};
        const double dx=b.x-a.x,dz=b.y-a.y,length2=dx*dx+dz*dz;
        for(const auto& other:streets()) for(const auto p:other.knots) {
            const double t=((p.x-a.x)*dx+(p.y-a.y)*dz)/length2;
            if(t>.03 && t<.97 && std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dz)<5) {
                if(std::none_of(cuts.begin(),cuts.end(),[&](const auto& c){return std::hypot(c.second.x-p.x,c.second.y-p.y)<.01;}))
                    cuts.push_back({t,p});
            }
        }
        std::sort(cuts.begin(),cuts.end(),[](const auto& x,const auto& y){return x.first<y.first;});
        for(std::size_t c=1;c<cuts.size();++c) {
            const auto first=cuts[c-1].second,last=cuts[c].second;
            const auto before=c>1?cuts[c-2].second:prev;
            const auto after=c+1<cuts.size()?cuts[c+1].second:next;
            const double run=std::hypot(last.x-first.x,last.y-first.y);
            const double l1=std::max(run,std::hypot(last.x-before.x,last.y-before.y));
            const double l2=std::max(run,std::hypot(after.x-first.x,after.y-first.y));
            span(first,last,{first.x+(last.x-before.x)*run/(3*l1),first.y+(last.y-before.y)*run/(3*l1)},
                {last.x-(after.x-first.x)*run/(3*l2),last.y-(after.y-first.y)*run/(3*l2)},street.shops);
        }
    }
    // Four exact cubic ellipse quadrants. The northern vertex joins the shops.
    constexpr double k=.5522847498307936,rx=38.5,rz=27;
    const Point c{500,361};
    span({c.x+rx,c.y},{c.x,c.y+rz},{c.x+rx,c.y+k*rz},{c.x+k*rx,c.y+rz},true);
    span({c.x,c.y+rz},{c.x-rx,c.y},{c.x-k*rx,c.y+rz},{c.x-rx,c.y+k*rz},true);
    span({c.x-rx,c.y},{c.x,c.y-rz},{c.x-rx,c.y-k*rz},{c.x-k*rx,c.y-rz},true);
    span({c.x,c.y-rz},{c.x+rx,c.y},{c.x+k*rx,c.y-rz},{c.x+rx,c.y-k*rz},true);
    std::string error;
    if(!result.roads.validate(&error)) throw std::runtime_error("Keyart roads: "+error);
    return result;
}
inline void bind_roads(const Layout& layout,corridor::CorridorRuntimeState& runtime) {
    std::string error;
    using P=corridor::BuiltInCorridorPreset;
    for(std::size_t i=0;i<layout.roads.segments().size();++i) {
        const auto p=layout.shops[i]?P::Japanese2Lane:P::JapaneseOneLane;
        auto definition=corridor::built_in_corridor_definition(p);
        if(layout.shops[i]) {
            // A world-local 7.5 m shopping street, using the existing compiler.
            definition.asset_id={0x4b41535452454554ULL,1};
            definition.name="Keyart shopping street 7.5m";
            for(auto& e:definition.elements) e.width=e.type==corridor::CorridorElementType::Sidewalk?.75:3.;
        } else {
            // Japanese residential lanes are two-way without a centre line.
            definition.asset_id={0x4b414c414e453432ULL,1};
            definition.name="Keyart two-way residential lane 4.2m";
            for(auto& e:definition.elements)
                if(e.type==corridor::CorridorElementType::VehicleLane) e.direction=corridor::CorridorDirection::Bidirectional;
        }
        if(!runtime.bind_segment(layout.roads,layout.roads.segments()[i].id,std::move(definition),&error))
            throw std::runtime_error("Keyart corridor: "+error);
    }
}
inline double height(double x,double z) {
    const double n=std::max(0.,(z-860)/250),w=std::max(0.,(-60-x)/220);
    return 0.22*std::sin(x*.007)*std::sin(z*.006)+
        (65+18*std::sin(x*.011)+12*std::cos(x*.022))*std::min(1.,n*n)+
        (44+15*std::sin(z*.014))*std::min(1.,w*w);
}
inline void prepare_terrain(terrain::TerrainHeightfield& field) {
    // 2 m sampling, 64 m pages: ~0.5M samples, no erosion/global city work.
    const double extent=(field.config().resolution-1)*field.config().sample_spacing;
    for(int z=-2;z<=18;++z) for(int x=-3;x<=18;++x) {
        auto& page=field.ensure_resident({x,z});
        for(std::uint32_t j=0;j<page.resolution;++j) for(std::uint32_t i=0;i<page.resolution;++i)
            page.heights[std::size_t(j)*page.resolution+i]=float(height(x*extent+i*page.sample_spacing,z*extent+j*page.sample_spacing));
        page.edited=true; page.dirty=true; ++page.version; page.invalidate_state_hash();
    }
}
inline bool clear(const Footprint& f,const Layout& layout,std::span<const building::ParcelRecord> lots,
    bool protect_reserved=true) {
    if(f.center_x<60 || f.center_x>970 || f.center_z<90 || f.center_z>875) return false;
    if(protect_reserved) for(const auto& r:reserved) if(building::parcel_footprints_overlap(f,r)) return false;
    if(building::parcel_footprint_intersects_segment(f,0,rail_z(0),1050,rail_z(1050),17)) return false;
    for(const auto& s:layout.roads.segments()) for(unsigned i=1;i<=16;++i) {
        const auto a=bezier(*s.curve,double(i-1)/16),b=bezier(*s.curve,double(i)/16);
        if(building::parcel_footprint_intersects_segment(f,a.x,a.y,b.x,b.y,
            layout.shops[std::size_t(s.id-1)]?3.85:2.2)) return false;
    }
    for(const auto& p:lots) if(building::parcel_footprints_overlap(f,p.footprint)) return false;
    return true;
}
inline std::string spec_id(const assets::AssetDocument& d) {
    constexpr std::string_view prefix="Metroplex procedural building: ";
    return d.provenance.starts_with(prefix)?d.provenance.substr(prefix.size()):d.mesh_path;
}
struct BuildingTraits { bool pitched=false; std::uint16_t floors=0; };
inline BuildingTraits traits(const std::string& id) {
    static const auto table=[] {
        std::unordered_map<std::string,BuildingTraits> result;
        for(const auto& spec:assets::procgen::load_builtin_specs()) {
            BuildingTraits t;
            for(const auto& mass:spec.masses) {
                using R=assets::procgen::RoofKind;
                t.pitched=t.pitched || mass.roof==R::Gable || mass.roof==R::Hip || mass.roof==R::Shed;
                unsigned floors=0;for(const auto& s:mass.storeys)floors+=s.count;
                t.floors=std::max(t.floors,static_cast<std::uint16_t>(floors));
            }
            result.emplace(spec.id,t);
        }
        return result;
    }();
    const auto found=table.find(id);return found==table.end()?BuildingTraits{}:found->second;
}
inline const assets::PublishedBuildingAsset& choose(const assets::GrowableBuildingCatalog& catalog,
    bool shop,bool apartment,double width,double depth,std::uint64_t n) {
    std::vector<const assets::PublishedBuildingAsset*> candidates;
    int best=-1;
    for(const auto& a:catalog.assets()) {
        const auto& g=a.document.growable;
        if(!g.enabled || g.use!=(shop?assets::GrowableBuildingUse::Commercial:assets::GrowableBuildingUse::Residential)) continue;
        if(!apartment && g.density!=assets::GrowableBuildingDensity::Low) continue;
        const double scale=std::min(width/g.footprint_width,depth/g.footprint_depth);
        if(scale<.5 || scale>2.0) continue;
        const auto id=spec_id(a.document);
        const auto t=traits(id);
        if(apartment && (t.floors<3 || t.floors>5))continue;
        if(shop && t.floors && (t.floors<2 || t.floors>4))continue;
        const bool ka=id.starts_with(shop?"com-low-ka-":"res-low-ka-");
        const auto description=id+" "+a.document.name+" "+a.document.mesh_path;
        const bool pitched=t.pitched || description.find("gable")!=std::string::npos || description.find("hip")!=std::string::npos ||
            description.find("shed")!=std::string::npos || description.find("kawara")!=std::string::npos ||
            description.find("瓦")!=std::string::npos || description.find("切妻")!=std::string::npos;
        const bool apartment_spec=id.find("apartment")!=std::string::npos || id.find("mansion")!=std::string::npos ||
            id.find("-apt-")!=std::string::npos;
        const int score=apartment?(apartment_spec?(ka?4:3):1):ka?3:(!shop && pitched)?2:1;
        if(score>best) { best=score; candidates.clear(); }
        if(score==best) candidates.push_back(&a);
    }
    if(candidates.empty()) throw std::runtime_error("Keyart: no fitting building asset");
    return *candidates[hash(n)%candidates.size()];
}
inline void populate(building::ParcelBuildingSystem& system,const assets::GrowableBuildingCatalog& catalog,
    const Layout& layout) {
    auto state=system.capture_persistent_state();
    state.config.minimum_area=25; state.config.minimum_frontage=6;
    state.config.chunk_world_size=512;
    state.config.maximum_parcels_per_chunk=4096;
    state.parcels.clear(); state.buildings.clear(); state.asset_bindings.clear(); state.metrics={};
    state.next_parcel_id=1;state.next_building_id=1;
    std::fill(state.dirty_chunks.begin(),state.dirty_chunks.end(),std::uint8_t{0});
    const auto add=[&](Footprint f,transport::RoadSegmentId road,bool shop,bool apartment,std::uint64_t n,
        const assets::PublishedBuildingAsset* preferred=nullptr) {
        const auto& a=preferred?*preferred:choose(catalog,shop,apartment,f.width,f.depth,n);
        const auto id=state.next_parcel_id++,bid=state.next_building_id++;
        building::ParcelRecord p{}; p.id=id;p.municipality=1;p.footprint=f;p.area=f.width*f.depth;
        p.chunk_index=std::min(static_cast<std::uint32_t>(state.dirty_chunks.size()-1),
            static_cast<std::uint32_t>(f.center_x/512)+2*static_cast<std::uint32_t>(f.center_z/512));
        p.road_id=road;p.road_access=1;p.land_use=shop?building::BuildingUse::Commercial:building::BuildingUse::Residential;
        p.development_state=building::ParcelDevelopmentState::Developed;p.building={bid,1};
        state.parcels.push_back(p);
        building::BuildingEntity b{};b.id=bid;b.parcel={id,1};b.municipality=1;b.asset_id=bid;
        b.land_use=p.land_use;b.floor_count=apartment?4:shop?std::uint16_t(2+hash(n+3)%3):2;
        if(const auto t=traits(spec_id(a.document));t.floors)b.floor_count=t.floors;
        b.development_level=apartment?building::DevelopmentDensity::Medium:building::DevelopmentDensity::Low;
        b.floor_area=p.area*.72*b.floor_count;b.use_shares={};b.use_shares[shop?1:0]=1;
        b.residential_capacity=b.residential_occupancy=shop?0:apartment?12:1;
        b.commercial_capacity=b.commercial_occupancy=b.employment_capacity=b.employment_occupancy=shop?8:0;
        b.lifecycle=building::BuildingLifecycleState::Active;b.variation_seed=hash(n);b.age_ticks=300;
        state.buildings.push_back(b);
        const auto& g=a.document.growable;
        const float scale=float(std::clamp(std::min(f.width/g.footprint_width,f.depth/g.footprint_depth)*.96,.5,2.));
        building::BuildingAssetBinding binding{bid,a.revision,scale};binding.player_placed=true;
        state.asset_bindings.push_back(binding);
    };
    for(std::size_t si=0;si<layout.roads.segments().size();++si) {
        const auto& s=layout.roads.segments()[si];
        // Do not line the four rotary quadrants with houses.
        if(si+4>=layout.roads.segments().size()) continue;
        for(int side:{-1,1}) {
            double cursor=5;
            const double length=std::hypot(s.curve->p3.x-s.curve->p0.x,s.curve->p3.y-s.curve->p0.y);
            unsigned ordinal=0;
            while(cursor<length-5) {
                const std::uint64_t n=si*4096+(side+1)*1024+ordinal++;
                const double width=6+3*random(n),depth=10+5*random(n+71);
                const double t=std::min(.98,(cursor+width*.5)/length);
                const auto p=bezier(*s.curve,t),a=bezier(*s.curve,std::max(0.,t-.005)),b=bezier(*s.curve,std::min(1.,t+.005));
                const double heading=std::atan2(b.y-a.y,b.x-a.x),offset=(layout.shops[si]?3.75:2.1)+depth*.5+1.1;
                Footprint f{p.x-side*std::sin(heading)*offset,p.y+side*std::cos(heading)*offset,width,depth,
                    heading+(side==1?pi:0)+(random(n+97)-.5)*pi/15};
                if(clear(f,layout,state.parcels)) {
                    add(f,s.id,layout.shops[si],false,n);
                    cursor+=width+.3;
                } else cursor+=1.5;
            }
        }
    }
    for(std::size_t i=0;i<apartments.size();++i) {
        if(!clear(apartments[i],layout,state.parcels,false))throw std::runtime_error("Keyart apartment clearance: "+std::to_string(i));
        add(apartments[i],1,false,true,900000+i);
    }
    for(const auto& a:catalog.assets()) if(spec_id(a.document)=="arch-ka-shrine") {
        add({730,655,18,20,0},1,true,false,900100,&a);break;
    }
    std::stable_sort(state.parcels.begin(),state.parcels.end(),[](const auto& a,const auto& b){
        return a.chunk_index<b.chunk_index || (a.chunk_index==b.chunk_index && a.id<b.id);});
    std::string error;
    if(!system.restore_persistent_state(state,&error)) throw std::runtime_error("Keyart buildings: "+error);
    system.set_growable_asset_catalog(&catalog);
    // An empty bulk-create refreshes the ordinary aggregate/cache authority
    // once after import, without a simulation tick or an economic growth pass.
    (void)system.create_buildings({});
}
inline void railway(rail::RailNetwork& network,const terrain::TerrainHeightfield& terrain) {
    const double heading=std::atan(.18);
    rail::StationDocumentRevision recipe{};recipe.kind=rail::StationDocumentKind::SurfaceSidePlatform;
    recipe.recipe_revision=rail::rail_surface_side_platform_recipe_revision;
    recipe.source_asset={assets::make_test_asset_uuid(seed),1};
    const auto document=rail::make_surface_side_platform_station_preset(recipe.source_asset,recipe.source_asset,recipe.source_asset);
    rail::StationRuntimeDescriptor descriptor;
    if(!rail::compile_station(document,descriptor))throw std::runtime_error("Keyart station recipe");
    recipe.layout_hash=descriptor.layout_hash;
    std::array<rail::RailStationId,3> stations{};
    constexpr std::array xs{55.,530.,1030.};
    constexpr std::array names{"Kasumino West","Kasumino","Kasumino Hills"};
    for(std::size_t i=0;i<xs.size();++i) {
        stations[i]=network.add_station(xs[i],rail_z(xs[i]),names[i],terrain,2,
            rail::RailElevationMode::Surface,recipe,rail::RailStationLayout::LocalThreeCar,heading);
        if(!stations[i]) throw std::runtime_error("Keyart station");
    }
    for(std::size_t i=1;i<stations.size();++i) {
        const auto a=network.station_ports(stations[i-1]),b=network.station_ports(stations[i]);
        std::array<rail::RailTrackPlacementRequest,2> requests{{
            {a[1].x,a[1].z,b[0].x,b[0].z},{a[3].x,a[3].z,b[2].x,b[2].z}}};
        if(!network.build_tracks_atomic(requests,terrain).success()) throw std::runtime_error("Keyart double track");
    }
    const auto throat=network.station_ports(stations.front())[0];
    const double depot_x=throat.x-75*std::cos(heading),depot_z=throat.z-75*std::sin(heading);
    const auto depot=network.add_depot(depot_x,depot_z,terrain,2,heading);
    const rail::RailTrackPlacementRequest spur{depot_x,depot_z,throat.x,throat.z};
    if(!network.build_tracks_atomic(std::span{&spur,1},terrain).success())throw std::runtime_error("Keyart depot spur");
    std::array<rail::RailServiceStop,3> stops{};
    for(std::size_t i=0;i<stops.size();++i) {
        const auto stop=network.station_stops(stations[i]).front();
        stops[i]={stations[i],stop.node_id,0,stop.track_index};
    }
    const auto route=network.route_for_stop_points(stops,false);
    const auto service=network.create_service("Kasumino local",rail::RailServiceType::Local,stops,route);
    if(!depot)throw std::runtime_error("Keyart depot");
    if(!service)throw std::runtime_error("Keyart service route");
    if(network.set_service_vehicle(service,rail::mtpx_1326_vehicle_type_id,3)!=rail::RailServiceVehicleStatus::Applied)
        throw std::runtime_error("Keyart commuter formation");
    if(!network.assign_depot(service,depot))throw std::runtime_error("Keyart depot assignment");
    if(!network.assign_trainsets(service,1))throw std::runtime_error("Keyart train assignment");
    if(!network.set_service_state(service,rail::RailOperatingState::Active))
        throw std::runtime_error("Keyart opening: "+std::string(rail::rail_service_opening_status_message(network.service_opening_status(service).status)));
    (void)network.set_service_color(service,.66,.38,.12);
    network.tick(0);
}
inline void prime_train(rail::RailVehicleRuntime& trains,const rail::RailNetwork& network) {
    if(trains.synchronize_services(network,rail::default_rail_service_motion_spec,0))
        throw std::runtime_error("Keyart train binding failed");
    for(unsigned step=0;step<2400;++step) {
        (void)trains.tick(network);
        const auto poses=trains.poses();
        if(!poses.empty() && poses.front().valid && poses.front().x>575 && poses.front().x<680 &&
            poses.front().speed_metres_per_second>1)return;
    }
    throw std::runtime_error("Keyart train did not reach the composition");
}
inline void bus(transport::RegionalTransport& transit,const transport::RoadNetworkSource& roads,
    std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    transport::RegionalTransportFacility stop{};
    stop.kind=transport::RegionalTransportKind::BusStop;
    stop.position={473,0,380};stop.name="Kasumino station";
    if(!transport::RegionalTransport::snap_bus_stop(roads,stop,18,bindings))throw std::runtime_error("Keyart rotary bus stop");
    const auto a=transit.add_facility(stop);
    stop.id=0;stop.position={401,0,590};stop.name="Kasumino school street";
    if(!transport::RegionalTransport::snap_bus_stop(roads,stop,18,bindings))throw std::runtime_error("Keyart school bus stop");
    const auto b=transit.add_facility(stop);
    std::string error;
    if(!transit.add_line("Kasumino neighbourhood bus",{a,b},roads,&error))throw std::runtime_error("Keyart bus route: "+error);
}

// Small static scenery shares the ordinary authored-building mesh and props.
// It never adds a new render pass or a city-wide growth/landscape operation.
inline void box(graphics::RoadRenderMesh& mesh,double x,double y,double z,double w,double h,double d,
    std::array<float,3> color) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for(double yy:{y,y+h}) for(const auto& p:std::array<Point,4>{{{-w*.5,-d*.5},{w*.5,-d*.5},{w*.5,d*.5},{-w*.5,d*.5}}}) {
        graphics::RoadRenderVertex v{};v.position[0]=float(x+p.x);v.position[1]=float(yy);v.position[2]=float(z+p.y);
        std::copy(color.begin(),color.end(),v.color);v.color[3]=1;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    constexpr std::array<unsigned,36> indices{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for(auto i:indices)mesh.indices.push_back(base+i);
}
inline void cable(graphics::RoadRenderMesh& mesh,Point a,Point b,double y) {
    for(int i=0;i<12;++i) {
        const double t=double(i)/12,u=double(i+1)/12;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(double q:{t,u}) for(double edge:{-.025,.025}) {
            graphics::RoadRenderVertex v{};v.position[0]=float(a.x+(b.x-a.x)*q+edge);
            v.position[1]=float(y-.45*4*q*(1-q));v.position[2]=float(a.y+(b.y-a.y)*q);
            v.color[0]=v.color[1]=v.color[2]=.12F;v.color[3]=1;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
        }
        for(auto k:{0U,1U,2U,2U,1U,3U,0U,2U,1U,2U,3U,1U}) mesh.indices.push_back(base+k);
    }
}
inline void append(graphics::RoadRenderMesh& target,const graphics::RoadRenderMesh& source) {
    const auto base=static_cast<std::uint32_t>(target.vertices.size());
    target.vertices.insert(target.vertices.end(),source.vertices.begin(),source.vertices.end());
    target.structural_values.insert(target.structural_values.end(),source.structural_values.begin(),source.structural_values.end());
    for(auto i:source.indices)target.indices.push_back(base+i);
}
inline graphics::RoadRenderMesh landscape(const transport::RoadNetworkSource& roads) {
    graphics::RoadRenderMesh mesh;
    const auto center=static_cast<std::uint32_t>(mesh.vertices.size());
    for(unsigned i=0;i<=64;++i) {
        const double a=(i?i-1:0)*2*pi/64;
        const double x=500+(i?34.75*std::cos(a):0),z=361+(i?23.25*std::sin(a):0);
        graphics::RoadRenderVertex v{};v.position[0]=float(x);v.position[1]=float(height(x,z)+.12);v.position[2]=float(z);
        v.color[0]=.24F;v.color[1]=.25F;v.color[2]=.25F;v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(unsigned i=0;i<64;++i)mesh.indices.insert(mesh.indices.end(),{center,center+1+(i+1)%64,center+1+i});
    box(mesh,school.center_x,.25,school.center_z,school.width,.08,school.depth,{.56F,.46F,.32F});
    // Court markings, football goals and the two basketball hoops.
    for(double x:{525.,605.})box(mesh,x,.35,631, .12,.02,62,{.82F,.79F,.66F});
    for(double z:{600.,662.})box(mesh,565,.35,z,80,.02,.12,{.82F,.79F,.66F});
    for(double x:{520.,610.}) {box(mesh,x,.3,630,.12,2.4,7,{.8F,.8F,.75F});box(mesh,x,2.7,630,1,.12,7,{.8F,.8F,.75F});}
    box(mesh,park.center_x,.03,park.center_z,park.width,.02,park.depth,{.36F,.43F,.26F});
    append(mesh,graphics::build_utility_facility_mesh(ui::UtilityFacilityKind::PocketPark,690,444,0));
    box(mesh,parking.center_x,.28,parking.center_z,parking.width,.08,parking.depth,{.24F,.25F,.25F});
    for(int i=0;i<14;++i)box(mesh,601+i*3.6,.38,374,.10,.02,26,{.75F,.75F,.69F});
    for(int i=0;i<9;++i) {
        const double x=604+i*5.2;
        append(mesh,graphics::build_parked_road_vehicle_visual(std::uint8_t(i%2),x,383,.4,pi*.5,
            {.38F+float(i%3)*.12F,.40F+float(i%2)*.13F,.43F,1}));
    }
    // Low planted island, shrine approach and a plain, unbranded torii fallback.
    box(mesh,500,.28,361,20,.30,13,{.37F,.43F,.28F});
    box(mesh,730,.28,604,5,.12,24,{.56F,.53F,.46F});
    for(double x:{727.,733.})box(mesh,x,.4,596,.4,4,.4,{.39F,.22F,.15F});
    box(mesh,730,4.4,596,8,.4,.6,{.28F,.20F,.15F});
    box(mesh,730,3.6,596,6.6,.28,.4,{.39F,.22F,.15F});
    // Ordinary pedestrian geometry, deliberately located on the public band.
    for(unsigned i=0;i<28;++i) {
        const double z=397+random(i+18000)*193;
        const double x=500-(z-388)*.48+(i%2?4.0:-4.0);
        graphics::product::Builder builder{mesh,x,height(x,z)+.2,z,random(i+19000)*2*pi,0};
        graphics::product::append_pedestrian(builder,random(i+20000)*5,i,
            {.22F+float(i%3)*.1F,.24F,.28F,1},false);
    }
    // Guarantee utility poles/wires even when optional road detail is streamed.
    for(const auto& s:roads.segments()) {
        if(!s.curve)continue;
        const double length=std::hypot(s.curve->p3.x-s.curve->p0.x,s.curve->p3.y-s.curve->p0.y);
        const int count=std::max(1,int(std::ceil(length/28)));
        Point previous{};double previous_y=0;
        for(int i=0;i<=count;++i) {
            const double t=double(i)/count;auto p=bezier(*s.curve,t);
            const auto a=bezier(*s.curve,std::max(0.,t-.01)),b=bezier(*s.curve,std::min(1.,t+.01));
            const double angle=std::atan2(b.y-a.y,b.x-a.x);
            p.x-=std::sin(angle)*4.3;p.y+=std::cos(angle)*4.3;
            const double y=height(p.x,p.y);
            box(mesh,p.x,y,p.y,.18,8.0,.18,{.40F,.41F,.39F});
            box(mesh,p.x,y+7.5,p.y,1.8,.12,.12,{.25F,.27F,.27F});
            if(i)for(double shift:{-.6,0.,.6})cable(mesh,{previous.x+shift,previous.y},{p.x+shift,p.y},std::min(previous_y,y)+7.6);
            previous=p;previous_y=y;
        }
    }
    return mesh;
}
inline void trees(std::vector<world::PlacedProp>& props,const building::ParcelBuildingSystem& buildings) {
    const auto plant=[&](double x,double z) {(void)world::place_prop(props,world::PropKind::Tree,x,z,random(props.size())*2*pi);};
    for(unsigned i=0;i<170;++i) {
        const double a=random(i+100)*2*pi,r=std::sqrt(random(i+200));
        const double x=grove.center_x+std::cos(a)*r*50,z=grove.center_z+std::sin(a)*r*55;
        if(std::hypot(x-730,z-652)>11)plant(x,z);
    }
    for(unsigned i=0;i<680;++i) {
        const double x=-110+random(i+3000)*1220,z=900+random(i+4000)*250;
        plant(x,z);
        if(i%3==0)plant(-80+random(i+5000)*115,200+random(i+6000)*690);
    }
    for(const auto& p:buildings.parcels()) if(hash(p.id)%3==0) {
        const auto& f=p.footprint;
        const double x=f.center_x-std::sin(f.rotation)*f.depth*.38,z=f.center_z+std::cos(f.rotation)*f.depth*.38;
        plant(x,z);
    }
    for(int i=0;i<10;++i)plant(665+i*5.5,461);
    for(int i=0;i<14;++i)plant(505+i*9,699);
    for(auto p:std::array<Point,3>{{{496,360},{504,363},{500,356}}})plant(p.x,p.y);
}
} // namespace metroplex::app::keyart
