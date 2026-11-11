#include "engine/graphics/utility_facility_render.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/utility_authored_details.h"

#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace metroplex::graphics {
namespace {

using Color = std::array<float, 4>;
using Point = std::array<double, 3>;

constexpr std::uint32_t authored_material_marker = 0x80000000U;
constexpr std::uint32_t texture_asphalt = 1U;
constexpr std::uint32_t texture_concrete = 3U;
constexpr std::uint32_t texture_window_dark = 19U;
constexpr std::uint32_t texture_roof_metal = 31U;
constexpr std::uint32_t texture_wall_mortar = 34U;
constexpr std::uint32_t texture_wall_corrugated = 38U;
constexpr std::uint32_t texture_ground_earth = 40U;
constexpr std::uint32_t texture_ground_weedy = 41U;
constexpr std::uint32_t texture_ground_gravel = 42U;

struct Material {
    Color color{};
    std::uint32_t flags = 0U;
    std::uint32_t texture_id = 0U;
    float uv_scale = 0.22F;
};

struct FacilityMaterials {
    Material yard;
    Material concrete;
    Material asphalt;
    Material steel;
    Material roof;
    Material wall_metal;
    Material body;
    Material window;
    Material pipe;
    Material water;
    Material soil;
    Material soil_cap;
    Material warning;
    Material safety_red;
    Material white;
};

struct FacilityGrounding {
    double placement_height = 0.0;
    double foundation_bottom = -0.08;
};

constexpr double maximum_safe_terrain_height = 1'000'000.0;

FacilityGrounding conservative_grounding_limit() noexcept {
    return {maximum_safe_terrain_height,
        -maximum_safe_terrain_height - 0.08};
}

// Utility campuses cover up to 48 x 44 metres.  Sampling only their centre
// lets a legal two-metre slope cut through one side and leaves the other side
// visibly airborne.  A render-height cell is bilinear, so the extrema of all
// four lattice vertices of every cell touched by the rotated footprint are a
// conservative bound even for a one-sample edited spike or pit.  The minimum
// feeds a simple buried plinth that closes the downhill gap.
FacilityGrounding sample_facility_grounding(
    const terrain::TerrainHeightfield* terrain,
    double x, double z, double rotation, double width, double depth) noexcept {
    if (terrain == nullptr) return {};
    // Large power campuses can exceed the terrain walker's per-call lattice
    // limit. Partition in local coordinates; each tile retains the exact
    // conservative lattice sampling rule, including its edge padding.
    const int divisions = std::max(width, depth) > 200.0 ? 2 : 1;
    double minimum = maximum_safe_terrain_height;
    double maximum = -maximum_safe_terrain_height;
    const double c = std::cos(rotation), s = std::sin(rotation);
    for (int iz = 0; iz < divisions; ++iz) for (int ix = 0; ix < divisions; ++ix) {
        const double lx = width * ((ix + .5) / divisions - .5);
        const double lz = depth * ((iz + .5) / divisions - .5);
        const auto extrema = terrain::sample_footprint_render_height_extrema(*terrain,
            {x + lx*c - lz*s, z + lx*s + lz*c,
                width / divisions, depth / divisions, rotation});
        if (!extrema) return conservative_grounding_limit();
        minimum = std::min(minimum, extrema->minimum);
        maximum = std::max(maximum, extrema->maximum);
    }
    return {maximum, minimum - 0.08};
}

std::uint32_t material_flags(float reflectivity, float roughness,
    float emission = 0.0F, std::uint32_t texture = 0U) noexcept {
    const auto encode = [](float value) noexcept {
        return static_cast<std::uint32_t>(std::lround(
            std::clamp(value, 0.0F, 1.0F) * 255.0F));
    };
    return authored_material_marker | encode(reflectivity) |
        (encode(roughness) << 8U) | (encode(emission) << 16U) |
        ((texture & 0x7fU) << 24U);
}

Color preview_color(Color color, bool preview, bool valid) noexcept {
    if (!valid) {
        color[0] = std::max(color[0], 0.92F);
        color[1] *= 0.22F;
        color[2] *= 0.22F;
    }
    if (preview) color[3] = valid ? 0.48F : 0.58F;
    return color;
}

Material make_material(Color color, float reflectivity, float roughness,
    float emission, std::uint32_t texture, bool preview, bool valid) {
    if (texture > 127U) color = {0.95F,0.95F,0.95F,color[3]};
    return {preview_color(color, preview, valid),
        material_flags(reflectivity, roughness, emission, texture <= 127U ? texture : 0U),
        texture > 127U ? texture : 0U, texture > 127U ?
            (texture == 1376U ? 1.0F/2.4F : texture == 1389U ? .5F :
             (texture == 1374U || texture == 1375U || texture == 1377U || texture == 1378U || texture == 1384U || texture == 1387U) ? .25F : 1.0F/3.0F) : .22F};
}

void append_vertex(RoadRenderMesh& mesh, double x, double z, double rotation,
    Point point, const Material& material, float u, float v) {
    const auto c = std::cos(rotation);
    const auto s = std::sin(rotation);
    RoadRenderVertex vertex{};
    vertex.position[0] = static_cast<float>(x + point[0] * c - point[2] * s);
    vertex.position[1] = static_cast<float>(point[1]);
    vertex.position[2] = static_cast<float>(z + point[0] * s + point[2] * c);
    std::copy(material.color.begin(), material.color.end(), vertex.color);
    vertex.road_coordinates[0] = u;
    vertex.road_coordinates[1] = v;
    vertex.road_flags = material.flags;
    vertex.authored_texture_id = material.texture_id;
    mesh.vertices.push_back(vertex);
    mesh.structural_values.push_back(0);
}

void append_quad(RoadRenderMesh& mesh, double x, double z, double rotation,
    const std::array<Point, 4>& points, const Material& material,
    float u_extent, float v_extent) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(mesh, x, z, rotation, points[0], material, 0.0F, 0.0F);
    append_vertex(mesh, x, z, rotation, points[1], material, u_extent, 0.0F);
    append_vertex(mesh, x, z, rotation, points[2], material, u_extent, v_extent);
    append_vertex(mesh, x, z, rotation, points[3], material, 0.0F, v_extent);
    mesh.indices.insert(mesh.indices.end(),
        {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

void append_box(RoadRenderMesh& mesh, double x, double z, double rotation,
    double local_x, double local_z, double width, double depth, double bottom,
    double height, const Material& material, double local_rotation = 0.0) {
    if (width <= 0.0 || depth <= 0.0 || height <= 0.0) return;
    const double hw = width * 0.5;
    const double hd = depth * 0.5;
    const auto c = std::cos(local_rotation);
    const auto s = std::sin(local_rotation);
    const auto p = [=](double px, double py, double pz) -> Point {
        const double rx = px * c - pz * s;
        const double rz = px * s + pz * c;
        return {local_x + rx, py, local_z + rz};
    };
    const double top = bottom + height;
    const auto u = static_cast<float>(width * material.uv_scale);
    const auto v = static_cast<float>(height * material.uv_scale);
    const auto depth_uv = static_cast<float>(depth * material.uv_scale);
    append_quad(mesh, x, z, rotation,
        {p(-hw,bottom,-hd), p(hw,bottom,-hd), p(hw,top,-hd), p(-hw,top,-hd)}, material, u, v);
    append_quad(mesh, x, z, rotation,
        {p(hw,bottom,hd), p(-hw,bottom,hd), p(-hw,top,hd), p(hw,top,hd)}, material, u, v);
    append_quad(mesh, x, z, rotation,
        {p(-hw,bottom,hd), p(-hw,bottom,-hd), p(-hw,top,-hd), p(-hw,top,hd)}, material, depth_uv, v);
    append_quad(mesh, x, z, rotation,
        {p(hw,bottom,-hd), p(hw,bottom,hd), p(hw,top,hd), p(hw,top,-hd)}, material, depth_uv, v);
    append_quad(mesh, x, z, rotation,
        {p(-hw,top,-hd), p(hw,top,-hd), p(hw,top,hd), p(-hw,top,hd)}, material, u, depth_uv);
    append_quad(mesh, x, z, rotation,
        {p(-hw,bottom,hd), p(hw,bottom,hd), p(hw,bottom,-hd), p(-hw,bottom,-hd)}, material, u, depth_uv);
}

void append_cylinder(RoadRenderMesh& mesh, double x, double z, double rotation,
    double local_x, double local_z, double radius, double bottom, double height,
    std::uint32_t segments, const Material& material) {
    if (radius <= 0.0 || height <= 0.0) return;
    segments = std::clamp(segments, 6U, 32U);
    constexpr double tau = 6.28318530717958647692;
    if (material.texture_id != 0U) {
        // Duplicate the seam and cap vertices so both surfaces retain metre-based UVs.
        for (std::uint32_t segment = 0; segment < segments; ++segment) {
            const double a=tau*segment/segments, b=tau*(segment+1U)/segments;
            const Point p{local_x+radius*std::cos(a),bottom,local_z+radius*std::sin(a)};
            const Point q{local_x+radius*std::cos(b),bottom,local_z+radius*std::sin(b)};
            const auto u0=static_cast<float>(radius*a*material.uv_scale);
            const auto u1=static_cast<float>(radius*b*material.uv_scale);
            const auto vh=static_cast<float>(height*material.uv_scale);
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            append_vertex(mesh,x,z,rotation,p,material,u0,0);
            append_vertex(mesh,x,z,rotation,{p[0],bottom+height,p[2]},material,u0,vh);
            append_vertex(mesh,x,z,rotation,{q[0],bottom+height,q[2]},material,u1,vh);
            append_vertex(mesh,x,z,rotation,q,material,u1,0);
            mesh.indices.insert(mesh.indices.end(),{base,base+1U,base+2U,base,base+2U,base+3U});
            for (unsigned top=0; top<2; ++top) {
                const auto cap=static_cast<std::uint32_t>(mesh.vertices.size());
                const double y=bottom+(top ? height : 0.0);
                append_vertex(mesh,x,z,rotation,{local_x,y,local_z},material,0,0);
                append_vertex(mesh,x,z,rotation,{p[0],y,p[2]},material,
                    static_cast<float>(radius*std::cos(a)*material.uv_scale),static_cast<float>(radius*std::sin(a)*material.uv_scale));
                append_vertex(mesh,x,z,rotation,{q[0],y,q[2]},material,
                    static_cast<float>(radius*std::cos(b)*material.uv_scale),static_cast<float>(radius*std::sin(b)*material.uv_scale));
                if (top) mesh.indices.insert(mesh.indices.end(),{cap,cap+1U,cap+2U});
                else mesh.indices.insert(mesh.indices.end(),{cap,cap+2U,cap+1U});
            }
        }
        return;
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t level = 0U; level < 2U; ++level) {
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const double angle = tau * static_cast<double>(segment) /
                static_cast<double>(segments);
            append_vertex(mesh, x, z, rotation,
                {local_x + radius * std::cos(angle), bottom + height * level,
                 local_z + radius * std::sin(angle)}, material,
                static_cast<float>(segment) / static_cast<float>(segments),
                static_cast<float>(level));
        }
    }
    append_vertex(mesh, x, z, rotation, {local_x,bottom,local_z}, material, 0.5F, 0.5F);
    append_vertex(mesh, x, z, rotation, {local_x,bottom + height,local_z}, material, 0.5F, 0.5F);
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

void append_cylinder_frustum(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double lower_radius,
    double upper_radius, double bottom, double height, std::uint32_t segments,
    const Material& material, bool cap_bottom = true, bool cap_top = true) {
    if (lower_radius <= 0.0 || upper_radius < 0.0 || height <= 0.0) return;
    segments = std::clamp(segments, 6U, 12U);
    constexpr double tau = 6.28318530717958647692;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t level = 0U; level < 2U; ++level) {
        const double radius = level == 0U ? lower_radius : upper_radius;
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const double angle = tau * static_cast<double>(segment) /
                static_cast<double>(segments);
            append_vertex(mesh, x, z, rotation,
                {local_x + radius * std::cos(angle), bottom + height * level,
                 local_z + radius * std::sin(angle)}, material,
                static_cast<float>(segment) / static_cast<float>(segments),
                static_cast<float>(level));
        }
    }
    for (std::uint32_t segment = 0U; segment < segments; ++segment) {
        const auto next = (segment + 1U) % segments;
        mesh.indices.insert(mesh.indices.end(),
            {base + segment, base + segments + segment, base + segments + next,
             base + segment, base + segments + next, base + next});
    }
    if (cap_bottom) {
        const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
        append_vertex(mesh, x, z, rotation, {local_x,bottom,local_z}, material,
            0.5F, 0.5F);
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const auto next = (segment + 1U) % segments;
            mesh.indices.insert(mesh.indices.end(),
                {center, base + next, base + segment});
        }
    }
    if (cap_top && upper_radius > 0.0) {
        const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
        append_vertex(mesh, x, z, rotation,
            {local_x,bottom + height,local_z}, material, 0.5F, 0.5F);
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const auto next = (segment + 1U) % segments;
            mesh.indices.insert(mesh.indices.end(),
                {center, base + segments + segment, base + segments + next});
        }
    }
}

