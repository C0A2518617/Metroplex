#include METROPLEX_CIVIC_API
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/graphics/patrol_geometry.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/road_activity.h"

#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace METROPLEX_CIVIC_NAMESPACE {
namespace {

using Color = std::array<float, 4>;

constexpr std::uint32_t authored_material_marker = 0x80000000U;
constexpr std::uint32_t parcel_ground_material_marker = 0x40000000U;
constexpr std::uint32_t parcel_ground_edge_wear_marker = 0x20000000U;
constexpr std::uint32_t window_schedule_marker = 1U << 22U;
constexpr std::uint32_t window_use_shift = 16U;
constexpr std::uint32_t window_pattern_shift = 18U;

// Texture indices follow assets_source/textures/buildings/textures.manifest.
// Keeping them here makes the procedural school participate in the same
// material system as authored growable buildings instead of rendering as
// unlit vertex-colour boxes.
constexpr std::uint32_t texture_window_dark = 15U;
constexpr std::uint32_t texture_iron_plate = 30U;
constexpr std::uint32_t texture_roof_metal_faded = 31U;
constexpr std::uint32_t texture_roof_waterproof_concrete = 32U;
constexpr std::uint32_t texture_wall_mortar_light = 34U;
constexpr std::uint32_t texture_ground_compacted_earth = 40U;
constexpr std::uint32_t texture_ground_gravel_mixed = 42U;
constexpr std::uint32_t texture_wall_microtile_warm = 44U;
constexpr std::uint32_t texture_wall_corrugated_zinc = 45U;

std::uint32_t authored_material_flags(float reflectivity, float roughness,
    float emission = 0.0F, std::uint32_t texture = 0U) noexcept {
    const auto encode = [](float value) noexcept {
        return static_cast<std::uint32_t>(std::lround(
            std::clamp(value, 0.0F, 1.0F) * 255.0F));
    };
    return authored_material_marker | encode(reflectivity) |
        (encode(roughness) << 8U) | (encode(emission) << 16U) |
        ((texture & 0x7fU) << 24U);
}

std::uint32_t school_window_metadata(std::uint32_t floor,
    std::uint32_t bay) noexcept {
    // The shader currently has four schedules. Office is the closest match
    // for a school: a few rooms remain occupied in the evening while the
    // complete facade never turns into one luminous strip.
    constexpr std::uint32_t office_schedule = 3U;
    const auto pattern = (floor * 7U + bay * 3U + 5U) & 0x0fU;
    return window_schedule_marker | (office_schedule << window_use_shift) |
        (pattern << window_pattern_shift);
}

std::uint32_t healthcare_window_metadata(std::uint32_t floor,
    std::uint32_t bay) noexcept {
    // Hospitals never fully sleep.  The residential schedule is the closest
    // existing curve because it preserves a scattered deep-night occupancy.
    // Geometry-derived patterns also keep placement-preview material metadata
    // identical to the committed facility before it receives a persistent id.
    constexpr std::uint32_t around_the_clock_schedule = 0U;
    const auto pattern = (floor * 11U + bay * 5U + 7U) & 0x0fU;
    return window_schedule_marker |
        (around_the_clock_schedule << window_use_shift) |
        (pattern << window_pattern_shift);
}

std::uint32_t fire_window_metadata(std::uint32_t floor,
    std::uint32_t bay) noexcept {
    // A station is staffed around the clock, but the office schedule still
    // avoids illuminating every pane at once.  The different hash keeps its
    // night pattern distinct from the school beside it.
    constexpr std::uint32_t office_schedule = 3U;
    const auto pattern = (floor * 11U + bay * 5U + 9U) & 0x0fU;
    return window_schedule_marker | (office_schedule << window_use_shift) |
        (pattern << window_pattern_shift);
}

std::pair<double, double> dimensions(civic::CivicServiceType service, civic::CivicFacilityArchetype archetype) noexcept {
    if (archetype == civic::CivicFacilityArchetype::Small) {
        switch (service) {
        case civic::CivicServiceType::Police: return {12.0, 12.0};
        case civic::CivicServiceType::Fire: return {25.0, 20.0};
        case civic::CivicServiceType::Healthcare: return {28.0, 22.0};
        case civic::CivicServiceType::Education: return {40.0, 30.0};
        }
    }
    if (archetype == civic::CivicFacilityArchetype::Major) {
        switch (service) {
        case civic::CivicServiceType::Police: return {80.0, 60.0};
        case civic::CivicServiceType::Fire: return {70.0, 50.0};
        case civic::CivicServiceType::Healthcare: return {150.0, 110.0};
        case civic::CivicServiceType::Education: return {160.0, 130.0};
        }
    }
    switch (service) {
    case civic::CivicServiceType::Police: return {40.0, 32.0};
    case civic::CivicServiceType::Fire: return {45.0, 35.0};
    case civic::CivicServiceType::Healthcare: return {90.0, 70.0};
    case civic::CivicServiceType::Education: return {120.0, 90.0};
    }
    return {40.0, 32.0};
}

struct FacilityGrounding {
    double placement_height = 0.0;
    double foundation_bottom = -0.08;
};

constexpr double maximum_safe_terrain_height = 1'000'000.0;

FacilityGrounding conservative_grounding_limit() noexcept {
    // TerrainPage rejects edited samples outside this finite range.  If a
    // hostile configuration would require an unbounded amount of sampling,
    // prefer an obviously unusable but finite foundation over hanging the
    // placement preview or allowing terrain to pierce the facility.
    return {maximum_safe_terrain_height,
        -maximum_safe_terrain_height - 0.08};
}

// Facilities are rigid authored models, so they must be placed above the
// highest terrain point covered by the *whole* rotated site rather than above
// a single centre sample.  sample_render_height is bilinear inside each
// TerrainHeightfield cell: sampling all four lattice vertices of every cell
// touched by the rotated footprint therefore gives conservative extrema even
// for a one-sample edited spike or pit.  The sampled minimum feeds the buried
// foundation skirt that closes the downhill gap.
FacilityGrounding sample_facility_grounding(
    const terrain::TerrainHeightfield* terrain,
    double x, double z, double rotation, double width, double depth) noexcept {
    if (terrain == nullptr) return {};
    const auto extrema = terrain::sample_footprint_render_height_extrema(
        *terrain, {x, z, width, depth, rotation});
    if (!extrema)
        return conservative_grounding_limit();
    return {extrema->maximum, extrema->minimum - 0.08};
}

void append_box(RoadRenderMesh& mesh, double x, double z, double rotation,
    double local_x, double local_z, double width, double depth,
    double bottom, double height, Color color) {
    if (width <= 0.0 || depth <= 0.0 || height <= 0.0) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    const double hw = width * 0.5;
    const double hd = depth * 0.5;
    const std::array<std::array<double, 3>, 8> corners{{
        {-hw, bottom, -hd}, {hw, bottom, -hd}, {hw, bottom, hd}, {-hw, bottom, hd},
        {-hw, bottom + height, -hd}, {hw, bottom + height, -hd},
        {hw, bottom + height, hd}, {-hw, bottom + height, hd}}};
    for (const auto& corner : corners) {
        const double px = local_x + corner[0];
        const double pz = local_z + corner[2];
        mesh.vertices.push_back({{
            static_cast<float>(x + px * c - pz * s),
            static_cast<float>(corner[1]),
            static_cast<float>(z + px * s + pz * c)},
            {color[0], color[1], color[2], color[3]}});
    }
    constexpr std::array<std::uint32_t, 36> indices{{
        0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
        0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5,
        2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7}};
    for (const auto index : indices) mesh.indices.push_back(base + index);
}

void append_tree(RoadRenderMesh& mesh, double x, double z, double rotation,
    double local_x, double local_z, double scale, Color trunk, Color canopy) {
    append_box(mesh, x, z, rotation, local_x, local_z, 0.20 * scale,
        0.20 * scale, 0.02, 0.75 * scale, trunk);
    append_box(mesh, x, z, rotation, local_x, local_z, 0.95 * scale,
        0.95 * scale, 0.55 * scale, 0.75 * scale, canopy);
}

using LocalPoint = std::array<double, 3>;

void append_authored_vertex(RoadRenderMesh& mesh, double x, double z,
    double rotation, const LocalPoint& point, Color color,
    std::uint32_t material, std::uint32_t asset_metadata,
    float u, float v) {
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    RoadRenderVertex vertex{};
    vertex.position[0] = static_cast<float>(x + point[0] * c - point[2] * s);
    vertex.position[1] = static_cast<float>(point[1]);
    vertex.position[2] = static_cast<float>(z + point[0] * s + point[2] * c);
    std::copy(color.begin(), color.end(), vertex.color);
    vertex.road_coordinates[0] = u;
    vertex.road_coordinates[1] = v;
    vertex.road_flags = material;
    vertex.asset_material = asset_metadata;
    mesh.vertices.push_back(vertex);
}

void append_authored_quad(RoadRenderMesh& mesh, double x, double z,
    double rotation, const std::array<LocalPoint, 4>& points, Color color,
    std::uint32_t material, std::uint32_t asset_metadata,
    float u_extent, float v_extent) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_authored_vertex(mesh, x, z, rotation, points[0], color, material,
        asset_metadata, 0.0F, 0.0F);
    append_authored_vertex(mesh, x, z, rotation, points[1], color, material,
        asset_metadata, u_extent, 0.0F);
    append_authored_vertex(mesh, x, z, rotation, points[2], color, material,
        asset_metadata, u_extent, v_extent);
    append_authored_vertex(mesh, x, z, rotation, points[3], color, material,
        asset_metadata, 0.0F, v_extent);
    mesh.indices.insert(mesh.indices.end(),
        {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

void append_authored_triangle(RoadRenderMesh& mesh, double x, double z,
    double rotation, const std::array<LocalPoint, 3>& points, Color color,
    std::uint32_t material, std::uint32_t asset_metadata,
    float u_extent, float v_extent) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_authored_vertex(mesh, x, z, rotation, points[0], color, material,
        asset_metadata, 0.0F, 0.0F);
    append_authored_vertex(mesh, x, z, rotation, points[1], color, material,
        asset_metadata, u_extent, 0.0F);
    append_authored_vertex(mesh, x, z, rotation, points[2], color, material,
        asset_metadata, u_extent * 0.5F, v_extent);
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U});
}

void append_authored_box(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double width,
    double depth, double bottom, double height, Color color,
    std::uint32_t material, std::uint32_t asset_metadata = 0U,
    float texture_scale = 1.0F) {
    if (width <= 0.0 || depth <= 0.0 || height <= 0.0) return;
    const double hw = width * 0.5;
    const double hd = depth * 0.5;
    const double top = bottom + height;
    const auto p = [=](double px, double py, double pz) -> LocalPoint {
        return {local_x + px, py, local_z + pz};
    };
    const auto width_u = static_cast<float>(width) * texture_scale;
    const auto depth_u = static_cast<float>(depth) * texture_scale;
    const auto height_v = static_cast<float>(height) * texture_scale;
    append_authored_quad(mesh, x, z, rotation,
        {p(-hw,bottom,-hd), p(hw,bottom,-hd), p(hw,top,-hd), p(-hw,top,-hd)},
        color, material, asset_metadata, width_u, height_v);
    append_authored_quad(mesh, x, z, rotation,
        {p(hw,bottom,hd), p(-hw,bottom,hd), p(-hw,top,hd), p(hw,top,hd)},
        color, material, asset_metadata, width_u, height_v);
    append_authored_quad(mesh, x, z, rotation,
        {p(-hw,bottom,hd), p(-hw,bottom,-hd), p(-hw,top,-hd), p(-hw,top,hd)},
        color, material, asset_metadata, depth_u, height_v);
    append_authored_quad(mesh, x, z, rotation,
        {p(hw,bottom,-hd), p(hw,bottom,hd), p(hw,top,hd), p(hw,top,-hd)},
        color, material, asset_metadata, depth_u, height_v);
    append_authored_quad(mesh, x, z, rotation,
        {p(-hw,top,-hd), p(hw,top,-hd), p(hw,top,hd), p(-hw,top,hd)},
        color, material, asset_metadata, width_u, depth_u);
    append_authored_quad(mesh, x, z, rotation,
        {p(-hw,bottom,hd), p(hw,bottom,hd), p(hw,bottom,-hd), p(-hw,bottom,-hd)},
        color, material, asset_metadata, width_u, depth_u);
    // Shared civic sash: only architectural glazing panels, never walls,
    // beacons or vehicle lights. Inherit preview tint/alpha without emission.
    if (((material >> 24U) & 0x7fU)==texture_window_dark && height>.7 &&
        ((depth<.15 && width>.7) || (width<.15 && depth>.7))) {
        const Color sash{.62F,.66F,.65F,color[3]};
        const auto metal=authored_material_flags(.22F,.55F);
        const bool front=depth<.15;
        const double span=front ? width : depth;
        const auto strip=[&](double offset,double y,double length,double h,double sign) {
            const auto point=[&](double along,double py)->LocalPoint {
                return {local_x+(front ? along : sign*(width*.5+.006)),py,
                    local_z+(front ? sign*(depth*.5+.006) : along)};
            };
            append_authored_quad(mesh,x,z,rotation,
                {point(offset-length*.5,y),point(offset+length*.5,y),
                 point(offset+length*.5,y+h),point(offset-length*.5,y+h)},
                sash,metal,0U,1,1);
        };
        // One outward elevation; existing mullions retain panel depth.
        const double sign=(front ? local_z : local_x)<0 ? -1.0 : 1.0;
        {
            for (const double offset : {-span*.5,span*.5}) strip(offset,bottom,.055,height,sign);
            for (const double y : {bottom,bottom+height-.055}) strip(0,y,span,.055,sign);
        }
    }
}

