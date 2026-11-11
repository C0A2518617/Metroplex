#include "engine/assets/material_runtime.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace metroplex::assets {
namespace {

bool fail(std::string* error, const std::string& message) { if (error != nullptr) *error = message; return false; }

std::vector<std::string> split(const std::string& value, char delimiter) {
    std::vector<std::string> fields; std::stringstream stream(value); std::string field;
    while (std::getline(stream, field, delimiter)) fields.push_back(field);
    if (!value.empty() && value.back() == delimiter) fields.emplace_back();
    return fields;
}

template <typename T> bool number(const std::string& text, T& value) {
    const auto* begin = text.data(); const auto* end = begin + text.size();
    const auto result = std::from_chars(begin, end, value); return result.ec == std::errc{} && result.ptr == end;
}

bool floating(const std::string& text, float& value) {
    try { std::size_t used = 0; value = std::stof(text, &used); return used == text.size() && std::isfinite(value); }
    catch (...) { return false; }
}

std::optional<TextureUsage> texture_usage(const std::string& value) {
    if (value == "BaseColor") return TextureUsage::BaseColor; if (value == "Normal") return TextureUsage::Normal;
    if (value == "ORM") return TextureUsage::Orm; if (value == "Emissive") return TextureUsage::Emissive; return std::nullopt;
}

std::optional<MaterialClass> material_class(const std::string& value) {
    if (value == "Opaque") return MaterialClass::Opaque; if (value == "Cutout") return MaterialClass::Cutout;
    if (value == "Transparent") return MaterialClass::Transparent; if (value == "Emissive") return MaterialClass::Emissive;
    if (value == "Ground") return MaterialClass::Ground; if (value == "Decal") return MaterialClass::Decal; return std::nullopt;
}

bool supported_texture(const std::filesystem::path& path) {
    auto extension = path.extension().string(); std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".jpg" || extension == ".jpeg" || extension == ".png";
}

} // namespace

MaterialDefaults material_defaults(MaterialClass material_class) noexcept {
    switch (material_class) {
    case MaterialClass::Ground: return {0.92F, 0.0F, false};
    case MaterialClass::Decal: return {0.82F, 0.0F, false};
    case MaterialClass::Transparent: return {0.22F, 0.0F, false};
    case MaterialClass::Emissive: return {0.35F, 0.0F, true};
    case MaterialClass::Opaque: return {0.72F, 0.0F, false};
    case MaterialClass::Cutout: return {0.78F, 0.0F, false};
    }
    return {};
}

void apply_material_defaults(MaterialDefinition& material) noexcept {
    const auto defaults = material_defaults(material.material_class);
    if (!std::isfinite(material.roughness) || material.roughness <= 0.0F || material.roughness > 1.0F) material.roughness = defaults.roughness;
    if (!std::isfinite(material.metallic) || material.metallic < 0.0F || material.metallic > 1.0F) material.metallic = defaults.metallic;
}

TextureId resolve_material_texture(const MaterialDefinition& material, TextureUsage usage) noexcept {
    switch (usage) {
    case TextureUsage::BaseColor: return material.base_color == 0U ? fallback_texture_id : material.base_color;
    case TextureUsage::Normal: return material.normal == 0U ? fallback_texture_id : material.normal;
    case TextureUsage::Orm: return material.orm == 0U ? fallback_texture_id : material.orm;
    case TextureUsage::Emissive: return material.emissive == 0U ? fallback_texture_id : material.emissive;
    }
    return fallback_texture_id;
}