void append_rectangular_frustum(RoadRenderMesh& mesh, double x, double z,
    double rotation, double local_x, double local_z, double lower_width,
    double lower_depth, double upper_width, double upper_depth, double bottom,
    double height, const Material& side, const Material& top) {
    const double lhw = lower_width * 0.5;
    const double lhd = lower_depth * 0.5;
    const double uhw = upper_width * 0.5;
    const double uhd = upper_depth * 0.5;
    const double upper = bottom + height;
    const auto p = [=](double px, double py, double pz) -> Point {
        return {local_x + px, py, local_z + pz};
    };
    append_quad(mesh, x, z, rotation,
        {p(-lhw,bottom,-lhd),p(lhw,bottom,-lhd),p(uhw,upper,-uhd),p(-uhw,upper,-uhd)},
        side, static_cast<float>(lower_width * 0.20), static_cast<float>(height * 0.35));
    append_quad(mesh, x, z, rotation,
        {p(lhw,bottom,lhd),p(-lhw,bottom,lhd),p(-uhw,upper,uhd),p(uhw,upper,uhd)},
        side, static_cast<float>(lower_width * 0.20), static_cast<float>(height * 0.35));
    append_quad(mesh, x, z, rotation,
        {p(-lhw,bottom,lhd),p(-lhw,bottom,-lhd),p(-uhw,upper,-uhd),p(-uhw,upper,uhd)},
        side, static_cast<float>(lower_depth * 0.20), static_cast<float>(height * 0.35));
    append_quad(mesh, x, z, rotation,
        {p(lhw,bottom,-lhd),p(lhw,bottom,lhd),p(uhw,upper,uhd),p(uhw,upper,-uhd)},
        side, static_cast<float>(lower_depth * 0.20), static_cast<float>(height * 0.35));
    append_quad(mesh, x, z, rotation,
        {p(-uhw,upper,-uhd),p(uhw,upper,-uhd),p(uhw,upper,uhd),p(-uhw,upper,uhd)},
        top, static_cast<float>(upper_width * 0.20),
        static_cast<float>(upper_depth * 0.20));
}

void append_pipe(RoadRenderMesh& mesh, double x, double z, double rotation,
    double ax, double az, double bx, double bz, double y, double diameter,
    const Material& material) {
    const double dx = bx - ax;
    const double dz = bz - az;
    const double length = std::hypot(dx, dz);
    if (length <= 0.01) return;
    const double angle = std::atan2(dz, dx);
    append_box(mesh, x, z, rotation, (ax + bx) * 0.5, (az + bz) * 0.5,
        length, diameter, y - diameter * 0.5, diameter, material, angle);
}

void append_perimeter(RoadRenderMesh& mesh, double x, double z, double rotation,
    double width, double depth, double ground, const Material& material,
    double gate_center = 0.0, double gate_width = 0.0) {
    for (const double rail_y : {ground + 0.48, ground + 1.18}) {
        append_box(mesh, x, z, rotation, 0.0, -depth * 0.5, width, 0.065,
            rail_y, 0.065, material);
        if (gate_width == 0.0)
            append_box(mesh,x,z,rotation,0.0,depth*.5,width,.065,rail_y,.065,material);
        else {
            const double left=gate_center-gate_width*.5, right=gate_center+gate_width*.5;
            append_box(mesh,x,z,rotation,(-width*.5+left)*.5,depth*.5,
                left+width*.5,.065,rail_y,.065,material);
            append_box(mesh,x,z,rotation,(right+width*.5)*.5,depth*.5,
                width*.5-right,.065,rail_y,.065,material);
        }
        append_box(mesh, x, z, rotation, -width * 0.5, 0.0, 0.065, depth,
            rail_y, 0.065, material);
        append_box(mesh, x, z, rotation, width * 0.5, 0.0, 0.065, depth,
            rail_y, 0.065, material);
    }
    const auto append_posts = [&](bool along_x, double span, double fixed) {
        const auto count = std::max(2, static_cast<int>(std::ceil(span / 4.0)));
        for (int index = 0; index <= count; ++index) {
            const double along = -span * 0.5 + span * static_cast<double>(index) /
                static_cast<double>(count);
            if (along_x && fixed>0 && gate_width>0 &&
                std::abs(along-gate_center)<gate_width*.5) continue;
            append_box(mesh, x, z, rotation, along_x ? along : fixed,
                along_x ? fixed : along, 0.10, 0.10, ground + 0.10, 1.34,
                material);
        }
    };
    append_posts(true, width, -depth * 0.5);
    append_posts(true, width, depth * 0.5);
    append_posts(false, depth, -width * 0.5);
    append_posts(false, depth, width * 0.5);
}

void append_ladder(RoadRenderMesh& mesh, double x, double z, double rotation,
    double local_x, double local_z, double bottom, double height, double width,
    const Material& material) {
    append_box(mesh, x, z, rotation, local_x - width * 0.5, local_z,
        0.08, 0.08, bottom, height, material);
    append_box(mesh, x, z, rotation, local_x + width * 0.5, local_z,
        0.08, 0.08, bottom, height, material);
    for (int rung = 1; rung < 8; ++rung) {
        append_box(mesh, x, z, rotation, local_x, local_z, width + 0.10, 0.07,
            bottom + static_cast<double>(rung) * height / 8.0, 0.07, material);
    }
}

void oil_power_mesh(RoadRenderMesh& mesh, double x, double z, double rotation,
    double ground, const FacilityMaterials& m) {
    append_box(mesh, x, z, rotation, 0.0, 0.0, 39.6, 33.6,
        ground + 0.02, 0.10, m.yard);
    // A dark, compact service lane keeps the whole parcel from reading as one
    // featureless black slab.
    append_box(mesh, x, z, rotation, 7.5, 0.0, 4.2, 29.0,
        ground + 0.125, 0.045, m.asphalt);
    append_box(mesh, x, z, rotation, -9.0, -4.0, 18.0, 15.0,
        ground + 0.13, 0.08, m.concrete);
    // Bund walls and four storage tanks make the fuel yard read as a process
    // area rather than four unrelated cylinders.
    for (const double tx : {-12.0, -4.0}) {
        for (const double tz : {-8.0, 0.0}) {
            append_cylinder(mesh, x, z, rotation, tx, tz, 3.25,
                ground + 0.22, 6.8, 12U, m.steel);
            append_cylinder(mesh, x, z, rotation, tx, tz, 3.31,
                ground + 1.55, 0.15, 12U, m.pipe);
            append_cylinder(mesh, x, z, rotation, tx, tz, 3.31,
                ground + 5.80, 0.15, 12U, m.pipe);
            append_cylinder_frustum(mesh, x, z, rotation, tx, tz, 3.10,
                0.50, ground + 7.02, 0.58, 12U, m.roof, false, true);
            append_box(mesh, x, z, rotation, tx, tz - 3.15, 6.8, 0.16,
                ground + 0.22, 0.62, m.concrete);
        }
    }
    append_box(mesh, x, z, rotation, -8.0, -8.0, 16.8, 0.18,
        ground + 0.22, 0.62, m.concrete);
    append_box(mesh, x, z, rotation, -8.0, 3.5, 16.8, 0.18,
        ground + 0.22, 0.62, m.concrete);
    append_pipe(mesh, x, z, rotation, -15.2, -4.0, 3.5, -4.0,
        ground + 4.4, 0.24, m.pipe);
    append_pipe(mesh, x, z, rotation, -15.2, 1.0, 3.5, 1.0,
        ground + 4.8, 0.24, m.pipe);
    append_pipe(mesh, x, z, rotation, 3.5, -4.0, 3.5, 6.0,
        ground + 4.4, 0.24, m.pipe);
    for (const double support_x : {-13.0,-7.0,-1.0,3.5}) {
        append_box(mesh, x, z, rotation, support_x, -1.5, 0.16, 5.4,
            ground + 0.18, 4.28, m.steel);
    }

    append_box(mesh, x, z, rotation, 10.0, 4.0, 12.0, 15.0,
        ground + 0.22, 8.0, m.wall_metal);
    append_box(mesh, x, z, rotation, 10.0, 4.0, 12.5, 15.5,
        ground + 8.22, 0.24, m.roof);
    // Ventilation banks and a raised turbine-hall clerestory break the shed
    // into machinery-scaled bays.
    append_box(mesh, x, z, rotation, 10.0, 4.0, 5.2, 11.0,
        ground + 8.48, 1.15, m.body);
    append_box(mesh, x, z, rotation, 10.0, 4.0, 5.5, 11.3,
        ground + 9.65, 0.18, m.roof);
    for (const double vent_z : {0.0,4.0,8.0}) {
        append_box(mesh, x, z, rotation, 15.72, vent_z, 0.12, 1.25,
            ground + 3.05, 1.35, m.steel);
    }
    for (const double window_x : {7.0, 10.0, 13.0})
        append_box(mesh, x, z, rotation, window_x, -3.58, 1.65, 0.08,
            ground + 2.0, 2.1, m.window);
    append_box(mesh, x, z, rotation, 10.0, -3.66, 3.4, 0.10,
        ground + 0.42, 2.7, m.warning);
    append_cylinder(mesh, x, z, rotation, 14.0, -7.0, 1.18,
        ground + 0.22, 22.0, 12U, m.steel);
    append_cylinder(mesh, x, z, rotation, 14.0, -7.0, 1.22,
        ground + 15.0, 1.15, 12U, m.white);
    append_cylinder(mesh, x, z, rotation, 14.0, -7.0, 1.22,
        ground + 18.0, 1.15, 12U, m.safety_red);
    append_cylinder(mesh, x, z, rotation, 14.0, -7.0, 1.28,
        ground + 22.22, 0.24, 12U, m.steel);
    append_pipe(mesh, x, z, rotation, 10.0, -3.0, 14.0, -7.0,
        ground + 7.1, 0.46, m.pipe);

    // Compact switchyard with three transformer cans, bus bars and a control
    // kiosk.  The repeated large components remain legible from city zoom.
    append_box(mesh, x, z, rotation, 4.0, 11.0, 4.0, 3.2,
        ground + 0.22, 3.4, m.body);
    append_box(mesh, x, z, rotation, 4.0, 11.0, 4.2, 3.4,
        ground + 3.64, 0.18, m.roof);
    for (const double transformer_x : {-4.0,0.0,4.0}) {
        append_box(mesh, x, z, rotation, transformer_x, 11.2, 2.15, 1.75,
            ground + 0.22, 1.55, m.steel);
        append_cylinder(mesh, x, z, rotation, transformer_x - 0.48, 11.2,
            0.10, ground + 1.77, 0.55, 8U, m.pipe);
        append_cylinder(mesh, x, z, rotation, transformer_x + 0.48, 11.2,
            0.10, ground + 1.77, 0.55, 8U, m.pipe);
    }
    append_box(mesh, x, z, rotation, 0.0, 11.2, 11.0, 0.10,
        ground + 2.35, 0.10, m.pipe);
    append_perimeter(mesh, x, z, rotation, 39.8, 33.8, ground, m.steel);
}

