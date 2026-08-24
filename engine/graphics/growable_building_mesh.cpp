#include "engine/graphics/growable_building_mesh.h"

#include "engine/graphics/asset_preview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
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

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

struct BuildingVisualVariation {
    std::uint64_t hash = 0U;
    float height_factor = 1.0F;
    std::uint32_t roof_variant = 0U;
};

BuildingVisualVariation building_visual_variation(std::uint64_t seed,
    assets::GrowableBuildingUse use) noexcept {
    const auto hash = splitmix64(seed ^
        (static_cast<std::uint64_t>(use) * 0xD6E8FEB86659FD93ULL));
    // Four readable height bands break the cloned skyline while retaining
    // believable floor proportions on the deliberately low-poly facades.
    constexpr std::array<float, 4U> urban_heights{0.86F, 0.96F, 1.07F, 1.18F};
    constexpr std::array<float, 4U> industrial_heights{0.94F, 0.99F, 1.04F, 1.10F};
    const auto band = static_cast<std::size_t>((hash >> 20U) & 3U);
    return {hash,
        use == assets::GrowableBuildingUse::Industrial ?
            industrial_heights[band] : urban_heights[band],
        static_cast<std::uint32_t>((hash >> 34U) & 3U)};
}

struct RevisionHash {
    std::size_t operator()(const assets::AssetRevision& revision) const noexcept {
        std::size_t value = static_cast<std::size_t>(revision.revision);
        for (const auto word : revision.id.words)
            value ^= static_cast<std::size_t>(word) + 0x9e3779b9U + (value << 6U) + (value >> 2U);
        return value;
    }
};

struct ConstructionMeshKey {
    assets::AssetRevision revision{};
    std::uint8_t step = 0U;

    bool operator==(const ConstructionMeshKey&) const noexcept = default;
};

struct ConstructionMeshKeyHash {
    std::size_t operator()(const ConstructionMeshKey& key) const noexcept {
        auto value = RevisionHash{}(key.revision);
        value ^= static_cast<std::size_t>(key.step) + 0x9e3779b9U +
            (value << 6U) + (value >> 2U);
        return value;
    }
};

struct MeshTemplateCache {
    std::filesystem::path asset_root;
    std::unordered_map<assets::AssetRevision, RoadRenderMesh, RevisionHash> authored;
    std::unordered_map<ConstructionMeshKey, RoadRenderMesh,
        ConstructionMeshKeyHash> construction;
};

MeshTemplateCache& mesh_template_cache(const std::filesystem::path& asset_root) {
    thread_local MeshTemplateCache cache;
    const auto normalized_root = asset_root.lexically_normal();
    if (cache.asset_root != normalized_root) {
        cache = {};
        cache.asset_root = normalized_root;
    }
    return cache;
}

constexpr std::uint64_t construction_steps = 16U;
constexpr std::uint32_t window_schedule_marker = 1U << 22U;
constexpr std::uint32_t window_use_shift = 16U;
constexpr std::uint32_t window_pattern_shift = 18U;
constexpr std::uint32_t authored_material_marker = 0x80000000U;

std::uint32_t window_use_code(assets::GrowableBuildingUse use) noexcept {
    switch (use) {
    case assets::GrowableBuildingUse::Residential: return 0U;
    case assets::GrowableBuildingUse::Commercial: return 1U;
    case assets::GrowableBuildingUse::Industrial: return 2U;
    case assets::GrowableBuildingUse::Office: return 3U;
    default: return 0U;
    }
}

std::uint8_t construction_step(const building::BuildingEntity& building,
    std::uint64_t tick) noexcept {
    const auto elapsed = tick > building.construction_started_tick ?
        tick - building.construction_started_tick : 0U;
    const auto duration = std::max<std::uint64_t>(1U, building.construction_duration);
    return static_cast<std::uint8_t>(std::min(construction_steps,
        static_cast<std::uint64_t>(static_cast<long double>(elapsed) *
            construction_steps / duration)));
}

