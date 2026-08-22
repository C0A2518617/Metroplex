#include "engine/assets/asset_builder.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <random>
#include <sstream>

namespace metroplex::assets {
namespace {

constexpr std::uintmax_t maximum_asset_document_bytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t maximum_materials = 256U;
constexpr std::size_t maximum_objects = 512U;
constexpr std::uint64_t maximum_instances = 4096U;

bool fail(std::string* error, const char* message) {
    if (error != nullptr) *error = message;
    return false;
}

bool bad_text(const std::string& value) {
    for (const unsigned char character : value)
        if (character < 0x20U || character == 0x7fU) return true;
    return false;
}

bool same_bits(float left, float right) noexcept {
    return std::bit_cast<std::uint32_t>(left) == std::bit_cast<std::uint32_t>(right);
}

template <std::size_t Size>
bool same_floats(const std::array<float, Size>& left,
    const std::array<float, Size>& right) noexcept {
    for (std::size_t index = 0; index < Size; ++index)
        if (!same_bits(left[index], right[index])) return false;
    return true;
}

bool same_document(const AssetDocument& left, const AssetDocument& right) noexcept {
    if (left.id != right.id || left.revision != right.revision ||
        left.name != right.name || left.mesh_path != right.mesh_path ||
        left.provenance != right.provenance || left.asset_type != right.asset_type ||
        left.growable != right.growable ||
        !same_bits(left.transform.size, right.transform.size) ||
        !same_bits(left.transform.ground_offset, right.transform.ground_offset) ||
        !same_bits(left.transform.orientation_degrees, right.transform.orientation_degrees) ||
        left.preview.camera != right.preview.camera ||
        left.preview.thumbnail != right.preview.thumbnail ||
        left.materials.size() != right.materials.size() ||
        left.objects.size() != right.objects.size()) return false;
    for (std::size_t index = 0; index < left.materials.size(); ++index) {
        const auto& a = left.materials[index];
        const auto& b = right.materials[index];
        if (a.name != b.name || a.texture != b.texture ||
            !same_bits(a.reflectivity, b.reflectivity) ||
            !same_bits(a.roughness, b.roughness) ||
            !same_bits(a.emission, b.emission) ||
            !same_floats(a.base_color, b.base_color) ||
            !same_bits(a.texture_scale_m, b.texture_scale_m) ||
            a.alpha_mode != b.alpha_mode ||
            !same_bits(a.alpha_cutoff, b.alpha_cutoff) ||
            a.double_sided != b.double_sided) return false;
    }
    for (std::size_t index = 0; index < left.objects.size(); ++index) {
        const auto& a = left.objects[index];
        const auto& b = right.objects[index];
        if (a.id != b.id || a.kind != b.kind || a.name != b.name ||
            !same_floats(a.position, b.position) ||
            !same_floats(a.rotation_degrees, b.rotation_degrees) ||
            !same_floats(a.dimensions, b.dimensions) ||
            a.face_materials != b.face_materials || a.array_count != b.array_count ||
            !same_floats(a.array_spacing, b.array_spacing) || a.segments != b.segments)
            return false;
    }
    return true;
}

bool parse_size(const std::string& line, std::size_t maximum, std::size_t& output) {
    try {
        std::size_t consumed = 0;
        const auto value = std::stoull(line, &consumed);
        if (consumed != line.size() || value > maximum) return false;
        output = static_cast<std::size_t>(value);
        return true;
    } catch (...) { return false; }
}

bool trailing(std::stringstream& stream) noexcept {
    stream >> std::ws;
    return stream.peek() != std::char_traits<char>::eof();
}

bool parse_material(const std::string& line, bool legacy, bool alpha_metadata,
    AssetMaterialSlot& material) {
    std::stringstream stream(line);
    stream.imbue(std::locale::classic());
    if (!std::getline(stream, material.name, '\t') ||
        !std::getline(stream, material.texture, '\t') ||
        !(stream >> material.reflectivity >> material.roughness >> material.emission)) return false;
    if (!legacy && !(stream >> material.base_color[0] >> material.base_color[1] >>
        material.base_color[2] >> material.base_color[3] >> material.texture_scale_m)) return false;
    if (alpha_metadata) {
        unsigned alpha_mode = 0U, double_sided = 0U;
        if (!(stream >> alpha_mode >> material.alpha_cutoff >> double_sided) ||
            alpha_mode > static_cast<unsigned>(AssetAlphaMode::Mask) || double_sided > 1U)
            return false;
        material.alpha_mode = static_cast<AssetAlphaMode>(alpha_mode);
        material.double_sided = double_sided != 0U;
    }
    return !trailing(stream);
}

bool parse_object(const std::string& line, AssetObject& object) {
    std::stringstream stream(line);
    stream.imbue(std::locale::classic());
    std::string id_text, kind_text;
    if (!std::getline(stream, id_text, '\t') || !std::getline(stream, kind_text, '\t') ||
        !std::getline(stream, object.name, '\t')) return false;
    try {
        std::size_t used = 0;
        const auto id = std::stoull(id_text, &used);
        if (used != id_text.size() || id > std::numeric_limits<std::uint32_t>::max()) return false;
        object.id = static_cast<std::uint32_t>(id);
        used = 0;
        const auto kind = std::stoull(kind_text, &used);
        if (used != kind_text.size() || kind > static_cast<unsigned>(AssetObjectKind::ImportedMesh)) return false;
        object.kind = static_cast<AssetObjectKind>(kind);
    } catch (...) { return false; }
    for (auto& value : object.position) if (!(stream >> value)) return false;
    for (auto& value : object.rotation_degrees) if (!(stream >> value)) return false;
    for (auto& value : object.dimensions) if (!(stream >> value)) return false;
    for (auto& value : object.face_materials) {
        unsigned parsed = 0;
        if (!(stream >> parsed) || parsed > std::numeric_limits<std::uint16_t>::max()) return false;
        value = static_cast<std::uint16_t>(parsed);
    }
    for (auto& value : object.array_count) if (!(stream >> value)) return false;
    for (auto& value : object.array_spacing) if (!(stream >> value)) return false;
    return (stream >> object.segments) && !trailing(stream);
}

void write_material(std::ostream& output, const AssetMaterialSlot& material) {
    output << material.name << '\t' << material.texture << '\t' << material.reflectivity
        << ' ' << material.roughness << ' ' << material.emission;
    for (const auto value : material.base_color) output << ' ' << value;
    output << ' ' << material.texture_scale_m << ' '
        << static_cast<unsigned>(material.alpha_mode) << ' ' << material.alpha_cutoff
        << ' ' << (material.double_sided ? 1U : 0U) << '\n';
}

void write_object(std::ostream& output, const AssetObject& object) {
    output << object.id << '\t' << static_cast<unsigned>(object.kind) << '\t'
        << object.name << '\t';
    for (const auto value : object.position) output << value << ' ';
    for (const auto value : object.rotation_degrees) output << value << ' ';
    for (const auto value : object.dimensions) output << value << ' ';
    for (const auto value : object.face_materials) output << value << ' ';
    for (const auto value : object.array_count) output << value << ' ';
    for (const auto value : object.array_spacing) output << value << ' ';
    output << object.segments << '\n';
}

void write_growable(std::ostream& output, const GrowableBuildingMetadata& metadata) {
    output << (metadata.enabled ? 1U : 0U) << ' '
        << static_cast<unsigned>(metadata.use) << ' '
        << static_cast<unsigned>(metadata.density) << ' '
        << static_cast<unsigned>(metadata.level) << ' '
        << metadata.footprint_width << ' ' << metadata.footprint_depth << ' '
        << metadata.road_frontage << ' ' << metadata.minimum_scale << ' '
        << metadata.maximum_scale << '\t' << metadata.theme << '\n';
}

bool parse_growable(const std::string& line, GrowableBuildingMetadata& metadata) {
    const auto separator = line.find('\t');
    if (separator == std::string::npos) return false;
    std::stringstream stream(line.substr(0U, separator));
    stream.imbue(std::locale::classic());
    unsigned enabled = 0U, use = 0U, density = 0U, level = 0U;
    if (!(stream >> enabled >> use >> density >> level >> metadata.footprint_width >>
        metadata.footprint_depth >> metadata.road_frontage >> metadata.minimum_scale >>
        metadata.maximum_scale) || trailing(stream) || enabled > 1U ||
        use > static_cast<unsigned>(GrowableBuildingUse::Office) ||
        density > static_cast<unsigned>(GrowableBuildingDensity::High) ||
        level > std::numeric_limits<std::uint8_t>::max()) return false;
    metadata.enabled = enabled != 0U;
    metadata.use = static_cast<GrowableBuildingUse>(use);
    metadata.density = static_cast<GrowableBuildingDensity>(density);
    metadata.level = static_cast<std::uint8_t>(level);
    metadata.theme = line.substr(separator + 1U);
    return true;
}

bool read_current_body(std::istream& input, AssetDocument& document,
    bool growable_metadata, bool alpha_metadata, std::string* error) {
    std::string line;
    if (!std::getline(input, document.name) || !std::getline(input, line))
        return fail(error, "truncated asset identity");
    try {
        std::size_t consumed = 0;
        const auto type = std::stoul(line, &consumed);
        if (consumed != line.size() || type > static_cast<unsigned>(AssetBuilderType::Infrastructure))
            return fail(error, "invalid asset type");
        document.asset_type = static_cast<AssetBuilderType>(type);
    } catch (...) { return fail(error, "invalid asset type"); }
    if (!std::getline(input, document.mesh_path) || !std::getline(input, document.provenance))
        return fail(error, "truncated asset metadata");
    if (growable_metadata &&
        (!std::getline(input, line) || !parse_growable(line, document.growable)))
        return fail(error, "malformed growable building metadata");
    if (!std::getline(input, line)) return fail(error, "truncated asset transform");
    std::stringstream transform(line);
    transform.imbue(std::locale::classic());
    if (!(transform >> document.transform.size >> document.transform.ground_offset >>
        document.transform.orientation_degrees) || trailing(transform))
        return fail(error, "malformed transform");
    if (!std::getline(input, line)) return fail(error, "missing material count");
    std::size_t material_count = 0;
    if (!parse_size(line, maximum_materials, material_count))
        return fail(error, "malformed material count");
    document.materials.reserve(material_count);
    for (std::size_t index = 0; index < material_count; ++index) {
        AssetMaterialSlot material;
        if (!std::getline(input, line) || !parse_material(line, false, alpha_metadata, material))
            return fail(error, "malformed material");
        document.materials.push_back(std::move(material));
    }
    if (!std::getline(input, line)) return fail(error, "missing object count");
    std::size_t object_count = 0;
    if (!parse_size(line, maximum_objects, object_count))
        return fail(error, "malformed object count");
    document.objects.reserve(object_count);
    for (std::size_t index = 0; index < object_count; ++index) {
        AssetObject object;
        if (!std::getline(input, line) || !parse_object(line, object))
            return fail(error, "malformed object");
        document.objects.push_back(std::move(object));
    }
    if (!std::getline(input, document.preview.camera) ||
        !std::getline(input, document.preview.thumbnail))
        return fail(error, "truncated preview");
    return true;
}

bool read_legacy_body(std::istream& input, AssetDocument& document,
    bool editor_metadata, std::string* error) {
    std::string line;
    if (!std::getline(input, document.name) || !std::getline(input, document.mesh_path))
        return fail(error, "truncated asset identity");
    if (editor_metadata && !std::getline(input, document.provenance))
        return fail(error, "truncated asset provenance");
    if (!std::getline(input, line)) return fail(error, "missing transform");
    std::stringstream transform(line);
    transform.imbue(std::locale::classic());
    if (!(transform >> document.transform.size >> document.transform.ground_offset >>
        document.transform.orientation_degrees) || trailing(transform))
        return fail(error, "malformed transform");
    if (!std::getline(input, line)) return fail(error, "missing material count");
    std::size_t material_count = 0;
    if (!parse_size(line, maximum_materials, material_count))
        return fail(error, "malformed material count");
    document.materials.reserve(material_count);
    for (std::size_t index = 0; index < material_count; ++index) {
        AssetMaterialSlot material;
        if (!std::getline(input, line) || !parse_material(line, true, false, material))
            return fail(error, "malformed material");
        document.materials.push_back(std::move(material));
    }
    if (editor_metadata && (!std::getline(input, document.preview.camera) ||
        !std::getline(input, document.preview.thumbnail)))
        return fail(error, "truncated preview");
    return true;
}

} // namespace

AssetUuid make_test_asset_uuid(std::uint64_t seed) noexcept {
    return AssetUuid{{static_cast<std::uint32_t>(seed), static_cast<std::uint32_t>(seed >> 32),
        static_cast<std::uint32_t>(seed * 0x9e3779b9U),
        static_cast<std::uint32_t>((seed >> 17) ^ 0xa5a5a5a5U)}};
}

AssetUuid make_asset_uuid() noexcept {
    static std::atomic<std::uint64_t> sequence{1};
    static const std::uint64_t entropy = [] {
        try { return (std::uint64_t{std::random_device{}()} << 32) ^ std::random_device{}(); }
        catch (...) { return 0xD1B54A32D192ED03ULL; }
    }();
    auto uuid = make_test_asset_uuid(entropy ^ sequence.fetch_add(1, std::memory_order_relaxed));
    if (uuid == AssetUuid{}) uuid.words[0] = 1;
    return uuid;
}

std::string to_string(const AssetUuid& uuid) {
    std::ostringstream output;
    output << std::hex;
    for (std::size_t index = 0; index < uuid.words.size(); ++index) {
        if (index != 0) output << '-';
        output.width(8); output.fill('0'); output << uuid.words[index];
    }
    return output.str();
}

bool parse_uuid(const std::string& text, AssetUuid& output) {
    AssetUuid parsed{};
    std::stringstream stream(text);
    for (auto& word : parsed.words) {
        std::string part;
        if (!std::getline(stream, part, '-') || part.size() != 8) return false;
        try {
            std::size_t consumed = 0;
            word = static_cast<std::uint32_t>(std::stoul(part, &consumed, 16));
            if (consumed != part.size()) return false;
        } catch (...) { return false; }
    }
    if (stream.rdbuf()->in_avail() != 0 || parsed == AssetUuid{}) return false;
    output = parsed;
    return true;
}

bool validate(const AssetDocument& document, std::string* error) {
    if (document.id == AssetUuid{} || document.name.empty() ||
        (document.mesh_path.empty() && document.objects.empty()))
        return fail(error, "missing identity or geometry");
    if (document.revision != 0) return fail(error, "editable revision must be zero");
    if (bad_text(document.name) || bad_text(document.mesh_path) || bad_text(document.provenance))
        return fail(error, "control character");
    if (static_cast<unsigned>(document.asset_type) >
        static_cast<unsigned>(AssetBuilderType::Infrastructure)) return fail(error, "invalid asset type");
    const auto growable_use = static_cast<unsigned>(document.growable.use);
    const bool valid_growable_use = document.growable.use == GrowableBuildingUse::Residential ||
        document.growable.use == GrowableBuildingUse::Commercial ||
        document.growable.use == GrowableBuildingUse::Industrial ||
        document.growable.use == GrowableBuildingUse::Office;
    if (growable_use > static_cast<unsigned>(GrowableBuildingUse::Office) ||
        static_cast<unsigned>(document.growable.density) >
            static_cast<unsigned>(GrowableBuildingDensity::High) ||
        bad_text(document.growable.theme)) return fail(error, "invalid growable building metadata");
    if (document.growable.enabled) {
        if (document.asset_type != AssetBuilderType::Building || !valid_growable_use ||
            document.growable.density == GrowableBuildingDensity::Unspecified ||
            document.growable.level < 1U || document.growable.level > 5U ||
            document.growable.theme.empty() || !std::isfinite(document.growable.footprint_width) ||
            !std::isfinite(document.growable.footprint_depth) ||
            !std::isfinite(document.growable.road_frontage) ||
            !std::isfinite(document.growable.minimum_scale) ||
            !std::isfinite(document.growable.maximum_scale) ||
            document.growable.footprint_width <= 0.0F || document.growable.footprint_width > 256.0F ||
            document.growable.footprint_depth <= 0.0F || document.growable.footprint_depth > 256.0F ||
            document.growable.road_frontage <= 0.0F ||
            document.growable.road_frontage > document.growable.footprint_width ||
            document.growable.minimum_scale < 0.5F || document.growable.minimum_scale > 2.0F ||
            document.growable.maximum_scale < document.growable.minimum_scale ||
            document.growable.maximum_scale > 2.0F)
            return fail(error, "invalid enabled growable building metadata");
    }
    if (!document.mesh_path.empty()) {
        std::filesystem::path path;
        try { path = std::filesystem::path(document.mesh_path); }
        catch (...) { return fail(error, "unsafe mesh path"); }
        if (path.is_absolute() ||
            std::find(path.begin(), path.end(), std::filesystem::path("..")) != path.end())
            return fail(error, "unsafe mesh path");
        auto extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".gltf" && extension != ".glb" &&
            extension != ".obj" && extension != ".fbx") return fail(error, "unsupported mesh");
    }
    if (document.materials.size() > maximum_materials || document.objects.size() > maximum_objects ||
        !std::isfinite(document.transform.size) || document.transform.size <= 0 ||
        document.transform.size > 10000 || !std::isfinite(document.transform.ground_offset) ||
        std::abs(document.transform.ground_offset) > 100000 ||
        !std::isfinite(document.transform.orientation_degrees)) return fail(error, "invalid transform");