void append_gabled_roof(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double width,
    double depth, double eave_y, double ridge_y, Color color,
    std::uint32_t material) {
    const double hw = width * 0.5;
    const double hd = depth * 0.5;
    const auto p = [=](double px, double py, double pz) -> LocalPoint {
        return {local_x + px, py, local_z + pz};
    };
    const auto slope = static_cast<float>(std::hypot(hw, ridge_y - eave_y) * 0.36);
    const auto length = static_cast<float>(depth * 0.36);
    append_authored_quad(mesh, x, z, rotation,
        {p(-hw,eave_y,-hd), p(0.0,ridge_y,-hd), p(0.0,ridge_y,hd), p(-hw,eave_y,hd)},
        color, material, 0U, slope, length);
    append_authored_quad(mesh, x, z, rotation,
        {p(0.0,ridge_y,-hd), p(hw,eave_y,-hd), p(hw,eave_y,hd), p(0.0,ridge_y,hd)},
        color, material, 0U, slope, length);
    append_authored_triangle(mesh, x, z, rotation,
        {p(-hw,eave_y,-hd), p(hw,eave_y,-hd), p(0.0,ridge_y,-hd)},
        color, material, 0U, static_cast<float>(width * 0.36),
        static_cast<float>((ridge_y - eave_y) * 0.36));
    append_authored_triangle(mesh, x, z, rotation,
        {p(hw,eave_y,hd), p(-hw,eave_y,hd), p(0.0,ridge_y,hd)},
        color, material, 0U, static_cast<float>(width * 0.36),
        static_cast<float>((ridge_y - eave_y) * 0.36));
}

void append_authored_cylinder(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double radius,
    double bottom, double height, std::uint32_t segments, Color color,
    std::uint32_t material, std::uint32_t asset_metadata = 0U) {
    if (radius <= 0.0 || height <= 0.0) return;
    // ~0.3 m chord: large civic columns and tanks read round up close.
    segments = std::clamp(std::max(segments, static_cast<std::uint32_t>(
        std::ceil(6.28318530717958647692 * radius / 0.30))), 6U, 24U);
    constexpr double tau = 6.28318530717958647692;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t level = 0U; level < 2U; ++level) {
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const double angle = tau * static_cast<double>(segment) /
                static_cast<double>(segments);
            append_authored_vertex(mesh, x, z, rotation,
                {local_x + radius * std::cos(angle), bottom + height * level,
                    local_z + radius * std::sin(angle)},
                color, material, asset_metadata,
                static_cast<float>(segment) / static_cast<float>(segments),
                static_cast<float>(level));
        }
    }
    append_authored_vertex(mesh, x, z, rotation, {local_x,bottom,local_z},
        color, material, asset_metadata, 0.5F, 0.5F);
    append_authored_vertex(mesh, x, z, rotation,
        {local_x,bottom + height,local_z}, color, material, asset_metadata,
        0.5F, 0.5F);
    const auto bottom_center = base + segments * 2U;
    const auto top_center = bottom_center + 1U;
    for (std::uint32_t segment = 0U; segment < segments; ++segment) {
        const auto next = (segment + 1U) % segments;
        const auto lower = base + segment;
        const auto lower_next = base + next;
        const auto upper = base + segments + segment;
        const auto upper_next = base + segments + next;
        mesh.indices.insert(mesh.indices.end(),
            {lower,upper,upper_next, lower,upper_next,lower_next,
             bottom_center,lower_next,lower, top_center,upper,upper_next});
    }
}

void append_low_poly_tree(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double ground,
    double scale, Color trunk, Color lower_canopy, Color upper_canopy,
    std::uint32_t wood_material, std::uint32_t leaf_material) {
    const double c=std::cos(rotation),s=std::sin(rotation);
    const double px=x+local_x*c-local_z*s,pz=z+local_x*s+local_z*c;
    const auto seed=static_cast<std::uint64_t>(std::llround(px*100)) ^
        (static_cast<std::uint64_t>(std::llround(pz*100))*0x9E3779B97F4A7C15ULL);
    // Civic vertices have no per-vertex semantic stream: their uploader
    // supplies 254 for the entire batch, including the shared leaf mask.
    const auto old_semantics=mesh.structural_values.size();
    append_broadleaf_tree(mesh,px,ground,pz,scale*2.88,scale*.82,
        seed,static_cast<unsigned>(seed&3U),lower_canopy,upper_canopy);
    mesh.structural_values.resize(old_semantics);
    (void)trunk; (void)wood_material; (void)leaf_material;
}

void append_facade_disc(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double center_y,
    double radius, std::uint32_t segments, Color color,
    std::uint32_t material) {
    segments = std::clamp(segments, 8U, 20U);
    constexpr double tau = 6.28318530717958647692;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_authored_vertex(mesh, x, z, rotation,
        {local_x,center_y,local_z}, color, material, 0U, 0.5F, 0.5F);
    for (std::uint32_t segment = 0U; segment < segments; ++segment) {
        const double angle = tau * static_cast<double>(segment) /
            static_cast<double>(segments);
        append_authored_vertex(mesh, x, z, rotation,
            {local_x + radius * std::cos(angle),
                center_y + radius * std::sin(angle), local_z},
            color, material, 0U,
            static_cast<float>(0.5 + 0.5 * std::cos(angle)),
            static_cast<float>(0.5 + 0.5 * std::sin(angle)));
    }
    for (std::uint32_t segment = 0U; segment < segments; ++segment) {
        mesh.indices.insert(mesh.indices.end(),
            {base, base + 1U + segment,
                base + 1U + ((segment + 1U) % segments)});
    }
}

Color tint(Color color, bool preview, bool valid) noexcept {
    if (!valid) {
        color[0] = std::max(color[0], 0.92F);
        color[1] *= 0.25F;
        color[2] *= 0.25F;
    }
    if (preview) color[3] = valid ? 0.48F : 0.58F;
    return color;
}

