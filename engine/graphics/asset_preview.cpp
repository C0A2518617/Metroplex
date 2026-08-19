#include "engine/graphics/asset_preview.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <vector>

namespace metroplex::graphics {
namespace {
struct ObjVertex { float p[3]{}; };
struct ObjNormal { float n[3]{}; };
bool finite3(const float* p) noexcept { return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]); }
bool safe_relative(const std::filesystem::path& p) {
    return !p.empty() && !p.is_absolute() && std::find(p.begin(), p.end(), "..") == p.end();
}
bool contained(const std::filesystem::path& root, const std::filesystem::path& path) {
    auto r = root.begin(), p = path.begin();
    for (; r != root.end() && p != path.end(); ++r, ++p) if (*r != *p) return false;
    return r == root.end();
}
std::uint32_t material_flags(const assets::AssetDocument& document) noexcept {
    const auto* material = document.materials.empty() ? nullptr : &document.materials.front();
    const auto quantize = [](float value, float maximum) { return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0F, maximum) * 255.0F / maximum)); };
    const auto reflectivity = quantize(material == nullptr ? 0.2F : material->reflectivity, 1.0F);
    const auto roughness = quantize(material == nullptr ? 0.65F : material->roughness, 1.0F);
    const auto emission = quantize(material == nullptr ? 0.0F : material->emission, 1.0F);
    return 0x80000000U | reflectivity | (roughness << 8U) | (emission << 16U);
}
void fail(std::string* e, const char* message) { if (e) *e = message; }
}

