#pragma once

#include "engine/graphics/road_render.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

// Render-only snapshot: authoritative damage and save data stay in the game.
// x/z are the footprint centre, y is the foundation altitude, dimensions metres.
struct BuildingVisualEvent {
    std::uint64_t building_id = 0;
    float x = 0, y = 0, z = 0;
    float width = 8, depth = 8, height = 8;
    float fire_intensity = 0;
    float burn_amount = 0;
    // Optional exact surface positions: six roof/eave anchors, two facades.
    // Producers transform these from the same authored mesh as the building.
    std::array<std::array<float,3>,8> surface_sources{};
    std::uint8_t surface_source_count = 0;
    bool operator==(const BuildingVisualEvent&) const = default;
};

struct BuildingFireSurfaceSources {
    std::array<std::array<float,3>,8> points{};
    std::uint8_t count = 0;
};

// Once per authored template, project sample rays onto its actual triangles.
// This follows pitched roofs and recessed walls rather than a tallest-vertex
// box (which can include antennas and make every flame float above the roof).
inline BuildingFireSurfaceSources building_fire_surface_sources(const RoadRenderMesh& mesh) {
    BuildingFireSurfaceSources result;
    if(mesh.vertices.empty() || mesh.indices.size()<3) return result;
    std::array<float,3> lo{INFINITY,INFINITY,INFINITY}, hi{-INFINITY,-INFINITY,-INFINITY};
    for(const auto& vertex:mesh.vertices)
        for(unsigned axis=0;axis<3;++axis) {
            if(!std::isfinite(vertex.position[axis])) return result;
            lo[axis]=std::min(lo[axis],vertex.position[axis]);
            hi[axis]=std::max(hi[axis],vertex.position[axis]);
        }
    const auto intersect = [&](unsigned ray_axis,float u,float v,bool highest,float& hit) {
        const unsigned a=(ray_axis+1)%3,b=(ray_axis+2)%3;
        bool found=false;hit=highest ? -INFINITY : INFINITY;
        for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
            if(mesh.indices[i]>=mesh.vertices.size() || mesh.indices[i+1]>=mesh.vertices.size() ||
                mesh.indices[i+2]>=mesh.vertices.size()) continue;
            const auto* p=mesh.vertices[mesh.indices[i]].position;
            const auto* q=mesh.vertices[mesh.indices[i+1]].position;
            const auto* r=mesh.vertices[mesh.indices[i+2]].position;
            const float denominator=(q[a]-p[a])*(r[b]-p[b])-(q[b]-p[b])*(r[a]-p[a]);
            if(std::abs(denominator)<1.e-7F) continue;
            const float w1=((u-p[a])*(r[b]-p[b])-(v-p[b])*(r[a]-p[a]))/denominator;
            const float w2=((q[a]-p[a])*(v-p[b])-(q[b]-p[b])*(u-p[a]))/denominator;
            if(w1<-.0001F || w2<-.0001F || w1+w2>1.0001F) continue;
            const float value=p[ray_axis]+w1*(q[ray_axis]-p[ray_axis])+w2*(r[ray_axis]-p[ray_axis]);
            hit=highest ? std::max(hit,value) : std::min(hit,value);found=true;
        }
        return found;
    };
    const float cx=(lo[0]+hi[0])*.5F,cz=(lo[2]+hi[2])*.5F;
    float roof_sum=0;
    for(unsigned k=0;k<6;++k) {
        float x=cx+(float(k%3)-1)*(hi[0]-lo[0])*.27F;
        float z=cz+(k<3 ? -.25F : .25F)*(hi[2]-lo[2]);
        float roof=0;
        // The y-ray's projection axes are z,x, in that order.
        if(!intersect(1,z,x,true,roof)) {
            x=cx;z=cz;
            if(!intersect(1,z,x,true,roof)) return result;
        }
        result.points[k]={x,roof-.015F,z};roof_sum+=roof;
    }
    const float facade_y=lo[1]+(roof_sum/6-lo[1])*.64F;
    float facade_x=lo[0],facade_z=lo[2];
    if(!intersect(0,facade_y,cz,false,facade_x) || !intersect(2,cx,facade_y,false,facade_z))
        return result;
    result.points[6]={facade_x-.015F,facade_y,cz};
    result.points[7]={cx,facade_y,facade_z-.015F};
    result.count=8;
    return result;
}