[[maybe_unused]] void append_fire_station(RoadRenderMesh& mesh,
    const civic::CivicFacility& facility, double ground,
    bool preview, bool placement_valid) {
    // A compact Japanese municipal fire station, composed as a working site
    // rather than a red box: three appliance bays, an occupied upper floor,
    // a separate public entrance and a tall drill / hose-drying tower.  Every
    // element stays inside the authoritative 18 x 14 m footprint.
    const auto wall_color = tint({0.84F,0.84F,0.79F,1.0F}, preview, placement_valid);
    const auto warm_wall_color = tint({0.93F,0.90F,0.82F,1.0F}, preview, placement_valid);
    const auto accent_color = tint({0.70F,0.10F,0.055F,1.0F}, preview, placement_valid);
    const auto accent_dark = tint({0.36F,0.065F,0.045F,1.0F}, preview, placement_valid);
    const auto door_color = tint({0.68F,0.15F,0.10F,1.0F}, preview, placement_valid);
    const auto door_panel_color = tint({0.75F,0.77F,0.72F,1.0F}, preview, placement_valid);
    const auto roof_color = tint({0.18F,0.21F,0.22F,1.0F}, preview, placement_valid);
    const auto frame_color = tint({0.22F,0.25F,0.25F,1.0F}, preview, placement_valid);
    const auto glass_color = tint({0.49F,0.65F,0.69F,1.0F}, preview, placement_valid);
    const auto concrete_color = tint({0.55F,0.57F,0.54F,1.0F}, preview, placement_valid);
    const auto apron_color = tint({0.29F,0.31F,0.30F,1.0F}, preview, placement_valid);
    const auto gravel_color = tint({0.43F,0.40F,0.34F,1.0F}, preview, placement_valid);
    const auto line_color = tint({0.92F,0.88F,0.70F,1.0F}, preview, placement_valid);
    const auto safety_yellow = tint({0.92F,0.60F,0.08F,1.0F}, preview, placement_valid);
    const auto metal_color = tint({0.42F,0.46F,0.46F,1.0F}, preview, placement_valid);
    const auto foliage_dark = tint({0.17F,0.34F,0.16F,1.0F}, preview, placement_valid);
    const auto foliage_light = tint({0.29F,0.49F,0.23F,1.0F}, preview, placement_valid);
    const auto wood_color = tint({0.33F,0.23F,0.15F,1.0F}, preview, placement_valid);

    const auto wall_material = authored_material_flags(
        0.04F, 0.86F, 0.0F, texture_wall_mortar_light);
    const auto accent_material = authored_material_flags(
        0.06F, 0.76F, 0.0F, texture_wall_microtile_warm);
    const auto tower_material = authored_material_flags(
        0.16F, 0.68F, 0.0F, texture_wall_corrugated_zinc);
    const auto roof_material = authored_material_flags(
        0.10F, 0.82F, 0.0F, texture_roof_waterproof_concrete);
    const auto garage_material = authored_material_flags(
        0.26F, 0.48F, 0.0F, texture_iron_plate);
    const auto glass_material = authored_material_flags(
        0.48F, 0.23F, 0.18F, texture_window_dark);
    const auto entrance_glass_material = authored_material_flags(
        0.44F, 0.27F, 0.09F, texture_window_dark);
    const auto painted_metal_material = authored_material_flags(0.25F, 0.52F);
    const auto masonry_material = authored_material_flags(0.03F, 0.93F);
    const auto gravel_material = authored_material_flags(
        0.01F, 0.98F, 0.0F, texture_ground_gravel_mixed);
    const auto foliage_material = authored_material_flags(0.01F, 0.96F);
    const auto wood_material = authored_material_flags(0.02F, 0.88F);
    constexpr auto textured_ground_metadata =
        parcel_ground_material_marker | parcel_ground_edge_wear_marker;
    const auto box = [&](double local_x, double local_z, double part_width,
        double part_depth, double bottom, double height, Color color,
        std::uint32_t material, std::uint32_t metadata = 0U,
        float texture_scale = 1.0F) {
        append_authored_box(mesh, facility.x, facility.z, facility.rotation,
            local_x, local_z, part_width, part_depth, bottom, height,
            color, material, metadata, texture_scale);
    };

    // Dispatch apron, public walk and rear service strip make the plot read as
    // an operational campus.  Thin lane markings lead each appliance directly
    // to the road edge and remain readable from the default isometric camera.
    box(-2.30, -4.12, 12.70, 5.36, ground + 0.185, 0.040,
        apron_color, gravel_material, textured_ground_metadata, 0.32F);
    box(6.08, -4.12, 3.80, 5.36, ground + 0.185, 0.045,
        concrete_color, masonry_material);
    box(-0.10, 6.18, 16.95, 1.18, ground + 0.185, 0.040,
        gravel_color, gravel_material, textured_ground_metadata, 0.32F);
    box(-8.52, 0.58, 0.72, 10.02, ground + 0.185, 0.040,
        foliage_dark, foliage_material);
    box(8.50, 0.35, 0.76, 10.45, ground + 0.185, 0.040,
        foliage_dark, foliage_material);
    for (const double lane_x : {-7.93,-4.22,-0.52,3.20}) {
        box(lane_x, -4.18, 0.065, 4.90, ground + 0.229, 0.020,
            line_color, masonry_material);
    }
    for (std::uint32_t stripe = 0U; stripe < 6U; ++stripe) {
        box(6.08, -6.28 + static_cast<double>(stripe) * 0.52,
            2.82, 0.19, ground + 0.232, 0.020,
            line_color, masonry_material);
    }

    constexpr double building_bottom_offset = 0.22;
    const double building_bottom = ground + building_bottom_offset;
    constexpr double hall_x = -2.20;
    constexpr double hall_z = 2.05;
    constexpr double hall_width = 12.00;
    constexpr double hall_depth = 6.70;
    constexpr double hall_front = -1.30;

    // Reinforced-concrete appliance hall with a second-storey watch / office
    // floor.  Foundation, floor band, parapet and corner piers break the mass
    // into plausible structural lifts.
    box(hall_x, hall_z, hall_width + 0.24, hall_depth + 0.24,
        building_bottom, 0.34, accent_dark, accent_material, 0U, 0.34F);
    box(hall_x, hall_z, hall_width, hall_depth,
        building_bottom + 0.30, 6.05, wall_color, wall_material, 0U, 0.34F);
    box(hall_x, hall_front - 0.055, hall_width + 0.16, 0.14,
        ground + 4.22, 0.18, accent_color, accent_material, 0U, 0.34F);
    box(hall_x, hall_z, hall_width - 0.28, hall_depth - 0.28,
        ground + 6.58, 0.11, tint({.604F,.612F,.616F,1},preview,placement_valid), roof_material, 0U, 0.30F);
    for (const double edge_z : {hall_front + 0.05,5.35}) {
        box(hall_x, edge_z, hall_width + 0.14, 0.18,
            ground + 6.54, 0.40, concrete_color, wall_material, 0U, 0.34F);
    }
    for (const double edge_x : {-8.11,3.71}) {
        box(edge_x, hall_z, 0.18, hall_depth - 0.10,
            ground + 6.54, 0.40, concrete_color, wall_material, 0U, 0.34F);
        box(edge_x, hall_front - 0.075, 0.28, 0.16,
            building_bottom + 0.34, 6.00, accent_dark, accent_material);
    }

    // Three segmented appliance doors are individually framed and glazed.
    // Their proportions are large enough for a fire engine, unlike the former
    // pair of shallow red plaques.
    constexpr std::array<double, 3U> appliance_bays{{-6.18,-2.52,1.14}};
    for (std::uint32_t bay = 0U; bay < appliance_bays.size(); ++bay) {
        const double bay_x = appliance_bays[bay];
        box(bay_x, hall_front - 0.075, 3.18, 0.10,
            ground + 0.52, 3.36, door_panel_color, garage_material, 0U, 0.42F);
        for (const double rail_x : {bay_x - 1.61,bay_x + 1.61}) {
            box(rail_x, hall_front - 0.128, 0.095, 0.055,
                ground + 0.46, 3.48, accent_dark, painted_metal_material);
        }
        for (const double seam_y : {ground + 1.22,ground + 2.02,ground + 2.82}) {
            box(bay_x, hall_front - 0.129, 3.16, 0.052,
                seam_y, 0.065, door_color, painted_metal_material);
        }
        for (std::uint32_t pane = 0U; pane < 3U; ++pane) {
            box(bay_x - 0.96 + static_cast<double>(pane) * 0.96,
                hall_front - 0.158, 0.72, 0.040,
                ground + 2.37, 0.38, glass_color, glass_material,
                fire_window_metadata(0U, bay * 3U + pane), 0.72F);
        }
        box(bay_x, hall_front - 0.161, 3.28, 0.045,
            ground + 3.92, 0.16, accent_color, painted_metal_material);
    }

    // Upper watch-room glazing is bayed, mullioned and scheduled for restrained
    // night lighting.  Rear panes keep the model convincing after rotation.
    constexpr std::array<double, 4U> office_bays{{-6.55,-3.95,-1.35,1.25}};
    for (std::uint32_t bay = 0U; bay < office_bays.size(); ++bay) {
        const double pane_x = office_bays[bay];
        box(pane_x, hall_front - 0.060, 1.72, 0.075,
            ground + 4.73, 1.18, glass_color, glass_material,
            fire_window_metadata(1U, bay), 0.62F);
        box(pane_x, hall_front - 0.105, 0.055, 0.045,
            ground + 4.70, 1.24, frame_color, painted_metal_material);
        box(pane_x, 5.445, 1.72, 0.075,
            ground + 4.73, 1.18, glass_color, glass_material,
            fire_window_metadata(1U, bay + 4U), 0.62F);
        box(pane_x, 5.490, 0.055, 0.045,
            ground + 4.70, 1.24, frame_color, painted_metal_material);
    }
    for (const double sill_z : {hall_front - 0.107,5.492}) {
        box(-2.65, sill_z, 10.30, 0.060,
            ground + 4.58, 0.10, concrete_color, masonry_material);
    }

    // Public administration wing: recessed double entrance, canopy, columns,
    // address plaque and side windows distinguish pedestrian access from the
    // three dispatch doors.
    constexpr double admin_x = 6.00;
    constexpr double admin_z = 1.78;
    constexpr double admin_front = -1.37;
    box(admin_x, admin_z, 4.28, 6.30,
        building_bottom, 0.34, accent_dark, accent_material, 0U, 0.34F);
    box(admin_x, admin_z, 4.08, 6.10,
        building_bottom + 0.30, 6.18, warm_wall_color, wall_material, 0U, 0.34F);
    box(admin_x, admin_z, 3.78, 5.80,
        ground + 6.70, 0.11, tint({.604F,.612F,.616F,1},preview,placement_valid), roof_material, 0U, 0.30F);
    box(4.28, admin_front - 0.060, 0.34, 0.13,
        ground + 0.48, 5.96, accent_color, accent_material, 0U, 0.34F);
    for (const double door_x : {5.43,6.57}) {
        box(door_x, admin_front - 0.075, 0.98, 0.085,
            ground + 0.48, 2.16, glass_color, entrance_glass_material,
            fire_window_metadata(0U, door_x < admin_x ? 12U : 13U), 0.72F);
    }
    box(admin_x, admin_front - 0.122, 0.075, 0.045,
        ground + 0.44, 2.24, frame_color, painted_metal_material);
    box(admin_x, -2.02, 3.05, 1.28,
        ground + 2.70, 0.16, roof_color, painted_metal_material);
    for (const double column_x : {4.64,7.36}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            column_x, -2.47, 0.085, ground + 0.23, 2.47,
            8U, metal_color, painted_metal_material);
    }
    for (const double step_z : {-1.78,-2.10,-2.42}) {
        const double progress = (step_z + 2.42) / 0.64;
        box(admin_x, step_z, 2.55 + progress * 0.55, 0.30,
            ground + 0.17 + progress * 0.06, 0.07 + progress * 0.04,
            concrete_color, masonry_material);
    }
    for (std::uint32_t bay = 0U; bay < 2U; ++bay) {
        const double pane_x = 5.15 + static_cast<double>(bay) * 1.70;
        box(pane_x, admin_front - 0.058, 1.14, 0.075,
            ground + 4.55, 1.32, glass_color, glass_material,
            fire_window_metadata(1U, bay + 9U), 0.62F);
        box(pane_x, admin_front - 0.104, 0.050, 0.042,
            ground + 4.52, 1.38, frame_color, painted_metal_material);
    }
    for (std::uint32_t bay = 0U; bay < 2U; ++bay) {
        const double pane_z = 0.15 + static_cast<double>(bay) * 2.16;
        box(8.075, pane_z, 0.075, 1.24,
            ground + 4.55, 1.22, glass_color, glass_material,
            fire_window_metadata(1U, bay + 14U), 0.62F);
    }
    append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
        7.44, admin_front - 0.118, ground + 5.54, 0.38,
        14U, accent_color, painted_metal_material);
    append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
        7.44, admin_front - 0.138, ground + 5.54, 0.20,
        12U, line_color, masonry_material);

    // Tall drill / hose-drying tower forms the emergency-services silhouette.
    // Two training balconies, a protected ladder and roof beacon add vertical
    // detail that remains visible from the normal camera distance.
    constexpr double tower_x = 6.38;
    constexpr double tower_z = 4.63;
    box(tower_x, tower_z, 3.18, 3.55,
        building_bottom + 0.30, 10.72, concrete_color, tower_material, 0U, 0.34F);
    box(tower_x, 2.82, 3.25, 0.18,
        ground + 0.52, 10.56, accent_color, accent_material, 0U, 0.34F);
    box(tower_x, tower_z, 3.42, 3.78,
        ground + 11.24, 0.15, tint({.604F,.612F,.616F,1},preview,placement_valid), roof_material, 0U, 0.30F);
    for (std::uint32_t level = 0U; level < 2U; ++level) {
        const double balcony_y = ground + 7.28 + static_cast<double>(level) * 2.28;
        box(tower_x, 2.56, 3.34, 0.58,
            balcony_y, 0.14, roof_color, painted_metal_material);
        box(tower_x, 2.275, 3.34, 0.065,
            balcony_y + 0.82, 0.065, metal_color, painted_metal_material);
        for (const double rail_x : {4.75,5.56,6.38,7.20,8.01}) {
            box(rail_x, 2.275, 0.055, 0.055,
                balcony_y + 0.14, 0.75, metal_color, painted_metal_material);
        }
        box(tower_x, 2.805, 1.06, 0.075,
            balcony_y + 0.22, 1.60, accent_dark, garage_material);
    }
    for (std::uint32_t rung = 0U; rung < 13U; ++rung) {
        box(8.035, 4.92, 0.055, 0.66,
            ground + 1.08 + static_cast<double>(rung) * 0.69,
            0.055, metal_color, painted_metal_material);
    }
    for (const double rail_z : {4.62,5.22}) {
        box(8.035, rail_z, 0.055, 0.055,
            ground + 0.88, 9.03, metal_color, painted_metal_material);
    }
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        tower_x, tower_z, 0.11, ground + 11.39, 0.64,
        10U, metal_color, painted_metal_material);
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        tower_x, tower_z, 0.26, ground + 12.03, 0.20,
        10U, accent_color, authored_material_flags(0.34F, 0.30F, 0.72F));

    // Roof equipment, boundary fence, hydrant, bollards and sparse planting
    // complete the close-up without hiding the operational apron.
    for (const double unit_x : {-5.75,-3.95}) {
        box(unit_x, 4.25, 1.28, 0.82,
            ground + 6.70, 0.62, concrete_color, painted_metal_material);
        box(unit_x, 3.81, 0.82, 0.055,
            ground + 6.87, 0.26, frame_color, painted_metal_material);
    }
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        1.68, 4.35, 0.42, ground + 6.70, 0.72,
        10U, metal_color, painted_metal_material);
    for (const double post_x : {-8.20,-6.12,-4.04,-1.96,0.12,2.20}) {
        box(post_x, 6.73, 0.065, 0.065,
            ground + 0.22, 1.10, metal_color, painted_metal_material);
    }
    for (const double rail_y : {ground + 0.57,ground + 1.10}) {
        box(-3.00, 6.73, 10.48, 0.052,
            rail_y, 0.052, metal_color, painted_metal_material);
    }
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        -8.02, -5.72, 0.18, ground + 0.23, 0.62,
        10U, accent_color, painted_metal_material);
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        -8.02, -5.72, 0.27, ground + 0.85, 0.16,
        10U, accent_dark, painted_metal_material);
    for (const double bollard_x : {4.35,7.78}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            bollard_x, -2.63, 0.10, ground + 0.23, 0.78,
            8U, safety_yellow, painted_metal_material);
        box(bollard_x, -2.735, 0.22, 0.055,
            ground + 0.60, 0.08, accent_dark, painted_metal_material);
    }
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        -7.42, 6.02, ground + 0.22, 0.72, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        8.05, -5.78, ground + 0.22, 0.66, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    for (const double shrub_z : {-0.35,0.65,1.65}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            8.43, shrub_z, 0.25, ground + 0.22, 0.43,
            8U, foliage_light, foliage_material);
    }
}

