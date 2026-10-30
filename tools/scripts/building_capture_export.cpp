#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {
using metroplex::graphics::GrowableMeshLayer;

struct LayerRequest {
    std::string name;
    GrowableMeshLayer layer;
};

std::optional<LayerRequest> parse_layer(const std::string& name) {
    if (name == "near") return LayerRequest{name, GrowableMeshLayer::Combined};
    if (name == "compact") return LayerRequest{name, GrowableMeshLayer::CompactBase};
    if (name == "far") return LayerRequest{name, GrowableMeshLayer::FarBase};
    return std::nullopt;
}

bool write_mesh(const std::filesystem::path& path,
    const metroplex::graphics::RoadRenderMesh& mesh) {
    std::ofstream output(path);
    if (!output) return false;
    output << std::setprecision(9) << mesh.vertices.size() << ' '
           << mesh.indices.size() << '\n';
    for (const auto& vertex : mesh.vertices) {
        for (const float value : vertex.position) output << value << ' ';
        for (const float value : vertex.color) output << value << ' ';
        output << vertex.road_profile << ' ' << vertex.road_flags << ' '
               << vertex.road_coordinates[0] << ' ' << vertex.road_coordinates[1]
               << ' ' << vertex.asset_material << ' ' << vertex.authored_texture_id << '\n';
    }
    for (const auto index : mesh.indices) output << index << ' ';
    output << '\n';
    return static_cast<bool>(output);
}
} // namespace

int main(int argc, char** argv) {
    using namespace metroplex;
    if (argc != 5) {
        std::cerr << "usage: metroplex_building_capture_export "
                     "<assets_source> <output-directory> <catalog-slot> "
                     "<near,compact,far>\n";
        return 2;
    }

    const std::filesystem::path asset_root = argv[1];
    const std::filesystem::path output_directory = argv[2];
    std::size_t slot = 0;
    try {
        std::size_t consumed = 0;
        slot = std::stoul(argv[3], &consumed);
        if (consumed != std::string(argv[3]).size()) throw std::invalid_argument("slot");
    } catch (const std::exception&) {
        std::cerr << "catalog slot must be a non-negative integer: " << argv[3] << '\n';
        return 2;
    }

    std::vector<LayerRequest> layers;
    std::stringstream requested(argv[4]);
    for (std::string item; std::getline(requested, item, ',');) {
        const auto layer = parse_layer(item);
        if (!layer) {
            std::cerr << "unsupported LOD '" << item
                      << "' (supported: near, compact, far)\n";
            return 2;
        }
        layers.push_back(*layer);
    }
    if (layers.empty()) {
        std::cerr << "at least one LOD is required\n";
        return 2;
    }

    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    if (slot >= catalog.assets().size()) {
        std::cerr << "catalog slot " << slot << " is out of range (catalog has "
                  << catalog.assets().size() << " entries)\n";
        return 2;
    }
    const auto& asset = catalog.assets()[slot];
    const auto specification = building::direct_building_spec(asset);
    if (!specification) {
        std::cerr << "catalog slot " << slot
                  << " is not a directly placeable growable building\n";
        return 3;
    }

    std::error_code directory_error;
    std::filesystem::create_directories(output_directory, directory_error);
    if (directory_error) {
        std::cerr << "cannot create output directory " << output_directory << ": "
                  << directory_error.message() << '\n';
        return 3;
    }

    building::ParcelBuildingSystem world(1);
    world.set_growable_asset_catalog(&catalog);
    const auto reference = world.create_direct_building(
        0, 1, {0, 0, specification->width, specification->depth, 0}, 1,
        asset.revision, specification->base_cost, 1);
    if (!reference.id) {
        std::cerr << "failed to place catalog slot " << slot << '\n';
        return 3;
    }

    std::string error;
    for (const auto& request : layers) {
        graphics::RoadRenderMesh mesh;
        graphics::GrowableBuildingMeshMetrics metrics;
        if (!graphics::build_growable_building_mesh(world, catalog, asset_root,
                nullptr, 1, mesh, &metrics, &error, {}, request.layer)) {
            std::cerr << "failed to build " << request.name << " mesh: " << error << '\n';
            return 4;
        }
        const auto mesh_path = output_directory / ("shop-" + request.name + ".mesh");
        if (!write_mesh(mesh_path, mesh)) {
            std::cerr << "failed to write " << mesh_path << '\n';
            return 5;
        }
        std::cout << request.name << "_vertices=" << mesh.vertices.size() << '\n'
                  << request.name << "_triangles=" << mesh.indices.size() / 3 << '\n';
    }

    if (!assets::save_document(output_directory / "shop-document.massetproj",
            asset.document, &error)) {
        std::cerr << "failed to save production document: " << error << '\n';
        return 5;
    }
    const auto* placed = world.find(reference);
    const auto* binding = world.asset_binding(reference.id);
    const auto* appearance = placed ? assets::select_asset_appearance(
        asset.document, placed->variation_seed) : nullptr;
    std::cout << "name=" << asset.document.name << '\n'
              << "slot=" << slot << '\n'
              << "revision=" << asset.revision.revision << '\n'
              << "seed=" << (placed ? placed->variation_seed : 0) << '\n'
              << "appearance="
              << (appearance ? appearance->id : "base") << '\n'
              << "binding_scale=" << (binding ? binding->scale : 0.0F) << '\n';
    return 0;
}