void water_tower_mesh(RoadRenderMesh& mesh, double x, double z, double rotation,
    double ground, const FacilityMaterials& m) {
    append_box(mesh, x, z, rotation, 0.0, 0.0, 25.6, 23.6,
        ground + 0.02, 0.10, m.yard);
    append_box(mesh, x, z, rotation, 7.0, -4.8, 4.0, 13.5,
        ground + 0.125, 0.045, m.asphalt);
    append_box(mesh, x, z, rotation, 7.0, 0.0, 6.8, 6.2,
        ground + 0.12, 0.10, m.concrete);
    // Bowl, cylindrical reservoir and shallow conical roof read as a municipal
    // water tower rather than a black cylinder balanced on poles.
    append_cylinder_frustum(mesh, x, z, rotation, 0.0, 0.0, 3.55, 5.15,
        ground + 13.2, 1.75, 12U, m.steel, true, false);
    append_cylinder(mesh, x, z, rotation, 0.0, 0.0, 5.15,
        ground + 14.95, 5.55, 12U, m.steel);
    append_cylinder(mesh, x, z, rotation, 0.0, 0.0, 5.25,
        ground + 16.05, 0.18, 12U, m.pipe);
    append_cylinder(mesh, x, z, rotation, 0.0, 0.0, 5.25,
        ground + 19.35, 0.18, 12U, m.pipe);
    append_cylinder_frustum(mesh, x, z, rotation, 0.0, 0.0, 5.25, 0.65,
        ground + 20.50, 1.25, 12U, m.roof, false, true);
    for (const double lx : {-3.2, 3.2}) {
        for (const double lz : {-3.2, 3.2})
            append_cylinder(mesh, x, z, rotation, lx, lz, 0.34,
                ground + 0.18, 13.15, 8U, m.steel);
    }
    for (const double y : {4.2, 8.0, 11.8}) {
        append_pipe(mesh, x, z, rotation, -3.2, -3.2, 3.2, -3.2,
            ground + y, 0.14, m.pipe);
        append_pipe(mesh, x, z, rotation, -3.2, 3.2, 3.2, 3.2,
            ground + y, 0.14, m.pipe);
        append_pipe(mesh, x, z, rotation, -3.2, -3.2, -3.2, 3.2,
            ground + y, 0.14, m.pipe);
        append_pipe(mesh, x, z, rotation, 3.2, -3.2, 3.2, 3.2,
            ground + y, 0.14, m.pipe);
    }
    // Central riser and an exposed delivery main join the tank to the pump
    // house; valve collars make the connection readable at normal zoom.
    append_cylinder(mesh, x, z, rotation, 0.0, 0.0, 0.42,
        ground + 0.18, 14.0, 10U, m.pipe);
    append_pipe(mesh, x, z, rotation, 0.0, 0.0, 7.0, 0.0,
        ground + 1.25, 0.62, m.pipe);
    for (const double valve_x : {2.0,4.5}) {
        append_cylinder(mesh, x, z, rotation, valve_x, 0.0, 0.42,
            ground + 0.91, 0.16, 10U, m.warning);
    }
    append_box(mesh, x, z, rotation, 7.0, 0.0, 6.0, 5.4,
        ground + 0.22, 4.0, m.body);
    append_box(mesh, x, z, rotation, 7.0, 0.0, 6.2, 5.6,
        ground + 4.24, 0.16, m.roof);
    append_box(mesh, x, z, rotation, 5.7, -2.75, 1.05, 0.08,
        ground + 1.2, 1.55, m.window);
    append_box(mesh, x, z, rotation, 8.3, -2.75, 1.05, 0.08,
        ground + 1.2, 1.55, m.window);
    append_box(mesh, x, z, rotation, 7.0, -2.80, 1.00, 0.08,
        ground + 0.42, 2.25, m.warning);
    append_ladder(mesh, x, z, rotation, 0.0, -5.35,
        ground + 13.3, 7.9, 0.62, m.warning);
    append_perimeter(mesh, x, z, rotation, 25.8, 23.8, ground, m.steel);
}

void sewage_treatment_mesh(RoadRenderMesh& mesh, double x, double z,
    double rotation, double ground, const FacilityMaterials& m) {
    append_box(mesh, x, z, rotation, 0.0, 0.0, 47.6, 43.6,
        ground + 0.02, 0.10, m.yard);
    append_box(mesh, x, z, rotation, 14.0, 0.0, 15.5, 39.0,
        ground + 0.125, 0.045, m.asphalt);
    append_box(mesh, x, z, rotation, -14.0, -13.0, 17.0, 15.0,
        ground + 0.12, 0.08, m.concrete);
    // Four settling basins have a visible water surface and a concrete rim.
    for (const double bx : {-16.0, -6.0}) {
        for (const double bz : {-11.0, -2.0}) {
            append_cylinder(mesh, x, z, rotation, bx, bz, 4.15,
                ground + 0.16, 0.68, 12U, m.concrete);
            append_cylinder(mesh, x, z, rotation, bx, bz, 3.66,
                ground + 0.85, 0.045, 12U, m.water);
            append_pipe(mesh, x, z, rotation, bx - 3.6, bz, bx + 3.6, bz,
                ground + 1.02, 0.16, m.pipe);
            append_cylinder(mesh, x, z, rotation, bx, bz, 0.20,
                ground + 0.89, 0.72, 8U, m.steel);
        }
    }
    // Aeration train: long tanks, transverse walkways and a few process pipes.
    for (const double ax : {0.0, 7.0}) {
        append_box(mesh, x, z, rotation, ax, -8.5, 5.6, 13.0,
            ground + 0.18, 0.72, m.concrete);
        append_box(mesh, x, z, rotation, ax, -8.5, 4.9, 12.3,
            ground + 0.92, 0.045, m.water);
        for (const double diffuser_z : {-12.5,-9.8,-7.1,-4.4}) {
            append_box(mesh, x, z, rotation, ax, diffuser_z, 4.35, 0.08,
                ground + 1.00, 0.08, m.white);
        }
    }
    append_box(mesh, x, z, rotation, 3.5, -1.4, 12.5, 0.50,
        ground + 2.0, 0.14, m.steel);
    append_box(mesh, x, z, rotation, 3.5, -1.4, 0.12, 13.4,
        ground + 2.0, 0.14, m.steel);
    for (const double support_x : {-2.3,1.0,4.5,8.0}) {
        append_box(mesh, x, z, rotation, support_x, -1.4, 0.12, 0.12,
            ground + 0.20, 1.82, m.steel);
    }
    append_pipe(mesh, x, z, rotation, -11.0, -6.0, 0.0, -6.0,
        ground + 1.45, 0.22, m.pipe);
    append_pipe(mesh, x, z, rotation, 7.0, -6.0, 13.5, -1.5,
        ground + 1.45, 0.22, m.pipe);
    append_box(mesh, x, z, rotation, 14.0, 0.0, 12.0, 20.0,
        ground + 0.22, 8.0, m.body);
    append_box(mesh, x, z, rotation, 14.0, 0.0, 12.4, 20.4,
        ground + 8.24, 0.20, m.roof);
    for (const double wx : {11.0, 14.0, 17.0})
        append_box(mesh, x, z, rotation, wx, -10.08, 1.55, 0.08,
            ground + 2.0, 2.0, m.window);
    append_box(mesh, x, z, rotation, 14.0, -10.15, 3.20, 0.10,
        ground + 0.42, 2.65, m.warning);
    for (const double vent_x : {10.5,13.0,15.5,18.0}) {
        append_cylinder(mesh, x, z, rotation, vent_x, 2.0, 0.24,
            ground + 8.46, 1.10, 8U, m.steel);
    }
    for (const double dx : {-1.5, 5.5})
        append_cylinder(mesh, x, z, rotation, dx, 16.0, 3.05,
            ground + 0.22, 6.0, 12U, m.steel);
    for (const double dx : {-1.5,5.5}) {
        append_cylinder_frustum(mesh, x, z, rotation, dx, 16.0, 3.0, 1.0,
            ground + 6.22, 0.95, 12U, m.roof, false, true);
        append_cylinder(mesh, x, z, rotation, dx, 16.0, 3.10,
            ground + 3.0, 0.16, 12U, m.pipe);
    }
    append_pipe(mesh, x, z, rotation, -1.5, 12.9, -1.5, 19.0,
        ground + 3.4, 0.20, m.pipe);
    append_pipe(mesh, x, z, rotation, -1.5, 12.9, 5.5, 12.9,
        ground + 3.4, 0.20, m.pipe);
    append_perimeter(mesh, x, z, rotation, 47.8, 43.8, ground, m.steel);
}