void append_station_patrol(RoadRenderMesh& mesh,const civic::CivicFacility& facility,
    double ground,bool preview,bool placement_valid) {
    // Preserve actor tags in a facility whose building vertices use authored
    // materials, so the shared transparent-glass pass can see the interior.
    mesh.structural_values.resize(mesh.vertices.size(),0U);
    const double car_x=facility.archetype == civic::CivicFacilityArchetype::Major ? -20.0 : -12.0;
    const double car_z=facility.archetype == civic::CivicFacilityArchetype::Major ? -20.0 : -10.0;
    const auto c=std::cos(facility.rotation),s=std::sin(facility.rotation);
    const auto first=mesh.vertices.size();
    product::Builder patrol{mesh,facility.x+car_x*c-car_z*s,ground+.225,
        facility.z+car_x*s+car_z*c,facility.rotation,50U,
        (1U<<8U)|vehicle_material_paint};
    product::patrol::append(patrol,{.91F,.92F,.88F,1.0F},0,0,1U);
    if(preview) for(std::size_t i=first;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];
        const auto color=tint({v.color[0],v.color[1],v.color[2],v.color[3]},true,placement_valid);
        std::copy(color.begin(),color.end(),v.color);
    }
}

[[maybe_unused]] void append_police_station(RoadRenderMesh& mesh,
    const civic::CivicFacility& facility, double ground,
    bool preview, bool placement_valid) {
    // A compact Japanese police station with a legible public front and a
    // secured working yard.  The three-storey office wing, blue entrance,
    // geometric crest, patrol car and communications mast identify the
    // service without text, so the model remains correct at every rotation.
    // Every part stays inside the authoritative 16 x 14 m footprint.
    const auto wall_color = tint({0.88F,0.89F,0.86F,1.0F}, preview, placement_valid);
    const auto tile_color = tint({0.70F,0.74F,0.74F,1.0F}, preview, placement_valid);
    const auto foundation_color = tint({0.36F,0.39F,0.40F,1.0F}, preview, placement_valid);
    const auto roof_color = tint({0.18F,0.22F,0.25F,1.0F}, preview, placement_valid);
    const auto police_blue = tint({0.075F,0.23F,0.48F,1.0F}, preview, placement_valid);
    const auto blue_light = tint({0.82F,0.08F,0.06F,1.0F}, preview, placement_valid); // Entrance beacon is red.
    const auto glass_color = tint({0.50F,0.68F,0.76F,1.0F}, preview, placement_valid);
    const auto dark_glass_color = tint({0.16F,0.25F,0.31F,1.0F}, preview, placement_valid);
    const auto asphalt_color = tint({0.22F,0.24F,0.24F,1.0F}, preview, placement_valid);
    const auto concrete_color = tint({0.62F,0.63F,0.59F,1.0F}, preview, placement_valid);
    const auto line_color = tint({0.92F,0.91F,0.80F,1.0F}, preview, placement_valid);
    const auto metal_color = tint({0.34F,0.39F,0.41F,1.0F}, preview, placement_valid);
    const auto dark_metal = tint({0.10F,0.12F,0.13F,1.0F}, preview, placement_valid);
    const auto crest_color = tint({0.86F,0.68F,0.21F,1.0F}, preview, placement_valid);
    const auto foliage_dark = tint({0.16F,0.32F,0.16F,1.0F}, preview, placement_valid);
    const auto foliage_light = tint({0.28F,0.47F,0.22F,1.0F}, preview, placement_valid);
    const auto wood_color = tint({0.34F,0.23F,0.15F,1.0F}, preview, placement_valid);

    constexpr std::uint32_t texture_asphalt = 1U;
    constexpr std::uint32_t texture_concrete = 3U;
    constexpr std::uint32_t texture_iron_fence = 29U;
    const auto wall_material = authored_material_flags(
        0.04F, 0.84F, 0.0F, texture_wall_mortar_light);
    const auto tile_material = authored_material_flags(
        0.06F, 0.76F, 0.0F, texture_wall_microtile_warm);
    const auto roof_material = authored_material_flags(
        0.09F, 0.83F, 0.0F, texture_roof_waterproof_concrete);
    const auto glass_material = authored_material_flags(
        0.52F, 0.21F, 0.17F, texture_window_dark);
    const auto door_glass_material = authored_material_flags(
        0.46F, 0.25F, 0.08F, texture_window_dark);
    const auto asphalt_material = authored_material_flags(
        0.02F, 0.96F, 0.0F, texture_asphalt);
    const auto concrete_material = authored_material_flags(
        0.03F, 0.91F, 0.0F, texture_concrete);
    const auto painted_metal_material = authored_material_flags(
        0.26F, 0.50F, 0.0F, texture_iron_plate);
    const auto fence_material = authored_material_flags(
        0.20F, 0.62F, 0.0F, texture_iron_fence);
    const auto beacon_material = authored_material_flags(0.42F, 0.26F, 0.72F);
    const auto masonry_material = authored_material_flags(0.03F, 0.92F);
    const auto foliage_material = authored_material_flags(0.01F, 0.96F);
    const auto wood_material = authored_material_flags(0.02F, 0.88F);
    constexpr auto textured_ground_metadata =
        parcel_ground_material_marker | parcel_ground_edge_wear_marker;

    const auto window_metadata = [](std::uint32_t floor,
        std::uint32_t bay) noexcept {
        // The office schedule keeps the 24-hour station visibly occupied while
        // the hashed pattern prevents all floors switching in lockstep.
        constexpr std::uint32_t office_schedule = 3U;
        const auto pattern = (floor * 13U + bay * 7U + 3U) & 0x0fU;
        return window_schedule_marker | (office_schedule << window_use_shift) |
            (pattern << window_pattern_shift);
    };
    const auto box = [&](double local_x, double local_z, double part_width,
        double part_depth, double bottom, double height, Color color,
        std::uint32_t material, std::uint32_t metadata = 0U,
        float texture_scale = 1.0F) {
        append_authored_box(mesh, facility.x, facility.z, facility.rotation,
            local_x, local_z, part_width, part_depth, bottom, height,
            color, material, metadata, texture_scale);
    };

    // Distinct vehicle and pedestrian surfaces explain how the station works:
    // a patrol-car bay to the left, a straight public walk to the entrance and
    // a planted waiting edge on the right.
    box(-4.85, -5.00, 5.45, 3.55, ground + 0.185, 0.040,
        asphalt_color, asphalt_material, textured_ground_metadata, 0.34F);
    box(0.92, -4.86, 3.35, 4.08, ground + 0.185, 0.044,
        concrete_color, concrete_material, textured_ground_metadata, 0.34F);
    box(5.42, -4.90, 4.12, 3.76, ground + 0.185, 0.040,
        foliage_dark, foliage_material);
    box(-7.56, 1.22, 0.56, 10.86, ground + 0.185, 0.040,
        foliage_dark, foliage_material);
    box(0.04, 6.48, 14.80, 0.68, ground + 0.185, 0.040,
        foliage_dark, foliage_material);
    for (const double edge_z : {-6.22,-3.78})
        box(-4.83,edge_z,4.75,.060,ground+.230,.020,line_color,masonry_material);
    box(-7.18,-5.00,.060,2.50,ground+.230,.020,line_color,masonry_material);

    constexpr double building_bottom_offset = 0.22;
    const double building_bottom = ground + building_bottom_offset;
    constexpr double office_x = -0.55;
    constexpr double office_z = 1.45;
    constexpr double office_width = 12.00;
    constexpr double office_depth = 8.25;
    constexpr double office_front = -2.675;
    constexpr double office_back = 5.575;

    // Three-storey reinforced-concrete office wing.  Foundation, floor bands,
    // corner piers and the tiled stair core give the elevations real scale.
    box(office_x, office_z, office_width + 0.24, office_depth + 0.24,
        building_bottom, 0.34, foundation_color, tile_material, 0U, 0.34F);
    box(office_x, office_z, office_width, office_depth,
        building_bottom + 0.30, 7.45, wall_color, wall_material, 0U, 0.34F);
    for (const double level : {ground + 3.02,ground + 5.37}) {
        box(office_x, office_front - 0.055, office_width + 0.15, 0.13,
            level, 0.15, tile_color, concrete_material);
        box(office_x, office_back + 0.055, office_width + 0.15, 0.13,
            level, 0.15, tile_color, concrete_material);
    }
    for (const double pier_x : {-6.43,4.14}) {
        box(pier_x, office_front - 0.060, 0.25, 0.15,
            ground + 0.54, 7.30, tile_color, concrete_material);
        box(pier_x, office_back + 0.060, 0.25, 0.15,
            ground + 0.54, 7.30, tile_color, concrete_material);
    }

    constexpr std::array<double, 5U> window_bays{{-5.24,-3.17,-1.10,0.97,3.04}};
    for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
        const double window_bottom = ground + 1.08 + floor * 2.35;
        for (std::uint32_t bay = 0U; bay < window_bays.size(); ++bay) {
            if (floor == 0U && bay == 3U) continue;
            const auto metadata = window_metadata(floor, bay);
            box(window_bays[bay], office_front - 0.058, 1.28, 0.075,
                window_bottom, 1.08, glass_color, glass_material,
                metadata, 0.62F);
            box(window_bays[bay], office_front - 0.103, 0.052, 0.040,
                window_bottom - 0.02, 1.12, metal_color,
                painted_metal_material);
            box(window_bays[bay], office_back + 0.058, 1.28, 0.075,
                window_bottom, 1.08, glass_color, glass_material,
                window_metadata(floor, bay + 5U), 0.62F);
            box(window_bays[bay], office_back + 0.103, 0.052, 0.040,
                window_bottom - 0.02, 1.12, metal_color,
                painted_metal_material);
        }
        box(-1.10, office_front - 0.108, 10.62, 0.080,
            window_bottom - 0.13, 0.085, tile_color, concrete_material);
        box(-1.10, office_back + 0.108, 10.62, 0.080,
            window_bottom - 0.13, 0.085, tile_color, concrete_material);
    }
    for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
        const double window_bottom = ground + 1.08 + floor * 2.35;
        for (std::uint32_t side_bay = 0U; side_bay < 2U; ++side_bay) {
            const double pane_z = 0.10 + static_cast<double>(side_bay) * 3.00;
            box(-6.605, pane_z, 0.075, 1.58, window_bottom, 1.08,
                glass_color, glass_material,
                window_metadata(floor, side_bay + 11U), 0.62F);
            box(-6.650, pane_z, 0.040, 0.052, window_bottom - 0.02,
                1.12, metal_color, painted_metal_material);
        }
    }

    // Tiled stair / custody core and narrow vertical glazing articulate the
    // right-hand silhouette while preserving the compact site boundary.
    constexpr double core_x = 5.62;
    box(core_x, 1.46, 2.48, 7.34, building_bottom + 0.30, 7.75,
        tile_color, tile_material, 0U, 0.34F);
    for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
        box(core_x, -2.26, 0.74, 0.075,
            ground + 1.12 + floor * 2.35, 1.04,
            glass_color, glass_material, window_metadata(floor, 15U), 0.64F);
        box(core_x, -2.305, 0.052, 0.040,
            ground + 1.10 + floor * 2.35, 1.08,
            metal_color, painted_metal_material);
    }
    box(core_x, -2.345, 2.48, 0.12, ground + 7.35, 0.46,
        police_blue, painted_metal_material);

    // Flat roofs have parapets, plant and communications equipment visible
    // from the normal isometric camera instead of a featureless grey plane.
    box(office_x, office_z, office_width - 0.34, office_depth - 0.34,
        ground + 7.97, 0.11, roof_color, roof_material, 0U, 0.30F);
    box(office_x, office_front + 0.05, office_width + 0.18, 0.18,
        ground + 8.04, 0.40, tile_color, wall_material, 0U, 0.34F);
    box(office_x, office_back - 0.05, office_width + 0.18, 0.18,
        ground + 8.04, 0.40, tile_color, wall_material, 0U, 0.34F);
    box(-6.46, office_z, 0.18, office_depth - 0.10,
        ground + 8.04, 0.40, tile_color, wall_material, 0U, 0.34F);
    box(5.36, office_z, 0.18, office_depth - 0.10,
        ground + 8.04, 0.40, tile_color, wall_material, 0U, 0.34F);
    box(core_x, 1.46, 2.68, 7.54, ground + 8.28, 0.13,
        roof_color, roof_material, 0U, 0.30F);
    for (const double unit_x : {-4.85,-2.85}) {
        box(unit_x, 4.35, 1.38, 0.82, ground + 8.17, 0.62,
            tile_color, painted_metal_material);
        box(unit_x, 3.91, 0.88, 0.055, ground + 8.34, 0.26,
            metal_color, painted_metal_material);
    }
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        4.52, 3.58, 0.095, ground + 8.41, 2.72,
        10U, metal_color, painted_metal_material);
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        4.52, 3.58, 0.22, ground + 11.13, 0.22,
        10U, blue_light, beacon_material);
    for (const double arm_y : {ground + 9.34,ground + 10.22}) {
        box(4.52, 3.58, 1.02, 0.055, arm_y, 0.055,
            metal_color, painted_metal_material);
    }

    // Recessed double-door public entrance, deep canopy, steps and geometric
    // gold/blue crest establish a civic address without mirrored lettering.
    constexpr double entrance_x = 0.97;
    box(entrance_x, office_front - 0.090, 3.32, 0.12,
        ground + 0.52, 2.48, police_blue, painted_metal_material);
    for (const double door_x : {0.38,1.56}) {
        box(door_x, office_front - 0.158, 1.04, 0.075,
            ground + 0.56, 2.16, dark_glass_color, door_glass_material,
            window_metadata(0U, door_x < entrance_x ? 1U : 2U), 0.72F);
    }
    box(entrance_x, office_front - 0.205, 0.065, 0.042,
        ground + 0.54, 2.22, metal_color, painted_metal_material);
    box(entrance_x, -3.57, 4.05, 1.56,
        ground + 3.00, 0.18, police_blue, painted_metal_material);
    for (const double column_x : {-0.56,2.50}) {
        append_authored_cylinder(mesh, facility.x, facility.z,
            facility.rotation, column_x, -4.12, 0.085,
            ground + 0.23, 2.77, 8U, metal_color,
            painted_metal_material);
    }
    box(entrance_x, -4.02, 3.12, 0.38,
        ground + 0.20, 0.11, concrete_color, concrete_material);
    box(entrance_x, -4.39, 3.42, 0.38,
        ground + 0.18, 0.09, concrete_color, concrete_material);
    box(entrance_x, -4.76, 3.72, 0.38,
        ground + 0.16, 0.07, concrete_color, concrete_material);
    append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
        entrance_x, office_front - 0.124, ground + 6.78, 0.57,
        16U, crest_color, painted_metal_material);
    append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
        entrance_x, office_front - 0.146, ground + 6.78, 0.34,
        12U, police_blue, painted_metal_material);
    box(-3.88, office_front - 0.124, 2.72, 0.055,
        ground + 2.54, 0.31, police_blue, painted_metal_material);
    box(entrance_x, office_front - 0.224, 1.32, 0.055,
        ground + 2.82, 0.10, line_color, masonry_material);

    // Rear/right security fence, CCTV, bollards and a small bicycle rack add
    // close-range operational detail while leaving the public entrance open.
    for (const double post_x : {-7.20,-4.82,-2.44,-0.06,2.32,4.70,7.28}) {
        box(post_x, 6.74, 0.065, 0.065,
            ground + 0.22, 1.18, metal_color, fence_material);
    }
    for (const double rail_y : {ground + 0.59,ground + 1.18}) {
        box(0.04, 6.74, 14.56, 0.052,
            rail_y, 0.052, metal_color, fence_material);
    }
    for (const double post_z : {-1.80,0.32,2.44,4.56,6.68}) {
        box(7.54, post_z, 0.065, 0.065,
            ground + 0.22, 1.18, metal_color, fence_material);
    }
    for (const double rail_y : {ground + 0.59,ground + 1.18}) {
        box(7.54, 2.44, 0.052, 8.50,
            rail_y, 0.052, metal_color, fence_material);
    }
    append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
        6.84, -2.48, 0.075, ground + 0.22, 2.92,
        8U, metal_color, painted_metal_material);
    box(6.53, -2.48, 0.68, 0.34, ground + 2.84, 0.28,
        dark_metal, painted_metal_material);
    box(6.16, -2.48, 0.14, 0.18, ground + 2.90, 0.12,
        glass_color, glass_material, window_metadata(0U, 12U), 0.60F);
    for (const double bollard_x : {-0.88,2.82}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            bollard_x, -5.28, 0.10, ground + 0.23, 0.76,
            8U, police_blue, painted_metal_material);
        box(bollard_x, -5.385, 0.22, 0.055,
            ground + 0.57, 0.075, line_color, masonry_material);
    }
    for (const double rack_x : {3.80,4.62,5.44}) {
        for (const double rack_z : {-5.55,-4.73}) {
            box(rack_x, rack_z, 0.065, 0.065,
                ground + 0.23, 0.76, metal_color, painted_metal_material);
        }
        box(rack_x, -5.14, 0.065, 0.88,
            ground + 0.93, 0.065, metal_color, painted_metal_material);
    }
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        6.42, 5.62, ground + 0.22, 0.72, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    for (const double shrub_x : {3.45,4.44,5.43,6.42}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            shrub_x, -3.50, 0.25, ground + 0.22, 0.44,
            8U, foliage_light, foliage_material);
    }
}

