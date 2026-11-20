#include "engine/graphics/rail_render.h"
#include "engine/graphics/citizen_appearance.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/graphics/road_wire_animation.h"
#include "engine/graphics/building_surface_texture.h"
#include "engine/graphics/night_signage_mesh.h"
#include "engine/graphics/rail_cant.h"
#include "engine/graphics/rail_fence_policy.h"
#include "shaders/station_lighting.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/graphics/train_selection.h"
#include "engine/graphics/product_geometry.h"
#include "engine/assets/train_mesh_loader.h"
#include "engine/rail/station_local_access.h"
#include "engine/rail/station_island_concourse.h"
#include "engine/graphics/rail_station_photo_details.h"
#include "engine/graphics/rail_station_hardware.h"
#include "engine/rail/station_boarding_marks.h"
#include "engine/graphics/rail_station_module_geometry.h"
#include "engine/graphics/rail_station_information_anchor.h"
#include "engine/graphics/rail_station_information.h"
#include "engine/graphics/rail_station_static_equipment.h"
#include "engine/graphics/rail_station_approach_indicator.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/transport/road_corridor.h"
#include "engine/ui/font.h"
#include "engine/ui/world_text.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {
namespace {

// Sample edited terrain densely, then retain only the profile breaks that are
// visible to the formation.  This catches ridges that a fixed 64 m chord could
// pass through without multiplying the flat-city rail mesh.
constexpr double rail_surface_probe_spacing_m = 8.0;
constexpr double rail_surface_clipping_tolerance_m = 0.02;
constexpr double rail_surface_floating_tolerance_m = 0.20;
constexpr std::size_t maximum_rail_surface_segments = 4096U;
static_assert(rail::local_station_access::hall_floor == rail::rail_station_boarding_height);

struct RailPathSample {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};





bool finite_position(double x, double z, double y) noexcept {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    return std::isfinite(x) && std::isfinite(z) && std::isfinite(y) &&
        std::abs(x) <= maximum_float && std::abs(z) <= maximum_float && std::abs(y) <= maximum_float;
}

bool valid_render_bounds(const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(bounds.minimum_x) && std::isfinite(bounds.minimum_y) &&
        std::isfinite(bounds.maximum_x) && std::isfinite(bounds.maximum_y) &&
        bounds.minimum_x <= bounds.maximum_x && bounds.minimum_y <= bounds.maximum_y;
}

bool point_in_bounds(double x, double z, const RoadRenderBounds* bounds) noexcept {
    return bounds == nullptr || (valid_render_bounds(*bounds) && x >= bounds->minimum_x &&
        x <= bounds->maximum_x && z >= bounds->minimum_y && z <= bounds->maximum_y);
}

// A long depot can remain visible after its throat leaves the view.
bool depot_in_bounds(const rail::RailDepot& depot, const RoadRenderBounds* bounds) noexcept {
    if (bounds == nullptr) return true;
    if (!valid_render_bounds(*bounds)) return false;
    const auto site = rail::rail_depot_site_footprint(depot.x, depot.z, depot.heading_radians);
    const double c = std::abs(std::cos(site.rotation));
    const double s = std::abs(std::sin(site.rotation));
    const double half_x = (site.width * c + site.depth * s) * 0.5;
    const double half_z = (site.width * s + site.depth * c) * 0.5;
    return site.center_x + half_x >= bounds->minimum_x &&
        site.center_x - half_x <= bounds->maximum_x &&
        site.center_z + half_z >= bounds->minimum_y &&
        site.center_z - half_z <= bounds->maximum_y;
}

// Culling by the station centre hides the visible end of a long platform.
// Intersect the topology-owned site union with the view rectangle instead;
// the four separating axes retain useful rejection for rotated stations.
bool station_in_bounds(const rail::RailNetwork& network, const rail::RailStation& station,
    const RoadRenderBounds* bounds) noexcept {
    if (bounds == nullptr) return true;
    if (!valid_render_bounds(*bounds)) return false;
    const double center_x=(bounds->minimum_x+bounds->maximum_x)*.5;
    const double center_z=(bounds->minimum_y+bounds->maximum_y)*.5;
    const double half_x=(bounds->maximum_x-bounds->minimum_x)*.5;
    const double half_z=(bounds->maximum_y-bounds->minimum_y)*.5;
    const auto site=rail::rail_station_site_layout(station,network.station_heading_radians(station.id));
    for(const auto& part:site.protected_footprints()) {
        const double c=std::cos(part.rotation),s=std::sin(part.rotation);
        const double ac=std::abs(c),as=std::abs(s);
        const double length=part.width*.5,width=part.depth*.5;
        const double dx=part.center_x-center_x,dz=part.center_z-center_z;
        if(std::abs(dx)>half_x+length*ac+width*as ||
            std::abs(dz)>half_z+length*as+width*ac ||
            std::abs(dx*c+dz*s)>length+half_x*ac+half_z*as ||
            std::abs(-dx*s+dz*c)>width+half_x*as+half_z*ac) continue;
        return true;
    }
    return false;
}


bool clip_edge_to_bounds(const rail::RailNode& from, const rail::RailNode& to,
    const RoadRenderBounds* bounds, double& first_t, double& last_t) noexcept {
    first_t = 0.0;
    last_t = 1.0;
    if (bounds == nullptr) return true;
    if (!valid_render_bounds(*bounds)) return false;
    const double dx = to.x - from.x;
    const double dz = to.z - from.z;
    const auto clip = [&first_t, &last_t](double p, double q) noexcept {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) first_t = std::max(first_t, ratio);
        else last_t = std::min(last_t, ratio);
        return first_t <= last_t;
    };
    return clip(-dx, from.x - bounds->minimum_x) &&
        clip(dx, bounds->maximum_x - from.x) &&
        clip(-dz, from.z - bounds->minimum_y) &&
        clip(dz, bounds->maximum_y - from.z);
}

void quad(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double width, const float color[4], std::uint8_t visual_code, double height_offset = 0.04) {
    if (!finite_position(x0, z0, y0) || !finite_position(x1, z1, y1) ||
        !std::isfinite(width) || !(width > 0.0)) return;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length * width;
    const double nz = dx / length * width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void oriented_platform(RoadRenderMesh& mesh, double center_x, double center_z, double elevation,
    double heading, double length, double width, const float color[4], std::uint8_t visual_code,
    double offset = 0.0, double height_offset = 0.08, std::uint32_t road_flags = 0U) {
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    const double x0 = center_x + nx * offset - tx * length * 0.5;
    const double z0 = center_z + nz * offset - tz * length * 0.5;
    const double x1 = center_x + nx * offset + tx * length * 0.5;
    const double z1 = center_z + nz * offset + tz * length * 0.5;
    quad(mesh, x0, z0, elevation, x1, z1, elevation, width, color, visual_code, height_offset);
    if (!mesh.vertices.empty() && road_flags != 0U) {
        const auto first = mesh.vertices.size() - 4U;
        for (std::size_t index = first; index < mesh.vertices.size(); ++index)
            {
            auto& vertex=mesh.vertices[index];
            vertex.road_flags = road_flags;
            // The tactile row starts at its own edge after every station rotation.
            const double dx=vertex.position[0]-x0, dz=vertex.position[2]-z0;
            vertex.road_coordinates[0]=static_cast<float>(dx*tx+dz*tz);
            vertex.road_coordinates[1]=static_cast<float>(dx*nx+dz*nz+width);
        }
    }
}

void tag_recent_quad_light_coordinates(RoadRenderMesh& mesh, double length,
    double half_width) {
    if (mesh.vertices.size() < 4U) return;
    const auto first = mesh.vertices.size() - 4U;
    constexpr std::array<float, 4U> longitudinal{{0.0F, 0.0F, 1.0F, 1.0F}};
    constexpr std::array<float, 4U> lateral{{-1.0F, 1.0F, 1.0F, -1.0F}};
    for (std::size_t index = 0U; index < 4U; ++index) {
        auto& vertex = mesh.vertices[first + index];
        vertex.road_coordinates[0] = lateral[index] * static_cast<float>(half_width);
        vertex.road_coordinates[1] = longitudinal[index] * static_cast<float>(length);
        vertex.asset_material = rail_station_light_pool_marker;
    }
}

void tag_recent_prism_light_coordinates(RoadRenderMesh& mesh, double length,
    double half_width) {
    if (mesh.vertices.size() < 8U) return;
    const auto first = mesh.vertices.size() - 8U;
    constexpr std::array<float, 4U> longitudinal{{0.0F, 1.0F, 1.0F, 0.0F}};
    constexpr std::array<float, 4U> lateral{{-1.0F, -1.0F, 1.0F, 1.0F}};
    for (std::size_t layer = 0U; layer < 2U; ++layer) {
        for (std::size_t corner = 0U; corner < 4U; ++corner) {
            auto& vertex = mesh.vertices[first + layer * 4U + corner];
            vertex.road_coordinates[0] = lateral[corner] * static_cast<float>(half_width);
            vertex.road_coordinates[1] = longitudinal[corner] * static_cast<float>(length);
            vertex.asset_material = rail_station_light_pool_marker;
        }
    }
}

void offset_ribbon(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double offset, double width, const float color[4], std::uint8_t visual_code, double height_offset) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length;
    const double nz = dx / length;
    quad(mesh, first.x + nx * offset, first.z + nz * offset, first.elevation,
        second.x + nx * offset, second.z + nz * offset, second.elevation,
        width, color, visual_code, height_offset);
}

void catenary_wire(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double offset, const float color[4], double height) {
    constexpr double half_width = .012;
    const double dx = second.x - first.x, dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > .001) || !std::isfinite(length)) return;
    const auto begin = mesh.vertices.size();
    offset_ribbon(mesh, first, second, offset, half_width, color, rail_track_visual_code, height);
    if (mesh.vertices.size() - begin != 4U) return;
    const double x = -dz * half_width / length, z = dx * half_width / length;
    for (std::size_t i = 0; i < 4U; ++i) {
        const double side = i == 1U || i == 2U ? 1.0 : -1.0;
        auto& vertex = mesh.vertices[begin + i];
        vertex.asset_material = rail_wire_material_marker;
        vertex.authored_texture_id = pack_wire_offset(x * side, 0.0, z * side);
        // The shader uses the conductor axis to keep a narrow line visible
        // even when the original horizontal ribbon is viewed edge-on.
        vertex.road_coordinates[0] = static_cast<float>(dx * side / length);
        vertex.road_coordinates[1] = static_cast<float>(dz * side / length);
    }
}

void offset_prism(RoadRenderMesh& mesh, const RailPathSample& first,
    const RailPathSample& second, double offset, double half_width,
    double bottom_offset, double height, const float color[4],
    std::uint8_t visual_code, std::uint32_t material = 0U,
    std::uint32_t road_flags = 0U) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length) ||
        !(half_width > 0.0) || !(height > 0.0)) return;
    const double nx = -dz / length;
    const double nz = dx / length;
    const double first_x = first.x + nx * offset;
    const double first_z = first.z + nz * offset;
    const double second_x = second.x + nx * offset;
    const double second_z = second.z + nz * offset;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto append = [&](double x, double z, double y) {
        mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(y),
            static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.back().asset_material = material;
        mesh.vertices.back().road_flags = road_flags;
        mesh.structural_values.push_back(visual_code);
    };
    append(first_x - nx * half_width, first_z - nz * half_width,
        first.elevation + bottom_offset);
    append(second_x - nx * half_width, second_z - nz * half_width,
        second.elevation + bottom_offset);
    append(second_x + nx * half_width, second_z + nz * half_width,
        second.elevation + bottom_offset);
    append(first_x + nx * half_width, first_z + nz * half_width,
        first.elevation + bottom_offset);
    append(first_x - nx * half_width, first_z - nz * half_width,
        first.elevation + bottom_offset + height);
    append(second_x - nx * half_width, second_z - nz * half_width,
        second.elevation + bottom_offset + height);
    append(second_x + nx * half_width, second_z + nz * half_width,
        second.elevation + bottom_offset + height);
    append(first_x + nx * half_width, first_z + nz * half_width,
        first.elevation + bottom_offset + height);
    constexpr std::uint32_t faces[] = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void oriented_prism(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags = 0U);

#include "engine/graphics/rail_station_catenary_details.inc"

// A 160 mm H section replaces the solid Local post, never an H decoration
// over a hidden square core. Its 24 side triangles expose both re-entrant
// channels; concealed ends meet the footplate and the roof. Medium retains
// the old 12-triangle silhouette, and Far never enters this detail path.
void append_local_h_column(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, const float* steel) {
    const auto first = mesh.vertices.size();
    oriented_prism(mesh,x,z,elevation+.08,heading,.16,.16,.04,steel,
        rail_station_visual_code,rail_station_painted_metal_surface<<road_render_surface_shift);
    constexpr std::array<std::array<double,2>,12> section{{
        {-.08,-.08},{.08,-.08},{.08,-.056},{.014,-.056},
        {.014,.056},{.08,.056},{.08,.08},{-.08,.08},
        {-.08,.056},{-.014,.056},{-.014,-.056},{-.08,-.056}}};
    const double tx=std::cos(heading),tz=std::sin(heading);
    const auto vertex=[&](const std::array<double,2>& point,double y) {
        RoadRenderVertex v{};
        v.position[0]=static_cast<float>(x+tx*point[0]-tz*point[1]);
        v.position[1]=static_cast<float>(elevation+y);
        v.position[2]=static_cast<float>(z+tz*point[0]+tx*point[1]);
        std::copy_n(steel,4,v.color);
        v.road_flags=rail_station_painted_metal_surface<<road_render_surface_shift;
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(rail_station_visual_code);
    };
    for (unsigned edge=0;edge<section.size();++edge) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        const auto& a=section[edge];
        const auto& b=section[(edge+1U)%section.size()];
        vertex(a,.12);vertex(a,3.37);vertex(b,3.37);vertex(b,.12);
        mesh.indices.insert(mesh.indices.end(),{base,base+1U,base+2U,base,base+2U,base+3U});
    }
    for(auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_h_column_marker;
}

// True flat-cap hex heads: exactly 16 triangles (4 cap + 6x2 side),
// with the concealed rear face omitted. Two capped assemblies per platform,
// each four joint heads + four anchors: 32 heads / 512 triangles for the
// ordinary two-platform Local. No washers, threads, random or LOD copies.
void append_station_hex_head(RoadRenderMesh& mesh,double x,double z,double y,
    double heading,bool upward,double side,double radius,double depth,const float* steel) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const double tx=std::cos(heading),tz=std::sin(heading);
    for(unsigned ring=0;ring<2U;++ring) for(unsigned corner=0;corner<6U;++corner) {
        const double angle=std::numbers::pi/6.+corner*std::numbers::pi/3.;
        const double u=radius*std::cos(angle),v=radius*std::sin(angle);
        // Upward anchors have their planar hex in XZ. Joint heads face
        // outward along +/- platform lateral, with their planar hex in XY.
        const double local_v=upward?v:side*depth*ring;
        RoadRenderVertex vertex{};
        vertex.position[0]=static_cast<float>(x+tx*u-tz*local_v);
        vertex.position[1]=static_cast<float>(y+(upward?depth*ring:v));
        vertex.position[2]=static_cast<float>(z+tz*u+tx*local_v);
        std::copy_n(steel,4,vertex.color);
        vertex.road_flags=rail_station_painted_metal_surface<<road_render_surface_shift;
        vertex.asset_material=rail_station_bolt_head_marker;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(rail_station_visual_code);
    }
    const auto triangle=[&](unsigned a,unsigned b,unsigned c) {
        if (upward || side<0.) std::swap(b,c);
        mesh.indices.insert(mesh.indices.end(),{base+a,base+b,base+c});
    };
    for(unsigned corner=1;corner<5U;++corner) triangle(6U,6U+corner,7U+corner);
    for(unsigned corner=0;corner<6U;++corner) {
        const unsigned next=(corner+1U)%6U;
        triangle(corner,next,6U+next);triangle(corner,6U+next,6U+corner);
    }
}

// Reference-derived fittings are a separate, bounded Near detail budget.
// All coordinates stay in the existing roof volume, including the civic
// Resample complete modules on each real roof segment, never across an open
// stair well. This retains bounded fitting/support spacing on long platforms.
std::vector<double> local_roof_modules(double length, double maximum_spacing) {
    std::vector<double> result;
    for (const auto span : std::array<std::array<double,2>,2>{{
            {-length*.5, rail::local_station_access::roof_well_first},
            {rail::local_station_access::roof_well_last, length*.5}}}) {
        const double first=std::max(-length*.5,span[0]);
        const double last=std::min(length*.5,span[1]);
        if (last<=first) continue;
        const unsigned count=std::max(1U,static_cast<unsigned>(std::ceil((last-first)/maximum_spacing)));
        for (unsigned index=0;index<count;++index)
            result.push_back(first+(last-first)*(index+.5)/count);
    }
    return result;
}

// stair/lift well. Medium retains housed lights; Far uses its silhouette path.
void append_station_roof_equipment(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, double length, double half_width,
    bool civic, bool local_h_columns, bool paid_local, bool central_detail, unsigned roof_bays, CorridorRenderLod lod) {
    if (lod == CorridorRenderLod::Far) return;
    const auto first = mesh.vertices.size();
    const float steel[]{.49F,.48F,.41F,1}, edge[]{.61F,.59F,.50F,1};
    const float dark[]{.13F,.16F,.16F,1}, light[]{1.F,.86F,.63F,1};
    const float case_color[]{.66F,.66F,.59F,1}, lens[]{.025F,.045F,.052F,1};
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const auto part=[&](double u,double v,double y,double l,double w,double h,
                        const float* tint,std::uint32_t surface=rail_station_painted_metal_surface) {
        oriented_prism(mesh,x+tx*u+nx*v,z+tz*u+nz*v,elevation+y,heading,
            l,w,h,tint,rail_station_visual_code,surface<<road_render_surface_shift);
    };
    const auto in_well=[&](double u,double radius=0.) {
        return (civic && u+radius>-8.9 && u-radius<2.6) ||
            (paid_local && rail::local_station_access::in_roof_well(u,radius));
    };
    const auto beam=[&](double u0,double v0,double y0,double u1,double v1,double y1,
                        double width,double height,const float* tint) {
        const RailPathSample a{x+tx*u0+nx*v0,z+tz*u0+nz*v0,elevation+y0};
        const RailPathSample b{x+tx*u1+nx*v1,z+tz*u1+nz*v1,elevation+y1};
        offset_prism(mesh,a,b,0,width*.5,0,height,tint,rail_station_visual_code,0U,
            rail_station_painted_metal_surface<<road_render_surface_shift);
    };
    // Long diffusers sit inside shallow housings and hang clear of the beam.
    // Independent stations may be 3–15 cars long. Repeat fixed-size fittings
    // at no more than 12 m spacing instead of stretching four lights apart.
    // Four preserves the original short-platform locations exactly.
    const auto local_posts=paid_local?local_roof_modules(length,9.0):std::vector<double>{};
    if (paid_local) roof_bays=static_cast<unsigned>(local_posts.size());
    const auto post_along=[&](unsigned bay) {
        return paid_local?local_posts[bay]:length*((bay+.5)/static_cast<double>(roof_bays)-.5);
    };
    const unsigned light_mode=paid_local?2U:civic?1U:0U;
    const unsigned light_count=station_light_count(static_cast<float>(length),light_mode);
    for (unsigned light_index=0;light_index<light_count;++light_index) {
        // Four retains both 3-car layouts exactly. Longer roofs bound the
        // unlit terminal section too, rather than keeping a growing 6% margin.
        const double u=station_light_position(static_cast<float>(length),light_mode,light_index);
        if (in_well(u,.96)) continue;
        // Long-roof light and post modules can coincide. Keep the complete
        // housing below the transverse lower flange, with continuous hangers.
        // The four original short-roof fittings are already between posts.
        const double drop=paid_local || light_count>4U?.08:0.0;
        part(u,.57,3.025-drop,1.92,.23,.095,case_color);
        part(u,.57,3.006-drop,1.73,.145,.024,light,rail_station_warm_light_surface);
        if (lod==CorridorRenderLod::Near)
            for (double end:{-.72,.72}) {
                part(u+end,.57,3.12-drop,.035,.045,.23+drop,steel);
                if(paid_local || central_detail) {
                    part(u+end,.57,3.325,.15,.12,.025,steel);
                    part(u+end,.57,3.10-drop,.10,.09,.025,steel);
                }
            }
    }
    if (lod==CorridorRenderLod::Near) {
        const auto span=[&](double start,double end) {
            if (end<=start) return;
            const double u=(start+end)*.5,l=end-start;
            // A real I section: narrow web and separate projecting flanges.
            part(u,0,3.06,l,.065,.23,steel);
            for (double y:{3.025,3.29}) part(u,0,y,l,.29,.035,edge);
            part(u,-.29,3.24,l,.045,.045,dark);
            // Thin purlins give the sheet underside a readable construction.
            for (double side:{-1.,1.})
                part(u,side*half_width*.63,3.30,l,.065,.05,steel);
        };
        if (civic) { span(-length*.5,std::min(-8.9,length*.5));
            span(std::max(2.6,-length*.5),length*.5); }
        else if (paid_local) {
            span(-length*.5,std::min(rail::local_station_access::roof_well_first,length*.5));
            span(std::max(rail::local_station_access::roof_well_last,-length*.5),length*.5);
        } else span(-length*.5,length*.5);
        unsigned detailed_joints=0;
        for (unsigned bay=0;bay<roof_bays;++bay) {
            const double u=post_along(bay);
            if (in_well(u,.16)) continue;
            // The existing transverse member becomes an I-beam; small knee
            // braces transfer its load to the centre post, above head height.
            for (double y:{3.075,3.285}) part(u,0,y,.28,half_width*1.60,.035,edge);
            for (double side:{-1.,1.})
                beam(u,side*.10,2.57,u,side*half_width*.55,3.075,.07,.075,steel);
            // Only two connection assemblies per platform carry individual
            // bolts and column flanges. This does not grow with station length.
            // Local bays 1/3 leave the first post's camera bracket clear.
            const bool detailed_bay=local_h_columns?bay%2U==1U:bay%3U==0U;
            if (detailed_joints>=2U || !detailed_bay) continue;
            ++detailed_joints;
            if (local_h_columns) {
                // The plate and four anchors stay inside the original 160 mm
                // post envelope. Anchors occupy the H recesses, not its web.
                for(double du:{-.048,.048}) for(double dv:{-.031,.031})
                    append_station_hex_head(mesh,x+tx*(u+du)+nx*dv,z+tz*(u+du)+nz*dv,
                        elevation+.12,heading,true,1.,.014,.015,edge);
                for(double side:{-1.,1.}) {
                    part(u,side*.086,2.87,.14,.012,.34,steel);
                    // Both rows remain below the longitudinal lower flange
                    // at 3.025 (the transverse flange is higher at 3.075).
                    for(double y:{2.90,2.98})
                        append_station_hex_head(mesh,x+tx*u+nx*side*.092,z+tz*u+nz*side*.092,
                            elevation+y,heading,false,side,.021,.012,edge);
                }
                continue;
            }
            for (double side:{-1.,1.}) {
                part(u,side*.105,.12,.27,.045,3.16,edge);
                part(u,side*.143,2.90,.32,.030,.34,steel);
                for (double du:{-.095,.095}) for (double y:{2.96,3.14})
                    part(u+du,side*.164,y,.038,.026,.038,edge);
            }
        }
        // Repeat complete mounted groups every eight structural bays, never
        // scale up the speaker/camera or leave a long extension unequipped.
        // Each group is attached to a real post and avoids civic openings.
        unsigned next_equipment_bay=0U;
        for (unsigned bay=0;bay<roof_bays;++bay) {
            const double u=post_along(bay);
            if (bay<next_equipment_bay || in_well(u,.55)) continue;
            part(u,-.18,1.06,.33,.19,.46,case_color);
            part(u,-.285,1.11,.265,.025,.35,steel);
            part(u+.10,-.306,1.27,.035,.023,.09,dark);
            part(u-.07,-.135,1.52,.045,.045,1.72,dark);
            part(u-.07,-.21,3.21,.045,.19,.045,dark);
            part(u,-.20,2.61,.08,.30,.085,steel);
            const auto horn_first=mesh.vertices.size();
            product::Builder horn{mesh,x+tx*u,elevation,z+tz*u,heading,
                rail_station_visual_code,rail_station_painted_metal_surface<<road_render_surface_shift};
            const product::Color horn_color{case_color[0],case_color[1],case_color[2],1};
            const std::array<product::Point,4> throat{{
                {-.06,2.72,-.44},{.06,2.72,-.44},{.06,2.72,-.34},{-.06,2.72,-.34}}};
            const std::array<product::Point,4> mouth{{
                {-.17,2.46,-.57},{.17,2.46,-.57},{.17,2.46,-.29},{-.17,2.46,-.29}}};
            for (unsigned corner=0;corner<4U;++corner) {
                const unsigned next=(corner+1U)%4U;
                horn.quad(throat[corner],throat[next],mouth[next],mouth[corner],horn_color);
            }
            horn.quad(mouth[0],mouth[1],mouth[2],mouth[3],{dark[0],dark[1],dark[2],1});
            // Packed actor normals are decoded only for traffic 30/31/50.
            // Station 29 must keep profile zero to use its painted-metal path.
            for(auto i=horn_first;i<mesh.vertices.size();++i) {
                mesh.vertices[i].road_profile=0U;
                mesh.vertices[i].road_flags&=~product::smooth_normal_flag;
            }
            part(u,.25,2.90,.07,.43,.075,steel);
            part(u+.02,.47,2.80,.39,.19,.17,case_color);
            part(u+.13,.47,2.97,.48,.25,.03,edge);
            part(u+.224,.47,2.835,.025,.115,.09,lens);
            if(paid_local || central_detail) {
                station_photo::Builder fittings{mesh,x,elevation,z,heading};
                const std::array<station_photo::Point,7> conduit{{
                    {u+.12,1.51,-.14},{u+.12,2.75,-.14},{u+.16,2.85,-.14},
                    {u+.24,2.91,-.14},{u+.31,2.91,-.14},{u+.37,3.015,-.14},
                    {u+.37,3.23,-.29}}};
                fittings.path(conduit,.015,station_photo::black,6);
                for(double y:{1.77,2.40})fittings.box(u+.09,-.14,y,.10,.18,.035,station_photo::steel);
                fittings.box(u+.37,-.29,3.19,.11,.07,.08,station_photo::steel);
            }
            if(central_detail) {
                station_photo::Builder plumbing{mesh,x,elevation,z,heading};
                const std::array<station_photo::Point,5> drain{{
                    {u,3.33,-half_width*.86},{u,3.12,-half_width*.86},
                    {u,2.65,-.24},{u,.18,-.24},{u,.08,-.34}}};
                plumbing.path(drain,.035,station_photo::steel,6);
                for(double y:{.35,1.65,2.50})plumbing.box(u,-.20,y,.14,.15,.045,station_photo::steel);
            }
            next_equipment_bay=bay+8U;
        }
    }
    for (auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material |= rail_station_equipment_marker;
}

// A shared entrance vocabulary, with the facade normal pointing outward.
// Civic sliding leaves are parked at the jambs, preserving all three gate
// lanes and the existing through-lobby sightline. Local halls use two leaves.
void append_station_entrance_equipment(RoadRenderMesh& mesh,double x,double z,
    double elevation,double heading,double portal_width,bool civic,
    double canopy_width,double canopy_depth,double canopy_offset,CorridorRenderLod lod) {
    if (lod!=CorridorRenderLod::Near) return;
    const auto first=mesh.vertices.size();
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const float charcoal[]{.18F,.21F,.21F,1}, metal[]{.47F,.50F,.48F,1};
    const float glass[]{.11F,.24F,.27F,1}, light[]{1.F,.87F,.68F,1};
    const auto part=[&](double u,double v,double y,double l,double w,double h,
                        const float* tint,std::uint32_t surface=rail_station_painted_metal_surface) {
        oriented_prism(mesh,x+tx*u+nx*v,z+tz*u+nz*v,elevation+y,heading,
            l,w,h,tint,rail_station_visual_code,surface<<road_render_surface_shift);
    };
    const double top=civic?2.94:2.38;
    for (double side:{-1.,1.}) {
        part(side*(portal_width*.5-.045),.01,.16,.09,.13,top-.16,charcoal);
        const double leaf_width=civic?.72:(portal_width-.20)*.5;
        const double center=side*(civic?portal_width*.5-.48:leaf_width*.5+.018);
        part(center,.045,.23,leaf_width,.035,top-.36,glass,rail_station_glazing_light_surface);
        for (double end:{-1.,1.})
            part(center+end*(leaf_width*.5-.018),.077,.19,.036,.045,top-.25,metal);
        for (double y:{.19,1.04,top-.10})
            part(center,.082,y,leaf_width,.05,.046,metal);
        part(center-side*(leaf_width*.5-.09),.135,1.02,.028,.065,.32,charcoal);
        // Wall sconces have a mounting plate, dark top/bottom caps, and a
        // narrow luminous core, matching the entrance photograph's scale.
        const double lamp_u=side*(portal_width*.5-.06);
        part(lamp_u,.10,1.91,.15,.13,.45,metal);
        part(lamp_u,.18,1.985,.105,.11,.29,light,rail_station_warm_light_surface);
        for (double y:{1.95,2.275}) part(lamp_u,.18,y,.14,.14,.048,charcoal);
    }
    part(0,.03,top-.055,portal_width,.18,.14,metal);
    const double roof_y=civic?3.11:2.47;
    if (!civic) part(0,canopy_offset,roof_y,canopy_width,canopy_depth,.24,charcoal);
    // Folded deep fascia and a recessed soffit make the canopy a fabricated
    // object. Everything stays inside the topology-owned canopy footprint.
    part(0,canopy_offset+canopy_depth*.5-.04,roof_y,
        canopy_width,.08,.30,charcoal);
    for (double side:{-1.,1.})
        part(side*(canopy_width*.5-.04),canopy_offset,roof_y,.08,canopy_depth,.30,charcoal);
    const unsigned ribs=civic?7U:3U;
    for (unsigned i=0;i<ribs;++i) {
        const double u=canopy_width*((i+.5)/ribs-.5)*.94;
        part(u,canopy_offset,roof_y-.025,.035,canopy_depth-.16,.035,metal);
    }
    if (civic) {
        part(-2.7,.25,2.78,.07,.45,.07,metal);
        part(-2.7,.48,2.66,.36,.18,.15,metal);
        part(-2.505,.48,2.69,.035,.105,.075,charcoal);
        part(0,.09,3.045,portal_width,.045,.045,charcoal);
    }
    for (auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material |= rail_station_equipment_marker;
}

void append_local_paid_station_access(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod);
void append_island_station_concourse(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod);

// Side-platform access stays within LocalThreeCar's 75 x 22 m reservation.
// A solid landing actually touches the platform edge; eight filled risers
// join it to the entrance apron without crossing either running track.
void append_local_station_access(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod) {
    if (station.layout == rail::RailStationLayout::LegacyCompact ||
        rail::rail_station_has_civic_concourse(station)) return;
    if (rail::local_station_access::enabled(station)) {
        append_local_paid_station_access(mesh,station,heading,elevation,lod);
        return;
    }
    const float concrete[]{.55F,.55F,.51F,1}, metal[]{.34F,.39F,.39F,1};
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const auto first=mesh.vertices.size();
    const auto part=[&](double u,double v,double y,double length,double width,double height,
                        const float* tint,std::uint32_t surface=rail_station_concrete_surface) {
        oriented_prism(mesh,station.x+tx*u+nx*v,station.z+tz*u+nz*v,elevation+y,
            heading,length,width,height,tint,rail_station_visual_code,surface<<road_render_surface_shift);
    };
    const unsigned platforms=std::max(1U,std::min(station.platforms,8U));
    for (unsigned platform=0;platform<platforms;++platform) {
        const double offset=rail::rail_station_platform_offset(station.layout,platform,platforms);
        const double side=offset<0?-1.0:1.0;
        const double edge=std::abs(offset)+rail::rail_station_platform_half_width(station.layout);
        // The inner edge overlaps the platform by a centimetre, avoiding a
        // light leak between independently generated solids.
        const double landing_width=9.20-edge+.01;
        part(6.15,side*(edge+9.20-.01)*.5,.10,2.80,landing_width,
            rail::rail_station_boarding_height-.10,concrete);
        part(8.30,side*8.45,.04,9.00,4.70,.12,concrete);
        for (unsigned step=0;step<8;++step) {
            const double top=.16+(rail::rail_station_boarding_height-.16)*(step+1)/8.0;
            part(10.35-(step+.5)*.35,side*8.35,.10,.35,1.60,top-.10,concrete);
        }
        if (lod!=CorridorRenderLod::Far) {
            const RailPathSample bottom{station.x+tx*10.35+nx*side*8.35,
                station.z+tz*10.35+nz*side*8.35,elevation+.16};
            const RailPathSample top{station.x+tx*7.55+nx*side*8.35,
                station.z+tz*7.55+nz*side*8.35,elevation+rail::rail_station_boarding_height};
            for(double rail_side:{-1.0,1.0}) {
                offset_prism(mesh,bottom,top,rail_side*.85,.035,.90,.065,metal,
                    rail_station_visual_code,0U,rail_station_painted_metal_surface<<road_render_surface_shift);
                for(double u:{7.55,10.35}) {
                    const double y=u<8?rail::rail_station_boarding_height:.16;
                    part(u,side*8.35+rail_side*.85,y,.07,.07,.90,metal,
                        rail_station_painted_metal_surface);
                }
            }
        }
    }
    // The ticket hall has a supported foundation and an end-facing entrance;
    // the outboard side is intentionally kept inside the narrow reservation.
    const auto hall=rail::rail_station_site_layout(station,heading).hall;
    oriented_prism(mesh,hall.center_x,hall.center_z,elevation-.06,heading,
        hall.width+.4,hall.depth+.2,.22,concrete,rail_station_visual_code,
        rail_station_concrete_surface<<road_render_surface_shift);
    for (auto v=first;v<mesh.vertices.size();++v)
        mesh.vertices[v].asset_material |= rail_station_access_marker;
}

// Only the ordinary Local layout has a defined rear-side approach on both
// platforms. Civic stations enter through their concourse and Central uses
// island platforms: neither may inherit a fence on its boarding edges.
void append_local_station_boundary(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod) {
    if (station.layout != rail::RailStationLayout::LocalThreeCar ||
        station.document_revision.bound() ||
        station.elevation_mode == rail::RailElevationMode::Underground ||
        rail::rail_station_has_civic_concourse(station)) return;
    const auto first = mesh.vertices.size();
    const auto spec = rail::rail_station_spec(station);
    const auto hall = rail::rail_station_site_layout(station, heading).hall;
    const double tx = std::cos(heading), tz = std::sin(heading), nx = -tz, nz = tx;
    const double hall_u = (hall.center_x - station.x) * tx + (hall.center_z - station.z) * tz;
    const double hall_v = (hall.center_x - station.x) * nx + (hall.center_z - station.z) * nz;
    const double deck = rail::rail_station_boarding_surface_height(station.layout);
    const bool paid_local=rail::local_station_access::enabled(station);
    const auto lift_port=station_module_geometry::landing_port(station,rail::RailStationModuleAccess::Paid);
    constexpr double post_half_width = .06;
    const double opening_first = paid_local?rail::local_station_access::paid_exit_first:4.75;
    const double opening_last = paid_local?rail::local_station_access::paid_exit_last:7.55;
    // End post feet remain wholly supported by the platform slab.
    const double half_length = spec.platform_length * .5 - post_half_width;
    const double half_width = rail::rail_station_platform_half_width(station.layout);
    const float concrete[]{.55F, .56F, .52F, 1.F};
    const float coping[]{.64F, .65F, .60F, 1.F};
    const float metal[]{.34F, .40F, .39F, 1.F};
    const float wire[]{.43F, .49F, .47F, 1.F};
    const auto part = [&](double u, double v, double y, double length, double width,
                          double height, const float* tint,
                          std::uint32_t surface = rail_station_painted_metal_surface) {
        oriented_prism(mesh, station.x + tx * u + nx * v,
            station.z + tz * u + nz * v, elevation + y, heading,
            length, width, height, tint, rail_station_visual_code,
            surface << road_render_surface_shift);
    };
    std::vector<std::array<double, 2>> posts;
    const auto post = [&](double u, double v) {
        // Rear spans and end returns share a real corner post, not coplanar
        // duplicate prisms. Post count grows with the bounded 3–15-car preset.
        for (const auto& existing : posts)
            if (std::abs(existing[0] - u) < .001 && std::abs(existing[1] - v) < .001) return;
        posts.push_back({u, v});
        part(u, v, deck, .12, .12, .075, metal);
        part(u, v, deck + .075, .075, .075, 1.745, metal);
    };
    const auto fence_run = [&](double u0, double v0, double u1, double v1) {
        const double length = std::hypot(u1 - u0, v1 - v0);
        if (length <= .15) return;
        const double du = (u1 - u0) / length, dv = (v1 - v0) / length;
        const auto member = [&](double a, double ya, double b, double yb,
                                double thickness, const float* tint,
                                std::uint32_t surface = rail_station_painted_metal_surface) {
            const double au = u0 + du * a, av = v0 + dv * a;
            const double bu = u0 + du * b, bv = v0 + dv * b;
            const RailPathSample start{station.x + tx * au + nx * av,
                station.z + tz * au + nz * av, elevation + deck + ya};
            const RailPathSample end{station.x + tx * bu + nx * bv,
                station.z + tz * bu + nz * bv, elevation + deck + yb};
            offset_prism(mesh, start, end, 0.0, thickness * .5, 0.0,
                thickness, tint, rail_station_visual_code, 0U,
                surface << road_render_surface_shift);
        };
        // An anchored curb and continuous top rail survive at city LOD. No
        // opaque infill replaces the open wire when detail is removed.
        member(0.0, 0.0, length, 0.0, .10, concrete, rail_station_concrete_surface);
        member(0.0, 1.76, length, 1.76, .06, metal);
        const unsigned panels = std::max(1U, static_cast<unsigned>(std::ceil(
            length / (lod == CorridorRenderLod::Far ? 6.5 : 3.25))));
        for (unsigned panel = 0; panel <= panels; ++panel)
            post(u0 + du * length * panel / panels, v0 + dv * length * panel / panels);
        if (lod == CorridorRenderLod::Far) return;
        member(0.0, .22, length, .22, .045, metal);
        if(paid_local && std::abs(u1-u0)<.001) {
            // Closed service gate at the platform end. Its hinge/latch and
            // prohibition plate identify restricted maintenance access, never
            // a new public crossing or an unpaid way around the ticket hall.
            member(.10,.40,length-.10,.40,.055,wire);
            for(double at=.17;at<length-.10;at+=lod==CorridorRenderLod::Near?.17:.48)
                part(u0+du*at,v0+dv*at,deck+.26,.028,.028,1.52,metal);
            station_photo::Builder gate{mesh,station.x,elevation,station.z,heading,
                rail_station_boundary_marker};
            const double center=(v0+v1)*.5;
            gate.box(u0,center,deck+.85,.085,.62,.58,{.81F,.82F,.75F,1});
            if(lod==CorridorRenderLod::Near) {
                for(double face:{-1.,1.}) {
                    const double u=u0+face*.044;
                    const double y=deck+1.14;
                    const station_photo::Color red{.73F,.07F,.045F,1};
                    const auto panel=[&](double bottom,double top,double bw,double tw,station_photo::Color tint) {
                        std::array<station_photo::Point,4> points{station_photo::Point{u,y+bottom,center-bw},
                            {u,y+top,center-tw},{u,y+top,center+tw},{u,y+bottom,center+bw}};
                        if(face<0)std::reverse(points.begin(),points.end());
                        gate.face(points,tint,rail_station_matte_sign_surface);
                    };
                    panel(-.20,-.10,.12,.21,red);panel(-.10,.10,.21,.21,red);panel(.10,.20,.21,.12,red);
                    const double front=u+face*.002;
                    std::array<station_photo::Point,4> bar{station_photo::Point{front,y-.035,center-.15},
                        {front,y+.035,center-.15},{front,y+.035,center+.15},{front,y-.035,center+.15}};
                    if(face<0)std::reverse(bar.begin(),bar.end());
                    gate.face(bar,{.95F,.95F,.88F,1},rail_station_matte_sign_surface);
                }
                for(double y:{.44,1.36})gate.box(u0,(v0+v1)*.5+dv*(length*.5-.11),deck+y,.10,.13,.07,station_photo::steel);
                gate.box(u0,(v0+v1)*.5-dv*(length*.5-.14),deck+.94,.10,.13,.12,station_photo::steel);
            }
            return;
        }
        for (unsigned panel = 0; panel < panels; ++panel) {
            // Strand ends overlap the actual post and rail faces slightly,
            // so the wire has attachments instead of floating inside a frame.
            const double begin = length * panel / panels + .032;
            const double end = length * (panel + 1U) / panels - .032;
            const double width = end - begin;
            constexpr double bottom = .25, height = 1.52;
            const double middle_u=u0+du*(begin+end)*.5;
            const bool bench_picket=paid_local && std::abs(v1-v0)<.001 &&
                v0*hall_v<0. && std::abs(middle_u)<4.0;
            if(bench_picket) {
                // A close-set vertical railing belongs behind the waiting
                // bench; the long site perimeter retains secure wire mesh.
                for(double a=begin;a<end;a+=lod==CorridorRenderLod::Near?.145:.42)
                    part(u0+du*a,v0+dv*a,deck+bottom,.023,.023,height,metal);
                continue;
            }
            const double pitch = lod == CorridorRenderLod::Near ? .32 : .90;
            const double thickness = lod == CorridorRenderLod::Near ? .012 : .018;
            // Clip each diagonal strand once against a panel rectangle. This
            // makes a real open diamond mesh, O(width + height), rather than
            // emitting four little prisms for every diamond cell. Panel size
            // and pitch keep cost linear in the bounded platform length.
            const int strands = static_cast<int>(std::ceil((width + height) / pitch));
            for (double slope : {-1.0, 1.0}) {
                for (int strand = 1; strand < strands; ++strand) {
                    const double intercept = -width + strand * pitch;
                    const double a = std::max(0.0, -intercept);
                    const double b = std::min(width, height - intercept);
                    if (b - a <= .025) continue;
                    const double ya = slope > 0.0 ? a + intercept : height - a - intercept;
                    const double yb = slope > 0.0 ? b + intercept : height - b - intercept;
                    member(begin + a, bottom + ya, begin + b, bottom + yb, thickness, wire);
                }
            }
        }
    };
    const auto fence = [&](double u0,double v0,double u1,double v1) {
        if(station_module_geometry::has_lifts(station) && std::abs(v1-v0)<.001 &&
            u0<lift_port.last &&
            u1>lift_port.first) {
            // Only the installed paid lift opens the rear enclosure. Its
            // supported link and side guards continue the secure boundary.
            fence_run(u0,v0,std::min(u1,lift_port.first),v1);
            fence_run(std::max(u0,lift_port.last),v0,u1,v1);
        } else fence_run(u0,v0,u1,v1);
    };
    const unsigned platforms = std::max(1U, std::min(station.platforms, spec.platforms));
    for (unsigned platform = 0; platform < platforms; ++platform) {
        const double offset = rail::rail_station_platform_offset(station.layout, platform, platforms);
        const double side = offset < 0.0 ? -1.0 : 1.0;
        const double rear = std::abs(offset) + half_width - post_half_width;
        const double inner = std::abs(offset) - half_width + .09;
        const double hall_inner = side * hall_v - hall.depth * .5;
        const double wall_first = std::max(-half_length, hall_u - hall.width * .5);
        const double wall_last = std::min(paid_local?half_length:opening_first-.02,
            hall_u + hall.width * .5);
        // The current hall stops 35 cm short of the slab. A supported solid
        // return fills that actual gap and overlaps its face by 2 cm; it is
        // not a free-standing wall pretending to be part of a distant hall.
        const bool joins_hall = side * hall_v > 0.0 && hall_inner >= rear &&
            hall_inner - rear <= .65 && wall_last > wall_first;
        if (joins_hall) {
            // Stand 5 mm proud of the terminal post foot: its embedded half
            // cannot leave a coplanar exposed metal face on the masonry.
            const double wall_inner = rear - post_half_width - .005;
            const double wall_outer = hall_inner + .02;
            const double v = side * (wall_inner + wall_outer) * .5;
            const double width = wall_outer - wall_inner;
            for(const auto span:std::array<std::array<double,2>,2>{{
                    {wall_first,paid_local?opening_first:wall_last},
                    {paid_local?opening_last:wall_last,wall_last}}}) {
                const double u=(span[0]+span[1])*.5,length=span[1]-span[0];
                if (length<=0.) continue;
                part(u,v,-.04,length,width,deck+.04,concrete,rail_station_concrete_surface);
                part(u,v,deck,length,width,1.80,concrete,rail_station_concrete_surface);
                part(u,v,deck+1.80,length,width,.05,coping,rail_station_concrete_surface);
            }
            fence(-half_length, side * rear, wall_first, side * rear);
            if(paid_local)fence(wall_last,side*rear,half_length,side*rear);
            else if(wall_last+post_half_width<opening_first-post_half_width-.02)
                fence(wall_last+post_half_width,side*rear,opening_first-post_half_width-.02,side*rear);
        } else {
            // The former rear stair openings are closed on both platforms.
            // Only the hall-side, paid portal above can interrupt this line.
            fence(-half_length,side*rear,
                paid_local?half_length:opening_first-post_half_width-.02,side*rear);
        }
        if(!paid_local)fence(opening_last+post_half_width+.02,side*rear,half_length,side*rear);
        // End barriers stay wholly on the slab, beyond the tactile strip's
        // endpoints. There is deliberately no longitudinal track-side fence.
        for (double end : {-1.0, 1.0})
            fence(end * half_length, side * rear, end * half_length, side * inner);
    }
    for (auto vertex = first; vertex < mesh.vertices.size(); ++vertex)
        mesh.vertices[vertex].asset_material |= rail_station_boundary_marker;
}

// Cache source-font runs per mesh-building worker, with bounded glyph reuse.
// Coarse is unchanged at distance; Fine preserves one-pixel Near strokes.
const ui::WorldTextShape& rail_text_shape(std::string_view text,
    ui::WorldTextDetail detail=ui::WorldTextDetail::Coarse) {
    thread_local ui::WorldTextShapeCache cache;
    return cache.shape(ui::UiFontSystem::thread_instance(),text,detail);
}

// Baseline-centred, outward-facing text in a vertical world plane.
void rail_name_text(RoadRenderMesh& mesh, std::string_view text, double x, double z,
    double y, double heading, double width, double height, const float* ink,
    std::uint8_t code, std::uint32_t surface, double relief = 0.0,
    ui::WorldTextDetail detail=ui::WorldTextDetail::Coarse) {
    if (text.empty()) return;
    const auto& shape=rail_text_shape(text,detail);
    if (!(shape.width>0.0)) return;
    const double scale=std::min(width/shape.width,height/64.0);
    const double tx=std::cos(heading),tz=std::sin(heading);
    for (const auto& run:shape.runs) {
        const double left=(run.x-shape.width*.5)*scale;
        const double right=left+run.width*scale;
        const double bottom=y+run.y*scale;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& point:std::array<std::array<double,2>,4>{{
                {left,bottom},{right,bottom},{right,bottom+run.height*scale},{left,bottom+run.height*scale}}}) {
            mesh.vertices.push_back({{static_cast<float>(x+tx*point[0]),static_cast<float>(point[1]),
                static_cast<float>(z+tz*point[0])},{ink[0],ink[1],ink[2],ink[3]},
                {static_cast<float>(point[0]),static_cast<float>(point[1]-y)},0U,
                surface<<road_render_surface_shift,rail_name_text_marker});
            mesh.structural_values.push_back(code);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3,
            base+2,base+1,base,base+3,base+2,base});
        if (relief>0.) {
            // Shallow physical letter returns, using the same actual font runs.
            for (unsigned corner=0;corner<4;++corner) {
                auto back=mesh.vertices[base+corner];
                back.position[0]+=static_cast<float>(-tz*relief);
                back.position[2]+=static_cast<float>(tx*relief);
                for(unsigned c=0;c<3;++c)back.color[c]*=.62F;
                mesh.vertices.push_back(back);mesh.structural_values.push_back(code);
            }
            for(unsigned c=0;c<4;++c) {
                const auto d=(c+1U)%4U;
                mesh.indices.insert(mesh.indices.end(),{base+c,base+d,base+4U+d,
                    base+c,base+4U+d,base+4U+c});
            }
        }
    }
}

std::string station_name_label(std::string_view name) {
    std::string result(name);
    if (!result.empty() && !result.ends_with("駅")) result += "駅";
    return result;
}

#include "engine/graphics/rail_station_island_concourse.inc"

// A close Local station used to repeatedly copy all three growing mesh arrays.
// Seed the visible two-platform geometry once, before the station pass. These
// length-scaled hints cover the ordinary 65--305 m fixtures, not a geometry cap:
// name lettering is counted from the same cached font runs as its emitters.
// Future details still use normal vector growth. Far, service-bearing stations
// and other layouts retain their existing allocation behavior.
void reserve_local_station_mesh(RoadRenderMesh& mesh, const rail::RailNetwork& network,
    const RoadRenderBounds* bounds, CorridorRenderLod lod) {
    if (lod == CorridorRenderLod::Far) return;
    constexpr std::size_t maximum_seed_bytes = 32U * 1024U * 1024U;
    constexpr std::size_t vertex_bytes = sizeof(RoadRenderVertex) + sizeof(std::uint8_t);
    const auto fits_budget = [&](std::size_t vertices, std::size_t indices) {
        const auto vertex_capacity = std::max(vertices, mesh.vertices.capacity());
        const auto index_capacity = std::max(indices, mesh.indices.capacity());
        const auto structural_capacity = std::max(vertices, mesh.structural_values.capacity());
        if (vertex_capacity > maximum_seed_bytes / sizeof(RoadRenderVertex)) return false;
        const auto remaining = maximum_seed_bytes - vertex_capacity * sizeof(RoadRenderVertex);
        return structural_capacity <= remaining &&
            index_capacity <= (remaining - structural_capacity) / sizeof(std::uint32_t) &&
            vertices <= mesh.vertices.max_size() &&
            vertices <= mesh.structural_values.max_size() &&
            indices <= mesh.indices.max_size();
    };
    std::size_t vertex_count = mesh.vertices.size();
    std::size_t index_count = mesh.indices.size();
    const bool near = lod == CorridorRenderLod::Near;
    bool has_local_station = false;
    // Complete an allocation-free eligibility pass before touching any label or
    // font cache. Even tiny temporary allocations can perturb later large-buffer
    // reuse, so rejected mixed/service chunks must retain the original path.
    for (const auto& station : network.stations()) {
        if (!station_in_bounds(network, station, bounds)) continue;
        if (!rail::local_station_access::enabled(station) || station.platforms != 2U) return;
        // The measured legacy reserve budget excludes installed accessories.
        // Preserve its exact empty-station path until module budgets are profiled.
        if (!station.modules.empty()) return;
        // Service labels, neighboring names and boarding marks have a separate
        // variable budget. Keep their established growth path until measured.
        for (const auto& service : network.services())
            for (const auto& stop : service.stop_points)
                if (stop.station_id == station.id) return;
        const double length = rail::rail_station_spec(station).platform_length;
        if (!std::isfinite(length) || length < 65.0 || length > 305.0) return;
        const auto metres = static_cast<std::size_t>(std::ceil(length));
        const std::size_t station_vertices = near ? 25000U + 300U * metres :
            6000U + 135U * metres;
        const std::size_t station_indices = near ? 80000U + 1200U * metres :
            24000U + 510U * metres;
        if (vertex_count > maximum_seed_bytes / vertex_bytes - station_vertices ||
            index_count > maximum_seed_bytes / sizeof(std::uint32_t) - station_indices)
            return;
        vertex_count += station_vertices;
        index_count += station_indices;
        has_local_station = true;
    }
    // A crowded/unbounded view whose geometry alone exceeds the cap also
    // returns without allocating name strings or touching the font cache.
    if (!has_local_station || !fits_budget(vertex_count, index_count)) return;
    if (near) for (const auto& station : network.stations()) {
        if (!station_in_bounds(network, station, bounds)) continue;
        const auto label = station_name_label(station.name);
        auto scalars = ui::utf8_to_codepoints(label);
        if (scalars.size() > ui::WorldTextShapeCache::max_scalars) {
            scalars.resize(ui::WorldTextShapeCache::max_scalars - 1U);
            scalars.push_back(0x2026U);
        }
        // Never preload glyphs to estimate capacity. Cold/unknown labels keep
        // the original atlas insertion and fallback order. Existing glyphs
        // may be shaped safely without expanding the font atlas.
        const auto& font = ui::UiFontSystem::thread_instance();
        for (const auto scalar : scalars)
            if (font.find(scalar) == nullptr) return;
        const auto name_runs = rail_text_shape(label, ui::WorldTextDetail::Fine).runs.size();
        // Four two-sided platform labels (4/12 per run) and one hall label
        // with physical returns (8/36). Count runs, never UTF-8 bytes/chars.
        if (name_runs > maximum_seed_bytes / (24U * vertex_bytes + 84U * sizeof(std::uint32_t)))
            return;
        const auto name_vertices = 24U * name_runs;
        const auto name_indices = 84U * name_runs;
        if (name_vertices > maximum_seed_bytes / vertex_bytes ||
            name_indices > maximum_seed_bytes / sizeof(std::uint32_t) ||
            vertex_count > maximum_seed_bytes / vertex_bytes - name_vertices ||
            index_count > maximum_seed_bytes / sizeof(std::uint32_t) - name_indices)
            return;
        vertex_count += name_vertices;
        index_count += name_indices;
    }
    // New fittings have fixed source geometry and bounded per-post instances.
    // Count their cached lettering exactly instead of forcing a second vector
    // doubling. The base hint above gives up 2k of its former unused 65m
    // headroom; the measured fittings now have their own explicit allowance.
    for (const auto& station : network.stations()) {
        if (!station_in_bounds(network, station, bounds)) continue;
        const auto items = rail::station_static_equipment::layout(station);
        const auto plates = static_cast<std::size_t>(std::count_if(items.begin(),items.end(),
            [](const auto& item) { return item.kind == rail::station_static_equipment::Kind::VerticalNameplate; }));
        std::size_t extra_vertices = near ? 2504U + 112U * plates : 384U + 16U * plates;
        std::size_t extra_indices = near ? 12000U + 504U * plates : 2304U + 96U * plates;
        if (near) {
            const auto& font = ui::UiFontSystem::thread_instance();
            const auto cached_runs = [&](std::string_view text, std::size_t& runs) {
                for (const auto scalar : ui::utf8_to_codepoints(text))
                    if (font.find(scalar) == nullptr) return false;
                runs += rail_text_shape(text,ui::WorldTextDetail::Fine).runs.size();
                return true;
            };
            std::size_t fixed_runs = 0U, plate_runs = 0U;
            for (const auto label : {"TICKETS","INFORMATION","出口","EXIT"})
                if (!cached_runs(label,fixed_runs)) return;
            const auto label = station_static_equipment::name_label(station.name);
            if (label.stack) {
                for (const auto scalar : ui::utf8_to_codepoints(label.text)) {
                    const std::array<std::uint32_t,1> one{scalar};
                    if (!cached_runs(ui::codepoints_to_utf8(one),plate_runs)) return;
                }
            } else if (!cached_runs(label.text,plate_runs)) return;
            const auto runs = fixed_runs + plate_runs * plates;
            if (runs > maximum_seed_bytes / (4U * vertex_bytes + 12U * sizeof(std::uint32_t))) return;
            extra_vertices += 4U * runs;
            extra_indices += 12U * runs;
        }
        if (extra_vertices > maximum_seed_bytes / vertex_bytes ||
            extra_indices > maximum_seed_bytes / sizeof(std::uint32_t) ||
            vertex_count > maximum_seed_bytes / vertex_bytes - extra_vertices ||
            index_count > maximum_seed_bytes / sizeof(std::uint32_t) - extra_indices) return;
        vertex_count += extra_vertices;
        index_count += extra_indices;
    }
    if (!fits_budget(vertex_count, index_count)) return;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
}

// Adjacent labels come only from a real active service using this platform.
// An unserved platform still has a physical number, but no invented route.
std::string station_adjacent_label(const rail::RailNetwork& network,
    const rail::RailStation& station, unsigned platform, int track_index=-1) {
    const auto station_name=[&](rail::RailStationId id) -> std::string {
        const auto found=std::find_if(network.stations().begin(),network.stations().end(),
            [id](const auto& value){return value.id==id;});
        return found==network.stations().end()?std::string{}:found->name;
    };
    for (const auto& service:network.services()) {
        if (service.state!=rail::RailOperatingState::Active || service.assigned_trainsets==0U) continue;
        for (std::size_t i=0;i<service.stop_points.size();++i) {
            const auto& stop=service.stop_points[i];
            if(stop.station_id!=station.id ||
                (i<service.stopping_pattern.size() && !service.stopping_pattern[i])) continue;
            const unsigned served_platform=station.layout==rail::RailStationLayout::CentralTenCar?
                stop.track_index/2:station.layout==rail::RailStationLayout::IslandTwoTrack?0U:stop.track_index;
            if (served_platform!=platform || (track_index>=0 && stop.track_index!=static_cast<unsigned>(track_index))) continue;
            std::string previous,next;
            for(std::size_t k=i;k>0 && previous.empty();) {
                --k;
                if(k<service.stopping_pattern.size() && !service.stopping_pattern[k])continue;
                if(service.stop_points[k].station_id!=station.id)
                    previous=station_name(service.stop_points[k].station_id);
            }
            for(std::size_t k=i+1;k<service.stop_points.size() && next.empty();++k) {
                if(k<service.stopping_pattern.size() && !service.stopping_pattern[k])continue;
                if(service.stop_points[k].station_id!=station.id)
                    next=station_name(service.stop_points[k].station_id);
            }
            if(!previous.empty() || !next.empty())
                return (previous.empty()?std::string{}:"< "+previous)+
                    (!previous.empty() && !next.empty()?"   |   ":"")+
                    (next.empty()?std::string{}:next+" >");
        }
    }
    return {};
}

// One small, matte platform-number guide faces both approaches along the
// track. Its face plane is transverse, unlike the existing long service
// board. Only ordinary Local Near calls this: one fixed, clear positive bay
// away from stairs [4.75,7.55], nameboard [7.7,11.0], and the lamp at 13.299.
void append_local_hanging_guide(RoadRenderMesh& mesh,const rail::RailStation& station,
    unsigned platform,double lateral,double deck_y,double heading,double along) {
    const auto first=mesh.vertices.size();
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const double x=station.x+tx*along+nx*lateral,z=station.z+tz*along+nz*lateral;
    const double transverse=heading+std::numbers::pi*.5;
    const float metal[]{.31F,.35F,.35F,1}, paint[]{.88F,.89F,.83F,1}, ink[]{.035F,.07F,.075F,1};
    const auto part=[&](double u,double v,double y,double width,double depth,double height,
        const float* color,std::uint32_t surface) {
        oriented_prism(mesh,x+tx*u+nx*v,z+tz*u+nz*v,deck_y+y,transverse,
            width,depth,height,color,rail_station_visual_code,surface<<road_render_surface_shift);
    };
    for(double v:{-.33,.33}) {
        part(0,v,3.00,.026,.026,.35,metal,rail_station_painted_metal_surface);
        part(0,v,3.325,.12,.12,.025,metal,rail_station_painted_metal_surface);
    }
    // Stop below the longitudinal beam's lowest flange at 3.025. The rods
    // rise beside that beam, so neither readable face is pierced by steel.
    station_photo::beveled_box({mesh,x,deck_y,z,heading,
        rail_station_hanging_guide_marker|rail_station_sign_structure_marker},
        0,0,2.60,.08,1.0,.40,.012,{metal[0],metal[1],metal[2],1});
    for(double face:{-1.,1.}) {
        part(face*.043,0,2.625,.94,.008,.35,paint,rail_station_matte_sign_surface);
        // Reverse the opposite baseline in the engine's left-handed camera
        // convention: from +along, screen-right is +lateral. These real font
        // runs use no LED/display/light surface.
        rail_name_text(mesh,std::to_string(platform+1U),x+tx*face*.049,z+tz*face*.049,
            deck_y+2.655,transverse+(face<0?std::numbers::pi:0.),.74,.40,ink,
            rail_station_visual_code,rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
    }
    for(auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_hanging_guide_marker|
            rail_station_sign_structure_marker;
}

// Two roof hangers carry a recessed, double-faced service guide. The content
// is topology-derived static information, not a fictional live departure feed.
void append_station_service_board(RoadRenderMesh& mesh, const rail::RailNetwork& network,
    const rail::RailStation& station, unsigned platform, double along, double lateral,
    double deck_y, double heading, CorridorRenderLod lod, double width_scale = 1.0,
    bool static_information = true,int track_index=-1) {
    const auto first=mesh.vertices.size();
    const double original_c=std::cos(heading),original_s=std::sin(heading);
    const double board_x=station.x+original_c*along-original_s*lateral;
    const double board_z=station.z+original_s*along+original_c*lateral;
    if(rail::local_station_access::enabled(station)) heading+=std::numbers::pi*.5;
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const float metal[]{.20F,.22F,.23F,1}, black[]{.008F,.012F,.017F,1};
    const float white[]{.82F,.92F,.91F,1}, amber[]{1.F,.65F,.18F,1};
    const bool local=rail::local_station_access::enabled(station)||station.layout==rail::RailStationLayout::CentralTenCar;
    const double body_bottom=local?station_information_body_bottom:2.35;
    const double panel_bottom=local?station_information_panel_bottom:2.395;
    const double panel_top=local?station_information_panel_top:2.955;
    const auto part=[&](double a,double n,double y,double length,double depth,double height,
        const float* color,std::uint32_t surface=rail_station_painted_metal_surface) {
        oriented_prism(mesh,board_x+tx*a*width_scale+nx*n,
            board_z+tz*a*width_scale+nz*n,deck_y+y,heading,
            length*width_scale,depth,height,color,rail_station_visual_code,surface<<road_render_surface_shift);
    };
    for(double a:{-1.30,1.30}) {
        part(a,0,3.00,.075,.10,.35,metal);
        part(a,0,3.31,.24,.26,.04,metal);
    }
    if(lod==CorridorRenderLod::Near && rail::local_station_access::enabled(station))
        station_photo::beveled_box({mesh,board_x,deck_y,board_z,heading,
            rail_station_sign_structure_marker},0.,0.,body_bottom,
            3.70*width_scale,.27,station_information_body_top-body_bottom,
            .018,{metal[0],metal[1],metal[2],1});
    else part(0,0,body_bottom,3.70,.27,station_information_body_top-body_bottom,metal);
    for(double face:{-1.,1.}) {
        part(0,face*.143,panel_bottom,3.56,.025,panel_top-panel_bottom,black,0U);
        part(0,face*.160,2.735,3.52,.012,.018,metal);
        if(lod!=CorridorRenderLod::Near) continue;
        if(!static_information && local)continue;
        const auto guide=rail_station_service_guide(network,station,platform,track_index);
        const float stripe[]{guide.color[0],guide.color[1],guide.color[2],1};
        part(-1.69,face*.164,2.785,.045,.015,.125,stripe,rail_station_display_surface);
        const double x=board_x+nx*face*.18;
        const double z=board_z+nz*face*.18;
        const double facing=heading+(face>0?std::numbers::pi:0.);
        const auto detail=rail::local_station_access::enabled(station)?
            ui::WorldTextDetail::Fine:ui::WorldTextDetail::Coarse;
        rail_name_text(mesh,guide.active?guide.line_name:"NO SERVICE",x,z,deck_y+2.79,
            facing,3.20*width_scale,.18,white,rail_station_visual_code,rail_station_display_surface,0.,detail);
        rail_name_text(mesh,guide.active?guide.adjacent_stop:"SERVICE GUIDE",x,z,deck_y+2.57,
            facing,3.25*width_scale,.16,amber,rail_station_visual_code,rail_station_display_surface,0.,detail);
        rail_name_text(mesh,guide.active?guide.interval_label:"--",x,z,deck_y+2.42,
            facing,3.25*width_scale,.105,white,rail_station_visual_code,rail_station_display_surface,0.,detail);
    }
    for(auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_sign_structure_marker;
}

// A slightly bowed, raked cab surface shared by the shell, glazing and LED
// lettering. Keep every layer on the same surface at both ends of a consist.
double commuter_cab_depth(double length, double y, double lateral) {
    return length * .5 + .24 - .13 * std::clamp((y - 1.80) / 1.75, 0.0, 1.0) -
        .075 * std::pow(lateral / 1.42, 2.0);
}

void train_display_text(RoadRenderMesh& mesh, std::string_view text,
    const RailPresetPlacement& p, double length, double end, double side,
    double horizontal, double y, double width, double height, const float* ink) {
    if (text.empty()) return;
    const auto& shape = rail_text_shape(text);
    if (shape.runs.empty() || !(shape.width > 0)) return;
    double bottom = std::numeric_limits<double>::max(), top = -bottom;
    for (const auto& run : shape.runs) {
        bottom = std::min(bottom, run.y);
        top = std::max(top, run.y + run.height);
    }
    const double scale = std::min(width / shape.width, height / std::max(1.0, top - bottom));
    product::Builder glyph{mesh,p.x,p.elevation,p.z,p.heading_radians,rail_train_visual_code,
        vehicle_material_plastic | (rail_train_display_surface << road_render_surface_shift),
        rail_name_text_marker};
    for (const auto& run : shape.runs) {
        const double left = (run.x - shape.width * .5) * scale;
        const double right = left + run.width * scale;
        const double low = (run.y - (top + bottom) * .5) * scale;
        const double high = low + run.height * scale;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& point : std::array<std::array<double,2>,4>{{
                {left,low},{right,low},{right,high},{left,high}}}) {
            const double u = horizontal + point[0], v = y + point[1];
            glyph.lateral = static_cast<float>(u);
            glyph.distance = static_cast<float>(v);
            if (end != 0) {
                // Positive-end text reads toward +lateral; negative-end text
                // reads toward -lateral when viewed from outside the car.
                const double lateral = end * u;
                glyph.vertex({end * (commuter_cab_depth(length,v,lateral) + .018),v,lateral},
                    {end,0,0},{ink[0],ink[1],ink[2],1});
            } else {
                glyph.vertex({-side*u,v,side*1.501},{0,0,side},{ink[0],ink[1],ink[2],1});
            }
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3,
            base+2,base+1,base,base+3,base+2,base});
    }
}

void append_train_names(RoadRenderMesh& mesh, const RailPresetPlacement& placement,
    double length, bool positive_cab, bool negative_cab) {
    auto p=placement;
    p.elevation+=rail::rail_train_contact_height;
    if (p.line_name.empty() && p.destination_name.empty()) return;
    const float ink[]{.86F,.94F,1.F,1.F}, secondary[]{.56F,.72F,.77F,1.F};
    const float backing[]{.008F,.012F,.015F,1.F}, bezel[]{.24F,.27F,.28F,1.F};
    const float local[]{.20F,.92F,.46F,1.F}, rapid[]{1.F,.55F,.12F,1.F}, express[]{1.F,.22F,.17F,1.F};
    const char* type = p.service_type == rail::RailServiceType::Local ? "各停" :
        p.service_type == rail::RailServiceType::Rapid ? "快速" :
        p.service_type == rail::RailServiceType::Express ? "急行" :
        p.service_type == rail::RailServiceType::Freight ? "貨物" : "";
    const float* type_ink = p.service_type == rail::RailServiceType::Rapid ? rapid :
        p.service_type == rail::RailServiceType::Express ? express : local;
    const double tx=std::cos(p.heading_radians),tz=std::sin(p.heading_radians);
    const double nx=-tz,nz=tx;
    const auto display = [&](double end, double side) {
        const bool have_type = *type != '\0' && !p.destination_name.empty();
        if (end==0) train_display_text(mesh,p.line_name,p,length,end,side,0,3.31,1.91,.095,secondary);
        const double baseline=end==0?3.105:3.29;
        if (have_type) train_display_text(mesh,type,p,length,end,side,-.78,baseline,.40,.18,type_ink);
        train_display_text(mesh,p.destination_name.empty()?p.line_name:p.destination_name,
            p,length,end,side,have_type?.26:0,baseline,have_type?1.40:1.94,.19,ink);
    };
    for (double side:{-1.,1.}) {
        const double x=p.x+nx*side*1.48,z=p.z+nz*side*1.48;
        oriented_prism(mesh,x,z,p.elevation+2.965,p.heading_radians,2.18,.024,.455,
            bezel,rail_train_visual_code,vehicle_material_metal);
        oriented_prism(mesh,x+nx*side*.014,z+nz*side*.014,p.elevation+2.985,p.heading_radians,
            2.10,.008,.415,backing,rail_train_visual_code,vehicle_material_plastic);
        display(0,side);
    }
    for (double end:{-1.,1.}) {
        if ((end>0&&!positive_cab)||(end<0&&!negative_cab)) continue;
        display(end,0);
    }
}

// Readable equipment labels without external fonts or texture loading. Text
// orientation is supplied from the outward-facing sign, not world axes.
// Marks are service-derived, never inferred from the platform length or its
// nominal capacity. Authored/unknown/mixed trains deliberately have no marks.
void append_local_boarding_marks(RoadRenderMesh& mesh,const rail::RailNetwork& network,
    const rail::RailStation& station,unsigned platform,double offset,double heading,
    double elevation,CorridorRenderLod lod) {
    if(lod==CorridorRenderLod::Far)return;
    const auto marks=rail::station_boarding_marks(network,station,platform);
    if(!marks.valid)return;
    const double side=offset<0.?-1.:1.;
    const double deck=rail::rail_station_boarding_height;
    const double edge=offset-side*rail::rail_station_platform_half_width(station.layout);
    station_photo::Builder b{mesh,station.x,elevation,station.z,heading,
        rail_station_platform_furniture_marker};
    const station_photo::Color paint{.84F,.85F,.75F,1};
    for(double u:marks.door_offsets) {
        // A 720 mm-wide waiting box centres on each actual doorway. It stays
        // behind the tactile paving and is only paint, with no trip edge.
        for(double end:{-.36,.36})b.box(u+end,edge+side*.81,deck+.012,.035,.27,.002,
            paint,rail_station_matte_sign_surface);
        b.box(u,edge+side*.945,deck+.012,.755,.035,.002,paint,rail_station_matte_sign_surface);
    }
    b.marker=rail_station_equipment_marker;
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const float ink[]{.035F,.055F,.05F,1};
    for(double end:{-1.,1.}) {
        const double u=marks.center_offset+end*marks.front_stop_offset;
        const double v=offset+side*1.23;
        b.box(u,v,deck,.12,.10,.055,station_photo::steel);
        b.box(u,v,deck+.055,.046,.046,2.325,station_photo::steel);
        const auto diamond=[&](double plane,double radius,station_photo::Color tint) {
            std::array<station_photo::Point,4> points{station_photo::Point{plane,deck+2.38-radius,v},
                {plane,deck+2.38,v-radius},{plane,deck+2.38+radius,v},{plane,deck+2.38,v+radius}};
            if(end>0)std::reverse(points.begin(),points.end());
            b.face(points,tint,rail_station_matte_sign_surface);
        };
        diamond(u-end*.025,.22,station_photo::black);
        diamond(u-end*.027,.185,paint);
        if(lod==CorridorRenderLod::Near) {
            const auto first=mesh.vertices.size();
            const double face_u=u-end*.029;
            rail_name_text(mesh,std::to_string(marks.car_count),station.x+tx*face_u+nx*v,
                station.z+tz*face_u+nz*v,elevation+deck+2.30,
                heading-end*std::numbers::pi*.5,.18,.20,ink,rail_station_visual_code,
                rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
            for(auto i=first;i<mesh.vertices.size();++i)
                mesh.vertices[i].asset_material|=rail_station_equipment_marker;
        }
    }
}

void station_equipment_text(RoadRenderMesh& mesh, const char* text,
    double x, double z, double y, double heading, double pixel, bool fine=false) {
    if(fine) {
        // Retain the authored small badge's centre and physical envelope, but
        // preserve the real font's counters and diagonals at close range.
        const auto& shape=rail_text_shape(text,ui::WorldTextDetail::Fine);
        if(shape.runs.empty())return;
        double left=1.e9,right=-1.e9,bottom=1.e9,top=-1.e9;
        for(const auto& run:shape.runs) {
            left=std::min(left,run.x);right=std::max(right,run.x+run.width);
            bottom=std::min(bottom,run.y);top=std::max(top,run.y+run.height);
        }
        const double width=std::min((std::string_view(text).size()*6.-1.)*pixel,.22);
        const double scale=std::min(width/(right-left),7.*pixel/(top-bottom));
        const double shift=(shape.width*.5-(left+right)*.5)*scale;
        const float ink[]{.88F,.93F,.86F,1};
        rail_name_text(mesh,text,x+std::cos(heading)*shift,z+std::sin(heading)*shift,
            y+3.5*pixel-(bottom+top)*.5*scale,heading,shape.width*scale,64.*scale,
            ink,rail_station_visual_code,rail_station_display_surface,0.,ui::WorldTextDetail::Fine);
        return;
    }
    const auto glyph = [](char c) -> std::array<unsigned,7> {
        switch (c) {
        case '1': return {4,12,4,4,4,4,14};
        case '2': return {14,17,1,2,4,8,31};
        case '3': return {30,1,1,14,1,1,30};
        case '4': return {2,6,10,18,31,2,2};
        case 'I': return {14,4,4,4,4,4,14};
        case 'N': return {17,25,25,21,19,19,17};
        case 'O': return {14,17,17,17,17,17,14};
        case 'U': return {17,17,17,17,17,17,14};
        case 'L': return {16,16,16,16,16,16,31};
        case 'F': return {31,16,16,30,16,16,16};
        case 'C': return {14,17,16,16,16,17,14};
        case 'T': return {31,4,4,4,4,4,4};
        case 'K': return {17,18,20,24,20,18,17};
        case 'E': return {31,16,16,30,16,16,31};
        case 'S': return {15,16,16,14,1,1,30};
        case '^': return {4,14,21,4,4,4,4};
        default: return {};
        }
    };
    const std::string label(text);
    const float ink[] = {0.88F,0.93F,0.86F,1.0F};
    for (std::size_t letter=0; letter<label.size(); ++letter) {
        const auto rows=glyph(label[letter]);
        for (unsigned row=0; row<7; ++row) {
            for (unsigned col=0; col<5;) {
                if ((rows[row] & (16U >> col)) == 0) { ++col; continue; }
                const auto begin=col++;
                while (col<5 && (rows[row] & (16U >> col))) ++col;
                const double along=(letter*6.0+begin+(col-begin)*0.5-
                    (label.size()*6.0-1.0)*0.5)*pixel;
                oriented_prism(mesh,x+std::cos(heading)*along,z+std::sin(heading)*along,
                    y+(6-row)*pixel,heading,(col-begin)*pixel,0.018,pixel,
                    ink,rail_station_visual_code,rail_station_display_surface << road_render_surface_shift);
            }
        }
    }
}

#include "engine/graphics/rail_station_static_equipment.inc"

// Static wayfinding is sign ink, not another electronic display. Keep the
// Japanese label on the source-font path and draw the two simple pictograms
// explicitly, so arrow/stair coverage does not depend on a symbol font.
enum class StationRouteArrow { Forward, TurnLeft, TurnRight };

void station_platform_route_label(RoadRenderMesh& mesh, unsigned platform, bool stairs,
    StationRouteArrow arrow, double x, double z, double y, double heading,
    double width, double height, const float* ink) {
    const double unit=std::min(height,width/5.5);
    const double tx=std::cos(heading),tz=std::sin(heading);
    const auto polygon=[&](std::span<const std::array<double,2>> points) {
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& p:points) {
            mesh.vertices.push_back({{static_cast<float>(x+tx*p[0]*unit),
                static_cast<float>(y+p[1]*unit),static_cast<float>(z+tz*p[0]*unit)},
                {ink[0],ink[1],ink[2],ink[3]},
                {static_cast<float>(p[0]*unit),static_cast<float>(p[1]*unit)},0U,
                rail_station_matte_sign_surface<<road_render_surface_shift,rail_name_text_marker});
            mesh.structural_values.push_back(rail_station_visual_code);
        }
        for(std::uint32_t i=1;i+1U<points.size();++i)
            mesh.indices.insert(mesh.indices.end(),{first,first+i,first+i+1U,
                first+i+1U,first+i,first});
    };
    const auto stroke=[&](double ax,double ay,double bx,double by,double weight) {
        const double length=std::hypot(bx-ax,by-ay);
        const double px=-(by-ay)*weight/(2.*length),py=(bx-ax)*weight/(2.*length);
        polygon(std::array<std::array<double,2>,4>{{
            {ax+px,ay+py},{ax-px,ay-py},{bx-px,by-py},{bx+px,by+py}}});
    };
    // Fixed columns keep both portal rows aligned. The direct route leaves
    // the stair column empty; no change-of-line/transfer claim is implied.
    rail_name_text(mesh,platform==1U?"1番線":"2番線",x-tx*1.15*unit,z-tz*1.15*unit,
        y,heading,3.0*unit,unit,ink,rail_station_visual_code,
        rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
    if(stairs) {
        constexpr double left=.62;
        const auto step=[&](double ax,double ay,double bx,double by) {
            stroke(left+ax,ay,left+bx,by,.060);
        };
        step(.02,.08,.28,.08);step(.28,.08,.28,.27);
        step(.28,.27,.52,.27);step(.52,.27,.52,.46);
        step(.52,.46,.76,.46);step(.76,.46,.76,.65);
        step(.76,.65,.99,.65);
        // A walking figure distinguishes stairs from a bare stepped line.
        polygon(std::array<std::array<double,2>,8>{{
            {left+.28,.81},{left+.28,.87},{left+.33,.92},{left+.39,.92},
            {left+.44,.87},{left+.44,.81},{left+.39,.76},{left+.33,.76}}});
        step(.37,.70,.29,.48);step(.37,.66,.55,.60);step(.55,.60,.67,.70);
        step(.36,.66,.18,.55);step(.29,.48,.47,.37);step(.47,.37,.65,.37);
        step(.29,.48,.20,.18);
    }
    constexpr double arrow_x=2.17;
    if(arrow==StationRouteArrow::Forward) {
        stroke(arrow_x,.12,arrow_x,.62,.11);
        polygon(std::array<std::array<double,2>,3>{{
            {arrow_x-.28,.57},{arrow_x+.28,.57},{arrow_x,.92}}});
    } else {
        const double turn=arrow==StationRouteArrow::TurnLeft?-1.:1.;
        // First pass through the portal, then turn along the platform. A
        // plain sideways arrow would instead point into the hall wall.
        stroke(arrow_x-turn*.20,.10,arrow_x-turn*.20,.64,.11);
        stroke(arrow_x-turn*.20,.64,arrow_x+turn*.13,.64,.11);
        polygon(std::array<std::array<double,2>,3>{{
            {arrow_x+turn*.10,.39},{arrow_x+turn*.10,.89},{arrow_x+turn*.43,.64}}});
    }
}

// A single raised ticket hall controls both side platforms. Only its street
// approach reaches ground; every bridge stair starts inside the paid boundary.
// This is physical presentation, not a payment processor or passenger router.
#include "engine/graphics/reference_batch/rail_local.h"
#include "engine/graphics/reference_batch/rail_central.h"
#include "engine/graphics/reference_batch/rail_depot.h"

void append_local_paid_station_access(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod) {
    using namespace rail::local_station_access;
    const auto first=mesh.vertices.size();
    const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
    const double hall_side=(station.id&1U)?1.:-1.;
    const auto paid_lift_port=station_module_geometry::landing_port(station,rail::RailStationModuleAccess::Paid);
    const auto public_lift_port=station_module_geometry::landing_port(station,rail::RailStationModuleAccess::Unpaid);
    const float concrete[]{.55F,.56F,.52F,1},wall[]{.72F,.68F,.58F,1};
    const float metal[]{.38F,.43F,.42F,1},roof[]{.22F,.29F,.31F,1};
    const float glass[]{.10F,.24F,.28F,1},dark[]{.09F,.13F,.14F,1};
    const float light[]{1.F,.86F,.63F,1},blue[]{.06F,.38F,.66F,1};
    const float green[]{.18F,.64F,.45F,1},ink[]{.95F,.97F,.93F,1};
    const auto part=[&](double u,double v,double y,double l,double w,double h,
        const float* tint,std::uint32_t surface=rail_station_painted_metal_surface) {
        oriented_prism(mesh,station.x+tx*u+nx*v,station.z+tz*u+nz*v,
            elevation+y,heading,l,w,h,tint,rail_station_visual_code,
            surface<<road_render_surface_shift);
    };
    const auto beam=[&](double au,double av,double ay,double bu,double bv,double by,
        double width,double height,const float* tint) {
        const RailPathSample a{station.x+tx*au+nx*av,station.z+tz*au+nz*av,elevation+ay};
        const RailPathSample b{station.x+tx*bu+nx*bv,station.z+tz*bu+nz*bv,elevation+by};
        offset_prism(mesh,a,b,0,width*.5,0,height,tint,rail_station_visual_code,0U,
            rail_station_painted_metal_surface<<road_render_surface_shift);
    };
    std::vector<std::array<double,3>> guard_post_positions;
    const auto guard=[&](double au,double av,double ay,double bu,double bv,double by) {
        beam(au,av,ay+.94,bu,bv,by+.94,.065,.065,metal);
        if(lod!=CorridorRenderLod::Far) {
            beam(au,av,ay+.48,bu,bv,by+.48,.045,.045,metal);
            const unsigned count=std::max(1U,static_cast<unsigned>(std::ceil(std::hypot(bu-au,bv-av)/1.15)));
            for(unsigned i=0;i<=count;++i) {
                const double t=static_cast<double>(i)/count;
                const std::array<double,3> position{au+(bu-au)*t,av+(bv-av)*t,ay+(by-ay)*t};
                // Joined flights, landing rails and bridge corners share a
                // single physical post. Preserve every unique position without
                // placing a second closed box on the same exposed surfaces.
                if(std::any_of(guard_post_positions.begin(),guard_post_positions.end(),
                    [&](const auto& old) {
                        return std::abs(old[0]-position[0])<1.e-6 &&
                            std::abs(old[1]-position[1])<1.e-6 &&
                            std::abs(old[2]-position[2])<1.e-6;
                    }))continue;
                guard_post_positions.push_back(position);
                part(position[0],position[1],position[2],.055,.055,.96,metal);
            }
        }
    };
    const auto hall_part=[&](double u,double v,double y,double l,double w,double h,
        const float* tint,std::uint32_t surface=rail_station_painted_metal_surface) {
        part(u,hall_side*v,y,l,w,h,tint,surface);
    };
    const auto case_part=[&](double u,double v,double y,double l,double w,double h,
        double bevel,const float* tint,std::uint32_t surface=rail_station_painted_metal_surface) {
        if(lod==CorridorRenderLod::Near)
            station_photo::beveled_box({mesh,station.x,elevation,station.z,heading,
                rail_station_access_marker},u,v,y,l,w,h,bevel,
                {tint[0],tint[1],tint[2],tint[3]},surface);
        else part(u,v,y,l,w,h,tint,surface);
    };

    const auto far_stair=[&](double start,double end,double v,double width,
        double lower,double upper,double bottom) {
        // Far uses a closed sloping mass for each real stair flight. The
        // landings, bottom/top endpoints and bridge silhouette stay exact;
        // individual walkable treads remain exclusively Near/Medium geometry.
        station_photo::Builder proxy{mesh,station.x,elevation,station.z,heading,rail_station_access_marker};
        const double a=std::min(start,end),b=std::max(start,end),lo=v-width*.5,hi=v+width*.5;
        const double ay=start<end?lower:upper,by=start<end?upper:lower;
        const station_photo::Color tint{concrete[0],concrete[1],concrete[2],1};
        proxy.face({station_photo::Point{a,bottom,lo},{b,bottom,lo},{b,bottom,hi},{a,bottom,hi}},tint,rail_station_concrete_surface);
        proxy.face({station_photo::Point{a,ay,lo},{a,ay,hi},{b,by,hi},{b,by,lo}},tint,rail_station_concrete_surface);
        proxy.face({station_photo::Point{a,bottom,lo},{a,ay,lo},{b,by,lo},{b,bottom,lo}},tint,rail_station_concrete_surface);
        proxy.face({station_photo::Point{a,bottom,hi},{b,bottom,hi},{b,by,hi},{a,ay,hi}},tint,rail_station_concrete_surface);
        if(ay>bottom)proxy.face({station_photo::Point{a,bottom,lo},{a,bottom,hi},{a,ay,hi},{a,ay,lo}},tint,rail_station_concrete_surface);
        if(by>bottom)proxy.face({station_photo::Point{b,bottom,lo},{b,by,lo},{b,by,hi},{b,bottom,hi}},tint,rail_station_concrete_surface);
    };

    // Hollow 9.5 x 3.8 m hall, retaining the original civil footprint. Floor,
    // four wall runs and a roof are separate solids with real entrance/exit gaps.
    hall_part(0,8.9,-.04,9.5,3.8,hall_floor+.04-.035,concrete,rail_station_concrete_surface);
    hall_part(0,8.9,hall_floor-.035,9.5,3.8,.035,wall,rail_station_tile_surface);
    constexpr double wall_height=3.15;
    hall_part(0,10.70,hall_floor,9.5,.20,wall_height,wall,rail_station_concrete_surface);
    hall_part(-4.65,8.9,hall_floor,.20,3.6,wall_height,wall,rail_station_concrete_surface);
    for(const auto span:std::array<std::array<double,2>,2>{{
            {-4.75,paid_exit_first},{paid_exit_last,4.75}}})
        hall_part((span[0]+span[1])*.5,7.10,hall_floor,span[1]-span[0],.20,
            wall_height,wall,rail_station_concrete_surface);
    hall_part((paid_exit_first+paid_exit_last)*.5,7.10,hall_floor+2.42,
        paid_exit_last-paid_exit_first,.20,wall_height-2.42,wall,rail_station_concrete_surface);
    for(double v:{7.25,10.55})
        hall_part(4.65,v,hall_floor,.20,.50,wall_height,wall,rail_station_concrete_surface);
    hall_part(4.65,8.90,hall_floor+2.45,.20,2.80,.70,wall,rail_station_concrete_surface);
    hall_part(0,8.9,hall_floor+wall_height,9.8,4.0,.22,roof,rail_station_corrugated_steel_surface);
    // The modest front canopy has a folded fascia and visible soffit ribs.
    hall_part(5.35,8.9,hall_floor+2.59,1.4,3.45,.20,roof,rail_station_corrugated_steel_surface);
    hall_part(6.02,8.9,hall_floor+2.54,.08,3.45,.30,roof);
    if(lod==CorridorRenderLod::Near) {
        for(double v:{7.5,8.2,8.9,9.6,10.3})
            hall_part(5.35,v,hall_floor+2.565,1.25,.035,.025,metal);
        // Sliding leaves are parked in the wall pockets, never across the
        // two-way 2.8 m entrance opening.
        for(double v:{7.25,10.55}) {
            hall_part(4.79,v,hall_floor+.10,.045,.43,2.20,glass,rail_station_glazing_light_surface);
            for(double edge:{-.215,.215})hall_part(4.82,v+edge,hall_floor+.07,.06,.035,2.33,metal);
            for(double y:{.10,2.27})hall_part(4.82,v,hall_floor+y,.06,.46,.035,metal);
            hall_part(4.85,v,hall_floor+.94,.07,.055,.30,dark);
            hall_part(4.87,v,hall_floor+2.02,.12,.12,.30,light,rail_station_warm_light_surface);
        }
        hall_part(4.78,8.9,hall_floor+2.40,.14,3.80,.10,metal);
        for(double u:{-3.1,0.,3.1}) {
            // Flush glazing keeps the ground frontage's full body corridor;
            // thick proud panes otherwise narrow the .74m paved strip.
            hall_part(u,10.8,hall_floor+.58,2.1,.008,1.25,glass,rail_station_glazing_light_surface);
            hall_part(u,8.9,hall_floor+3.02,1.75,.20,.055,light,rail_station_warm_light_surface);
            hall_part(u,8.9,hall_floor+3.075,1.85,.24,.075,metal);
        }
    }
    // A floor-supported paid portal bridges the real 0.35 m hall/platform gap.
    hall_part((paid_exit_first+paid_exit_last)*.5,6.825,-.04,
        paid_exit_last-paid_exit_first,.35,hall_floor+.04,concrete,rail_station_concrete_surface);
    for(double u:{paid_exit_first,paid_exit_last})
        hall_part(u,7.055,hall_floor,.075,.11,2.42,metal);

    // Exactly two touch-reader stands. Open lanes remain between the readers
    // and the short centre divider; no barrier arms or real fare logic implied.
    const auto interior_first=mesh.vertices.size();
    for(unsigned lane=0;lane<2;++lane) {
        const double v=lane==0?7.48:10.32;
        const double face=lane==0?1.:-1.;
        const auto gate_first=mesh.vertices.size();
        case_part(gate_line,hall_side*v,hall_floor,.38,.30,.98,.015,metal);
        for (auto i=gate_first;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_station_reader_body_marker;
        if(lod!=CorridorRenderLod::Far) {
            case_part(gate_line,hall_side*v,hall_floor+.98,.43,.34,.10,.014,dark);
            case_part(gate_line+.10*face,hall_side*v,hall_floor+1.08,.18,.22,.035,.003,green,
                rail_station_display_surface);
            case_part(gate_line+.205*face,hall_side*v,hall_floor+.57,.035,.25,.33,.007,dark);
        }
        if(lod==CorridorRenderLod::Near) {
            const double u=gate_line+.231*face;
            station_equipment_text(mesh,"IC",station.x+tx*u+nx*hall_side*v,
                station.z+tz*u+nz*hall_side*v,elevation+hall_floor+.73,
                heading+face*std::numbers::pi*.5,.024,true);
            station_equipment_text(mesh,lane==0?"IN":"OUT",station.x+tx*u+nx*hall_side*v,
                station.z+tz*u+nz*hall_side*v,elevation+hall_floor+.59,
                heading+face*std::numbers::pi*.5,.018,true);
        }
        for(auto i=gate_first;i<mesh.vertices.size();++i)
            mesh.vertices[i].asset_material|=rail_station_gate_detail_marker;
        // The small wall return prevents slipping behind a touch stand.
        hall_part(gate_line,lane==0?7.25:10.55,hall_floor,.065,.44,.92,metal);
    }
    hall_part(gate_line,8.90,hall_floor,.75,.10,.91,metal);
    for(auto i=interior_first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_interior_marker;
    if(lod!=CorridorRenderLod::Far) {
        // Paint only, inside the hollow hall and clear of door thresholds and
        // reader feet. IN follows decreasing u into the paid hall; OUT points
        // back towards the actual street door. Nothing touches platform marks.
        station_photo::Builder arrows{mesh,station.x,elevation,station.z,heading,
            rail_station_access_marker|rail_station_interior_marker};
        constexpr station_photo::Color paint{.83F,.84F,.77F,1};
        for(unsigned lane=0;lane<2;++lane) {
            const double d=lane==0?-1.:1.,u=gate_line+.80;
            const double v=hall_side*(lane==0?8.25:9.55),y=hall_floor+.004;
            std::array<station_photo::Point,4> shaft{station_photo::Point{u-d*.28,y,v-.045},
                {u+d*.02,y,v-.045},{u+d*.02,y,v+.045},{u-d*.28,y,v+.045}};
            std::array<station_photo::Point,4> head{station_photo::Point{u+d*.02,y,v-.14},
                {u+d*.27,y,v},{u+d*.02,y,v+.14},{u+d*.02,y,v+.14}};
            if(d>0.) {std::reverse(shaft.begin(),shaft.end());std::reverse(head.begin(),head.end());}
            arrows.face(shaft,paint,rail_station_matte_sign_surface);
            arrows.face(head,paint,rail_station_matte_sign_surface);
        }
    }
    if(lod==CorridorRenderLod::Near) {
        case_part(0,hall_side*10.88,hall_floor+2.12,3.25,.12,.68,.018,metal);
        hall_part(0,10.947,hall_floor+2.18,3.13,.008,.56,blue,rail_station_sign_light_surface);
    } else hall_part(0,10.88,hall_floor+2.12,3.25,.12,.68,blue,rail_station_sign_light_surface);
    if(lod==CorridorRenderLod::Near)
        rail_name_text(mesh,station_name_label(station.name),
            station.x+nx*hall_side*10.96,station.z+nz*hall_side*10.96,
            elevation+hall_floor+2.30,heading+(hall_side>0?std::numbers::pi:0.),
            3.0,.48,ink,rail_station_visual_code,rail_station_sign_light_surface,.012,ui::WorldTextDetail::Fine);

    if(lod!=CorridorRenderLod::Far) {
        const auto signs_first=mesh.vertices.size();
        const float face[]{.88F,.89F,.83F,1},label[]{.035F,.07F,.075F,1};
        const double portal_u=(paid_exit_first+paid_exit_last)*.5;
        // Both platform numbers belong above the actual paid portal. The
        // street exit label is attached to the opposite, public door lintel.
        case_part(portal_u,hall_side*7.21,hall_floor+2.46,1.80,.08,.34,.012,metal);
        hall_part(portal_u,7.257,hall_floor+2.49,1.70,.008,.28,face,rail_station_matte_sign_surface);
        case_part(4.53,hall_side*8.90,hall_floor+2.50,.06,1.50,.30,.012,metal);
        hall_part(4.493,8.90,hall_floor+2.53,.008,1.40,.24,face,rail_station_matte_sign_surface);
        if(lod==CorridorRenderLod::Near) {
            const unsigned direct_platform=hall_side<0?1U:2U;
            // The stair mouth is at smaller u than the portal. In the hall's
            // existing reader-facing basis this is right on +v, left on -v.
            for(unsigned row=0;row<2;++row)
                station_platform_route_label(mesh,row==0U?direct_platform:3U-direct_platform,
                    row!=0U,row==0U?StationRouteArrow::Forward:
                        hall_side>0?StationRouteArrow::TurnRight:StationRouteArrow::TurnLeft,
                    station.x+tx*portal_u+nx*hall_side*7.265,
                    station.z+tz*portal_u+nz*hall_side*7.265,elevation+hall_floor+2.655-row*.135,
                    heading+(hall_side>0?std::numbers::pi:0.),1.52,.115,label);
            rail_name_text(mesh,"EXIT",station.x+tx*4.485+nx*hall_side*8.90,
                station.z+tz*4.485+nz*hall_side*8.90,elevation+hall_floor+2.57,
                heading-std::numbers::pi*.5,1.26,.20,label,
                rail_station_visual_code,rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
        }
        for(auto i=signs_first;i<mesh.vertices.size();++i)
            mesh.vertices[i].asset_material|=rail_station_sign_structure_marker;
    }

    // One external approach only. The platform rear boundary continues along
    // its entire inner edge, so this unpaid landing leads solely to the hall.
    hall_part(6.15,8.90,.10,2.80,3.80,hall_floor-.10,concrete,rail_station_concrete_surface);
    hall_part(9.45,9.00,.04,4.80,3.60,.12,concrete,rail_station_concrete_surface);
    if(lod==CorridorRenderLod::Far)
        far_stair(10.35,7.55,hall_side*8.35,1.60,.16,hall_floor,.10);
    else for(unsigned step=0;step<8;++step) {
        const double top=.16+(hall_floor-.16)*(step+1)/8.;
        hall_part(10.35-(step+.5)*.35,8.35,.10,.35,1.60,top-.10,concrete,rail_station_concrete_surface);
    }
    for(double v:{7.50,9.20})
        guard(10.35,hall_side*v,.16,7.48,hall_side*v,hall_floor);
    if(station_module_geometry::has_lifts(station)) {
        guard(4.82,hall_side*10.73,hall_floor,
            std::min(7.48,public_lift_port.first),hall_side*10.73,hall_floor);
        if(public_lift_port.last<7.48)
            guard(public_lift_port.last,hall_side*10.73,hall_floor,
                7.48,hall_side*10.73,hall_floor);
    } else guard(4.82,hall_side*10.73,hall_floor,7.48,hall_side*10.73,hall_floor);
    guard(4.82,hall_side*7.07,hall_floor,7.48,hall_side*7.07,hall_floor);
    guard(7.48,hall_side*7.07,hall_floor,7.48,hall_side*7.50,hall_floor);
    if(station_module_geometry::has_lifts(station) && public_lift_port.first>7.48) {
        guard(7.48,hall_side*9.20,hall_floor,7.48,hall_side*9.40,hall_floor);
        guard(7.48,hall_side*10.20,hall_floor,7.48,hall_side*10.73,hall_floor);
    } else guard(7.48,hall_side*9.20,hall_floor,7.48,hall_side*10.73,hall_floor);

    // Off-centre stair flights reserve the boarding-side pedestrian aisle.
    // Each flight keeps 14 closed risers at the same 174 mm rise, with a level
    // 1.4 m landing. Near/Medium use supported tread pans on open steelwork;
    // the solid Far proxy remains deliberately simple. No opposite public entry.
    constexpr double half_rise=(bridge_floor-hall_floor)*.5;
    constexpr double riser=half_rise/flight_steps;
    constexpr double stringer_edge=.62,stringer_width=.12,stringer_depth=.24;
    constexpr double pan_depth=.10,seat_depth=.08;
    // Seat ends bear 100 mm into each stringer, leaving 20 mm to its exterior
    // face. Flush overlapping faces create unstable raster/ray shadowing.
    constexpr double crossbeam_width=2.*(stringer_edge+stringer_width*.5-.02);
    for(double side:{-1.,1.}) {
        const double v=side*stair_lateral;
        for(unsigned flight=0;flight<2;++flight) {
            const double start=flight==0?stair_bottom:stair_landing_first;
            const double base=hall_floor+flight*half_rise;
            const double end=start-flight_steps*tread;
            if(lod==CorridorRenderLod::Far)
                far_stair(start,end,v,stair_width,base,base+half_rise,hall_floor);
            else {
                // These continuous inclined members intersect every pan and
                // transverse seat. Their upper edges also support the existing
                // rail posts, rather than leaving those posts beside thin air.
                for(double edge:{-stringer_edge,stringer_edge})
                    beam(start,v+edge,base-stringer_depth,
                        end,v+edge,base+half_rise-stringer_depth,
                        stringer_width,stringer_depth,metal);
                for(unsigned step=0;step<flight_steps;++step) {
                    const double top=base+riser*(step+1);
                    part(start-(step+.5)*tread,v,top-pan_depth,
                        tread,stair_width,pan_depth,concrete,rail_station_concrete_surface);
                    // The 35 mm riser closes the gap to the pan underside. Its
                    // front face stops there instead of duplicating the pan's
                    // exposed vertical front face across the upper 100 mm.
                    part(start-step*tread-.0175,v,top-riser,
                        .035,stair_width,riser-pan_depth,concrete,rail_station_concrete_surface);
                    // A seat crosses both stringers below the pan. At this run
                    // position its lower portion overlaps the inclined members.
                    part(start-(step+.65)*tread,v,top-pan_depth-seat_depth,
                        .12,crossbeam_width,seat_depth,metal);
                    // The inset rubber strip and folded metal edge make each
                    // tread readable at passenger height. Both sit above the
                    // pan, with no coincident faces or change to the step rise.
                    if(lod==CorridorRenderLod::Near) {
                        const double front=start-step*tread;
                        const station_photo::Builder trim{mesh,station.x,elevation,station.z,heading,
                            rail_station_access_marker};
                        // Only exposed surfaces are needed: the pan supports
                        // the rubber and hides the underside of the angle.
                        trim.face({station_photo::Point{front-.068,top+.004,v-.56},
                            {front-.068,top+.004,v+.56},{front-.016,top+.004,v+.56},
                            {front-.016,top+.004,v-.56}},
                            {.16F,.18F,.17F,1},rail_station_painted_metal_surface);
                        trim.face({station_photo::Point{front,top+.002,v-.56},
                            {front,top+.002,v+.56},{front+.012,top+.002,v+.56},
                            {front+.012,top+.002,v-.56}},
                            {.38F,.43F,.42F,1},rail_station_brushed_metal_surface);
                        trim.face({station_photo::Point{front+.012,top-.014,v-.56},
                            {front+.012,top+.002,v-.56},{front+.012,top+.002,v+.56},
                            {front+.012,top-.014,v+.56}},
                            {.38F,.43F,.42F,1},rail_station_brushed_metal_surface);
                    }
                }
            }
            for(double edge:{-.64,.64})
                guard(start,v+edge,base,
                    flight==1?bridge_last-.055:start-flight_steps*tread,v+edge,base+half_rise);
        }
        const double landing_u=(stair_landing_first+stair_landing_last)*.5;
        const double landing_length=stair_landing_last-stair_landing_first;
        const double landing_top=hall_floor+half_rise;
        if(lod==CorridorRenderLod::Far)
            part(landing_u,v,hall_floor,landing_length,stair_width,half_rise,
                concrete,rail_station_concrete_surface);
        else {
            part(landing_u,v,landing_top-.12,landing_length,stair_width,.12,
                concrete,rail_station_concrete_surface);
            for(double edge:{-stringer_edge,stringer_edge}) {
                // Flush edge beams close the joins to both flights and anchor
                // the landing guardrails outside the 1.20 m clear walking width.
                part(landing_u,v+edge,landing_top-stringer_depth,
                    landing_length,stringer_width,stringer_depth,metal);
                for(double u:{stair_landing_first+.12,stair_landing_last-.12}) {
                    part(u,v+edge,hall_floor,.14,.12,half_rise-stringer_depth,metal);
                    if(lod==CorridorRenderLod::Near)
                        part(u,v+edge,hall_floor,.24,.22,.025,metal);
                }
            }
            for(double u:{stair_landing_first+.12,stair_landing_last-.12})
                part(u,v,landing_top-stringer_depth,.14,
                    crossbeam_width,.12,metal);
        }
        if(lod!=CorridorRenderLod::Far) {
            const auto sign_first=mesh.vertices.size();
            const float face[]{.88F,.89F,.83F,1},label[]{.035F,.07F,.075F,1};
            // Extend the first existing guard posts to carry a real header,
            // above the 2.10 m body-clearance envelope. No lift is implied.
            for(double edge:{-.64,.64})
                part(stair_bottom,v+edge,hall_floor+.94,.045,.045,1.69,metal);
            case_part(stair_bottom,v,hall_floor+2.32,.08,1.36,.31,.012,metal);
            part(stair_bottom+.047,v,hall_floor+2.35,.008,1.24,.25,face,rail_station_matte_sign_surface);
            if(lod==CorridorRenderLod::Near) {
                // Both flights ascend straight ahead toward decreasing u;
                // they lead over the bridge to the opposite side platform.
                station_platform_route_label(mesh,side<0?2U:1U,true,StationRouteArrow::Forward,
                    station.x+tx*(stair_bottom+.055)+nx*v,
                    station.z+tz*(stair_bottom+.055)+nz*v,elevation+hall_floor+2.40,
                    heading+std::numbers::pi*.5,1.14,.18,label);
            }
            for(auto i=sign_first;i<mesh.vertices.size();++i)
                mesh.vertices[i].asset_material|=rail_station_sign_structure_marker;
        }
        for(double edge:{-.64,.64})
            guard(stair_landing_first,v+edge,hall_floor+half_rise,
                stair_landing_last,v+edge,hall_floor+half_rise);
        // Supports stay behind the stair edge, never in the boarding aisle.
        for(double u:{bridge_first+.12,bridge_last-.12})
            part(u,side*6.43,hall_floor,.16,.12,bridge_underside-hall_floor,metal);
    }
    const double bridge_u=(bridge_first+bridge_last)*.5;
    part(bridge_u,0,bridge_underside,bridge_last-bridge_first,bridge_half_width*2.,
        bridge_floor-bridge_underside,concrete,rail_station_concrete_surface);
    guard(bridge_first+.055,-6.55,bridge_floor,bridge_first+.055,6.55,bridge_floor);
    // Leave the two stair mouths completely open at the near bridge edge.
    guard(bridge_last-.055,-5.23,bridge_floor,bridge_last-.055,5.23,bridge_floor);
    for(double side:{-1.,1.}) {
        if(station_module_geometry::has_lifts(station)) {
            guard(bridge_first+.055,side*6.55,bridge_floor,
                paid_lift_port.first,side*6.55,bridge_floor);
            guard(paid_lift_port.last,side*6.55,bridge_floor,
                bridge_last-.055,side*6.55,bridge_floor);
        } else guard(bridge_first+.055,side*6.55,bridge_floor,bridge_last-.055,side*6.55,bridge_floor);
        for(double u:{bridge_first+.09,bridge_last-.09})
            part(u,side*6.55,bridge_floor,.09,.09,2.50,metal);
    }
    // The 2.5 m bridge headroom and 5.90 m underside clear people, contact
    // wire and raised pantographs. Photo-scale portal gantries remain wholly
    // outside the protected bridge/stair well, with a low-beam fallback.
    part(bridge_u,0,bridge_floor+2.50,2.48,13.55,.18,roof);
    if(lod!=CorridorRenderLod::Far) {
        for(double v:{-4.,0.,4.}) {
            part(bridge_u,v,bridge_floor+2.43,1.1,.18,.055,light,rail_station_warm_light_surface);
            part(bridge_u,v,bridge_floor+2.485,1.18,.23,.015,metal);
        }
    }
    const auto batch_local_end=mesh.vertices.size();
    batch_rail_local::apply(mesh,first,batch_local_end,station,heading,elevation,lod);
    for(auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_access_marker;
}

void append_local_station_modules(RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,double elevation,CorridorRenderLod lod) {
    const double c=std::cos(heading),s=std::sin(heading);
    station_module_geometry::append(mesh,station,heading,elevation,lod,
        [&](const char* label,double u,double v,double y,double facing,double width,
            double height,const station_photo::Color& color) {
            const auto first=mesh.vertices.size();
            rail_name_text(mesh,label,station.x+u*c-v*s,station.z+u*s+v*c,elevation+y,
                heading+facing,width,height,color.data(),rail_station_visual_code,
                rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
            for(auto i=first;i<mesh.vertices.size();++i)
                mesh.vertices[i].asset_material|=station_module_geometry::marker;
        });
}

void sleeper(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double local_t, const float color[4], std::uint8_t visual_code, bool textured_ground = false) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double base_x = local_t >= 1.0 ? second.x : first.x + dx * local_t;
    const double base_z = local_t >= 1.0 ? second.z : first.z + dz * local_t;
    // Hash the unmodified world-space centre, so rebuilding the same mesh gives
    // the same tie, including ties shared by adjacent path segments.
    std::uint64_t seed = std::bit_cast<std::uint64_t>(base_x) ^
        (std::bit_cast<std::uint64_t>(base_z) + 0x9e3779b97f4a7c15ULL);
    const auto random = [&seed]() {
        seed += 0x9e3779b97f4a7c15ULL;
        auto h = seed;
        h = (h ^ (h >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        h = (h ^ (h >> 27U)) * 0x94d049bb133111ebULL;
        h ^= h >> 31U;
        return static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0);
    };
    const bool outlier = textured_ground && random() < .05;
    const double angle = textured_ground ? (random() * 2.0 - 1.0) *
        ((outlier ? 5.0 : 3.5) * std::numbers::pi_v<double> / 180.0) : 0.0;
    const double lateral = textured_ground ? (random() * 2.0 - 1.0) * (outlier ? .08 : .05) : 0.0;
    const double along_random = textured_ground ? (random() * 2.0 - 1.0) * .025 : 0.0;
    // Segment endpoints (including banking segments) must not move along the track.
    const double along = local_t <= 0.0 || local_t >= 1.0 ? 0.0 : along_random;
    const double height = textured_ground ? (random() * 2.0 - 1.0) * .006 : 0.0;
    const double shifted_t = std::clamp(local_t + along / length, 0.0, 1.0);
    const double x = first.x + dx * shifted_t - dz / length * lateral;
    const double z = first.z + dz * shifted_t + dx / length * lateral;
    const double y = first.elevation + (second.elevation - first.elevation) * shifted_t + height;
    const double uv_u = textured_ground ? random() * .5 : 0.0;
    const double uv_v = textured_ground ? random() * .5 : 0.0;
    const double brightness = textured_ground ? .97 + random() * .06 : 1.0;
    const double tint = textured_ground ? (random() * 2.0 - 1.0) * .015 : 0.0;
    const float tie_color[]{static_cast<float>(color[0] * brightness * (1.0 + tint)),
        static_cast<float>(color[1] * brightness), static_cast<float>(color[2] * brightness * (1.0 - tint)), color[3]};
    // Sleepers cross the running rails. Using the track tangent here made a
    // repeated longitudinal dash pattern that read as road lane markings from
    // the city camera.
    const auto sleeper_vertex_begin=mesh.vertices.size();
    oriented_prism(mesh, x, z, y + 0.055,
        std::atan2(second.z - first.z, second.x - first.x) +
            std::numbers::pi_v<double> * 0.5 + angle,
        textured_ground ? rail_textured_sleeper_length : rail_sleeper_length,
        textured_ground ? rail_textured_sleeper_width : rail_sleeper_width,
        rail_sleeper_height, tie_color, visual_code, 0U);
    if (visual_code == rail_track_visual_code) {
        for(auto vertex=sleeper_vertex_begin;vertex<mesh.vertices.size();++vertex) {
            auto& v = mesh.vertices[vertex];
            v.asset_material = rail_sleeper_marker;
            if (textured_ground) {
                v.asset_material |= rail_sleeper_texture_marker;
                const double vx = v.position[0] - x, vz = v.position[2] - z;
                // Local metres along and across the tie, projected before banking.
                const double heading = std::atan2(dz, dx) + std::numbers::pi_v<double> * .5 + angle;
                v.road_coordinates[0] = static_cast<float>(vx * std::cos(heading) + vz * std::sin(heading) + uv_u);
                v.road_coordinates[1] = static_cast<float>(vx * std::sin(heading) - vz * std::cos(heading) + uv_v);
            }
        }
        const float fastening[]{.12F,.13F,.13F,1};
        const double nx = -dz / length, nz = dx / length;
        // Thin fastening plates need only their exposed top face. Their
        // buried sides would multiply every near-LOD sleeper's vertex cost.
        for (const double side : {-1.0, 1.0}) {
            const double px=x+nx*(side*rail::rail_head_center_offset-lateral);
            const double pz=z+nz*(side*rail::rail_head_center_offset-lateral);
            quad(mesh,px-dx/length*.08,pz-dz/length*.08,y,
                px+dx/length*.08,pz+dz/length*.08,y,.09,fastening,visual_code,.125);
        }
    }
}

void running_rails(RoadRenderMesh& mesh, const RailPathSample& a, const RailPathSample& b,
    const float head[4], std::uint8_t code) {
    const float oxide[]{.40F,.20F,.10F,1};
    for (const double side : {-1.0, 1.0}) {
        const double offset = side * rail::rail_head_center_offset;
        offset_prism(mesh,a,b,offset,.070,.105,.025,oxide,code,rail_oxidized_steel_marker);
        offset_prism(mesh,a,b,offset,.012,.130,.055,oxide,code,rail_oxidized_steel_marker);
        offset_prism(mesh,a,b,offset,.035,.185,.035,head,code,rail_running_steel_marker);
    }
}

void track_bed(RoadRenderMesh& mesh, const RailPathSample& a, const RailPathSample& b,
    bool ballasted, const float ballast[4]) {
    if (!ballasted) {
        const float slab[]{.42F,.43F,.42F,1};
        offset_prism(mesh,a,b,0,1.18,rail_slab_foundation_height,
            rail_bed_surface_height-rail_slab_foundation_height,slab,rail_track_visual_code,rail_slab_marker);
        return;
    }
    offset_prism(mesh,a,b,0,1.24,rail_ballast_foundation_height,
        rail_bed_surface_height-rail_ballast_foundation_height,ballast,rail_track_visual_code,rail_ballast_marker);
    // A broad gravel shoulder and sloping sides, rather than a flat brown strip.
    const double length=std::hypot(b.x-a.x,b.z-a.z);
    if (length < .001) return;
    const double nx=-(b.z-a.z)/length,nz=(b.x-a.x)/length;
    for (const double side : {-1.0,1.0}) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& p : {a,b}) for (const bool outer : {false,true}) {
            const double offset=side*(outer?1.46:1.24);
            mesh.vertices.push_back({{static_cast<float>(p.x+nx*offset),static_cast<float>(p.elevation+
                (outer?rail_ballast_foundation_height:rail_bed_surface_height)),
                static_cast<float>(p.z+nz*offset)},{ballast[0],ballast[1],ballast[2],1}});
            mesh.vertices.back().asset_material=rail_ballast_marker;
            mesh.structural_values.push_back(rail_track_visual_code);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+3,base,base+3,base+2});
    }
}

// Rotate the actual bed, ties, fastening plates and steel about the mean
// running-surface datum. Civil structures and overhead wires stay upright.
void bank_track_vertices(RoadRenderMesh& mesh,std::size_t begin,
    const RailCantProfile& profile,rail::RailEdgeId id,const RailPathSample& a,
    const RailPathSample& b,double track_offset) {
    const auto* e=profile.edge(id);if(!e)return;
    const double tx=e->dx/e->length,tz=e->dz/e->length;
    const double segment_length=std::hypot(b.x-a.x,b.z-a.z);
    for(auto i=begin;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];
        const double along=(v.position[0]-e->x)*tx+(v.position[2]-e->z)*tz;
        const double t=std::clamp(along/e->length,0.,1.);
        const double local=std::clamp(((v.position[0]-a.x)*tx+(v.position[2]-a.z)*tz)/segment_length,0.,1.);
        const double ground=std::lerp(a.elevation,b.elevation,local);
        const double lateral=-(v.position[0]-e->x)*tz+(v.position[2]-e->z)*tx-track_offset;
        const double up=v.position[1]-ground-rail::rail_train_contact_height;
        const double angle=std::asin(profile.cross_level(id,t)/(2.*rail::rail_head_center_offset));
        const double c=std::cos(angle),sn=std::sin(angle);
        const double side=lateral*c-up*sn;
        const double nx=std::lerp(e->start_normal[0],e->end_normal[0],t);
        const double nz=std::lerp(e->start_normal[1],e->end_normal[1],t);
        v.position[0]=static_cast<float>(e->x+along*tx+nx*(track_offset+side));
        v.position[2]=static_cast<float>(e->z+along*tz+nz*(track_offset+side));
        v.position[1]=static_cast<float>(ground+rail::rail_train_contact_height+lateral*sn+up*c);
        // Track traffic21 uses triangle derivative normals, never actor packed
        // normals. Preserve surface/material flags and profile data verbatim.
    }
}

std::vector<RailPathSample> cant_path(std::vector<RailPathSample> path,
    const RailCantProfile& profile,rail::RailEdgeId id) {
    const auto* e=profile.edge(id);if(!e||path.size()<2)return path;
    // Only retain additional sections when cant varies; every LOD uses the
    // same section positions so coarse ribbons do not cut across a transition.
    bool varying=false;
    for(const auto& p:e->samples)if(std::abs(p.cross_level-e->samples.front().cross_level)>1.e-9)varying=true;
    if(!varying)return path;
    std::vector<RailPathSample> result;
    for(std::size_t i=1;i<path.size();++i) {
        const auto& a=path[i-1];const auto& b=path[i];result.push_back(a);
        const double ta=((a.x-e->x)*e->dx+(a.z-e->z)*e->dz)/(e->length*e->length);
        const double tb=((b.x-e->x)*e->dx+(b.z-e->z)*e->dz)/(e->length*e->length);
        const auto start=std::upper_bound(e->samples.begin(),e->samples.end(),ta+1.e-8,
            [](double t,const RailCantSample& p){return t<p.fraction;});
        for(auto it=start;it!=e->samples.end() && it->fraction<tb-1.e-8;++it) {
            const auto& p=*it;
            const double t=(p.fraction-ta)/(tb-ta);
            result.push_back({std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t),std::lerp(a.elevation,b.elevation,t)});
        }
    }
    result.push_back(path.back());return result;
}

using RailJointModes = std::unordered_map<rail::RailNodeId, unsigned>;
RailJointModes rail_joint_modes(const rail::RailNetwork& network) {
    RailJointModes modes;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled) continue;
        const unsigned bit = edge.elevation_mode == rail::RailElevationMode::Surface ? 1U :
            (edge.elevation_mode == rail::RailElevationMode::Bridge ||
             edge.elevation_mode == rail::RailElevationMode::Elevated) ? 2U : 0U;
        modes[edge.from] |= bit;
        modes[edge.to] |= bit;
    }
    return modes;
}

struct BundleRenderProfile {
    const rail::RailBundle* bundle = nullptr;
    std::vector<double> distances;
};

struct BundleRenderEdge {
    const BundleRenderProfile* profile = nullptr;
    const rail::RailBundleEdge* interval = nullptr;
};

std::vector<RailPathSample> edge_path(const rail::RailEdge& edge, const rail::RailNode& from,
    const rail::RailNode& to, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, double formation_track_offset,
    CorridorRenderLod = CorridorRenderLod::Near, const RailJointModes* joint_modes = nullptr,
    const BundleRenderEdge* bundle_edge = nullptr) {
    double first_t = 0.0;
    double last_t = 1.0;
    if (!clip_edge_to_bounds(from, to, render_bounds, first_t, last_t)) return {};
    const double length = std::hypot(to.x - from.x, to.z - from.z) * (last_t - first_t);
    if (!(length > 0.001) || !std::isfinite(length)) return {};
    const bool follows_surface = terrain != nullptr &&
        edge.elevation_mode == rail::RailElevationMode::Surface;
    std::size_t segment_count = 1U;
    if (follows_surface) {
        // LOD changes furniture, not the formation's vertical alignment.
        // Share the bounded terrain probes and error-limited simplification
        // with Near so a distant ribbon cannot cut through an unseen crest.
        const double requested_segments = std::ceil(length / rail_surface_probe_spacing_m);
        segment_count = requested_segments >= static_cast<double>(maximum_rail_surface_segments) ?
            maximum_rail_surface_segments : static_cast<std::size_t>(requested_segments);
        segment_count = std::clamp<std::size_t>(segment_count, 1U, maximum_rail_surface_segments);
    }
    std::vector<RailPathSample> points;
    points.reserve(segment_count + 1U);
    const double edge_dx = to.x - from.x;
    const double edge_dz = to.z - from.z;
    const double edge_length = std::hypot(edge_dx, edge_dz);
    const double normal_x = -edge_dz / edge_length;
    const double normal_z = edge_dx / edge_length;
    const auto shared_endpoint = [&](const rail::RailNode& node) {
        if (!joint_modes) return false;
        const auto entry = joint_modes->find(node.id);
        return entry != joint_modes->end() && entry->second == 3U;
    };
    const auto ground_at = [&](const rail::RailNode& node) {
        return terrain ? rail::surface_rail_formation_elevation(*terrain,node.x,node.z,normal_x,normal_z,formation_track_offset) : node.elevation;
    };
    const bool start_joint = terrain && shared_endpoint(from);
    const bool end_joint = terrain && shared_endpoint(to);
    const double start_ground = start_joint ? ground_at(from) : from.elevation;
    const double start_elevation = start_joint ? std::max(from.elevation,start_ground) : from.elevation;
    const double end_ground = end_joint ? ground_at(to) : to.elevation;
    const double end_elevation = end_joint ? std::max(to.elevation,end_ground) : to.elevation;
    const double approach = std::min(12.0,edge_length*.5);
    const auto approach_weight = [approach](double distance) {
        const double t=std::clamp(distance/std::max(.001,approach),0.0,1.0);
        return 1.0-t*t*(3.0-2.0*t);
    };
    for (std::size_t index = 0U; index <= segment_count; ++index) {
        const double local_t = static_cast<double>(index) / static_cast<double>(segment_count);
        const double t = first_t + (last_t - first_t) * local_t;
        const double x = from.x + (to.x - from.x) * t;
        const double z = from.z + (to.z - from.z) * t;
        // Surface track is a render-time skin over the complete edited terrain
        // surface. Bridges/elevated track retain their authoritative endpoint
        // elevations and therefore remain exactly linear.
        double elevation = follows_surface && !bundle_edge ?
            rail::surface_rail_formation_elevation(*terrain, x, z, normal_x, normal_z,
                formation_track_offset) :
            start_elevation + (end_elevation - start_elevation) * t;
        if (follows_surface && bundle_edge && bundle_edge->profile && bundle_edge->interval) {
            const auto& profile = *bundle_edge->profile;
            const auto& interval = *bundle_edge->interval;
            const double distance = std::lerp(interval.s_begin, interval.s_end, interval.forward ? t : 1.0 - t);
            auto upper = std::upper_bound(profile.distances.begin(), profile.distances.end(), distance);
            const auto segment = std::clamp<std::size_t>(static_cast<std::size_t>(upper - profile.distances.begin()),
                1U, profile.distances.size() - 1U);
            const auto& a = profile.bundle->centreline[segment - 1U];
            const auto& b = profile.bundle->centreline[segment];
            const double length_on_centre = profile.distances[segment] - profile.distances[segment - 1U];
            if (length_on_centre > 1.0e-9) {
                const double fraction = std::clamp((distance - profile.distances[segment - 1U]) / length_on_centre, 0.0, 1.0);
                elevation = rail::surface_rail_formation_elevation(*terrain,
                    std::lerp(a.x, b.x, fraction), std::lerp(a.z, b.z, fraction),
                    -(b.z - a.z) / length_on_centre, (b.x - a.x) / length_on_centre, 0.0);
            }
        } else if (follows_surface) {
            if (start_joint) elevation += (start_elevation-start_ground)*approach_weight(t*edge_length);
            if (end_joint) elevation += (end_elevation-end_ground)*approach_weight((1-t)*edge_length);
        }
        if (!finite_position(x, z, elevation)) return {};
        points.push_back({x, z, elevation});
    }
    if (!follows_surface || points.size() <= 2U) return points;

    // Vertical-profile RDP: never let the simplified ballast line pass more
    // than 2 cm below a probed formation, while allowing a modest engineered
    // cut/fill bridge over shallow depressions.  Dense probes cost only during
    // cached mesh construction; the retained points determine frame cost.
    std::vector<bool> keep(points.size(), false);
    keep.front() = true;
    keep.back() = true;
    std::vector<std::array<std::size_t, 2U>> pending{{{0U, points.size() - 1U}}};
    while (!pending.empty()) {
        const auto range = pending.back();
        pending.pop_back();
        if (range[1] <= range[0] + 1U) continue;
        double worst_score = 1.0;
        std::size_t split = range[0];
        for (std::size_t index = range[0] + 1U; index < range[1]; ++index) {
            const double alpha = static_cast<double>(index - range[0]) /
                static_cast<double>(range[1] - range[0]);
            const double line_elevation = points[range[0]].elevation +
                (points[range[1]].elevation - points[range[0]].elevation) * alpha;
            const double clipping = points[index].elevation - line_elevation;
            const double floating = line_elevation - points[index].elevation;
            const double score = std::max(
                clipping / rail_surface_clipping_tolerance_m,
                floating / rail_surface_floating_tolerance_m);
            if (score > worst_score) {
                worst_score = score;
                split = index;
            }
        }
        if (split == range[0]) continue;
        keep[split] = true;
        pending.push_back({split, range[1]});
        pending.push_back({range[0], split});
    }
    std::vector<RailPathSample> simplified;
    simplified.reserve(points.size());
    for (std::size_t index = 0U; index < points.size(); ++index) {
        if (keep[index]) simplified.push_back(points[index]);
    }
    return simplified;
}

void stop_marker(RoadRenderMesh& mesh, double x, double z, double elevation, double radius,
    const float color[4], std::uint8_t visual_code, double height_offset) {
    if (!finite_position(x, z, elevation) || !std::isfinite(radius) || radius <= 0.0) return;
    constexpr std::size_t sides = 12U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(elevation + height_offset),
        static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
    mesh.structural_values.push_back(visual_code);
    for (std::size_t index = 0U; index < sides; ++index) {
        const double angle = static_cast<double>(index) * 6.28318530717958647692 /
            static_cast<double>(sides);
        mesh.vertices.push_back({{static_cast<float>(x + std::cos(angle) * radius),
            static_cast<float>(elevation + height_offset),
            static_cast<float>(z + std::sin(angle) * radius)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(visual_code);
    }
    for (std::size_t index = 0U; index < sides; ++index) {
        const auto next = static_cast<std::uint32_t>((index + 1U) % sides);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U + static_cast<std::uint32_t>(index),
            base + 1U + next});
    }
}

void oriented_side_band(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags = 0U);
void oriented_end_panel(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double along_offset, double side_offset, double width, double height,
    const float color[4], std::uint8_t code, std::uint32_t road_flags);
struct TrainPartRanges {
    std::array<std::array<std::size_t,2>,6> parts{};
};
void apply_train_rig(RoadRenderMesh& mesh,std::size_t begin,const TrainPartRanges& ranges,
    double x,double z,double elevation,double heading,double length,const RailVehicleRenderRig& rig) {
    if(!rig.active)return;
    const double c=std::cos(heading),sn=std::sin(heading);
    const double bogie=std::min(6.35,length*.33);
    const std::array<double,7> offsets{0.,-bogie,bogie,-bogie-.82,-bogie+.82,bogie-.82,bogie+.82};
    std::array<std::array<product::Point,3>,7> axes;
    for(std::size_t part=0;part<axes.size();++part) {
        const auto& f=rig.frames[part];
        const double ch=std::cos(f.heading),sh=std::sin(f.heading);
        const double cr=std::cos(f.roll),sr=std::sin(f.roll),cp=std::cos(f.pitch),sp=std::sin(f.pitch);
        axes[part]={product::Point{cp*ch,sp,cp*sh},
            product::Point{-cr*sp*ch+sr*sh,cr*cp,-cr*sp*sh-sr*ch},
            product::Point{-sr*sp*ch-cr*sh,sr*cp,-sr*sp*sh+cr*ch}};
    }
    for(auto i=begin;i<mesh.vertices.size();++i) {
        std::size_t part=0;
        // Axles override their parent bogie interval.
        for(std::size_t j=0;j<ranges.parts.size();++j)
            if(i>=ranges.parts[j][0]&&i<ranges.parts[j][1])part=j+1;
        const auto& f=rig.frames[part];auto& v=mesh.vertices[i];
        const auto& axis=axes[part];
        const auto rotate=[&](double along,double up,double lateral) {
            return product::Point{along*axis[0][0]+up*axis[1][0]+lateral*axis[2][0],
                along*axis[0][1]+up*axis[1][1]+lateral*axis[2][1],
                along*axis[0][2]+up*axis[1][2]+lateral*axis[2][2]};
        };
        const auto p=rotate((v.position[0]-x)*c+(v.position[2]-z)*sn-offsets[part],
            v.position[1]-elevation-rail::rail_train_contact_height,-(v.position[0]-x)*sn+(v.position[2]-z)*c);
        v.position[0]=static_cast<float>(f.x+p[0]);v.position[1]=static_cast<float>(f.elevation+rail::rail_train_contact_height+p[1]);
        v.position[2]=static_cast<float>(f.z+p[2]);
        if((v.road_flags&product::smooth_normal_flag)!=0) {
            const auto packed=v.road_profile;
            const double nx=static_cast<double>(packed&1023U)/1023.*2.-1.;
            const double ny=static_cast<double>((packed>>10U)&1023U)/1023.*2.-1.;
            const double nz=static_cast<double>((packed>>20U)&1023U)/1023.*2.-1.;
            v.road_profile=product::pack_normal(rotate(nx*c+nz*sn,ny,-nx*sn+nz*c));
        }
    }
}

void append_tokyo_commuter_car_raw(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, double length, const float accent[4],
    bool positive_cab, bool negative_cab, bool positive_headlights,
    bool negative_tail_lights, bool motor_car, bool pantograph,
    double wheel_travel=0.0, double door_open=0.0, double door_side=0.0, TrainPartRanges* ranges=nullptr);

struct CommuterCarTemplateKey {
    double heading = 0.0, length = 0.0, wheel_travel = 0.0;
    double door_open = 0.0, door_side = 0.0;
    std::array<float, 4U> accent{};
    bool positive_cab = false, negative_cab = false;
    bool positive_headlights = false, negative_tail_lights = false;
    bool motor_car = false, pantograph = false;
    bool operator==(const CommuterCarTemplateKey&) const = default;
};

struct CommuterCarTemplateEntry {
    CommuterCarTemplateKey key;
    RoadRenderMesh mesh;
    TrainPartRanges ranges;
};

struct CommuterCarTemplateCache {
    std::vector<CommuterCarTemplateKey> candidates;
    std::vector<CommuterCarTemplateEntry> entries;
};
inline constexpr std::size_t maximum_commuter_car_templates = 16U;

void append_tokyo_commuter_car_cached(RoadRenderMesh& mesh,
    CommuterCarTemplateCache& cache, double x, double z, double elevation,
    double heading, double length, const float accent[4], bool positive_cab,
    bool negative_cab, bool positive_headlights, bool negative_tail_lights,
    bool motor_car, bool pantograph, double wheel_travel, double door_open,
    double door_side, TrainPartRanges* ranges=nullptr) {
    const CommuterCarTemplateKey key{heading, length, wheel_travel,
        door_open, door_side, {accent[0], accent[1], accent[2], accent[3]},
        positive_cab, negative_cab, positive_headlights, negative_tail_lights,
        motor_car, pantograph};
    const auto found = std::find_if(cache.entries.begin(), cache.entries.end(),
        [&key](const CommuterCarTemplateEntry& entry) { return entry.key == key; });
    if (found == cache.entries.end()) {
        const auto candidate = std::find(cache.candidates.begin(),
            cache.candidates.end(), key);
        if (candidate == cache.candidates.end()) {
            if (cache.candidates.size() + cache.entries.size() <
                maximum_commuter_car_templates)
                cache.candidates.push_back(key);
            append_tokyo_commuter_car_raw(mesh, x, z, elevation, heading, length,
                accent, positive_cab, negative_cab, positive_headlights,
                negative_tail_lights, motor_car, pantograph, wheel_travel,
                door_open, door_side, ranges);
            return;
        }
        cache.candidates.erase(candidate);
    }
    if (found == cache.entries.end() &&
        cache.entries.size() >= maximum_commuter_car_templates) {
        append_tokyo_commuter_car_raw(mesh, x, z, elevation, heading, length,
            accent, positive_cab, negative_cab, positive_headlights,
            negative_tail_lights, motor_car, pantograph, wheel_travel,
            door_open, door_side, ranges);
        return;
    }
    const RoadRenderMesh* local = nullptr;
    TrainPartRanges local_ranges;
    if (found != cache.entries.end()) {
        local = &found->mesh;
        local_ranges=found->ranges;
    } else {
        CommuterCarTemplateEntry entry;
        entry.key = key;
        append_tokyo_commuter_car_raw(entry.mesh, 0.0, 0.0, 0.0, heading,
            length, accent, positive_cab, negative_cab, positive_headlights,
            negative_tail_lights, motor_car, pantograph, wheel_travel,
            door_open, door_side, &entry.ranges);
        local_ranges=entry.ranges;
        cache.entries.push_back(std::move(entry));
        local = &cache.entries.back().mesh;
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    if(ranges) { *ranges=local_ranges;for(auto& part:ranges->parts)for(auto& index:part)index+=base; }
    mesh.vertices.reserve(mesh.vertices.size() + local->vertices.size());
    mesh.structural_values.insert(mesh.structural_values.end(),
        local->structural_values.begin(), local->structural_values.end());
    for (const auto& local_vertex : local->vertices) {
        auto vertex = local_vertex;
        vertex.position[0] = static_cast<float>(x + local_vertex.position[0]);
        vertex.position[1] = static_cast<float>(elevation + local_vertex.position[1]);
        vertex.position[2] = static_cast<float>(z + local_vertex.position[2]);
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.reserve(mesh.indices.size() + local->indices.size());
    for (const auto index : local->indices) mesh.indices.push_back(base + index);
}
constexpr double depot_shed_rear = -101.0;
constexpr double depot_shed_front = -70.0;
constexpr double depot_shed_length = depot_shed_front - depot_shed_rear;
constexpr double depot_shed_center = (depot_shed_front + depot_shed_rear) * .5;

void append_rail_depot_visual(RoadRenderMesh& mesh, const rail::RailDepot& depot,
    double elevation, double heading, std::span<const rail::RailService* const> parked_services);

// Per-thread eye for the crowd being built: the full-detail citizen is ~10x the
// vertices of a distant one, and a whole station crowd rebuilt at LOD0 every
// dynamic update cost hundreds of ms on huge cities.
struct CrowdLodEye { bool valid = false; double x = 0.0, y = 0.0, z = 0.0; };
inline thread_local CrowdLodEye crowd_lod_eye{};
constexpr std::uint32_t crowd_lod_auto = 0xFFFFFFFFU;

std::uint32_t crowd_lod_for(double x, double z, double elevation) {
    // Without a camera keep the cheap level: nothing can be inspected up close.
    if (!crowd_lod_eye.valid) return 2U;
    const double dx = x - crowd_lod_eye.x, dy = elevation - crowd_lod_eye.y, dz = z - crowd_lod_eye.z;
    const double d2 = dx * dx + dy * dy + dz * dz;
    return d2 < 30.0 * 30.0 ? 0U : d2 < 90.0 * 90.0 ? 1U : 2U;
}

void append_station_commuter(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, const float body_color[4], double stride = 0.0,
    bool seated = false, std::uint32_t lod = crowd_lod_auto) {
    if (lod == crowd_lod_auto) lod = crowd_lod_for(x, z, elevation);
    const auto quantized = static_cast<std::uint64_t>(
        std::clamp(static_cast<int>(body_color[0] * 255.0F), 0, 255)) * 131ULL +
        static_cast<std::uint64_t>(
            std::clamp(static_cast<int>(body_color[1] * 255.0F), 0, 255)) * 17ULL +
        static_cast<std::uint64_t>(
            std::clamp(static_cast<int>(body_color[2] * 255.0F), 0, 255));
    const unsigned appearance = product::citizen_appearance_for_id(quantized ^ 0x9E3779B97F4A7C15ULL);
    const bool walking = !seated && std::abs(stride) > 1e-4;
    const double gait_metres = walking ?
        (0.25 + stride * 1.5) * product::pedestrian_stride : 0.0;
    RoadRenderMesh local;
    product::Builder builder{local, 0.0, 0.0, 0.0, 0.0, station_pedestrian_visual_code};
    product::append_citizen(builder, gait_metres, appearance, lod, 1.0F, walking, seated);
    const double c = std::cos(heading);
    const double s = std::sin(heading);
    const auto first_vertex = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.reserve(mesh.vertices.size() + local.vertices.size());
    mesh.structural_values.reserve(mesh.structural_values.size() + local.vertices.size());
    mesh.indices.reserve(mesh.indices.size() + local.indices.size());
    for (std::size_t i = 0; i < local.vertices.size(); ++i) {
        auto v = local.vertices[i];
        const double lx = v.position[0];
        const double ly = v.position[1];
        const double lz = v.position[2];
        v.position[0] = static_cast<float>(x + lx * c - lz * s);
        v.position[1] = static_cast<float>(elevation + ly);
        v.position[2] = static_cast<float>(z + lx * s + lz * c);
        const auto n = v.road_profile;
        const double nx = static_cast<double>(n & 1023U) / 511.5 - 1.0;
        const double ny = static_cast<double>((n >> 10U) & 1023U) / 511.5 - 1.0;
        const double nz = static_cast<double>((n >> 20U) & 1023U) / 511.5 - 1.0;
        const double rnx = nx * c - nz * s;
        const double rnz = nx * s + nz * c;
        const auto pack = [](double val) {
            return static_cast<std::uint32_t>(std::clamp(std::llround((val * 0.5 + 0.5) * 1023.0), 0LL, 1023LL));
        };
        v.road_profile = pack(rnx) | (pack(ny) << 10U) | (pack(rnz) << 20U);
        v.asset_material |= rail_station_passenger_marker;
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(
            i < local.structural_values.size() ? local.structural_values[i] : std::uint8_t{0});
    }
    for (const auto idx : local.indices) {
        mesh.indices.push_back(first_vertex + idx);
    }
}

std::unordered_set<rail::RailEdgeId> legacy_double_track_centerlines(
    const rail::RailNetwork& network) {
    std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes;
    std::unordered_map<rail::RailEdgeId, const rail::RailEdge*> edges;
    std::unordered_map<rail::RailNodeId, std::vector<const rail::RailEdge*>> adjacent;
    for (const auto& node : network.nodes()) nodes.emplace(node.id, &node);
    for (const auto& edge : network.edges()) {
        edges.emplace(edge.id, &edge);
        if (!edge.enabled) continue;
        adjacent[edge.from].push_back(&edge);
        adjacent[edge.to].push_back(&edge);
    }
    std::vector<const rail::RailEdge*> pending;
    for (const auto& station : network.stations()) {
        for (const auto id : station.connected_edges) {
            const auto found = edges.find(id);
            if (found == edges.end()) continue;
            const auto& edge = *found->second;
            if (!edge.enabled || edge.station_internal) continue;
            for (const auto endpoint : {edge.from, edge.to}) {
                const auto node = nodes.find(endpoint);
                if (node != nodes.end() && std::hypot(node->second->x - station.x,
                        node->second->z - station.z) <= 2.5) {
                    pending.push_back(&edge);
                    break;
                }
            }
        }
    }
    // Legacy fixtures store a corridor centreline. Bank nodes and other
    // degree-two splits must retain that interpretation between stations.
    // Stop at junctions and station-internal tracks so construction edges
    // attached to a physical station port remain single physical tracks.
    std::unordered_set<rail::RailEdgeId> result;
    while (!pending.empty()) {
        const auto* edge = pending.back();
        pending.pop_back();
        if (!result.insert(edge->id).second) continue;
        for (const auto endpoint : {edge->from, edge->to}) {
            const auto found = adjacent.find(endpoint);
            if (found == adjacent.end() || found->second.size() != 2U) continue;
            for (const auto* next : found->second)
                if (!next->station_internal && !result.contains(next->id)) pending.push_back(next);
        }
    }
    return result;
}

bool legacy_double_track_centerline(const rail::RailNetwork& network,
    const rail::RailEdge& edge) {
    return !edge.station_internal && legacy_double_track_centerlines(network).contains(edge.id);
}

std::optional<rail::RailSnapTarget> parallel_track_at_midpoint(
    const rail::RailNetwork& network, const rail::RailEdge& edge,
    const rail::RailNode& from, const rail::RailNode& to) {
    rail::RailSnapTarget midpoint{};
    midpoint.kind = rail::RailSnapKind::EdgePoint;
    midpoint.x = (from.x + to.x) * 0.5;
    midpoint.z = (from.z + to.z) * 0.5;
    midpoint.elevation = (from.elevation + to.elevation) * 0.5;
    midpoint.elevation_mode = edge.elevation_mode;
    midpoint.edge_id = edge.id;
    const auto companion = network.parallel_track_target(midpoint);
    if (!companion || companion->edge_id == 0U || companion->edge_id == edge.id)
        return std::nullopt;
    return companion;
}

void append_rail_earthwork_face(RoadRenderMesh& mesh,
    const std::array<std::array<double, 3U>, 4U>& points,
    const float color[4], std::uint32_t material) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto& point = points[index];
        if (!finite_position(point[0], point[2], point[1])) return;
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(point[0]);
        vertex.position[1] = static_cast<float>(point[1]);
        vertex.position[2] = static_cast<float>(point[2]);
        std::copy_n(color, 4U, vertex.color);
        vertex.road_coordinates[0] = index == 0U || index == 3U ? 0.0F : 1.0F;
        vertex.road_coordinates[1] = static_cast<float>(point[0] + point[2]);
        vertex.asset_material = material;
        mesh.vertices.push_back(vertex);
    }
    // Earthwork faces can be viewed from the valley or formation side. Keep
    // the bounded civil surface two-sided without a translucent material.
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U, base + 2U, base + 1U,
        base, base + 3U, base + 2U, base});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U,
        rail_track_visual_code);
}

void append_rail_surface_earthworks(RoadRenderMesh& mesh,
    std::span<const RailPathSample> path,
    const terrain::TerrainHeightfield& terrain,
    const std::optional<rail::RailSnapTarget>& companion,
    bool legacy_double, CorridorRenderLod lod,
    const RoadRenderBounds* render_bounds) {
    if (lod == CorridorRenderLod::Far || path.size() < 2U) return;
    const float exposed_earth[]{0.38F, 0.29F, 0.18F, 1.0F};
    const float retaining_concrete[]{0.43F, 0.45F, 0.43F, 1.0F};
    const float drainage[]{0.20F, 0.23F, 0.22F, 1.0F};
    constexpr double visible_delta = 0.20;
    constexpr double retaining_delta = 1.20;
    const auto material = rail_earthwork_ground_marker |
        rail_earthwork_dirt_texture;
    const auto stride = lod == CorridorRenderLod::Near ? 1U : 2U;
    for (std::size_t first_index = 0U; first_index + 1U < path.size();
         first_index += stride) {
        const auto second_index = std::min(first_index + stride, path.size() - 1U);
        const auto& a = path[first_index];
        const auto& b = path[second_index];
        const auto length = std::hypot(b.x - a.x, b.z - a.z);
        if (!(length > 0.05)) continue;
        const auto nx = -(b.z - a.z) / length;
        const auto nz = (b.x - a.x) / length;
        const auto formation_half_width = legacy_double ? 4.05 : 2.15;
        for (const double side : {-1.0, 1.0}) {
            if (companion) {
                const auto midpoint_x = (a.x + b.x) * 0.5;
                const auto midpoint_z = (a.z + b.z) * 0.5;
                const auto toward_companion = (companion->x - midpoint_x) * nx +
                    (companion->z - midpoint_z) * nz;
                if (toward_companion * side > 0.0) continue;
            }
            const auto inner = formation_half_width * side;
            const auto outer = (formation_half_width +
                (lod == CorridorRenderLod::Near ? 3.2 : 4.5)) * side;
            const auto ax_inner = a.x + nx * inner;
            const auto az_inner = a.z + nz * inner;
            const auto bx_inner = b.x + nx * inner;
            const auto bz_inner = b.z + nz * inner;
            const auto ax_outer = a.x + nx * outer;
            const auto az_outer = a.z + nz * outer;
            const auto bx_outer = b.x + nx * outer;
            const auto bz_outer = b.z + nz * outer;
            if (render_bounds != nullptr) {
                constexpr double allowance = 0.90;
                const RoadRenderBounds expanded{render_bounds->minimum_x - allowance,
                    render_bounds->minimum_y - allowance,
                    render_bounds->maximum_x + allowance,
                    render_bounds->maximum_y + allowance};
                if (!point_in_bounds(ax_outer, az_outer, &expanded) ||
                    !point_in_bounds(bx_outer, bz_outer, &expanded)) continue;
            }
            const auto ground_a = static_cast<double>(
                terrain.sample_render_height(ax_outer, az_outer));
            const auto ground_b = static_cast<double>(
                terrain.sample_render_height(bx_outer, bz_outer));
            const auto delta_a = a.elevation - ground_a;
            const auto delta_b = b.elevation - ground_b;
            if (std::max(std::abs(delta_a), std::abs(delta_b)) < visible_delta)
                continue;

            append_rail_earthwork_face(mesh, {{{ax_inner, a.elevation + 0.018, az_inner},
                {ax_outer, ground_a + 0.025, az_outer},
                {bx_outer, ground_b + 0.025, bz_outer},
                {bx_inner, b.elevation + 0.018, bz_inner}}},
                exposed_earth, material);
            const auto average_delta = (delta_a + delta_b) * 0.5;
            if (average_delta >= 0.0) ++mesh.rail_fill_slope_sections;
            else ++mesh.rail_cut_slope_sections;

            if (delta_a * delta_b > 0.0 &&
                std::min(std::abs(delta_a), std::abs(delta_b)) >= retaining_delta) {
                append_rail_earthwork_face(mesh, {{{ax_inner, a.elevation + 0.055, az_inner},
                    {ax_inner, ground_a + 0.02, az_inner},
                    {bx_inner, ground_b + 0.02, bz_inner},
                    {bx_inner, b.elevation + 0.055, bz_inner}}},
                    retaining_concrete, rail_earthwork_ground_marker);
                ++mesh.rail_retaining_wall_sections;
            }
            if (lod == CorridorRenderLod::Near && average_delta < -0.35) {
                const auto first_vertex = mesh.vertices.size();
                quad(mesh, ax_inner, az_inner, a.elevation + 0.025,
                    bx_inner, bz_inner, b.elevation + 0.025, 0.13,
                    drainage, rail_track_visual_code, 0.015);
                for (std::size_t vertex = first_vertex; vertex < mesh.vertices.size(); ++vertex)
                    mesh.vertices[vertex].asset_material = rail_earthwork_ground_marker;
                ++mesh.rail_drainage_sections;
            }
        }
        if (second_index + 1U >= path.size()) break;
    }
}

} // namespace

void append_station_cycle_pocket(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, CorridorRenderLod lod) {
    if (!finite_position(x,z,elevation) || !std::isfinite(heading) ||
        lod == CorridorRenderLod::Far) return;
    const auto first = mesh.vertices.size();
    const double tx=std::cos(heading), tz=std::sin(heading), nx=-tz, nz=tx;
    const float metal[]{.36F,.42F,.43F,1}, roof[]{.21F,.32F,.35F,1};
    const float tire[]{.07F,.08F,.09F,1}, paver[]{.43F,.44F,.41F,1};
    const float paint[3][4]{{.62F,.22F,.17F,1},{.19F,.37F,.49F,1},{.65F,.65F,.59F,1}};
    const auto part=[&](double u,double v,double y,double w,double d,double h,const float* c) {
        oriented_prism(mesh,x+tx*u+nx*v,z+tz*u+nz*v,elevation+y,
            heading,w,d,h,c,rail_station_visual_code);
    };
    oriented_prism(mesh,x,z,elevation+.06,heading,6.4,2.6,.035,paver,
        rail_station_visual_code,rail_station_tile_surface << road_render_surface_shift);
    part(0,.15,2.12,6.4,2.3,.10,roof);
    for (double u : {-2.85,2.85}) {
        part(u,.95,.095,.09,.09,2.03,metal);
        part(u,.95,1.97,.13,.13,.15,metal);
    }
    for (unsigned slot=0;slot<8;++slot) {
        const double u=-2.45+slot*.70;
        part(u,.55,.095,.07,.85,.055,metal);
        if (slot==2 || slot==6) continue; // vacant bays break mechanical repetition
        const auto beam=[&](double a,double ay,double b,double by,const float* c,double thick=.035) {
            offset_prism(mesh,{x+tx*u+nx*a,z+tz*u+nz*a,elevation+ay},
                {x+tx*u+nx*b,z+tz*u+nz*b,elevation+by},0,thick*.5,0,thick,c,rail_station_visual_code);
        };
        const unsigned segments=lod==CorridorRenderLod::Near ? 12U:8U;
        for (double axle : {-.56,.56}) {
            for (unsigned s=0;s<segments;++s) {
                const double a=2*std::numbers::pi_v<double>*s/segments;
                const double b=2*std::numbers::pi_v<double>*(s+1)/segments;
                beam(axle+std::cos(a)*.29,.40+std::sin(a)*.29,
                    axle+std::cos(b)*.29,.40+std::sin(b)*.29,tire,.055);
            }
        }
        beam(-.56,.40,-.12,.78,paint[slot%3]);
        beam(-.12,.78,.08,.40,paint[slot%3]);
        beam(.08,.40,-.56,.40,paint[slot%3]);
        beam(.08,.40,.43,.82,paint[slot%3]);
        beam(.43,.82,-.12,.78,paint[slot%3]);
        beam(.56,.40,.38,1.0,metal);
        part(u,-.12,.83,.20,.29,.06,tire);
        part(u,.38,1.01,.42,.055,.05,metal);
        if (lod==CorridorRenderLod::Near) {
            part(u,.65,.79,.35,.31,.21,metal); // everyday front basket
            part(u,.65,1.005,.28,.24,.015,tire);
        }
    }
    for (auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material |= rail_station_cycle_marker;
}

std::uint32_t rail_station_passenger_visual_count(
    double usage, double waiting_passengers) noexcept {
    const auto activity = std::max(usage, waiting_passengers);
    if (!(activity > 0.0) || !std::isfinite(activity)) return 0U;
    return static_cast<std::uint32_t>(std::clamp(
        std::ceil(std::log2(1.0 + activity / 40.0)), 1.0, 6.0));
}

std::optional<RailCabView> build_rail_cab_view(
    const rail::RailVehiclePose& previous, const rail::RailVehiclePose& current,
    double interpolation, double train_length_metres,
    double vertical_fov_radians) noexcept {
    if (!previous.valid || !current.valid ||
        previous.service_id != current.service_id ||
        previous.trainset_index != current.trainset_index ||
        !std::isfinite(interpolation) || !std::isfinite(train_length_metres) ||
        train_length_metres <= 0.0 || !std::isfinite(vertical_fov_radians)) return {};
    interpolation = std::clamp(interpolation, 0.0, 1.0);
    const auto lerp = [interpolation](double left, double right) {
        return std::lerp(left, right, interpolation);
    };
    const double heading_delta = std::remainder(
        current.heading_radians - previous.heading_radians,
        std::numbers::pi_v<double> * 2.0);
    // A service reverses direction at a terminus without physically rotating
    // the train. Do not make the driver's view spin through 180 degrees during
    // the single interpolated frame where that state changes.
    const double heading = std::abs(heading_delta) > std::numbers::pi_v<double> * 0.5 ?
        current.heading_radians : previous.heading_radians + heading_delta * interpolation;
    const double direction_x = std::cos(heading);
    const double direction_z = std::sin(heading);
    const double x = lerp(previous.x, current.x);
    const double z = lerp(previous.z, current.z);
    const double elevation = lerp(previous.elevation, current.elevation);

    constexpr double cab_eye_height = 2.75;
    // This is the driver's eye inside the leading cab, not a chase camera.
    // The renderer omits only this occupied consist while the view is active;
    // other authoritative trains remain visible through the windscreen.
    constexpr double cab_eye_inset = 1.1;
    // Japanese commuter cabs place the driver left of the track centreline.
    // Keep the offset well inside the 3.1 m body while making the running rail
    // read slightly to the right, as it does from the real driving position.
    constexpr double driver_left_offset = 0.42;
    constexpr double focus_distance = 14.0;
    constexpr double view_pitch = 1.53588974175501; // 88 degrees, slight view toward track
    // RailVehiclePose is sampled from the authoritative route graph. Never
    // extrapolate a ten-car formation length along only the current edge's
    // tangent: the front would leave a shallow curve, and a short station
    // compatibility edge could throw the camera almost 200 m sideways. Keep
    // the eye just inside the route-bound reference point instead.
    const double eye_x = x + direction_x * cab_eye_inset +
        direction_z * driver_left_offset;
    const double eye_z = z + direction_z * cab_eye_inset -
        direction_x * driver_left_offset;
    const double eye_y = elevation + cab_eye_height;
    const double forward_down = -std::cos(view_pitch);
    const double safe_fov = std::clamp(vertical_fov_radians,
        0.5235987755982988, 1.3962634015954636);

    RailCabView result{};
    result.camera.allow_horizon = true;
    result.camera.projection = CameraProjection::Perspective;
    result.camera.vertical_fov = safe_fov;
    result.camera.pitch = view_pitch;
    result.camera.yaw = std::remainder(std::numbers::pi_v<double> * 0.5 - heading,
        std::numbers::pi_v<double> * 2.0);
    result.camera.world_height = 2.0 * focus_distance * std::tan(safe_fov * 0.5);
    result.camera.distance = focus_distance;
    result.camera.center_x = eye_x + direction_x * std::sin(view_pitch) * focus_distance;
    result.camera.center_y = eye_z + direction_z * std::sin(view_pitch) * focus_distance;
    result.camera.target_height = eye_y + forward_down * focus_distance;
    result.speed_kmh = std::max(0.0,
        lerp(previous.speed_metres_per_second, current.speed_metres_per_second) * 3.6);
    result.service_id = current.service_id;
    result.trainset_index = current.trainset_index;
    sanitize_camera(result.camera, 2.0, 250000.0);
    return result;
}

CentralStationSpatialLayout central_station_spatial_layout(
    double station_x, double station_z, double heading_radians,
    double hall_side, double civic_scale) noexcept {
    // Compatibility facade for the population fixture's narrow corridor.
    // New stations consume their exact layout-aware rail-layer site directly.
    const auto site = rail::central_station_site_layout(station_x, station_z,
        heading_radians, hall_side, civic_scale, rail::RailStationLayout::CorridorThreeCar);
    return {site.hall, site.street_plaza, site.opposite_landing, site.entrance_canopy};
}

namespace {
void append_tunnel_approaches(RoadRenderMesh& mesh, const rail::RailNetwork& network,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* bounds) {
    if (!terrain || std::none_of(network.edges().begin(),network.edges().end(),[](const auto& edge) {
        return edge.enabled && !edge.station_internal && edge.elevation_mode == rail::RailElevationMode::Underground;
    })) return;
    std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes;
    std::unordered_map<rail::RailNodeId, unsigned> outside_degree;
    std::unordered_map<rail::RailNodeId, unsigned> tunnel_degree;
    for (const auto& node : network.nodes()) nodes.emplace(node.id, &node);
    for (const auto& edge : network.edges()) {
        if (!edge.enabled) continue;
        auto& degree = edge.elevation_mode == rail::RailElevationMode::Underground ? tunnel_degree : outside_degree;
        ++degree[edge.from]; ++degree[edge.to];
    }
    const float concrete[]{.36F,.39F,.38F,1};
    const float shadow[]{.045F,.055F,.065F,1};
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.station_internal || edge.elevation_mode != rail::RailElevationMode::Underground) continue;
        const auto from = nodes.find(edge.from), to = nodes.find(edge.to);
        if (from == nodes.end() || to == nodes.end()) continue;
        const auto& a = *from->second; const auto& b = *to->second;
        const double length = std::hypot(b.x-a.x,b.z-a.z);
        if (length < .001) continue;
        const double nx = -(b.z-a.z)/length, nz = (b.x-a.x)/length;
        for (const auto* mouth : {&a,&b}) {
            // Internal four-metre samples must not each manufacture a portal.
            // Fully buried dead ends and underground stations have no surface
            // opening. Only an actual exposed tunnel boundary receives one.
            if (outside_degree[mouth->id] == 0 && tunnel_degree[mouth->id] != 1) continue;
            if (!point_in_bounds(mouth->x,mouth->z,bounds)) continue;
            const double ground=terrain->sample_render_height(mouth->x,mouth->z);
            if (outside_degree[mouth->id] == 0 && mouth->elevation < ground-.20) continue;
            const double direction = mouth == &a ? 1.0 : -1.0;
            const double heading = std::atan2((b.z-a.z)*direction,(b.x-a.x)*direction);
            const RailPathSample opening{mouth->x,mouth->z,mouth->elevation};
            const RailPathSample interior{mouth->x+(b.x-a.x)/length*direction*2.6,
                mouth->z+(b.z-a.z)/length*direction*2.6,mouth->elevation};
            offset_prism(mesh,opening,interior,0.0,2.22,5.15,.45,concrete,rail_track_visual_code);
            offset_prism(mesh,opening,interior,-2.02,.20,0.0,5.3,concrete,rail_track_visual_code);
            offset_prism(mesh,opening,interior,2.02,.20,0.0,5.3,concrete,rail_track_visual_code);
            // Dark vertical opening is behind the frame, aligned to railhead.
            oriented_prism(mesh,mouth->x+(b.x-a.x)/length*direction*.25,
                mouth->z+(b.z-a.z)/length*direction*.25,mouth->elevation,heading,
                .10,3.64,5.15,shadow,rail_track_visual_code,0);
            for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_tunnel_opening_marker;
            for (const double lateral : {-2.05,2.05})
                oriented_prism(mesh,mouth->x+nx*lateral,mouth->z+nz*lateral,
                    mouth->elevation,heading,.72,.46,5.6,concrete,rail_track_visual_code,0);
            oriented_prism(mesh,mouth->x,mouth->z,mouth->elevation+5.15,
                heading,.72,4.56,.45,concrete,rail_track_visual_code,0);
        }
    }
}

// Every edge resolves both endpoints during a mesh rebuild. Scanning the node
// list per lookup made a dense user-built network quadratic, so index it once.
// The first node of a duplicated id wins, matching the former linear scan.
class RailNodeIndex {
public:
    explicit RailNodeIndex(const rail::RailNetwork& network) {
        nodes_.reserve(network.nodes().size());
        for (const auto& node : network.nodes()) nodes_.emplace(node.id, &node);
    }
    [[nodiscard]] const rail::RailNode* find(rail::RailNodeId id) const noexcept {
        const auto entry = nodes_.find(id);
        return entry == nodes_.end() ? nullptr : entry->second;
    }

private:
    std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes_;
};
} // namespace

std::uint64_t rail_road_visual_signature(const rail::RailNetwork& network,
    const transport::RoadNetworkSource& roads, const RoadRenderBounds& bounds,
    CorridorRenderLod lod) {
    constexpr std::uint64_t seed = 1469598103934665603ULL;
    // Far LOD returns before fence and crossing generation in build_rail_mesh.
    if (lod == CorridorRenderLod::Far) return seed;

    const RailNodeIndex nodes(network);
    std::unordered_set<transport::RoadSegmentId> candidates;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.station_internal || edge.elevation_mode != rail::RailElevationMode::Surface)
            continue;
        const auto* from = nodes.find(edge.from);
        const auto* to = nodes.find(edge.to);
        double first = 0.0, last = 1.0;
        if (!from || !to || !clip_edge_to_bounds(*from, *to, &bounds, first, last)) continue;
        const double x0 = std::lerp(from->x, to->x, first);
        const double z0 = std::lerp(from->z, to->z, first);
        const double x1 = std::lerp(from->x, to->x, last);
        const double z1 = std::lerp(from->z, to->z, last);
        const double length = std::hypot(x1 - x0, z1 - z0);
        // Invalid geometry cannot be safely localized; retain global invalidation.
        if (!std::isfinite(length)) return roads.committed_change_stamp();
        if (length <= 0.001) continue;
        // The fence query is centered up to 4.05 m off the line, with a 20 m
        // road clearance and half a panel of slack. Panels normally span 4 m;
        // their count is capped at 512 for exceptionally long segments.
        // Crossing centers shift at most half the 5.8 m companion-track gap.
        const double padding = 32.0 + std::max(0.0, length / 1024.0 - 2.0);
        const auto chunks = static_cast<std::size_t>(
            std::clamp(std::ceil(length / 128.0), 1.0, 4096.0));
        for (std::size_t chunk = 0; chunk < chunks; ++chunk) {
            const double a = static_cast<double>(chunk) / chunks;
            const double b = static_cast<double>(chunk + 1U) / chunks;
            const double ax = std::lerp(x0, x1, a), az = std::lerp(z0, z1, a);
            const double bx = std::lerp(x0, x1, b), bz = std::lerp(z0, z1, b);
            const transport::RoadWorldPosition minimum{std::min(ax, bx) - padding,
                std::min(az, bz) - padding};
            const transport::RoadWorldPosition maximum{std::max(ax, bx) + padding,
                std::max(az, bz) + padding};
            const auto overlaps = [&](double px, double pz, double qx, double qz) {
                if (!std::isfinite(px) || !std::isfinite(pz) ||
                    !std::isfinite(qx) || !std::isfinite(qz)) return true;
                return std::max(px, qx) >= minimum.x && std::min(px, qx) <= maximum.x &&
                    std::max(pz, qz) >= minimum.y && std::min(pz, qz) <= maximum.y;
            };
            for (const auto id : roads.segments_in_bounds(minimum, maximum)) {
                if (candidates.contains(id)) continue;
                const auto* road = roads.find_segment(id);
                if (!road) continue;
                bool nearby = false;
                if (road->geometry.size() > 1U) {
                    for (std::size_t i = 1U; i < road->geometry.size() && !nearby; ++i)
                        nearby = overlaps(road->geometry[i - 1U].x, road->geometry[i - 1U].y,
                            road->geometry[i].x, road->geometry[i].y);
                } else {
                    const auto* r0 = roads.find_node(road->from_node);
                    const auto* r1 = roads.find_node(road->to_node);
                    nearby = !r0 || !r1 || overlaps(r0->position.x, r0->position.y,
                        r1->position.x, r1->position.y);
                }
                if (nearby) candidates.insert(id);
            }
        }
    }

    std::vector<transport::RoadSegmentId> ordered(candidates.begin(), candidates.end());
    std::sort(ordered.begin(), ordered.end());
    auto hash = seed;
    const auto add = [&hash](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    const auto add_position = [&add](double x, double z) {
        add(std::bit_cast<std::uint64_t>(x));
        add(std::bit_cast<std::uint64_t>(z));
    };
    add(ordered.size());
    for (const auto id : ordered) {
        const auto* road = roads.find_segment(id);
        if (!road) continue;
        add(id);
        add(static_cast<std::uint64_t>(road->grade));
        add(static_cast<std::uint64_t>(road->profile));
        if (road->geometry.size() > 1U) {
            add(road->geometry.size());
            for (const auto& point : road->geometry) add_position(point.x, point.y);
        } else {
            add(0U);
            for (const auto node_id : {road->from_node, road->to_node}) {
                const auto* node = roads.find_node(node_id);
                add(node ? 1U : 0U);
                if (node) add_position(node->position.x, node->position.y);
            }
        }
    }
    return hash;
}

RailTrainElevationResolver::RailTrainElevationResolver(const rail::RailNetwork& network,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* render_bounds) noexcept
    : network_(network), terrain_(terrain), render_bounds_(render_bounds) {}

double RailTrainElevationResolver::formation_elevation(const rail::RailVehiclePose& pose) {
    if (terrain_ == nullptr) return pose.elevation;
    if (edges_.empty() && !network_.edges().empty()) {
        edges_.reserve(network_.edges().size());
        for (const auto& candidate : network_.edges()) edges_.emplace(candidate.id, &candidate);
        stations_.reserve(network_.stations().size());
        for (const auto& station : network_.stations()) stations_.emplace(station.id, &station);
        nodes_.reserve(network_.nodes().size());
        for (const auto& node : network_.nodes()) nodes_.emplace(node.id, &node);
    }
    const auto edge_entry = edges_.find(pose.edge_id);
    if (edge_entry == edges_.end()) return pose.elevation;
    const rail::RailEdge* edge = edge_entry->second;
    if (edge->elevation_mode == rail::RailElevationMode::Underground) return pose.elevation;
    if (joint_modes_.empty()) joint_modes_ = rail_joint_modes(network_);
    if (edge->elevation_mode != rail::RailElevationMode::Surface) {
        const auto mixed = [&](rail::RailNodeId id) {
            const auto entry=joint_modes_.find(id);
            return entry!=joint_modes_.end() && entry->second==3U;
        };
        // Existing elevated/station poses already carry their structural
        // height. Only a mixed surface/structure seam needs the shared datum.
        if (!mixed(edge->from) && !mixed(edge->to)) return pose.elevation;
    }

    const rail::RailStationId station_id = pose.dwelling && pose.station_id != 0U ?
        pose.station_id : edge->station_internal ? edge->station_id : 0U;
    if (station_id != 0U) {
        const auto station = stations_.find(station_id);
        if (station != stations_.end()) {
            const auto [cached, inserted] = station_elevations_.try_emplace(station_id);
            if (inserted) cached->second = rail::station_formation_elevation(network_, *station->second, terrain_);
            return cached->second;
        }
    }

    const auto from_entry = nodes_.find(edge->from);
    const auto to_entry = nodes_.find(edge->to);
    if (from_entry == nodes_.end() || to_entry == nodes_.end()) return pose.elevation;
    const rail::RailNode* from = from_entry->second;
    const rail::RailNode* to = to_entry->second;
    const double dx = to->x - from->x, dz = to->z - from->z;
    const double squared_length = dx * dx + dz * dz;
    if (!(squared_length > 1.0e-6)) return pose.elevation;
    const auto [cached, inserted] = edge_profiles_.try_emplace(edge->id);
    if (inserted) {
        const double track_offset = legacy_double_track_centerline(network_, *edge) ?
            rail::rail_standard_station_track_offset : 0.0;
        auto path = edge_path(*edge, *from, *to, terrain_, render_bounds_, track_offset, CorridorRenderLod::Near, &joint_modes_);
        if (path.size() < 2U && render_bounds_ != nullptr)
            path = edge_path(*edge, *from, *to, terrain_, nullptr, track_offset, CorridorRenderLod::Near, &joint_modes_);
        cached->second.reserve(path.size());
        for (const auto& sample : path)
            cached->second.push_back({std::clamp(((sample.x - from->x) * dx +
                (sample.z - from->z) * dz) / squared_length, 0.0, 1.0), sample.elevation});
    }
    const auto& profile = cached->second;
    if (profile.empty()) return pose.elevation;
    const double fraction = std::clamp(((pose.x - from->x) * dx +
        (pose.z - from->z) * dz) / squared_length, 0.0, 1.0);
    const auto upper = std::lower_bound(profile.begin(), profile.end(), fraction,
        [](const ProfileSample& sample, double value) { return sample.fraction < value; });
    if (upper == profile.begin()) return upper->elevation;
    if (upper == profile.end()) return profile.back().elevation;
    const auto& lower = *(upper - 1);
    const double span = upper->fraction - lower.fraction;
    return span > 1.0e-12 ? std::lerp(lower.elevation, upper->elevation,
        (fraction - lower.fraction) / span) : upper->elevation;
}

RailStationServiceGuide rail_station_service_guide(const rail::RailNetwork& network,
    const rail::RailStation& station, unsigned platform,int track_index) {
    RailStationServiceGuide guide;
    for (const auto& service : network.services()) {
        if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
        for (std::size_t i=0; i<service.stop_points.size(); ++i) {
            const auto& stop=service.stop_points[i];
            if (stop.station_id!=station.id ||
                (i<service.stopping_pattern.size() && !service.stopping_pattern[i])) continue;
            const unsigned served=station.layout==rail::RailStationLayout::CentralTenCar ?
                stop.track_index/2U : station.layout==rail::RailStationLayout::IslandTwoTrack?0U:stop.track_index;
            if (served!=platform || (track_index>=0&&stop.track_index!=static_cast<unsigned>(track_index))) continue;
            guide.active=true;
            guide.line_name=service.name.empty()?"SERVICE":service.name;
            guide.color={static_cast<float>(std::clamp(service.color_r,0.,1.)),
                static_cast<float>(std::clamp(service.color_g,0.,1.)),
                static_cast<float>(std::clamp(service.color_b,0.,1.))};
            guide.adjacent_stop=station_adjacent_label(network,station,platform,track_index);
            if (std::isfinite(service.headway_minutes) && service.headway_minutes>0.) {
                const auto minutes=static_cast<unsigned>(std::clamp(std::ceil(service.headway_minutes),1.,999.));
                guide.interval_label="~ "+std::to_string(minutes)+" MIN INTERVAL";
            } else guide.interval_label="INTERVAL --";
            return guide;
        }
    }
    guide.line_name="NO SERVICE";
    return guide;
}



// The existing junction signal is a static visual annotation, not a block aspect.
// Capture fixtures use this same part without modifying the railway topology.
void append_rail_signal(RoadRenderMesh& mesh, double x, double z, double elevation,
    double heading, CorridorRenderLod lod) {
    const float steel[]{.37F,.42F,.44F,1}, housing[]{.075F,.085F,.09F,1};
    const float white[]{.82F,.83F,.78F,1}, cabinet[]{.43F,.47F,.46F,1};
    const float red[]{.88F,.12F,.08F,1}, green[]{.20F,.82F,.43F,1}, dark[]{.10F,.11F,.10F,1};
    const double tx=std::cos(heading), tz=std::sin(heading);
    const auto part=[&](double along,double side,double y,double length,double width,double height,const float* color) {
        oriented_prism(mesh,x+tx*along-tz*side,z+tz*along+tx*side,elevation+y,
            heading,length,width,height,color,rail_track_visual_code);
    };
    part(0,0,.08,.10,.10,2.10,steel);
    part(0,0,1.87,.25,.40,1.02,housing);
    if (lod != CorridorRenderLod::Near) return;
    part(.02,.36,1.85,.06,.26,.20,white);
    part(0,.46,.05,.42,.38,.65,cabinet);
    product::Builder detail{mesh,x,elevation,z,heading,rail_track_visual_code};
    for (int lamp=0;lamp<3;++lamp) {
        const double y=2.70-lamp*.30;
        part(-.17,0,y+.12,.22,.34,.045,housing);
        const float* color=lamp==0?red:lamp==2?green:dark;
        const product::Color tint{color[0],color[1],color[2],1};
        const product::Point center{-.131,y,0};
        for (unsigned i=0;i<8;++i) {
            const double a=i*2*std::numbers::pi/8, b=(i+1)*2*std::numbers::pi/8;
            const product::Point q{-.131,y+.11*std::sin(a),.11*std::cos(a)};
            const product::Point r{-.131,y+.11*std::sin(b),.11*std::cos(b)};
            detail.triangle(center,q,r,tint);
        }
    }
}

static void append_rail_civil_supports(RoadRenderMesh& mesh,
    const RailPathSample& first, const RailPathSample& second, bool is_bridge,
    double deck_half_width, const terrain::TerrainHeightfield* terrain,
    CorridorRenderLod lod, const float* structure_color, const float* viaduct_concrete) {
    const double dx = second.x - first.x, dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (length <= 0.001) return;
    const double heading = std::atan2(dz, dx);
    const auto mark_concrete = [&](std::size_t begin, float lower) {
        for (std::size_t v = begin; v < mesh.vertices.size(); ++v) {
            auto& vertex = mesh.vertices[v];
            vertex.asset_material = rail_viaduct_concrete_marker;
            if (v - begin < (mesh.vertices.size() - begin) / 2U)
                for (unsigned channel = 0; channel < 3U; ++channel)
                    vertex.color[channel] *= lower;
        }
    };
    const std::size_t pier_count = std::max<std::size_t>(1U,
        static_cast<std::size_t>(std::ceil(length / 14.0)));
    for (std::size_t pier = 0U; pier < pier_count; ++pier) {
        const double t = (static_cast<double>(pier) + 0.5) /
            static_cast<double>(pier_count);
        const double x = first.x + dx * t;
        const double z = first.z + dz * t;
        const double top = first.elevation +
            (second.elevation - first.elevation) * t - (is_bridge ? 1.45 : 1.95);
        double ground = top - 6.2;
        if (terrain != nullptr)
            ground = static_cast<double>(terrain->sample_render_height(x, z));
        const double height = top - ground;
        if (!(height > 0.45) || !finite_position(x, z, ground)) continue;
        if (is_bridge) {
            const auto begin = mesh.vertices.size();
            oriented_prism(mesh, x, z, ground, heading, 1.20, 1.40,
                height, viaduct_concrete, rail_track_visual_code, 0U);
            mark_concrete(begin, .62F);
            const auto beam = mesh.vertices.size();
            oriented_prism(mesh, x, z, top - 0.45,
                heading + std::numbers::pi_v<double> * 0.5, deck_half_width * 2.0 - .20, 1.20,
                0.45, viaduct_concrete, rail_track_visual_code, 0U);
            mark_concrete(beam, .75F);
        } else {
            const auto begin = mesh.vertices.size();
            if (lod == CorridorRenderLod::Near) {
                // Eight corners per ring: 8 cm chamfers without face duplication.
                constexpr double section[8][2] = {{-.72,-.90},{.72,-.90},
                    {.80,-.82},{.80,.82},{.72,.90},{-.72,.90},
                    {-.80,.82},{-.80,-.82}};
                const double c = std::cos(heading), sn = std::sin(heading);
                const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
                for (unsigned upper = 0; upper < 2U; ++upper) {
                    for (const auto& point : section) {
                        mesh.vertices.push_back({{static_cast<float>(x + point[0]*c - point[1]*sn),
                            static_cast<float>(ground + upper*height),
                            static_cast<float>(z + point[0]*sn + point[1]*c)},
                            {structure_color[0], structure_color[1], structure_color[2], 1.0F}});
                        mesh.structural_values.push_back(rail_track_visual_code);
                    }
                }
                for (std::uint32_t i = 0; i < 8U; ++i) {
                    const auto next = (i + 1U) % 8U;
                    for (const auto corner : {i, i+8U, next+8U, i, next+8U, next})
                        mesh.indices.push_back(base + corner);
                }
                for (std::uint32_t i = 1U; i < 7U; ++i) {
                    for (const auto corner : {0U, i, i+1U, 8U, i+9U, i+8U})
                        mesh.indices.push_back(base + corner);
                }
            } else {
                oriented_prism(mesh, x, z, ground, heading, 1.60, 1.80,
                    height, structure_color, rail_track_visual_code, 0U);
            }
            mark_concrete(begin, .62F);
            const auto beam = mesh.vertices.size();
            oriented_prism(mesh, x, z, top - .60,
                heading + std::numbers::pi_v<double> * .5, deck_half_width * 2.0 - .20, 1.80,
                .60, structure_color, rail_track_visual_code, 0U);
            mark_concrete(beam, .82F);
        }
    }
}

RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* render_bounds,
    const transport::RoadNetworkSource* roads, CorridorRenderLod lod,
    bool static_station_information, bool render_catenary, bool capture_signals,
    std::vector<RailObjectRenderRange>* object_ranges, bool include_underground) {
    // Kept in the signature for compatibility.  All time-varying service
    // geometry is emitted by build_rail_service_train_visuals() below so this
    // result remains safe to cache across train poses.
    (void)visual_time_seconds;
    RoadRenderMesh mesh;
    if (object_ranges) object_ranges->clear();
    const RailNodeIndex node_index(network);
    const auto legacy_double_edges = legacy_double_track_centerlines(network);
    const auto joint_modes = rail_joint_modes(network);
    const auto& cant = rail_cant_profile(network);
    std::unordered_map<rail::RailNodeId,unsigned> node_degree;
    for (const auto& e:network.edges()) if (e.enabled) {++node_degree[e.from];++node_degree[e.to];}
    const auto short_span_support=[&](const rail::RailEdge& e,const rail::RailNode& a,const rail::RailNode& b,double spacing) {
        if (node_degree[e.from]<=1 || node_degree[e.to]<=1) return true;
        const bool along_x=std::abs(b.x-a.x)>=std::abs(b.z-a.z);
        return std::floor((along_x?a.x:a.z)/spacing)!=std::floor((along_x?b.x:b.z)/spacing);
    };
    const float track_color[] = {0.10F, 0.12F, 0.15F, 1.0F};
    const float ballast_color[] = {0.36F, 0.29F, 0.24F, 1.0F};
    const float elevated_track_color[] = {0.36F, 0.34F, 0.31F, 1.0F};
    // Low contrast is deliberate: dense dark sleepers alias into a giant
    // herringbone from the metropolitan camera. The rails keep the route
    // readable while sleepers reappear as detail at street distance.
    const float sleeper_color[] = {0.45F, 0.44F, 0.41F, 1.0F};
    const float rail_color[] = {0.66F, 0.70F, 0.73F, 1.0F};
    const float catenary_color[] = {0.39F, 0.44F, 0.47F, 1.0F};
    // Warm precast platforms stay distinct from the cool road and station-
    // square asphalt at the product camera.  The former blue-grey surface was
    // close enough to a carriageway that the central railway read as a road
    // laid halfway across the tracks.
    const float station_color[] = {0.66F, 0.64F, 0.57F, 1.0F};
    const float platform_edge_color[] = {0.96F, 0.72F, 0.10F, 1.0F};
    append_tunnel_approaches(mesh, network, terrain, render_bounds);
    std::vector<BundleRenderProfile> bundle_profiles;
    bundle_profiles.reserve(network.bundles().size());
    for (const auto& bundle : network.bundles()) {
        BundleRenderProfile profile{&bundle, {0.0}};
        for (std::size_t i = 1; i < bundle.centreline.size(); ++i)
            profile.distances.push_back(profile.distances.back() + std::hypot(
                bundle.centreline[i].x - bundle.centreline[i - 1U].x,
                bundle.centreline[i].z - bundle.centreline[i - 1U].z));
        bundle_profiles.push_back(std::move(profile));
    }
    std::unordered_map<rail::RailEdgeId, BundleRenderEdge> bundle_render_edges;
    for (const auto& profile : bundle_profiles) for (const auto& lane : profile.bundle->lanes)
        for (const auto& interval : lane.edges)
            bundle_render_edges.emplace(interval.edge_id, BundleRenderEdge{&profile, &interval});
    for (const auto& edge : network.edges()) {
        const auto* from = node_index.find(edge.from);
        const auto* to = node_index.find(edge.to);
        if (!from || !to || !edge.enabled || edge.station_internal ||
            (!include_underground && edge.elevation_mode == rail::RailElevationMode::Underground)) continue;
        const bool legacy_double = legacy_double_edges.contains(edge.id);
        const auto earthwork_companion = legacy_double ?
            std::optional<rail::RailSnapTarget>{} :
            parallel_track_at_midpoint(network, edge, *from, *to);
        const auto bundle_render = bundle_render_edges.find(edge.id);
        const auto path = cant_path(edge_path(edge, *from, *to, terrain, render_bounds,
            legacy_double ? rail::rail_standard_station_track_offset : 0.0, lod, &joint_modes,
            bundle_render == bundle_render_edges.end() ? nullptr : &bundle_render->second),cant,edge.id);
        if (path.size() < 2U) continue;
        if (lod == CorridorRenderLod::Far) {
            // District scale still needs the authored alignment, bridges and
            // curves, but sleepers, fences, catenary furniture and station
            // fittings are sub-pixel. An error-limited ballast/rail ribbon keeps
            // the route legible without manufacturing hundreds of thousands
            // of close-detail prisms during one zoom transition.
            for (std::size_t first_index = 0U; first_index + 1U < path.size();) {
                // edge_path already simplifies the vertical profile. A second
                // fixed stride would discard its retained ridge/valley points.
                const auto second_index = first_index + 1U;
                const auto& first = path[first_index];
                const auto& second = path[second_index];
                if (std::hypot(second.x - first.x, second.z - first.z) > 1.0e-6) {
                    for (std::size_t track = 0U; track < (legacy_double ? 2U : 1U); ++track) {
                        const double offset = legacy_double ?
                            (track == 0U ? -rail::rail_standard_station_track_offset :
                                rail::rail_standard_station_track_offset) : 0.0;
                        const auto track_begin=mesh.vertices.size();
                        offset_ribbon(mesh, first, second, offset, 1.28,
                            edge.elevation_mode == rail::RailElevationMode::Surface ? ballast_color : elevated_track_color,
                            rail_track_visual_code, 0.04);
                        for(double side:{-1.,1.}) {
                            const auto head_begin=mesh.vertices.size();
                            offset_ribbon(mesh, first, second, offset+side*rail::rail_head_center_offset, .035,
                                rail_color, rail_track_visual_code, rail::rail_train_contact_height);
                            for (auto i=head_begin;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_corridor_head_marker;
                        }
                        bank_track_vertices(mesh,track_begin,cant,edge.id,first,second,offset);
                        if (render_catenary && edge.elevation_mode != rail::RailElevationMode::Underground)
                            catenary_wire(mesh, first, second, offset, catenary_color, 5.05);
                    }
                }
                first_index = second_index;
            }
            continue;
        }
        if (terrain != nullptr && edge.elevation_mode == rail::RailElevationMode::Surface)
            append_rail_surface_earthworks(mesh, path, *terrain,
                earthwork_companion, legacy_double, lod, render_bounds);
        double catenary_distance=0.0;
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            const double length = std::hypot(second.x - first.x, second.z - first.z);
            const double normal_x = -(second.z - first.z) / length;
            const double normal_z = (second.x - first.x) / length;
            const auto sleeper_count = std::min<std::size_t>(4096U,
                std::max<std::size_t>(1U, static_cast<std::size_t>(std::ceil(length / (lod == CorridorRenderLod::Near ? .65 : 4.5)))));
            // A RailEdge created by the construction tool is one physical
            // track. Double-track construction creates two parallel edges.
            // Older city fixtures stored one corridor centreline instead, so
            // retain their two-track visual across unbranched legacy corridors.
            const std::array<double, 2U> track_offsets = legacy_double ?
                std::array<double, 2U>{-rail::rail_standard_station_track_offset,
                    rail::rail_standard_station_track_offset} :
                std::array<double, 2U>{0.0, 0.0};
            const std::size_t track_count = legacy_double ? 2U : 1U;
            for (std::size_t track_index = 0U; track_index < track_count; ++track_index) {
                const double track_offset = track_offsets[track_index];
                const RailPathSample shifted_first{first.x + normal_x * track_offset,
                    first.z + normal_z * track_offset, first.elevation};
                const RailPathSample shifted_second{second.x + normal_x * track_offset,
                    second.z + normal_z * track_offset, second.elevation};
                const auto track_begin=mesh.vertices.size();
                track_bed(mesh,shifted_first,shifted_second,edge.elevation_mode == rail::RailElevationMode::Surface,ballast_color);
                running_rails(mesh,shifted_first,shifted_second,rail_color,rail_track_visual_code);
                for (auto i=track_begin;i<mesh.vertices.size();++i)
                    if (mesh.vertices[i].asset_material & rail_running_steel_marker) mesh.vertices[i].asset_material |= rail_corridor_head_marker;
                if (edge.elevation_mode == rail::RailElevationMode::Bridge) {
                    const float guard[]{.29F,.24F,.20F,1};
                    for (const double side : {-1.0,1.0})
                        offset_prism(mesh,shifted_first,shifted_second,side*.35,.025,.09,.06,guard,rail_track_visual_code,rail_oxidized_steel_marker);
                }
                for (std::size_t sleeper_index = 0U; sleeper_index <= sleeper_count;
                     ++sleeper_index) {
                    sleeper(mesh, shifted_first, shifted_second,
                        static_cast<double>(sleeper_index) /
                            static_cast<double>(sleeper_count),
                        sleeper_color, rail_track_visual_code,
                        edge.elevation_mode == rail::RailElevationMode::Surface);
                }
                bank_track_vertices(mesh,track_begin,cant,edge.id,first,second,track_offset);
                // The thin contact wire survives the metropolitan camera and
                // distinguishes an electrified railway from road markings.
                if (render_catenary && edge.elevation_mode != rail::RailElevationMode::Underground) {
                    catenary_wire(mesh, shifted_first, shifted_second, 0.0, catenary_color, 5.05);
                    catenary_wire(mesh, shifted_first, shifted_second, 0.0, catenary_color, 5.65);
                    if (lod == CorridorRenderLod::Near) {
                        const double first_hanger=(std::floor(catenary_distance/6.0)+1.0)*6.0;
                        for (double at=first_hanger;at<=catenary_distance+length;at+=6.0) {
                            const double t=(at-catenary_distance)/length;
                            oriented_prism(mesh, std::lerp(shifted_first.x,shifted_second.x,t),
                                std::lerp(shifted_first.z,shifted_second.z,t),
                                std::lerp(first.elevation,second.elevation,t)+5.05,
                                0.,.025,.025,.60,catenary_color,rail_track_visual_code);
                        }
                    }
                }
            }

            catenary_distance+=length;

            // One full gantry per authored edge establishes the catenary rhythm.
            // The paired poles and cross-arm are intentionally low poly, but
            // read as railway equipment at both street and overview distance.
            const auto companion = legacy_double || bundle_render != bundle_render_edges.end() ?
                std::optional<rail::RailSnapTarget>{} :
                parallel_track_at_midpoint(network, edge, *from, *to);
            const bool shared_gantry_owner = bundle_render != bundle_render_edges.end() ?
                edge.lane_index == bundle_render->second.profile->bundle->lanes.front().lane_index :
                (!companion || edge.id < companion->edge_id);
            const auto gantry_sequence_id = companion ?
                std::min(edge.id, companion->edge_id) : edge.id;
            const bool gantry_position=edge.length<8.0 ? short_span_support(edge,*from,*to,32.0) :
                edge.length>=20.0 || gantry_sequence_id%3U==0U;
            if (render_catenary && edge.elevation_mode != rail::RailElevationMode::Underground &&
                shared_gantry_owner && gantry_position &&
                index == std::max<std::size_t>(1U, path.size() / 2U)) {
                double heading = std::atan2(second.z - first.z,
                    second.x - first.x);
                double gantry_nx = normal_x, gantry_nz = normal_z;
                double gantry_x = (first.x + second.x) * 0.5;
                double gantry_z = (first.z + second.z) * 0.5;
                double mast_offset = 2.35;
                bool bundle_gantry_valid = true;
                if (bundle_render != bundle_render_edges.end()) {
                    const auto& profile = *bundle_render->second.profile;
                    const auto& interval = *bundle_render->second.interval;
                    const double s = (interval.s_begin + interval.s_end) * 0.5;
                    for (const auto& lane : profile.bundle->lanes) {
                        bool covers = false;
                        for (const auto& span : lane.edges)
                            covers = covers || (s >= span.s_begin && s <= span.s_end);
                        bundle_gantry_valid = bundle_gantry_valid && covers;
                    }
                    const auto upper = std::upper_bound(profile.distances.begin(), profile.distances.end(), s);
                    const auto segment = std::clamp<std::size_t>(static_cast<std::size_t>(upper-profile.distances.begin()),
                        1U, profile.distances.size()-1U);
                    const auto& ca=profile.bundle->centreline[segment-1U];
                    const auto& cb=profile.bundle->centreline[segment];
                    const double span=profile.distances[segment]-profile.distances[segment-1U];
                    const double t=span>0.0 ? std::clamp((s-profile.distances[segment-1U])/span,0.0,1.0) : 0.0;
                    gantry_x=std::lerp(ca.x,cb.x,t); gantry_z=std::lerp(ca.z,cb.z,t);
                    heading=std::atan2(cb.z-ca.z,cb.x-ca.x);
                    gantry_nx=-std::sin(heading); gantry_nz=std::cos(heading);
                    mast_offset=static_cast<double>(profile.bundle->lanes.size()-1U)*
                        profile.bundle->spacing_metres*.5+2.15;
                    bundle_gantry_valid = bundle_gantry_valid && point_in_bounds(gantry_x,gantry_z,render_bounds);
                }
                if (!bundle_gantry_valid) continue;
                if (companion) {
                    const double mate_dx = companion->x - gantry_x;
                    const double mate_dz = companion->z - gantry_z;
                    const double signed_spacing = mate_dx * normal_x + mate_dz * normal_z;
                    gantry_x += mate_dx * 0.5;
                    gantry_z += mate_dz * 0.5;
                    mast_offset = std::abs(signed_spacing) * 0.5 + 2.15;
                }
                const auto gantry_begin=mesh.vertices.size();
                for (const double lateral : {-mast_offset, mast_offset}) {
                    const double x=gantry_x+gantry_nx*lateral, z=gantry_z+gantry_nz*lateral;
                    // Three prisms form a compact H-section; mid LOD keeps one.
                    oriented_prism(mesh,x,z,first.elevation+.08,heading,.10,.27,5.66,catenary_color,rail_track_visual_code);
                    if (lod==CorridorRenderLod::Near) for (double side:{-.12,.12})
                        oriented_prism(mesh,x-std::sin(heading)*side,z+std::cos(heading)*side,
                            first.elevation+.08,heading,.28,.045,5.66,catenary_color,rail_track_visual_code);
                }
                const double across=heading+std::numbers::pi_v<double>*.5;
                for (double y:{5.22,5.68})
                    oriented_prism(mesh,gantry_x,gantry_z,first.elevation+y,across,
                        mast_offset*2+.14,.10,.10,catenary_color,rail_track_visual_code);
                if (lod==CorridorRenderLod::Near) {
                    product::Builder truss{mesh,gantry_x,first.elevation,gantry_z,heading,rail_track_visual_code};
                    const product::Color tint{catenary_color[0],catenary_color[1],catenary_color[2],1};
                    constexpr unsigned bays=6;
                    for (unsigned b=0;b<bays;++b) {
                        const double a=-mast_offset+2*mast_offset*b/bays;
                        const double c=-mast_offset+2*mast_offset*(b+1)/bays;
                        const double y0=b%2?5.68:5.27, y1=b%2?5.27:5.68;
                        const product::Point p{0,y0,a}, q{0,y0+.045,a}, r{0,y1+.045,c}, t{0,y1,c};
                        truss.quad(p,q,r,t,tint); truss.quad(t,r,q,p,tint);
                    }
                    const float insulator[]{.72F,.73F,.66F,1};
                    for (double lateral:{-mast_offset*.45,mast_offset*.45})
                        for (unsigned ring=0;ring<2;++ring)
                            oriented_prism(mesh,gantry_x+gantry_nx*lateral,gantry_z+gantry_nz*lateral,
                                first.elevation+5.02+ring*.10,heading,.18,.18,.07,insulator,rail_track_visual_code);
                }
                for (auto i=gantry_begin;i<mesh.vertices.size();++i)
                    mesh.vertices[i].asset_material |= rail_catenary_detail_marker;
            }
        }
    }

    // Island station edges include the approaches as well as the platform tracks.
    // Keep their planar node geometry, but use the station's level formation just
    // as the generic station renderer does for its platforms and structures.
    const auto draw_island_tracks = [&](const rail::RailStation& station, double elevation, bool far) {
        const float ballast[] = {0.36F, 0.29F, 0.24F, 1.0F};
        const float steel[] = {0.66F, 0.70F, 0.73F, 1.0F};
        const float ties[] = {0.45F, 0.44F, 0.41F, 1.0F};
        for (const auto& edge : network.edges()) {
            if (!edge.enabled || !edge.station_internal || edge.station_id != station.id) continue;
            const auto* from = node_index.find(edge.from);
            const auto* to = node_index.find(edge.to);
            if (!from || !to) continue;
            const RailPathSample a{from->x, from->z, elevation}, b{to->x, to->z, elevation};
            const double length = std::hypot(b.x-a.x, b.z-a.z);
            if (!(length > 0.001) || !std::isfinite(length)) continue;
            if (far) {
                offset_ribbon(mesh, a, b, 0.0, 1.28, ballast, rail_track_visual_code, 0.04);
                for (double side : {-1.0, 1.0}) {
                    const auto begin = mesh.vertices.size();
                    offset_ribbon(mesh, a, b, side*rail::rail_head_center_offset, .035,
                        steel, rail_track_visual_code, rail::rail_train_contact_height);
                    for (auto i=begin; i<mesh.vertices.size(); ++i)
                        mesh.vertices[i].asset_material |= rail_corridor_head_marker;
                }
                continue;
            }
            const bool surface = station.elevation_mode == rail::RailElevationMode::Surface;
            track_bed(mesh, a, b, surface, ballast);
            const auto begin = mesh.vertices.size();
            running_rails(mesh, a, b, steel, rail_track_visual_code);
            for (auto i=begin; i<mesh.vertices.size(); ++i)
                if (mesh.vertices[i].asset_material & rail_running_steel_marker)
                    mesh.vertices[i].asset_material |= rail_corridor_head_marker;
            const auto count = static_cast<std::size_t>(std::ceil(length / .65));
            for (std::size_t i=0; i<count; ++i)
                sleeper(mesh, a, b, static_cast<double>(i)/count, ties, rail_track_visual_code, surface);
            if (station.elevation_mode != rail::RailElevationMode::Underground) {
                for (double height : {5.05, 5.65})
                    catenary_wire(mesh, a, b, 0.0, catenary_color, height);
            }
        }
    };

    if (lod == CorridorRenderLod::Far) {
        // A station is a city-scale landmark. Drop furniture, not its silhouette.
        // Bound Asset Builder stations have a separate authoritative renderer.
        const float roof[]{.22F,.29F,.31F,1};
        const float hall[]{.72F,.68F,.58F,1};
        const float glazing[]{.08F,.23F,.30F,1};
        for (const auto& station : network.stations()) {
            if (!station_in_bounds(network,station,render_bounds) ||
                station.document_revision.bound() ||
                station.elevation_mode == rail::RailElevationMode::Underground) continue;
            const auto spec=rail::rail_station_spec(station);
            if (station.layout == rail::RailStationLayout::IslandTwoTrack)
                draw_island_tracks(station, rail::station_formation_elevation(network, station, terrain), true);
            const double heading=network.station_heading_radians(station.id);
            const double tx=std::cos(heading),tz=std::sin(heading),nx=-tz,nz=tx;
            const double elevation = rail::station_formation_elevation(network, station, terrain);
            const bool central=rail::rail_station_has_civic_concourse(station);
            const bool island_bridge=rail::island_concourse::enabled(station);
            const double scale=central ? rail::rail_station_civic_scale(station.passenger_capacity) : 1.0;
            const double boarding = rail::rail_station_boarding_surface_height(station.layout);
            const double platform_rise = boarding - .08;
            const auto platforms=std::max(1U,std::min(station.platforms,8U));
            const double half_width=rail::rail_station_platform_half_width(station.layout);
            const double canopy=std::min(spec.platform_length-4.0,
                spec.platform_length*((central || island_bridge) ? .72 : .62));
            for (std::uint32_t platform=0;platform<platforms;++platform) {
                const double lateral=rail::rail_station_platform_offset(station.layout,platform,platforms);
                if (platform_rise > 0.0) {
                    const auto deck_first = mesh.vertices.size();
                    if(station_photo::enabled(station))
                        station_photo::far_platform_slab({mesh,station.x,elevation,station.z,heading},
                            lateral,spec.platform_length,half_width,boarding);
                    else oriented_prism(mesh,station.x+nx*lateral,station.z+nz*lateral,
                        elevation-.04,heading,spec.platform_length,half_width*2,boarding+.04,
                        station_color,rail_station_visual_code,
                        rail_station_concrete_surface << road_render_surface_shift);
                    for (auto v=deck_first;v<mesh.vertices.size();++v)
                        mesh.vertices[v].asset_material |= rail_station_boarding_deck_marker;
                } else oriented_platform(mesh,station.x,station.z,elevation,heading,
                    spec.platform_length,half_width,station_color,rail_station_visual_code,lateral,boarding,
                    rail_station_concrete_surface << road_render_surface_shift);
                const auto roof_span=[&](double start,double end) {
                    if (end<=start) return;
                    const double along=(start+end)*.5;
                    oriented_prism(mesh,station.x+tx*along+nx*lateral,
                        station.z+tz*along+nz*lateral,elevation+platform_rise+3.35,heading,
                        end-start,half_width*1.72,.18,roof,rail_station_visual_code,
                        rail_station_painted_metal_surface<<road_render_surface_shift);
                    for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i)
                        mesh.vertices[i].asset_material |= rail_station_canopy_marker;
                };
                if (central) {
                    roof_span(-canopy*.5,std::min(-8.9,canopy*.5));
                    roof_span(std::max(2.6,-canopy*.5),canopy*.5);
                } else if(island_bridge) {
                    roof_span(-canopy*.5,rail::island_concourse::roof_well_first);
                    roof_span(rail::island_concourse::roof_well_last,canopy*.5);
                } else if(rail::local_station_access::enabled(station)) {
                    roof_span(-canopy*.5,rail::local_station_access::roof_well_first);
                    roof_span(rail::local_station_access::roof_well_last,canopy*.5);
                } else roof_span(-canopy*.5,canopy*.5);
            }
            if(station.elevation_mode==rail::RailElevationMode::Elevated) {
                const double deck_half_width=std::max(std::abs(rail::rail_station_platform_offset(station.layout,0U,spec.platforms))+
                    rail::rail_station_platform_half_width(station.layout)+.4,
                    std::abs(rail::rail_station_track_offset(station.layout,spec.tracks-1U))+1.75);
                const float deck[]{.39F,.42F,.42F,1};
                oriented_prism(mesh,station.x,station.z,elevation-.82,heading,
                    (spec.half_track_length + (station.layout == rail::RailStationLayout::IslandTwoTrack ? 30.0 : 0.0))*2,
                    deck_half_width*2,.74,deck,rail_track_visual_code);
                for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
            }
            if(island_bridge) {
                append_island_station_concourse(mesh,station,heading,elevation,lod);
                continue;
            }
            append_local_station_access(mesh,station,heading,elevation,lod);
            append_local_station_boundary(mesh,station,heading,elevation,lod);
            append_local_station_modules(mesh,station,heading,elevation,lod);
            if(rail::local_station_access::enabled(station)) continue;
            const auto layout=rail::rail_station_site_layout(station,heading);
            const double hx=layout.hall.center_x;
            const double hz=layout.hall.center_z;
            const double hl=layout.hall.width;
            const double hw=layout.hall.depth;
            const double hh=central?6.2*std::sqrt(scale):3.4;
            oriented_prism(mesh,hx,hz,elevation+.06,heading,hl,hw,hh,hall,rail_station_visual_code);
            oriented_prism(mesh,hx,hz,elevation+hh+.08,heading,hl+.8,hw+(central?.7:.3),.20,roof,rail_station_visual_code,
                rail_station_painted_metal_surface<<road_render_surface_shift);
            if (central) {
                const double bridge_span=2.0*(std::hypot(hx-station.x,hz-station.z)-hw*.5+.20);
                oriented_prism(mesh,station.x,station.z,elevation+5.50,heading,
                    4.6,bridge_span,.24,hall,rail_station_visual_code);
                oriented_prism(mesh,station.x,station.z,elevation+5.92,heading,
                    4.6,bridge_span,1.93,glazing,rail_station_visual_code,
                    rail_station_glazing_light_surface << road_render_surface_shift);
                oriented_prism(mesh,station.x,station.z,elevation+8.02,heading,
                    5.0,bridge_span+.5,.20,roof,rail_station_visual_code);
            }
        }
        // Preserve the depot's yard and shed silhouette at city scale.
        for (const auto& depot : network.depots()) {
            if (!depot_in_bounds(depot, render_bounds)) continue;
            const auto site = rail::rail_depot_site_footprint(depot.x, depot.z, depot.heading_radians);
            const double c = std::cos(depot.heading_radians), s = std::sin(depot.heading_radians);
            double elevation = depot.elevation;
            if (terrain != nullptr) {
                for (const double along : {-103.5, -77.5, -51.5, -25.5, 0.5})
                    for (const double lateral : {-14.0, 0.0, 14.0})
                        elevation = std::max(elevation, static_cast<double>(terrain->sample_render_height(
                            depot.x + c * along - s * lateral, depot.z + s * along + c * lateral)));
            }
            const float yard[]{.50F,.47F,.42F,1};
            const float shed[]{.82F,.82F,.77F,1};
            const float shed_roof[]{.62F,.67F,.69F,1};
            const float track_bed[]{.29F,.26F,.24F,1};
            oriented_prism(mesh, site.center_x, site.center_z, elevation - .48,
                depot.heading_radians, site.width, site.depth, .58, yard, rail_depot_visual_code);
            for (const double side : {-1.0, 1.0}) {
                oriented_prism(mesh, depot.x - c * 79.5 - s * side * 6.6,
                    depot.z - s * 79.5 + c * side * 6.6, elevation + .10,
                    depot.heading_radians, 40.0, 1.65, .10, track_bed, rail_depot_visual_code);
            }
            oriented_prism(mesh, depot.x + c * depot_shed_center, depot.z + s * depot_shed_center,
                elevation + .28, depot.heading_radians, depot_shed_length, 10.0, 6.25,
                shed, rail_depot_visual_code);
            oriented_prism(mesh, depot.x + c * depot_shed_center, depot.z + s * depot_shed_center,
                elevation + 6.53, depot.heading_radians, depot_shed_length + .40, 10.4, .64,
                shed_roof, rail_depot_visual_code);
        }
        return mesh;
    }

    // Fences belong to the railway perimeter, never between a parallel pair.
    // Query the road spatial index for crossing openings instead of placing
    // uninterrupted barriers through streets. Station access stays unfenced.
    const float fence_color[]{.055F,.055F,.055F,1};
    const float fence_base_color[]{.62F,.62F,.60F,1};
    // Restrict the quadratic opening search to this mesh's expanded bounds.
    struct FenceTrack { const rail::RailEdge* edge; const rail::RailNode* from; const rail::RailNode* to; };
    std::vector<FenceTrack> fence_tracks;
    RoadRenderBounds fence_bounds{};
    const RoadRenderBounds* fence_bounds_ptr = nullptr;
    if (render_bounds) {
        fence_bounds = {render_bounds->minimum_x-8.0, render_bounds->minimum_y-8.0,
            render_bounds->maximum_x+8.0, render_bounds->maximum_y+8.0};
        fence_bounds_ptr = &fence_bounds;
    }
    for (const auto& candidate : network.edges()) {
        if (!candidate.enabled || candidate.elevation_mode != rail::RailElevationMode::Surface) continue;
        const auto* candidate_from = node_index.find(candidate.from);
        const auto* candidate_to = node_index.find(candidate.to);
        double clip_first = 0.0, clip_last = 1.0;
        if (candidate_from && candidate_to && clip_edge_to_bounds(*candidate_from, *candidate_to,
                fence_bounds_ptr, clip_first, clip_last))
            fence_tracks.push_back({&candidate, candidate_from, candidate_to});
    }
    for (const auto& edge:network.edges()) {
        if (!edge.enabled || edge.station_internal || edge.elevation_mode!=rail::RailElevationMode::Surface) continue;
        const auto* from = node_index.find(edge.from);
        const auto* to = node_index.find(edge.to);
        if (!from || !to) continue;
        std::vector<const FenceTrack*> nearby_fence_tracks;
        for (const auto& candidate : fence_tracks) {
            if (candidate.edge->id == edge.id ||
                (edge.bundle_id != 0U && candidate.edge->bundle_id == edge.bundle_id)) continue;
            if (std::max(from->x,to->x)+6.0 < std::min(candidate.from->x,candidate.to->x) ||
                std::min(from->x,to->x)-6.0 > std::max(candidate.from->x,candidate.to->x) ||
                std::max(from->z,to->z)+6.0 < std::min(candidate.from->z,candidate.to->z) ||
                std::min(from->z,to->z)-6.0 > std::max(candidate.from->z,candidate.to->z)) continue;
            nearby_fence_tracks.push_back(&candidate);
        }
        const bool legacy=legacy_double_edges.contains(edge.id);
        const auto companion=legacy?std::optional<rail::RailSnapTarget>{}:parallel_track_at_midpoint(network,edge,*from,*to);
        const auto path=edge_path(edge,*from,*to,terrain,render_bounds,legacy?rail::rail_standard_station_track_offset:0,lod,&joint_modes);
        for (std::size_t i=1;i<path.size();++i) {
            const auto& a=path[i-1]; const auto& b=path[i];
            const double length=std::hypot(b.x-a.x,b.z-a.z);
            if (length<.1) continue;
            const double nx=-(b.z-a.z)/length,nz=(b.x-a.x)/length;
            const unsigned count=static_cast<unsigned>(std::min(512.0,std::ceil(length/4.0)));
            for (const double side:{-1.0,1.0}) {
                if (edge.bundle_id == 0U && companion && ((companion->x-(from->x+to->x)*.5)*nx+
                    (companion->z-(from->z+to->z)*.5)*nz)*side>0) continue;
                const double lateral=side*(legacy?4.05:1.8);
                for (unsigned j=0;j<count;++j) {
                    const double t0=static_cast<double>(j)/count,t1=static_cast<double>(j+1)/count;
                    RailPathSample p{a.x+(b.x-a.x)*t0+nx*lateral,a.z+(b.z-a.z)*t0+nz*lateral,a.elevation+(b.elevation-a.elevation)*t0};
                    RailPathSample q{a.x+(b.x-a.x)*t1+nx*lateral,a.z+(b.z-a.z)*t1+nz*lateral,a.elevation+(b.elevation-a.elevation)*t1};
                    const double x=(p.x+q.x)*.5,z=(p.z+q.z)*.5;
                    bool opening=false;
                    const auto membership = bundle_render_edges.find(edge.id);
                    if (membership != bundle_render_edges.end()) {
                        const auto& member = membership->second;
                        // Project the panel midpoint onto this authored edge;
                        // edge_path may have been clipped to the mesh bounds.
                        const double ex=to->x-from->x, ez=to->z-from->z;
                        const double denom=ex*ex+ez*ez;
                        const double fraction=denom>0.0 ? std::clamp(((x-nx*lateral-from->x)*ex+
                            (z-nz*lateral-from->z)*ez)/denom,0.0,1.0) : 0.0;
                        const auto& interval=*member.interval;
                        const double s=std::lerp(interval.s_begin,interval.s_end,
                            interval.forward ? fraction : 1.0-fraction);
                        opening=!rail_fence_bundle_side(*member.profile->bundle,interval,edge.lane_index,side,s);
                    }
                    for (const auto* nearby : nearby_fence_tracks) {
                        if (opening) break;
                        const auto& other = *nearby;
                        if (std::max(p.x,q.x)+1.8<std::min(other.from->x,other.to->x) ||
                            std::min(p.x,q.x)-1.8>std::max(other.from->x,other.to->x) ||
                            std::max(p.z,q.z)+1.8<std::min(other.from->z,other.to->z) ||
                            std::min(p.z,q.z)-1.8>std::max(other.from->z,other.to->z)) continue;
                        opening=rail_fence_near_track(p.x,p.z,q.x,q.z,
                            other.from->x,other.from->z,other.to->x,other.to->z);
                    }
                    for (const auto& station:network.stations()) {
                        const double heading=network.station_heading_radians(station.id);
                        const double dx=x-station.x,dz=z-station.z;
                        const auto spec=rail::rail_station_spec(station);
                        const double half_length=std::max(18.0,spec.half_track_length);
                        if (std::abs(dx*std::cos(heading)+dz*std::sin(heading))<half_length+length/count*.5 &&
                            std::abs(-dx*std::sin(heading)+dz*std::cos(heading))<10.0) {opening=true;break;}
                    }
                    if (roads && !opening) {
                        for (const auto id:roads->segments_in_bounds({x-24,z-24},{x+24,z+24})) {
                            const auto* road=roads->find_segment(id);
                            if (!road || road->grade!=transport::RoadGrade::AtGrade) continue;
                            const double clearance=road->profile==transport::RoadProfile::Local?8.0:
                                road->profile==transport::RoadProfile::Collector?12.0:20.0;
                            const auto near_line=[&](double ax,double az,double bx,double bz) {
                                const double dx=bx-ax,dz=bz-az,den=dx*dx+dz*dz;
                                const double t=den>0?std::clamp(((x-ax)*dx+(z-az)*dz)/den,0.0,1.0):0;
                                return std::hypot(x-ax-dx*t,z-az-dz*t)<clearance+length/count*.5;
                            };
                            if (road->geometry.size()>1) {
                                for (std::size_t k=1;k<road->geometry.size();++k)
                                    opening=opening || near_line(road->geometry[k-1].x,road->geometry[k-1].y,road->geometry[k].x,road->geometry[k].y);
                            } else {
                                const auto* ra=roads->find_node(road->from_node); const auto* rb=roads->find_node(road->to_node);
                                if (ra && rb) opening=opening || near_line(ra->position.x,ra->position.y,rb->position.x,rb->position.y);
                            }
                            if (opening) break;
                        }
                    }
                    if (opening) continue;
                    if (terrain) {
                        // Bank approaches can overlap the channel. Ground
                        // fences end at water rather than following its bed.
                        const auto submerged = [&](double px, double pz) {
                            const auto surface = terrain->sample_landscape_surface(px, pz);
                            const auto water = surface.authored.available ?
                                surface.authored.water : terrain::terrain_has_standing_water(terrain->config().fixture);
                            const auto level = surface.authored.available ?
                                surface.authored.water_surface : terrain->config().water_level;
                            return water && surface.height < level;
                        };
                        if (submerged(p.x, p.z) || submerged(q.x, q.z) || submerged(x, z)) continue;
                        p.elevation=terrain->sample_render_height(p.x,p.z);
                        q.elevation=terrain->sample_render_height(q.x,q.z);
                    }
                    // Keep the opening tests above at their original resolution;
                    // subdivide only the visible span for the panel posts.
                    constexpr double fence_top = 1.80;
                    constexpr double post_top = 1.85;
                    const auto fence_begin=mesh.vertices.size();
                    const double span_length = std::hypot(q.x-p.x,q.z-p.z);
                    const unsigned panels = std::max(1U, static_cast<unsigned>(std::ceil(span_length/2.5)));
                    for (unsigned post=0;post<=panels;++post) {
                        const double t=static_cast<double>(post)/panels;
                        oriented_prism(mesh,p.x+(q.x-p.x)*t,p.z+(q.z-p.z)*t,
                            p.elevation+(q.elevation-p.elevation)*t,0,.06,.06,post_top,
                            fence_color,rail_track_visual_code,0);
                    }
                    offset_prism(mesh,p,q,0,.10,0,rail_perimeter_fence_base_height,
                        fence_base_color,rail_track_visual_code);
                    // Open geometry lets the background show through without
                    // alpha sorting. Coarser medium LOD reduces distant aliasing;
                    // the far LOD returns before perimeter fences are emitted.
                    const double horizontal_pitch=lod==CorridorRenderLod::Near?.05:.30;
                    const double vertical_pitch=lod==CorridorRenderLod::Near?.12:.36;
                    constexpr double wire_width=.006;
                    constexpr double mesh_bottom=.22;
                    for (double height=mesh_bottom;height<fence_top;height+=vertical_pitch)
                        offset_prism(mesh,p,q,0,wire_width*.5,height,wire_width,
                            fence_color,rail_track_visual_code);
                    offset_prism(mesh,p,q,0,wire_width*.5,fence_top-wire_width,wire_width,
                        fence_color,rail_track_visual_code);
                    const unsigned bars=static_cast<unsigned>(std::ceil(span_length/horizontal_pitch));
                    for (unsigned bar=1;bar<bars;++bar) {
                        const double t=static_cast<double>(bar)/bars;
                        oriented_prism(mesh,p.x+(q.x-p.x)*t,p.z+(q.z-p.z)*t,
                            p.elevation+(q.elevation-p.elevation)*t+mesh_bottom,0,wire_width,wire_width,
                            fence_top-mesh_bottom,fence_color,rail_track_visual_code,0);
                    }
                    for (auto fence_vertex=fence_begin;fence_vertex<mesh.vertices.size();++fence_vertex)
                        mesh.vertices[fence_vertex].asset_material |= rail_perimeter_fence_marker;
                }
            }
        }
    }

    // Grade crossings are derived from actual road/rail intersections. Fence
    // openings alone are not a crossing: provide deck panels, warning lights,
    // striped masts, crossbucks, gate motors and raised barrier arms. These
    // static open gates do not invent a traffic-control state or train service.
    std::vector<std::array<double,2>> crossing_centers;
    if(roads)for(const auto& edge:network.edges()) {
        if(!edge.enabled || edge.station_internal || edge.elevation_mode!=rail::RailElevationMode::Surface)continue;
        const auto* from = node_index.find(edge.from);
        const auto* to = node_index.find(edge.to);
        if(!from||!to)continue;
        const bool legacy=legacy_double_edges.contains(edge.id);
        const auto companion=legacy?std::optional<rail::RailSnapTarget>{}:parallel_track_at_midpoint(network,edge,*from,*to);
        if(companion && companion->edge_id && edge.id>companion->edge_id)continue;
        auto path=edge_path(edge,*from,*to,terrain,render_bounds,0,lod,&joint_modes);
        if(companion)for(auto& sample:path) {
            sample.x+=(companion->x-(from->x+to->x)*.5)*.5;
            sample.z+=(companion->z-(from->z+to->z)*.5)*.5;
        }
        for(std::size_t i=1;i<path.size();++i) {
            const auto& a=path[i-1];const auto& b=path[i];
            for(const auto id:roads->segments_in_bounds({std::min(a.x,b.x)-16,std::min(a.z,b.z)-16},
                    {std::max(a.x,b.x)+16,std::max(a.z,b.z)+16})) {
                const auto* road=roads->find_segment(id);
                if(!road || road->grade!=transport::RoadGrade::AtGrade)continue;
                std::vector<transport::RoadGeometryPoint> points=road->geometry;
                if(points.size()<2) {
                    const auto* r0=roads->find_node(road->from_node);const auto* r1=roads->find_node(road->to_node);
                    if(!r0||!r1)continue;
                    points={{r0->position.x,r0->position.y},{r1->position.x,r1->position.y}};
                }
                for(std::size_t k=1;k<points.size();++k) {
                    const auto r0=points[k-1],r1=points[k];
                    const double ax=b.x-a.x,az=b.z-a.z,rx=r1.x-r0.x,rz=r1.y-r0.y;
                    const double cross=ax*rz-az*rx;
                    const double rl=std::hypot(rx,rz),al=std::hypot(ax,az);
                    if(rl<.01||al<.01||std::abs(cross)<rl*al*.20)continue;
                    const double dx=r0.x-a.x,dz=r0.y-a.z;
                    const double t=(dx*rz-dz*rx)/cross,u=(dx*az-dz*ax)/cross;
                    if(t<0||t>1||u<0||u>1)continue;
                    const double cx=a.x+ax*t,cz=a.z+az*t;
                    if(std::any_of(crossing_centers.begin(),crossing_centers.end(),[&](const auto& p){return std::hypot(cx-p[0],cz-p[1])<8;}))continue;
                    const double ground=terrain?terrain->sample_render_height(cx,cz):std::lerp(a.elevation,b.elevation,t);
                    if(std::abs(std::lerp(a.elevation,b.elevation,t)-ground)>1.2)continue;
                    crossing_centers.push_back({cx,cz});
                    const double heading=std::atan2(rz,rx),tx=rx/rl,tz=rz/rl;
                    const double road_half=std::max(2.1,transport::road_corridor_type(road->profile).total_width*.5);
                    const double approach=(legacy||companion?4.3:2.55)/std::max(.30,std::abs(cross)/(rl*al));
                    const float yellow[]{.87F,.63F,.07F,1},black[]{.065F,.072F,.073F,1};
                    const float concrete[]{.40F,.42F,.40F,1},red[]{.39F,.025F,.018F,1};
                    const auto first_vertex=mesh.vertices.size();
                    const auto part=[&](double along,double side,double y,double length,double width,double height,const float* color) {
                        oriented_prism(mesh,cx+tx*along-tz*side,cz+tz*along+tx*side,ground+y,
                            heading,length,width,height,color,rail_track_visual_code);
                    };
                    // Rubberised crossing panels stop below the running head.
                    for(double along=-approach+1.;along<approach-1.;along+=.72)
                        part(along,0,.04,.68,road_half*2,.095,concrete);
                    for(double sign:{-1.,1.}) {
                        const double along=sign*(approach+.60),side=-sign*(road_half+.40);
                        part(along,side,0,.65,.65,.18,concrete);
                        part(along,side,.18,.14,.14,3.15,black);
                        for(unsigned stripe=0;stripe<9;++stripe)
                            part(along,side,.30+stripe*.31,.17,.17,.145,yellow);
                        part(along,side,2.57,.18,1.13,.18,black);
                        part(along-sign*.16,side,.18,.50,.45,.91,yellow);
                        // Open arm tilts away from the running lane and is
                        // visibly striped from either road approach.
                        for(unsigned stripe=0;stripe<12;++stripe)
                            part(along-sign*.18,side-sign*stripe*.075,1.00+stripe*.30,
                                .085,.12,.32,stripe%2?black:yellow);
                        // X-shaped warning board with black end bands.
                        product::Builder detail{mesh,cx,ground,cz,heading,rail_track_visual_code};
                        for(double diagonal:{-1.,1.}) {
                            const double px=along+sign*.14;
                            const product::Color tint{yellow[0],yellow[1],yellow[2],1};
                            const product::Point p{px,3.35-diagonal*.35,side-.40},q{px,3.46-diagonal*.35,side-.40},
                                r{px,3.46+diagonal*.35,side+.40},s{px,3.35+diagonal*.35,side+.40};
                            detail.quad(p,q,r,s,tint);detail.quad(s,r,q,p,tint);
                        }
                        // Round red lenses in thick black visors, facing the
                        // approaching driver. They remain dark in open state.
                        for(double lamp_side:{-.40,.40})for(unsigned ring=0;ring<2;++ring)
                            for(unsigned j=0;j<20;++j) {
                                const double theta=j*2*std::numbers::pi/20,next=(j+1)*2*std::numbers::pi/20;
                                const double radius=ring?.145:.22,px=along+sign*(ring?.24:.20);
                                const auto point=[&](double angle){return product::Point{px,2.64+radius*std::sin(angle),side+lamp_side+radius*std::cos(angle)};};
                                const product::Point center{px,2.64,side+lamp_side};
                                const auto* color=ring?red:black;
                                const product::Color tint{color[0],color[1],color[2],1};
                                if(sign>0)detail.triangle(center,point(next),point(theta),tint);
                                else detail.triangle(center,point(theta),point(next),tint);
                            }
                        part(along,side,2.84,.48,1.20,.065,black);
                        part(along+sign*.70,side,.12,.40,.32,.95,concrete);
                        part(along+sign*.71,side+sign*.17,.78,.24,.03,.17,yellow);
                    }
                    for(std::size_t v=first_vertex;v<mesh.vertices.size();++v)
                        mesh.vertices[v].asset_material|=rail_crossing_detail_marker;
                }
            }
        }
    }

    // Elevated and bridge edges get a real civil structure beneath the rails:
    // a precast deck, edge girders, cross beams and regularly spaced piers.
    // This is emitted after the running surface so the first track vertices
    // retain their long-standing ordering and elevation contract.
    const float bridge_concrete[] = {0.39F, 0.42F, 0.42F, 1.0F};
    const float bridge_shadow[] = {0.20F, 0.24F, 0.25F, 1.0F};
    const float viaduct_concrete[] = {0.49F, 0.49F, 0.48F, 1.0F};
    const float viaduct_girder[] = {0.45F, 0.45F, 0.44F, 1.0F};
    const float viaduct_barrier[] = {0.52F, 0.52F, 0.51F, 1.0F};
    const float painted_bridge[] = {0.35F, 0.52F, 0.30F, 1.0F};
    const float painted_girder[] = {0.30F, 0.46F, 0.26F, 1.0F};

    // Only isolated bridge edges receive a truss: sampled bridge chains need
    // a continuous span plan before panels can cross their graph boundaries.
    std::unordered_map<rail::RailEdgeId, const rail::RailEdge*> deck_edges_by_id;
    for (const auto& edge : network.edges()) deck_edges_by_id.emplace(edge.id, &edge);
    std::unordered_map<rail::RailNodeId, unsigned> bridge_degree;
    for (const auto& edge : network.edges()) {
        if (edge.enabled && !edge.station_internal &&
            edge.elevation_mode == rail::RailElevationMode::Bridge) {
            ++bridge_degree[edge.from];
            ++bridge_degree[edge.to];
        }
    }

    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.station_internal ||
            (edge.elevation_mode != rail::RailElevationMode::Elevated &&
             edge.elevation_mode != rail::RailElevationMode::Bridge)) continue;
        const auto* from = node_index.find(edge.from);
        const auto* to = node_index.find(edge.to);
        if (!from || !to) continue;
        const bool legacy_double = legacy_double_edges.contains(edge.id);
        const bool is_bridge = edge.elevation_mode == rail::RailElevationMode::Bridge;
        const float* structure_color = is_bridge ? painted_bridge : viaduct_concrete;
        const float* girder_color = is_bridge ? painted_girder : viaduct_girder;
        const double deck_half_width = 2.125 +
            (legacy_double ? rail::rail_standard_station_track_offset : 0.0);
        // Only join matching bundle intervals whose endpoints really remain
        // parallel and one lane spacing apart. Transitions keep their edges.
        bool joined_negative = false, joined_positive = false;
        const auto member = bundle_render_edges.find(edge.id);
        if (!legacy_double && edge.bundle_id != 0U && member != bundle_render_edges.end()) {
            const auto& bundle = *member->second.profile->bundle;
            const auto& interval = *member->second.interval;
            const auto lane = std::find_if(bundle.lanes.begin(), bundle.lanes.end(),
                [&](const auto& candidate) { return candidate.lane_index == edge.lane_index; });
            const double dx = to->x - from->x, dz = to->z - from->z;
            const double length = std::hypot(dx, dz);
            if (bundle.id == edge.bundle_id && lane != bundle.lanes.end() && length > 0.001) {
                const auto lane_pos = static_cast<std::size_t>(lane - bundle.lanes.begin());
                const auto joins = [&](std::size_t other_pos, double side) {
                    const auto& other_lane = bundle.lanes[other_pos];
                    for (const auto& other_interval : other_lane.edges) {
                        if (std::abs(other_interval.s_begin - interval.s_begin) > 0.01 ||
                            std::abs(other_interval.s_end - interval.s_end) > 0.01) continue;
                        const auto found_edge = deck_edges_by_id.find(other_interval.edge_id);
                        const auto* other = found_edge == deck_edges_by_id.end() ? nullptr : found_edge->second;
                        if (!other || !other->enabled || other->station_internal ||
                            other->elevation_mode != edge.elevation_mode) continue;
                        const auto* a = node_index.find(other_interval.forward == interval.forward ? other->from : other->to);
                        const auto* b = node_index.find(other_interval.forward == interval.forward ? other->to : other->from);
                        if (!a || !b) continue;
                        const auto aligned = [&](const auto& p, const auto& q) {
                            const double x = q.x - p.x, z = q.z - p.z;
                            const double lateral = (-dz * x + dx * z) / length;
                            const double along = (dx * x + dz * z) / length;
                            return std::abs(lateral - side * rail::rail_bundle_spacing_metres) <= 0.3 &&
                                std::abs(along) <= 0.3 && std::abs(q.elevation - p.elevation) <= 0.3;
                        };
                        if (aligned(*from, *a) && aligned(*to, *b)) return true;
                    }
                    return false;
                };
                // Lane order follows the bundle normal; reversing an edge flips it.
                if (lane_pos > 0U) {
                    const double side = interval.forward ? -1.0 : 1.0;
                    (side < 0.0 ? joined_negative : joined_positive) = joins(lane_pos - 1U, side);
                }
                if (lane_pos + 1U < bundle.lanes.size()) {
                    const double side = interval.forward ? 1.0 : -1.0;
                    (side < 0.0 ? joined_negative : joined_positive) = joins(lane_pos + 1U, side);
                }
            }
        }
        const double negative_width = joined_negative ? rail::rail_bundle_spacing_metres * 0.5 : deck_half_width;
        const double positive_width = joined_positive ? rail::rail_bundle_spacing_metres * 0.5 : deck_half_width;
        const double deck_offset = (positive_width - negative_width) * 0.5;
        const double slab_half_width = (negative_width + positive_width) * 0.5;
        const auto path = edge_path(edge, *from, *to, terrain, render_bounds,
            legacy_double ? rail::rail_standard_station_track_offset : 0.0, lod, &joint_modes);
        if (path.size() < 2U) continue;
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            const double dx = second.x - first.x;
            const double dz = second.z - first.z;
            const double length = std::hypot(dx, dz);
            if (!(length > 0.001) || !std::isfinite(length)) continue;
            const double heading = std::atan2(dz, dx);
            const auto mark_concrete = [&](std::size_t begin, float lower) {
                for (std::size_t v = begin; v < mesh.vertices.size(); ++v) {
                    auto& vertex = mesh.vertices[v];
                    vertex.asset_material = rail_viaduct_concrete_marker;
                    // Each prism is emitted bottom ring first, then top ring.
                    if (v - begin < (mesh.vertices.size() - begin) / 2U)
                        for (unsigned channel = 0; channel < 3U; ++channel)
                            vertex.color[channel] *= lower;
                }
            };
            const auto concrete_span = [&](double lateral, double half_width,
                double bottom, double height, const float* color, float shade) {
                const auto begin = mesh.vertices.size();
                offset_prism(mesh, first, second, lateral, half_width, bottom, height,
                    color, rail_track_visual_code, rail_viaduct_concrete_marker);
                mark_concrete(begin, shade);
            };
            if (is_bridge) {
                const auto bridge_begin=mesh.vertices.size();
                offset_prism(mesh,first,second,deck_offset,slab_half_width,-.52,.48,structure_color,rail_track_visual_code);
                for (const double side : {-1.0, 1.0}) {
                    if (side < 0.0 ? joined_negative : joined_positive) continue;
                    const double lateral = side * (deck_half_width - .245);
                    offset_prism(mesh,first,second,lateral,.245,-1.45,1.40,girder_color,rail_track_visual_code);
                    offset_prism(mesh,first,second,lateral,.11,-.10,.62,structure_color,rail_track_visual_code);
                }
                for (auto i=bridge_begin;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
            } else {
                // Keep the old top datums; the extra depth goes downward.
                concrete_span(deck_offset, slab_half_width, -.64, .60, structure_color, .72F);
                for (const double side : {-1.0, 1.0}) {
                    if (side < 0.0 ? joined_negative : joined_positive) continue;
                    const double lateral = side * (deck_half_width - .30);
                    concrete_span(lateral, .30, -1.95, 1.90, girder_color, .68F);
                    concrete_span(lateral, .12, -.10, 1.55, viaduct_barrier, .85F);
                    if (lod == CorridorRenderLod::Near) {
                        // A shallow projecting lower ledge makes the girder profile legible.
                        concrete_span(side * (deck_half_width - .27), .37,
                            -1.95, .22, girder_color, .85F);
                    }
                }
            }
            if (is_bridge && lod != CorridorRenderLod::Far && edge.length >= 20.0 &&
                bridge_degree[edge.from] == 1U && bridge_degree[edge.to] == 1U) {
                // Parallel chords stay outside the vehicle envelope. Panel phase
                // is based on the whole edge, even when the view clips its ends.
                const auto truss_begin=mesh.vertices.size();
                const double edge_length = std::hypot(to->x - from->x, to->z - from->z);
                const double t0 = ((first.x-from->x)*(to->x-from->x) +
                    (first.z-from->z)*(to->z-from->z)) / (edge_length*edge_length);
                const double t1 = ((second.x-from->x)*(to->x-from->x) +
                    (second.z-from->z)*(to->z-from->z)) / (edge_length*edge_length);
                const auto panels = std::max<std::size_t>(1U,
                    static_cast<std::size_t>(std::ceil(edge_length / 7.0)));
                for (const double side : {-1.0, 1.0}) {
                    const double lateral = side * (deck_half_width + .30);
                    offset_prism(mesh, first, second, lateral, .15, .15, .30,
                        painted_girder, rail_track_visual_code);
                    offset_prism(mesh, first, second, lateral, .15, 5.85, .30,
                        painted_bridge, rail_track_visual_code);
                    if (lod != CorridorRenderLod::Near) continue;
                    for (std::size_t panel = 0; panel < panels; ++panel) {
                        const double a = std::max(t0, static_cast<double>(panel) / panels);
                        const double b = std::min(t1, static_cast<double>(panel + 1U) / panels);
                        if (b <= a) continue;
                        const auto point = [&](double t) {
                            const double u = (t-t0)/(t1-t0);
                            const double phase = t*panels-panel;
                            const double rise = panel % 2U == 0U ? phase : 1.0-phase;
                            return RailPathSample{std::lerp(first.x,second.x,u),
                                std::lerp(first.z,second.z,u),
                                std::lerp(first.elevation,second.elevation,u) + .30 + 5.70*rise};
                        };
                        offset_prism(mesh, point(a), point(b), lateral, .15, -.15, .30,
                            painted_bridge, rail_track_visual_code);
                    }
                    const auto end_post = [&](const RailPathSample& end) {
                        oriented_prism(mesh, end.x - std::sin(heading)*lateral,
                            end.z + std::cos(heading)*lateral, end.elevation + .15,
                            heading, .30, .30, 6.0, painted_bridge, rail_track_visual_code);
                    };
                    if (t0 < 1.e-8) end_post(first);
                    if (t1 > 1.0 - 1.e-8) end_post(second);
                }
                for (auto i=truss_begin;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
            }
            // A sampled grade has many short graph edges, not one pier per
            // sample. Keep physical supports on a stable 14 m civil grid.
            if (edge.length<8.0 && !short_span_support(edge,*from,*to,14.0)) continue;
            append_rail_civil_supports(mesh, first, second, is_bridge, deck_half_width,
                terrain, lod, structure_color, viaduct_concrete);
        }
    }

    // A switch is shown by its paired stock rails and blades. The old dark
    // rectangular plate looked like a third surface laid over the ballast.
    // Build the small
    // adjacency cache once; scanning every edge for every node made a dense
    // user-built rail network needlessly quadratic at mesh rebuild time.
    std::unordered_map<rail::RailNodeId, std::vector<std::array<double, 2U>>>
        junction_directions;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.station_internal) continue;
        const auto* from = node_index.find(edge.from);
        const auto* to = node_index.find(edge.to);
        if (!from || !to) continue;
        const double dx = to->x - from->x;
        const double dz = to->z - from->z;
        const double length = std::hypot(dx, dz);
        if (!(length > 0.001) || !std::isfinite(length)) continue;
        junction_directions[from->id].push_back({dx / length, dz / length});
        junction_directions[to->id].push_back({-dx / length, -dz / length});
    }
    for (const auto& node : network.nodes()) {
        const auto directions_it = junction_directions.find(node.id);
        if (directions_it == junction_directions.end() ||
            directions_it->second.size() < 3U ||
            !point_in_bounds(node.x, node.z, render_bounds)) continue;
        const auto& directions = directions_it->second;
        const double heading = std::atan2(directions.front()[1], directions.front()[0]);
        const std::size_t blade_count = std::min<std::size_t>(3U, directions.size());
        for (std::size_t blade = 0U; blade < blade_count; ++blade) {
            const double end_x = node.x + directions[blade][0] * 4.8;
            const double end_z = node.z + directions[blade][1] * 4.8;
            const RailPathSample first{node.x + directions[blade][0] * 0.20,
                node.z + directions[blade][1] * 0.20, node.elevation + 0.13};
            const RailPathSample second{end_x, end_z, node.elevation + 0.13};
            const auto head_begin=mesh.vertices.size();
            offset_ribbon(mesh, first, second, -rail::rail_head_center_offset, 0.026, rail_color,
                rail_track_visual_code, 0.05);
            offset_ribbon(mesh, first, second, rail::rail_head_center_offset, 0.026, rail_color,
                rail_track_visual_code, 0.05);
            for (auto i=head_begin;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_corridor_head_marker;
        }
        // Preserve the existing static red/green junction annotation.
        append_rail_signal(mesh, node.x-directions.front()[1]*2.2,
            node.z+directions.front()[0]*2.2,node.elevation,heading,lod);
    }
    if (capture_signals && !network.edges().empty()) {
        const rail::RailEdge* chosen=nullptr; const rail::RailNode* a=nullptr; const rail::RailNode* b=nullptr;
        double best=std::numeric_limits<double>::max();
        for (const auto& edge:network.edges()) {
            const auto* from=node_index.find(edge.from); const auto* to=node_index.find(edge.to);
            if (!from || !to || !edge.enabled || edge.station_internal) continue;
            const double d=std::hypot((from->x+to->x)*.5,(from->z+to->z)*.5);
            if (d<best) { best=d; chosen=&edge; a=from; b=to; }
        }
        if (chosen) {
            const double heading=std::atan2(b->z-a->z,b->x-a->x);
            append_rail_signal(mesh,(a->x+b->x)*.5-std::sin(heading)*2.5,
                (a->z+b->z)*.5+std::cos(heading)*2.5,(a->elevation+b->elevation)*.5,heading,lod);
        }
    }
    bool station_reserve_attempted = false;
    for (const auto& station : network.stations()) {
        if (!station_in_bounds(network,station,render_bounds)) continue;
        const auto selection_vertex_begin=mesh.vertices.size();
        const auto selection_index_begin=mesh.indices.size();
        if (!station_reserve_attempted) {
            // All-culled chunks never enter the preflight or allocate a seed.
            reserve_local_station_mesh(mesh, network, render_bounds, lod);
            station_reserve_attempted = true;
        }
        const auto layout_spec = rail::rail_station_spec(station);
        const double heading = network.station_heading_radians(station.id);
        const auto platform_count = station.layout == rail::RailStationLayout::IslandTwoTrack ?
            layout_spec.platforms : std::max(1U, std::min(station.platforms, 8U));
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        // A station is one level civil structure, including its track bed.
        const double elevation = rail::station_formation_elevation(network, station, terrain);
        if (station.elevation_mode != rail::RailElevationMode::Underground) {
            if (station.elevation_mode == rail::RailElevationMode::Surface) {
                const float formation_color[] = {0.32F, 0.32F, 0.29F, 1.0F};
                const double platform_extent =
                    std::abs(rail::rail_station_platform_offset(station.layout, 0U, platform_count)) +
                    rail::rail_station_platform_half_width(station.layout) + 0.25;
                const double formation_width = 2.0 * (station.layout == rail::RailStationLayout::IslandTwoTrack ?
                    std::max(platform_extent, std::abs(rail::rail_station_track_offset(station.layout, 1U)) + 1.7) :
                    platform_extent);
                oriented_prism(mesh, station.x, station.z, elevation - 0.025,
                    heading, (layout_spec.half_track_length +
                        (station.layout == rail::RailStationLayout::IslandTwoTrack ? 30.0 : 0.0)) * 2.0,
                    formation_width, 0.04, formation_color, rail_track_visual_code);
                for(auto i=mesh.vertices.size()-8;i<mesh.vertices.size();++i)
                    mesh.vertices[i].asset_material |= rail_slab_marker;
            } else {
                // Station-internal graph edges skip the corridor bridge pass.
                // A single continuous reinforced deck therefore owns every
                // track, the space between tracks, and both platform slabs.
                const double deck_width=2.0*std::max(std::abs(rail::rail_station_platform_offset(
                    station.layout,0U,platform_count))+rail::rail_station_platform_half_width(station.layout)+.40,
                    std::abs(rail::rail_station_track_offset(station.layout,layout_spec.tracks-1U))+1.75);
                const double deck_length=(layout_spec.half_track_length +
                    (station.layout == rail::RailStationLayout::IslandTwoTrack ? 30.0 : 0.0))*2.0;
                oriented_prism(mesh,station.x,station.z,elevation-.82,heading,
                    deck_length,deck_width,.74,bridge_concrete,rail_track_visual_code);
                for(auto i=mesh.vertices.size()-8;i<mesh.vertices.size();++i)
                    mesh.vertices[i].asset_material |= rail_slab_marker | rail_bridge_structure_marker;
                for(double side:{-1.,1.}) {
                    oriented_prism(mesh,station.x+nx*side*(deck_width*.5-.10),
                        station.z+nz*side*(deck_width*.5-.10),elevation-.12,heading,
                        deck_length,.20,1.08,bridge_concrete,rail_track_visual_code);
                    for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
                    oriented_prism(mesh,station.x+nx*side*(deck_width*.5-.42),
                        station.z+nz*side*(deck_width*.5-.42),elevation-.90,heading,
                        deck_length,.32,.16,bridge_shadow,rail_track_visual_code);
                }
                const unsigned spans=static_cast<unsigned>(std::max(1.0,std::ceil(deck_length/18.0)));
                for(unsigned pier=0;pier<spans;++pier) {
                    const double along=-deck_length*.5+(pier+.5)*deck_length/spans;
                    const double px=station.x+tx*along,pz=station.z+tz*along;
                    const double ground=terrain?terrain->sample_render_height(px,pz):0;
                    const double height=std::max(.3,elevation-.98-ground);
                    oriented_prism(mesh,px,pz,elevation-1.12,heading,1.45,deck_width-.45,.36,
                        bridge_concrete,rail_track_visual_code);
                    for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
                    for(double side:{-1.,1.}) {
                        const double offset=side*deck_width*.28;
                        oriented_prism(mesh,px+nx*offset,pz+nz*offset,ground,heading,
                            .95,.95,height,bridge_concrete,rail_track_visual_code);
                        for (auto i=mesh.vertices.size()-8U;i<mesh.vertices.size();++i) mesh.vertices[i].asset_material |= rail_bridge_structure_marker;
                        oriented_prism(mesh,px+nx*offset,pz+nz*offset,ground-.12,heading,
                            1.55,1.55,.30,bridge_shadow,rail_track_visual_code);
                    }
                }
            }
            // Station-internal topology is omitted from the ordinary edge pass,
            // so the platform tracks need their own continuous contact wire and
            // support gantries. This applies to generic and authored stations.
            for (std::uint32_t track = 0U; track < layout_spec.tracks &&
                station.layout != rail::RailStationLayout::IslandTwoTrack; ++track) {
                const double track_offset = rail::rail_station_track_offset(
                    station.layout, track);
                const RailPathSample first{
                    station.x + nx * track_offset - tx * layout_spec.half_track_length,
                    station.z + nz * track_offset - tz * layout_spec.half_track_length,
                    elevation};
                const RailPathSample second{
                    station.x + nx * track_offset + tx * layout_spec.half_track_length,
                    station.z + nz * track_offset + tz * layout_spec.half_track_length,
                    elevation};
                catenary_wire(mesh, first, second, 0.0, catenary_color, 5.05);
                catenary_wire(mesh, first, second, 0.0, catenary_color, 5.65);
                if (lod==CorridorRenderLod::Near) {
                    const double length=layout_spec.half_track_length*2.0;
                    for (double at=6.0;at<length;at+=6.0) {
                        const double t=at/length;
                        oriented_prism(mesh,std::lerp(first.x,second.x,t),std::lerp(first.z,second.z,t),
                            elevation+5.05,heading,.025,.025,.60,catenary_color,rail_track_visual_code);
                    }
                }
            }
            const double outer_track = std::max(
                std::abs(rail::rail_station_track_offset(station.layout, 0U)),
                std::abs(rail::rail_station_track_offset(station.layout,
                    layout_spec.tracks - 1U)));
            // Side-platform masts belong outside the rear edge, not on the
            // inner tactile strip. The 25 cm margin also fits the elevated
            // station deck; island and authored stations retain their span.
            const double outer_platform=std::abs(rail::rail_station_platform_offset(
                station.layout,0U,platform_count))+rail::rail_station_platform_half_width(station.layout);
            const double mast_offset = !station.document_revision.bound() &&
                station.layout!=rail::RailStationLayout::LegacyCompact ?
                std::max(outer_track+2.15,outer_platform+.25) : outer_track+2.15;
            // Preserve the original short-station pair, then repeat bounded
            // spans. Cover the ends too: a fixed 62% support extent would leave
            // almost 59 m of unsupported contact wire at each 15-car end.
            const double gantry_end_margin=std::min(13.0,layout_spec.half_track_length*.38);
            const double gantry_span=(layout_spec.half_track_length-gantry_end_margin)*2.0;
            const unsigned gantries=std::max(2U,1U+static_cast<unsigned>(std::ceil(gantry_span/45.0)));
            const bool photo_catenary=station_catenary_photo_details(mesh,station,heading,elevation,lod,
                mast_offset,gantry_span,gantries);
            for (unsigned gantry=0;gantry<gantries;++gantry) {
                const double along=gantry_span*(static_cast<double>(gantry)/(gantries-1U)-.5);
                const double gantry_x = station.x + tx * along;
                const double gantry_z = station.z + tz * along;
                for (const double lateral : {-mast_offset, mast_offset}) {
                    oriented_prism(mesh, gantry_x + nx * lateral,
                        gantry_z + nz * lateral, elevation + 0.08, heading,
                        0.14, 0.14, 5.20, catenary_color,
                        rail_track_visual_code, 0U);
                }
                if(!photo_catenary)oriented_prism(mesh, gantry_x, gantry_z, elevation + 5.15,
                    heading + std::numbers::pi_v<double> * 0.5,
                    mast_offset * 2.0 + 0.14, 0.13, 0.13, catenary_color,
                    rail_track_visual_code, 0U);
            }
        }
        if (!station.document_revision.bound()) {
            // Generic stations own their complete base visual.  A bound fixed
            // recipe is emitted by RailVerticalSliceRuntime instead, so it
            // must not receive a second overlapping platform/track body here.
            const float station_ballast[] = {0.36F, 0.29F, 0.24F, 1.0F};
            const float station_rail[] = {0.66F, 0.70F, 0.73F, 1.0F};
            const float station_sleeper[] = {0.45F, 0.44F, 0.41F, 1.0F};
            if (station.layout == rail::RailStationLayout::IslandTwoTrack)
                draw_island_tracks(station, elevation, false);
            for (std::uint32_t track = 0U; track < layout_spec.tracks &&
                station.layout != rail::RailStationLayout::IslandTwoTrack; ++track) {
                const double track_offset = rail::rail_station_track_offset(
                    station.layout, track);
                const RailPathSample first{station.x + nx * track_offset - tx * layout_spec.half_track_length,
                    station.z + nz * track_offset - tz * layout_spec.half_track_length, elevation};
                const RailPathSample second{station.x + nx * track_offset + tx * layout_spec.half_track_length,
                    station.z + nz * track_offset + tz * layout_spec.half_track_length, elevation};
                track_bed(mesh,first,second,station.elevation_mode == rail::RailElevationMode::Surface,station_ballast);
                const auto head_begin=mesh.vertices.size();
                running_rails(mesh,first,second,station_rail,rail_track_visual_code);
                for (auto i=head_begin;i<mesh.vertices.size();++i)
                    if (mesh.vertices[i].asset_material & rail_running_steel_marker) mesh.vertices[i].asset_material |= rail_corridor_head_marker;
                const auto sleeper_count = static_cast<std::size_t>(std::ceil(
                    layout_spec.half_track_length * 2.0 / 0.65));
                for (std::size_t sleeper_index = 0U; sleeper_index <= sleeper_count; ++sleeper_index)
                    sleeper(mesh, first, second, static_cast<double>(sleeper_index) / sleeper_count,
                        station_sleeper, rail_track_visual_code,
                        station.elevation_mode == rail::RailElevationMode::Surface);
            }
            const double boarding = rail::rail_station_boarding_surface_height(station.layout);
            const double platform_rise = boarding - .08;
            const double platform_elevation = elevation + platform_rise;
            const bool modern_platform = platform_rise > 0.0;
            const double platform_half_width =
                rail::rail_station_platform_half_width(station.layout);
            for (std::uint32_t platform = 0U; platform < platform_count; ++platform) {
                const double offset = rail::rail_station_platform_offset(
                    station.layout, platform, platform_count);
                const auto lit_deck_first = mesh.vertices.size();
                if (modern_platform) {
                    // Bury the slab toe below the formation, while the top
                    // remains exactly level with the train's door threshold.
                    const auto deck_first = mesh.vertices.size();
                    if(station_photo::enabled(station) || station_photo::central_enabled(station)) {
                        station_photo::platform_slab({mesh,station.x,elevation,station.z,heading},
                            offset,layout_spec.platform_length,platform_half_width,boarding);
                    } else {
                        oriented_prism(mesh,station.x+nx*offset,station.z+nz*offset,
                            elevation-.04,heading,layout_spec.platform_length,platform_half_width*2,
                            boarding+.04,station_color,rail_station_visual_code,
                            rail_station_concrete_surface << road_render_surface_shift);
                        tag_recent_prism_light_coordinates(mesh,layout_spec.platform_length,platform_half_width);
                    }
                    for (auto v=deck_first;v<mesh.vertices.size();++v)
                        mesh.vertices[v].asset_material |= rail_station_boarding_deck_marker;
                } else {
                    oriented_platform(mesh, station.x, station.z, elevation, heading,
                        layout_spec.platform_length, platform_half_width, station_color,
                        rail_station_visual_code, offset, boarding,
                        rail_station_concrete_surface << road_render_surface_shift);
                    tag_recent_quad_light_coordinates(mesh,layout_spec.platform_length,platform_half_width);
                }
                // Non-authored station floor flags carry centimetre length
                // and roof-layout mode; UV remains continuous across the deck.
                const auto lighting_length = static_cast<std::uint32_t>(
                    std::clamp(std::lround(layout_spec.platform_length * 100.0), 1L, 65535L));
                const auto lighting_mode = rail::local_station_access::enabled(station) ? 2U :
                    rail::rail_station_has_civic_concourse(station) ? 1U : 0U;
                for (auto vertex = lit_deck_first; vertex < mesh.vertices.size(); ++vertex)
                    if ((mesh.vertices[vertex].asset_material & rail_station_light_pool_marker) != 0U)
                        mesh.vertices[vertex].road_flags |= lighting_length | (lighting_mode << 24U);
                if(station_photo::enabled(station)) {
                    station_photo::Builder detail{mesh,station.x,elevation,station.z,heading};
                    station_photo::platform_edge_and_services(detail,offset,layout_spec.platform_length,
                        platform_half_width,boarding,lod);
                    station_photo::end_equipment(detail,offset,layout_spec.platform_length,
                        platform_half_width,boarding,lod);
                    if(static_station_information)
                        append_local_boarding_marks(mesh,network,station,platform,offset,heading,elevation,lod);
                }
                if(station_photo::central_enabled(station)) {
                    station_photo::Builder detail{mesh,station.x,elevation,station.z,heading};
                    // Each island has two boarding edges; never import Local's rear fence/equipment strip.
                    for(double side:{-1.,1.})station_photo::platform_edge_and_services(detail,
                        offset,layout_spec.platform_length,platform_half_width,boarding,lod,side);
                }
                // Island platforms keep two boarding-edge tactile strips.
                // Ordinary Surface Local has only one track-facing edge;
                // its rear waiting/furniture area must not gain a false
                // tactile route beneath benches and maintenance equipment.
                for (const double side : {-1.0, 1.0}) {
                    if(station_photo::enabled(station) && side*offset>0.0)continue;
                    oriented_platform(mesh, station.x, station.z, platform_elevation, heading,
                        layout_spec.platform_length - 0.8, modern_platform ? 0.15 : 0.055, platform_edge_color,
                        rail_station_visual_code,
                        offset + side * std::max(0.45, platform_half_width - 0.45),
                        modern_platform ? .085 : .125,
                        rail_station_tactile_dot_surface << road_render_surface_shift);
                }
            }

            // A station must read as a place, not only as two pale strips beside
            // the rails. Keep the topology-owned platforms above, then add a
            // low-cost Japanese suburban station vocabulary: platform roofs,
            // slender supports, a street-facing ticket hall, and a compact
            // over-track concourse at the primary central stop. These pieces
            // live in the authoritative RailNetwork mesh, so they stay aligned
            // with edited track and never revive the old fixture-only ghost
            // station.
            const bool central_station = rail::rail_station_has_civic_concourse(station);
            const bool paid_local=rail::local_station_access::enabled(station);
            const bool island_bridge=rail::island_concourse::enabled(station);
            const bool local_h_columns = !central_station &&
                station.layout == rail::RailStationLayout::LocalThreeCar &&
                station.elevation_mode != rail::RailElevationMode::Underground;
            // Population fixtures encode metropolitan station capacity in the
            // authoritative station record. The civic complex grows with that
            // capacity, while player-built/generic stations retain the compact
            // asset and identical topology.
            const double station_civic_scale = central_station ?
                rail::rail_station_civic_scale(station.passenger_capacity) : 1.0;
            const float canopy_color[] = {0.22F, 0.29F, 0.31F, 1.0F};
            const float support_color[] = {0.42F, 0.46F, 0.46F, 1.0F};
            const float hall_color[] = {0.72F, 0.68F, 0.58F, 1.0F};
            const float glass_color[] = {0.08F, 0.23F, 0.30F, 1.0F};
            const float sign_color[] = {0.06F, 0.38F, 0.66F, 1.0F};
            const float warm_light_color[] = {1.00F, 0.79F, 0.48F, 1.0F};
            const float plaza_color[] = {0.46F, 0.44F, 0.38F, 1.0F};
            const float plaza_walk_color[] = {0.61F, 0.57F, 0.47F, 1.0F};
            const float plaza_tactile_color[] = {0.86F, 0.62F, 0.10F, 1.0F};
            const float planter_color[] = {0.12F, 0.28F, 0.12F, 1.0F};
            const double canopy_length = std::min(layout_spec.platform_length - 4.0,
                central_station || island_bridge ? layout_spec.platform_length * 0.72 :
                    layout_spec.platform_length * 0.62);
            for (std::uint32_t platform = 0U; platform < platform_count; ++platform) {
                const auto furniture_first = mesh.vertices.size();
                const double offset = rail::rail_station_platform_offset(
                    station.layout, platform, platform_count);
                const double canopy_x = station.x + nx * offset;
                const double canopy_z = station.z + nz * offset;
                // Keep the roof above a real driver's 2.75 m eye line.  The
                // former 2.65 m slab put its 22 cm fascia directly through the
                // cab camera and filled half the windscreen with a noisy wall.
                const auto roof_piece = [&](double lateral, double y, double width,
                                            double height, const float* color) {
                    const auto span = [&](double first, double last) {
                        if (last <= first) return;
                        const double along = (first + last) * 0.5;
                        const double panel_center=canopy_length*.32;
                        const bool insert=(station_photo::enabled(station) || station_photo::central_enabled(station)) && y==3.35 &&
                            panel_center-.8>first+.15 && panel_center+.8<last-.15;
                        if(insert) {
                            const auto solid=[&](double a,double b) {
                                oriented_prism(mesh,canopy_x+tx*(a+b)*.5+nx*lateral,
                                    canopy_z+tz*(a+b)*.5+nz*lateral,platform_elevation+y,
                                    heading,b-a,width,height,color,rail_station_visual_code,
                                    y==3.35 ? rail_station_corrugated_steel_surface << road_render_surface_shift : 0U);
                            };
                            solid(first,panel_center-.8);solid(panel_center+.8,last);
                            station_photo::Builder panels{mesh,canopy_x,platform_elevation,canopy_z,heading,
                                rail_station_equipment_marker};
                            panels.box(panel_center,0,3.35,1.60,width,.075,
                                {.68F,.71F,.62F,1},rail_station_roof_panel_surface);
                            for(double edge:{-.81,.81})
                                panels.box(panel_center+edge,0,3.32,.035,width,.10,station_photo::steel);
                        } else oriented_prism(mesh, canopy_x + tx * along + nx * lateral,
                            canopy_z + tz * along + nz * lateral, platform_elevation + y,
                            heading, last - first, width, height, color, rail_station_visual_code,
                            y==3.35 && (station_photo::enabled(station) || station_photo::central_enabled(station)) ?
                                rail_station_corrugated_steel_surface << road_render_surface_shift : 0U);
                    };
                    if (central_station) {
                        // Open well above stairs and lift; no roof cutting
                        // through a passenger's route to the footbridge.
                        span(-canopy_length * 0.5, std::min(-8.9, canopy_length * 0.5));
                        span(std::max(2.6, -canopy_length * 0.5), canopy_length * 0.5);
                    } else if(island_bridge) {
                        span(-canopy_length*.5,rail::island_concourse::roof_well_first);
                        span(rail::island_concourse::roof_well_last,canopy_length*.5);
                    } else if(paid_local) {
                        span(-canopy_length*.5,rail::local_station_access::roof_well_first);
                        span(rail::local_station_access::roof_well_last,canopy_length*.5);
                    } else span(-canopy_length * 0.5, canopy_length * 0.5);
                };
                const auto canopy_begin=mesh.vertices.size();
                roof_piece(0.0, 3.35, platform_half_width * 1.72, 0.18, canopy_color);
                for (auto i=canopy_begin;i<mesh.vertices.size();++i)
                    mesh.vertices[i].asset_material |= rail_station_canopy_marker;
                // Raised centre strip and pale gutters break up the long roof
                // into a recognisable station canopy, rather than a black bar.
                roof_piece(0.0, 3.53, 0.48, 0.16, support_color);
                for (double side : {-1.0, 1.0}) {
                    const double gutter = side * platform_half_width * 0.86;
                    roof_piece(gutter, 3.32, 0.09, 0.20, hall_color);
                }
                // Never saturate the count and stretch the structural pitch on
                // a long platform. All presets keep bays at most 9 m apart.
                const auto local_posts=paid_local?local_roof_modules(canopy_length,9.0):std::vector<double>{};
                const unsigned roof_bays = paid_local?static_cast<unsigned>(local_posts.size()):
                    std::max(2U,static_cast<unsigned>(std::ceil(canopy_length / 9.0)));
                const auto roof_post=[&](unsigned bay) {
                    return paid_local?local_posts[bay]:canopy_length*((bay+.5)/roof_bays-.5);
                };
                for (unsigned bay = 0; bay < roof_bays; ++bay) {
                    const double along = roof_post(bay);
                    if (central_station && along > -8.9 && along < 2.6) continue;
                    if (island_bridge && rail::island_concourse::in_roof_well(along)) continue;
                    if (local_h_columns && lod==CorridorRenderLod::Near)
                        append_local_h_column(mesh,canopy_x+tx*along,canopy_z+tz*along,
                            platform_elevation,heading,support_color);
                    else oriented_prism(mesh, canopy_x + tx * along, canopy_z + tz * along,
                            platform_elevation + (modern_platform ? .08 : .12), heading, 0.16, 0.16,
                            modern_platform ? 3.29 : 3.25,support_color,rail_station_visual_code,0U);
                    oriented_prism(mesh, canopy_x + tx * along, canopy_z + tz * along,
                        platform_elevation + 3.12, heading, 0.14, platform_half_width * 1.60,
                        0.19, hall_color, rail_station_visual_code);
                }
                if(paid_local)append_station_approach_housing(
                    {mesh,station.x,platform_elevation,station.z,heading},station,platform,lod);
                if (island_bridge) {
                    // Fixtures use the same post grid but stop at the raised concourse.
                    const station_photo::Builder fixtures{mesh,canopy_x,platform_elevation,canopy_z,heading};
                    for (unsigned bay = 0; bay < roof_bays; ++bay) {
                        const double u = roof_post(bay);
                        if (!rail::island_concourse::in_roof_well(u))
                            fixtures.box(u,0.0,3.06,1.65,.16,.07,
                                {.94F,.92F,.82F,1},rail_station_display_surface);
                    }
                } else append_station_roof_equipment(mesh,canopy_x,canopy_z,platform_elevation,
                    heading,canopy_length,platform_half_width,central_station,local_h_columns,paid_local,station_photo::central_enabled(station),roof_bays,lod);
                if (local_h_columns && lod==CorridorRenderLod::Near) {
                    // Use the nearest inter-column midpoint. A fixed fraction
                    // can put a transverse sign through a post after resizing.
                    const double guide_along=paid_local?
                        rail_station_local_hanging_guide_along(station):
                        canopy_length*(std::round(roof_bays*.80)/static_cast<double>(roof_bays)-.5);
                    append_local_hanging_guide(mesh,station,platform,offset,platform_elevation,
                        heading,guide_along);
                }

                // A small platform bench and an illuminated stop board give
                // the otherwise clean slab a human scale. These are repeated
                // only once per platform, so the low-poly dressing remains
                // inexpensive in large cities and reads from the cab view.
                const float bench_color[] = {0.25F, 0.27F, 0.26F, 1.0F};
                const float bench_steel[] = {0.18F, 0.21F, 0.21F, 1.0F};
                const float stop_board[] = {0.05F, 0.34F, 0.54F, 1.0F};
                const double bench_lateral = station.layout==rail::RailStationLayout::CentralTenCar ? offset : offset +
                    (modern_platform && !central_station ? (offset < 0.0 ? -.66 : .66) :
                        (offset < 0.0 ? .66 : -.66));
                // A shortened island platform still has the same stair well.
                // Keep the complete bench clear of its -8.9 m boundary.
                const double bench_along = central_station ?
                    (modern_platform ? std::min(-10.0,-canopy_length * 0.18) : -canopy_length * 0.18) :
                    island_bridge ? -canopy_length*.19 : 0.0;
                const double bench_x = station.x + nx * bench_lateral + tx * bench_along;
                const double bench_z = station.z + nz * bench_lateral + tz * bench_along;
                if(station_photo::enabled(station) || station_photo::central_enabled(station) || island_bridge)
                    station_photo::linked_bench({mesh,station.x,elevation,station.z,heading},
                        bench_along,bench_lateral,boarding,offset<0.?-1.:1.,lod);
                else {
                oriented_prism(mesh, bench_x, bench_z, platform_elevation + (modern_platform ? .51 : .74), heading,
                    1.85, 0.46, 0.12, bench_color, rail_station_visual_code,
                    rail_station_wood_surface << road_render_surface_shift);
                oriented_prism(mesh, bench_x + tx * 0.68, bench_z + tz * 0.68,
                    platform_elevation + (modern_platform ? .08 : .12), heading, 0.12, 0.28, modern_platform ? .43 : .62,
                    bench_steel, rail_station_visual_code, 0U);
                oriented_prism(mesh, bench_x - tx * 0.68, bench_z - tz * 0.68,
                    platform_elevation + (modern_platform ? .08 : .12), heading, 0.12, 0.28, modern_platform ? .43 : .62,
                    bench_steel, rail_station_visual_code, 0U);
                oriented_prism(mesh, bench_x, bench_z,
                    platform_elevation + (modern_platform ? .63 : .88), heading, 1.85, 0.10, 0.62,
                    bench_color, rail_station_visual_code,
                    rail_station_wood_surface << road_render_surface_shift);
                }
                // Mount inside a clear roof bay, never through a post/knee
                // brace or the civic stair opening. Compact legacy roofs use
                // a narrower housing within the same real attachment span.
                double guide_along=0.,guide_width=0.,guide_lateral=offset;
                if(paid_local) {
                    const auto anchor=rail_station_information_anchor(station,platform);
                    if(anchor.valid){guide_along=anchor.along;guide_width=anchor.width;guide_lateral=anchor.lateral;}
                } else {
                    std::vector<double> guide_breaks{-canopy_length*.5,canopy_length*.5};
                    for(unsigned bay=0;bay<roof_bays;++bay) {
                        const double u=roof_post(bay);
                        if((!central_station || u<=-8.9 || u>=2.6) &&
                            (!island_bridge || !rail::island_concourse::in_roof_well(u)))guide_breaks.push_back(u);
                    }
                    if(central_station) {
                        guide_breaks.push_back(std::clamp(-8.9,-canopy_length*.5,canopy_length*.5));
                        guide_breaks.push_back(std::clamp(2.6,-canopy_length*.5,canopy_length*.5));
                    }
                    if(island_bridge) {
                        guide_breaks.push_back(rail::island_concourse::roof_well_first);
                        guide_breaks.push_back(rail::island_concourse::roof_well_last);
                    }
                    std::sort(guide_breaks.begin(),guide_breaks.end());
                    const double guide_target=canopy_length*(central_station?.28:-.18);
                    double guide_score=1e9;
                    for(std::size_t bay=1;bay<guide_breaks.size();++bay) {
                        const double a=guide_breaks[bay-1],b=guide_breaks[bay];
                        const double middle=(a+b)*.5;
                        if(central_station && middle>-8.9 && middle<2.6)continue;
                        if(island_bridge && rail::island_concourse::in_roof_well(middle))continue;
                        const double width=std::min(3.70,b-a-.70);
                        if(width<2.0)continue;
                        const double score=std::abs(middle-guide_target)+(3.70-width)*4.;
                        if(score<guide_score){guide_score=score;guide_along=middle;guide_width=width;}
                    }
                }
                const auto central_board=rail_station_central_information_anchor(station,platform*2);
                if(central_board.valid) {
                    for(unsigned track=platform*2;track<platform*2+2;++track) {
                        const auto anchor=rail_station_central_information_anchor(station,track);
                        append_station_service_board(mesh,network,station,platform,anchor.along,anchor.lateral,
                            platform_elevation,heading,lod,anchor.width/3.70,static_station_information,static_cast<int>(track));
                        // Physical edge identity survives absent service/runtime and fonts.
                        const double v=anchor.lateral;
                        oriented_prism(mesh,station.x+tx*anchor.along+nx*v,station.z+tz*anchor.along+nz*v,
                            platform_elevation+3.02,heading,.45,.04,.18,sign_color,rail_station_visual_code);
                        if(lod==CorridorRenderLod::Near)for(double face:{-1.,1.})
                            station_equipment_text(mesh,std::to_string(track+1).c_str(),station.x+tx*anchor.along+nx*(v+face*.03),
                                station.z+tz*anchor.along+nz*(v+face*.03),platform_elevation+3.04,
                                heading+(face>0?std::numbers::pi:0.),.028);
                    }
                } else if(guide_width>0.)append_station_service_board(mesh,network,station,platform,
                    guide_along,guide_lateral,platform_elevation,heading,lod,guide_width/3.70,
                    static_station_information);
                // Keep both feet off the tactile band while preserving a
                // 1.20 m central pedestrian clearway, including panel depth.
                const double board_offset=platform_half_width<=1.5?.75:1.00;
                const double board_lateral = station.layout==rail::RailStationLayout::CentralTenCar ? offset : offset +
                    (modern_platform && !central_station ? (offset < 0.0 ? -board_offset : board_offset) :
                        (offset < 0.0 ? board_offset : -board_offset));
                // The ordinary Local stair landing occupies [4.75,7.55].
                // Keep the complete 3.30 m board, not only its feet, beyond
                // that opening so a rear fence cannot funnel entry into it.
                const double board_along=central_station?rail_station_civic_nameboard_along(station):
                    (station.layout==rail::RailStationLayout::LocalThreeCar?
                        std::max(9.35,canopy_length*.18):canopy_length*.18);
                const double board_x = station.x + nx * board_lateral + tx * board_along;
                const double board_z = station.z + nz * board_lateral + tz * board_along;
                const float board_white[]{.93F,.95F,.91F,1.F}, board_ink[]{.025F,.055F,.065F,1.F};
                const auto guide=rail_station_service_guide(network,station,platform);
                const float route_stripe[]{guide.color[0],guide.color[1],guide.color[2],1.F};
                const auto board_frame_first=mesh.vertices.size();
                // Folded metal surround and exactly two side support posts.
                // No central T-post: the whole span below the panel stays open.
                oriented_prism(mesh,board_x,board_z,platform_elevation+1.445,
                    heading,3.30,.20,.99,bench_steel,rail_station_visual_code,
                    rail_station_painted_metal_surface<<road_render_surface_shift);
                for(double a:{-1.35,1.35}) oriented_prism(mesh,board_x+tx*a,board_z+tz*a,
                    platform_elevation+.04,heading,.07,.09,1.44,bench_steel,rail_station_visual_code,
                    rail_station_painted_metal_surface<<road_render_surface_shift);
                for(auto v=board_frame_first;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material|=rail_station_sign_structure_marker;

                oriented_prism(mesh, board_x, board_z, platform_elevation + 1.49,
                    heading, 3.2, 0.215, 0.90, board_white,rail_station_visual_code);
                oriented_prism(mesh, board_x, board_z, platform_elevation + 1.68,
                    heading, 3.2, 0.225, 0.20, route_stripe,rail_station_visual_code);
                const auto number_badge_first=mesh.vertices.size();
                oriented_prism(mesh,board_x,board_z,platform_elevation+1.685,
                    heading,.96,.238,.19,board_ink,rail_station_visual_code);
                for(auto v=number_badge_first;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material|=rail_station_sign_structure_marker;
                if (lod==CorridorRenderLod::Near) {
                    const std::string numbers=station.layout==rail::RailStationLayout::CentralTenCar?
                        (platform==0?"1 / 2":"3 / 4"):
                        station.layout==rail::RailStationLayout::IslandTwoTrack?"1\xe3\x83\xbb" "2\xe7\x95\xaa\xe7\xb7\x9a":std::to_string(platform+1);
                    const auto adjacent=station.layout==rail::RailStationLayout::CentralTenCar?std::string{}:
                        station_adjacent_label(network,station,platform);
                    for(double face:{-1.,1.}) {
                        const double face_heading=heading+(face>0?std::numbers::pi:0.0);
                        rail_name_text(mesh,station_name_label(station.name),board_x+nx*face*.120,
                            board_z+nz*face*.120,platform_elevation+1.93,
                            face_heading,2.95,.36,board_ink,rail_station_visual_code,0U,0.,
                            paid_local?ui::WorldTextDetail::Fine:ui::WorldTextDetail::Coarse);
                        rail_name_text(mesh,adjacent,board_x+nx*face*.120,
                            board_z+nz*face*.120,platform_elevation+1.53,
                            face_heading,2.95,.15,board_ink,rail_station_visual_code,0U,0.,
                            paid_local?ui::WorldTextDetail::Fine:ui::WorldTextDetail::Coarse);
                        rail_name_text(mesh,numbers,board_x+nx*face*.126,
                            board_z+nz*face*.126,platform_elevation+1.71,
                            face_heading,.82,.17,board_white,rail_station_visual_code,0U,0.,
                            paid_local?ui::WorldTextDetail::Fine:ui::WorldTextDetail::Coarse);
                    }
                    // One small litter bin, outboard of the clear walking aisle.
                    const double bin_side=station.layout==rail::RailStationLayout::CentralTenCar?offset:offset+(offset<0?-.85:.85);
                    double bin_along=central_station?canopy_length*.30:-canopy_length*.28;
                    if(paid_local && rail::local_station_access::in_roof_well(bin_along,.25))
                        bin_along=rail::local_station_access::roof_well_first-1.0;
                    const double bx=station.x+tx*bin_along+nx*bin_side;
                    const double bz=station.z+tz*bin_along+nz*bin_side;
                    oriented_prism(mesh,bx,bz,elevation+boarding,heading,.42,.36,.80,
                        support_color,rail_station_visual_code);
                    oriented_prism(mesh,bx,bz,elevation+boarding+.80,heading,.45,.39,.07,
                        canopy_color,rail_station_visual_code);
                }
                for (auto v=furniture_first;v<mesh.vertices.size();++v) {
                    mesh.vertices[v].asset_material |= rail_station_platform_furniture_marker;
                    if ((mesh.vertices[v].road_flags >> road_render_surface_shift)==0U &&
                        (mesh.vertices[v].asset_material & rail_name_text_marker)==0U)
                        mesh.vertices[v].road_flags |= rail_station_painted_metal_surface << road_render_surface_shift;
                }
                // Only canopy-owned opaque props carry this lighting payload.
                // Sign ink, glazing, fixture emitters and boarding floors keep
                // their established alpha and independent lighting contracts.
                const unsigned bounce_mode=paid_local?2U:central_station?1U:0U;
                for(auto vertex=furniture_first;vertex<mesh.vertices.size();++vertex) {
                    auto& v=mesh.vertices[vertex];
                    const auto surface=(v.road_flags>>road_render_surface_shift)&255U;
                    if(mesh.structural_values[vertex]!=rail_station_visual_code || v.road_profile!=0U ||
                        (v.road_flags&0x80000000U)!=0U || (v.asset_material&0x40000000U)!=0U ||
                        (v.asset_material&(rail_station_sign_structure_marker|rail_name_text_marker))!=0U ||
                        (surface!=rail_station_painted_metal_surface && surface!=rail_station_wood_surface &&
                            surface!=rail_station_corrugated_steel_surface && surface!=rail_station_brushed_metal_surface))continue;
                    const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
                    const float along=static_cast<float>(dx*tx+dz*tz);
                    const float across=static_cast<float>(dx*nx+dz*nz-offset);
                    const float height=v.position[1]-static_cast<float>(platform_elevation);
                    const float bounce=station_platform_fixture_bounce(along,across,height,
                        static_cast<float>(layout_spec.platform_length),bounce_mode);
                    v.road_flags|=rail_station_fixture_bounce_flag;
                    v.color[3]=1.0F+bounce;
                }
            }
            if(island_bridge) {
                append_island_station_concourse(mesh,station,heading,elevation,lod);
            } else if(station.layout==rail::RailStationLayout::IslandTwoTrack &&
                station.elevation_mode==rail::RailElevationMode::Surface) {
                const double side=(station.id&1U)?1.:-1.;
                const float crossing_color[]{.46F,.43F,.37F,1.F};
                const double crossing=layout_spec.platform_length*.5+.75;
                // Narrow transverse deck over the hall-side rails, within the
                // straight section. Existing prisms also form the end steps.
                oriented_prism(mesh,station.x+tx*crossing+nx*side*4.1,
                    station.z+tz*crossing+nz*side*4.1,elevation+.10,heading,
                    1.40,4.6,.06,crossing_color,rail_station_visual_code);
                for(unsigned step=0;step<7;++step) {
                    const double u=crossing-(step+.5)*.85/7.;
                    const double top=.16+(boarding-.16)*(step+1)/7.;
                    oriented_prism(mesh,station.x+tx*u,station.z+tz*u,elevation+.10,
                        heading,.85/7.,1.40,top-.10,crossing_color,rail_station_visual_code);
                }
            }
            if(!island_bridge)append_local_station_access(mesh,station,heading,elevation,lod);
            append_local_static_equipment(mesh,station,heading,elevation,lod);
            append_local_station_boundary(mesh,station,heading,elevation,lod);
            append_local_station_modules(mesh,station,heading,elevation,lod);
            if(!paid_local && !island_bridge) {
            const double hall_side = central_station || (station.id & 1U) != 0U ? 1.0 : -1.0;
            const auto central_layout = rail::rail_station_site_layout(station,heading);
            const auto civil_surface_elevation = [&](const building::ParcelFootprint& surface) {
                double result = elevation;
                if (terrain != nullptr) {
                    const double cosine = std::cos(surface.rotation);
                    const double sine = std::sin(surface.rotation);
                    for (const double local_x :
                            {-surface.width * 0.5, 0.0, surface.width * 0.5}) {
                        for (const double local_z :
                                {-surface.depth * 0.5, 0.0, surface.depth * 0.5}) {
                            const double sample_x = surface.center_x +
                                local_x * cosine - local_z * sine;
                            const double sample_z = surface.center_z +
                                local_x * sine + local_z * cosine;
                            result = std::max(result, static_cast<double>(
                                terrain->sample_render_height(sample_x, sample_z)));
                        }
                    }
                }
                // A 10 cm civil curb keeps the level station slab above both
                // terrain and independently sampled landscape parcels. The
                // old 1.5 cm separation crossed those flat planes and exposed
                // radial z-fighting streaks in the station crop.
                return result + 0.10;
            };
            const double hall_length = central_layout.hall.width;
            const double hall_width = central_layout.hall.depth;
            const double hall_height = central_station ?
                6.2 * std::sqrt(station_civic_scale) : 3.4;
            const double hall_x = central_layout.hall.center_x;
            const double hall_z = central_layout.hall.center_z;
            const bool central_walking=station.layout==rail::RailStationLayout::CentralTenCar &&
                station.elevation_mode==rail::RailElevationMode::Surface;
            const auto batch_central_first=mesh.vertices.size();
            const auto hall_floor_with_lift_opening=[&](double floor_y,double thickness,double length) {
                // A true 2.1 x 2.3 m shaft opening in both intermediate and
                // upper slabs, with continuous landings around all four sides.
                const double wing=(length-2.10)*.5;
                for(double side:{-1.,1.})
                    oriented_prism(mesh,hall_x+tx*side*(1.05+wing*.5),
                        hall_z+tz*side*(1.05+wing*.5),floor_y,heading,
                        wing,hall_width,thickness,hall_color,rail_station_visual_code,
                        rail_station_concrete_surface<<road_render_surface_shift);
                for(const auto range:std::array<std::array<double,2>,2>{{
                        {-hall_width*.5,-3.05},{-.75,hall_width*.5}}}) {
                    const double v=(range[0]+range[1])*.5;
                    oriented_prism(mesh,hall_x+nx*v,hall_z+nz*v,floor_y,heading,
                        2.10,range[1]-range[0],thickness,hall_color,rail_station_visual_code,
                        rail_station_concrete_surface<<road_render_surface_shift);
                }
            };
            if (central_station) {
                // Real six-metre-wide interior, not glazing laid over a solid
                // cube. Side wings and the upper storey enclose an open lobby.
                for (double side : {-1.0, 1.0}) {
                    const double inner=central_walking&&side<0?7.0:3.2;
                    const double wing_length = hall_length*.5-inner;
                    const double along = side * (inner + wing_length * 0.5);
                    oriented_prism(mesh, hall_x + tx * along, hall_z + tz * along,
                        elevation + 0.06, heading, wing_length, hall_width, hall_height,
                        hall_color, rail_station_visual_code,
                        rail_station_concrete_surface << road_render_surface_shift);
                }
                hall_floor_with_lift_opening(elevation+3.15,.25,6.4);
                for(double side:{-1.,1.}) {
                    const double first=-hall_width*.5,last=central_walking&&side<0?2.65:hall_width*.5;
                    oriented_prism(mesh,hall_x+tx*side*2.75+nx*(first+last)*.5,hall_z+tz*side*2.75+nz*(first+last)*.5,
                        elevation+3.40,heading,.9,last-first,hall_height-3.34,
                        hall_color,rail_station_visual_code);
                }
                if(central_walking) {
                    // Three real flights fit in the existing west wing. The
                    // sole ground doorway is behind the original ticket row.
                    const auto part=[&](double u,double v,double y,double length,double width,double height,const float* color) {
                        oriented_prism(mesh,hall_x+tx*u+nx*v,hall_z+tz*u+nz*v,elevation+y,heading,
                            length,width,height,color,rail_station_visual_code,
                            rail_station_concrete_surface<<road_render_surface_shift);
                    };
                    part(-5.1,0,.07,3.8,hall_width,.10,hall_color);
                    part(-7.,0,.17,.12,hall_width,7.85,hall_color);
                    for(double v:{-3.65,3.65})part(-5.1,v,.17,3.8,.10,7.85,hall_color);
                    // Inner partition: paid door below, bridge portal above.
                    part(-3.2,-2.525,.17,.10,2.35,7.85,hall_color);
                    part(-3.2,-.625,2.37,.10,1.45,5.65,hall_color);
                    part(-3.2,1.375,.17,.10,2.55,7.85,hall_color);
                    part(-3.2,3.175,.17,.10,1.05,5.57,hall_color);
                    part(-3.2,3.175,7.94,.10,1.05,.08,hall_color);
                    part(-4.75,0,8.02,4.5,hall_width,.20,canopy_color);
                    const auto guard=[&](double u,double v,double y,double length,double width) {
                        part(u,v,y,length,width,1.05,support_color);
                    };
                    for(unsigned flight=0;flight<3;++flight) {
                        const double u=flight==1?-5.95:-4.15;
                        const double from=flight==1?2.60:-.10,to=flight==1?-.10:2.60;
                        const double base=.17+5.57*flight/3.,top=.17+5.57*(flight+1)/3.;
                        constexpr unsigned steps=11;
                        for(unsigned step=0;step<steps;++step) {
                            const double v=std::lerp(from,to,(step+.5)/steps);
                            const double y=std::lerp(base,top,double(step+1)/steps);
                            part(u,v,y-.17,1.60,std::abs(to-from)/steps,.17,hall_color);
                        }
                        const RailPathSample a{hall_x+tx*u+nx*from,hall_z+tz*u+nz*from,elevation+base-.14};
                        const RailPathSample b{hall_x+tx*u+nx*to,hall_z+tz*u+nz*to,elevation+top-.14};
                        offset_prism(mesh,a,b,0,.80,0,.14,hall_color,rail_station_visual_code);
                        for(double side:{-1.,1.}) {
                            offset_prism(mesh,a,b,side*.85,.035,.15,.80,support_color,rail_station_visual_code);
                            offset_prism(mesh,a,b,side*.85,.045,.99,.055,hall_color,rail_station_visual_code);
                        }
                        if(flight==1) {
                            part(-5.05,-.725,top-.14,3.4,1.25,.14,hall_color);
                            guard(-5.05,-1.30,top,3.4,.08);
                            for(double edge:{-6.75,-3.35})guard(edge,-.725,top,.08,1.25);
                        } else {
                            const double last=flight==2?-2.3:-3.35;
                            part((-6.75+last)*.5,3.125,top-.14,last+6.75,1.05,.14,hall_color);
                            guard(-6.75,3.125,top,.08,1.05);
                            if(flight==0)guard(-3.35,3.125,top,.08,1.05);
                            // Landing guard closes the well between flights.
                            guard(-5.05,2.60,top,.18,.08);
                            if(flight==2)guard(-5.90,2.60,top,1.70,.08);
                        }
                    }
                    // Small supported threshold over the existing plaza/hall seam.
                    part(0,3.725,.12,3.2,.15,.05,hall_color);
                }
                const auto interior_start = mesh.vertices.size();
                const float floor_color[] = {0.49F,0.47F,0.41F,1.0F};
                const float interior_wall[] = {0.22F,0.25F,0.26F,1.0F};
                oriented_prism(mesh, hall_x, hall_z, elevation + 0.07, heading,
                    6.4, hall_width, 0.10, floor_color, rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                oriented_prism(mesh, hall_x - nx * hall_side * 3.48,
                    hall_z - nz * hall_side * 3.48, elevation + 0.17, heading,
                    6.4, 0.30, 2.98, interior_wall, rail_station_visual_code);
                // Four pedestals leave three actual clear lanes; the central
                // lane aligns with the existing forecourt tactile spine.
                for (double along : {-2.4,-0.8,0.8,2.4}) {
                    const double gate_x = hall_x + tx * along + nx * hall_side * 0.9;
                    const double gate_z = hall_z + tz * along + nz * hall_side * 0.9;
                    oriented_prism(mesh, gate_x, gate_z, elevation + 0.17, heading,
                        0.36, 1.45, 0.84, support_color, rail_station_visual_code);
                    oriented_prism(mesh, gate_x, gate_z, elevation + 1.01, heading,
                        0.39, 1.48, 0.09, canopy_color, rail_station_visual_code);
                    oriented_prism(mesh, gate_x + nx * hall_side * 0.53,
                        gate_z + nz * hall_side * 0.53, elevation + 1.105, heading,
                        0.19, 0.28, 0.035, sign_color, rail_station_visual_code,
                        rail_station_sign_light_surface << road_render_surface_shift);
                    if (lod == CorridorRenderLod::Near) {
                        const auto detail_start = mesh.vertices.size();
                        const float dark[] = {0.045F,0.060F,0.065F,1.0F};
                        const float green[] = {0.12F,0.72F,0.42F,1.0F};
                        const double face_x=gate_x+nx*hall_side*0.76;
                        const double face_z=gate_z+nz*hall_side*0.76;
                        oriented_prism(mesh,face_x,face_z,elevation+0.60,heading,
                            0.31,0.04,0.38,dark,rail_station_visual_code);
                        station_equipment_text(mesh,"IC",face_x+nx*hall_side*0.032,
                            face_z+nz*hall_side*0.032,elevation+0.76,
                            heading+std::numbers::pi_v<double>,0.021);
                        oriented_prism(mesh,face_x+nx*hall_side*0.035,face_z+nz*hall_side*0.035,
                            elevation+0.64,heading,0.19,0.024,0.055,green,rail_station_visual_code,
                            rail_station_display_surface << road_render_surface_shift);
                        // Stainless return panels and a dark ticket slot give
                        // the pedestal a distinct front and top assembly.
                        oriented_prism(mesh,gate_x,gate_z,elevation+0.31,heading,
                            0.38,1.18,0.055,hall_color,rail_station_visual_code);
                        for (std::size_t v=detail_start;v<mesh.vertices.size();++v)
                            mesh.vertices[v].asset_material |= rail_station_gate_detail_marker;
                    }
                }
                // Join the outer gate bodies to the lobby walls; the old
                // 0.605 m gaps formed two unmarked paid-area bypasses.
                for(double u:{-2.90,2.90})
                    oriented_prism(mesh,hall_x+tx*u+nx*.90,hall_z+tz*u+nz*.90,
                        elevation+.17,heading,.62,.10,1.15,support_color,rail_station_visual_code);
                // Recessed ceiling fixtures reveal the depth without making
                // walls emissive. A rear ticket-area panel gives a focal point.
                for (double lateral : {0.7,2.8})
                    oriented_prism(mesh, hall_x + nx * lateral, hall_z + nz * lateral,
                        elevation + 3.08, heading, 4.7, 0.18, 0.055,
                        warm_light_color, rail_station_visual_code,
                        rail_station_warm_light_surface << road_render_surface_shift);
                oriented_prism(mesh, hall_x + nx * hall_side * 1.90,
                    hall_z + nz * hall_side * 1.90, elevation + 2.43, heading,
                    4.5, 0.12, 0.53, canopy_color, rail_station_visual_code);
                if (lod == CorridorRenderLod::Near)
                    station_equipment_text(mesh,central_walking ? "< 1 2 3 4" : (layout_spec.tracks > 2 ? "^ 1 2 3 4" : "^ 1 2"),
                        hall_x+nx*hall_side*1.98,hall_z+nz*hall_side*1.98,
                        elevation+2.52,heading+std::numbers::pi_v<double>,0.047);
                // Two ticket machines beside, never across, the open lobby.
                const auto machine_start=mesh.vertices.size();
                for (double along : {-5.9,-4.65}) {
                    const double mx=hall_x+tx*along+nx*hall_side*4.05;
                    const double mz=hall_z+tz*along+nz*hall_side*4.05;
                    append_station_ticket_machine(mesh,mx,mz,elevation+.18,
                        heading+(hall_side>0?0.:std::numbers::pi),.95,.66,lod);
                }
                const double ticket_x=hall_x-tx*5.275+nx*hall_side*3.85;
                const double ticket_z=hall_z-tz*5.275+nz*hall_side*3.85;
                oriented_prism(mesh,ticket_x,ticket_z,elevation+2.02,heading,
                    2.55,0.12,0.50,canopy_color,rail_station_visual_code);
                if (lod == CorridorRenderLod::Near)
                    station_equipment_text(mesh,"TICKETS",ticket_x+nx*hall_side*0.08,
                        ticket_z+nz*hall_side*0.08,elevation+2.10,
                        heading+std::numbers::pi_v<double>,0.045);
                for (std::size_t v=machine_start;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material |= rail_station_ticket_machine_marker;
                for (std::size_t i = interior_start; i < mesh.vertices.size(); ++i)
                    mesh.vertices[i].asset_material |= rail_station_interior_marker;
            } else {
                oriented_prism(mesh, hall_x, hall_z, elevation + 0.06, heading,
                    hall_length, hall_width, hall_height, hall_color,
                    rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                if (modern_platform) {
                    const double ex=hall_x+tx*(hall_length*.5+.02)+nx*hall_side*1.05;
                    const double ez=hall_z+tz*(hall_length*.5+.02)+nz*hall_side*1.05;
                    if (lod==CorridorRenderLod::Near) {
                        append_station_entrance_equipment(mesh,ex,ez,elevation,
                            heading-std::numbers::pi_v<double>*.5,1.72,false,1.78,.90,.42,lod);
                    } else {
                        oriented_prism(mesh,ex,ez,elevation+.16,heading,.06,1.35,2.12,
                            glass_color,rail_station_visual_code,
                            rail_station_glazing_light_surface << road_render_surface_shift);
                        for (double side:{-1.,1.})
                            oriented_prism(mesh,ex+nx*side*.75,ez+nz*side*.75,elevation+.16,
                                heading,.10,.12,2.22,support_color,rail_station_visual_code,
                                rail_station_painted_metal_surface << road_render_surface_shift);
                        oriented_prism(mesh,ex,ez,elevation+2.38,heading,.28,1.72,.10,
                            canopy_color,rail_station_visual_code,
                            rail_station_painted_metal_surface << road_render_surface_shift);
                    }
                }
            }
            if (central_station) {
                // Leave the footbridge portal open all the way through the hall.
                const double wing=(hall_length+.8-5.0)*.5;
                for(double side:{-1.,1.}) {
                    const double inner=central_walking&&side<0?7.05:2.5;
                    const double span=hall_length*.5+.4-inner;
                    oriented_prism(mesh,hall_x+tx*side*(inner+span*.5),
                        hall_z+tz*side*(inner+span*.5),elevation+hall_height+.06,
                        heading,span,hall_width+.7,.25,canopy_color,rail_station_visual_code,
                        rail_station_painted_metal_surface << road_render_surface_shift);
                }
                (void)wing;
            } else oriented_prism(mesh, hall_x, hall_z, elevation + hall_height + 0.06,
                heading, hall_length + .8, hall_width + .3, .25,
                canopy_color, rail_station_visual_code,
                rail_station_painted_metal_surface << road_render_surface_shift);
            // Both the street and platform façades receive separate occupied
            // bays. A single long emissive prism looked like a roof light from
            // above, while the former one-sided glazing left the camera-facing
            // platform elevation completely dark.
            const std::uint32_t facade_bay_count = central_station ? 8U : 3U;
            const double facade_span = hall_length * (central_station ? 0.92 : 0.72);
            const double facade_pitch = facade_span /
                static_cast<double>(facade_bay_count);
            const double facade_bay_length = facade_pitch * (central_station ? 0.90 : 0.68);
            for (const double face_side : {-1.0, 1.0}) {
                for (std::uint32_t bay = 0U; bay < facade_bay_count; ++bay) {
                    const double along = -facade_span * 0.5 + facade_pitch *
                        (static_cast<double>(bay) + 0.5);
                    const bool above_entrance = central_station && face_side > 0.0 &&
                        std::abs(along) - facade_bay_length * 0.5 < 3.2;
                    const double glass_bottom = above_entrance ? 3.23 : 0.40;
                    const auto glass=[&](double first,double last,double low,double high) {
                        if(last<=first || high<=low)return;
                        oriented_prism(mesh,hall_x+tx*(first+last)*.5+nx*hall_side*face_side*(hall_width*.5+.04),
                            hall_z+tz*(first+last)*.5+nz*hall_side*face_side*(hall_width*.5+.04),
                            elevation+low,heading,last-first,.10,high-low,glass_color,rail_station_visual_code,
                            rail_station_glazing_light_surface<<road_render_surface_shift);
                    };
                    const double first=along-facade_bay_length*.5,last=along+facade_bay_length*.5;
                    const double high=hall_height*.79+.40;
                    if(central_walking&&face_side<0&&first<2.3&&last>-2.3) {
                        glass(first,last,glass_bottom,std::min(high,5.50));
                        glass(first,std::min(last,-2.3),5.50,high);
                        glass(std::max(first,2.3),last,5.50,high);
                    } else glass(first,last,glass_bottom,high);
                }
                if (central_station) {
                    for (double level : {0.42, 2.85, hall_height * 0.84}) {
                        if (face_side > 0.0 && level < 3.15) continue;
                        const auto rail_span=[&](double a,double b) {
                            oriented_prism(mesh,hall_x+tx*(a+b)*.5+nx*hall_side*face_side*(hall_width*.5+.11),
                                hall_z+tz*(a+b)*.5+nz*hall_side*face_side*(hall_width*.5+.11),
                                elevation+level,heading,b-a,.13,.13,support_color,rail_station_visual_code);
                        };
                        if(central_walking&&face_side<0&&level>5.50) {
                            rail_span(-facade_span*.5,-2.3);rail_span(2.3,facade_span*.5);
                        } else rail_span(-facade_span*.5,facade_span*.5);
                    }
                }
            }
            const double sign_projection=central_station || !modern_platform ? .12 : .06;
            const double sign_face_x = hall_x + nx * hall_side *
                (hall_width * .5 + sign_projection);
            const double sign_face_z = hall_z + nz * hall_side *
                (hall_width * .5 + sign_projection);
            oriented_prism(mesh, sign_face_x, sign_face_z,
                elevation + hall_height * (central_station ? 0.57 : 0.62),
                heading, central_station ? 8.2 * station_civic_scale : 3.2,
                central_station ? 0.22 : 0.16,
                central_station ? 1.10 : 0.82,
                sign_color, rail_station_visual_code,
                rail_station_sign_light_surface << road_render_surface_shift);

            if (lod == CorridorRenderLod::Near) {
                const float station_ink[]{.97F,.98F,.95F,1.F};
                rail_name_text(mesh,station_name_label(station.name),
                    sign_face_x+nx*hall_side*(central_station?.14:.085),
                    sign_face_z+nz*hall_side*(central_station?.14:.085),
                    elevation+hall_height*(central_station?.57:.62)+.18,
                    heading+(hall_side>0?std::numbers::pi:0.0),
                    central_station?7.8*station_civic_scale:2.9,.58,station_ink,
                    rail_station_visual_code,rail_station_sign_light_surface,.025);
            }

            if (central_station) {
                // Wrap the tall glazing around the end walls too: these are
                // the most visible elevations from the railway/Steam camera.
                for (double end : {-1.0, 1.0}) {
                    for (double lateral : {-2.25, 0.0, 2.25}) {
                        oriented_prism(mesh,
                            hall_x + tx * end * (hall_length * 0.5 + 0.05) + nx * lateral,
                            hall_z + tz * end * (hall_length * 0.5 + 0.05) + nz * lateral,
                            elevation + 0.45, heading, 0.10, 2.02, hall_height * 0.78,
                            glass_color, rail_station_visual_code,
                            rail_station_glazing_light_surface << road_render_surface_shift);
                    }
                    oriented_prism(mesh,
                        hall_x + tx * end * (hall_length * 0.5 + 0.12),
                        hall_z + tz * end * (hall_length * 0.5 + 0.12),
                        elevation + 2.85, heading, 0.12, 6.60, 0.14,
                        support_color, rail_station_visual_code);
                }
                // One continuous blue entrance frame survives the store-image
                // downsample and gives the civic building a front. The old
                // 4.8 m sign was technically present but read as another dark
                // window among the surrounding towers.
                for (const double along :
                        {-4.0 * station_civic_scale,
                          4.0 * station_civic_scale}) {
                    oriented_prism(mesh,
                        sign_face_x + tx * along,
                        sign_face_z + tz * along,
                        elevation + 0.72, heading,
                        0.22, 0.22, hall_height * 0.47,
                        support_color, rail_station_visual_code, 0U);
                }


                // The street entrance stays open; no opaque "door glass"
                // covers the sightline to the three ticket-gate lanes.

                const auto batch_central_end=mesh.vertices.size();
                batch_rail_central::apply(mesh,batch_central_first,batch_central_end,station,heading,elevation,lod);

                // Keep the over-track bridge subordinate to the street hall.
                // A taller warm hall, a compact roof core, and a skylight make
                // the four parts legible from the product camera instead of
                // merging into one low grey cross over the rails.
                // Clear the 5.05 m contact wires. The former solid bridge
                // intersected them at 3.80 m and did not reach the hall.
                constexpr double bridge_floor = 5.50;
                const double bridge_span=2.0*(std::hypot(hall_x-station.x,hall_z-station.z)-
                    hall_width*.5+.20);
                const unsigned bridge_bays=static_cast<unsigned>(std::ceil(bridge_span/2.0));
                const double bridge_pitch=bridge_span/bridge_bays;
                // Real shaft voids. Both side aisles remain continuous; upper
                // landing doors close the void until lift motion is implemented.
                const auto bridge_part=[&](double u,double v,double y,double length,
                    double width,double height,const float* color,unsigned surface=0U) {
                    oriented_prism(mesh,station.x+tx*u+nx*v,station.z+tz*u+nz*v,
                        elevation+y,heading,length,width,height,color,rail_station_visual_code,
                        surface<<road_render_surface_shift);
                };
                if(central_walking) {
                for(double u:{-1.55,1.55})bridge_part(u,0,bridge_floor,1.50,bridge_span,.24,hall_color);
                double slab_begin=-bridge_span*.5;
                for(unsigned platform=0;platform<platform_count;++platform) {
                    const double v=rail::rail_station_platform_offset(station.layout,platform,platform_count);
                    bridge_part(0,(slab_begin+v-.70)*.5,bridge_floor,1.60,v-.70-slab_begin,.24,hall_color);
                    slab_begin=v+.70;
                }
                bridge_part(0,(slab_begin+bridge_span*.5)*.5,bridge_floor,1.60,bridge_span*.5-slab_begin,.24,hall_color);
                bridge_part(0,0,8.02,5.,bridge_span+.5,.20,canopy_color);
                // Clip glass AND rails to the same full-height stair portals.
                const auto wall_spans=[&](double side,double first,double last,const auto& emit) {
                    double cursor=first;
                    if(side<0)for(unsigned platform=0;platform<platform_count;++platform) {
                        const double v=rail::rail_station_platform_offset(station.layout,platform,platform_count);
                        if(v+.80<=cursor||v-.80>=last)continue;
                        if(v-.80>cursor)emit(cursor,std::min(last,v-.80));
                        cursor=std::max(cursor,v+.80);
                    }
                    if(last>cursor)emit(cursor,last);
                };
                for(double side:{-1.,1.}) {
                    for(unsigned bay=0;bay<bridge_bays;++bay) {
                        const double v=-bridge_span*.5+(bay+.5)*bridge_pitch;
                        wall_spans(side,v-(bridge_pitch-.15)*.5,v+(bridge_pitch-.15)*.5,[&](double a,double b) {
                            bridge_part(side*2.28,(a+b)*.5,5.92,.08,b-a,1.93,glass_color,rail_station_glazing_light_surface);
                        });
                    }
                    for(unsigned post=0;post<=bridge_bays;++post) {
                        const double v=-bridge_span*.5+post*bridge_pitch;
                        wall_spans(side,v-.06,v+.06,[&](double a,double b) {
                            bridge_part(side*2.30,(a+b)*.5,5.74,.15,b-a,2.28,hall_color);
                        });
                    }
                    for(double y:{5.77,7.12})wall_spans(side,-bridge_span*.5,bridge_span*.5,[&](double a,double b) {
                        bridge_part(side*2.34,(a+b)*.5,y,.10,b-a,.12,support_color);
                    });
                }
                if(station.layout==rail::RailStationLayout::CentralTenCar) {
                    // Opposite stair arrives at a paid threshold, with closed
                    // returns to both bridge walls and a real 1.24 m IC lane.
                    for(double u:{-.8,.8}) {
                        bridge_part(u,-11.5,5.74,.36,1.2,.84,support_color);
                        bridge_part(u,-11.5,6.58,.39,1.24,.09,canopy_color);
                        bridge_part(u,-12.0,6.68,.19,.24,.035,sign_color,rail_station_sign_light_surface);
                    }
                    for(double u:{-1.65,1.65})bridge_part(u,-11.5,5.74,1.30,.10,1.15,support_color);
                    // Close exposed shoulders beside the narrower outside stair.
                    for(double u:{-1.65,1.65})bridge_part(u,-bridge_span*.5,5.74,1.30,.10,1.15,support_color);
                    if(lod==CorridorRenderLod::Near)for(double u:{-.8,.8})station_equipment_text(mesh,"IC",
                        station.x+tx*u+nx*(-12.14),station.z+tz*u+nz*(-12.14),elevation+6.20,heading,.025);
                }

                } else {
                oriented_prism(mesh, station.x, station.z, elevation + bridge_floor, heading,
                    4.6, bridge_span, 0.24, hall_color, rail_station_visual_code);
                oriented_prism(mesh, station.x, station.z, elevation + 8.02, heading,
                    5.0, bridge_span + 0.5, 0.20, canopy_color, rail_station_visual_code);
                for (double side : {-1.0, 1.0}) {
                    for (unsigned bay = 0; bay < bridge_bays; ++bay) {
                        const double lateral = -bridge_span*.5+(bay+.5)*bridge_pitch;
                        oriented_prism(mesh, station.x + tx * side * 2.28 + nx * lateral,
                            station.z + tz * side * 2.28 + nz * lateral,
                            elevation + 5.92, heading, 0.08, bridge_pitch-.15, 1.93,
                            glass_color, rail_station_visual_code,
                            rail_station_glazing_light_surface << road_render_surface_shift);
                    }
                    for (unsigned post = 0; post <= bridge_bays; ++post) {
                        const double lateral = -bridge_span*.5+post*bridge_pitch;
                        oriented_prism(mesh, station.x + tx * side * 2.30 + nx * lateral,
                            station.z + tz * side * 2.30 + nz * lateral,
                            elevation + 5.74, heading, 0.15, 0.12, 2.28,
                            hall_color, rail_station_visual_code);
                    }
                    for (double level : {5.77, 7.12}) {
                        oriented_prism(mesh, station.x + tx * side * 2.34,
                            station.z + tz * side * 2.34, elevation + level,
                            heading, 0.10, bridge_span, 0.12,
                            support_color, rail_station_visual_code);
                    }
                }

                }

                const double core_roof_height=central_walking?std::max(hall_height,8.02):hall_height;
                const double core_along = -5.8 * station_civic_scale;
                const double core_x = hall_x + tx * core_along;
                const double core_z = hall_z + tz * core_along;
                oriented_prism(mesh, core_x, core_z, elevation + core_roof_height + 0.32,
                    heading, 4.8 * station_civic_scale,
                    5.0 * station_civic_scale, 2.75, hall_color,
                    rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, core_x, core_z, elevation + core_roof_height + 3.07,
                    heading, 5.25 * station_civic_scale,
                    5.45 * station_civic_scale, 0.28, canopy_color,
                    rail_station_visual_code, 0U);
                for (double end : {-1.0, 1.0}) {
                    for (double lateral : {-1.15, 1.15}) {
                        oriented_prism(mesh,
                            core_x + tx * end * (2.4 * station_civic_scale + 0.05) + nx * lateral,
                            core_z + tz * end * (2.4 * station_civic_scale + 0.05) + nz * lateral,
                            elevation + core_roof_height + 0.80, heading,
                            0.10, 1.94, 1.82, glass_color, rail_station_visual_code,
                            rail_station_glazing_light_surface << road_render_surface_shift);
                    }
                }
                oriented_prism(mesh,
                    core_x + nx * hall_side * 2.54,
                    core_z + nz * hall_side * 2.54,
                    elevation + core_roof_height + 0.92, heading,
                    3.0, 0.12, 1.25, glass_color,
                    rail_station_visual_code,
                    rail_station_glazing_light_surface << road_render_surface_shift);
                // A projecting civic clock replaces the anonymous roof box.
                // A bounded set of geometry strokes needs no font/texture load.
                const double clock_lateral = hall_side * (2.5 * station_civic_scale + 0.10);
                const double clock_y = elevation + core_roof_height + 1.65;
                const float clock_face[] = {0.87F, 0.88F, 0.80F, 1.0F};
                oriented_prism(mesh, core_x + nx * clock_lateral,
                    core_z + nz * clock_lateral, clock_y - 0.85, heading,
                    1.80, 0.12, 1.80, clock_face, rail_station_visual_code);
                if (lod == CorridorRenderLod::Near) {
                    const double face = clock_lateral + hall_side * 0.09;
                    for (unsigned tick = 0; tick < 12; ++tick) {
                        const double angle = tick * std::numbers::pi_v<double> / 6.0;
                        const double along = std::sin(angle) * 0.66;
                        oriented_prism(mesh, core_x + nx * face + tx * along,
                            core_z + nz * face + tz * along,
                            clock_y + std::cos(angle) * 0.66, heading,
                            0.09, 0.025, 0.09, canopy_color, rail_station_visual_code);
                    }
                    oriented_prism(mesh, core_x + nx * face, core_z + nz * face,
                        clock_y, heading, 0.065, 0.03, 0.53, canopy_color, rail_station_visual_code);
                    oriented_prism(mesh, core_x + nx * face + tx * 0.19,
                        core_z + nz * face + tz * 0.19, clock_y,
                        heading, 0.42, 0.03, 0.065, canopy_color, rail_station_visual_code);
                }
                // Raised landing above the hall roof closes the upper part
                // of the footbridge portal. Without it the taller bridge
                // opened straight onto the old low roof/skylight.
                hall_floor_with_lift_opening(elevation+bridge_floor,.24,4.6);
                oriented_prism(mesh,hall_x,hall_z,elevation+8.02,heading,
                    5.0,hall_width+.5,.20,canopy_color,rail_station_visual_code,
                    rail_station_painted_metal_surface<<road_render_surface_shift);
                for(double end:{-1.,1.}) {
                    const double first=-hall_width*.5,last=central_walking&&end<0?2.65:hall_width*.5;
                    oriented_prism(mesh,hall_x+tx*end*2.30+nx*(first+last)*.5,hall_z+tz*end*2.30+nz*(first+last)*.5,
                        elevation+5.92,heading,.08,last-first,1.93,
                        glass_color,rail_station_visual_code,
                        rail_station_glazing_light_surface<<road_render_surface_shift);
                    for(double lateral:{-hall_width*.5,0.0,hall_width*.5})
                        oriented_prism(mesh,hall_x+tx*end*2.30+nx*lateral,
                            hall_z+tz*end*2.30+nz*lateral,elevation+5.74,
                            heading,.12,.12,2.28,hall_color,rail_station_visual_code);
                }

                if(central_walking)
                    oriented_prism(mesh,hall_x+nx*hall_width*.5,hall_z+nz*hall_width*.5,
                        elevation+5.74,heading,4.60,.08,1.10,support_color,rail_station_visual_code);

                // A shared ground-to-concourse lift completes the access
                // chain for civic corridor fixtures as well as four-track hubs.
                // Open front frames expose both real landings; no solid wall
                // seals either doorway. The rear lobby pocket leaves the gate
                // lanes and two upper-gallery side aisles unobstructed.
                const auto lift_first=mesh.vertices.size();
                const double lift_front=-.80;
                const auto lift_part=[&](double u,double v,double y,double length,
                    double width,double height,const float* color,std::uint32_t surface=rail_station_painted_metal_surface) {
                    oriented_prism(mesh,hall_x+tx*u+nx*v,hall_z+tz*u+nz*v,elevation+y,
                        heading,length,width,height,color,rail_station_visual_code,
                        surface<<road_render_surface_shift);
                };
                for(double side:{-1.,1.}) {
                    lift_part(side*.95,-1.90,.17,.10,2.20,7.85,support_color);
                    lift_part(side*.90,lift_front,.17,.20,.10,7.85,support_color);
                }
                lift_part(0,-3.0,.17,1.80,.10,7.85,glass_color,
                    rail_station_glazing_light_surface);
                lift_part(0,lift_front,2.35,1.60,.10,3.39,support_color);
                lift_part(0,lift_front,7.90,1.60,.10,.12,support_color);
                if(central_walking)for(double u:{-.40,.40})
                    lift_part(u,lift_front,5.74,.79,.04,2.15,glass_color,rail_station_glazing_light_surface);
                lift_part(0,-1.90,.17,1.80,2.10,.035,hall_color,
                    rail_station_tile_surface);
                for(double floor:{.17,5.74}) {
                    lift_part(.91,lift_front+.06,floor+.95,.10,.04,.24,sign_color,
                        rail_station_sign_light_surface);
                    lift_part(0,lift_front+.04,floor+2.05,1.20,.04,.12,canopy_color);
                    if(lod==CorridorRenderLod::Near)
                        station_equipment_text(mesh,"LIFT",hall_x+nx*(lift_front+.07),
                            hall_z+nz*(lift_front+.07),elevation+floor+2.07,
                            heading+std::numbers::pi_v<double>,.021);
                }
                for(auto v=lift_first;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material |= rail_station_access_marker;

                // Access cores must follow actual island/side platforms;
                // hardcoded +/-3.2 m puts columns in CentralTenCar tracks.
                const auto platform_access_first=mesh.vertices.size();
                for (unsigned platform = 0; platform < platform_count; ++platform) {
                    const double platform_offset = rail::rail_station_platform_offset(
                        station.layout, platform, platform_count);
                    if(central_walking) {
                    const auto lift=[&](double u,double v,double y,double length,double width,
                        double height,const float* color,unsigned surface=rail_station_painted_metal_surface) {
                        bridge_part(u,platform_offset+v,y,length,width,height,color,surface);
                    };
                    // Static cabin at platform height. Hollow shaft, a real
                    // lower doorway and closed upper landing safety doors.
                    for(double v:{-.65,.65})lift(0,v,boarding,1.55,.10,7.95-boarding,glass_color,rail_station_glazing_light_surface);
                    lift(-.735,0,boarding,.08,1.30,7.95-boarding,support_color);
                    for(double v:{-.60,.60})lift(.735,v,boarding,.08,.12,7.95-boarding,support_color);
                    lift(.735,0,boarding+2.15,.08,1.08,5.74-boarding-2.15,support_color);
                    lift(.735,0,7.89,.08,1.08,.10,support_color);
                    lift(0,0,boarding-.035,1.40,1.20,.035,hall_color,rail_station_tile_surface);
                    for(double v:{-.265,.265})lift(.745,v,5.74,.04,.52,2.15,glass_color,rail_station_glazing_light_surface);
                    lift(.772,0,5.74,.012,.025,2.15,support_color);
                    for(double y:{boarding,5.74}) {
                        lift(.79,.63,y+.95,.03,.12,.20,sign_color,rail_station_sign_light_surface);
                        lift(.78,0,y+2.15,.04,1.18,.12,canopy_color);
                    }
                    } else {
                    oriented_prism(mesh,
                        station.x + nx * platform_offset,
                        station.z + nz * platform_offset,
                        elevation + boarding, heading, 1.55, 1.35, 5.74-boarding,
                        support_color, rail_station_visual_code);
                    oriented_prism(mesh,
                        station.x + nx * platform_offset + tx * 0.79,
                        station.z + nz * platform_offset + tz * 0.79,
                        elevation + boarding+.25, heading, 0.07, 1.14, 5.30-boarding,
                        glass_color, rail_station_visual_code,
                        rail_station_glazing_light_surface << road_render_surface_shift);
                    }
                    const RailPathSample stair_start{
                        station.x + nx * platform_offset - tx * 8.82,
                        station.z + nz * platform_offset - tz * 8.82, elevation + boarding-.14};
                    const RailPathSample stair_end{
                        station.x + nx * platform_offset - tx * 2.20,
                        station.z + nz * platform_offset - tz * 2.20, elevation + 5.60};
                    // Continuous thin stair slab, parapets and handrails also
                    // remain in medium LOD; only individual treads disappear.
                    offset_prism(mesh, stair_start, stair_end, 0.0, central_walking?.80:.57, 0.0, 0.14,
                        hall_color, rail_station_visual_code);
                    for (double side : {-1.0, 1.0}) {
                        offset_prism(mesh, stair_start, stair_end, side * (central_walking?.85:.60), 0.045,
                            0.15, 0.72, support_color, rail_station_visual_code);
                        offset_prism(mesh, stair_start, stair_end, side * (central_walking?.85:.60), 0.055,
                            0.88, 0.06, hall_color, rail_station_visual_code);
                    }
                    // A rising roof shelters the access flight without
                    // intersecting stairs or the lower platform canopies.
                    const RailPathSample roof_start{stair_start.x, stair_start.z, platform_elevation + 3.35};
                    const RailPathSample roof_end{stair_end.x, stair_end.z, elevation + (central_walking?8.42:8.02)};
                    offset_prism(mesh, roof_start, roof_end, 0.0, central_walking?1.08:.83, 0.0, 0.16,
                        canopy_color, rail_station_visual_code);
                    for (double fraction : {0.02, 0.52}) {
                        for (double side : {-1.0, 1.0}) {
                            const double base_y = stair_start.elevation +
                                (stair_end.elevation - stair_start.elevation) * fraction;
                            const double roof_y = roof_start.elevation +
                                (roof_end.elevation - roof_start.elevation) * fraction;
                            oriented_prism(mesh,
                                stair_start.x + (stair_end.x - stair_start.x) * fraction + nx * side * (central_walking?.98:.73),
                                stair_start.z + (stair_end.z - stair_start.z) * fraction + nz * side * (central_walking?.98:.73),
                                base_y, heading, 0.09, 0.09, roof_y - base_y,
                                support_color, rail_station_visual_code);
                        }
                    }
                    if (lod == CorridorRenderLod::Near || (central_walking && lod==CorridorRenderLod::Medium)) {
                        // Compressed-scale flight, within the platform slab.
                        for (unsigned step = 0; step < 26; ++step) {
                            constexpr double tread=6.62/26.0;
                            const double along = -8.82+(step+.5)*tread;
                            const double top=boarding+(5.74-boarding)*(step+1)/26.0;
                            oriented_prism(mesh,
                                station.x + nx * platform_offset + tx * along,
                                station.z + nz * platform_offset + tz * along,
                                elevation + top-.09,
                                heading, tread, central_walking?1.60:1.10, .09, hall_color,
                                rail_station_visual_code,
                                rail_station_concrete_surface << road_render_surface_shift);
                            const double rise=(5.74-boarding)/26.0;
                            oriented_prism(mesh,
                                station.x + nx * platform_offset + tx * (along-tread*.5+.0175),
                                station.z + nz * platform_offset + tz * (along-tread*.5+.0175),
                                elevation + top-rise,heading,.035,central_walking?1.60:1.10,rise-.09,hall_color,
                                rail_station_visual_code,
                                rail_station_concrete_surface << road_render_surface_shift);
                            const float rubber[]{.16F,.18F,.17F,1};
                            oriented_prism(mesh,
                                station.x + nx * platform_offset + tx * (along-tread*.5+.042),
                                station.z + nz * platform_offset + tz * (along-tread*.5+.042),
                                elevation + top+.002,heading,.052,central_walking?1.50:1.02,.004,rubber,
                                rail_station_visual_code,
                                rail_station_painted_metal_surface << road_render_surface_shift);
                        }
                    }
                }

                for(auto v=platform_access_first;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material |= rail_station_access_marker;

                // The street side receives an actual forecourt. Sparse taxis
                // and a covered waiting edge provide a civic destination cue
                // while keeping the platform/track topology authoritative.
                const double plaza_length = central_layout.street_plaza.width;
                const double plaza_width = central_layout.street_plaza.depth;
                const double plaza_x = central_layout.street_plaza.center_x;
                const double plaza_z = central_layout.street_plaza.center_z;
                const double plaza_elevation = civil_surface_elevation(
                    central_layout.street_plaza);
                oriented_prism(mesh, plaza_x, plaza_z, plaza_elevation,
                    heading, plaza_length, plaza_width, 0.055, plaza_color,
                    rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                tag_recent_prism_light_coordinates(mesh, plaza_length,
                    plaza_width * 0.5);
                // A broad cross-axis pedestrian spine makes the square read as
                // public realm rather than another road slab.  It runs from the
                // station entrance toward the street along the true hall normal;
                // the narrow tactile strip reinforces that direction at both
                // close and store-thumbnail scales.
                constexpr double quarter_turn = 1.5707963267948966;
                oriented_prism(mesh, plaza_x, plaza_z,
                    plaza_elevation + 0.058, heading + quarter_turn,
                    plaza_width * 0.86, 3.35, 0.020, plaza_walk_color,
                    rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, plaza_x, plaza_z,
                    plaza_elevation + 0.081, heading + quarter_turn,
                    plaza_width * 0.80, 0.26, 0.014, plaza_tactile_color,
                    rail_station_visual_code,
                    rail_station_tactile_dot_surface << road_render_surface_shift);

                // The entrance canopy overlaps the hall edge and the square,
                // Side pockets form a waiting edge; the 3.35 m central walking
                // spine stays unobstructed. All fittings fit the owned plaza.
                const auto civic_first = mesh.vertices.size();
                const float civic_paver[]{.36F,.39F,.38F,1.0F};
                const float civic_seat[]{.32F,.23F,.15F,1.0F};
                const float civic_map[]{.70F,.75F,.70F,1.0F};
                for (double side : {-1.0,1.0}) {
                    const double ax = plaza_x + tx * side * 5.0;
                    const double az = plaza_z + tz * side * 5.0;
                    oriented_prism(mesh, ax, az, plaza_elevation+.057,heading,
                        3.6,5.8,.016,civic_paver,rail_station_visual_code,
                        rail_station_tile_surface << road_render_surface_shift);
                    // Bench faces the approach, beside rather than across it.
                    oriented_prism(mesh, ax-nx*2.15,az-nz*2.15,plaza_elevation+.43,
                        heading,2.5,.46,.10,civic_seat,rail_station_visual_code);
                    oriented_prism(mesh, ax-nx*2.36,az-nz*2.36,plaza_elevation+.53,
                        heading,2.5,.08,.38,civic_seat,rail_station_visual_code);
                    for (double leg : {-.92,.92})
                        oriented_prism(mesh,ax+tx*leg-nx*2.15,az+tz*leg-nz*2.15,
                            plaza_elevation+.07,heading,.10,.38,.36,support_color,
                            rail_station_visual_code);
                    if (lod == CorridorRenderLod::Near) {
                        // Area map on the outer edge, separate from bench/path.
                        const double mx=ax+tx*side*1.25, mz=az+tz*side*1.25;
                        oriented_prism(mesh,mx,mz,plaza_elevation+.06,heading,
                            .10,.12,1.92,support_color,rail_station_visual_code);
                        oriented_prism(mesh,mx,mz,plaza_elevation+1.12,heading,
                            .95,.12,.82,support_color,rail_station_visual_code);
                        oriented_prism(mesh,mx+nx*.071,mz+nz*.071,plaza_elevation+1.19,
                            heading,.82,.018,.65,civic_map,rail_station_visual_code);
                        for (double row : {0.0,.17,.34})
                            oriented_prism(mesh,mx+nx*.087,mz+nz*.087,
                                plaza_elevation+1.29+row,heading,.66,.012,.026,
                                support_color,rail_station_visual_code);
                    }
                }
                for (std::size_t v=civic_first;v<mesh.vertices.size();++v)
                    mesh.vertices[v].asset_material |= rail_station_civic_detail_marker;
                // An occupied mobility pocket beside the plaza, clear of both
                // the tactile spine and the bench/map pockets.
                append_station_cycle_pocket(mesh,plaza_x+tx*6.8+nx*5.3,
                    plaza_z+tz*6.8+nz*5.3,plaza_elevation,heading,lod);

                // The entrance canopy overlaps the hall edge and the square,
                // visually joining station and street without inventing a
                // second road or a topology-free pedestrian bridge.
                const double entrance_x = central_layout.entrance_canopy.center_x;
                const double entrance_z = central_layout.entrance_canopy.center_z;
                oriented_prism(mesh, entrance_x, entrance_z,
                    elevation + 3.15, heading,
                    central_layout.entrance_canopy.width,
                    central_layout.entrance_canopy.depth, 0.20,
                    canopy_color, rail_station_visual_code, 0U);
                for (const double along : {-2.65, 0.0, 2.65}) {
                    oriented_prism(mesh, entrance_x + tx * along,
                        entrance_z + tz * along, elevation + 3.05, heading,
                        0.72, central_layout.entrance_canopy.depth * 0.34, 0.05,
                        warm_light_color, rail_station_visual_code,
                        rail_station_warm_light_surface << road_render_surface_shift);
                }
                for (const double along : {-3.75, 3.75}) {
                    oriented_prism(mesh, entrance_x + tx * along,
                        entrance_z + tz * along, elevation + 0.12,
                        heading, 0.15, 0.15, 3.03, support_color,
                        rail_station_visual_code, 0U);
                }
                append_station_entrance_equipment(mesh,
                    hall_x+nx*hall_side*(hall_width*.5+.02),
                    hall_z+nz*hall_side*(hall_width*.5+.02),elevation,
                    heading+(hall_side<0?std::numbers::pi_v<double>:0.),6.4,true,
                    central_layout.entrance_canopy.width,central_layout.entrance_canopy.depth,
                    1.33,lod);
                // Vehicle activity belongs to the road-connected lay-by in
                // the adjacent StationFront parcel. Keeping cars here put
                // them across the only pedestrian axis between that street
                // and the entrance canopy.
                for (const double along :
                        {-8.0 * station_civic_scale,
                          8.0 * station_civic_scale}) {
                    oriented_prism(mesh, plaza_x + tx * along,
                        plaza_z + tz * along, plaza_elevation + 0.065,
                        heading, 3.1, 1.55, 0.28, planter_color,
                        rail_station_visual_code, 0U);
                }
                const double shelter_normal = hall_side * 4.10;
                const double shelter_x = plaza_x + nx * shelter_normal;
                const double shelter_z = plaza_z + nz * shelter_normal;
                oriented_prism(mesh, shelter_x, shelter_z,
                    plaza_elevation + 2.395, heading, 8.2, 1.45, 0.18,
                    canopy_color, rail_station_visual_code, 0U);
                for (const double along : {-3.35, 3.35}) {
                    oriented_prism(mesh, shelter_x + tx * along,
                        shelter_z + tz * along, plaza_elevation + 0.065,
                        heading, 0.14, 0.14, 2.33, support_color,
                        rail_station_visual_code, 0U);
                }

                // The concourse exit on the opposite side is one station-owned
                // landing with one heading. Previously two landscape parcels
                // each paved a rotated half, exposing a diagonal fan seam and
                // making the paving look like it ran into the avenue.
                const auto& landing = central_layout.opposite_landing;
                const double landing_elevation =
                    civil_surface_elevation(landing);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation, heading,
                    landing.width, landing.depth, 0.055, plaza_color,
                    rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation + 0.058, heading + quarter_turn,
                    landing.depth * 0.84, 3.05, 0.020,
                    plaza_walk_color, rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation + 0.081, heading + quarter_turn,
                    landing.depth * 0.78, 0.26, 0.014,
                    plaza_tactile_color, rail_station_visual_code,
                    rail_station_tactile_dot_surface <<
                        road_render_surface_shift);
                if (station.layout==rail::RailStationLayout::CentralTenCar) {
                    const auto first=mesh.vertices.size();
                    const double near=-bridge_span*.5;
                    const double far=-std::hypot(landing.center_x-station.x,
                        landing.center_z-station.z)-landing.depth*.5+.65;
                    const double ground_top=landing_elevation-elevation+.055;
                    constexpr unsigned steps=32;
                    const double run=(near-far)/steps;
                    for(unsigned step=0;step<steps;++step) {
                        const double v=far+(step+.5)*run;
                        const double top=ground_top+(5.74-ground_top)*(step+1)/steps;
                        oriented_prism(mesh,station.x+nx*v,station.z+nz*v,
                            elevation+ground_top,heading,1.8,run,top-ground_top,
                            hall_color,rail_station_visual_code,
                            rail_station_concrete_surface<<road_render_surface_shift);
                    }
                    const RailPathSample bottom{station.x+nx*far,station.z+nz*far,
                        elevation+ground_top};
                    const RailPathSample top{station.x+nx*near,station.z+nz*near,elevation+5.74};
                    for(double side:{-1.,1.})
                        offset_prism(mesh,bottom,top,side*.96,.035,.90,.065,support_color,
                            rail_station_visual_code,0U,
                            rail_station_painted_metal_surface<<road_render_surface_shift);
                    for(auto v=first;v<mesh.vertices.size();++v)
                        mesh.vertices[v].asset_material |= rail_station_access_marker;
                }
                for (const double along : {-5.15, 5.15}) {
                    oriented_prism(mesh,
                        landing.center_x + tx * along,
                        landing.center_z + tz * along,
                        landing_elevation + 0.065, heading,
                        2.6, 1.25, 0.28, planter_color,
                        rail_station_visual_code, 0U);
                }
            }
            } // Existing non-Local/civic hall vocabulary.
        }
        // Each of the two station tracks owns a visible boarding target. The
        // neutral cyan rings make a bare station legible; service planning
        // draws its own route-coloured rings above them.
        const float stop_outer[] = {0.08F, 0.20F, 0.24F, 1.0F};
        const float stop_inner[] = {0.22F, 0.86F, 0.96F, 1.0F};
        for (std::uint32_t track = 0U; track < layout_spec.tracks; ++track) {
            const double track_offset = rail::rail_station_track_offset(
                station.layout, track);
            const double x = station.x + nx * track_offset;
            const double z = station.z + nz * track_offset;
            stop_marker(mesh, x, z, elevation, 0.52, stop_outer, rail_station_visual_code, 0.145);
            stop_marker(mesh, x, z, elevation, 0.30, stop_inner, rail_station_visual_code, 0.155);
        }
        // Presentation-only atlas boards. Add after all civil/photo tagging so
        // the authored=254 stream and sign-only HDR metadata remain intact.
        // These identities remain present in every corridor LOD.
        if (station.elevation_mode != rail::RailElevationMode::Underground) {
            using assets::procgen::NightSignKind;
            using assets::procgen::NightSignPanel;
            const auto pick_cell=[&](NightSignKind kind, std::uint64_t salt) {
                std::uint32_t first=0,count=0;
                for(std::uint32_t i=0;i<std::size(assets::procgen::night_sign_cells);++i)
                    if(assets::procgen::night_sign_cells[i].kind==static_cast<std::uint32_t>(kind)) {
                        if(count++==0)first=i;
                    }
                return first+static_cast<std::uint32_t>((station.id*0x9e3779b9ULL+salt)%std::max(1U,count));
            };
            const auto board=[&](const NightSignPanel& panel,double cx,double cz) {
                (void)append_night_sign_panel(mesh,panel,cx,cz,heading,static_cast<float>(elevation),
                    24'000'000U,72'000'000U);
            };
            const float offset=static_cast<float>(rail::rail_station_platform_offset(station.layout,0U,platform_count));
            const float roof_side=static_cast<float>(rail::rail_station_platform_half_width(station.layout)*.86);
            const float roof_y=static_cast<float>(rail::rail_station_boarding_surface_height(station.layout)-.08+3.35);
            const float name_width=rail::rail_station_has_civic_concourse(station)?10.F:6.F;
            // Bottom sits on the canopy fascia; two sides face both streets.
            for(const float side:{-1.F,1.F}) board({NightSignKind::Station,
                {-static_cast<float>(layout_spec.platform_length)*.22F,
                 roof_y+.18F+name_width*.125F,offset+side*(roof_side+.15F)},
                {side,0},name_width,name_width*.25F,pick_cell(NightSignKind::Station,0),false},station.x,station.z);
            if(rail::rail_station_has_civic_concourse(station)) {
                const auto site=rail::rail_station_site_layout(station,heading);
                const float hall_height=static_cast<float>(6.2*std::sqrt(rail::rail_station_civic_scale(station.passenger_capacity)));
                const float screen_width=std::min({20.F,static_cast<float>(site.hall.width)*.42F,(hall_height-1.F)*16.F/9.F});
                if(screen_width>=8.F) for(const float side:{-1.F,1.F}) {
                    board({NightSignKind::Billboard,{static_cast<float>(site.hall.width)*.26F,
                        hall_height*.52F,side*(static_cast<float>(site.hall.depth)*.5F+.25F)},
                        {side,0},screen_width,screen_width*9.F/16.F,
                        pick_cell(NightSignKind::Billboard,side>0?1U:2U),false},site.hall.center_x,site.hall.center_z);
                }
            }
        }
        fill_building_surface_images(mesh,surface_concrete,selection_vertex_begin,true);
        if (object_ranges) object_ranges->push_back({RailObjectKind::Station,station.id,
            selection_vertex_begin,mesh.vertices.size()-selection_vertex_begin,
            selection_index_begin,mesh.indices.size()-selection_index_begin});
    }
    for (const auto& depot : network.depots()) {
        if (!depot_in_bounds(depot, render_bounds)) continue;
        const auto selection_vertex_begin=mesh.vertices.size();
        const auto selection_index_begin=mesh.indices.size();
        // A connection changes topology, never the placed facility transform.
        // The authored heading is persisted with the throat so attaching a
        // spur cannot make the already paid-for depot jump or rotate.
        const double heading = depot.heading_radians;
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        double elevation = depot.elevation;
        if (terrain != nullptr) {
            // A depot is one engineered level site. Sample its complete yard,
            // then place a visible retaining foundation below the high point.
            for (const double along : {-103.5, -77.5, -51.5, -25.5, 0.5}) {
                for (const double lateral : {-14.0, 0.0, 14.0}) {
                    elevation = std::max(elevation, static_cast<double>(
                        terrain->sample_render_height(depot.x + tx * along + nx * lateral,
                            depot.z + tz * along + nz * lateral)));
                }
            }
        }
        std::array<const rail::RailService*, 2U> parked_services{};
        std::size_t parked_count = 0U;
        for (const auto& service : network.services()) {
            // Active consists already have authoritative moving poses. Drawing
            // them here as parked stock duplicates the same train at the depot
            // and can look like a sideways service train stopped at a station.
            if (service.depot_id != depot.id || service.state != rail::RailOperatingState::Suspended ||
                service.car_count == 0U || service.car_count > 3U) continue;
            for (std::uint32_t set = 0U; set < service.assigned_trainsets && parked_count < parked_services.size(); ++set)
                parked_services[parked_count++] = &service;
            if (parked_count == parked_services.size()) break;
        }
        append_rail_depot_visual(mesh, depot, elevation, heading, std::span{parked_services}.first(parked_count));
        fill_building_surface_images(mesh,surface_concrete,selection_vertex_begin,true);
        if (object_ranges) object_ranges->push_back({RailObjectKind::Depot,depot.id,
            selection_vertex_begin,mesh.vertices.size()-selection_vertex_begin,
            selection_index_begin,mesh.indices.size()-selection_index_begin});
    }
    return mesh;
}



static std::uint64_t station_visual_person_id(std::uint64_t station,std::uint64_t category,std::uint64_t slot) noexcept {
    auto value=station ^ (category*0x9e3779b97f4a7c15ULL) ^ (slot*0xbf58476d1ce4e5b9ULL);
    value=(value^(value>>30U))*0xbf58476d1ce4e5b9ULL;
    value=(value^(value>>27U))*0x94d049bb133111ebULL;
    value^=value>>31U;return value ? value : 1U;
}

void append_rail_platform_exchange(RoadRenderMesh& mesh,const rail::RailNetwork& network,
    const rail::RailVehicleState& state,const rail::RailVehiclePose& car,double length,
    double duration,std::vector<IndividualVisualRange>* individuals) {
    const auto doors=rail::rail_door_state(network,state,car,duration);
    if(doors.opening<.98 || !std::isfinite(length) || length<5 || duration<8) return;
    const auto station=std::find_if(network.stations().begin(),network.stations().end(),
        [&](const auto& s){return s.id==state.dwelling_station_id;});
    if(station==network.stations().end() ||
        rail_station_passenger_visual_count(station->usage,station->waiting_passengers)==0) return;
    const double elapsed=duration-state.dwell_remaining_seconds;
    // One representative per door: alight first, board second. They disappear
    // into the door recess, never walk through closed leaves or over the track.
    for(unsigned door=0;door<4;++door) {
        const bool boarding=elapsed>duration*.5;
        if(boarding && !(station->waiting_passengers>0)) continue;
        if(!boarding && !(station->usage>0)) continue;
        const double begin=boarding?duration*.5+door*.25:1.4+door*.25;
        const double travel=std::clamp(duration*.20,1.2,3.0);
        const double t=(elapsed-begin)/travel;
        if(t<0 || t>=1) continue;
        const double away=boarding?1-t:t;
        const double along=rail::commuter_door_offsets_metres[door];
        if(std::abs(along)+.72>=length*.5-.28) continue;
        const double across=doors.side*(1.50+away*.92);
        const double x=car.x+std::cos(car.heading_radians)*along-std::sin(car.heading_radians)*across;
        const double z=car.z+std::sin(car.heading_radians)*along+std::cos(car.heading_radians)*across;
        const float jacket[]{.16F+door*.07F,.23F,.29F-door*.03F,1};
        const auto first=mesh.vertices.size();
        const auto first_index=mesh.indices.size();
        const bool level_boarding = !station->document_revision.bound() &&
            station->layout != rail::RailStationLayout::LegacyCompact;
        const double feet = level_boarding ? rail::rail_station_boarding_height :
            .13+(.52+rail::rail_train_contact_height)*std::max(0.0,1-away*4);
        append_station_commuter(mesh,x,z,car.elevation+feet,
            car.heading_radians+doors.side*(boarding?-1:1)*std::numbers::pi*.5,
            jacket,std::sin(t*travel*7)*.105);
        for(auto i=first;i<mesh.vertices.size();++i)
            mesh.vertices[i].asset_material|=rail_station_exchange_marker;
        if(individuals) individuals->push_back(make_individual_visual_range(mesh,
            station_visual_person_id(station->id,4U,
                (std::uint64_t(state.service_id)<<32U) ^ (std::uint64_t(state.trainset_index)<<8U) ^
                (std::uint64_t(boarding)<<7U) ^ door),3U,
            {static_cast<float>(x),static_cast<float>(car.elevation+feet),static_cast<float>(z)},first,first_index));
    }
}

RailVehicleRenderRig rail_vehicle_render_rig(const rail::RailNetwork& network,
    const rail::RailVehicleRuntime& runtime,std::size_t vehicle,double formation_offset,
    double car_length,RailTrainElevationResolver& elevations,double visual_offset,const RailCantProfile* profile,
    double rear_bogie,double front_bogie,double half_wheelbase) {
    RailVehicleRenderRig rig;
    if(vehicle>=runtime.poses().size())return rig;
    const auto& cant=profile?*profile:rail_cant_profile(network);
    const auto sample=[&](double offset) -> std::optional<RailVehicleRenderFrame> {
        auto pose=runtime.pose_at_formation_offset(network,vehicle,formation_offset+offset+visual_offset);
        if(!pose)return std::nullopt;
        RailVehicleRenderFrame f{pose->x,pose->z,elevations.formation_elevation(*pose),pose->heading_radians,0.,0.};
        const auto* e=cant.edge(pose->edge_id);
        if(e) {
            const double along=((pose->x-e->x)*e->dx+(pose->z-e->z)*e->dz)/(e->length*e->length);
            const double t=std::clamp(along,0.,1.);
            const double sign=std::cos(f.heading)*e->dx+std::sin(f.heading)*e->dz>=0.?1.:-1.;
            f.roll=sign*std::asin(cant.cross_level(pose->edge_id,t)/(2.*rail::rail_head_center_offset));
            const double lateral=(-(pose->x-e->x)*e->dz+(pose->z-e->z)*e->dx)/e->length;
            f.x=e->x+e->dx*along+std::lerp(e->start_normal[0],e->end_normal[0],t)*lateral;
            f.z=e->z+e->dz*along+std::lerp(e->start_normal[1],e->end_normal[1],t)*lateral;
        }
        return f;
    };
    const double bogie=std::min(6.35,car_length*.33);
    if (rear_bogie == 0.) rear_bogie = -bogie;
    if (front_bogie == 0.) front_bogie = bogie;
    const std::array<double,7> offsets{0.,rear_bogie,front_bogie,
        rear_bogie-half_wheelbase,rear_bogie+half_wheelbase,
        front_bogie-half_wheelbase,front_bogie+half_wheelbase};
    for(std::size_t i=0;i<offsets.size();++i) {
        const auto center=sample(offsets[i]);if(!center)return {};
        rig.frames[i]=*center;
        // Use a chord across each wheel instead of snapping yaw to the
        // current edge tangent at every small construction segment.
        const auto a=sample(offsets[i]-.75),b=sample(offsets[i]+.75);
        if(a&&b) {
            const auto span = std::hypot(b->x-a->x,b->z-a->z);
            if (span > 1e-5) rig.frames[i].heading = std::atan2(b->z-a->z,b->x-a->x);
            rig.frames[i].pitch=std::atan2(b->elevation-a->elevation,span);
        }
    }
    // The body spans the two real bogie centres; each bogie and wheelset has
    // its own frame on the route, so the body need not deform through a curve.
    for(const auto group: {std::array<std::size_t,3>{1,3,4},{2,5,6},{0,1,2}}) {
        auto& f=rig.frames[group[0]];const auto a=rig.frames[group[1]],b=rig.frames[group[2]];
        f.x=(a.x+b.x)*.5;f.z=(a.z+b.z)*.5;f.elevation=(a.elevation+b.elevation)*.5;
        f.heading=std::atan2(b.z-a.z,b.x-a.x);
        f.pitch=std::atan2(b.elevation-a.elevation,std::hypot(b.x-a.x,b.z-a.z));
        f.roll=(a.roll+b.roll)*.5;
    }
    rig.active=true;return rig;
}

#include "engine/graphics/mtpx_train_render.inc"

RoadRenderMesh build_rail_service_train_visuals(const rail::RailNetwork& network,
    const rail::RailVehicleRuntime& runtime, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, rail::RailServiceId authored_service,
    double fixed_tick_interpolation, const rail::StationPedestrianRuntime* pedestrians) {
    return build_rail_service_train_visuals(network, runtime, terrain,
        render_bounds, authored_service, 0U, ~0U, fixed_tick_interpolation, 0U, ~0U, pedestrians);
}

RoadRenderMesh build_rail_service_train_visuals(const rail::RailNetwork& network,
    const rail::RailVehicleRuntime& runtime, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, rail::RailServiceId authored_service,
    rail::RailServiceId hidden_service, std::uint32_t hidden_trainset,
    double fixed_tick_interpolation, rail::RailServiceId selected_service,
    std::uint32_t selected_trainset, const rail::StationPedestrianRuntime* pedestrians,
    RoadRenderMesh* selected_geometry, rail::RailServiceId hovered_service,
    std::uint32_t hovered_trainset, RoadRenderMesh* hovered_geometry,
    std::vector<IndividualVisualRange>* individuals, const RoadCamera* visual_camera,
    bool manage_stations) {
    RoadRenderMesh mesh;
    if (visual_camera) {
        const auto crowd_eye = visual_camera->eye_position();
        crowd_lod_eye = {true, crowd_eye[0], crowd_eye[1], crowd_eye[2]};
    } else crowd_lod_eye = {};
    // Managed stock stations must not fall back to fabricated old walkers or
    // door exchange when the real access graph is blocked or disconnected.
    const auto managed_station = [&](rail::RailStationId id) {
        if ((!pedestrians && !manage_stations) || id == 0U) return false;
        const auto found = std::find_if(network.stations().begin(), network.stations().end(),
            [&](const auto& station) { return station.id == id; });
        return found != network.stations().end() && (rail::rail_station_supports_modules(*found) ||
            (found->layout==rail::RailStationLayout::CentralTenCar && !found->document_revision.bound() && found->elevation_mode==rail::RailElevationMode::Surface));
    };
    const double interpolation = std::clamp(fixed_tick_interpolation, 0.0, 1.0);
    const auto states = runtime.states();
    const auto poses = runtime.poses();
    if (states.size() != poses.size()) return mesh;
    // Formation poses are expensive to resolve. A consist cannot reach the
    // visible rectangle when its reference pose is farther away than its full
    // length plus a generous curve/vehicle margin.
    const double train_reach = static_cast<double>(rail::default_rail_car_count) *
        rail::generic_commuter_car_length_metres + 32.0;
    const RoadRenderBounds expanded_train_bounds = render_bounds ? RoadRenderBounds{
        render_bounds->minimum_x - train_reach,
        render_bounds->minimum_y - train_reach,
        render_bounds->maximum_x + train_reach,
        render_bounds->maximum_y + train_reach} : RoadRenderBounds{};
    const auto train_may_be_visible = [&](const rail::RailVehiclePose& pose) {
        return render_bounds == nullptr ||
            point_in_bounds(pose.x, pose.z, &expanded_train_bounds);
    };
    // The runtime overlay used to grow all three arrays incrementally for every
    // detailed car, then discard them after the upload.  At metropolitan frame
    // rates that repeatedly copied tens of thousands of already-authored
    // vertices.  Reserve a conservative upper bound; this changes capacity
    // only, so vertex/index ordering and the rendered mesh remain identical.
    constexpr std::size_t detailed_car_vertex_reserve = 4096U;
    constexpr std::size_t detailed_car_index_reserve = 12288U;
    std::size_t reservable_vehicle_count = 0U;
    for (std::size_t vehicle = 0U; vehicle < poses.size(); ++vehicle) {
        const auto& pose = poses[vehicle];
        const auto status = states[vehicle].status;
        if (!pose.valid || !train_may_be_visible(pose) ||
            (status != rail::RailVehicleStatus::Running &&
                status != rail::RailVehicleStatus::Dwelling &&
                status != rail::RailVehicleStatus::SignalHeld) ||
            (pose.service_id == hidden_service &&
                pose.trainset_index == hidden_trainset)) continue;
        const auto service = std::find_if(
            network.services().begin(), network.services().end(),
            [&pose](const rail::RailService& candidate) {
                return candidate.id == pose.service_id;
            });
        if (service != network.services().end() &&
                service->state == rail::RailOperatingState::Active &&
                (authored_service == 0U || service->id != authored_service))
            ++reservable_vehicle_count;
    }
    const std::size_t maximum_car_count = reservable_vehicle_count <=
        std::numeric_limits<std::size_t>::max() / rail::default_rail_car_count ?
        reservable_vehicle_count * rail::default_rail_car_count : 0U;
    if (maximum_car_count != 0U &&
        maximum_car_count <= mesh.vertices.max_size() / detailed_car_vertex_reserve &&
        maximum_car_count <= mesh.indices.max_size() / detailed_car_index_reserve &&
        maximum_car_count <= mesh.structural_values.max_size() /
            detailed_car_vertex_reserve) {
        mesh.vertices.reserve(maximum_car_count * detailed_car_vertex_reserve);
        mesh.indices.reserve(maximum_car_count * detailed_car_index_reserve);
        mesh.structural_values.reserve(maximum_car_count * detailed_car_vertex_reserve);
    }
    CommuterCarTemplateCache car_templates;
    car_templates.candidates.reserve(maximum_commuter_car_templates);
    car_templates.entries.reserve(maximum_commuter_car_templates);
    RailTrainElevationResolver train_elevations(network, terrain, render_bounds);
    const RailCantProfile* train_cant = nullptr;
    for (std::size_t vehicle = 0U; vehicle < poses.size(); ++vehicle) {
        const auto& pose = poses[vehicle];
        const auto status = states[vehicle].status;
        if (!pose.valid || !train_may_be_visible(pose) ||
            (status != rail::RailVehicleStatus::Running &&
                status != rail::RailVehicleStatus::Dwelling &&
                status != rail::RailVehicleStatus::SignalHeld)) continue;
        if (pose.service_id == hidden_service &&
            pose.trainset_index == hidden_trainset) continue;
        const auto service = std::find_if(network.services().begin(), network.services().end(),
            [&pose](const rail::RailService& candidate) {
                return candidate.id == pose.service_id;
            });
        if (service == network.services().end() ||
            service->state != rail::RailOperatingState::Active ||
            (authored_service != 0U && service->id == authored_service)) continue;

        const bool use_mtpx = mtpx_meshes_ready && service->type != rail::RailServiceType::Freight &&
            rail::rail_vehicle_uses_mtpx_kit(service->vehicle_type);
        const double car_length = use_mtpx ? rail::mtpx_car_body_metres : rail::generic_commuter_car_length_metres;
        const double car_pitch = use_mtpx ? rail::mtpx_car_pitch_metres : car_length + rail::train_coupling_gap_metres;
        const double car_gap = car_pitch - car_length;
        const std::size_t visual_car_count = rail::mtpx_formation_cars(*service);
        const double formation_length = static_cast<double>(visual_car_count) * car_length +
            static_cast<double>(visual_car_count - 1U) * car_gap;
        const float color[] = {static_cast<float>(service->color_r),
            static_cast<float>(service->color_g), static_cast<float>(service->color_b), 1.0F};
        const double visual_dwell_seconds = runtime.visual_dwell_seconds(network, vehicle);
        const auto doors = rail::rail_door_state(
            network, states[vehicle], pose, visual_dwell_seconds);
        const double visual_offset = runtime.visual_interpolation_offset(vehicle, interpolation);
        const auto eye = visual_camera ? visual_camera->eye_position() : std::array<double, 3>{pose.x,pose.elevation,pose.z};
        const bool near = std::hypot(eye[0]-pose.x, eye[1]-pose.elevation, eye[2]-pose.z) < 205.;
        const bool reverse = !states[vehicle].travelling_forward;
        const double wheel_travel = (runtime.visual_route_metres(vehicle) + visual_offset * (reverse ? -1. : 1.)) *
            (reverse ? -1. : 1.);
        const auto& edge_it_lookup = [&]() {
            static thread_local std::vector<std::pair<rail::RailEdgeId, rail::RailElevationMode>> edge_index;
            static thread_local std::vector<std::pair<rail::RailStationId, std::string>> station_index;
            static thread_local const rail::RailNetwork* indexed_network = nullptr;
            static thread_local std::uint64_t indexed_hash = ~0ULL;
            if (indexed_network != &network || indexed_hash != network.state_hash()) {
                edge_index.clear();
                edge_index.reserve(network.edges().size());
                for (const auto& e : network.edges()) edge_index.emplace_back(e.id, e.elevation_mode);
                std::sort(edge_index.begin(), edge_index.end(),
                    [](const auto& a, const auto& b) { return a.first < b.first; });
                station_index.clear();
                station_index.reserve(network.stations().size());
                for (const auto& st : network.stations()) station_index.emplace_back(st.id, st.name);
                std::sort(station_index.begin(), station_index.end(),
                    [](const auto& a, const auto& b) { return a.first < b.first; });
                indexed_network = &network;
                indexed_hash = network.state_hash();
            }
            return std::pair{&edge_index, &station_index};
        }();
        const auto& edge_index = *edge_it_lookup.first;
        const auto& station_index = *edge_it_lookup.second;
        const auto find_edge_mode = [&](rail::RailEdgeId id) -> std::optional<rail::RailElevationMode> {
            const auto it = std::lower_bound(edge_index.begin(), edge_index.end(), id,
                [](const auto& entry, rail::RailEdgeId target) { return entry.first < target; });
            if (it != edge_index.end() && it->first == id) return it->second;
            return std::nullopt;
        };
        const auto find_station_name = [&](rail::RailStationId id) -> std::string_view {
            const auto it = std::lower_bound(station_index.begin(), station_index.end(), id,
                [](const auto& entry, rail::RailStationId target) { return entry.first < target; });
            return (it != station_index.end() && it->first == id) ? std::string_view{it->second} : std::string_view{};
        };
        for (std::size_t car_index = 0U; car_index < visual_car_count; ++car_index) {
            const double formation_offset = car_length * 0.5 +
                static_cast<double>(car_index) * car_pitch - formation_length * 0.5;
            // The runtime reference is the formation centre in every state.
            // Keeping the same sampler at arrival preserves curved placement.
            auto car_pose = runtime.pose_at_formation_offset(network, vehicle, formation_offset+visual_offset);
            if (!car_pose) continue;
            const auto edge_mode = find_edge_mode(car_pose->edge_id);
            // Surface trains naturally disappear car by car into a tunnel;
            // they are not rendered through the terrain merely to keep the
            // consist count visually constant.
            if (!edge_mode ||
                *edge_mode == rail::RailElevationMode::Underground ||
                !point_in_bounds(car_pose->x, car_pose->z, render_bounds)) continue;
            if (!train_cant) train_cant = &rail_cant_profile(network);
            car_pose->elevation = train_elevations.formation_elevation(*car_pose);
            const bool first = car_index == 0U;
            const bool last = car_index + 1U == visual_car_count;
            const auto car_begin=mesh.vertices.size();
            const auto car_index_begin=mesh.indices.size();
            TrainPartRanges car_ranges;
            if (use_mtpx) {
                const auto physical_index = reverse ? visual_car_count-1U-car_index : car_index;
                const auto model = first ? MtpxModel::Tail : last ? MtpxModel::Cab :
                    physical_index % 3U == 1U ? MtpxModel::Pantograph :
                    physical_index % 3U == 2U ? MtpxModel::Motor : MtpxModel::Trailer;
                const auto rig = rail_vehicle_render_rig(network, runtime, vehicle,
                    formation_offset, car_length, train_elevations, visual_offset, train_cant,
                    first ? -6.75 : last ? -6.90 : -6.85, first ? 6.90 : last ? 6.75 : 6.85, 1.);
                append_mtpx_model(mesh, model, near, *car_pose, rig, wheel_travel, doors,
                    reverse && !first && !last);
                if (!last) {
                    auto joint = runtime.pose_at_formation_offset(network, vehicle,
                        formation_offset + car_pitch*.5 + visual_offset);
                    if (joint) {
                        joint->elevation = train_elevations.formation_elevation(*joint);
                        append_mtpx_model(mesh, MtpxModel::Joint, near, *joint, {}, 0., {});
                    }
                }
            } else {
            append_tokyo_commuter_car_cached(mesh, car_templates,
                car_pose->x, car_pose->z,
                car_pose->elevation, car_pose->heading_radians, car_length,
                color, last, first, last, first,
                visual_car_count == 1U || car_index == visual_car_count / 2U,
                car_index == visual_car_count / 2U,
                runtime.visual_route_metres(vehicle),
                doors.opening,doors.side,&car_ranges);
            RailPresetPlacement display{car_pose->x,car_pose->z,car_pose->elevation,
                car_pose->heading_radians};
            display.line_name=service->name;
            display.service_type=service->type;
            if (!service->stops.empty()) {
                // A circular line shows its origin (the cycle terminal).
                const auto terminal=service->circular||!states[vehicle].travelling_forward?
                    service->stops.front():service->stops.back();
                const auto dest = find_station_name(terminal);
                if (!dest.empty()) display.destination_name = dest;
            }
            append_train_names(mesh,display,car_length,last,first);
            apply_train_rig(mesh,car_begin,car_ranges,car_pose->x,car_pose->z,car_pose->elevation,
                car_pose->heading_radians,car_length,rail_vehicle_render_rig(network,runtime,vehicle,
                    formation_offset,car_length,train_elevations,visual_offset,train_cant));
            }
            if (!selected_geometry && pose.service_id == selected_service && pose.trainset_index == selected_trainset)
                append_train_selection_outline(mesh, {car_pose->x, car_pose->z,
                    car_pose->elevation + rail::rail_train_contact_height, car_pose->heading_radians,
                    car_length, 3.0, 4.15});
            if (selected_geometry && pose.service_id == selected_service && pose.trainset_index == selected_trainset)
                append_selected_train_geometry(*selected_geometry,mesh,car_begin,car_index_begin);
            if (hovered_geometry && pose.service_id == hovered_service && pose.trainset_index == hovered_trainset)
                append_selected_train_geometry(*hovered_geometry,mesh,car_begin,car_index_begin);
            if(car_index==visual_car_count/2 &&
                !managed_station(states[vehicle].dwelling_station_id))
                append_rail_platform_exchange(mesh,network,states[vehicle],*car_pose,
                    car_length,visual_dwell_seconds,individuals);
        }
    }
    // A bounded number of real-demand cues gives operating stations visible
    // life without turning passengers into heavyweight simulation agents.
    // This stays in the dynamic overlay: usage changes must never rebuild the
    // track, platform, tunnel or station structure mesh.
    constexpr std::array<std::array<float, 4U>, 6U> commuter_colors{{
        {{0.12F, 0.19F, 0.28F, 1.0F}}, {{0.35F, 0.17F, 0.17F, 1.0F}},
        {{0.20F, 0.28F, 0.24F, 1.0F}}, {{0.46F, 0.40F, 0.31F, 1.0F}},
        {{0.30F, 0.32F, 0.34F, 1.0F}}, {{0.61F, 0.57F, 0.49F, 1.0F}}}};
    std::uint64_t activity_tick = 0U;
    for (const auto& state : states)
        activity_tick = std::max(activity_tick, state.fixed_ticks_elapsed);
    // Human visual cadence follows the 20 Hz application ticks, not the
    // fixture's deliberately accelerated railway seconds (5x train speed).
    const double activity_seconds = (static_cast<double>(activity_tick) +
        interpolation - 1.0) * 0.05;
    for (const auto& station : network.stations()) {
        if (managed_station(station.id)) continue;
        if (!station_in_bounds(network,station,render_bounds)) continue;
        const auto count = rail_station_passenger_visual_count(
            station.usage, station.waiting_passengers);
        if (count == 0U) continue;
        const double heading = network.station_heading_radians(station.id);
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        const auto platform_count = std::max(1U, std::min(station.platforms, 8U));
        const auto layout_spec = rail::rail_station_spec(station);
        const double elevation = rail::station_formation_elevation(network,station,terrain);
        const bool modern_platform = !station.document_revision.bound() &&
            station.layout != rail::RailStationLayout::LegacyCompact;
        const bool central = rail::rail_station_has_civic_concourse(station);
        const double passenger_base = modern_platform ? rail::rail_station_boarding_height : .13;
        const std::uint32_t platform_count_visual = central ?
            std::min(32U, count * 4U + 8U) : count;
        for (std::uint32_t index = 0U; index < platform_count_visual; ++index) {
            const auto platform = index % platform_count;
            const double offset = rail::rail_station_platform_offset(
                station.layout, platform, platform_count);
            const auto h = station_visual_person_id(station.id, 11U, index);
            double along = 0.0;
            double jitter = 0.0;
            double commuter_heading = heading;
            double commuter_stride = 0.0;
            if (!central) {
                const double occupied_platform_length = std::min(
                    layout_spec.platform_length * 0.72, 72.0);
                along = platform_count_visual == 1U ? 0.0 :
                    -occupied_platform_length * 0.5 + occupied_platform_length *
                        static_cast<double>(index) / static_cast<double>(platform_count_visual - 1U);
                jitter = modern_platform ?
                    (offset < 0 ? -1.0 : 1.0) * -.50 :
                    (static_cast<double>((station.id + index * 3U) % 5U) - 2.0) * .10;
                const double yaw_jitter = ((static_cast<double>(h & 0xFFU) / 255.0) - 0.5) * 0.28;
                commuter_heading = heading + yaw_jitter;
            } else {
                const double occupied_platform_length = std::min(
                    layout_spec.platform_length * 0.78, 84.0);
                constexpr std::array<double, 8> door_anchors{{-23.5, -18.8, -14.4, -10.4, 4.8, 9.8, 15.2, 20.8}};
                const double anchor_scale = std::min(1.0, (occupied_platform_length * 0.5 - 2.0) / 23.5);
                const bool platform_walker = (index % 4U) == 0U;
                const double track_facing = heading + (offset < 0 ? 1.0 : -1.0) * std::numbers::pi_v<double> * 0.5;
                if (platform_walker) {
                    const double walk_freq = 0.38 + static_cast<double>(h % 7U) * 0.055;
                    const double walk_amp = 1.6 + static_cast<double>((h >> 4U) % 5U) * 0.35;
                    const double stride_freq = 5.8 + static_cast<double>(h % 5U) * 0.45;
                    const double base_along = platform_count_visual == 1U ? 0.0 :
                        -occupied_platform_length * 0.5 + occupied_platform_length *
                            static_cast<double>(index) / static_cast<double>(platform_count_visual - 1U);
                    const double pace_phase = activity_seconds * walk_freq + index * 1.3;
                    along = base_along + std::sin(pace_phase) * walk_amp;
                    // Keep the aisle clear of the real bench, support line and access well.
                    if (modern_platform && along > -9.4 && along < 3.3)
                        along = 3.4 + (along + 9.4) * .18;
                    jitter = (offset < 0 ? -1.0 : 1.0) * .50 +
                        ((static_cast<double>((h >> 8U) & 0xFFU) / 255.0) - 0.5) * .14;
                    commuter_heading = heading + (std::cos(pace_phase) >= 0.0 ? 0.0 : std::numbers::pi_v<double>);
                    commuter_stride = std::sin(activity_seconds * stride_freq + index * 1.9) * 0.105;
                } else {
                    const std::uint32_t queue_idx = index - index / 4U;
                    const std::size_t door_idx = (queue_idx / 2U) % door_anchors.size();
                    const double col = (queue_idx % 2U == 0U) ? -0.34 : 0.34;
                    const std::uint32_t rank = (queue_idx / 2U) / static_cast<std::uint32_t>(door_anchors.size());
                    along = door_anchors[door_idx] * anchor_scale + col +
                        (rank * 0.58 * (col < 0 ? -1.0 : 1.0)) +
                        ((static_cast<double>(h & 0xFFU) / 255.0) - 0.5) * 0.14;
                    if (modern_platform && along > -9.4 && along < 3.3)
                        along = 3.4 + (along + 9.4) * .18;
                    jitter = (offset < 0 ? -1.0 : 1.0) * (0.46 + rank * 0.20) +
                        ((static_cast<double>((h >> 8U) & 0xFFU) / 255.0) - 0.5) * 0.08;
                    const double yaw_jitter = ((static_cast<double>((h >> 16U) & 0xFFU) / 255.0) - 0.5) * 0.36;
                    const double pair_bias = rank == 0U ? (col < 0 ? 0.18 : -0.18) : 0.0;
                    commuter_heading = track_facing + yaw_jitter + pair_bias;
                }
            }
            const double x=station.x + tx * along + nx * (offset + jitter);
            const double z=station.z + tz * along + nz * (offset + jitter);
            const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
            append_station_commuter(mesh,
                x,z,
                elevation + passenger_base, commuter_heading,
                commuter_colors[(station.id + index) % commuter_colors.size()].data(),
                commuter_stride);
            if(individuals) individuals->push_back(make_individual_visual_range(mesh,
                station_visual_person_id(station.id,1U,index),3U,
                {static_cast<float>(x),static_cast<float>(elevation+passenger_base),static_cast<float>(z)},first_vertex,first_index));
        }
        if (central && !station.document_revision.bound() &&
            station.elevation_mode == rail::RailElevationMode::Surface) {
            // Presentation-only commuters follow the owned pedestrian spine.
            // Their count follows actual station demand, with a strict cap.
            // No population, routing or passenger accounting is fabricated.
            const auto site=rail::rail_station_site_layout(station,heading);
            const auto& plaza=site.street_plaza;
            double plaza_ground=elevation;
            if (terrain) {
                for (double u : {-plaza.width*.5,0.0,plaza.width*.5})
                    for (double v : {-plaza.depth*.5,0.0,plaza.depth*.5})
                        plaza_ground=std::max(plaza_ground,static_cast<double>(terrain->sample_render_height(
                            plaza.center_x+tx*u+nx*v,plaza.center_z+tz*u+nz*v)));
            }
            const double hall_lateral=(site.hall.center_x-station.x)*nx+
                (site.hall.center_z-station.z)*nz;
            const double plaza_lateral=(plaza.center_x-station.x)*nx+
                (plaza.center_z-station.z)*nz;
            const double walk_start=hall_lateral-.5;
            const double walk_end=plaza_lateral+plaza.depth*.5-.55;
            const unsigned walkers = std::min(maximum_station_forecourt_walkers, count * 3U + 6U);
            for (unsigned i = 0; i < walkers; ++i) {
                const auto h = station_visual_person_id(station.id, 12U, i);
                const double speed_rate = 0.052 + static_cast<double>(h % 9U) * 0.0042;
                const double phase = std::fmod(std::max(0.0, activity_seconds) * speed_rate +
                    static_cast<double>(i) * 2.0 / walkers + (station.id % 7U) * 0.03, 2.0);
                const bool outbound = phase < 1.0;
                const double travel = outbound ? phase : 2.0 - phase;
                // Pause at each end instead of endlessly pacing at a constant
                // speed. The eased turn remains deterministic at a paused tick.
                const double progress = std::clamp((travel-.10)/.80,0.0,1.0);
                const bool walking = travel > .10 && travel < .90;
                const double lateral = walk_start+progress*(walk_end-walk_start);
                // Separate incoming/outgoing lanes, smoothly turn at the
                // endpoints, and widen across the 2D forecourt beyond the central gate lane.
                const double lane_width = .25 + 1.0 * std::clamp((progress-.25)/.20,0.0,1.0);
                const double sub_lane = (static_cast<double>((h >> 8U) % 7U) / 3.0 - 1.0) * 0.42;
                const double weave = std::sin(progress * std::numbers::pi_v<double> * 2.0 +
                    static_cast<double>(i) * 1.9) * 0.16;
                const double along = std::sin(phase * std::numbers::pi_v<double>) * lane_width +
                    (progress > 0.22 ? sub_lane + weave : sub_lane * 0.35);
                const double x = station.x + tx * along + nx * lateral;
                const double z = station.z + tz * along + nz * lateral;
                const double ground = lateral > hall_lateral+site.hall.depth*.5 ?
                    plaza_ground : elevation;
                const auto first = mesh.vertices.size();
                const auto first_index=mesh.indices.size();
                append_station_commuter(mesh, x, z, ground + 0.18,
                    heading + (outbound ? 1.0 : -1.0) * std::numbers::pi_v<double> * 0.5 + weave * 0.35,
                    commuter_colors[(station.id + i) % commuter_colors.size()].data(),
                    walking ? std::sin(activity_seconds * 7.0 + i * 1.7) * 0.105 : 0.0);
                for (std::size_t v = first, limit = std::min(mesh.vertices.size(), first + 64U); v < limit; ++v)
                    mesh.vertices[v].asset_material |= rail_station_forecourt_passenger_marker;
                if(individuals) individuals->push_back(make_individual_visual_range(mesh,
                    station_visual_person_id(station.id,2U,i),3U,
                    {static_cast<float>(x),static_cast<float>(ground+.18),static_cast<float>(z)},first,first_index));
            }
            // Waiting groups occupy the shelter's side bays, not the walking
            // spine; seated people match the actual two bench transforms.
            const unsigned waiting=std::min(14U,count*2U+6U);
            const unsigned seated_count=std::min(4U,count+2U);
            for (unsigned i=0;i<waiting+seated_count;++i) {
                const bool seated=i>=waiting;
                const unsigned seat=seated ? i-waiting : 0U;
                double u = 0.0;
                double v = 0.0;
                double x = 0.0;
                double z = 0.0;
                double commuter_heading = heading + std::numbers::pi_v<double> * 0.5;
                if (seated) {
                    u = (seat < 2 ? -5.0 : 5.0) + (seat % 2 ? .55 : -.55);
                    v = -2.15;
                    x = plaza.center_x + tx * u + nx * v;
                    z = plaza.center_z + tz * u + nz * v;
                    commuter_heading += (seat % 2 ? -0.10 : 0.10);
                } else if (i < 8U) {
                    const auto h = station_visual_person_id(station.id, 13U, i);
                    const double jitter_u = ((static_cast<double>(h & 0xFFU) / 255.0) - 0.5) * 0.22;
                    const double jitter_v = ((static_cast<double>((h >> 8U) & 0xFFU) / 255.0) - 0.5) * 0.18;
                    u = -2.35 - static_cast<double>(i % 4U) * 0.85 + jitter_u;
                    v = 2.65 + static_cast<double>(i / 4U) * 0.75 + jitter_v;
                    x = plaza.center_x + tx * u + nx * v;
                    z = plaza.center_z + tz * u + nz * v;
                    commuter_heading += ((static_cast<double>((h >> 16U) & 0xFFU) / 255.0) - 0.5) * 0.38;
                } else {
                    const unsigned cluster = (i - 8U) / 3U;
                    const unsigned member = (i - 8U) % 3U;
                    const double cu = cluster == 0U ? 2.95 : 4.55;
                    const double cv = cluster == 0U ? 2.65 : 3.15;
                    const double angle = static_cast<double>(member) * (2.0 * std::numbers::pi_v<double> / 3.0) +
                        (cluster == 0U ? 0.35 : 0.85);
                    u = cu + std::cos(angle) * 0.46;
                    v = cv + std::sin(angle) * 0.46;
                    x = plaza.center_x + tx * u + nx * v;
                    z = plaza.center_z + tz * u + nz * v;
                    const double cx = plaza.center_x + tx * cu + nx * cv;
                    const double cz = plaza.center_z + tz * cu + nz * cv;
                    commuter_heading = std::atan2(cz - z, cx - x);
                }
                const auto first=mesh.vertices.size();
                const auto first_index=mesh.indices.size();
                append_station_commuter(mesh,x,z,plaza_ground+.18,commuter_heading,
                    commuter_colors[(station.id+i+2)%commuter_colors.size()].data(),0,seated);
                if (seated ? seat < 4U : i < 6U) {
                    const auto marker = seated ? rail_station_seated_marker : rail_station_waiting_marker;
                    for (auto j = first, limit = std::min(mesh.vertices.size(), first + 32U); j < limit; ++j)
                        mesh.vertices[j].asset_material |= marker;
                }
                if(individuals) individuals->push_back(make_individual_visual_range(mesh,
                    station_visual_person_id(station.id,3U,i),3U,
                    {static_cast<float>(x),static_cast<float>(plaza_ground+.18),static_cast<float>(z)},first,first_index));
            }
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_preview_mesh(std::span<const double> x_positions,
    std::span<const double> z_positions, unsigned track_count,
    rail::RailElevationMode elevation_mode, const terrain::TerrainHeightfield* terrain,
    std::span<const double> elevations, std::span<const rail::RailElevationMode> structure_modes,
    std::span<const rail::RailSnapTarget> existing_connections,
    const rail::RailNetwork* automatic_bridge_network, const terrain::WaterGeographySnapshot* water) {
    RoadRenderMesh mesh;
    if ((track_count != 1U && track_count != 2U && track_count != 4U) ||
        x_positions.size() != z_positions.size() || x_positions.size() < 2U ||
        x_positions.size() > 4096U || (!elevations.empty() && elevations.size()!=x_positions.size()) ||
        (!structure_modes.empty() && structure_modes.size()+1U != x_positions.size())) return mesh;
    const float ballast[] = {0.18F, 0.42F, 0.52F, 0.78F};
    const float rail_color[] = {0.50F, 0.90F, 0.98F, 0.95F};
    const double vertical_offset = elevation_mode == rail::RailElevationMode::Elevated ||
        elevation_mode == rail::RailElevationMode::Bridge ? 6.0 :
        elevation_mode == rail::RailElevationMode::Underground ? -6.0 : 0.0;
    for (std::size_t segment = 1U; segment < x_positions.size(); ++segment) {
        const auto height_at = [&](std::size_t index) {
            if (!elevations.empty()) return elevations[index];
            const double base = terrain != nullptr ? static_cast<double>(terrain->sample_render_height(
                x_positions[index], z_positions[index])) : 0.0;
            return base + vertical_offset;
        };
        RailPathSample first{x_positions[segment - 1U], z_positions[segment - 1U], height_at(segment - 1U)};
        RailPathSample second{x_positions[segment], z_positions[segment], height_at(segment)};
        rail::RailTrackPlacementRequest request{first.x, first.z, second.x, second.z, elevation_mode};
        if (!elevations.empty()) {
            request.start_elevation = first.elevation;
            request.end_elevation = second.elevation;
            request.automatic_structure = true;
        }
        auto structure = !structure_modes.empty() ? structure_modes[segment-1U] :
            terrain ? rail::classify_rail_structure(request, *terrain) : elevation_mode;
        if (automatic_bridge_network && terrain && elevations.empty() && structure_modes.empty()) {
            // Implicit-height single track can become a bridge during the
            // authoritative water/grade validation. Its committed nodes then
            // use the bridge datum, six metres above the endpoint terrain.
            const auto checked = automatic_bridge_network->validate_track(request, *terrain, water);
            if (checked.success() && checked.applied_mode == rail::RailElevationMode::Bridge &&
                elevation_mode == rail::RailElevationMode::Surface) {
                structure = checked.applied_mode;
                first.elevation += 6.0;
                second.elevation += 6.0;
            }
        }
        for (unsigned track = 0U; track < track_count; ++track) {
            const double offset = (static_cast<double>(track) - (track_count - 1U) * 0.5) * 4.4;
            offset_ribbon(mesh, first, second, offset, 0.72, ballast, rail_track_visual_code, 0.10);
            offset_ribbon(mesh, first, second, offset - rail::rail_head_center_offset, 0.055, rail_color, rail_track_visual_code, 0.16);
            offset_ribbon(mesh, first, second, offset + rail::rail_head_center_offset, 0.055, rail_color, rail_track_visual_code, 0.16);
            if (structure == rail::RailElevationMode::Elevated || structure == rail::RailElevationMode::Bridge) {
                const bool bridge = structure == rail::RailElevationMode::Bridge;
                const float concrete[] = {0.49F, 0.49F, 0.48F, 0.78F};
                const double deck_half_width = 2.125;
                offset_prism(mesh, first, second, offset, deck_half_width,
                    bridge ? -0.52 : -0.64, bridge ? 0.48 : 0.60,
                    concrete, rail_track_visual_code, rail_viaduct_concrete_marker);
                const double dx = second.x - first.x, dz = second.z - first.z;
                const double length = std::hypot(dx, dz);
                if (length <= 0.001) continue;
                const double nx = -dz / length * offset, nz = dx / length * offset;
                const RailPathSample lane_first{first.x + nx, first.z + nz, first.elevation};
                const RailPathSample lane_second{second.x + nx, second.z + nz, second.elevation};
                // Match the permanent renderer's 14 m civil grid for short sampled edges.
                const auto connected = [&](const RailPathSample& point) {
                    return std::any_of(existing_connections.begin(), existing_connections.end(),
                        [&](const auto& target) {
                            return target.kind != rail::RailSnapKind::None &&
                                std::hypot(point.x - target.x, point.z - target.z) <= 0.05 &&
                                std::abs(point.elevation - target.elevation) <= 0.05;
                        });
                };
                const bool endpoint = (segment == 1U && !connected(lane_first)) ||
                    (segment + 1U == x_positions.size() && !connected(lane_second));
                const bool along_x = std::abs(dx) >= std::abs(dz);
                const bool grid_crossing = std::floor((along_x ? lane_first.x : lane_first.z) / 14.0) !=
                    std::floor((along_x ? lane_second.x : lane_second.z) / 14.0);
                if (length >= 8.0 || endpoint || grid_crossing)
                    append_rail_civil_supports(mesh, lane_first, lane_second, bridge,
                        deck_half_width, terrain, CorridorRenderLod::Near, concrete, concrete);
            }
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailServiceStop> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain,
    bool include_underground) {
    RoadRenderMesh mesh;
    const RailNodeIndex node_index(network);
    const auto joint_modes = rail_joint_modes(network);
    const float route_casing[] = {0.03F, 0.08F, 0.11F, 0.88F};
    const float route_core[] = {color[0], color[1], color[2], color[3]};
    const float route_center[] = {0.94F, 0.98F, 1.0F, 0.96F};
    std::unordered_map<rail::RailEdgeId, const rail::RailEdge*> edge_index;
    edge_index.reserve(network.edges().size());
    for (const auto& edge : network.edges()) edge_index.emplace(edge.id, &edge);
    for (const auto edge_id : route_edges) {
        const auto found = edge_index.find(edge_id);
        if (found == edge_index.end()) continue;
        const auto* edge = found->second;
        if (!edge->enabled ||
            (!include_underground && edge->elevation_mode == rail::RailElevationMode::Underground)) continue;
        const auto* from = node_index.find(edge->from);
        const auto* to = node_index.find(edge->to);
        if (!from || !to) continue;
        const auto path = edge_path(*edge, *from, *to, terrain, nullptr,
            legacy_double_track_centerline(network, *edge) ?
                rail::rail_standard_station_track_offset : 0.0, CorridorRenderLod::Near, &joint_modes);
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            offset_ribbon(mesh, first, second, 0.0, 0.68, route_casing, rail_track_visual_code, 0.175);
            offset_ribbon(mesh, first, second, 0.0, 0.47, route_core, rail_track_visual_code, 0.185);
            offset_ribbon(mesh, first, second, 0.0, 0.065, route_center, rail_track_visual_code, 0.195);
        }
    }
    for (const auto& requested_stop : stops) {
        const auto resolved_stop = network.resolve_service_stop(requested_stop);
        if (!resolved_stop) continue;
        const auto physical_stop = network.station_stop(resolved_stop->station_id,
            resolved_stop->track_index);
        if (!physical_stop || physical_stop->node_id != resolved_stop->stop_node_id) continue;
        const double elevation = terrain != nullptr &&
                physical_stop->elevation_mode == rail::RailElevationMode::Surface ?
            terrain->sample_render_height(physical_stop->x, physical_stop->z) :
            physical_stop->elevation;
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.66,
            route_casing, rail_track_visual_code, 0.205);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.45,
            route_core, rail_track_visual_code, 0.215);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.19,
            route_center, rail_track_visual_code, 0.225);
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailStationId> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain) {
    std::vector<rail::RailServiceStop> explicit_stops;
    explicit_stops.reserve(stops.size());
    for (const auto station_id : stops) {
        rail::RailServiceStop stop{};
        stop.station_id = station_id;
        if (const auto resolved = network.resolve_service_stop(stop))
            explicit_stops.push_back(*resolved);
    }
    return build_rail_service_preview_mesh(network, route_edges, explicit_stops, color, terrain);
}

namespace {
constexpr std::size_t prism_vertex_count = 8U;
constexpr std::size_t prism_index_count = 36U;
// Detailed 20 m stock remains modest at normal formation sizes, but reserve a
// safe upper estimate so the asset preview's 1,024-car stress case does not
// repeatedly reallocate while adding doors, bogies and roof equipment.
constexpr std::size_t commuter_vertex_count = 384U;
constexpr std::size_t commuter_index_count = 1152U;

static_assert(maximum_commuter_visual_cars * commuter_vertex_count <=
    std::numeric_limits<std::uint32_t>::max());

bool reserve_prisms(RoadRenderMesh& mesh, std::size_t prism_count) {
    if (prism_count > mesh.vertices.max_size() / prism_vertex_count ||
        prism_count > mesh.indices.max_size() / prism_index_count ||
        prism_count > mesh.structural_values.max_size() / prism_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = prism_count * prism_vertex_count;
    const std::size_t index_count = prism_count * prism_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool reserve_commuter_visual(RoadRenderMesh& mesh, std::size_t car_count) {
    if (car_count > mesh.vertices.max_size() / commuter_vertex_count ||
        car_count > mesh.indices.max_size() / commuter_index_count ||
        car_count > mesh.structural_values.max_size() / commuter_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = car_count * commuter_vertex_count;
    const std::size_t index_count = car_count * commuter_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool prism_fits_float(double x, double z, double y, double length, double width,
    double height) {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(y) ||
        !std::isfinite(length) || !std::isfinite(width) || !std::isfinite(height) ||
        length <= 0.0 || width <= 0.0 || height <= 0.0) {
        return false;
    }
    const double horizontal_radius = length * 0.5 + width * 0.5;
    return std::isfinite(horizontal_radius) && horizontal_radius <= maximum_float &&
        std::abs(x) <= maximum_float - horizontal_radius &&
        std::abs(z) <= maximum_float - horizontal_radius &&
        std::abs(y) <= maximum_float - height;
}

void oriented_prism(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int upper = 0; upper < 2; ++upper) {
        for (int corner = 0; corner < 4; ++corner) {
            const double local_x = (corner == 0 || corner == 3) ? -half_length : half_length;
            const double local_z = corner < 2 ? -half_width : half_width;
            mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
                static_cast<float>(y + upper * height),
                static_cast<float>(z + local_x * sine + local_z * cosine)},
                {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
            mesh.structural_values.push_back(code);
            if (code == rail_station_visual_code) {
                mesh.vertices.back().road_coordinates[0]=static_cast<float>(local_x+half_length);
                mesh.vertices.back().road_coordinates[1]=static_cast<float>(local_z+half_width);
            }
            if (code == rail_station_visual_code &&
                ((road_flags >> road_render_surface_shift) & 0xffU) == rail_station_glazing_light_surface) {
                // Pane coordinates follow its wider horizontal axis so hall
                // fronts and bridge side walls both work after rotation.
                auto& pane = mesh.vertices.back();
                pane.road_coordinates[0] = static_cast<float>(
                    length >= width ? local_x / length + 0.5 : local_z / width + 0.5);
                pane.road_coordinates[1] = static_cast<float>(upper);
                // Constant per pane (not per triangle) to avoid moving seams.
                // Reserved low bits are ignored by non-glass station materials.
                const auto seed=static_cast<std::uint32_t>(
                    std::abs(std::sin(x*0.731+z*0.417+y*1.31))*255.0);
                pane.asset_material |= seed << 8U;
            }
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void oriented_side_band(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto append_vertex = [&](double local_x, double local_z, double local_y) {
        mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
            static_cast<float>(y + local_y),
            static_cast<float>(z + local_x * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]},
            {0.0F, static_cast<float>(local_x + half_length)}, 0U, road_flags});
        mesh.structural_values.push_back(code);
    };

    const auto negative_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, -half_width, 0.0);
    append_vertex(-half_length, -half_width, height);
    append_vertex(half_length, -half_width, height);
    append_vertex(half_length, -half_width, 0.0);
    mesh.indices.insert(mesh.indices.end(), {negative_side, negative_side + 1U,
        negative_side + 2U, negative_side, negative_side + 2U, negative_side + 3U});

    const auto positive_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, half_width, 0.0);
    append_vertex(half_length, half_width, 0.0);
    append_vertex(half_length, half_width, height);
    append_vertex(-half_length, half_width, height);
    mesh.indices.insert(mesh.indices.end(), {positive_side, positive_side + 1U,
        positive_side + 2U, positive_side, positive_side + 2U, positive_side + 3U});
}

void oriented_end_panel(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double along_offset, double side_offset, double width, double height,
    const float color[4], std::uint8_t code, std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_width = width * 0.5;
    const auto append_vertex = [&](double local_z, double local_y) {
        mesh.vertices.push_back({{
            static_cast<float>(x + along_offset * cosine - local_z * sine),
            static_cast<float>(y + local_y),
            static_cast<float>(z + along_offset * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
        mesh.structural_values.push_back(code);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(side_offset - half_width, 0.0);
    append_vertex(side_offset + half_width, 0.0);
    append_vertex(side_offset + half_width, height);
    append_vertex(side_offset - half_width, height);
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void oriented_spatial_beam(RoadRenderMesh& mesh, double x, double z,
    double heading, double local_x0, double y0, double local_x1, double y1,
    double lateral, double thickness, const float color[4], std::uint8_t code) {
    const double dx = local_x1 - local_x0;
    const double dy = y1 - y0;
    const double length = std::hypot(dx, dy);
    if (!(length > 0.001) || !std::isfinite(length) ||
        !(thickness > 0.0) || !std::isfinite(thickness))
        return;
    const double normal_x = -dy / length * thickness * 0.5;
    const double normal_y = dx / length * thickness * 0.5;
    const double half_lateral = thickness * 0.62;
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const auto append_vertex = [&](double local_x, double local_z,
                                   double local_y) {
        mesh.vertices.push_back({{
            static_cast<float>(x + local_x * cosine - local_z * sine),
            static_cast<float>(local_y),
            static_cast<float>(z + local_x * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(code);
    };
    const auto append_end = [&](double local_x, double local_y) {
        append_vertex(local_x - normal_x, lateral - half_lateral,
            local_y - normal_y);
        append_vertex(local_x - normal_x, lateral + half_lateral,
            local_y - normal_y);
        append_vertex(local_x + normal_x, lateral + half_lateral,
            local_y + normal_y);
        append_vertex(local_x + normal_x, lateral - half_lateral,
            local_y + normal_y);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_end(local_x0, y0);
    append_end(local_x1, y1);
    constexpr std::uint32_t faces[]{0U,1U,2U,0U,2U,3U,4U,6U,5U,4U,7U,6U,
        0U,4U,5U,0U,5U,1U,1U,5U,6U,1U,6U,2U,2U,6U,7U,2U,7U,3U,
        3U,7U,4U,3U,4U,0U};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_tokyo_commuter_car_raw(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, double length, const float accent[4],
    bool positive_cab, bool negative_cab, bool positive_headlights,
    bool negative_tail_lights, bool motor_car, bool pantograph,
    double wheel_travel, double door_open, double door_side, TrainPartRanges* ranges) {
    elevation+=rail::rail_train_contact_height;
    const auto car_vertex_begin=mesh.vertices.size();
    const float body_silver[]{0.49F, 0.53F, 0.55F, 1.0F};
    const float body_highlight[]{0.76F, 0.79F, 0.79F, 1.0F};
    const float door_silver[]{0.57F, 0.61F, 0.62F, 1.0F};
    const float glazing[]{0.07F, 0.14F, 0.17F, 1.0F};
    const float roof_silver[]{0.40F, 0.43F, 0.44F, 1.0F};
    const float cab_white[]{0.84F, 0.86F, 0.83F, 1.0F};
    const float equipment[]{0.27F, 0.30F, 0.31F, 1.0F};
    const float equipment_light[]{0.44F, 0.47F, 0.47F, 1.0F};
    const float equipment_shadow[]{0.16F, 0.18F, 0.19F, 1.0F};
    const float bogie[]{0.095F, 0.105F, 0.11F, 1.0F};
    const float bellows[]{0.075F, 0.082F, 0.085F, 1.0F};
    const float headlight[]{0.96F, 0.90F, 0.72F, 1.0F};
    const float tail_light[]{0.62F, 0.035F, 0.018F, 1.0F};
    const float destination[]{0.008F, 0.012F, 0.015F, 1.0F};
    const std::array<float, 4U> accent_shadow{{
        accent[0] * 0.42F, accent[1] * 0.42F,
        accent[2] * 0.42F, 1.0F}};
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    product::Builder shell{mesh,x,elevation,z,heading,rail_train_visual_code,vehicle_material_metal};
    const auto shifted = [&](double local_x) {
        return std::array<double, 2U>{x + tx * local_x, z + tz * local_x};
    };
    const auto prism_at = [&](double local_x, double y, double local_length,
                              double width, double height,
                              const float color[4],std::uint32_t material=vehicle_material_metal) {
        const auto center = shifted(local_x);
        oriented_prism(mesh, center[0], center[1], y, heading,
            local_length, width, height, color, rail_train_visual_code, material);
    };
    const auto side_at = [&](double local_x, double y, double local_length,
                             double width, double height,
                             const float color[4], std::uint32_t surface) {
        const auto center = shifted(local_x);
        oriented_side_band(mesh, center[0], center[1], y, heading,
            local_length, width, height, color, rail_train_visual_code,
            (surface << road_render_surface_shift) |
                (surface==rail_train_window_light_surface?vehicle_material_glass:
                    color==bellows?vehicle_material_rubber:color==accent || color==accent_shadow.data()?
                        vehicle_material_paint:vehicle_material_metal));
    };
    // Eight-corner inset panels retain a small corner radius without turning
    // every window into a separately tessellated box. Pane UVs are local, so
    // glass and LED shading remain stable while a formation moves/rotates.
    const auto side_panel = [&](double cx,double y,double width,double height,
                                double lateral,double side,const float* color,
                                std::uint32_t material,double radius=0.0) {
        auto panel=shell; panel.flags=material;
        const double r=std::min({radius,width*.25,height*.25});
        const std::array<std::array<double,2>,8> outline{{
            {-width*.5+r,0},{width*.5-r,0},{width*.5,r},{width*.5,height-r},
            {width*.5-r,height},{-width*.5+r,height},{-width*.5,height-r},{-width*.5,r}}};
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        const product::Color tint{color[0],color[1],color[2],color[3]};
        panel.lateral=.5F; panel.distance=.5F;
        panel.vertex({cx,y+height*.5,side*lateral},{0,0,side},tint);
        for(const auto& point:outline) {
            panel.lateral=static_cast<float>(point[0]/width+.5);
            panel.distance=static_cast<float>(point[1]/height);
            panel.vertex({cx+point[0],y+point[1],side*lateral},{0,0,side},tint);
        }
        for(unsigned i=0;i<8;++i) {
            const auto a=base+1+i,b=base+1+(i+1)%8;
            if(side>0) mesh.indices.insert(mesh.indices.end(),{base,a,b});
            else mesh.indices.insert(mesh.indices.end(),{base,b,a});
        }
    };

    // The equipment sits below the body rather than being painted on its side.
    // Two separated bogies, paired wheel silhouettes and distinct motor gear
    // keep the train visibly rail-borne at the station camera.
    const double bogie_offset = std::min(6.35, length * 0.33);
    std::size_t bogie_index=0;
    for (const double bogie_x : {-bogie_offset, bogie_offset}) {
        if(ranges)ranges->parts[bogie_index][0]=mesh.vertices.size();
        std::size_t axle_index=0;
        prism_at(bogie_x, elevation + 0.49, 2.45, 1.34, 0.13, bogie,vehicle_material_paint);
        for(double side:{-1.,1.})
            oriented_prism(mesh,x+tx*bogie_x-tz*side*.83,z+tz*bogie_x+tx*side*.83,
                elevation+.44,heading,2.45,.14,.16,bogie,rail_train_visual_code,vehicle_material_paint);
        for (const double axle_x : {-0.82, 0.82}) {
            if(ranges)ranges->parts[2+bogie_index*2+axle_index][0]=mesh.vertices.size();
            prism_at(bogie_x+axle_x,elevation+.33,.13,1.45,.13,equipment_light);
            // Steel wheelsets straddle the same running-rail centres as the track
            // renderer. Machined treads, recessed webs and axle boxes are
            // authored geometry, not rubber car wheels or painted circles.
            for(const double side:{-1.,1.}) {
                const double phase=std::fmod(wheel_travel/.36,2*std::numbers::pi);
                const auto face_triangle=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c) {
                    if(side>0)mesh.indices.insert(mesh.indices.end(),{a,b,c});
                    else mesh.indices.insert(mesh.indices.end(),{a,c,b});
                };
                for(unsigned ring=0;ring<3;++ring) {
                    const double r0=ring==0?.36:ring==1?.325:.12;
                    const double r1=ring==0?.325:ring==1?.12:0;
                    const double lateral=side*(rail::rail_head_center_offset+(ring==0?.08:.06));
                    const auto p=[&](double r,double theta){return product::Point{
                        bogie_x+axle_x+r*std::cos(theta),.36+r*std::sin(theta),lateral};};
                    const product::Color tint=ring==1?product::Color{.24F,.27F,.28F,1}:product::Color{.42F,.45F,.46F,1};
                    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                    for(unsigned j=0;j<24;++j)shell.vertex(p(r0,phase+j*2*std::numbers::pi/24),{0,0,side},tint);
                    if(r1==0)shell.vertex(p(0,0),{0,0,side},tint);
                    else for(unsigned j=0;j<24;++j)shell.vertex(p(r1,phase+j*2*std::numbers::pi/24),{0,0,side},tint);
                    for(unsigned j=0;j<24;++j) {
                        const unsigned next=(j+1)%24;
                        if(r1==0)face_triangle(base+24,base+j,base+next);
                        else {
                            face_triangle(base+j,base+next,base+24+next);
                            face_triangle(base+j,base+24+next,base+24+j);
                        }
                    }
                }
                // Shared tread vertices retain the 24-sided rolling outline
                // while removing per-triangle duplicates in long formations.
                const auto tread=static_cast<std::uint32_t>(mesh.vertices.size());
                for(unsigned ring=0;ring<2;++ring)for(unsigned j=0;j<24;++j) {
                    const double angle=phase+j*2*std::numbers::pi/24;
                    shell.vertex({bogie_x+axle_x+.36*std::cos(angle),.36+.36*std::sin(angle),
                        side*(rail::rail_head_center_offset+.08-ring*.16)},{std::cos(angle),std::sin(angle),0},{.57F,.60F,.62F,1});
                    mesh.vertices.back().asset_material |= rail_train_wheel_tread_marker;
                }
                for(unsigned j=0;j<24;++j) {
                    const unsigned next=(j+1)%24;
                    face_triangle(tread+j,tread+24+j,tread+24+next);
                    face_triangle(tread+j,tread+24+next,tread+next);
                }
                oriented_prism(mesh,x+tx*(bogie_x+axle_x)-tz*side*.86,
                    z+tz*(bogie_x+axle_x)+tx*side*.86,elevation+.34,heading,
                    .27,.22,.20,equipment,rail_train_visual_code,vehicle_material_paint);
            }
            if(ranges)ranges->parts[2+bogie_index*2+axle_index][1]=mesh.vertices.size();
            ++axle_index;
        }
        for(const double side:{-1.,1.}) {
            auto air=shell;air.flags=vehicle_material_rubber;
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            for(unsigned ring=0;ring<3;++ring)for(unsigned sector=0;sector<12;++sector) {
                const double angle=sector*std::numbers::pi/6, radius=ring==1?.275:.245;
                air.vertex({bogie_x+radius*std::cos(angle),.65+ring*.075,
                    side*.61+radius*std::sin(angle)},
                    {std::cos(angle),ring==0?-.3:ring==2?.3:0.,std::sin(angle)},
                    {.055F,.060F,.058F,1});
            }
            for(unsigned ring=0;ring<2;++ring)for(unsigned sector=0;sector<12;++sector) {
                const auto a=first+ring*12+sector,b=first+ring*12+(sector+1)%12;
                mesh.indices.insert(mesh.indices.end(),{a,b,b+12,a,b+12,a+12});
            }
        }
        if(ranges)ranges->parts[bogie_index][1]=mesh.vertices.size();
        ++bogie_index;
    }
    const std::array<double, 3U> equipment_positions{{-3.25, 0.0, 3.25}};
    for (std::size_t index = 0U; index < equipment_positions.size(); ++index) {
        if (!motor_car && index == 1U) continue;
        prism_at(equipment_positions[index], elevation + .43,
            motor_car && index == 1U ? 2.80 : 2.35,
            motor_car && index == 1U ? 2.12 : 1.98,
            motor_car && index == 1U ? .43 : .40,
            index == 1U ? equipment : equipment_shadow);
        for(unsigned vent=0;vent<8;++vent)
            side_at(equipment_positions[index]-.75+vent*.21,elevation+.55,.055,
                motor_car && index==1U?2.14:2.00,.17,bogie,0);
    }

    prism_at(0.0, elevation + 0.86, length - 0.36, 2.76, 0.16,
        equipment,vehicle_material_paint);
    constexpr auto door_positions=rail::commuter_door_offsets_metres;
    constexpr std::array<double, 5U> window_positions{{-8.10, -4.30, 0.0, 4.30, 8.10}};
    std::vector<product::CommuterOpening> openings;
    for(double door:door_positions)
        if(std::abs(door)+.72<length*.5-.28)
            openings.push_back({door,rail::rail_train_door_sill_height,1.38,2.04});
    for(double window:window_positions)
        if(std::abs(window)+.86<length*.5-.24 &&
            !((window>7&&positive_cab)||(window<-7&&negative_cab)))
            openings.push_back({window,1.92,1.88,.98});
    for(double end:{-1.,1.})if(end>0?positive_cab:negative_cab) {
        openings.push_back({end*(length*.5-1.65),1.03,.78,2.00});
        openings.push_back({end*(length*.5-.70),2.00,.72,.88});
    }
    product::commuter_body(shell,length,openings,
        {body_silver[0],body_silver[1],body_silver[2],1},
        {roof_silver[0],roof_silver[1],roof_silver[2],1});
    // Waist and rolled seams stop at real door apertures. They must not form
    // floating bars across an open doorway after removing the old solid loft.
    const auto body_band=[&](double y,double h,const float* color,double offset) {
        std::vector<double> cuts{-length*.5+.37,length*.5-.37};
        for(const auto& o:openings)if(y>=o.y&&y<o.y+o.height) {
            cuts.push_back(o.x-o.width*.5);cuts.push_back(o.x+o.width*.5);
        }
        std::sort(cuts.begin(),cuts.end());
        for(std::size_t i=1;i<cuts.size();++i) {
            const double x0=cuts[i-1],x1=cuts[i],cx=(x0+x1)*.5;
            if(std::any_of(openings.begin(),openings.end(),[&](const auto& o){
                return y>=o.y&&y<o.y+o.height&&std::abs(cx-o.x)<o.width*.5;}))continue;
            side_at(cx,elevation+y,x1-x0,2*(product::commuter_half_width(y)+offset),h,color,0);
        }
    };
    body_band(1.59,.235,accent,.016);
    body_band(1.55,.025,accent_shadow.data(),.016);
    const float brushed_upper[]{.57F,.61F,.63F,1};
    const float brushed_lower[]{.38F,.42F,.44F,1};
    body_band(3.04,.022,brushed_upper,.003);
    body_band(1.27,.025,brushed_lower,.004);
    body_band(1.17,.018,brushed_upper,.004);
    for(double y:{1.10,3.10})body_band(y,.007,body_silver,.003);
    const auto reveal=[&](product::CommuterOpening o,double side,double outer,double inner,
                         double border,double radius,const float* color,std::uint32_t material,bool section=false) {
        auto rim=shell;rim.flags=material;
        product::commuter_reveal(rim,o,side,outer,inner,border,radius,
            {color[0],color[1],color[2],1},section);
    };
    for (const double door_x : door_positions) {
        if (std::abs(door_x) + 0.72 >= length * 0.5 - 0.28) continue;
        for(const double side : {-1.,1.}) {
            const double opening=side==door_side?door_open:0;
            const auto panel=[&](double cx,double y,double width,double height,double lateral,
                const float* color,std::uint32_t surface) {
                auto p=shell; p.flags=(surface<<road_render_surface_shift)|
                    (surface==rail_train_window_light_surface?vehicle_material_glass:
                        color==bellows?vehicle_material_rubber:color==accent?vehicle_material_paint:vehicle_material_metal);
                const product::Point a{cx-width*.5,y,side*lateral},b{cx+width*.5,y,side*lateral},
                    c{cx+width*.5,y+height,side*lateral},d{cx-width*.5,y+height,side*lateral};
                const product::Color tint{color[0],color[1],color[2],color[3]};
                if(side>0) p.quad(a,b,c,d,tint); else p.quad(d,c,b,a,tint);
            };
            panel(door_x,rail::rail_train_door_sill_height,1.38,2.04,1.30,bellows,0);
            reveal({door_x,rail::rail_train_door_sill_height,1.38,2.04},side,
                .002,1.35,.025,.025,body_highlight,vehicle_material_metal,true);
            auto sill=shell;
            const double y=rail::rail_train_door_sill_height;
            const product::Point a{door_x-.69,y,side*1.30},b{door_x+.69,y,side*1.30},
                c{door_x+.69,y,side*1.474},d{door_x-.69,y,side*1.474};
            const product::Color silver{.64F,.67F,.67F,1};
            if(side>0)sill.quad(d,c,b,a,silver);else sill.quad(a,b,c,d,silver);
            for(const double leaf : {-1.,1.}) {
                const double center=door_x+leaf*(.342+.57*opening);
                const double depth=1.435+.039*opening;
                // Four leaf rails surround an actual window opening.
                panel(center,y,.67,1.96-y,depth,door_silver,0);
                panel(center,2.80,.67,y+2.04-2.80,depth,door_silver,0);
                for(double edge:{-1.,1.})panel(center+edge*.285,1.96,.10,.84,depth,door_silver,0);
                reveal({center,1.96,.47,.84},side,depth,depth-.012,.015,.025,bellows,vehicle_material_rubber);
                side_panel(center,1.975,.44,.81,depth-.012,side,glazing,
                    vehicle_material_glass|(rail_train_window_light_surface<<road_render_surface_shift),.025);
                panel(center,1.59,.67,.235,depth+.006,accent,0);
                panel(center,1.075,.56,.035,depth+.008,body_highlight,0);
                panel(center+leaf*.20,1.81,.038,.12,depth+.010,equipment,0);
            }
        }
    }
    for (const double window_x : window_positions) {
        if (std::abs(window_x) + 0.86 >= length * 0.5 - 0.24) continue;
        if ((window_x>7 && positive_cab)||(window_x<-7 && negative_cab)) continue;
        for(double side:{-1.,1.}) {
            reveal({window_x,1.92,1.88,.98},side,1.432,1.424,.018,.045,
                body_highlight,vehicle_material_metal);
            reveal({window_x,1.938,1.844,.944},side,1.424,1.402,.018,.030,
                bellows,vehicle_material_rubber);
            side_panel(window_x,1.956,1.808,.908,1.402,side,glazing,
                vehicle_material_glass|(rail_train_window_light_surface<<road_render_surface_shift),.030);
            side_panel(window_x,1.956,.018,.908,1.408,side,bellows,vehicle_material_rubber);
        }
    }
    // Crew doors and forward quarter windows distinguish a driving cab from
    // an intermediate car. They do not slide with the passenger doors.
    for(double end:{-1.,1.}) {
        if ((end>0&&!positive_cab)||(end<0&&!negative_cab)) continue;
        for(double side:{-1.,1.}) {
            const double crew=end*(length*.5-1.65), quarter=end*(length*.5-.70);
            reveal({crew,1.03,.78,2.00},side,.002,1.425,.012,.02,bellows,vehicle_material_rubber,true);
            side_panel(crew,1.04,.755,1.975,1.425,side,door_silver,vehicle_material_metal,.02);
            side_panel(crew,1.59,.755,.235,1.466,side,accent,vehicle_material_paint);
            side_panel(crew,2.02,.44,.77,1.467,side,glazing,
                vehicle_material_glass|(rail_train_cab_glass_surface<<road_render_surface_shift),.04);
            side_panel(crew+end*.22,1.69,.035,.18,1.475,side,equipment,vehicle_material_metal);
            reveal({quarter,2.00,.72,.88},side,1.431,1.405,.0225,.06,bellows,vehicle_material_rubber);
            side_panel(quarter,2.0225,.675,.835,1.405,side,glazing,
                vehicle_material_glass|(rail_train_cab_glass_surface<<road_render_surface_shift),.06);
        }
    }

    // One central, chamfered HVAC housing per car, with two condenser fans,
    // intake louvers and end covers. Motor-car collectors sit toward an end.
    const std::array<product::Section,4> hvac_sections{{
        {-2.45,3.77,3.96,.61,.20},{-2.18,3.77,4.13,.76,.16},
        {2.18,3.77,4.13,.76,.16},{2.45,3.77,3.96,.61,.20}}};
    product::loft(shell,hvac_sections,{.48F,.51F,.51F,1});
    auto fan=shell; fan.flags=vehicle_material_rubber;
    for(double fan_x:{-1.25,1.25}) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        fan.vertex({fan_x,4.139,0},{0,1,0},{.045F,.055F,.060F,1});
        for(unsigned i=0;i<24;++i) {
            const double angle=i*2*std::numbers::pi/24;
            fan.vertex({fan_x+.49*std::cos(angle),4.139,.49*std::sin(angle)},
                {0,1,0},{.045F,.055F,.060F,1});
        }
        for(unsigned i=0;i<24;++i)
            mesh.indices.insert(mesh.indices.end(),{base,base+1+(i+1)%24,base+1+i});
        for(unsigned rib=0;rib<7;++rib) {
            const double offset=(static_cast<double>(rib)-3)*.13;
            const double span=2*std::sqrt(.49*.49-offset*offset);
            oriented_prism(mesh,x+tx*(fan_x+offset),z+tz*(fan_x+offset),
                elevation+4.145,heading,.024,span,.016,equipment_light,
                rail_train_visual_code,vehicle_material_metal);
        }
    }
    for(double side:{-1.,1.})for(unsigned fin=0;fin<12;++fin) {
        side_panel(-1.98+fin*.36,3.84,.17,.15,.766,side,equipment,vehicle_material_plastic);
    }
    for(double walk:{-1.,1.})for(unsigned seam=0;seam<12;++seam)
        oriented_prism(mesh,x+tx*(-length*.40+seam*length*.053)-tz*walk*.99,
            z+tz*(-length*.40+seam*length*.053)+tx*walk*.99,elevation+3.74,heading,
            .032,.18,.025,equipment,rail_train_visual_code,vehicle_material_metal);
    if (pantograph) {
        constexpr double collector_x=-6.45;
        prism_at(collector_x, elevation + 3.80, 2.05, 1.25, .09, equipment);
        for(double along:{-.65,.65})for(double lateral:{-.43,.43})
            for(unsigned rib=0;rib<3;++rib)
                oriented_prism(mesh,x+tx*(collector_x+along)-tz*lateral,
                    z+tz*(collector_x+along)+tx*lateral,elevation+3.90+rib*.045,heading,
                    .19,.19,.025,cab_white,rail_train_visual_code,vehicle_material_plastic);
        for (const double lateral : {-0.16, 0.16}) {
            oriented_spatial_beam(mesh, x, z, heading,
                collector_x-.62, elevation + 4.02, collector_x+.48, elevation + 4.43,
                lateral, 0.070, equipment, rail_train_visual_code);
            oriented_spatial_beam(mesh, x, z, heading,
                collector_x+.48, elevation + 4.43, collector_x-.36, elevation + 4.78,
                lateral, 0.055, equipment, rail_train_visual_code);
        }
        prism_at(collector_x-.36,elevation+4.76,.14,1.88,.075,equipment);
        prism_at(collector_x-.36,elevation+4.835,.075,1.58,.024,bogie,vehicle_material_rubber);
        oriented_prism(mesh,x+tx*(collector_x+1.85)-tz*.52,
            z+tz*(collector_x+1.85)+tx*.52,elevation+3.85,heading,
            1.85,.035,.035,equipment,rail_train_visual_code,vehicle_material_rubber);
    }
    for(double end:{-1.,1.}) {
        if ((end>0&&!positive_cab)||(end<0&&!negative_cab)) continue;
        prism_at(end*(length*.5-1.6),elevation+3.78,.42,.32,.08,equipment);
        prism_at(end*(length*.5-1.6),elevation+3.86,.055,.12,.22,cab_white,vehicle_material_plastic);
    }

    const auto append_cab = [&](double end_sign, bool headlights,
                                bool tail_lights) {
        const auto face=[&](double side,double y,double width,double height,const float* color,
                            std::uint32_t material,double offset=.008,std::uint32_t light=0) {
            auto panel=shell; panel.flags=material|(light<<road_render_surface_shift);
            const double corner=std::min({.065,width*.10,height*.16});
            const product::Color tint{color[0],color[1],color[2],color[3]};
            const auto point=[&](double u,double v) {
                const double lateral=side+u, py=y+v;
                panel.lateral=static_cast<float>(u/width+.5);
                panel.distance=static_cast<float>(v/height);
                panel.vertex({end_sign*(commuter_cab_depth(length,py,lateral)+offset),py,lateral},
                    {end_sign,light==rail_train_front_glass_surface?.23:
                        py>1.80?.13/1.75:0.,.15*lateral/(1.42*1.42)},tint);
            };
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            if(width>1.8 && height>.5) {
                // Subdivide the bowed face: a large centre fan creates four
                // flat-looking reflection wedges across a single windscreen.
                constexpr unsigned columns=8, rows=6;
                const double radius=std::min(.18,height*.16);
                const std::array<double,7> levels{{0,radius*.30,radius,height*.5,
                    height-radius,height-radius*.30,height}};
                for(unsigned row=0;row<=rows;++row) {
                    const double v=levels[row], edgeDistance=std::min(v,height-v);
                    const double inset=(edgeDistance<radius?
                        radius-std::sqrt(std::max(0.,radius*radius-
                            (radius-edgeDistance)*(radius-edgeDistance))):0.)+
                        .15*(1-v/height);
                    for(unsigned col=0;col<=columns;++col)
                        point((-width*.5+inset)+(width-2*inset)*col/columns,v);
                }
                for(unsigned row=0;row<rows;++row)for(unsigned col=0;col<columns;++col) {
                    const auto a=base+row*(columns+1)+col,b=a+1,c=b+columns+1,d=a+columns+1;
                    if(end_sign>0)mesh.indices.insert(mesh.indices.end(),{a,c,b,a,d,c});
                    else mesh.indices.insert(mesh.indices.end(),{a,b,c,a,c,d});
                }
            } else {
                const std::array<std::array<double,2>,8> outline{{
                    {-width*.5+corner,0},{width*.5-corner,0},{width*.5,corner},
                    {width*.5,height-corner},{width*.5-corner,height},
                    {-width*.5+corner,height},{-width*.5,height-corner},{-width*.5,corner}}};
                point(0,height*.5);
                for(const auto& p:outline) point(p[0],p[1]);
                for(unsigned i=0;i<8;++i) {
                    const auto a=base+1+i,b=base+1+(i+1)%8;
                    if(end_sign>0)mesh.indices.insert(mesh.indices.end(),{base,b,a});
                    else mesh.indices.insert(mesh.indices.end(),{base,a,b});
                }
            }
        };
        const float mask[]{.012F,.020F,.024F,1};
        const float windscreen[]{.025F,.065F,.082F,1};
        const float skirt_paint[]{.68F,.70F,.68F,1};
        const auto stroke=[&](double u0,double y0,double u1,double y1,double width) {
            const double distance=std::hypot(u1-u0,y1-y0);
            const double du=-(y1-y0)/distance*width*.5,dv=(u1-u0)/distance*width*.5;
            auto wiper=shell;wiper.flags=vehicle_material_rubber;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto& uv:std::array<std::array<double,2>,4>{{
                    {u0+du,y0+dv},{u1+du,y1+dv},{u1-du,y1-dv},{u0-du,y0-dv}}})
                wiper.vertex({end_sign*(commuter_cab_depth(length,uv[1],uv[0])+.048),uv[1],uv[0]},
                    {end_sign,.075,0},{.023F,.027F,.028F,1});
            mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3,
                base+2,base+1,base,base+3,base+2,base});
        };
        // A continuous dark face sits inside a narrow ivory composite surround.
        // The very thin centre join belongs to one broad windscreen, not two
        // inset door-sized windows with separate heavy rubber frames.
        face(0,1.00,2.76,2.55,cab_white,vehicle_material_paint,-.020);
        // Close the short crown between the steel end section and the cab
        // forehead. Without this return, a roof view sees a slot behind the
        // otherwise connected nose. Its front edge sits inside the face skin.
        for(double side:{-1.,1.}) {
            auto crown=shell;crown.flags=vehicle_material_paint;
            const auto p=[&](std::size_t index,bool front) {
                const auto section=product::commuter_section[index];
                const double y=section[0]-.28*std::max(0.,(section[0]-3.10)/.735);
                const double lateral=side*section[1]*.90;
                return product::Point{end_sign*(front?commuter_cab_depth(length,y,lateral)-.025:length*.5-.06),
                    front?std::min(y,3.55):y,lateral};
            };
            for(std::size_t j=5;j<product::commuter_section.size();++j) {
                const auto a=p(j-1,false),b=p(j-1,true),c=p(j,true),d=p(j,false);
                const product::Color tint{cab_white[0],cab_white[1],cab_white[2],1};
                if(side*end_sign>0)crown.quad(a,b,c,d,tint);else crown.quad(d,c,b,a,tint);
            }
        }
        // Return the composite nose around both corners to the steel body.
        // Without these surfaces the bowed face reads as a separate plate.
        for(double side:{-1.,1.}) {
            auto surround=shell; surround.flags=vehicle_material_paint;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            const std::array<double,7> levels{{0,.054,.18,1.275,2.37,2.496,2.55}};
            for(const double v:levels) {
                const double edgeDistance=std::min(v,2.55-v);
                const double inset=(edgeDistance<.18?
                    .18-std::sqrt(std::max(0.,.18*.18-(.18-edgeDistance)*(.18-edgeDistance))):0.)+
                    .15*(1-v/2.55);
                const double lateral=side*(1.38-inset), py=1+v;
                const double rearLateral=side*(1.435-(edgeDistance<.18?.11*(1-edgeDistance/.18):0));
                const product::Color tint{cab_white[0],cab_white[1],cab_white[2],1};
                const double front=commuter_cab_depth(length,py,lateral)-.020;
                const double rear=length*.5-.37;
                // Quarter ellipse carries the front normal into the side;
                // a single diagonal return looked like a folded flat plate.
                for(unsigned column=0;column<=4;++column) {
                    const double angle=column*std::numbers::pi/8;
                    surround.vertex({end_sign*(rear+(front-rear)*std::cos(angle)),py,
                        lateral+(rearLateral-lateral)*std::sin(angle)},
                        {end_sign*std::cos(angle),0,side*std::sin(angle)},tint);
                }
            }
            for(unsigned row=0;row<6;++row)for(unsigned column=0;column<4;++column) {
                const auto a=base+row*5+column,b=a+1,c=b+5,d=a+5;
                if(side*end_sign>0)mesh.indices.insert(mesh.indices.end(),{a,c,b,a,d,c});
                else mesh.indices.insert(mesh.indices.end(),{a,b,c,a,c,d});
            }
            auto band=shell; band.flags=vehicle_material_paint;
            const product::Point a{end_sign*(commuter_cab_depth(length,1.59,side*1.365)+.014),1.59,side*1.365},
                b{end_sign*(length*.5-.40),1.59,side*1.452},
                c{end_sign*(length*.5-.40),1.825,side*1.452},
                d{end_sign*(commuter_cab_depth(length,1.825,side*1.365)+.014),1.825,side*1.365};
            const product::Color tint{accent[0],accent[1],accent[2],1};
            if(side*end_sign>0)band.quad(d,c,b,a,tint); else band.quad(a,b,c,d,tint);
        }
        // Hollow windscreen surround: the inner rubber edge is 10 mm behind
        // the outer face. A filled dark panel here would cover recessed glass.
        {
            auto gasket=shell;gasket.flags=vehicle_material_plastic;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(unsigned ring=0;ring<2;++ring) {
                const double width=ring==0?2.42:2.32,height=ring==0?1.71:1.20,
                    bottom=ring==0?1.80:1.92,offset=ring==0?.028:.018;
                const double radius=.18;
                const std::array<double,7> levels{{0,radius*.30,radius,height*.5,
                    height-radius,height-radius*.30,height}};
                const auto rim_point=[&](double u,double v) {
                    const double py=bottom+v;
                    gasket.vertex({end_sign*(commuter_cab_depth(length,py,u)+offset),py,u},
                        {end_sign,.075,.15*u/(1.42*1.42)},
                        {mask[0],mask[1],mask[2],1});
                };
                const auto edge=[&](double v){
                    const double d=std::min(v,height-v);
                    return width*.5-(d<radius?radius-std::sqrt(std::max(0.,radius*radius-(radius-d)*(radius-d))):0.)-.15*(1-v/height);
                };
                for(double v:levels)rim_point(-edge(v),v);
                for(unsigned i=1;i<8;++i)rim_point(-edge(height)+2*edge(height)*i/8,height);
                for(auto i=levels.rbegin();i!=levels.rend();++i)rim_point(edge(*i),*i);
                for(unsigned i=1;i<8;++i)rim_point(edge(0)-2*edge(0)*i/8,0);
            }
            constexpr unsigned count=28;
            for(unsigned i=0;i<count;++i) {
                const auto a=base+i,b=base+(i+1)%count,c=b+count,d=a+count;
                if(end_sign>0)mesh.indices.insert(mesh.indices.end(),{a,b,c,a,c,d});
                else mesh.indices.insert(mesh.indices.end(),{a,c,b,a,d,c});
            }
        }
        face(0,1.92,2.32,1.20,windscreen,vehicle_material_glass,.018,rail_train_front_glass_surface);
        face(.21,1.94,.006,1.13,mask,vehicle_material_rubber,.034);
        face(0,1.89,2.05,.055,mask,vehicle_material_rubber,.032);
        face(0,3.15,2.02,.30,destination,vehicle_material_plastic,.012);
        for(double side:{-1.,1.}) {
            stroke(side*.62,1.96,side*.40,2.19,.016);
            stroke(side*.20,2.16,side*.69,2.23,.023);
            face(side*.62,1.945,.065,.040,equipment,vehicle_material_metal,.047);
            face(side*1.075,3.355,.205,.115,mask,vehicle_material_plastic,.024);
            face(side*1.075,3.378,.145,.061,headlight,vehicle_material_glass,.033,
                headlights?rail_train_head_light_surface:0U);
            face(side*1.09,1.15,.21,.10,mask,vehicle_material_plastic,.016);
            face(side*1.09,1.168,.15,.055,tail_lights?tail_light:headlight,vehicle_material_glass,.025,
                tail_lights?rail_train_tail_light_surface:0U);
        }
        face(0,1.59,2.73,.235,accent,vehicle_material_paint,.013);
        face(0,1.56,2.71,.025,body_highlight,vehicle_material_metal,.016);
        face(0,1.065,2.48,.034,body_highlight,vehicle_material_metal,.020);
        // Two tapered skirt cheeks surround the recessed coupler aperture.
        // Their folded outer edges are real surfaces rather than square blocks.
        for(double side:{-1.,1.}) {
            const std::array<std::array<double,2>,6> edge{{
                {.27,1.035},{1.28,1.035},{1.22,.76},{.91,.59},{.43,.59},{.27,.78}}};
            auto skirt=shell;skirt.flags=vehicle_material_paint;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(unsigned ring=0;ring<2;++ring)for(const auto& uv:edge) {
                const double lateral=side*uv[0];
                skirt.vertex({end_sign*(length*.5+.20-ring*.20-.065*uv[0]),uv[1],lateral},
                    {end_sign,.06,side*.18},{skirt_paint[0],skirt_paint[1],skirt_paint[2],1});
            }
            const auto skirt_triangle=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c) {
                if(side*end_sign>0)mesh.indices.insert(mesh.indices.end(),{a,b,c});
                else mesh.indices.insert(mesh.indices.end(),{a,c,b});
            };
            for(unsigned i=1;i<5;++i)skirt_triangle(base,base+i,base+i+1);
            for(unsigned i=0;i<6;++i) {
                const auto j=(i+1)%6;
                skirt_triangle(base+i,base+6+j,base+j);
                skirt_triangle(base+i,base+6+i,base+6+j);
            }
        }
        face(0,.68,.53,.35,mask,vehicle_material_rubber,-.10);
        prism_at(end_sign*(length*.5+.18),elevation+.75,.56,.23,.17,equipment);
        prism_at(end_sign*(length*.5+rail::train_end_overhang_metres-.17*.5),
            elevation+.72,.17,.31,.18,bogie);
        for(double side:{-1.,1.})
            stroke(side*.25,.93,side*.19,.64,.045);
    };
    if (positive_cab)
        append_cab(1.0, positive_headlights, false);
    else {
        oriented_end_panel(mesh, x, z, elevation + 1.04, heading,
            length * 0.5 + 0.012, 0.0, 1.24, 2.02, bellows,
            rail_train_visual_code, vehicle_material_rubber);
        prism_at(length * 0.5 + 0.18, elevation + 0.48,
            0.36, 0.36, 0.30, bellows);
    }
    if (negative_cab)
        append_cab(-1.0, false, negative_tail_lights);
    else {
        oriented_end_panel(mesh, x, z, elevation + 1.04, heading,
            -length * 0.5 - 0.012, 0.0, 1.24, 2.02, bellows,
            rail_train_visual_code, vehicle_material_rubber);
        prism_at(-length * 0.5 - 0.18, elevation + 0.48,
            0.36, 0.36, 0.30, bellows);
    }
    for(std::size_t index=car_vertex_begin;index<mesh.vertices.size();++index) {
        auto& vertex=mesh.vertices[index];
        if((vertex.road_flags&vehicle_material_mask)==0)
            vertex.road_flags|=vehicle_material_metal;
    }
}

void append_rail_depot_visual(RoadRenderMesh& mesh, const rail::RailDepot& depot,
    double elevation, double heading, std::span<const rail::RailService* const> parked_services) {
    if (!finite_position(depot.x, depot.z, elevation) || !std::isfinite(heading)) return;
    constexpr double quarter_turn = std::numbers::pi_v<double> * 0.5;
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    const auto position = [&](double along, double lateral) {
        return std::array<double, 2U>{depot.x + tx * along + nx * lateral,
            depot.z + tz * along + nz * lateral};
    };
    const auto prism = [&](double along, double lateral, double y, double length,
                           double width, double height, const float color[4],
                           std::uint32_t surface = 0U) {
        const auto center = position(along, lateral);
        oriented_prism(mesh, center[0], center[1], elevation + y, heading,
            length, width, height, color, rail_depot_visual_code,
            surface << road_render_surface_shift);
    };
    const auto cross_prism = [&](double along, double lateral, double y,
                                 double length, double width, double height,
                                 const float color[4], std::uint32_t surface = 0U) {
        const auto center = position(along, lateral);
        oriented_prism(mesh, center[0], center[1], elevation + y,
            heading + quarter_turn, length, width, height, color,
            rail_depot_visual_code, surface << road_render_surface_shift);
    };

    const auto set_finish = [&](std::size_t first, unsigned image) {
        for (;first<mesh.vertices.size();++first) assign_building_surface_image(mesh.vertices[first],image);
    };
    const float foundation[] = {0.22F, 0.25F, 0.25F, 1.0F};
    const float ballast[] = {0.22F, 0.18F, 0.15F, 1.0F};
    const float yard_gravel[] = {0.50F, 0.47F, 0.42F, 1.0F}; // lighter than the track bed so the roads stay legible
    const float sleeper_color[] = {0.25F, 0.21F, 0.18F, 1.0F};
    const float rail_color[] = {0.65F, 0.69F, 0.71F, 1.0F};
    const float track_shadow[] = {0.075F, 0.085F, 0.09F, 1.0F};
    const float wall[] = {0.66F, 0.68F, 0.65F, 1.0F};
    const float shed_wall[] = {0.82F, 0.82F, 0.77F, 1.0F};
    const float wall_shadow[] = {0.43F, 0.46F, 0.44F, 1.0F};
    const float roof[] = {0.23F, 0.29F, 0.30F, 1.0F};
    const float steel[] = {0.18F, 0.22F, 0.23F, 1.0F};
    const float glass[] = {0.06F, 0.22F, 0.28F, 1.0F};
    const float depot_blue[] = {0.04F, 0.35F, 0.62F, 1.0F};
    const float safety_yellow[] = {0.96F, 0.67F, 0.08F, 1.0F};
    const float warm_light[] = {1.00F, 0.80F, 0.49F, 1.0F};
    const float fence[] = {0.25F, 0.38F, 0.29F, 1.0F};
    const float equipment[] = {0.30F, 0.36F, 0.35F, 1.0F};
    const float concrete[] = {0.49F, 0.48F, 0.43F, 1.0F};
    const float walkway[] = {0.57F, 0.58F, 0.54F, 1.0F};
    const float wash_concrete[] = {0.31F, 0.36F, 0.34F, 1.0F};
    const float sign_ink[] = {0.91F, 0.94F, 0.93F, 1.0F};

    // Until an approach track reaches the real throat node, keep one small
    // construction marker visible at the exact magnetic snap coordinate.
    // It disappears as soon as connectivity is established.
    if (depot.connected_edges.empty()) {
        const float port_outer[] = {0.03F, 0.13F, 0.17F, 1.0F};
        const float port_inner[] = {0.20F, 0.92F, 1.00F, 1.0F};
        stop_marker(mesh, depot.x, depot.z, elevation + 0.18, 0.82,
            port_outer, rail_depot_visual_code, 0.10);
        stop_marker(mesh, depot.x, depot.z, elevation + 0.18, 0.46,
            port_inner, rail_depot_visual_code, 0.14);
    }

    // A broad engineered pad and retaining foundation establish the depot as
    // a real facility rather than a map marker. The site grows backward from
    // the snapped throat, leaving the connected main line unobstructed.
    prism(-rail::rail_depot_site_center_from_throat, 0.0, -0.48,
        rail::rail_depot_site_length, rail::rail_depot_site_width, 0.58, foundation);
    const auto first_gravel = mesh.vertices.size();
    prism(-rail::rail_depot_site_center_from_throat, 0.0, 0.10,
        rail::rail_depot_site_length - 1.0, rail::rail_depot_site_width - 1.0, 0.08, yard_gravel);
    set_finish(first_gravel,surface_gravel);

    const auto append_track_segment = [&](double first_along, double first_lateral,
                                          double last_along, double last_lateral,
                                          bool with_sleepers) {
        const auto first_position = position(first_along, first_lateral);
        const auto last_position = position(last_along, last_lateral);
        const RailPathSample first{first_position[0], first_position[1], elevation + 0.18};
        const RailPathSample last{last_position[0], last_position[1], elevation + 0.18};
        const auto first_ballast = mesh.vertices.size();
        quad(mesh, first.x, first.z, first.elevation, last.x, last.z, last.elevation,
            0.82, ballast, rail_depot_visual_code, 0.025);
        set_finish(first_ballast,surface_gravel);
        offset_ribbon(mesh, first, last, -rail::rail_head_center_offset, 0.032, rail_color,
            rail_depot_visual_code, 0.085);
        offset_ribbon(mesh, first, last, rail::rail_head_center_offset, 0.032, rail_color,
            rail_depot_visual_code, 0.085);
        if (with_sleepers) {
            const auto sleeper_count=static_cast<std::size_t>(std::ceil(
                std::hypot(last_along-first_along,last_lateral-first_lateral)/.65));
            for (std::size_t index = 0U; index <= sleeper_count; ++index) {
                sleeper(mesh, first, last, static_cast<double>(index) /
                    static_cast<double>(sleeper_count), sleeper_color,
                    rail_depot_visual_code);
            }
        }
        // Every storage road is wired, making the yard read as an operating
        // electric depot from both the city and cab cameras.
        offset_ribbon(mesh, first, last, 0.0, 0.016, steel,
            rail_depot_visual_code, 5.18);
    };

    constexpr std::array<double, 4U> storage_tracks{{-6.6, -2.2, 2.2, 6.6}};
    // Draw each shared section once. The inner roads split from the throat,
    // then each outer road splits from its adjacent inner road.
    append_track_segment(0.0, 0.0, -24.0, 0.0, true);
    append_track_segment(-22.0, -2.2, -100.0, -2.2, true);
    append_track_segment(-36.0, 2.2, -100.0, 2.2, true);
    const auto branch = [&](double start, double from, double to) {
        constexpr int steps = 12;
        for (int i = 0; i < steps; ++i) {
            const auto lateral_at = [&](int step) {
                const double t = static_cast<double>(step) / steps;
                return from + (to - from) * t * t * (3.0 - 2.0 * t);
            };
            append_track_segment(-(start + i), lateral_at(i),
                -(start + i + 1), lateral_at(i + 1), true);
        }
    };
    branch(10.0, 0.0, -2.2);
    branch(24.0, 0.0, 2.2);
    branch(38.0, -2.2, -6.6);
    branch(52.0, 2.2, 6.6);
    append_track_segment(-50.0, -6.6, -100.0, -6.6, true);
    append_track_segment(-64.0, 6.6, -100.0, 6.6, true);
    for (const double lateral : storage_tracks) {
        for (double side : {-1.0, 1.0}) prism(-99.15, lateral + side * .56, .28, .95, .13, .57, steel);
        cross_prism(-98.90, lateral, .76, 1.7, .20, .18, safety_yellow);
        for (double side : {-1.0, 1.0}) prism(-98.74, lateral + side * .44, .72, .16, .25, .25, track_shadow);
    }

    // Gantries stop before the inspection shed and its roof.
    for (const double along : {-23.0, -45.0, -62.0}) {
        for (const double lateral : {-11.5, 11.5})
            prism(along, lateral, 0.18, 0.15, 0.15, 6.15, steel);
        cross_prism(along, 0.0, 6.17, 23.2, 0.16, 0.16, steel);
    }

    // Inspection roads enter through open portals. Their rails stay above the
    // floor, with separate work platforms outside the vehicle envelopes.
    constexpr double shed_rear = depot_shed_rear;
    constexpr double shed_front = depot_shed_front;
    constexpr double shed_length = depot_shed_length;
    constexpr double shed_center = depot_shed_center;
    prism(shed_center, 0.0, 0.18, shed_length, 10.0, 0.055, concrete);
    for (const double lateral : {-4.9, 4.9}) {
        prism(shed_center, lateral, 0.28, shed_length, 0.30, 6.25, shed_wall);
        prism(shed_center, lateral, 0.28, shed_length, 0.32, 0.55, wall_shadow);
        const double outward = lateral < 0.0 ? -1.0 : 1.0;
        prism(shed_center, lateral + outward * .27, 6.47, shed_length + .60, .16, .16, steel);
        for (double along = shed_rear + 2.3; along < shed_front - 1.0; along += 4.6) {
            prism(along, lateral + outward * .165, 4.22, 2.94, .035, 1.15, wall_shadow);
            prism(along, lateral + outward * .19, 4.31, 2.72, .024, .97, glass,
                rail_station_glazing_light_surface);
            for (const double mullion : {-.46, .46})
                prism(along + mullion, lateral + outward * .215, 4.31, .045, .025, .97, steel);
        }
        for (const double along : {shed_rear + .6, shed_front - .6})
            prism(along, lateral + outward * .20, .42, .10, .10, 6.13, steel);
    }
    cross_prism(shed_rear, 0.0, 0.28, 10.0, 0.32, 6.25, shed_wall);
    cross_prism(shed_rear, 0.0, 0.28, 10.02, 0.34, 0.55, wall_shadow);
    const auto first_roof = mesh.vertices.size();
    prism(shed_center, 0.0, 6.53, shed_length + .40, 10.4, 0.40, roof);
    batch_rail_depot::append_shed_roof(mesh, depot, heading, elevation,
        shed_rear - .20, shed_front + .20);
    set_finish(first_roof,surface_metal_roof);
    for (const double lateral : {-4.65, 0.0, 4.65}) {
        prism(shed_front, lateral, 0.25, 0.36, 0.70, 6.28, shed_wall);
        prism(shed_front, lateral, 0.25, 0.38, 0.72, 0.55, wall_shadow);
    }
    cross_prism(shed_front, 0.0, 5.45, 10.0, 0.40, 1.08, shed_wall);
    cross_prism(shed_front + .22, 0.0, 5.48, 9.72, .06, .14, depot_blue);
    cross_prism(shed_front + .22, 0.0, 5.79, 2.45, .08, .52, depot_blue,
        rail_station_sign_light_surface);
    const auto shed_sign = position(shed_front + .27, 0.0);
    rail_name_text(mesh, "検修庫", shed_sign[0], shed_sign[1], elevation + 5.81,
        heading - quarter_turn, 2.06, .42, sign_ink, rail_depot_visual_code,
        rail_station_sign_light_surface);
    for (const double lateral : {-2.2, 2.2}) {
        cross_prism(shed_front - .23, lateral, 5.10, 3.65, .42, .32, steel);
        prism(shed_center, lateral, .237, shed_length - 2.0, .96, .018, track_shadow);
        const double side = lateral < 0.0 ? -1.0 : 1.0;
        prism(shed_center, lateral + side * 1.97, .24, shed_length - 3.0, .78, .48, walkway);
        prism(shed_center, lateral + side * 1.62, .72, shed_length - 3.0, .065, .026, safety_yellow);
        for (double along = shed_rear + 4.0; along < shed_front - 1.5; along += 5.5)
            prism(along, lateral, 5.72, 1.25, 0.20, 0.08, warm_light,
                rail_station_warm_light_surface);
    }

    // A recognisable two-storey operations building anchors the street side.
    // The operations block sits beyond the full 2.86 m train envelope of
    // storage road +6.6. Its previous 6.7 m depth occupied that running road.
    const auto batch_depot_first=mesh.vertices.size();
    prism(-32.5, 11.5, 0.18, 10.4, 4.1, 4.55, wall);
    prism(-32.5, 11.5, 4.73, 11.0, 4.65, 0.32, roof);
    {
        const auto office = position(-32.5, 11.5);
        oriented_side_band(mesh, office[0], office[1], elevation + 1.35, heading,
            8.2, 4.18, 1.48, glass, rail_depot_visual_code,
            rail_station_glazing_light_surface << road_render_surface_shift);
        oriented_side_band(mesh, office[0], office[1], elevation + 3.30, heading,
            8.2, 4.18, 1.00, glass, rail_depot_visual_code,
            rail_station_glazing_light_surface << road_render_surface_shift);
    }
    prism(-32.5, 9.40, 2.80, 5.8, 0.16, 0.86, depot_blue,
        rail_station_sign_light_surface);
    prism(-28.4, 9.38, 0.20, 1.25, 0.24, 2.35, depot_blue);
    prism(-36.6, 9.38, 0.20, 1.25, 0.24, 2.35, depot_blue);
    for(double along:{-35.4,-32.5,-29.6})for(double side:{9.38,13.62})
        prism(along,side,1.34,.065,.06,1.50,steel);

    const auto batch_depot_end=mesh.vertices.size();
    batch_rail_depot::apply(mesh,batch_depot_first,batch_depot_end,depot,heading,elevation);

    // Substation, stores and wash plant make the unused side of the yard busy
    // without hiding the storage roads.
    prism(-33.5, -11.0, 0.20, 5.8, 4.0, 2.45, equipment);
    prism(-33.5, -11.0, 2.65, 6.2, 4.4, 0.22, roof);
    for (const double along : {-35.2, -31.8})
        prism(along, -13.15, 0.28, 0.18, 0.18, 3.1, steel);
    prism(-16.5, 11.0, 0.20, 5.0, 3.8, 2.65, wall_shadow);
    prism(-16.5, 11.0, 2.85, 5.4, 4.2, 0.22, roof);
    for (const double along : {-7.0, -4.8})
        prism(along, -11.8, 0.20, 1.6, 1.6, 1.35, equipment);
    prism(-12.5, -12.0, 0.20, 2.1, 1.7, 1.25, wall_shadow);
    prism(-12.5, -12.0, 1.45, 2.2, 1.8, 0.12, steel);

    // The outer road starts straight at -64 m. A drained wash pad occupies
    // its entrance, leaving the far end open for stabling.
    prism(-68.0, 6.6, .185, 7.6, 3.3, .047, wash_concrete);
    for (const double lateral : {4.75, 8.45}) {
        prism(-67.0, lateral, .20, 1.25, .30, 5.50, shed_wall);
        prism(-67.0, lateral, .21, 7.0, .17, .05, steel);
        prism(-67.0, lateral, 4.98, 1.27, .32, .19, depot_blue);
    }
    cross_prism(-67.0, 6.6, 5.70, 4.0, 1.25, .35, roof);
    cross_prism(-67.0, 6.6, 5.61, 3.5, .12, .08, warm_light,
        rail_station_warm_light_surface);

    for (const double lateral : {-10.0, 10.0}) {
        prism(-83.5, lateral, .182, 35.0, 1.48, .06, walkway);
        prism(-83.5, lateral, .244, 34.8, .065, .015, safety_yellow);
        for (const double along : {-72.0, -88.0, -98.0}) {
            prism(along, lateral < 0.0 ? -11.35 : 11.35, .20, .80, .47, 1.03, equipment);
        }
    }

    // Perimeter fencing, an open throat gate, and a staffed gatehouse make the
    // property boundary legible instead of letting the depot dissolve into
    // adjacent zoning.
    for (const double lateral : {-14.0, 14.0}) {
        for (const double height : {0.64, 1.34})
            prism(-51.5, lateral, height, 103.0, 0.08, 0.08, fence);
        for (const double along : {-103.0, -95.0, -87.0, -79.0, -71.0, -63.0, -55.0, -47.0, -39.0, -31.0, -23.0, -15.0, -7.0, 0.0})
            prism(along, lateral, 0.16, 0.12, 0.12, 1.72, fence);
    }
    for (const double height : {0.64, 1.34})
        cross_prism(-103.0, 0.0, height, 28.0, 0.08, 0.08, fence);
    for (const double lateral : {-14.0, -9.3, -4.7, 4.7, 9.3, 14.0})
        prism(-103.0, lateral, 0.16, 0.12, 0.12, 1.72, fence);
    for (const double lateral : {-9.0, 9.0}) {
        cross_prism(-0.1, lateral > 0.0 ? 11.5 : -11.5, 0.64,
            5.0, 0.08, 0.08, fence);
        cross_prism(-0.1, lateral > 0.0 ? 11.5 : -11.5, 1.34,
            5.0, 0.08, 0.08, fence);
    }
    prism(-3.0, 11.1, 0.20, 3.0, 3.0, 2.55, wall);
    prism(-3.0, 9.55, 1.00, 1.6, 0.10, 0.92, glass,
        rail_station_glazing_light_surface);
    prism(-3.0, 11.1, 2.75, 3.4, 3.4, 0.20, depot_blue);

    // Lit masts turn the depot into a night-time landmark, while their small
    // fixtures avoid the giant glowing slabs used by the old station pass.
    for (const double along : {-5.0, -23.0, -52.0, -78.0, -98.0}) {
        for (const double lateral : {-13.3, 13.3}) {
            prism(along, lateral, 0.18, 0.15, 0.15, 7.15, steel);
            cross_prism(along, lateral, 7.30, 1.20, 0.32, 0.16, warm_light,
                rail_station_warm_light_surface);
        }
    }

    // Yellow throat markings advertise the player interaction point from the
    // normal construction camera without resorting to a floating icon.
    for (std::size_t index = 0U; index < 6U; ++index) {
        cross_prism(-1.2 - static_cast<double>(index) * 0.62, 0.0, 0.205,
            5.6, 0.16, 0.025, index % 2U == 0U ? safety_yellow : track_shadow);
    }

    // The two inner roads can hold complete three-car formations. Their
    // service colors keep parked and running stock visually associated.
    for (std::size_t index = 0U; index < parked_services.size(); ++index) {
        const auto& service = *parked_services[index];
        const double lateral = storage_tracks[index + 1U];
        const float paint[]{static_cast<float>(service.color_r), static_cast<float>(service.color_g),
            static_cast<float>(service.color_b), 1.0F};
        for (std::uint32_t car = 0U; car < service.car_count; ++car) {
            const auto center = position(-88.4 + rail::mtpx_car_pitch_metres * car, lateral);
            const bool motor = car == service.car_count / 2U;
            append_tokyo_commuter_car_raw(mesh, center[0], center[1], elevation + .265 - rail::rail_train_contact_height,
                heading, rail::mtpx_car_body_metres, paint, car + 1U == service.car_count, car == 0U,
                false, false, motor, motor);
        }
    }
}

bool valid_placement(const RailPresetPlacement& placement) {
    return std::isfinite(placement.x) && std::isfinite(placement.z) &&
        std::isfinite(placement.elevation) && std::isfinite(placement.heading_radians) &&
        std::isfinite(placement.wheel_travel) && std::isfinite(placement.door_open) &&
        std::isfinite(placement.door_side);
}
}

RoadRenderMesh build_commuter_train_visual(const rail::TrainDocument& train,
    const RailPresetPlacement& placement) {
    if (!valid_placement(placement) || train.cars.size() > maximum_commuter_visual_cars ||
        !rail::validate_train(train, nullptr)) return {};

    std::vector<RailPresetPlacement> car_placements;
    car_placements.reserve(train.cars.size());
    double cursor = 0.0;
    for (const auto& car : train.cars) {
        if (car.length < 12.0) return {};
        const double center = cursor + car.length * 0.5;
        car_placements.push_back({
            placement.x + std::cos(placement.heading_radians) * center,
            placement.z + std::sin(placement.heading_radians) * center,
            placement.elevation, placement.heading_radians,
            placement.wheel_travel,placement.door_open,placement.door_side,
            placement.line_name,placement.destination_name,placement.station_name,placement.service_type});
        cursor += car.length + rail::train_coupling_gap_metres;
        if (!std::isfinite(cursor)) return {};
    }
    return build_commuter_train_visual(train, car_placements);
}

RoadRenderMesh build_commuter_train_visual(const rail::TrainDocument& train,
    std::span<const RailPresetPlacement> car_placements) {
    RoadRenderMesh mesh;
    if (train.cars.size() != car_placements.size() ||
        train.cars.size() > maximum_commuter_visual_cars ||
        !rail::validate_train(train, nullptr)) return mesh;
    for (std::size_t index = 0U; index < train.cars.size(); ++index) {
        const auto& car = train.cars[index];
        const auto& placement = car_placements[index];
        if (car.length < 12.0 || !valid_placement(placement) ||
            !prism_fits_float(placement.x, placement.z, placement.elevation,
                car.length + 0.8, 3.10, 5.05)) return {};
    }
    if (!reserve_commuter_visual(mesh, train.cars.size())) return {};

    // Neutral stainless body panels are authored by
    // append_tokyo_commuter_car; this is the Tokyo-area route stripe.
    const float metropolitan_blue[] = {0.02F, 0.46F, 0.74F, 1.0F};
    for (std::size_t car_index = 0U;
         car_index < train.cars.size(); ++car_index) {
        const auto& car = train.cars[car_index];
        const auto& placement = car_placements[car_index];
        const auto car_begin=mesh.vertices.size();
        TrainPartRanges car_ranges;
        const bool first = car_index == 0U;
        const bool last = car_index + 1U == train.cars.size();
        // Malformed/editor stress formations can contain 1024 cars. Preserve
        // every placement, but never multiply reference-detail geometry by it.
        if(train.cars.size()>32U) {
            const double bodyElevation=placement.elevation+rail::rail_train_contact_height;
            const float silver[]{.64F,.68F,.69F,1}, dark[]{.08F,.11F,.13F,1};
            oriented_prism(mesh,placement.x,placement.z,bodyElevation+.7,
                placement.heading_radians,car.length-.12,2.86,2.94,silver,rail_train_visual_code);
            oriented_side_band(mesh,placement.x,placement.z,bodyElevation+2.01,
                placement.heading_radians,car.length-1.5,2.91,.76,dark,rail_train_visual_code,
                rail_train_window_light_surface<<road_render_surface_shift);
            oriented_side_band(mesh,placement.x,placement.z,bodyElevation+1.59,
                placement.heading_radians,car.length-.34,2.92,.24,metropolitan_blue,rail_train_visual_code,0);
            apply_train_rig(mesh,car_begin,car_ranges,placement.x,placement.z,placement.elevation,
                placement.heading_radians,car.length,placement.rig);
            continue;
        }
        const bool pantograph = car.motor &&
            ((train.cars.size() <= 3U && car_index == train.cars.size() / 2U) ||
             (train.cars.size() > 3U && car_index % 5U == 2U));
        append_tokyo_commuter_car_raw(mesh, placement.x, placement.z, placement.elevation,
            placement.heading_radians, car.length, metropolitan_blue,
            last, first, last, first, car.motor, pantograph,
            placement.wheel_travel,std::clamp(placement.door_open,0.0,1.0),placement.door_side,&car_ranges);
        auto display = placement;
        // A live terminal is authoritative. Offline/editor formations still
        // honour the per-car destination saved by the train builder.
        if (display.destination_name.empty()) display.destination_name = car.destination_display;
        append_train_names(mesh,display,car.length,last,first);
        apply_train_rig(mesh,car_begin,car_ranges,placement.x,placement.z,placement.elevation,
            placement.heading_radians,car.length,placement.rig);
    }
    return mesh;
}

RoadRenderMesh build_station_preset_visual(const rail::StationRuntimeDescriptor& station,
    const RailPresetPlacement& placement) {
    RoadRenderMesh mesh;
    if (!valid_placement(placement) ||
        station.components.size() > maximum_station_visual_components) return mesh;
    if (std::any_of(station.components.begin(), station.components.end(), [](const auto& component) {
        return !std::isfinite(component.elevation);
    })) return mesh;

    const std::size_t platform_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform;
        }));
    const std::size_t prism_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform ||
                component.type == rail::StationComponentType::Track ||
                component.type == rail::StationComponentType::Concourse ||
                component.type == rail::StationComponentType::Entrance;
        }));
    if (platform_count > (std::numeric_limits<std::size_t>::max() - prism_count) / 2U ||
        !reserve_prisms(mesh, prism_count + platform_count * 2U)) return {};

    const float platform_color[] = {0.56F, 0.58F, 0.60F, 1.0F};
    const float tactile_color[] = {0.86F, 0.66F, 0.08F, 1.0F};
    const float track_color[] = {0.16F, 0.19F, 0.24F, 1.0F};
    const float building_color[] = {0.57F, 0.58F, 0.54F, 1.0F};
    const float roof_color[]{.23F,.29F,.30F,1},steel[]{.28F,.33F,.34F,1};
    const float glass[]{.08F,.19F,.23F,1},white[]{.77F,.79F,.76F,1},blue[]{.06F,.31F,.40F,1};
    constexpr double station_track_length = rail::rail_standard_station_half_length * 2.0;
    constexpr double station_platform_length = station_track_length - 3.0;
    constexpr double station_tactile_length = station_platform_length - 0.8;
    std::size_t platform_index = 0;
    std::size_t track_index = 0;
    const auto station_surface_flags = [](std::uint32_t surface) noexcept {
        return surface << road_render_surface_shift;
    };
    const auto part=[&](double along,double side,double y,double length,double width,double height,
                        const float* color,std::uint32_t surface=rail_station_concrete_surface) {
        const double c=std::cos(placement.heading_radians),s=std::sin(placement.heading_radians);
        oriented_prism(mesh,placement.x+c*along-s*side,placement.z+s*along+c*side,
            placement.elevation+y,placement.heading_radians,length,width,height,color,
            rail_station_visual_code,station_surface_flags(surface));
    };
    for (const auto& component : station.components) {
        if (component.type == rail::StationComponentType::Platform) {
            // 2.86 m car bodies need 1.43 m beyond the track centre plus a
            // boarding gap. The old +/-3.2 platforms intruded 1.28 m into it.
            const double side = platform_index++ % 2 == 0 ? -4.70 : 4.70;
            const double track_side = side < 0.0 ? side + 1.18 : side - 1.18;
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation, placement.heading_radians,
                station_platform_length, 3.0, 0.35, platform_color, rail_station_visual_code,
                station_surface_flags(rail_station_tile_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * track_side,
                placement.z + std::cos(placement.heading_radians) * track_side,
                placement.elevation + component.elevation + 0.36, placement.heading_radians,
                station_tactile_length, 0.34, 0.025, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_dot_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation + 0.39, placement.heading_radians,
                6.0, 1.45, 0.022, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_stripe_surface));
            const double sign=side<0?-1.:1.;
            for(double along:{-7.2,-3.6,0.,3.6,7.2}) {
                part(along,side+sign*.60,component.elevation+.35,.12,.12,3.10,steel);
                part(along,side,component.elevation+3.34,.10,2.85,.15,steel);
                part(along,side,component.elevation+3.30,1.0,.13,.045,white,rail_station_warm_light_surface);
            }
            // Thin separate canopies leave the tracks and passing train clear.
            part(0,side,component.elevation+3.51,station_platform_length-1,2.80,.12,roof_color);
            for(double rim:{-1.36,1.36})
                part(0,side+rim,component.elevation+3.49,station_platform_length-1,.05,.19,white);
            for(double along:{-6.,6.}) {
                part(along,side,component.elevation+.68,1.65,.40,.12,steel);
                for(double leg:{-.60,.60})part(along+leg,side,component.elevation+.35,.08,.28,.34,steel);
                part(along,side+sign*.20,component.elevation+.80,1.65,.06,.35,steel);
                part(along,side+sign*.52,component.elevation+2.61,1.65,.06,.37,white);
                part(along,side+sign*.56,component.elevation+2.65,1.50,.025,.09,blue);
                const float ink[]{.025F,.055F,.065F,1.F};
                const double tx=std::cos(placement.heading_radians),tz=std::sin(placement.heading_radians);
                for (double face:{-1.,1.}) {
                    const double lateral=side+sign*.52+face*.035;
                    rail_name_text(mesh,station_name_label(placement.station_name.empty()?station.name:placement.station_name),
                        placement.x+tx*along-tz*lateral,placement.z+tz*along+tx*lateral,
                        placement.elevation+component.elevation+2.76,
                        placement.heading_radians+(face>0?std::numbers::pi:0.0),1.48,.18,
                        ink,rail_station_visual_code,0U);
                }
            }
            for(double along=-8.;along<9;along+=1.2)
                part(along,side+sign*1.42,component.elevation+.35,.045,.045,1.05,steel);
            part(0,side+sign*1.42,component.elevation+1.36,station_platform_length,.035,.04,steel);
        } else if (component.type == rail::StationComponentType::Track) {
            const double side = track_index++ % 2 == 0 ?
                -rail::rail_standard_station_track_offset :
                rail::rail_standard_station_track_offset;
            const double c=std::cos(placement.heading_radians),s=std::sin(placement.heading_radians);
            const RailPathSample a{placement.x-s*side-c*station_track_length*.5,
                placement.z+c*side-s*station_track_length*.5,placement.elevation+component.elevation};
            const RailPathSample b{placement.x-s*side+c*station_track_length*.5,
                placement.z+c*side+s*station_track_length*.5,placement.elevation+component.elevation};
            quad(mesh,a.x,a.z,a.elevation,b.x,b.z,b.elevation,.95,track_color,rail_track_visual_code,.02);
            for(double rail_side:{-rail::rail_head_center_offset,rail::rail_head_center_offset})
                offset_prism(mesh,a,b,rail_side,.035,.105,.115,white,rail_track_visual_code,rail_preset_head_marker);
            for(unsigned tie=0;tie<33;++tie)sleeper(mesh,a,b,(tie+.5)/33.0,building_color,rail_track_visual_code);
        } else if (component.type == rail::StationComponentType::Concourse ||
            component.type == rail::StationComponentType::Entrance) {
            if(component.type==rail::StationComponentType::Concourse) {
                const double y=std::max(5.45,component.elevation);
                part(0,0,y,4.25,12.5,.28,building_color);
                part(0,0,y+2.42,4.60,12.9,.17,roof_color);
                for(double edge:{-2.10,2.10}) {
                    part(edge,0,y+.30,.14,12.3,.74,building_color);
                    part(edge,0,y+1.04,.06,12.3,1.27,glass,rail_station_glazing_light_surface);
                    for(double side=-6;side<=6;side+=1.0)
                        part(edge,side,y+.28,.17,.07,2.11,white);
                }
                for(double side:{-5.50,5.50}) {
                    part(0,side,.35,.35,.35,y,steel);
                    // Stair flights stay completely outside the train envelope.
                    for(unsigned step=0;step<24;++step)
                        part(2.2+step*.27,side,.35, .28,1.02,(y-.35)*(24-step)/24.0,platform_color);
                    part(5.4,side+ .61,2.20,6.9,.05,.06,steel);
                }
            } else {
                // Street-level ticket hall sits beside, rather than over, the
                // tracks. Framed glazing exposes the ticket gates inside.
                part(-2.0,8.65,component.elevation,7.4,4.2,.18,platform_color);
                part(-2.0,10.68,component.elevation+.18,7.4,.17,3.10,building_color);
                for(double end:{-5.62,1.62})part(end,8.65,component.elevation+.18,.16,4.2,3.10,building_color);
                part(-2.,8.65,component.elevation+3.29,7.85,4.65,.18,roof_color);
                part(-2.,6.60,component.elevation+2.62,7.30,.18,.60,white);
                part(-2.,6.49,component.elevation+2.75,3.8,.06,.28,blue,rail_station_sign_light_surface);
                for(double along:{-4.5,-3.,0.,1.}) {
                    part(along,6.61,component.elevation+.23,.07,.08,2.35,steel);
                    part(along+.45,6.63,component.elevation+.50,.81,.045,1.96,glass,rail_station_glazing_light_surface);
                }
                for(double gate:{-2.85,-1.80,-.75}) {
                    part(gate,8.10,component.elevation+.18,.25,1.18,.88,steel);
                    part(gate,7.60,component.elevation+1.08,.25,.24,.025,blue);
                }
            }
        }
    }
    fill_building_surface_images(mesh,surface_concrete,0U,true);
    return mesh;
}

} // namespace metroplex::graphics
