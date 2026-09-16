#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/japanese_signs.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace metroplex::graphics {
namespace {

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

// Parked cars retain a low-poly body/cabin silhouette, then spend a modest
// fixed budget on separate glazing, tyre blocks and lamps. The truck adds a
// ribbed cargo body. These cues survive the near-camera downsample without the
// cost of round vehicle wheels on every occupied parcel.
void append_vehicle_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float width, float depth, float body_height,
    float cabin_width, float cabin_depth, float cabin_height, float heading,
    ParcelLifePropFamily family, const Color& body_color) {
    append_box_geometry(mesh, parcel, center_x, base_y, center_z, width,
        body_height, depth, heading, body_color);
    const auto c = std::cos(heading);
    const auto s = std::sin(heading);
    const auto offset = [&](float lateral, float along) -> LocalPoint {
        return {center_x + lateral * c - along * s,
            center_z + lateral * s + along * c};
    };
    const bool truck = family == ParcelLifePropFamily::ParkedTruck;
    const bool van = family == ParcelLifePropFamily::ParkedVan;
    const float cabin_along = truck ? -depth * 0.31F : -depth * 0.03F;
    const auto cabin = offset(0.0F, cabin_along);
    append_box_geometry(mesh, parcel, cabin.x, base_y + body_height * 0.76F,
        cabin.z, cabin_width, cabin_height, cabin_depth, heading, body_color);
    if (truck) {
        const auto cargo = offset(0.0F, depth * 0.18F);
        append_box_geometry(mesh, parcel, cargo.x, base_y + body_height * 0.62F,
            cargo.z, width * 0.94F, cabin_height * 1.28F, depth * 0.54F,
            heading, galvanized);
        for (const float rib : {-0.34F,0.0F,0.34F}) {
            const auto rib_center = offset(rib * width, depth * 0.18F);
            append_box_geometry(mesh, parcel, rib_center.x,
                base_y + body_height * 0.68F, rib_center.z, 0.045F,
                cabin_height * 1.15F, depth * 0.55F, heading, metal);
        }
    }

    // Four separate glazing panels retain a body-colour roof and make the
    // silhouette read as a vehicle rather than a dark cuboid sitting on one.
    const float glass_y = base_y + body_height * 0.86F;
    const auto windscreen = offset(0.0F, cabin_along - cabin_depth * 0.505F);
    const auto rear_window = offset(0.0F, cabin_along + cabin_depth * 0.505F);
    append_box_geometry(mesh, parcel, windscreen.x, glass_y, windscreen.z,
        cabin_width * 0.78F, cabin_height * 0.57F, 0.025F, heading, glass_dark);
    if (!truck) {
        append_box_geometry(mesh, parcel, rear_window.x, glass_y, rear_window.z,
            cabin_width * 0.72F, cabin_height * 0.52F, 0.025F, heading, glass_dark);
    }
    for (const float side : {-1.0F,1.0F}) {
        const auto side_window = offset(side * cabin_width * 0.505F, cabin_along);
        append_box_geometry(mesh, parcel, side_window.x, glass_y, side_window.z,
            0.025F, cabin_height * 0.52F, cabin_depth * 0.70F,
            heading, glass_dark);
    }

    // Chunky tyre blocks survive the default isometric downsample at a much
    // lower cost than four detailed cylinders.
    for (const float side : {-1.0F,1.0F}) {
        for (const float axle : {-0.31F,0.31F}) {
            const auto wheel = offset(side * width * 0.505F, axle * depth);
            append_box_geometry(mesh, parcel, wheel.x, base_y + 0.07F, wheel.z,
                0.11F, body_height * 0.62F, depth * 0.15F, heading, rubber);
        }
    }
    const auto front_lamp = offset(0.0F, -depth * 0.505F);
    append_box_geometry(mesh, parcel, front_lamp.x, base_y + body_height * 0.45F,
        front_lamp.z, width * 0.68F, 0.13F, 0.025F, heading,
        van || truck ? cream : pale_blue);
    const auto rear_lamp = offset(0.0F, depth * 0.505F);
    append_box_geometry(mesh, parcel, rear_lamp.x, base_y + body_height * 0.42F,
        rear_lamp.z, width * 0.64F, 0.12F, 0.025F, heading, red);
}

void append_person_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float height, float heading, const Color& clothes,
    const Color& skin_color) {
    // Two short legs, a compact torso and a separate head preserve a readable
    // 1:6-ish head-to-body ratio in the low-poly camera without a costly rig.
    const auto leg_height = height * 0.30F;
    const auto torso_height = height * 0.38F;
    append_box_geometry(mesh, parcel, center_x - 0.065F, base_y, center_z,
        0.095F, leg_height, 0.12F, heading, charcoal);
    append_box_geometry(mesh, parcel, center_x + 0.065F, base_y, center_z,
        0.095F, leg_height, 0.12F, heading, charcoal);
    append_box_geometry(mesh, parcel, center_x, base_y + leg_height, center_z,
        0.25F, torso_height, 0.17F, heading, clothes);
    const float shoulder_y = base_y + leg_height + torso_height * 0.82F;
    const float hand_y = base_y + leg_height + torso_height * 0.30F;
    append_profile_beam_geometry(mesh, parcel, center_x, center_z,
        -0.09F, shoulder_y, -0.25F, hand_y, 0.065F, 0.10F,
        heading, clothes);
    append_profile_beam_geometry(mesh, parcel, center_x, center_z,
        0.09F, shoulder_y, 0.25F, hand_y, 0.065F, 0.10F,
        heading, clothes);
    append_frustum_geometry(mesh, parcel, center_x,
        base_y + leg_height + torso_height, center_z, 0.125F, 0.105F,
        height - leg_height - torso_height, heading, skin_color);
}

