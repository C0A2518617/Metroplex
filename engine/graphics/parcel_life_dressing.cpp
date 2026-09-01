#include "engine/graphics/parcel_life_dressing.h"

#include <algorithm>
#include <array>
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
constexpr Color skin{0.72F, 0.48F, 0.34F, 1.0F};
constexpr Color gravel{0.43F, 0.40F, 0.34F, 1.0F};
constexpr Color dirt{0.48F, 0.33F, 0.20F, 1.0F};
constexpr Color asphalt{0.20F, 0.22F, 0.22F, 1.0F};
constexpr Color yard_concrete{0.48F, 0.49F, 0.46F, 1.0F};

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

bool fits(const building::ParcelRecord& parcel, float center_x, float center_z,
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
    // Props share the basic vertex stream, but are intentionally not roads or
    // authored-material records.  Their visual identity is vertex color.
    vertex.road_profile = 0U;
    vertex.road_flags = 0U;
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

// Parked cars are intentionally two low-poly masses: a coloured body and a
// dark cabin.  This reads as a vehicle at block distance while remaining
// cheap enough to instance on parking edges.  Wheels are omitted here because
// they disappear in the normal near-field camera and would multiply the
// vertex cost for every parked car.
void append_vehicle_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float width, float depth, float body_height,
    float cabin_width, float cabin_depth, float cabin_height, float heading,
    const Color& body_color, const Color& window_color) {
    append_box_geometry(mesh, parcel, center_x, base_y, center_z, width,
        body_height, depth, heading, body_color);
    append_box_geometry(mesh, parcel, center_x, base_y + body_height * 0.76F,
        center_z - depth * 0.03F, cabin_width, cabin_height, cabin_depth,
        heading, window_color);
}

