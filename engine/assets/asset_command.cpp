#include "engine/assets/asset_command.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace metroplex::assets {
namespace {

constexpr std::size_t maximum_json_bytes = 1024U * 1024U;
constexpr std::size_t maximum_json_depth = 16U;
constexpr std::size_t maximum_json_nodes = 16384U;
constexpr std::size_t maximum_commands = 1024U;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

struct JsonValue {
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    using Array = std::vector<JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage value = nullptr;

    [[nodiscard]] const Object* object() const noexcept { return std::get_if<Object>(&value); }
    [[nodiscard]] const Array* array() const noexcept { return std::get_if<Array>(&value); }
    [[nodiscard]] const std::string* string() const noexcept { return std::get_if<std::string>(&value); }
    [[nodiscard]] const double* number() const noexcept { return std::get_if<double>(&value); }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool parse(JsonValue& output, std::string* error) {
        if (input_.size() > maximum_json_bytes) return fail(error, "JSON input exceeds 1 MiB");
        skip_space();
        if (!parse_value(output, 0U, error)) return false;
        skip_space();
        if (offset_ != input_.size()) return syntax(error, "trailing JSON data");
        return true;
    }

private:
    bool syntax(std::string* error, const char* message) const {
        return fail(error, std::string(message) + " at byte " + std::to_string(offset_));
    }

    void skip_space() noexcept {
        while (offset_ < input_.size() &&
            (input_[offset_] == ' ' || input_[offset_] == '\t' ||
             input_[offset_] == '\r' || input_[offset_] == '\n')) ++offset_;
    }

    bool take(char expected) noexcept {
        if (offset_ >= input_.size() || input_[offset_] != expected) return false;
        ++offset_;
        return true;
    }

    bool node(std::string* error) {
        if (++nodes_ > maximum_json_nodes) return fail(error, "JSON node limit exceeded");
        return true;
    }

    bool parse_value(JsonValue& output, std::size_t depth, std::string* error) {
        if (depth > maximum_json_depth) return fail(error, "JSON nesting limit exceeded");
        if (!node(error)) return false;
        skip_space();
        if (offset_ >= input_.size()) return syntax(error, "unexpected end of JSON");
        const auto token = input_[offset_];
        if (token == '{') return parse_object(output, depth, error);
        if (token == '[') return parse_array(output, depth, error);
        if (token == '"') {
            std::string text;
            if (!parse_string(text, error)) return false;
            output.value = std::move(text);
            return true;
        }
        if (token == '-' || (token >= '0' && token <= '9')) return parse_number(output, error);
        if (input_.substr(offset_, 4U) == "true") {
            offset_ += 4U; output.value = true; return true;
        }
        if (input_.substr(offset_, 5U) == "false") {
            offset_ += 5U; output.value = false; return true;
        }
        if (input_.substr(offset_, 4U) == "null") {
            offset_ += 4U; output.value = nullptr; return true;
        }
        return syntax(error, "invalid JSON value");
    }

    bool parse_object(JsonValue& output, std::size_t depth, std::string* error) {
        take('{');
        JsonValue::Object object;
        skip_space();
        if (take('}')) { output.value = std::move(object); return true; }
        for (;;) {
            skip_space();
            std::string key;
            if (!parse_string(key, error)) return false;
            if (std::find_if(object.begin(), object.end(), [&](const auto& field) {
                return field.first == key;
            }) != object.end()) return fail(error, "duplicate JSON key: " + key);
            skip_space();
            if (!take(':')) return syntax(error, "expected ':'");
            JsonValue value;
            if (!parse_value(value, depth + 1U, error)) return false;
            object.emplace_back(std::move(key), std::move(value));
            skip_space();
            if (take('}')) break;
            if (!take(',')) return syntax(error, "expected ',' or '}'");
        }
        output.value = std::move(object);
        return true;
    }

