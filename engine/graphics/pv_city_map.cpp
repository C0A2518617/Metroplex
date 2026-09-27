#include "engine/graphics/pv_city_map.h"

#include "engine/terrain/terrain_material.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <numbers>
#include <vector>

namespace metroplex::graphics {
namespace {

constexpr std::array<char, 8> magic{'M', 'P', 'X', 'P', 'V', '0', '1', '\0'};

template <typename T>
bool read(std::ifstream& stream, T& value) {
    stream.read(reinterpret_cast<char*>(&value), sizeof(value));
    return static_cast<bool>(stream);
}

struct BuildingRecord {
    float x, z, width, depth, angle, height;
    std::uint8_t use;
};
struct LineRecord {
    float x1, z1, x2, z2, width;
    std::uint8_t use;
};

void append_vertex(RoadRenderMesh& mesh, float x, float y, float z,
    std::uint8_t visual, std::uint32_t seed) {
    RoadRenderVertex vertex{};
    vertex.position[0] = x;
    vertex.position[1] = y;
    vertex.position[2] = z;
    vertex.color[0] = visual == 69U ? .11F : 1.0F;
    vertex.color[1] = visual == 69U ? .20F : 1.0F;
    vertex.color[2] = visual == 69U ? .10F : 1.0F;
    vertex.color[3] = 1.0F;
    vertex.asset_material = seed;
    mesh.vertices.push_back(vertex);
    mesh.structural_values.push_back(visual);
}

// Codes 60..68 describe use (R/C/O) and density (Low/Mid/High).
// Each component stays inside the source footprint and height envelope; the
// full-width ground storey preserves parcel coverage even for setback towers.
void append_building(RoadRenderMesh& mesh, const BuildingRecord& b,
    std::uint32_t seed, std::uint32_t city_style) {
    const float cosine = std::cos(b.angle), sine = std::sin(b.angle);
    const float hw = b.width * .5F, hd = b.depth * .5F;
    const bool new_york = city_style == 2U;
    const unsigned legacy_family = b.use == 42U ? 0U : b.use == 46U ? 2U : 1U;
    const unsigned family = b.use >= 60U ? (b.use - 60U) / 3U : legacy_family;
    const unsigned tier = b.use >= 60U ? (b.use - 60U) % 3U :
        b.height < 15.0F ? 0U : b.height < 55.0F ? 1U : 2U;
    const auto visual = static_cast<std::uint8_t>(60U + family * 3U + tier);
    const auto point = [&](float u, float v, float y) {
        append_vertex(mesh, b.x + u * cosine - v * sine, y,
            b.z + u * sine + v * cosine, visual, seed);
    };
    const auto box = [&](float x0, float z0, float x1, float z1,
        float bottom, float top) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        point(x0, z0, bottom); point(x1, z0, bottom);
        point(x1, z1, bottom); point(x0, z1, bottom);
        point(x0, z0, top); point(x1, z0, top);
        point(x1, z1, top); point(x0, z1, top);
        // No invisible bottom faces. Components share this single city batch.
        constexpr std::array<std::uint32_t, 30> indices{
            4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
            1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6,
            3, 0, 4, 3, 4, 7};
        for (const auto index : indices) mesh.indices.push_back(base + index);
    };
    const auto mass = [&](float width, float depth, float bottom, float top) {
        box(-hw * width, -hd * depth, hw * width, hd * depth, bottom, top);
    };
    const float h = b.height;
    if (new_york && h > 400.0F) {
        // The source height includes antennas. Reserve that height above the
        // occupied floors instead of inflating the entire footprint to it.
        const float roof = h * (h > 500.0F ? .775F : .86F);
        mass(1.0F, 1.0F, .12F, roof * .13F);
        if (h > 500.0F) {
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            point(-hw * .91F, -hd * .91F, roof * .13F);
            point(hw * .91F, -hd * .91F, roof * .13F);
            point(hw * .91F, hd * .91F, roof * .13F);
            point(-hw * .91F, hd * .91F, roof * .13F);
            point(-hw * .63F, -hd * .63F, roof);
            point(hw * .63F, -hd * .63F, roof);
            point(hw * .63F, hd * .63F, roof);
            point(-hw * .63F, hd * .63F, roof);
            constexpr std::array<std::uint32_t, 30> tapered{
                4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
                1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6,
                3, 0, 4, 3, 4, 7};
            for (const auto index : tapered) mesh.indices.push_back(base + index);
        } else {
            mass(.90F, .86F, roof * .13F, roof * .56F);
            mass(.69F, .67F, roof * .56F, roof * .82F);
            mass(.46F, .48F, roof * .82F, roof * .94F);
            mass(.24F, .28F, roof * .94F, roof);
        }
        mass(.025F, .025F, roof, h);
    } else if (family == 0U && tier == 0U) {
        if (!new_york && std::min(b.width, b.depth) < 28.0F) {
            // Tokyo detached homes: narrow lots, compact pitched roofs.
            const float eave = h - std::min(h * .25F, std::min(hw, hd) * .45F);
            mass(1.0F, 1.0F, .12F, eave);
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            point(-hw, -hd, eave); point(hw, -hd, eave);
            point(hw, hd, eave); point(-hw, hd, eave);
            point(0.0F, -hd, h); point(0.0F, hd, h);
            constexpr std::array<std::uint32_t, 18> roof{
                0, 4, 1, 3, 2, 5, 0, 3, 5, 0, 5, 4,
                4, 5, 2, 4, 2, 1};
            for (const auto index : roof) mesh.indices.push_back(base + index);
        } else {
            // Row houses: flat roofs and raised street-facing cornices.
            mass(1.0F, 1.0F, .12F, h * .95F);
            box(-hw, -hd, hw, -hd * .82F, h * .95F, h);
            box(-hw * .35F, hd * .20F, hw * .35F, hd * .72F,
                h * .95F, h);
        }
    } else if (family == 0U && tier == 1U) {
        // Apartment slab with a recessed top floor and a stair/elevator core.
        mass(1.0F, 1.0F, .12F, h * .82F);
        mass(.91F, .84F, h * .82F, h * .97F);
        box(-hw * .24F, hd * .12F, hw * .24F, hd * .62F, h * .97F, h);
    } else if (family == 0U) {
        // Residential tower on a broad communal podium; paired rooftop cores.
        mass(1.0F, 1.0F, .12F, h * .13F);
        mass(.83F, .78F, h * .13F, h * .96F);
        box(-hw * .55F, -hd * .33F, -hw * .12F, hd * .33F, h * .96F, h);
        box(hw * .12F, -hd * .33F, hw * .55F, hd * .33F, h * .96F, h);
    } else if (family == 1U && tier == 0U) {
        // Shops: deep flat-roof floorplate, projecting front fascia and plant.
        mass(1.0F, 1.0F, .12F, h * .91F);
        box(-hw, -hd, hw, -hd * .78F, h * .91F, h * .96F);
        box(-hw * .32F, -hd * .05F, hw * .32F, hd * .50F, h * .91F, h);
    } else if (family == 1U && tier == 1U) {
        // Department stores/hotels: substantial street wall with terrace roof.
        mass(1.0F, 1.0F, .12F, h * .75F);
        box(-hw * .86F, -hd * .64F, hw * .86F, hd * .86F, h * .75F, h * .95F);
        mass(.29F, .35F, h * .95F, h);
    } else if (family == 1U) {
        // High commercial buildings keep a retail base and stepped upper mass.
        mass(1.0F, 1.0F, .12F, h * .20F);
        mass(.90F, .84F, h * .20F, h * .73F);
        mass(new_york ? .72F : .80F, .68F, h * .73F, h * .96F);
        mass(.40F, .43F, h * .96F, h);
    } else if (tier == 0U) {
        // Low offices: clean glazed pavilion and a central mechanical lantern.
        mass(1.0F, 1.0F, .12F, h * .94F);
        mass(.56F, .55F, h * .94F, h);
    } else if (tier == 1U) {
        // Office block: grounded lobby and a recessed mechanical top storey.
        mass(1.0F, 1.0F, .12F, h * .17F);
        mass(.96F, .94F, h * .17F, h * .94F);
        mass(.63F, .59F, h * .94F, h);
    } else if (new_york) {
        // Manhattan zoning setbacks give towers their terraced silhouette.
        mass(1.0F, 1.0F, .12F, h * .20F);
        mass(.90F, .90F, h * .20F, h * .65F);
        mass(.73F, .74F, h * .65F, h * .85F);
        mass(.55F, .57F, h * .85F, h * .97F);
        mass(.29F, .32F, h * .97F, h);
    } else {
        // Nishi-Shinjuku towers: broad podiums and tall, restrained crowns.
        mass(1.0F, 1.0F, .12F, h * .12F);
        mass(.85F, .86F, h * .12F, h * .94F);
        mass(.69F, .72F, h * .94F, h);
    }
}

void append_ribbon(RoadRenderMesh& mesh, const LineRecord& line, std::uint32_t seed) {
    const float dx = line.x2 - line.x1, dz = line.z2 - line.z1;
    const float length = std::hypot(dx, dz);
    if (length < 1.0F) return;
    const float nx = -dz / length * line.width * .5F;
    const float nz = dx / length * line.width * .5F;
    const float y = line.use == 20U ? .18F : line.use == 69U ? .08F : line.use == 48U ? .20F :
        line.use == 49U ? .04F : .10F;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(mesh, line.x1 - nx, y, line.z1 - nz, line.use, seed);
    append_vertex(mesh, line.x1 + nx, y, line.z1 + nz, line.use, seed);
    append_vertex(mesh, line.x2 - nx, y, line.z2 - nz, line.use, seed);
    append_vertex(mesh, line.x2 + nx, y, line.z2 + nz, line.use, seed);
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base + 1U, base + 3U, base + 2U});
}

