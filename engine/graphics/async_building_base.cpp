#include <cmath>
#include <ctime>
#include "engine/graphics/cpu_phase_timer.h"
#include "engine/graphics/geometry_checksum.h"
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/building_base_package.h"
#include "world_package_fingerprint.h"
#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/city_detail_tuning.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <cstring>
#include <cstdlib>
#include <limits>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <compressapi.h>
#pragma comment(lib, "Cabinet.lib")
#endif

namespace metroplex::graphics {
BuildingBaseView building_base_view(const RoadCamera& camera, std::uint32_t viewport_height) noexcept {
    BuildingBaseView view;
    if (!viewport_height || !std::isfinite(camera.center_x) || !std::isfinite(camera.center_y) ||
        !std::isfinite(camera.world_height) || camera.world_height <= 0.0 ||
        !std::isfinite(camera.distance) || camera.distance <= 0.0 ||
        !std::isfinite(camera.pitch) || !std::isfinite(camera.yaw) ||
        !std::isfinite(camera.target_height) || !std::isfinite(camera.vertical_fov) ||
        camera.vertical_fov <= .05 || camera.vertical_fov >= 3.0 ||
        std::abs(camera.center_x) > 1e9 || std::abs(camera.center_y) > 1e9) return view;
    view.enabled = true;
    view.camera = camera;
    const auto center = [](double v) { return std::floor(v / 128.0) * 128.0 + 64.0; };
    // Rebuild only when the camera crosses a spatial/zoom band. Round the
    // projection toward more detail and add another guard in the tile test.
    const auto smaller_zoom = [](double v) { return std::pow(2.0, std::floor(std::log2(std::max(1.0,v)) * 4.0) / 4.0); };
    view.camera.center_x = center(camera.center_x);
    view.camera.center_y = center(camera.center_y);
    view.camera.world_height = smaller_zoom(camera.world_height);
    view.camera.distance = smaller_zoom(camera.distance);
    view.camera.yaw = std::round(camera.yaw * 16.0) / 16.0;
    view.camera.pitch = std::round(camera.pitch * 16.0) / 16.0;
    view.camera.target_height = std::round(camera.target_height / 32.0) * 32.0;
    view.camera.vertical_fov = std::max(.05, std::floor(camera.vertical_fov * 64.0) / 64.0);
    view.viewport_height = ((std::min(viewport_height,16384U) + 127U) / 128U) * 128U;
    return view;
}

std::uint64_t building_base_view_revision(const BuildingBaseView& view) noexcept {
    if (!view.enabled) return 0;
    std::uint64_t value = 1469598103934665603ULL;
    const auto mix = [&](std::uint64_t part) { value = (value ^ part) * 1099511628211ULL; };
    for (double part : {view.camera.center_x, view.camera.center_y, view.camera.world_height,
            view.camera.distance, view.camera.yaw, view.camera.pitch, view.camera.target_height,
            view.camera.vertical_fov}) mix(std::bit_cast<std::uint64_t>(part));
    mix(static_cast<std::uint64_t>(view.camera.projection));
    mix(view.viewport_height);
    return value;
}

double current_thread_cpu_ms() noexcept {
#if defined(_WIN32)
    FILETIME created{},exited{},kernel{},user{};
    if(!GetThreadTimes(GetCurrentThread(),&created,&exited,&kernel,&user))return 0;
    const auto ticks=[](FILETIME t){return (static_cast<unsigned long long>(t.dwHighDateTime)<<32U)|t.dwLowDateTime;};
    return static_cast<double>(ticks(kernel)+ticks(user))*.0001;
#else
    timespec time{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&time)!=0)return 0;
    return static_cast<double>(time.tv_sec)*1000.+static_cast<double>(time.tv_nsec)*.000001;
#endif
}

