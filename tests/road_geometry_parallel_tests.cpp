#include "engine/graphics/road_render.h"
#include "engine/graphics/road_lod_residency.h"
#include "engine/corridor/corridor_registry.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <type_traits>

namespace {
using namespace metroplex;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void retained_pan_ownership() {
    using namespace graphics;
    // A pan changes the requested border, never an overlapping arena's page
    // order/membership. Include zero crossings and a deliberately shuffled
    // producer order, both common in cities centered at the world origin.
    std::vector<RoadRenderPage> storage;
    for (int x=-12;x<12;++x) for(int z=-8;z<8;++z) {
        auto& page=storage.emplace_back();
        page.id={x,z};
        page.bounds={x*64.0,z*64.0,(x+1)*64.0,(z+1)*64.0};
        page.mesh.indices={0U,1U,2U};
    }
    std::vector<const RoadRenderPage*> source;
    for(auto& page:storage)source.push_back(&page);
    const auto left=select_retained_road_pages(source,-120.0,20.0,280.0,64.0);
    std::reverse(source.begin(),source.end());
    const auto right=select_retained_road_pages(source,140.0,20.0,280.0,64.0);
    const auto members=[](const auto& selection,RoadRenderPageId chunk) {
        std::vector<RoadRenderPageId> result;
        for(const auto* page:selection)
            if(retained_road_chunk_id(page->id)==chunk)result.push_back(page->id);
        return result;
    };
    std::size_t shared=0U,new_pages=0U;
    for(const auto* page:right) {
        const auto chunk=retained_road_chunk_id(page->id);
        const auto previous=members(left,chunk);
        if(previous.empty()) {++new_pages;continue;}
        require(previous==members(right,chunk),"pan reordered or partially replaced a retained road chunk");
        require(previous.size()==16U,"requested chunk omitted an offscreen member");
        ++shared;
    }
    require(shared>0U && new_pages>0U && new_pages<right.size(),"pan fixture did not exercise overlap and new border");
    require(retained_road_chunk_id({-1,-4})==RoadRenderPageId{-1,-1} &&
        retained_road_chunk_id({-5,0})==RoadRenderPageId{-2,0},"negative road chunk ownership wraps across origin");
    // Editing one page must not perturb the neighboring chunk's ownership.
    const auto before=members(right,{0,0});
    storage.front().mesh.indices.clear();
    const auto edited=select_retained_road_pages(source,140.0,20.0,280.0,64.0);
    require(before==members(edited,{0,0}),"remote edit perturbed resident road chunk");

    // A road is owned by its midpoint page, not clipped into spatial cells.
    // Its visible end must bring the whole remote owner chunk into residency.
    std::array<RoadRenderPage,2> long_road_pages;
    long_road_pages[0].id={40,0};
    long_road_pages[0].bounds={-10.0,-5.0,5130.0,5.0};
    long_road_pages[1].id={41,0};
    long_road_pages[1].bounds={2624.0,0.0,2688.0,64.0};
    for(auto& page:long_road_pages)page.mesh.indices={0U,1U,2U};
    const std::array<const RoadRenderPage*,2> long_source{&long_road_pages[1],&long_road_pages[0]};
    const auto end_view=select_retained_road_pages(long_source,0.0,0.0,40.0,64.0);
    require(end_view.size()==2U && end_view[0]->id==RoadRenderPageId{40,0},
        "visible long road omitted its remote owner chunk or stable member order");
    const auto end_pan=select_retained_road_pages(long_source,120.0,0.0,40.0,64.0);
    require(members(end_view,{10,0})==members(end_pan,{10,0}),
        "long road pan changed its owner chunk membership");
    long_road_pages[0].bounds={2560.0,0.0,2624.0,64.0};
    require(select_retained_road_pages(long_source,0.0,0.0,40.0,64.0).empty(),
        "edited long road retained obsolete geometry bounds");
}

void material_finishes() {
    using namespace graphics;
    const auto& station = corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::StationStreet);
    const auto& local = corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::Japanese2Lane);
    constexpr auto paving = corridor::CorridorSurface::Paving;
    const auto surface = [](std::uint32_t flags) {
        return (flags >> road_render_surface_shift) & road_render_surface_mask;
    };
    std::array<bool, 16> station_finishes{}, local_finishes{};
    for (transport::RoadSegmentId id = 1; id <= 64; ++id) {
        station_finishes[surface(road_walk_surface_flags(station,id,paving))] = true;
        local_finishes[surface(road_walk_surface_flags(local,id,paving))] = true;
    }
    require(station_finishes[static_cast<unsigned>(RoadWalkFinish::InterlockingPavers)] &&
        station_finishes[static_cast<unsigned>(RoadWalkFinish::Brick)] &&
        station_finishes[static_cast<unsigned>(RoadWalkFinish::Granite)],
        "station frontage lost its paving variety");
    require(local_finishes[static_cast<unsigned>(RoadWalkFinish::Asphalt)] &&
        local_finishes[static_cast<unsigned>(RoadWalkFinish::ConcreteSlabs)] &&
        local_finishes[static_cast<unsigned>(RoadWalkFinish::PermeableAsphalt)],
        "local street lost its paving variety");

    transport::RoadNetworkSource source;
    require(source.add_node({1U,{0,0},{}}) && source.add_node({2U,{64,0},{}}) &&
        source.add_node({3U,{0,64},{}}),"finish fixture nodes");
    require(source.add_segment({1U,1U,2U,transport::RoadProfile::Local}) &&
        source.add_segment({2U,3U,1U,transport::RoadProfile::Local}),"finish fixture streets");
    RoadCorridorRuntimeMap bindings{{1U,&station},{2U,&station}};
    const auto junction = build_road_junction_geometry(source,*source.find_node(1U),nullptr,&bindings);
    const auto surface_bits = road_render_surface_mask << road_render_surface_shift;
    const auto is_sidewalk = [](const RoadRenderVertex& v) {
        return ((v.road_flags >> road_render_element_shift) & 255U) ==
            static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) &&
            !(v.road_flags & (RoadRenderCurbFace | RoadRenderElementBoundary |
                RoadRenderCurbRamp | RoadRenderTactilePaving));
    };
    require(junction.approaches.size() == 2U,"finish fixture approach count");
    for (const auto& approach : junction.approaches) {
        const auto finish = road_walk_surface_flags(station,approach.segment_id,paving);
        RoadSegmentCutbacks cutbacks;
        if (approach.at_from_node) cutbacks.from = approach.cutback;
        else cutbacks.to = approach.cutback;
        for (const auto lod : {CorridorRenderLod::Near,CorridorRenderLod::Medium}) {
            const auto segment = build_road_segment_mesh(source,*source.find_segment(approach.segment_id),
                nullptr,nullptr,&station,lod,&cutbacks);
            require(std::any_of(segment.vertices.begin(),segment.vertices.end(),[&](const auto& v) {
                return is_sidewalk(v) && (v.road_flags & surface_bits) == finish;
            }),"sidewalk ribbon dropped the authored finish");
        }
        require(std::any_of(junction.mesh.vertices.begin(),junction.mesh.vertices.end(),[&](const auto& v) {
            return is_sidewalk(v) && (v.road_flags & surface_bits) == finish &&
                std::abs(v.position[0]-approach.cutback.clockwise_edge.x) < .001 &&
                std::abs(v.position[2]-approach.cutback.clockwise_edge.y) < .001;
        }),"junction mouth does not carry its incoming sidewalk finish");
    }
}

