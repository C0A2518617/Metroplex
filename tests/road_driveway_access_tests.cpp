#include "engine/graphics/road_render.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
using namespace metroplex;

// Inspect the rendered triangles, not just the sampled vertices: an intact
// original sidewalk underneath a replacement ramp must fail this check.
std::vector<double> sidewalk_heights(const graphics::RoadRenderMesh& mesh, double x, double z) {
    std::vector<double> result;
    for (std::size_t i = 0; i+2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i+1]];
        const auto& c = mesh.vertices[mesh.indices[i+2]];
        const auto element = (a.road_flags >> graphics::road_render_element_shift)&0xffU;
        if (element != static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) ||
            (a.road_flags & (graphics::RoadRenderCurbFace | graphics::RoadRenderElementBoundary |
                graphics::RoadRenderRoadsideProp)) != 0) continue;
        const double dx = b.position[0]-a.position[0], dz = b.position[2]-a.position[2];
        const double ex = c.position[0]-a.position[0], ez = c.position[2]-a.position[2];
        const double denominator = dx*ez-dz*ex;
        if (std::abs(denominator) < 1e-8) continue;
        const double px = x-a.position[0], pz = z-a.position[2];
        const double u = (px*ez-pz*ex)/denominator;
        const double v = (dx*pz-dz*px)/denominator;
        if (u < -1e-6 || v < -1e-6 || u+v > 1.000001) continue;
        result.push_back(a.position[1]+u*(b.position[1]-a.position[1])+v*(c.position[1]-a.position[1]));
    }
    return result;
}

bool height_matches(const graphics::RoadRenderMesh& mesh, double x, double z, double expected) {
    const auto values = sidewalk_heights(mesh, x, z);
    return !values.empty() && std::all_of(values.begin(), values.end(), [=](double y) {
        return std::abs(y-expected) < 1e-5;
    });
}

bool curb_is_sidewalk(const graphics::RoadRenderVertex& vertex) {
    return (vertex.road_flags & graphics::RoadRenderCurbFace) != 0 &&
        ((vertex.road_flags >> graphics::road_render_element_shift)&0xffU) ==
            static_cast<unsigned>(corridor::CorridorElementType::Sidewalk);
}

std::vector<std::array<float,3>> lane_positions(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::array<float,3>> result;
    for (const auto& vertex : mesh.vertices) {
        if ((vertex.road_flags & graphics::RoadRenderCorridorBand) == 0 ||
            ((vertex.road_flags >> graphics::road_render_element_shift)&0xffU) !=
                static_cast<unsigned>(corridor::CorridorElementType::VehicleLane) ||
            (vertex.road_flags & (graphics::RoadRenderRoadsideProp | graphics::RoadRenderLaneMarking)) != 0) continue;
        result.push_back({vertex.position[0],vertex.position[1],vertex.position[2]});
    }
    return result;
}

bool curve_edges_unchanged(const graphics::RoadRenderMesh& original, const graphics::RoadRenderMesh& lowered) {
    std::vector<std::array<float,4>> original_edges;
    for (std::size_t i = 0; i+2 < original.indices.size(); i += 3) {
        for (std::size_t edge = 0; edge < 3; ++edge) {
            const auto& a = original.vertices[original.indices[i+edge]];
            const auto& b = original.vertices[original.indices[i+(edge+1)%3]];
            if (!curb_is_sidewalk(a) || !curb_is_sidewalk(b) ||
                std::abs(a.position[1]-b.position[1]) > 1e-5F) continue;
            original_edges.push_back({a.position[0],a.position[2],b.position[0],b.position[2]});
        }
    }
    if (original_edges.empty()) return false;
    bool saw_lowered = false;
    for (const auto& vertex : lowered.vertices) {
        if (!curb_is_sidewalk(vertex)) continue;
        if (std::abs(vertex.position[1]-(graphics::road_surface_render_offset+.02)) < 1e-5)
            saw_lowered = true;
        double nearest = 1e30;
        for (const auto& edge : original_edges) {
            const double dx = edge[2]-edge[0], dz = edge[3]-edge[1];
            const double squared = dx*dx+dz*dz;
            if (squared < 1e-12) continue;
            const double px = vertex.position[0]-edge[0], pz = vertex.position[2]-edge[1];
            const double ratio = std::clamp((px*dx+pz*dz)/squared,0.0,1.0);
            nearest = std::min(nearest,std::hypot(px-ratio*dx,pz-ratio*dz));
        }
        if (nearest > .0001) return false;
    }
    return saw_lowered && lane_positions(original) == lane_positions(lowered);
}
}

