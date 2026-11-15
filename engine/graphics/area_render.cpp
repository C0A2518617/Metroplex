#include "engine/graphics/area_render.h"
#include "engine/graphics/building_surface_texture.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace metroplex::graphics {
namespace {
using land_use::AreaPoint;
using Color = std::array<float, 4>;
struct Material { Color color; std::uint32_t flags; };

std::uint32_t flags(float reflectivity, float roughness, std::uint32_t texture) {
    const auto byte = [](float value) { return static_cast<std::uint32_t>(std::lround(value * 255.0F)); };
    return 0x80000000U | byte(reflectivity) | (byte(roughness) << 8U) | (texture << 24U);
}
const Material asphalt{{0.50F, 0.50F, 0.47F, 1.0F}, flags(0.01F, 0.96F, 1U)};
const Material concrete{{0.75F, 0.75F, 0.71F, 1.0F}, flags(0.03F, 0.92F, 3U)};
const Material white{{0.89F, 0.89F, 0.84F, 1.0F}, flags(0.03F, 0.86F, 0U)};
const Material bin_body{{0.31F, 0.40F, 0.40F, 1.0F}, flags(0.16F, 0.68F, 0U)};
const Material bin_lid{{0.16F, 0.24F, 0.24F, 1.0F}, flags(0.16F, 0.66F, 0U)};
const Material bin_handle{{0.60F, 0.62F, 0.59F, 1.0F}, flags(0.25F, 0.54F, 0U)};

double ground(const terrain::TerrainHeightfield* terrain, AreaPoint p) {
    if (!terrain) return 0.0;
    const double height = terrain->sample_render_height(p.x, p.z);
    return std::isfinite(height) ? height : 0.0;
}
void vertex(RoadRenderMesh& mesh, AreaPoint p, double height, const Material& material) {
    RoadRenderVertex v{};
    v.position[0] = static_cast<float>(p.x); v.position[1] = static_cast<float>(height);
    v.position[2] = static_cast<float>(p.z);
    std::copy(material.color.begin(), material.color.end(), v.color);
    v.road_coordinates[0] = static_cast<float>(p.x * 0.2);
    v.road_coordinates[1] = static_cast<float>(p.z * 0.2);
    v.road_flags = material.flags;
    mesh.vertices.push_back(v); mesh.structural_values.push_back(0);
}
void triangle(RoadRenderMesh& mesh, const terrain::TerrainHeightfield* terrain,
    AreaPoint a, AreaPoint b, AreaPoint c, const Material& material, double offset) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto p : {a, b, c}) vertex(mesh, p, ground(terrain, p) + offset, material);
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U});
}
double distance2(AreaPoint a, AreaPoint b) {
    return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z);
}
AreaPoint midpoint(AreaPoint a, AreaPoint b) { return {(a.x + b.x) * 0.5, (a.z + b.z) * 0.5}; }

// Subdivide the actual polygon rather than a rectangular ground plane: the
// small triangles sample edited terrain at every vertex and preserve concavity.
void surface(RoadRenderMesh& mesh, const terrain::TerrainHeightfield* terrain,
    AreaPoint a, AreaPoint b, AreaPoint c, const Material& material, unsigned depth = 0U) {
    const double ab = distance2(a, b), bc = distance2(b, c), ca = distance2(c, a);
    if (depth >= 18U || std::max({ab, bc, ca}) <= 16.0) {
        triangle(mesh, terrain, a, b, c, material, 0.045); return;
    }
    if (ab >= bc && ab >= ca) {
        const auto m = midpoint(a, b); surface(mesh, terrain, a, m, c, material, depth + 1U);
        surface(mesh, terrain, m, b, c, material, depth + 1U);
    } else if (bc >= ca) {
        const auto m = midpoint(b, c); surface(mesh, terrain, a, b, m, material, depth + 1U);
        surface(mesh, terrain, a, m, c, material, depth + 1U);
    } else {
        const auto m = midpoint(c, a); surface(mesh, terrain, a, b, m, material, depth + 1U);
        surface(mesh, terrain, m, b, c, material, depth + 1U);
    }
}

double cross(AreaPoint a, AreaPoint b, AreaPoint c) {
    return (b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);
}
bool segment_crosses(AreaPoint a, AreaPoint b, AreaPoint c, AreaPoint d) {
    constexpr double eps = 1.0e-8;
    const double x = cross(a,b,c), y = cross(a,b,d), z = cross(c,d,a), w = cross(c,d,b);
    if (((x > eps && y < -eps) || (x < -eps && y > eps)) &&
        ((z > eps && w < -eps) || (z < -eps && w > eps))) return true;
    const auto on = [eps](AreaPoint p, AreaPoint q, AreaPoint r, double value) {
        return std::abs(value) <= eps && r.x >= std::min(p.x,q.x)-eps &&
            r.x <= std::max(p.x,q.x)+eps && r.z >= std::min(p.z,q.z)-eps && r.z <= std::max(p.z,q.z)+eps;
    };
    return on(a,b,c,x) || on(a,b,d,y) || on(c,d,a,z) || on(c,d,b,w);
}
bool rectangle_inside(std::span<const AreaPoint> polygon, const std::array<AreaPoint, 4>& rect) {
    for (const auto p : rect) if (!land_use::area_contains_point(polygon, p)) return false;
    for (std::size_t i=0; i<polygon.size(); ++i)
        for (std::size_t j=0; j<rect.size(); ++j)
            if (segment_crosses(polygon[i],polygon[(i+1U)%polygon.size()],rect[j],rect[(j+1U)%rect.size()])) return false;
    return true;
}
void quad_on_ground(RoadRenderMesh& mesh, const terrain::TerrainHeightfield* terrain,
    const std::array<AreaPoint, 4>& p, const Material& material, double offset) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto point : p) vertex(mesh, point, ground(terrain, point) + offset, material);
    mesh.indices.insert(mesh.indices.end(), {base,base+1U,base+2U,base,base+2U,base+3U});
}