transport::RoadNetworkSource grid(std::uint64_t seed, bool mixed,
    const terrain::TerrainHeightfield* field = nullptr) {
    transport::RoadNetworkSource source;
    const auto node = [](unsigned x, unsigned z) { return 1U + z * 7U + x; };
    for (unsigned z = 0; z <= 10; ++z)
        for (unsigned x = 0; x <= 6; ++x)
            require(source.add_node({node(x,z), {double(x)*64.-192., double(z)*64.-320.}, {}}), "grid node");
    transport::RoadSegmentId next = 1;
    const auto add = [&](unsigned from, unsigned to) {
        transport::RoadSourceSegment segment{next++, from, to, transport::RoadProfile::Local};
        if (mixed) {
            segment.profile = static_cast<transport::RoadProfile>((segment.id + seed) % 4);
            if ((segment.id + seed) % 7 == 0) {
                const auto a = source.find_node(from)->position, b = source.find_node(to)->position;
                const double bend = double((segment.id ^ seed) % 13) + 3.;
                segment.curve = transport::RoadCubicBezier{{a.x,a.y},
                    {a.x+(b.x-a.x)/3.+bend,a.y+(b.y-a.y)/3.-bend},
                    {a.x+(b.x-a.x)*2./3.-bend,a.y+(b.y-a.y)*2./3.+bend},{b.x,b.y}};
            }
        }
        require(source.add_segment(segment), "grid segment");
    };
    for (unsigned z = 0; z <= 10; ++z)
        for (unsigned x = 0; x <= 6; ++x) {
            if (x < 6) add(node(x,z),node(x+1,z));
            if (z < 10) add(node(x,z),node(x,z+1));
        }
    if (mixed) {
        // Ramps, bridge/viaduct decks and tunnel mouths on both sides of zero.
        for (unsigned chain = 0; chain < 4; ++chain) {
            const double z = -256. + chain*160.;
            const auto ground = [&](double x) {
                return field ? double(field->sample_render_height(x,z)) : 0.;
            };
            const double deck = ground(464.) + (chain == 0 ? -18. : (chain == 1 ? 6. : 14.));
            const auto base = 1000U + chain*4;
            for (unsigned point = 0; point < 4; ++point)
                require(source.add_node({base+point, {320.+point*96.,z}, {}}), "structure node");
            for (unsigned part = 0; part < 3; ++part) {
                transport::RoadSourceSegment segment{next++, base+part, base+part+1,
                    chain % 2 ? transport::RoadProfile::Arterial : transport::RoadProfile::Local};
                segment.elevation_mode = transport::RoadElevationMode::Fixed;
                segment.grade = transport::RoadGrade::GradeSeparated;
                segment.linear_vertical_profile = true;
                segment.fixed_elevation = part == 0 ? ground(320.) : deck;
                segment.fixed_elevation_end = part == 2 ? ground(608.) : deck;
                require(source.add_segment(segment), "structure segment");
            }
        }
    }
    return source;
}

