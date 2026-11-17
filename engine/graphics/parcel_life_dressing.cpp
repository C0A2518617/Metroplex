#include "engine/graphics/building_condition_band.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/building_surface_texture.h"
#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/broadleaf_tree.h"
#include <fstream>
#include "engine/assets/asset_builder.h"
#include "engine/graphics/coastal_props.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/liftback_palette.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/core/log.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace metroplex::graphics {
namespace {

bool debug_slope_enabled() {
    static const bool enabled = [] {
#if defined(_MSC_VER)
        char value[3]{};
        std::size_t length = 0;
        return getenv_s(&length, value, sizeof(value), "METROPLEX_DEBUG_SLOPE") == 0 &&
            value[0] == '1' && value[1] == '\0';
#else
        const char* value = std::getenv("METROPLEX_DEBUG_SLOPE");
        return value && value[0] == '1' && value[1] == '\0';
#endif
    }();
    return enabled;
}

constexpr double pi = 3.14159265358979323846;

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

float unit_random(std::uint64_t seed, std::uint64_t salt) noexcept {
    return static_cast<float>((splitmix64(seed ^ salt) >> 40U) & 0xFFFFFFU) /
        static_cast<float>(0x1000000U);
}

float signed_random(std::uint64_t seed, std::uint64_t salt) noexcept {
    return unit_random(seed, salt) * 2.0F - 1.0F;
}

using Color = std::array<float, 4>;

constexpr Color concrete{0.42F, 0.44F, 0.42F, 1.0F};
constexpr Color fence{0.18F, 0.22F, 0.21F, 1.0F};
constexpr Color white{0.82F, 0.83F, 0.78F, 1.0F};
constexpr Color blue{0.08F, 0.29F, 0.48F, 1.0F};
constexpr Color red{0.72F, 0.12F, 0.08F, 1.0F};
constexpr Color yellow{0.92F, 0.68F, 0.08F, 1.0F};
constexpr Color green{0.15F, 0.42F, 0.22F, 1.0F};
constexpr Color wood{0.48F, 0.30F, 0.15F, 1.0F};
constexpr Color metal{0.48F, 0.51F, 0.49F, 1.0F};
constexpr Color orange{0.92F, 0.31F, 0.08F, 1.0F};
constexpr Color charcoal{0.06F, 0.08F, 0.09F, 1.0F};
constexpr Color glass_dark{0.13F, 0.22F, 0.27F, 1.0F};
constexpr Color rubber{0.035F, 0.042F, 0.045F, 1.0F};
constexpr Color cream{0.88F, 0.84F, 0.70F, 1.0F};
constexpr Color galvanized{0.58F, 0.62F, 0.61F, 1.0F};
constexpr Color pale_blue{0.48F, 0.68F, 0.76F, 1.0F};
constexpr Color light_panel{0.95F, 0.91F, 0.72F, 1.0F};
constexpr Color skin{0.72F, 0.48F, 0.34F, 1.0F};
constexpr Color gravel{0.43F, 0.40F, 0.34F, 1.0F};
constexpr Color dirt{0.48F, 0.33F, 0.20F, 1.0F};
constexpr Color asphalt{0.20F, 0.22F, 0.22F, 1.0F};
constexpr Color yard_concrete{0.48F, 0.49F, 0.46F, 1.0F};
// Vegetation stays in a slightly desaturated Japanese streetscape palette so
// repeated lots read as a coherent miniature rather than a row of toy trees.
constexpr Color foliage_deep{0.10F, 0.25F, 0.16F, 1.0F};
constexpr Color foliage_mid{0.19F, 0.39F, 0.22F, 1.0F};
constexpr Color foliage_light{0.30F, 0.48F, 0.25F, 1.0F};

constexpr std::uint32_t authored_material_marker = 0x80000000U;

std::uint32_t material_flags(float reflectivity, float roughness,
    float emission = 0.0F) noexcept {
    const auto encode = [](float value) noexcept {
        return static_cast<std::uint32_t>(std::lround(
            std::clamp(value, 0.0F, 1.0F) * 255.0F));
    };
    return authored_material_marker | encode(reflectivity) |
        (encode(roughness) << 8U) | (encode(emission) << 16U);
}

std::uint32_t material_for(const Color& color) noexcept {
    if (color == metal || color == galvanized || color == fence)
        return material_flags(0.48F, 0.38F);
    if (color == glass_dark || color == pale_blue)
        return material_flags(0.54F, 0.20F);
    if (color == rubber || color == charcoal)
        return material_flags(0.04F, 0.91F);
    if (color == wood)
        return material_flags(0.04F, 0.86F);
    if (color == concrete || color == yard_concrete || color == gravel ||
        color == dirt || color == asphalt)
        return material_flags(0.03F, 0.92F);
    if (color == foliage_deep || color == foliage_mid ||
        color == foliage_light || color == green)
        return material_flags(0.01F, 0.96F);
    if (color == light_panel)
        return material_flags(0.18F, 0.42F, 0.48F);
    if (color == skin || color == cream || color == white)
        return material_flags(0.07F, 0.74F);
    return material_flags(0.24F, 0.52F,
        color == yellow ? 0.03F : 0.0F);
}

struct LocalPoint {
    float x = 0.0F;
    float z = 0.0F;
};

LocalPoint world_point(const building::ParcelRecord& parcel, float x, float z) noexcept {
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    return {static_cast<float>(parcel.footprint.center_x) + x * cosine - z * sine,
        static_cast<float>(parcel.footprint.center_z) + x * sine + z * cosine};
}

bool fits_inside_parcel(const building::ParcelRecord& parcel, float center_x, float center_z,
    float width, float depth, float heading = 0.0F) noexcept {
    const auto half_width = width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto c = std::abs(std::cos(heading));
    const auto s = std::abs(std::sin(heading));
    const auto extent_x = c * half_width + s * half_depth;
    const auto extent_z = s * half_width + c * half_depth;
    return width > 0.0F && depth > 0.0F &&
        center_x - extent_x >= -static_cast<float>(parcel.footprint.width * 0.5) + 0.005F &&
        center_x + extent_x <= static_cast<float>(parcel.footprint.width * 0.5) - 0.005F &&
        center_z - extent_z >= -static_cast<float>(parcel.footprint.depth * 0.5) + 0.005F &&
        center_z + extent_z <= static_cast<float>(parcel.footprint.depth * 0.5) - 0.005F;
}

bool valid_footprint(const building::ParcelFootprint& footprint) noexcept {
    return std::isfinite(footprint.center_x) &&
        std::isfinite(footprint.center_z) &&
        std::isfinite(footprint.width) &&
        std::isfinite(footprint.depth) &&
        std::isfinite(footprint.rotation) && footprint.width > 0.0 &&
        footprint.depth > 0.0;
}

building::ParcelFootprint inferred_building_occupancy(
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building) noexcept {
    const double parcel_area = std::max(0.01,
        parcel.footprint.width * parcel.footprint.depth);
    double floorplate_area = parcel_area * 0.55;
    if (building.floor_count > 0U && std::isfinite(building.floor_area) &&
        building.floor_area > 0.0) {
        floorplate_area = building.floor_area /
            static_cast<double>(building.floor_count);
    }
    // The development system currently budgets 55% coverage.  Imported and
    // legacy buildings can carry less precise floor area, so bound the
    // inferred rectangle rather than allowing it to consume the whole lot or
    // collapse to a point.  Exact authored dimensions override this context.
    const auto coverage = std::clamp(floorplate_area / parcel_area, 0.12, 0.92);
    const auto linear_scale = std::sqrt(coverage);
    auto footprint = parcel.footprint;
    footprint.width = std::max(0.10, parcel.footprint.width * linear_scale);
    footprint.depth = std::max(0.10, parcel.footprint.depth * linear_scale);
    return footprint;
}

bool footprint_clears_building(const building::ParcelRecord& parcel,
    const building::ParcelFootprint& occupied, float clearance,
    float center_x, float center_z, float width, float depth,
    float heading) noexcept {
    if (!valid_footprint(occupied)) return true;
    const auto center = world_point(parcel, center_x, center_z);
    building::ParcelFootprint candidate{};
    candidate.center_x = center.x;
    candidate.center_z = center.z;
    candidate.width = width;
    candidate.depth = depth;
    candidate.rotation = parcel.footprint.rotation + heading;
    auto expanded = occupied;
    const auto safe_clearance = std::isfinite(clearance) ?
        std::max(0.0F, clearance) : 0.25F;
    expanded.width += static_cast<double>(safe_clearance) * 2.0;
    expanded.depth += static_cast<double>(safe_clearance) * 2.0;
    return !building::parcel_footprints_overlap(expanded, candidate);
}

bool budget_allows(const ParcelLifeDressingMetrics& metrics,
    const ParcelLifeDressingBudget& budget, std::size_t vertices,
    std::size_t indices) noexcept {
    return metrics.props < budget.max_props &&
        vertices <= budget.max_vertices - std::min(metrics.vertices, budget.max_vertices) &&
        indices <= budget.max_indices - std::min(metrics.indices, budget.max_indices);
}

void append_vertex(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float local_x, float y, float local_z, const Color& color) {
    const auto point = world_point(parcel, local_x, local_z);
    RoadRenderVertex vertex{};
    vertex.position[0] = point.x;
    vertex.position[1] = y;
    vertex.position[2] = point.z;
    std::copy(color.begin(), color.end(), vertex.color);
    // Props share the authored-building stream.  A compact physical-material
    // signature preserves metal/glass/rubber/foliage contrast under the same
    // day/night lighting as the surrounding building instead of flattening
    // every small object into unlit vertex colour.
    vertex.road_profile = 0U;
    vertex.road_flags = material_for(color);
    vertex.asset_material = 0U;
    mesh.vertices.push_back(vertex);
    mesh.structural_values.push_back(0U);
}

void append_box_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float width, float height,
    float depth, float heading, const Color& color) {
    const auto half_width = width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto c = static_cast<float>(std::cos(heading));
    const auto s = static_cast<float>(std::sin(heading));
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t top = 0U; top < 2U; ++top) {
        for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
            const auto x = (corner == 0U || corner == 3U) ? -half_width : half_width;
            const auto z = corner < 2U ? -half_depth : half_depth;
            append_vertex(mesh, parcel, center_x + x * c - z * s,
                base_y + static_cast<float>(top) * height,
                center_z + x * s + z * c, color);
        }
    }
    constexpr std::uint32_t faces[]{0U, 1U, 2U, 0U, 2U, 3U, 4U, 6U, 5U,
        4U, 7U, 6U, 0U, 4U, 5U, 0U, 5U, 1U, 1U, 5U, 6U, 1U, 6U, 2U,
        2U, 6U, 7U, 2U, 7U, 3U, 3U, 7U, 4U, 3U, 4U, 0U};
    for (const auto face : faces) mesh.indices.push_back(base + face);
}

// A rectangular beam may climb or descend in the object's longitudinal
// profile.  It supplies cheap but genuinely shaped diagonals for bicycle
// frames, A-boards, braces and pitched canopies instead of approximating every
// object with vertical sticks.
void append_profile_beam_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float center_z,
    float along_begin, float y_begin, float along_end, float y_end,
    float thickness, float depth, float heading, const Color& color) {
    const float da = along_end - along_begin;
    const float dy = y_end - y_begin;
    const float length = std::hypot(da, dy);
    if (length <= 0.0001F || thickness <= 0.0F || depth <= 0.0F) return;
    const float profile_x = -dy / length * thickness * 0.5F;
    const float profile_y = da / length * thickness * 0.5F;
    const float lateral = depth * 0.5F;
    const float c = std::cos(heading);
    const float s = std::sin(heading);
    const auto add = [&](float along, float y, float profile_sign,
        float lateral_sign) {
        const float shifted_along = along + profile_x * profile_sign;
        const float shifted_lateral = lateral * lateral_sign;
        append_vertex(mesh, parcel,
            center_x + shifted_along * c - shifted_lateral * s,
            y + profile_y * profile_sign,
            center_z + shifted_along * s + shifted_lateral * c, color);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    add(along_begin, y_begin, -1.0F, -1.0F);
    add(along_end, y_end, -1.0F, -1.0F);
    add(along_end, y_end, 1.0F, -1.0F);
    add(along_begin, y_begin, 1.0F, -1.0F);
    add(along_begin, y_begin, -1.0F, 1.0F);
    add(along_end, y_end, -1.0F, 1.0F);
    add(along_end, y_end, 1.0F, 1.0F);
    add(along_begin, y_begin, 1.0F, 1.0F);
    constexpr std::array<std::uint32_t, 36U> faces{{
        0U,1U,2U, 0U,2U,3U, 4U,6U,5U, 4U,7U,6U,
        0U,4U,5U, 0U,5U,1U, 1U,5U,6U, 1U,6U,2U,
        2U,6U,7U, 2U,7U,3U, 3U,7U,4U, 3U,4U,0U}};
    for (const auto face : faces) mesh.indices.push_back(base + face);
}

void append_frustum_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float bottom_radius,
    float top_radius, float height, float heading, const Color& color) {
    constexpr std::uint32_t sides = 8U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto tau = static_cast<float>(pi * 2.0);
    for (std::uint32_t cap = 0U; cap < 2U; ++cap) {
        for (std::uint32_t side = 0U; side < sides; ++side) {
            const auto angle = tau * static_cast<float>(side) / static_cast<float>(sides);
            const auto radius = cap == 0U ? bottom_radius : top_radius;
            append_vertex(mesh, parcel, center_x + radius * std::cos(angle + heading),
                base_y + static_cast<float>(cap) * height,
                center_z + radius * std::sin(angle + heading), color);
        }
    }
    append_vertex(mesh, parcel, center_x, base_y, center_z, color);
    append_vertex(mesh, parcel, center_x, base_y + height, center_z, color);
    const auto bottom_center = base + sides * 2U;
    const auto top_center = bottom_center + 1U;
    for (std::uint32_t side = 0U; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {base + side, base + sides + side,
            base + sides + next, base + side, base + sides + next, base + next,
            bottom_center, base + next, base + side,
            top_center, base + sides + side, base + sides + next});
    }
}

void append_cylinder_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float radius, float height,
    float heading, const Color& color) {
    append_frustum_geometry(mesh, parcel, center_x, base_y, center_z, radius, radius,
        height, heading, color);
}

// A wheel is a deliberately thin, eight-sided vertical disk.  It gives bikes
// and scooters a strong near-camera silhouette while costing the same vertex
// budget as one small cylinder.
void append_wheel_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float radius, float thickness,
    float heading, const Color& color) {
    constexpr std::uint32_t sides = 8U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto tau = static_cast<float>(pi * 2.0);
    const auto half_thickness = thickness * 0.5F;
    const auto c = static_cast<float>(std::cos(heading));
    const auto s = static_cast<float>(std::sin(heading));
    for (std::uint32_t face = 0U; face < 2U; ++face) {
        const auto local_depth = face == 0U ? -half_thickness : half_thickness;
        for (std::uint32_t side = 0U; side < sides; ++side) {
            const auto angle = tau * static_cast<float>(side) / static_cast<float>(sides);
            const auto x = radius * std::cos(angle);
            const auto y = base_y + radius + radius * std::sin(angle);
            const auto z = local_depth;
            append_vertex(mesh, parcel, center_x + x * c - z * s, y,
                center_z + x * s + z * c, color);
        }
    }
    append_vertex(mesh, parcel, center_x - half_thickness * s, base_y + radius,
        center_z + half_thickness * c, color);
    append_vertex(mesh, parcel, center_x + half_thickness * s, base_y + radius,
        center_z - half_thickness * c, color);
    const auto first_center = base + sides * 2U;
    const auto second_center = first_center + 1U;
    for (std::uint32_t side = 0U; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {base + side, base + next,
            base + sides + next, base + side, base + sides + next,
            base + sides + side, first_center, base + next, base + side,
            second_center, base + sides + side, base + sides + next});
    }
}

// Private parking uses the same full-size near model as moving traffic,
// including its glass, wheel arches, trim and material assignments.
RoadRenderMesh build_vehicle_geometry(
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float heading,
    ParcelLifePropFamily family, const Color& body_color) {
    const std::uint8_t style=family==ParcelLifePropFamily::ParkedKei?0U:
        family==ParcelLifePropFamily::ParkedSedan?1U:
        family==ParcelLifePropFamily::ParkedVan?4U:5U;
    const auto p=world_point(parcel,center_x,center_z);
    return build_parked_road_vehicle_visual(style,p.x,p.z,base_y,
        parcel.footprint.rotation+heading-pi*.5,body_color);
}

void append_person_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float height, float heading, const Color& clothes,
    const Color& skin_color) {
    const auto p=world_point(parcel,center_x,center_z);
    product::Builder person{mesh,p.x,base_y,p.z,parcel.footprint.rotation+heading,30U};
    product::append_pedestrian(person,0,17U,clothes,false);
    (void)height;(void)skin_color;
}

void append_tree_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float height, float canopy_radius,
    std::uint8_t silhouette, const Color& canopy) {
    const auto seed=splitmix64(std::bit_cast<std::uint32_t>(center_x)) ^
        splitmix64(std::bit_cast<std::uint32_t>(center_z));
    auto shaded=canopy;
    for(unsigned c=0;c<3;++c) shaded[c]*=.66F;
    const auto start=mesh.vertices.size();
    append_broadleaf_tree(mesh,center_x,base_y,center_z,height,canopy_radius,
        seed,silhouette,shaded,canopy);
    const double c=std::cos(parcel.footprint.rotation),s=std::sin(parcel.footprint.rotation);
    for(auto index=start;index<mesh.vertices.size();++index) {
        auto& vertex=mesh.vertices[index];
        const auto p=world_point(parcel,vertex.position[0],vertex.position[2]);
        vertex.position[0]=p.x; vertex.position[2]=p.z;
        if((vertex.asset_material&0x0c000000U)!=0x0c000000U) continue;
        const double nx=((vertex.asset_material>>16U)&31U)*2.0/31.0-1.0;
        const double nz=((vertex.asset_material>>21U)&31U)*2.0/31.0-1.0;
        const double ny=1.0-std::abs(nx)-std::abs(nz);
        const double rx=nx*c-nz*s,rz=nx*s+nz*c;
        const double norm=std::abs(rx)+std::abs(ny)+std::abs(rz);
        const auto nu=static_cast<std::uint32_t>((rx/norm*.5+.5)*31+.5);
        const auto nv=static_cast<std::uint32_t>((rz/norm*.5+.5)*31+.5);
        vertex.asset_material=(vertex.asset_material&~0x03ff0000U)|(nu<<16U)|(nv<<21U);
    }
}

