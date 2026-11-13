#pragma once
#include "engine/assets/runtime_asset.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace metroplex::assets {
struct AssetUuid { std::array<std::uint32_t,4> words{}; friend bool operator==(const AssetUuid&,const AssetUuid&)=default; };
struct AssetRevision { AssetUuid id{}; std::uint64_t revision=0; friend bool operator==(const AssetRevision&,const AssetRevision&)=default; };
enum class AssetBuilderType : std::uint8_t { Building, StationComponent, Prop, Vehicle, Infrastructure };
enum class AssetObjectKind : std::uint8_t {
    Box, Plane, Cylinder, ImportedMesh, Sphere, ParkBench, TreePlanter, BronzeRail, StoneParapet
};
enum class AssetAlphaMode : std::uint8_t { Opaque, Mask };
enum class GrowableBuildingUse : std::uint8_t {
    None = 0U,
    Residential = 1U << 0U,
    Commercial = 1U << 1U,
    Industrial = 1U << 2U,
    Office = 1U << 3U,
};
enum class GrowableBuildingDensity : std::uint8_t { Unspecified, Low, Medium, High };
struct GrowableBuildingMetadata {
    bool enabled = false;
    GrowableBuildingUse use = GrowableBuildingUse::None;
    GrowableBuildingDensity density = GrowableBuildingDensity::Unspecified;
    std::uint8_t level = 0U;
    float footprint_width = 0.0F;
    float footprint_depth = 0.0F;
    float road_frontage = 0.0F;
    float minimum_scale = 0.85F;
    float maximum_scale = 1.15F;
    std::string theme = "metroplex";
    friend bool operator==(const GrowableBuildingMetadata&, const GrowableBuildingMetadata&) = default;
};
struct AssetTransform { float size=1,ground_offset=0,orientation_degrees=0; };
struct AssetMaterialSlot {
    std::string name,texture;
    float reflectivity=0,roughness=.5F,emission=0;
    std::array<float,4> base_color{1,1,1,1};
    float texture_scale_m=4;
    // Mask is a depth-writing alpha-test material for foliage, railings and
    // fences. It deliberately does not imply alpha blending or draw sorting.
    AssetAlphaMode alpha_mode=AssetAlphaMode::Opaque;
    float alpha_cutoff=.5F;
    bool double_sided=false;
};
struct AssetAppearanceMaterialOverride {
    std::uint16_t slot=0;
    AssetMaterialSlot material{};
};
struct AssetAppearanceVariant {
    std::string id,name;
    float weight=1.0F;
    std::vector<AssetAppearanceMaterialOverride> overrides;
};
struct AssetObject {
    std::uint32_t id=1;
    AssetObjectKind kind=AssetObjectKind::Box;
    std::string name="Object";
    std::array<float,3> position{};
    std::array<float,3> rotation_degrees{};
    std::array<float,3> dimensions{1,1,1};
    // front, back, left, right, top, bottom. Plane/Cylinder use the first slot.
    std::array<std::uint16_t,6> face_materials{};
    std::array<std::uint32_t,3> array_count{1,1,1};
    std::array<float,3> array_spacing{};
    std::uint32_t segments=12;
};
struct AssetPreview { std::string camera,thumbnail; };
struct AssetDocument {
    AssetUuid id{};
    std::uint64_t revision=0;
    std::string name,mesh_path,provenance;
    AssetBuilderType asset_type=AssetBuilderType::Building;
    GrowableBuildingMetadata growable{};
    AssetTransform transform{};
    std::vector<AssetMaterialSlot> materials;
    // Optional coherent material sets. Empty keeps the legacy base appearance.
    std::vector<AssetAppearanceVariant> appearances;
    std::vector<AssetObject> objects;
    AssetPreview preview{};
};
constexpr bool is_building_component(AssetObjectKind kind) noexcept {
    return kind >= AssetObjectKind::ParkBench && kind <= AssetObjectKind::StoneParapet;
}
constexpr bool is_building_span(AssetObjectKind kind) noexcept {
    return kind == AssetObjectKind::BronzeRail || kind == AssetObjectKind::StoneParapet;
}
// Point components use start as their base and yaw as their facing. Spans use
// the two level endpoints, measured in the asset's unscaled local coordinates.
bool position_building_component(AssetObject&, std::array<float,3> start,
    std::array<float,3> end, float yaw) noexcept;
bool append_building_component(AssetDocument&, AssetObjectKind, std::array<float,3> start,
    std::array<float,3> end = {}, float yaw = 0.F, std::string* error = nullptr);
struct BuildingComponentPart {
    std::array<float,3> center{}, size{};
    unsigned material = 0;
    bool near_only = false;
    AssetObjectKind kind = AssetObjectKind::Box;
    bool foliage = false;
};
struct BuildingComponentParts {
    std::array<BuildingComponentPart, 40> parts{};
    std::size_t count = 0;
};
BuildingComponentParts building_component_parts(const AssetObject&) noexcept;
AssetUuid make_test_asset_uuid(std::uint64_t seed) noexcept;
// Editor metadata identity only; never use for simulation/save state.
AssetUuid make_asset_uuid() noexcept;
std::string to_string(const AssetUuid&); bool parse_uuid(const std::string&,AssetUuid&);
bool validate(const AssetDocument&,std::string* error=nullptr); std::uint64_t deterministic_hash(const AssetDocument&) noexcept;
struct ResolvedAssetAppearance { AssetDocument document; std::string id,name; };
[[nodiscard]] const AssetAppearanceVariant* select_asset_appearance(const AssetDocument&,std::uint64_t site_seed) noexcept;
[[nodiscard]] ResolvedAssetAppearance resolve_asset_appearance(const AssetDocument&,std::uint64_t site_seed);
bool save_document(const std::filesystem::path&,const AssetDocument&,std::string* error=nullptr); bool load_document(const std::filesystem::path&,AssetDocument&,std::string* error=nullptr);
bool encode_runtime(const AssetDocument&,AssetRevision,std::vector<std::byte>&,std::string* error=nullptr); bool decode_runtime(std::span<const std::byte>,AssetDocument&,AssetRevision&,std::string* error=nullptr);
class AssetRevisionCatalog { public: bool publish(const AssetDocument&,AssetRevision&,std::string* error=nullptr); const AssetDocument* get(const AssetRevision&) const noexcept; std::size_t size() const noexcept{return records_.size();} private: struct Record{AssetRevision ref;AssetDocument doc;std::uint64_t hash;};std::vector<Record> records_; };
bool publish_initial_revision(const AssetDocument&, AssetRevision&, RuntimeAsset* runtime=nullptr, std::string* error=nullptr);
}
