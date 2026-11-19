#include "engine/graphics/utility_facility_render.h"
#include "engine/ui/player_ui.h"
#include "engine/utilities/telecommunications.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() {
    try {
        static_assert(static_cast<unsigned>(ui::UtilityFacilityKind::RadioMast) == 16U);
        static_assert(static_cast<unsigned>(ui::UtilityFacilityKind::ServerFarm) == 18U);
        constexpr std::array kinds{ui::UtilityFacilityKind::RadioMast,
            ui::UtilityFacilityKind::TelecomTower, ui::UtilityFacilityKind::ServerFarm};
        for (std::size_t k = 0; k < kinds.size(); ++k) {
            const auto kind = kinds[k];
            const auto spec = utilities::telecom_facility_spec(static_cast<utilities::TelecomFacilityKind>(k));
            const auto [width,depth] = graphics::utility_facility_render_dimensions(kind);
            require(width == spec.width_metres && depth == spec.depth_metres,"telecom placement footprint differs from gameplay spec");
            require(ui::validate_command({1,ui::PlaceUtilityFacilityCommand{kind,125,-80,.37,spec.capacity}}).success(),
                "telecom construction command rejected");
            const auto mesh = graphics::build_utility_facility_mesh(kind,125,-80,.37);
            const auto preview = graphics::build_utility_facility_preview_mesh(kind,125,-80,.37);
            require(mesh.vertices.size() > 300, "telecom mesh has too few vertices");
            require(mesh.vertices.size() < 35000, "telecom mesh exceeds vertex budget");
            require(!mesh.indices.empty(), "telecom mesh has no indices");
            require(mesh.structural_values.size() == mesh.vertices.size(),
                "telecom mesh structural value count differs from vertex count");
            require(mesh.indices == preview.indices, "telecom preview topology differs");
            double top = 0.0;
            for (const auto index : mesh.indices) require(index < mesh.vertices.size(),"invalid telecom mesh index");
            for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
                const auto& vertex = mesh.vertices[v];
                const double dx = vertex.position[0] - 125.0;
                const double dz = vertex.position[2] + 80.0;
                require(std::abs(dx*std::cos(.37)+dz*std::sin(.37)) <= width*.5+.01 &&
                    std::abs(-dx*std::sin(.37)+dz*std::cos(.37)) <= depth*.5+.01,
                    "telecom geometry escaped its placement footprint");
                for (unsigned axis = 0; axis < 3; ++axis)
                    require(std::isfinite(vertex.position[axis]) &&
                        vertex.position[axis] == preview.vertices[v].position[axis], "invalid telecom preview position");
                require(std::abs(preview.vertices[v].color[3]-.48F) < .00001F,"telecom preview tint missing");
                top = std::max(top,static_cast<double>(vertex.position[1]));
            }
            require(top > (k == 0 ? 28.0 : k == 1 ? 64.0 : 11.0), "telecom facility silhouette missing");
        }
        std::cout << "Telecom construction and mesh PASS\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