inline constexpr std::uint32_t building_fire_smoke_marker = 0x46495210U;
inline constexpr std::uint32_t building_fire_flame_marker = 0x46495211U;
inline constexpr std::uint32_t building_fire_ember_marker = 0x46495212U;
inline constexpr std::size_t maximum_building_visual_events = 128;

struct SelectedBuildingVisualEvent {
    BuildingVisualEvent event;
    unsigned lod = 0;
    bool operator==(const SelectedBuildingVisualEvent&) const = default;
};

// Stable emitter geometry is uploaded only when intensity, LOD or location
// changes. Billboard animation and the analytic curl field run in the shader.
inline std::vector<SelectedBuildingVisualEvent> select_building_visual_events(
    std::span<const BuildingVisualEvent> events, const RoadCamera& camera) {
    const auto eye = camera.eye_position();
    struct Candidate { BuildingVisualEvent event; double distance; };
    std::vector<Candidate> candidates;
    candidates.reserve(std::min(events.size(), maximum_building_visual_events));
    const bool bounded_heap = events.size() > maximum_building_visual_events;
    const auto nearer = [](const Candidate& a, const Candidate& b) {
        return a.distance != b.distance ? a.distance < b.distance :
            a.event.building_id < b.event.building_id;
    };
    for (auto event : events) {
        if (!std::isfinite(event.x) || !std::isfinite(event.y) || !std::isfinite(event.z) ||
            !std::isfinite(event.width) || !std::isfinite(event.depth) ||
            !std::isfinite(event.height) || !std::isfinite(event.fire_intensity) ||
            event.fire_intensity <= 0) continue;
        const double dx = event.x - eye[0], dy = event.y + event.height - eye[1],
            dz = event.z - eye[2];
        const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance > 5000) continue;
        event.width = std::clamp(event.width, 1.0F, 250.0F);
        event.depth = std::clamp(event.depth, 1.0F, 250.0F);
        event.height = std::clamp(event.height, 1.0F, 600.0F);
        event.fire_intensity = std::max(1.0F / 32, std::round(
            std::clamp(event.fire_intensity, 0.0F, 1.0F) * 32) / 32);
        event.burn_amount = 0; // Scorching belongs to the actual building surface.
        // Invalid optional template data must use the safe footprint fallback.
        if (event.surface_source_count == 8)
            for (const auto& source : event.surface_sources)
                for (const float coordinate : source)
                    if (!std::isfinite(coordinate)) event.surface_source_count = 0;
        if (event.surface_source_count != 8) {
            event.surface_source_count = 0;
            // NaNs in unused optional data would defeat the renderer's
            // equality cache and force an otherwise identical upload per frame.
            event.surface_sources = {};
        }
        // Retain only the nearest 128 while scanning a large disaster. Heap
        // storage and sort work no longer grow with the number of burning lots.
        if (candidates.size() < maximum_building_visual_events) {
            candidates.push_back({event, distance});
            if (bounded_heap) std::push_heap(candidates.begin(), candidates.end(), nearer);
        } else if (nearer({event, distance}, candidates.front())) {
            std::pop_heap(candidates.begin(), candidates.end(), nearer);
            candidates.back() = {event, distance};
            std::push_heap(candidates.begin(), candidates.end(), nearer);
        }
    }
    std::sort(candidates.begin(), candidates.end(), nearer);
    std::vector<SelectedBuildingVisualEvent> selected;
    selected.reserve(candidates.size());
    // Far-to-near emitter order for the alpha blended pass.
    for (auto it = candidates.rbegin(); it != candidates.rend(); ++it)
        selected.push_back({it->event, it->distance < 300 ? 0U : it->distance < 1200 ? 1U : 2U});
    return selected;
}

