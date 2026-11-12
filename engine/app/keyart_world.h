#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/building/parcel_building.h"
#include "engine/corridor/corridor_save.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_material.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/regional_transport_render.h"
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
// All metres. North is +Z. The town extends into the side/near frame margins;
// the northern/western apron carries the wooded ridges behind it.
inline constexpr Footprint school{565, 642, 126, 108, 0};
inline constexpr Footprint grove{730, 650, 128, 140, 0};
inline constexpr Footprint park{690, 444, 56, 52, 0};
inline constexpr Footprint parking{619, 432, 48, 30, 0};
// 24.5 m road centreline + two 3.75 m half widths = 32 m outside diameter.
inline constexpr Footprint rotary{500, 361, 32, 32, 0};
inline constexpr double station_x=503, station_z=334;
inline constexpr Footprint station_site{station_x,station_z,36,25,.178092938};
inline constexpr Footprint bus_bay{483,361,8,17,0};
inline constexpr std::array<Footprint,3> apartments{{
    {593, 477, 18, 16, -.10}, {790, 506, 24, 21, .13}, {380, 529, 18, 18, -.08}}};
inline constexpr std::array reserved{school,grove,park,parking,rotary,station_site,bus_bay,
    apartments[0],apartments[1],apartments[2]};

struct Street { std::vector<Point> knots; bool shops = false; };
// Knots are junctions, not a grid. Adjacent spans are cubic Beziers. Side
// streets deliberately stop short, bend and meet the continuous spines at T's.
inline const std::vector<Street>& streets() {
    static const std::vector<Street> data{
        {{{500,373.25},{476,440},{443,500},{414,557},{391,620},{368,690},{344,767},{326,846}},true},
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
        {{{535,524},{540,487},{570,410},{552,378},{512.25,361}}},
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
        // The former station/rotary void is an inhabited street, not a lawn.
        {{{90,343},{180,350},{277,363},{378,379},{450,390},{476,440}}},
        {{{180,350},{180,410}}}, {{{277,363},{267,422}}},
        {{{378,379},{369,432}}},
        {{{552,378},{630,391},{721,407},{811,423},{939,441}}},
        {{{721,407},{722,477}}},
        // Short lanes supply back lots and frame the school and shrine.
        {{{615,540},{563,563},{489,561},{443,500}}},
        {{{641,584},{683,580},{748,578},{807,630}}},
        {{{650,643},{650,699},{724,717},{810,699}}},
        {{{90,891},{178,887},{260,885},{326,846},{429,884},{523,899},{619,915},{722,932},{940,957}}},
        {{{178,887},{178,826}}}, {{{523,899},{523,803}}},
        {{{92,126},{186,134}}},
        {{{90,235},{183,247},{276,259},{374,276},{465,290},{564,306},{662,324},{766,341},{923,369}}},
        {{{183,247},{183,185}}}, {{{374,276},{374,213}}},
        {{{766,341},{766,281}}},
        // Continue the town through both side margins of the shallow camera.
        // Split at the railway so no decorative road crosses a running track.
        {{{-90,286},{0,304},{90,343}}},
        {{{-90,286},{-84,458},{-97,603},{-83,730},{-90,891},{-76,952}}},
        {{{0,304},{4,458},{-7,603},{6,730},{0,891},{12,949}}},
        {{{-84,458},{4,458},{88,458}}}, {{{-97,603},{-7,603},{90,603}}},
        {{{-83,730},{6,730},{100,730}}}, {{{-90,891},{0,891},{90,891}}},
        {{{939,441},{1032,477},{1110,493}}},
        {{{1032,477},{1020,600},{1034,730},{1023,850},{1040,954}}},
        {{{1110,493},{1101,627},{1118,790},{1100,955}}},
        {{{932,569},{1020,600},{1101,627}}},
        {{{916,790},{1025,790},{1118,790}}},
        {{{940,957},{1040,954},{1100,955}}},
        {{{-90,130},{0,149},{90,177}}},
        {{{923,253},{1030,277},{1110,298}}},
    };
    return data;
}
inline std::uint64_t hash(std::uint64_t n) {
    n += seed; n = (n^(n>>30))*0xbf58476d1ce4e5b9ULL;
    n = (n^(n>>27))*0x94d049bb133111ebULL; return n^(n>>31);
}
inline double random(std::uint64_t n) { return double(hash(n)>>11)*0x1.0p-53; }
inline double rail_z(double x) { return station_z + (x-station_x)*.18; }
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
    // Four exact circular quadrants. The northern vertex joins the shops.
    constexpr double k=.5522847498307936,rx=12.25,rz=12.25;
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
            definition.asset_id={0x4b414c414e453530ULL,1};
            definition.name="Keyart two-way residential lane 5m";
            for(auto& e:definition.elements) {
                if(e.type==corridor::CorridorElementType::VehicleLane) {
                    e.width=3.8; e.direction=corridor::CorridorDirection::Bidirectional;
                }
            }
            definition.visual_style.lane_visual_width=3.8;
        }
        if(!runtime.bind_segment(layout.roads,layout.roads.segments()[i].id,std::move(definition),&error))
            throw std::runtime_error("Keyart corridor: "+error);
    }
}
inline double height(double x,double z) {
    // Low forested hills behind the town (target: rolling 30-60 m satoyama),
    // not the former 175 m grey wall. Gentle smoothstep ramps, long wavelengths.
    const auto ramp=[](double v){v=std::clamp(v,0.,1.);return v*v*(3-2*v);};
    const double n=ramp((z-960)/420),w=ramp((-180-x)/380);
    return 0.22*std::sin(x*.007)*std::sin(z*.006)+
        (40+13*std::sin(x*.0085)+7*std::cos(x*.019+z*.004))*n+
        (32+9*std::sin(z*.011))*w;
}
inline void prepare_terrain(terrain::TerrainHeightfield& field) {
    // 2 m sampling, 64 m pages: ~1M samples, no erosion/global city work.
    const double extent=(field.config().resolution-1)*field.config().sample_spacing;
    for(int z=-3;z<=24;++z) for(int x=-9;x<=25;++x) {
        auto& page=field.ensure_resident({x,z});
        page.authored_bank_distances.assign(page.heights.size(),1000000.F);
        page.authored_water_surfaces.assign(page.heights.size(),float(field.config().water_level));
        page.authored_flags.resize(page.heights.size());
        page.authored_land_covers.resize(page.heights.size());
        for(std::uint32_t j=0;j<page.resolution;++j) for(std::uint32_t i=0;i<page.resolution;++i) {
            const auto index=std::size_t(j)*page.resolution+i;
            const auto h=float(height(x*extent+i*page.sample_spacing,z*extent+j*page.sample_spacing));
            page.heights[index]=h;
            page.authored_flags[index]=1U | (unsigned(h>2 ? terrain::TerrainLandform::Foothill :
                terrain::TerrainLandform::Terrace)<<2U);
            page.authored_land_covers[index]=std::uint8_t(h>2 ? terrain::TerrainLandCover::Forest :
                terrain::TerrainLandCover::Grassland);
        }
        page.edited=true; page.dirty=true; ++page.version; page.invalidate_state_hash();
    }
    field.notify_render_content_changed();
}
// A 256 km overview's 2.7 km cells miss the whole authored town and its hills.
// Replace its ground (including the permanent fallback) with the same height
// function as resident pages. Keep 16 m cells across the skyline and stretch
// only the offstage outer apron. No renderer/shader or ordinary-city changes.
inline void refine_overview(graphics::MetroOverviewMesh& mesh) {
    const auto axis=[](double low,double high,double first,double last) {
        std::vector<double> values{low};
        for(double v=std::max(std::ceil(low/16)*16,first);v<high && v<=last;v+=16)
            if(v>values.back())values.push_back(v);
        if(high>values.back())values.push_back(high);
        return values;
    };
    const auto xs=axis(mesh.bounds.minimum_x,mesh.bounds.maximum_x,-1024,2048);
    const auto zs=axis(mesh.bounds.minimum_y,mesh.bounds.maximum_y,-256,1792);
    mesh.terrain={}; mesh.terrain_visual.clear(); mesh.material_field.clear();
    mesh.prepared_virtual_ranges.reset(); mesh.prepared_surface_water.reset();
    mesh.prepared_virtual_land_count=mesh.prepared_virtual_proof_count=0;
    mesh.prepared_virtual_vertex_count=mesh.prepared_virtual_index_count=0;
    mesh.prepared_surface_water_parameters={};
    for(double z:zs)for(double x:xs) {
        const float dx=float((height(x+1,z)-height(x-1,z))*.5);
        const float dz=float((height(x,z+1)-height(x,z-1))*.5);
        const float inv=1/std::sqrt(1+dx*dx+dz*dz);
        mesh.terrain.vertices.push_back({{float(x),float(height(x,z)),float(z)},
            {-dx*inv,inv,-dz*inv},-1.F});
        mesh.terrain_visual.push_back(terrain::pack_terrain_visual_land_cover(
            height(x,z)>2 ? terrain::TerrainLandCover::Forest : terrain::TerrainLandCover::Grassland,.55F));
    }
    const auto width=static_cast<std::uint32_t>(xs.size());
    for(std::uint32_t z=0;z+1<zs.size();++z)for(std::uint32_t x=0;x+1<width;++x) {
        const auto a=z*width+x,b=a+1,c=a+width,d=c+1;
        mesh.terrain.indices.insert(mesh.terrain.indices.end(),{a,c,b,b,c,d});
    }
    mesh.core_vertex_count=mesh.terrain.vertices.size();
    mesh.core_index_count=mesh.terrain.indices.size();
    mesh.horizon_skirt_vertex_count=mesh.horizon_skirt_index_count=0;
    mesh.horizon_skirt_depth=0; mesh.depth_separation=0;
    mesh.resolution=static_cast<std::uint32_t>(std::max(xs.size(),zs.size()));
    mesh.water_cells=0; mesh.continuous_water_surface=false;
    mesh.detail_pages_unrestricted=true;
    mesh.content_hash^=0x4b41524944474533ULL;
}
inline bool clear(const Footprint& f,const Layout& layout,std::span<const building::ParcelRecord> lots,
    bool protect_reserved=true) {
    if(f.center_x<-140 || f.center_x>1140 || f.center_z<85 || f.center_z>965) return false;
    if(protect_reserved) for(const auto& r:reserved) if(building::parcel_footprints_overlap(f,r)) return false;
    if(building::parcel_footprint_intersects_segment(f,-170,rail_z(-170),1180,rail_z(1180),8)) return false;
    const double radius=std::hypot(f.width,f.depth)*.5+4;
    for(const auto& s:layout.roads.segments()) {
      const auto& c=*s.curve;
      if(f.center_x+radius<std::min({c.p0.x,c.p1.x,c.p2.x,c.p3.x}) ||
         f.center_x-radius>std::max({c.p0.x,c.p1.x,c.p2.x,c.p3.x}) ||
         f.center_z+radius<std::min({c.p0.y,c.p1.y,c.p2.y,c.p3.y}) ||
         f.center_z-radius>std::max({c.p0.y,c.p1.y,c.p2.y,c.p3.y}))continue;
      for(unsigned i=1;i<=16;++i) {
        const auto a=bezier(*s.curve,double(i-1)/16),b=bezier(*s.curve,double(i)/16);
        if(building::parcel_footprint_intersects_segment(f,a.x,a.y,b.x,b.y,
            layout.shops[std::size_t(s.id-1)]?4.5:3.25)) return false;
      }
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
        const bool ka=id.find("-ka-")!=std::string::npos;
        const auto description=id+" "+a.document.name+" "+a.document.mesh_path;
        const bool pitched=t.pitched || description.find("gable")!=std::string::npos || description.find("hip")!=std::string::npos ||
            description.find("shed")!=std::string::npos || description.find("kawara")!=std::string::npos ||
            description.find("瓦")!=std::string::npos || description.find("切妻")!=std::string::npos;
        const bool apartment_spec=id.find("apartment")!=std::string::npos || id.find("mansion")!=std::string::npos ||
            id.find("-apt-")!=std::string::npos;
        const bool small_apartment=!shop&&!apartment&&hash(n+181)%17==0;
        const int score=apartment?(apartment_spec?(ka?4:3):1):
            (!shop&&apartment_spec)?(small_apartment&&ka?4:1):ka?3:(!shop && pitched)?2:1;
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
    state.config.maximum_parcels_per_chunk=8192;
    state.parcels.clear(); state.buildings.clear(); state.asset_bindings.clear(); state.metrics={};
    state.next_parcel_id=1;state.next_building_id=1;
    std::fill(state.dirty_chunks.begin(),state.dirty_chunks.end(),std::uint8_t{0});
    // The same overlap contract, indexed locally so filling whole blocks does
    // not turn startup into an all-pairs scan of thousands of properties.
    std::unordered_map<std::uint64_t,std::vector<Footprint>> occupied;
    const auto bin=[](int x,int z) {return (std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z);};
    const auto visit_bins=[&](const Footprint& f,const auto& visit) {
        const double r=std::hypot(f.width,f.depth)*.5;
        for(int z=int(std::floor((f.center_z-r)/32));z<=int(std::floor((f.center_z+r)/32));++z)
            for(int x=int(std::floor((f.center_x-r)/32));x<=int(std::floor((f.center_x+r)/32));++x)visit(bin(x,z));
    };
    const auto vacant=[&](const Footprint& f,bool protect_reserved=true) {
        if(!clear(f,layout,{},protect_reserved))return false;
        bool valid=true;
        visit_bins(f,[&](auto key) {
            if(const auto found=occupied.find(key);found!=occupied.end())
                for(const auto& other:found->second)if(building::parcel_footprints_overlap(f,other)) {valid=false;break;}
        });
        return valid;
    };
    const auto add=[&](Footprint f,transport::RoadSegmentId road,bool shop,bool apartment,std::uint64_t n,
        const assets::PublishedBuildingAsset* preferred=nullptr) {
        const auto& a=preferred?*preferred:choose(catalog,shop,apartment,f.width,f.depth,n);
        const auto id=state.next_parcel_id++,bid=state.next_building_id++;
        building::ParcelRecord p{}; p.id=id;p.municipality=1;p.footprint=f;p.area=f.width*f.depth;
        p.chunk_index=std::min(static_cast<std::uint32_t>(state.dirty_chunks.size()-1),
            static_cast<std::uint32_t>(std::clamp(f.center_x/512,0.,1.))+
            2*static_cast<std::uint32_t>(std::clamp(f.center_z/512,0.,1.)));
        p.road_id=road;p.road_access=1;p.land_use=shop?building::BuildingUse::Commercial:building::BuildingUse::Residential;
        p.development_state=building::ParcelDevelopmentState::Developed;p.building={bid,1};
        state.parcels.push_back(p);
        visit_bins(f,[&](auto key){occupied[key].push_back(f);});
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
        const bool garden=!shop && !apartment && hash(id)%4==0;
        const float scale=float(std::clamp(std::min(f.width/g.footprint_width,f.depth/g.footprint_depth)*
            (garden?.76:.96),.5,2.));
        building::BuildingAssetBinding binding{bid,a.revision,scale};binding.player_placed=true;
        // Private lots are mineral surfaces. Keep the mixed soil/gravel and
        // driveways inside the generated documents; do not blanket them in lawn.
        binding.surface_override=shop || hash(n+891)%5==0 ?
            building::ParcelSurfaceOverride::Concrete : building::ParcelSurfaceOverride::Gravel;
        state.asset_bindings.push_back(binding);
    };
    // Station-front district: within 150 m of the rotary the street edge is a
    // continuous shop frontage and the second row is mid-rise; homes beyond.
    const auto core=[](double x,double z){return std::hypot(x-rotary.center_x,z-rotary.center_z)<150.;};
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
                const auto probe=bezier(*s.curve,std::min(.98,cursor/length));
                const bool shop=layout.shops[si] || (core(probe.x,probe.y) && random(n+55)<.8);
                const double width=shop?7+3*random(n):6.4+2.8*random(n);
                const double depth=shop?10+4*random(n+71):9+4.5*random(n+71);
                const double t=std::min(.98,(cursor+width*.5)/length);
                const auto p=bezier(*s.curve,t),a=bezier(*s.curve,std::max(0.,t-.005)),b=bezier(*s.curve,std::min(1.,t+.005));
                const double heading=std::atan2(b.y-a.y,b.x-a.x),offset=(layout.shops[si]?3.75:2.5)+depth*.5+(shop?.25:.75);
                Footprint f{p.x-side*std::sin(heading)*offset,p.y+side*std::cos(heading)*offset,width,depth,
                    heading+(side==1?pi:0)+(random(n+97)-.5)*(shop?pi/90:pi/9)};
                if(vacant(f)) {
                    add(f,s.id,shop,false,n);
                    cursor+=width+(shop?.15:.55);
                } else cursor+=1.5;
            }
        }
    }
    for(std::size_t i=0;i<apartments.size();++i) {
        if(!vacant(apartments[i],false))throw std::runtime_error("Keyart apartment clearance: "+std::to_string(i));
        add(apartments[i],1,false,true,900000+i);
    }
    // Back houses share a narrow service approach beside the street house.
    // Different offsets and lot depths break up the single suburban ribbon.
    for(std::size_t si=0;si+4<layout.roads.segments().size();++si) {
        const auto& s=layout.roads.segments()[si];
        const double length=std::hypot(s.curve->p3.x-s.curve->p0.x,s.curve->p3.y-s.curve->p0.y);
        for(int side:{-1,1})for(int row=0;row<3;++row)for(double cursor=4;cursor<length-3;cursor+=7.7) {
            const auto n=1000000+si*8192+(side+1)*2048+row*512+std::uint64_t(cursor*3);
            const double t=std::clamp((cursor+random(n)*3)/length,0.,1.);
            const auto p=bezier(*s.curve,t),a=bezier(*s.curve,std::max(0.,t-.01)),b=bezier(*s.curve,std::min(1.,t+.01));
            const double heading=std::atan2(b.y-a.y,b.x-a.x),offset=22+row*12+random(n+1)*5;
            const bool apartment=hash(n+9)%(core(p.x,p.y)?4:29)==0;
            Footprint f{p.x-side*std::sin(heading)*offset,p.y+side*std::cos(heading)*offset,
                apartment?14.:6.2+random(n+2)*2.8,apartment?16.:9+random(n+3)*4,
                heading+(side==1?pi:0)+(random(n+4)-.5)*pi/9};
            if(vacant(f))add(f,s.id,false,apartment,n);
        }
    }
    // Fill remaining deep/interstitial land. Nearest-street heading gives each
    // small cluster an axis, with independent +/-10 degree house rotations.
    struct Address {Point p; double heading; transport::RoadSegmentId road;};
    std::vector<Address> addresses;
    for(const auto& s:layout.roads.segments())for(unsigned i=0;i<16;++i) {
        const auto a=bezier(*s.curve,double(i)/16),b=bezier(*s.curve,double(i+1)/16);
        addresses.push_back({a,std::atan2(b.y-a.y,b.x-a.x),s.id});
    }
    for(unsigned pass=0;pass<4;++pass)for(int iz=0;iz<73;++iz)for(int ix=0;ix<150;++ix) {
        const auto n=3000000+pass*100000+iz*150+ix;
        const double x=-135+ix*8.5+random(n)*7,z=90+iz*12+random(n+1)*10;
        const auto nearest=std::min_element(addresses.begin(),addresses.end(),[&](const auto& a,const auto& b){
            return std::hypot(x-a.p.x,z-a.p.y)<std::hypot(x-b.p.x,z-b.p.y);});
        const double angle=nearest->heading+(hash(n+2)%2?pi:0)+(random(n+3)-.5)*pi/9;
        const bool apartment=core(x,z) && hash(n+6)%5==0;
        Footprint f{x,z,apartment?14.:6.1+random(n+4)*2.2,apartment?16.:8.5+random(n+5)*3.5,angle};
        if(vacant(f))add(f,nearest->road,false,apartment,n);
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
    constexpr std::array xs{55.,station_x,1030.};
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
        if(!poses.empty() && poses.front().valid && poses.front().x>station_x+7 && poses.front().x<station_x+17 &&
            poses.front().speed_metres_per_second>1)return;
    }
    throw std::runtime_error("Keyart train did not reach the composition");
}
inline void bus(transport::RegionalTransport& transit,const transport::RoadNetworkSource& roads,
    std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    transport::RegionalTransportFacility stop{};
    stop.kind=transport::RegionalTransportKind::BusStop;
    stop.position={488,0,365};stop.name="Kasumino station";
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
inline void oriented_box(graphics::RoadRenderMesh& mesh,const Footprint& f,double x,double z,
    double w,double h,double d,std::array<float,3> color,double above=0) {
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const double wx=f.center_x+x*c-z*s,wz=f.center_z+x*s+z*c;
    const auto first=mesh.vertices.size();
    box(mesh,0,height(wx,wz)+above,0,w,h,d,color);
    for(std::size_t i=first;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];const double vx=v.position[0],vz=v.position[2];
        v.position[0]=float(wx+vx*c-vz*s);v.position[2]=float(wz+vx*s+vz*c);
    }
}
inline void fence(graphics::RoadRenderMesh& mesh,const Footprint& f,double high) {
    const std::array<float,3> metal{.48F,.51F,.48F};
    for(int side:{-1,1}) {
        for(double x=-f.width*.5;x<=f.width*.5;x+=3)
            oriented_box(mesh,f,x,side*f.depth*.5,.055,high,.055,metal);
        for(double z=-f.depth*.5;z<=f.depth*.5;z+=3)
            oriented_box(mesh,f,side*f.width*.5,z,.055,high,.055,metal);
        for(double y=.35;y<high;y+=.4) {
            oriented_box(mesh,f,0,side*f.depth*.5,f.width,.025,.025,metal,y);
            oriented_box(mesh,f,side*f.width*.5,0,.025,.025,f.depth,metal,y);
        }
    }
}
inline void tree(graphics::RoadRenderMesh& mesh,double x,double z,double high,double radius,std::uint64_t n) {
    graphics::append_broadleaf_tree(mesh,x,height(x,z),z,high,radius,hash(n),unsigned(hash(n+1)%4),
        {.19F,.30F,.13F,1},{.34F,.43F,.20F,1});
}
inline void station_landmark(graphics::RoadRenderMesh& mesh) {
    // The keyart ticket hall faces north toward the rotary; the ordinary
    // LocalThreeCar platforms, canopy, tracks and moving train remain intact.
    constexpr std::array<float,3> plaster{.64F,.60F,.51F},roof{.23F,.25F,.25F};
    oriented_box(mesh,station_site,0,9,20,4.2,5.8,plaster,.15);
    oriented_box(mesh,station_site,0,12.1,21,.18,1.8,roof,3.5);
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(station_site.rotation),s=std::sin(station_site.rotation);
    for(double x:{-10.8,10.8})for(const auto& yz:std::array<Point,3>{{{5.4,4.3},{9,6.4},{12.6,4.3}}}) {
        graphics::RoadRenderVertex v{};
        v.position[0]=float(station_x+x*c-yz.x*s);
        v.position[1]=float(height(station_x,station_z)+yz.y);
        v.position[2]=float(station_z+x*s+yz.x*c);
        std::copy(roof.begin(),roof.end(),v.color);v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(auto i:{0U,1U,3U,1U,4U,3U,1U,2U,4U,2U,5U,4U,0U,2U,1U,3U,4U,5U})
        mesh.indices.push_back(first+i);
    // Tile courses and a ridge cap retain a tiled silhouette in the close view.
    for(double z=5.5;z<12.6;z+=.45)
        oriented_box(mesh,station_site,0,z,21.7,.10,.10,roof,6.4-std::abs(z-9)*2.1/3.6);
    oriented_box(mesh,station_site,0,9,21.9,.20,.24,roof,6.4);
    for(double x:{-7.5,-4.5,4.5,7.5}) {
        oriented_box(mesh,station_site,x,12,2.2,1.6,.10,{.70F,.61F,.40F},1.25);
        oriented_box(mesh,station_site,x,12.12,.10,2.4,.12,roof,.8);
    }
    // A covered bridge on the east end, with descending flights on both real
    // platform centrelines. All dimensions/rotation follow the rail corridor.
    oriented_box(mesh,station_site,21,0,3, .25,14,plaster,6.4);
    oriented_box(mesh,station_site,21,0,3.5,.18,15,roof,9.0);
    for(double x:{19.65,22.35}) {
        oriented_box(mesh,station_site,x,0,.12,1,14,plaster,6.65);
        for(double z:{-6.8,0.,6.8})
            oriented_box(mesh,station_site,x,z,.14,2.4,.14,plaster,6.65);
    }
    for(double z:{-5.2,5.2}) {
        oriented_box(mesh,station_site,21,z,.25,6.4,.25,plaster);
        for(unsigned step=0;step<22;++step)
            oriented_box(mesh,station_site,32.5-step*.5,z,.52,.25,2.2,plaster,1.1+step*.25);
    }
}
inline graphics::RoadRenderMesh landscape(const transport::RoadNetworkSource& roads,
    const building::ParcelBuildingSystem& buildings) {
    graphics::RoadRenderMesh mesh;
    static const auto layout=make_layout();
    const auto center=static_cast<std::uint32_t>(mesh.vertices.size());
    for(unsigned i=0;i<=64;++i) {
        const double a=(i?i-1:0)*2*pi/64;
        const double x=500+(i?8.5*std::cos(a):0),z=361+(i?8.5*std::sin(a):0);
        graphics::RoadRenderVertex v{};v.position[0]=float(x);v.position[1]=float(height(x,z)+.12);v.position[2]=float(z);
        v.color[0]=.24F;v.color[1]=.25F;v.color[2]=.25F;v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(unsigned i=0;i<64;++i)mesh.indices.insert(mesh.indices.end(),{center,center+1+(i+1)%64,center+1+i});
    // A round planted island: a single mature tree and a ring of flowers.
    for(unsigned i=0;i<48;++i) {
        const double angle=i*2*pi/48;
        box(mesh,500+6.1*std::cos(angle),height(500,361)+.22,361+6.1*std::sin(angle),.95,.35,.95,
            i%3?std::array<float,3>{.61F,.37F,.38F}:std::array<float,3>{.76F,.64F,.41F});
    }
    tree(mesh,500,361,10.5,4.8,810001);
    graphics::regional_transport_art::Builder waiting_bus{mesh,{488,height(488,361)+.15,361},0};
    graphics::regional_transport_art::bus(waiting_bus);
    // The ticket hall's north edge meets the rotary's south edge at z=345.
    oriented_box(mesh,station_site,-1,10.9,10,.10,2.4,{.55F,.53F,.49F},.12);
    station_landmark(mesh);
    // Waiting taxis stand at the east curb; roof lamps make them readable.
    for(double z:{356.,361.8}) {
        append(mesh,graphics::build_parked_road_vehicle_visual(1,514.5,z,height(514.5,z)+.18,pi*.5,
            {.16F,.20F,.22F,1}));
        box(mesh,514.5,height(514.5,z)+1.65,z,.50,.18,.22,{.88F,.80F,.55F});
    }
    box(mesh,school.center_x,.25,school.center_z,school.width,.08,school.depth,{.56F,.46F,.32F});
    // Court markings, football goals and the two basketball hoops.
    for(double x:{525.,605.})box(mesh,x,.35,631, .12,.02,62,{.82F,.79F,.66F});
    for(double z:{600.,662.})box(mesh,565,.35,z,80,.02,.12,{.82F,.79F,.66F});
    for(double x:{520.,610.}) {box(mesh,x,.3,630,.12,2.4,7,{.8F,.8F,.75F});box(mesh,x,2.7,630,1,.12,7,{.8F,.8F,.75F});}
    box(mesh,park.center_x,.03,park.center_z,park.width,.02,park.depth,{.36F,.43F,.26F});
    append(mesh,graphics::build_utility_facility_mesh(ui::UtilityFacilityKind::PocketPark,690,444,0));
    box(mesh,parking.center_x,.28,parking.center_z,parking.width,.08,parking.depth,{.24F,.25F,.25F});
    fence(mesh,school,2.4);fence(mesh,park,1.25);fence(mesh,parking,1.1);
    for(int i=0;i<13;++i)box(mesh,parking.center_x-21.6+i*3.6,.38,parking.center_z,.10,.02,24,{.75F,.75F,.69F});
    for(int i=0;i<8;++i) {
        const double x=parking.center_x-20+i*5.2;
        append(mesh,graphics::build_parked_road_vehicle_visual(std::uint8_t(i%2),x,parking.center_z+8,.4,pi*.5,
            {.38F+float(i%3)*.12F,.40F+float(i%2)*.13F,.43F,1}));
    }
    // Low planted island, shrine approach and a plain, unbranded torii fallback.
    box(mesh,730,.28,604,5,.12,24,{.56F,.53F,.46F});
    for(double x:{727.,733.})box(mesh,x,.4,596,.4,4,.4,{.39F,.22F,.15F});
    box(mesh,730,4.4,596,8,.4,.6,{.28F,.20F,.15F});
    box(mesh,730,3.6,596,6.6,.28,.4,{.39F,.22F,.15F});
    // Mature overlapping crowns read as one shrine wood, leaving its approach open.
    for(unsigned i=0;i<280;++i) {
        const double a=random(i+8100)*2*pi,r=std::sqrt(random(i+8200));
        const double x=730+std::cos(a)*r*59,z=650+std::sin(a)*r*64;
        if(std::hypot(x-730,z-655)<13 || (std::abs(x-730)<6 && z<650))continue;
        tree(mesh,x,z,11+random(i+8300)*9,4+random(i+8400)*3,i+8500);
    }
    for(unsigned i=0;i<520;++i) {
        const double x=i<350 ? -450+random(i+8600)*2000 : -450+random(i+8600)*285;
        const double z=i<350 ? 995+random(i+8700)*450 : 130+random(i+8700)*900;
        tree(mesh,x,z,16+random(i+8800)*10,7+random(i+8900)*6,i+9000);
    }
    // Garden dressing is world-local scenery, independent of the editable prop
    // pool's 2000-object limit. One quarter of small homes reserve garden space
    // through their binding scale; mature crowns clear the two-storey roofs.
    for(const auto& p:buildings.parcels()) {
        if(p.land_use!=building::BuildingUse::Residential)continue;
        const auto& f=p.footprint;const double sign=hash(p.id+91)%2?1.:-1.;
        const double lx=sign*f.width*.39,lz=-f.depth*.39,c=std::cos(f.rotation),s=std::sin(f.rotation);
        const auto* home=buildings.find(p.building);
        if(hash(p.id)%4==0 && home && home->development_level==building::DevelopmentDensity::Low)
            tree(mesh,f.center_x+lx*c-lz*s,f.center_z+lx*s+lz*c,
                6+random(p.id+70)*4,2.0+random(p.id+71)*1.3,p.id+820000);
        // Continuous low frontage with a pedestrian/driveway opening.
        const bool hedge=hash(p.id+41)%3==0;
        oriented_box(mesh,f,-f.width*.16,f.depth*.5+.18,f.width*.64,hedge?1.15:.95,.25,
            hedge?std::array<float,3>{.23F,.34F,.19F}:std::array<float,3>{.45F,.44F,.40F});
        if(hash(p.id+3)%3==0) {
            oriented_box(mesh,f,-sign*f.width*.39,-f.depth*.39,1.05,1.65,1.3,{.48F,.46F,.40F});
            oriented_box(mesh,f,-sign*f.width*.39,-f.depth*.39,1.2,.10,1.45,{.29F,.30F,.29F},1.65);
        }
        if(hash(p.id+4)%2==0)
            oriented_box(mesh,f,sign*(f.width*.5-.16),-.7,.32,.85,f.depth*.65,{.23F,.34F,.19F});
    }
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
            const bool shops=s.id>0 && s.id<=layout.shops.size() && layout.shops[s.id-1];
            const double offset=shops?4.1:3.0;
            p.x-=std::sin(angle)*offset;p.y+=std::cos(angle)*offset;
            const double y=height(p.x,p.y);
            box(mesh,p.x,y,p.y,.18,8.0,.18,{.40F,.41F,.39F});
            box(mesh,p.x,y+7.5,p.y,1.8,.12,.12,{.25F,.27F,.27F});
            if(i)for(double shift:{-.6,0.,.6})cable(mesh,{previous.x+shift,previous.y},{p.x+shift,p.y},std::min(previous_y,y)+7.6);
            if(i>0 && i<count && s.id%3==0) {
                const Footprint trunk{p.x,p.y,.4,.4,0};
                if(std::none_of(reserved.begin(),reserved.end(),[&](const auto& f) {
                    return building::parcel_footprints_overlap(trunk,f);}))
                    tree(mesh,p.x,p.y,7+random(s.id*31+i)*2,2.2,s.id*31+i+840000);
            }
            previous=p;previous_y=y;
        }
    }
    return mesh;
}
inline void trees(std::vector<world::PlacedProp>& props,const building::ParcelBuildingSystem&) {
    const auto plant=[&](double x,double z) {(void)world::place_prop(props,world::PropKind::Tree,x,z,random(props.size())*2*pi);};
    // Continuous forest canopy on the hills: jittered grid, ~12 m spacing.
    for(unsigned iz=0;iz<40;++iz)for(unsigned ix=0;ix<160;++ix) {
        const auto n=std::uint64_t(iz)*160+ix;
        const double x=-380+ix*12.+random(n+3000)*9,z=1000+iz*12.+random(n+4000)*9;
        if(random(n+4500)<.88)plant(x,z);
    }
    for(unsigned i=0;i<900;++i)plant(-420+random(i+5000)*230,200+random(i+6000)*780);
    for(int i=0;i<10;++i)plant(665+i*5.5,461);
    for(int i=0;i<14;++i)plant(505+i*9,699);
    // Street trees surround the open public lots, never a row through a house.
    for(int i=0;i<18;++i)plant(660+i*7.5,575);
}
} // namespace metroplex::app::keyart
