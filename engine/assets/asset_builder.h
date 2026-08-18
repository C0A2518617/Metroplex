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
struct AssetTransform { float size=1,ground_offset=0,orientation_degrees=0; };
struct AssetMaterialSlot { std::string name,texture; float reflectivity=0,roughness=.5F,emission=0; };
struct AssetPreview { std::string camera,thumbnail; };
struct AssetDocument { AssetUuid id{}; std::uint64_t revision=0; std::string name,mesh_path,provenance; AssetTransform transform{}; std::vector<AssetMaterialSlot> materials; AssetPreview preview{}; };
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