void append_person_geometry(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, float center_x, float base_y,
    float center_z, float height, float heading, const Color& clothes,
    const Color& skin_color) {
    const auto body_height = height * 0.62F;
    append_box_geometry(mesh, parcel, center_x, base_y, center_z, 0.24F,
        body_height, 0.17F, heading, clothes);
    append_frustum_geometry(mesh, parcel, center_x, base_y + body_height,
        center_z, 0.14F, 0.11F, height - body_height, heading, skin_color);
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

// A partial ground patch is a single flat, slightly raised trapezoid.  Using
// four vertices keeps it cheap while the unequal frontage/back widths provide
// driveway and yard silhouettes that do not look like another full green
// rectangle.  The small lift avoids z-fighting with the terrain surface.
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

template <typename Append>
bool try_prop(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    const ParcelLifeDressingBudget& budget, ParcelLifeDressingMetrics& metrics,
    ParcelLifePropFamily family, std::size_t vertex_count, std::size_t index_count,
    Append&& append) {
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
    metrics.vertices += mesh.vertices.size() - old_vertices;
    metrics.indices += mesh.indices.size() - old_indices;
    ++metrics.props;
    ++metrics.family_counts[static_cast<std::size_t>(family)];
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

bool selected(std::uint64_t seed, std::uint64_t salt, float chance) noexcept {
    return unit_random(seed, salt) < std::clamp(chance, 0.0F, 1.0F);
}

} // namespace

ParcelLifeDressingMetrics append_parcel_life_dressing(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel, const building::BuildingEntity& building,
    std::uint64_t seed, ParcelLifeDressingBudget budget, float ground_y) {
    ParcelLifeDressingMetrics metrics{};
    if (mesh.structural_values.size() != mesh.vertices.size())
        mesh.structural_values.resize(mesh.vertices.size(), 0U);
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
    const auto occupancy_activity = occupied_activity(building);
    const auto width = static_cast<float>(parcel.footprint.width);
    const auto depth = static_cast<float>(parcel.footprint.depth);
    const auto front_z = -depth * 0.5F;
    const auto back_z = depth * 0.5F;
    const auto frontage_x = [&](std::uint64_t salt) noexcept {
        return signed_random(seed, salt) * std::max(0.15F, width * 0.27F);
    };
    const auto front_center = [&](float object_depth) noexcept {
        return front_z + 0.12F + object_depth * 0.5F;
    };
    const auto back_center = [&](float object_depth) noexcept {
        return back_z - 0.12F - object_depth * 0.5F;
    };
    const auto box = [&](ParcelLifePropFamily family, std::uint64_t salt,
        float x, float z, float w, float h, float d, const Color& color,
        float heading = 0.0F) {
        if (!fits(parcel, x, z, w, d, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 8U, 36U, [&] {
            append_box_geometry(mesh, parcel, x, ground_y, z, w, h, d, heading, color);
            (void)salt;
            return true;
        });
    };
    const auto cylinder = [&](ParcelLifePropFamily family, float x, float z,
        float radius, float h, const Color& color, float heading = 0.0F) {
        if (!fits(parcel, x, z, radius * 2.0F, radius * 2.0F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 18U, 96U, [&] {
            append_cylinder_geometry(mesh, parcel, x, ground_y, z, radius, h, heading, color);
            return true;
        });
    };
    const auto frustum = [&](ParcelLifePropFamily family, float x, float z,
        float bottom_radius, float top_radius, float h, const Color& color,
        float heading = 0.0F) {
        const auto radius = std::max(bottom_radius, top_radius);
        if (!fits(parcel, x, z, radius * 2.0F, radius * 2.0F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 18U, 96U, [&] {
            append_frustum_geometry(mesh, parcel, x, ground_y, z, bottom_radius,
                top_radius, h, heading, color);
            return true;
        });
    };
    const auto plane = [&](ParcelLifePropFamily family, float x, float z,
        float w, float h, float heading, const Color& color) {
        if (!fits(parcel, x, z, w, 0.04F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 4U, 6U, [&] {
            append_plane_geometry(mesh, parcel, x, ground_y, z, w, h, heading, color);
            return true;
        });
    };
    const auto vehicle = [&](ParcelLifePropFamily family, float x, float z,
        float w, float d, float body_h, float cabin_w, float cabin_d,
        float cabin_h, float heading, const Color& body_color) {
        if (!fits(parcel, x, z, w, d, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 16U, 72U, [&] {
            append_vehicle_geometry(mesh, parcel, x, ground_y, z, w, d,
                body_h, cabin_w, cabin_d, cabin_h, heading, body_color, charcoal);
            return true;
        });
    };
    const auto person = [&](ParcelLifePropFamily family, float x, float z,
        float h, float heading, const Color& clothes) {
        if (!fits(parcel, x, z, 0.34F, 0.28F, heading)) return false;
        return try_prop(mesh, parcel, budget, metrics, family, 26U, 132U, [&] {
            append_person_geometry(mesh, parcel, x, ground_y, z, h, heading,
                clothes, skin);
            return true;
        });
    };
    const auto ground_patch = [&](ParcelLifePropFamily family, float x, float z,
        float frontage_width, float back_width, float patch_depth,
        float heading, const Color& color) {
        const auto patch_width = std::max(frontage_width, back_width);
        if (!fits(parcel, x, z, patch_width, patch_depth, heading)) return false;
        const auto encoded_texture = [&]() -> std::uint32_t {
            switch (family) {
            case ParcelLifePropFamily::ResidentialGravel:
                if (unit_random(seed, 507U) < 0.16F)
                    return parcel_life_ground_weedy_soil_texture;
                return unit_random(seed, 508U) < 0.52F ?
                    parcel_life_ground_gravel_01_texture :
                    parcel_life_ground_gravel_02_texture;
            case ParcelLifePropFamily::ResidentialDriveway:
                return parcel_life_ground_compacted_earth_texture;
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
        return try_prop(mesh, parcel, budget, metrics, family, 4U, 6U, [&] {
            const auto first_vertex = mesh.vertices.size();
            append_ground_patch_geometry(mesh, parcel, x, ground_y, z,
                frontage_width, back_width, patch_depth, heading, color);
            if (encoded_texture != 0U) {
                for (auto index = first_vertex; index < mesh.vertices.size(); ++index)
                    mesh.vertices[index].asset_material =
                        parcel_life_ground_material_marker |
                        parcel_life_ground_patch_uv_marker | encoded_texture;
            }
            return true;
        });
    };

    const auto residential = building.land_use == building::BuildingUse::Residential;
    const auto commercial = building.land_use == building::BuildingUse::Commercial;
    const auto industrial = building.land_use == building::BuildingUse::Industrial;
    const auto office = building.land_use == building::BuildingUse::Office;
    const auto mixed = building.land_use == building::BuildingUse::Mixed;

    if ((residential || mixed) && selected(seed, 11U, density * 0.94F)) {
        const auto segment = std::clamp(width * (0.46F + unit_random(seed, 12U) * 0.28F), 1.2F, 5.0F);
        box(ParcelLifePropFamily::BlockWall, 13U, frontage_x(14U), front_center(0.14F),
            segment, 0.75F + unit_random(seed, 15U) * 0.25F, 0.14F, concrete);
    }
    if ((residential || mixed) && selected(seed, 21U, density * 0.72F)) {
        const auto segment = std::clamp(width * 0.35F, 1.4F, 4.4F);
        const auto x = frontage_x(22U);
        const auto z = front_center(0.045F);
        // One prop is a short fence run; three posts plus two thin rails make
        // a recognizable mesh fence without making every lot a solid wall.
        const auto posts = 3U;
        if (fits(parcel, x, z, segment, 0.05F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::MeshFence,
                3U * 8U + 8U, 3U * 36U + 36U, [&] {
                    for (std::uint32_t post = 0U; post < posts; ++post) {
                        const auto px = x - segment * 0.5F + 0.08F +
                            (segment - 0.16F) * static_cast<float>(post) * 0.5F;
                        append_box_geometry(mesh, parcel, px, ground_y, z, 0.07F, 1.35F, 0.07F, 0.0F, fence);
                    }
                    append_box_geometry(mesh, parcel, x, ground_y + 0.95F, z, segment, 0.055F, 0.03F, 0.0F, fence);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 31U, density * 0.38F)) {
        const auto x = frontage_x(32U);
        const auto d = 2.1F;
        const auto z = front_center(d);
        if (fits(parcel, x, z, 2.7F, d, 0.0F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Carport,
                4U * 8U, 4U * 36U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y + 1.85F, z, 2.7F, 0.08F, d, 0.0F, metal);
                    append_box_geometry(mesh, parcel, x - 1.2F, ground_y, z, 0.08F, 1.85F, 0.08F, 0.0F, metal);
                    append_box_geometry(mesh, parcel, x + 1.2F, ground_y, z, 0.08F, 1.85F, 0.08F, 0.0F, metal);
                    append_box_geometry(mesh, parcel, x, ground_y, z, 1.8F, 0.04F, 1.0F, 0.0F, concrete);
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
                60U, 300U, [&] {
                    append_wheel_geometry(mesh, parcel, x - 0.38F, ground_y, z,
                        0.28F, 0.07F, heading, blue);
                    append_wheel_geometry(mesh, parcel, x + 0.38F, ground_y, z,
                        0.28F, 0.07F, heading, blue);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.42F, z,
                        0.80F, 0.07F, 0.06F, heading, metal);
                    append_box_geometry(mesh, parcel, x + 0.33F, ground_y + 0.42F,
                        z, 0.06F, 0.65F, 0.06F, heading, metal);
                    append_box_geometry(mesh, parcel, x + 0.33F, ground_y + 1.02F,
                        z, 0.30F, 0.05F, 0.05F, heading, metal);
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
                60U, 300U, [&] {
                    append_wheel_geometry(mesh, parcel, x - 0.28F, ground_y, z,
                        0.19F, 0.07F, heading, red);
                    append_wheel_geometry(mesh, parcel, x + 0.28F, ground_y, z,
                        0.19F, 0.07F, heading, red);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.20F, z,
                        0.72F, 0.08F, 0.10F, heading, metal);
                    append_box_geometry(mesh, parcel, x + 0.27F, ground_y + 0.19F,
                        z, 0.06F, 0.68F, 0.06F, heading, metal);
                    append_box_geometry(mesh, parcel, x + 0.27F, ground_y + 0.82F,
                        z, 0.30F, 0.05F, 0.05F, heading, metal);
                    return true;
                });
        }
    }
    if ((residential || mixed) && selected(seed, 61U, 0.35F + density * 0.45F)) {
        box(ParcelLifePropFamily::Mailbox, 62U, frontage_x(63U), front_center(0.22F),
            0.28F, 1.0F + unit_random(seed, 64U) * 0.18F, 0.22F, blue,
            signed_random(seed, 65U) * 0.12F);
    }
    if ((residential || mixed) && selected(seed, 71U, density * 0.64F)) {
        box(ParcelLifePropFamily::GarbageNet, 72U, frontage_x(73U), front_center(0.75F),
            1.35F, 0.9F, 0.75F, green, signed_random(seed, 74U) * 0.08F);
    }

    if ((commercial || mixed) && selected(seed, 101U, density * 0.95F)) {
        const auto x = frontage_x(102U);
        const auto z = front_center(0.55F);
        if (fits(parcel, x, z, 0.72F, 0.55F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::VendingMachine,
                16U, 72U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z, 0.72F, 1.8F, 0.55F, 0.0F, blue);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.60F, z - 0.286F, 0.55F, 0.62F, 0.02F, 0.0F, white);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 111U, density * 0.72F)) {
        const auto x = frontage_x(112U);
        const auto z = front_center(0.04F);
        plane(ParcelLifePropFamily::BannerFlag, x, z, 0.68F, 1.55F,
            signed_random(seed, 113U) * 0.10F, red);
        cylinder(ParcelLifePropFamily::BannerFlag, x - 0.30F, z, 0.025F, 2.1F, metal);
    }
    if ((commercial || mixed) && selected(seed, 121U, density * 0.78F)) {
        const auto x = frontage_x(122U);
        const auto z = front_center(0.42F);
        if (fits(parcel, x, z, 0.85F, 0.42F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::SandwichBoard,
                16U, 72U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z, 0.85F, 0.9F, 0.04F, 0.13F, yellow);
                    append_box_geometry(mesh, parcel, x, ground_y, z + 0.19F, 0.85F, 0.9F, 0.04F, -0.13F, red);
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 131U, density * 0.52F)) {
        frustum(ParcelLifePropFamily::TrafficCone, frontage_x(132U), front_center(0.24F),
            0.16F, 0.045F, 0.55F, orange);
    }
    if ((commercial || mixed) && selected(seed, 141U, density * 0.58F)) {
        const auto x = frontage_x(142U);
        const auto z = front_center(0.7F);
        if (fits(parcel, x, z, 1.6F, 0.7F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BikeParking,
                88U, 456U, [&] {
                    for (std::uint32_t bike = 0U; bike < 2U; ++bike) {
                        const auto bike_x = x - 0.40F + bike * 0.80F;
                        append_wheel_geometry(mesh, parcel, bike_x - 0.18F,
                            ground_y, z, 0.16F, 0.05F, 0.0F, blue);
                        append_wheel_geometry(mesh, parcel, bike_x + 0.18F,
                            ground_y, z, 0.16F, 0.05F, 0.0F, blue);
                        append_box_geometry(mesh, parcel, bike_x, ground_y + 0.28F,
                            z, 0.42F, 0.05F, 0.05F, 0.0F, metal);
                    }
                    return true;
                });
        }
    }
    if ((commercial || mixed) && selected(seed, 151U, density * 0.65F))
        box(ParcelLifePropFamily::SmallBin, 152U, frontage_x(153U), front_center(0.38F),
            0.42F, 0.7F, 0.38F, green);

    if (industrial && selected(seed, 201U, density * 0.63F)) {
        const auto x = signed_random(seed, 202U) * std::max(0.2F, width * 0.25F);
        const auto z = back_center(1.0F);
        if (fits(parcel, x, z, 1.0F, 1.0F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::Pallet,
                16U, 72U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y, z, 1.0F, 0.13F, 1.0F, 0.0F, wood);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.14F, z, 0.88F, 0.11F, 0.88F, 0.0F, wood);
                    return true;
                });
        }
    }
    if (industrial && selected(seed, 211U, density * 0.52F)) {
        box(ParcelLifePropFamily::Container, 212U, signed_random(seed, 213U) * width * 0.2F,
            back_center(2.1F), std::clamp(width * 0.24F, 2.0F, 4.2F), 1.9F, 2.1F, blue);
    }
    if (industrial && selected(seed, 221U, density * 0.48F)) {
        cylinder(ParcelLifePropFamily::Drum, signed_random(seed, 222U) * width * 0.25F,
            back_center(0.6F), 0.31F, 0.88F, yellow);
    }
    if (industrial && selected(seed, 231U, density * 0.95F)) {
        const auto segment = std::clamp(width * 0.65F, 2.0F, 7.0F);
        const auto x = signed_random(seed, 232U) * width * 0.12F;
        const auto z = back_center(0.05F);
        if (fits(parcel, x, z, segment, 0.05F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::YardFence,
                4U * 8U, 4U * 36U, [&] {
                    append_box_geometry(mesh, parcel, x - segment * 0.5F + 0.08F, ground_y, z, 0.08F, 1.4F, 0.08F, 0.0F, fence);
                    append_box_geometry(mesh, parcel, x + segment * 0.5F - 0.08F, ground_y, z, 0.08F, 1.4F, 0.08F, 0.0F, fence);
                    append_box_geometry(mesh, parcel, x, ground_y + 1.1F, z, segment, 0.06F, 0.04F, 0.0F, fence);
                    append_box_geometry(mesh, parcel, x, ground_y + 0.58F, z, segment, 0.04F, 0.04F, 0.0F, fence);
                    return true;
                });
        }
    }

    if ((office || mixed) && selected(seed, 301U, density * 0.70F)) {
        const auto x = frontage_x(302U);
        for (std::uint32_t bollard = 0U; bollard < 3U; ++bollard)
            cylinder(ParcelLifePropFamily::Bollard, x - 0.7F + bollard * 0.7F,
                front_center(0.22F), 0.10F, 0.72F, metal);
    }
    if ((office || mixed) && selected(seed, 311U, density * 0.63F)) {
        const auto x = frontage_x(312U);
        box(ParcelLifePropFamily::Planter, 313U, x, front_center(0.42F), 0.78F,
            0.48F, 0.42F, concrete);
        cylinder(ParcelLifePropFamily::Planter, x, front_center(0.42F), 0.23F,
            0.52F, green);
    }
    if ((office || mixed) && selected(seed, 321U, density * 0.44F)) {
        const auto x = frontage_x(322U);
        const auto z = front_center(0.65F);
        if (fits(parcel, x, z, 1.4F, 0.65F)) {
            try_prop(mesh, parcel, budget, metrics, ParcelLifePropFamily::BikeRack,
                44U, 228U, [&] {
                    append_box_geometry(mesh, parcel, x, ground_y + 0.36F, z, 1.3F, 0.06F, 0.06F, 0.0F, metal);
                    append_cylinder_geometry(mesh, parcel, x - 0.45F, ground_y, z, 0.06F, 0.9F, 0.0F, metal);
                    append_cylinder_geometry(mesh, parcel, x + 0.45F, ground_y, z, 0.06F, 0.9F, 0.0F, metal);
                    return true;
            });
        }
    }

    // Break up the otherwise uniform grass around buildings with partial,
    // use-aware ground surfaces.  These sit only at the street/front or rear
    // edge of the buildable parcel, never as a full-lot decal.  All dimensions
    // are sampled from the lot and seed so adjacent parcels do not form a
    // procedural carpet.
    if ((residential || mixed) && selected(seed, 501U, density * 0.58F)) {
        const auto width_cap = std::max(0.45F, width * 0.78F);
        const auto patch_width = std::min(width_cap,
            std::max(0.60F, width * (0.26F + unit_random(seed, 502U) * 0.24F)));
        const auto depth_cap = std::max(0.80F, depth * 0.32F);
        const auto patch_depth = std::min(depth_cap,
            std::max(0.80F, depth * (0.12F + unit_random(seed, 503U) * 0.14F)));
        const auto x = signed_random(seed, 504U) * width * 0.16F;
        const auto heading = signed_random(seed, 505U) * 0.14F;
        const auto z = front_center(patch_depth);
        if (unit_random(seed, 506U) < 0.58F)
            ground_patch(ParcelLifePropFamily::ResidentialGravel, x, z,
                patch_width, patch_width * 0.76F, patch_depth, heading, gravel);
        else
            ground_patch(ParcelLifePropFamily::ResidentialDriveway, x, z,
                patch_width, patch_width * 0.84F, patch_depth, heading, dirt);
    }
    if ((commercial || office || mixed) && selected(seed, 521U,
        density * (commercial ? 0.66F : office ? 0.54F : 0.48F))) {
        const auto width_cap = std::max(0.55F, width * 0.86F);
        const auto patch_width = std::min(width_cap,
            std::max(0.90F, width * (0.46F + unit_random(seed, 522U) * 0.30F)));
        const auto depth_cap = std::max(1.00F, depth * 0.38F);
        const auto patch_depth = std::min(depth_cap,
            std::max(1.00F, depth * (0.18F + unit_random(seed, 523U) * 0.16F)));
        const auto x = signed_random(seed, 524U) * width * 0.08F;
        const auto heading = signed_random(seed, 525U) * 0.10F;
        ground_patch(ParcelLifePropFamily::PavedForecourt, x,
            front_center(patch_depth), patch_width, patch_width * 0.92F,
            patch_depth, heading, asphalt);
    }
    if (industrial && selected(seed, 541U, density * 0.78F)) {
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
                86U, 432U, [&] {
                    append_wheel_geometry(mesh, parcel, x - 0.27F, ground_y, z,
                        0.18F, 0.05F, heading, blue);
                    append_wheel_geometry(mesh, parcel, x + 0.27F, ground_y, z,
                        0.18F, 0.05F, heading, blue);
                    append_person_geometry(mesh, parcel, x, ground_y + 0.18F,
                        z, 1.36F, heading, yellow, skin);
                    return true;
                });
        }
    }

    return metrics;
}

} // namespace metroplex::graphics