    std::vector<std::string> material_names;
    for (const auto& material : document.materials) {
        if (material.name.empty() || bad_text(material.name) || bad_text(material.texture) ||
            std::find(material_names.begin(), material_names.end(), material.name) != material_names.end() ||
            !std::isfinite(material.reflectivity) || material.reflectivity < 0 || material.reflectivity > 1 ||
            !std::isfinite(material.roughness) || material.roughness < 0 || material.roughness > 1 ||
            !std::isfinite(material.emission) || material.emission < 0 || material.emission > 1000 ||
            !std::isfinite(material.texture_scale_m) || material.texture_scale_m <= 0 ||
            material.texture_scale_m > 10000 ||
            static_cast<unsigned>(material.alpha_mode) > static_cast<unsigned>(AssetAlphaMode::Mask) ||
            !std::isfinite(material.alpha_cutoff) || material.alpha_cutoff < 0 ||
            material.alpha_cutoff > 1) return fail(error, "invalid material");
        if (material.alpha_mode == AssetAlphaMode::Mask && material.texture.empty())
            return fail(error, "alpha mask material requires a texture");
        for (const auto component : material.base_color)
            if (!std::isfinite(component) || component < 0 || component > 1)
                return fail(error, "invalid material color");
        material_names.push_back(material.name);
    }