void append_plane_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float width, float height,
    float heading, const Color& color) {
    const auto half_width = width * 0.5F;
    const auto c = static_cast<float>(std::cos(heading));
    const auto s = static_cast<float>(std::sin(heading));
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto [x, y] : std::array<LocalPoint, 4U>{LocalPoint{-half_width, 0.0F},
        LocalPoint{half_width, 0.0F}, LocalPoint{half_width, height},
        LocalPoint{-half_width, height}}) {
        append_vertex(mesh, parcel, center_x + x * c, base_y + y,
            center_z + x * s, color);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

// One flat trapezoid, clipped only when the runtime provides a legal property
// polygon. The base sits 18 mm above terrain; functional overlays use separate
// 40 mm levels, without compensating city-only elevation or duplicate owners.
void append_ground_patch_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float frontage_width, float back_width, float depth,
    float heading, const Color& color,
    std::span<const parcel_ground::Point> boundary = {}) {
    const auto c = static_cast<float>(std::cos(heading));
    const auto s = static_cast<float>(std::sin(heading));
    const auto half_front = frontage_width * 0.5F;
    const auto half_back = back_width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    if(!boundary.empty()) {
        parcel_ground::Polygon polygon;
        for(const auto p:std::array<LocalPoint,4>{{{-half_front,-half_depth},
            {half_front,-half_depth},{half_back,half_depth},{-half_back,half_depth}}}) {
            const auto world=world_point(parcel,center_x+p.x*c-p.z*s,center_z+p.x*s+p.z*c);
            polygon.push_back({world.x,world.z});
        }
        polygon=parcel_ground::intersect(std::move(polygon),boundary);
        const double pc=std::cos(parcel.footprint.rotation),ps=std::sin(parcel.footprint.rotation);
        for(const auto p:polygon) {
            const double dx=p[0]-parcel.footprint.center_x,dz=p[1]-parcel.footprint.center_z;
            const float x=static_cast<float>(dx*pc+dz*ps),z=static_cast<float>(-dx*ps+dz*pc);
            append_vertex(mesh,parcel,x,base_y+.018F,z,color);
            auto& v=mesh.vertices.back();
            v.road_coordinates[0]=.5F+((x-center_x)*c+(z-center_z)*s)/std::max(.01F,frontage_width);
            v.road_coordinates[1]=.5F+(-(x-center_x)*s+(z-center_z)*c)/std::max(.01F,depth);
        }
        for(std::uint32_t i=1;i+1<polygon.size();++i)
            mesh.indices.insert(mesh.indices.end(),{base,base+i+1,base+i});
        return;
    }
    const auto add_point = [&](float x, float z) {
        // A finished surface is just above terrain/foundation contact. Eight
        // centimetres here buried wheels and demanded a second city-only lift.
        append_vertex(mesh, parcel, center_x + x * c - z * s,
            base_y + 0.018F, center_z + x * s + z * c, color);
    };
    add_point(-half_front, -half_depth);
    add_point(half_front, -half_depth);
    add_point(half_back, half_depth);
    add_point(-half_back, half_depth);
    // Normalized patch coordinates let the shared material shader preserve a
    // readable weathered edge and, for hard surfaces, broad paving joints.
    // The previous all-zero coordinates made a textured forecourt look like
    // an arbitrary rectangle cut out of one endless photograph.
    mesh.vertices[base + 0U].road_coordinates[0] = 0.0F;
    mesh.vertices[base + 0U].road_coordinates[1] = 0.0F;
    mesh.vertices[base + 1U].road_coordinates[0] = 1.0F;
    mesh.vertices[base + 1U].road_coordinates[1] = 0.0F;
    mesh.vertices[base + 2U].road_coordinates[0] = 1.0F;
    mesh.vertices[base + 2U].road_coordinates[1] = 1.0F;
    mesh.vertices[base + 3U].road_coordinates[0] = 0.0F;
    mesh.vertices[base + 3U].road_coordinates[1] = 1.0F;
    // Match the existing road top-surface winding so the patch faces upward
    // under the renderer's back-face culling convention.
    mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U,
        base, base + 3U, base + 2U});
}

#include "engine/graphics/parcel_prop_details.h"

template <typename Append>
bool try_prop_impl(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    const ParcelLifeDressingBudget& budget, ParcelLifeDressingMetrics& metrics,
    ParcelLifePropFamily family, std::size_t vertex_count, std::size_t index_count,
    Append&& append) {
    if (budget.family_filter.has_value() && *budget.family_filter != family)
        return false;
    if (!budget_allows(metrics, budget, vertex_count, index_count)) {
        ++metrics.budget_rejected;
        return false;
    }
    const auto old_vertices = mesh.vertices.size();
    const auto old_indices = mesh.indices.size();
    const auto old_structural = mesh.structural_values.size();
    if (!append()) {
        mesh.vertices.resize(old_vertices);
        mesh.indices.resize(old_indices);
        mesh.structural_values.resize(old_structural);
        return false;
    }
    const auto added_vertices = mesh.vertices.size() - old_vertices;
    const auto added_indices = mesh.indices.size() - old_indices;
    // The declared cost is the production LOD contract.  A future detail edit
    // must not silently overrun the per-parcel cap before its reservation is
    // updated; reject and roll back the complete logical prop instead.
    if (added_vertices > vertex_count || added_indices > index_count ||
        mesh.structural_values.size() != mesh.vertices.size()) {
        mesh.vertices.resize(old_vertices);
        mesh.indices.resize(old_indices);
        mesh.structural_values.resize(old_structural);
        ++metrics.budget_rejected;
        return false;
    }
    metrics.vertices += added_vertices;
    metrics.indices += added_indices;
    ++metrics.props;
    const auto family_index = static_cast<std::size_t>(family);
    ++metrics.family_counts[family_index];
    metrics.family_vertices[family_index] += added_vertices;
    metrics.family_indices[family_index] += added_indices;
    (void)parcel;
    return true;
}

float use_density(const building::ParcelRecord& parcel,
    const building::BuildingEntity& building) noexcept {
    float result = 0.0F;
    switch (building.land_use) {
    case building::BuildingUse::Residential: result = 0.54F; break;
    case building::BuildingUse::Commercial: result = 0.72F; break;
    case building::BuildingUse::Industrial: result = 0.62F; break;
    case building::BuildingUse::Mixed: result = 0.64F; break;
    case building::BuildingUse::Office: result = 0.43F; break;
    }
    const auto area_factor = std::clamp(static_cast<float>(parcel.area / 800.0),
        0.60F, 1.18F);
    const auto density_factor = 0.88F + 0.12F * static_cast<float>(building.development_level);
    return std::clamp(result * area_factor * density_factor *
        static_cast<float>(std::clamp(parcel.road_access + 0.35, 0.45, 1.25)), 0.10F, 0.95F);
}

float occupied_activity(const building::BuildingEntity& building) noexcept {
    const auto capacity = building.residential_capacity +
        building.commercial_capacity + building.industrial_capacity +
        building.office_capacity;
    const auto occupancy = building.residential_occupancy +
        building.commercial_occupancy + building.industrial_occupancy +
        building.office_occupancy;
    if (!std::isfinite(capacity) || !std::isfinite(occupancy) || capacity <= 0.01)
        return 1.0F;
    return std::clamp(static_cast<float>(occupancy / capacity), 0.0F, 1.0F);
}

std::uint8_t occupied_activity_band(
    const building::BuildingEntity& building) noexcept {
    const auto activity = occupied_activity(building);
    if (activity < 0.08F) return 0U;  // empty
    if (activity < 0.42F) return 1U;  // quiet
    if (activity < 0.78F) return 2U;  // occupied
    return 3U;                        // busy
}

float occupied_activity_for_visuals(
    const building::BuildingEntity& building) noexcept {
    constexpr std::array<float, 4U> activity{{0.0F, 0.28F, 0.62F, 1.0F}};
    return activity[occupied_activity_band(building)];
}

bool selected(std::uint64_t seed, std::uint64_t salt, float chance) noexcept {
    return unit_random(seed, salt) < std::clamp(chance, 0.0F, 1.0F);
}

} // namespace