[[maybe_unused]] void append_healthcare_facility(RoadRenderMesh& mesh,
    const civic::CivicFacility& facility, double ground,
    bool preview, bool placement_valid) {
    // A compact general hospital has to communicate much more than a medical
    // cross. This is composed as an operating urban campus: a three-storey
    // ward, projecting stair core, public outpatient lobby, separate emergency
    // vehicle entrance, 24-hour room lighting and visible roof plant. The
    // complete composition remains inside its authoritative 22 x 20 m plot.
    const auto wall_color = tint({0.89F,0.90F,0.86F,1.0F}, preview, placement_valid);
    const auto tile_color = tint({0.72F,0.77F,0.75F,1.0F}, preview, placement_valid);
    const auto accent_color = tint({0.39F,0.58F,0.61F,1.0F}, preview, placement_valid);
    const auto plinth_color = tint({0.34F,0.38F,0.38F,1.0F}, preview, placement_valid);
    const auto roof_color = tint({0.24F,0.28F,0.29F,1.0F}, preview, placement_valid);
    const auto frame_color = tint({0.25F,0.31F,0.32F,1.0F}, preview, placement_valid);
    const auto glass_color = tint({0.53F,0.70F,0.74F,1.0F}, preview, placement_valid);
    const auto door_color = tint({0.32F,0.55F,0.60F,1.0F}, preview, placement_valid);
    const auto canopy_color = tint({0.81F,0.84F,0.81F,1.0F}, preview, placement_valid);
    const auto medical_red = tint({0.73F,0.08F,0.075F,1.0F}, preview, placement_valid);
    const auto concrete_color = tint({0.60F,0.62F,0.59F,1.0F}, preview, placement_valid);
    const auto apron_color = tint({0.32F,0.34F,0.33F,1.0F}, preview, placement_valid);
    const auto line_color = tint({0.91F,0.91F,0.82F,1.0F}, preview, placement_valid);
    const auto safety_color = tint({0.90F,0.66F,0.12F,1.0F}, preview, placement_valid);
    const auto metal_color = tint({0.46F,0.50F,0.50F,1.0F}, preview, placement_valid);
    const auto oxygen_color = tint({0.83F,0.86F,0.81F,1.0F}, preview, placement_valid);
    const auto grass_color = tint({0.20F,0.36F,0.18F,1.0F}, preview, placement_valid);
    const auto foliage_dark = tint({0.14F,0.31F,0.15F,1.0F}, preview, placement_valid);
    const auto foliage_light = tint({0.27F,0.48F,0.23F,1.0F}, preview, placement_valid);
    const auto wood_color = tint({0.33F,0.23F,0.15F,1.0F}, preview, placement_valid);

    constexpr std::uint32_t texture_concrete = 3U;
    const auto wall_material = authored_material_flags(
        0.04F, 0.84F, 0.0F, texture_wall_mortar_light);
    const auto tile_material = authored_material_flags(
        0.06F, 0.76F, 0.0F, texture_wall_microtile_warm);
    const auto roof_material = authored_material_flags(
        0.10F, 0.84F, 0.0F, texture_roof_waterproof_concrete);
    const auto metal_panel_material = authored_material_flags(
        0.24F, 0.54F, 0.0F, texture_iron_plate);
    const auto glass_material = authored_material_flags(
        0.52F, 0.21F, 0.22F, texture_window_dark);
    const auto door_glass_material = authored_material_flags(
        0.46F, 0.24F, 0.12F, texture_window_dark);
    const auto painted_metal_material = authored_material_flags(0.27F, 0.50F);
    const auto concrete_material = authored_material_flags(
        0.03F, 0.91F, 0.0F, texture_concrete);
    const auto apron_material = authored_material_flags(
        0.02F, 0.96F, 0.0F, texture_ground_gravel_mixed);
    const auto foliage_material = authored_material_flags(0.01F, 0.96F);
    const auto wood_material = authored_material_flags(0.02F, 0.88F);
    constexpr auto textured_ground_metadata =
        parcel_ground_material_marker | parcel_ground_edge_wear_marker;
    constexpr auto meadow_ground_metadata =
        textured_ground_metadata | 41U;

    const auto box = [&](double local_x, double local_z, double part_width,
        double part_depth, double bottom, double height, Color color,
        std::uint32_t material, std::uint32_t metadata = 0U,
        float texture_scale = 1.0F) {
        append_authored_box(mesh, facility.x, facility.z, facility.rotation,
            local_x, local_z, part_width, part_depth, bottom, height,
            color, material, metadata, texture_scale);
    };

    // The front half of the parcel is intentionally divided into a calm public
    // forecourt and a darker ambulance loop. Pavement joins the road edge,
    // while planting buffers the ward sides and rear service route.
    box(4.48, -7.32, 12.62, 5.12, ground + 0.185, 0.040,
        apron_color, apron_material, textured_ground_metadata, 0.32F);
    box(-5.18, -6.43, 7.66, 6.84, ground + 0.185, 0.045,
        concrete_color, concrete_material, textured_ground_metadata, 0.30F);
    box(0.0, 8.84, 20.62, 1.72, ground + 0.185, 0.040,
        apron_color, apron_material, textured_ground_metadata, 0.32F);
    box(-10.08, 1.55, 1.28, 8.95, ground + 0.185, 0.040,
        grass_color, foliage_material, meadow_ground_metadata);
    box(10.02, 1.40, 1.38, 9.10, ground + 0.185, 0.040,
        grass_color, foliage_material, meadow_ground_metadata);
    for (const double lane_x : {1.08,8.45}) {
        box(lane_x, -7.35, 0.070, 4.64, ground + 0.231, 0.020,
            line_color, concrete_material);
    }
    for (std::uint32_t stripe = 0U; stripe < 5U; ++stripe) {
        box(-5.20, -9.26 + static_cast<double>(stripe) * 0.43,
            5.76, 0.18, ground + 0.233, 0.020,
            line_color, concrete_material);
    }
    box(4.76, -9.32, 6.52, 0.075, ground + 0.232, 0.020,
        medical_red, painted_metal_material);

    constexpr double main_z = 2.76;
    constexpr double main_width = 18.30;
    constexpr double main_depth = 10.10;
    constexpr double front_z = main_z - main_depth * 0.5;
    constexpr double back_z = main_z + main_depth * 0.5;
    const double building_bottom = ground + 0.22;

    // Three-storey ward with a darker tactile plinth, floor bands and corner
    // piers. The slightly projecting stair core breaks the former box-like
    // silhouette and gives the medical cross a legible address.
    box(0.0, main_z, main_width + 0.42, main_depth + 0.42,
        building_bottom, 0.39, plinth_color, tile_material, 0U, 0.34F);
    box(0.0, main_z, main_width, main_depth,
        building_bottom + 0.34, 8.02, wall_color, wall_material, 0U, 0.34F);
    for (const double band_y : {ground + 2.77,ground + 5.20,ground + 7.63}) {
        box(0.0, front_z - 0.064, main_width + 0.16, 0.105,
            band_y, 0.16, accent_color, tile_material, 0U, 0.34F);
        box(0.0, back_z + 0.064, main_width + 0.16, 0.105,
            band_y, 0.16, accent_color, tile_material, 0U, 0.34F);
    }
    for (const double pier_x : {-8.93,8.93}) {
        box(pier_x, front_z - 0.072, 0.28, 0.12,
            building_bottom + 0.39, 7.98, tile_color, tile_material);
        box(pier_x, back_z + 0.072, 0.28, 0.12,
            building_bottom + 0.39, 7.98, tile_color, tile_material);
    }
    for (const double side_x : {-9.20,9.20}) {
        box(side_x, main_z, 0.16, main_depth + 0.12,
            ground + 2.77, 0.16, accent_color, tile_material);
        box(side_x, main_z, 0.16, main_depth + 0.12,
            ground + 5.20, 0.16, accent_color, tile_material);
        box(side_x, main_z, 0.16, main_depth + 0.12,
            ground + 7.63, 0.16, accent_color, tile_material);
    }

    constexpr std::array<double, 8U> front_bays{{
        -6.34,-4.43,-2.52,-0.61,1.30,3.21,5.12,7.03}};
    constexpr std::array<double, 9U> back_bays{{
        -7.62,-5.72,-3.81,-1.91,0.0,1.91,3.81,5.72,7.62}};
    constexpr std::array<double, 5U> side_bays{{-0.72,1.18,3.08,4.98,6.88}};
    for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
        const double sill_y = ground + 1.04 + static_cast<double>(floor) * 2.43;
        for (std::uint32_t bay = 0U; bay < front_bays.size(); ++bay) {
            const double pane_x = front_bays[bay];
            box(pane_x, front_z - 0.078, 1.30, 0.075,
                sill_y, 1.22, glass_color, glass_material,
                healthcare_window_metadata(floor, bay), 0.72F);
            box(pane_x, front_z - 0.122, 0.050, 0.036,
                sill_y - 0.025, 1.27, frame_color, painted_metal_material);
        }
        for (std::uint32_t bay = 0U; bay < back_bays.size(); ++bay) {
            const double pane_x = back_bays[bay];
            box(pane_x, back_z + 0.078, 1.30, 0.075,
                sill_y, 1.22, glass_color, glass_material,
                healthcare_window_metadata(floor, bay + 8U), 0.72F);
            box(pane_x, back_z + 0.122, 0.050, 0.036,
                sill_y - 0.025, 1.27, frame_color, painted_metal_material);
        }
        for (std::uint32_t bay = 0U; bay < side_bays.size(); ++bay) {
            const double pane_z = side_bays[bay];
            box(-9.19, pane_z, 0.075, 1.25,
                sill_y, 1.22, glass_color, glass_material,
                healthcare_window_metadata(floor, bay + 17U), 0.72F);
            box(9.19, pane_z, 0.075, 1.25,
                sill_y, 1.22, glass_color, glass_material,
                healthcare_window_metadata(floor, bay + 22U), 0.72F);
        }
    }

    // Stair core and centered geometric cross. Both bars share one centre;
    // the old horizontal bar was accidentally offset and read as a red dash.
    constexpr double stair_x = -8.08;
    box(stair_x, front_z - 0.28, 2.02, 0.64,
        building_bottom + 0.35, 8.32, tile_color, tile_material, 0U, 0.34F);
    box(stair_x, front_z - 0.615, 0.39, 0.060,
        ground + 5.17, 1.75, medical_red, painted_metal_material);
    box(stair_x, front_z - 0.617, 1.75, 0.060,
        ground + 5.855, 0.39, medical_red, painted_metal_material);
    box(stair_x, front_z - 0.28, 2.22, 0.84,
        ground + 8.91, 0.20, roof_color, roof_material);

    // Public outpatient lobby: curtain glazing, paired automatic doors,
    // canopy, columns, shallow steps and an accessible level approach.
    constexpr double lobby_x = -3.82;
    constexpr double lobby_z = -3.42;
    constexpr double lobby_front = -4.72;
    box(lobby_x, lobby_z, 6.88, 2.60,
        building_bottom + 0.33, 3.54, wall_color, wall_material, 0U, 0.34F);
    box(lobby_x, lobby_front - 0.055, 6.36, 0.075,
        ground + 0.64, 2.46, glass_color, door_glass_material,
        healthcare_window_metadata(0U, 30U), 0.74F);
    for (const double mullion_x : {-6.10,-4.58,-3.82,-3.06,-1.54}) {
        box(mullion_x, lobby_front - 0.101, 0.060, 0.038,
            ground + 0.61, 2.52, frame_color, painted_metal_material);
    }
    box(-4.42, lobby_front - 0.142, 1.08, 0.045,
        ground + 0.64, 2.42, door_color, door_glass_material,
        healthcare_window_metadata(0U, 31U), 0.78F);
    box(-3.22, lobby_front - 0.142, 1.08, 0.045,
        ground + 0.64, 2.42, door_color, door_glass_material,
        healthcare_window_metadata(0U, 32U), 0.78F);
    box(lobby_x, -5.47, 6.54, 1.62,
        ground + 3.23, 0.21, canopy_color, metal_panel_material, 0U, 0.30F);
    box(lobby_x, -6.295, 6.62, 0.11,
        ground + 3.22, 0.30, accent_color, tile_material);
    for (const double column_x : {-6.78,-0.86}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            column_x, -6.02, 0.095, ground + 0.23, 3.00,
            8U, metal_color, painted_metal_material);
    }
    box(lobby_x, -5.02, 5.12, 0.46,
        ground + 0.225, 0.085, concrete_color, concrete_material);
    box(lobby_x, -5.43, 5.46, 0.38,
        ground + 0.205, 0.065, concrete_color, concrete_material);

    // Emergency department and ambulance portico form a separate, wider
    // approach on the right. A red fascia and road markings carry the identity
    // at overview distance without relying on mirrored lettering.
    constexpr double emergency_x = 5.02;
    constexpr double emergency_front = -4.82;
    box(emergency_x, -3.50, 7.15, 2.66,
        building_bottom + 0.33, 3.78, tile_color, tile_material, 0U, 0.34F);
    box(emergency_x, emergency_front - 0.058, 3.72, 0.078,
        ground + 0.62, 2.42, glass_color, door_glass_material,
        healthcare_window_metadata(0U, 33U), 0.76F);
    box(4.37, emergency_front - 0.107, 1.12, 0.042,
        ground + 0.62, 2.39, door_color, door_glass_material,
        healthcare_window_metadata(0U, 34U), 0.78F);
    box(5.67, emergency_front - 0.107, 1.12, 0.042,
        ground + 0.62, 2.39, door_color, door_glass_material,
        healthcare_window_metadata(0U, 35U), 0.78F);
    box(emergency_x, -6.28, 7.42, 2.82,
        ground + 3.47, 0.22, canopy_color, metal_panel_material, 0U, 0.30F);
    box(emergency_x, -7.72, 7.54, 0.12,
        ground + 3.43, 0.36, medical_red, painted_metal_material);
    for (const double column_x : {1.52,8.52}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            column_x, -7.47, 0.11, ground + 0.23, 3.24,
            8U, metal_color, painted_metal_material);
        box(column_x, -7.58, 0.29, 0.055,
            ground + 1.35, 0.11, safety_color, painted_metal_material);
    }
    for (const double bollard_x : {2.42,3.05,6.99,7.62}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            bollard_x, -4.98, 0.09, ground + 0.23, 0.70,
            8U, safety_color, painted_metal_material);
    }

    // Parapets and a deliberately ordered roof plant make the building read
    // as a serviced hospital even from the rear: lift penthouse, paired air
    // handlers, vents and a screened water/oxygen service cluster.
    box(0.0, main_z, main_width + 0.18, main_depth + 0.18,
        ground + 8.58, 0.22, roof_color, roof_material, 0U, 0.32F);
    for (const double edge_x : {-9.12,9.12}) {
        box(edge_x, main_z, 0.20, main_depth + 0.18,
            ground + 8.78, 0.47, canopy_color, concrete_material);
    }
    for (const double edge_z : {front_z - 0.04,back_z + 0.04}) {
        box(0.0, edge_z, main_width + 0.20, 0.20,
            ground + 8.78, 0.47, canopy_color, concrete_material);
    }
    box(0.42, 3.22, 4.18, 2.88,
        ground + 8.80, 1.34, tile_color, metal_panel_material, 0U, 0.30F);
    box(0.42, 3.22, 4.42, 3.12,
        ground + 10.14, 0.16, roof_color, roof_material);
    for (const double unit_x : {-5.42,-3.28,3.85,5.99}) {
        box(unit_x, 4.38, 1.54, 1.12,
            ground + 8.82, 0.72, metal_color, metal_panel_material, 0U, 0.34F);
        box(unit_x, 3.79, 1.06, 0.060,
            ground + 9.02, 0.27, frame_color, painted_metal_material);
    }
    for (const double vent_x : {-5.30,5.86}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            vent_x, 0.44, 0.25, ground + 8.82, 0.83,
            10U, metal_color, painted_metal_material);
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            vent_x, 0.44, 0.34, ground + 9.65, 0.13,
            10U, roof_color, painted_metal_material);
    }

    for (const double tank_z : {4.96,6.02}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            10.05, tank_z, 0.31, ground + 0.23, 1.42,
            10U, oxygen_color, painted_metal_material);
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            10.05, tank_z, 0.36, ground + 1.65, 0.14,
            10U, accent_color, painted_metal_material);
    }
    for (const double post_x : {-7.90,-5.52,-3.14,-0.76,1.62,4.00,6.38,8.76}) {
        box(post_x, 9.54, 0.065, 0.065,
            ground + 0.22, 1.05, metal_color, painted_metal_material);
    }
    for (const double rail_y : {ground + 0.56,ground + 1.05}) {
        box(0.43, 9.54, 16.75, 0.052,
            rail_y, 0.052, metal_color, painted_metal_material);
    }

    // Three shaped trees, low shrubs and one waiting bench soften the clinical
    // mass while keeping both vehicle and pedestrian sight-lines clear.
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        -9.80, -1.05, ground + 0.22, 0.73, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        -9.68, 6.62, ground + 0.22, 0.78, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
        9.72, -2.04, ground + 0.22, 0.67, wood_color,
        foliage_dark, foliage_light, wood_material, foliage_material);
    for (const double shrub_x : {-8.62,-7.76,-0.22,0.52}) {
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            shrub_x, -3.62, 0.25, ground + 0.22, 0.43,
            8U, foliage_light, foliage_material);
    }
    box(-7.38, -5.05, 1.62, 0.34,
        ground + 0.66, 0.14, wood_color, wood_material);
    box(-7.38, -5.21, 1.62, 0.12,
        ground + 0.80, 0.62, wood_color, wood_material);
    for (const double leg_x : {-7.96,-6.80}) {
        box(leg_x, -5.05, 0.10, 0.26,
            ground + 0.23, 0.43, frame_color, painted_metal_material);
    }
}