void landfill_mesh(RoadRenderMesh& mesh, double x, double z, double rotation,
    double ground, const FacilityMaterials& m) {
    append_box(mesh,x,z,rotation,12.5,18.0,.10,.10,ground+.12,1.7,m.steel);
    append_box(mesh,x,z,rotation,12.5,18.0,1.2,.08,ground+1.4,.3,m.white);
    append_japanese_sign_face(mesh,x+12.5*std::cos(rotation)-18.05*std::sin(rotation),ground+1.4,
        z+12.5*std::sin(rotation)+18.05*std::cos(rotation),1.2,.3,rotation,53,m.white.color);
    append_box(mesh, x, z, rotation, 0.0, 0.0, 47.6, 39.6,
        ground + 0.02, 0.10, m.soil);
    append_box(mesh, x, z, rotation, 8.0, 4.0, 7.0, 31.0,
        ground + 0.125, 0.055, m.asphalt);
    // Active mineral working face, separate from the vegetated closed cells.
    append_rectangular_frustum(mesh,x,z,rotation,-9.0,9.0,
        22.0,10.0,16.5,6.0,ground+.18,1.88,m.soil,m.yard);
    for (int row=0; row<5; ++row)
        append_box(mesh,x,z,rotation,-9.0,7.0+row*.8,14.0,.16,
            ground+2.065,.025,m.soil);
    // Drainage channel on the pond side of the haul road.
    append_box(mesh,x,z,rotation,3.6,0.0,.48,33.0,ground+.13,.09,m.concrete);
    append_box(mesh,x,z,rotation,3.6,0.0,.22,32.6,ground+.225,.015,m.water);
    // Two broad, irregular-height capped cells replace the former four dark
    // rectangles. Sloped faces and offset tiers read as compacted landfill.
    append_rectangular_frustum(mesh, x, z, rotation, -10.5, -7.0,
        26.0, 17.0, 21.5, 13.0, ground + 0.16, 2.4, m.soil, m.soil_cap);
    append_rectangular_frustum(mesh, x, z, rotation, -10.5, -7.0,
        21.5, 13.0, 16.0, 8.5, ground + 2.56, 1.55, m.soil, m.soil_cap);
    append_rectangular_frustum(mesh, x, z, rotation, -9.0, 9.0,
        24.0, 12.0, 18.5, 8.0, ground + 0.16, 1.85, m.soil, m.soil_cap);
    // Sparse gas wells give scale without creating a prop thicket.
    for (const auto [well_x, well_z] :
        {std::pair{-15.0,-8.0}, std::pair{-6.0,-5.0},
         std::pair{-13.0,9.0}, std::pair{-4.0,9.5}}) {
        append_cylinder(mesh, x, z, rotation, well_x, well_z, 0.16,
            ground + (well_z < 0 ? 4.11 : 2.06), .70, 8U, m.pipe);
        append_pipe(mesh, x, z, rotation, well_x, well_z,
            well_x + 0.65, well_z, ground + (well_z < 0 ? 4.75 : 2.70), 0.12, m.pipe);
    }
    // Lined leachate pond, smaller storage tank and a visible transfer main.
    append_box(mesh, x, z, rotation, 16.0, -9.5, 10.0, 7.0,
        ground + 0.16, 0.42, m.concrete);
    append_box(mesh, x, z, rotation, 16.0, -9.5, 9.0, 6.0,
        ground + 0.59, 0.04, m.water);
    append_cylinder(mesh, x, z, rotation, 14.0, -13.0, 2.35,
        ground + 0.22, 3.1, 10U, m.steel);
    append_cylinder_frustum(mesh, x, z, rotation, 14.0, -13.0, 2.32,
        0.55, ground + 3.32, 0.58, 10U, m.roof, false, true);
    // Transfer remains on the treatment side; the cross-road feed is buried.
    append_pipe(mesh, x, z, rotation, 12.0, -9.5, 14.0, -13.0,
        ground + 1.05, 0.20, m.pipe);
    // Weighbridge and gatehouse clearly establish the truck entrance.
    append_box(mesh, x, z, rotation, 8.0, 13.0, 3.2, 10.5,
        ground + 0.20, 0.08, m.concrete);
    append_box(mesh, x, z, rotation, 8.0, 13.0, 0.10, 9.2,
        ground + 0.29, 0.04, m.warning);
    append_box(mesh, x, z, rotation, 13.0, 14.0, 7.0, 5.0,
        ground + 0.22, 4.0, m.body);
    append_box(mesh, x, z, rotation, 13.0, 14.0, 7.3, 5.3,
        ground + 4.24, 0.16, m.roof);
    append_box(mesh, x, z, rotation, 11.4, 11.42, 1.35, 0.08,
        ground + 1.2, 1.55, m.window);
    append_box(mesh, x, z, rotation, 14.5, 11.36, 1.05, 0.08,
        ground + 0.42, 2.20, m.warning);
    append_perimeter(mesh, x, z, rotation, 47.8, 39.8, ground, m.steel,8.0,7.2);
}

void waste_incinerator_mesh(RoadRenderMesh& mesh, double x, double z,
    double rotation, double ground, const FacilityMaterials& m) {
    append_box(mesh, x, z, rotation, 0.0, 0.0, 39.6, 33.6,
        ground + 0.02, 0.10, m.yard);
    append_box(mesh, x, z, rotation, -3.0, -9.5, 31.0, 6.5,
        ground + 0.125, 0.05, m.asphalt);
    append_box(mesh, x, z, rotation, -6.0, 0.0, 20.0, 10.0,
        ground + 0.22, 10.0, m.body);
    append_box(mesh, x, z, rotation, -6.0, 0.0, 20.4, 10.4,
        ground + 10.24, 0.20, m.roof);
    append_box(mesh, x, z, rotation, 9.0, 0.0, 10.0, 14.0,
        ground + 0.22, 14.0, m.wall_metal);
    append_box(mesh, x, z, rotation, 9.0, 0.0, 10.4, 14.4,
        ground + 14.24, 0.20, m.roof);
    // Three deep refuse-truck tipping bays and their protective canopy make
    // the public-facing function unmistakable.
    for (const double bay_x : {-12.0,-6.0,0.0}) {
        append_box(mesh, x, z, rotation, bay_x, -5.08, 4.5, 0.10,
            ground + .22, 4.78, m.steel);
        for (int slat=0;slat<14;++slat)
            append_box(mesh,x,z,rotation,bay_x,-5.16,4.35,.035,
                ground+.4+slat*.32,.045,m.pipe);
        append_box(mesh, x, z, rotation, bay_x, -5.16, 4.85, 0.12,
            ground + 5.10, 0.22, m.warning);
        for (const double stripe_x : {bay_x - 1.55,bay_x + 1.55}) {
            append_box(mesh, x, z, rotation, stripe_x, -5.23, 0.28, 0.06,
                ground + 1.0, 4.0, m.warning);
        }
    }
    append_box(mesh, x, z, rotation, -6.0, -6.15, 20.8, 2.15,
        ground + 5.20, 0.24, m.roof);
    append_pipe(mesh, x, z, rotation, 1.0, 0.0, 9.0, 0.0,
        ground + 9.0, 0.42, m.pipe);
    append_pipe(mesh, x, z, rotation, 14.0, 0.0, 14.0, 7.0,
        ground + 12.0, 0.42, m.pipe);
    append_box(mesh, x, z, rotation, 2.8, 0.0, 2.2, 4.0,
        ground + 8.55, 1.15, m.steel);
    append_cylinder(mesh, x, z, rotation, 14.0, 7.0, 1.45,
        ground + 0.22, 30.0, 12U, m.steel);
    append_cylinder(mesh, x, z, rotation, 14.0, 7.0, 1.50,
        ground + 20.0, 1.20, 12U, m.white);
    append_cylinder(mesh, x, z, rotation, 14.0, 7.0, 1.50,
        ground + 24.0, 1.20, 12U, m.safety_red);
    append_cylinder(mesh, x, z, rotation, 14.0, 7.0, 1.56,
        ground + 30.22, 0.24, 12U, m.steel);
    append_cylinder(mesh, x, z, rotation, 11.5, -7.0, 1.55,
        ground + 0.22, 9.0, 10U, m.steel);
    append_cylinder_frustum(mesh, x, z, rotation, 11.5, -7.0, 1.50,
        0.45, ground + 9.22, 0.75, 10U, m.roof, false, true);
    append_pipe(mesh, x, z, rotation, 9.0, -3.5, 11.5, -7.0,
        ground + 8.0, 0.46, m.pipe);
    append_box(mesh, x, z, rotation, -13.0, 9.0, 8.0, 8.0,
        ground + 0.22, 5.0, m.concrete);
    append_box(mesh, x, z, rotation, -13.0, 9.0, 8.4, 8.4,
        ground + 5.24, 0.18, m.roof);
    append_box(mesh, x, z, rotation, -13.0, 4.92, 4.8, 0.10,
        ground + 1.0, 2.8, m.window);
    append_box(mesh, x, z, rotation, 2.0, -10.0, 15.0, 3.0,
        ground + 0.20, 0.08, m.asphalt);
    append_box(mesh, x, z, rotation, 2.0, -8.5, 0.14, 1.8,
        ground + 0.25, 0.08, m.white);
    append_perimeter(mesh, x, z, rotation, 39.8, 33.8, ground, m.steel);
}