    std::vector<std::uint32_t> object_ids;
    std::uint64_t instance_count = 0;
    for (const auto& object : document.objects) {
        if (object.id == 0 || object.name.empty() || bad_text(object.name) ||
            std::find(object_ids.begin(), object_ids.end(), object.id) != object_ids.end() ||
            static_cast<unsigned>(object.kind) > static_cast<unsigned>(AssetObjectKind::ImportedMesh))
            return fail(error, "invalid object identity");
        object_ids.push_back(object.id);
        for (const auto value : object.position)
            if (!std::isfinite(value) || std::abs(value) > 100000) return fail(error, "invalid object position");
        for (const auto value : object.rotation_degrees)
            if (!std::isfinite(value)) return fail(error, "invalid object rotation");
        for (const auto value : object.dimensions)
            if (!std::isfinite(value) || value <= 0 || value > 10000) return fail(error, "invalid object dimensions");
        if (document.materials.empty()) return fail(error, "object requires a material");
        for (const auto material : object.face_materials)
            if (material >= document.materials.size()) return fail(error, "object material is out of range");
        std::uint64_t object_instances = 1;
        for (const auto count : object.array_count) {
            if (count == 0 || count > 64) return fail(error, "invalid array count");
            object_instances *= count;
        }
        instance_count += object_instances;
        if (instance_count > maximum_instances) return fail(error, "asset instance limit exceeded");
        for (const auto spacing : object.array_spacing)
            if (!std::isfinite(spacing) || std::abs(spacing) > 10000) return fail(error, "invalid array spacing");
        if (object.kind == AssetObjectKind::Cylinder && (object.segments < 3 || object.segments > 64))
            return fail(error, "invalid cylinder segments");
        if (object.kind == AssetObjectKind::ImportedMesh && document.mesh_path.empty())
            return fail(error, "imported mesh requires a mesh path");
    }
    if (bad_text(document.preview.camera) || bad_text(document.preview.thumbnail))
        return fail(error, "invalid preview");
    if (error != nullptr) error->clear();
    return true;
}

