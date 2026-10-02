#include "engine/graphics/utility_facility_render.h"
#include "engine/ui/player_ui.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    try {
        constexpr auto kind = ui::UtilityFacilityKind::NuclearPowerPlant;
        static_assert(static_cast<unsigned>(kind) == 10U);
        const auto [width, depth] = graphics::utility_facility_render_dimensions(kind);
        require(width == 72.0 && depth == 60.0, "nuclear footprint contract");
        require(ui::validate_command({1, ui::PlaceUtilityFacilityCommand{kind, 0, 0, 0, 20'000}}).success(),
            "real nuclear construction command rejected");
        require(!ui::validate_command({2, ui::PlaceUtilityFacilityCommand{
            static_cast<ui::UtilityFacilityKind>(11), 0, 0, 0, 20'000}}).success(), "unknown facility accepted");
        constexpr double x = 125.0, z = -80.0, rotation = 0.37;
        const auto mesh = graphics::build_utility_facility_mesh(kind, x, z, rotation);
        const auto again = graphics::build_utility_facility_mesh(kind, x, z, rotation);
        const auto preview = graphics::build_utility_facility_preview_mesh(kind, x, z, rotation);
        const auto invalid = graphics::build_utility_facility_preview_mesh(kind, x, z, rotation, nullptr, false);
        require(mesh.vertices.size() > 1000 && mesh.vertices.size() < 60'000 &&
            !mesh.indices.empty() && mesh.indices.size() < 180'000 && mesh.indices.size() % 3 == 0,
            "nuclear fallback is missing or exceeds geometry budget");
        require(mesh.indices == again.indices && mesh.indices == preview.indices && mesh.indices == invalid.indices &&
            mesh.vertices.size() == again.vertices.size() && mesh.vertices.size() == preview.vertices.size() &&
            mesh.vertices.size() == invalid.vertices.size(), "nuclear preview topology differs");
        require(mesh.structural_values.size() == mesh.vertices.size(), "nuclear structural metadata missing");
        double top = 0.0;
        for (const auto index : mesh.indices) require(index < mesh.vertices.size(), "invalid nuclear mesh index");
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            const auto& vertex = mesh.vertices[i];
            const double dx = static_cast<double>(vertex.position[0]) - x;
            const double dz = static_cast<double>(vertex.position[2]) - z;
            const double local_x = dx * std::cos(rotation) + dz * std::sin(rotation);
            const double local_z = -dx * std::sin(rotation) + dz * std::cos(rotation);
            require(std::abs(local_x) <= width * 0.5 + 0.01 && std::abs(local_z) <= depth * 0.5 + 0.01,
                "nuclear geometry escaped placement footprint");
            for (unsigned j = 0; j < 3; ++j)
                require(std::isfinite(vertex.position[j]) && vertex.position[j] == again.vertices[i].position[j] &&
                    vertex.position[j] == preview.vertices[i].position[j] &&
                    vertex.position[j] == invalid.vertices[i].position[j], "nuclear geometry changed between previews");
            require(std::abs(preview.vertices[i].color[3] - 0.48F) < 1.0e-6F &&
                std::abs(invalid.vertices[i].color[3] - 0.58F) < 1.0e-6F && invalid.vertices[i].color[0] >= 0.92F,
                "nuclear placement tint is invalid");
            require((vertex.road_flags & 0x80000000U) != 0 && vertex.road_flags == preview.vertices[i].road_flags,
                "nuclear material metadata missing");
            top = std::max(top, static_cast<double>(vertex.position[1]));
        }
        require(top > 33.0 && top < 34.0, "nuclear containment/cooling silhouette missing");
        std::cout << "Nuclear facility construction and asset-free rendering PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