#if METROPLEX_CIVIC_REFERENCE_BATCH
#include "engine/graphics/reference_batch/civic_police_small.h"
#include "engine/graphics/reference_batch/civic_site.h"
#include "engine/graphics/reference_batch/civic_fire_stations.h"
#include "engine/graphics/reference_batch/civic_police_sites.h"
#include "engine/graphics/reference_batch/civic_healthcare_sites.h"
#include "engine/graphics/reference_batch/civic_education_sites.h"

void append_civic_site(RoadRenderMesh& mesh,const civic::CivicFacility& facility,
    double ground,bool preview,bool placement_valid) {
    using Service=civic::CivicServiceType;
    using Size=civic::CivicFacilityArchetype;
    // The historic civic site frontage is local -Z. Stored and manually
    // specified facility rotations retain the direction of their entrance.
    const batch_civic::Site site{mesh,facility,ground,preview,placement_valid};
    const bool small=facility.archetype==Size::Small;
    const bool major=facility.archetype==Size::Major;
    using namespace batch_civic;
    switch (facility.service) {
    case Service::Fire:
        if (small) fire_substation(site);
        else if (major) fire_headquarters(site);
        else fire_station(site);
        break;
    case Service::Police:
        if (small) police_box(site);
        else if (major) police_headquarters(site);
        else police_station(site);
        if (!small) append_station_patrol(mesh,facility,ground,preview,placement_valid);
        break;
    case Service::Healthcare:
        if (small) clinic(site);
        else if (major) major_hospital(site);
        else hospital(site);
        break;
    case Service::Education:
        if (small) nursery(site);
        else if (major) secondary_school(site);
        else elementary_school(site);
        break;
    }
}
#else
#include METROPLEX_CIVIC_DETAILS
#endif


} // namespace