std::uint64_t deterministic_hash(const AssetDocument& document) noexcept {
    std::uint64_t value = 1469598103934665603ULL;
    const auto integer = [&](std::uint64_t item) { value ^= item; value *= 1099511628211ULL; };
    const auto text = [&](std::string_view item) {
        integer(item.size()); for (const unsigned char character : item) integer(character);
    };
    const auto real = [&](float item) { integer(std::bit_cast<std::uint32_t>(item)); };
    for (const auto word : document.id.words) integer(word);
    text(document.name); text(document.mesh_path); text(document.provenance);
    integer(static_cast<unsigned>(document.asset_type));
    integer(document.growable.enabled ? 1U : 0U);
    integer(static_cast<unsigned>(document.growable.use));
    integer(static_cast<unsigned>(document.growable.density));
    integer(document.growable.level);
    real(document.growable.footprint_width); real(document.growable.footprint_depth);
    real(document.growable.road_frontage); real(document.growable.minimum_scale);
    real(document.growable.maximum_scale); text(document.growable.theme);
    real(document.transform.size); real(document.transform.ground_offset);
    real(document.transform.orientation_degrees);
    for (const auto& material : document.materials) {
        text(material.name); text(material.texture); real(material.reflectivity);
        real(material.roughness); real(material.emission);
        for (const auto component : material.base_color) real(component);
        real(material.texture_scale_m); integer(static_cast<unsigned>(material.alpha_mode));
        real(material.alpha_cutoff); integer(material.double_sided ? 1U : 0U);
    }
    for (const auto& object : document.objects) {
        integer(object.id); integer(static_cast<unsigned>(object.kind)); text(object.name);
        for (const auto component : object.position) real(component);
        for (const auto component : object.rotation_degrees) real(component);
        for (const auto component : object.dimensions) real(component);
        for (const auto material : object.face_materials) integer(material);
        for (const auto count : object.array_count) integer(count);
        for (const auto spacing : object.array_spacing) real(spacing);
        integer(object.segments);
    }
    text(document.preview.camera); text(document.preview.thumbnail);
    return value;
}