int main() {
    using namespace metroplex;
    transport::RoadNetworkSource source;
    if (!source.add_node({1U, {0,0}, {}}) || !source.add_node({2U, {100,0}, {}}) ||
        !source.add_segment({1U, 1U, 2U, transport::RoadProfile::Local})) return 1;
    const auto& runtime = transport::road_corridor_type(transport::RoadProfile::Local);
    const double normal_y = graphics::road_surface_render_offset +
        graphics::road_sidewalk_render_height(runtime.total_width);
    const double low_y = graphics::road_surface_render_offset+.02;
    const std::array accesses{graphics::RoadDrivewayAccess{1U, {50.0, runtime.right_extent}, 4.0}};
    for (auto lod : {graphics::CorridorRenderLod::Near, graphics::CorridorRenderLod::Medium}) {
        const auto mesh = graphics::build_road_segment_mesh(source, source.segments().front(),
            nullptr, nullptr, nullptr, lod, nullptr, accesses);
        if (!height_matches(mesh, 50.2, 2.9, low_y) ||
            !height_matches(mesh, 50.2, -2.9, normal_y) ||
            !height_matches(mesh, 46.0, 2.9, normal_y) ||
            !height_matches(mesh, 47.675, 2.9, (normal_y+low_y)*.5)) {
            std::cerr << "Driveway must replace only its own sidewalk opening with a continuous ramp\n";
            return 2;
        }
        for (const auto& vertex : mesh.vertices) {
            if ((vertex.road_flags & graphics::RoadRenderCurbFace) != 0 &&
                vertex.position[0] > 47.99 && vertex.position[0] < 52.01 &&
                vertex.position[2] > 2.0 && vertex.position[1] > low_y+1e-5) {
                std::cerr << "A full-height curb still crosses the driveway\n";
                return 3;
            }
        }
    }
    graphics::RoadRenderPageCache cache;
    cache.set_driveway_accesses(accesses);
    cache.mark_all_dirty(source);
    cache.rebuild_geometry(source);
    if (cache.pages().empty() || !height_matches(cache.pages().front()->mesh, 50.2, 2.9, low_y)) return 4;
    cache.set_driveway_accesses(accesses);
    if (cache.rebuild_geometry(source).dirty_segments != 0) return 5;
    cache.set_driveway_accesses({});
    if (cache.rebuild_geometry(source).dirty_segments != 1 ||
        !height_matches(cache.pages().front()->mesh, 50.2, 2.9, normal_y)) return 6;
    // Reversing a source segment must leave the entrance on the same world side.
    source.remove_segment(1U);
    source.add_segment({1U, 2U, 1U, transport::RoadProfile::Local});
    const auto reversed = graphics::build_road_segment_mesh(source, source.segments().front(),
        nullptr, nullptr, nullptr, graphics::CorridorRenderLod::Near, nullptr, accesses);
    if (!height_matches(reversed, 50.2, 2.9, low_y) ||
        !height_matches(reversed, 50.2, -2.9, normal_y)) return 7;
    // Corner and junction areas are public crossings, never private driveways.
    const std::array corner{graphics::RoadDrivewayAccess{1U, {1.0, runtime.right_extent}, 4.0}};
    const auto uncut = graphics::build_road_segment_mesh(source, source.segments().front(),
        nullptr, nullptr, nullptr, graphics::CorridorRenderLod::Near, nullptr, corner);
    if (!height_matches(uncut, 1.2, 2.9, normal_y)) return 8;
    // Inserting ramp samples into a bend must only change its height. If new
    // samples recompute tangent averages, sidewalk XZ edges drift away from
    // the unchanged carriageway and introduce cracks along the curb.
    transport::RoadNetworkSource curve_source;
    curve_source.add_node({1U,{0,0},{}});
    curve_source.add_node({2U,{100,25},{}});
    transport::RoadSourceSegment curve_segment{1U,1U,2U,transport::RoadProfile::Local};
    curve_segment.curve = transport::RoadCubicBezier{{0,0},{30,0},{70,25},{100,25}};
    curve_source.add_segment(curve_segment);
    const double tangent_length = std::hypot(105.0,37.5);
    const std::array curved_access{graphics::RoadDrivewayAccess{1U,
        {50.0-37.5/tangent_length*runtime.right_extent,
            12.5+105.0/tangent_length*runtime.right_extent},4.0}};
    for (auto lod : {graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium}) {
        const auto original = graphics::build_road_segment_mesh(curve_source,curve_segment,
            nullptr,nullptr,nullptr,lod);
        const auto lowered = graphics::build_road_segment_mesh(curve_source,curve_segment,
            nullptr,nullptr,nullptr,lod,nullptr,curved_access);
        if (!curve_edges_unchanged(original,lowered)) {
            std::cerr << "Driveway sample insertion moved the curved curb or vehicle lanes in XZ\n";
            return 9;
        }
    }
    std::cout << "Driveway ramps preserve road lanes, opposite sidewalks and cache invalidation\n";
    return 0;
}
