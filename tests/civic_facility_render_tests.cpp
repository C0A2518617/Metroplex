#include "engine/graphics/civic_facility_render.h"
#include "engine/terrain/terrain_heightfield.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <set>
#include <string_view>

namespace {

bool require(bool condition, std::string_view message) {
    if (!condition) std::cerr << "civic facility render test failed: " << message << '\n';
    return condition;
}

bool equal_mesh(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t index = 0U; index < left.vertices.size(); ++index) {
        const auto& a = left.vertices[index];
        const auto& b = right.vertices[index];
        for (std::size_t component = 0U; component < 3U; ++component)
            if (a.position[component] != b.position[component]) return false;
        for (std::size_t component = 0U; component < 4U; ++component)
            if (a.color[component] != b.color[component]) return false;
        for (std::size_t component = 0U; component < 2U; ++component)
            if (a.road_coordinates[component] != b.road_coordinates[component]) return false;
        if (a.road_profile != b.road_profile || a.road_flags != b.road_flags ||
            a.asset_material != b.asset_material) return false;
    }
    return true;
}

void install_planar_slope(metroplex::terrain::TerrainHeightfield& terrain,
    double slope_x, double slope_z, double offset) {
    auto& page = terrain.ensure_resident({0, 0});
    for (std::uint32_t zi = 0U; zi < page.resolution; ++zi) {
        for (std::uint32_t xi = 0U; xi < page.resolution; ++xi) {
            const double world_x = static_cast<double>(xi) * page.sample_spacing;
            const double world_z = static_cast<double>(zi) * page.sample_spacing;
            page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] =
                static_cast<float>(offset + slope_x * world_x + slope_z * world_z);
        }
    }
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

void set_lattice_height(metroplex::terrain::TerrainHeightfield& terrain,
    double world_x, double world_z, float height) {
    const auto coord = terrain.page_coord(world_x, world_z);
    auto& page = terrain.ensure_resident(coord);
    const double extent = static_cast<double>(page.resolution - 1U) *
        page.sample_spacing;
    const double origin_x = static_cast<double>(coord.x) * extent;
    const double origin_z = static_cast<double>(coord.z) * extent;
    const auto xi = static_cast<std::uint32_t>(std::llround(
        (world_x - origin_x) / page.sample_spacing));
    const auto zi = static_cast<std::uint32_t>(std::llround(
        (world_z - origin_z) / page.sample_spacing));
    if (xi >= page.resolution || zi >= page.resolution) return;
    page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] = height;
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

std::pair<double, double> terrain_extrema(
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    const auto x_steps = static_cast<std::uint32_t>(std::ceil(width * 4.0));
    const auto z_steps = static_cast<std::uint32_t>(std::ceil(depth * 4.0));
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();
    for (std::uint32_t zi = 0U; zi <= z_steps; ++zi) {
        const double local_z = -depth * 0.5 + depth *
            static_cast<double>(zi) / static_cast<double>(z_steps);
        for (std::uint32_t xi = 0U; xi <= x_steps; ++xi) {
            const double local_x = -width * 0.5 + width *
                static_cast<double>(xi) / static_cast<double>(x_steps);
            const double world_x = x + local_x * c - local_z * s;
            const double world_z = z + local_x * s + local_z * c;
            const double height = terrain.sample_render_height(world_x, world_z);
            minimum = std::min(minimum, height);
            maximum = std::max(maximum, height);
        }
    }
    return {minimum, maximum};
}

bool slope_grounding_ok(const metroplex::graphics::RoadRenderMesh& mesh,
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    // append_authored_box emits six independent quads (24 vertices); the
    // foundation is intentionally first so this checks the actual delivered
    // mesh rather than a duplicated grounding calculation.
    if (mesh.vertices.size() < 24U) return false;
    const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
        terrain, x, z, rotation, width, depth);
    double foundation_minimum = std::numeric_limits<double>::infinity();
    double foundation_maximum = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0U; index < 24U; ++index) {
        foundation_minimum = std::min(foundation_minimum,
            static_cast<double>(mesh.vertices[index].position[1]));
        foundation_maximum = std::max(foundation_maximum,
            static_cast<double>(mesh.vertices[index].position[1]));
    }
    if (foundation_minimum > terrain_minimum + 1.0e-4 ||
        foundation_maximum + 1.0e-4 < terrain_maximum) return false;

    // Every authored site/building vertex after the buried skirt must remain
    // on or above the terrain at its own world-space position.
    for (std::size_t index = 24U; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        const double terrain_y = terrain.sample_render_height(
            vertex.position[0], vertex.position[2]);
        if (static_cast<double>(vertex.position[1]) + 1.0e-4 < terrain_y)
            return false;
    }
    return true;
}

