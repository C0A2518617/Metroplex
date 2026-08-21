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
enum class AssetObjectKind : std::uint8_t { Box, Plane, Cylinder, ImportedMesh };
struct AssetTransform { float size=1,ground_offset=0,orientation_degrees=0; };
struct AssetMaterialSlot {
    std::string name,texture;
    float reflectivity=0,roughness=.5F,emission=0;
    std::array<float,4> base_color{1,1,1,1};
    float texture_scale_m=4;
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
    AssetTransform transform{};
    std::vector<AssetMaterialSlot> materials;
    std::vector<AssetObject> objects;
    AssetPreview preview{};
};
AssetUuid make_test_asset_uuid(std::uint64_t seed) noexcept;
// Editor metadata identity only; never use for simulation/save state.
AssetUuid make_asset_uuid() noexcept;
std::string to_string(const AssetUuid&); bool parse_uuid(const std::string&,AssetUuid&);
bool validate(const AssetDocument&,std::string* error=nullptr); std::uint64_t deterministic_hash(const AssetDocument&) noexcept;
bool save_document(const std::filesystem::path&,const AssetDocument&,std::string* error=nullptr); bool load_document(const std::filesystem::path&,AssetDocument&,std::string* error=nullptr);
bool encode_runtime(const AssetDocument&,AssetRevision,std::vector<std::byte>&,std::string* error=nullptr); bool decode_runtime(std::span<const std::byte>,AssetDocument&,AssetRevision&,std::string* error=nullptr);
class AssetRevisionCatalog { public: bool publish(const AssetDocument&,AssetRevision&,std::string* error=nullptr); const AssetDocument* get(const AssetRevision&) const noexcept; std::size_t size() const noexcept{return records_.size();} private: struct Record{AssetRevision ref;AssetDocument doc;std::uint64_t hash;};std::vector<Record> records_; };
bool publish_initial_revision(const AssetDocument&, AssetRevision&, RuntimeAsset* runtime=nullptr, std::string* error=nullptr);
}
