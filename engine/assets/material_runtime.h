#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::assets {

using TextureId = std::uint64_t;
using MaterialId = std::uint64_t;

inline constexpr TextureId fallback_texture_id = ~TextureId{0};

enum class TextureUsage : std::uint8_t { BaseColor, Normal, Orm, Emissive };
enum class TextureResidency : std::uint8_t { NonResident, Requested, Resident, Failed };
enum class MaterialClass : std::uint8_t { Opaque, Cutout, Transparent, Emissive, Ground, Decal };

struct AssetProvenance {
    std::string author;
    std::string source;
    std::string license;
};

struct TextureDefinition {
    TextureId id = 0;
    std::string name;
    std::filesystem::path source_path;
    TextureUsage usage = TextureUsage::BaseColor;
    AssetProvenance provenance;
    // Optional ninth manifest field; existing eight-field artwork remains 512px.
    std::uint32_t resident_dimension = 512;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t source_bytes = 0;
    std::uint64_t resident_bytes = 0;
    std::uint32_t reference_count = 0;
    TextureResidency residency = TextureResidency::NonResident;
    std::filesystem::file_time_type last_write_time{};
};

struct MaterialDefinition {
    MaterialId id = 0;
    std::string name;
    MaterialClass material_class = MaterialClass::Opaque;
    TextureId base_color = fallback_texture_id;
    TextureId normal = 0;
    TextureId orm = 0;
    TextureId emissive = 0;
    std::array<float, 4> tint{1.0F, 1.0F, 1.0F, 1.0F};
    float uv_scale = 1.0F;
    float texels_per_meter = 32.0F;
    float roughness = 0.7F;
    float metallic = 0.0F;
};

struct MaterialDefaults {
    float roughness = 0.7F;
    float metallic = 0.0F;
    bool emissive = false;
};

[[nodiscard]] MaterialDefaults material_defaults(MaterialClass material_class) noexcept;
void apply_material_defaults(MaterialDefinition& material) noexcept;
[[nodiscard]] TextureId resolve_material_texture(const MaterialDefinition& material, TextureUsage usage) noexcept;

struct TextureRegistryMetrics {
    std::size_t definitions = 0;
    std::size_t resident = 0;
    std::size_t failed = 0;
    std::uint64_t source_bytes = 0;
    std::uint64_t resident_bytes = 0;
    std::uint64_t reloads = 0;
};

class TextureRegistry {
public:
    TextureRegistry();
    bool load_manifest(const std::filesystem::path& manifest, std::string* error = nullptr);
    bool register_texture(TextureDefinition definition, std::string* error = nullptr);
    const TextureDefinition* find(TextureId id) const noexcept;
    const TextureDefinition* find(const std::string& name) const noexcept;
    TextureDefinition* find(TextureId id) noexcept;
    TextureId resolve(TextureId requested, bool required) const noexcept;
    bool request(TextureId id, std::string* error = nullptr);
    bool evict(TextureId id) noexcept;
    std::size_t hot_reload(std::string* error = nullptr);
    const std::vector<TextureDefinition>& definitions() const noexcept { return definitions_; }
    const TextureRegistryMetrics& metrics() const noexcept { return metrics_; }

private:
    void refresh_metrics() noexcept;
    std::vector<TextureDefinition> definitions_;
    TextureRegistryMetrics metrics_{};
};

class MaterialRegistry {
public:
    bool load_manifest(const std::filesystem::path& manifest, const TextureRegistry& textures, std::string* error = nullptr);
    bool register_material(MaterialDefinition definition, std::string* error = nullptr);
    const MaterialDefinition* find(MaterialId id) const noexcept;
    const MaterialDefinition* find(const std::string& name) const noexcept;
    const std::vector<MaterialDefinition>& definitions() const noexcept { return definitions_; }

private:
    std::vector<MaterialDefinition> definitions_;
};

std::optional<std::array<std::uint32_t, 2>> inspect_jpeg_dimensions(const std::filesystem::path& path, std::string* error = nullptr);
std::optional<std::array<std::uint32_t, 2>> inspect_texture_dimensions(const std::filesystem::path& path, std::string* error = nullptr);

} // namespace metroplex::assets
