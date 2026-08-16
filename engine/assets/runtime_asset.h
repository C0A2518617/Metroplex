#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace metroplex::assets {

enum class AssetType : std::uint16_t {
    Unknown = 0,
    Generic = 1,
    Texture = 2,
    Mesh = 3,
    Definition = 4,
    Map = 5,
    UiIconAtlas = 6
};

struct RuntimeAssetHeader {
    std::uint32_t magic = 0;
    std::uint16_t version = 0;
    std::uint16_t type = 0;
    std::uint64_t payload_size = 0;
};

struct RuntimeAsset {
    RuntimeAssetHeader header;
    std::vector<std::byte> payload;
};

constexpr std::uint32_t runtime_asset_magic = 0x584C504D; // "MPLX" little-endian
constexpr std::uint16_t runtime_asset_version = 1;

AssetType infer_asset_type(const std::filesystem::path& source);
void write_runtime_asset(const std::filesystem::path& output, AssetType type, std::span<const std::byte> payload);
RuntimeAsset read_runtime_asset(const std::filesystem::path& input);

} // namespace metroplex::assets