void append_world_box(RoadRenderMesh& mesh, float x0, float z0, float x1, float z1,
    float bottom, float top, std::uint8_t visual, std::uint32_t seed) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const float y : {bottom, top})
        for (const auto& p : std::array<std::array<float, 2>, 4>{{
            {{x0, z0}}, {{x1, z0}}, {{x1, z1}}, {{x0, z1}}}})
            append_vertex(mesh, p[0], y, p[1], visual, seed);
    constexpr std::array<std::uint32_t, 30> indices{
        4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
        1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6,
        3, 0, 4, 3, 4, 7};
    for (const auto index : indices) mesh.indices.push_back(base + index);
}

// The one close Shinjuku cut is centered on O-Guard. Its bridge is deliberately
// authored; the wider Shinjuku--Shibuya flight uses
// the same OSM parcel geometry with inexpensive generic masses.
void append_shinjuku_hero(RoadRenderMesh& mesh) {
    append_world_box(mesh, -359.0F, 1462.0F, -317.0F, 1553.0F,
        7.6F, 8.8F, 48U, 0x34286AU);
    for (const float x : {-359.0F, -317.0F})
        append_world_box(mesh, x - .9F, 1462.0F, x + .9F, 1553.0F,
            5.7F, 10.7F, 48U, 0x17233DU);
    for (const float z : {1466.0F, 1549.0F})
        for (const float x : {-358.0F, -318.0F})
            append_world_box(mesh, x - 1.2F, z - 1.2F, x + 1.2F, z + 1.2F,
                .1F, 7.6F, 48U, 0x17233DU);

}


} // namespace