assets::AssetDocument construction_proxy(const assets::AssetDocument& source,
    std::uint8_t step) {
    assets::AssetDocument proxy;
    proxy.id = assets::make_test_asset_uuid(0x434F4E5354525543ULL);
    proxy.name = "Construction proxy";
    proxy.asset_type = assets::AssetBuilderType::Building;
    proxy.materials = {
        {"Concrete", "concrete001", 0.02F, 0.92F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
        {"Structure", "totan", 0.12F, 0.62F, 0.0F, {0.34F,0.38F,0.42F,1.0F}, 3.0F},
        {"Safety", "", 0.03F, 0.82F, 0.0F, {0.96F,0.48F,0.08F,1.0F}, 4.0F},
    };
    const auto progress = std::clamp(static_cast<float>(step) /
        static_cast<float>(construction_steps), 0.08F, 1.0F);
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
    const auto built_height = std::max(0.5F, full_height * progress);
    const auto frame_width = std::max(0.8F, source.growable.footprint_width * 0.82F);
    const auto frame_depth = std::max(0.8F, source.growable.footprint_depth * 0.82F);
    const auto column_width = std::clamp(std::min(frame_width, frame_depth) * 0.055F,
        0.14F, 0.32F);
    std::uint32_t object_id = 2U;
    const auto add_box = [&proxy, &object_id](std::string name,
        std::array<float, 3> position, std::array<float, 3> dimensions,
        std::uint16_t material) {
        assets::AssetObject object;
        object.id = object_id++;
        object.name = std::move(name);
        object.position = position;
        object.dimensions = dimensions;
        object.face_materials.fill(material);
        proxy.objects.push_back(std::move(object));
    };
    const auto half_x = frame_width * 0.5F - column_width * 0.5F;
    const auto half_z = frame_depth * 0.5F - column_width * 0.5F;
    for (const auto x : {-half_x, half_x}) {
        for (const auto z : {-half_z, half_z}) {
            add_box("Steel column", {x, built_height * 0.5F + 0.3F, z},
                {column_width, built_height, column_width}, 1U);
        }
    }
    constexpr float floor_height = 3.0F;
    for (float floor_y = 0.45F; floor_y <= built_height + 0.01F;
        floor_y += floor_height) {
        add_box("Floor slab", {0.0F, floor_y + 0.3F, 0.0F},
            {frame_width, 0.16F, frame_depth}, 0U);
    }
    // The orange top beams make the temporary mesh unmistakably a live
    // construction state instead of a completed building left underneath.
    add_box("Safety beam front", {0.0F, built_height + 0.3F, half_z},
        {frame_width, 0.13F, column_width}, 2U);
    add_box("Safety beam back", {0.0F, built_height + 0.3F, -half_z},
        {frame_width, 0.13F, column_width}, 2U);
    add_box("Safety beam left", {-half_x, built_height + 0.3F, 0.0F},
        {column_width, 0.13F, frame_depth}, 2U);
    add_box("Safety beam right", {half_x, built_height + 0.3F, 0.0F},
        {column_width, 0.13F, frame_depth}, 2U);
    return proxy;
}

bool append_transformed(RoadRenderMesh& destination, const RoadRenderMesh& source,
    const building::ParcelRecord& parcel, float scale, float ground_height,
    std::uint64_t visual_seed, assets::GrowableBuildingUse use) {
    if (destination.vertices.size() + source.vertices.size() > maximum_vertices ||
        destination.indices.size() + source.indices.size() > maximum_indices) return false;
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    const auto variation = building_visual_variation(visual_seed, use);
    const auto lighting_pattern = static_cast<std::uint32_t>(variation.hash & 0x0FU);
    const auto lighting_metadata = window_schedule_marker |
        (window_use_code(use) << window_use_shift) |
        (lighting_pattern << window_pattern_shift);
    const auto tint_seed = splitmix64(variation.hash ^ 0x54494E5456415259ULL);
    const std::array<float, 3> tint{
        0.94F + static_cast<float>(tint_seed & 0x0FU) * (0.07F / 15.0F),
        0.95F + static_cast<float>((tint_seed >> 4U) & 0x0FU) * (0.06F / 15.0F),
        0.94F + static_cast<float>((tint_seed >> 8U) & 0x0FU) * (0.08F / 15.0F)};
    destination.vertices.reserve(destination.vertices.size() + source.vertices.size());
    for (auto vertex : source.vertices) {
        const auto x = vertex.position[0] * scale;
        const auto z = vertex.position[2] * scale;
        vertex.position[0] = static_cast<float>(parcel.footprint.center_x) + x * cosine - z * sine;
        vertex.position[1] = ground_height + vertex.position[1] * scale *
            variation.height_factor;
        vertex.position[2] = static_cast<float>(parcel.footprint.center_z) + x * sine + z * cosine;
        vertex.color[0] = std::clamp(vertex.color[0] * tint[0], 0.0F, 1.0F);
        vertex.color[1] = std::clamp(vertex.color[1] * tint[1], 0.0F, 1.0F);
        vertex.color[2] = std::clamp(vertex.color[2] * tint[2], 0.0F, 1.0F);
        vertex.asset_material |= lighting_metadata;
        destination.vertices.push_back(vertex);
    }
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    return true;
}

std::uint32_t authored_material_flags(float reflectivity, float roughness,
    float emission = 0.0F) noexcept {
    const auto encode = [](float value) noexcept {
        return static_cast<std::uint32_t>(std::lround(
            std::clamp(value, 0.0F, 1.0F) * 255.0F));
    };
    return authored_material_marker | encode(reflectivity) |
        (encode(roughness) << 8U) | (encode(emission) << 16U);
}

bool append_local_box(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float center_y, float center_z, float width, float height, float depth,
    const std::array<float, 4>& color, std::uint32_t material,
    std::uint32_t asset_metadata = 0U) {
    if (mesh.vertices.size() + 8U > maximum_vertices ||
        mesh.indices.size() + 36U > maximum_indices || width <= 0.0F ||
        height <= 0.0F || depth <= 0.0F) return false;
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    const auto half_width = width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t upper = 0U; upper < 2U; ++upper) {
        for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
            const auto local_x = center_x +
                ((corner == 0U || corner == 3U) ? -half_width : half_width);
            const auto local_z = center_z + (corner < 2U ? -half_depth : half_depth);
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(parcel.footprint.center_x) +
                local_x * cosine - local_z * sine;
            vertex.position[1] = center_y + static_cast<float>(upper) * height;
            vertex.position[2] = static_cast<float>(parcel.footprint.center_z) +
                local_x * sine + local_z * cosine;
            std::copy(color.begin(), color.end(), vertex.color);
            vertex.road_flags = material;
            // Keep the authored-building metadata contract uniform across the
            // main asset and its inexpensive lot dressing. Emission is still
            // zero unless the material explicitly requests it.
            vertex.asset_material = asset_metadata | window_schedule_marker;
            mesh.vertices.push_back(vertex);
        }
    }
    constexpr std::uint32_t faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
    return true;
}