std::uint64_t parcel_life_dressing_revision(
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building) noexcept {
    auto hash = 1469598103934665603ULL;
    const auto mix = [&](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    mix(0x50415243454C4C46ULL); // PARCELLF visual contract v1
    mix(parcel.id);
    mix(std::bit_cast<std::uint64_t>(parcel.footprint.center_x));
    mix(std::bit_cast<std::uint64_t>(parcel.footprint.center_z));
    mix(std::bit_cast<std::uint64_t>(parcel.footprint.width));
    mix(std::bit_cast<std::uint64_t>(parcel.footprint.depth));
    mix(std::bit_cast<std::uint64_t>(parcel.footprint.rotation));
    mix(std::bit_cast<std::uint64_t>(parcel.area));
    mix(std::bit_cast<std::uint64_t>(parcel.road_access));
    mix(building.id);
    mix(building.asset_id);
    mix(building.variation_seed);
    mix(static_cast<std::uint8_t>(building.land_use));
    mix(static_cast<std::uint8_t>(building.development_level));
    mix(static_cast<std::uint8_t>(building.lifecycle));
    mix(building.floor_count);
    mix(parcel_life_age_band(building));
    mix(building_condition_band(building));
    mix(building.construction_year);
    mix(std::bit_cast<std::uint64_t>(building.floor_area));

    const double capacity = building.residential_capacity +
        building.commercial_capacity + building.industrial_capacity +
        building.office_capacity;
    // Capacity normally changes only at construction/redevelopment, so retain
    // its exact value. Occupancy is continuously smoothed; selection consumes
    // this exact same four-state activity band, so the mesh and revision can
    // neither diverge nor trigger a whole-city rebuild at every tiny change.
    mix(std::bit_cast<std::uint64_t>(capacity));
    mix(occupied_activity_band(building));
    return hash;
}

void collect_yard_plants(ParcelLifeDressingContext& context,const assets::AssetDocument& document,
    float scale,float offset_x,float offset_z) {
    context.yard_plants.clear();
    for (const auto& object:document.objects) {
        const bool pit=object.name.find("detached tree pit")!=std::string::npos;
        const bool wall_bed=object.name.find("detached wall planting bed")!=std::string::npos;
        const bool gate_bed=object.name.find("detached gate planting bed")!=std::string::npos;
        const bool carport_roof=object.name.find("carport polycarbonate roof")!=std::string::npos;
        if (carport_roof) {
            context.yard_plants.push_back({object.position[0]*scale+offset_x,object.position[2]*scale+offset_z,2.F});
            continue;
        }
        if (!pit && !wall_bed && !gate_bed) continue;
        const auto at=[&](float x,float z,float kind) {
            context.yard_plants.push_back({x*scale+offset_x,z*scale+offset_z,kind});
        };
        if (pit) at(object.position[0],object.position[2],0.F);
        else if (gate_bed) at(object.position[0],object.position[2],1.F);
        else {
            const int count=std::clamp(static_cast<int>(std::lround(object.dimensions[0]/1.3F)),1,4);
            for (int i=0;i<count;++i)
                at(object.position[0]+(i+.5F-count*.5F)*object.dimensions[0]/count,object.position[2],1.F);
        }
    }
}

static ParcelLifeDressingMetrics append_parcel_life_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& original_parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y,
    const ParcelLifeDressingContext& context, IndividualVisualBatch* individuals) {
    const CityDetailTuningScope tuning_scope;
    auto parcel=original_parcel;
    double site_offset_x=0,site_offset_z=0;
    if(context.ground_boundary.size()>=3) {
        const double c=std::cos(parcel.footprint.rotation),s=std::sin(parcel.footprint.rotation);
        double min_x=1e30,max_x=-1e30,min_z=1e30,max_z=-1e30;
        for(const auto p:context.ground_boundary) {
            const double dx=p[0]-parcel.footprint.center_x,dz=p[1]-parcel.footprint.center_z;
            const double x=dx*c+dz*s,z=-dx*s+dz*c;
            min_x=std::min(min_x,x);max_x=std::max(max_x,x);
            min_z=std::min(min_z,z);max_z=std::max(max_z,z);
        }
        site_offset_x=(min_x+max_x)*.5;site_offset_z=(min_z+max_z)*.5;
        parcel.footprint.center_x+=site_offset_x*c-site_offset_z*s;
        parcel.footprint.center_z+=site_offset_x*s+site_offset_z*c;
        parcel.footprint.width=max_x-min_x;parcel.footprint.depth=max_z-min_z;
    }
    ParcelLifeDressingMetrics metrics{};
    if (mesh.structural_values.size() != mesh.vertices.size())
        mesh.structural_values.resize(mesh.vertices.size(), 0U);
    if (!context.building_mesh_present ||
        building.lifecycle == building::BuildingLifecycleState::Vacant ||
        building.lifecycle == building::BuildingLifecycleState::Planned ||
        building.lifecycle == building::BuildingLifecycleState::UnderConstruction ||
        building.lifecycle == building::BuildingLifecycleState::Demolished)
        return metrics;
    if (!std::isfinite(parcel.footprint.center_x) ||
        !std::isfinite(parcel.footprint.center_z) ||
        !std::isfinite(parcel.footprint.rotation) ||
        !std::isfinite(parcel.footprint.width) || !std::isfinite(parcel.footprint.depth) ||
        !std::isfinite(ground_y) ||
        parcel.footprint.width <= 0.0 || parcel.footprint.depth <= 0.0)
        return metrics;

    // Experimental far overview lots: one terrain-following ground fan per
    // site, with every band, wall and small detail suppressed. Terrain that
    // bulges above or sinks below the fan's vertex heights between the
    // samples would bury or shadow that plane, so unsupported lots keep the
    // full traditional output instead.
    bool far_coarse_active = context.far_coarse_ground;
    if (far_coarse_active && context.sample_ground_height) {
        const parcel_ground::Polygon far_boundary = context.ground_boundary.size() >= 3U ?
            context.ground_boundary : parcel_ground::corners(parcel.footprint);
        bool supported = far_boundary.size() >= 3U;
        float vertex_low = std::numeric_limits<float>::infinity();
        float vertex_high = -vertex_low;
        for (const auto point : far_boundary) {
            const auto h = context.sample_ground_height(point[0], point[1]);
            if (!std::isfinite(h)) { supported = false; break; }
            vertex_low = std::min(vertex_low, h);
            vertex_high = std::max(vertex_high, h);
        }
        if (supported) {
            double centre_x = 0.0, centre_z = 0.0;
            for (const auto point : far_boundary) { centre_x += point[0]; centre_z += point[1]; }
            centre_x /= static_cast<double>(far_boundary.size());
            centre_z /= static_cast<double>(far_boundary.size());
            const auto probe = [&](double x, double z) {
                const auto h = context.sample_ground_height(x, z);
                supported = supported && std::isfinite(h) &&
                    h >= vertex_low - 0.12F && h <= vertex_high + 0.12F;
            };
            // Edge and diagonal midpoints plus the centroid bound interior
            // bulges for bilinear terrain between the fan's vertices.
            for (std::size_t i = 0U; i < far_boundary.size(); ++i) {
                const auto a = far_boundary[i];
                const auto b = far_boundary[(i + 1U) % far_boundary.size()];
                probe((a[0] + b[0]) * .5, (a[1] + b[1]) * .5);
            }
            if (far_boundary.size() == 4U) {
                probe((far_boundary[0][0] + far_boundary[2][0]) * .5,
                    (far_boundary[0][1] + far_boundary[2][1]) * .5);
                probe((far_boundary[1][0] + far_boundary[3][0]) * .5,
                    (far_boundary[1][1] + far_boundary[3][1]) * .5);
            }
            probe(centre_x, centre_z);
        }
        far_coarse_active = supported;
    }

    if(!far_coarse_active && !context.authored_complete_site &&
        (context.townhouse_frontage || context.piloti_frontage || context.photo_detached_index>=0)) {
        constexpr auto family=ParcelLifePropFamily::ResidentialDriveway;
        if(budget.family_filter && *budget.family_filter!=family)return metrics;
        RoadRenderMesh lot;
        const auto visual_seed=building.variation_seed==0?building.id:building.variation_seed;
        const auto parts=context.photo_detached_index>=0 ?
            photo_detached_lot::append(lot,original_parcel,context,ground_y,visual_seed) : context.piloti_frontage ?
            piloti_lot::append(lot,original_parcel,context,ground_y,visual_seed) :
            append_townhouse_lot(lot,original_parcel,context,ground_y,visual_seed);
        if(lot.vertices.size()>budget.max_vertices || lot.indices.size()>budget.max_indices || parts>budget.max_props)return metrics;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(),lot.vertices.begin(),lot.vertices.end());
        mesh.structural_values.insert(mesh.structural_values.end(),lot.structural_values.begin(),lot.structural_values.end());
        for(auto i:lot.indices)mesh.indices.push_back(base+i);
        metrics.vertices=lot.vertices.size();metrics.indices=lot.indices.size();
        metrics.props=parts;
        const auto family_index=static_cast<std::size_t>(family);
        metrics.family_counts[family_index]=metrics.props;
        metrics.family_vertices[family_index]=metrics.vertices;
        metrics.family_indices[family_index]=metrics.indices;
        return metrics; // no competing random fences, vehicles or garden props
    }

    const auto original_seed=seed;
    seed = splitmix64(seed ^ parcel.id ^ (building.id << 1U) ^
        (static_cast<std::uint64_t>(building.land_use) << 56U));
    std::uint64_t vehicle_ordinal=0U,person_ordinal=0U,tree_ordinal=0U;
    const auto record_individual=[&](std::vector<IndividualVisualRange>& output,std::uint32_t source,
            std::uint64_t domain,std::uint64_t ordinal,std::size_t first_vertex,std::size_t first_index,float x,float z) {
        auto id=splitmix64(building.id ^ splitmix64(domain+ordinal));if(!id)id=1U;
        const auto position=world_point(parcel,x,z);
        const auto range=make_individual_visual_range(mesh,id,source,{position.x,ground_y,position.z},first_vertex,first_index);
        append_individual_visual(*individuals,output,mesh,range);
    };
    // A block-scale surface family gives neighbouring parcels a shared street
    // character, while the parcel seed still varies individual approaches.
    const auto block_x = static_cast<std::int64_t>(
        std::floor(original_parcel.footprint.center_x / 160.0));
    const auto block_z = static_cast<std::int64_t>(
        std::floor(original_parcel.footprint.center_z / 160.0));
    const auto block_style = splitmix64(
        static_cast<std::uint64_t>(block_x) * 0x9E3779B97F4A7C15ULL ^
        static_cast<std::uint64_t>(block_z) * 0xBF58476D1CE4E5B9ULL);
    const auto detail_tuning = city_detail_tuning();
    const auto site_age=parcel_life_age_band(building);
    // Saved construction year owns architectural vocabulary; lifecycle age
    // only describes accumulation. Unknown legacy dates preserve old styling.
    const bool traditional_site=building.construction_year!=0 && building.construction_year<1960;
    const bool contemporary_site=building.construction_year>=1990;
    const auto local_density=std::isfinite(context.detail_density)?std::clamp(context.detail_density,0.F,2.F):1.F;
    const auto density = use_density(parcel, building) * detail_tuning.parcel_density * local_density *
        (1.F+.10F*site_age);
    const auto occupancy_activity = occupied_activity_for_visuals(building);
    std::array<std::optional<std::size_t>,ParcelLifePropFamilyCount> recorded_placement{};
    const auto recorded_limit=[&](ParcelLifePropFamily family) -> std::size_t {
        if(context.ground_boundary.empty())return budget.max_props;
        auto& cached=recorded_placement[static_cast<std::size_t>(family)];
        if(!cached) {
            auto original_context=context;original_context.ground_boundary.clear();
            ParcelLifeDressingBudget probe_budget{};
            probe_budget.family_filter=family;probe_budget.max_vertices=0;probe_budget.max_indices=0;
            RoadRenderMesh no_geometry;
            // A zero-budget probe reaches the exact original placement gate,
            // then rejects before emitting any geometry. Extended paving must
            // not create a new fleet or extra pedestrians as a side effect.
            const auto probe=append_parcel_life_dressing(no_geometry,original_parcel,building,
                original_seed,probe_budget,ground_y,original_context);
            cached=probe.budget_rejected;
        }
        return *cached;
    };
    const auto width = static_cast<float>(parcel.footprint.width);
    const auto depth = static_cast<float>(parcel.footprint.depth);
    // Parcel/building coordinates use local +Z as the road-facing frontage.
    // Keep rear vegetation/industrial storage on -Z and storefront cues on
    // +Z so authored and fallback buildings share one orientation contract.
    const auto front_z = depth * 0.5F;
    const auto back_z = -depth * 0.5F;
    const auto inferred_occupancy = inferred_building_occupancy(original_parcel, building);
    const auto& building_occupancy = context.building_occupancy.has_value() &&
        valid_footprint(*context.building_occupancy) ?
        *context.building_occupancy : inferred_occupancy;
    const bool urban_residential=building.land_use==building::BuildingUse::Residential &&
        building.floor_count>=3U;
    const bool compact_home=building.land_use==building::BuildingUse::Residential &&
        !urban_residential && original_parcel.footprint.width<=12.0 &&
        original_parcel.footprint.depth<=20.0;
    const bool urban_access=building.land_use==building::BuildingUse::Residential || building.land_use==building::BuildingUse::Commercial ||
        building.land_use==building::BuildingUse::Office || building.land_use==building::BuildingUse::Mixed;
    const double parcel_c=std::cos(parcel.footprint.rotation),parcel_s=std::sin(parcel.footprint.rotation);
    const double building_dx=building_occupancy.center_x-parcel.footprint.center_x;
    const double building_dz=building_occupancy.center_z-parcel.footprint.center_z;
    const float occupied_x=static_cast<float>(building_dx*parcel_c+building_dz*parcel_s);
    const float occupied_z=static_cast<float>(-building_dx*parcel_s+building_dz*parcel_c);
    const double relative_heading=building_occupancy.rotation-parcel.footprint.rotation;
    const float occupied_half_depth=static_cast<float>((std::abs(std::sin(relative_heading))*
        building_occupancy.width+std::abs(std::cos(relative_heading))*building_occupancy.depth)*.5);
    const float entrance_width=std::min(1.65F,width*.30F);
    const float entrance_limit=std::max(0.F,width*.5F-entrance_width*.5F-std::min(.11F,width*.05F));
    const bool authored_entrance=context.entrance_local &&
        std::isfinite((*context.entrance_local)[0]) && std::isfinite((*context.entrance_local)[1]);
    const float entrance_x=std::clamp(authored_entrance ? (*context.entrance_local)[0]-static_cast<float>(site_offset_x) : occupied_x,
        -entrance_limit,entrance_limit);
    const float entrance_back=std::clamp(authored_entrance ? (*context.entrance_local)[1]-static_cast<float>(site_offset_z)-.05F :
        occupied_z+occupied_half_depth-.10F,
        back_z+std::min(.11F,depth*.05F),front_z-std::min(.12F,depth*.05F));
    const float frontage_margin=context.ground_boundary.empty() ? std::min(.10F,depth*.04F) : 0.F;
    const float entrance_depth=std::max(.001F,front_z-frontage_margin-entrance_back);
    const float entrance_z=entrance_back+entrance_depth*.5F;
    auto entrance_occupancy=parcel.footprint;
    const auto entrance_world=world_point(parcel,entrance_x,entrance_z);
    entrance_occupancy.center_x=entrance_world.x;entrance_occupancy.center_z=entrance_world.z;
    entrance_occupancy.width=entrance_width;entrance_occupancy.depth=entrance_depth;
    // This local callable deliberately shadows the old bounds-only helper so
    // every existing logical prop gets the building-clearance gate. Ground
    // treatments use fits_inside_parcel explicitly: paving may continue below
    // a structure, while raised detail and street furniture may not.
    std::optional<building::ParcelFootprint> cycle_court_occupancy;
    // Small frontage uses share a deliberately shallow row. Reserving their
    // selected footprints prevents a bicycle, shop board and vending machine
    // from occupying the same corner on a narrow Japanese shop lot.
    std::vector<building::ParcelFootprint> frontage_occupancy;
    const auto fits = [&](const building::ParcelRecord& candidate_parcel,
        float center_x, float center_z, float object_width,
        float object_depth, float heading = 0.0F,bool walking = false) {
        if(!context.ground_boundary.empty()) {
            const auto p=world_point(candidate_parcel,center_x,center_z);
            const auto rectangle=parcel_ground::corners({p.x,p.z,object_width,object_depth,
                candidate_parcel.footprint.rotation+heading});
            for(const auto corner:rectangle)
                if(!parcel_ground::contains(context.ground_boundary,corner))return false;
        }
        return fits_inside_parcel(candidate_parcel, center_x, center_z,
                object_width, object_depth, heading) &&
            footprint_clears_building(candidate_parcel, building_occupancy,
                context.building_clearance, center_x, center_z,
                object_width, object_depth, heading) &&
            (!urban_access || walking || footprint_clears_building(candidate_parcel,
                entrance_occupancy,.05F,center_x,center_z,object_width,object_depth,heading)) &&
            (!cycle_court_occupancy || footprint_clears_building(
                candidate_parcel, *cycle_court_occupancy, 0.12F,
                center_x, center_z, object_width, object_depth, heading)) &&
            std::all_of(frontage_occupancy.begin(),frontage_occupancy.end(),
                [&](const auto& occupied) {
                    return footprint_clears_building(candidate_parcel,occupied,.08F,
                        center_x,center_z,object_width,object_depth,heading);
                });
    };
    // Each logical prop is translated as one rigid object to the terrain
    // sampled beneath its geometry centroid. This prevents wheels/posts from
    // floating on sloped parcels without shearing the prop itself.
    const auto try_prop = [&](RoadRenderMesh& target,
        const building::ParcelRecord& candidate_parcel,
        const ParcelLifeDressingBudget& candidate_budget,
        ParcelLifeDressingMetrics& candidate_metrics,
        ParcelLifePropFamily family, std::size_t vertex_count,
        std::size_t index_count, auto&& append) {
        const bool surface_family=family==ParcelLifePropFamily::ResidentialGravel ||
            family==ParcelLifePropFamily::ResidentialDriveway || family==ParcelLifePropFamily::PavedForecourt ||
            family==ParcelLifePropFamily::IndustrialYard;
        if ((context.surface_only || far_coarse_active) && !surface_family) return false;
        if (!surface_family && (detail_tuning.parcel_density <= 0.F || local_density<=0.F)) return false;
        if(candidate_budget.family_filter && *candidate_budget.family_filter!=family)return false;
        if(!surface_family && candidate_metrics.family_counts[static_cast<std::size_t>(family)]>=recorded_limit(family))return false;
        const auto first_vertex = target.vertices.size();
        if (!try_prop_impl(target, candidate_parcel, candidate_budget,
                candidate_metrics, family, vertex_count, index_count,
                append)) return false;
        const bool small_prop=family==ParcelLifePropFamily::Bicycle || family==ParcelLifePropFamily::Scooter ||
            family==ParcelLifePropFamily::Mailbox || family==ParcelLifePropFamily::GarbageNet ||
            family==ParcelLifePropFamily::VendingMachine || family==ParcelLifePropFamily::BannerFlag ||
            family==ParcelLifePropFamily::SandwichBoard || family==ParcelLifePropFamily::TrafficCone ||
            family==ParcelLifePropFamily::SmallBin || family==ParcelLifePropFamily::Pallet ||
            family==ParcelLifePropFamily::Drum || family==ParcelLifePropFamily::Bollard ||
            family==ParcelLifePropFamily::Planter || family==ParcelLifePropFamily::BikeRack ||
            family==ParcelLifePropFamily::AirConditioner;
        if(small_prop)for(auto index=first_vertex;index<target.vertices.size();++index)
            target.vertices[index].asset_material|=optional_city_prop_material_marker;
        if (context.sample_ground_height && surface_family) {
            // Durable paving follows the actual heightfield at each corner.
            // A single rigid centroid lift can bury an entire uphill half-lot.
            for(auto index=first_vertex;index<target.vertices.size();++index) {
                auto& vertex=target.vertices[index];
                const auto sampled=context.sample_ground_height(vertex.position[0],vertex.position[2]);
                if(std::isfinite(sampled))vertex.position[1]+=sampled-ground_y;
            }
        } else if (context.sample_ground_height && target.vertices.size() > first_vertex) {
            double center_x = 0.0;
            double center_z = 0.0;
            for (auto index = first_vertex; index < target.vertices.size(); ++index) {
                center_x += target.vertices[index].position[0];
                center_z += target.vertices[index].position[2];
            }
            const auto count = static_cast<double>(target.vertices.size() - first_vertex);
            center_x /= count;
            center_z /= count;
            const auto sampled = context.sample_ground_height(center_x, center_z);
            if (std::isfinite(sampled)) {
                const auto offset = sampled - ground_y;
                for (auto index = first_vertex; index < target.vertices.size(); ++index)
                    target.vertices[index].position[1] += offset;
            }
        }
        return true;
    };
    if (context.authored_complete_site) {
        // Generated buildings own their details, but the property underneath
        // them still needs a terrain-following base. Worlds may opt into an
        // explicit base choice without replacing the document's site details.
        // Standard game trees and shrubs for generated detached yards. The
        // generator only supplies anchors (tree pit and planting beds).
        for (std::size_t plant=0;plant<context.yard_plants.size();++plant) {
            if (far_coarse_active) break; // coarse overview lots drop yard plants
            const auto& a=context.yard_plants[plant];
            const float x=a[0]-static_cast<float>(site_offset_x),z=a[1]-static_cast<float>(site_offset_z),base=context.yard_base_height.value_or(ground_y);
            const auto plant_seed=splitmix64(original_seed^(0x59415244ULL+plant));
            if (a[2]>1.5F) {
                // A car under the carport: the shared parked-vehicle model.
                const auto pick=plant_seed%5U;
                const auto family=pick<2U ? ParcelLifePropFamily::ParkedKei : ParcelLifePropFamily::ParkedSedan;
                const Color paint=pick==0U ? blue : pick==1U ? white : pick==2U ? charcoal : pick==3U ? white : Color{.45F,.46F,.48F,1.F};
                const auto placed=build_vehicle_geometry(parcel,x,base,z,0.F,family,paint);
                if (!placed.vertices.empty())
                    try_prop_impl(mesh,parcel,budget,metrics,family,placed.vertices.size(),placed.indices.size(),[&] {
                        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
                        mesh.vertices.insert(mesh.vertices.end(),placed.vertices.begin(),placed.vertices.end());
                        for (auto index:placed.indices) mesh.indices.push_back(first+index);
                        mesh.structural_values.insert(mesh.structural_values.end(),
                            placed.structural_values.begin(),placed.structural_values.end());
                        return true;
                    });
            } else if (a[2]<.5F) {
                try_prop_impl(mesh,parcel,budget,metrics,ParcelLifePropFamily::Tree,
                    broadleaf_tree_vertices,broadleaf_tree_indices,[&] {
                    append_tree_geometry(mesh,parcel,x,base,z,4.3F,1.45F,
                        static_cast<std::uint8_t>(1U+plant_seed%2U),foliage_deep);
                    return true;
                });
            } else {
                const float radius=.50F+.12F*unit_random(original_seed,0x5950U+plant);
                try_prop_impl(mesh,parcel,budget,metrics,ParcelLifePropFamily::Shrub,
                    1400U,4200U,[&] {
                    append_tree_geometry(mesh,parcel,x-radius*.40F,base,z,.85F,radius*.72F,1U,foliage_deep);
                    append_tree_geometry(mesh,parcel,x+radius*.40F,base,z,.72F,radius*.68F,2U,foliage_mid);
                    return true;
                });
            }
        }
        auto family = ParcelLifePropFamily::PavedForecourt;
        auto texture = parcel_life_ground_concrete_weathered_texture;
        Color color{1.F, 1.F, 1.F, 1.F};
        const auto choice = unit_random(original_seed, 601U);
        const auto band = building_condition_band(building);
        if (building.land_use == building::BuildingUse::Residential) {
            family = ParcelLifePropFamily::ResidentialGravel;
            if (building.development_level == building::DevelopmentDensity::Low) {
                const float bright = band >= 2U ? .20F : band == 1U ? .35F : .50F;
                const float patchy = band >= 2U ? .42F : band == 1U ? .37F : .30F;
                const float yard = band >= 2U ? .30F : band == 1U ? .20F : .12F;
                texture = choice < bright ? parcel_life_ground_lawn_bright_texture :
                    choice < bright + patchy ? parcel_life_ground_lawn_patchy_texture :
                    choice < bright + patchy + yard ? parcel_life_ground_yard_gravel_soil_texture :
                    parcel_life_ground_soil_packed_dry_texture;
            } else {
                const float yard = band >= 2U ? .55F : band == 1U ? .48F : .40F;
                const float patchy = band >= 2U ? .30F : band == 1U ? .28F : .25F;
                const float weeds = band >= 2U ? .10F : band == 1U ? .16F : .20F;
                texture = choice < yard ? parcel_life_ground_yard_gravel_soil_texture :
                    choice < yard + patchy ? parcel_life_ground_lawn_patchy_texture :
                    choice < yard + patchy + weeds ? parcel_life_ground_gravel_mixed_weeds_texture :
                    parcel_life_ground_concrete_weathered_texture;
            }
        } else if (building.land_use == building::BuildingUse::Industrial) {
            family = ParcelLifePropFamily::IndustrialYard;
            texture = choice < .25F ? parcel_life_ground_gravel_mixed_weeds_texture :
                choice < .50F ? parcel_life_ground_asphalt_texture :
                choice < .75F ? parcel_life_ground_gravel_01_texture : parcel_life_ground_gravel_02_texture;
            if (texture == parcel_life_ground_asphalt_texture) color = asphalt;
            else if (texture != parcel_life_ground_gravel_mixed_weeds_texture) color = gravel;
        } else if (building.land_use == building::BuildingUse::Commercial ||
                   building.land_use == building::BuildingUse::Office ||
                   building.land_use == building::BuildingUse::Mixed) {
            if (choice >= .55F && choice < .80F && !context.building_occupancy) return metrics;
            if (choice >= .80F) texture = parcel_life_ground_lawn_patchy_texture;
        }
        if(context.authored_surface_override)switch (context.surface_override) {
        case building::ParcelSurfaceOverride::Concrete:
            texture=parcel_life_ground_concrete_weathered_texture;color={1.F,1.F,1.F,1.F};break;
        case building::ParcelSurfaceOverride::Asphalt:
            texture=parcel_life_ground_asphalt_texture;color=asphalt;break;
        case building::ParcelSurfaceOverride::Gravel:
            texture=choice<.65F ? parcel_life_ground_yard_gravel_soil_texture :
                choice<.90F ? parcel_life_ground_soil_packed_dry_texture : parcel_life_ground_gravel_mixed_weeds_texture;
            color={1.F,1.F,1.F,1.F};break;
        case building::ParcelSurfaceOverride::Grass:
            texture=parcel_life_ground_lawn_patchy_texture;color={1.F,1.F,1.F,1.F};break;
        default:break;
        }
        // The generated lot uses the same nine samples and clearance as the
        // rigid building. Flat lots retain the original single-polygon path.
        if (context.building_occupancy && context.sample_ground_height) {
            const auto& f = *context.building_occupancy;
            const double c=std::cos(f.rotation), sn=std::sin(f.rotation);
            const auto point=[&](double x,double z) -> parcel_ground::Point {
                return {f.center_x+x*c-z*sn,f.center_z+x*sn+z*c};
            };
            float low=std::numeric_limits<float>::infinity(), high=-low;
            for (int z=-1;z<=1;++z) for (int x=-1;x<=1;++x) {
                const auto p=point(x*f.width*.5,z*f.depth*.5);
                const float h=context.sample_ground_height(p[0],p[1]);
                low=std::min(low,h); high=std::max(high,h);
            }
            if (debug_slope_enabled() && std::isfinite(low) && std::isfinite(high))
                metrics.slope_height_range = high-low;
            const auto lot=parcel_ground::corners(f);
            const auto property=context.ground_boundary.empty() ?
                parcel_ground::corners(original_parcel.footprint) : context.ground_boundary;
            const bool contained=std::all_of(lot.begin(),lot.end(),[&](auto p) {
                return parcel_ground::contains(property,p) &&
                    parcel_ground::contains(parcel_ground::corners(original_parcel.footprint),p);
            });
            if (!far_coarse_active && contained && std::isfinite(low) && std::isfinite(high) && high-low>=.15F) {
                const float top=high+.02F;
                // Split the original convex property into the lot and four
                // non-overlapping half-plane strips, preserving its margins.
                auto remainder=property;
                std::vector<parcel_ground::Polygon> pieces;
                for (std::size_t i=0;i<4;++i) {
                    const auto a=lot[i],b=lot[(i+1)%4];
                    const parcel_ground::Point n{b[1]-a[1],a[0]-b[0]};
                    const double limit=parcel_ground::dot(a,n);
                    pieces.push_back(parcel_ground::clip(remainder,{-n[0],-n[1]},-limit));
                    remainder=parcel_ground::clip(std::move(remainder),n,limit);
                }
                building::ParcelRecord wall_parcel=original_parcel;
                wall_parcel.footprint=f;
                const float hx=static_cast<float>(f.width*.5), hz=static_cast<float>(f.depth*.5);
                std::array<float,4> heights{};
                for (int edge=0;edge<4;++edge) {
                    const bool side=edge%2==1;
                    float edge_low=std::numeric_limits<float>::infinity();
                    for(int j=0;j<3;++j) {
                        const double t=j-1.;
                        const auto p=side ? point(edge==1 ? hx : -hx,t*hz) :
                            point(t*hx,edge==0 ? -hz : hz);
                        edge_low=std::min(edge_low,context.sample_ground_height(p[0],p[1]));
                    }
                    if(std::isfinite(edge_low) && top-edge_low>=.30F)
                        heights[edge]=std::min(2.5F,top-edge_low);
                }
                const auto entrance_point=world_point(parcel,entrance_x,entrance_back);
                const double edx=entrance_point.x-f.center_x, edz=entrance_point.z-f.center_z;
                const float stair_x=static_cast<float>(edx*c+edz*sn);
                const float entry_z=static_cast<float>(-edx*sn+edz*c);
                const float h=heights[2];
                const int steps=static_cast<int>(std::ceil(h/.17F));
                float tread=.30F, stair_width=1.2F;
                const float have_depth=std::max(0.F,std::min(hz-entry_z,2*hz));
                if (steps*.30F>have_depth) tread=.26F;
                if (steps>8 || steps*tread>have_depth || std::abs(stair_x)+.6F>hx-.13F)
                    stair_width=.9F;
                const float run=steps*tread;
                const float half_stair=stair_width*.5F;
                const auto capacity=7U*(property.size()+8U);
                auto rejection=SlopeStairRejection::None;
                if (h<.45F || h>1.4F || steps>10) rejection=SlopeStairRejection::Height;
                else if (!std::isfinite(stair_x) || !std::isfinite(entry_z) ||
                    std::abs(relative_heading)>=.01) rejection=SlopeStairRejection::Entrance;
                else if (have_depth+1.e-5F<run) rejection=SlopeStairRejection::Depth;
                else if (std::abs(stair_x)+half_stair>hx-.13F ||
                    !parcel_ground::contains(property,point(stair_x-half_stair,hz-run)) ||
                    !parcel_ground::contains(property,point(stair_x+half_stair,hz-run)) ||
                    !parcel_ground::contains(property,point(stair_x-half_stair,hz)) ||
                    !parcel_ground::contains(property,point(stair_x+half_stair,hz)))
                    rejection=SlopeStairRejection::Boundary;
                else if (!budget_allows(metrics,budget,capacity+8U*(12U+static_cast<unsigned>(steps)),
                    capacity*3U+36U*(12U+static_cast<unsigned>(steps)))) rejection=SlopeStairRejection::Budget;
                bool stairs=rejection==SlopeStairRejection::None;
                metrics.slope_stair_need_depth=run;
                metrics.slope_stair_have_depth=have_depth;
                const auto rectangle=[&](float x0,float x1,float z0,float z1) {
                    return parcel_ground::Polygon{point(x0,z0),point(x1,z0),point(x1,z1),point(x0,z1)};
                };
                if(stairs) {
                    pieces.push_back(rectangle(-hx,stair_x-half_stair,hz-run,hz));
                    pieces.push_back(rectangle(stair_x+half_stair,hx,hz-run,hz));
                    pieces.push_back(rectangle(-hx,hx,-hz,hz-run));
                } else pieces.push_back(std::move(remainder));
                const auto choice_wall=original_seed%100U;
                const std::uint32_t wall_texture=choice_wall<35U ? 1320U :
                    choice_wall<65U ? 1321U : choice_wall<90U ? 1300U : 42U;
                const float wall_age_choice=unit_random(original_seed,0x5350U);
                const std::uint32_t sampled_wall_band=wall_age_choice<.30F ? 0U :
                    wall_age_choice<.75F ? 1U : 2U;
                const auto wall_band=std::min(sampled_wall_band,
                    static_cast<std::uint32_t>(building_condition_band(building)));
                const float overhang=wall_texture==1320U ? 0.F : .03F;
                const auto wall_boxes=stairs ? 10U : 8U;
                const auto box_count=wall_boxes+(stairs ? static_cast<unsigned>(steps) : 0U);
                const bool surface_added=try_prop_impl(mesh,parcel,budget,metrics,family,
                    capacity+8U*box_count,capacity*3U+36U*box_count,[&] {
                    const auto first=mesh.vertices.size();
                    for (std::size_t k=0;k<pieces.size();++k) {
                        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                        for (const auto p:pieces[k]) {
                            const double dx=p[0]-parcel.footprint.center_x,dz=p[1]-parcel.footprint.center_z;
                            const double pc=std::cos(parcel.footprint.rotation),ps=std::sin(parcel.footprint.rotation);
                            const float x=static_cast<float>(dx*pc+dz*ps),z=static_cast<float>(-dx*ps+dz*pc);
                            const float y=k>=4 ? top : context.sample_ground_height(p[0],p[1])+.018F;
                            append_vertex(mesh,parcel,x,y,z,color);
                            auto& v=mesh.vertices.back();
                            v.road_coordinates[0]=.5F+x/std::max(.01F,width);
                            v.road_coordinates[1]=.5F+z/std::max(.01F,depth);
                            v.asset_material=parcel_life_ground_material_marker | parcel_life_ground_patch_uv_marker | texture;
                            if(texture>=60U && texture<=65U) v.authored_texture_id=1310U+texture-60U;
                        }
                        for(std::uint32_t i=1;i+1<pieces[k].size();++i)
                            mesh.indices.insert(mesh.indices.end(),{base,base+i+1,base+i});
                    }
                    for(int edge=0;edge<4;++edge) {
                        const bool side=edge%2==1;
                        const float height=heights[edge], length=side ? 2*hz : 2*hx;
                        if(height<=0.F || length<=.26F) continue;
                        const auto segment=[&](float lo,float hi) {
                            if(hi-lo<=.01F)return;
                            const float along=(lo+hi)*.5F;
                            const float x=side ? (edge==1 ? hx-.13F : -hx+.13F) : along;
                            const float z=side ? along : (edge==0 ? -hz+.13F : hz-.13F);
                            const auto start=mesh.vertices.size();
                            const float cap=overhang>0.F ? .04F : 0.F;
                            append_box_geometry(mesh,wall_parcel,x,top-height,z,
                                side ? .20F : hi-lo,height-cap,side ? hi-lo : .20F,0.F,Color{1,1,1,1});
                            if(cap>0.F) append_box_geometry(mesh,wall_parcel,x,top-cap,z,
                                side ? .20F+2*overhang : hi-lo,cap,side ? hi-lo : .20F+2*overhang,0.F,Color{1,1,1,1});
                            for(auto i=start;i<mesh.vertices.size();++i) {
                                auto& v=mesh.vertices[i];
                                v.authored_texture_id=pack_authored_building_metadata(wall_texture,wall_band,AuthoredBuildingMaterial::Concrete,
                                    static_cast<std::uint32_t>(original_seed)&63U);
                                v.road_coordinates[0]=side ? v.position[2] : v.position[0];
                                // Both the wall body and cap share the edge's actual base.
                                // The same V also sets the albedo texture phase.
                                v.road_coordinates[1]=v.position[1]-(top-height);
                            }
                        };
                        if(edge==2 && stairs) { segment(-hx+.13F,stair_x-half_stair); segment(stair_x+half_stair,hx-.13F); }
                        else segment(-length*.5F+.13F,length*.5F-.13F);
                        metrics.slope_wall_added=true;
                    }
                    if(stairs) for(int i=0;i<steps;++i) {
                        const auto start=mesh.vertices.size();
                        const float step_height=h*static_cast<float>(i+1)/steps;
                        append_box_geometry(mesh,wall_parcel,stair_x,top-h,hz-(i+.5F)*tread,
                            stair_width,step_height,tread,0.F,Color{1,1,1,1});
                        for(auto j=start;j<mesh.vertices.size();++j)
                            mesh.vertices[j].authored_texture_id=pack_authored_building_metadata(3U,0U,
                                AuthoredBuildingMaterial::Concrete,static_cast<std::uint32_t>(original_seed)&63U);
                    }
                    return mesh.vertices.size()>first;
                });
                if (!surface_added && stairs) rejection=SlopeStairRejection::Budget;
                metrics.slope_stair_rejection=rejection;
                if (debug_slope_enabled() && rejection!=SlopeStairRejection::None) {
                    const char* reason=rejection==SlopeStairRejection::Height ? "height" :
                        rejection==SlopeStairRejection::Entrance ? "entrance" :
                        rejection==SlopeStairRejection::Depth ? "depth" :
                        rejection==SlopeStairRejection::Boundary ? "boundary" : "budget";
                    core::log_format(core::LogLevel::Info,
                        "Stairs rejected: parcel={} reason={} height={:.3f} need_depth={:.3f} have_depth={:.3f}",
                        original_parcel.id,reason,h,run,have_depth);
                }
                if (!surface_added) return metrics;
                metrics.slope_front_wall_height = heights[2];
                metrics.slope_front_stairs = stairs;
                metrics.slope_stair_local_x = stair_x;
                // Clipped hedges and weeds remain inside the same fitted lot.
                for(int edge=0;edge<4;++edge) {
                    const bool side=edge%2==1;
                    const float length=(side ? 2*hz : 2*hx)-.26F;
                    if(heights[edge]<=0.F || length<=.5F || hx<.20F || hz<.20F || (edge==2 && stairs)) continue;
                    const float x=side ? (edge==1 ? hx-.20F : -hx+.20F) : 0.F;
                    const float z=side ? 0.F : (edge==0 ? -hz+.20F : hz-.20F);
                    if(unit_random(original_seed,0x5310U+edge)<.4F)
                        try_prop_impl(mesh,wall_parcel,budget,metrics,family,8U,36U,[&] {
                            append_box_geometry(mesh,wall_parcel,x,top,z,side?.40F:length,
                                .5F+.3F*unit_random(original_seed,0x5320U+edge),side?length:.40F,0.F,Color{.23F,.32F,.15F,1.F});
                            return true;
                        });
                    if(unit_random(original_seed,0x5330U+edge)<.3F)
                        try_prop_impl(mesh,wall_parcel,budget,metrics,family,8U,36U,[&] {
                            const auto start=mesh.vertices.size();
                            append_box_geometry(mesh,wall_parcel,x,top-heights[edge],z,
                                side?.04F:length*.5F,.25F+.15F*unit_random(original_seed,0x5340U+edge),
                                side?length*.5F:.04F,0.F,foliage_mid);
                            for(auto j=start;j<mesh.vertices.size();++j)
                                mesh.vertices[j].authored_texture_id=pack_authored_building_metadata(1315U,0U,
                                    AuthoredBuildingMaterial::Concrete,static_cast<std::uint32_t>(original_seed)&63U);
                            return true;
                        });
                }
                return metrics;
            }
        }
        if ((building.land_use==building::BuildingUse::Commercial || building.land_use==building::BuildingUse::Office ||
             building.land_use==building::BuildingUse::Mixed) && choice>=.55F && choice<.80F) return metrics;
        const auto capacity = std::max<std::size_t>(4U, context.ground_boundary.size() + 4U);
        try_prop(mesh, parcel, budget, metrics, family, capacity, (capacity - 2U) * 3U, [&] {
            const auto first = mesh.vertices.size();
            const auto first_index = mesh.indices.size();
            append_ground_patch_geometry(mesh, parcel, 0.F, ground_y, 0.F,
                width, width, depth, 0.F, color, context.ground_boundary);
            for (auto i = first; i < mesh.vertices.size(); ++i) {
                mesh.vertices[i].asset_material = parcel_life_ground_material_marker |
                    parcel_life_ground_patch_uv_marker | texture;
                if (texture >= 60U && texture <= 65U)
                    mesh.vertices[i].authored_texture_id = 1310U + texture - 60U;
            }
            return mesh.indices.size() >= first_index + 3U && mesh.vertices.size() > first;
        });
        return metrics;
    }
    const auto frontage_x = [&](std::uint64_t salt) noexcept {
        return signed_random(seed, salt) * std::max(0.15F, width * 0.27F);
    };
    const auto front_center = [&](float object_depth) noexcept {
        return front_z - 0.12F - object_depth * 0.5F;
    };
    const auto back_center = [&](float object_depth) noexcept {
        return back_z + 0.12F + object_depth * 0.5F;
    };
    const auto frontage_position = [&](std::uint64_t salt,float object_width,
        float object_depth,float heading=0.F) -> std::optional<LocalPoint> {
        const float extent_x=(std::abs(std::cos(heading))*object_width+
            std::abs(std::sin(heading))*object_depth)*.5F;
        const float extent_z=(std::abs(std::sin(heading))*object_width+
            std::abs(std::cos(heading))*object_depth)*.5F;
        const float edge=width*.5F-extent_x-.10F;
        if(edge<=0.F)return std::nullopt;
        const float side=unit_random(seed,salt)<.5F?-1.F:1.F;
        const float z=front_z-.10F-extent_z;
        // Work inward from the two property corners, then try the two door
        // jambs. The entrance remains clear and large deep objects are never
        // shrunk to force them onto a small site.
        const std::array<float,8> positions{{side*edge,-side*edge,
            side*edge*.65F,-side*edge*.65F,
            entrance_x+entrance_width*.5F+extent_x+.14F,
            entrance_x-entrance_width*.5F-extent_x-.14F,
            side*edge*.35F,-side*edge*.35F}};
        for(const float x:positions) {
            if(!fits(parcel,x,z,object_width,object_depth,heading))continue;
            const auto center=world_point(parcel,x,z);
            // Reserve a selected layout even in a filtered specimen or when
            // its mesh budget is exhausted, so selection cannot move later
            // props into that object's intended place.
            frontage_occupancy.push_back({center.x,center.z,object_width,
                object_depth,parcel.footprint.rotation+heading});
            return LocalPoint{x,z};
        }
        return std::nullopt;
    };
    const auto vehicle = [&](ParcelLifePropFamily family, float x, float z,
        float w, float d, float body_h, float cabin_w, float cabin_d,
        float cabin_h, float heading, const Color& body_color) {
        if((budget.family_filter && *budget.family_filter!=family) || recorded_limit(family)==0)return false;
        // Reserve the complete production model, including mirrors and
        // bumpers, for both lot and building-clearance checks.
        const auto style=family==ParcelLifePropFamily::ParkedKei?0U:
            family==ParcelLifePropFamily::ParkedSedan?1U:
            family==ParcelLifePropFamily::ParkedVan?4U:5U;
        const auto footprint=road_vehicle_visual_footprint(static_cast<std::uint8_t>(style));
        w=static_cast<float>(footprint[0]+.02);
        d=static_cast<float>(footprint[1]+.02);
        const auto placement_width = w;
        const auto placement_depth = d;
        if (!fits(parcel, x, z, placement_width, placement_depth, heading)) {
            // Long cars rarely fit in the shallow strip between a centred
            // building and the street. Prefer a real side driveway before
            // dropping the prop; on a 4x10 m lot neither side has sufficient
            // clearance and the vehicle is correctly omitted.
            // A side driveway follows the parcel axis. Keeping a random yaw
            // while squeezing a truck into that bay needlessly consumes its
            // only clearance and looks like careless parking.
            heading = 0.0F;
            const auto cosine = std::abs(std::cos(heading));
            const auto sine = std::abs(std::sin(heading));
            const auto extent_x = cosine * placement_width * 0.5F +
                sine * placement_depth * 0.5F;
            const auto extent_z = sine * placement_width * 0.5F +
                cosine * placement_depth * 0.5F;
            const auto side_x = std::max(0.0F,
                width * 0.5F - 0.01F - extent_x);
            const auto z_limit = std::max(0.0F,
                depth * 0.5F - 0.01F - extent_z);
            const auto preferred_sign = x < 0.0F ? -1.0F : 1.0F;
            const std::array<LocalPoint, 6U> alternatives{{
                {preferred_sign * side_x, std::clamp(z, -z_limit, z_limit)},
                {-preferred_sign * side_x, std::clamp(z, -z_limit, z_limit)},
                {preferred_sign * side_x, 0.0F},
                {-preferred_sign * side_x, 0.0F},
                {std::clamp(x, -side_x, side_x), front_center(d)},
                {std::clamp(x, -side_x, side_x), back_center(d)},
            }};
            const auto replacement = std::find_if(alternatives.begin(),
                alternatives.end(), [&](const LocalPoint& point) {
                    return fits(parcel, point.x, point.z, placement_width,
                        placement_depth, heading);
                });
            if (replacement == alternatives.end()) return false;
            x = replacement->x;
            z = replacement->z;
        }
        const auto& paint=family==ParcelLifePropFamily::ParkedSedan?
            liftback_paint_for_id(seed).color:body_color;
        const auto placed=build_vehicle_geometry(parcel,x,ground_y,z,heading,family,paint);
        if(placed.vertices.empty())return false;
        // Charge the actual shared model plus the five bay-marking/wheel-stop
        // boxes. A more detailed traffic model must not silently disappear
        // from parking because an unrelated historical mesh allowance expired.
        const std::size_t reserved_vertices = placed.vertices.size()+40U;
        const std::size_t reserved_indices = placed.indices.size()+180U;
        (void)body_h;(void)cabin_w;(void)cabin_d;(void)cabin_h;
        std::size_t vehicle_vertex=0U,vehicle_index=0U;
        const bool added=try_prop(mesh, parcel, budget, metrics, family,
            reserved_vertices, reserved_indices, [&] {
            // The occupied bay reads as a small private/monthly parking space
            // instead of a car abandoned on a blank apron. Paint and paired
            // wheel stops stay inside the already validated vehicle envelope.
            const float c=std::cos(heading),s=std::sin(heading);
            const auto bay_piece=[&](float dx,float dz,float piece_width,
                float piece_height,float piece_depth,const Color& color) {
                append_box_geometry(mesh,parcel,x+dx*c-dz*s,ground_y+.092F,
                    z+dx*s+dz*c,piece_width,piece_height,piece_depth,heading,color);
            };
            for(float side:{-1.F,1.F}) {
                bay_piece(side*(w*.5F-.045F),0,.055F,.008F,d-.10F,white);
                bay_piece(side*w*.29F,-d*.36F,w*.24F,.09F,.15F,concrete);
            }
            bay_piece(0,-d*.5F+.045F,w-.08F,.008F,.055F,white);
            vehicle_vertex=mesh.vertices.size();vehicle_index=mesh.indices.size();
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(),placed.vertices.begin(),placed.vertices.end());
            for(auto index:placed.indices)mesh.indices.push_back(base+index);
            mesh.structural_values.insert(mesh.structural_values.end(),
                placed.structural_values.begin(),placed.structural_values.end());
            return true;
        });
        if(added && individuals)record_individual(individuals->vehicles,2U,0x56454849434c45ULL,
            vehicle_ordinal++,vehicle_vertex,vehicle_index,x,z);
        return added;
    };
    const auto person = [&](ParcelLifePropFamily family, float x, float z,
        float h, float heading, const Color& clothes) {
        if((budget.family_filter && *budget.family_filter!=family) || recorded_limit(family)==0)return false;
        if (!fits(parcel, x, z, 0.58F, 0.52F, heading,true)) return false;
        const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
        const bool added=try_prop(mesh, parcel, budget, metrics, family, 2'000U, 10'000U, [&] {
            append_person_geometry(mesh, parcel, x, ground_y, z, h, heading,
                clothes, skin);
            return true;
        });
        if(added && individuals)record_individual(individuals->people,4U,0x504552534f4eULL,
            person_ordinal++,first_vertex,first_index,x,z);
        return added;
    };
    const auto ground_patch = [&](ParcelLifePropFamily family, float x, float z,
        float frontage_width, float back_width, float patch_depth,
        float heading, const Color& color) {
        const auto patch_width = std::max(frontage_width, back_width);
        // Planned property surfaces are polygon-clipped below. Do not gate
        // the whole durable lot on an entrance rectangle fitting a furniture
        // inset: a doorway at the street edge must not erase all site paving.
        if (context.ground_boundary.empty() &&
            !fits_inside_parcel(parcel, x, z, patch_width, patch_depth, heading))
            return false;
        const auto encoded_texture = [&]() -> std::uint32_t {
            switch (family) {
            case ParcelLifePropFamily::ResidentialGravel:
                if(urban_residential)return parcel_life_ground_concrete_texture;
                if (unit_random(seed, 507U) < 0.16F)
                    return parcel_life_ground_weedy_soil_texture;
                return unit_random(seed, 508U) < 0.52F ?
                    parcel_life_ground_gravel_01_texture :
                    parcel_life_ground_gravel_02_texture;
            case ParcelLifePropFamily::ResidentialDriveway:
                return parcel_life_ground_concrete_texture;
            case ParcelLifePropFamily::PavedForecourt:
                // This patch is the pedestrian door approach. Asphalt belongs
                // to the separate rear/parking field, never across an entry.
                return parcel_life_ground_concrete_texture;
            case ParcelLifePropFamily::IndustrialYard:
                return unit_random(seed, 547U) < 0.58F ?
                    parcel_life_ground_compacted_earth_texture :
                    parcel_life_ground_gravel_02_texture;
            default: return 0U;
            }
        }();
        std::uint32_t lot_texture = parcel_life_ground_concrete_texture;
        Color lot_color = yard_concrete;
        if (family == ParcelLifePropFamily::ResidentialGravel ||
            family == ParcelLifePropFamily::ResidentialDriveway) {
            const auto surface = unit_random(seed ^ block_style, 509U);
            // The complete property is backland, not the driveway itself.
            // Keep a Japanese soil/sparse-growth/gravel mix here; the raised
            // frontage apron and service path below remain concrete, and the
            // family-specific access patch still distinguishes a driveway.
            lot_texture = surface < 0.34F ? parcel_life_ground_weedy_soil_texture :
                surface < 0.66F ? parcel_life_ground_compacted_earth_texture :
                    parcel_life_ground_gravel_02_texture;
            lot_color = surface < 0.34F ?
                Color{0.30F,0.34F,0.25F,1.0F} :
                surface < 0.66F ? dirt : gravel;
            if(compact_home) {
                // A narrow infill house leaves service gravel and worn earth,
                // not a clipped lawn spanning every gap in a dense block.
                lot_texture=surface<.76F ? parcel_life_ground_gravel_02_texture :
                    parcel_life_ground_compacted_earth_texture;
                lot_color=surface<.76F ? gravel : dirt;
            }
            if(urban_residential) {
                // An apartment entrance is shared hardscape, not an oversized
                // detached-house lawn. Soil is limited to the planted border.
                lot_texture=parcel_life_ground_concrete_texture;lot_color=yard_concrete;
            }
        } else if (family == ParcelLifePropFamily::IndustrialYard) {
            lot_texture = unit_random(seed, 549U) < 0.42F ?
                parcel_life_ground_asphalt_texture : parcel_life_ground_gravel_02_texture;
            lot_color = lot_texture == parcel_life_ground_asphalt_texture ? asphalt : gravel;
        } else if (family == ParcelLifePropFamily::PavedForecourt &&
            unit_random(seed ^ block_style, 529U) < 0.36F) {
            lot_texture = parcel_life_ground_asphalt_texture;
            lot_color = asphalt;
        }
        const bool residential_ground = family == ParcelLifePropFamily::ResidentialGravel ||
            family == ParcelLifePropFamily::ResidentialDriveway;
        const bool business_ground = family == ParcelLifePropFamily::PavedForecourt;
        const bool planted_backland=context.landscaped_backland &&
            context.surface_override==building::ParcelSurfaceOverride::Auto &&
            residential_ground&&!urban_residential;
        const bool terrace_forecourt=context.landscaped_backland &&
            context.surface_override==building::ParcelSurfaceOverride::Auto &&
            (business_ground||urban_residential);
        if(planted_backland) {
            // A dense Japanese lot has a gravel/soil service strip behind
            // the house. Uniform lawn on every narrow rear boundary created
            // conspicuous green ribbons even when the homes were close.
            const auto rear_surface=unit_random(seed ^ block_style, 557U);
            lot_texture=rear_surface<.70F ? parcel_life_ground_gravel_02_texture :
                parcel_life_ground_compacted_earth_texture;
            lot_color=rear_surface<.70F ? gravel : dirt;
        }
        if(terrace_forecourt) {
            lot_texture=parcel_life_ground_concrete_texture;
            lot_color=concrete;
        }
        const auto detail_boxes = family == ParcelLifePropFamily::IndustrialYard ?
            4U : 3U;
        const auto clip_extra=context.ground_boundary.size()*(business_ground?8U:residential_ground?5U:2U);
        const auto boundary_edges = context.surface_only ?
            std::max<std::size_t>(4U, context.ground_boundary.size()) - 1U : 0U;
        return try_prop(mesh, parcel, budget, metrics, family,
            8U + detail_boxes * 8U + (residential_ground ? 12U : 0U) +
                (business_ground ? 28U : 0U) + clip_extra + boundary_edges * 8U,
            12U + detail_boxes * 36U + (residential_ground ? 18U : 0U) +
                (business_ground ? 42U : 0U) + clip_extra * 3U + boundary_edges * 36U, [&] {
            const auto mark_ground_material = [&](std::size_t first,
                std::uint32_t texture, const Color& surface_color) {
                auto tint=surface_color;
                switch(context.surface_override) {
                case building::ParcelSurfaceOverride::Concrete: texture=parcel_life_ground_concrete_texture;tint=yard_concrete;break;
                case building::ParcelSurfaceOverride::Asphalt: texture=parcel_life_ground_asphalt_texture;tint=asphalt;break;
                case building::ParcelSurfaceOverride::Gravel: texture=parcel_life_ground_gravel_02_texture;tint=gravel;break;
                case building::ParcelSurfaceOverride::Grass: texture=parcel_life_ground_weedy_soil_texture;tint={.30F,.40F,.24F,1.F};break;
                default:break;
                }
                for (auto index = first; index < mesh.vertices.size(); ++index) {
                    std::copy(tint.begin(),tint.end(),mesh.vertices[index].color);
                    mesh.vertices[index].road_flags = material_for(tint);
                    mesh.vertices[index].asset_material =
                        parcel_life_ground_material_marker |
                        parcel_life_ground_patch_uv_marker | texture;
                }
            };

            // Cover the complete property before adding the smaller access
            // treatment. Residential backland uses the restrained soil mix
            // selected above; business and industrial sites remain hardscape.
            // Ground-plan boundaries already stop at roads, neighbours and
            // reserved public land. Insetting both owners manufactured a
            // 20 cm ribbon of exposed terrain along every shared urban edge.
            const auto lot_inset = context.ground_boundary.empty() ? std::min(0.10F,
                std::max(0.01F, std::min(width, depth) * 0.015F)) : 0.F;
            const auto lot_width = std::max(0.10F, width - lot_inset * 2.0F);
            const auto lot_depth = std::max(0.10F, depth - lot_inset * 2.0F);
            const auto lot_first_vertex = mesh.vertices.size();
            append_ground_patch_geometry(mesh, parcel, 0.0F, ground_y,
                0.0F, lot_width, lot_width, lot_depth, 0.0F, lot_color,context.ground_boundary);
            mark_ground_material(lot_first_vertex, lot_texture, lot_color);
            if (far_coarse_active) return true; // the fan alone is the far lot

            if (context.surface_only) {
                const auto boundary = context.ground_boundary.size() >= 3U ?
                    context.ground_boundary : parcel_ground::corners(parcel.footprint);
                const double c = std::cos(parcel.footprint.rotation);
                const double s = std::sin(parcel.footprint.rotation);
                std::size_t frontage = 0U;
                double greatest_local_z = -std::numeric_limits<double>::infinity();
                for (std::size_t edge = 0U; edge < boundary.size(); ++edge) {
                    const auto& a = boundary[edge];
                    const auto& b = boundary[(edge + 1U) % boundary.size()];
                    const double midpoint_x = (a[0] + b[0]) * .5;
                    const double midpoint_z = (a[1] + b[1]) * .5;
                    const double local_z = -(midpoint_x - parcel.footprint.center_x) * s +
                        (midpoint_z - parcel.footprint.center_z) * c;
                    if (local_z > greatest_local_z) {
                        greatest_local_z = local_z;
                        frontage = edge;
                    }
                }
                const bool industrial_boundary =
                    family == ParcelLifePropFamily::IndustrialYard;
                const float boundary_height = industrial_boundary ? .86F :
                    business_ground ? .22F : .62F;
                const Color boundary_color = industrial_boundary ? galvanized :
                    business_ground ? concrete : yard_concrete;
                for (std::size_t edge = 0U; edge < boundary.size(); ++edge) {
                    if (edge == frontage) continue; // keep the street entrance open
                    const auto& a = boundary[edge];
                    const auto& b = boundary[(edge + 1U) % boundary.size()];
                    const double dx = b[0] - a[0], dz = b[1] - a[1];
                    const double length = std::hypot(dx, dz);
                    if (length < .20) continue;
                    const double midpoint_x = (a[0] + b[0]) * .5;
                    const double midpoint_z = (a[1] + b[1]) * .5;
                    const float local_x = static_cast<float>(
                        (midpoint_x - parcel.footprint.center_x) * c +
                        (midpoint_z - parcel.footprint.center_z) * s);
                    const float local_z = static_cast<float>(
                        -(midpoint_x - parcel.footprint.center_x) * s +
                        (midpoint_z - parcel.footprint.center_z) * c);
                    const float boundary_heading = static_cast<float>(
                        std::atan2(dz, dx) - parcel.footprint.rotation);
                    append_box_geometry(mesh, parcel, local_x, ground_y + .041F,
                        local_z, static_cast<float>(length), boundary_height,
                        industrial_boundary ? .075F : .11F,
                        boundary_heading, boundary_color);
                }
            }

            if (business_ground && !planted_backland) {
                // Continuous street threshold, rear service strip, side access,
                // and flush drains define uses without placing obstacles over
                // entrances. These patches stay within the rotated property.
                const auto band = [&](float sx, float sz, float sw, float sd,
                    std::uint32_t texture, const Color& tint) {
                    const auto first = mesh.vertices.size();
                    append_ground_patch_geometry(mesh, parcel, sx, ground_y + .040F,
                        sz, sw, sw, sd, 0.0F, tint,context.ground_boundary);
                    mark_ground_material(first, texture, tint);
                };
                const float apron = std::clamp(entrance_depth,.25F,lot_depth*.40F);
                const float rear = std::clamp(occupied_z-occupied_half_depth-back_z,.25F,lot_depth*.28F);
                const float access = std::min(1.2F, lot_width * .18F);
                const float side = unit_random(seed, 531U) < .5F ? -1.F : 1.F;
                const bool planted_edge = (block_style % 3U == 0U) &&
                    lot_width >= 7.0F;
                const bool warm_service = terrace_forecourt || (block_style % 4U == 1U);
                const Color drain{.19F,.22F,.22F,1.0F};
                band(0,(lot_depth-apron)*.5F,lot_width,apron,
                    parcel_life_ground_concrete_texture,concrete);
                band(0,-(lot_depth-rear)*.5F,lot_width,rear,
                    warm_service ? parcel_life_ground_concrete_texture :
                        parcel_life_ground_asphalt_texture,
                    warm_service ? yard_concrete : asphalt);
                band(side*(lot_width-access)*.5F,(rear-apron)*.5F,access,
                    lot_depth-apron-rear,parcel_life_ground_concrete_texture,yard_concrete);
                band(-side*(lot_width-.12F)*.5F,0,.12F,lot_depth,
                    parcel_life_ground_concrete_texture,drain);
                if (planted_edge)
                    band(-side*(lot_width-.65F)*.5F,(lot_depth-apron)*.5F,
                        .65F,apron,parcel_life_ground_weedy_soil_texture,
                        Color{.30F,.34F,.25F,1.F});
                band(0,(lot_depth-apron)*.5F-.5F*apron-.08F,lot_width,.12F,
                    parcel_life_ground_concrete_texture,drain);
                band(0,-(lot_depth-rear)*.5F+.5F*rear+.06F,lot_width,.08F,
                    parcel_life_ground_concrete_texture,concrete);
            }

            if (residential_ground) {
                // Divide the site into a street access apron, a narrow service
                // path and a quiet rear gravel band. Flat surfaces may pass
                // under the authored footprint; no raised object crosses a door.
                const auto surface = [&](float sx, float sz, float sw, float sd,
                    std::uint32_t texture, const Color& tint) {
                    const auto first = mesh.vertices.size();
                    append_ground_patch_geometry(mesh, parcel, sx, ground_y + .040F,
                        sz, sw, sw, sd, 0.0F, tint,context.ground_boundary);
                    mark_ground_material(first, texture, tint);
                };
                if(planted_backland) {
                    // Keep a modest door landing. The final entry patch joins
                    // it to the street without a dark full-width rear slab.
                    surface(entrance_x,entrance_z,entrance_width,entrance_depth,
                        parcel_life_ground_concrete_texture,concrete);
                } else if(urban_residential) {
                    const float rear_depth=std::clamp(occupied_z-occupied_half_depth-back_z,
                        .25F,lot_depth*.25F);
                    const float service_width=std::min(2.7F,lot_width*.24F);
                    const float border_width=std::max(.15F,(lot_width*.5F-entrance_x-entrance_width*.5F)*.65F);
                    // Rear gravel service, a bicycle/bin strip along the side,
                    // and one planted street border replace three arbitrary
                    // full-width slabs. The fourth patch is the door approach.
                    surface(0,-(lot_depth-rear_depth)*.5F,lot_width,rear_depth,
                        parcel_life_ground_gravel_02_texture,gravel);
                    const float service_side = unit_random(seed, 534U) < .5F ? -1.F : 1.F;
                    surface(service_side*(lot_width-service_width)*.5F,rear_depth*.5F,service_width,
                        lot_depth-rear_depth,parcel_life_ground_asphalt_texture,asphalt);
                    surface(-service_side*(lot_width-border_width)*.5F,(lot_depth-std::min(entrance_depth,1.45F))*.5F,border_width,
                        std::min(entrance_depth,1.45F),parcel_life_ground_weedy_soil_texture,
                        Color{.30F,.34F,.25F,1});
                } else {
                const float apron_depth = std::min(3.2F, lot_depth * .25F);
                const float rear_depth = std::min(1.6F, lot_depth * .17F);
                const float path_width = std::min(.95F, lot_width * .16F);
                surface(0, (lot_depth - apron_depth) * .5F, lot_width, apron_depth,
                    parcel_life_ground_concrete_texture, yard_concrete);
                const float path_side = unit_random(seed, 535U) < .5F ? -1.F : 1.F;
                surface(path_side*(lot_width - path_width) * .5F,
                    (rear_depth - apron_depth) * .5F, path_width,
                    lot_depth - apron_depth - rear_depth,
                    parcel_life_ground_concrete_texture, concrete);
                surface(0, -(lot_depth - rear_depth) * .5F, lot_width, rear_depth,
                    parcel_life_ground_gravel_02_texture, gravel);
                }
            }

            const auto first_vertex = mesh.vertices.size();
            append_ground_patch_geometry(mesh, parcel, x, ground_y + .080F, z,
                frontage_width, back_width, patch_depth, heading, color,context.ground_boundary);
            if (encoded_texture != 0U) {
                // Preserve the authored material marker and physical
                // roughness so the shared basic shader applies sun/moon light
                // and directional shadows to the textured patch.
                mark_ground_material(first_vertex, encoded_texture, color);
            }

            const float c = std::cos(heading);
            const float s = std::sin(heading);
            const auto detail_point = [&](float local_x, float local_z) {
                return LocalPoint{x + local_x * c - local_z * s,
                    z + local_x * s + local_z * c};
            };
            const auto detail_box = [&](float local_x, float local_z,
                float detail_width, float detail_depth, const Color& detail_color) {
                const auto point = detail_point(local_x, local_z);
                if(!context.ground_boundary.empty()) {
                    const auto world=world_point(parcel,point.x,point.z);
                    for(const auto corner:parcel_ground::corners({world.x,world.z,detail_width,detail_depth,
                        parcel.footprint.rotation+heading}))
                        if(!parcel_ground::contains(context.ground_boundary,corner))return;
                }
                append_box_geometry(mesh, parcel, point.x, ground_y + 0.020F,
                    point.z, detail_width, 0.018F, detail_depth, heading,
                    detail_color);
            };

            if(urban_residential && residential_ground) {
                // Flush thresholds and an edge drain define a walkable entry,
                // not wheel tracks or garden stepping stones across the door.
                detail_box(0,-patch_depth*.40F,patch_width*.90F,.08F,concrete);
                detail_box(0,patch_depth*.40F,patch_width*.90F,.08F,concrete);
                detail_box(patch_width*.43F,0,.06F,patch_depth*.82F,charcoal);
            } else switch (family) {
            case ParcelLifePropFamily::ResidentialGravel: {
                // Three offset stepping stones make this a small garden path,
                // rather than an arbitrary differently coloured rectangle.
                const float stone_width = std::clamp(patch_width * 0.21F,
                    0.22F, 0.52F);
                const float stone_depth = std::clamp(patch_depth * 0.17F,
                    0.18F, 0.42F);
                detail_box(-patch_width * 0.10F, -patch_depth * 0.27F,
                    stone_width, stone_depth, concrete);
                detail_box(patch_width * 0.08F, 0.0F,
                    stone_width * 0.94F, stone_depth, white);
                detail_box(-patch_width * 0.07F, patch_depth * 0.27F,
                    stone_width * 1.05F, stone_depth, concrete);
                break;
            }
            case ParcelLifePropFamily::ResidentialDriveway: {
                // Two compressed wheel tracks and a street threshold convey a
                // narrow residential drive even when the texture is distant.
                const float track_width = std::clamp(patch_width * 0.11F,
                    0.12F, 0.28F);
                for (const float side : {-1.0F, 1.0F})
                    detail_box(side * patch_width * 0.23F, 0.02F,
                        track_width, patch_depth * 0.72F, charcoal);
                detail_box(0.0F, patch_depth * 0.36F,
                    patch_width * 0.72F, 0.09F, concrete);
                break;
            }
            case ParcelLifePropFamily::PavedForecourt:
                // Entry paving joints plus one threshold provide human scale;
                // these are not parking stripes floating across a doorway.
                for (const float side : {-1.0F, 1.0F})
                    detail_box(side * patch_width * 0.44F, 0.0F,
                        0.055F, patch_depth * 0.88F, charcoal);
                detail_box(0.0F, patch_depth * 0.35F,
                    patch_width * 0.90F, 0.08F, concrete);
                break;
            case ParcelLifePropFamily::IndustrialYard:
                // Loading-zone hazard bars and a dark oil/tire stain are cheap
                // scale cues that keep the broad yard from reading as a slab.
                for (const float along : {-0.28F, 0.0F, 0.28F})
                    detail_box(0.0F, along * patch_depth,
                        patch_width * 0.44F, 0.10F, yellow);
                detail_box(patch_width * 0.24F, patch_depth * 0.18F,
                    std::clamp(patch_width * 0.15F, 0.20F, 0.58F),
                    std::clamp(patch_depth * 0.12F, 0.18F, 0.52F), rubber);
                break;
            default: break;
            }
            return true;
        });
    };

    const auto tree = [&](float x, float z, float h, float radius,
        std::uint8_t silhouette, const Color& canopy) {
        const auto footprint = radius * 2.0F;
        if (!fits(parcel, x, z, footprint, footprint)) return false;
        // Branches and masked foliage remain one reserved logical prop.
        const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
        const bool added=try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Tree,
            broadleaf_tree_vertices, broadleaf_tree_indices, [&] {
                append_tree_geometry(mesh, parcel, x, ground_y, z, h, radius,
                    silhouette, canopy);
                return true;
            });
        if(added && individuals)record_individual(individuals->trees,3U,0x54524545ULL,
            tree_ordinal++,first_vertex,first_index,x,z);
        return added;
    };
    const auto shrub = [&](float x, float z, float radius, float h,
        const Color& color) {
        if (!fits(parcel, x, z, radius * 2.55F, radius * 2.0F)) return false;
        return try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Shrub,
            1400U, 4200U, [&] {
            append_tree_geometry(mesh,parcel,x-radius*.40F,ground_y,z,h,
                radius*.72F,1U,color);
            append_tree_geometry(mesh,parcel,x+radius*.40F,ground_y,z,h*.84F,
                radius*.68F,2U,foliage_deep);
            return true;
                });
    };
    const auto air_conditioner = [&](float x, float z, float heading) {
        if (!fits(parcel, x, z, 0.86F, 0.55F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics,
            ParcelLifePropFamily::AirConditioner, 2000U, 11000U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,heading};
                    append_detailed_ac(detail);
                    return true;
                });
    };

    const auto residential = building.land_use == building::BuildingUse::Residential;
    const auto commercial = building.land_use == building::BuildingUse::Commercial;
    const auto industrial = building.land_use == building::BuildingUse::Industrial;
    const auto office = building.land_use == building::BuildingUse::Office;
    const auto mixed = building.land_use == building::BuildingUse::Mixed;

    // Use a genuinely clear side strip, not the entrance apron. The grouped
    // parking bay reserves its space before other props are selected. Failure
    // to fit or a small budget leaves the original usable lot untouched.
    if ((commercial || office || mixed || (residential &&
            building.development_level != building::DevelopmentDensity::Low)) &&
        selected(seed, 701U, density * .72F)) {
        const float preferred_side=urban_residential ? -1.F : 1.F;
        const float court_z=depth>=4.4F ?
            std::clamp(-depth*.12F,-depth*.5F+2.15F,depth*.5F-2.15F) : 0.0F;
        for(const float side:{preferred_side,-preferred_side}) {
            const float court_x=side*(width*.5F-1.02F);
            if(depth<4.4F || width<4.5F || !fits(parcel,court_x,court_z,1.92F,4.12F))continue;
            const auto rejected=metrics.budget_rejected;
            if (try_prop(mesh,parcel,budget,metrics,ParcelLifePropFamily::SideCycleCourt,
                    550U, 2500U,[&] {
                DetailPropBuilder detail{mesh,parcel,court_x,ground_y,court_z,0};
                append_detailed_cycle_parking(detail,true);
                return true;
                })) {
                const auto center=world_point(parcel,court_x,court_z);
                cycle_court_occupancy=building::ParcelFootprint{
                    center.x,center.z,1.92,4.12,parcel.footprint.rotation};
                break;
            }
            if(metrics.budget_rejected!=rejected)break;
        }
    }

    // Vegetation is clustered at the quiet/rear edge instead of being
    // sprinkled on every frontage.  The three silhouettes and two muted
    // greens make adjacent parcels feel planted without a costly foliage
    // system or a repetitive tree stamp.
    const auto vegetation_zone = residential || mixed || office || commercial;
    if (vegetation_zone && selected(seed, 601U, density *
        (residential ? 0.42F : office ? 0.28F : mixed ? 0.34F : 0.16F))) {
        const auto silhouette = static_cast<std::uint8_t>(splitmix64(seed ^ 602U) % 3U);
        const auto radius = 0.66F + unit_random(seed, 603U) * 0.22F;
        const auto height = 3.15F + unit_random(seed, 604U) * 1.15F;
        const auto canopy = unit_random(seed, 605U) < 0.62F ? foliage_mid : foliage_deep;
        tree(signed_random(seed, 606U) * width * 0.32F,
            back_center(radius * 2.0F), height, radius, silhouette, canopy);
    }
    if ((residential || mixed || commercial || industrial) && selected(seed, 611U,
        density * (residential ? 0.56F : industrial ? 0.44F : 0.32F))) {
        const float lot_width=width-.20F;
        const float border_width=std::max(.15F,(lot_width*.5F-entrance_x-entrance_width*.5F)*.65F);
        shrub(urban_residential ? (lot_width-border_width)*.5F : signed_random(seed, 612U) * width * 0.36F,
            urban_residential ? (depth-.20F-std::min(entrance_depth,1.45F))*.5F : front_center(0.58F),
            0.28F + unit_random(seed, 613U) * 0.10F,
            0.46F + unit_random(seed, 614U) * 0.20F,
            unit_random(seed, 615U) < 0.55F ? foliage_light : foliage_mid);
    }
    // Outdoor condensers are common on Japanese homes and small shops. Keep
    // them to the side/rear so they communicate use without blocking doors or
    // turning the frontage into a row of unrelated cubes.
    if ((residential || mixed || commercial || office) && selected(seed, 621U,
        density * (residential ? 0.68F : 0.46F))) {
        // A condenser belongs on a service edge. A single rear sample often
        // landed inside the building and erased this otherwise common detail.
        const float side=unit_random(seed,622U)<.5F?-1.F:1.F;
        const std::array<LocalPoint,4> service_positions{{
            {side*(width*.5F-.55F),back_center(.55F)},
            {-side*(width*.5F-.55F),back_center(.55F)},
            {side*(width*.5F-.55F),0.F},
            {-side*(width*.5F-.55F),0.F},
        }};
        for(const auto position:service_positions)
            if(air_conditioner(position.x,position.z,0.F))break;
    }

    if ((residential || mixed) && selected(seed, 11U, density * 0.94F)) {
        // Keep the middle/left frontage open for entry and driveway access;
        // a boundary is not a random obstacle across the front of the house.
        const auto segment = std::min(5.0F, (width - 2.0F) * .5F - .24F);
        const auto x = width * .5F - .18F - segment * .5F;
        const auto z = front_center(0.20F);
        const auto wall_height = (contemporary_site?.50F:.75F) + unit_random(seed, 15U) * .25F;
        if (segment >= 1.2F && fits(parcel, x, z, segment + 0.20F, 0.20F)) {
            const auto center=world_point(parcel,x,z);
            frontage_occupancy.push_back({center.x,center.z,segment+.20F,.20F,
                parcel.footprint.rotation});
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BlockWall,
                272U, 1'224U, [&] {
                    if(traditional_site) {
                        const Color timber{.30F,.25F,.19F,1.F};
                        append_box_geometry(mesh,parcel,x,ground_y,z,segment,.14F,.20F,0,concrete);
                        const unsigned slats=std::min(8U,static_cast<unsigned>(segment/.23F));
                        for(unsigned slat=0;slat<slats;++slat)
                            append_box_geometry(mesh,parcel,x-segment*.5F+(static_cast<float>(slat)+.5F)*segment/static_cast<float>(slats),
                                ground_y+.14F,z,.12F,wall_height,.07F,0,timber);
                        for(float rail_y:{.30F,.70F})
                            append_box_geometry(mesh,parcel,x,ground_y+rail_y,z-.055F,segment,.07F,.055F,0,timber);
                        return true;
                    }
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        segment, 0.13F, 0.20F, 0.0F, concrete);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.12F, z,
                        segment - 0.10F, wall_height - 0.12F, 0.13F, 0.0F, yard_concrete);
                    append_box_geometry(mesh, parcel, x, ground_y + wall_height,
                        z, segment + 0.08F, 0.08F, 0.18F, 0.0F, concrete);
                    for (const float side : {-1.0F,1.0F})
                        append_box_geometry(mesh, parcel,
                            x + side * segment * 0.48F, ground_y, z,
                            0.19F, wall_height + 0.13F, 0.20F, 0.0F, concrete);
                    // Recess-colored staggered mortar courses on the street
                    // face; caps/posts remain actual supporting geometry.
                    const Color mortar{.30F, .32F, .30F, 1.0F};
                    const float course_height = (wall_height - .12F) / 3.0F;
                    for (unsigned row = 0; row < (contemporary_site?0U:3U); ++row) {
                        if (row > 0) append_box_geometry(mesh, parcel, x,
                            ground_y + .12F + row * course_height, z + .070F,
                            segment - .18F, .012F, .008F, 0.0F, mortar);
                        for (float along = -segment * .5F + .30F + (row % 2) * .30F;
                            along < segment * .5F - .16F; along += .60F) {
                            append_box_geometry(mesh, parcel, x + along,
                                ground_y + .12F + row * course_height, z + .070F,
                                .012F, course_height, .008F, 0.0F, mortar);
                        }
                    }
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 21U, density * 0.72F)) {
        const auto segment = std::clamp(depth * .50F, 1.4F, 4.4F);
        const auto x = (unit_random(seed, 22U) < .5F ? -1.0F : 1.0F) * (width * .5F - .20F);
        const auto z = back_z + .25F + segment * .5F;
        const auto heading = static_cast<float>(pi * .5);
        // A galvanized welded grid on the side/rear boundary, with a low
        // concrete footing. Never stretch it across the entrance/parking bay.
        const auto posts = 3U;
        if (fits(parcel, x, z, segment, 0.18F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::MeshFence,
                152U, 684U, [&] {
                    const auto piece = [&](float along, float y, float w, float h, float d, const Color& color) {
                        append_box_geometry(mesh, parcel, x, ground_y + y, z + along,
                            w, h, d, heading, color);
                    };
                    piece(0, 0, segment, .22F, .18F, concrete);
                    for (std::uint32_t post = 0U; post < posts; ++post) {
                        const auto along = -segment * 0.5F + 0.08F +
                            (segment - 0.16F) * static_cast<float>(post) * 0.5F;
                        piece(along, .20F, .065F, 1.10F, .065F, fence);
                    }
                    for (float y : {.32F, .76F, 1.20F})
                        piece(0, y, segment - .08F, .026F, .025F, galvanized);
                    for (unsigned picket = 0; picket < 12; ++picket)
                        piece(-segment * .5F + .13F + (segment - .26F) * picket / 11.0F,
                            .32F, .018F, .90F, .022F, galvanized);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 31U, density * 0.38F)) {
        const auto x = frontage_x(32U);
        // Use a vehicle-length canopy where the site has a real parking bay.
        // Compact infill lots retain the smaller covered cycle/entry bay.
        const float full_depth=4.0F;
        const auto d=fits(parcel,x,front_center(full_depth),2.8F,full_depth)
            ?full_depth:2.1F;
        const auto z = front_center(d);
        const auto heading = signed_random(seed, 33U) * 0.08F;
        if (fits(parcel, x, z, 2.8F, d, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Carport,
                236U, 1'116U, [&] {
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    const auto point = [&](float local_x, float local_z) {
                        return LocalPoint{x + local_x * c - local_z * s,
                            z + local_x * s + local_z * c};
                    };
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -1.35F, ground_y + 1.82F, 1.35F, ground_y + 2.04F,
                        0.085F, d, heading, pale_blue);
                    for (const float post_x : {-1.18F,1.18F}) {
                        for (const float post_z : {-d*.5F+.18F,d*.5F-.18F}) {
                            const auto p = point(post_x, post_z);
                            append_box_geometry(mesh, parcel, p.x, ground_y, p.z,
                                0.075F, post_x < 0.0F ? 1.86F : 2.02F,
                                0.075F, heading, galvanized);
                        }
                    }
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        2.52F, 0.04F, d-.30F, heading, concrete);
                    const auto gutter = point(1.34F, 0.0F);
                    append_box_geometry(mesh, parcel, gutter.x, ground_y + 1.98F,
                        gutter.z, 0.07F, 0.10F, d + 0.05F, heading, metal);
                    // Polycarbonate corrugations and the eave framing remain
                    // actual relief at the street angle, rather than a flat
                    // transparent-looking slab with four unrelated posts.
                    for(unsigned rib=0;rib<12;++rib) {
                        const float local_x=-1.24F+static_cast<float>(rib)*2.48F/11.F;
                        const auto p=point(local_x,0);
                        append_box_geometry(mesh,parcel,p.x,
                            ground_y+1.85F+(local_x+1.35F)*.22F/2.70F,p.z,
                            .028F,.022F,d-.03F,heading,galvanized);
                    }
                    for(float along:{-d*.5F+.14F,d*.5F-.14F}) {
                        const auto p=point(0,along);
                        append_profile_beam_geometry(mesh,parcel,p.x,p.z,
                            -1.35F,ground_y+1.79F,1.35F,ground_y+2.01F,
                            .045F,.055F,heading,metal);
                    }
                    // A compact seasonal tyre rack belongs under the back
                    // corner, leaving the central parking/walking bay open.
                    const auto rack=point(-.94F,-d*.5F+.44F);
                    for(float shelf_y:{.12F,.59F})
                        append_box_geometry(mesh,parcel,rack.x,ground_y+shelf_y,rack.z,
                            .45F,.035F,.62F,heading,galvanized);
                    for(float local_z:{-.19F,.19F}) {
                        const auto tyre=point(-.94F,-d*.5F+.44F+local_z);
                        append_wheel_geometry(mesh,parcel,tyre.x,ground_y+.17F,
                            tyre.z,.19F,.09F,heading,rubber);
                    }
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 41U, density * 0.60F)) {
        const auto heading = signed_random(seed, 43U) * 0.15F;
        if (const auto position=frontage_position(42U,1.45F,.34F,heading)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Bicycle,
                180U, 840U, [&] {
                    const float wheel = 0.42F;
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    for (const float along : {-wheel,wheel}) {
                        append_wheel_geometry(mesh, parcel, x + along * c,
                            ground_y, z + along * s, 0.28F, 0.07F,
                            heading, rubber);
                    }
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -wheel, ground_y + 0.28F, 0.0F, ground_y + 0.66F,
                        0.065F, 0.055F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        0.0F, ground_y + 0.66F, wheel, ground_y + 0.28F,
                        0.065F, 0.055F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -wheel, ground_y + 0.28F, wheel, ground_y + 0.28F,
                        0.055F, 0.050F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.05F, ground_y + 0.56F, -0.13F, ground_y + 0.82F,
                        0.050F, 0.050F, heading, metal);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        0.30F, ground_y + 0.30F, 0.39F, ground_y + 0.91F,
                        0.050F, 0.050F, heading, metal);
                    append_box_geometry(mesh, parcel, x - 0.15F * c,
                        ground_y + 0.80F, z - 0.15F * s,
                        0.22F, 0.055F, 0.12F, heading, charcoal);
                    append_box_geometry(mesh, parcel, x + 0.39F * c,
                        ground_y + 0.88F, z + 0.39F * s,
                        0.30F, 0.050F, 0.050F, heading, metal);
                    DetailPropBuilder cycle{mesh,parcel,x,ground_y,z,heading};
                    cycle.box(-.39,.62,0,.34,.025,.15,galvanized);
                    cycle.box(.46,.76,0,.30,.025,.31,galvanized);
                    for(double side:{-.145,.145}) {
                        cycle.box(.46,.79,side,.30,.17,.018,metal);
                        cycle.box(.46,.96,side,.30,.018,.025,galvanized);
                    }
                    for(double along:{.315,.605})
                        cycle.box(along,.79,0,.018,.17,.31,galvanized);
                    return true;
                });
        }
    }
    if (residential && selected(seed, 51U, density * 0.25F)) {
        const auto x = frontage_x(52U);
        const auto z = front_center(0.14F);
        const auto heading = signed_random(seed, 53U) * 0.25F;
        if (fits(parcel, x, z, 0.95F, 0.16F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Scooter,
                76U, 372U, [&] {
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    for (const float along : {-0.30F,0.30F})
                        append_wheel_geometry(mesh, parcel, x + along * c,
                            ground_y, z + along * s, 0.19F, 0.07F,
                            heading, rubber);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.18F, z,
                        0.70F, 0.10F, 0.14F, heading, red);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.18F, ground_y + 0.26F, 0.25F, ground_y + 0.48F,
                        0.085F, 0.10F, heading, red);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        0.24F, ground_y + 0.38F, 0.32F, ground_y + 0.92F,
                        0.055F, 0.055F, heading, metal);
                    append_box_geometry(mesh, parcel, x - 0.11F * c,
                        ground_y + 0.49F, z - 0.11F * s,
                        0.32F, 0.12F, 0.22F, heading, charcoal);
                    append_box_geometry(mesh, parcel, x + 0.32F * c,
                        ground_y + 0.90F, z + 0.32F * s,
                        0.32F, 0.05F, 0.05F, heading, metal);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 61U, 0.35F + density * 0.45F)) {
        const auto heading = signed_random(seed, 65U) * 0.12F;
        const auto height = 1.0F + unit_random(seed, 64U) * 0.18F;
        if (const auto position=frontage_position(63U,.48F,.38F,heading)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Mailbox,
                48U, 216U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        0.10F, height * 0.64F, 0.10F, heading, galvanized);
                    append_box_geometry(mesh, parcel, x, ground_y + height * 0.58F,
                        z, 0.44F, height * 0.36F, 0.32F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.23F, ground_y + height * 0.94F,
                        0.23F, ground_y + height * 1.01F,
                        0.065F, 0.35F, heading, metal);
                    append_box_geometry(mesh, parcel, x, ground_y + height * 0.76F,
                        z + 0.17F, 0.31F, 0.13F, 0.025F, heading, cream);
                    append_box_geometry(mesh, parcel, x, ground_y + height * 0.63F,
                        z + 0.172F, 0.24F, 0.045F, 0.025F, heading, charcoal);
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        0.28F, 0.07F, 0.28F, heading, concrete);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 71U, density * 0.64F)) {
        const auto heading = signed_random(seed, 74U) * 0.08F;
        if (const auto position=frontage_position(73U,1.42F,.82F,heading)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::GarbageNet,
                5000U, 26000U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,heading};
                    append_detailed_garbage_net(detail);
                    return true;
                });
        }
    }

    if ((commercial || mixed) && selected(seed, 101U, density * 0.95F)) {
        if (const auto position=frontage_position(102U,1.98F,.90F)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::VendingMachine,
                    2500U, 11000U, [&] {
                DetailPropBuilder detail{mesh,parcel,x,ground_y,z,0};
                append_detailed_vending(detail);
                return true;
            });
        }
    }
    if ((commercial || mixed) && selected(seed, 111U, density * 0.72F)) {
        const auto heading = signed_random(seed, 113U) * 0.10F;
        if (const auto position=frontage_position(112U,.84F,.34F,heading)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BannerFlag,
                400U, 1600U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,heading};
                    append_detailed_banner(detail);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 121U, density * 0.78F)) {
        if (const auto position=frontage_position(122U,.85F,.52F)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::SandwichBoard,
                600U, 2300U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,0};
                    append_detailed_sandwich(detail);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 131U, density * 0.52F)) {
        if (const auto position=frontage_position(132U,.36F,.36F)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::TrafficCone,
                62U, 324U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        0.36F, 0.055F, 0.36F, 0.0F, rubber);
                    append_frustum_geometry(mesh, parcel, x, ground_y + 0.05F,
                        z, 0.16F, 0.105F, 0.24F, 0.0F, orange);
                    append_frustum_geometry(mesh, parcel, x, ground_y + 0.29F,
                        z, 0.105F, 0.080F, 0.12F, 0.0F, white);
                    append_frustum_geometry(mesh, parcel, x, ground_y + 0.41F,
                        z, 0.080F, 0.035F, 0.19F, 0.0F, orange);
                    return true;
                });
    }
    }
    if ((commercial || mixed) && selected(seed, 141U, density * 0.58F)) {
        if (const auto position=frontage_position(142U,1.90F,1.90F)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BikeParking,
                550U, 2500U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,0};
                    append_detailed_cycle_parking(detail,false);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 151U, density * 0.65F)) {
        if (const auto position=frontage_position(153U,.52F,.46F)) {
            const auto [x,z]=*position;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::SmallBin,
                40U, 180U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        0.46F, 0.66F, 0.40F, 0.0F, green);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.66F, z,
                        0.50F, 0.09F, 0.43F, 0.0F, charcoal);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.46F,
                        z + 0.212F, 0.30F, 0.12F, 0.025F, 0.0F, rubber);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.72F,
                        z + 0.10F, 0.24F, 0.08F, 0.10F, 0.0F, metal);
                    append_box_geometry(mesh, parcel, x, ground_y,
                        z + 0.15F, 0.18F, 0.055F, 0.16F, 0.0F, galvanized);
                    return true;
                });
        }
    }

    if (industrial && selected(seed, 201U, density * 0.63F)) {
        const auto x = signed_random(seed, 202U) * std::max(0.2F, width * 0.25F);
        const auto z = back_center(1.0F);
        const auto heading = signed_random(seed, 203U) * 0.16F;
        if (fits(parcel, x, z, 1.04F, 1.04F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Pallet,
                64U, 288U, [&] {
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    for (const float runner_x : {-0.39F,0.0F,0.39F}) {
                        append_box_geometry(mesh, parcel,
                            x + runner_x * c, ground_y,
                            z + runner_x * s, 0.12F, 0.12F, 0.96F,
                            heading, wood);
                    }
                    for (std::uint32_t slat = 0U; slat < 5U; ++slat) {
                        const float local_z = -0.40F + static_cast<float>(slat) * 0.20F;
                        append_box_geometry(mesh, parcel,
                            x - local_z * s, ground_y + 0.12F,
                            z + local_z * c, 0.96F, 0.075F, 0.13F,
                            heading, cream);
                    }
                    return true;
                });
        }
    }
    if (industrial && selected(seed, 211U, density * 0.52F)) {
        const auto x = signed_random(seed, 213U) * width * 0.2F;
        const auto z = back_center(2.16F);
        const auto container_width = std::clamp(width * 0.24F, 2.0F, 4.2F);
        const auto heading = signed_random(seed, 214U) * 0.07F;
        if (fits(parcel, x, z, container_width + 0.08F, 2.18F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Container,
                96U, 432U, [&] {
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    const auto point = [&](float local_x, float local_z) {
                        return LocalPoint{x + local_x * c - local_z * s,
                            z + local_x * s + local_z * c};
                    };
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        container_width, 1.90F, 2.10F, heading, blue);
                    for (const float rail_y : {0.0F,1.82F})
                        append_box_geometry(mesh, parcel, x, ground_y + rail_y,
                            z, container_width + 0.06F, 0.08F, 2.16F,
                            heading, metal);
                    for (std::uint32_t rib = 0U; rib < 5U; ++rib) {
                        const float local_x = -container_width * 0.40F +
                            container_width * 0.20F * static_cast<float>(rib);
                        const auto p = point(local_x, 0.0F);
                        append_box_geometry(mesh, parcel, p.x, ground_y + 0.10F,
                            p.z, 0.055F, 1.68F, 2.13F, heading, pale_blue);
                    }
                    for (const float door_x : {-0.26F,0.26F}) {
                        const auto p = point(door_x * container_width, -1.075F);
                        append_box_geometry(mesh, parcel, p.x, ground_y + 0.10F,
                            p.z, container_width * 0.47F, 1.66F, 0.035F,
                            heading, blue);
                    }
                    for (const float lock_x : {-0.045F,0.045F}) {
                        const auto p = point(lock_x, -1.098F);
                        append_box_geometry(mesh, parcel, p.x, ground_y + 0.18F,
                            p.z, 0.035F, 1.36F, 0.035F, heading, galvanized);
                    }
                    return true;
                });
        }
    }
    if (industrial && selected(seed, 221U, density * 0.48F)) {
        const auto x = signed_random(seed, 222U) * width * 0.25F;
        const auto z = back_center(0.68F);
        if (fits(parcel, x, z, 0.68F, 0.68F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Drum,
                72U, 384U, [&] {
                    append_cylinder_geometry(mesh, parcel, x, ground_y, z,
                        0.29F, 0.82F, 0.0F, yellow);
                    append_cylinder_geometry(mesh, parcel, x, ground_y + 0.08F,
                        z, 0.325F, 0.065F, 0.0F, metal);
                    append_cylinder_geometry(mesh, parcel, x, ground_y + 0.67F,
                        z, 0.325F, 0.065F, 0.0F, metal);
                    append_cylinder_geometry(mesh, parcel, x, ground_y + 0.82F,
                        z, 0.30F, 0.055F, 0.0F, cream);
                    return true;
                });
        }
    }
    if (industrial && selected(seed, 231U, density * 0.95F)) {
        const auto segment = std::clamp(width * 0.65F, 2.0F, 7.0F);
        const auto x = signed_random(seed, 232U) * width * 0.12F;
        const auto z = back_center(0.08F);
        if (fits(parcel, x, z, segment, 0.08F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::YardFence,
                200U, 900U, [&] {
                    for (unsigned picket = 0; picket < 16; ++picket) {
                        append_box_geometry(mesh, parcel,
                            x - segment * .5F + .12F + (segment - .24F) * picket / 15.0F,
                            ground_y + .20F, z, .022F, 1.08F, .025F, 0.0F, galvanized);
                    }
                    for (std::uint32_t post = 0U; post < 4U; ++post) {
                        const float post_x = x - segment * 0.5F + 0.08F +
                            (segment - 0.16F) * static_cast<float>(post) / 3.0F;
                        append_box_geometry(mesh, parcel, post_x, ground_y, z,
                            0.08F, 1.4F, 0.08F, 0.0F, fence);
                    }
                    append_box_geometry(mesh, parcel, x, ground_y + 1.1F, z, segment, 0.06F, 0.04F, 0.0F, fence);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.58F, z, segment, 0.04F, 0.04F, 0.0F, fence);
                    const float bay = (segment - 0.16F) / 3.0F;
                    for (std::uint32_t diagonal = 0U; diagonal < 3U; ++diagonal) {
                        const float start = -segment * 0.5F + 0.10F +
                            bay * static_cast<float>(diagonal);
                        append_profile_beam_geometry(mesh, parcel, x, z,
                            start, ground_y + 0.22F, start + bay,
                            ground_y + 1.08F, 0.035F, 0.030F, 0.0F, galvanized);
                    }
                    return true;
                });
        }
    }

    if ((office || mixed) && selected(seed, 301U, density * 0.70F)) {
        const auto x = frontage_x(302U);
        for (std::uint32_t bollard = 0U; bollard < 3U; ++bollard) {
            const float bollard_x = x - 0.7F +
                static_cast<float>(bollard) * 0.7F;
            const auto z = front_center(0.26F);
            if (!fits(parcel, bollard_x, z, 0.28F, 0.28F)) continue;
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Bollard,
                44U, 228U, [&] {
                    append_box_geometry(mesh, parcel, bollard_x, ground_y, z,
                        0.28F, 0.07F, 0.28F, 0.0F, rubber);
                    append_cylinder_geometry(mesh, parcel, bollard_x,
                        ground_y + 0.055F, z, 0.105F, 0.66F, 0.0F, metal);
                    append_cylinder_geometry(mesh, parcel, bollard_x,
                        ground_y + 0.51F, z, 0.112F, 0.13F, 0.0F,
                        light_panel);
                    return true;
                });
        }
    }
    if ((residential || commercial) && selected(seed, 309U, density * .38F)) {
        if(const auto position=frontage_position(310U,.40F,.40F)) {
            const auto [x,z]=*position;
            try_prop(mesh,parcel,budget,metrics,ParcelLifePropFamily::Planter,
                400U,1600U,[&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,0};
                    append_detailed_domestic_pot(detail,static_cast<unsigned>(seed%3));
                    return true;
                });
        }
    }
    if ((office || mixed) && selected(seed, 311U, density * 0.63F)) {
        const auto x = frontage_x(312U);
        const auto z = front_center(0.56F);
        if (fits(parcel, x, z, 0.94F, 0.56F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Planter,
                1600U, 7500U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,0};
                    append_detailed_flower_planter(detail,.94,.56,false);
                    return true;
                });
        }
    }
    if ((office || mixed) && selected(seed, 321U, density * 0.44F)) {
        const auto x = frontage_x(322U);
        const auto z = front_center(0.54F);
        if (fits(parcel, x, z, 1.30F, 0.54F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BikeRack,
                88U, 396U, [&] {
                    // Three inverted-U hoops communicate a bicycle stand in
                    // silhouette; the two base rails keep it visually seated.
                    for (const float rack_x : {-0.46F, 0.0F, 0.46F}) {
                        for (const float rack_z : {-0.18F, 0.18F})
                            append_box_geometry(mesh, parcel, x + rack_x,
                                ground_y, z + rack_z, 0.055F, 0.67F,
                                0.055F, 0.0F, galvanized);
                        append_box_geometry(mesh, parcel, x + rack_x,
                            ground_y + 0.63F, z, 0.055F, 0.055F,
                            0.415F, 0.0F, galvanized);
                    }
                    for (const float rail_z : {-0.18F, 0.18F})
                        append_box_geometry(mesh, parcel, x, ground_y,
                            z + rail_z, 1.16F, 0.045F, 0.07F,
                            0.0F, metal);
                    return true;
            });
        }
    }

    // Each use-aware access/yard detail also owns a varied full-lot urban base.
    // This removes implausible terrain grass between dense buildings while the
    // smaller street/rear patch keeps adjacent parcels from reading as one
    // procedural slab.
    if (residential) {
        // Detached homes need the same actual door-to-street connection as
        // apartments. Randomly offset shallow patches could end in the lawn
        // or miss an authored side-offset doorway altogether.
        const auto patch_width = entrance_width;
        const auto patch_depth = entrance_depth;
        const auto x = entrance_x;
        const auto heading = 0.0F; // Access paving follows the property boundary.
        const auto z = entrance_z;
        if (unit_random(seed, 506U) < 0.58F)
            ground_patch(ParcelLifePropFamily::ResidentialGravel, x, z,
                patch_width, patch_width * (urban_residential?1.F:.76F), patch_depth, heading,
                urban_residential?yard_concrete:gravel);
        else
            ground_patch(ParcelLifePropFamily::ResidentialDriveway, x, z,
                patch_width, patch_width * (urban_residential?1.F:.84F), patch_depth, heading, yard_concrete);
    }
    if (commercial || office || mixed) {
        ground_patch(ParcelLifePropFamily::PavedForecourt,entrance_x,
            entrance_z,entrance_width,entrance_width,entrance_depth,0,yard_concrete);
    }
    if (industrial) {
        const auto width_cap = std::max(0.60F, width * 0.90F);
        const auto patch_width = std::min(width_cap,
            std::max(1.00F, width * (0.58F + unit_random(seed, 542U) * 0.28F)));
        const auto depth_cap = std::max(1.20F, depth * 0.52F);
        const auto patch_depth = std::min(depth_cap,
            std::max(1.20F, depth * (0.28F + unit_random(seed, 543U) * 0.20F)));
        const auto x = signed_random(seed, 544U) * width * 0.10F;
        const auto heading = signed_random(seed, 545U) * 0.16F;
        const auto color = unit_random(seed, 546U) < 0.55F ? yard_concrete : asphalt;
        ground_patch(ParcelLifePropFamily::IndustrialYard, x,
            back_center(patch_depth), patch_width, patch_width * 0.88F,
            patch_depth, heading, color);
    }

    // Parking is correlated with use and access, but deliberately sampled per
    // parcel so a whole district does not become a repeated car carpet.  One
    // vehicle is the normal case; a second one is reserved for larger,
    // better-connected lots.  The dimensions are Japanese urban scale.
    float parking_chance = 0.0F;
    if (residential) parking_chance = 0.48F;
    else if (commercial) parking_chance = 0.62F;
    else if (industrial) parking_chance = 0.74F;
    else if (office) parking_chance = 0.46F;
    else if (mixed) parking_chance = 0.58F;
    parking_chance *= std::clamp(static_cast<float>(parcel.area / 720.0), 0.62F, 1.25F);
    parking_chance *= 0.78F + occupancy_activity * 0.36F;
    if (selected(seed, 401U, density * parking_chance)) {
        const auto x = signed_random(seed, 402U) * std::max(0.12F, width * 0.24F);
        const auto heading = signed_random(seed, 403U) * 0.10F;
        const auto type = unit_random(seed, 404U);
        if (industrial) {
            if (type < 0.48F)
                vehicle(ParcelLifePropFamily::ParkedVan, x, back_center(3.8F),
                    1.75F, 3.9F, 0.62F, 1.48F, 2.15F, 0.72F, heading, white);
            else
                vehicle(ParcelLifePropFamily::ParkedTruck, x, back_center(4.5F),
                    1.90F, 4.6F, 0.70F, 1.72F, 1.10F, 0.82F, heading, red);
        } else if (residential) {
            if (type < 0.46F)
                vehicle(ParcelLifePropFamily::ParkedKei, x, front_center(3.1F),
                    1.45F, 3.05F, 0.48F, 1.18F, 1.38F, 0.62F, heading, blue);
            else if (type < 0.86F)
                vehicle(ParcelLifePropFamily::ParkedSedan, x, front_center(4.15F),
                    1.70F, 4.15F, 0.52F, 1.38F, 2.00F, 0.64F, heading, white);
            else
                vehicle(ParcelLifePropFamily::ParkedVan, x, front_center(3.8F),
                    1.75F, 3.9F, 0.62F, 1.48F, 2.15F, 0.72F, heading, yellow);
        } else if (commercial || mixed) {
            if (type < 0.30F)
                vehicle(ParcelLifePropFamily::ParkedKei, x, front_center(3.1F),
                    1.45F, 3.05F, 0.48F, 1.18F, 1.38F, 0.62F, heading, blue);
            else if (type < 0.66F)
                vehicle(ParcelLifePropFamily::ParkedVan, x, front_center(3.8F),
                    1.75F, 3.9F, 0.62F, 1.48F, 2.15F, 0.72F, heading, red);
            else
                vehicle(ParcelLifePropFamily::ParkedSedan, x, front_center(4.15F),
                    1.70F, 4.15F, 0.52F, 1.38F, 2.00F, 0.64F, heading, white);
        } else {
            vehicle(ParcelLifePropFamily::ParkedSedan, x, front_center(4.15F),
                1.70F, 4.15F, 0.52F, 1.38F, 2.00F, 0.64F, heading, charcoal);
        }
    }
    if (!industrial && selected(seed, 421U, density * parking_chance * 0.30F)) {
        const auto x = signed_random(seed, 422U) * std::max(0.12F, width * 0.25F);
        const auto heading = signed_random(seed, 423U) * 0.10F;
        vehicle(ParcelLifePropFamily::ParkedKei, x, front_center(3.0F),
            1.45F, 3.0F, 0.48F, 1.18F, 1.38F, 0.62F, heading, yellow);
    }

    // People are sparse frontage cues, weighted toward destinations and
    // transit-facing mixed/commercial parcels.  A cyclist is a single grouped
    // prop (bike plus rider) and is much rarer than a parked bicycle.
    float people_chance = 0.08F;
    if (commercial) people_chance = 0.34F;
    else if (office) people_chance = 0.28F;
    else if (mixed) people_chance = 0.32F;
    else if (industrial) people_chance = 0.11F;
    else if (residential) people_chance = 0.13F;
    people_chance *= 0.55F + occupancy_activity * 0.70F;
    if (selected(seed, 461U, density * people_chance)) {
        person(ParcelLifePropFamily::Pedestrian, frontage_x(462U), front_center(0.54F),
            1.68F + unit_random(seed, 463U) * 0.16F,
            signed_random(seed, 464U) * 0.22F,
            unit_random(seed, 465U) < 0.5F ? blue : red);
    }
    if (selected(seed, 471U, density * people_chance * 0.24F)) {
        person(ParcelLifePropFamily::Pedestrian, frontage_x(472U), front_center(0.54F),
            1.58F + unit_random(seed, 473U) * 0.20F,
            signed_random(seed, 474U) * 0.22F, green);
    }
    const auto cyclist_zone = commercial || mixed || office;
    if (cyclist_zone && selected(seed, 481U, density * 0.16F)) {
        const auto x = frontage_x(482U);
        const auto z = front_center(0.55F);
        const auto heading = signed_random(seed, 483U) * 0.18F;
        if (fits(parcel, x, z, 1.50F, 0.55F, heading)) {
            const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
            const bool added=try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Cyclist,
                2100U, 10000U, [&] {
                    DetailPropBuilder detail{mesh,parcel,x,ground_y,z,heading};
                    append_detailed_cyclist(detail);
                    return true;
                });
            if(added && individuals)record_individual(individuals->people,4U,0x504552534f4eULL,
                person_ordinal++,first_vertex,first_index,x,z);
        }
    }

    return metrics;
}