namespace {
std::uint64_t combine(std::uint64_t a, std::uint64_t b) {
    return (a ^ b) * 1099511628211ULL;
}
void accumulate(GrowableBuildingMeshMetrics& a, const GrowableBuildingMeshMetrics& b) {
#define ADD(field) a.field += b.field
    ADD(authored_buildings); ADD(body_vertices); ADD(compact_buildings); ADD(construction_proxies);
    ADD(missing_revisions); ADD(skipped_limits); ADD(unbound); ADD(no_candidate); ADD(skipped_steep_terrain); ADD(dressed_props);
    ADD(solar_panel_props); ADD(roof_fence_props); ADD(emergency_stair_props);
    ADD(facade_cornice_props); ADD(roof_coping_props); ADD(industrial_loading_yard_props);
    ADD(industrial_tank_props); ADD(industrial_stack_props); ADD(industrial_exhaust_props);
    ADD(industrial_activity_light_props); ADD(residential_balcony_props); ADD(commercial_sign_props);
    ADD(localized_sign_props); ADD(office_mullion_props); ADD(industrial_pipe_bridge_props);
#undef ADD
    a.rendered_building_ids.insert(a.rendered_building_ids.end(),
        b.rendered_building_ids.begin(), b.rendered_building_ids.end());
}

BuildingBaseLod tile_lod(const BuildingBaseView& view, BuildingDetailTile coordinate,
    std::span<const building::BuildingEntity* const> members,
    const building::ParcelBuildingSystem& buildings, const assets::GrowableBuildingCatalog& catalog,
    const terrain::TerrainHeightfield& terrain, BuildingBaseLod previous,
    std::unordered_map<const assets::AssetDocument*,double>& asset_heights) {
    if (!view.enabled) return BuildingBaseLod::Compact;
    const auto bounds = coordinate.bounds();
    double largest = 14.0;
    for (const auto* entity : members) {
        const auto* parcel = buildings.find(entity->parcel);
        if (!parcel) continue;
        largest = std::max({largest, parcel->footprint.width, parcel->footprint.depth,
            static_cast<double>(entity->floor_count) * 4.0});
        if (const auto presentation = resolve_presentation_binding(catalog, *entity, *parcel, buildings.asset_binding(entity->id), generated_buildings_only())) {
            const auto* binding = &*presentation;
            if (const auto* asset = catalog.resolve(binding->revision)) {
                auto [entry,inserted]=asset_heights.try_emplace(asset,0.0);
                if (inserted) {
                    for (const auto& object : asset->objects) {
                        const bool rotated=object.rotation_degrees[0]!=0.F || object.rotation_degrees[2]!=0.F;
                        const double half_height=rotated ? .5*std::hypot(static_cast<double>(object.dimensions[0]),
                            static_cast<double>(object.dimensions[1]),static_cast<double>(object.dimensions[2])) :
                            std::abs(static_cast<double>(object.dimensions[1]))*.5;
                        const double array_height=std::abs(static_cast<double>(object.array_spacing[1])) *
                            static_cast<double>(object.array_count[1] ? object.array_count[1]-1U : 0U);
                        entry->second=std::max(entry->second,std::abs(static_cast<double>(object.position[1]))+
                            array_height+half_height);
                    }
                    entry->second=(entry->second*std::max(1.0,std::abs(static_cast<double>(asset->transform.size)))+
                        std::abs(static_cast<double>(asset->transform.ground_offset)))*3.5;
                }
                largest = std::max(largest, entry->second * std::max(1.0, static_cast<double>(binding->scale)));
            }
        }
    }
    const auto& camera = view.camera;
    double pixels_per_metre = static_cast<double>(view.viewport_height) / camera.world_height;
    if (camera.projection == CameraProjection::Perspective) {
        const auto constants = camera_root_constants(camera, 1.0);
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (const double x : {bounds.minimum_x, (bounds.minimum_x + bounds.maximum_x) * .5, bounds.maximum_x})
            for (const double z : {bounds.minimum_y, (bounds.minimum_y + bounds.maximum_y) * .5, bounds.maximum_y}) {
                const auto height = static_cast<double>(terrain.sample_render_height(x,z));
                low = std::min(low,height); high = std::max(high,height);
            }
        // A whole page's bounding column, plus guards for terrain variation,
        // camera quantization and assets extending beyond their parcel centre.
        const std::array<double,3> lo{bounds.minimum_x - 128.0,low - 128.0,bounds.minimum_y - 128.0};
        const std::array<double,3> hi{bounds.maximum_x + 128.0,high + largest + 128.0,bounds.maximum_y + 128.0};
        double nearest_depth = constants[15];
        for (std::size_t axis=0; axis<3; ++axis) {
            const double coefficient = constants[12U+axis];
            double point = coefficient >= 0.0 ? lo[axis] : hi[axis];
            if (axis==0) point -= constants[16];
            if (axis==2) point -= constants[17];
            nearest_depth += coefficient * point;
        }
        nearest_depth -= 32.0 + camera.distance * .06;
        const double focal = static_cast<double>(view.viewport_height) /
            (2.0 * std::tan(camera.vertical_fov * .5));
        pixels_per_metre = focal / std::max(1.0,nearest_depth);
    }
    // Hysteresis protects a moving camera from repeatedly replacing the same
    // page. The district tier is reserved for buildings whose entire largest
    // dimension projects to only a few pixels, preserving discernible roofs.
    const double compact_limit = previous == BuildingBaseLod::Compact ? 2.4 : 3.0;
    if (5.0 * pixels_per_metre >= compact_limit) return BuildingBaseLod::Compact;
    const double district_limit = previous == BuildingBaseLod::District ? 5.0 : 4.0;
    return largest * pixels_per_metre < district_limit ? BuildingBaseLod::District : BuildingBaseLod::Far;
}

void append_mesh(RoadRenderMesh& output, const RoadRenderMesh& source) {
    if (source.vertices.empty()) return;
    if (output.vertices.size() + source.vertices.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("district building page exceeds index limits");
    const auto old_size = output.vertices.size();
    const auto first = static_cast<std::uint32_t>(old_size);
    output.vertices.insert(output.vertices.end(),source.vertices.begin(),source.vertices.end());
    for (const auto index : source.indices) output.indices.push_back(first + index);
    if (!source.structural_values.empty() || !output.structural_values.empty()) {
        output.structural_values.resize(old_size,0U);
        if (source.structural_values.size()==source.vertices.size())
            output.structural_values.insert(output.structural_values.end(),source.structural_values.begin(),source.structural_values.end());
        else output.structural_values.resize(output.vertices.size(),0U);
    }
}

// A cell is accepted only if all four corners lie inside one fitted building
// footprint. Joining neighbouring accepted cells therefore never spans a road
// or paints a vacant parcel. Tiny/rotated buildings that contain no whole cell
// retain their actual far mesh instead of disappearing.
struct DistrictCell {
    int bottom = 0, top = 0;
    std::array<std::uint8_t,3> wall_color{}, roof_color{};
    bool operator==(const DistrictCell&) const = default;
};
using DistrictCells = std::map<std::pair<std::int64_t,std::int64_t>,DistrictCell>;

void append_district_box(RoadRenderMesh& mesh, std::int64_t x, std::int64_t z,
    std::int64_t width, std::int64_t depth, const DistrictCell& cell) {
    constexpr double step = 4.0;
    if (mesh.vertices.size() + 12U > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("district building page exceeds index limits");
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (unsigned plane=0; plane<3; ++plane) for (unsigned corner=0; corner<4; ++corner) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>((x + (corner==1U || corner==2U ? width : 0)) * step);
        vertex.position[1] = static_cast<float>((plane ? cell.top : cell.bottom) * 2.0);
        vertex.position[2] = static_cast<float>((z + (corner>=2U ? depth : 0)) * step);
        const auto& color=plane==2 ? cell.roof_color : cell.wall_color;
        for (unsigned channel=0;channel<3;++channel) vertex.color[channel] = color[channel] / 10.0F;
        vertex.color[3] = 1.F;
        vertex.road_flags = 0x80000000U | (204U << 8U); // opaque, rough authored material
        vertex.asset_material = 1U << 22U;
        mesh.vertices.push_back(vertex);
    }
    constexpr std::uint32_t faces[]{8,10,9,8,11,10,0,4,5,0,5,1,1,5,6,1,6,2,
        2,6,7,2,7,3,3,7,4,3,4,0};
    for (auto index:faces) mesh.indices.push_back(first+index);
    if (!mesh.structural_values.empty()) mesh.structural_values.resize(mesh.vertices.size(),0U);
}

bool build_district_page(const building::ParcelBuildingSystem& buildings,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick, const RoadRenderBounds& region,
    std::span<const building::BuildingEntity* const> members, RoadRenderMesh& output,
    GrowableBuildingMeshMetrics& metrics, std::string& error) {
    constexpr double step = 4.0;
    DistrictCells cells;
    RoadRenderMesh actual;
    std::vector<GrowableBuildingBodySpan> spans;
    if (!build_growable_building_mesh(buildings,catalog,root,terrain,tick,actual,&metrics,&error,
            {true,0,0,260},GrowableMeshLayer::FarBase,&region,0,false,members,&spans)) return false;
    std::unordered_map<building::BuildingId,const building::BuildingEntity*> by_id;
    for (const auto* entity:members) by_id.emplace(entity->id,entity);
    std::unordered_set<building::BuildingId> covered;
    const auto append_fallback=[&](building::BuildingId id) {
        RoadRenderMesh mesh;
        GrowableBuildingMeshMetrics fallback_metrics;
        if (!build_growable_building_mesh(buildings,catalog,root,terrain,tick,mesh,&fallback_metrics,&error,
                {true,0,0,260},GrowableMeshLayer::FarBase,&region,id)) return false;
        if (fallback_metrics.rendered_building_ids.size()!=1U)
            throw std::runtime_error("district fallback lost an accepted building");
        append_mesh(output,mesh);
        return true;
    };
    for (const auto& span : spans) {
        const auto member=by_id.find(span.building_id);
        if (member==by_id.end() || !covered.insert(span.building_id).second ||
            span.first_vertex>actual.vertices.size() || span.vertex_count>actual.vertices.size()-span.first_vertex)
            throw std::runtime_error("invalid district building body span");
        const auto* entity=member->second;
        const auto* parcel = buildings.find(entity->parcel);
        const auto* binding = buildings.asset_binding(entity->id);
        if (!parcel) {
            if (!append_fallback(entity->id)) return false;
            continue;
        }
        const auto presentation = resolve_presentation_binding(catalog, *entity, *parcel, binding, generated_buildings_only());
        if (!presentation) { if (!append_fallback(entity->id)) return false; continue; }
        binding = &*presentation;
        const auto* asset = catalog.resolve(binding->revision);
        if (!asset || entity->lifecycle==building::BuildingLifecycleState::UnderConstruction ||
            span.vertex_count==0) {
            if (!append_fallback(entity->id)) return false;
            continue;
        }
        const auto footprint = building::fitted_building_occupancy_footprint(parcel->footprint,
            asset->growable.footprint_width,asset->growable.footprint_depth,binding->scale,binding->offset_x,binding->offset_z);
        if (!std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
            !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
            !std::isfinite(footprint.rotation) || footprint.width<=0 || footprint.depth<=0 ||
            footprint.width>256 || footprint.depth>256) {
            if (!append_fallback(entity->id)) return false;
            continue;
        }
        float bottom=std::numeric_limits<float>::infinity(),top=-bottom;
        for (std::size_t i=0;i<span.vertex_count;++i) {
            const auto& v=actual.vertices[span.first_vertex+i];
            bottom=std::min(bottom,v.position[1]);top=std::max(top,v.position[1]);
        }
        if (!std::isfinite(bottom) || !std::isfinite(top) || bottom < -1e6F || top > 1e6F ||
            top<=bottom) {
            if (!append_fallback(entity->id)) return false;
            continue;
        }
        std::array<double,3> wall{},roof{};
        std::size_t wall_samples=0,roof_samples=0;
        const auto roof_floor=top-(top-bottom)*.08F;
        for (std::size_t i=0;i<span.vertex_count;++i) {
            const auto& vertex=actual.vertices[span.first_vertex+i];
            const bool is_roof=vertex.position[1]>=roof_floor;
            auto& color=is_roof?roof:wall;
            for (unsigned c=0;c<3;++c)
                color[c]+=std::isfinite(vertex.color[c]) ? std::clamp<double>(vertex.color[c],0.1,1.0) : .5;
            if (is_roof) ++roof_samples; else ++wall_samples;
        }
        DistrictCell cell;
        cell.bottom=static_cast<int>(std::floor(bottom/2.0F));
        cell.top=std::max(cell.bottom+1,static_cast<int>(std::ceil(top/2.0F)));
        if (!wall_samples) { wall=roof;wall_samples=roof_samples; }
        if (!roof_samples) { roof=wall;roof_samples=wall_samples; }
        for (unsigned c=0;c<3;++c) {
            cell.wall_color[c]=static_cast<std::uint8_t>(std::clamp(std::lround(wall[c]/wall_samples*10.0),1L,10L));
            cell.roof_color[c]=static_cast<std::uint8_t>(std::clamp(std::lround(roof[c]/roof_samples*10.0),1L,10L));
        }
        const auto sine=std::sin(footprint.rotation), cosine=std::cos(footprint.rotation);
        const auto extent_x=(std::abs(cosine)*footprint.width+std::abs(sine)*footprint.depth)*.5;
        const auto extent_z=(std::abs(sine)*footprint.width+std::abs(cosine)*footprint.depth)*.5;
        const auto x0=static_cast<std::int64_t>(std::floor((footprint.center_x-extent_x)/step));
        const auto x1=static_cast<std::int64_t>(std::ceil((footprint.center_x+extent_x)/step));
        const auto z0=static_cast<std::int64_t>(std::floor((footprint.center_z-extent_z)/step));
        const auto z1=static_cast<std::int64_t>(std::ceil((footprint.center_z+extent_z)/step));
        std::size_t accepted=0;
        for (auto z=z0;z<z1;++z) for (auto x=x0;x<x1;++x) {
            bool inside=true;
            for (int dz=0;dz<=1 && inside;++dz) for (int dx=0;dx<=1;++dx) {
                const auto wx=(x+dx)*step-footprint.center_x, wz=(z+dz)*step-footprint.center_z;
                const auto local_x=wx*cosine+wz*sine, local_z=-wx*sine+wz*cosine;
                if (std::abs(local_x)>footprint.width*.5-.01 || std::abs(local_z)>footprint.depth*.5-.01) { inside=false; break; }
            }
            if (!inside) continue;
            const auto [it,inserted]=cells.try_emplace({x,z},cell);
            if (!inserted && it->second.top<cell.top) it->second=cell;
            ++accepted;
        }
        if (!accepted && !append_fallback(entity->id)) return false;
    }
    for (const auto id:metrics.rendered_building_ids)
        if (!covered.contains(id)) throw std::runtime_error("district page lost an accepted building span");
    while (!cells.empty()) {
        const auto first=cells.begin();
        const auto [x,z]=first->first;
        const auto cell=first->second;
        std::int64_t width=1,depth=1;
        while (true) {
            const auto found=cells.find({x+width,z});
            if (found==cells.end() || !(found->second==cell)) break;
            ++width;
        }
        while (true) {
            bool row=true;
            for (std::int64_t dx=0;dx<width;++dx) {
                const auto found=cells.find({x+dx,z+depth});
                if (found==cells.end() || !(found->second==cell)) { row=false; break; }
            }
            if (!row) break;
            ++depth;
        }
        append_district_box(output,x,z,width,depth,cell);
        for (std::int64_t dz=0;dz<depth;++dz) for (std::int64_t dx=0;dx<width;++dx) cells.erase({x+dx,z+dz});
    }
    metrics.body_vertices=output.vertices.size();
    return true;
}
}
std::vector<std::byte> BuildingBaseTile::detach_compression_input() {
    if(!compressed_geometry.empty())return {};
    source_geometry_capacity_bytes=cpu_geometry_bytes();
#if defined(_WIN32)
    const auto vb=std::as_bytes(std::span(mesh.vertices));
    const auto ib=std::as_bytes(std::span(mesh.indices));
    const auto sb=std::as_bytes(std::span(mesh.structural_values));
    if(vb.size()+ib.size()+sb.size()<65536U)return {};
    const auto started=std::chrono::steady_clock::now();const auto cpu=current_thread_cpu_ms();
    std::vector<std::byte> raw(vb.size()+ib.size()+sb.size());
    std::memcpy(raw.data(),vb.data(),vb.size());std::memcpy(raw.data()+vb.size(),ib.data(),ib.size());
    if(!sb.empty())std::memcpy(raw.data()+vb.size()+ib.size(),sb.data(),sb.size());
    packed_vertices=mesh.vertices.size();packed_indices=mesh.indices.size();packed_structural=mesh.structural_values.size();
    std::vector<RoadRenderVertex>().swap(mesh.vertices);std::vector<std::uint32_t>().swap(mesh.indices);
    std::vector<std::uint8_t>().swap(mesh.structural_values);
    prepare_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    prepare_cpu_ms=current_thread_cpu_ms()-cpu;
    return raw;
#else
    return {};
#endif
}
bool BuildingBaseTile::compress_detached_geometry(std::vector<std::byte> raw) {
    if(raw.empty())return !compressed_geometry.empty();
    if(packed_vertices>std::numeric_limits<std::size_t>::max()/sizeof(RoadRenderVertex) ||
        packed_indices>std::numeric_limits<std::size_t>::max()/sizeof(std::uint32_t))
        throw std::invalid_argument("Detached geometry size overflow");
    const auto expected_vertices=packed_vertices*sizeof(RoadRenderVertex),expected_indices=packed_indices*sizeof(std::uint32_t);
    if(expected_indices>std::numeric_limits<std::size_t>::max()-expected_vertices ||
        packed_structural>std::numeric_limits<std::size_t>::max()-expected_vertices-expected_indices ||
        raw.size()!=expected_vertices+expected_indices+packed_structural)
        throw std::invalid_argument("Detached geometry size mismatch");
#if defined(_WIN32)
    const auto started=std::chrono::steady_clock::now();const auto cpu=current_thread_cpu_ms();
    struct Charge {
        BuildingBaseTile& tile;std::chrono::steady_clock::time_point start;double cpu;
        ~Charge(){tile.compression_total_ms=tile.prepare_ms+std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            tile.compression_cpu_ms=tile.prepare_cpu_ms+current_thread_cpu_ms()-cpu;}
    } charge{*this,started,cpu};
    const auto restore=[&] {
        mesh.vertices.resize(packed_vertices);mesh.indices.resize(packed_indices);mesh.structural_values.resize(packed_structural);
        const auto vb=packed_vertices*sizeof(RoadRenderVertex),ib=packed_indices*sizeof(std::uint32_t);
        std::memcpy(mesh.vertices.data(),raw.data(),vb);std::memcpy(mesh.indices.data(),raw.data()+vb,ib);
        if(packed_structural)std::memcpy(mesh.structural_values.data(),raw.data()+vb+ib,packed_structural);
        return false;
    };
    COMPRESSOR_HANDLE handle=nullptr;
    if(!CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle))return restore();
    struct Close {COMPRESSOR_HANDLE h;~Close(){CloseCompressor(h);}} close{handle};
    const auto probe_started=std::chrono::steady_clock::now();SIZE_T required=0;
    if(Compress(handle,raw.data(),raw.size(),nullptr,0,&required) ||
        GetLastError()!=ERROR_INSUFFICIENT_BUFFER || required==0)return restore();
    compression_probe_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-probe_started).count();
    std::vector<std::byte> packed(required);SIZE_T written=0;
    const auto encode_started=std::chrono::steady_clock::now();
    if(!Compress(handle,raw.data(),raw.size(),packed.data(),packed.size(),&written)||written>=raw.size())return restore();
    compression_encode_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-encode_started).count();
    packed.resize(written);packed.shrink_to_fit();
    const auto hash_started=std::chrono::steady_clock::now();geometry_checksum=graphics::geometry_checksum(raw);
    compression_hash_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-hash_started).count();
    compressed_geometry=std::move(packed);return true;
