#include "engine/graphics/territory_overlay.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace metroplex::graphics {
namespace {
std::uint64_t cell_key(std::int32_t x, std::int32_t z) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) << 32U) | static_cast<std::uint32_t>(x);
}

std::array<float, 3> hsv(float hue, float saturation, float value) noexcept {
    const float h = (hue - std::floor(hue)) * 6.0F;
    const float c = value * saturation, x = c * (1.0F - std::abs(std::fmod(h, 2.0F) - 1.0F)), m = value - c;
    const int sector = static_cast<int>(h) % 6;
    const std::array<std::array<float, 3>, 6> rgb{{{c, x, 0}, {x, c, 0}, {0, c, x}, {0, x, c}, {x, 0, c}, {c, 0, x}}};
    return {rgb[sector][0] + m, rgb[sector][1] + m, rgb[sector][2] + m};
}
} // namespace

std::array<float, 3> municipality_color(regional::MunicipalityId municipality) noexcept {
    // Golden-angle steps keep consecutive ids far apart on the hue wheel.
    return hsv(0.08F + static_cast<float>(municipality) * 0.381966F, 0.62F, 0.94F);
}

RoadRenderMesh territory_overlay_mesh(std::span<const regional::TerritoryCell> cells, double cell_size,
    const terrain::TerrainHeightfield* terrain, std::optional<TerritoryBrushRing> brush) {
    RoadRenderMesh mesh;
    std::optional<terrain::TerrainHeightfield::RenderSampler> sampler;
    if (terrain) sampler.emplace(*terrain);
    // Above parcel ground and the zoning layers so painted land stays visible.
    const auto height = [&sampler](double x, double z, double lift) {
        return static_cast<float>((sampler ? static_cast<double>(sampler->sample(x, z)) : 0.0) + lift);
    };
    // Same winding as the zoning overlay: +x, then +z (counter-clockwise).
    const auto quad = [&](std::array<std::array<double, 2>, 4> corners, std::array<float, 4> color, double lift) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& corner : corners)
            mesh.vertices.push_back({{static_cast<float>(corner[0]), height(corner[0], corner[1], lift),
                static_cast<float>(corner[1])}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };

    std::unordered_map<std::uint64_t, regional::MunicipalityId> owners;
    owners.reserve(cells.size());
    for (const auto& cell : cells) owners.emplace(cell_key(cell.x, cell.z), cell.municipality);
    const auto owner = [&owners](std::int32_t x, std::int32_t z) {
        const auto found = owners.find(cell_key(x, z));
        return found == owners.end() ? regional::MunicipalityId{0} : found->second;
    };
    mesh.vertices.reserve(cells.size() * 8U);
    mesh.indices.reserve(cells.size() * 12U);
    const double edge = std::min(3.0, cell_size * 0.12);
    for (const auto& cell : cells) {
        const auto rgb = municipality_color(cell.municipality);
        const double x0 = cell.x * cell_size, z0 = cell.z * cell_size;
        const double x1 = x0 + cell_size, z1 = z0 + cell_size;
        quad({{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}}, {rgb[0], rgb[1], rgb[2], 0.30F}, 0.20);
        // Boundary strip on each side whose neighbour has another owner.
        const std::array<float, 4> line{rgb[0], rgb[1], rgb[2], 0.92F};
        if (owner(cell.x - 1, cell.z) != cell.municipality) quad({{{x0, z0}, {x0 + edge, z0}, {x0 + edge, z1}, {x0, z1}}}, line, 0.24);
        if (owner(cell.x + 1, cell.z) != cell.municipality) quad({{{x1 - edge, z0}, {x1, z0}, {x1, z1}, {x1 - edge, z1}}}, line, 0.24);
        if (owner(cell.x, cell.z - 1) != cell.municipality) quad({{{x0, z0}, {x1, z0}, {x1, z0 + edge}, {x0, z0 + edge}}}, line, 0.24);
        if (owner(cell.x, cell.z + 1) != cell.municipality) quad({{{x0, z1 - edge}, {x1, z1 - edge}, {x1, z1}, {x0, z1}}}, line, 0.24);
    }
    if (brush && std::isfinite(brush->x) && std::isfinite(brush->z) && std::isfinite(brush->radius) && brush->radius > 0.0) {
        constexpr int segments = 64;
        const double width = std::clamp(brush->radius * 0.04, 0.8, 3.0);
        const std::array<float, 4> color = brush->erase ?
            std::array<float, 4>{0.96F, 0.36F, 0.34F, 0.95F} : std::array<float, 4>{0.97F, 0.98F, 1.0F, 0.95F};
        for (int i = 0; i < segments; ++i) {
            const double a0 = 2.0 * std::numbers::pi * i / segments, a1 = 2.0 * std::numbers::pi * (i + 1) / segments;
            const double r0 = brush->radius - width * 0.5, r1 = brush->radius + width * 0.5;
            quad({{{brush->x + std::cos(a0) * r0, brush->z + std::sin(a0) * r0},
                   {brush->x + std::cos(a0) * r1, brush->z + std::sin(a0) * r1},
                   {brush->x + std::cos(a1) * r1, brush->z + std::sin(a1) * r1},
                   {brush->x + std::cos(a1) * r0, brush->z + std::sin(a1) * r0}}}, color, 0.30);
        }
    }
    return mesh;
}

} // namespace metroplex::graphics
