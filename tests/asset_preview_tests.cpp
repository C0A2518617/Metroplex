#include "engine/assets/asset_builder.h"
#include "engine/assets/growable_buildings.h"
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
    CHECK(builtins.size() == 30U && std::filesystem::exists(packaged_assets/"textures"/"buildings"/"textures.manifest"));
    std::size_t emissive_window_facades=0U;
    std::size_t broad_high_density_assets=0U;
    for (const auto& builtin : builtins) {
        CHECK(builtin.document.materials.size()==6U);
        CHECK(builtin.document.materials[3].name=="Road frontage");
        CHECK(builtin.document.materials[4].name=="Architectural accent");
        CHECK(builtin.document.materials[5].name=="Secondary facade");
        CHECK(!builtin.document.objects.empty() && builtin.document.objects.size()<=8U);
        const auto& facade=builtin.document.materials.front();
        const bool window_facade=facade.texture.rfind("window",0U)==0U;
        CHECK(window_facade ? facade.emission>0.0F : facade.emission==0.0F);
        if (window_facade) ++emissive_window_facades;
        if (builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::High) {
            CHECK(builtin.document.growable.footprint_width>=13.0F);
            CHECK(builtin.document.growable.footprint_depth>=10.0F);
            ++broad_high_density_assets;
        }
        const auto has_named_part=[&builtin](const std::string& text) {
            return std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [&text](const auto& object){return object.name.find(text)!=std::string::npos;});
        };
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
    }
    CHECK(emissive_window_facades>=20U);
    CHECK(broad_high_density_assets==8U);
    metroplex::assets::GrowableBuildingCatalog gallery_catalog;
    gallery_catalog.reset_to_builtins();
    metroplex::graphics::GrowableBuildingGalleryLayout gallery_layout{};
    RoadRenderMesh gallery_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_mesh(
        gallery_catalog, packaged_assets, gallery_mesh, &gallery_layout, &error));
    CHECK(gallery_layout.building_count==30U);
    CHECK(gallery_layout.width>80.0 && gallery_layout.depth>70.0);
    CHECK(gallery_layout.maximum_height>=44.0);
    CHECK(!gallery_mesh.vertices.empty() && !gallery_mesh.indices.empty());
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
    CHECK(final_page_layout.building_count==6U);
    auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(source_root/"shaders"/"basic.hlsl"))
        source_root=std::filesystem::current_path().parent_path().parent_path();
    const auto shader=read_text(source_root/"shaders"/"basic.hlsl");
    CHECK(shader.find("const int2 roomCell")!=std::string::npos);
    CHECK(shader.find("roomRandom < occupancy")!=std::string::npos);
    CHECK(shader.find("liftedGlass")!=std::string::npos);
    CHECK(shader.find("roadMoonSpec")!=std::string::npos);
    CHECK(shader.find("streetLampPool(input, activityProfile)")!=std::string::npos);
    const auto utility_projects = packaged_assets/"projects"/"utilities";
    std::size_t utility_count=0U, masked_utility_count=0U;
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
        ++utility_count;
    }
    CHECK(utility_count==11U && masked_utility_count==10U);
    std::filesystem::remove_all(root, ec);
    return 0;
}