template<class T> void equal_bits(const T& a, const T& b, const char* name) {
    static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
    if (std::memcmp(&a,&b,sizeof(T)) != 0) throw std::runtime_error(std::string("different ")+name);
}
template<class T, std::size_t N> void equal_bits(const std::array<T,N>& a,
    const std::array<T,N>& b, const char* name) {
    for (std::size_t i = 0; i < N; ++i) equal_bits(a[i],b[i],name);
}
template<class T> void equal_vector(const std::vector<T>& a, const std::vector<T>& b, const char* name) {
    static_assert(std::is_trivially_copyable_v<T>);
    require(a.size() == b.size(), name);
    if (!a.empty() && std::memcmp(a.data(),b.data(),a.size()*sizeof(T)) != 0)
        throw std::runtime_error(std::string("different ")+name);
}

#define FIELD(name) equal_bits(a.name,b.name,#name)
void equal_presentation(const graphics::RoadRenderMesh::PresentationMetrics& a,
    const graphics::RoadRenderMesh::PresentationMetrics& b) {
    FIELD(road_class); FIELD(vehicle_lane_count); FIELD(has_median); FIELD(has_shoulders);
    FIELD(total_width); FIELD(vehicle_width); FIELD(median_width); FIELD(shoulder_width);
    FIELD(render_band_count); FIELD(lane_marking_band_count); FIELD(element_boundary_band_count);
    FIELD(geometry_vertices); FIELD(geometry_indices);
}
void equal_mesh(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    // These two vertex records have no padding. Other structs are compared field by field.
    static_assert(sizeof(graphics::RoadRenderVertex) == 9*sizeof(float)+4*sizeof(std::uint32_t));
    static_assert(sizeof(graphics::RigidHeightGroup) == 2*sizeof(std::uint32_t)+sizeof(float));
    equal_vector(a.vertices,b.vertices,"vertices");
    equal_vector(a.indices,b.indices,"indices");
    equal_vector(a.structural_values,b.structural_values,"mesh structural values");
    equal_vector(a.rigid_height_groups,b.rigid_height_groups,"rigid height groups");
    require(a.utility_anchors.size() == b.utility_anchors.size(), "utility anchors");
    for (std::size_t i = 0; i < a.utility_anchors.size(); ++i) {
        const auto& left = a.utility_anchors[i];
        const auto& right = b.utility_anchors[i];
        equal_bits(left.node_id,right.node_id,"anchor node");
        equal_bits(left.position.x,right.position.x,"anchor x");
        equal_bits(left.position.y,right.position.y,"anchor y");
        equal_bits(left.normal.x,right.normal.x,"anchor normal x");
        equal_bits(left.normal.y,right.normal.y,"anchor normal y");
        equal_bits(left.height,right.height,"anchor height");
        equal_bits(left.scale,right.scale,"anchor scale");
        require(left.road_corridor.size() == right.road_corridor.size(),"anchor corridor size");
        for (std::size_t j = 0; j < left.road_corridor.size(); ++j)
            for (std::size_t k = 0; k < 4; ++k) {
                equal_bits(left.road_corridor[j][k].x,right.road_corridor[j][k].x,"corridor x");
                equal_bits(left.road_corridor[j][k].y,right.road_corridor[j][k].y,"corridor y");
            }
    }
    FIELD(bridge_deck_vertices); FIELD(pier_count); FIELD(cantilever_pier_count); FIELD(portal_pier_count);
    FIELD(tunnel_portal_count); FIELD(guardrail_sections); FIELD(fence_sections); FIELD(streetlight_count);
    FIELD(speed_sign_count); FIELD(traffic_signal_count); FIELD(pedestrian_signal_count);
    FIELD(bollard_count); FIELD(hydrant_count); FIELD(rail_cut_slope_sections); FIELD(rail_fill_slope_sections);
    FIELD(rail_retaining_wall_sections); FIELD(rail_drainage_sections); FIELD(curve_mirror_count);
    FIELD(roadside_marking_count); FIELD(utility_pole_count); FIELD(utility_wire_span_count);
    FIELD(covered_gutter_sections); FIELD(ground_equipment_count); FIELD(cut_slope_sections);
    FIELD(fill_slope_sections); FIELD(retaining_wall_sections); FIELD(drainage_sections);
    equal_presentation(a.presentation_metrics,b.presentation_metrics);
}
void equal_metrics(const graphics::RoadPagedRenderMetrics& a, const graphics::RoadPagedRenderMetrics& b) {
    // Wall-clock measurements intentionally differ; compare every data metric bit for bit.
    FIELD(segments); FIELD(pages); FIELD(vertices); FIELD(indices); FIELD(draw_calls); FIELD(dirty_segments);
    FIELD(junctions); FIELD(dirty_nodes); FIELD(rebuilt_pages); FIELD(geometry_upload_bytes);
    FIELD(traffic_upload_bytes); FIELD(changed_traffic_segments); FIELD(dirty_traffic_pages);
    FIELD(used_bytes); FIELD(allocated_bytes); FIELD(wasted_bytes); FIELD(fragmentation_percent);
    FIELD(bridge_deck_vertices); FIELD(pier_count); FIELD(tunnel_portal_count); FIELD(guardrail_sections);
    FIELD(fence_sections); FIELD(streetlight_count); FIELD(speed_sign_count); FIELD(traffic_signal_count);
    FIELD(pedestrian_signal_count); FIELD(bollard_count); FIELD(hydrant_count); FIELD(curve_mirror_count);
    FIELD(roadside_marking_count); FIELD(utility_pole_count); FIELD(utility_wire_span_count);
    FIELD(covered_gutter_sections); FIELD(ground_equipment_count); FIELD(cut_slope_sections);
    FIELD(fill_slope_sections); FIELD(retaining_wall_sections); FIELD(drainage_sections);
    FIELD(hierarchy_segments); FIELD(hierarchy_vertices);
}
void equal_page(const graphics::RoadRenderPage& a, const graphics::RoadRenderPage& b,
    bool check_revisions = true) {
    FIELD(id.x); FIELD(id.y);
    FIELD(bounds.minimum_x); FIELD(bounds.minimum_y); FIELD(bounds.maximum_x); FIELD(bounds.maximum_y);
    equal_mesh(a.mesh,b.mesh);
    equal_vector(a.traffic_values,b.traffic_values,"page traffic values");
    equal_vector(a.structural_values,b.structural_values,"page structural values");
    FIELD(segment_count); FIELD(junction_count); FIELD(allocated_bytes);
    if (check_revisions) { FIELD(geometry_revision); FIELD(traffic_revision); }
}
#undef FIELD