struct Frame {
    AreaPoint origin, u, v;
    AreaPoint point(double x, double z) const { return {origin.x + u.x*x + v.x*z, origin.z + u.z*x + v.z*z}; }
    std::array<AreaPoint, 4> rect(double x0, double z0, double x1, double z1) const {
        return {point(x0,z0),point(x1,z0),point(x1,z1),point(x0,z1)};
    }
};
void box(RoadRenderMesh& mesh, const Frame& frame, const terrain::TerrainHeightfield* terrain,
    double x0, double z0, double x1, double z1, double bottom, double height, const Material& material) {
    const auto p = frame.rect(x0,z0,x1,z1);
    // Each side's base follows the local ground, while tops remain parallel.
    std::array<double,4> h{};
    for (std::size_t i=0; i<4U; ++i) h[i] = ground(terrain,p[i]) + bottom;
    for (std::size_t i=0; i<4U; ++i) {
        const auto j = (i+1U)%4U;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(mesh,p[i],h[i],material); vertex(mesh,p[j],h[j],material);
        vertex(mesh,p[j],h[j]+height,material); vertex(mesh,p[i],h[i]+height,material);
        mesh.indices.insert(mesh.indices.end(), {base,base+1U,base+2U,base,base+2U,base+3U});
    }
    quad_on_ground(mesh,terrain,p,material,bottom+height);
}
} // namespace

RoadRenderMesh build_area_mesh(const land_use::PlacedArea& area, const terrain::TerrainHeightfield* terrain) {
    RoadRenderMesh mesh;
    const auto triangles = land_use::triangulate_area(area.boundary);
    if (triangles.empty() || (area.kind != land_use::AreaKind::Parking && area.kind != land_use::AreaKind::Waste)) return mesh;
    const auto& material = area.kind == land_use::AreaKind::Parking ? asphalt : concrete;
    for (const auto& t : triangles)
        surface(mesh,terrain,area.boundary[t[0]],area.boundary[t[1]],area.boundary[t[2]],material);

    const auto a = area.boundary[0], b = area.boundary[1];
    const double length = std::hypot(b.x-a.x,b.z-a.z);
    const AreaPoint u{(b.x-a.x)/length,(b.z-a.z)/length};
    const Frame frame{a,u,{-u.z,u.x}};
    double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
    double min_z = min_x, max_z = -min_x;
    for (const auto p : area.boundary) {
        const double dx=p.x-a.x,dz=p.z-a.z, x=dx*u.x+dz*u.z, z=dx*frame.v.x+dz*frame.v.z;
        min_x=std::min(min_x,x); max_x=std::max(max_x,x); min_z=std::min(min_z,z); max_z=std::max(max_z,z);
    }
    if (area.kind == land_use::AreaKind::Parking) {
        // 2.5 m bays in rows separated by a 6 m driving aisle. Lines are
        // accepted only when their full width remains inside the boundary.
        for (double z=min_z+0.45; z+5.0<max_z; z+=11.0) {
            for (double x=min_x+0.45; x<max_x; x+=2.5) {
                const auto stripe=frame.rect(x-0.055,z,x+0.055,z+5.0);
                if (rectangle_inside(area.boundary,stripe)) quad_on_ground(mesh,terrain,stripe,white,0.065);
                const auto end=frame.rect(x,z+4.89,x+2.5,z+5.0);
                if (rectangle_inside(area.boundary,end)) quad_on_ground(mesh,terrain,end,white,0.065);
                const auto stop=frame.rect(x+0.42,z+4.28,x+2.08,z+4.50);
                if (rectangle_inside(area.boundary,stop)) box(mesh,frame,terrain,x+0.42,z+4.28,x+2.08,z+4.50,0.05,0.13,concrete);
            }
        }
    } else {
        // A row of lidded collection containers, with contrasting lid and
        // handle. Small polygons still receive paving even if no bin fits.
        unsigned count=0;
        for (double z=min_z+0.55; z+1.0<max_z && count<12U; z+=1.55) {
            for (double x=min_x+0.55; x+1.30<max_x && count<12U; x+=1.75) {
                const auto footprint=frame.rect(x,z,x+1.3,z+1.0);
                if (!rectangle_inside(area.boundary,footprint)) continue;
                box(mesh,frame,terrain,x+0.08,z+0.08,x+1.22,z+0.92,0.05,0.85,bin_body);
                box(mesh,frame,terrain,x,z,x+1.30,z+1.0,0.90,0.12,bin_lid);
                box(mesh,frame,terrain,x+0.49,z+0.06,x+0.81,z+0.13,1.02,0.06,bin_handle);
                ++count;
            }
        }
    }
    fill_building_surface_images(mesh,area.kind == land_use::AreaKind::Parking ? surface_paint : surface_plastic);
    return mesh;
}
} // namespace metroplex::graphics