bool save_document(const std::filesystem::path& path, const AssetDocument& document,
    std::string* error) {
    if (!validate(document, error)) return false;
    auto temporary = path; temporary += L".tmp";
    std::ofstream output(temporary, std::ios::trunc);
    if (!output) return fail(error, "open temp failed");
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "MPLX_ASSET_BUILDER 5\n" << to_string(document.id) << '\n'
        << document.name << '\n' << static_cast<unsigned>(document.asset_type) << '\n'
        << document.mesh_path << '\n' << document.provenance << '\n';
    write_growable(output, document.growable);
    output << document.transform.size << ' ' << document.transform.ground_offset << ' '
        << document.transform.orientation_degrees << '\n' << document.materials.size() << '\n';
    for (const auto& material : document.materials) write_material(output, material);
    output << document.objects.size() << '\n';
    for (const auto& object : document.objects) write_object(output, object);
    output << document.preview.camera << '\n' << document.preview.thumbnail << '\n';
    output.close();
    if (!output) {
        std::error_code cleanup; std::filesystem::remove(temporary, cleanup);
        return fail(error, "write temp failed");
    }
    std::error_code cleanup;
    auto backup = path; backup += L".backup";
    std::filesystem::remove(backup, cleanup); cleanup.clear();
    const bool had_original = std::filesystem::exists(path, cleanup); cleanup.clear();
    std::error_code operation;
    if (had_original) std::filesystem::rename(path, backup, operation);
    if (!operation) std::filesystem::rename(temporary, path, operation);
    if (operation) {
        std::error_code restore;
        if (had_original) std::filesystem::rename(backup, path, restore);
        std::filesystem::remove(temporary, cleanup);
        return fail(error, restore ? "atomic replace failed and restore failed" : "atomic replace failed");
    }
    std::filesystem::remove(backup, cleanup);
    if (error != nullptr) error->clear();
    return true;
}

