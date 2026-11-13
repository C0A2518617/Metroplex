#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/app/population_city_fixture.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/hachiyo_surface_mesh.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_material.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <tuple>
#include <unordered_map>

namespace {
bool check_quantized_shoreline(const metroplex::terrain::TerrainHeightfield& region) {
    using namespace metroplex;
    // Actual far-world cases where float rounding collapses a shoreline tip
    // or makes three vertices of a clipped quad collinear. The two input
    // triangles share the vertical XZ edge, which must retain two owners.
    for(const auto point:{std::array{5472.0F,-112000.0F},
            std::array{4928.0F,-102560.0F},std::array{7456.0F,-57280.0F}}) {
        graphics::TerrainRenderMesh mesh;
        std::vector<std::uint8_t> visual(4U);
        const auto x=point[0],z=point[1];
        for(const auto p:{std::array{x,z-32.0F},std::array{x-32.0F,z},
                std::array{x,z},std::array{x+32.0F,z-32.0F}})
            mesh.vertices.push_back({{p[0],0.0F,p[1]}});
        graphics::HachiyoSurfaceMesh surface(mesh,visual,region);
        surface.append_triangle({0U,1U,2U});
        surface.append_triangle({0U,2U,3U});
        using Position=std::array<float,3>;
        std::map<std::pair<Position,Position>,std::size_t> edges;
        for(std::size_t i=0;i<mesh.indices.size();i+=3U) {
            const auto& a=mesh.vertices[mesh.indices[i]].position;
            const auto& b=mesh.vertices[mesh.indices[i+1U]].position;
            const auto& c=mesh.vertices[mesh.indices[i+2U]].position;
            if((double(b[0])-a[0])*(double(c[2])-a[2])-
                (double(c[0])-a[0])*(double(b[2])-a[2])>=0.0)return false;
            for(std::size_t j=0;j<3U;++j) {
                const auto& p=mesh.vertices[mesh.indices[i+j]].position;
                const auto& q=mesh.vertices[mesh.indices[i+(j+1U)%3U]].position;
                Position first{p[0],p[1],p[2]},second{q[0],q[1],q[2]};
                if(second<first)std::swap(first,second);
                ++edges[{first,second}];
            }
        }
        std::size_t shared=0;
        for(const auto& [edge,owners]:edges) {
            if(edge.first[0]!=x || edge.second[0]!=x)continue;
            if(owners!=2U)return false;
            ++shared;
        }
        if(shared==0U)return false;
    }
    return true;
}
bool check_regional_ground(const metroplex::graphics::MetroOverviewMesh& mesh,
    const metroplex::terrain::TerrainHeightfield& region,
    const metroplex::transport::RoadNetworkSource& roads,
    std::size_t maximum_core_vertices=500'000U) {
    using namespace metroplex;
    const auto fail=[](const char* message) {
        std::cerr << "Hachiyo ground continuity: " << message << '\n';
        return false;
    };
    const auto coarse_vertices=static_cast<std::size_t>(mesh.resolution)*mesh.resolution;
    const auto mesh_bytes=mesh.terrain.vertices.size()*sizeof(graphics::TerrainRenderVertex)+
        mesh.terrain.indices.size()*sizeof(std::uint32_t)+mesh.terrain_visual.size();
    if (mesh.core_vertex_count<=coarse_vertices)
        return fail("finite authored depth surface missing");
    if (mesh.core_vertex_count>maximum_core_vertices || mesh_bytes>40U*1024U*1024U) {
        std::cerr << "extent=" << mesh.extent << " core_vertices=" << mesh.core_vertex_count
            << " vertex_budget=" << maximum_core_vertices << " total_vertices="
            << mesh.terrain.vertices.size() << " triangles=" << mesh.terrain.indices.size()/3U
            << " mesh_bytes=" << mesh_bytes << '\n';
        return fail("authored surface exceeds its vertex or 40 MiB upload budget");
    }
    graphics::MetroOverviewSurfaceSampler sampler;
    sampler.activate(mesh);
    std::size_t lanes=0U,pavements=0U;
    const auto segments=roads.segments();
    const auto stride=std::max<std::size_t>(1U,segments.size()/192U);
    for (std::size_t index=0U;index<segments.size();index+=stride) {
        const auto& segment=segments[index];
        const auto* from=roads.find_node(segment.from_node);
        const auto* to=roads.find_node(segment.to_node);
        if (from==nullptr || to==nullptr) continue;
        const auto path=transport::segment_centerline(segment,from->position,to->position);
        if (path.size()<2U) continue;
        const auto middle=path.size()/2U;
        const auto& a=path[middle-1U];const auto& b=path[middle];
        const double length=std::hypot(b.x-a.x,b.y-a.y);
        if (length<=1.e-9) continue;
        const auto& runtime=transport::road_corridor_type(segment.profile);
        for (const auto& band:runtime.bands) {
            const bool pavement=band.type==corridor::CorridorElementType::Sidewalk;
            if (!pavement && band.type!=corridor::CorridorElementType::VehicleLane) continue;
            const double side=(band.minimum_offset+band.maximum_offset)*.5;
            const double x=(a.x+b.x)*.5-(b.y-a.y)/length*side;
            const double z=(a.y+b.y)*.5+(b.x-a.x)/length*side;
            // Actual road/pavement locations beyond the detailed rectangle in
            // the reported camera view must survive without resident pages.
            if (std::abs(x-2581.8)<=768.0 && std::abs(z-3535.7)<=768.0) continue;
            // Keep these depth probes in the proven flat terrace interior;
            // curved foothills and river banks have a separate LOD contract.
            if (x<700.0 || z<400.0) continue;
            const double support=region.sample_render_height(x,z);
            if (support!=0.0 || !terrain::hachiyo_buildable_land(x,z,64.0)) continue;
            const double rendered=sampler.sample(x,z);
            const double surface=support+graphics::road_surface_render_offset+
                (pavement?graphics::road_sidewalk_render_height(runtime.total_width):0.0);
            if (!std::isfinite(rendered) || rendered>surface ||
                std::abs(rendered-(support-mesh.depth_separation))>1.e-5)
                return fail("fallback covers a road/pavement or loses its terrace height");
            if (pavement) ++pavements;else ++lanes;
        }
    }
    if (lanes<100U || pavements<20U)
        return fail("road/pavement probes did not cover enough of the city");
    // Preserve the authored river's visible surface while retaining its banks.
    for (double z=750.0;z<6000.0;z+=750.0) {
        const double x=terrain::hachiyo_river_x(z);
        const double rendered=sampler.sample(x,z);
        if (!std::isfinite(rendered) || std::abs(rendered-
                (terrain::hachiyo_water_level-mesh.depth_separation))>.02)
            return fail("regional river fallback was lost");
    }
    // The river and coastline continue beyond the old rectangular city patch.
    // These probes catch both sampled-out channels and the former -18m sea-bed
    // fallback beside the regional -2m water surface.
    for (const double z:{-16000.0,-8000.0,14000.0,24000.0}) {
        const double water_height=terrain::hachiyo_water_level-mesh.depth_separation;
        const double river=sampler.sample(terrain::hachiyo_river_x(z),z);
        const double coast=terrain::hachiyo_coast_x(z);
        const double sea=sampler.sample(coast+256.0,z);
        const double land=sampler.sample(coast-256.0,z);
        if (!std::isfinite(river) || river<water_height-.02 || river>water_height+.35 ||
            !std::isfinite(sea) || std::abs(sea-water_height)>.02 ||
            !std::isfinite(land) || land<=water_height+.5) {
            std::cerr << "outside-city water z=" << z << " river=" << river
                << " sea=" << sea << " land=" << land << '\n';
            return fail("river/coast loses continuous physical water outside city");
        }
    }
    // Verify the actual indexed topology, including mixed-resolution fans:
    // every geometric interior edge has two owners and only the horizon is
    // open. The bank deliberately has coincident wet/dry attribute vertices.
    std::map<std::array<std::uint32_t,3>,std::uint32_t> positions;
    std::vector<std::uint32_t> canonical(mesh.core_vertex_count);
    for(std::uint32_t i=0;i<mesh.core_vertex_count;++i) {
        const auto& p=mesh.terrain.vertices[i].position;
        const auto [found,inserted]=positions.emplace(std::array{
            std::bit_cast<std::uint32_t>(p[0]),std::bit_cast<std::uint32_t>(p[1]),
            std::bit_cast<std::uint32_t>(p[2])},i);
        (void)inserted;canonical[i]=found->second;
    }
    std::unordered_map<std::uint64_t,std::uint32_t> edges;
    edges.reserve(mesh.core_index_count);
    double area=0.0;
    for (std::size_t i=0U;i<mesh.core_index_count;i+=3U) {
        const auto ia=mesh.terrain.indices[i],ib=mesh.terrain.indices[i+1U],ic=mesh.terrain.indices[i+2U];
        if (ia>=mesh.core_vertex_count || ib>=mesh.core_vertex_count || ic>=mesh.core_vertex_count)
            return fail("adaptive triangle index is invalid");
        const auto& a=mesh.terrain.vertices[ia].position;
        const auto& b=mesh.terrain.vertices[ib].position;
        const auto& c=mesh.terrain.vertices[ic].position;
        const double twice_area=(double(b[0])-a[0])*(double(c[2])-a[2])-
            (double(c[0])-a[0])*(double(b[2])-a[2]);
        if (!(twice_area<0.0)) return fail("adaptive triangle is degenerate or faces downward");
        area-=twice_area*.5;
        for (std::size_t corner=0U;corner<3U;++corner) {
            auto first=canonical[mesh.terrain.indices[i+corner]],second=canonical[mesh.terrain.indices[i+(corner+1U)%3U]];
            if (second<first) std::swap(first,second);
            ++edges[(static_cast<std::uint64_t>(first)<<32U)|second];
        }
    }
    const double expected_area=(mesh.bounds.maximum_x-mesh.bounds.minimum_x)*
        (mesh.bounds.maximum_y-mesh.bounds.minimum_y);
    if (std::abs(area-expected_area)>expected_area*1.e-6)
        return fail("adaptive surface does not cover the complete horizon once");
    std::size_t perimeter=0U;
    for (const auto& [key,count]:edges) {
        if (count==2U) continue;
        if (count!=1U) return fail("adaptive surface has overlapping triangle ownership");
        const auto& a=mesh.terrain.vertices[static_cast<std::uint32_t>(key>>32U)].position;
        const auto& b=mesh.terrain.vertices[static_cast<std::uint32_t>(key)].position;
        const bool boundary=(a[0]==b[0] && (a[0]==static_cast<float>(mesh.bounds.minimum_x) ||
            a[0]==static_cast<float>(mesh.bounds.maximum_x))) ||
            (a[2]==b[2] && (a[2]==static_cast<float>(mesh.bounds.minimum_y) ||
            a[2]==static_cast<float>(mesh.bounds.maximum_y)));
        if (!boundary) {
            std::cerr << std::setprecision(12) << "edge owners=" << count << " extent=" << mesh.extent
                << " a=(" << a[0] << ',' << a[1] << ',' << a[2] << ") b=("
                << b[0] << ',' << b[1] << ',' << b[2] << ") indices="
                << (key>>32U) << ',' << static_cast<std::uint32_t>(key) << '\n';
            return fail("adaptive surface has an unstitched interior edge");
        }
        ++perimeter;
    }
    if (perimeter<100U || mesh.horizon_skirt_vertex_count!=perimeter*4U ||
        mesh.horizon_skirt_index_count!=perimeter*12U)
        return fail("horizon curtain does not follow the actual adaptive perimeter");
    std::cout << "Hachiyo adaptive ground: vertices=" << mesh.core_vertex_count
        << " triangles=" << mesh.core_index_count/3U << " lane_probes=" << lanes
        << " pavement_probes=" << pavements << " extent=" << mesh.extent
        << " mesh_bytes=" << mesh_bytes << '\n';
    return true;
}
}