bool same_positions(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t index = 0U; index < left.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component) {
            if (left.vertices[index].position[component] !=
                right.vertices[index].position[component]) return false;
        }
    }
    return true;
}

} // namespace

int main() {
    using metroplex::civic::CivicFacility;
    using metroplex::civic::CivicServiceType;
    using metroplex::graphics::build_civic_facility_mesh;
    using metroplex::graphics::build_civic_facility_preview_mesh;

    CivicFacility fire{};
    fire.id = 17U;
    fire.service = CivicServiceType::Fire;
    fire.x = -42.0;
    fire.z = 68.0;
    fire.rotation = 0.23;

    const auto fire_mesh = build_civic_facility_mesh(fire, nullptr);
    if (!require(fire_mesh.vertices.size() >= 2'500U,
            "fire station lost its street-level detail budget") ||
        !require(fire_mesh.vertices.size() <= 6'000U,
            "fire station exceeded its bounded per-facility vertex budget") ||
        !require(fire_mesh.indices.size() >= 4'500U &&
            fire_mesh.indices.size() <= 11'000U,
            "fire station index budget is outside the reviewed range") ||
        !require(fire_mesh.indices.size() % 3U == 0U,
            "fire station geometry is not a triangle list")) return 1;

    std::array<bool, 128U> fire_textures{};
    std::set<std::array<int, 3U>> fire_palette;
    std::set<int> fire_height_steps;
    std::size_t fire_authored_vertices = 0U;
    std::size_t fire_scheduled_window_vertices = 0U;
    std::size_t fire_emissive_vertices = 0U;
    std::size_t fire_textured_ground_vertices = 0U;
    double fire_minimum_local_x = 1.0e9;
    double fire_maximum_local_x = -1.0e9;
    double fire_minimum_local_z = 1.0e9;
    double fire_maximum_local_z = -1.0e9;
    double fire_maximum_y = -1.0e9;
    const double fire_c = std::cos(fire.rotation);
    const double fire_s = std::sin(fire.rotation);
    for (const auto& vertex : fire_mesh.vertices) {
        for (const auto coordinate : vertex.position)
            if (!require(std::isfinite(coordinate),
                    "non-finite fire station vertex position")) return 1;
        for (const auto channel : vertex.color)
            if (!require(std::isfinite(channel),
                    "non-finite fire station vertex colour")) return 1;
        for (const auto coordinate : vertex.road_coordinates)
            if (!require(std::isfinite(coordinate),
                    "non-finite fire station material UV")) return 1;
        const double dx = static_cast<double>(vertex.position[0]) - fire.x;
        const double dz = static_cast<double>(vertex.position[2]) - fire.z;
        const double local_x = dx * fire_c + dz * fire_s;
        const double local_z = -dx * fire_s + dz * fire_c;
        fire_minimum_local_x = std::min(fire_minimum_local_x, local_x);
        fire_maximum_local_x = std::max(fire_maximum_local_x, local_x);
        fire_minimum_local_z = std::min(fire_minimum_local_z, local_z);
        fire_maximum_local_z = std::max(fire_maximum_local_z, local_z);
        fire_maximum_y = std::max(fire_maximum_y,
            static_cast<double>(vertex.position[1]));
        fire_palette.insert({
            static_cast<int>(std::lround(vertex.color[0] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[1] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[2] * 255.0F))});
        fire_height_steps.insert(
            static_cast<int>(std::lround(vertex.position[1] * 100.0F)));
        if ((vertex.road_flags & 0x80000000U) != 0U) {
            ++fire_authored_vertices;
            const auto texture = (vertex.road_flags >> 24U) & 0x7fU;
            fire_textures[texture] = true;
            if (((vertex.road_flags >> 16U) & 0xffU) != 0U)
                ++fire_emissive_vertices;
        }
        if ((vertex.asset_material & (1U << 22U)) != 0U)
            ++fire_scheduled_window_vertices;
        if ((vertex.asset_material & 0x40000000U) != 0U)
            ++fire_textured_ground_vertices;
    }
    if (!require(fire_minimum_local_x >= -9.01 &&
            fire_maximum_local_x <= 9.01 &&
            fire_minimum_local_z >= -7.01 &&
            fire_maximum_local_z <= 7.01,
            "fire station escaped the authoritative 18 x 14 m footprint") ||
        !require(fire_maximum_y >= 12.0 && fire_maximum_y <= 13.0,
            "fire station lost its drill-tower silhouette") ||
        !require(fire_authored_vertices * 100U / fire_mesh.vertices.size() >= 95U,
            "fire station is no longer primarily authored-material geometry") ||
        !require(fire_scheduled_window_vertices >= 500U,
            "fire station lost its scheduled glazing") ||
        !require(fire_emissive_vertices >= 500U,
            "fire station lost restrained night glazing") ||
        !require(fire_textured_ground_vertices >= 40U,
            "fire station lost its textured dispatch yard") ||
        !require(fire_textures[15U] && fire_textures[30U] &&
            fire_textures[32U] && fire_textures[34U] &&
            fire_textures[42U] && fire_textures[44U] && fire_textures[45U],
            "fire station material family is incomplete") ||
        !require(fire_palette.size() >= 16U,
            "fire station palette collapsed into undifferentiated boxes") ||
        !require(fire_height_steps.size() >= 45U,
            "fire station vertical detailing was flattened")) return 1;

    const auto repeated_fire = build_civic_facility_mesh(fire, nullptr);
    if (!require(equal_mesh(fire_mesh, repeated_fire),
            "fire station mesh is not deterministic")) return 1;

    const auto fire_preview = build_civic_facility_preview_mesh(
        CivicServiceType::Fire,
        metroplex::civic::CivicFacilityArchetype::Standard,
        fire.x, fire.z, fire.rotation, nullptr, true);
    if (!require(fire_preview.indices == fire_mesh.indices &&
            fire_preview.vertices.size() == fire_mesh.vertices.size(),
            "placement preview topology differs from the committed fire station"))
        return 1;
    for (std::size_t index = 0U; index < fire_mesh.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component)
            if (!require(fire_preview.vertices[index].position[component] ==
                    fire_mesh.vertices[index].position[component],
                    "placement preview moved fire station geometry")) return 1;
        if (!require(std::abs(fire_preview.vertices[index].color[3] - 0.48F) <
                1.0e-6F,
                "valid fire station preview lost its transparency") ||
            !require(fire_preview.vertices[index].road_flags ==
                    fire_mesh.vertices[index].road_flags &&
                fire_preview.vertices[index].asset_material ==
                    fire_mesh.vertices[index].asset_material,
                "fire station preview lost authored material metadata")) return 1;
    }

    CivicFacility school{};
    school.id = 41U;
    school.service = CivicServiceType::Education;
    school.x = 125.0;
    school.z = -80.0;
    school.rotation = 0.37;

    const auto mesh = build_civic_facility_mesh(school, nullptr);
    if (!require(mesh.vertices.size() >= 2'500U,
            "school lost its street-level detail budget") ||
        !require(mesh.vertices.size() <= 7'500U,
            "school exceeded its bounded per-facility vertex budget") ||
        !require(mesh.indices.size() >= 4'500U && mesh.indices.size() <= 14'000U,
            "school index budget is outside the reviewed range") ||
        !require(mesh.indices.size() % 3U == 0U,
            "school geometry is not a triangle list")) return 1;

    std::array<bool, 128U> textures{};
    std::set<std::array<int, 3U>> palette;
    std::set<int> height_steps;
    std::size_t authored_vertices = 0U;
    std::size_t scheduled_window_vertices = 0U;
    std::size_t emissive_vertices = 0U;
    std::size_t textured_ground_vertices = 0U;
    double minimum_local_x = 1.0e9;
    double maximum_local_x = -1.0e9;
    double minimum_local_z = 1.0e9;
    double maximum_local_z = -1.0e9;
    double maximum_y = -1.0e9;
    const double c = std::cos(school.rotation);
    const double s = std::sin(school.rotation);
    for (const auto& vertex : mesh.vertices) {
        for (const auto coordinate : vertex.position)
            if (!require(std::isfinite(coordinate), "non-finite vertex position")) return 1;
        for (const auto channel : vertex.color)
            if (!require(std::isfinite(channel), "non-finite vertex colour")) return 1;
        for (const auto coordinate : vertex.road_coordinates)
            if (!require(std::isfinite(coordinate), "non-finite material UV")) return 1;
        const double dx = static_cast<double>(vertex.position[0]) - school.x;
        const double dz = static_cast<double>(vertex.position[2]) - school.z;
        const double local_x = dx * c + dz * s;
        const double local_z = -dx * s + dz * c;
        minimum_local_x = std::min(minimum_local_x, local_x);
        maximum_local_x = std::max(maximum_local_x, local_x);
        minimum_local_z = std::min(minimum_local_z, local_z);
        maximum_local_z = std::max(maximum_local_z, local_z);
        maximum_y = std::max(maximum_y, static_cast<double>(vertex.position[1]));
        palette.insert({static_cast<int>(std::lround(vertex.color[0] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[1] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[2] * 255.0F))});
        height_steps.insert(static_cast<int>(std::lround(vertex.position[1] * 100.0F)));
        if ((vertex.road_flags & 0x80000000U) != 0U) {
            ++authored_vertices;
            const auto texture = (vertex.road_flags >> 24U) & 0x7fU;
            textures[texture] = true;
            if (((vertex.road_flags >> 16U) & 0xffU) != 0U) ++emissive_vertices;
        }
        if ((vertex.asset_material & (1U << 22U)) != 0U)
            ++scheduled_window_vertices;
        if ((vertex.asset_material & 0x40000000U) != 0U)
            ++textured_ground_vertices;
    }
    if (!require(minimum_local_x >= -12.01 && maximum_local_x <= 12.01 &&
            minimum_local_z >= -9.01 && maximum_local_z <= 9.01,
            "school escaped the authoritative 24 x 18 m footprint") ||
        !require(maximum_y >= 9.0 && maximum_y <= 10.0,
            "school silhouette lost its three-storey height") ||
        !require(authored_vertices * 100U / mesh.vertices.size() >= 95U,
            "school is no longer primarily authored-material geometry") ||
        !require(scheduled_window_vertices >= 900U,
            "school lost individual scheduled glazing") ||
        !require(emissive_vertices >= 900U,
            "school lost restrained night glazing") ||
        !require(textured_ground_vertices >= 24U,
            "school lost its textured yard") ||
        !require(textures[15U] && textures[31U] && textures[32U] &&
            textures[34U] && textures[40U] && textures[44U],
            "school material family is incomplete") ||
        !require(palette.size() >= 14U,
            "school palette collapsed into undifferentiated boxes") ||
        !require(height_steps.size() >= 35U,
            "school vertical detailing was flattened")) return 1;

    const auto repeated = build_civic_facility_mesh(school, nullptr);
    if (!require(equal_mesh(mesh, repeated), "school mesh is not deterministic")) return 1;

    const auto preview = build_civic_facility_preview_mesh(
        CivicServiceType::Education,
        metroplex::civic::CivicFacilityArchetype::Standard,
        school.x, school.z, school.rotation, nullptr, true);
    if (!require(preview.indices == mesh.indices &&
            preview.vertices.size() == mesh.vertices.size(),
            "placement preview topology differs from the committed school")) return 1;
    for (std::size_t index = 0U; index < mesh.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component)
            if (!require(preview.vertices[index].position[component] ==
                    mesh.vertices[index].position[component],
                    "placement preview moved school geometry")) return 1;
        if (!require(std::abs(preview.vertices[index].color[3] - 0.48F) < 1.0e-6F,
                "valid school preview lost its transparency") ||
            !require(preview.vertices[index].road_flags == mesh.vertices[index].road_flags &&
                preview.vertices[index].asset_material == mesh.vertices[index].asset_material,
                "school preview lost authored material metadata")) return 1;
    }

    school.rotation += 1.57079632679489661923;
    const auto rotated = build_civic_facility_mesh(school, nullptr);
    double rotated_min_x = 1.0e9;
    double rotated_max_x = -1.0e9;
    double rotated_min_z = 1.0e9;
    double rotated_max_z = -1.0e9;
    const double rotated_c = std::cos(school.rotation);
    const double rotated_s = std::sin(school.rotation);
    for (const auto& vertex : rotated.vertices) {
        const double dx = static_cast<double>(vertex.position[0]) - school.x;
        const double dz = static_cast<double>(vertex.position[2]) - school.z;
        const double local_x = dx * rotated_c + dz * rotated_s;
        const double local_z = -dx * rotated_s + dz * rotated_c;
        rotated_min_x = std::min(rotated_min_x, local_x);
        rotated_max_x = std::max(rotated_max_x, local_x);
        rotated_min_z = std::min(rotated_min_z, local_z);
        rotated_max_z = std::max(rotated_max_z, local_z);
    }
    if (!require(rotated_min_x >= -12.01 && rotated_max_x <= 12.01 &&
            rotated_min_z >= -9.01 && rotated_max_z <= 9.01 &&
            rotated_min_x <= -11.99 && rotated_max_x >= 11.99 &&
            rotated_min_z <= -8.99 && rotated_max_z >= 8.99,
            "rotated school no longer preserves its footprint")) return 1;

    CivicFacility police{};
    police.id = 53U;
    police.service = CivicServiceType::Police;
    police.x = -42.0;
    police.z = 68.0;
    police.rotation = -0.29;

    const auto police_mesh = build_civic_facility_mesh(police, nullptr);
    if (!require(police_mesh.vertices.size() >= 2'500U,
            "police station lost its street-level detail budget") ||
        !require(police_mesh.vertices.size() <= 6'500U,
            "police station exceeded its bounded per-facility vertex budget") ||
        !require(police_mesh.indices.size() >= 4'300U &&
            police_mesh.indices.size() <= 12'000U,
            "police station index budget is outside the reviewed range") ||
        !require(police_mesh.indices.size() % 3U == 0U,
            "police station geometry is not a triangle list")) return 1;

    std::array<bool, 128U> police_textures{};
    std::set<std::array<int, 3U>> police_palette;
    std::set<int> police_height_steps;
    std::size_t police_authored_vertices = 0U;
    std::size_t police_scheduled_window_vertices = 0U;
    std::size_t police_emissive_vertices = 0U;
    std::size_t police_textured_ground_vertices = 0U;
    double police_minimum_local_x = 1.0e9;
    double police_maximum_local_x = -1.0e9;
    double police_minimum_local_z = 1.0e9;
    double police_maximum_local_z = -1.0e9;
    double police_maximum_y = -1.0e9;
    const double police_c = std::cos(police.rotation);
    const double police_s = std::sin(police.rotation);
    for (const auto& vertex : police_mesh.vertices) {
        for (const auto coordinate : vertex.position)
            if (!require(std::isfinite(coordinate),
                    "non-finite police station vertex position")) return 1;
        for (const auto channel : vertex.color)
            if (!require(std::isfinite(channel),
                    "non-finite police station vertex colour")) return 1;
        for (const auto coordinate : vertex.road_coordinates)
            if (!require(std::isfinite(coordinate),
                    "non-finite police station material UV")) return 1;
        const double dx = static_cast<double>(vertex.position[0]) - police.x;
        const double dz = static_cast<double>(vertex.position[2]) - police.z;
        const double local_x = dx * police_c + dz * police_s;
        const double local_z = -dx * police_s + dz * police_c;
        police_minimum_local_x = std::min(police_minimum_local_x, local_x);
        police_maximum_local_x = std::max(police_maximum_local_x, local_x);
        police_minimum_local_z = std::min(police_minimum_local_z, local_z);
        police_maximum_local_z = std::max(police_maximum_local_z, local_z);
        police_maximum_y = std::max(
            police_maximum_y, static_cast<double>(vertex.position[1]));
        police_palette.insert({
            static_cast<int>(std::lround(vertex.color[0] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[1] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[2] * 255.0F))});
        police_height_steps.insert(
            static_cast<int>(std::lround(vertex.position[1] * 100.0F)));
        if ((vertex.road_flags & 0x80000000U) != 0U) {
            ++police_authored_vertices;
            const auto texture = (vertex.road_flags >> 24U) & 0x7fU;
            police_textures[texture] = true;
            if (((vertex.road_flags >> 16U) & 0xffU) != 0U)
                ++police_emissive_vertices;
        }
        if ((vertex.asset_material & (1U << 22U)) != 0U)
            ++police_scheduled_window_vertices;
        if ((vertex.asset_material & 0x40000000U) != 0U)
            ++police_textured_ground_vertices;
    }
    if (!require(police_minimum_local_x >= -8.01 &&
            police_maximum_local_x <= 8.01 &&
            police_minimum_local_z >= -7.01 &&
            police_maximum_local_z <= 7.01,
            "police station escaped the authoritative 16 x 14 m footprint") ||
        !require(police_maximum_y >= 11.0 && police_maximum_y <= 12.0,
            "police station lost its communications-mast silhouette") ||
        !require(police_authored_vertices * 100U /
                police_mesh.vertices.size() >= 95U,
            "police station is no longer primarily authored-material geometry") ||
        !require(police_scheduled_window_vertices >= 900U,
            "police station lost individual scheduled glazing") ||
        !require(police_emissive_vertices >= 900U,
            "police station lost restrained night glazing") ||
        !require(police_textured_ground_vertices >= 48U,
            "police station lost its textured patrol and public forecourts") ||
        !require(police_textures[1U] && police_textures[3U] &&
            police_textures[15U] && police_textures[29U] &&
            police_textures[30U] && police_textures[32U] &&
            police_textures[34U] && police_textures[44U],
            "police station material family is incomplete") ||
        !require(police_palette.size() >= 17U,
            "police station palette collapsed into undifferentiated boxes") ||
        !require(police_height_steps.size() >= 55U,
            "police station vertical detailing was flattened")) return 1;

    const auto repeated_police = build_civic_facility_mesh(police, nullptr);
    if (!require(equal_mesh(police_mesh, repeated_police),
            "police station mesh is not deterministic")) return 1;

    const auto police_preview = build_civic_facility_preview_mesh(
        CivicServiceType::Police,
        metroplex::civic::CivicFacilityArchetype::Standard,
        police.x, police.z, police.rotation, nullptr, true);
    if (!require(police_preview.indices == police_mesh.indices &&
            police_preview.vertices.size() == police_mesh.vertices.size(),
            "placement preview topology differs from the committed police station"))
        return 1;
    for (std::size_t index = 0U; index < police_mesh.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component)
            if (!require(police_preview.vertices[index].position[component] ==
                    police_mesh.vertices[index].position[component],
                    "placement preview moved police station geometry")) return 1;
        if (!require(std::abs(police_preview.vertices[index].color[3] - 0.48F) <
                1.0e-6F,
                "valid police station preview lost its transparency") ||
            !require(police_preview.vertices[index].road_flags ==
                    police_mesh.vertices[index].road_flags &&
                police_preview.vertices[index].asset_material ==
                    police_mesh.vertices[index].asset_material,
                "police station preview lost authored material metadata")) return 1;
    }

    CivicFacility healthcare{};
    healthcare.id = 67U;
    healthcare.service = CivicServiceType::Healthcare;
    healthcare.x = 86.0;
    healthcare.z = 34.0;
    healthcare.rotation = 0.41;

    const auto healthcare_mesh = build_civic_facility_mesh(healthcare, nullptr);
    if (!require(healthcare_mesh.vertices.size() >= 4'000U,
            "healthcare facility lost its street-level detail budget") ||
        !require(healthcare_mesh.vertices.size() <= 8'000U,
            "healthcare facility exceeded its bounded per-facility vertex budget") ||
        !require(healthcare_mesh.indices.size() >= 7'000U &&
            healthcare_mesh.indices.size() <= 15'000U,
            "healthcare facility index budget is outside the reviewed range") ||
        !require(healthcare_mesh.indices.size() % 3U == 0U,
            "healthcare facility geometry is not a triangle list")) return 1;

    std::array<bool, 128U> healthcare_textures{};
    std::set<std::array<int, 3U>> healthcare_palette;
    std::set<int> healthcare_height_steps;
    std::size_t healthcare_authored_vertices = 0U;
    std::size_t healthcare_scheduled_window_vertices = 0U;
    std::size_t healthcare_emissive_vertices = 0U;
    std::size_t healthcare_textured_ground_vertices = 0U;
    double healthcare_minimum_local_x = 1.0e9;
    double healthcare_maximum_local_x = -1.0e9;
    double healthcare_minimum_local_z = 1.0e9;
    double healthcare_maximum_local_z = -1.0e9;
    double healthcare_maximum_y = -1.0e9;
    const double healthcare_c = std::cos(healthcare.rotation);
    const double healthcare_s = std::sin(healthcare.rotation);
    for (const auto& vertex : healthcare_mesh.vertices) {
        for (const auto coordinate : vertex.position)
            if (!require(std::isfinite(coordinate),
                    "non-finite healthcare facility vertex position")) return 1;
        for (const auto channel : vertex.color)
            if (!require(std::isfinite(channel),
                    "non-finite healthcare facility vertex colour")) return 1;
        for (const auto coordinate : vertex.road_coordinates)
            if (!require(std::isfinite(coordinate),
                    "non-finite healthcare facility material UV")) return 1;
        const double dx = static_cast<double>(vertex.position[0]) - healthcare.x;
        const double dz = static_cast<double>(vertex.position[2]) - healthcare.z;
        const double local_x = dx * healthcare_c + dz * healthcare_s;
        const double local_z = -dx * healthcare_s + dz * healthcare_c;
        healthcare_minimum_local_x = std::min(healthcare_minimum_local_x, local_x);
        healthcare_maximum_local_x = std::max(healthcare_maximum_local_x, local_x);
        healthcare_minimum_local_z = std::min(healthcare_minimum_local_z, local_z);
        healthcare_maximum_local_z = std::max(healthcare_maximum_local_z, local_z);
        healthcare_maximum_y = std::max(
            healthcare_maximum_y, static_cast<double>(vertex.position[1]));
        healthcare_palette.insert({
            static_cast<int>(std::lround(vertex.color[0] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[1] * 255.0F)),
            static_cast<int>(std::lround(vertex.color[2] * 255.0F))});
        healthcare_height_steps.insert(
            static_cast<int>(std::lround(vertex.position[1] * 100.0F)));
        if ((vertex.road_flags & 0x80000000U) != 0U) {
            ++healthcare_authored_vertices;
            const auto texture = (vertex.road_flags >> 24U) & 0x7fU;
            healthcare_textures[texture] = true;
            if (((vertex.road_flags >> 16U) & 0xffU) != 0U)
                ++healthcare_emissive_vertices;
        }
        if ((vertex.asset_material & (1U << 22U)) != 0U)
            ++healthcare_scheduled_window_vertices;
        if ((vertex.asset_material & 0x40000000U) != 0U)
            ++healthcare_textured_ground_vertices;
    }
    if (!require(healthcare_minimum_local_x >= -11.01 &&
            healthcare_maximum_local_x <= 11.01 &&
            healthcare_minimum_local_z >= -10.01 &&
            healthcare_maximum_local_z <= 10.01,
            "healthcare facility escaped the authoritative 22 x 20 m footprint") ||
        !require(healthcare_maximum_y >= 10.0 && healthcare_maximum_y <= 10.5,
            "healthcare facility lost its ward and roof-plant silhouette") ||
        !require(healthcare_authored_vertices * 100U /
                healthcare_mesh.vertices.size() >= 98U,
            "healthcare facility is no longer primarily authored-material geometry") ||
        !require(healthcare_scheduled_window_vertices >= 2'000U,
            "healthcare facility lost individual 24-hour scheduled glazing") ||
        !require(healthcare_emissive_vertices >= 2'000U,
            "healthcare facility lost restrained night glazing") ||
        !require(healthcare_textured_ground_vertices >= 72U,
            "healthcare facility lost its textured public and ambulance forecourts") ||
        !require(healthcare_textures[3U] && healthcare_textures[15U] &&
            healthcare_textures[30U] && healthcare_textures[32U] &&
            healthcare_textures[34U] && healthcare_textures[42U] &&
            healthcare_textures[44U],
            "healthcare facility material family is incomplete") ||
        !require(healthcare_palette.size() >= 18U,
            "healthcare facility palette collapsed into undifferentiated boxes") ||
        !require(healthcare_height_steps.size() >= 55U,
            "healthcare facility vertical detailing was flattened")) return 1;

    const auto repeated_healthcare = build_civic_facility_mesh(healthcare, nullptr);
    if (!require(equal_mesh(healthcare_mesh, repeated_healthcare),
            "healthcare facility mesh is not deterministic")) return 1;

    const auto healthcare_preview = build_civic_facility_preview_mesh(
        CivicServiceType::Healthcare,
        metroplex::civic::CivicFacilityArchetype::Standard,
        healthcare.x, healthcare.z, healthcare.rotation, nullptr, true);
    if (!require(healthcare_preview.indices == healthcare_mesh.indices &&
            healthcare_preview.vertices.size() == healthcare_mesh.vertices.size(),
            "placement preview topology differs from the committed healthcare facility"))
        return 1;
    for (std::size_t index = 0U; index < healthcare_mesh.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component)
            if (!require(healthcare_preview.vertices[index].position[component] ==
                    healthcare_mesh.vertices[index].position[component],
                    "placement preview moved healthcare facility geometry")) return 1;
        if (!require(std::abs(healthcare_preview.vertices[index].color[3] - 0.48F) <
                1.0e-6F,
                "valid healthcare facility preview lost its transparency") ||
            !require(healthcare_preview.vertices[index].road_flags ==
                    healthcare_mesh.vertices[index].road_flags &&
                healthcare_preview.vertices[index].asset_material ==
                    healthcare_mesh.vertices[index].asset_material,
                "healthcare preview lost authored material metadata")) return 1;
    }

    // Regression: all four rigid public facilities must use the complete
    // rotated footprint when grounding.  The centre of this planar fixture is
    // deliberately lower than one corner, reproducing the former floating /
    // terrain-clipping placement without depending on procedural noise.
    metroplex::terrain::TerrainConfig slope_config{};
    slope_config.resolution = 129U;
    slope_config.sample_spacing = 1.0;
    slope_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    slope_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield slope_terrain(slope_config);
    install_planar_slope(slope_terrain, 0.025, 0.018, -1.0);
    constexpr double slope_x = 64.0;
    constexpr double slope_z = 64.0;
    constexpr double slope_rotation = 0.61;
    constexpr std::array slope_services{
        CivicServiceType::Fire, CivicServiceType::Police,
        CivicServiceType::Healthcare, CivicServiceType::Education};
    constexpr std::array<std::pair<double, double>, 4U> slope_dimensions{{
        {18.0,14.0}, {16.0,14.0}, {22.0,20.0}, {24.0,18.0}}};
    for (std::size_t index = 0U; index < slope_services.size(); ++index) {
        CivicFacility facility{};
        facility.id = 100U + index;
        facility.service = slope_services[index];
        facility.archetype = metroplex::civic::CivicFacilityArchetype::Standard;
        facility.x = slope_x;
        facility.z = slope_z;
        facility.rotation = slope_rotation;
        const auto [width, depth] = slope_dimensions[index];
        const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
            slope_terrain, slope_x, slope_z, slope_rotation, width, depth);
        const double centre_height = slope_terrain.sample_render_height(
            slope_x, slope_z);
        const auto grounded = build_civic_facility_mesh(
            facility, &slope_terrain);
        if (!require(terrain_maximum - centre_height > 0.20,
                "slope fixture no longer exercises the centre-sample failure") ||
            !require(terrain_maximum - terrain_minimum < 2.5,
                "slope fixture exceeds the legal facility placement relief") ||
            !require(slope_grounding_ok(grounded, slope_terrain, slope_x,
                slope_z, slope_rotation, width, depth),
                "public facility foundation does not safely cover rotated slope"))
            return 1;
        const auto slope_preview = build_civic_facility_preview_mesh(
            facility.service, facility.archetype, facility.x, facility.z,
            facility.rotation, &slope_terrain, true);
        if (!require(same_positions(grounded, slope_preview),
                "public facility preview and committed grounding diverged")) return 1;
    }

    // A lattice-aligned spike lies between the old rotated 0.5 m sample
    // points: that implementation observed only about 29% of its height.  A
    // matching pit verifies the other half of the foundation envelope.
    metroplex::terrain::TerrainConfig isolated_config{};
    isolated_config.resolution = 257U;
    isolated_config.sample_spacing = 0.5;
    isolated_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    isolated_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield isolated_terrain(isolated_config);
    constexpr double peak_x = 68.5;
    constexpr double peak_z = 65.0;
    constexpr double pit_x = 59.5;
    constexpr double pit_z = 63.0;
    constexpr float peak_height = 2.4F;
    constexpr float pit_height = -2.3F;
    set_lattice_height(isolated_terrain, peak_x, peak_z, peak_height);
    set_lattice_height(isolated_terrain, pit_x, pit_z, pit_height);
    for (std::size_t index = 0U; index < slope_services.size(); ++index) {
        CivicFacility facility{};
        facility.id = 200U + index;
        facility.service = slope_services[index];
        facility.archetype = metroplex::civic::CivicFacilityArchetype::Standard;
        facility.x = slope_x;
        facility.z = slope_z;
        facility.rotation = slope_rotation;
        const auto isolated = build_civic_facility_mesh(
            facility, &isolated_terrain);
        if (!require(isolated.vertices.size() >= 24U,
                "isolated-extrema facility lost its foundation")) return 1;
        double foundation_minimum = std::numeric_limits<double>::infinity();
        double foundation_maximum = -std::numeric_limits<double>::infinity();
        for (std::size_t vertex = 0U; vertex < 24U; ++vertex) {
            foundation_minimum = std::min(foundation_minimum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
            foundation_maximum = std::max(foundation_maximum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
        }
        if (!require(foundation_maximum >=
                static_cast<double>(peak_height) + 0.06 - 1.0e-4,
                "public facility missed an interior terrain spike") ||
            !require(foundation_minimum <=
                static_cast<double>(pit_height) - 0.08 + 1.0e-4,
                "public facility missed an interior terrain pit")) return 1;
    }

    metroplex::terrain::TerrainConfig flat_config{};
    flat_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    flat_config.amplitude = 0.0;
    flat_config.sample_spacing = 0.5;
    metroplex::terrain::TerrainHeightfield flat_terrain(flat_config);
    if (!require(equal_mesh(fire_mesh,
            build_civic_facility_mesh(fire, &flat_terrain)),
            "flat terrain changed the established public facility mesh")) return 1;

    std::cout << "fire vertices=" << fire_mesh.vertices.size()
              << " indices=" << fire_mesh.indices.size()
              << " palette=" << fire_palette.size()
              << " height_steps=" << fire_height_steps.size() << '\n'
              << "school vertices=" << mesh.vertices.size()
              << " indices=" << mesh.indices.size()
              << " palette=" << palette.size()
              << " height_steps=" << height_steps.size() << '\n'
              << "police vertices=" << police_mesh.vertices.size()
              << " indices=" << police_mesh.indices.size()
              << " palette=" << police_palette.size()
              << " height_steps=" << police_height_steps.size() << '\n'
              << "healthcare vertices=" << healthcare_mesh.vertices.size()
              << " indices=" << healthcare_mesh.indices.size()
              << " palette=" << healthcare_palette.size()
              << " height_steps=" << healthcare_height_steps.size() << '\n';
    return 0;
}