bool load_document(const std::filesystem::path& path, AssetDocument& output,
    std::string* error) {
    std::ifstream input(path);
    if (!input) return fail(error, "open failed");
    std::error_code size_error;
    const auto size = std::filesystem::file_size(path, size_error);
    if (size_error || size > maximum_asset_document_bytes)
        return fail(error, "asset document too large or inaccessible");
    input.imbue(std::locale::classic());
    AssetDocument document;
    std::string line;
    if (!std::getline(input, line)) return fail(error, "malformed header");
    const bool current = line == "MPLX_ASSET_BUILDER 5";
    const bool version_four = line == "MPLX_ASSET_BUILDER 4";
    const bool version_three = line == "MPLX_ASSET_BUILDER 3";
    if (!current && !version_four && !version_three && line != "MPLX_ASSET_BUILDER 2")
        return fail(error, "unsupported project version");
    if (!std::getline(input, line) || !parse_uuid(line, document.id))
        return fail(error, "malformed project uuid");
    if (!((current || version_four || version_three) ? read_current_body(input, document,
        current || version_four, current, error) :
        read_legacy_body(input, document, true, error))) return false;
    if (std::getline(input, line)) return fail(error, "trailing project data");
    if (!validate(document, error)) return false;
    output = std::move(document);
    return true;
}