ParcelLifeDressingMetrics append_parcel_life_dressing(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y,
    const ParcelLifeDressingContext& context, IndividualVisualBatch* individuals) {
    const auto first = mesh.vertices.size();
    auto metrics = append_parcel_life_geometry(mesh,parcel,building,seed,budget,ground_y,context,individuals);
    fill_building_surface_images(mesh,surface_concrete,first,true);
    return metrics;
}

const ParcelLifeDressingCache::Result& ParcelLifeDressingCache::get(
    const building::ParcelRecord& parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y,
    const ParcelLifeDressingContext& context, std::uint64_t terrain_revision) {
    auto revision = parcel_life_dressing_revision(parcel, building);
    const auto mix = [&](std::uint64_t value) { revision ^= value; revision *= 1099511628211ULL; };
    mix(seed); mix(terrain_revision); mix(std::bit_cast<std::uint32_t>(ground_y));
    mix(city_detail_tuning_revision());
    mix(budget.max_vertices); mix(budget.max_indices); mix(budget.max_props);
    mix(budget.family_filter ? 1U + static_cast<unsigned>(*budget.family_filter) : 0U);
    mix(context.building_mesh_present); mix(context.authored_complete_site); mix(static_cast<bool>(context.sample_ground_height));
    mix(std::bit_cast<std::uint32_t>(context.building_clearance));
    mix(context.surface_only);
    mix(context.far_coarse_ground);
    mix(context.landscaped_backland);
    mix(static_cast<std::uint32_t>(context.photo_detached_index));
    mix(context.photo_detached_house_height.has_value());
    if(context.photo_detached_house_height)mix(std::bit_cast<std::uint32_t>(*context.photo_detached_house_height));
    mix(context.piloti_frontage);
    mix(context.piloti_house_height.has_value());
    if(context.piloti_house_height)mix(std::bit_cast<std::uint32_t>(*context.piloti_house_height));
    mix(context.townhouse_frontage);
    mix(context.townhouse_house_height.has_value());
    if(context.townhouse_house_height) mix(std::bit_cast<std::uint32_t>(*context.townhouse_house_height));
    mix(context.townhouse_vehicle_access);
    mix(context.building_occupancy.has_value());
    mix(context.entrance_local.has_value());
    mix(static_cast<std::uint8_t>(context.surface_override));
    mix(context.authored_surface_override);
    mix(std::bit_cast<std::uint32_t>(context.detail_density));
    mix(context.ground_boundary.size());
    for(const auto p:context.ground_boundary) {
        mix(std::bit_cast<std::uint64_t>(p[0]));mix(std::bit_cast<std::uint64_t>(p[1]));
    }
    if (context.entrance_local) {
        mix(std::bit_cast<std::uint32_t>((*context.entrance_local)[0]));
        mix(std::bit_cast<std::uint32_t>((*context.entrance_local)[1]));
    }
    if (context.building_occupancy) {
        const auto& footprint = *context.building_occupancy;
        mix(std::bit_cast<std::uint64_t>(footprint.center_x));
        mix(std::bit_cast<std::uint64_t>(footprint.center_z));
        mix(std::bit_cast<std::uint64_t>(footprint.width));
        mix(std::bit_cast<std::uint64_t>(footprint.depth));
        mix(std::bit_cast<std::uint64_t>(footprint.rotation));
    }
    auto& entry = entries_[building.id];
    if (!entry.valid || entry.revision != revision) {
        Result next;
        next.metrics = append_parcel_life_dressing(next.mesh, parcel, building,
            seed, budget, ground_y, context,&next.individuals);
        entry.value = std::move(next);
        entry.revision = revision; entry.valid = true; ++rebuilt_;
    } else ++reused_;
    entry.generation = generation_;
    return entry.value;
}