    bool parse_array(JsonValue& output, std::size_t depth, std::string* error) {
        take('[');
        JsonValue::Array array;
        skip_space();
        if (take(']')) { output.value = std::move(array); return true; }
        for (;;) {
            JsonValue value;
            if (!parse_value(value, depth + 1U, error)) return false;
            array.push_back(std::move(value));
            skip_space();
            if (take(']')) break;
            if (!take(',')) return syntax(error, "expected ',' or ']'");
        }
        output.value = std::move(array);
        return true;
    }

    static void append_utf8(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7fU) output.push_back(static_cast<char>(codepoint));
        else if (codepoint <= 0x7ffU) {
            output.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0xffffU) {
            output.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else {
            output.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        }
    }

    bool parse_hex4(std::uint32_t& output, std::string* error) {
        if (input_.size() - offset_ < 4U) return syntax(error, "truncated unicode escape");
        output = 0U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            const auto character = input_[offset_++];
            output <<= 4U;
            if (character >= '0' && character <= '9') output |= static_cast<unsigned>(character - '0');
            else if (character >= 'a' && character <= 'f') output |= static_cast<unsigned>(character - 'a' + 10);
            else if (character >= 'A' && character <= 'F') output |= static_cast<unsigned>(character - 'A' + 10);
            else return syntax(error, "invalid unicode escape");
        }
        return true;
    }

    bool parse_string(std::string& output, std::string* error) {
        if (!take('"')) return syntax(error, "expected JSON string");
        output.clear();
        while (offset_ < input_.size()) {
            const auto character = static_cast<unsigned char>(input_[offset_++]);
            if (character == '"') return true;
            if (character < 0x20U) return syntax(error, "control character in JSON string");
            if (character != '\\') { output.push_back(static_cast<char>(character)); continue; }
            if (offset_ >= input_.size()) return syntax(error, "truncated JSON escape");
            const auto escaped = input_[offset_++];
            if (escaped == '"' || escaped == '\\' || escaped == '/') output.push_back(escaped);
            else if (escaped == 'b') output.push_back('\b');
            else if (escaped == 'f') output.push_back('\f');
            else if (escaped == 'n') output.push_back('\n');
            else if (escaped == 'r') output.push_back('\r');
            else if (escaped == 't') output.push_back('\t');
            else if (escaped == 'u') {
                std::uint32_t codepoint = 0U;
                if (!parse_hex4(codepoint, error)) return false;
                if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                    if (input_.size() - offset_ < 6U || input_[offset_] != '\\' ||
                        input_[offset_ + 1U] != 'u') return syntax(error, "missing low surrogate");
                    offset_ += 2U;
                    std::uint32_t low = 0U;
                    if (!parse_hex4(low, error) || low < 0xdc00U || low > 0xdfffU)
                        return syntax(error, "invalid low surrogate");
                    codepoint = 0x10000U + ((codepoint - 0xd800U) << 10U) + (low - 0xdc00U);
                } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) {
                    return syntax(error, "unexpected low surrogate");
                }
                append_utf8(output, codepoint);
            } else return syntax(error, "invalid JSON escape");
        }
        return syntax(error, "unterminated JSON string");
    }

    bool parse_number(JsonValue& output, std::string* error) {
        const auto start = offset_;
        if (take('-') && offset_ >= input_.size()) return syntax(error, "truncated number");
        if (take('0')) {
            if (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9')
                return syntax(error, "leading zero in number");
        } else {
            if (offset_ >= input_.size() || input_[offset_] < '1' || input_[offset_] > '9')
                return syntax(error, "invalid number");
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') ++offset_;
        }
        if (take('.')) {
            if (offset_ >= input_.size() || input_[offset_] < '0' || input_[offset_] > '9')
                return syntax(error, "invalid number fraction");
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') ++offset_;
        }
        if (offset_ < input_.size() && (input_[offset_] == 'e' || input_[offset_] == 'E')) {
            ++offset_;
            if (offset_ < input_.size() && (input_[offset_] == '+' || input_[offset_] == '-')) ++offset_;
            if (offset_ >= input_.size() || input_[offset_] < '0' || input_[offset_] > '9')
                return syntax(error, "invalid number exponent");
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') ++offset_;
        }
        double number = 0.0;
        const auto conversion = std::from_chars(input_.data() + start, input_.data() + offset_,
            number, std::chars_format::general);
        if (conversion.ec != std::errc{} || conversion.ptr != input_.data() + offset_ ||
            !std::isfinite(number)) return syntax(error, "invalid finite number");
        output.value = number;
        return true;
    }

    std::string_view input_;
    std::size_t offset_ = 0U;
    std::size_t nodes_ = 0U;
};