std::optional<std::array<std::uint32_t, 2>> inspect_jpeg_dimensions(const std::filesystem::path& path, std::string* error) {
    std::ifstream stream(path, std::ios::binary); if (!stream) { fail(error, "cannot open JPEG: " + path.string()); return std::nullopt; }
    auto byte = [&]() -> int { return stream.get(); };
    if (byte() != 0xff || byte() != 0xd8) { fail(error, "invalid JPEG signature: " + path.string()); return std::nullopt; }
    while (stream) {
        int prefix = byte(); while (prefix != 0xff && prefix >= 0) prefix = byte();
        int marker = byte(); while (marker == 0xff) marker = byte();
        if (marker < 0 || marker == 0xd9 || marker == 0xda) break;
        const int high = byte(), low = byte(); if (high < 0 || low < 0) break;
        const auto length = static_cast<std::uint16_t>((high << 8) | low); if (length < 2U) break;
        const bool sof = (marker >= 0xc0 && marker <= 0xc3) || (marker >= 0xc5 && marker <= 0xc7) || (marker >= 0xc9 && marker <= 0xcb) || (marker >= 0xcd && marker <= 0xcf);
        if (sof) {
            if (length < 7U || byte() < 0) break; const int hh = byte(), hl = byte(), wh = byte(), wl = byte();
            if (hh < 0 || hl < 0 || wh < 0 || wl < 0) break;
            const auto height = static_cast<std::uint32_t>((hh << 8) | hl), width = static_cast<std::uint32_t>((wh << 8) | wl);
            if (width == 0U || height == 0U) break; return std::array<std::uint32_t, 2>{width, height};
        }
        stream.seekg(static_cast<std::streamoff>(length - 2U), std::ios::cur);
    }
    fail(error, "malformed or unsupported JPEG: " + path.string()); return std::nullopt;
}