void ParcelLifeDressingCache::end_update() {
    std::erase_if(entries_, [&](const auto& pair) { return pair.second.generation != generation_; });
    if (debug_slope_enabled()) {
        std::vector<float> ranges;
        std::size_t sloped = 0, walls = 0;
        std::array<std::size_t,6> rejected{};
        for (const auto& [id, entry] : entries_) {
            const auto& metrics = entry.value.metrics;
            if (metrics.slope_height_range < 0.F) continue;
            ranges.push_back(metrics.slope_height_range);
            sloped += metrics.slope_height_range >= .15F;
            walls += metrics.slope_wall_added;
            ++rejected[static_cast<std::size_t>(metrics.slope_stair_rejection)];
        }
        std::sort(ranges.begin(), ranges.end());
        const auto count = ranges.size();
        const float median = count == 0 ? 0.F : (ranges[(count-1)/2] + ranges[count/2]) * .5F;
        core::log_format(core::LogLevel::Info,
            "Slope dressing: sampled={} sloped={} wall_parcels={} range_m_min={:.3f} median={:.3f} max={:.3f} stairs_rejected_height={} entrance={} depth={} budget={} boundary={} ",
            count, sloped, walls, count ? ranges.front() : 0.F, median, count ? ranges.back() : 0.F,
            rejected[1],rejected[2],rejected[3],rejected[4],rejected[5]);
    }
}