const JsonValue* field(const JsonValue::Object& object, std::string_view name) noexcept {
    const auto found = std::find_if(object.begin(), object.end(), [&](const auto& item) {
        return item.first == name;
    });
    return found == object.end() ? nullptr : &found->second;
}

bool only_fields(const JsonValue::Object& object,
    std::initializer_list<std::string_view> allowed, std::string* error) {
    for (const auto& [name, value] : object) {
        static_cast<void>(value);
        if (std::find(allowed.begin(), allowed.end(), name) == allowed.end())
            return fail(error, "unknown command field: " + name);
    }
    return true;
}

bool required_string(const JsonValue::Object& object, std::string_view name,
    std::string& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr || value->string() == nullptr)
        return fail(error, "missing or non-string field: " + std::string(name));
    output = *value->string();
    return true;
}

bool optional_string(const JsonValue::Object& object, std::string_view name,
    std::string& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    if (value->string() == nullptr)
        return fail(error, "non-string field: " + std::string(name));
    output = *value->string();
    return true;
}

bool optional_float(const JsonValue::Object& object, std::string_view name,
    float& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    if (value->number() == nullptr || *value->number() < -std::numeric_limits<float>::max() ||
        *value->number() > std::numeric_limits<float>::max())
        return fail(error, "invalid numeric field: " + std::string(name));
    output = static_cast<float>(*value->number());
    return true;
}

bool optional_bool(const JsonValue::Object& object, std::string_view name,
    bool& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    const auto* boolean = std::get_if<bool>(&value->value);
    if (boolean == nullptr) return fail(error, "non-boolean field: " + std::string(name));
    output = *boolean;
    return true;
}

template <std::size_t Size>
bool optional_float_array(const JsonValue::Object& object, std::string_view name,
    std::array<float, Size>& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    const auto* array = value->array();
    if (array == nullptr || array->size() != Size)
        return fail(error, "invalid array field: " + std::string(name));
    auto candidate = output;
    for (std::size_t index = 0U; index < Size; ++index) {
        const auto* number = (*array)[index].number();
        if (number == nullptr || *number < -std::numeric_limits<float>::max() ||
            *number > std::numeric_limits<float>::max())
            return fail(error, "invalid array number: " + std::string(name));
        candidate[index] = static_cast<float>(*number);
    }
    output = candidate;
    return true;
}

template <std::size_t Size>
bool optional_uint_array(const JsonValue::Object& object, std::string_view name,
    std::array<std::uint32_t, Size>& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    const auto* array = value->array();
    if (array == nullptr || array->size() != Size)
        return fail(error, "invalid array field: " + std::string(name));
    auto candidate = output;
    for (std::size_t index = 0U; index < Size; ++index) {
        const auto* number = (*array)[index].number();
        if (number == nullptr || *number < 0.0 ||
            *number > static_cast<double>(std::numeric_limits<std::uint32_t>::max()) ||
            std::floor(*number) != *number)
            return fail(error, "invalid unsigned array number: " + std::string(name));
        candidate[index] = static_cast<std::uint32_t>(*number);
    }
    output = candidate;
    return true;
}

