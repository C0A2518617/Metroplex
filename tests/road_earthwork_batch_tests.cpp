#include "engine/terrain/terrain_edit.h"
#include <array>
#include <cmath>
#include <iostream>

using namespace metroplex::terrain;

int main() {
    TerrainConfig config;
    config.fixture = TerrainFixture::Flat;
    config.resolution = 33;
    config.water_level = -100.0;
    TerrainHeightfield whole(config), split(config), reversed(config);
    const auto make_plane = [](TerrainHeightfield& field) {
        for (int pz = -2; pz <= 2; ++pz) for (int px = -2; px <= 2; ++px) {
            auto& page = field.ensure_resident({px, pz});
            for (unsigned z = 0; z < page.resolution; ++z)
                for (unsigned x = 0; x < page.resolution; ++x)
                    page.heights[z * page.resolution + x] =
                        static_cast<float>(-0.05 * (pz * 32 + static_cast<int>(z)));
            page.invalidate_state_hash();
        }
    };
    make_plane(whole); make_plane(split); make_plane(reversed);
    TerrainBrush brush{};
    brush.operation = TerrainEditOperation::Slope;
    brush.center_x = 0; brush.center_z = 0;
    brush.end_x = 40; brush.end_z = 0;
    brush.target_height = 3; brush.end_height = 3;
    brush.inner_radius = 4; brush.radius = 18;
    brush.strength = 1; brush.falloff = TerrainBrushFalloff::Linear;
    brush.clamp_to_segment_ends = true;
    auto first = brush, second = brush;
    first.end_x = 20; second.center_x = 20;
    const std::array one{brush};
    const std::array two{first, second};
    const std::array backwards{second, first};
    const auto a = apply_terrain_slope_brushes_batch(whole, one);
    const auto b = apply_terrain_slope_brushes_batch(split, two);
    const auto c = apply_terrain_slope_brushes_batch(reversed, backwards);
    if (!a.success || !b.success || !c.success) return 1;
    for (int x = 0; x <= 40; ++x) {
        const auto left = whole.sample_render_height(x, -4);
        const auto right = whole.sample_render_height(x, 4);
        if (std::abs(left - right) > 1.e-5) return 2;
        for (int z = -18; z <= 18; ++z) {
            const auto h = whole.sample_render_height(x, z);
            if (std::abs(h - split.sample_render_height(x, z)) > 1.e-5 ||
                std::abs(h - reversed.sample_render_height(x, z)) > 1.e-5) return 3;
            // Ignore unmodified ground outside the constructed face.
            if (z >= -12 && z < 12) {
                const auto next = whole.sample_render_height(x, z + 1);
                const double limit = h <= 3.0 && next <= 3.0 ? 0.5 : 2.0 / 3.0;
                if (std::abs(next - h) > limit + 1.e-5) return 4;
            }
        }
    }
    if (!apply_terrain_delta(whole, a.delta, false).success ||
        !apply_terrain_delta(whole, a.delta, true).success) return 5;
    return 0;
}
