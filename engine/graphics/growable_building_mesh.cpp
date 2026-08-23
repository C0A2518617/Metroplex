#include "engine/graphics/growable_building_mesh.h"

#include "engine/graphics/asset_preview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>

namespace metroplex::graphics {
namespace {

constexpr std::size_t maximum_vertices = 1'000'000U;
constexpr std::size_t maximum_indices = 3'000'000U;
constexpr std::uint64_t revision_offset = 1469598103934665603ULL;

std::uint64_t mix_revision(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

struct RevisionHash {
    std::size_t operator()(const assets::AssetRevision& revision) const noexcept {
        std::size_t value = static_cast<std::size_t>(revision.revision);
        for (const auto word : revision.id.words)
            value ^= static_cast<std::size_t>(word) + 0x9e3779b9U + (value << 6U) + (value >> 2U);
        return value;
    }
};

assets::AssetDocument construction_proxy(const assets::AssetDocument& source,
    const building::BuildingEntity& building, std::uint64_t tick) {
    assets::AssetDocument proxy;
    proxy.id = assets::make_test_asset_uuid(0x434F4E5354525543ULL);
    proxy.name = "Construction proxy";
    proxy.asset_type = assets::AssetBuilderType::Building;
    proxy.materials = {
        {"Concrete", "concrete001", 0.02F, 0.92F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
        {"Structure", "totan", 0.04F, 0.76F, 0.0F, {0.62F,0.64F,0.66F,1.0F}, 3.0F},
    };
    const auto elapsed = tick > building.construction_started_tick ?
        tick - building.construction_started_tick : 0U;
    const auto progress = building.construction_duration == 0U ? 1.0F :
        std::clamp(static_cast<float>(elapsed) /
            static_cast<float>(building.construction_duration), 0.08F, 1.0F);
    float full_height = 3.0F;
    for (const auto& object : source.objects)
        full_height = std::max(full_height, object.position[1] + object.dimensions[1] * 0.5F);
    assets::AssetObject foundation;
    foundation.id = 1U;
    foundation.name = "Foundation";
    foundation.position = {0.0F, 0.15F, 0.0F};
    foundation.dimensions = {source.growable.footprint_width, 0.3F,
        source.growable.footprint_depth};
    foundation.face_materials.fill(0U);
    proxy.objects.push_back(foundation);
    assets::AssetObject frame;
    frame.id = 2U;
    frame.name = "Rising structure";
    frame.position = {0.0F, full_height * progress * 0.5F + 0.3F, 0.0F};
    frame.dimensions = {source.growable.footprint_width * 0.82F,
        std::max(0.5F, full_height * progress), source.growable.footprint_depth * 0.82F};
    frame.face_materials.fill(1U);
    proxy.objects.push_back(frame);
    return proxy;
}

bool append_transformed(RoadRenderMesh& destination, const RoadRenderMesh& source,
    const building::ParcelRecord& parcel, float scale, float ground_height) {
    if (destination.vertices.size() + source.vertices.size() > maximum_vertices ||
        destination.indices.size() + source.indices.size() > maximum_indices) return false;
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    destination.vertices.reserve(destination.vertices.size() + source.vertices.size());
    for (auto vertex : source.vertices) {
        const auto x = vertex.position[0] * scale;
        const auto z = vertex.position[2] * scale;
        vertex.position[0] = static_cast<float>(parcel.footprint.center_x) + x * cosine - z * sine;
        vertex.position[1] = ground_height + vertex.position[1] * scale;
        vertex.position[2] = static_cast<float>(parcel.footprint.center_z) + x * sine + z * cosine;
        destination.vertices.push_back(vertex);
    }
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    return true;
}

} // namespace

std::uint64_t growable_building_mesh_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick) {
    auto hash = revision_offset;
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* binding = system.asset_binding(building.id);
        const auto* parcel = system.find(building.parcel);
        if (binding == nullptr || parcel == nullptr) continue;
        hash = mix_revision(hash, building.id);
        for (const auto word : binding->revision.id.words) hash = mix_revision(hash, word);
        hash = mix_revision(hash, binding->revision.revision);
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(binding->scale));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.center_x));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.center_z));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.rotation));
        const auto ground = terrain == nullptr ? 0.0F : static_cast<float>(
            terrain->sample_render_height(parcel->footprint.center_x, parcel->footprint.center_z));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(ground));
        const bool constructing =
            building.lifecycle == building::BuildingLifecycleState::UnderConstruction;
        hash = mix_revision(hash, constructing ? 1U : 0U);
        if (constructing) {
            const auto elapsed = tick > building.construction_started_tick ?
                tick - building.construction_started_tick : 0U;
            const auto duration = std::max<std::uint64_t>(1U, building.construction_duration);
            constexpr std::uint64_t construction_steps = 16U;
            const auto step = std::min(construction_steps,
                static_cast<std::uint64_t>(static_cast<long double>(elapsed) *
                    construction_steps / duration));
            hash = mix_revision(hash, building.construction_started_tick);
            hash = mix_revision(hash, building.construction_duration);
            hash = mix_revision(hash, step);
        }
    }
    return hash;
}

bool build_growable_building_mesh(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick, RoadRenderMesh& output,
    GrowableBuildingMeshMetrics* output_metrics, std::string* error) {
    GrowableBuildingMeshMetrics metrics;
    RoadRenderMesh generated;
    std::unordered_map<assets::AssetRevision, RoadRenderMesh, RevisionHash> cache;
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* binding = system.asset_binding(building.id);
        if (binding == nullptr) continue;
        const auto* document = catalog.resolve(binding->revision);
        const auto* parcel = system.find(building.parcel);
        if (document == nullptr || parcel == nullptr) { ++metrics.missing_revisions; continue; }
        RoadRenderMesh mesh;
        if (building.lifecycle == building::BuildingLifecycleState::UnderConstruction) {
            const auto proxy = construction_proxy(*document, building, tick);
            if (!build_asset_preview_mesh(asset_root, proxy, mesh, error)) return false;
            ++metrics.construction_proxies;
        } else {
            const auto found = cache.find(binding->revision);
            if (found == cache.end()) {
                if (!build_asset_preview_mesh(asset_root, *document, mesh, error)) return false;
                cache.emplace(binding->revision, mesh);
            } else mesh = found->second;
        }
        const auto ground = terrain == nullptr ? 0.0F : static_cast<float>(
            terrain->sample_render_height(parcel->footprint.center_x, parcel->footprint.center_z));
        if (!append_transformed(generated, mesh, *parcel, binding->scale, ground)) {
            ++metrics.skipped_limits;
            continue;
        }
        ++metrics.authored_buildings;
    }
    output = std::move(generated);
    if (output_metrics != nullptr) *output_metrics = metrics;
    if (error != nullptr) error->clear();
    return true;
}

} // namespace metroplex::graphics