RoadRenderMesh build_civic_facility_mesh(const civic::CivicFacility& facility,
    const terrain::TerrainHeightfield* terrain, bool preview,
    bool placement_valid) {
    RoadRenderMesh mesh;
    const auto [width, depth] = dimensions(facility.service, facility.archetype);
    const auto grounding = sample_facility_grounding(terrain, facility.x,
        facility.z, facility.rotation, width, depth);
    const double ground = grounding.placement_height;
    const auto paving = tint({0.42F, 0.45F, 0.43F, 1.0F}, preview, placement_valid);

    // Recess the skirt slightly under the site slab.  Its top overlaps the
    // slab by two centimetres, while its bottom reaches below the lowest
    // sampled terrain point.  On flat ground only the normal slab edge is
    // visible; on a slope the exposed side reads as a concrete foundation.
    const auto foundation = tint({0.39F, 0.40F, 0.38F, 1.0F},
        preview, placement_valid);
    constexpr double foundation_top_offset = 0.06;
    append_authored_box(mesh, facility.x, facility.z, facility.rotation,
        0.0, 0.0, width - 0.12, depth - 0.12,
        grounding.foundation_bottom,
        ground + foundation_top_offset - grounding.foundation_bottom,
        foundation, authored_material_flags(0.03F, 0.94F, 0.0F,
            texture_wall_mortar_light), 0U, 0.30F);

    const auto pavement_first = mesh.vertices.size();
    append_box(mesh, facility.x, facility.z, facility.rotation, 0.0, 0.0,
        width, depth, ground + 0.04, 0.14, paving);
#if METROPLEX_CIVIC_REFERENCE_BATCH
    for (auto i=pavement_first; i<mesh.vertices.size(); ++i)
        assign_building_surface_image(mesh.vertices[i],surface_asphalt);
    append_civic_site(mesh,facility,ground,preview,placement_valid);
    fill_building_surface_images(mesh);
#else
    (void)pavement_first;
    if (append_japanese_civic(mesh,facility,ground,preview,placement_valid)) {
        if (facility.service == civic::CivicServiceType::Police && facility.archetype != civic::CivicFacilityArchetype::Small)
            append_station_patrol(mesh,facility,ground,preview,placement_valid);
        mesh.structural_values.resize(mesh.vertices.size(),0U);
        return mesh;
    }
    const auto body = tint({0.58F, 0.63F, 0.66F, 1.0F}, preview, placement_valid);
    const auto roof = tint({0.27F, 0.31F, 0.34F, 1.0F}, preview, placement_valid);
    const auto glass = tint({0.25F, 0.54F, 0.63F, 1.0F}, preview, placement_valid);
    const auto green = tint({0.28F, 0.48F, 0.30F, 1.0F}, preview, placement_valid);
    const auto white = tint({0.88F, 0.88F, 0.82F, 1.0F}, preview, placement_valid);
    const auto red = tint({0.78F, 0.22F, 0.16F, 1.0F}, preview, placement_valid);
    const auto blue = tint({0.20F, 0.35F, 0.62F, 1.0F}, preview, placement_valid);
    const auto yellow = tint({0.82F, 0.64F, 0.20F, 1.0F}, preview, placement_valid);
    if (facility.service == civic::CivicServiceType::Fire) {
        append_fire_station(mesh, facility, ground, preview, placement_valid);
    } else if (facility.service == civic::CivicServiceType::Police) {
        append_police_station(mesh, facility, ground, preview, placement_valid);
    } else if (facility.service == civic::CivicServiceType::Healthcare) {
        append_healthcare_facility(mesh, facility, ground, preview, placement_valid);
    } else if (facility.service == civic::CivicServiceType::Education) {
        // A compact urban Japanese elementary school.  The campus remains
        // inside the authoritative 24 x 18 m footprint, but is composed as a
        // real place: three-storey classroom wing, stair core, separate
        // gabled gym, genkan, clock, yard, gate and deliberately sparse site
        // furniture.  No text is used, so rotation can never mirror signage.
        const auto wall_color = tint({0.93F,0.91F,0.84F,1.0F}, preview, placement_valid);
        const auto trim_color = tint({0.74F,0.76F,0.72F,1.0F}, preview, placement_valid);
        const auto tile_color = tint({0.84F,0.79F,0.68F,1.0F}, preview, placement_valid);
        const auto brick_color = tint({0.42F,0.31F,0.24F,1.0F}, preview, placement_valid);
        const auto slate_color = tint({0.20F,0.25F,0.27F,1.0F}, preview, placement_valid);
        const auto frame_color = tint({0.27F,0.32F,0.33F,1.0F}, preview, placement_valid);
        const auto window_color = tint({0.72F,0.82F,0.86F,1.0F}, preview, placement_valid);
        const auto door_color = tint({0.46F,0.61F,0.65F,1.0F}, preview, placement_valid);
        const auto earth_color = tint({0.62F,0.43F,0.27F,1.0F}, preview, placement_valid);
        const auto grass_color = tint({0.27F,0.40F,0.22F,1.0F}, preview, placement_valid);
        const auto line_color = tint({0.90F,0.89F,0.80F,1.0F}, preview, placement_valid);
        const auto metal_color = tint({0.36F,0.40F,0.40F,1.0F}, preview, placement_valid);
        const auto galvanized_color = tint({0.55F,0.59F,0.58F,1.0F}, preview, placement_valid);
        const auto wood_color = tint({0.34F,0.23F,0.15F,1.0F}, preview, placement_valid);
        const auto foliage_dark = tint({0.18F,0.33F,0.16F,1.0F}, preview, placement_valid);
        const auto foliage_light = tint({0.28F,0.46F,0.22F,1.0F}, preview, placement_valid);
        const auto flag_color = tint({0.15F,0.34F,0.48F,1.0F}, preview, placement_valid);

        const auto wall_material = authored_material_flags(
            0.04F, 0.84F, 0.0F, texture_wall_mortar_light);
        const auto tiled_wall_material = authored_material_flags(
            0.05F, 0.78F, 0.0F, texture_wall_microtile_warm);
        const auto flat_roof_material = authored_material_flags(
            0.09F, 0.82F, 0.0F, texture_roof_waterproof_concrete);
        const auto metal_roof_material = authored_material_flags(
            0.24F, 0.56F, 0.0F, texture_roof_metal_faded);
        const auto glass_material = authored_material_flags(
            0.50F, 0.22F, 0.16F, texture_window_dark);
        const auto door_glass_material = authored_material_flags(
            0.42F, 0.28F, 0.07F, texture_window_dark);
        const auto masonry_material = authored_material_flags(0.03F, 0.92F);
        const auto painted_metal_material = authored_material_flags(0.25F, 0.52F);
        const auto ground_material = authored_material_flags(
            0.01F, 0.98F, 0.0F, texture_ground_compacted_earth);
        const auto foliage_material = authored_material_flags(0.01F, 0.96F);
        const auto wood_material = authored_material_flags(0.02F, 0.88F);
        constexpr auto textured_ground_metadata =
            parcel_ground_material_marker | parcel_ground_edge_wear_marker;
        constexpr auto meadow_ground_metadata =
            textured_ground_metadata | 41U;

        const auto box = [&](double local_x, double local_z, double part_width,
            double part_depth, double bottom, double height, Color color,
            std::uint32_t material, std::uint32_t metadata = 0U,
            float texture_scale = 1.0F) {
            append_authored_box(mesh, facility.x, facility.z, facility.rotation,
                local_x, local_z, part_width, part_depth, bottom, height,
                color, material, metadata, texture_scale);
        };

        // Site surfaces.  The clay court and paver walk make the footprint read
        // as a campus rather than a building dropped onto a concrete rectangle.
        box(-6.68, -5.48, 7.35, 5.45, ground + 0.185, 0.035,
            earth_color, ground_material, textured_ground_metadata, 0.32F);
        box(-0.62, -4.72, 2.25, 7.15, ground + 0.185, 0.040,
            trim_color, masonry_material);
        box(3.05, -5.25, 4.70, 5.85, ground + 0.185, 0.036,
            grass_color, foliage_material, meadow_ground_metadata);
        box(-10.78, 0.15, 0.65, 16.55, ground + 0.185, 0.038,
            grass_color, foliage_material, meadow_ground_metadata);
        box(2.65, 7.18, 17.0, 1.75, ground + 0.185, 0.038,
            grass_color, foliage_material, meadow_ground_metadata);

        // Main reinforced-concrete classroom wing and its tiled stair core.
        constexpr double classroom_x = -2.40;
        constexpr double classroom_z = 2.65;
        constexpr double classroom_width = 16.40;
        constexpr double classroom_depth = 5.70;
        constexpr double classroom_front = -0.20;
        constexpr double classroom_back = 5.50;
        constexpr double building_bottom_offset = 0.22;
        const double building_bottom = ground + building_bottom_offset;
        box(classroom_x, classroom_z, classroom_width + 0.22,
            classroom_depth + 0.22, building_bottom, 0.34,
            brick_color, tiled_wall_material, 0U, 0.34F);
        box(classroom_x, classroom_z, classroom_width, classroom_depth,
            building_bottom + 0.30, 8.02, wall_color, wall_material, 0U, 0.34F);

        // Projecting floor bands and corner piers provide believable scale and
        // keep the long elevation from becoming another featureless slab.
        for (const double level : {ground + 3.18, ground + 5.88}) {
            box(classroom_x, classroom_front - 0.055, classroom_width + 0.18,
                0.13, level, 0.16, trim_color, masonry_material);
            box(classroom_x, classroom_back + 0.055, classroom_width + 0.18,
                0.13, level, 0.16, trim_color, masonry_material);
        }
        for (const double pier_x : {-10.47, 4.30}) {
            box(pier_x, classroom_front - 0.055, 0.28, 0.16,
                building_bottom + 0.34, 7.74, trim_color, masonry_material);
            box(pier_x, classroom_back + 0.055, 0.28, 0.16,
                building_bottom + 0.34, 7.74, trim_color, masonry_material);
        }

        // Individual classroom bays: dark photographic glazing, a central
        // mullion and continuous sills.  One ground-floor bay is intentionally
        // replaced by the genkan below.
        constexpr std::array<double, 5U> classroom_bays{{-9.00,-6.20,-3.40,-0.60,2.20}};
        for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
            const double window_bottom = ground + 1.05 + floor * 2.70;
            for (std::uint32_t bay = 0U; bay < classroom_bays.size(); ++bay) {
                if (floor == 0U && bay == 3U) continue;
                const auto metadata = school_window_metadata(floor, bay);
                box(classroom_bays[bay], classroom_front - 0.055, 1.72, 0.075,
                    window_bottom, 1.30, window_color, glass_material,
                    metadata, 0.58F);
                box(classroom_bays[bay], classroom_front - 0.101, 0.055, 0.045,
                    window_bottom - 0.02, 1.34, frame_color,
                    painted_metal_material);
                box(classroom_bays[bay], classroom_back + 0.055, 1.72, 0.075,
                    window_bottom, 1.30, window_color, glass_material,
                    school_window_metadata(floor, bay + 5U), 0.58F);
                box(classroom_bays[bay], classroom_back + 0.101, 0.055, 0.045,
                    window_bottom - 0.02, 1.34, frame_color,
                    painted_metal_material);
            }
            box(-3.40, classroom_front - 0.106, 13.55, 0.10,
                window_bottom - 0.14, 0.10, trim_color, masonry_material);
            box(-3.40, classroom_back + 0.106, 13.55, 0.10,
                window_bottom - 0.14, 0.10, trim_color, masonry_material);
        }
        for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
            const double window_bottom = ground + 1.05 + floor * 2.70;
            for (std::uint32_t side_bay = 0U; side_bay < 2U; ++side_bay) {
                const double side_z = 1.40 + static_cast<double>(side_bay) * 2.45;
                box(-10.635, side_z, 0.075, 1.48, window_bottom, 1.30,
                    window_color, glass_material,
                    school_window_metadata(floor, side_bay + 10U), 0.58F);
                box(-10.681, side_z, 0.045, 0.055, window_bottom - 0.02,
                    1.34, frame_color, painted_metal_material);
            }
        }

        // Stair core, flat roof, parapet, solar array and equipment.  These are
        // deliberately visible from the normal isometric camera instead of
        // leaving an empty grey roof plane.
        box(4.62, 2.78, 2.15, 5.18, building_bottom + 0.30, 8.43,
            tile_color, tiled_wall_material, 0U, 0.34F);
        for (std::uint32_t floor = 0U; floor < 3U; ++floor) {
            box(4.62, 0.155, 0.68, 0.075, ground + 1.10 + floor * 2.70,
                1.18, window_color, glass_material,
                school_window_metadata(floor, 14U), 0.60F);
        }
        box(classroom_x, classroom_z, classroom_width - 0.35,
            classroom_depth - 0.35, ground + 8.56, 0.10,
            slate_color, flat_roof_material, 0U, 0.30F);
        box(classroom_x, classroom_front + 0.05, classroom_width + 0.18,
            0.18, ground + 8.54, 0.42, trim_color, wall_material, 0U, 0.34F);
        box(classroom_x, classroom_back - 0.05, classroom_width + 0.18,
            0.18, ground + 8.54, 0.42, trim_color, wall_material, 0U, 0.34F);
        box(-10.51, classroom_z, 0.18, classroom_depth - 0.10,
            ground + 8.54, 0.42, trim_color, wall_material, 0U, 0.34F);
        box(5.71, classroom_z, 0.18, classroom_depth - 0.10,
            ground + 8.54, 0.42, trim_color, wall_material, 0U, 0.34F);
        box(4.62, 2.78, 2.35, 5.38, ground + 8.95, 0.13,
            slate_color, flat_roof_material, 0U, 0.30F);
        for (const double panel_x : {-8.15,-5.45,-2.75,-0.05}) {
            box(panel_x, 2.15, 2.10, 1.05, ground + 8.68, 0.10,
                slate_color, painted_metal_material);
            box(panel_x, 2.15, 0.045, 1.08, ground + 8.785, 0.035,
                galvanized_color, painted_metal_material);
        }
        for (const double unit_x : {-7.85,-5.55}) {
            box(unit_x, 4.34, 1.20, 0.78, ground + 8.68, 0.62,
                trim_color, painted_metal_material);
            box(unit_x, 3.925, 0.82, 0.055, ground + 8.85, 0.25,
                frame_color, painted_metal_material);
        }
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            1.65, 4.10, 0.52, ground + 8.68, 0.78, 10U,
            galvanized_color, painted_metal_material);

        // Recessed genkan with real double doors, canopy, columns and steps.
        constexpr double entrance_x = -0.60;
        box(entrance_x, classroom_front - 0.085, 3.45, 0.12,
            ground + 0.46, 2.48, slate_color, masonry_material);
        box(-2.16, -0.48, 0.34, 0.72, building_bottom, 2.92,
            trim_color, wall_material, 0U, 0.34F);
        box(0.96, -0.48, 0.34, 0.72, building_bottom, 2.92,
            trim_color, wall_material, 0U, 0.34F);
        box(entrance_x, -0.48, 3.46, 0.72, ground + 2.77, 0.37,
            trim_color, wall_material, 0U, 0.34F);
        box(-1.20, -0.325, 1.04, 0.075, ground + 0.48, 2.20,
            door_color, door_glass_material, school_window_metadata(0U, 15U), 0.78F);
        box(0.00, -0.325, 1.04, 0.075, ground + 0.48, 2.20,
            door_color, door_glass_material, school_window_metadata(0U, 1U), 0.78F);
        box(entrance_x, -0.376, 0.075, 0.045, ground + 0.44, 2.28,
            frame_color, painted_metal_material);
        box(entrance_x, -1.23, 4.25, 1.76, ground + 2.86, 0.17,
            slate_color, metal_roof_material, 0U, 0.32F);
        for (const double column_x : {-2.36,1.16}) {
            append_authored_cylinder(mesh, facility.x, facility.z,
                facility.rotation, column_x, -1.63, 0.09,
                ground + 0.24, 2.62, 8U, galvanized_color,
                painted_metal_material);
        }
        box(entrance_x, -1.54, 3.20, 0.34, ground + 0.21, 0.11,
            trim_color, masonry_material);
        box(entrance_x, -1.88, 3.52, 0.36, ground + 0.19, 0.09,
            trim_color, masonry_material);
        box(entrance_x, -2.23, 3.86, 0.36, ground + 0.17, 0.07,
            trim_color, masonry_material);

        // A geometric clock is readable from the road and can never be
        // backwards.  Separate rim/face depths avoid z-fighting.
        append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
            entrance_x, classroom_front - 0.115, ground + 7.35, 0.62,
            16U, slate_color, painted_metal_material);
        append_facade_disc(mesh, facility.x, facility.z, facility.rotation,
            entrance_x, classroom_front - 0.132, ground + 7.35, 0.48,
            16U, line_color, masonry_material);
        box(entrance_x, classroom_front - 0.153, 0.055, 0.032,
            ground + 7.34, 0.30, slate_color, painted_metal_material);
        box(entrance_x + 0.15, classroom_front - 0.154, 0.31, 0.032,
            ground + 7.34, 0.055, slate_color, painted_metal_material);

        // Separate gymnasium with a shallow metal gable, high-level glazing,
        // buttresses and double service doors.
        constexpr double gym_x = 8.55;
        constexpr double gym_z = 1.35;
        constexpr double gym_width = 5.25;
        constexpr double gym_depth = 9.10;
        constexpr double gym_front = -3.20;
        box(gym_x, gym_z, gym_width + 0.18, gym_depth + 0.18,
            building_bottom, 0.35, brick_color, tiled_wall_material, 0U, 0.34F);
        box(gym_x, gym_z, gym_width, gym_depth, building_bottom + 0.31,
            5.02, tile_color, tiled_wall_material, 0U, 0.34F);
        for (const double buttress_x : {6.08,11.02}) {
            for (const double buttress_z : {-2.62,5.32}) {
                box(buttress_x, buttress_z, 0.28, 0.42,
                    building_bottom + 0.32, 4.92, trim_color, wall_material);
            }
        }
        append_gabled_roof(mesh, facility.x, facility.z, facility.rotation,
            gym_x, gym_z, 5.82, 9.62, ground + 5.57, ground + 7.12,
            slate_color, metal_roof_material);
        box(5.69, gym_z, 0.18, 9.68, ground + 5.45, 0.19,
            slate_color, metal_roof_material);
        box(11.41, gym_z, 0.18, 9.68, ground + 5.45, 0.19,
            slate_color, metal_roof_material);
        for (std::uint32_t bay = 0U; bay < 3U; ++bay) {
            const double pane_x = 7.12 + static_cast<double>(bay) * 1.43;
            box(pane_x, gym_front - 0.055, 0.92, 0.075,
                ground + 3.62, 1.05, window_color, glass_material,
                school_window_metadata(1U, bay + 7U), 0.70F);
            box(pane_x, gym_front - 0.102, 0.050, 0.040,
                ground + 3.60, 1.09, frame_color, painted_metal_material);
        }
        for (const double side_x : {5.89,11.21}) {
            for (std::uint32_t bay = 0U; bay < 3U; ++bay) {
                const double pane_z = -1.25 + static_cast<double>(bay) * 2.55;
                box(side_x, pane_z, 0.075, 1.38, ground + 3.62, 1.05,
                    window_color, glass_material,
                    school_window_metadata(1U, bay + (side_x < gym_x ? 0U : 3U)),
                    0.70F);
            }
        }
        box(8.00, gym_front - 0.060, 0.95, 0.085,
            ground + 0.45, 2.35, slate_color, painted_metal_material);
        box(9.10, gym_front - 0.060, 0.95, 0.085,
            ground + 0.45, 2.35, slate_color, painted_metal_material);
        box(8.55, gym_front - 0.108, 0.065, 0.040,
            ground + 0.43, 2.39, galvanized_color, painted_metal_material);
        for (const double drain_x : {5.93,11.17}) {
            append_authored_cylinder(mesh, facility.x, facility.z,
                facility.rotation, drain_x, -2.91, 0.055,
                ground + 0.30, 5.05, 8U, galvanized_color,
                painted_metal_material);
        }

        // Court markings and one correctly scaled goal are enough to identify
        // the yard without turning it into a pile of unrelated props.
        box(-10.18, -5.48, 0.055, 4.78, ground + 0.224, 0.022,
            line_color, masonry_material);
        box(-3.18, -5.48, 0.055, 4.78, ground + 0.224, 0.022,
            line_color, masonry_material);
        box(-6.68, -8.02, 7.05, 0.055, ground + 0.224, 0.022,
            line_color, masonry_material);
        box(-6.68, -2.94, 7.05, 0.055, ground + 0.224, 0.022,
            line_color, masonry_material);
        box(-6.68, -5.48, 0.055, 4.78, ground + 0.224, 0.022,
            line_color, masonry_material);
        for (const double goal_x : {-8.33,-5.03}) {
            box(goal_x, -2.73, 0.075, 0.075, ground + 0.23, 1.55,
                galvanized_color, painted_metal_material);
        }
        box(-6.68, -2.73, 3.38, 0.075, ground + 1.70, 0.075,
            galvanized_color, painted_metal_material);

        // A restrained perimeter fence protects the road edge and court. It is
        // intentionally absent beside the entrance path so players see a usable
        // gate, not an impenetrable decorative barrier.
        for (const double post_x : {-10.35,-8.55,-6.75,-4.95,-3.15}) {
            box(post_x, -8.31, 0.075, 0.075, ground + 0.22, 1.18,
                metal_color, painted_metal_material);
        }
        for (const double rail_y : {ground + 0.58,ground + 1.17}) {
            box(-6.75, -8.31, 7.28, 0.055, rail_y, 0.055,
                metal_color, painted_metal_material);
        }
        for (const double post_z : {-7.95,-6.20,-4.45,-2.70}) {
            box(-10.40, post_z, 0.075, 0.075, ground + 0.22, 1.18,
                metal_color, painted_metal_material);
        }
        for (const double rail_y : {ground + 0.58,ground + 1.17}) {
            box(-10.40, -5.33, 0.055, 5.28, rail_y, 0.055,
                metal_color, painted_metal_material);
        }

        // Entrance gate, abstract crest plaque and a single flag pole form a
        // clear address on the street without any mirrored text mesh.
        for (const double gate_x : {-2.03,0.79}) {
            box(gate_x, -8.22, 0.34, 0.34, ground + 0.20, 1.43,
                brick_color, tiled_wall_material, 0U, 0.34F);
            box(gate_x, -8.22, 0.40, 0.40, ground + 1.63, 0.10,
                trim_color, masonry_material);
        }
        box(0.79, -8.405, 0.23, 0.045, ground + 0.73, 0.48,
            flag_color, painted_metal_material);
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            3.68, -5.72, 0.065, ground + 0.22, 5.82, 10U,
            galvanized_color, painted_metal_material);
        append_authored_cylinder(mesh, facility.x, facility.z, facility.rotation,
            3.68, -5.72, 0.11, ground + 6.04, 0.18, 10U,
            galvanized_color, painted_metal_material);
        box(4.14, -5.72, 0.82, 0.045, ground + 5.50, 0.48,
            flag_color, painted_metal_material);

        // Two shaped trees, low shrubs and one bench finish the forecourt. The
        // low count is deliberate after the former prop-density problems.
        append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
            -9.70, 7.18, ground + 0.21, 0.88, wood_color,
            foliage_dark, foliage_light, wood_material, foliage_material);
        append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
            3.10, 7.18, ground + 0.21, 0.82, wood_color,
            foliage_dark, foliage_light, wood_material, foliage_material);
        append_low_poly_tree(mesh, facility.x, facility.z, facility.rotation,
            4.72, -7.12, ground + 0.21, 0.78, wood_color,
            foliage_dark, foliage_light, wood_material, foliage_material);
        append_authored_cylinder(mesh, facility.x, facility.z,
            facility.rotation, 5.02, -4.02, 0.34, ground + 0.21,
            0.48, 8U, foliage_dark, foliage_material);
        box(2.15, -3.56, 1.55, 0.30, ground + 0.67, 0.13,
            wood_color, wood_material);
        for (const double leg_x : {1.57,2.73}) {
            box(leg_x, -3.56, 0.10, 0.25, ground + 0.23, 0.44,
                metal_color, painted_metal_material);
        }
    }
    if(facility.service==civic::CivicServiceType::Police && facility.archetype != civic::CivicFacilityArchetype::Small)
        append_station_patrol(mesh,facility,ground,preview,placement_valid);
#endif
    mesh.structural_values.resize(mesh.vertices.size(),0U);
    return mesh;
}

RoadRenderMesh build_civic_facility_preview_mesh(civic::CivicServiceType service,
    civic::CivicFacilityArchetype archetype, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain, bool placement_valid) {
    civic::CivicFacility preview{};
    preview.id = 1U;
    preview.service = service;
    preview.archetype = archetype;
    preview.x = x;
    preview.z = z;
    preview.rotation = rotation;
    return build_civic_facility_mesh(preview, terrain, true, placement_valid);
}

} // namespace metroplex::graphics