void append_lot_dressing(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    const assets::AssetDocument& document, float scale, float ground_height,
    const building::BuildingEntity& building) {
    const auto seed = building.variation_seed == 0U ? building.id : building.variation_seed;
    const auto use = document.growable.use;
    const auto visual_variation = building_visual_variation(seed, use);
    const auto parcel_width = static_cast<float>(parcel.footprint.width);
    const auto parcel_depth = static_cast<float>(parcel.footprint.depth);
    const auto building_width = std::min(parcel_width,
        std::max(1.0F, document.growable.footprint_width * scale));
    const auto building_depth = std::min(parcel_depth,
        std::max(1.0F, document.growable.footprint_depth * scale));
    const auto completed = building.lifecycle !=
        building::BuildingLifecycleState::UnderConstruction;

    // A slightly oversized plinth removes the floating-box look and gives a
    // stable material transition even when the terrain slopes between samples.
    const auto plinth_color = use == assets::GrowableBuildingUse::Industrial ?
        std::array<float, 4>{0.30F,0.31F,0.30F,1.0F} :
        std::array<float, 4>{0.40F,0.41F,0.39F,1.0F};
    (void)append_local_box(mesh, parcel, 0.0F, ground_height + 0.015F, 0.0F,
        std::min(parcel_width + 0.34F, building_width + 0.70F), 0.12F,
        std::min(parcel_depth + 0.30F, building_depth + 0.62F), plinth_color,
        authored_material_flags(0.03F, 0.90F));

    const auto front_z = building_depth * 0.5F + 0.18F;
    if (!completed) {
        const std::array<float, 4> barrier{0.96F,0.48F,0.06F,1.0F};
        (void)append_local_box(mesh, parcel, 0.0F, ground_height + 0.14F, front_z,
            std::max(1.5F, building_width * 0.55F), 0.34F, 0.12F, barrier,
            authored_material_flags(0.04F, 0.76F));
        const std::array<float, 4> materials{0.34F,0.37F,0.39F,1.0F};
        (void)append_local_box(mesh, parcel, building_width * 0.30F,
            ground_height + 0.08F, front_z + 0.22F, building_width * 0.22F,
            0.16F, 0.65F, materials, authored_material_flags(0.10F, 0.70F));
        return;
    }

    const auto variant = static_cast<std::uint32_t>((seed ^ (seed >> 32U)) & 3U);
    if (use == assets::GrowableBuildingUse::Residential) {
        const std::array<float, 4> planter{0.20F,0.29F,0.15F,1.0F};
        const auto side = std::max(0.65F, building_width * 0.34F);
        (void)append_local_box(mesh, parcel, -side, ground_height + 0.10F, front_z,
            0.72F, 0.24F, 0.52F, planter, authored_material_flags(0.02F, 0.96F));
        if (variant != 0U) {
            (void)append_local_box(mesh, parcel, side, ground_height + 0.10F, front_z,
                0.72F, 0.24F, 0.52F, planter, authored_material_flags(0.02F, 0.96F));
        }
    } else if (use == assets::GrowableBuildingUse::Industrial) {
        const std::array<float, 4> dock{0.28F,0.29F,0.30F,1.0F};
        (void)append_local_box(mesh, parcel, 0.0F, ground_height + 0.08F, front_z,
            building_width * 0.62F, 0.16F, 1.10F, dock,
            authored_material_flags(0.02F, 0.94F));
        const std::array<float, 4> safety{0.86F,0.62F,0.08F,1.0F};
        (void)append_local_box(mesh, parcel, -building_width * 0.31F,
            ground_height + 0.03F, front_z + 0.58F, 0.16F, 0.06F, 1.15F,
            safety, authored_material_flags(0.03F, 0.84F));
    } else {
        const std::array<float, 4> canopy{0.48F,0.51F,0.54F,1.0F};
        (void)append_local_box(mesh, parcel, 0.0F, ground_height + 2.55F, front_z,
            std::min(3.8F, building_width * 0.42F), 0.16F, 0.85F, canopy,
            authored_material_flags(0.18F, 0.42F));
        const std::array<float, 4> entrance{0.82F,0.64F,0.35F,1.0F};
        (void)append_local_box(mesh, parcel, 0.0F, ground_height + 0.025F,
            front_z + 0.42F, std::min(3.2F, building_width * 0.34F), 0.05F,
            1.15F, entrance, authored_material_flags(0.05F, 0.82F, 0.22F),
            window_schedule_marker | (window_use_code(use) << window_use_shift) |
                (static_cast<std::uint32_t>(seed & 0x0FU) << window_pattern_shift));
    }

    float authored_roof = 0.0F;
    for (const auto& object : document.objects) {
        // Find the structural roof, not the top of an already-authored HVAC
        // box, stack, or tank. Using the latter as a base made the additional
        // deterministic equipment float one storey above some buildings.
        if (object.name.find("equipment") != std::string::npos ||
            object.name.find("Equipment") != std::string::npos ||
            object.name.find("stack") != std::string::npos ||
            object.name.find("Stack") != std::string::npos ||
            object.name.find("tank") != std::string::npos ||
            object.name.find("Tank") != std::string::npos)
            continue;
        authored_roof = std::max(authored_roof,
            object.position[1] + object.dimensions[1] * 0.5F);
    }
    const auto roof_y = ground_height + authored_roof * scale *
        visual_variation.height_factor + 0.02F;
    if (authored_roof * scale > 5.0F && building_width > 4.0F && building_depth > 4.0F) {
        const auto tone = 0.32F + static_cast<float>(
            (visual_variation.hash >> 48U) & 0x0FU) * (0.10F / 15.0F);
        const std::array<float, 4> equipment{tone, tone + 0.015F, tone + 0.025F, 1.0F};
        const auto equipment_material = authored_material_flags(0.16F, 0.62F);
        const auto width = building_width * 0.18F;
        const auto depth = building_depth * 0.16F;
        if (visual_variation.roof_variant == 0U) {
            (void)append_local_box(mesh, parcel, -building_width * 0.20F, roof_y,
                building_depth * 0.08F, width, 0.62F, depth, equipment,
                equipment_material);
            (void)append_local_box(mesh, parcel, building_width * 0.20F, roof_y,
                -building_depth * 0.10F, width * 0.82F, 0.48F, depth,
                equipment, equipment_material);
        } else if (visual_variation.roof_variant == 1U) {
            (void)append_local_box(mesh, parcel, 0.0F, roof_y, 0.0F,
                building_width * 0.38F, 0.94F, building_depth * 0.28F,
                equipment, equipment_material);
        } else if (visual_variation.roof_variant == 2U) {
            (void)append_local_box(mesh, parcel, -building_width * 0.16F, roof_y,
                0.0F, width * 0.72F, 0.50F, depth * 1.45F, equipment,
                equipment_material);
            (void)append_local_box(mesh, parcel, building_width * 0.16F, roof_y,
                0.0F, width * 0.72F, 0.50F, depth * 1.45F, equipment,
                equipment_material);
            const std::array<float, 4> mast{0.22F,0.23F,0.25F,1.0F};
            (void)append_local_box(mesh, parcel, building_width * 0.29F,
                roof_y, -building_depth * 0.18F, 0.12F, 2.15F, 0.12F,
                mast, authored_material_flags(0.22F, 0.42F));
        } else {
            const auto parapet = std::max(0.12F, std::min(building_width,
                building_depth) * 0.018F);
            (void)append_local_box(mesh, parcel, 0.0F, roof_y,
                building_depth * 0.43F, building_width * 0.86F, 0.32F,
                parapet, equipment, equipment_material);
            (void)append_local_box(mesh, parcel, 0.0F, roof_y,
                -building_depth * 0.43F, building_width * 0.86F, 0.32F,
                parapet, equipment, equipment_material);
            (void)append_local_box(mesh, parcel, building_width * 0.43F,
                roof_y, 0.0F, parapet, 0.32F, building_depth * 0.86F,
                equipment, equipment_material);
            (void)append_local_box(mesh, parcel, -building_width * 0.43F,
                roof_y, 0.0F, parapet, 0.32F, building_depth * 0.86F,
                equipment, equipment_material);
        }
    }
}

} // namespace