void pocket_park_mesh(RoadRenderMesh& mesh, double x, double z,
    double rotation, double ground, const FacilityMaterials& m,
    bool preview, bool placement_valid) {
    append_box(mesh,x,z,rotation,0,0,49.6,49.6,ground+.05,.12,m.soil_cap);
    const auto path=make_material({1,1,1,1},.03F,.9F,0,1376U,preview,placement_valid);
    append_box(mesh,x,z,rotation,0,0,4,49,ground+.18,.08,path);
    append_box(mesh,x,z,rotation,0,0,49,3,ground+.18,.08,path);
    for (const auto [tx,tz] : {std::pair{-20.0,-20.0},std::pair{20.0,-20.0},
            std::pair{-20.0,20.0},std::pair{20.0,20.0},
            std::pair{-20.0,-9.0},std::pair{20.0,-9.0},std::pair{-8.0,-20.0},std::pair{9.0,20.0}}) {
        const double c=std::cos(rotation),s=std::sin(rotation);
        append_broadleaf_tree(mesh,x+tx*c-tz*s,ground+.18,z+tx*s+tz*c,6,2.4,
            static_cast<unsigned>((tx+25)*17+(tz+25)),0U,
            preview_color({.10F,.23F,.11F,1},preview,placement_valid),
            preview_color({.22F,.38F,.17F,1},preview,placement_valid));
    }
    for (double bz : {-12.0,12.0}) {
        append_box(mesh,x,z,rotation,3.8,bz,3,.6,ground+.55,.16,m.soil);
        for(double dx : {-1.1,1.1}) append_box(mesh,x,z,rotation,3.8+dx,bz,.16,.5,ground+.18,.37,m.steel);
    }
    append_box(mesh,x,z,rotation,-11,-11,8,7,ground+.18,.25,m.concrete);
    append_box(mesh,x,z,rotation,-11,-11,7.5,6.5,ground+.44,.03,m.soil);
    // Slide platform and inclined chute.
    append_box(mesh,x,z,rotation,10,-11,3,3,ground+2.5,.18,m.steel);
    for(double dx : {-1.2,1.2}) for(double dz : {-1.2,1.2})
        append_box(mesh,x,z,rotation,10+dx,-11+dz,.14,.14,ground+.2,2.3,m.steel);
    for(int i=0;i<8;++i) append_box(mesh,x,z,rotation,10,-9.5+i*.55,2,.58,ground+2.4-i*.28,.12,m.safety_red);
    // Swing frame and suspended seats.
    for(double sx : {8.0,16.0}) for(double sz : {8.0,12.0})
        append_box(mesh,x,z,rotation,sx,sz,.16,.16,ground+.2,3.5,m.steel);
    append_box(mesh,x,z,rotation,12,10,8.2,.2,ground+3.7,.2,m.steel);
    for(double sx : {10.0,14.0}) {
        for(double dz : {-0.6,0.6}) append_box(mesh,x,z,rotation,sx,10+dz,.05,.05,ground+1,2.7,m.steel);
        append_box(mesh,x,z,rotation,sx,10,.8,1.3,ground+.9,.1,m.soil);
    }
    // Horizontal bar and a roofed shelter, sized to remain legible from above.
    for (double px : {-16.0,-10.0})
        append_box(mesh,x,z,rotation,px,10,.28,.28,ground+.2,2.8,m.steel);
    append_box(mesh,x,z,rotation,-13,10,6.3,.28,ground+2.8,.28,m.safety_red);
    for (double px : {-17.0,-11.0}) for (double pz : {15.0,20.0})
        append_box(mesh,x,z,rotation,px,pz,.3,.3,ground+.2,3.0,m.steel);
    append_box(mesh,x,z,rotation,-14,17.5,7,6,ground+3.2,.4,m.roof);
    append_box(mesh,x,z,rotation,-14,17.5,4,.7,ground+.65,.2,m.soil);
    append_box(mesh,x,z,rotation,-3,6,.8,.8,ground+.2,.9,m.concrete);
    append_box(mesh,x,z,rotation,-3,6,1,.9,ground+1.1,.12,m.steel);
    append_cylinder(mesh,x,z,rotation,4,19,.18,ground+.2,4.5,8,m.steel);
    append_box(mesh,x,z,rotation,4,19,1.5,.25,ground+4.4,1.5,m.white);
    append_box(mesh,x,z,rotation,4,19.14,.08,.04,ground+4.75,.55,m.roof);
    append_box(mesh,x,z,rotation,4.2,19.14,.45,.04,ground+4.75,.08,m.roof);
    append_perimeter(mesh,x,z,rotation,49.5,49.5,ground,m.steel,0,6);
}

void station_plaza_mesh(RoadRenderMesh& mesh, double x, double z,
    double rotation, double ground, const FacilityMaterials& m) {
    append_box(mesh,x,z,rotation,-3.5,6.8,.1,.1,ground+.12,1.7,m.steel);
    append_box(mesh,x,z,rotation,-3.5,6.8,1.2,.08,ground+1.4,.3,m.white);
    append_japanese_sign_face(mesh,x-3.5*std::cos(rotation)-6.85*std::sin(rotation),ground+1.4,
        z-3.5*std::sin(rotation)+6.85*std::cos(rotation),1.2,.3,rotation,52,m.white.color);
    auto tiles=m.concrete;
    tiles.texture_id=1376U; tiles.uv_scale=1.0F/2.4F;
    append_box(mesh, x, z, rotation, 0.0, 0.0, 23.6, 15.6,
        ground + 0.02, 0.09, tiles);
    // A broad pedestrian axis, tactile line, planters, benches and lamps make
    // this readable as an editable station forecourt at normal camera height.
    append_box(mesh, x, z, rotation, 0.0, 0.0, 22.8, 4.2,
        ground + 0.12, 0.025, m.white);
    append_box(mesh, x, z, rotation, 0.0, 0.0, 22.0, 0.28,
        ground + 0.15, 0.025, m.warning);
    for (const double local_x : {-8.0, 0.0, 8.0}) {
        for (const double local_z : {-5.2, 5.2}) {
            append_box(mesh, x, z, rotation, local_x, local_z, 3.1, 1.4,
                ground + 0.13, 0.45, m.body);
            append_cylinder(mesh, x, z, rotation, local_x, local_z, 0.16,
                ground + 0.58, 1.6, 8U, m.pipe);
            append_cylinder_frustum(mesh,x,z,rotation,local_x,local_z,
                .72,.35,ground+1.55,1.2,8U,m.soil_cap,true,true);
        }
    }
    for (const double local_x : {-10.2, 10.2}) {
        append_cylinder(mesh, x, z, rotation, local_x, 0.0, 0.11,
            ground + 0.16, 3.5, 8U, m.steel);
        append_box(mesh, x, z, rotation, local_x, 0.0, 0.7, 0.28,
            ground + 3.55, 0.20, m.white);
        auto lamp=m.white;
        lamp.flags=material_flags(.1F,.5F,.6F);
        append_box(mesh,x,z,rotation,local_x,0.0,.58,.22,
            ground+3.52,.025,lamp);
    }
}

void nuclear_power_mesh(RoadRenderMesh& mesh, double x, double z, double rotation,
    double ground, const FacilityMaterials& m) {
    // A compact reactor campus with a containment dome, separate turbine hall,
    // cooling towers and switchyard. No external asset is needed for placement.
    append_box(mesh,x,z,rotation,0,0,71.6,59.6,ground+.04,.16,m.asphalt);
    append_cylinder(mesh,x,z,rotation,-15,8,9,ground+.2,15,24,m.concrete);
    constexpr double tau = 6.28318530717958647692;
    for (unsigned ring = 0; ring < 6; ++ring) for (unsigned side = 0; side < 24; ++side) {
        const auto point = [&](unsigned r, unsigned s) -> Point {
            const double latitude = static_cast<double>(r) * tau / 24.0;
            const double angle = static_cast<double>(s) * tau / 24.0;
            const double radius = 9.0 * std::cos(latitude);
            return {-15.0 + radius * std::cos(angle), ground + 15.2 + 9.0 * std::sin(latitude),
                8.0 + radius * std::sin(angle)};
        };
        append_quad(mesh,x,z,rotation,{point(ring,side),point(ring,side+1),
            point(ring+1,side+1),point(ring+1,side)},m.concrete,1,1);
    }
    append_box(mesh,x,z,rotation,13,8,23,21,ground+.2,12,m.wall_metal);
    append_box(mesh,x,z,rotation,13,8,23.5,21.5,ground+12.2,.45,m.roof);
    for (int i=0;i<8;++i) {
        append_box(mesh,x,z,rotation,3.5+i*2.7,18.55,1.8,.08,ground+8.0,2.1,m.window);
        append_box(mesh,x,z,rotation,3.5+i*2.7,18.6,.12,.12,ground+.3,11.8,m.steel);
    }
    for (double center : {-17.0, 15.0}) {
        constexpr std::array radii{8.5,7.0,5.8,5.2,5.5,6.3,7.0};
        for (unsigned ring=0;ring+1<radii.size();++ring) for (unsigned side=0;side<24;++side) {
            const auto point = [&](unsigned r,unsigned s) -> Point {
                const double angle=static_cast<double>(s)*tau/24.0;
                return {center+radii[r]*std::cos(angle),ground+.2+static_cast<double>(r)*5.5,
                    -15.0+radii[r]*std::sin(angle)};
            };
            append_quad(mesh,x,z,rotation,{point(ring,side),point(ring,side+1),
                point(ring+1,side+1),point(ring+1,side)},m.concrete,1,1);
        }
        append_cylinder(mesh,x,z,rotation,center,-15,6.8,ground+32.9,.3,24,m.roof);
    }
    for (int i=0;i<5;++i) {
        append_box(mesh,x,z,rotation,-24.0+i*10.5,25,5.5,3.0,ground+.2,2.8,m.steel);
        for (double dx : {-1.7,1.7})
            append_cylinder(mesh,x,z,rotation,-24.0+i*10.5+dx,25,.3,ground+3.0,2.2,8,m.white);
    }
    append_perimeter(mesh,x,z,rotation,71.5,59.5,ground,m.steel,0,7);
}

