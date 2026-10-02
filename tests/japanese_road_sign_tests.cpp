#include "engine/graphics/road_art_contract.h"
#include "engine/graphics/road_render.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <numbers>
#include <vector>

namespace {
using namespace metroplex;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)

struct ScreenPoint { double x, y, depth; };

// Use the same view/projection transform as the renderer, rather than
// deriving an expected horizontal vector from the sign-building formula.
ScreenPoint project(const graphics::RoadCamera& camera,
    const graphics::RoadRenderVertex& vertex) {
    const auto rows = camera.clip_rows(16.0 / 9.0);
    const double point[]{vertex.position[0] - camera.center_x,
        vertex.position[1], vertex.position[2] - camera.center_y, 1.0};
    std::array<double, 4> clip{};
    for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t col = 0; col < 4; ++col)
            clip[row] += rows[row * 4 + col] * point[col];
    return {clip[0] / clip[3], -clip[1] / clip[3], clip[2] / clip[3]};
}

double screen_triangle_area(ScreenPoint a, ScreenPoint b, ScreenPoint c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

int check_sign(graphics::JapaneseRoadSign sign, double yaw, double scale) {
    graphics::RoadCamera front_view{};
    front_view.center_x = 12.0;
    front_view.center_y = -9.0;
    front_view.target_height = scale * 2.22;
    front_view.world_height = scale * 6.0;
    front_view.yaw = yaw;
    front_view.pitch = 1.2;
    front_view.allow_horizon = true;
    const auto front_eye = front_view.eye_position();
    // The caller orients a real sign toward this observer. The test never
    // computes a sign's right vector; legibility is measured on screen.
    const transport::RoadGeometryPoint facing{
        front_eye[0] - front_view.center_x, front_eye[2] - front_view.center_y};
    graphics::RoadRenderMesh mesh;
    graphics::append_japanese_road_sign(mesh, sign,
        {front_view.center_x, front_view.center_y}, 0.0, facing, scale);
    CHECK(mesh.vertices.size() == mesh.structural_values.size());
    std::vector<std::size_t> front, rear;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& vertex = mesh.vertices[i];
        if (((vertex.road_flags >> graphics::road_render_element_shift) & 255U) !=
            graphics::road_japanese_sign_element) continue;
        CHECK((vertex.asset_material & 3U) == static_cast<std::uint32_t>(sign));
        ((vertex.asset_material & graphics::road_japanese_sign_back_marker) ?
            rear : front).push_back(i);
    }
    CHECK(front.size() == 4);
    CHECK(rear.size() == 4);
    const auto corner = [&](const auto& indices, float u, float v) {
        for (const auto index : indices) {
            const auto& vertex = mesh.vertices[index];
            if (vertex.road_coordinates[0] == u && vertex.road_coordinates[1] == v)
                return index;
        }
        return mesh.vertices.size();
    };
    const auto tl = corner(front, 0.F, 0.F), tr = corner(front, 1.F, 0.F);
    const auto bl = corner(front, 0.F, 1.F), br = corner(front, 1.F, 1.F);
    CHECK(tl < mesh.vertices.size() && tr < mesh.vertices.size());
    CHECK(bl < mesh.vertices.size() && br < mesh.vertices.size());
    const auto tl_screen = project(front_view, mesh.vertices[tl]);
    const auto tr_screen = project(front_view, mesh.vertices[tr]);
    const auto bl_screen = project(front_view, mesh.vertices[bl]);
    const auto br_screen = project(front_view, mesh.vertices[br]);
    CHECK(tl_screen.x < tr_screen.x); // P and Japanese text read left to right.
    CHECK(bl_screen.x < br_screen.x);
    CHECK(tl_screen.y < bl_screen.y); // The supplied artwork remains upright.
    CHECK(tr_screen.y < br_screen.y);

    auto rear_view = front_view;
    rear_view.yaw += std::numbers::pi;
    const double facing_length = std::hypot(facing.x, facing.y);
    for (const auto fi : front) {
        const auto& fv = mesh.vertices[fi];
        const auto ri = corner(rear, fv.road_coordinates[0], fv.road_coordinates[1]);
        CHECK(ri < mesh.vertices.size());
        const auto& rv = mesh.vertices[ri];
        // Identical alpha coordinates at corresponding physical corners keep
        // triangle/diamond silhouettes aligned instead of exposing a square
        // rear panel. The nearer rear surface uses only galvanized colour.
        CHECK(std::abs(fv.position[1] - rv.position[1]) < 1.e-6);
        CHECK(std::abs((fv.position[0] - rv.position[0]) -
            facing.x / facing_length * scale * .02) < 3.e-6);
        CHECK(std::abs((fv.position[2] - rv.position[2]) -
            facing.y / facing_length * scale * .02) < 3.e-6);
        CHECK(project(front_view, fv).depth < project(front_view, rv).depth);
        CHECK(project(rear_view, rv).depth < project(rear_view, fv).depth);
    }
    std::size_t face_triangles = 0;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        if (((a.road_flags >> graphics::road_render_element_shift) & 255U) !=
            graphics::road_japanese_sign_element) continue;
        const bool is_rear = (a.asset_material & graphics::road_japanese_sign_back_marker) != 0;
        const auto& view = is_rear ? rear_view : front_view;
        // Direct3D's configured front faces wind clockwise in screen space.
        CHECK(screen_triangle_area(project(view, a),
            project(view, mesh.vertices[mesh.indices[i + 1]]),
            project(view, mesh.vertices[mesh.indices[i + 2]])) > 0.0);
        ++face_triangles;
    }
    CHECK(face_triangles == 4);
    return 0;
}
} // namespace

int main() {
    for (const auto sign : {graphics::JapaneseRoadSign::Stop,
        graphics::JapaneseRoadSign::Crosswalk, graphics::JapaneseRoadSign::RailCrossing,
        graphics::JapaneseRoadSign::Parking}) {
        for (int direction = 0; direction < 8; ++direction) {
            for (const auto scale : {.10, .70, 1.0}) {
                if (check_sign(sign, direction * std::numbers::pi / 4.0, scale)) return 1;
            }
        }
    }
    std::cout << "Japanese road signs: 96 front/rear projection cases passed\n";
    return 0;
}
