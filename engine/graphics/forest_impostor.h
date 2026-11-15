#pragma once

#include "engine/graphics/color_space.h"
#include "engine/graphics/forest_lod.h"

#include <numbers>
#include <span>

namespace metroplex::graphics {

inline constexpr unsigned forest_impostor_size = 32;
inline constexpr unsigned forest_impostor_azimuths = 8;
inline constexpr unsigned forest_impostor_elevations = 3;
inline constexpr unsigned forest_impostor_mips = 6;
inline constexpr float forest_impostor_extent_scale = 1.15F;

using ForestImpostorImage = std::vector<std::vector<std::byte>>;

// Rasterize the same inclined, masked cards used by the Mid tree. Each camera
// direction has its own depth buffer, so empty space and the visible layers
// come from the mesh. Bake only pigment and local occlusion; sunlight and the
// season are evaluated by the same lighting code as the full tree.
inline ForestImpostorImage bake_forest_impostor(const RoadRenderMesh& tree,
    const ForestBillboardProfile& profile, unsigned azimuth, unsigned elevation,
    std::span<const std::byte> leaf_pixels, unsigned leaf_size, bool pine) {
    constexpr unsigned size = forest_impostor_size * 2;
    using Pixel = std::array<float, 4>;
    struct ProjectedVertex {
        float x, y, depth;
    };
    std::vector<Pixel> covered(size * size);
    std::vector<float> depth(size * size, -1e10F);
    const float yaw = azimuth * (2.F * std::numbers::pi_v<float> / forest_impostor_azimuths);
    const float pitch = elevation * (std::numbers::pi_v<float> * .25F);
    const float sin_yaw = std::sin(yaw), cos_yaw = std::cos(yaw);
    const float sin_pitch = std::sin(pitch), cos_pitch = std::cos(pitch);
    const auto& extent = profile.extent;
    const float half_width = forest_impostor_extent_scale * std::hypot(cos_yaw * extent[0], sin_yaw * extent[2]);
    const float half_height = forest_impostor_extent_scale * std::hypot(
        sin_yaw * sin_pitch * extent[0], cos_pitch * extent[1], cos_yaw * sin_pitch * extent[2]);
    const auto project = [&](const RoadRenderVertex& vertex) {
        const float x = vertex.position[0], y = vertex.position[1] - extent[3], z = vertex.position[2];
        return ProjectedVertex{(.5F + (cos_yaw*x - sin_yaw*z) * (.5F / half_width)) * size,
            (.5F - (sin_yaw*sin_pitch*x + cos_pitch*y + cos_yaw*sin_pitch*z) *
                (.5F / half_height)) * size,
            -sin_yaw*cos_pitch*x + sin_pitch*y - cos_yaw*cos_pitch*z};
    };
    const auto edge = [](ProjectedVertex a, ProjectedVertex b, float x, float y) {
        return (b.x-a.x)*(y-a.y) - (b.y-a.y)*(x-a.x);
    };
    const auto& decode = srgb_byte_decode_table();
    for (std::size_t i = 0; i < tree.indices.size(); i += 3) {
        const auto& a = tree.vertices[tree.indices[i]];
        const auto& b = tree.vertices[tree.indices[i+1]];
        const auto& c = tree.vertices[tree.indices[i+2]];
        const bool leaf = (a.asset_material & (1U << 26U)) != 0;
        const auto pa = project(a), pb = project(b), pc = project(c);
        const float area = edge(pa, pb, pc.x, pc.y);
        if (std::abs(area) < 1e-5F) continue;
        const int min_x = std::max(0, static_cast<int>(std::floor(std::min({pa.x,pb.x,pc.x}))));
        const int min_y = std::max(0, static_cast<int>(std::floor(std::min({pa.y,pb.y,pc.y}))));
        const int max_x = std::min(static_cast<int>(size)-1,
            static_cast<int>(std::floor(std::max({pa.x,pb.x,pc.x}))));
        const int max_y = std::min(static_cast<int>(size)-1,
            static_cast<int>(std::floor(std::max({pa.y,pb.y,pc.y}))));
        for (int y = min_y; y <= max_y; ++y) for (int x = min_x; x <= max_x; ++x) {
            const float wb = edge(pc, pa, x+.5F, y+.5F) / area;
            const float wc = edge(pa, pb, x+.5F, y+.5F) / area;
            const float wa = 1.F - wb - wc;
            if (std::min({wa,wb,wc}) < 0.F) continue;
            const auto index = static_cast<std::size_t>(y) * size + x;
            const float distance = pa.depth*wa + pb.depth*wb + pc.depth*wc;
            if (distance <= depth[index]) continue;
            const auto interpolate = [&](float x, float y, float z) { return wa*x + wb*y + wc*z; };
            auto color = [&](unsigned channel) { return interpolate(a.color[channel], b.color[channel], c.color[channel]); };
            Pixel sample{color(0), color(1), color(2), 1.F};
            if (leaf) {
                const auto texel = [&](unsigned axis) {
                    const float uv = interpolate(a.road_coordinates[axis], b.road_coordinates[axis],
                        c.road_coordinates[axis]) * .5F + .5F;
                    return std::min(leaf_size-1U, static_cast<unsigned>(std::clamp(uv, 0.F, 1.F) * leaf_size));
                };
                const auto tex = (static_cast<std::size_t>(texel(1)) * leaf_size + texel(0)) * 4U;
                if (std::to_integer<unsigned>(leaf_pixels[tex+3]) < (pine ? 45U : 70U)) continue;
                const float local_height = interpolate(a.position[1], b.position[1], c.position[1]);
                const float occlusion = .70F + .30F * std::clamp(
                    .5F + (local_height-extent[3]) * (.5F / extent[1]), 0.F, 1.F);
                for (unsigned channel = 0; channel < 3; ++channel) {
                    const float needle_balance = pine ? (channel == 2 ? 1.35F : 1.55F) : 1.F;
                    sample[channel] = decode[std::to_integer<unsigned>(leaf_pixels[tex+channel])] *
                        (.65F + color(channel)*1.25F) * needle_balance * occlusion;
                }
            }
            depth[index] = distance;
            covered[index] = sample;
        }
    }

    ForestImpostorImage result;
    // Downsample all channels together in premultiplied linear space. A
    // transparent texel contributes neither pigment nor coverage to the mip.
    for (unsigned width = size; width >= 2; width /= 2) {
        const unsigned next_width = width/2;
        std::vector<Pixel> next(next_width * next_width);
        auto& bytes = result.emplace_back(next.size() * 4);
        for (unsigned y = 0; y < next_width; ++y) for (unsigned x = 0; x < next_width; ++x) {
            const unsigned index = y * next_width + x;
            const unsigned first = y * 2 * width + x * 2;
            for (unsigned channel = 0; channel < 4; ++channel) {
                const float value = .25F * (covered[first][channel] + covered[first+1][channel] +
                    covered[first+width][channel] + covered[first+width+1][channel]);
                next[index][channel] = value;
                bytes[index*4+channel] = std::byte{channel == 3 ?
                    static_cast<std::uint8_t>(std::lround(value * 255.F)) : linear_to_srgb_byte(value)};
            }
        }
        covered = std::move(next);
    }
    return result;
}

} // namespace metroplex::graphics
