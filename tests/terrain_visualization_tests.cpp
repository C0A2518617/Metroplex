#include "engine/graphics/terrain_visualization.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool near(float a, float b, float epsilon = 1.0e-5F) {
    return std::abs(a - b) < epsilon;
}
}

int main() {
    using namespace metroplex::graphics;
    static_assert(static_cast<unsigned>(TerrainVisualizationMode::None) == 0U);
    static_assert(static_cast<unsigned>(TerrainVisualizationMode::Contours) == 1U);
    static_assert(static_cast<unsigned>(TerrainVisualizationMode::Heatmap) == 2U);
    try {
        struct LegendStop { float height; float r, g, b; };
        constexpr std::array stops{
            LegendStop{-50, 22, 52, 79}, LegendStop{0, 36, 110, 112},
            LegendStop{50, 101, 139, 73}, LegendStop{200, 182, 155, 80},
            LegendStop{500, 163, 97, 62}, LegendStop{1500, 216, 210, 186}};
        for (const auto& stop : stops) {
            const auto color = terrain_elevation_color(stop.height);
            require(near(color.r, stop.r / 255) && near(color.g, stop.g / 255) &&
                near(color.b, stop.b / 255), "shader palette must match the elevation legend");
            const auto below = terrain_elevation_color(stop.height - .001F);
            const auto above = terrain_elevation_color(stop.height + .001F);
            require(near(below.r, above.r, .0001F) && near(below.g, above.g, .0001F) &&
                near(below.b, above.b, .0001F), "palette transitions must remain continuous");
        }
        require(near(terrain_elevation_color(-10000).r, stops.front().r / 255) &&
            near(terrain_elevation_color(10000).b, stops.back().b / 255),
            "legend endpoints must clamp beyond the represented range");
        for (float height : {-625.F, -25.F, -5.F, 0.F, 5.F, 25.F, 625.F}) {
            require(terrain_contour_coverage(height, 0) == 0,
                "flat terrain at a contour level must never become solid ink");
            require(terrain_contour_coverage(height, .02F) > .4F,
                "positive and negative world contour levels must align");
        }
        require(near(terrain_contour_line(-5.F, 5.F, .02F),
            terrain_contour_line(5.F, 5.F, .02F)), "contours must be symmetric below world zero");
        require(terrain_contour_coverage(2.5F, .02F) == 0,
            "terrain between contour levels must preserve the material");
        require(terrain_contour_line(5.F, 5.F, 2.F) == 0 &&
            terrain_contour_line(25.F, 25.F, 2.F) > .9F,
            "fine lines must fade while resolvable major lines remain visible");
        require(terrain_contour_coverage(625.F, 200.F) == 0,
            "unresolvable regional lines must also fade away");
        for (int height = -2000; height <= 4000; ++height) {
            const auto color = terrain_elevation_color(static_cast<float>(height));
            require(std::isfinite(color.r) && color.r >= 0 && color.r <= 1 &&
                std::isfinite(color.g) && color.g >= 0 && color.g <= 1 &&
                std::isfinite(color.b) && color.b >= 0 && color.b <= 1,
                "all terrain elevations must yield finite bounded colours");
            for (float footprint : {0.F, .001F, .1F, 2.F, 10.F, 100.F, 1000.F}) {
                const float coverage = terrain_contour_coverage(static_cast<float>(height), footprint);
                require(std::isfinite(coverage) && coverage >= 0 && coverage <= .9F,
                    "screen-footprint filtering must yield finite bounded line opacity");
            }
        }
        std::cout << "terrain visualization shader math contracts passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