void append_reviewed_bicycle_geometry(RoadRenderMesh& mesh,double x,double y,double z,double heading) {
    building::ParcelRecord parcel{};
    DetailPropBuilder bicycle{mesh,parcel,x,y,z,heading};
    append_reviewed_bicycle(bicycle);
}

RoadRenderMesh build_placed_prop_mesh(const world::PlacedProp& prop,
    float ground_y, bool preview, bool valid) {
    RoadRenderMesh mesh;
    if (!world::valid_prop(prop) || !std::isfinite(ground_y)) return mesh;
    building::ParcelRecord parcel{};
    parcel.footprint.center_x = prop.x;
    parcel.footprint.center_z = prop.z;
    parcel.footprint.rotation = prop.rotation;
    const auto box = [&](float x, float y, float z, float w, float h, float d, const Color& color) {
        append_box_geometry(mesh, parcel, x, ground_y + y, z, w, h, d, 0, color);
    };

    switch (prop.kind) {
    case world::PropKind::VendingMachine: {
        DetailPropBuilder detail{mesh,parcel,0,ground_y,0,0};
        append_detailed_vending(detail);
        break;
    }
    case world::PropKind::Tree: {
        DetailPropBuilder detail{mesh,parcel,0,ground_y,0,0};
        detail.ring(0,0,0,.70,.58,.18,concrete,40);
        detail.rod({0,.08,0},{0,.145,0},.575,dirt,40);
        for(int i=0;i<24;++i) {
            const double angle=i*2*pi/24;
            detail.ellipsoid({.40*std::cos(angle),.15,.40*std::sin(angle)},
                {.037,.018,.026},gravel,6,3);
        }
        append_tree_geometry(mesh,parcel,0,ground_y+.145F,0,4.2F,1.45F,0,foliage_mid);
        break;
    }
    case world::PropKind::Bench:
        for(float x : {-.65F,.65F}) {
            box(x,0,0,.085F,.48F,.5F,fence);
            box(x,.4F,-.24F,.07F,.5F,.065F,fence);
            box(x,.61F,0,.06F,.055F,.58F,fence);
        }
        for(int slat=0;slat<4;++slat) box(0,.44F,-.2F+slat*.13F,1.8F,.055F,.105F,wood);
        for(int slat=0;slat<3;++slat) box(0,.59F+slat*.12F,-.255F,1.8F,.085F,.055F,wood);
        break;
    case world::PropKind::RecyclingBins:
        for(int bin=0;bin<3;++bin) {
            const float x=(bin-1)*.48F;
            const Color lid=bin==0 ? blue : bin==1 ? yellow : green;
            box(x,0,0,.43F,.88F,.46F,galvanized);
            box(x,.88F,0,.46F,.075F,.49F,lid);
            box(x,.67F,.24F,.25F,.12F,.022F,charcoal);
            box(x,.37F,.243F,.22F,.18F,.02F,white);
            box(x,.42F,.26F,.10F,.07F,.02F,lid);
        }
        break;
    case world::PropKind::FlowerBed: {
        DetailPropBuilder detail{mesh,parcel,0,ground_y,0,0};
        append_detailed_flower_planter(detail,2.4,1.2,true);
        break;
    }
    case world::PropKind::Driftwood: {
        // Use the same weathered, branching geometry as natural beach
        // dressing. A fixed seed keeps the placement preview identical.
        append_coastal_driftwood(mesh,prop.x,ground_y-.015F,prop.z,
            0x4452494654574f4fULL,prop.rotation,true);
        break;
    }
    case world::PropKind::SandFence:
        for(float x : {-1.3F,0.F,1.3F}) box(x,0,0,.10F,1.0F,.10F,wood);
        for(int i=0;i<15;++i) box(-1.26F+i*.18F,.06F,0,.075F,.73F,.055F,wood);
        for(float y : {.27F,.65F}) box(0,y,.045F,2.7F,.035F,.025F,fence);
        break;
    case world::PropKind::BeachSign:
        box(0,0,0,.10F,1.55F,.10F,wood);
        box(0,1.15F,0,1.05F,.62F,.08F,white);
        box(0,1.30F,.05F,.86F,.13F,.02F,blue);
        box(0,1.18F,.05F,.60F,.035F,.02F,charcoal);
        break;
    case world::PropKind::Tetrapod: {
        DetailPropBuilder detail{mesh,parcel,0,ground_y,0,0};
        box(0,0,0,.8F,.13F,.8F,concrete);
        detail.ellipsoid({0,.65,0},{.40,.40,.40},concrete,10,5);
        detail.rod({0,.55,0},{0,1.62,0},.27,concrete,10);
        for(int i=0;i<3;++i) {
            const double a=2*pi*i/3;
            detail.rod({0,.55,0},{1.05*std::cos(a),.27,1.05*std::sin(a)},.25,concrete,10);
        }
        break;
    }
    case world::PropKind::FishingBoat: {
        DetailPropBuilder detail{mesh,parcel,0,ground_y,0,0};
        constexpr std::array<double,7> xs{-1.7,-1.2,-.6,0,.6,1.2,1.7};
        constexpr std::array<double,7> widths{.08,.36,.50,.54,.50,.36,.08};
        const auto bottom=[](double x) {return .03+.22*std::pow(std::abs(x)/1.7,2);};
        const auto top=[](double x) {return .48+.13*std::pow(std::abs(x)/1.7,2);};
        box(0,0,0,1.8F,.035F,.25F,wood); // grounded keel
        for(unsigned i=0;i+1<xs.size();++i) {
            const double a=xs[i],b=xs[i+1],wa=widths[i],wb=widths[i+1];
            for(int side:{-1,1}) {
                detail.quad({a,bottom(a),side*wa*.45},{b,bottom(b),side*wb*.45},
                    {b,top(b),side*wb},{a,top(a),side*wa},white,true);
                detail.rod({a,top(a),side*wa},{b,top(b),side*wb},.035,blue,6);
            }
            detail.quad({a,bottom(a),-wa*.45},{a,bottom(a),wa*.45},
                {b,bottom(b),wb*.45},{b,bottom(b),-wb*.45},wood,true);
        }
        for(float x : {-.55F,.45F}) box(x,.40F,0,.18F,.08F,.90F,wood);
        break;
    }
    case world::PropKind::Boardwalk:
        for(float z : {-.43F,.43F}) box(0,0,z,3.F,.12F,.10F,wood);
        for(int i=0;i<14;++i) box(-1.4F+i*.215F,.12F,0,.19F,.055F,1.0F,wood);
        break;
    }
    // Preserve explicit actor tags: their packed normals and materials are
    // decoded by the actor branch. Ordinary props use authored colour code 254.
    mesh.structural_values.resize(mesh.vertices.size(), 254U);
    for (auto& code : mesh.structural_values)
        if (code!=30U && code!=31U && code!=50U && code!=52U) code=254U;
    auto finish = surface_painted_metal;
    switch (prop.kind) {
    case world::PropKind::Bench: case world::PropKind::Driftwood:
    case world::PropKind::SandFence: case world::PropKind::Boardwalk: finish=surface_wood; break;
    case world::PropKind::Tetrapod: case world::PropKind::Tree:
    case world::PropKind::FlowerBed: finish=surface_concrete; break;
    case world::PropKind::RecyclingBins: case world::PropKind::FishingBoat: finish=surface_plastic; break;
    default: break;
    }
    fill_building_surface_images(mesh,finish,0U,true);
    if (preview) for (auto& vertex : mesh.vertices) {
        vertex.color[0] = vertex.color[0]*.45F + (valid ? .06F : .55F);
        vertex.color[1] = vertex.color[1]*.45F + (valid ? .40F : .03F);
        vertex.color[2] = vertex.color[2]*.45F + (valid ? .48F : .03F);
    }
    return mesh;
}

