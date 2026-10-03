#include "engine/graphics/authored_pedestrian.h"

#include "engine/graphics/product_geometry.h"
#include "engine/graphics/road_activity.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string_view>

namespace metroplex::graphics {
namespace {

struct Header {
    char magic[4];
    std::uint32_t version;
    std::uint32_t vertex_count;
    std::uint32_t index_count;
};
struct Vertex {
    float position[3];
    float normal[3];
    float color[4];
    float leg_weight;
    float arm_weight;
};
static_assert(sizeof(Header) == 16U && sizeof(Vertex) == 48U);

bool read_mesh(const std::filesystem::path& path, RoadRenderMesh& output,
    std::string* error) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        if (error) *error = "Cannot open " + path.string();
        return false;
    }
    const auto size = input.tellg();
    input.seekg(0);
    Header header{};
    if (!input.read(reinterpret_cast<char*>(&header), sizeof(header)) ||
        std::string_view(header.magic, 4) != "MNP1" || header.version != 1U ||
        header.vertex_count == 0U || header.vertex_count > 200'000U ||
        header.index_count == 0U || header.index_count > 600'000U ||
        header.index_count % 3U != 0U ||
        size != static_cast<std::streamoff>(sizeof(Header) +
            static_cast<std::uint64_t>(header.vertex_count) * sizeof(Vertex) +
            static_cast<std::uint64_t>(header.index_count) * sizeof(std::uint32_t))) {
        if (error) *error = "Invalid NPC mesh header or size: " + path.string();
        return false;
    }
    output.vertices.reserve(header.vertex_count);
    output.structural_values.reserve(header.vertex_count);
    for (std::uint32_t i = 0; i < header.vertex_count; ++i) {
        Vertex source{};
        if (!input.read(reinterpret_cast<char*>(&source), sizeof(source))) {
            if (error) *error = "Truncated NPC vertices: " + path.string();
            return false;
        }
        const auto finite = [](float value) { return std::isfinite(value); };
        for (const auto value : source.position) if (!finite(value)) return false;
        for (const auto value : source.normal) if (!finite(value)) return false;
        for (const auto value : source.color) if (!finite(value)) return false;
        if (!finite(source.leg_weight) || !finite(source.arm_weight)) return false;
        RoadRenderVertex vertex{};
        for (unsigned axis = 0; axis < 3U; ++axis)
            vertex.position[axis] = source.position[axis];
        for (unsigned channel = 0; channel < 4U; ++channel)
            vertex.color[channel] = source.color[channel];
        vertex.road_profile = product::pack_normal({source.normal[0],
            source.normal[1], source.normal[2]});
        vertex.road_flags = product::smooth_normal_flag;
        // "NPCF": the compact opaque actor shader uses this identity to
        // dither guard-band alpha without replaying the mesh in the blend pass.
        vertex.asset_material = 0x4e504346U;
        vertex.road_coordinates[0] = source.leg_weight;
        vertex.road_coordinates[1] = source.arm_weight;
        output.vertices.push_back(vertex);
        output.structural_values.push_back(road_activity_actor_visual_code);
    }
    output.indices.resize(header.index_count);
    if (!input.read(reinterpret_cast<char*>(output.indices.data()),
            header.index_count * sizeof(std::uint32_t))) {
        if (error) *error = "Truncated NPC indices: " + path.string();
        return false;
    }
    for (const auto index : output.indices) {
        if (index >= header.vertex_count) {
            if (error) *error = "NPC index outside vertex range: " + path.string();
            return false;
        }
    }
    return true;
}

} // namespace

std::shared_ptr<const AuthoredPedestrianSet> load_authored_pedestrian_set(
    const std::filesystem::path& directory, std::string* error) {
    auto set = std::make_shared<AuthoredPedestrianSet>();
    constexpr std::array<const char*, 3> names{"near.mnp", "mid.mnp", "far.mnp"};
    for (std::size_t lod = 0; lod < names.size(); ++lod) {
        auto mesh = std::make_shared<RoadRenderMesh>();
        if (!read_mesh(directory / names[lod], *mesh, error)) return {};
        set->lods[lod] = std::move(mesh);
    }
    return set;
}

} // namespace metroplex::graphics