bool load_asset_preview_obj(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, RoadRenderMesh& output,
    std::string* error, AssetPreviewLimits limits) {
    if (limits.max_input_bytes == 0U || limits.max_vertices == 0U || limits.max_indices == 0U) { fail(error, "invalid preview limits"); return false; }
    auto extension = std::filesystem::path(document.mesh_path).extension().string(); std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!assets::validate(document, error) || extension != ".obj" || !safe_relative(document.mesh_path)) { fail(error, "preview requires a safe relative OBJ path"); return false; }
    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(asset_root, ec);
    const auto source = std::filesystem::weakly_canonical(root / document.mesh_path, ec);
    if (ec || !contained(root, source)) { fail(error, "OBJ escapes asset root"); return false; }
    const auto file_size = std::filesystem::file_size(source, ec);
    if (ec || file_size > limits.max_input_bytes) { fail(error, "OBJ input limit exceeded"); return false; }
    std::ifstream input(source);
    if (!input) { fail(error, "OBJ open failed"); return false; }
    std::vector<ObjVertex> positions;
    std::vector<ObjNormal> normals;
    struct Face { std::array<int, 3> v{}; std::array<int, 3> n{}; };
    std::vector<Face> faces;
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream stream(line); std::string tag; stream >> tag;
        if (tag == "v") {
            ObjVertex v{}; if (!(stream >> v.p[0] >> v.p[1] >> v.p[2]) || !finite3(v.p)) { fail(error, "invalid OBJ vertex"); return false; }
            if (positions.size() >= limits.max_vertices) { fail(error, "OBJ vertex limit exceeded"); return false; }
            positions.push_back(v);
        } else if (tag == "vn") {
            ObjNormal n{}; if (!(stream >> n.n[0] >> n.n[1] >> n.n[2]) || !finite3(n.n)) { fail(error, "invalid OBJ normal"); return false; }
            if (normals.size() >= limits.max_vertices) { fail(error, "OBJ normal limit exceeded"); return false; } normals.push_back(n);
        } else if (tag == "f") {
            std::string token; std::vector<std::pair<int, int>> polygon; while (stream >> token) { if (token.size() > 128U) { fail(error, "OBJ face token too long"); return false; } std::istringstream part(token); std::string vtext, uvtext, ntext; std::getline(part, vtext, '/'); std::getline(part, uvtext, '/'); std::getline(part, ntext, '/'); int vi = 0, ni = 0; try { std::size_t used = 0; vi = std::stoi(vtext, &used); if (used != vtext.size()) throw std::invalid_argument("partial"); if (!ntext.empty()) { used = 0; ni = std::stoi(ntext, &used); if (used != ntext.size()) throw std::invalid_argument("partial"); } } catch (...) { fail(error, "invalid OBJ face"); return false; } if (vi < 0) vi = static_cast<int>(positions.size()) + vi + 1; if (ni < 0) ni = static_cast<int>(normals.size()) + ni + 1; if (vi <= 0 || static_cast<std::size_t>(vi) > positions.size() || ni < 0 || static_cast<std::size_t>(ni) > normals.size()) { fail(error, "OBJ face index out of range"); return false; } polygon.push_back({vi - 1, ni == 0 ? -1 : ni - 1}); }
            if (polygon.size() < 3U) { fail(error, "OBJ face has fewer than three vertices"); return false; }
            for (std::size_t i = 1; i + 1 < polygon.size(); ++i) { if (faces.size() * 3U + 3U > limits.max_indices) { fail(error, "OBJ index limit exceeded"); return false; } faces.push_back({{polygon[0].first, polygon[i].first, polygon[i + 1].first}, {polygon[0].second, polygon[i].second, polygon[i + 1].second}}); }
        }
    }
    if (positions.empty() || faces.empty()) { fail(error, "OBJ has no drawable geometry"); return false; }
    RoadRenderMesh generated{};
    const float angle = document.transform.orientation_degrees * 0.01745329251994329577F;
    const float c = std::cos(angle), s = std::sin(angle), scale = document.transform.size;
    generated.vertices.reserve(faces.size() * 3U); generated.indices.reserve(faces.size() * 3U);
    for (const auto& face : faces) {
        if (generated.vertices.size() + 3U > limits.max_vertices) { fail(error, "preview vertex limit exceeded"); return false; }
        const auto& a = positions[face.v[0]].p; const auto& b = positions[face.v[1]].p; const auto& d = positions[face.v[2]].p;
        const float ax = a[0] * scale, az = a[2] * scale; const float bx = b[0] * scale, bz = b[2] * scale; const float dx = d[0] * scale, dz = d[2] * scale;
        const float p[3][3] = {{ax*c-az*s, a[1]*scale + document.transform.ground_offset, ax*s+az*c}, {bx*c-bz*s, b[1]*scale + document.transform.ground_offset, bx*s+bz*c}, {dx*c-dz*s, d[1]*scale + document.transform.ground_offset, dx*s+dz*c}};
        const float ux=p[1][0]-p[0][0], uy=p[1][1]-p[0][1], uz=p[1][2]-p[0][2], vx=p[2][0]-p[0][0], vy=p[2][1]-p[0][1], vz=p[2][2]-p[0][2]; float normal[3]{uy*vz-uz*vy, uz*vx-ux*vz, ux*vy-uy*vx}; const float length=std::sqrt(normal[0]*normal[0]+normal[1]*normal[1]+normal[2]*normal[2]); if (!(length > 1.0e-7F) || !std::isfinite(length)) { fail(error, "degenerate OBJ face"); return false; } for(float& value:normal)value/=length;
        if (face.n[0] >= 0) { const auto& authored = normals[face.n[0]].n; const float authoredLength=std::sqrt(authored[0]*authored[0]+authored[1]*authored[1]+authored[2]*authored[2]); if (!(authoredLength > 1.0e-7F) || !std::isfinite(authoredLength)) { fail(error, "invalid OBJ face normal"); return false; } normal[0]=authored[0]/authoredLength; normal[1]=authored[1]/authoredLength; normal[2]=authored[2]/authoredLength; }
        const auto base = static_cast<std::uint32_t>(generated.vertices.size());
        const auto packed_material = material_flags(document);
        for (std::size_t corner=0; corner<3U; ++corner) { float shade=0.72F+0.18F*std::abs(normal[1]); generated.vertices.push_back({{p[corner][0],p[corner][1],p[corner][2]}, {shade,shade+0.03F,shade+0.07F,1.0F}, {}, 0U, packed_material}); }
        generated.indices.insert(generated.indices.end(), {base, base + 1U, base + 2U});
    }
    output = std::move(generated);
    return true;
}
} // namespace metroplex::graphics