RoadRenderMesh build_parcel_life_prop_specimen(ParcelLifePropFamily family) {
    using building::BuildingUse;
    constexpr std::array<BuildingUse,ParcelLifePropFamilyCount> uses{{
        BuildingUse::Residential,BuildingUse::Residential,BuildingUse::Residential,
        BuildingUse::Residential,BuildingUse::Residential,BuildingUse::Residential,
        BuildingUse::Residential,BuildingUse::Commercial,BuildingUse::Commercial,
        BuildingUse::Commercial,BuildingUse::Commercial,BuildingUse::Commercial,
        BuildingUse::Commercial,BuildingUse::Industrial,BuildingUse::Industrial,
        BuildingUse::Industrial,BuildingUse::Industrial,BuildingUse::Office,
        BuildingUse::Office,BuildingUse::Office,BuildingUse::Residential,
        BuildingUse::Office,BuildingUse::Commercial,BuildingUse::Industrial,
        BuildingUse::Commercial,BuildingUse::Commercial,BuildingUse::Residential,
        BuildingUse::Residential,BuildingUse::Commercial,BuildingUse::Industrial,
        BuildingUse::Residential,BuildingUse::Residential,BuildingUse::Residential,
        BuildingUse::Commercial}};
    const auto use=uses.at(static_cast<std::size_t>(family));
    building::ParcelRecord parcel{}; parcel.id=18; parcel.area=720; parcel.road_access=.85;
    parcel.land_use=use; parcel.footprint={0,0,18,22,0};
    building::BuildingEntity building{}; building.id=22; building.land_use=use;
    building.development_level=building::DevelopmentDensity::Medium; building.floor_count=3;
    building.lifecycle=building::BuildingLifecycleState::Active;
    // Full-size car and freight specimens need a genuine parking/loading yard.
    // The default 55%-covered fixture has only 2.075 m of usable side clearance.
    // This is preview fixture data only; production collision checks stay intact.
    if(family==ParcelLifePropFamily::ParkedSedan || family==ParcelLifePropFamily::ParkedVan ||
        family==ParcelLifePropFamily::ParkedTruck)
        building.floor_area=18.0*22.0*.40*building.floor_count;
    if(use==BuildingUse::Residential) building.residential_capacity=building.residential_occupancy=80;
    else if(use==BuildingUse::Commercial) building.commercial_capacity=building.commercial_occupancy=80;
    else if(use==BuildingUse::Industrial) building.industrial_capacity=building.industrial_occupancy=80;
    else building.office_capacity=building.office_occupancy=80;
    ParcelLifeDressingBudget budget{}; budget.family_filter=family;
    for(std::uint64_t seed=1;seed<=8192;++seed) {
        RoadRenderMesh mesh;
        const auto metrics=append_parcel_life_dressing(mesh,parcel,building,seed,budget);
        if(metrics.family_count(family)>0U) return mesh;
    }
    return {};
}

} // namespace metroplex::graphics