bool encode_runtime(const AssetDocument& document, AssetRevision reference,
    std::vector<std::byte>& output, std::string* error) {
    if (!validate(document, error)) return false;
    if (reference.id != document.id || reference.revision == 0)
        return fail(error, "invalid runtime revision");
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(std::numeric_limits<float>::max_digits10);
    stream << "MPLX_RUNTIME 5\n" << to_string(document.id) << ' ' << reference.revision << '\n'
        << document.name << '\n' << static_cast<unsigned>(document.asset_type) << '\n'
        << document.mesh_path << '\n' << document.provenance << '\n';
    write_growable(stream, document.growable);
    stream << document.transform.size << ' ' << document.transform.ground_offset << ' '
        << document.transform.orientation_degrees << '\n' << document.materials.size() << '\n';
    for (const auto& material : document.materials) write_material(stream, material);
    stream << document.objects.size() << '\n';
    for (const auto& object : document.objects) write_object(stream, object);
    stream << document.preview.camera << '\n' << document.preview.thumbnail << '\n';
    const auto text = stream.str();
    std::vector<std::byte> encoded(text.size());
    std::memcpy(encoded.data(), text.data(), text.size());
    output = std::move(encoded);
    return true;
}

bool decode_runtime(std::span<const std::byte> bytes, AssetDocument& output,
    AssetRevision& output_reference, std::string* error) {
    if (bytes.empty()) return fail(error, "missing runtime payload");
    if (bytes.size() > maximum_asset_document_bytes) return fail(error, "runtime payload too large");
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::stringstream input(text);
    input.imbue(std::locale::classic());
    std::string line;
    if (!std::getline(input, line)) return fail(error, "missing runtime header");
    const bool current = line == "MPLX_RUNTIME 5";
    const bool version_four = line == "MPLX_RUNTIME 4";
    const bool version_three = line == "MPLX_RUNTIME 3";
    const bool editor_metadata = current || version_four || version_three || line == "MPLX_RUNTIME 2";
    if (!editor_metadata && line != "MPLX_RUNTIME 1")
        return fail(error, "unsupported runtime payload version");
    if (!std::getline(input, line)) return fail(error, "missing runtime revision");
    const auto split = line.find(' ');
    AssetRevision reference{};
    if (split == std::string::npos || !parse_uuid(line.substr(0, split), reference.id))
        return fail(error, "malformed runtime uuid");
    try {
        std::size_t consumed = 0;
        const auto suffix = line.substr(split + 1);
        reference.revision = std::stoull(suffix, &consumed);
        if (consumed != suffix.size() || reference.revision == 0)
            return fail(error, "malformed runtime revision");
    } catch (...) { return fail(error, "malformed runtime revision"); }
    AssetDocument document;
    document.id = reference.id;
    if (!((current || version_four || version_three) ? read_current_body(input, document,
        current || version_four, current, error) :
        read_legacy_body(input, document, editor_metadata, error))) return false;
    if (std::getline(input, line)) return fail(error, "trailing runtime data");
    if (!validate(document, error)) return false;
    output = std::move(document);
    output_reference = reference;
    return true;
}

