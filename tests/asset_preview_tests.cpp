#include "engine/assets/asset_builder.h"
#include "engine/graphics/asset_preview.h"

#include <iostream>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
using metroplex::assets::AssetDocument;
using metroplex::graphics::AssetPreviewLimits;
using metroplex::graphics::RoadRenderMesh;

#define CHECK(expression) do { if (!(expression)) { std::cerr << "asset preview check failed: " << #expression << '\\n'; return 1; } } while (false)

std::filesystem::path write_obj(const std::filesystem::path& root, const std::string& name, const std::string& body) {
    std::filesystem::create_directories(root / "models");
    const auto path = root / "models" / name;
    std::ofstream(path) << body;
    return path;
}
AssetDocument document(std::string path) {
    AssetDocument d{}; d.id = metroplex::assets::make_test_asset_uuid(7); d.name = "preview"; d.mesh_path = std::move(path); d.transform.size = 1.0F; return d;
}
bool loads(const std::filesystem::path& root, AssetDocument d, RoadRenderMesh& mesh, std::string* error = nullptr, AssetPreviewLimits limits = {}) {
    return metroplex::graphics::load_asset_preview_obj(root, d, mesh, error, limits);
}
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / "metroplex_asset_preview_tests";
    std::error_code ec; std::filesystem::remove_all(root, ec); std::filesystem::create_directories(root);
    const auto tri_path = write_obj(root, "tri.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\n vn 0 0 1\nf 1//1 2//1 3//1\n");
    const auto quad = write_obj(root, "quad.obj", "v 0 0 0\nv 1 0 0\nv 1 0 1\nv 0 0 1\nf 1 2 3 4\n");
    const auto negative = write_obj(root, "negative.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf -3 -2 -1\n");
    const auto malformed = write_obj(root, "malformed.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1x 2 3\n");
    const auto out_of_range = write_obj(root, "range.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n");
    const auto degenerate = write_obj(root, "degenerate.obj", "v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\n");
    const auto nonfinite = write_obj(root, "nonfinite.obj", "v 0 0 nan\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

    RoadRenderMesh mesh{}; std::string error;
    CHECK(loads(root, document("models/tri.obj"), mesh, &error) && mesh.indices.size() == 3U);
    RoadRenderMesh repeat{}; CHECK(loads(root, document("models/tri.obj"), repeat) && repeat.indices == mesh.indices && repeat.vertices.size() == mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        for (std::size_t c = 0; c < 3U; ++c) CHECK(mesh.vertices[i].position[c] == repeat.vertices[i].position[c]);
        for (std::size_t c = 0; c < 4U; ++c) CHECK(mesh.vertices[i].color[c] == repeat.vertices[i].color[c]);
        CHECK(mesh.vertices[i].road_profile == repeat.vertices[i].road_profile && mesh.vertices[i].road_flags == repeat.vertices[i].road_flags);
    }
    CHECK(loads(root, document("models/quad.obj"), mesh) && mesh.indices.size() == 6U);
    CHECK(loads(root, document("models/negative.obj"), mesh) && mesh.indices.size() == 3U);
    for (const auto& path : {malformed, out_of_range, degenerate, nonfinite}) { RoadRenderMesh unchanged{}; unchanged.indices = {9U, 8U, 7U}; const auto before = unchanged.indices; CHECK(!loads(root, document(std::filesystem::relative(path, root).string()), unchanged)); CHECK(unchanged.indices == before); }
    auto unsafe = document(tri_path.string()); CHECK(!loads(root, unsafe, mesh));
    auto traversal = document("../tri.obj"); CHECK(!loads(root, traversal, mesh));
    auto transform = document("models/tri.obj"); transform.transform.size = 2.0F; transform.transform.ground_offset = 3.0F; transform.transform.orientation_degrees = 90.0F; CHECK(loads(root, transform, mesh)); CHECK(std::abs(mesh.vertices[0].position[1] - 3.0F) < 1.0e-5F); CHECK(std::abs(mesh.vertices[1].position[0]) < 1.0e-5F && std::abs(mesh.vertices[1].position[2] - 2.0F) < 1.0e-5F);
    auto caps = AssetPreviewLimits{}; caps.max_input_bytes = 1U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 4U; CHECK(!loads(root, document("models/quad.obj"), mesh, nullptr, caps)); caps = {}; caps.max_indices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 0U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps));
    std::filesystem::remove_all(root, ec);
    return 0;
}