// Runtime and editor share the very same process assemblies. This is also a
// real fallback for asset loading/capture: missing assets must not turn a wind
// turbine into an empty grass rectangle or a solar farm into a white slab.
bool append_detailed_utility(RoadRenderMesh& mesh, ui::UtilityFacilityKind kind,
    double x, double z, double rotation, double ground,
    const FacilityMaterials& m, bool preview, bool valid) {
    std::span<const utility_detail::Part> parts;
    switch (kind) {
    case ui::UtilityFacilityKind::WaterPlant: parts=utility_detail::water_tower; break;
    case ui::UtilityFacilityKind::SewagePlant: parts=utility_detail::sewage_treatment_plant; break;
    case ui::UtilityFacilityKind::OilPowerPlant: parts=utility_detail::oil_power_plant; break;
    case ui::UtilityFacilityKind::Landfill: parts=utility_detail::landfill; break;
    case ui::UtilityFacilityKind::WasteIncinerator: parts=utility_detail::waste_incinerator; break;
    case ui::UtilityFacilityKind::WindTurbine: parts=utility_detail::wind_turbine; break;
    case ui::UtilityFacilityKind::LargeWindTurbine: parts=utility_detail::large_wind_turbine; break;
    default: break;
    }
    const auto painted = [&](Color color, float rough=.60F, float reflect=.18F) {
        return make_material(color,reflect,rough,0,0,preview,valid);
    };
    const std::array<Material,17> materials{{
        m.concrete, painted({.60F,.64F,.65F,1},.56F,.34F),
        painted({.11F,.15F,.16F,1},.70F,.15F), m.window,
        m.wall_metal, painted({.29F,.43F,.43F,1},.54F,.28F),
        painted({.77F,.79F,.77F,1},.50F,.20F),
        painted({.36F,.37F,.34F,1},.97F,.02F),
        painted({.15F,.28F,.29F,1},.24F,.35F),
        painted({.35F,.29F,.21F,1},.98F,.01F),
        painted({.37F,.40F,.26F,1},.98F,.01F),
        painted({.10F,.11F,.11F,1},.96F,.02F),
        painted({.39F,.27F,.19F,1},.36F,.18F), m.warning,
        painted({.31F,.35F,.35F,1},.85F,.06F),m.asphalt,
        make_material({.78F,.08F,.025F,1},.2F,.4F,.8F,0,preview,valid)
    }};
    constexpr double radians=0.017453292519943295;
    const double wc=std::cos(rotation),ws=std::sin(rotation);
    for (const auto& part:parts) {
        const auto& material=materials[static_cast<std::size_t>(part.material)];
        const double cx=std::cos(part.r[0]*radians),sx=std::sin(part.r[0]*radians);
        const double cy=std::cos(part.r[1]*radians),sy=std::sin(part.r[1]*radians);
        const double cz=std::cos(part.r[2]*radians),sz=std::sin(part.r[2]*radians);
        for(int ix=0;ix<part.count[0];++ix)
        for(int iy=0;iy<part.count[1];++iy)
        for(int iz=0;iz<part.count[2];++iz) {
            const auto first=mesh.vertices.size();
            if(part.kind==1)
                append_cylinder(mesh,0,0,0,0,0,part.d[0]*.5,-part.d[1]*.5,
                    part.d[1],static_cast<std::uint32_t>(part.segments),material);
            else
                append_box(mesh,0,0,0,0,0,part.d[0],part.d[2],-part.d[1]*.5,
                    part.d[1],material);
            for(auto i=first;i<mesh.vertices.size();++i) {
                auto& v=mesh.vertices[i];
                const double px=v.position[0],py=v.position[1],pz=v.position[2];
                const double ax=px,ay=py*cx-pz*sx,az=py*sx+pz*cx;
                const double bx=ax*cy+az*sy,by=ay,bz=-ax*sy+az*cy;
                const double lx=bx*cz-by*sz+part.p[0]+ix*part.spacing[0];
                const double ly=bx*sz+by*cz+part.p[1]+iy*part.spacing[1];
                const double lz=bz+part.p[2]+iz*part.spacing[2];
                v.position[0]=static_cast<float>(x+lx*wc-lz*ws);
                v.position[1]=static_cast<float>(ground+ly);
                v.position[2]=static_cast<float>(z+lx*ws+lz*wc);
            }
        }
    }
    if(!parts.empty()) return true;
    if(kind==ui::UtilityFacilityKind::MegaSolar) {
        const auto cell=painted({.07F,.16F,.25F,1},.31F,.32F);
        const auto gravel=painted({.33F,.35F,.31F,1},.98F,.01F);
        append_box(mesh,x,z,rotation,0,0,63.6,51.6,ground+.05,.12,gravel);
        for(int row=0;row<8;++row) for(int col=0;col<7;++col) {
            const double px=-23+col*6.8,pz=-21+row*5.5;
            // A tilted panel is a volume, with a metal frame, individual
            // dark cell laminates and two cross-braced support bents.
            const auto first=mesh.vertices.size();
            append_box(mesh,0,0,0,0,0,5.8,3.1,-.07,.14,m.steel);
            for(int c=0;c<6;++c) for(int r=0;r<3;++r)
                append_box(mesh,0,0,0,-2.43+c*.97,-1.01+r*1.01,.90,.94,.075,.03,cell);
            for(auto i=first;i<mesh.vertices.size();++i) {
                auto& v=mesh.vertices[i];
                const double lx=px+v.position[0];
                const double ly=2.1+v.position[1]*.97-v.position[2]*.24;
                const double lz=pz+v.position[1]*.24+v.position[2]*.97;
                v.position[0]=static_cast<float>(x+lx*wc-lz*ws);
                v.position[1]=static_cast<float>(ground+ly);
                v.position[2]=static_cast<float>(z+lx*ws+lz*wc);
            }
            for(double dx:{-2.1,2.1}) for(double dz:{-1.0,1.0})
                append_box(mesh,x,z,rotation,px+dx,pz+dz,.09,.09,ground+.2,
                    1.9-dz*.24,m.steel);
            append_pipe(mesh,x,z,rotation,px-2.7,pz,px+2.7,pz,ground+1.88,.1,m.steel);
        }
        for(double pz:{-18.0,-6.0,6.0,18.0}) {
            append_box(mesh,x,z,rotation,27,pz,4,3,ground+.18,.4,m.concrete);
            append_box(mesh,x,z,rotation,27,pz,3.1,2.3,ground+.58,2.3,m.body);
            for(int j=0;j<7;++j)
                append_box(mesh,x,z,rotation,27,pz-1.19,2.7,.07,
                    ground+.9+j*.24,.08,m.steel);
        }
        append_perimeter(mesh,x,z,rotation,63.7,51.7,ground,m.steel,27,5);
        return true;
    }
    if(kind==ui::UtilityFacilityKind::StationPlaza) {
        append_box(mesh,x,z,rotation,0,0,69.6,44.6,ground+.05,.15,m.concrete);
        append_box(mesh,x,z,rotation,0,-8,68,15,ground+.21,.08,
            painted({.38F,.39F,.40F,1},.96F,.01F));
        append_box(mesh,x,z,rotation,0,3,68,.25,ground+.23,.08,m.white);
        append_box(mesh,x,z,rotation,0,14,68,13,ground+.21,.12,m.body);
        append_box(mesh,x,z,rotation,0,7,68,.3,ground+.32,.10,m.concrete);
        for(double px : {-25.0,-15.0,-5.0,5.0,15.0,25.0}) {
            append_box(mesh,x,z,rotation,px,-8,.15,8,ground+.3,.04,m.white);
            append_box(mesh,x,z,rotation,px,16,.2,.2,ground+.33,3.2,m.steel);
        }
        append_box(mesh,x,z,rotation,-15,16,22,5,ground+3.5,.2,m.window);
        append_box(mesh,x,z,rotation,15,16,22,5,ground+3.5,.2,m.window);
        for(double px : {-25.0,0.0,25.0}) {
            append_box(mesh,x,z,rotation,px,8,6,2.5,ground+.33,.55,m.concrete);
            append_box(mesh,x,z,rotation,px,8,5.5,2,ground+.88,.25,m.soil_cap);
        }
        append_cylinder(mesh,x,z,rotation,0,18,.2,ground+.33,4,8,m.steel);
        append_box(mesh,x,z,rotation,0,18,1.5,.25,ground+4.1,1.5,m.white);
        append_box(mesh,x,z,rotation,0,18.14,.08,.04,ground+4.45,.55,m.roof);
        append_box(mesh,x,z,rotation,.2,18.14,.45,.04,ground+4.45,.08,m.roof);
        // Taxi bay markings and boarding edge.
        for(double px : {-24.0,-12.0,0.0,12.0,24.0})
            append_box(mesh,x,z,rotation,px,-15.2,9,.18,ground+.30,.04,m.white);
        // Elevated pedestrian deck, railings and shelter benches.
        append_box(mesh,x,z,rotation,0,14,66,11,ground+.34,.35,m.concrete);
        for (double px : {-30.0,-20.0,-10.0,10.0,20.0,30.0}) {
            append_box(mesh,x,z,rotation,px,9,.18,.18,ground+.69,1.1,m.steel);
            append_box(mesh,x,z,rotation,px,16,3,.65,ground+.70,.18,m.soil);
        }
        append_box(mesh,x,z,rotation,0,9,64,.15,ground+1.7,.15,m.steel);
        for (double px : {-25.0,0.0,25.0}) {
            const double c=std::cos(rotation),s=std::sin(rotation);
            append_broadleaf_tree(mesh,x+px*c-8*s,ground+1.13,z+px*s+8*c,6,2.2,
                static_cast<unsigned>(px+30),0U,
                preview_color({.10F,.23F,.11F,1},preview,valid),
                preview_color({.22F,.38F,.17F,1},preview,valid));
        }
        return true;
    }

    return false;
}

#include "engine/graphics/reference_batch/utility_water.h"
#include "engine/graphics/reference_batch/utility_sewage.h"
#include "engine/graphics/reference_batch/utility_power.h"
#include "engine/graphics/reference_batch/utility_landfill.h"
#include "engine/graphics/reference_batch/utility_incinerator.h"
#include "engine/graphics/reference_batch/utility_recycling.h"
#include "engine/graphics/reference_batch/utility_incinerator_pass07.h"
#include "engine/graphics/reference_batch/utility_nuclear.h"
#include "engine/graphics/reference_batch/utility_intake.h"
#include "engine/graphics/reference_batch/utility_well.h"
#include "engine/graphics/reference_batch/utility_outfall.h"
#include "engine/graphics/reference_batch/utility_lift.h"

// A solid beam between two local-space points, used for open steel latticework.
void lattice_beam(RoadRenderMesh& mesh,double x,double z,double rotation,double ground,
    double ax,double ay,double az,double bx,double by,double bz,double thickness,const Material& mat) {
    const double dx=bx-ax,dy=by-ay,dz=bz-az,len=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(len<.01) return;
    const double h=std::hypot(dx,dz), ux=h>.001 ? -dz/h : 1, uz=h>.001 ? dx/h : 0;
    const double vx=-dy*uz/len, vy=h/len, vz=dy*ux/len;
    const auto first=mesh.vertices.size();
    append_box(mesh,0,0,0,0,0,thickness,thickness,0,len,mat);
    const double c=std::cos(rotation),s=std::sin(rotation);
    for(auto i=first;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];
        const double lx=ax+ux*v.position[0]+dx/len*v.position[1]+vx*v.position[2];
        const double ly=ay+dy/len*v.position[1]+vy*v.position[2];
        const double lz=az+uz*v.position[0]+dz/len*v.position[1]+vz*v.position[2];
        v.position[0]=static_cast<float>(x+lx*c-lz*s);
        v.position[1]=static_cast<float>(ground+ly);
        v.position[2]=static_cast<float>(z+lx*s+lz*c);
    }
}