std::string normalized(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        if (character == '-' || character == ' ') return '_';
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parse_asset_type(std::string text, AssetBuilderType& output, std::string* error) {
    text = normalized(std::move(text));
    if (text == "building") output = AssetBuilderType::Building;
    else if (text == "station_component") output = AssetBuilderType::StationComponent;
    else if (text == "prop") output = AssetBuilderType::Prop;
    else if (text == "vehicle") output = AssetBuilderType::Vehicle;
    else if (text == "infrastructure") output = AssetBuilderType::Infrastructure;
    else return fail(error, "unknown asset_type: " + text);
    return true;
}

bool parse_object_kind(std::string text, AssetObjectKind& output, std::string* error) {
    text = normalized(std::move(text));
    if (text == "box") output = AssetObjectKind::Box;
    else if (text == "plane") output = AssetObjectKind::Plane;
    else if (text == "cylinder") output = AssetObjectKind::Cylinder;
    else if (text == "imported_mesh") output = AssetObjectKind::ImportedMesh;
    else if (text == "sphere") output = AssetObjectKind::Sphere;
    else return fail(error, "unknown object kind: " + text);
    return true;
}

bool parse_alpha_mode(std::string text, AssetAlphaMode& output, std::string* error) {
    text = normalized(std::move(text));
    if (text == "opaque") output = AssetAlphaMode::Opaque;
    else if (text == "mask" || text == "cutout") output = AssetAlphaMode::Mask;
    else return fail(error, "unknown alpha_mode: " + text);
    return true;
}

bool parse_growable_use(std::string text, GrowableBuildingUse& output, std::string* error) {
    text = normalized(std::move(text));
    if (text == "residential") output = GrowableBuildingUse::Residential;
    else if (text == "commercial") output = GrowableBuildingUse::Commercial;
    else if (text == "industrial") output = GrowableBuildingUse::Industrial;
    else if (text == "office") output = GrowableBuildingUse::Office;
    else return fail(error, "unknown growable building use: " + text);
    return true;
}

bool parse_growable_density(std::string text, GrowableBuildingDensity& output,
    std::string* error) {
    text = normalized(std::move(text));
    if (text == "low") output = GrowableBuildingDensity::Low;
    else if (text == "medium") output = GrowableBuildingDensity::Medium;
    else if (text == "high") output = GrowableBuildingDensity::High;
    else return fail(error, "unknown growable building density: " + text);
    return true;
}

bool set_type(const JsonValue::Object& command, AssetDocument& document, std::string* error) {
    const auto* value = field(command, "asset_type");
    if (value == nullptr) return true;
    if (value->string() == nullptr) return fail(error, "asset_type must be a string");
    return parse_asset_type(*value->string(), document.asset_type, error);
}

bool set_identity(const JsonValue::Object& command, AssetDocument& document, std::string* error) {
    const auto* value = field(command, "id");
    if (value == nullptr) return true;
    if (value->string() == nullptr || !parse_uuid(*value->string(), document.id))
        return fail(error, "id must be a nonzero Metroplex UUID");
    return true;
}

bool execute_new(const JsonValue::Object& command, AssetDocument& document, std::string* error) {
    if (!only_fields(command, {"op", "name", "asset_type", "id", "provenance"}, error)) return false;
    AssetDocument candidate;
    candidate.id = make_asset_uuid();
    if (!required_string(command, "name", candidate.name, error) ||
        !set_type(command, candidate, error) || !set_identity(command, candidate, error) ||
        !optional_string(command, "provenance", candidate.provenance, error)) return false;
    document = std::move(candidate);
    return true;
}

bool execute_set_asset(const JsonValue::Object& command, AssetDocument& document,
    std::string* error) {
    if (!only_fields(command, {"op", "name", "asset_type", "mesh_path", "provenance",
        "size", "ground_offset", "orientation", "preview_camera", "thumbnail"}, error)) return false;
    return optional_string(command, "name", document.name, error) &&
        set_type(command, document, error) &&
        optional_string(command, "mesh_path", document.mesh_path, error) &&
        optional_string(command, "provenance", document.provenance, error) &&
        optional_float(command, "size", document.transform.size, error) &&
        optional_float(command, "ground_offset", document.transform.ground_offset, error) &&
        optional_float(command, "orientation", document.transform.orientation_degrees, error) &&
        optional_string(command, "preview_camera", document.preview.camera, error) &&
        optional_string(command, "thumbnail", document.preview.thumbnail, error);
}

bool optional_uint(const JsonValue::Object& object, std::string_view name,
    std::uint32_t& output, std::string* error);

bool execute_set_building(const JsonValue::Object& command, AssetDocument& document,
    std::string* error) {
    if (!only_fields(command, {"op", "enabled", "use", "density", "level",
        "footprint", "road_frontage", "scale_range", "theme"}, error)) return false;
    auto metadata = document.growable;
    std::array<float, 2> footprint{metadata.footprint_width, metadata.footprint_depth};
    std::array<float, 2> scale_range{metadata.minimum_scale, metadata.maximum_scale};
    if (!optional_bool(command, "enabled", metadata.enabled, error) ||
        !optional_float_array(command, "footprint", footprint, error) ||
        !optional_float(command, "road_frontage", metadata.road_frontage, error) ||
        !optional_float_array(command, "scale_range", scale_range, error) ||
        !optional_string(command, "theme", metadata.theme, error)) return false;
    metadata.footprint_width = footprint[0];
    metadata.footprint_depth = footprint[1];
    metadata.minimum_scale = scale_range[0];
    metadata.maximum_scale = scale_range[1];
    const auto* use = field(command, "use");
    if (use != nullptr && (use->string() == nullptr ||
        !parse_growable_use(*use->string(), metadata.use, error))) return false;
    const auto* density = field(command, "density");
    if (density != nullptr && (density->string() == nullptr ||
        !parse_growable_density(*density->string(), metadata.density, error))) return false;
    std::uint32_t level = metadata.level;
    if (!optional_uint(command, "level", level, error) ||
        level > std::numeric_limits<std::uint8_t>::max())
        return fail(error, "invalid growable building level");
    metadata.level = static_cast<std::uint8_t>(level);
    document.growable = std::move(metadata);
    return true;
}

bool execute_upsert_material(const JsonValue::Object& command, AssetDocument& document,
    std::string* error) {
    if (!only_fields(command, {"op", "name", "texture", "reflectivity", "roughness",
        "emission", "color", "texture_scale_m", "alpha_mode", "alpha_cutoff",
        "double_sided"}, error)) return false;
    std::string name;
    if (!required_string(command, "name", name, error)) return false;
    auto found = std::find_if(document.materials.begin(), document.materials.end(),
        [&](const auto& material) { return material.name == name; });
    AssetMaterialSlot material;
    if (found != document.materials.end()) material = *found;
    material.name = std::move(name);
    if (!optional_string(command, "texture", material.texture, error) ||
        !optional_float(command, "reflectivity", material.reflectivity, error) ||
        !optional_float(command, "roughness", material.roughness, error) ||
        !optional_float(command, "emission", material.emission, error) ||
        !optional_float_array(command, "color", material.base_color, error) ||
        !optional_float(command, "texture_scale_m", material.texture_scale_m, error) ||
        !optional_float(command, "alpha_cutoff", material.alpha_cutoff, error) ||
        !optional_bool(command, "double_sided", material.double_sided, error)) return false;
    const auto* alpha_mode = field(command, "alpha_mode");
    if (alpha_mode != nullptr && (alpha_mode->string() == nullptr ||
        !parse_alpha_mode(*alpha_mode->string(), material.alpha_mode, error))) return false;
    if (found == document.materials.end()) document.materials.push_back(std::move(material));
    else *found = std::move(material);
    return true;
}

bool optional_uint(const JsonValue::Object& object, std::string_view name,
    std::uint32_t& output, std::string* error) {
    const auto* value = field(object, name);
    if (value == nullptr) return true;
    const auto* number = value->number();
    if (number == nullptr || *number < 0.0 ||
        *number > static_cast<double>(std::numeric_limits<std::uint32_t>::max()) ||
        std::floor(*number) != *number)
        return fail(error, "invalid unsigned field: " + std::string(name));
    output = static_cast<std::uint32_t>(*number);
    return true;
}

bool material_index(const AssetDocument& document, const JsonValue& value,
    std::uint16_t& output, std::string* error) {
    const auto* name = value.string();
    if (name == nullptr) return fail(error, "object material reference must be a name");
    const auto found = std::find_if(document.materials.begin(), document.materials.end(),
        [&](const auto& material) { return material.name == *name; });
    if (found == document.materials.end()) return fail(error, "unknown material: " + *name);
    output = static_cast<std::uint16_t>(std::distance(document.materials.begin(), found));
    return true;
}

bool set_face_materials(const JsonValue::Object& command, const AssetDocument& document,
    AssetObject& object, std::string* error) {
    const auto* value = field(command, "materials");
    if (value == nullptr) return true;
    if (value->string() != nullptr) {
        std::uint16_t index = 0U;
        if (!material_index(document, *value, index, error)) return false;
        object.face_materials.fill(index);
        return true;
    }
    const auto* materials = value->object();
    if (materials == nullptr || !only_fields(*materials,
        {"all", "sides", "front", "back", "left", "right", "top", "bottom"}, error))
        return fail(error, error != nullptr && !error->empty() ? *error : "materials must be a name or object");
    const auto apply = [&](std::string_view key, std::initializer_list<std::size_t> faces) {
        const auto* reference = field(*materials, key);
        if (reference == nullptr) return true;
        std::uint16_t index = 0U;
        if (!material_index(document, *reference, index, error)) return false;
        for (const auto face : faces) object.face_materials[face] = index;
        return true;
    };
    return apply("all", {0U, 1U, 2U, 3U, 4U, 5U}) &&
        apply("sides", {0U, 1U, 2U, 3U}) && apply("front", {0U}) &&
        apply("back", {1U}) && apply("left", {2U}) && apply("right", {3U}) &&
        apply("top", {4U}) && apply("bottom", {5U});
}

bool execute_upsert_object(const JsonValue::Object& command, AssetDocument& document,
    std::string* error) {
    if (!only_fields(command, {"op", "id", "name", "kind", "position", "rotation",
        "dimensions", "array_count", "array_spacing", "segments", "materials"}, error)) return false;
    std::uint32_t requested_id = 0U;
    if (!optional_uint(command, "id", requested_id, error)) return false;
    std::string requested_name;
    if (!optional_string(command, "name", requested_name, error)) return false;
    auto found = document.objects.end();
    if (requested_id != 0U) found = std::find_if(document.objects.begin(), document.objects.end(),
        [&](const auto& object) { return object.id == requested_id; });
    else if (!requested_name.empty()) found = std::find_if(document.objects.begin(), document.objects.end(),
        [&](const auto& object) { return object.name == requested_name; });
    AssetObject object;
    const bool creating = found == document.objects.end();
    if (!creating) object = *found;
    if (creating) {
        if (requested_name.empty()) return fail(error, "new object requires name");
        if (requested_id == 0U) {
            for (const auto& existing : document.objects)
                requested_id = std::max(requested_id, existing.id);
            if (requested_id == std::numeric_limits<std::uint32_t>::max())
                return fail(error, "object id overflow");
            ++requested_id;
        }
        object.id = requested_id;
    }
    if (!requested_name.empty()) object.name = std::move(requested_name);
    const auto* kind = field(command, "kind");
    if (kind != nullptr) {
        if (kind->string() == nullptr || !parse_object_kind(*kind->string(), object.kind, error)) return false;
    } else if (creating) return fail(error, "new object requires kind");
    if (!optional_float_array(command, "position", object.position, error) ||
        !optional_float_array(command, "rotation", object.rotation_degrees, error) ||
        !optional_float_array(command, "dimensions", object.dimensions, error) ||
        !optional_uint_array(command, "array_count", object.array_count, error) ||
        !optional_float_array(command, "array_spacing", object.array_spacing, error) ||
        !optional_uint(command, "segments", object.segments, error) ||
        !set_face_materials(command, document, object, error)) return false;
    if (creating) document.objects.push_back(std::move(object));
    else *found = std::move(object);
    return true;
}

bool execute_delete_object(const JsonValue::Object& command, AssetDocument& document,
    std::string* error) {
    if (!only_fields(command, {"op", "id", "name"}, error)) return false;
    std::uint32_t id = 0U;
    if (!optional_uint(command, "id", id, error)) return false;
    std::string name;
    if (!optional_string(command, "name", name, error)) return false;
    if ((id == 0U) == name.empty()) return fail(error, "delete_object requires exactly one of id or name");
    const auto found = std::find_if(document.objects.begin(), document.objects.end(),
        [&](const auto& object) { return id != 0U ? object.id == id : object.name == name; });
    if (found == document.objects.end()) return fail(error, "delete_object target not found");
    document.objects.erase(found);
    return true;
}

bool execute_command(const JsonValue& value, AssetDocument& document, std::string* error) {
    const auto* command = value.object();
    if (command == nullptr) return fail(error, "command must be an object");
    std::string operation;
    if (!required_string(*command, "op", operation, error)) return false;
    operation = normalized(std::move(operation));
    if (operation == "new") return execute_new(*command, document, error);
    if (document.id == AssetUuid{}) return fail(error, "first command must create an asset");
    if (operation == "set_asset") return execute_set_asset(*command, document, error);
    if (operation == "set_building") return execute_set_building(*command, document, error);
    if (operation == "upsert_material") return execute_upsert_material(*command, document, error);
    if (operation == "upsert_object") return execute_upsert_object(*command, document, error);
    if (operation == "delete_object") return execute_delete_object(*command, document, error);
    return fail(error, "unknown asset command: " + operation);
}

} // namespace

