#pragma once

#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/terrain_vegetation.h"
#include "shaders/vegetation_lod.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace metroplex::graphics {

inline constexpr std::size_t vegetation_visibility_chunk_size=256U;

struct VegetationVisibilityChunk {
    std::size_t first=0U;
    std::size_t count=0U;
    MeshVisibilityRange bounds{};
    std::array<float,2> center_minimum{};
    std::array<float,2> center_maximum{};
    float maximum_scale=0.0F;
    bool has_shadow_owner=false;
    bool all_stand_members=false;
};

inline MeshVisibilityRange vegetation_instance_bounds(
    const TerrainVegetationInstance& instance,double radius,double height) noexcept {
    const double scale=std::abs(static_cast<double>(instance.scale));
    const float scaled_radius=static_cast<float>(radius*scale+.08);
    return MeshVisibilityRange{0U,0U,
        {instance.position[0]-scaled_radius,instance.position[1],
            instance.position[2]-scaled_radius},
        {instance.position[0]+scaled_radius,
            instance.position[1]+static_cast<float>(height*scale),
            instance.position[2]+scaled_radius}};
}

inline std::vector<VegetationVisibilityChunk> vegetation_visibility_chunks(
    std::span<const TerrainVegetationInstance> instances,double radius,double height,
    std::size_t chunk_size=vegetation_visibility_chunk_size) {
    std::vector<VegetationVisibilityChunk> result;
    if(instances.empty()||chunk_size==0U) return result;
    result.reserve((instances.size()+chunk_size-1U)/chunk_size);
    for(std::size_t first=0U;first<instances.size();) {
        VegetationVisibilityChunk chunk{};
        chunk.first=first;
        chunk.count=std::min(chunk_size,instances.size()-first);
        const auto& initial=instances[first];
        // Keep aggregate members separate from fallback trees even when a
        // species has fewer than one normal chunk in a whole tile.
        const bool initial_member=(initial.land_cover & (1U<<19U))!=0U;
        for(std::size_t offset=1U;offset<chunk.count;++offset)
            if(((instances[first+offset].land_cover & (1U<<19U))!=0U)!=initial_member) {
                chunk.count=offset;break;
            }
        chunk.bounds=vegetation_instance_bounds(initial,radius,height);
        chunk.center_minimum={initial.position[0],initial.position[2]};
        chunk.center_maximum=chunk.center_minimum;
        chunk.maximum_scale=std::abs(initial.scale);
        chunk.has_shadow_owner=vegetation_shadow_instance_selected(initial.land_cover);
        chunk.all_stand_members=(initial.land_cover & (1U<<19U))!=0U;
        for(std::size_t offset=1U;offset<chunk.count;++offset) {
            const auto& instance=instances[first+offset];
            chunk.maximum_scale=std::max(chunk.maximum_scale,std::abs(instance.scale));
            chunk.all_stand_members=chunk.all_stand_members && (instance.land_cover & (1U<<19U))!=0U;
            chunk.has_shadow_owner=chunk.has_shadow_owner ||
                vegetation_shadow_instance_selected(instance.land_cover);
            const auto bounds=vegetation_instance_bounds(instance,radius,height);
            for(std::size_t axis=0U;axis<3U;++axis) {
                chunk.bounds.minimum[axis]=std::min(chunk.bounds.minimum[axis],bounds.minimum[axis]);
                chunk.bounds.maximum[axis]=std::max(chunk.bounds.maximum[axis],bounds.maximum[axis]);
            }
            chunk.center_minimum[0]=std::min(chunk.center_minimum[0],instance.position[0]);
            chunk.center_minimum[1]=std::min(chunk.center_minimum[1],instance.position[2]);
            chunk.center_maximum[0]=std::max(chunk.center_maximum[0],instance.position[0]);
            chunk.center_maximum[1]=std::max(chunk.center_maximum[1],instance.position[2]);
        }
        result.push_back(chunk);
        first+=chunk.count;
    }
    return result;
}

// Omit a homogeneous member range only after the stand transition has fully
// completed for every source center in that range.
inline bool vegetation_stand_chunk_replaced(const VegetationVisibilityChunk& chunk,
    double camera_x,double camera_z,double lod_scale) noexcept {
    if(!chunk.all_stand_members || !std::isfinite(lod_scale) || lod_scale<=0.0) return false;
    const double closest_x=std::clamp(camera_x,static_cast<double>(chunk.center_minimum[0]),
        static_cast<double>(chunk.center_maximum[0]));
    const double closest_z=std::clamp(camera_z,static_cast<double>(chunk.center_minimum[1]),
        static_cast<double>(chunk.center_maximum[1]));
    return std::hypot(closest_x-camera_x,closest_z-camera_z)>3440.0*lod_scale;
}