#else
    return false;
#endif
}
bool BuildingBaseTile::compress_geometry() {
    if(!compressed_geometry.empty())return true;
    return compress_detached_geometry(detach_compression_input());
}
RoadRenderMesh BuildingBaseTile::decoded_geometry() const {
    if(compressed_geometry.empty())return mesh;
#if defined(_WIN32)
    if(packed_vertices>std::numeric_limits<std::size_t>::max()/sizeof(RoadRenderVertex) ||
        packed_indices>std::numeric_limits<std::size_t>::max()/sizeof(std::uint32_t))
        throw std::runtime_error("Compressed building geometry size overflow");
    const auto vb=packed_vertices*sizeof(RoadRenderVertex),ib=packed_indices*sizeof(std::uint32_t);
    if(ib>std::numeric_limits<std::size_t>::max()-vb ||
        packed_structural>std::numeric_limits<std::size_t>::max()-vb-ib)
        throw std::runtime_error("Compressed building geometry size overflow");
    std::vector<std::byte> raw(vb+ib+packed_structural);
    DECOMPRESSOR_HANDLE handle=nullptr;
    if(!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle))
        throw std::runtime_error("Cannot create building geometry decompressor");
    struct Close {DECOMPRESSOR_HANDLE h;~Close(){CloseDecompressor(h);}} close{handle};
    SIZE_T written=0;
    if(!Decompress(handle,compressed_geometry.data(),compressed_geometry.size(),raw.data(),raw.size(),&written) ||
        written!=raw.size() || graphics::geometry_checksum(raw)!=geometry_checksum)
        throw std::runtime_error("Compressed building geometry failed integrity check");
    auto result=mesh;result.vertices.resize(packed_vertices);result.indices.resize(packed_indices);
    result.structural_values.resize(packed_structural);
    std::memcpy(result.vertices.data(),raw.data(),vb);
    std::memcpy(result.indices.data(),raw.data()+vb,ib);
    if(packed_structural)std::memcpy(result.structural_values.data(),raw.data()+vb+ib,packed_structural);
    return result;