std::uint64_t growable_building_mesh_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick) {
    auto hash = revision_offset;
    hash = mix_revision(hash, 0x4255494C44564152ULL); // visual variation v2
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
        hash = mix_revision(hash, building.variation_seed);
        const auto ground = terrain == nullptr ? 0.0F : static_cast<float>(
            terrain->sample_render_height(parcel->footprint.center_x, parcel->footprint.center_z));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(ground));
        const bool constructing =
            building.lifecycle == building::BuildingLifecycleState::UnderConstruction;
        hash = mix_revision(hash, constructing ? 1U : 0U);
        if (constructing) {
            hash = mix_revision(hash, building.construction_started_tick);
            hash = mix_revision(hash, building.construction_duration);
            hash = mix_revision(hash, construction_step(building, tick));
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
    // Appending one authored template per building used to reserve exactly the
    // next size on every iteration. A synchronized construction wave therefore
    // copied the accumulated city mesh hundreds of times. Built-in authored
    // buildings stay below these conservative template estimates; the hard
    // mesh limits still protect unusually large imported assets.
    const auto building_count = system.buildings().size();
    generated.vertices.reserve(std::min(maximum_vertices,
        building_count > maximum_vertices / 128U ? maximum_vertices :
            building_count * 128U));
    generated.indices.reserve(std::min(maximum_indices,
        building_count > maximum_indices / 192U ? maximum_indices :
            building_count * 192U));
    auto& templates = mesh_template_cache(asset_root);
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* binding = system.asset_binding(building.id);
        if (binding == nullptr) continue;
        const auto* document = catalog.resolve(binding->revision);
        const auto* parcel = system.find(building.parcel);
        if (document == nullptr || parcel == nullptr) { ++metrics.missing_revisions; continue; }
        RoadRenderMesh mesh;
        if (building.lifecycle == building::BuildingLifecycleState::UnderConstruction) {
            const ConstructionMeshKey key{binding->revision,
                construction_step(building, tick)};
            const auto found = templates.construction.find(key);
            if (found == templates.construction.end()) {
                const auto proxy = construction_proxy(*document, key.step);
                if (!build_asset_preview_mesh(asset_root, proxy, mesh, error)) return false;
                templates.construction.emplace(key, mesh);
            } else {
                mesh = found->second;
            }
            ++metrics.construction_proxies;
        } else {
            const auto found = templates.authored.find(binding->revision);
            if (found == templates.authored.end()) {
                if (!build_asset_preview_mesh(asset_root, *document, mesh, error)) return false;
                templates.authored.emplace(binding->revision, mesh);
            } else mesh = found->second;
        }
        const auto ground = terrain == nullptr ? 0.0F : static_cast<float>(
            terrain->sample_render_height(parcel->footprint.center_x, parcel->footprint.center_z));
        // Built-in authored geometry can improve between executable versions
        // while an older save still carries the scale selected for the previous
        // footprint. Never let that stale scale push a widened building across
        // its legacy parcel boundary.
        const auto parcel_fit_scale = std::min(
            static_cast<float>(parcel->footprint.width) /
                std::max(0.01F, document->growable.footprint_width),
            static_cast<float>(parcel->footprint.depth) /
                std::max(0.01F, document->growable.footprint_depth));
        const auto effective_scale = std::max(0.05F,
            std::min(binding->scale, parcel_fit_scale));
        const auto visual_seed = building.variation_seed == 0U ?
            building.id : building.variation_seed;
        if (!append_transformed(generated, mesh, *parcel, effective_scale, ground,
                visual_seed, document->growable.use)) {
            ++metrics.skipped_limits;
            continue;
        }
        append_lot_dressing(generated, *parcel, *document, effective_scale, ground,
            building);
        ++metrics.authored_buildings;
    }
    output = std::move(generated);
    if (output_metrics != nullptr) *output_metrics = metrics;
    if (error != nullptr) error->clear();
    return true;
}