// Conservative largest projected tree height in a range. Using horizontal
// eye distance alone overestimates perspective size at altitude, which keeps
// the fine representation longer instead of undersampling nearby crowns.
inline double vegetation_chunk_tree_pixels(const VegetationVisibilityChunk& chunk,
    double eye_x,double eye_z,unsigned viewport_height,double vertical_fov,
    double world_height,bool perspective) noexcept {
    if(viewport_height==0U || !std::isfinite(chunk.maximum_scale)) return 1e30;
    const double feature=10.5*std::abs(static_cast<double>(chunk.maximum_scale));
    if(!perspective) return feature*viewport_height/std::max(1.0,world_height);
    const double x=std::clamp(eye_x,static_cast<double>(chunk.center_minimum[0]),
        static_cast<double>(chunk.center_maximum[0]));
    const double z=std::clamp(eye_z,static_cast<double>(chunk.center_minimum[1]),
        static_cast<double>(chunk.center_maximum[1]));
    const double distance=std::max(1.0,std::hypot(x-eye_x,z-eye_z));
    return feature*viewport_height/(2.0*std::tan(std::clamp(vertical_fov,.05,3.0)*.5)*distance);
}

struct VegetationVisibilityResult {
    std::vector<TerrainVegetationInstance> instances;
    std::size_t exact_tests=0U;
};

struct VegetationVisibilityStats {
    std::size_t exact_tests=0U;
    std::size_t bulk_chunks=0U;
    std::size_t rejected_chunks=0U;
    std::size_t boundary_chunks=0U;
};

inline std::array<std::uint32_t,21U> vegetation_shadow_visibility_key(
    const std::array<float,20U>& light_camera_constants,bool active) noexcept {
    std::array<std::uint32_t,21U> key{};
    for(std::size_t index=0U;index<light_camera_constants.size();++index)
        key[index]=std::bit_cast<std::uint32_t>(light_camera_constants[index]);
    key[20U]=active?1U:0U;
    return key;
}

inline VegetationVisibilityStats append_visible_vegetation_instances(
    std::span<const TerrainVegetationInstance> source,
    std::span<const VegetationVisibilityChunk> chunks,
    const MeshVisibilityFrustum& frustum,double camera_x,double camera_z,
    double minimum_distance,double maximum_distance,double radius,double height,
    std::vector<TerrainVegetationInstance>& output) {
    VegetationVisibilityStats stats{};
    output.clear();
    if(output.capacity()<source.size()) output.reserve(source.size());
    const auto distance_range=[&](const VegetationVisibilityChunk& chunk) {
        const double closest_x=std::clamp(camera_x,
            static_cast<double>(chunk.center_minimum[0]),
            static_cast<double>(chunk.center_maximum[0]));
        const double closest_z=std::clamp(camera_z,
            static_cast<double>(chunk.center_minimum[1]),
            static_cast<double>(chunk.center_maximum[1]));
        const double minimum=std::hypot(closest_x-camera_x,closest_z-camera_z);
        const double dx=std::max(std::abs(static_cast<double>(chunk.center_minimum[0])-camera_x),
            std::abs(static_cast<double>(chunk.center_maximum[0])-camera_x));
        const double dz=std::max(std::abs(static_cast<double>(chunk.center_minimum[1])-camera_z),
            std::abs(static_cast<double>(chunk.center_maximum[1])-camera_z));
        return std::array<double,2>{minimum,std::hypot(dx,dz)};
    };
    for(const auto& chunk:chunks) {
        const auto distances=distance_range(chunk);
        if(!frustum.visible(chunk.bounds)||distances[0]>maximum_distance||
            distances[1]<minimum_distance) {
            ++stats.rejected_chunks;
            continue;
        }
        const bool wholly_visible=frustum.fully_visible(chunk.bounds)&&
            distances[0]>=minimum_distance&&distances[1]<=maximum_distance;
        const auto first=source.begin()+static_cast<std::ptrdiff_t>(chunk.first);
        const auto last=first+static_cast<std::ptrdiff_t>(chunk.count);
        if(wholly_visible) {
            ++stats.bulk_chunks;
            output.insert(output.end(),first,last);
            continue;
        }
        ++stats.boundary_chunks;
        for(auto cursor=first;cursor!=last;++cursor) {
            ++stats.exact_tests;
            const double distance=std::hypot(static_cast<double>(cursor->position[0])-camera_x,
                static_cast<double>(cursor->position[2])-camera_z);
            if(frustum.visible(vegetation_instance_bounds(*cursor,radius,height))&&
                distance>=minimum_distance&&distance<=maximum_distance)
                output.push_back(*cursor);
        }
    }
    return stats;
}

inline VegetationVisibilityResult visible_vegetation_instances(
    std::span<const TerrainVegetationInstance> source,
    std::span<const VegetationVisibilityChunk> chunks,
    const MeshVisibilityFrustum& frustum,double camera_x,double camera_z,
    double minimum_distance,double maximum_distance,double radius,double height) {
    VegetationVisibilityResult result;
    const auto stats=append_visible_vegetation_instances(source,chunks,frustum,camera_x,camera_z,
        minimum_distance,maximum_distance,radius,height,result.instances);
    result.exact_tests=stats.exact_tests;
    return result;
}

} // namespace metroplex::graphics