bool apply_asset_command_json(std::string_view json, AssetDocument& document,
    AssetCommandReport* report, std::string* error) {
    JsonValue root;
    JsonParser parser(json);
    if (!parser.parse(root, error)) return false;
    const auto* object = root.object();
    if (object == nullptr || !only_fields(*object, {"version", "commands"}, error))
        return fail(error, error != nullptr && !error->empty() ? *error : "command batch must be an object");
    const auto* version_value = field(*object, "version");
    const auto* version = version_value == nullptr ? nullptr : version_value->number();
    if (version == nullptr || *version != 1.0) return fail(error, "command batch version must be 1");
    const auto* commands_value = field(*object, "commands");
    const auto* commands = commands_value == nullptr ? nullptr : commands_value->array();
    if (commands == nullptr || commands->empty() || commands->size() > maximum_commands)
        return fail(error, "commands must contain 1..1024 entries");
    auto candidate = document;
    std::size_t applied = 0U;
    for (const auto& command : *commands) {
        if (!execute_command(command, candidate, error))
            return fail(error, "command " + std::to_string(applied) + ": " +
                (error != nullptr ? *error : std::string("failed")));
        ++applied;
    }
    if (!validate(candidate, error))
        return fail(error, "final asset validation failed: " +
            (error != nullptr ? *error : std::string("invalid asset")));
    document = std::move(candidate);
    if (report != nullptr) report->commands_applied = applied;
    if (error != nullptr) error->clear();
    return true;
}

} // namespace metroplex::assets