void append_tree_geometry(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float base_y, float center_z, float height, float canopy_radius,
    std::uint8_t silhouette, const Color& canopy) {
    const auto trunk = silhouette == 1U ? 0.13F : 0.17F;
    append_cylinder_geometry(mesh, parcel, center_x, base_y, center_z, trunk,
        height * 0.40F, 0.0F, wood);
    append_profile_beam_geometry(mesh, parcel, center_x, center_z,
        0.0F, base_y + height * 0.25F, -canopy_radius * 0.34F,
        base_y + height * 0.48F, 0.10F, 0.10F, 0.0F, wood);
    append_profile_beam_geometry(mesh, parcel, center_x, center_z,
        0.0F, base_y + height * 0.29F, canopy_radius * 0.31F,
        base_y + height * 0.52F, 0.09F, 0.09F, 0.0F, wood);
    if (silhouette == 0U) {
        // Broad street tree: one squat crown reads as a deciduous canopy.
        append_frustum_geometry(mesh, parcel, center_x, base_y + height * 0.28F,
            center_z, canopy_radius, canopy_radius * 0.76F, height * 0.72F,
            0.0F, canopy);
    } else if (silhouette == 1U) {
        // Japanese garden conifer: stacked taper gives a distinct triangular
        // profile at almost the same cost as the round tree.
        append_frustum_geometry(mesh, parcel, center_x, base_y + height * 0.32F,
            center_z, canopy_radius * 0.72F, canopy_radius * 0.22F,
            height * 0.68F, 0.0F, canopy);
    } else {
        // Umbrella/pine variant uses a low first tier and a smaller cap.
        append_frustum_geometry(mesh, parcel, center_x, base_y + height * 0.25F,
            center_z, canopy_radius, canopy_radius * 0.50F, height * 0.47F,
            0.0F, canopy);
        append_frustum_geometry(mesh, parcel, center_x, base_y + height * 0.59F,
            center_z, canopy_radius * 0.58F, canopy_radius * 0.18F,
            height * 0.38F, 0.0F, foliage_deep);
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

// A ground patch is a single flat, raised trapezoid. Using four
// vertices keeps both the full-lot urban base and its smaller driveway/yard
// detail cheap. Eight centimetres is intentional: millimetre offsets collapse
// to the same depth value in a long perspective view and made concrete lots
// flicker against terrain even though they looked separated at street level.
void append_ground_patch_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float frontage_width, float back_width, float depth,
    float heading, const Color& color) {
    const auto c = static_cast<float>(std::cos(heading));
    const auto s = static_cast<float>(std::sin(heading));
    const auto half_front = frontage_width * 0.5F;
    const auto half_back = back_width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto add_point = [&](float x, float z) {
        append_vertex(mesh, parcel, center_x + x * c - z * s,
            base_y + 0.080F, center_z + x * s + z * c, color);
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

ParcelLifeDressingMetrics append_parcel_life_dressing(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y,
    const ParcelLifeDressingContext& context) {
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

    seed = splitmix64(seed ^ parcel.id ^ (building.id << 1U) ^
        (static_cast<std::uint64_t>(building.land_use) << 56U));
    const auto density = use_density(parcel, building);
    const auto occupancy_activity = occupied_activity_for_visuals(building);
    const auto width = static_cast<float>(parcel.footprint.width);
    const auto depth = static_cast<float>(parcel.footprint.depth);
    // Parcel/building coordinates use local +Z as the road-facing frontage.
    // Keep rear vegetation/industrial storage on -Z and storefront cues on
    // +Z so authored and fallback buildings share one orientation contract.
    const auto front_z = depth * 0.5F;
    const auto back_z = -depth * 0.5F;
    const auto inferred_occupancy = inferred_building_occupancy(parcel, building);
    const auto& building_occupancy = context.building_occupancy.has_value() &&
        valid_footprint(*context.building_occupancy) ?
        *context.building_occupancy : inferred_occupancy;
    // This local callable deliberately shadows the old bounds-only helper so
    // every existing logical prop gets the building-clearance gate. Ground
    // treatments use fits_inside_parcel explicitly: paving may continue below
    // a structure, while raised detail and street furniture may not.
    std::optional<building::ParcelFootprint> cycle_court_occupancy;
    const auto fits = [&](const building::ParcelRecord& candidate_parcel,
        float center_x, float center_z, float object_width,
        float object_depth, float heading = 0.0F) noexcept {
        return fits_inside_parcel(candidate_parcel, center_x, center_z,
                object_width, object_depth, heading) &&
            footprint_clears_building(candidate_parcel, building_occupancy,
                context.building_clearance, center_x, center_z,
                object_width, object_depth, heading) &&
            (!cycle_court_occupancy || footprint_clears_building(
                candidate_parcel, *cycle_court_occupancy, 0.12F,
                center_x, center_z, object_width, object_depth, heading));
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
        const auto first_vertex = target.vertices.size();
        if (!try_prop_impl(target, candidate_parcel, candidate_budget,
                candidate_metrics, family, vertex_count, index_count,
                append)) return false;
        if (context.sample_ground_height && target.vertices.size() > first_vertex) {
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
    const auto frontage_x = [&](std::uint64_t salt) noexcept {
        return signed_random(seed, salt) * std::max(0.15F, width * 0.27F);
    };
    const auto front_center = [&](float object_depth) noexcept {
        return front_z - 0.12F - object_depth * 0.5F;
    };
    const auto back_center = [&](float object_depth) noexcept {
        return back_z + 0.12F + object_depth * 0.5F;
    };
    const auto vehicle = [&](ParcelLifePropFamily family, float x, float z,
        float w, float d, float body_h, float cabin_w, float cabin_d,
        float cabin_h, float heading, const Color& body_color) {
        // Tyre blocks and lamps protrude slightly beyond the nominal body.
        // Reserve their complete envelope for both lot and building checks.
        const auto placement_width = w + 0.14F;
        const auto placement_depth = d + 0.06F;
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
        const bool truck = family == ParcelLifePropFamily::ParkedTruck;
        const std::size_t reserved_vertices = truck ? 120U : 96U;
        const std::size_t reserved_indices = truck ? 540U : 432U;
        return try_prop(mesh, parcel, budget, metrics, family,
            reserved_vertices, reserved_indices, [&] {
            append_vehicle_geometry(mesh, parcel, x, ground_y, z, w, d,
                body_h, cabin_w, cabin_d, cabin_h, heading, family, body_color);
            return true;
        });
    };
    const auto person = [&](ParcelLifePropFamily family, float x, float z,
        float h, float heading, const Color& clothes) {
        if (!fits(parcel, x, z, 0.34F, 0.28F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 58U, 276U, [&] {
            append_person_geometry(mesh, parcel, x, ground_y, z, h, heading,
                clothes, skin);
            return true;
        });
    };
    const auto ground_patch = [&](ParcelLifePropFamily family, float x, float z,
        float frontage_width, float back_width, float patch_depth,
        float heading, const Color& color) {
        const auto patch_width = std::max(frontage_width, back_width);
        if (!fits_inside_parcel(parcel, x, z, patch_width, patch_depth, heading))
            return false;
        const auto encoded_texture = [&]() -> std::uint32_t {
            switch (family) {
            case ParcelLifePropFamily::ResidentialGravel:
                if (unit_random(seed, 507U) < 0.16F)
                    return parcel_life_ground_weedy_soil_texture;
                return unit_random(seed, 508U) < 0.52F ?
                    parcel_life_ground_gravel_01_texture :
                    parcel_life_ground_gravel_02_texture;
            case ParcelLifePropFamily::ResidentialDriveway:
                return parcel_life_ground_concrete_texture;
            case ParcelLifePropFamily::PavedForecourt:
                // Shops tend toward patched asphalt; offices and the less
                // weathered half of mixed-use frontages receive concrete.
                return unit_random(seed, 527U) < 0.54F ?
                    parcel_life_ground_asphalt_texture :
                    parcel_life_ground_concrete_texture;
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
            const auto surface = unit_random(seed, 509U);
            lot_texture = surface < 0.34F ? parcel_life_ground_concrete_texture :
                surface < 0.68F ? parcel_life_ground_gravel_01_texture :
                    parcel_life_ground_gravel_02_texture;
            lot_color = surface < 0.34F ? yard_concrete : gravel;
        } else if (family == ParcelLifePropFamily::IndustrialYard) {
            lot_texture = unit_random(seed, 549U) < 0.42F ?
                parcel_life_ground_asphalt_texture : parcel_life_ground_gravel_02_texture;
            lot_color = lot_texture == parcel_life_ground_asphalt_texture ? asphalt : gravel;
        } else if (family == ParcelLifePropFamily::PavedForecourt &&
            unit_random(seed, 529U) < 0.46F) {
            lot_texture = parcel_life_ground_asphalt_texture;
            lot_color = asphalt;
        }
        const bool residential_ground = family == ParcelLifePropFamily::ResidentialGravel ||
            family == ParcelLifePropFamily::ResidentialDriveway;
        const bool business_ground = family == ParcelLifePropFamily::PavedForecourt;
        const auto detail_boxes = family == ParcelLifePropFamily::IndustrialYard ?
            4U : 3U;
        return try_prop(mesh, parcel, budget, metrics, family,
            8U + detail_boxes * 8U + (residential_ground ? 12U : 0U) + (business_ground ? 24U : 0U),
            12U + detail_boxes * 36U + (residential_ground ? 18U : 0U) + (business_ground ? 36U : 0U), [&] {
            const auto mark_ground_material = [&](std::size_t first,
                std::uint32_t texture, const Color& surface_color) {
                for (auto index = first; index < mesh.vertices.size(); ++index) {
                    mesh.vertices[index].road_flags = material_for(surface_color);
                    mesh.vertices[index].asset_material =
                        parcel_life_ground_material_marker |
                        parcel_life_ground_patch_uv_marker | texture;
                }
            };

            // Dense Japanese urban parcels are normally hardscaped even in
            // the narrow side and rear clearances. Cover the complete lot with
            // varied concrete/gravel/asphalt before adding the smaller access
            // treatment, so terrain grass cannot read as a suburban lawn.
            const auto lot_inset = std::min(0.10F,
                std::max(0.01F, std::min(width, depth) * 0.015F));
            const auto lot_width = std::max(0.10F, width - lot_inset * 2.0F);
            const auto lot_depth = std::max(0.10F, depth - lot_inset * 2.0F);
            const auto lot_first_vertex = mesh.vertices.size();
            append_ground_patch_geometry(mesh, parcel, 0.0F, ground_y,
                0.0F, lot_width, lot_width, lot_depth, 0.0F, lot_color);
            mark_ground_material(lot_first_vertex, lot_texture, lot_color);

            if (business_ground) {
                // Continuous street threshold, rear service strip, side access,
                // and flush drains define uses without placing obstacles over
                // entrances. These patches stay within the rotated property.
                const auto band = [&](float sx, float sz, float sw, float sd,
                    std::uint32_t texture, const Color& tint) {
                    const auto first = mesh.vertices.size();
                    append_ground_patch_geometry(mesh, parcel, sx, ground_y + .040F,
                        sz, sw, sw, sd, 0.0F, tint);
                    mark_ground_material(first, texture, tint);
                };
                const float apron = std::min(2.2F, lot_depth * .22F);
                const float rear = std::min(2.6F, lot_depth * .24F);
                const float access = std::min(1.2F, lot_width * .18F);
                const Color drain{.19F,.22F,.22F,1.0F};
                band(0,(lot_depth-apron)*.5F,lot_width,apron,
                    parcel_life_ground_concrete_texture,concrete);
                band(0,-(lot_depth-rear)*.5F,lot_width,rear,
                    parcel_life_ground_asphalt_texture,asphalt);
                band((lot_width-access)*.5F,(rear-apron)*.5F,access,
                    lot_depth-apron-rear,parcel_life_ground_concrete_texture,yard_concrete);
                band(-(lot_width-.12F)*.5F,0,.12F,lot_depth,
                    parcel_life_ground_concrete_texture,drain);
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
                        sz, sw, sw, sd, 0.0F, tint);
                    mark_ground_material(first, texture, tint);
                };
                const float apron_depth = std::min(3.2F, lot_depth * .25F);
                const float rear_depth = std::min(1.6F, lot_depth * .17F);
                const float path_width = std::min(.95F, lot_width * .16F);
                surface(0, (lot_depth - apron_depth) * .5F, lot_width, apron_depth,
                    parcel_life_ground_concrete_texture, yard_concrete);
                surface(-(lot_width - path_width) * .5F,
                    (rear_depth - apron_depth) * .5F, path_width,
                    lot_depth - apron_depth - rear_depth,
                    parcel_life_ground_concrete_texture, concrete);
                surface(0, -(lot_depth - rear_depth) * .5F, lot_width, rear_depth,
                    parcel_life_ground_gravel_02_texture, gravel);
            }

            const auto first_vertex = mesh.vertices.size();
            append_ground_patch_geometry(mesh, parcel, x, ground_y + .080F, z,
                frontage_width, back_width, patch_depth, heading, color);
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
                append_box_geometry(mesh, parcel, point.x, ground_y + 0.020F,
                    point.z, detail_width, 0.018F, detail_depth, heading,
                    detail_color);
            };

            switch (family) {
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
                // Parking bay lines plus a tactile frontage strip distinguish
                // a shop/office forecourt from a residential driveway.
                for (const float side : {-1.0F, 1.0F})
                    detail_box(side * patch_width * 0.31F, 0.04F,
                        0.055F, patch_depth * 0.72F, white);
                detail_box(0.0F, patch_depth * 0.35F,
                    patch_width * 0.72F, 0.11F, yellow);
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
        // A tree is one logical prop even when its trunk and canopy use two or
        // three primitives.  The conservative reservation keeps the shared
        // parcel budget honest for the tiered silhouette.
        return try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Tree,
            70U, 360U, [&] {
                append_tree_geometry(mesh, parcel, x, ground_y, z, h, radius,
                    silhouette, canopy);
                return true;
            });
    };
    const auto shrub = [&](float x, float z, float radius, float h,
        const Color& color) {
        if (!fits(parcel, x, z, radius * 2.55F, radius * 2.0F)) return false;
        return try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Shrub,
            54U, 288U, [&] {
            append_frustum_geometry(mesh, parcel, x, ground_y, z, radius,
                radius * 0.72F, h, 0.0F, color);
            append_frustum_geometry(mesh, parcel, x - radius * 0.58F,
                ground_y, z + radius * 0.14F, radius * 0.68F,
                radius * 0.42F, h * 0.78F, 0.0F, foliage_deep);
            append_frustum_geometry(mesh, parcel, x + radius * 0.52F,
                ground_y, z - radius * 0.16F, radius * 0.62F,
                radius * 0.40F, h * 0.72F, 0.0F, foliage_light);
            return true;
        });
    };
    const auto air_conditioner = [&](float x, float z, float heading) {
        if (!fits(parcel, x, z, 0.72F, 0.48F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics,
            ParcelLifePropFamily::AirConditioner, 58U, 276U, [&] {
                append_box_geometry(mesh, parcel, x, ground_y, z, 0.72F,
                    0.58F, 0.48F, heading, white);
                // A pair of dark slats gives the block a condenser face and
                // prevents it reading as another anonymous storage box.
                append_box_geometry(mesh, parcel, x, ground_y + 0.20F,
                    z - 0.245F, 0.46F, 0.055F, 0.018F, heading, metal);
                append_box_geometry(mesh, parcel, x, ground_y + 0.34F,
                    z - 0.245F, 0.46F, 0.055F, 0.018F, heading, metal);
                append_wheel_geometry(mesh, parcel, x, ground_y + 0.14F,
                    z - 0.258F, 0.18F, 0.025F, heading, charcoal);
                for (const float foot_x : {-0.23F,0.23F})
                    append_box_geometry(mesh, parcel, x + foot_x, ground_y,
                        z, 0.13F, 0.08F, 0.40F, heading, rubber);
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
        const float court_x=(unit_random(seed,702U)<.5F ? -1.0F : 1.0F)*(width*.5F-1.02F);
        const float court_z=depth>=4.4F ?
            std::clamp(-depth*.12F,-depth*.5F+2.15F,depth*.5F-2.15F) : 0.0F;
        if (depth>=4.4F && width>=4.5F && fits(parcel,court_x,court_z,1.92F,4.12F)) {
            if (try_prop(mesh,parcel,budget,metrics,ParcelLifePropFamily::SideCycleCourt,
                    240U,1104U,[&] {
                append_box_geometry(mesh,parcel,court_x,ground_y,court_z,
                    1.90F,.035F,4.10F,0,concrete);
                // Rear railing and short return define ownership; the front
                // 1.3 m remains open for manoeuvring bicycles from the street.
                for (float dx : {-.87F,0.0F,.87F})
                    append_box_geometry(mesh,parcel,court_x+dx,ground_y+.035F,court_z-1.95F,
                        .06F,.95F,.06F,0,galvanized);
                for (float h : {.42F,.91F})
                    append_box_geometry(mesh,parcel,court_x,ground_y+h,court_z-1.95F,
                        1.80F,.055F,.055F,0,galvanized);
                for (float dx : {-.50F,.50F}) {
                    const float bx=court_x+dx;
                    for (float dz : {-1.28F,-.18F})
                        append_wheel_geometry(mesh,parcel,bx,ground_y+.04F,court_z+dz,
                            .29F,.055F,static_cast<float>(pi*.5),rubber);
                    append_box_geometry(mesh,parcel,bx,ground_y+.51F,court_z-.73F,
                        .06F,.06F,1.08F,0,blue);
                    append_box_geometry(mesh,parcel,bx,ground_y+.53F,court_z-.93F,
                        .055F,.37F,.055F,0,metal);
                    append_box_geometry(mesh,parcel,bx,ground_y+.87F,court_z-.93F,
                        .20F,.055F,.28F,0,charcoal);
                    append_box_geometry(mesh,parcel,bx,ground_y+.51F,court_z-.23F,
                        .055F,.52F,.055F,0,galvanized);
                    append_box_geometry(mesh,parcel,bx,ground_y+1.0F,court_z-.23F,
                        .46F,.055F,.055F,0,galvanized);
                }
                return true;
            })) {
                const auto center=world_point(parcel,court_x,court_z);
                cycle_court_occupancy=building::ParcelFootprint{
                    center.x,center.z,1.92,4.12,parcel.footprint.rotation};
            }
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
        shrub(signed_random(seed, 612U) * width * 0.36F,
            front_center(0.58F), 0.28F + unit_random(seed, 613U) * 0.10F,
            0.46F + unit_random(seed, 614U) * 0.20F,
            unit_random(seed, 615U) < 0.55F ? foliage_light : foliage_mid);
    }
    // Outdoor condensers are common on Japanese homes and small shops. Keep
    // them to the side/rear so they communicate use without blocking doors or
    // turning the frontage into a row of unrelated cubes.
    if ((residential || mixed || commercial || office) && selected(seed, 621U,
        density * (residential ? 0.68F : 0.46F))) {
        air_conditioner(signed_random(seed, 622U) * width * 0.36F,
            back_center(0.50F), signed_random(seed, 623U) * 0.08F);
    }

    if ((residential || mixed) && selected(seed, 11U, density * 0.94F)) {
        // Keep the middle/left frontage open for entry and driveway access;
        // a boundary is not a random obstacle across the front of the house.
        const auto segment = std::min(5.0F, (width - 2.0F) * .5F - .24F);
        const auto x = width * .5F - .18F - segment * .5F;
        const auto z = front_center(0.20F);
        const auto wall_height = 0.75F + unit_random(seed, 15U) * 0.25F;
        if (segment >= 1.2F && fits(parcel, x, z, segment + 0.20F, 0.20F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BlockWall,
                272U, 1'224U, [&] {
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
                    for (unsigned row = 0; row < 3; ++row) {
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
        const auto d = 2.1F;
        const auto z = front_center(d);
        const auto heading = signed_random(seed, 33U) * 0.08F;
        if (fits(parcel, x, z, 2.8F, 2.2F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Carport,
                56U, 252U, [&] {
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
                        for (const float post_z : {-0.86F,0.86F}) {
                            const auto p = point(post_x, post_z);
                            append_box_geometry(mesh, parcel, p.x, ground_y, p.z,
                                0.075F, post_x < 0.0F ? 1.86F : 2.02F,
                                0.075F, heading, galvanized);
                        }
                    }
                    append_box_geometry(mesh, parcel, x, ground_y, z,
                        1.82F, 0.04F, 1.08F, heading, concrete);
                    const auto gutter = point(1.34F, 0.0F);
                    append_box_geometry(mesh, parcel, gutter.x, ground_y + 1.98F,
                        gutter.z, 0.07F, 0.10F, d + 0.05F, heading, metal);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 41U, density * 0.60F)) {
        const auto x = frontage_x(42U);
        const auto z = front_center(0.12F);
        const auto heading = signed_random(seed, 43U) * 0.15F;
        if (fits(parcel, x, z, 1.45F, 0.14F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Bicycle,
                92U, 444U, [&] {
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
        const auto x = frontage_x(63U);
        const auto z = front_center(0.34F);
        const auto heading = signed_random(seed, 65U) * 0.12F;
        const auto height = 1.0F + unit_random(seed, 64U) * 0.18F;
        if (fits(parcel, x, z, 0.48F, 0.34F, heading)) {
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
        const auto x = frontage_x(73U);
        const auto z = front_center(0.75F);
        const auto heading = signed_random(seed, 74U) * 0.08F;
        if (fits(parcel, x, z, 1.35F, 0.75F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::GarbageNet,
                74U, 324U, [&] {
                    const auto c = std::cos(heading);
                    const auto s = std::sin(heading);
                    const auto point = [&](float local_x, float local_z) {
                        return LocalPoint{x + local_x * c - local_z * s,
                            z + local_x * s + local_z * c};
                    };
                    for (const float px : {-0.62F,0.62F}) {
                        for (const float pz : {-0.31F,0.31F}) {
                            const auto p = point(px, pz);
                            append_box_geometry(mesh, parcel, p.x, ground_y, p.z,
                                0.055F, 0.88F, 0.055F, heading, galvanized);
                        }
                    }
                    for (const float side_z : {-0.31F,0.31F}) {
                        const auto p = point(0.0F, side_z);
                        append_box_geometry(mesh, parcel, p.x, ground_y + 0.80F,
                            p.z, 1.28F, 0.055F, 0.045F, heading, galvanized);
                        append_plane_geometry(mesh, parcel, p.x,
                            ground_y + 0.09F, p.z, 1.20F, 0.67F,
                            heading, foliage_light);
                    }
                    append_frustum_geometry(mesh, parcel, x, ground_y + 0.02F,
                        z, 0.23F, 0.16F, 0.48F, heading, charcoal);
                    return true;
                });
        }
    }

    if ((commercial || mixed) && selected(seed, 101U, density * 0.95F)) {
        const auto x = frontage_x(102U);
        const auto z = front_center(0.55F);
        if (fits(parcel, x, z, 0.72F, 0.55F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::VendingMachine,
                80U, 360U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z, 0.72F, 1.8F, 0.55F, 0.0F, blue);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.47F,
                        z + 0.286F, 0.55F, 0.76F, 0.02F, 0.0F, charcoal);
                    for (std::uint32_t row = 0U; row < 3U; ++row)
                        append_box_geometry(mesh, parcel, x - 0.07F,
                            ground_y + 0.58F + static_cast<float>(row) * 0.20F,
                            z + 0.300F, 0.36F, 0.08F, 0.018F, 0.0F,
                            row == 1U ? pale_blue : light_panel);
                    append_box_geometry(mesh, parcel, x + 0.24F,
                        ground_y + 0.69F, z + 0.302F,
                        0.10F, 0.31F, 0.018F, 0.0F, metal);
                    append_box_geometry(mesh, parcel, x + 0.18F,
                        ground_y + 0.28F, z + 0.302F,
                        0.22F, 0.09F, 0.018F, 0.0F, charcoal);
                    append_box_geometry(mesh, parcel, x, ground_y + 1.54F,
                        z + 0.302F, 0.58F, 0.18F, 0.018F, 0.0F, light_panel);
                    for (const float foot_x : {-0.24F,0.24F})
                        append_box_geometry(mesh, parcel, x + foot_x,
                            ground_y, z, 0.10F, 0.10F, 0.44F, 0.0F, charcoal);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 111U, density * 0.72F)) {
        const auto x = frontage_x(112U);
        const auto z = front_center(0.04F);
        const auto heading = signed_random(seed, 113U) * 0.10F;
        if (fits(parcel, x, z, 0.78F, 0.10F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BannerFlag,
                52U, 240U, [&] {
                    append_cylinder_geometry(mesh, parcel, x - 0.34F,
                        ground_y, z, 0.09F, 0.07F, heading, concrete);
                    append_cylinder_geometry(mesh, parcel, x - 0.34F,
                        ground_y + 0.06F, z, 0.025F, 2.04F, heading, galvanized);
                    append_box_geometry(mesh, parcel, x - 0.02F,
                        ground_y + 2.02F, z, 0.64F, 0.035F, 0.035F,
                        heading, metal);
                    append_plane_geometry(mesh, parcel, x - 0.15F,
                        ground_y + 0.43F, z, 0.34F, 1.53F,
                        heading - 0.025F, red);
                    append_plane_geometry(mesh, parcel, x + 0.19F,
                        ground_y + 0.43F, z, 0.34F, 1.48F,
                        heading + 0.035F, orange);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 121U, density * 0.78F)) {
        const auto x = frontage_x(122U);
        const auto z = front_center(0.42F);
        if (fits(parcel, x, z, 0.85F, 0.42F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::SandwichBoard,
                40U, 180U, [&] {
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.19F, ground_y + 0.05F, 0.0F, ground_y + 0.90F,
                        0.045F, 0.82F, static_cast<float>(pi * 0.5), yellow);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        0.19F, ground_y + 0.05F, 0.0F, ground_y + 0.90F,
                        0.045F, 0.82F, static_cast<float>(pi * 0.5), red);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.87F,
                        z, 0.88F, 0.055F, 0.07F, 0.0F, metal);
                    for (const float foot_z : {-0.18F,0.18F})
                        append_box_geometry(mesh, parcel, x, ground_y,
                            z + foot_z, 0.94F, 0.055F, 0.10F, 0.0F, charcoal);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 131U, density * 0.52F)) {
        const auto x = frontage_x(132U);
        const auto z = front_center(0.34F);
        if (fits(parcel, x, z, 0.36F, 0.36F)) {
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
        const auto x = frontage_x(142U);
        const auto z = front_center(0.7F);
        if (fits(parcel, x, z, 1.6F, 0.7F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BikeParking,
                140U, 678U, [&] {
                    for (std::uint32_t bike = 0U; bike < 2U; ++bike) {
                        const auto bike_x = x - 0.40F + bike * 0.80F;
                        append_wheel_geometry(mesh, parcel, bike_x - 0.18F,
                            ground_y, z, 0.16F, 0.05F, 0.0F, blue);
                        append_wheel_geometry(mesh, parcel, bike_x + 0.18F,
                            ground_y, z, 0.16F, 0.05F, 0.0F, blue);
                        append_box_geometry(mesh, parcel, bike_x, ground_y + 0.28F,
                            z, 0.42F, 0.05F, 0.05F, 0.0F, metal);
                        append_profile_beam_geometry(mesh, parcel, bike_x, z,
                            -0.18F, ground_y + 0.16F,
                            0.18F, ground_y + 0.42F,
                            0.045F, 0.045F, 0.0F, blue);
                    }
                    append_box_geometry(mesh, parcel, x, ground_y + 1.46F,
                        z, 1.58F, 0.08F, 0.72F, 0.0F, pale_blue);
                    append_box_geometry(mesh,parcel,x,ground_y+1.16F,z+.36F,1.1F,.28F,.04F,0,galvanized);
                    const auto label=world_point(parcel,x,z+.385F);
                    append_japanese_sign_face(mesh,label.x,ground_y+1.16F,label.z,1.1,.28,parcel.footprint.rotation,50);
                    for (const float post_x : {-0.69F,0.69F})
                        append_box_geometry(mesh, parcel, x + post_x,
                            ground_y, z + 0.28F, 0.06F, 1.46F, 0.06F,
                            0.0F, galvanized);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 151U, density * 0.65F)) {
        const auto x = frontage_x(153U);
        const auto z = front_center(0.42F);
        if (fits(parcel, x, z, 0.48F, 0.42F)) {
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
    if ((office || mixed) && selected(seed, 311U, density * 0.63F)) {
        const auto x = frontage_x(312U);
        const auto z = front_center(0.56F);
        if (fits(parcel, x, z, 0.94F, 0.56F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Planter,
                94U, 468U, [&] {
                    // Four raised walls leave a dark soil well.  Clustered
                    // foliage gives the office frontage an intentionally
                    // planted silhouette rather than a cylinder on a box.
                    for (const float side : {-1.0F, 1.0F}) {
                        append_box_geometry(mesh, parcel, x, ground_y,
                            z + side * 0.24F, 0.94F, 0.44F, 0.08F,
                            0.0F, concrete);
                        append_box_geometry(mesh, parcel, x + side * 0.43F,
                            ground_y, z, 0.08F, 0.44F, 0.40F,
                            0.0F, concrete);
                    }
                    append_box_geometry(mesh, parcel, x, ground_y + 0.35F,
                        z, 0.78F, 0.055F, 0.36F, 0.0F, dirt);
                    append_frustum_geometry(mesh, parcel, x - 0.22F,
                        ground_y + 0.39F, z + 0.02F, 0.19F, 0.10F,
                        0.43F, 0.0F, foliage_deep);
                    append_frustum_geometry(mesh, parcel, x,
                        ground_y + 0.39F, z - 0.04F, 0.21F, 0.09F,
                        0.58F, 0.0F, foliage_mid);
                    append_frustum_geometry(mesh, parcel, x + 0.22F,
                        ground_y + 0.39F, z + 0.04F, 0.18F, 0.08F,
                        0.38F, 0.0F, foliage_light);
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
    if (residential || mixed) {
        const auto width_cap = std::max(0.45F, width * 0.78F);
        const auto patch_width = std::min(width_cap,
            std::max(0.60F, width * (0.26F + unit_random(seed, 502U) * 0.24F)));
        const auto depth_cap = std::max(0.80F, depth * 0.32F);
        const auto patch_depth = std::min(depth_cap,
            std::max(0.80F, depth * (0.12F + unit_random(seed, 503U) * 0.14F)));
        const auto x = signed_random(seed, 504U) * width * 0.16F;
        const auto heading = 0.0F; // Access paving follows the property boundary.
        const auto z = front_center(patch_depth);
        if (unit_random(seed, 506U) < 0.58F)
            ground_patch(ParcelLifePropFamily::ResidentialGravel, x, z,
                patch_width, patch_width * 0.76F, patch_depth, heading, gravel);
        else
            ground_patch(ParcelLifePropFamily::ResidentialDriveway, x, z,
                patch_width, patch_width * 0.84F, patch_depth, heading, yard_concrete);
    }
    if (commercial || office || mixed) {
        const auto width_cap = std::max(0.55F, width * 0.86F);
        const auto patch_width = std::min(width_cap,
            std::max(0.90F, width * (0.46F + unit_random(seed, 522U) * 0.30F)));
        const auto depth_cap = std::max(1.00F, depth * 0.38F);
        const auto patch_depth = std::min(depth_cap,
            std::max(1.00F, depth * (0.18F + unit_random(seed, 523U) * 0.16F)));
        const auto x = signed_random(seed, 524U) * width * 0.08F;
        const auto heading = 0.0F; // Forecourts align with the street/property.
        ground_patch(ParcelLifePropFamily::PavedForecourt, x,
            front_center(patch_depth), patch_width, patch_width * 0.92F,
            patch_depth, heading, asphalt);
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
        person(ParcelLifePropFamily::Pedestrian, frontage_x(462U), front_center(0.20F),
            1.68F + unit_random(seed, 463U) * 0.16F,
            signed_random(seed, 464U) * 0.22F,
            unit_random(seed, 465U) < 0.5F ? blue : red);
    }
    if (selected(seed, 471U, density * people_chance * 0.24F)) {
        person(ParcelLifePropFamily::Pedestrian, frontage_x(472U), front_center(0.20F),
            1.58F + unit_random(seed, 473U) * 0.20F,
            signed_random(seed, 474U) * 0.22F, green);
    }
    const auto cyclist_zone = commercial || mixed || office;
    if (cyclist_zone && selected(seed, 481U, density * 0.16F)) {
        const auto x = frontage_x(482U);
        const auto z = front_center(0.26F);
        const auto heading = signed_random(seed, 483U) * 0.18F;
        if (fits(parcel, x, z, 1.35F, 0.34F, heading)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Cyclist,
                126U, 612U, [&] {
                    append_wheel_geometry(mesh, parcel, x - 0.27F, ground_y, z,
                        0.18F, 0.05F, heading, rubber);
                    append_wheel_geometry(mesh, parcel, x + 0.27F, ground_y, z,
                        0.18F, 0.05F, heading, rubber);
                    // A closed diamond plus seat post remains readable beneath
                    // the rider and prevents the wheels looking disconnected.
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.27F, ground_y + 0.18F, 0.0F,
                        ground_y + 0.48F, 0.045F, 0.045F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        0.0F, ground_y + 0.48F, 0.27F,
                        ground_y + 0.18F, 0.045F, 0.045F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.27F, ground_y + 0.18F, 0.27F,
                        ground_y + 0.18F, 0.042F, 0.042F, heading, blue);
                    append_profile_beam_geometry(mesh, parcel, x, z,
                        -0.02F, ground_y + 0.31F, -0.07F,
                        ground_y + 0.62F, 0.042F, 0.042F, heading, metal);
                    append_person_geometry(mesh, parcel, x, ground_y + 0.18F,
                        z, 1.36F, heading, yellow, skin);
                    return true;
                });
        }
    }

    return metrics;
}

const ParcelLifeDressingCache::Result& ParcelLifeDressingCache::get(
    const building::ParcelRecord& parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y,
    const ParcelLifeDressingContext& context, std::uint64_t terrain_revision) {
    auto revision = parcel_life_dressing_revision(parcel, building);
    const auto mix = [&](std::uint64_t value) { revision ^= value; revision *= 1099511628211ULL; };
    mix(seed); mix(terrain_revision); mix(std::bit_cast<std::uint32_t>(ground_y));
    mix(budget.max_vertices); mix(budget.max_indices); mix(budget.max_props);
    mix(budget.family_filter ? 1U + static_cast<unsigned>(*budget.family_filter) : 0U);
    mix(context.building_mesh_present); mix(static_cast<bool>(context.sample_ground_height));
    mix(context.building_occupancy.has_value());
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
            seed, budget, ground_y, context);
        entry.value = std::move(next);
        entry.revision = revision; entry.valid = true; ++rebuilt_;
    } else ++reused_;
    entry.generation = generation_;
    return entry.value;
}

void ParcelLifeDressingCache::end_update() {
    std::erase_if(entries_, [&](const auto& pair) { return pair.second.generation != generation_; });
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
    const auto crown = [&](float x, float y, float z, float radius, float h, const Color& color) {
        append_frustum_geometry(mesh, parcel, x, ground_y+y, z, radius*.65F, radius, h*.45F, 0, color);
        append_frustum_geometry(mesh, parcel, x, ground_y+y+h*.45F, z, radius, radius*.18F, h*.55F, 0, color);
    };
    switch (prop.kind) {
    case world::PropKind::VendingMachine:
        box(0,0,0,1.05F,1.85F,.75F,red);
        box(-.1F,.67F,.383F,.72F,1.0F,.035F,light_panel);
        for (int row=0;row<3;++row) for(int col=0;col<5;++col) {
            box(-.38F+col*.14F,.82F+row*.26F,.414F,.09F,.17F,.025F,
                col%3==0 ? blue : col%3==1 ? cream : green);
            box(-.38F+col*.14F,.77F+row*.26F,.418F,.07F,.025F,.022F,white);
        }
        box(.4F,1.12F,.39F,.1F,.22F,.025F,charcoal);
        box(-.07F,.24F,.394F,.7F,.19F,.04F,charcoal);
        box(-.07F,.22F,.422F,.7F,.035F,.035F,metal);
        for (float x : {-.39F,.39F}) box(x,0,0,.15F,.07F,.65F,charcoal);
        break;
    case world::PropKind::Tree:
        box(0,0,0,1.4F,.10F,1.4F,concrete);
        box(0,.1F,0,1.2F,.025F,1.2F,dirt);
        append_cylinder_geometry(mesh,parcel,0,ground_y,0,.13F,2.7F,0,wood);
        crown(0,1.8F,0,1.3F,2.4F,foliage_mid);
        crown(-.65F,1.65F,.25F,.85F,1.7F,foliage_deep);
        crown(.6F,2.15F,-.25F,.8F,1.8F,foliage_light);
        break;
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
    case world::PropKind::FlowerBed:
        box(0,0,0,2.4F,.25F,1.2F,concrete);
        box(0,.25F,0,2.2F,.035F,1.0F,dirt);
        for(int row=0;row<3;++row) for(int col=0;col<7;++col) {
            const float x=-.93F+col*.31F,z=-.32F+row*.32F;
            crown(x,.28F,z,.16F,.2F,foliage_mid);
            append_cylinder_geometry(mesh,parcel,x,ground_y+.45F,z,.075F,.055F,0,
                (col+row)%3==0 ? Color{.86F,.32F,.49F,1} : (col+row)%3==1 ? cream : yellow);
        }
        break;
    }
    // Unlike the city uploader, the independent prop batch retains these
    // bytes verbatim. 254 preserves authored colours in the shared shader.
    mesh.structural_values.assign(mesh.vertices.size(), 254U);
    if (preview) for (auto& vertex : mesh.vertices) {
        vertex.color[0] = vertex.color[0]*.45F + (valid ? .06F : .55F);
        vertex.color[1] = vertex.color[1]*.45F + (valid ? .40F : .03F);
        vertex.color[2] = vertex.color[2]*.45F + (valid ? .48F : .03F);
    }
    return mesh;
}

} // namespace metroplex::graphics