int main(int argc, char** argv) {
    using namespace metroplex;
    if (!graphics::metro_draw_buildings(graphics::MetroZoomBand::City, false) ||
        graphics::metro_draw_buildings(graphics::MetroZoomBand::City, true)) return 10;
    const auto config = app::hachiyo_city_config();
    // Compare the spatially bounded query against the previous full scan,
    // including rotated, oversized, off-map and near-endpoint footprints.
    for (const auto c : {config,app::shinkyo_city_config(),app::PopulationCityConfig{}}) {
        const double w=c.blocks_x*c.block_spacing,d=c.blocks_z*c.block_spacing;
        const auto samples=std::max<std::size_t>(16,c.blocks_x*4);
        const auto rail_z=[&](double) {
            return d*.5+c.block_spacing*.375;
        };
        for (unsigned i=0;i<4000;++i) {
            const double x=(static_cast<double>((i*7919U)%5000)/4000-.125)*w;
            building::ParcelFootprint f{x,rail_z(x)+static_cast<double>(int(i%97)-48),
                i%23==0 ? w*1.5 : 1.+i%53,1.+i%37,static_cast<double>(i%31)*.217};
            const double clearance=static_cast<double>(i%11)*.37;
            bool expected=false;
            double px=0,pz=rail_z(0);
            for (std::size_t s=1;s<=samples;++s) {
                const double nx=w*static_cast<double>(s)/samples,nz=rail_z(nx);
                if (building::parcel_footprint_intersects_segment(f,px,pz,nx,nz,4.+clearance)) {expected=true;break;}
                px=nx;pz=nz;
            }
            if (app::population_city_rail_intersects_footprint(c,f,clearance)!=expected) return 24;
        }
    }
    auto city = app::make_population_city_blueprint(config);
    if (argc == 2 && std::string(argv[1]) == "--density-diagnostic") {
        assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current,
            assets::GeneratedBuildingMode::Only);
        // Cache actual preview-mesh bounds per selected document: object boxes
        // alone overestimate sloped roofs and ignore their rotations. This is
        // still an estimate (seed, condition and runtime ground can differ).
        graphics::AssetPreviewTextureScope texture_scope;
        std::map<const assets::AssetDocument*, double> mesh_heights;
        auto asset_root = std::filesystem::path(argv[0]).parent_path() / "assets";
        if (!std::filesystem::exists(asset_root / "textures/buildings/textures.manifest"))
            asset_root = "assets";
        using Key = std::tuple<int, int, int, int, int, int>;
        struct Count { std::size_t total = 0, selected = 0; double height = 0; };
        std::map<Key, Count> counts;
        std::array<std::size_t, 7> heights{};
        const auto specs = assets::procgen::load_builtin_specs();
        struct TowerFit { std::size_t lots = 0, fit = 0; double height = 0; };
        std::map<std::tuple<int, int, int>, TowerFit> tower_fits;
        const std::array<std::string, 6> reference_ids{{
            "res-medium-jp-kyoto-condo-01", "res-high-jp-danchi-slab-01",
            "res-medium-jp-danchi-white-01", "res-medium-jp-oldapt-01",
            "res-medium-jp-mansion-beige-01", "res-low-jp-wood-apt-01"}};
        std::array<std::size_t, 6> reference_fits{}, reference_selected{};
        std::array<const assets::GrowableBuildingMetadata*, 6> reference_metadata{};
        for (const auto& item : catalog.assets()) {
            for (std::size_t i = 0; i < reference_ids.size(); ++i)
                if (item.document.provenance == "Metroplex procedural building: " + reference_ids[i])
                    reference_metadata[i] = &item.document.growable;
        }
        for (std::size_t i = 0; i < reference_ids.size(); ++i) {
            if (!reference_metadata[i]) {
                std::cerr << "density diagnostic missing spec: " << reference_ids[i] << '\n';
                return 1;
            }
        }
        struct FitSummary { std::size_t lots = 0, with_fit = 0, candidates = 0; };
        std::map<std::pair<int, int>, FitSummary> fit_summary;
        std::size_t unresolved = 0;
        for (const auto& p : city.parcels) {
            if (!p.buildable) continue;
            const auto& f = p.formation.footprint;
            building::BuildingEntity body{};
            body.land_use = p.formation.land_use;
            body.floor_count = p.planned_floor_count;
            body.development_level = body.floor_count >= 10 ? building::DevelopmentDensity::High :
                body.floor_count >= 4 ? building::DevelopmentDensity::Medium : building::DevelopmentDensity::Low;
            auto& summary = fit_summary[{static_cast<int>(body.land_use),
                static_cast<int>(body.development_level)}];
            ++summary.lots;
            std::size_t fits = 0;
            for (const auto& asset : catalog.assets()) {
                const auto& g = asset.document.growable;
                const auto expected_use = body.land_use == building::BuildingUse::Residential ? assets::GrowableBuildingUse::Residential :
                    body.land_use == building::BuildingUse::Commercial ? assets::GrowableBuildingUse::Commercial :
                    body.land_use == building::BuildingUse::Industrial ? assets::GrowableBuildingUse::Industrial :
                    body.land_use == building::BuildingUse::Office ? assets::GrowableBuildingUse::Office : assets::GrowableBuildingUse::None;
                if (graphics::is_procedural_building(asset.document) &&
                    g.use == expected_use &&
                    static_cast<int>(g.density) == static_cast<int>(body.development_level) + 1 &&
                    g.level == static_cast<int>(body.development_level) + 1 &&
                    g.road_frontage * g.minimum_scale <= f.width &&
                    std::min(f.width / g.footprint_width, f.depth / g.footprint_depth) >= g.minimum_scale)
                    ++fits;
            }
            summary.candidates += fits;
            if (fits) ++summary.with_fit;
            for (std::size_t i = 0; i < reference_ids.size(); ++i) {
                const auto& g = *reference_metadata[i];
                const auto density = static_cast<int>(body.development_level);
                const float width = static_cast<float>(f.width), depth = static_cast<float>(f.depth);
                if (body.land_use == building::BuildingUse::Residential &&
                    static_cast<int>(g.density) == density + 1 && g.level == density + 1 &&
                    g.road_frontage * g.minimum_scale <= width &&
                    std::min(width / g.footprint_width, depth / g.footprint_depth) >= g.minimum_scale)
                    ++reference_fits[i];
            }
            if (body.development_level == building::DevelopmentDensity::High) {
                const int wb = f.width < 24 ? 0 : f.width < 30 ? 1 : f.width < 40 ? 2 : f.width < 50 ? 3 : 4;
                const int db = f.depth < 24 ? 0 : f.depth < 32 ? 1 : f.depth < 40 ? 2 : 3;
                auto& fit = tower_fits[{static_cast<int>(body.land_use), wb, db}];
                ++fit.lots;
                double tallest = 0;
                for (const auto& spec : specs) {
                    if (spec.density != assets::procgen::Density::High || spec.level != 3 ||
                        (spec.id.find("-jp-tower-ref-0") == std::string::npos &&
                         spec.id.find("-compact-") == std::string::npos) ||
                        body.land_use == building::BuildingUse::Mixed ||
                        static_cast<int>(spec.use) != (body.land_use == building::BuildingUse::Office ? 2 :
                            body.land_use == building::BuildingUse::Industrial ? 3 : static_cast<int>(body.land_use)) ||
                        spec.lot_width > f.width + 1.e-6 || spec.lot_depth > f.depth + 1.e-6) continue;
                    double height = 0;
                    for (const auto& mass : spec.masses) {
                        double top = mass.base;
                        for (const auto& storey : mass.storeys) top += storey.count * storey.height;
                        height = std::max(height, top);
                    }
                    if (height >= 90.0) tallest = std::max(tallest, height);
                }
                if (tallest > 0) { ++fit.fit; fit.height += tallest; }
            }
            body.variation_seed = config.seed ^ static_cast<std::uint64_t>(f.center_x * 10) ^
                (static_cast<std::uint64_t>(f.center_z * 10) << 24);
            building::ParcelRecord site{};
            site.footprint = f;
            const auto binding = graphics::resolve_presentation_binding(catalog, body, site, nullptr, true);
            const auto* doc = binding ? catalog.resolve(binding->revision) : nullptr;
            if (doc) for (std::size_t i = 0; i < reference_ids.size(); ++i)
                if (doc->provenance == "Metroplex procedural building: " + reference_ids[i])
                    ++reference_selected[i];
            const int width = f.width < 9 ? 0 : f.width < 13 ? 1 : f.width < 20 ? 2 : 3;
            const int depth = f.depth < 10 ? 0 : f.depth < 16 ? 1 : f.depth < 22 ? 2 : 3;
            const int density = static_cast<int>(body.development_level);
            auto& count = counts[{static_cast<int>(body.land_use), density, density + 1,
                width, depth, static_cast<int>(body.floor_count)}];
            ++count.total;
            if (!doc) { ++unresolved; continue; }
            auto found = mesh_heights.find(doc);
            if (found == mesh_heights.end()) {
                graphics::RoadRenderMesh mesh;
                std::string error;
                if (!graphics::build_asset_preview_mesh(asset_root, *doc, mesh, &error) ||
                    mesh.vertices.empty()) {
                    std::cerr << "density diagnostic mesh: " << error << '\n';
                    return 1;
                }
                double low = std::numeric_limits<double>::infinity();
                double high = -low;
                for (const auto& vertex : mesh.vertices) {
                    low = std::min(low, static_cast<double>(vertex.position[1]));
                    high = std::max(high, static_cast<double>(vertex.position[1]));
                }
                found = mesh_heights.emplace(doc, high - low).first;
            }
            const double height = found->second;
            ++count.selected; count.height += height;
            const std::array<double, 6> limits{6, 10, 15, 25, 45, 100};
            const auto band = std::upper_bound(limits.begin(), limits.end(), height) - limits.begin();
            ++heights[band];
        }
        std::cout << "Catalog fit by use and density: lots, lots with fit, fitting documents (variants included)\n";
        for (const auto& [key, summary] : fit_summary)
            std::cout << key.first << ' ' << key.second << ' ' << summary.lots << ' '
                << summary.with_fit << ' ' << summary.candidates << '\n';
        std::cout << "Reference spec eligible lots and selected lots (normal catalog fit; selection may use rescue):\n";
        for (std::size_t i = 0; i < reference_ids.size(); ++i)
            std::cout << reference_ids[i] << ' ' << reference_fits[i] << ' ' << reference_selected[i] << '\n';
        std::cout << "Estimated procedural selection; preview mesh bounds, before placement.\n"
            << "use density level width_bin depth_bin sim_floors count selected mean_height_m\n";
        for (const auto& [key, c] : counts) {
            const auto [use, density, level, width, depth, floors] = key;
            std::cout << use << ' ' << density << ' ' << level << ' ' << width << ' ' << depth
                << ' ' << floors << ' ' << c.total << ' ' << c.selected << ' '
                << (c.selected ? c.height / static_cast<double>(c.selected) : 0) << '\n';
        }
        std::cout << "use: 0=residential, 1=commercial, 2=industrial, 3=mixed, 4=office; "
            << "density: 0=low, 1=medium, 2=high\n"
            << "width bins: <9, 9-13, 13-20, 20+ m; depth bins: <10, 10-16, 16-22, 22+ m\n"
            << "height bands <6, 6-10, 10-15, 15-25, 25-45, 45-100, 100+: ";
        const auto height_total = std::accumulate(heights.begin(), heights.end(), std::size_t{0});
        for (auto n : heights)
            std::cout << n << " (" << (height_total ? 100.0 * n / height_total : 0.0) << "%) ";
        std::cout << "unresolved=" << unresolved << '\n';
        std::cout << "High/level3 tower spec fit (unscaled dimensions; tallest matching spec's storey height, not selection):\n"
            << "use width_bin depth_bin lots fitting mean_max_spec_height_m\n";
        for (const auto& [key, fit] : tower_fits) {
            const auto [use, width, depth] = key;
            std::cout << use << ' ' << width << ' ' << depth << ' ' << fit.lots << ' '
                << fit.fit << ' ' << (fit.fit ? fit.height / fit.fit : 0) << '\n';
        }
        std::cout << "width bins: <24, 24-30, 30-40, 40-50, 50+ m; "
            << "depth bins: <24, 24-32, 32-40, 40+ m; matching names loaded="
            << std::count_if(specs.begin(), specs.end(), [](const auto& spec) {
                return spec.id.find("-jp-tower-ref-0") != std::string::npos ||
                    spec.id.find("-compact-") != std::string::npos;
            }) << '\n';
        return 0;
    }
    const auto city_repeat = app::make_population_city_blueprint(config);
    if (city.parcels.size() != city_repeat.parcels.size()) return 36;
    for (std::size_t i = 0; i < city.parcels.size(); ++i) {
        const auto& a = city.parcels[i];
        const auto& b = city_repeat.parcels[i];
        const auto& af = a.formation.footprint;
        const auto& bf = b.formation.footprint;
        if (a.buildable != b.buildable || a.formation.land_use != b.formation.land_use ||
            a.formation.road_id != b.formation.road_id || a.planned_floor_count != b.planned_floor_count ||
            af.center_x != bf.center_x || af.center_z != bf.center_z || af.width != bf.width ||
            af.depth != bf.depth || af.rotation != bf.rotation) return 36;
    }
    std::string error;
    if (!app::validate_population_city_blueprint(city, &error)) {
        std::cerr << error << '\n'; return 1;
    }
    // Consolidating small plots reduces the number of buildings; the
    // settlement checks below continue to enforce the population contract.
    const auto settlement = app::make_city_settlement(city);
    const auto repeat = app::make_city_settlement(city);
    if (settlement.residents != 80'000'000U || repeat.residents != settlement.residents) return 2;
    std::array<std::uint64_t, 8> people{}, buildings{}, towers{};
    std::size_t broad_subcenter_frontages = 0U;
    std::size_t narrow_subcenter_frontages = 0U;
    std::size_t central_core_buildings = 0U, central_shoulder_buildings = 0U;
    std::size_t central_core_towers = 0U, central_core_broad_towers = 0U;
    std::size_t large_tower_sites = 0U, compact_tower_sites = 0U;
    std::uint64_t central_core_floors = 0U, central_shoulder_floors = 0U;
    for (std::size_t i = 0; i < city.parcels.size(); ++i) {
        const auto& p = city.parcels[i];
        const auto& s = settlement.parcels[i];
        if (s.occupied > s.capacity || s.occupied != repeat.parcels[i].occupied || s.capacity != repeat.parcels[i].capacity) return 3;
        if (!p.buildable) continue;
        if (p.formation.municipality < 1 || p.formation.municipality > 8) return 4;
        const auto index = p.formation.municipality - 1;
        ++buildings[index];
        towers[index] += p.planned_floor_count >= 10;
        if (p.formation.land_use == building::BuildingUse::Residential) people[index] += s.occupied;
        const auto& f = p.formation.footprint;
        if (p.planned_floor_count >= 20U && (f.width < 21.0 || f.depth < 18.0)) {
            std::cerr << "Hachiyo tall tower on a narrow site: " << f.width << 'x' << f.depth << '\n';
            return 39;
        }
        if (p.planned_floor_count >= 10U) {
            if (f.width >= 50.0 && f.depth >= 40.0 &&
                (p.formation.land_use == building::BuildingUse::Residential ||
                 p.formation.land_use == building::BuildingUse::Office)) {
                if (!city.roads.find_segment(p.formation.road_id)) return 37;
                ++large_tower_sites;
            }
            if (f.width >= 24.0 && f.width < 30.0 && f.depth >= 24.0)
                ++compact_tower_sites;
        }
        const auto [nearest_centre, centre_distance] =
            terrain::hachiyo_nearest_settlement(
                f.center_x / (config.blocks_x * config.block_spacing),
                f.center_z / (config.blocks_z * config.block_spacing));
        if (nearest_centre == 0U && centre_distance < .30) {
            ++central_core_buildings;
            central_core_floors += p.planned_floor_count;
            if (p.planned_floor_count >= 20U) {
                ++central_core_towers;
                central_core_broad_towers += f.width >= 21.0 && f.depth >= 18.0;
            }
        } else if (nearest_centre == 0U &&
                   centre_distance >= .40 && centre_distance < .65) {
            ++central_shoulder_buildings;
            central_shoulder_floors += p.planned_floor_count;
        }
        if (p.district == app::CityDistrict::Subcenter) {
            broad_subcenter_frontages += f.width >= 12.0;
            narrow_subcenter_frontages += f.width <= 8.0;
        }
        if (!terrain::hachiyo_buildable_land(f.center_x,f.center_z,std::hypot(f.width,f.depth)*.5)) return 5;
    }
    if (large_tower_sites < 20U || compact_tower_sites < 20U) {
        std::cerr << "Hachiyo tower sites: large=" << large_tower_sites
            << " compact=" << compact_tower_sites << '\n';
        return 38;
    }
    if (broad_subcenter_frontages < 20U || narrow_subcenter_frontages < 20U) {
        std::cerr << "Hachiyo subcenter frontage variety: broad="
            << broad_subcenter_frontages << " narrow=" << narrow_subcenter_frontages << '\n';
        return 29;
    }
    if (central_core_buildings < 30U || central_shoulder_buildings < 30U ||
        central_core_towers < 20U || central_core_broad_towers < 12U ||
        central_core_floors * central_shoulder_buildings <=
            (central_shoulder_floors + 5U * central_shoulder_buildings) *
                central_core_buildings) {
        std::cerr << "Hachiyo centre massing: core=" << central_core_buildings
            << " towers=" << central_core_towers
            << " broad_towers=" << central_core_broad_towers
            << " shoulder=" << central_shoulder_buildings << '\n';
        return 34;
    }
    // Bind the shipped catalogue through the same parcel system as gameplay.
    // This checks actual Hachiyo lot dimensions, uses and selected revisions;
    // a catalog-only gallery cannot prove that broad models reach the city.
    building::ParcelBuildingConfig visual_config{};
    visual_config.chunk_world_size=32.0;
    visual_config.minimum_area=20.0;
    visual_config.minimum_frontage=config.minimum_frontage;
    visual_config.maximum_frontage=config.maximum_frontage;
    building::ParcelBuildingSystem visual_runtime(config.chunk_count,visual_config);
    if (visual_runtime.rebuild_dirty(city.parcel_formation)!=config.chunk_count) return 30;
    std::map<std::tuple<double,double,transport::RoadSegmentId>,
        const app::CityParcelBlueprint*> by_site;
    for (const auto& planned:city.parcels)
        if (planned.buildable)
            by_site.emplace(std::make_tuple(planned.formation.footprint.center_x,
                planned.formation.footprint.center_z,planned.formation.road_id),&planned);
    std::vector<building::BuildingCreationRequest> visual_requests;
    visual_requests.reserve(visual_runtime.parcels().size());
    for (const auto& parcel:visual_runtime.parcels()) {
        const auto found=by_site.find(std::make_tuple(parcel.footprint.center_x,
            parcel.footprint.center_z,parcel.road_id));
        if (found==by_site.end()) return 31;
        building::BuildingEntity body{};
        body.land_use=parcel.land_use;
        body.floor_count=found->second->planned_floor_count;
        body.development_level=body.floor_count>=10U ?
            building::DevelopmentDensity::High : body.floor_count>=4U ?
            building::DevelopmentDensity::Medium : building::DevelopmentDensity::Low;
        body.asset_id=1U+static_cast<std::uint64_t>(body.land_use)*10U;
        body.floor_area=parcel.area*.72*body.floor_count;
        body.use_shares[static_cast<std::size_t>(body.land_use)]=1.0;
        body.lifecycle=building::BuildingLifecycleState::Active;
        body.variation_seed=config.seed ^ ((visual_requests.size()+1U)*0x9E3779B97F4A7C15ULL);
        visual_requests.push_back({{parcel.id,parcel.generation},body});
    }
    const auto created_visual=visual_runtime.create_buildings(visual_requests);
    if (created_visual.size()!=visual_requests.size() ||
        std::any_of(created_visual.begin(),created_visual.end(),
            [](const auto ref){return ref.id==0U;})) return 32;
    assets::GrowableBuildingCatalog visual_catalog;
    visual_catalog.reset_to_builtins();
    visual_runtime.set_growable_asset_catalog(&visual_catalog);
    std::map<std::string,std::size_t> visual_families;
    struct VisualNeighbor {
        double x,z;
        building::BuildingUse use;
        building::DevelopmentDensity density;
        assets::AssetRevision revision;
    };
    std::map<transport::RoadSegmentId,std::vector<VisualNeighbor>> road_buildings;
    std::size_t generated_bindings=0U, authored_bindings=0U;
    std::array<std::size_t,3U> eligible_by_use{}, selected_by_use{};
    std::array<std::size_t,3U> urban_eligible_by_use{}, urban_selected_by_use{};
    for (const auto& body:visual_runtime.buildings()) {
        const auto* binding=visual_runtime.asset_binding(body.id);
        if (!binding) continue;
        const auto* selected=visual_catalog.resolve(binding->revision);
        if (!selected) continue;
        ++authored_bindings;
        ++visual_families[selected->name];
        if (const auto* parcel=visual_runtime.find(body.parcel)) {
            road_buildings[parcel->road_id].push_back({parcel->footprint.center_x,
                parcel->footprint.center_z,body.land_use,body.development_level,
                binding->revision});
            const auto use_index=body.land_use==building::BuildingUse::Residential ? 0U :
                body.land_use==building::BuildingUse::Commercial ? 1U :
                body.land_use==building::BuildingUse::Office ? 2U : 3U;
            if (use_index<3U) {
                const auto expected_use=use_index==0U ? assets::GrowableBuildingUse::Residential :
                    use_index==1U ? assets::GrowableBuildingUse::Commercial :
                    assets::GrowableBuildingUse::Office;
                const auto expected_density=body.development_level==building::DevelopmentDensity::Low ?
                    assets::GrowableBuildingDensity::Low :
                    body.development_level==building::DevelopmentDensity::Medium ?
                    assets::GrowableBuildingDensity::Medium : assets::GrowableBuildingDensity::High;
                const bool can_fit_new=std::any_of(visual_catalog.assets().begin(),
                    visual_catalog.assets().end(),[&](const auto& asset) {
                        const auto& g=asset.document.growable;
                        return graphics::is_procedural_building(asset.document) && g.use==expected_use && g.density==expected_density &&
                            g.road_frontage*g.minimum_scale<=parcel->footprint.width &&
                            std::min(parcel->footprint.width/g.footprint_width,
                                parcel->footprint.depth/g.footprint_depth)>=g.minimum_scale;
                    });
                eligible_by_use[use_index]+=can_fit_new;
                if (body.development_level!=building::DevelopmentDensity::Low)
                    urban_eligible_by_use[use_index]+=can_fit_new;
            }
        }
        if (graphics::is_procedural_building(*selected)) {
            ++generated_bindings;
            const auto use_index=body.land_use==building::BuildingUse::Residential ? 0U :
                body.land_use==building::BuildingUse::Commercial ? 1U :
                body.land_use==building::BuildingUse::Office ? 2U : 3U;
            if (use_index<3U) {
                ++selected_by_use[use_index];
                if (body.development_level!=building::DevelopmentDensity::Low)
                    ++urban_selected_by_use[use_index];
            }
        }
    }
    std::size_t neighbor_pairs=0U, repeated_neighbors=0U;
    std::size_t urban_neighbor_pairs=0U, repeated_urban_neighbors=0U;
    for (const auto& [road, neighbors]:road_buildings) {
        (void)road;
        for (std::size_t first=0U;first<neighbors.size();++first)
            for (std::size_t second=first+1U;second<neighbors.size();++second) {
                const auto& a=neighbors[first];
                const auto& b=neighbors[second];
                if (a.use!=b.use || a.density!=b.density) continue;
                const auto distance=std::hypot(a.x-b.x,a.z-b.z);
                if (distance<4.0 || distance>24.0) continue;
                ++neighbor_pairs;
                repeated_neighbors+=a.revision==b.revision;
                if (a.density!=building::DevelopmentDensity::Low) {
                    ++urban_neighbor_pairs;
                    repeated_urban_neighbors+=a.revision==b.revision;
                }
            }
    }
    std::cout<<"Hachiyo runtime growables: authored="<<authored_bindings
        <<" generated_bindings="<<generated_bindings
        <<" families="<<visual_families.size()
        <<" eligible_rco="<<eligible_by_use[0]<<','<<eligible_by_use[1]<<','<<eligible_by_use[2]
        <<" selected_rco="<<selected_by_use[0]<<','<<selected_by_use[1]<<','<<selected_by_use[2]
        <<" urban_eligible_rco="<<urban_eligible_by_use[0]<<','<<urban_eligible_by_use[1]<<','<<urban_eligible_by_use[2]
        <<" urban_selected_rco="<<urban_selected_by_use[0]<<','<<urban_selected_by_use[1]<<','<<urban_selected_by_use[2]
        <<" neighboring_same_use_pairs="<<neighbor_pairs
        <<" repeated_models="<<repeated_neighbors
        <<" urban_neighbor_pairs="<<urban_neighbor_pairs
        <<" repeated_urban_models="<<repeated_urban_neighbors<<'\n';
    if (generated_bindings<20U || visual_families.size()<20U) return 33;
    // Real road connectivity between each city's nearest access node.
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> adjacency;
    for (const auto& road : city.roads.segments()) {
        adjacency[road.from_node].push_back(road.to_node);
        adjacency[road.to_node].push_back(road.from_node);
    }
    std::array<std::uint64_t, 8> access{};
    for (std::size_t i = 0; i < access.size(); ++i) {
        const auto& c = app::hachiyo_city_centers()[i];
        double best = std::numeric_limits<double>::max();
        for (const auto& node : city.roads.nodes()) {
            const auto d = std::hypot(node.position.x - c.x * config.blocks_x * config.block_spacing,
                node.position.y - c.z * config.blocks_z * config.block_spacing);
            if (d < best) { best = d; access[i] = node.id; }
        }
        if (people[i] < 1'000'000U || buildings[i] < 100U || towers[i] == 0) return 6;
        std::cout << c.name << ": people=" << people[i] << " buildings=" << buildings[i] << " towers=" << towers[i] << '\n';
    }
    std::unordered_map<std::uint64_t, bool> seen;
    std::queue<std::uint64_t> queue;
    queue.push(access[0]); seen[access[0]] = true;
    while (!queue.empty()) {
        const auto node = queue.front(); queue.pop();
        for (const auto next : adjacency[node]) if (!seen[next]) { seen[next] = true; queue.push(next); }
    }
    for (const auto node : access) if (!seen[node]) { std::cerr << "disconnected city\n"; return 7; }
    const auto civic = app::reserve_city_civic_sites(city);
    if (civic.empty() || !app::validate_population_city_blueprint(city, &error)) return 8;
    const auto old = app::shinkyo_city_config();
    terrain::TerrainConfig geography{};
    geography.generator_version=terrain::terrain_generator_hachiyo_version;
    geography.fixture=terrain::TerrainFixture::RiverValley;
    geography.water_level=terrain::hachiyo_water_level;
    terrain::TerrainHeightfield region(geography), restored;
    if(!check_quantized_shoreline(region)) {
        std::cerr << "Far-world quantized shoreline has an open or degenerate shared edge\n";
        return 29;
    }
    if (terrain::hachiyo_settled_ground(-1,3072) || terrain::hachiyo_settled_ground(3840,6144)) return 22;
    for (double z=350;z<6500;z+=73) for (double x=660;x<6800;x+=97) {
        const double h=terrain::hachiyo_height(x,z);
        if (std::abs(x-terrain::hachiyo_river_x(z))>=86 && terrain::hachiyo_coast_x(z)-x>=50 && h!=0.0) return 23;
    }
    for (std::size_t i=0;i<terrain::hachiyo_settlements.size();++i) {
        const auto& c=terrain::hachiyo_settlements[i];
        const auto& fixture_center=app::hachiyo_city_centers()[i];
        if (c[0]!=fixture_center.x || c[1]!=fixture_center.z ||
            c[2]!=fixture_center.radius_x || c[3]!=fixture_center.radius_z) return 20;
        if (region.sample_authored_surface(c[0]*terrain::hachiyo_width,c[1]*terrain::hachiyo_depth).land_cover!=
            terrain::TerrainLandCover::OpenLand) return 21;
    }
    if (!restored.restore_persistent_state(region.capture_persistent_state(),&error)) return 11;
    for (double z=300;z<6000;z+=250) {
        const auto x=terrain::hachiyo_river_x(z);
        if (!region.sample_authored_surface(x,z).water || region.sample_generated_height(x,z)>=-2) return 12;
        if (region.sample_render_height(x,z)!=restored.sample_render_height(x,z)) return 13;
    }
    const auto rail_state=app::make_population_city_rail_fixture(city,region);
    rail::RailNetwork rail_network;
    if (!rail_network.restore_persistent_state(rail_state,&error)) { std::cerr<<error; return 14; }
    if (std::count_if(rail_state.edges.begin(),rail_state.edges.end(),[](const auto& edge) {
        return edge.elevation_mode==rail::RailElevationMode::Bridge;
    })!=1) return 15;
    if (app::make_population_city_rail_service_plan(city,rail_network,
        app::PopulationCityRailServicePattern::Urban).stops.size()!=4) return 16;
    if (region.authored_waterways().size()!=1) return 17;
    // A pre-requested stop must return the distinct cancellation outcome before
    // expensive work. The ordinary build below still exercises its semantic checks.
    std::stop_source shutdown_cancel_cancelled_source;
    shutdown_cancel_cancelled_source.request_stop();
    bool shutdown_cancel_cancelled=false;
    try {
        (void)graphics::build_metro_overview(region,nullptr,nullptr,graphics::MetroZoomBand::City,
            nullptr,{},true,{},false,std::nullopt,shutdown_cancel_cancelled_source.get_token());
    } catch (const graphics::MetroOverviewCancelled&) { shutdown_cancel_cancelled=true; }
    if (!shutdown_cancel_cancelled) return 34;
    // Trigger the same checkpoint callback used by overview shoreline work
    // after one triangle has started; no timing or thread scheduling is involved.
    {
        graphics::TerrainRenderMesh shutdown_cancel_mesh;
        std::vector<std::uint8_t> shutdown_cancel_visual(3U);
        for (const auto shutdown_cancel_pt : {std::array{5472.0F,-112032.0F},
                 std::array{5440.0F,-112000.0F}, std::array{5472.0F,-112000.0F}})
            shutdown_cancel_mesh.vertices.push_back({{shutdown_cancel_pt[0],0.0F,shutdown_cancel_pt[1]}});
        std::stop_source shutdown_cancel_source;
        unsigned shutdown_cancel_checkpoints=0;
        graphics::HachiyoSurfaceMesh shutdown_cancel_surface(shutdown_cancel_mesh,shutdown_cancel_visual,region,[&] {
            if (++shutdown_cancel_checkpoints == 2U) shutdown_cancel_source.request_stop();
            if (shutdown_cancel_source.stop_requested()) throw graphics::MetroOverviewCancelled{};
        });
        bool shutdown_cancel_interrupted=false;
        try {
            shutdown_cancel_surface.append_triangle({0U,1U,2U});
            shutdown_cancel_surface.append_triangle({0U,1U,2U});
        }
        catch (const graphics::MetroOverviewCancelled&) { shutdown_cancel_interrupted=true; }
        if (!shutdown_cancel_interrupted || shutdown_cancel_checkpoints != 2U) return 35;
    }
    const auto overview=graphics::build_metro_overview(region,nullptr,nullptr,graphics::MetroZoomBand::City);
    std::size_t checked_land=0;
    for (std::size_t i=0;i<overview.core_vertex_count;++i) {
        // V5 has no signed-shore metadata; zero is a beach, not "unavailable".
        if (overview.terrain.vertices[i].shore_distance >= 0.0F) return 24;
        const auto& p=overview.terrain.vertices[i].position;
        if (std::abs(p[0]-3840)<100 && std::abs(p[2]-3072)<100) {
            bool wet=false; terrain::WaterBodyType type{}; float proximity=0,curvature=0;
            terrain::unpack_terrain_visual(overview.terrain_visual[i],wet,type,proximity,curvature);
            if (wet) return 18;
            ++checked_land;
        }
    }
    if (checked_land<10 || overview.core_vertex_count>500'000) return 19;
    if (!check_regional_ground(overview,region,city.roads)) return 25;
    // Production uses coarse_only=true for the permanent V5 fallback. It must
    // retain the same finite geographic surface after zooming out or panning.
    for (const transport::RoadWorldPosition center:{transport::RoadWorldPosition{},
            transport::RoadWorldPosition{8192.0,-8192.0}}) {
        const auto fallback=graphics::build_metro_overview(region,nullptr,nullptr,
            graphics::MetroZoomBand::Metropolitan,nullptr,center,false,{},true);
        // The 262 km fallback retains three accurate shoreline contours, with
        // separate wet/dry attribute vertices. Captured production meshes use
        // 517,571--517,576 total vertices (including skirts), versus 325,713
        // core vertices for City. Allow bounded contour growth when recentered
        // without relaxing City's 500k limit or the full mesh byte budget.
        if (!check_regional_ground(fallback,region,city.roads,600'000U)) return 26;
    }
    transport::RoadNetworkSource local_roads;
    if (!local_roads.add_node({1U,{1000.0,1000.0},{}}) ||
        !local_roads.add_node({2U,{1128.0,1000.0},{}}) ||
        !local_roads.add_segment({1U,1U,2U,transport::RoadProfile::Local})) return 27;
    terrain::TerrainConfig flat_config{};
    flat_config.fixture=terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield flat(flat_config);
    for (const auto band:{graphics::MetroZoomBand::City,graphics::MetroZoomBand::Metropolitan}) {
        const auto far_roads=graphics::build_metro_overview(flat,&local_roads,nullptr,band);
        const double physical_width=transport::road_corridor_type(transport::RoadProfile::Local).total_width;
        if (far_roads.road_segments!=1U || far_roads.major_road_segments!=0U ||
            far_roads.overlay.vertices.size()!=8U || far_roads.overlay.indices.size()!=12U ||
            !std::all_of(far_roads.overlay.structural_values.begin(),far_roads.overlay.structural_values.end(),
                [](auto code) { return code==graphics::metro_overview_road_visual_code; }) ||
            std::abs(far_roads.overlay.vertices[1].position[2]-
                far_roads.overlay.vertices[0].position[2]-physical_width)>1.e-4) {
            std::cerr << "Local road disappeared or changed physical width at overview handoff\n";
            return 28;
        }
    }
    if (old.enable_megaregion || old.blocks_x != 80 || old.blocks_z != 72 || old.target_population != 11'800'000U) return 9;
    std::cout << "Hachiyo: residents=" << settlement.residents << " buildings=" << city.metrics.buildable_parcels
        << " roads=" << city.roads.segments().size() << " civic=" << civic.size() << '\n';
}