std::optional<std::array<std::uint32_t, 2>> inspect_texture_dimensions(const std::filesystem::path& path, std::string* error) {
    std::ifstream stream(path, std::ios::binary); if (!stream) { fail(error, "cannot open texture: " + path.string()); return std::nullopt; }
    std::array<unsigned char, 24> header{}; stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    constexpr std::array<unsigned char, 8> png_signature{0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    if (std::equal(png_signature.begin(), png_signature.end(), header.begin())) {
        const auto big_endian = [&](std::size_t offset) { return static_cast<std::uint32_t>(header[offset]) << 24U | static_cast<std::uint32_t>(header[offset + 1U]) << 16U | static_cast<std::uint32_t>(header[offset + 2U]) << 8U | static_cast<std::uint32_t>(header[offset + 3U]); };
        const auto width = big_endian(16U), height = big_endian(20U); if (width != 0U && height != 0U) return std::array<std::uint32_t, 2>{width, height};
        fail(error, "invalid PNG dimensions: " + path.string()); return std::nullopt;
    }
    return inspect_jpeg_dimensions(path, error);
}

TextureRegistry::TextureRegistry() {
    TextureDefinition fallback{}; fallback.id = fallback_texture_id; fallback.name = "__fallback_magenta_checker";
    fallback.width = 2U; fallback.height = 2U; fallback.resident_bytes = 16U; fallback.reference_count = 1U; fallback.residency = TextureResidency::Resident;
    fallback.provenance = {"Metroplex", "generated", "project"}; definitions_.push_back(std::move(fallback)); refresh_metrics();
}

bool TextureRegistry::register_texture(TextureDefinition definition, std::string* error) {
    if (definition.id == 0U || definition.id == fallback_texture_id || definition.name.empty()) return fail(error, "texture id/name is invalid");
    if (!supported_texture(definition.source_path)) return fail(error, "unsupported texture extension: " + definition.source_path.string());
    if (find(definition.id) != nullptr || find(definition.name) != nullptr) return fail(error, "duplicate texture id or name: " + definition.name);
    definitions_.push_back(std::move(definition)); std::sort(definitions_.begin(), definitions_.end(), [](const auto& a, const auto& b) { return a.id < b.id; }); refresh_metrics(); return true;
}

bool TextureRegistry::load_manifest(const std::filesystem::path& manifest, std::string* error) {
    std::ifstream stream(manifest); if (!stream) return fail(error, "cannot open texture manifest: " + manifest.string());
    std::error_code path_error;
    const auto allowed_root = std::filesystem::weakly_canonical(
        manifest.parent_path().parent_path(), path_error);
    if (path_error) return fail(error, "cannot resolve texture asset root: " + path_error.message());
    TextureRegistry candidate; std::string line; std::size_t line_number = 0;
    while (std::getline(stream, line)) {
        ++line_number; if (line.empty() || line[0] == '#') continue; const auto fields = split(line, '|');
        if ((fields.size() != 8U && fields.size() != 9U) || fields[0] != "texture") return fail(error, "invalid texture manifest line " + std::to_string(line_number));
        TextureDefinition value{}; if (!number(fields[1], value.id)) return fail(error, "invalid texture id at line " + std::to_string(line_number));
        const auto usage = texture_usage(fields[4]); if (!usage) return fail(error, "invalid texture usage at line " + std::to_string(line_number));
        const std::filesystem::path source_reference{fields[3]};
        if (source_reference.empty() || source_reference.is_absolute())
            return fail(error, "texture path must be relative at line " + std::to_string(line_number));
        path_error.clear();
        const auto source_path = std::filesystem::weakly_canonical(
            manifest.parent_path() / source_reference, path_error);
        if (path_error)
            return fail(error, "cannot resolve texture path at line " + std::to_string(line_number));
        path_error.clear();
        const auto relative = std::filesystem::relative(source_path, allowed_root, path_error);
        if (path_error || relative.empty() || relative.is_absolute() ||
            std::ranges::any_of(relative, [](const auto& component) { return component == ".."; }))
            return fail(error, "texture path escapes the permitted asset root at line " + std::to_string(line_number));
        if (fields.size() == 9U && (!number(fields[8], value.resident_dimension) ||
            (value.resident_dimension != 512U && value.resident_dimension != 1024U && value.resident_dimension != 2048U)))
            return fail(error, "texture resident dimension must be 512, 1024 or 2048 at line " + std::to_string(line_number));
        value.name = fields[2]; value.source_path = source_path; value.usage = *usage; value.provenance = {fields[5], fields[6], fields[7]};
        if (!candidate.register_texture(std::move(value), error)) return false;
    }
    definitions_ = std::move(candidate.definitions_); refresh_metrics(); return true;
}

const TextureDefinition* TextureRegistry::find(TextureId id) const noexcept { const auto it = std::lower_bound(definitions_.begin(), definitions_.end(), id, [](const auto& value, auto key) { return value.id < key; }); return it != definitions_.end() && it->id == id ? &*it : nullptr; }
TextureDefinition* TextureRegistry::find(TextureId id) noexcept { const auto it = std::lower_bound(definitions_.begin(), definitions_.end(), id, [](const auto& value, auto key) { return value.id < key; }); return it != definitions_.end() && it->id == id ? &*it : nullptr; }
const TextureDefinition* TextureRegistry::find(const std::string& name) const noexcept { const auto it = std::find_if(definitions_.begin(), definitions_.end(), [&](const auto& value) { return value.name == name; }); return it == definitions_.end() ? nullptr : &*it; }
TextureId TextureRegistry::resolve(TextureId requested, bool required) const noexcept { return find(requested) != nullptr ? requested : required ? fallback_texture_id : 0U; }

bool TextureRegistry::request(TextureId id, std::string* error) {
    auto* texture = find(id); if (texture == nullptr) return fail(error, "unknown texture id");
    if (id == fallback_texture_id) { ++texture->reference_count; return true; }
    texture->residency = TextureResidency::Requested; const auto dimensions = inspect_texture_dimensions(texture->source_path, error);
    std::error_code ec; const auto bytes = std::filesystem::file_size(texture->source_path, ec);
    if (!dimensions || ec) { texture->residency = TextureResidency::Failed; refresh_metrics(); return false; }
    texture->width = (*dimensions)[0]; texture->height = (*dimensions)[1]; texture->source_bytes = bytes;
    texture->resident_bytes = static_cast<std::uint64_t>(texture->width) * texture->height * 4U; texture->last_write_time = std::filesystem::last_write_time(texture->source_path, ec);
    ++texture->reference_count; texture->residency = TextureResidency::Resident; refresh_metrics(); return true;
}

bool TextureRegistry::evict(TextureId id) noexcept {
    auto* texture = find(id); if (texture == nullptr || id == fallback_texture_id) return false;
    if (texture->reference_count > 0U) --texture->reference_count; if (texture->reference_count == 0U) { texture->residency = TextureResidency::NonResident; texture->resident_bytes = 0U; }
    refresh_metrics(); return true;
}

std::size_t TextureRegistry::hot_reload(std::string* error) {
    std::size_t count = 0; for (auto& texture : definitions_) {
        if (texture.id == fallback_texture_id || texture.residency != TextureResidency::Resident) continue; std::error_code ec; const auto changed = std::filesystem::last_write_time(texture.source_path, ec);
        if (ec) { fail(error, "cannot stat texture for hot reload: " + texture.source_path.string()); continue; }
        if (changed == texture.last_write_time) continue; const auto references = texture.reference_count; texture.reference_count = 0U;
        if (request(texture.id, error)) { texture.reference_count = references; ++count; ++metrics_.reloads; }
    }
    refresh_metrics(); return count;
}

void TextureRegistry::refresh_metrics() noexcept {
    const auto reloads = metrics_.reloads; metrics_ = {}; metrics_.reloads = reloads; metrics_.definitions = definitions_.size();
    for (const auto& texture : definitions_) { metrics_.source_bytes += texture.source_bytes; metrics_.resident_bytes += texture.resident_bytes; if (texture.residency == TextureResidency::Resident) ++metrics_.resident; if (texture.residency == TextureResidency::Failed) ++metrics_.failed; }
}

bool MaterialRegistry::register_material(MaterialDefinition definition, std::string* error) {
    if (definition.id == 0U || definition.name.empty()) return fail(error, "material id/name is invalid");
    if (find(definition.id) != nullptr || find(definition.name) != nullptr) return fail(error, "duplicate material id or name: " + definition.name);
    if (!(definition.uv_scale > 0.0F) || !(definition.texels_per_meter > 0.0F) || !std::isfinite(definition.uv_scale) || !std::isfinite(definition.texels_per_meter)) return fail(error, "material texture scale is invalid");
    apply_material_defaults(definition);
    definitions_.push_back(std::move(definition)); std::sort(definitions_.begin(), definitions_.end(), [](const auto& a, const auto& b) { return a.id < b.id; }); return true;
}

bool MaterialRegistry::load_manifest(const std::filesystem::path& manifest, const TextureRegistry& textures, std::string* error) {
    std::ifstream stream(manifest); if (!stream) return fail(error, "cannot open material manifest: " + manifest.string());
    MaterialRegistry candidate; std::string line; std::size_t line_number = 0;
    while (std::getline(stream, line)) {
        ++line_number; if (line.empty() || line[0] == '#') continue; const auto fields = split(line, '|');
        if (fields.size() != 17U || fields[0] != "material") return fail(error, "invalid material manifest line " + std::to_string(line_number));
        MaterialDefinition value{}; if (!number(fields[1], value.id)) return fail(error, "invalid material id"); const auto kind = material_class(fields[3]); if (!kind) return fail(error, "invalid material class");
        value.name = fields[2]; value.material_class = *kind;
        const auto lookup = [&](const std::string& name, bool required) -> TextureId { if (name == "-") return required ? fallback_texture_id : 0U; const auto* texture = textures.find(name); return texture != nullptr ? texture->id : required ? fallback_texture_id : 0U; };
        value.base_color = lookup(fields[4], true); value.normal = lookup(fields[5], false); value.orm = lookup(fields[6], false); value.emissive = lookup(fields[7], false);
        if (!floating(fields[8], value.uv_scale) || !floating(fields[9], value.texels_per_meter) || !floating(fields[10], value.roughness) || !floating(fields[11], value.metallic) || !floating(fields[12], value.tint[0]) || !floating(fields[13], value.tint[1]) || !floating(fields[14], value.tint[2]) || !floating(fields[15], value.tint[3])) return fail(error, "invalid material numeric value at line " + std::to_string(line_number));
        if (fields[16] != "shared") return fail(error, "material scope must be shared"); if (!candidate.register_material(std::move(value), error)) return false;
    }
    definitions_ = std::move(candidate.definitions_); return true;
}

const MaterialDefinition* MaterialRegistry::find(MaterialId id) const noexcept { const auto it = std::lower_bound(definitions_.begin(), definitions_.end(), id, [](const auto& value, auto key) { return value.id < key; }); return it != definitions_.end() && it->id == id ? &*it : nullptr; }
const MaterialDefinition* MaterialRegistry::find(const std::string& name) const noexcept { const auto it = std::find_if(definitions_.begin(), definitions_.end(), [&](const auto& value) { return value.name == name; }); return it == definitions_.end() ? nullptr : &*it; }

} // namespace metroplex::assets
