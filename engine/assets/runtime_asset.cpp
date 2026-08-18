#include "engine/assets/runtime_asset.h"

#include <fstream>
#include <limits>
#include <stdexcept>

namespace metroplex::assets {

AssetType infer_asset_type(const std::filesystem::path& source) {
    const auto extension = source.extension().wstring();
    if (extension == L".png" || extension == L".jpg" || extension == L".jpeg" || extension == L".tga") return AssetType::Texture;
    if (extension == L".fbx" || extension == L".obj" || extension == L".gltf" || extension == L".glb") return AssetType::Mesh;
    if (extension == L".json") return AssetType::Definition;
    if (extension == L".map") return AssetType::Map;
    return AssetType::Generic;
}

void write_runtime_asset(const std::filesystem::path& output, AssetType type, std::span<const std::byte> payload) {
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::uint64_t>::max())) {
        throw std::runtime_error("asset payload is too large");
    }
    if (output.has_parent_path()) {
        std::filesystem::create_directories(output.parent_path());
    }
    RuntimeAssetHeader header{runtime_asset_magic, runtime_asset_version, static_cast<std::uint16_t>(type), static_cast<std::uint64_t>(payload.size())};
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) throw std::runtime_error("failed to open runtime asset for writing: " + output.string());
    stream.write(reinterpret_cast<const char*>(&header), sizeof(header));
    stream.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    if (!stream) throw std::runtime_error("failed to write runtime asset: " + output.string());
}

RuntimeAsset read_runtime_asset(const std::filesystem::path& input) {
    std::ifstream stream(input, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("failed to open runtime asset: " + input.string());
    const auto size = stream.tellg();
    if (size < static_cast<std::streamoff>(sizeof(RuntimeAssetHeader))) throw std::runtime_error("runtime asset is truncated");
    stream.seekg(0);
    RuntimeAsset asset;
    stream.read(reinterpret_cast<char*>(&asset.header), sizeof(asset.header));
    if (asset.header.magic != runtime_asset_magic) throw std::runtime_error("runtime asset magic mismatch");
    if (asset.header.version != runtime_asset_version) throw std::runtime_error("unsupported runtime asset version");
    const auto payload_size = static_cast<std::uint64_t>(size - static_cast<std::streamoff>(sizeof(RuntimeAssetHeader)));
    if (payload_size != asset.header.payload_size) throw std::runtime_error("runtime asset payload size mismatch");
    asset.payload.resize(static_cast<std::size_t>(asset.header.payload_size));
    stream.read(reinterpret_cast<char*>(asset.payload.data()), static_cast<std::streamsize>(asset.payload.size()));
    if (!stream) throw std::runtime_error("failed to read runtime asset payload");
    return asset;
}

} // namespace metroplex::assets