void equal_cache(const graphics::RoadRenderPageCache& a, const graphics::RoadRenderPageCache& b) {
    require(a.pages().size() == b.pages().size(),"page count");
    for (std::size_t i = 0; i < a.pages().size(); ++i) equal_page(*a.pages()[i],*b.pages()[i]);
    equal_metrics(a.metrics(),b.metrics());
}

void retained_geometry() {
    using namespace graphics;
    transport::RoadNetworkSource source;
    require(source.add_node({1U,{0,0},{}}) && source.add_node({2U,{64,0},{}}) &&
        source.add_node({3U,{64,64},{}}),"retained fixture nodes");
    require(source.add_segment({1U,1U,2U,transport::RoadProfile::Arterial}),"retained fixture road");
    RoadRenderPageCache base(32.), near_cache(32.), medium_cache(32.);
    (void)base.set_detail_level(CorridorRenderLod::Far);
    (void)medium_cache.set_detail_level(CorridorRenderLod::Medium);
    near_cache.compact_retained_geometry();
    medium_cache.compact_retained_geometry();
    const std::array accesses{RoadDrivewayAccess{1U,{24.,0.},4.}};
    const std::array flow{transport::RoadSegmentTrafficStats{
        .segment_id=1U,.direction_a_flow=8.0,.direction_b_flow=25.0,.combined_vc=1.2}};
    const auto verify = [&](const RoadRenderPageCache& candidate, CorridorRenderLod lod,
                            bool traffic, bool snow, std::optional<transport::RoadSegmentId> selected) {
        RoadRenderPageCache reference(32.);
        (void)reference.set_detail_level(lod);
        reference.set_driveway_accesses(accesses);
        reference.mark_all_dirty(source);
        reference.rebuild_geometry(source, nullptr, 1U);
        reference.set_traffic_visible(traffic,snow);
        reference.update_traffic(flow);
        reference.set_selected(selected);
        require(reference.pages().size() == candidate.pages().size(),"retained geometry page count");
        for (std::size_t i=0; i<candidate.pages().size(); ++i) {
            auto decoded = *candidate.pages()[i];
            decoded.geometry.decode(decoded.mesh);
            equal_page(*reference.pages()[i],decoded,false);
        }
    };
    const auto publish = [&](bool traffic, bool snow,
                             std::optional<transport::RoadSegmentId> selected) {
        base.set_driveway_accesses(accesses);
        for (auto* cache : {&near_cache,&medium_cache}) {
            cache->set_driveway_accesses(accesses);
            base.copy_pending_geometry_to(*cache);
            cache->rebuild_geometry(source, nullptr, 1U);
            cache->set_traffic_visible(traffic,snow);
            cache->update_traffic(flow);
            cache->set_selected(selected);
        }
        base.rebuild_geometry(source, nullptr, 1U);
        verify(near_cache,CorridorRenderLod::Near,traffic,snow,selected);
        verify(medium_cache,CorridorRenderLod::Medium,traffic,snow,selected);
    };

    base.mark_created(1U);
    publish(false,true,1U);
#if defined(_WIN32)
    require(std::any_of(near_cache.pages().begin(),near_cache.pages().end(),
        [](const auto* page) { return !page->geometry.bytes.empty(); }), "near road geometry must be compacted");
#endif
    require(source.add_segment({2U,2U,3U,transport::RoadProfile::Collector}),"add retained road");
    require(source.update_segment_profile(1U,transport::RoadProfile::Collector),"edit retained road");
    base.mark_created(2U);
    base.mark_modified(1U);
    publish(true,false,std::nullopt);
    require(source.remove_segment(2U),"remove retained road");
    base.mark_removed(2U);
    publish(false,true,std::nullopt);
    require(source.remove_segment(1U),"remove final road");
    base.mark_removed(1U);
    publish(false,false,std::nullopt);
    require(near_cache.pages().empty() && medium_cache.pages().empty(),"remove every retained page");
}