#else
    throw std::runtime_error("Compressed building geometry is not supported on this platform");
#endif
}
struct AsyncBuildingBase::State {
    struct Snapshot {
        std::shared_ptr<const building::ParcelBuildingSystem> buildings;
        assets::GrowableBuildingCatalog catalog;
        std::filesystem::path root;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::uint64_t tick = 0, epoch = 0, sequence = 0, reset_generation = 0;
        GrowableMeshLayer layer = GrowableMeshLayer::CompactBase;
        GrowableDetailFocus body_focus{};
        BuildingBaseView view{};
        bool report_progress = false;
        std::filesystem::path package_path, cache_package_path;
        bool write_package = false;
    };
    struct Output { BuildingBaseResult result; std::uint64_t sequence = 0; };
    std::atomic<std::uint64_t> sequence{0};
    std::mutex progress_mutex;
    std::deque<std::pair<std::uint64_t,std::shared_ptr<const BuildingBaseTile>>> progress;
    void report_tile(std::uint64_t generation, const std::shared_ptr<const BuildingBaseTile>& tile) {
        std::lock_guard lock(progress_mutex);
        if (generation == sequence.load() && progress.size() < 8U)
            progress.emplace_back(generation,tile);
    }
    void clear_progress() {
        std::lock_guard lock(progress_mutex);
        progress.clear();
    }
    std::uint64_t reset_generation = 0;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot;
    std::shared_ptr<const Snapshot> pending;
    // Tombstones need coordinates, not another owner of the complete scene.
    // Keeping geometry here would destroy the old city on the polling thread
    // when a worker replaces every cached tile after a camera LOD change.
    std::vector<BuildingDetailTile> published_tiles;
    std::future<Output> running;
    // Only the worker accesses these. Completed tiles survive cancellation,
    // allowing a new request to continue without rebuilding unchanged tiles.
    std::unordered_map<std::uint64_t, std::shared_ptr<const BuildingBaseTile>> cache;
    std::uint64_t cache_epoch = 0, cache_reset_generation = 0;
    bool cache_valid = false;
    std::filesystem::path cache_root;
    GrowableRevisionCache grounding;
    bool overlap_compression=true;
    jobs::JobSystem compressor{1};
    std::unique_ptr<jobs::JobSystem> geometry_workers;
    jobs::JobSystem worker{1}; // joins before the subordinate pools, cache and snapshots die
    explicit State(bool overlap):overlap_compression(overlap) {}