inline RoadRenderMesh build_building_visual_event_mesh(std::span<const SelectedBuildingVisualEvent> events) {
    RoadRenderMesh mesh;
    events = events.first(std::min(events.size(), maximum_building_visual_events));
    std::size_t particles = 0;
    for (const auto& selected : events) particles += selected.lod == 0 ? 88 : selected.lod == 1 ? 32 : 8;
    mesh.vertices.reserve(particles * 4);
    mesh.indices.reserve(particles * 6);
    for (const auto& selected : events) {
        const auto& e = selected.event;
        const auto seed = static_cast<std::uint32_t>(e.building_id ^ (e.building_id >> 32U)) * 2654435761U;
        const float span = std::sqrt(e.width * e.depth);
        const float scale = std::clamp(span * .20F, 1.3F, 16.0F);
        const auto hash = [](std::uint32_t value) {
            value ^= value >> 16U; value *= 0x7feb352dU;
            value ^= value >> 15U; value *= 0x846ca68bU;
            return value ^ (value >> 16U);
        };
        const auto random = [&](unsigned key) { return float(hash(seed ^ key) & 65535U) / 65535.0F; };
        // A connected group across the roof, plus facade sources. Exact
        // template intersections remove floating flames on pitched roofs.
        std::array<std::array<float,3>,8> sources{};
        for (unsigned k=0; k<6; ++k)
            sources[k] = {e.x+(float(k%3)-1)*e.width*.27F,
                e.y+e.height*.995F,e.z+(k<3 ? -.25F : .25F)*e.depth};
        sources[6] = {e.x-e.width*.505F,e.y+e.height*.64F,e.z};
        sources[7] = {e.x,e.y+e.height*.64F,e.z-e.depth*.505F};
        if(e.surface_source_count==8)
            sources=e.surface_sources;
        const unsigned anchors=selected.lod==0 ? 6 : selected.lod==1 ? 4 : 2;
        const auto append = [&](std::uint32_t marker, unsigned particle,
            const std::array<float,3>& source, float radius) {
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            // Key by the physical roof anchor, not the compressed LOD slot.
            // Retained sources must not restart/reseed as the camera changes LOD.
            const auto source_index = marker==building_fire_smoke_marker ? (particle%anchors)*6/anchors : particle;
            const auto particle_seed = hash(seed ^ (source_index+1)*0x9e3779b9U ^ marker);
            const float scatter = marker==building_fire_ember_marker ? .10F : 0.0F;
            const float dx = (float(particle_seed&255U)/255-.5F)*scale*scatter;
            const float dz = (float((particle_seed>>8U)&255U)/255-.5F)*scale*scatter;
            for (const auto corner : {std::array<float, 2>{-1,-1}, {1,-1}, {1,1}, {-1,1}}) {
                RoadRenderVertex v{};
                v.position[0] = source[0]+dx; v.position[1] = source[1]; v.position[2] = source[2]+dz;
                v.road_coordinates[0] = corner[0]; v.road_coordinates[1] = corner[1];
                v.color[0] = radius; v.color[1] = e.fire_intensity; v.color[3] = 1;
                if(marker==building_fire_smoke_marker) {
                    v.color[3]=e.height;
                    // One attached wisp and three staggered full-life puffs
                    // per retained source at every LOD. They share trajectory,
                    // lifetime and scale, making a coherent rising column.
                    v.color[2]=particle<anchors ? -1.0F : 0.0F;
                } else if(marker==building_fire_flame_marker)
                    v.color[2]=particle>=6 && particle<12 ? 1.0F : 0.0F;
                v.road_profile = hash(particle_seed ^ 0xa511e9b3U) & 65535U;
                if(marker==building_fire_smoke_marker && particle>=anchors)
                    v.road_profile=(v.road_profile+((particle-anchors)/anchors)*65536U/3U)&65535U;
                v.road_flags = particle_seed;
                v.asset_material = marker;
                mesh.vertices.push_back(v);
            }
            mesh.indices.insert(mesh.indices.end(), {first, first+1, first+2, first, first+2, first+3});
        };
        const unsigned smoke_count = selected.lod == 0 ? 24 : selected.lod == 1 ? 16 : 8;
        for (unsigned p = 0; p < smoke_count; ++p)
            append(building_fire_smoke_marker,p,sources[(p%anchors)*6/anchors],
                scale*(.85F+random((p%anchors)*6/anchors+71)*.30F));
        if (selected.lod < 2)
            for (unsigned p = 0; p < 16; ++p)
                append(building_fire_flame_marker,p,sources[p<12 ? p%6 : 6+p%2],
                    scale*(p<6 ? 1.04F : p<12 ? 1.45F : .92F)*(.82F+random(p+117)*.36F));
        if (selected.lod == 0)
            for (unsigned p = 0; p < 48; ++p)
                append(building_fire_ember_marker,p,sources[p%8],scale);

    }
    return mesh;
}

} // namespace metroplex::graphics