namespace {

bool build_growable_building_gallery_range_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t first_asset,
    std::size_t maximum_buildings, std::size_t requested_columns,
    bool align_to_capture_camera, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error) {
    constexpr double spacing_x = 18.0;
    constexpr double spacing_z = 18.0;
    const auto assets = catalog.assets();
    if (assets.empty() || first_asset >= assets.size() || maximum_buildings == 0U) {
        if (error != nullptr) *error = "growable building gallery range is empty";
        return false;
    }
    const auto building_count = std::min(maximum_buildings, assets.size() - first_asset);
    const auto columns = std::min(std::max<std::size_t>(1U, requested_columns), building_count);
    const auto rows = (building_count + columns - 1U) / columns;

    RoadRenderMesh generated;
    generated.vertices.reserve(std::min(maximum_vertices, building_count * 128U));
    generated.indices.reserve(std::min(maximum_indices, building_count * 192U));
    GrowableBuildingGalleryLayout layout{};
    layout.building_count = building_count;
    auto minimum_x = std::numeric_limits<double>::max();
    auto minimum_z = std::numeric_limits<double>::max();
    auto maximum_x = std::numeric_limits<double>::lowest();
    auto maximum_z = std::numeric_limits<double>::lowest();

    auto& templates = mesh_template_cache(asset_root);
    for (std::size_t local_index = 0U; local_index < building_count; ++local_index) {
        const auto asset_index = first_asset + local_index;
        const auto& asset = assets[asset_index];
        const auto found = templates.authored.find(asset.revision);
        RoadRenderMesh mesh;
        if (found == templates.authored.end()) {
            if (!build_asset_preview_mesh(asset_root, asset.document, mesh, error)) return false;
            templates.authored.emplace(asset.revision, mesh);
        } else {
            mesh = found->second;
        }

        const auto column = local_index % columns;
        const auto row = local_index / columns;
        const auto local_x =
            (static_cast<double>(column) - static_cast<double>(columns - 1U) * 0.5) * spacing_x;
        const auto local_z =
            (static_cast<double>(row) - static_cast<double>(rows - 1U) * 0.5) * spacing_z;
        building::ParcelRecord parcel{};
        if (align_to_capture_camera) {
            constexpr double inverse_root_two = 0.70710678118654752440;
            parcel.footprint.center_x = (local_x + local_z) * inverse_root_two;
            parcel.footprint.center_z = (-local_x + local_z) * inverse_root_two;
        } else {
            parcel.footprint.center_x = local_x;
            parcel.footprint.center_z = local_z;
        }
        parcel.footprint.width = asset.document.growable.footprint_width;
        parcel.footprint.depth = asset.document.growable.footprint_depth;
        // The fixed capture camera looks toward +X/+Z, so its eye is on the
        // -X/-Z side of the gallery.  Built assets define local +Z as their
        // road frontage; turn detail-page buildings around to expose that
        // authored front together with one side in the 45-degree review shot.
        parcel.footprint.rotation = align_to_capture_camera ? std::numbers::pi : 0.0;
        if (!append_transformed(generated, mesh, parcel, 1.0F, 0.0F,
                static_cast<std::uint64_t>(asset_index + 1U), asset.document.growable.use)) {
            if (error != nullptr) *error = "growable building gallery exceeded mesh limits";
            return false;
        }
        building::BuildingEntity gallery_building{};
        gallery_building.id = static_cast<std::uint64_t>(asset_index + 1U);
        gallery_building.variation_seed = gallery_building.id * 0x9E3779B97F4A7C15ULL;
        gallery_building.lifecycle = building::BuildingLifecycleState::Active;
        append_lot_dressing(generated, parcel, asset.document, 1.0F, 0.0F,
            gallery_building);
        const auto half_width = static_cast<double>(parcel.footprint.width) * 0.5;
        const auto half_depth = static_cast<double>(parcel.footprint.depth) * 0.5;
        minimum_x = std::min(minimum_x, parcel.footprint.center_x - half_width);
        maximum_x = std::max(maximum_x, parcel.footprint.center_x + half_width);
        minimum_z = std::min(minimum_z, parcel.footprint.center_z - half_depth);
        maximum_z = std::max(maximum_z, parcel.footprint.center_z + half_depth);
        for (const auto& object : asset.document.objects) {
            layout.maximum_height = std::max(layout.maximum_height,
                static_cast<double>(object.position[1] + object.dimensions[1] * 0.5F));
        }
    }
    layout.center_x = (minimum_x + maximum_x) * 0.5;
    layout.center_z = (minimum_z + maximum_z) * 0.5;
    layout.width = maximum_x - minimum_x;
    layout.depth = maximum_z - minimum_z;
    output = std::move(generated);
    if (output_layout != nullptr) *output_layout = layout;
    if (error != nullptr) error->clear();
    return true;
}

} // namespace

bool build_growable_building_gallery_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error) {
    return build_growable_building_gallery_range_mesh(catalog, asset_root, 0U,
        catalog.size(), 6U, false, output, output_layout, error);
}

bool build_growable_building_gallery_page_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t first_asset,
    std::size_t maximum_buildings, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error) {
    return build_growable_building_gallery_range_mesh(catalog, asset_root,
        first_asset, maximum_buildings, 6U, true, output, output_layout, error);
}

} // namespace metroplex::graphics