void equivalence() {
    const auto hardware = std::max(1U,std::thread::hardware_concurrency());
    const std::array worker_counts{1U,2U,4U,hardware,0U};
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
        const auto seed = std::array<std::uint64_t,4>{0,17,81,0x8f31}[scenario];
        terrain::TerrainConfig config;
        config.fixture = scenario > 1 ? terrain::TerrainFixture::Rolling : terrain::TerrainFixture::Flat;
        config.seed = seed;
        config.amplitude = 3.;
        config.water_level = -100.;
        terrain::TerrainHeightfield field(config);
        field.update_residency(0.,0.,2);
        for (const auto workers : worker_counts) {
            auto source = grid(seed,scenario != 0,&field);
            const double page_size = scenario == 2 ? 128. : (scenario == 3 ? 32. : 64.);
            graphics::RoadRenderPageCache serial(page_size), parallel(page_size);
            serial.set_terrain(&field);
            parallel.set_terrain(&field);
            serial.mark_all_dirty(source);
            parallel.mark_all_dirty(source);
            unsigned rebuilds = 0;
            const auto rebuild = [&](bool small_update = false) {
                serial.rebuild_geometry(source,nullptr,1);
                graphics::RoadGeometryBuildProfile profile;
                parallel.rebuild_geometry(source,rebuilds == 0 || small_update ? &profile : nullptr,workers);
                if (rebuilds++ == 0 && workers != 1 && hardware > 1) {
                    require(profile.mesh_workers > 1,"parallel mesh path was not exercised");
                    require(profile.page_workers > 1,"parallel page path was not exercised");
                }
                if (small_update) {
                    require(profile.mesh_workers == 1,"small mesh update must stay serial");
                    require(profile.page_workers == 1,"small page update must stay serial");
                }
                equal_cache(serial,parallel);
            };
            rebuild();
            if (scenario != 0) {
                require(serial.metrics().pier_count > 0,"fixture must exercise bridge/viaduct supports");
                require(serial.metrics().tunnel_portal_count > 0,"fixture must exercise tunnel portals");
            }
            // No-op, then traffic and selection: geometry rebuilds must retain the streams.
            const auto stable_pages = parallel.pages();
            const auto stable_junctions = parallel.metrics().junctions;
            rebuild(true);
            require(parallel.pages().data() == stable_pages.data() &&
                parallel.pages().size() == stable_pages.size(), "no-op retains published page views");
            require(parallel.metrics().dirty_nodes == 0U && parallel.metrics().rebuilt_pages == 0U &&
                stable_junctions > 0U && parallel.metrics().junctions == stable_junctions,
                "no-op keeps cached junction counts without dirty nodes");
            std::vector<transport::RoadSegmentTrafficStats> traffic;
            for (const auto& segment : source.segments()) {
                transport::RoadSegmentTrafficStats value;
                value.segment_id = segment.id;
                value.combined_vc = double(segment.id % 9)*.25;
                traffic.push_back(value);
            }
            serial.set_traffic_visible(true);
            parallel.set_traffic_visible(true);
            serial.update_traffic(traffic);
            parallel.update_traffic(traffic);
            serial.set_selected(5);
            parallel.set_selected(5);
            equal_cache(serial,parallel);
            // A few dirty segments take the serial path, including affected neighbours.
            require(source.update_segment_profile(5,transport::RoadProfile::Arterial),"profile edit");
            serial.mark_modified(5);
            parallel.mark_modified(5);
            rebuild(true);
            // Many dirty segments, retained traffic, shared utility endpoints and driveway inputs.
            const std::array accesses{graphics::RoadDrivewayAccess{3,{-96.,-317.5},4.}};
            serial.set_driveway_accesses(accesses);
            parallel.set_driveway_accesses(accesses);
            serial.mark_all_dirty(source);
            parallel.mark_all_dirty(source);
            rebuild();
            serial.set_detail_focus(std::array<double,3>{0.,0.,96.});
            parallel.set_detail_focus(std::array<double,3>{0.,0.,96.});
            rebuild();
            const std::array<double,3> moved_focus{-110.,-270.,140.};
            serial.set_detail_focus(moved_focus);
            serial.rebuild_geometry(source, nullptr, 1);
            const auto focus_page_views = parallel.pages();
            std::size_t focus_batches = 0;
            while (parallel.advance_detail_focus(moved_focus, 3U)) {
                const auto& update = parallel.rebuild_geometry(source, nullptr, workers);
                require(update.dirty_segments <= 3U, "camera focus rebuild must respect its segment budget");
                require(update.dirty_nodes == 0U && parallel.pages().data() == focus_page_views.data() &&
                    parallel.pages().size() == focus_page_views.size(),
                    "camera focus preserves page membership and junctions");
                require(++focus_batches <= source.segments().size(), "camera focus must drain");
            }
            require(focus_batches > 1U, "camera focus fixture must exercise multiple frames");
            require(serial.pages().size() == parallel.pages().size(), "focus page count");
            for (std::size_t i = 0; i < serial.pages().size(); ++i)
                equal_page(*serial.pages()[i], *parallel.pages()[i], false);
            // The focused LOD path must preserve Far pages across camera zoom.
            const auto focused = std::array<double,3>{-110., -270., 80.};
            const auto unlimited = std::numeric_limits<std::size_t>::max();
            graphics::RoadRenderPageCache focused_reference(page_size);
            focused_reference.set_terrain(&field);
            focused_reference.advance_detail_focus(source, focused, graphics::CorridorRenderLod::Far, 0U, 0U);
            focused_reference.mark_all_dirty(source);
            focused_reference.rebuild_geometry(source, nullptr, 1U);
            const auto* distant_page = (*focused_reference.pages().rbegin());
            const auto distant_revision = distant_page->geometry_revision;
            std::size_t zoom_batches = 0;
            while (focused_reference.advance_detail_focus(source, focused, graphics::CorridorRenderLod::Near, 3U, 2U)) {
                const auto& update = focused_reference.rebuild_geometry(source, nullptr, workers);
                require(update.dirty_nodes <= 2U && update.dirty_segments < source.segments().size(),
                    "focused zoom rebuilds a limited set of segments and junctions");
                require(!focused_reference.page_membership_changed() &&
                    focused_reference.rebuilt_pages().size() == update.rebuilt_pages &&
                    std::find(focused_reference.rebuilt_pages().begin(), focused_reference.rebuilt_pages().end(),
                        distant_page) == focused_reference.rebuilt_pages().end(),
                    "focused zoom publishes only rebuilt pages");
                require(++zoom_batches < source.segments().size(), "focused zoom must drain");
            }
            require(zoom_batches > 1U && distant_page->geometry_revision == distant_revision,
                "focused zoom keeps off-focus Far geometry resident");
            graphics::RoadRenderPageCache focused_fresh(page_size);
            focused_fresh.set_terrain(&field);
            focused_fresh.advance_detail_focus(source, focused, graphics::CorridorRenderLod::Near, unlimited, unlimited);
            focused_fresh.mark_all_dirty(source);
            focused_fresh.rebuild_geometry(source, nullptr, 1U);
            require(focused_fresh.pages().size() == focused_reference.pages().size(), "focused zoom page count");
            for (std::size_t i = 0; i < focused_fresh.pages().size(); ++i)
                equal_page(*focused_fresh.pages()[i], *focused_reference.pages()[i], false);
            // Refresh the reference cache to match the same publication
            // sequence for subsequent revision-equivalence checks.
            serial = graphics::RoadRenderPageCache(page_size);
            parallel = graphics::RoadRenderPageCache(page_size);
            serial.set_terrain(&field);
            parallel.set_terrain(&field);
            serial.set_detail_focus(moved_focus);
            parallel.set_detail_focus(moved_focus);
            serial.set_driveway_accesses(accesses);
            parallel.set_driveway_accesses(accesses);
            serial.mark_all_dirty(source);
            parallel.mark_all_dirty(source);
            rebuild();
            // A second update moves owners across page boundaries and replaces old page bounds.
            auto state = source.capture_persistent_state();
            for (auto& node : state.nodes) { node.position.x += 131.; node.position.y -= 67.; }
            for (auto& segment : state.segments) {
                for (auto& point : segment.geometry) { point.x += 131.; point.y -= 67.; }
                if (segment.curve) for (auto* point : {&segment.curve->p0,&segment.curve->p1,
                    &segment.curve->p2,&segment.curve->p3}) { point->x += 131.; point->y -= 67.; }
            }
            require(source.restore_persistent_state(state),"move source");
            serial.mark_all_dirty(source);
            parallel.mark_all_dirty(source);
            rebuild();
            // Removal dirties neighbours and wire owners; an all-empty cache must also agree.
            std::vector<transport::RoadSegmentId> ids;
            for (const auto& segment : source.segments()) ids.push_back(segment.id);
            for (std::size_t i = 0; i < ids.size(); i += 3) {
                require(source.remove_segment(ids[i]),"remove segment");
                serial.mark_removed(ids[i]); parallel.mark_removed(ids[i]);
            }
            rebuild();
            for (const auto id : ids) if (source.find_segment(id)) {
                require(source.remove_segment(id),"remove remaining segment");
                serial.mark_removed(id); parallel.mark_removed(id);
            }
            rebuild();
            require(serial.pages().empty(),"empty source pages");
            std::cout << "bit equality: seed=" << seed << " workers=" << workers << '\n';
        }
    }
}