void telecom_facility_mesh(RoadRenderMesh& mesh, ui::UtilityFacilityKind kind,
    double x, double z, double rotation, double ground, const FacilityMaterials& m,
    bool preview, bool valid) {
    if (kind == ui::UtilityFacilityKind::ServerFarm) {
        const auto pavement=make_material({.95F,.95F,.95F,1},.01F,.96F,0,1375U,preview,valid);
        const auto panels=make_material({.95F,.95F,.95F,1},.05F,.84F,0,1382U,preview,valid);
        append_box(mesh,x,z,rotation,0,0,159.6,109.6,ground+.05,.15,pavement);
        for (double pz : {-51.0,51.0})
            append_box(mesh,x,z,rotation,-5,pz,130,5,ground+.21,.12,m.soil_cap);
        append_box(mesh,x,z,rotation,-14,-8,100,60,ground+.2,20,panels);
        append_box(mesh,x,z,rotation,-14,-8,100.5,60.5,ground+20.2,.3,m.roof);
        for (double py : {4.0,8.0,12.0,16.0}) {
            append_box(mesh,x,z,rotation,-14,22.04,99.5,.08,ground+py,.10,m.steel);
            append_box(mesh,x,z,rotation,-14,-38.04,99.5,.08,ground+py,.10,m.steel);
        }
        for(double px : {-50.0,-38.0,-26.0,-14.0,-2.0,10.0,22.0})
            append_box(mesh,x,z,rotation,px,22.05,.12,.12,ground+.3,19.8,m.steel);
        for(double px : {-45.0,-29.0,-13.0,3.0})
            append_box(mesh,x,z,rotation,px,22.1,6,.2,ground+.25,5,m.roof);
        for (double px : {15.0,25.0}) {
            append_box(mesh,x,z,rotation,px,22.12,7,.14,ground+8,4,m.steel);
            for (int i=0;i<5;++i)
                append_box(mesh,x,z,rotation,px,22.21,6.6,.08,ground+8.3+i*.7,.12,m.roof);
        }
        // Chillers and cooling towers stand beside the building, not on the roof.
        for(double pz : {-30.0,-15.0,0.0,15.0}) {
            append_box(mesh,x,z,rotation,60,pz,12,10,ground+.2,4,m.body);
            for(double dz : {-2.5,2.5}) append_cylinder(mesh,x,z,rotation,60,pz+dz,2,ground+4.2,.2,12,m.roof);
        }
        for(double px : {-54.0,-42.0,-30.0,-18.0}) {
            append_box(mesh,x,z,rotation,px,37,8,5,ground+.2,3,m.body);
            append_box(mesh,x,z,rotation,px,39.55,6,.12,ground+.6,1.8,m.roof);
        }
        for (double pz : {-39.0,-25.0}) {
            append_cylinder(mesh,x,z,rotation,74,pz,3.2,ground+.2,5,12,m.body);
            append_cylinder(mesh,x,z,rotation,74,pz,2.6,ground+5.2,.18,12,m.roof);
            append_box(mesh,x,z,rotation,74,pz,4.5,.25,ground+5.4,.15,m.steel);
            append_box(mesh,x,z,rotation,74,pz,.25,4.5,ground+5.4,.15,m.steel);
        }
        append_box(mesh,x,z,rotation,45,42,8,6,ground+.2,3,m.body);
        append_box(mesh,x,z,rotation,61,40,8,5,ground+.2,4,m.white);
        append_box(mesh,x,z,rotation,70,40,7,5,ground+.2,3.5,m.body);
        // Guardhouse and barrier at the entrance.
        append_box(mesh,x,z,rotation,35,48,7,5,ground+.2,3.5,m.body);
        append_box(mesh,x,z,rotation,35,45.45,4,.1,ground+1.2,1.4,m.window);
        append_box(mesh,x,z,rotation,45,50,10,.2,ground+1.2,.2,m.safety_red);
        for (double px : {14.0,30.0}) {
            append_box(mesh,x,z,rotation,px,45,3.2,5.5,ground+.3,1.1,m.white);
            append_box(mesh,x,z,rotation,px,44.5,2.8,2.8,ground+1.4,.8,m.window);
        }
        for(double px : {10.0,18.0,26.0,34.0})
            append_box(mesh,x,z,rotation,px,45,.12,8,ground+.22,.04,m.white);
        append_perimeter(mesh,x,z,rotation,159.5,109.5,ground,m.steel,45,10);
        return;
    }
    const bool tower=kind==ui::UtilityFacilityKind::TelecomTower;
    const double site=tower?59.5:24.5, height=tower?150.0:50.0;
    append_box(mesh,x,z,rotation,0,0,site,site,ground+.05,.15,m.yard);
    append_box(mesh,x,z,rotation,tower?-19:-7,site*.30,tower?14:6,tower?10:5,ground+.2,tower?6:3.2,m.body);
    append_box(mesh,x,z,rotation,tower?-19:-7,site*.30,tower?14.5:6.5,tower?10.5:5.5,
        ground+(tower?6.2:3.4),.25,m.roof);
    for (double px : {tower?-23.0:-9.0,tower?-15.0:-5.0})
        append_box(mesh,x,z,rotation,px,site*.30-5,2.2,1.8,ground+.2,2.5,m.white);
    const int sides=tower?4:3, levels=tower?15:10;
    const double base=tower?19:5.5, tip=tower?2.0:.8;
    constexpr double tau=6.283185307179586;
    for(int level=0;level<levels;++level) {
        const double y0=height*level/levels, y1=height*(level+1)/levels;
        const double r0=base+(tip-base)*level/levels, r1=base+(tip-base)*(level+1)/levels;
        const auto& color=tower && (level/3)%2==0 ? m.safety_red : (tower?m.white:m.steel);
        for(int j=0;j<sides;++j) {
            const double a=tau*j/sides,b=tau*(j+1)/sides;
            lattice_beam(mesh,x,z,rotation,ground,r0*std::cos(a),y0,r0*std::sin(a),r1*std::cos(a),y1,r1*std::sin(a),tower?.55:.22,color);
            lattice_beam(mesh,x,z,rotation,ground,r0*std::cos(a),y0,r0*std::sin(a),r1*std::cos(b),y1,r1*std::sin(b),tower?.38:.14,color);
            lattice_beam(mesh,x,z,rotation,ground,r0*std::cos(a),y0,r0*std::sin(a),r0*std::cos(b),y0,r0*std::sin(b),tower?.35:.14,color);
        }
    }
    if(tower) {
        append_cylinder(mesh,x,z,rotation,0,0,8,ground+112,1,20,m.steel);
        append_cylinder(mesh,x,z,rotation,0,0,7.5,ground+113,4,20,m.window);
        append_cylinder(mesh,x,z,rotation,0,0,8,ground+117,.6,20,m.white);
    }
    for(int j=0;j<3;++j) {
        const double a=tau*j/3;
        append_box(mesh,x,z,rotation,2*std::cos(a),2*std::sin(a),.6,.8,ground+height-7,4,m.white,a);
    }
    append_cylinder(mesh,x,z,rotation,0,0,.25,ground+height,.25,8,m.safety_red);
    append_perimeter(mesh,x,z,rotation,site,site,ground,m.steel,0,4);
}

} // namespace

std::pair<double, double> utility_facility_render_dimensions(
    ui::UtilityFacilityKind kind) noexcept {
    switch (kind) {
    case ui::UtilityFacilityKind::WaterPlant: return {200.0, 150.0};
    case ui::UtilityFacilityKind::SewagePlant: return {220.0, 160.0};
    case ui::UtilityFacilityKind::OilPowerPlant: return {300.0, 240.0};
    case ui::UtilityFacilityKind::Landfill: return {200.0, 160.0};
    case ui::UtilityFacilityKind::WasteIncinerator: return {120.0, 90.0};
    case ui::UtilityFacilityKind::RecyclingCenter: return {100.0, 80.0};
    case ui::UtilityFacilityKind::WaterIntakePump: return {30.0, 25.0};
    case ui::UtilityFacilityKind::WellPump: return {12.0, 12.0};
    case ui::UtilityFacilityKind::SewageOutfall: return {30.0, 25.0};
    case ui::UtilityFacilityKind::SewageLiftStation: return {14.0, 12.0};
    case ui::UtilityFacilityKind::PocketPark: return {50.0, 50.0};
    case ui::UtilityFacilityKind::StationPlaza: return {70.0, 45.0};
    case ui::UtilityFacilityKind::MegaSolar: return {240.0, 200.0};
    case ui::UtilityFacilityKind::WindTurbine: return {40.0, 40.0};
    case ui::UtilityFacilityKind::LargeWindTurbine: return {100.0, 100.0};
    case ui::UtilityFacilityKind::NuclearPowerPlant: return {300.0, 240.0};
    case ui::UtilityFacilityKind::RadioMast: return {25.0, 25.0};
    case ui::UtilityFacilityKind::TelecomTower: return {60.0, 60.0};
    case ui::UtilityFacilityKind::ServerFarm: return {160.0, 110.0};
    }
    return {40.0, 34.0};
}

double utility_facility_placement_height(ui::UtilityFacilityKind kind,double x,double z,
    double rotation,const terrain::TerrainHeightfield* terrain) noexcept {
    const auto dimensions=utility_facility_render_dimensions(kind);
    return sample_facility_grounding(terrain,x,z,rotation,dimensions.first,dimensions.second).placement_height;
}

bool utility_facility_terrain_supported(ui::UtilityFacilityKind kind, double x, double z,
    double rotation, const terrain::TerrainHeightfield& terrain) noexcept {
    const auto [width, depth] = utility_facility_render_dimensions(kind);
    const auto grounding = sample_facility_grounding(&terrain, x, z, rotation, width, depth);
    return grounding.placement_height - grounding.foundation_bottom - .08 <= 2.5;
}