bool load_pv_city_map(const std::filesystem::path& path, PvCityMap& output,
    std::string* error) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        output = {};
        return false;
    };
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return fail("PV map asset could not be opened");
    std::array<char, 8> found_magic{};
    stream.read(found_magic.data(), static_cast<std::streamsize>(found_magic.size()));
    if (found_magic != magic) return fail("invalid PV map magic");
    std::uint32_t version = 0, buildings = 0, lines = 0, reserved = 0;
    float min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    if (!read(stream, version) || !read(stream, min_x) || !read(stream, min_z) ||
        !read(stream, max_x) || !read(stream, max_z) || !read(stream, buildings) ||
        !read(stream, lines) || !read(stream, reserved))
        return fail("truncated PV map header");
    if (version != 1U || reserved > 2U || buildings == 0U ||
        buildings > 200'000U || lines > 250'000U ||
        !std::isfinite(min_x) || !std::isfinite(min_z) ||
        !std::isfinite(max_x) || !std::isfinite(max_z) ||
        min_x >= max_x || min_z >= max_z)
        return fail("invalid PV map header fields");
    PvCityMap map{};
    auto& mesh = map.overview.overlay;
    mesh.vertices.reserve(static_cast<std::size_t>(buildings) * 24U + static_cast<std::size_t>(lines) * 4U);
    mesh.structural_values.reserve(mesh.vertices.capacity());
    mesh.indices.reserve(static_cast<std::size_t>(buildings) * 90U + static_cast<std::size_t>(lines) * 6U);
    std::vector<BuildingRecord> building_records;
    building_records.reserve(buildings);
    for (std::uint32_t i = 0; i < buildings; ++i) {
        BuildingRecord b{};
        if (!read(stream, b.x) || !read(stream, b.z) || !read(stream, b.width) ||
            !read(stream, b.depth) || !read(stream, b.angle) || !read(stream, b.height) ||
            !read(stream, b.use)) return fail("truncated PV building record");
        if (!std::isfinite(b.x) || !std::isfinite(b.z) || !std::isfinite(b.width) ||
            !std::isfinite(b.depth) || !std::isfinite(b.angle) || !std::isfinite(b.height) ||
            b.width < 2.0F || b.depth < 2.0F || b.height < 2.0F ||
            b.width > 1500.0F || b.depth > 1500.0F || b.height > 550.0F ||
            ((b.use < 42U || b.use > 46U) && (b.use < 60U || b.use > 68U))) return fail("invalid PV building record");
        building_records.push_back(b);
    }
    std::vector<LineRecord> line_records;
    line_records.reserve(lines);
    for (std::uint32_t i = 0; i < lines; ++i) {
        LineRecord line{};
        if (!read(stream, line.x1) || !read(stream, line.z1) ||
            !read(stream, line.x2) || !read(stream, line.z2) ||
            !read(stream, line.width) || !read(stream, line.use))
            return fail("truncated PV line record");
        if (!std::isfinite(line.x1) || !std::isfinite(line.z1) ||
            !std::isfinite(line.x2) || !std::isfinite(line.z2) ||
            !std::isfinite(line.width) || line.width <= 0.0F ||
            line.width > (line.use == 49U ? 30000.0F : 3000.0F) ||
            (line.use != 20U && line.use != 47U && line.use != 48U &&
                line.use != 49U && line.use != 69U))
            return fail("invalid PV line record");
        line_records.push_back(line);
    }
    // The ordinary overview PSO keeps depth read-only. Draw scenery in layers
    // so a wide ground quad can never paint over the roofs and bridges.
    for (const std::uint8_t layer : std::array<std::uint8_t, 5>{49U, 69U, 20U, 47U, 48U}) {
        for (std::uint32_t i = 0; i < lines; ++i) {
            const auto& line = line_records[i];
            if (line.use == layer) append_ribbon(mesh, line, i * 2246822519U);
        }
    }
    for (std::uint32_t i = 0; i < buildings; ++i)
        append_building(mesh, building_records[i],
            (i * 2654435761U & 0x00ffffffU) |
                (reserved == 2U ? 0x01000000U : 0U), reserved);
    if (reserved == 1U && buildings > 1000U)
        append_shinjuku_hero(mesh);
    const float margin = 2400.0F;
    const float x0 = min_x - margin, z0 = min_z - margin;
    const float x1 = max_x + margin, z1 = max_z + margin;
    map.overview.bounds = {x0, z0, x1, z1};
    map.overview.extent = std::max(x1 - x0, z1 - z0);
    map.overview.resolution = 2U;
    map.overview.terrain.vertices = {{{x0, -.02F, z0}}, {{x1, -.02F, z0}},
        {{x0, -.02F, z1}}, {{x1, -.02F, z1}}};
    map.overview.terrain.indices = {0U, 2U, 1U, 1U, 2U, 3U};
    map.overview.terrain_visual.assign(4U, terrain::pack_terrain_visual(
        false, terrain::WaterBodyType::Ocean, 1.0F, .5F));
    map.overview.core_vertex_count = 4U;
    map.overview.core_index_count = 6U;
    map.overview.detail_pages_unrestricted = true;
    map.overview.content_hash = 0x5056434954593031ULL ^
        (static_cast<std::uint64_t>(buildings) << 32U) ^ lines ^ (static_cast<std::uint64_t>(reserved) << 24U);
    map.buildings = buildings;
    map.transport_segments = lines;
    output = std::move(map);
    return true;
}

} // namespace metroplex::graphics