    void start() {
        if (running.valid() || !pending) return;
        auto input = std::move(pending);
        auto task = std::make_shared<std::packaged_task<Output()>>([this, queued=std::move(input)]() mutable {
            auto input = std::move(queued); // destroy the model on the worker, before promise readiness
            Output output; output.sequence = input->sequence;
            const auto started = std::chrono::steady_clock::now();
            const auto worker_cpu_started=current_thread_cpu_ms();
            try {
                if (!cache_valid || cache_epoch != input->epoch || cache_root != input->root ||
                    cache_reset_generation != input->reset_generation) {
                    cache.clear(); cache_epoch = input->epoch; cache_root = input->root; cache_valid = true;
                    cache_reset_generation = input->reset_generation;
                }
                const auto tuning_revision = city_detail_tuning_revision();
                const CityDetailTuningScope coordinator_tuning(tuning_revision);
                auto package_path=input->package_path;
                std::uint64_t package_fingerprint=combine(input->terrain->render_content_hash(),tuning_revision);
#if defined(_WIN32)
                wchar_t experiment[2]{};
                const bool shell_enabled = GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_FAR_HOUSE_SHELL", experiment, 2U) == 1U &&
                    experiment[0] == L'1';
                // Overview massing is on by default; "0" opts out.
                const bool massing_enabled = !(GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_FAR_MASSING", experiment, 2U) == 1U &&
                    experiment[0] == L'0');
                const bool hidden_faces = GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_HIDDEN_BOX_FACES", experiment, 2U) == 1U &&
                    experiment[0] == L'1';
#else
                const auto* experiment = std::getenv("METROPLEX_EXPERIMENTAL_FAR_HOUSE_SHELL");
                const bool shell_enabled = experiment && std::string_view(experiment) == "1";
                const auto* massing = std::getenv("METROPLEX_EXPERIMENTAL_FAR_MASSING");
                const bool massing_enabled = !(massing && std::string_view(massing) == "0");
                const auto* hidden = std::getenv("METROPLEX_EXPERIMENTAL_HIDDEN_BOX_FACES");
                const bool hidden_faces = hidden && std::string_view(hidden) == "1";
#endif
                const bool house_shell = (shell_enabled || massing_enabled) && input->view.enabled &&
                    input->view.camera.world_height >= 800.0;
                if (hidden_faces) package_fingerprint = combine(package_fingerprint, 1U);
                if (massing_enabled) package_fingerprint = combine(package_fingerprint, 2U);
#ifdef METROPLEX_WORLD_PACKAGE_SOURCE_HASH
                package_fingerprint=combine(package_fingerprint,METROPLEX_WORLD_PACKAGE_SOURCE_HASH);
#else
                // Never trust an unversioned package in builds without the source fingerprint.
                package_path.clear();
#endif
                if (!package_path.empty()) for (const auto& asset : input->catalog.assets()) {
                    package_fingerprint=combine(package_fingerprint,assets::deterministic_hash(asset.document));
                    if (!asset.document.mesh_path.empty()) {
                        std::ifstream file(input->root / asset.document.mesh_path,std::ios::binary);
                        if (!file) { package_path.clear();break; }
                        std::array<char,65536> bytes{};
                        while (file) {
                            file.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
                            const auto count=file.gcount();
                            if (count>0) package_fingerprint=combine(package_fingerprint,
                                geometry_checksum(std::as_bytes(std::span(bytes.data(),static_cast<std::size_t>(count)))));
                        }
                        if (!file.eof()) { package_path.clear();break; }
                    }
                }
                if (input->write_package && !input->package_path.empty() && package_path.empty())
                    throw std::runtime_error("Cannot fingerprint a referenced building mesh for package export");
                auto package = !package_path.empty() && !input->write_package ?
                    read_building_package(package_path,package_fingerprint) :
                    std::unordered_map<std::uint64_t,BuildingPackageEntry>{};
                if (package.empty() && !package_path.empty() && !input->write_package &&
                    !input->cache_package_path.empty())
                    package = read_building_package(input->cache_package_path,package_fingerprint);
                std::unordered_map<std::uint64_t,std::uint64_t> package_revisions;
                auto revisions = growable_building_tile_revisions(*input->buildings,
                    input->terrain.get(), input->tick, &grounding, &input->catalog);
                std::vector<std::size_t> execution_order(revisions.size());
                std::iota(execution_order.begin(),execution_order.end(),0U);
                if (input->report_progress && input->view.enabled) {
                    const auto distance = [&](const auto& tile) {
                        const double dx = (static_cast<double>(tile.x)+0.5)*128.0-input->view.camera.center_x;
                        const double dz = (static_cast<double>(tile.z)+0.5)*128.0-input->view.camera.center_y;
                        return dx*dx+dz*dz;
                    };
                    std::stable_sort(execution_order.begin(),execution_order.end(),[&](auto a,auto b) {
                        return distance(revisions[a])<distance(revisions[b]);
                    });
                }
                std::unordered_set<std::uint64_t> active;
                active.reserve(revisions.size());
                for (const auto& item : revisions) active.insert(BuildingDetailTile{item.x,item.z}.key());
                // Cancelled requests cannot accumulate historical tiles.
                std::erase_if(cache, [&](const auto& item) { return !active.contains(item.first); });
                auto scene = std::make_shared<BuildingBaseScene>();
                scene->epoch = input->epoch;
                if (!package_path.empty()) scene->package_fingerprint = package_fingerprint;
                // Per-tile revisions include both parcel and fitted
                // footprint height dependencies, so a distant edit can keep
                // cached mesh geometry. Publication still identifies the full
                // terrain snapshot paired with this result.
                const auto identity = combine(combine(input->epoch, input->reset_generation),
                    static_cast<unsigned>(input->layer));
                // Prime all edited-page hashes on the coordinator before tile
                // jobs read the same snapshot's cached region dependencies.
                const auto scene_identity = combine(identity, input->terrain->render_content_hash());
                scene->revision = combine(1469598103934665603ULL, scene_identity);
                scene->static_revision = combine(growable_building_body_revision(*input->buildings,
                    input->terrain.get(), 0U, &grounding, &input->catalog), scene_identity);
                scene->tiles.resize(revisions.size());
                std::unordered_map<std::uint64_t,std::vector<const building::BuildingEntity*>> members;
                for(const auto& entity:input->buildings->buildings()) {
                    const auto* parcel=input->buildings->find(entity.parcel);if(!parcel)continue;
                    const BuildingDetailTile coordinate{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.)),
                        static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.))};
                    members[coordinate.key()].push_back(&entity);
                }
                const auto geometry_width = std::clamp(std::thread::hardware_concurrency() / 2U, 1U, 6U);
                const bool parallel_geometry = overlap_compression && geometry_width > 1U &&
                    input->buildings->buildings().size() > 2048U && revisions.size() >= 64U;
                if (parallel_geometry && !geometry_workers)
                    geometry_workers = std::make_unique<jobs::JobSystem>(geometry_width);