void benchmark(std::size_t workers, double page_size) {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.;
    terrain::TerrainHeightfield field(config);
    field.update_residency(0.,0.,2);
    const auto source = grid(0, false);
    for (unsigned repeat = 0; repeat < 5; ++repeat) {
        graphics::RoadRenderPageCache cache(page_size);
        cache.set_terrain(&field);
        cache.mark_all_dirty(source);
        graphics::RoadGeometryBuildProfile profile;
        const auto& metrics = cache.rebuild_geometry(source, &profile, workers);
        std::array<double, static_cast<std::size_t>(graphics::RoadMeshBuildStage::Count)> stages{};
        double slowest = 0.;
        for (const auto& segment : profile.segments) {
            const auto total = std::accumulate(segment.stage_ms.begin(),segment.stage_ms.end(),0.);
            slowest = std::max(slowest,total);
            for (std::size_t i = 0; i < stages.size(); ++i) stages[i] += segment.stage_ms[i];
        }
        std::cout << std::fixed << std::setprecision(3) << "repeat=" << repeat
            << " segments=" << metrics.segments << " pages=" << metrics.pages << " page_size=" << page_size
            << " total_ms=" << metrics.total_update_ms << " junction_ms=" << profile.junction_ms
            << " segment_ms=" << metrics.segment_mesh_ms << " page_ms=" << metrics.page_rebuild_ms
            << " mesh_workers=" << profile.mesh_workers << " page_workers=" << profile.page_workers
            << " segment_page_jobs=" << profile.segment_page_jobs
            << " preparation_ms=" << profile.preparation_ms << " commit_ms=" << profile.commit_ms
            << " publication_ms=" << profile.publication_ms
            << " segment_mean_ms=" << std::accumulate(stages.begin(),stages.end(),0.)/profile.segments.size()
            << " segment_max_ms=" << slowest << " upload_bytes=" << metrics.geometry_upload_bytes;
        constexpr std::array names{"centerline", "elevation_structure", "cross_section", "surface_mesh",
            "furniture_mesh", "structures_mesh", "earthworks_mesh", "finalize"};
        for (std::size_t i = 0; i < names.size(); ++i) std::cout << ' ' << names[i] << "_ms=" << stages[i];
        std::cout << '\n';
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--benchmark")
            benchmark(argc > 2 ? std::stoul(argv[2]) : 0, argc > 3 ? std::stod(argv[3]) : 32.);
        else {
            retained_pan_ownership();
            material_finishes();
            retained_geometry();
            equivalence();
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