bool AssetRevisionCatalog::publish(const AssetDocument& document, AssetRevision& output,
    std::string* error) {
    if (!validate(document, error)) return false;
    const auto content_hash = deterministic_hash(document);
    std::uint64_t maximum = 0;
    for (const auto& record : records_) {
        if (record.ref.id != document.id) continue;
        maximum = std::max(maximum, record.ref.revision);
        if (record.hash == content_hash && same_document(record.doc, document)) {
            output = record.ref;
            return true;
        }
    }
    if (maximum == std::numeric_limits<std::uint64_t>::max())
        return fail(error, "revision overflow");
    output = {document.id, maximum + 1};
    records_.push_back({output, document, content_hash});
    return true;
}

const AssetDocument* AssetRevisionCatalog::get(const AssetRevision& reference) const noexcept {
    for (const auto& record : records_) if (record.ref == reference) return &record.doc;
    return nullptr;
}

bool publish_initial_revision(const AssetDocument& document, AssetRevision& output,
    RuntimeAsset* runtime, std::string* error) {
    AssetRevisionCatalog catalog;
    if (!catalog.publish(document, output, error)) return false;
    if (runtime != nullptr) {
        std::vector<std::byte> bytes;
        if (!encode_runtime(document, output, bytes, error)) return false;
        runtime->header = {runtime_asset_magic, runtime_asset_version,
            static_cast<std::uint16_t>(AssetType::Definition),
            static_cast<std::uint64_t>(bytes.size())};
        runtime->payload = std::move(bytes);
    }
    return true;
}

} // namespace metroplex::assets