                struct TileGeometry {
                    std::shared_ptr<BuildingBaseTile> tile;
                    double wall_ms = 0, cpu_ms = 0, worker_cpu_ms = 0, tags_ms = 0;
                    std::string error;
                };
                const auto build_tile = [&](BuildingDetailTile coordinate, std::uint64_t revision, std::uint64_t content_revision,
                    BuildingBaseLod lod, std::span<const building::BuildingEntity* const> tile_members) {
                    TileGeometry built;
                    if (sequence.load() != input->sequence) return built;
                    const CityDetailTuningScope tuning_scope(tuning_revision);
                    auto tile = std::make_shared<BuildingBaseTile>();
                    tile->tile = coordinate;
                    tile->revision = revision;
                    tile->content_revision = content_revision;
                    tile->lod = lod;
                    const auto region = coordinate.bounds();
                    const auto tile_layer = lod == BuildingBaseLod::Compact ?
                        GrowableMeshLayer::CompactBase : GrowableMeshLayer::FarBase;
                    const auto geometry_started = std::chrono::steady_clock::now();
                    const auto geometry_cpu = current_thread_cpu_ms();
                    const bool ok = lod == BuildingBaseLod::District ?
                        build_district_page(*input->buildings, input->catalog, input->root, input->terrain.get(),
                            input->tick, region, tile_members, tile->mesh, tile->metrics, built.error) :
                        build_growable_building_mesh(*input->buildings, input->catalog, input->root, input->terrain.get(),
                            input->tick, tile->mesh, &tile->metrics, &built.error, {true,0,0,260},
                            tile_layer, &region, 0, false, tile_members, nullptr, house_shell);
                    if (!ok) {
                        if (built.error.empty()) built.error = "building base tile build failed";
                        return built;
                    }
                    // Rejected bodies keep their fallback projection.
                    built.wall_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - geometry_started).count();
                    built.cpu_ms = current_thread_cpu_ms() - geometry_cpu;
                    const auto tags_started = std::chrono::steady_clock::now();
                    tile->bounds = mesh_vertex_bounds(tile->mesh.vertices);
                    tile->bounds.count = static_cast<std::uint32_t>(tile->mesh.indices.size());
                    bool has_smoke = false;
                    tile->surface_tags = authored_surface_tags(tile->mesh, industrial_smoke_marker, &has_smoke);
                    if (has_smoke) tile->smoke_ranges = industrial_smoke_ranges(tile->mesh.vertices, tile->mesh.indices);
                    built.tags_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - tags_started).count();
                    built.worker_cpu_ms = current_thread_cpu_ms() - geometry_cpu;
                    built.tile = std::move(tile);
                    return built;
                };
                struct Pending {
                    std::future<void> work;std::shared_ptr<BuildingBaseTile> tile;
                    std::uint64_t key=0;std::size_t slot=0;
                    ~Pending(){if(work.valid())work.wait();}
                } pending_compression;
                const auto finish_pending=[&] {
                    if(!pending_compression.work.valid())return;
                    const auto wait_started=std::chrono::steady_clock::now();
                    pending_compression.work.get();
                    scene->compression_wait_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-wait_started).count();
                    const auto& tile=pending_compression.tile;
                    scene->compression_ms+=tile->compression_total_ms;scene->compression_cpu_ms+=tile->compression_cpu_ms;
                    scene->compression_probe_ms+=tile->compression_probe_ms;scene->compression_encode_ms+=tile->compression_encode_ms;
                    scene->compression_hash_ms+=tile->compression_hash_ms;
                    cache[pending_compression.key]=tile;scene->tiles[pending_compression.slot]=tile;
                    if (input->report_progress) report_tile(input->sequence,tile);
                    pending_compression.tile.reset();
                };
                const auto publish_tile = [&](TileGeometry built, std::size_t slot) {
                    if (!built.tile) {
                        output.result.error = std::move(built.error);
                        return false;
                    }
                    scene->geometry_ms += built.wall_ms;
                    scene->geometry_cpu_ms += built.cpu_ms;
                    scene->tags_ms += built.tags_ms;
                    if (parallel_geometry) scene->worker_cpu_ms += built.worker_cpu_ms;
                    auto& tile = built.tile;
                    const auto key = tile->tile.key();
                    // Drain before allocating the next detached compression block.
                    finish_pending();
                    auto raw = tile->detach_compression_input();
                    if (!raw.empty() && overlap_compression) {
                        auto task = std::make_shared<std::packaged_task<void()>>(
                            [tile,bytes=std::move(raw)]() mutable {(void)tile->compress_detached_geometry(std::move(bytes));});
                        compressor.submit_named("bounded building compression", [task]{(*task)();});
                        pending_compression.work = task->get_future();
                        pending_compression.tile = std::move(tile);
                        pending_compression.key = key;
                        pending_compression.slot = slot;
                    } else {
                        if (!raw.empty()) (void)tile->compress_detached_geometry(std::move(raw));
                        scene->compression_ms += tile->compression_total_ms;
                        scene->compression_cpu_ms += tile->compression_cpu_ms;
                        scene->compression_probe_ms += tile->compression_probe_ms;
                        scene->compression_encode_ms += tile->compression_encode_ms;
                        scene->compression_hash_ms += tile->compression_hash_ms;
                        cache[key] = tile;
                        scene->tiles[slot] = std::move(tile);
                        if (input->report_progress) report_tile(input->sequence,scene->tiles[slot]);
                    }
                    ++scene->rebuilt_tiles;
                    return true;
                };
                // Keep only a small rolling window of uncompressed meshes and
                // consume it in tile order regardless of completion order.
                struct PendingGeometry {
                    std::deque<std::pair<std::size_t, std::future<TileGeometry>>> tiles;
                    ~PendingGeometry() {
                        for (auto& entry : tiles) if (entry.second.valid()) entry.second.wait();
                    }
                } pending_geometry;
                const auto finish_geometry = [&] {
                    auto& [slot, work] = pending_geometry.tiles.front();
                    const bool ok = publish_tile(work.get(), slot);
                    pending_geometry.tiles.pop_front();
                    return ok;
                };
                std::unordered_map<const assets::AssetDocument*,double> asset_heights;
                for (const auto slot : execution_order) {
                    const auto& item = revisions[slot];
                    if (sequence.load() != input->sequence) return output;
                    const BuildingDetailTile coordinate{item.x,item.z};
                    const auto found=cache.find(coordinate.key());
                    const auto previous=found==cache.end() ? BuildingBaseLod::Compact : found->second->lod;
                    const auto& tile_members = members.at(coordinate.key());
                    const auto lod=tile_lod(input->view,coordinate,tile_members,
                        *input->buildings,input->catalog,*input->terrain,previous,asset_heights);
                    const auto tier_key = static_cast<unsigned>(lod) + (house_shell ? 3U : 0U);
                    const auto revision=combine(combine(item.revision,identity),tier_key);
                    const auto semantic_revision=combine(item.revision,tier_key);
                    package_revisions.emplace(coordinate.key(),semantic_revision);
                    auto packaged=package.find(coordinate.key());
                    if(found==cache.end() && packaged!=package.end() && packaged->second.semantic_revision==semantic_revision) {
                        auto tile=std::const_pointer_cast<BuildingBaseTile>(packaged->second.tile);
                        tile->revision=revision;tile->content_revision=item.revision;cache.emplace(coordinate.key(),tile);
                        scene->tiles[slot]=std::move(tile);++scene->reused_tiles;++scene->package_tiles;
                        if (input->report_progress) report_tile(input->sequence,scene->tiles[slot]);
                    } else if(found!=cache.end() && found->second->revision==revision) {
                        scene->tiles[slot]=found->second;++scene->reused_tiles;
                        if (input->report_progress) report_tile(input->sequence,found->second);
                    } else if (parallel_geometry) {
                        auto task = std::make_shared<std::packaged_task<TileGeometry()>>(
                            [&, coordinate, revision, content_revision=item.revision, lod, selected=std::span<const building::BuildingEntity* const>{tile_members}] {
                                return build_tile(coordinate, revision, content_revision, lod, selected);
                            });
                        auto& pending = pending_geometry.tiles.emplace_back(slot, std::future<TileGeometry>{});
                        geometry_workers->submit_named("building base tile geometry", [task] { (*task)(); });
                        pending.second = task->get_future();
                        if (pending_geometry.tiles.size() >= geometry_width && !finish_geometry()) return output;
                    } else if (!publish_tile(build_tile(coordinate, revision, item.revision, lod, tile_members), slot)) {
                        return output;
                    }
                }
                while (!pending_geometry.tiles.empty()) {
                    if (sequence.load() != input->sequence || !finish_geometry()) return output;
                }
                finish_pending();
                scene->content_hash=1469598103934665603ULL;
                for(const auto& tile:scene->tiles) {
                    scene->revision=combine(combine(scene->revision,tile->tile.key()),tile->revision);
                    accumulate(scene->metrics,tile->metrics);
                    const auto checksum=tile->compressed_geometry.empty() ?
                        combine(graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.vertices))),
                            graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.indices)))) : tile->geometry_checksum;
                    scene->content_hash=combine(combine(scene->content_hash,tile->tile.key()),checksum);
                }
                const auto cache_output = input->write_package ? package_path : input->cache_package_path;
                if (!package_path.empty() && !cache_output.empty() &&
                    (input->write_package || scene->package_tiles != scene->tiles.size())) {
                    std::vector<BuildingPackageEntry> entries;entries.reserve(scene->tiles.size());
                    for (const auto& tile : scene->tiles)
                        entries.push_back({package_revisions.at(tile->tile.key()),tile});
                    if (!write_building_package(cache_output,package_fingerprint,entries) && input->write_package)
                        throw std::runtime_error("Failed to write building package");
                }
                scene->worker_cpu_ms+=current_thread_cpu_ms()-worker_cpu_started;
                std::sort(scene->metrics.rendered_building_ids.begin(), scene->metrics.rendered_building_ids.end());
                scene->build_ms = std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count();
                output.result.scene = std::move(scene);
            } catch (const std::exception& exception) {
                cache.clear();cache_valid=false;
                output.result.error = exception.what();
            }
            return output;
        });
        running = task->get_future();
        worker.submit_named("building base tiles", [task] { (*task)(); });
    }
};
AsyncBuildingBase::AsyncBuildingBase(bool overlap) : state_(std::make_unique<State>(overlap)) {}
AsyncBuildingBase::~AsyncBuildingBase() { ++state_->sequence; }
bool AsyncBuildingBase::busy() const noexcept { return state_->running.valid() || bool(state_->pending); }
void AsyncBuildingBase::invalidate() {
    ++state_->sequence;
    state_->clear_progress();
    ++state_->reset_generation;
    state_->pending.reset(); state_->published_tiles.clear(); state_->terrain_snapshot.reset();
    if (!state_->running.valid()) { state_->cache.clear(); state_->cache_valid = false; }
}
void AsyncBuildingBase::request(const building::ParcelBuildingSystem& buildings,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick, std::uint64_t scene_epoch, GrowableMeshLayer layer, GrowableDetailFocus body_focus,
    BuildingBaseView view) {
    request_shared(buildings.shared_snapshot(),
        catalog,root,terrain,tick,scene_epoch,layer,body_focus,{},view);
}
void AsyncBuildingBase::request_shared(std::shared_ptr<const building::ParcelBuildingSystem> buildings,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick, std::uint64_t scene_epoch,
    GrowableMeshLayer layer, GrowableDetailFocus body_focus,
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot, BuildingBaseView view, bool report_progress,
    std::filesystem::path package_path, bool write_package, std::filesystem::path cache_package_path) {
    if (!buildings) throw std::invalid_argument("building snapshot is null");
    auto& state = *state_;
    if (terrain_snapshot) state.terrain_snapshot=std::move(terrain_snapshot);
    if (!state.terrain_snapshot || state.terrain_snapshot->render_content_hash()!=terrain.render_content_hash()) {
        state.terrain_snapshot = terrain.render_world_snapshot();
    }
    auto snapshot = std::make_shared<State::Snapshot>();
    snapshot->buildings = std::move(buildings); snapshot->catalog = catalog; snapshot->root = root;
    snapshot->terrain = state.terrain_snapshot; snapshot->tick = tick; snapshot->epoch = scene_epoch;
    (void)layer;
    snapshot->layer = GrowableMeshLayer::CompactBase;
    snapshot->body_focus=body_focus;
    snapshot->view=view;
    snapshot->report_progress=report_progress;
    snapshot->package_path=std::move(package_path);snapshot->write_package=write_package;
    snapshot->cache_package_path = std::move(cache_package_path);
    snapshot->reset_generation = state.reset_generation;
    snapshot->sequence = ++state.sequence;
    state.clear_progress();
    state.pending = std::move(snapshot);
    state.start();
}
std::shared_ptr<const BuildingBaseTile> AsyncBuildingBase::poll_progress() {
    auto& state = *state_;
    std::lock_guard lock(state.progress_mutex);
    while (!state.progress.empty()) {
        auto [generation,tile] = std::move(state.progress.front());
        state.progress.pop_front();
        if (generation == state.sequence.load()) return tile;
    }
    return {};
}
std::optional<BuildingBaseResult> AsyncBuildingBase::poll() {
    auto& state = *state_;
    if (!state.running.valid() || state.running.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
    auto output = state.running.get();
    const bool current = output.sequence == state.sequence.load();
    if (!current && !state.pending) { state.cache.clear(); state.cache_valid = false; }
    if (current && output.result.scene) {
        // Only pointer/coordinate metadata moves here; never merge or copy city geometry.
        auto scene = std::const_pointer_cast<BuildingBaseScene>(output.result.scene);
        std::unordered_set<std::uint64_t> active;
        active.reserve(scene->tiles.size());
        for (const auto& tile : scene->tiles) active.insert(tile->tile.key());
        for (const auto& tile : state.published_tiles)
            if (!active.contains(tile.key())) scene->removed_tiles.push_back(tile);
        state.published_tiles.clear();
        state.published_tiles.reserve(scene->tiles.size());
        for (const auto& tile : scene->tiles) state.published_tiles.push_back(tile->tile);
    }
    state.start();
    if (!current) return {};
    return std::move(output.result);
}
}
