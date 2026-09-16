#include "engine/assets/asset_builder.h"
#include "engine/assets/asset_command.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"

#include <iostream>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <limits>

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
std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
AssetDocument procedural_document(metroplex::assets::AssetObjectKind kind) {
    AssetDocument d{}; d.id=metroplex::assets::make_test_asset_uuid(71); d.name="procedural";
    d.materials.push_back({"Facade","",.1F,.7F,0.0F});
    d.materials.push_back({"Roof","",.2F,.8F,0.0F});
    metroplex::assets::AssetObject object; object.id=1U; object.name="shape"; object.kind=kind;
    object.dimensions={4.0F,6.0F,8.0F}; object.position={0.0F,3.0F,0.0F};
    object.face_materials={0U,0U,0U,0U,1U,0U}; d.objects.push_back(object); return d;
}
}

int main() {
    // Landmark scaling must preserve existing cities and remain bounded even
    // when a loaded save contains an unexpectedly large floor count.
    using metroplex::graphics::growable_skyline_vertical_scale;
    for (std::uint16_t floors=0; floors<=56; ++floors) {
        const float previous=floors>=40
            ? std::min(1.70F,1.15F+static_cast<float>(floors-40)*0.035F) : 1.0F;
        CHECK(std::abs(growable_skyline_vertical_scale(floors)-previous)<0.00001F);
    }
    CHECK(growable_skyline_vertical_scale(58)>growable_skyline_vertical_scale(56));
    CHECK(growable_skyline_vertical_scale(64)>growable_skyline_vertical_scale(58));
    CHECK(growable_skyline_vertical_scale(72)>growable_skyline_vertical_scale(64));
    CHECK(growable_skyline_vertical_scale(65535)<=2.60F);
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
    // Distant facade panels keep their outward surface and material, in all
    // four orientations, while reducing a 24-vertex box to one 4-vertex panel.
    for (int side=0; side<4; ++side) {
        auto panel=procedural_document(metroplex::assets::AssetObjectKind::Box);
        auto& object=panel.objects.front();
        object.dimensions={1.2F,1.6F,.08F};
        object.rotation_degrees[1]=static_cast<float>(side)*90.0F;
        const float angle=static_cast<float>(side)*1.57079632679F;
        object.position={5.0F*std::sin(angle),3.0F,5.0F*std::cos(angle)};
        RoadRenderMesh full, compact;
        AssetPreviewLimits limits; limits.compact_facade_panels=true;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,panel,full,&error));
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,panel,compact,&error,limits));
        CHECK(full.vertices.size()==24U && compact.vertices.size()==4U);
        for (const auto& vertex:compact.vertices) {
            const auto found=std::find_if(full.vertices.begin(),full.vertices.end(),[&](const auto& other) {
                return std::equal(std::begin(vertex.position),std::end(vertex.position),std::begin(other.position)) &&
                    vertex.asset_material==other.asset_material;
            });
            CHECK(found!=full.vertices.end());
        }
    }
    CHECK(loads(root, document("models/tri.obj"), mesh, &error) && mesh.indices.size() == 3U);
    RoadRenderMesh repeat{}; CHECK(loads(root, document("models/tri.obj"), repeat) && repeat.indices == mesh.indices && repeat.vertices.size() == mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        for (std::size_t c = 0; c < 3U; ++c) CHECK(mesh.vertices[i].position[c] == repeat.vertices[i].position[c]);
        for (std::size_t c = 0; c < 4U; ++c) CHECK(mesh.vertices[i].color[c] == repeat.vertices[i].color[c]);
        CHECK(mesh.vertices[i].road_profile == repeat.vertices[i].road_profile &&
            mesh.vertices[i].road_flags == repeat.vertices[i].road_flags &&
            mesh.vertices[i].asset_material == repeat.vertices[i].asset_material);
    }
    CHECK(loads(root, document("models/quad.obj"), mesh) && mesh.indices.size() == 6U);
    RoadRenderMesh world_transform{};
    world_transform.vertices.resize(1U);
    world_transform.vertices[0].position[0] = 2.0F;
    world_transform.vertices[0].position[1] = 3.0F;
    world_transform.vertices[0].position[2] = 4.0F;
    metroplex::graphics::transform_asset_preview_mesh(world_transform, 10.0, 1.0, 20.0,
        3.14159265358979323846 * 0.5);
    CHECK(std::abs(world_transform.vertices[0].position[0] - 6.0F) < 1.0e-5F);
    CHECK(std::abs(world_transform.vertices[0].position[1] - 4.0F) < 1.0e-5F);
    CHECK(std::abs(world_transform.vertices[0].position[2] - 22.0F) < 1.0e-5F);
    CHECK(loads(root, document("models/negative.obj"), mesh) && mesh.indices.size() == 3U);
    for (const auto& path : {malformed, out_of_range, degenerate, nonfinite}) { RoadRenderMesh unchanged{}; unchanged.indices = {9U, 8U, 7U}; const auto before = unchanged.indices; CHECK(!loads(root, document(std::filesystem::relative(path, root).string()), unchanged)); CHECK(unchanged.indices == before); }
    auto unsafe = document(tri_path.string()); CHECK(!loads(root, unsafe, mesh));
    auto traversal = document("../tri.obj"); CHECK(!loads(root, traversal, mesh));
    auto transform = document("models/tri.obj"); transform.transform.size = 2.0F; transform.transform.ground_offset = 3.0F; transform.transform.orientation_degrees = 90.0F; CHECK(loads(root, transform, mesh)); CHECK(std::abs(mesh.vertices[0].position[1] - 3.0F) < 1.0e-5F); CHECK(std::abs(mesh.vertices[1].position[0]) < 1.0e-5F && std::abs(mesh.vertices[1].position[2] - 2.0F) < 1.0e-5F);
    auto material = document("models/tri.obj"); material.materials.push_back({"preview", "", 1.0F, 0.0F, 1.0F}); CHECK(loads(root, material, mesh)); CHECK((mesh.vertices.front().road_flags & 0x80000000U) != 0U); CHECK((mesh.vertices.front().road_flags & 0xffU) == 255U); CHECK(((mesh.vertices.front().road_flags >> 8U) & 0xffU) == 0U); CHECK(((mesh.vertices.front().road_flags >> 16U) & 0xffU) == 255U);
    // Emission is displayed in a normalized 0..1 preview channel; authored
    // values above one (up to the document's 1000 limit) intentionally clamp.
    for (const float emission : {0.0F, 1.0F, 1000.0F}) { auto boundary = document("models/tri.obj"); boundary.materials.push_back({"preview", "", 0.0F, 1.0F, emission}); RoadRenderMesh boundary_mesh{}; CHECK(loads(root, boundary, boundary_mesh)); CHECK(((boundary_mesh.vertices.front().road_flags >> 16U) & 0xffU) == (emission == 0.0F ? 0U : 255U)); }
    auto material_repeat = material; RoadRenderMesh material_repeat_mesh{}; CHECK(loads(root, material_repeat, material_repeat_mesh)); CHECK(material_repeat_mesh.vertices.front().road_flags == mesh.vertices.front().road_flags);
    for (const auto& invalid_material : {std::array<float, 3>{-0.1F, 0.5F, 0.0F}, std::array<float, 3>{0.5F, 1.1F, 0.0F}, std::array<float, 3>{0.5F, 0.5F, std::numeric_limits<float>::quiet_NaN()}}) { auto invalid = document("models/tri.obj"); invalid.materials.push_back({"preview", "", invalid_material[0], invalid_material[1], invalid_material[2]}); RoadRenderMesh unchanged{}; unchanged.indices = {4U, 5U, 6U}; const auto before = unchanged.indices; CHECK(!loads(root, invalid, unchanged)); CHECK(unchanged.indices == before); }
    auto box=procedural_document(metroplex::assets::AssetObjectKind::Box); RoadRenderMesh box_mesh{};
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,box,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==24U && box_mesh.indices.size()==36U);
    CHECK((box_mesh.vertices[0].road_flags&0xffU)==26U && ((box_mesh.vertices[16].road_flags>>8U)&0xffU)==204U);
    auto array_box=box; array_box.objects[0].array_count={2U,1U,2U}; array_box.objects[0].array_spacing={5.0F,0.0F,9.0F};
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,array_box,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==96U && box_mesh.indices.size()==144U);
    auto plane=procedural_document(metroplex::assets::AssetObjectKind::Plane);
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,plane,box_mesh,&error) && box_mesh.vertices.size()==4U && box_mesh.indices.size()==6U);
    auto cylinder=procedural_document(metroplex::assets::AssetObjectKind::Cylinder); cylinder.objects[0].segments=8U;
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,cylinder,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==80U && box_mesh.indices.size()==96U);
    std::filesystem::create_directories(root/"textures/buildings");
    std::ofstream(root/"textures/buildings/wall.png") << "test";
    std::ofstream(root/"textures/buildings/roof.png") << "test";
    std::ofstream(root/"textures/buildings/textures.manifest")
        << "texture|1|wall|wall.png|BaseColor|test|generated|project\n"
        << "texture|2|roof|roof.png|BaseColor|test|generated|project\n";
    auto textured=box; textured.materials[0].texture="wall"; textured.materials[1].texture="roof";
    textured.materials[0].alpha_mode=metroplex::assets::AssetAlphaMode::Mask;
    textured.materials[0].alpha_cutoff=0.42F; textured.materials[0].double_sided=true;
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,textured,box_mesh,&error));
    CHECK(((box_mesh.vertices[0].road_flags>>24U)&0x7fU)==1U);
    CHECK(((box_mesh.vertices[16].road_flags>>24U)&0x7fU)==2U);
    CHECK((box_mesh.vertices[0].asset_material&1U)!=0U);
    CHECK((box_mesh.vertices[0].asset_material&2U)!=0U);
    CHECK(((box_mesh.vertices[0].asset_material>>8U)&0xffU)==107U);
    auto missing=textured; missing.materials[0].texture="missing";
    CHECK(!metroplex::graphics::build_asset_preview_mesh(root,missing,box_mesh,&error) && error.find("unknown building texture")!=std::string::npos);
    auto bad_dimension=box; bad_dimension.objects[0].dimensions[1]=0.0F; CHECK(!metroplex::assets::validate(bad_dimension,&error));
    auto bad_face=box; bad_face.objects[0].face_materials[2]=9U; CHECK(!metroplex::assets::validate(bad_face,&error));
    auto too_many=box; too_many.objects[0].array_count={64U,64U,2U}; CHECK(!metroplex::assets::validate(too_many,&error));
    auto caps = AssetPreviewLimits{}; caps.max_input_bytes = 1U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 4U; CHECK(!loads(root, document("models/quad.obj"), mesh, nullptr, caps)); caps = {}; caps.max_indices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 0U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps));
    const auto packaged_assets = std::filesystem::current_path()/"bin"/"assets";
    const auto builtins = metroplex::assets::make_builtin_growable_buildings();
    CHECK(builtins.size() == 58U && std::filesystem::exists(packaged_assets/"textures"/"buildings"/"textures.manifest"));
    CHECK(builtins[42U].document.name == "Split Atrium Offices");
    CHECK(builtins[44U].document.name == "Two Tone Townhouse");
    CHECK(builtins[48U].document.name == "Business Street Slab");
    CHECK(builtins[52U].document.name == "Rail Side Studio");
    CHECK(builtins[55U].document.name == "Neighbourhood Court Block");
    CHECK(builtins[56U].document.name == "Shopping Street Hall");
    CHECK(builtins[57U].document.name == "Neighbourhood Clinic");
    for (std::size_t i = 56U; i < 58U; ++i) {
        const auto& doc = builtins[i].document;
        CHECK(doc.growable.density == metroplex::assets::GrowableBuildingDensity::Low);
        CHECK(doc.growable.footprint_width >= 12.0F);
        CHECK(std::all_of(doc.objects.begin(), doc.objects.end(), [](const auto& o) {
            return o.position[1] + o.dimensions[1] * .5F < 11.0F;
        }));
    }
    // Ordinary high-density infill must have straight full-height walls,
    // rather than another tier/crown variation of the same landmark.
    for (std::size_t i=45U;i<53U;++i) {
        const auto& doc=builtins[i].document;
        CHECK(std::none_of(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
            return o.name.find("setback")!=std::string::npos || o.name.find("crown")!=std::string::npos;
        }));
        const auto body=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
            return o.name=="Commercial upper floors" || o.name=="Office tower";
        });
        CHECK(body!=doc.objects.end() && body->dimensions[0]>=doc.growable.footprint_width*.90F);
        CHECK(doc.materials[6].texture.empty() && doc.materials[6].emission<.2F);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& objects = builtins[i].document.objects;
        for (const auto name : {"Cottage rain shutter pocket", "Cottage window hood",
                "Cottage shutter slats"}) {
            const auto found = std::find_if(objects.begin(), objects.end(),
                [&](const auto& object) { return object.name == name; });
            CHECK(found != objects.end());
            if (found != objects.end()) {
                CHECK(found->position[1] - found->dimensions[1] * .5F > .18F);
                CHECK(found->position[0] + found->dimensions[0] * .5F <
                    builtins[i].document.growable.footprint_width * .5F);
            }
        }
    }
    // Shipped Asset Builder revisions use the same immutable catalog path as
    // user publications, but are staged beside the executable. This keeps the
    // command source authoritative and avoids duplicating the house in the
    // procedural built-in definitions.
    metroplex::assets::PublishedAssetCatalog shipped_catalog;
    CHECK(shipped_catalog.load_directory(packaged_assets, &error));
    CHECK(shipped_catalog.size() == 1U);
    const auto shipped_revisions = shipped_catalog.revisions();
    CHECK(shipped_revisions.size() == 1U);
    CHECK(shipped_revisions.front().revision == 7U);
    const auto* kawara_house = shipped_catalog.resolve(shipped_revisions.front());
    CHECK(kawara_house != nullptr && kawara_house->name == "瓦屋根の二階建て民家");
    CHECK(kawara_house->preview.camera == "orbit:18,14,22" &&
        kawara_house->preview.thumbnail == "bundled/buildings/japanese-kawara-house");
    CHECK(kawara_house->growable.enabled &&
        kawara_house->growable.use == metroplex::assets::GrowableBuildingUse::Residential &&
        kawara_house->growable.density == metroplex::assets::GrowableBuildingDensity::Low &&
        kawara_house->growable.level == 1U &&
        kawara_house->growable.footprint_width == 10.0F &&
        kawara_house->growable.footprint_depth == 11.0F &&
        kawara_house->growable.road_frontage == 10.0F &&
        kawara_house->growable.theme == "japan");
    CHECK(kawara_house->materials.size() == 8U && kawara_house->objects.size() == 40U);
    const auto glass_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Glass";
        });
    CHECK(glass_material != kawara_house->materials.end() &&
        glass_material->texture == "window01_dark" &&
        glass_material->emission > 0.99F &&
        glass_material->texture_scale_m > 1.0F &&
        glass_material->base_color[0] > 0.60F);
    const auto roof_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Roof";
        });
    const auto plaster_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Plaster";
        });
    const auto gable_infill = std::find_if(kawara_house->objects.begin(),
        kawara_house->objects.end(), [](const auto& object) {
            return object.name == "Triangular gable infill";
        });
    CHECK(roof_material != kawara_house->materials.end() &&
        plaster_material != kawara_house->materials.end() &&
        gable_infill != kawara_house->objects.end() &&
        roof_material->texture_scale_m == 1.0F &&
        roof_material->base_color[0] > 0.55F &&
        gable_infill->rotation_degrees[0] == -90.0F &&
        gable_infill->rotation_degrees[2] == 0.0F &&
        gable_infill->dimensions[0] > 7.8F &&
        gable_infill->dimensions[2] < 2.3F &&
        gable_infill->face_materials[0] == static_cast<std::uint16_t>(
            std::distance(kawara_house->materials.begin(), roof_material)) &&
        gable_infill->face_materials[4] == static_cast<std::uint16_t>(
            std::distance(kawara_house->materials.begin(), plaster_material)));
    const auto has_object = [&](std::string_view name) {
        return std::any_of(kawara_house->objects.begin(), kawara_house->objects.end(),
            [&](const auto& object) { return object.name == name; });
    };
    const auto ridge_cap = std::find_if(kawara_house->objects.begin(),
        kawara_house->objects.end(), [](const auto& object) {
            return object.name == "Roof ridge cap";
        });
    CHECK(has_object("West Gable roof slope") &&
        has_object("East Gable roof slope") && has_object("Roof ridge cap") &&
        has_object("Timber entrance door") && has_object("Balcony floor") &&
        ridge_cap != kawara_house->objects.end() &&
        ridge_cap->kind == metroplex::assets::AssetObjectKind::Cylinder &&
        ridge_cap->segments == 8U);

    RoadRenderMesh kawara_preview;
    CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
        *kawara_house, kawara_preview, &error));
    CHECK(has_object("Side sash meeting rails") &&
        has_object("Gravel side drainage beds") && has_object("Door pull handle"));
    CHECK(kawara_preview.vertices.size() == 2678U &&
        kawara_preview.indices.size() / 3U == 1328U);
    // Distinct authored openings must not share the old UV-zero identity.
    // Seeds are stable on reload and constant across each window triangle.
    RoadRenderMesh repeated_kawara;
    CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
        *kawara_house, repeated_kawara, &error));
    CHECK(repeated_kawara.vertices.size() == kawara_preview.vertices.size());
    std::array<bool, 64U> opening_seeds{};
    for (std::size_t i = 0; i < kawara_preview.vertices.size(); ++i) {
        const auto& v = kawara_preview.vertices[i];
        CHECK(v.asset_material == repeated_kawara.vertices[i].asset_material);
        const auto texture = (v.road_flags >> 24U) & 0x7fU;
        if (texture >= 15U && texture <= 22U)
            opening_seeds[(v.asset_material >> 2U) & 63U] = true;
    }
    CHECK(std::count(opening_seeds.begin(), opening_seeds.end(), true) >= 4);
    for (std::size_t i = 0; i < kawara_preview.indices.size(); i += 3U) {
        const auto& a = kawara_preview.vertices[kawara_preview.indices[i]];
        const auto texture = (a.road_flags >> 24U) & 0x7fU;
        if (texture < 15U || texture > 22U) continue;
        CHECK(a.asset_material == kawara_preview.vertices[kawara_preview.indices[i+1]].asset_material);
        CHECK(a.asset_material == kawara_preview.vertices[kawara_preview.indices[i+2]].asset_material);
    }
    std::array<float, 3U> kawara_minimum{
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::infinity()};
    std::array<float, 3U> kawara_maximum{
        -std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()};
    bool saw_emissive_window = false;
    for (const auto& vertex : kawara_preview.vertices) {
        for (std::size_t axis = 0U; axis < 3U; ++axis) {
            kawara_minimum[axis] = std::min(kawara_minimum[axis], vertex.position[axis]);
            kawara_maximum[axis] = std::max(kawara_maximum[axis], vertex.position[axis]);
        }
        saw_emissive_window = saw_emissive_window ||
            ((vertex.road_flags >> 16U) & 0xffU) > 0U;
    }
    CHECK(std::abs(kawara_minimum[1]) < 1.0e-5F &&
        kawara_maximum[1] < 7.55F &&
        kawara_minimum[0] >= -5.0F && kawara_maximum[0] <= 5.0F &&
        kawara_minimum[2] >= -5.5F && kawara_maximum[2] <= 5.5F &&
        saw_emissive_window);

    metroplex::assets::GrowableBuildingCatalog shipped_growables;
    shipped_growables.reset_to_builtins();
    shipped_growables.append(shipped_catalog);
    CHECK(shipped_growables.size() == builtins.size() + 1U);
    bool selected_kawara_house = false;
    for (std::uint64_t seed = 0U; seed < 4096U && !selected_kawara_house; ++seed) {
        const auto selected_house = shipped_growables.select(
            metroplex::assets::GrowableBuildingUse::Residential,
            metroplex::assets::GrowableBuildingDensity::Low,
            1U, 10.0F, 11.0F, seed);
        selected_kawara_house = selected_house.has_value() &&
            selected_house->revision == shipped_revisions.front() &&
            std::abs(selected_house->scale - 1.0F) < 1.0e-5F;
    }
    CHECK(selected_kawara_house);

    RoadRenderMesh shipped_gallery_page;
    metroplex::graphics::GrowableBuildingGalleryLayout shipped_gallery_layout{};
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        shipped_growables, packaged_assets, 58U, 1U, shipped_gallery_page,
        &shipped_gallery_layout, &error));
    CHECK(shipped_gallery_layout.building_count == 1U &&
        !shipped_gallery_page.vertices.empty() &&
        std::any_of(shipped_gallery_page.vertices.begin(),
            shipped_gallery_page.vertices.end(), [](const auto& vertex) {
                return (vertex.asset_material & (1U << 22U)) != 0U &&
                    ((vertex.road_flags >> 16U) & 0xffU) > 0U;
            }));
    // Detail pages rotate the authored +Z frontage toward world -Z. An
    // existing entrance must not acquire a second, floating lot-edge door.
    CHECK(std::none_of(shipped_gallery_page.vertices.begin(),
        shipped_gallery_page.vertices.end(), [](const auto& vertex) {
            return vertex.position[2] < -5.4F && vertex.position[1] > 1.5F;
        }));
    std::size_t emissive_window_facades=0U;
    std::size_t broad_high_density_assets=0U;
    std::size_t pitched_low_residential=0U;
    std::size_t gable_low_residential=0U;
    std::size_t hip_low_residential=0U;
    std::size_t mono_pitch_low_residential=0U;
    std::size_t terrace_low_residential=0U;
    std::size_t two_tone_low_residential=0U;
    std::size_t low_business_readable_walls=0U;
    std::size_t low_commercial_roof_copings=0U;
    std::size_t low_commercial_side_bays=0U;
    std::size_t low_office_roof_copings=0U;
    std::size_t low_office_window_bays=0U;
    std::size_t attached_storefronts=0U;
    std::size_t industrial_roof_variants=0U;
    std::size_t setback_terraces=0U;
    std::size_t high_urban_light_walls=0U;
    std::size_t high_urban_dark_faces=0U;
    std::size_t high_urban_warm_walls=0U;
    std::size_t high_urban_cool_walls=0U;
    std::size_t high_stepped_mass_assets=0U;
    std::size_t high_paired_mass_assets=0U;
    std::size_t structured_window_bay_assets=0U;
    std::size_t medium_residential_mass_variants=0U;
    std::size_t medium_commercial_mass_variants=0U;
    std::size_t medium_commercial_plate_assets=0U;
    std::size_t medium_commercial_l_shaped_assets=0U;
    std::size_t medium_commercial_rounded_assets=0U;
    std::size_t medium_commercial_stepped_assets=0U;
    std::size_t medium_office_mass_variants=0U;
    std::size_t medium_residential_courtyard_assets=0U;
    std::size_t medium_office_paired_assets=0U;
    std::size_t medium_l_shaped_assets=0U;
    std::size_t medium_stepped_assets=0U;
    std::size_t industrial_wide_halls=0U;
    std::size_t industrial_roof_materials=0U;
    std::size_t industrial_loading_door_rows=0U;
    std::size_t industrial_low_medium_scale_contracts=0U;
    bool industrial_sawtooth=false;
    bool industrial_long_span=false;
    bool industrial_clerestory=false;
    std::array<bool, 3U> industrial_roof_palette_seen{};
    for (const auto& builtin : builtins) {
        const bool narrow_house = builtin.document.growable.use ==
            metroplex::assets::GrowableBuildingUse::Residential &&
            builtin.document.growable.density == metroplex::assets::GrowableBuildingDensity::Low;
        if (narrow_house) {
            const auto& doc = builtin.document;
            const bool terrace = doc.name == "Roof Terrace House";
            CHECK(doc.growable.theme == "japan" && doc.materials.size() == (terrace?11U:8U));
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.materials[0].name == "Roof" && doc.materials[5].name == "Glass" &&
                doc.materials[5].emission == 1.0F);
            CHECK(doc.objects.size() >= 24U && doc.objects.size() <= (terrace?128U:64U));
            CHECK(terrace ? doc.mesh_path.empty() : doc.mesh_path.starts_with("models/houses/"));
            const auto has = [&](std::string_view part) {
                return std::any_of(doc.objects.begin(), doc.objects.end(),
                    [&](const auto& o) { return o.name.find(part) != std::string::npos; });
            };
            CHECK(has(terrace?"Reference entrance door":"Timber entrance door") && has("Side window glazing") &&
                has("Rear kitchen window") && has("Rain downpipes") && has("Condenser grille"));
            CHECK(has("House side boundary wall") && has("House front garden wall") &&
                has("House boundary coping"));
            if (doc.name == "Maple Detached" || doc.name == "Canal Row House" || doc.name == "Compact Hipped House") {
                CHECK(has("House boundary fence posts") && has("House boundary fence rails") &&
                    has("House boundary fence pickets"));
            }
            gable_low_residential += has("Gable roof") ? 1U : 0U;
            hip_low_residential += has("Hip roof") ? 1U : 0U;
            mono_pitch_low_residential += has("Mono-pitch roof") ? 1U : 0U;
            attached_storefronts += has("Ground-floor storefront") ? 1U : 0U;
            pitched_low_residential += terrace ? 0U : 1U;
            if (terrace) {
                CHECK(has("Roof terrace slab") && has("Roof terrace side parapets") &&
                    has("Roof terrace end parapets") && has("Roof terrace access hatch"));
                CHECK(std::none_of(doc.objects.begin(), doc.objects.end(), [](const auto& o) {
                    return o.kind == metroplex::assets::AssetObjectKind::ImportedMesh;
                }));
                ++terrace_low_residential;
            }
            if (doc.name == "Two Tone Townhouse") {
                CHECK(has("Two tone lower front cladding") && has("Two tone lower side cladding"));
                CHECK(doc.materials[2].base_color[0] < doc.materials[1].base_color[0] * .65F);
                ++two_tone_low_residential;
            }
            RoadRenderMesh house_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,house_mesh,&error));
            CHECK(house_mesh.indices.size()/3U < 2200U);
            std::size_t instances = 0U;
            for (const auto& o : doc.objects) instances += o.array_count[0]*o.array_count[1]*o.array_count[2];
            CHECK(instances <= 160U);
            float min_y = 100.0F;
            for (const auto& v : house_mesh.vertices) {
                CHECK(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]));
                CHECK(std::abs(v.position[0]) <= doc.growable.footprint_width*.5F+.001F);
                CHECK(std::abs(v.position[2]) <= doc.growable.footprint_depth*.5F+.001F);
                CHECK(v.position[1] >= -.001F && v.position[1] < 7.0F);
                min_y = std::min(min_y,v.position[1]);
            }
            CHECK(std::abs(min_y)<.001F);
            std::cout << doc.name << " objects=" << doc.objects.size() << " instances=" << instances
                << " triangles=" << house_mesh.indices.size()/3U << '\n';
            continue;
        }
        const bool detailed = builtin.document.growable.use != metroplex::assets::GrowableBuildingUse::Industrial ||
            builtin.document.name == "Automated Plant";
        const bool signed_business=builtin.document.growable.density==metroplex::assets::GrowableBuildingDensity::Low &&
            (builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Commercial ||
             builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Office);
        const bool balcony_resident=builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Residential;
        const bool tenant_frontage=builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Commercial && !signed_business;
        const auto reference_materials=builtin.document.name=="Neighborhood Cafe" ||
            builtin.document.name=="Repair Workshop" ? 3U : 0U;
        CHECK(builtin.document.materials.size()==(balcony_resident || tenant_frontage ? 11U : signed_business ? 9U : 8U)+reference_materials);
        if (tenant_frontage) {
            const auto& doc=builtin.document;
            std::size_t sign_count=0U,door_count=0U,shutter_count=0U;
            for (const auto& o:doc.objects) {
                if (o.name=="Tenant sign face") ++sign_count;
                if (o.name=="Tenant door handle") ++door_count;
                if (o.name=="Tenant closed shutter") ++shutter_count;
                if (o.name.starts_with("Tenant ")) {
                    CHECK(o.position[1]-o.dimensions[1]*.5F >= .1999F);
                    CHECK(o.position[1]+o.dimensions[1]*.5F <= 3.4F);
                    CHECK(std::abs(o.position[0])+o.dimensions[0]*.5F <= doc.growable.footprint_width*.5F);
                    CHECK(o.position[2]>doc.growable.footprint_depth*.5F);
                }
            }
            CHECK(sign_count>=2U && sign_count<=4U);
            CHECK(door_count+shutter_count==sign_count && door_count>=1U);
        }
        CHECK(builtin.document.materials[3].name==(builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Industrial ?
            "Factory identification" : "Road frontage"));
        CHECK(builtin.document.materials[4].name=="Architectural accent");
        CHECK(builtin.document.materials[5].name=="Secondary facade");
        CHECK(builtin.document.materials[6].name=="Daytime glazing");
        CHECK(builtin.document.materials[6].texture == "window01_dark" ||
            builtin.document.materials[6].texture.empty());
        CHECK(builtin.document.materials[6].base_color[2] >
            builtin.document.materials[6].base_color[0]);
        CHECK(!builtin.document.objects.empty() && builtin.document.objects.size()<=
            (detailed || builtin.document.name=="Repair Workshop" ? 128U : 32U));
        if (!detailed) {
            CHECK(std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [](const auto& o){return o.name=="Factory shutter slats";}));
            CHECK(builtin.document.materials[0].emission==0.0F);
        }
        const auto& facade=builtin.document.materials.front();
        const bool window_facade=facade.texture.rfind("window",0U)==0U;
        CHECK(window_facade ? facade.emission>0.0F : facade.emission==0.0F);
        if (window_facade) ++emissive_window_facades;
        if (builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::High) {
            const bool narrow_infill=builtin.document.name=="Ekimae Tenant Building" ||
                builtin.document.name=="Station Side Offices";
            CHECK(builtin.document.growable.footprint_width>=(narrow_infill ? 11.0F : 13.0F));
            CHECK(builtin.document.growable.footprint_depth>=10.0F);
            ++broad_high_density_assets;
        }
        const auto has_named_part=[&builtin](const std::string& text) {
            return std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [&text](const auto& object){return object.name.find(text)!=std::string::npos;});
        };
        const bool structured_urban = builtin.document.growable.density !=
            metroplex::assets::GrowableBuildingDensity::Low &&
            builtin.document.growable.use !=
                metroplex::assets::GrowableBuildingUse::Industrial;
        if (structured_urban) {
            CHECK(builtin.document.materials[7].base_color[0] < .5F);
            if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Residential) {
                CHECK(!has_named_part("side wing") && !has_named_part("crown"));
                CHECK(!has_named_part("upper setback") && !has_named_part("paired wing"));
                CHECK(builtin.document.materials[6].reflectivity >= .45F);
                CHECK(builtin.document.materials[7].base_color[0] < .5F);
                for (const auto& o : builtin.document.objects) {
                    if (o.name=="Apartment balcony guards") {
                        CHECK(o.array_count[0]==1U && o.array_count[2]==1U);
                        CHECK(o.dimensions[0] > builtin.document.growable.footprint_width*.8F);
                        CHECK(o.face_materials[0]==5U);
                    }
                }
                CHECK(has_named_part("Apartment balcony end cheeks"));
                CHECK(has_named_part("Balcony clothes pole"));
                CHECK(has_named_part("Balcony planter"));
                for (const auto& o : builtin.document.objects) {
                    if (o.name.starts_with("Balcony ")) {
                        CHECK(builtin.document.materials[o.face_materials[0]].emission==0);
                        if (o.array_count[1]>1 && o.name!="Balcony party screens")
                            CHECK(o.array_spacing[1]>6.0F);
                    }
                    if (o.name.starts_with("Urban window glazing") && o.dimensions[2]==.025F && o.position[2]>0) {
                        CHECK(o.dimensions[0]>=2.0F);
                        CHECK(o.dimensions[1]>=2.0F);
                    }
                }
            }
            CHECK(has_named_part("Urban window frames"));
            CHECK(has_named_part("Urban window glazing"));
            CHECK(has_named_part("Urban sash mullions"));
            CHECK(has_named_part("Urban roof service plinth"));
            CHECK(has_named_part("Street frontage piers"));
            const auto upper_mass = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Apartment wing" ||
                        object.name == "Apartment courtyard wing" ||
                        object.name == "Residential tower" ||
                        object.name == "Commercial upper floors" ||
                        object.name == "Office tower";
                });
            CHECK(upper_mass != builtin.document.objects.end());
            CHECK(upper_mass->face_materials[0] == 5U);
            const auto podium = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Residential podium" ||
                        object.name == "Retail podium" ||
                        object.name == "Office podium";
                });
            CHECK(podium != builtin.document.objects.end());
            CHECK(podium->face_materials[0] == 5U);
            CHECK(podium->face_materials[1] == 5U);
            CHECK(podium->face_materials[2] == 5U);
            CHECK(podium->face_materials[3] == 5U);
            CHECK(podium->face_materials[4] == 1U);
            CHECK(podium->face_materials[5] == 2U);
            const auto canopy = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) { return object.name == "Entrance canopy"; });
            CHECK(canopy != builtin.document.objects.end());
            CHECK(canopy->face_materials[0] == 4U);
            CHECK(canopy->face_materials[1] == 4U);
            if (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Residential ||
                builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Office) {
                const auto entrance = std::find_if(
                    builtin.document.objects.begin(), builtin.document.objects.end(),
                    [](const auto& object) {
                        return object.name == "Residential entrance bay" ||
                            object.name == "Office lobby";
                });
                CHECK(entrance != builtin.document.objects.end());
                CHECK(entrance->face_materials[0] == 6U);
                CHECK(entrance->face_materials[1] == 4U);
                CHECK(entrance->dimensions[0] <=
                    builtin.document.growable.footprint_width * 0.50F);
            } else {
                const auto shopfront = std::find_if(
                    builtin.document.objects.begin(), builtin.document.objects.end(),
                    [](const auto& object) {
                        return object.name == "Continuous shopfront";
                    });
                CHECK(shopfront != builtin.document.objects.end());
                CHECK(shopfront->face_materials[0] == 6U);
                CHECK(shopfront->face_materials[1] == 4U);
            }
            ++structured_window_bay_assets;
        }
        const bool medium_density = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::Medium;
        if (builtin.document.name == "Crescent Tech" ||
            builtin.document.name == "Harbor Offices" ||
            builtin.document.name == "Central Shops") {
            CHECK(!has_named_part("Office crown"));
            CHECK(!has_named_part("Commercial upper setback"));
            CHECK(builtin.document.materials[6].texture.empty());
            CHECK(builtin.document.materials[6].base_color[2] >
                builtin.document.materials[6].base_color[0]);
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Residential) {
            const bool courtyard = has_named_part("Apartment courtyard side wing");
            const bool slab = !courtyard && !has_named_part("Apartment side wing") &&
                !has_named_part("Apartment lower wing");
            const bool l_shape = has_named_part("Apartment side wing");
            const bool stepped = has_named_part("Apartment lower wing");
            CHECK(static_cast<unsigned>(slab) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(stepped) + static_cast<unsigned>(courtyard) == 1U);
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            medium_stepped_assets += stepped ? 1U : 0U;
            medium_residential_courtyard_assets += courtyard ? 1U : 0U;
            ++medium_residential_mass_variants;
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Commercial) {
            const bool l_shape = has_named_part("Commercial medium side wing");
            const bool rounded_core = has_named_part("Commercial rounded corner core");
            const bool stepped = has_named_part("Commercial medium upper setback");
            const bool low_side_wing = has_named_part("Commercial low side wing");
            CHECK(rounded_core == low_side_wing);
            const bool plate = !l_shape && !rounded_core && !stepped;
            CHECK(static_cast<unsigned>(plate) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(rounded_core) + static_cast<unsigned>(stepped) == 1U);
            CHECK(builtin.document.growable.level == 2U);
            CHECK(builtin.document.growable.footprint_width >= 6.5F &&
                builtin.document.growable.footprint_width <=
                    (builtin.document.name == "Civic Terrace Block" ? 14.0F : 8.0F));
            CHECK(builtin.document.growable.footprint_depth >= 8.0F &&
                builtin.document.growable.footprint_depth <=
                    (builtin.document.name == "Civic Terrace Block" ? 10.0F : 9.0F));
            if (rounded_core) {
                const auto core = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial rounded corner core";
                    });
                const auto low_wing = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial low side wing";
                    });
                const auto upper = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial upper floors";
                    });
                CHECK(core != builtin.document.objects.end());
                CHECK(low_wing != builtin.document.objects.end());
                CHECK(upper != builtin.document.objects.end());
                CHECK(core->kind == metroplex::assets::AssetObjectKind::Cylinder);
                CHECK(core->segments == 8U);
                CHECK(std::count_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.kind ==
                            metroplex::assets::AssetObjectKind::Cylinder;
                    }) == 1);
                CHECK(low_wing->dimensions[1] < upper->dimensions[1]);
            }
            medium_commercial_plate_assets += plate ? 1U : 0U;
            medium_commercial_l_shaped_assets += l_shape ? 1U : 0U;
            medium_commercial_rounded_assets += rounded_core ? 1U : 0U;
            medium_commercial_stepped_assets += stepped ? 1U : 0U;
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            ++medium_commercial_mass_variants;
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Office) {
            const bool plate = has_named_part("Office service spine") ||
                builtin.document.name == "Canal Office Block" ||
                builtin.document.name == "Crescent Tech" ||
                builtin.document.name == "Harbor Offices" ||
                builtin.document.name == "Local Business House" ||
                builtin.document.name == "Rail Side Studio";
            const bool l_shape = has_named_part("Office medium side wing");
            const bool stepped = has_named_part("Office upper setback");
            const bool paired = has_named_part("Office medium paired wing");
            CHECK(static_cast<unsigned>(plate) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(stepped) + static_cast<unsigned>(paired) == 1U);
            const auto tower = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) { return object.name == "Office tower"; });
            CHECK(tower != builtin.document.objects.end());
            CHECK(tower->dimensions[0] >= builtin.document.growable.footprint_width *
                (paired ? 0.42F : 0.68F));
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            medium_stepped_assets += stepped ? 1U : 0U;
            medium_office_paired_assets += paired ? 1U : 0U;
            ++medium_office_mass_variants;
        }
        const bool low_business = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::Low &&
            (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Commercial ||
                builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Office);
        if (low_business) {
            const auto& wall = builtin.document.materials[5];
            CHECK(wall.texture == "wall_mortar_light_01" ||
                wall.texture == "wall_tile_beige_01" ||
                wall.texture == "wall_concrete_stained_01" ||
                wall.texture == "wall_microtile_warm_02");
            CHECK(wall.emission == 0.0F);
            CHECK(has_named_part("Low-rise roof coping front/rear"));
            CHECK(has_named_part("Low-rise roof coping sides"));
            const auto body = std::find_if(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return object.name == "Shop block" ||
                        object.name == "Office block";
                });
            CHECK(body != builtin.document.objects.end());
            CHECK(body->face_materials[0] == 5U);
            CHECK(has_named_part("Roof equipment"));
            ++low_business_readable_walls;
            if (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Commercial) {
                CHECK(has_named_part("Shop sign backing"));
                ++low_commercial_roof_copings;
                ++low_commercial_side_bays;
                CHECK(has_named_part("Shop canvas awning"));
                CHECK(has_named_part("Shop canvas valance"));
                CHECK(has_named_part("Shop rear window glazing"));
                CHECK(has_named_part("Shop rear service door"));
                const auto& shop=builtin.document;
                CHECK(shop.materials[4].texture.empty());
                for (const auto& o:shop.objects) {
                    if (o.name.starts_with("Shop canvas")) {
                        CHECK(o.position[1]-o.dimensions[1]*.5F>2.65F);
                        CHECK(o.position[2]+o.dimensions[2]*.5F<=shop.growable.footprint_depth*.5F+.91F);
                        CHECK(o.dimensions[0]<=shop.growable.footprint_width);
                    }
                    if (o.name=="Shop rear window glazing") {
                        CHECK(o.position[2]<-shop.growable.footprint_depth*.5F);
                        CHECK(o.position[1]-o.dimensions[1]*.5F>3.0F);
                    }
                }
            } else {
                CHECK(has_named_part("Urban window glazing"));
                ++low_office_roof_copings;
                ++low_office_window_bays;
            }
        }
        if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Industrial) {
            if (has_named_part("Sawtooth roof")) industrial_sawtooth = true;
            if (has_named_part("Long-span roof")) industrial_long_span = true;
            if (has_named_part("Clerestory roof")) industrial_clerestory = true;
            if (has_named_part("Sawtooth roof") || has_named_part("Long-span roof") ||
                has_named_part("Clerestory roof")) ++industrial_roof_variants;
            const auto& roof = builtin.document.materials[1];
            CHECK(roof.texture == "roof_metal_folded_factory_01" ||
                roof.texture == "roof_metal_faded_corrugated_01" ||
                roof.texture == "roof_waterproof_concrete_01");
            CHECK(roof.base_color[0] >= 0.42F && roof.base_color[0] <= 0.66F);
            CHECK(roof.base_color[1] >= 0.52F && roof.base_color[1] <= 0.68F);
            CHECK(roof.base_color[2] >= 0.48F && roof.base_color[2] <= 0.65F);
            const auto industrial_roof_family =
                builtin.document.materials[1].texture ==
                    "roof_metal_folded_factory_01" ? 0U :
                builtin.document.materials[1].texture ==
                    "roof_metal_faded_corrugated_01" ? 1U : 2U;
            industrial_roof_palette_seen[industrial_roof_family] = true;
            ++industrial_roof_materials;
            const auto hall = std::find_if(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return object.name == "Production hall";
                });
            CHECK(hall != builtin.document.objects.end());
            for (const auto& object : builtin.document.objects) {
                if (object.name!="Process tank") continue;
                for (const auto axis : {0U,2U}) CHECK(
                    std::abs(object.position[axis]-hall->position[axis])+object.dimensions[axis]*.5F
                    <=hall->dimensions[axis]*.5F);
            }
            CHECK(hall->dimensions[0] >= builtin.document.growable.footprint_width * 0.60F &&
                hall->dimensions[2] >= builtin.document.growable.footprint_depth * 0.80F);
            ++industrial_wide_halls;
            const auto loading_doors = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Loading bay door row";
                });
            CHECK(loading_doors != builtin.document.objects.end());
            CHECK(loading_doors->face_materials[0] == 7U);
            CHECK(has_named_part("Factory rear service door"));
            CHECK(has_named_part("Factory side ventilation blades"));
            const auto find_part=[&](const char* name) {
                return std::find_if(builtin.document.objects.begin(),builtin.document.objects.end(),
                    [&](const auto& o){return o.name==name;});
            };
            const auto process=find_part("Processing block");
            if (process!=builtin.document.objects.end()) {
                CHECK(std::none_of(process->face_materials.begin(),process->face_materials.end(),
                    [](auto mat){return mat==4U;}));
                const auto plinth=find_part("Factory roof service plinth");
                const auto unit=find_part("Factory roof extraction unit");
                CHECK(plinth!=builtin.document.objects.end() && unit!=builtin.document.objects.end());
                CHECK(std::abs(plinth->position[1]-plinth->dimensions[1]*.5F-
                    process->position[1]-process->dimensions[1]*.5F)<.001F);
                CHECK(std::abs(unit->position[1]-unit->dimensions[1]*.5F-
                    plinth->position[1]-plinth->dimensions[1]*.5F)<.001F);
                for (const auto axis : {0U,2U}) {
                    CHECK(std::abs(plinth->position[axis]-process->position[axis])+
                        plinth->dimensions[axis]*.5F<=process->dimensions[axis]*.5F);
                    CHECK(std::abs(unit->position[axis]-plinth->position[axis])+
                        unit->dimensions[axis]*.5F<=plinth->dimensions[axis]*.5F);
                }
            }
            CHECK(loading_doors->array_count[0] >= 2U &&
                loading_doors->array_count[0] <= 4U);
            CHECK(loading_doors->dimensions[1] >= 2.5F &&
                loading_doors->dimensions[2] <= 0.20F);
            CHECK(builtin.document.materials[4].emission == 0.0F);
            CHECK(builtin.document.materials[4].base_color[2] >
                builtin.document.materials[4].base_color[0]);
            ++industrial_loading_door_rows;
            if (builtin.document.growable.density !=
                    metroplex::assets::GrowableBuildingDensity::High) {
                CHECK(builtin.document.growable.footprint_width >= 8.0F);
                CHECK(builtin.document.growable.footprint_depth >= 12.0F);
                CHECK(builtin.document.growable.footprint_width <= 11.0F);
                CHECK(builtin.document.growable.footprint_depth <= 15.5F);
                ++industrial_low_medium_scale_contracts;
            }
        }
        if (has_named_part("setback terrace")) ++setback_terraces;
        const bool high_urban = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::High &&
            builtin.document.growable.use != metroplex::assets::GrowableBuildingUse::Industrial;
        if (high_urban) {
            const auto& secondary = builtin.document.materials[5];
            CHECK(secondary.texture == "wall_mortar_light_01" ||
                secondary.texture == "wall_siding_masonry_white_01" ||
                secondary.texture == "wall_tile_beige_01" ||
                secondary.texture == "wall_concrete_stained_01" ||
                secondary.texture == "wall_microtile_warm_02");
            CHECK(secondary.emission == 0.0F);
            if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Commercial) {
                const std::array<std::array<float,4>,4> street_palette{{
                    {{.78F,.74F,.66F,1}}, {{.74F,.71F,.65F,1}},
                    {{.62F,.49F,.41F,1}}, {{.70F,.72F,.69F,1}}}};
                const bool infill=builtin.document.name=="Ekimae Tenant Building" ||
                    builtin.document.name=="Shopping Street Block";
                CHECK(infill ? secondary.base_color[0]>.70F && secondary.base_color[2]>.65F :
                    std::find(street_palette.begin(),street_palette.end(),secondary.base_color)!=street_palette.end());
            } else {
                CHECK(secondary.base_color[0] >= 0.64F &&
                    secondary.base_color[1] >= 0.68F && secondary.base_color[2] >= 0.62F &&
                    secondary.base_color[0] <= 0.86F && secondary.base_color[1] <= 0.82F &&
                    secondary.base_color[2] <= 0.84F);
            }
            if (secondary.base_color[0] > secondary.base_color[2] + 0.05F)
                ++high_urban_warm_walls;
            if (secondary.base_color[2] > secondary.base_color[0] + 0.05F)
                ++high_urban_cool_walls;
            if (has_named_part("Residential upper setback") ||
                has_named_part("Commercial upper setback") ||
                has_named_part("Office high upper setback"))
                ++high_stepped_mass_assets;
            if (has_named_part("Residential paired wing") ||
                has_named_part("Commercial paired wing") ||
                has_named_part("Office paired wing"))
                ++high_paired_mass_assets;
            const bool has_light_face = std::any_of(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return std::any_of(object.face_materials.begin(), object.face_materials.end(),
                        [](const auto material) { return material == 5U; });
                });
            const bool has_dark_face = std::any_of(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return std::any_of(object.face_materials.begin(), object.face_materials.end(),
                        [](const auto material) { return material == 0U; });
                });
            CHECK(has_light_face);
            ++high_urban_light_walls;
            if (has_dark_face) ++high_urban_dark_faces;
        }
        switch (builtin.document.growable.use) {
        case metroplex::assets::GrowableBuildingUse::Residential:
            CHECK(has_named_part("House") || has_named_part("Residential") ||
                has_named_part("Apartment"));
            break;
        case metroplex::assets::GrowableBuildingUse::Commercial:
            CHECK(has_named_part("Shopfront") || has_named_part("shopfront"));
            break;
        case metroplex::assets::GrowableBuildingUse::Industrial:
            CHECK(has_named_part("Production hall") && has_named_part("Exhaust stack"));
            break;
        case metroplex::assets::GrowableBuildingUse::Office:
            CHECK(has_named_part("Office"));
            break;
        default: CHECK(false); break;
        }
        RoadRenderMesh building_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(
            packaged_assets,builtin.document,building_mesh,&error));
        CHECK(!building_mesh.vertices.empty() && !building_mesh.indices.empty());
        if (builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Industrial) {
            CHECK(metroplex::assets::validate(builtin.document,&error));
            CHECK(building_mesh.indices.size()/3U<2000U);
            std::cout << "Industrial " << builtin.document.name << " objects="
                << builtin.document.objects.size() << " triangles=" << building_mesh.indices.size()/3U << '\n';
        }
        if (detailed) {
            CHECK(metroplex::assets::validate(builtin.document,&error));
            CHECK(building_mesh.indices.size()/3U < 16000U);
            const auto& objects=builtin.document.objects;
            if (builtin.document.name=="Automated Plant") {
                CHECK(has_named_part("Factory clerestory glazing"));
                CHECK(builtin.document.materials[0].emission==0.0F);
                CHECK(builtin.document.materials[0].texture=="wall_corrugated_zinc_bluegrey_02");
            } else {
                const auto plinth=std::find_if(objects.begin(),objects.end(),
                    [](const auto& o){return o.name=="Urban roof service plinth";});
                const auto equipment=std::find_if(objects.begin(),objects.end(),
                    [](const auto& o){return o.name=="Roof equipment";});
                CHECK(plinth!=objects.end() && equipment!=objects.end());
                CHECK(std::abs(equipment->position[1]-equipment->dimensions[1]*.5F-
                    plinth->position[1]-plinth->dimensions[1]*.5F)<.001F);
                CHECK(std::any_of(objects.begin(),objects.end(),[&](const auto& mass) {
                    return mass.dimensions[1]>=1.0F &&
                        std::abs(mass.position[1]+mass.dimensions[1]*.5F-
                            (plinth->position[1]-plinth->dimensions[1]*.5F))<.001F &&
                        std::abs(plinth->position[0]-mass.position[0])+plinth->dimensions[0]*.5F<=mass.dimensions[0]*.5F &&
                        std::abs(plinth->position[2]-mass.position[2])+plinth->dimensions[2]*.5F<=mass.dimensions[2]*.5F;
                }));
            }
            for (const auto& o : builtin.document.objects) {
                if (o.dimensions[1]>3.1F && o.dimensions[0]>1.4F && o.dimensions[2]>1.4F)
                    for (std::size_t f=0;f<4;++f)
                        CHECK(builtin.document.materials[o.face_materials[f]].emission==0.0F);
            }
            std::cout << builtin.document.name << " objects=" << builtin.document.objects.size()
                << " triangles=" << building_mesh.indices.size()/3U << '\n';
        }
    }
    CHECK(emissive_window_facades==0U);
    CHECK(structured_window_bay_assets==35U);
    CHECK(medium_residential_mass_variants==5U);
    CHECK(medium_residential_courtyard_assets==0U);
    CHECK(medium_commercial_mass_variants==7U);
    CHECK(medium_commercial_plate_assets==4U);
    CHECK(medium_commercial_l_shaped_assets==1U);
    CHECK(medium_commercial_rounded_assets==1U);
    CHECK(medium_commercial_stepped_assets==1U);
    CHECK(medium_office_mass_variants==7U);
    CHECK(medium_office_paired_assets==1U);
    // Harbor Offices is now a calm plate; Station Mall retains the L block.
    CHECK(medium_l_shaped_assets==1U);
    CHECK(medium_stepped_assets==0U); // Ordinary office walls no longer form tiered towers.
    CHECK(broad_high_density_assets==18U);
    CHECK(pitched_low_residential==7U);
    CHECK(terrace_low_residential==1U && two_tone_low_residential==1U);
    CHECK(gable_low_residential==3U);
    CHECK(hip_low_residential==2U);
    CHECK(mono_pitch_low_residential==2U);
    CHECK(low_business_readable_walls==8U);
    CHECK(low_commercial_roof_copings==4U);
    CHECK(low_commercial_side_bays==4U);
    CHECK(low_office_roof_copings==4U);
    CHECK(low_office_window_bays==4U);
    CHECK(attached_storefronts==1U);
    CHECK(industrial_roof_variants==7U);
    CHECK(industrial_roof_materials==7U);
    CHECK(industrial_loading_door_rows==7U);
    CHECK(std::all_of(industrial_roof_palette_seen.begin(),
        industrial_roof_palette_seen.end(), [](const bool seen) { return seen; }));
    CHECK(industrial_wide_halls==7U);
    CHECK(industrial_low_medium_scale_contracts==5U);
    CHECK(industrial_sawtooth && industrial_long_span && industrial_clerestory);
    CHECK(setback_terraces>=4U);
    CHECK(high_urban_light_walls==16U);
    CHECK(high_urban_dark_faces==0U); // No upper mass retains the legacy photo material slot.
    CHECK(high_urban_warm_walls>=6U);
    CHECK(high_urban_cool_walls>=4U);
    CHECK(high_stepped_mass_assets==2U);
    CHECK(high_paired_mass_assets==2U);
    metroplex::assets::GrowableBuildingCatalog gallery_catalog;
    gallery_catalog.reset_to_builtins();
    metroplex::graphics::GrowableBuildingGalleryLayout gallery_layout{};
    RoadRenderMesh gallery_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_mesh(
        gallery_catalog, packaged_assets, gallery_mesh, &gallery_layout, &error));
    CHECK(gallery_layout.building_count==58U);
    CHECK(gallery_layout.width>80.0 && gallery_layout.depth>70.0);
    CHECK(gallery_layout.maximum_height>=44.0);
    CHECK(!gallery_mesh.vertices.empty() && !gallery_mesh.indices.empty());
    std::array<bool, 7U> medium_commercial_selection_coverage{};
    for (std::uint64_t seed = 0U; seed < 256U; ++seed) {
        const auto selection = gallery_catalog.select(
            metroplex::assets::GrowableBuildingUse::Commercial,
            metroplex::assets::GrowableBuildingDensity::Medium,
            2U, 12.0F, 14.0F, seed);
        CHECK(selection.has_value());
        const auto* selected = gallery_catalog.resolve(selection->revision);
        CHECK(selected != nullptr);
        if (selected->name == "Central Shops")
            medium_commercial_selection_coverage[0] = true;
        else if (selected->name == "Station Mall")
            medium_commercial_selection_coverage[1] = true;
        else if (selected->name == "Corner Passage")
            medium_commercial_selection_coverage[2] = true;
        else if (selected->name == "Terrace Exchange")
            medium_commercial_selection_coverage[3] = true;
        else if (selected->name == "Shotengai Terrace")
            medium_commercial_selection_coverage[4] = true;
        else if (selected->name == "Corner Clinic Shops")
            medium_commercial_selection_coverage[5] = true;
        else if (selected->name == "Civic Terrace Block")
            medium_commercial_selection_coverage[6] = true;
        else
            CHECK(false);
    }
    CHECK(std::all_of(medium_commercial_selection_coverage.begin(),
        medium_commercial_selection_coverage.end(),
        [](const bool selected) { return selected; }));
    RoadRenderMesh repeated_gallery;
    metroplex::graphics::GrowableBuildingGalleryLayout repeated_layout{};
    CHECK(metroplex::graphics::build_growable_building_gallery_mesh(
        gallery_catalog, packaged_assets, repeated_gallery, &repeated_layout, &error));
    CHECK(repeated_gallery.vertices.size()==gallery_mesh.vertices.size());
    CHECK(repeated_gallery.indices==gallery_mesh.indices);
    metroplex::graphics::GrowableBuildingGalleryLayout page_layout{};
    RoadRenderMesh page_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        gallery_catalog,packaged_assets,12U,6U,page_mesh,&page_layout,&error));
    CHECK(page_layout.building_count==6U);
    CHECK(page_layout.width>25.0 && page_layout.depth>25.0);
    CHECK(!page_mesh.vertices.empty() && !page_mesh.indices.empty());
    metroplex::graphics::GrowableBuildingGalleryLayout final_page_layout{};
    RoadRenderMesh final_page_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        gallery_catalog,packaged_assets,24U,12U,final_page_mesh,&final_page_layout,&error));
    CHECK(final_page_layout.building_count==12U);
    auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(source_root/"shaders"/"basic.hlsl"))
        source_root=std::filesystem::current_path().parent_path().parent_path();
    const auto shader=read_text(source_root/"shaders"/"basic.hlsl");
    CHECK(shader.find("uint windowRoomHash(PixelInput input")!=std::string::npos);
    CHECK(shader.find("opening * 0x165667b1U")!=std::string::npos);
    CHECK(shader.find("windowCurtainTransmission(input.roadCoordinates, roomHash)")!=std::string::npos);
    // Room occupancy now fades around the deterministic threshold instead of
    // abruptly flipping every window that crosses it.
    CHECK(shader.find("smoothstep(roomRandom - 0.035f")!=std::string::npos);
    CHECK(shader.find("morningHome")!=std::string::npos &&
        shader.find("eveningHome")!=std::string::npos);
    CHECK(shader.find("liftedGlass")!=std::string::npos);
    CHECK(shader.find("roadMoonSpec")!=std::string::npos);
    CHECK(shader.find("streetLampPool(input, activityProfile)")!=std::string::npos);
    const auto authoredBegin = shader.find("if (authoredAssetMaterial)");
    const auto authoredEnd = shader.find("const bool railSurface", authoredBegin);
    CHECK(authoredBegin != std::string::npos && authoredEnd != std::string::npos &&
        shader.substr(authoredBegin, authoredEnd - authoredBegin).find(
            "directionalShadowFactor(input.worldPosition, normal)") != std::string::npos &&
        shader.substr(authoredBegin, authoredEnd - authoredBegin).find(
            "daylight * shadow") != std::string::npos);
    const auto buildingShader=read_text(source_root/"shaders"/"building.hlsl");
    const auto attachmentBegin=buildingShader.find(
        "else if (surface == SurfaceAttachment)");
    const auto attachmentEnd=buildingShader.find("else if",attachmentBegin+1U);
    CHECK(buildingShader.find("static const uint SurfaceTileRoof = 6U;")!=
            std::string::npos &&
        buildingShader.find("static const uint SurfaceMetalRoof = 7U;")!=
            std::string::npos &&
        buildingShader.find("static const uint SurfaceSolarPanel = 8U;")!=
            std::string::npos &&
        attachmentBegin!=std::string::npos && attachmentEnd!=std::string::npos &&
        buildingShader.substr(attachmentBegin,attachmentEnd-attachmentBegin).find(
            "slice = 29U")!=std::string::npos &&
        buildingShader.substr(attachmentBegin,attachmentEnd-attachmentBegin).find(
            "28U")==std::string::npos);
    const auto rendererSource = read_text(source_root/"engine"/"graphics"/"dx12"/"dx12_renderer.cpp");
    const auto shadowPassBegin = rendererSource.find(
        "if (draw_local_roads && road_shadow_pipeline_state_)");
    const auto shadowPassEnd = rendererSource.find(
        "std::swap(to_depth.Transition.StateBefore", shadowPassBegin);
    CHECK(shadowPassBegin != std::string::npos && shadowPassEnd != std::string::npos &&
        rendererSource.substr(shadowPassBegin, shadowPassEnd - shadowPassBegin).find(
            "authored_building_vertex_buffer_") != std::string::npos &&
        rendererSource.substr(shadowPassBegin, shadowPassEnd - shadowPassBegin).find(
            "light_camera_constants, false, draw_shadow_range, authored_culling_") != std::string::npos);
    const auto utility_projects = packaged_assets/"projects"/"utilities";
    std::size_t utility_count=0U, masked_utility_count=0U;
    std::size_t replayed_utility_count=0U, upgraded_utility_count=0U;
    for (const auto& entry:std::filesystem::directory_iterator(utility_projects)) {
        if (!entry.is_regular_file() || entry.path().extension()!=".massetproj") continue;
        metroplex::assets::AssetDocument utility;
        CHECK(metroplex::assets::load_document(entry.path(),utility,&error));
        RoadRenderMesh utility_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(
            packaged_assets,utility,utility_mesh,&error));
        CHECK(!utility_mesh.vertices.empty() && !utility_mesh.indices.empty());
        if (std::any_of(utility_mesh.vertices.begin(),utility_mesh.vertices.end(),
            [](const auto& vertex){return (vertex.asset_material&1U)!=0U;}))
            ++masked_utility_count;
        const auto slug=entry.path().stem().string();
        const bool upgraded=slug=="coal_power_plant" ||
            slug=="nuclear_power_plant" || slug=="mega_solar" ||
            slug=="wind_turbine" || slug=="water_pump_station" ||
            slug=="sewage_pump_station" || slug=="large_wind_turbine";

        // Every checked-in command batch is the editable source of truth, not
        // just the six projects refreshed for this visual-quality pass. A
        // direct replay must produce byte-for-byte-equivalent asset state.
        const auto command_path=source_root/"examples"/"asset_builder"/
            "utilities"/(slug+".commands.json");
        CHECK(std::filesystem::exists(command_path));
        metroplex::assets::AssetDocument replayed;
        metroplex::assets::AssetCommandReport command_report;
        CHECK(metroplex::assets::apply_asset_command_json(
            read_text(command_path),replayed,&command_report,&error));
        CHECK(metroplex::assets::deterministic_hash(replayed)==
            metroplex::assets::deterministic_hash(utility));
        CHECK(command_report.commands_applied==utility.materials.size()+
            utility.objects.size()+2U);
        ++replayed_utility_count;

        if (upgraded) {
            CHECK(utility.objects.size()>=12U && utility.objects.size()<=24U);
            std::size_t expanded_instances=0U;
            std::array<bool,64U> used_materials{};
            for (const auto& object:utility.objects) {
                expanded_instances+=static_cast<std::size_t>(object.array_count[0])*
                    object.array_count[1]*object.array_count[2];
                CHECK(object.face_materials[0]<used_materials.size());
                used_materials[object.face_materials[0]]=true;
            }
            CHECK(expanded_instances>=20U);
            CHECK(std::count(used_materials.begin(),used_materials.end(),true)>=5);
            CHECK(utility_mesh.indices.size()/3U>=500U);

            std::array<float,3U> minimum{
                std::numeric_limits<float>::infinity(),
                std::numeric_limits<float>::infinity(),
                std::numeric_limits<float>::infinity()};
            std::array<float,3U> maximum{
                -std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity()};
            for (const auto& vertex:utility_mesh.vertices)
                for (std::size_t axis=0U;axis<3U;++axis) {
                    minimum[axis]=std::min(minimum[axis],vertex.position[axis]);
                    maximum[axis]=std::max(maximum[axis],vertex.position[axis]);
                }
            const auto span_x=maximum[0]-minimum[0];
            const auto span_z=maximum[2]-minimum[2];
            const auto has_part=[&](const std::string& name) {
                return std::any_of(utility.objects.begin(),utility.objects.end(),
                    [&](const auto& object){return object.name==name;});
            };
            const auto has_secure_perimeter=has_part("Fence North") &&
                has_part("Fence South") && has_part("Fence West") &&
                has_part("Fence East");

            if (slug=="coal_power_plant") {
                CHECK(has_part("Boiler House") && has_part("Coal Conveyor Gallery") &&
                    has_part("Flue Stack") && has_part("Steam Header") &&
                    has_part("Transformer Yard"));
                CHECK(has_secure_perimeter && span_x>=50.0F && span_z>=42.0F &&
                    maximum[1]>=30.0F);
            } else if (slug=="nuclear_power_plant") {
                CHECK(has_part("Reactor Containment") &&
                    has_part("Containment Service Ring") && has_part("Cooling Towers") &&
                    has_part("Cooling Water Header") && has_part("Emergency Generators"));
                CHECK(has_secure_perimeter && span_x>=60.0F && span_z>=54.0F &&
                    maximum[1]>=24.0F);
            } else if (slug=="mega_solar") {
                CHECK(has_part("North Panel Tables") && has_part("South Panel Tables") &&
                    has_part("Inverter Skids") && has_part("Main Transformer") &&
                    has_part("Substation Bus"));
                CHECK(has_secure_perimeter && expanded_instances>=140U &&
                    span_x>=62.0F && span_z>=50.0F && maximum[1]>=5.0F);
            } else if (slug=="wind_turbine") {
                CHECK(has_part("Tower Lower") && has_part("Tower Upper") &&
                    has_part("Rotor Hub") && has_part("Blade A") &&
                    has_part("Blade B") && has_part("Blade C") &&
                    has_part("Pad Transformer"));
                const auto blade_b=std::find_if(utility.objects.begin(),utility.objects.end(),
                    [](const auto& object){return object.name=="Blade B";});
                const auto blade_c=std::find_if(utility.objects.begin(),utility.objects.end(),
                    [](const auto& object){return object.name=="Blade C";});
                const auto blade_b_tip=std::find_if(utility.objects.begin(),utility.objects.end(),
                    [](const auto& object){return object.name=="Blade B Tip";});
                const auto blade_c_tip=std::find_if(utility.objects.begin(),utility.objects.end(),
                    [](const auto& object){return object.name=="Blade C Tip";});
                CHECK(blade_b!=utility.objects.end() && blade_c!=utility.objects.end() &&
                    blade_b_tip!=utility.objects.end() && blade_c_tip!=utility.objects.end());
                CHECK(std::abs(blade_b->rotation_degrees[2]-120.0F)<0.01F &&
                    std::abs(blade_c->rotation_degrees[2]+120.0F)<0.01F &&
                    std::abs(blade_b_tip->rotation_degrees[2]-120.0F)<0.01F &&
                    std::abs(blade_c_tip->rotation_degrees[2]+120.0F)<0.01F);
                CHECK(!has_secure_perimeter && maximum[1]>=43.0F &&
                    span_x>=18.0F && span_z>=36.0F);
            } else if (slug=="large_wind_turbine") {
                CHECK(has_part("Tower Lower") && has_part("Tower Middle") &&
                    has_part("Tower Upper") && has_part("Yaw Deck Collar") &&
                    has_part("Nacelle Cooling Grille") && has_part("Rotor Hub") &&
                    has_part("Blade A") && has_part("Blade B") &&
                    has_part("Blade C") && has_part("Pad Transformer") &&
                    has_part("Switchgear Cabinets") && has_part("Access Track"));
                CHECK(!has_secure_perimeter && maximum[1]>=123.0F &&
                    span_x>=69.0F && span_z>=40.0F && minimum[2]<=-34.0F);
            } else if (slug=="water_pump_station") {
                CHECK(has_part("Intake Basin Water") && has_part("Intake Pump Casings") &&
                    has_part("Suction Header") && has_part("Discharge Header") &&
                    has_part("Valve Actuators"));
                CHECK(has_secure_perimeter && span_x>=42.0F && span_z>=36.0F &&
                    maximum[1]>=7.5F);
            } else if (slug=="sewage_pump_station") {
                CHECK(has_part("Wet Well") && has_part("Inlet Sewer") &&
                    has_part("Force Main") && has_part("Odor Control Tank") &&
                    has_part("Valve Actuators"));
                CHECK(has_secure_perimeter && span_x>=36.0F && span_z>=30.0F &&
                    maximum[1]>=14.0F);
            }
            ++upgraded_utility_count;
        }
        ++utility_count;
    }
    CHECK(utility_count==12U && replayed_utility_count==utility_count &&
        masked_utility_count==10U &&
        upgraded_utility_count==7U);
    std::filesystem::remove_all(root, ec);
    return 0;
}