RoadRenderMesh build_utility_facility_mesh(ui::UtilityFacilityKind kind,
    double x, double z, double rotation, const terrain::TerrainHeightfield* terrain,
    bool preview, bool placement_valid, const RoadRenderMesh* authored_model) {
    RoadRenderMesh mesh;
    const auto [width, depth] = utility_facility_render_dimensions(kind);
    const auto grounding = sample_facility_grounding(terrain, x, z, rotation,
        width, depth);
    const double ground = grounding.placement_height;
    const bool textured = kind != ui::UtilityFacilityKind::Landfill &&
        kind != ui::UtilityFacilityKind::WasteIncinerator && kind != ui::UtilityFacilityKind::RecyclingCenter;
    const auto yard = make_material({0.72F,0.71F,0.66F,1.0F}, 0.02F, 0.96F,
        0.0F, textured ? 1386U : texture_ground_gravel, preview, placement_valid);
    const auto body = make_material({0.84F,0.84F,0.79F,1.0F}, 0.05F, 0.84F,
        0.0F, textured ? 1382U : texture_wall_mortar, preview, placement_valid);
    const auto concrete = make_material({0.78F,0.78F,0.74F,1.0F}, 0.03F, 0.92F,
        0.0F, textured ? 1372U : texture_concrete, preview, placement_valid);
    const auto asphalt = make_material({0.50F,0.50F,0.47F,1.0F}, 0.01F, 0.96F,
        0.0F, textured ? 1374U : texture_asphalt, preview, placement_valid);
    const auto steel = make_material({0.72F,0.74F,0.72F,1.0F}, 0.22F, 0.56F,
        0.0F, textured ? 1390U : 30U, preview, placement_valid);
    const auto roof = make_material({0.43F,0.49F,0.52F,1.0F}, 0.22F, 0.60F,
        0.0F, textured ? 1377U : texture_roof_metal, preview, placement_valid);
    const auto wall_metal = make_material({0.76F,0.79F,0.78F,1.0F}, 0.18F, 0.66F,
        0.0F, textured ? 1372U : texture_wall_corrugated, preview, placement_valid);
    const auto window = make_material({0.18F,0.36F,0.43F,1.0F}, 0.42F, 0.24F,
        0.16F, texture_window_dark, preview, placement_valid);
    const auto water = make_material({0.18F,0.51F,0.61F,1.0F}, 0.35F, 0.18F,
        0.0F, 0U, preview, placement_valid);
    const auto pipe = make_material({0.68F,0.72F,0.70F,1.0F}, 0.24F, 0.48F,
        0.0F, 30U, preview, placement_valid);
    const auto soil = make_material({0.62F,0.48F,0.31F,1.0F}, 0.01F, 0.98F,
        0.0F, texture_ground_earth, preview, placement_valid);
    const auto soil_cap = make_material({0.48F,0.57F,0.34F,1.0F}, 0.01F, 0.98F,
        0.0F, textured ? 1385U : texture_ground_weedy, preview, placement_valid);
    const auto warning = make_material({0.90F,0.62F,0.12F,1.0F}, 0.08F, 0.70F,
        0.0F, 0U, preview, placement_valid);
    const auto safety_red = make_material({0.74F,0.15F,0.10F,1.0F}, 0.10F, 0.72F,
        0.0F, 0U, preview, placement_valid);
    const auto white = make_material({0.88F,0.88F,0.82F,1.0F}, 0.08F, 0.76F,
        0.0F, 0U, preview, placement_valid);
    const FacilityMaterials m{yard, concrete, asphalt, steel, roof,
        wall_metal, body, window, pipe, water, soil, soil_cap, warning,
        safety_red, white};

    // Shoreline contract: +Z is water, -Z is land/access. Placement rotates this
    // entire local frame. Keep the dry plinth out of the intake/outfall opening.
    const bool waterfront=kind==ui::UtilityFacilityKind::WaterIntakePump ||
        kind==ui::UtilityFacilityKind::SewageOutfall;
    const bool small_pump=kind==ui::UtilityFacilityKind::WellPump ||
        kind==ui::UtilityFacilityKind::SewageLiftStation;
    if(waterfront || small_pump) {
        const double deck=waterfront ? 1.2 : 0.;
        const auto base=make_material({.95F,.95F,.95F,1},.03F,.9F,0,1372U,preview,placement_valid);
        append_box(mesh,x,z,rotation,0,waterfront ? -3.575 : 0.,width-.2,
            waterfront ? 17.65 : depth-.2,grounding.foundation_bottom,
            ground+deck+.05-grounding.foundation_bottom,base);
        const batch_water_sites::Site pump{mesh,x,z,rotation,ground+deck,m,preview,placement_valid,true};
        switch(kind) {
        case ui::UtilityFacilityKind::WaterIntakePump: batch_intake_site::build(pump); break;
        case ui::UtilityFacilityKind::WellPump: batch_well_site::build(pump); break;
        case ui::UtilityFacilityKind::SewageOutfall: batch_outfall_site::build(pump); break;
        case ui::UtilityFacilityKind::SewageLiftStation: batch_lift_site::build(pump); break;
        default: break;
        }
        return mesh;
    }

    // Keep the normal site slab unchanged while closing the gap exposed by
    // raised, level placement on a slope.  A small inset leaves the authored
    // slab/fence outline intact and avoids coplanar side faces.
    constexpr double foundation_top_offset = 0.04;
    const bool wind_site = kind == ui::UtilityFacilityKind::WindTurbine ||
        kind == ui::UtilityFacilityKind::LargeWindTurbine;
    const auto foundation = (kind == ui::UtilityFacilityKind::WaterPlant ||
        kind == ui::UtilityFacilityKind::SewagePlant) ?
        make_material({1,1,1,1},.03F,.9F,0,1371U,preview,placement_valid) : concrete;
    append_box(mesh, x, z, rotation, 0.0, 0.0, width - 0.20,
        depth - 0.20, grounding.foundation_bottom,
        ground + foundation_top_offset - grounding.foundation_bottom,
        wind_site ? soil_cap : foundation);
    if (kind == ui::UtilityFacilityKind::OilPowerPlant ||
        kind == ui::UtilityFacilityKind::MegaSolar ||
        kind == ui::UtilityFacilityKind::WindTurbine ||
        kind == ui::UtilityFacilityKind::LargeWindTurbine) {
        batch_utility_power::realistic(mesh, kind, x, z, rotation, ground, m, preview, placement_valid);
        return mesh;
    }
    if (kind == ui::UtilityFacilityKind::NuclearPowerPlant) {
        batch_utility_nuclear::realistic(mesh, x, z, rotation, ground, m, preview, placement_valid);
        return mesh;
    }
    const auto batch_body_first=mesh.vertices.size();
    const auto oil_smoke = [&] (double local_z, double top_height) {
        if (preview || kind != ui::UtilityFacilityKind::OilPowerPlant) return;
        const double c=std::cos(rotation),s=std::sin(rotation);
        const double stack_x=x+14.0*c-local_z*s;
        const double stack_z=z+14.0*s+local_z*c;
        const auto seed=static_cast<std::uint32_t>(
            std::floor(std::abs(x)*17.0+std::abs(z)*31.0));
        append_industrial_smoke(mesh,static_cast<float>(stack_x),
            static_cast<float>(ground+top_height),static_cast<float>(stack_z),
            seed,2U);
    };
    const batch_water_sites::Site site{mesh,x,z,rotation,ground,m,preview,placement_valid,
        kind == ui::UtilityFacilityKind::WaterPlant || kind == ui::UtilityFacilityKind::SewagePlant};
    switch (kind) {
    case ui::UtilityFacilityKind::WaterPlant: batch_water_sites::build(site); return mesh;
    case ui::UtilityFacilityKind::SewagePlant: batch_sewage_site::build(site); return mesh;
    case ui::UtilityFacilityKind::Landfill: batch_landfill_site::build(site); return mesh;
    case ui::UtilityFacilityKind::WasteIncinerator: {
        batch_incinerator_site::build(site);
        if (!preview) { const double c=std::cos(rotation), sn=std::sin(rotation);
            append_industrial_smoke(mesh,static_cast<float>(x+40*c+28*sn),static_cast<float>(ground+90.2),static_cast<float>(z+40*sn-28*c), 617U, 1); }
        return mesh;
    }
    case ui::UtilityFacilityKind::RecyclingCenter: batch_recycling_site::build(site); return mesh;
    default: break;
    }
    if (authored_model == nullptr && append_detailed_utility(mesh,kind,x,z,
        rotation,ground,m,preview,placement_valid)) {
        const auto batch_body_end=mesh.vertices.size();
        switch(kind) {
        case ui::UtilityFacilityKind::OilPowerPlant:batch_utility_power::apply(mesh,batch_body_first,batch_body_end,kind,x,z,rotation,ground,m,preview,placement_valid);break;
        default:break;
        }
        oil_smoke(-8.0,24.4);
        return mesh;
    }
    switch (kind) {
    case ui::UtilityFacilityKind::RadioMast:
    case ui::UtilityFacilityKind::TelecomTower:
    case ui::UtilityFacilityKind::ServerFarm:
        telecom_facility_mesh(mesh,kind,x,z,rotation,ground,m,preview,placement_valid); break;
    case ui::UtilityFacilityKind::WaterPlant:
        water_tower_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::SewagePlant:
        sewage_treatment_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::OilPowerPlant:
        oil_power_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::NuclearPowerPlant:
        nuclear_power_mesh(mesh, x, z, rotation, ground, m);
        if(authored_model==nullptr) {
            const auto batch_body_end=mesh.vertices.size();
            batch_utility_nuclear::apply(mesh,batch_body_first,batch_body_end,kind,x,z,rotation,ground,m,preview,placement_valid);
        }
        break;
    case ui::UtilityFacilityKind::Landfill:
        landfill_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::WasteIncinerator:
        waste_incinerator_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::PocketPark:
        pocket_park_mesh(mesh, x, z, rotation, ground, m,preview,placement_valid); break;
    case ui::UtilityFacilityKind::StationPlaza:
        station_plaza_mesh(mesh, x, z, rotation, ground, m); break;
    case ui::UtilityFacilityKind::MegaSolar:
    case ui::UtilityFacilityKind::WindTurbine:
    case ui::UtilityFacilityKind::LargeWindTurbine:
        if (authored_model != nullptr) {
            RoadRenderMesh placed = *authored_model;
            transform_asset_preview_mesh(placed, x, ground, z, rotation);
            for (auto& vertex : placed.vertices) {
                const Color tinted{vertex.color[0], vertex.color[1],
                    vertex.color[2], vertex.color[3]};
                const auto color = preview_color(tinted, preview, placement_valid);
                std::copy(color.begin(), color.end(), vertex.color);
            }
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(), placed.vertices.begin(),
                placed.vertices.end());
            mesh.indices.reserve(mesh.indices.size() + placed.indices.size());
            for (const auto index : placed.indices) mesh.indices.push_back(base + index);
            if (mesh.structural_values.size() != base)
                mesh.structural_values.resize(base, 0U);
            if (placed.structural_values.size() == placed.vertices.size())
                mesh.structural_values.insert(mesh.structural_values.end(),
                    placed.structural_values.begin(), placed.structural_values.end());
            else
                mesh.structural_values.insert(mesh.structural_values.end(),
                    placed.vertices.size(), 0U);
        }
        break;
    }
    oil_smoke(-7.0,22.6);
    return mesh;
}

RoadRenderMesh build_utility_facility_preview_mesh(ui::UtilityFacilityKind kind,
    double x, double z, double rotation, const terrain::TerrainHeightfield* terrain,
    bool placement_valid, const RoadRenderMesh* authored_model) {
    return build_utility_facility_mesh(kind, x, z, rotation, terrain, true,
        placement_valid, authored_model);
}

} // namespace metroplex::graphics
