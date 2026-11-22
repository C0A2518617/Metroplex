#include "engine/ui/web_message_contract.h"
#include "engine/ui/locale_catalog.h"
#include "engine/game/new_world_request_contract.h"
#include "engine/graphics/visual_tuning_schema.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace metroplex::ui {
namespace {

constexpr std::size_t maximum_message_bytes = 64U * 1024U;
constexpr std::size_t maximum_fields = 96U;
constexpr std::size_t maximum_string_bytes = 2U * 1024U;

using ValueKind = detail::WebValueKind;
using Field = detail::WebCommandField;

void append_utf8(std::string& output, std::uint32_t codepoint) {
    if (codepoint <= 0x7FU) output.push_back(static_cast<char>(codepoint));
    else if (codepoint <= 0x7FFU) {
        output.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    } else if (codepoint <= 0xFFFFU) {
        output.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    } else {
        output.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    bool parse(std::vector<Field>& fields, std::string& error) {
        skip_space();
        if (!consume('{')) return fail(error, "message must be a JSON object");
        skip_space();
        if (consume('}')) return finish(error);
        std::unordered_set<std::string> keys;
        for (;;) {
            if (fields.size() >= maximum_fields)
                return fail(error, "message contains too many fields");
            Field field;
            if (!parse_string(field.key, error)) return false;
            if (field.key.empty() || field.key.size() > 64U)
                return fail(error, "field name is empty or too long");
            if (!keys.insert(field.key).second)
                return fail(error, "message contains a duplicate field");
            skip_space();
            if (!consume(':')) return fail(error, "field is missing ':'");
            skip_space();
            if (peek() == '"') {
                field.kind = ValueKind::String;
                if (!parse_string(field.string_value, error)) return false;
                if (field.string_value.size() > maximum_string_bytes)
                    return fail(error, "string value is too long");
            } else if (starts_with("true")) {
                position_ += 4U; field.kind = ValueKind::Boolean; field.boolean_value = true;
            } else if (starts_with("false")) {
                position_ += 5U; field.kind = ValueKind::Boolean; field.boolean_value = false;
            } else {
                field.kind = ValueKind::Number;
                const auto* begin = input_.data() + position_;
                const auto* end = input_.data() + input_.size();
                const auto parsed = std::from_chars(begin, end, field.number_value);
                if (parsed.ec != std::errc{} || parsed.ptr == begin ||
                    !std::isfinite(field.number_value))
                    return fail(error, "field value must be a finite primitive");
                position_ = static_cast<std::size_t>(parsed.ptr - input_.data());
            }
            fields.push_back(std::move(field));
            skip_space();
            if (consume('}')) return finish(error);
            if (!consume(',')) return fail(error, "fields must be comma separated");
            skip_space();
        }
    }

private:
    char peek() const noexcept { return position_ < input_.size() ? input_[position_] : '\0'; }
    bool consume(char value) noexcept {
        if (peek() != value) return false;
        ++position_; return true;
    }
    bool starts_with(std::string_view value) const noexcept {
        return input_.substr(position_, value.size()) == value;
    }
    void skip_space() noexcept {
        while (position_ < input_.size() &&
            (input_[position_] == ' ' || input_[position_] == '\t' ||
             input_[position_] == '\r' || input_[position_] == '\n')) ++position_;
    }
    bool finish(std::string& error) {
        skip_space();
        return position_ == input_.size() || fail(error, "trailing JSON data is not allowed");
    }
    static bool fail(std::string& error, std::string message) {
        error = std::move(message); return false;
    }
    static std::optional<std::uint32_t> hex_digit(char value) noexcept {
        if (value >= '0' && value <= '9') return static_cast<std::uint32_t>(value - '0');
        if (value >= 'a' && value <= 'f') return 10U + static_cast<std::uint32_t>(value - 'a');
        if (value >= 'A' && value <= 'F') return 10U + static_cast<std::uint32_t>(value - 'A');
        return {};
    }
    bool parse_hex4(std::uint32_t& value) {
        if (position_ + 4U > input_.size()) return false;
        value = 0U;
        for (std::size_t i = 0U; i < 4U; ++i) {
            const auto digit = hex_digit(input_[position_++]);
            if (!digit) return false;
            value = value * 16U + *digit;
        }
        return true;
    }
    bool parse_string(std::string& output, std::string& error) {
        if (!consume('"')) return fail(error, "expected JSON string");
        output.clear();
        while (position_ < input_.size()) {
            const auto character = static_cast<unsigned char>(input_[position_++]);
            if (character == '"') return true;
            if (character < 0x20U) return fail(error, "unescaped control character in string");
            if (character != '\\') { output.push_back(static_cast<char>(character)); continue; }
            if (position_ >= input_.size()) return fail(error, "truncated string escape");
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u': {
                std::uint32_t codepoint = 0U;
                if (!parse_hex4(codepoint)) return fail(error, "invalid Unicode escape");
                if (codepoint >= 0xD800U && codepoint <= 0xDBFFU) {
                    if (position_ + 2U > input_.size() || input_[position_] != '\\' ||
                        input_[position_ + 1U] != 'u')
                        return fail(error, "unpaired Unicode surrogate");
                    position_ += 2U;
                    std::uint32_t low = 0U;
                    if (!parse_hex4(low) || low < 0xDC00U || low > 0xDFFFU)
                        return fail(error, "invalid Unicode surrogate pair");
                    codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) +
                        (low - 0xDC00U);
                } else if (codepoint >= 0xDC00U && codepoint <= 0xDFFFU) {
                    return fail(error, "unpaired Unicode surrogate");
                }
                append_utf8(output, codepoint);
                break;
            }
            default: return fail(error, "unsupported string escape");
            }
        }
        return fail(error, "unterminated JSON string");
    }

    std::string_view input_;
    std::size_t position_ = 0U;
};

const Field* find_field(const std::vector<Field>& fields, std::string_view key) noexcept {
    const auto it = std::find_if(fields.begin(), fields.end(), [&](const Field& field) {
        return field.key == key;
    });
    return it == fields.end() ? nullptr : &*it;
}

bool one_of(std::string_view value, std::initializer_list<std::string_view> values) noexcept {
    return std::find(values.begin(), values.end(), value) != values.end();
}

std::string_view allowed_keys(std::string_view type) noexcept {
    if (type == "ready" || type == "hudReady" || type == "clearSelection" || type == "screenshot" ||
        type == "toggleUi" || type == "tutorialDismissed" || type == "tutorialResume" ||
        type == "deleteAllSaves") return "type";
    if (type == "constructionExerciseDiagnostic") return "type index found disabled activeFeature";
    if (type == "renameBuilding") return "type id name";
    if (type == "newGameDifficulty" || type == "newGamePreset") return "type value";
    if (type == "newGameGuide") return "type enabled";
    if (type == "terrainVisualization") return "type mode";
    if (type == "setThemeColors") return "type themeColor themeAccentColor";
    if (type == "newWorldPreset") return "type presetId";
    if (type == "newWorldCreate") return "type requestId cityName presetId difficulty startPreset tutorialEnabled infiniteFunds unlockAll mapContent";
    if (type == "audioSettings") return "type channel value";
    if (type == "cameraDistanceLimit") return "type enabled";
    if (type == "displaySettings") return "type frameRate";
    if (type == "musicPlayer") return "type action track";
    if (type == "zoneAuto") return "type preset roadside activate";
    if (type == "constructionFreeze") return "type frozen";
    if (type == "infrastructurePlan") return "type action kind radius id";
    if (type == "municipalLand") return "type action id generation";
    if (type == "cityNetworks") return "type action freightRoadAllocation freightRailAllocation";
    if (type == "regionalNetwork") return "type action name municipality chunk first second service costShareFirst id propertyTaxRate incomeTaxRate salesTaxRate";
    if (type == "regionalTransport") return "type action id name buses enabled";
    if (type == "disaster") return "type action kind radius severity generatorId";
    if (type == "visualRenderPreset") return "type purpose";
    if (type == "visualTuning") return "type key value";
    if (type == "buildingPlacement") return "type id generation x z";
    if (type == "buildingSurface") return "type id generation surface";
    if (type == "visualTuningSave" || type == "visualTuningReset") return "type";
    if (type == "uiLocale") return "type language";
    if (type == "audioTest") return "type";
    if (type == "utilityImport") return "type enabled";
    if (type == "utilityReport") return "type enabled";
    if (type == "focusUtility") return "type target id network";
    if (type == "focusBuilding") return "type id generation";
    if (type == "municipalityBrush") return "type active mode radius target";
    if (type == "areaTool") return "type action mode enabled";
    if (type == "municipalityHistory") return "type action";
    if (type == "selectMunicipality") return "type municipality";
    if (type == "financeTax") return "type category rate";
    if (type == "financeFunding") return "type service funding";
    if (type == "financeDebt") return "type action amount bondId termYears haircut";
    if (type == "zoneStyle") return "type density";
    if (type == "utilityFacility") return "type kind";
    if (type == "directConstruction") return "type id price";
    if (type == "propTool") return "type kind";
    if (type == "propSettings") return "type mode spacing align";
    if (type == "photoMode") return "type enabled";
    if (type == "photoFocus") return "type u v";
    if (type == "photoSettings") return "type autofocus depth range blur grade";
    if (type == "photoTime") return "type minutes running";
    if (type == "photoWeather") return "type weather";
    if (type == "photoCamera") return "type key value";
    if (type == "photoDetail") return "type enabled";
    if (type == "zoningDepth") return "type depth";
    if (type == "railStationPlatformCars") return "type cars";
    if (type == "railTrackConfig") return "type tracks elevation height";
    if (type == "roadElevation") return "type height";
    if (type == "roadHeightMode") return "type mode";
    if (type == "infoOverlayOpacity") return "type value commit";
    if (type == "roadGridSpacing") return "type spacing";
    if (type == "terrainTool") return "type mode";
    if (type == "terrainSettings") return "type radius strength falloff";
    if (type == "terrainHistory" || type == "infrastructureHistory") return "type action";
    if (type == "undergroundView") return "type enabled";
    if (type == "tutorialShown") return "type step";
    if (type == "financeCitizenPolicy") return "type policy tier value";
    if (type == "financeCitizenPolicyPreview") return "type fee0 fee1 fee2 support0 support1 support2";
    if (type == "tutorialSelect") return "type course";
    if (type == "tutorialFinance" || type == "railLine") return "type action";
    if (type == "cityName") return "type value";
    if (type == "roadBuilder") return "type action preset assetKey elementId value direction mode enabled elementType";
    if (type == "assetBuilder") return
        "type action assetKey assetType groundOffset meshPath name objectKind objectName orientation "
        "positionX positionZ projectId selectedObject size targetObject facadeTexture facadeReflectivity "
        "facadeRoughness facadeEmission facadeTextureScale facadeAlphaMode facadeAlphaCutoff facadeDoubleSided "
        "facadeR facadeG facadeB roofTexture roofReflectivity roofRoughness roofEmission roofTextureScale "
        "roofAlphaMode roofAlphaCutoff roofDoubleSided roofR roofG roofB foundationTexture foundationReflectivity "
        "foundationRoughness foundationEmission foundationTextureScale foundationAlphaMode foundationAlphaCutoff "
        "foundationDoubleSided foundationR foundationG foundationB objectX objectY objectZ rotationX rotationY "
        "rotationZ dimensionX dimensionY dimensionZ spacingX spacingY spacingZ countX countY countZ "
        "sideMaterial topMaterial bottomMaterial segments targetAppearance appearanceSlot "
        "appearanceName appearanceWeight appearanceTexture appearanceReflectivity appearanceRoughness "
        "appearanceEmission appearanceTextureScale appearanceAlphaMode appearanceAlphaCutoff "
        "appearanceDoubleSided appearanceR appearanceG appearanceB "
        "componentKind startX startY startZ endX endY endZ yaw";
    if (type == "trainSelection") return "type action selectionToken";
    if (type == "stationExtension") return "type action stationId cars previewRevision";
    if (type == "stationModule") return "type action stationId kind slotId moduleId previewRevision";
    if (type == "railService") return "type action serviceId name fare stopIndex serviceType red green blue trainsets cars stationId stop delta vehicleType factor";
    if (type == "loadSave" || type == "deleteSave") return "type id";
    if (type == "focusRoad") return "type segmentId";
    if (type == "control") return "type name";
    if (type == "retainedConstruction") return "type action scale bottom opacity glass reducedMotion highContrast reduceTransparency featureOpen viewportWidth viewportHeight";
    if (type == "networkUpgrade") return "type kind enabled";
    if (type == "assist") return "type name";
    if (type == "speed") return "type value";
    if (type == "nativeGlassBegin") return "type version serial epoch nonce count theme viewportWidth viewportHeight dpr opacity reducedMotion highContrast reduceTransparency";
    if (type == "nativeGlassSurface") return "type version serial epoch nonce index id parentId zOrder x y width height radius clipLeft clipTop clipRight clipBottom hovered pressed";
    if (type == "nativeGlassCommit") return "type version serial epoch nonce count";
    if (type == "nativeGlassToolbar") return "type version serial epoch nonce theme visible x y width height radius clipLeft clipTop clipRight clipBottom viewportWidth viewportHeight dpr hovered pressed";
    if (type == "uiInputCapture") return "type modal text pointer";
    if (type == "worldHover") return "type active";
    if (type == "pointer") return "type phase button x y viewportWidth viewportHeight";
    if (type == "wheel") return "type delta x y viewportWidth viewportHeight";
    if (type == "key") return "type phase key";
    return {};
}

bool key_allowed(std::string_view allowed, std::string_view key) noexcept {
    if (key == "protocolVersion" || key == "requestId") return true;
    std::size_t position = 0U;
    while (position < allowed.size()) {
        while (position < allowed.size() && allowed[position] == ' ') ++position;
        const auto end = allowed.find(' ', position);
        const auto token = allowed.substr(position,
            end == std::string_view::npos ? allowed.size() - position : end - position);
        if (token == key) return true;
        if (end == std::string_view::npos) break;
        position = end + 1U;
    }
    return false;
}

bool require(const std::vector<Field>& fields, std::string_view keys, std::string& error) {
    std::size_t position = 0U;
    while (position < keys.size()) {
        while (position < keys.size() && keys[position] == ' ') ++position;
        const auto end = keys.find(' ', position);
        const auto key = keys.substr(position,
            end == std::string_view::npos ? keys.size() - position : end - position);
        if (!key.empty() && find_field(fields, key) == nullptr) {
            error = "message is missing required field '" + std::string(key) + "'";
            return false;
        }
        if (end == std::string_view::npos) break;
        position = end + 1U;
    }
    return true;
}

bool integer_in_range(const Field& field, double low, double high) noexcept {
    return field.kind == ValueKind::Number && field.number_value >= low &&
        field.number_value <= high && std::floor(field.number_value) == field.number_value;
}

bool number_in_range(const Field& field, double low, double high) noexcept {
    return field.kind == ValueKind::Number && field.number_value >= low && field.number_value <= high;
}

bool validate_schema(const std::vector<Field>& fields, std::string_view type,
    std::string& error) {
    const auto allowed = allowed_keys(type);
    if (allowed.empty()) { error = "unknown message type"; return false; }
    for (const auto& field : fields) {
        if (!key_allowed(allowed, field.key)) {
            error = "field '" + field.key + "' is not allowed for type '" +
                std::string(type) + "'";
            return false;
        }
    }
    const auto required = [&]() -> std::string_view {
        if (type == "trainSelection") return "action selectionToken";
        if (type == "renameBuilding") return "id name";
        if (type == "newGameDifficulty" || type == "newGamePreset" || type == "speed") return "value";
        if (type == "zoneStyle") return "density";
        if (type == "newGameGuide") return "enabled";
        if (type == "terrainVisualization") return "mode";
        if (type == "setThemeColors") return "themeColor themeAccentColor";
        if (type == "newWorldPreset") return "presetId";
        if (type == "newWorldCreate") return "requestId cityName presetId difficulty startPreset tutorialEnabled";
        if (type == "zoningDepth") return "depth";
        if (type == "roadElevation") return "height";
        if (type == "roadHeightMode") return "mode";
        if (type == "infoOverlayOpacity") return "value commit";
        if (type == "roadGridSpacing") return "spacing";
        if (type == "audioSettings") return "channel value";
        if (type == "cameraDistanceLimit") return "enabled";
        if (type == "displaySettings") return "frameRate";
        if (type == "musicPlayer") return "action";
        if (type == "zoneAuto") return "preset roadside";
        if (type == "constructionFreeze") return "frozen";
        if (type == "infrastructurePlan") return "action";
        if (type == "municipalLand") return "action id generation";
        if (type == "cityNetworks" || type == "regionalNetwork" || type == "regionalTransport") return "action";
        if (type == "disaster") return "action";
        if (type == "visualRenderPreset") return "purpose";
        if (type == "visualTuning") return "key value";
        if (type == "buildingPlacement") return "id generation x z";
        if (type == "buildingSurface") return "id generation surface";
        if (type == "uiLocale") return "language";
        if (type == "focusBuilding") return "id generation";
        if (type == "municipalityBrush") return "active";
        if (type == "areaTool") return "action";
        if (type == "municipalityHistory") return "action";
        if (type == "selectMunicipality") return "municipality";
        if (type == "financeTax") return "category rate";
        if (type == "financeFunding") return "service funding";
        if (type == "financeDebt" || type == "terrainHistory" ||
            type == "infrastructureHistory" || type == "tutorialFinance" ||
            type == "roadBuilder" || type == "assetBuilder" || type == "railService" ||
            type == "railLine" || type == "stationExtension" || type == "stationModule") return "action";
        if (type == "utilityFacility") return "kind";
        if (type == "directConstruction") return "id price";
        if (type == "propTool") return "kind";
        if (type == "propSettings") return "mode spacing align";
        if (type == "photoMode") return "enabled";
        if (type == "utilityImport") return "enabled";
        if (type == "utilityReport") return "enabled";
        if (type == "focusUtility") return "target id network";
        if (type == "focusRoad") return "segmentId";
        if (type == "photoFocus") return "u v";
        if (type == "photoSettings") return "autofocus depth range blur grade";
        if (type == "photoTime") return "minutes running";
        if (type == "photoWeather") return "weather";
        if (type == "photoCamera") return "key value";
        if (type == "photoDetail") return "enabled";
        if (type == "railStationPlatformCars") return "cars";
        if (type == "railTrackConfig") return {};
        if (type == "terrainTool") return "mode";
        if (type == "terrainSettings") return "radius strength falloff";
        if (type == "undergroundView") return "enabled";
        if (type == "tutorialShown") return "step";
        if (type == "financeCitizenPolicy") return "policy tier value";
        if (type == "financeCitizenPolicyPreview") return "fee0 fee1 fee2 support0 support1 support2";
        if (type == "tutorialSelect") return "course";
        if (type == "cityName") return "value";
        if (type == "loadSave" || type == "deleteSave") return "id";
        if (type == "control") return "name";
        if (type == "retainedConstruction") return "action";
        if (type == "networkUpgrade") return "kind enabled";
        if (type == "assist") return "name";
        if (type == "nativeGlassBegin") return "version serial epoch nonce count theme viewportWidth viewportHeight dpr opacity reducedMotion highContrast reduceTransparency";
        if (type == "nativeGlassSurface") return "version serial epoch nonce index id parentId zOrder x y width height radius clipLeft clipTop clipRight clipBottom hovered pressed";
        if (type == "nativeGlassCommit") return "version serial epoch nonce count";
        if (type == "nativeGlassToolbar") return "version serial epoch nonce theme visible x y width height radius clipLeft clipTop clipRight clipBottom viewportWidth viewportHeight dpr hovered pressed";
        if (type == "uiInputCapture") return "modal text pointer";
        if (type == "worldHover") return "active";
        if (type == "pointer") return "phase button x y viewportWidth viewportHeight";
        if (type == "wheel") return "delta x y viewportWidth viewportHeight";
        if (type == "key") return "phase key";
        return {};
    }();
    if (!require(fields, required, error)) return false;

    const auto string_is = [&](std::string_view key,
        std::initializer_list<std::string_view> values) {
        const auto* field = find_field(fields, key);
        return field != nullptr && field->kind == ValueKind::String &&
            one_of(field->string_value, values);
    };
    const auto number_is = [&](std::string_view key, double low, double high,
        bool integer = false) {
        const auto* field = find_field(fields, key);
        return field != nullptr && (integer ? integer_in_range(*field, low, high) :
            number_in_range(*field, low, high));
    };
    const auto bool_is = [&](std::string_view key) {
        const auto* field = find_field(fields, key);
        return field != nullptr && field->kind == ValueKind::Boolean;
    };
    const auto string_field = [&](std::string_view key) {
        const auto* field = find_field(fields, key);
        return field != nullptr && field->kind == ValueKind::String;
    };
    const auto optional_protocol_valid = [&] {
        const auto* version = find_field(fields, "protocolVersion");
        const auto* request = find_field(fields, "requestId");
        return (version == nullptr || integer_in_range(*version, 1.0, 1.0)) &&
            (type == "newWorldCreate" || request == nullptr ||
                integer_in_range(*request, 1.0, 9'007'199'254'740'991.0));
    };
    if (!optional_protocol_valid()) {
        error = "protocolVersion or requestId is invalid";
        return false;
    }
    bool valid = true;
    if (type == "constructionExerciseDiagnostic") {
        valid = number_is("index", 0.0, 999.0, true) && bool_is("found") &&
            bool_is("disabled") && string_field("activeFeature");
    }
    else if (type == "renameBuilding") valid = number_is("id", 1.0, 9'007'199'254'740'991.0, true) && string_field("name");
    else if (type == "newGameDifficulty") valid = string_is("value", {"Easy", "Normal", "Hard"});
    else if (type == "newGamePreset") valid = string_is("value", {"Empty", "RailReady"});
    else if (type == "newGameGuide") valid = bool_is("enabled");
    else if (type == "terrainVisualization") valid = string_is("mode", {"None","Contours","Heatmap"});
    else if (type == "setThemeColors") {
        const auto color = [&](std::string_view key) {
            const auto* field = find_field(fields, key);
            if (!field || field->kind != ValueKind::String || field->string_value.size() != 7U ||
                field->string_value.front() != '#') return false;
            return std::all_of(field->string_value.begin() + 1, field->string_value.end(), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            });
        };
        valid = color("themeColor") && color("themeAccentColor");
    }
    else if (type == "newWorldPreset" || type == "newWorldCreate") {
        valid = string_field("presetId") && game::new_world_request::preset_index(find_field(fields,"presetId")->string_value).has_value();
        if(type == "newWorldCreate") valid = valid &&
            string_field("requestId") && game::new_world_request::valid_request_id(find_field(fields,"requestId")->string_value) &&
            string_field("cityName") && game::new_world_request::valid_name(find_field(fields,"cityName")->string_value) &&
            string_is("difficulty", {"Easy","Normal","Hard"}) &&
            string_is("startPreset", {"Empty","RailReady"}) && bool_is("tutorialEnabled") &&
            (find_field(fields,"infiniteFunds")==nullptr || bool_is("infiniteFunds")) &&
            (find_field(fields,"unlockAll")==nullptr || bool_is("unlockAll")) &&
            (find_field(fields,"mapContent")==nullptr || string_is("mapContent", {"Wild","Connections","Settlements"}));
    }
    else if (type == "audioSettings") valid = string_is("channel", {"master", "effects", "ambient", "music"}) && number_is("value", 0.0, 1.0);
    else if (type == "cameraDistanceLimit") valid = bool_is("enabled");
    else if (type == "displaySettings") valid = number_is("frameRate",30.0,240.0,true);
    else if (type == "musicPlayer") valid = string_is("action", {"select", "next", "previous", "pause", "resume", "automatic"}) &&
        (find_field(fields, "action")->string_value != "select" || number_is("track", 0.0, 5.0, true));
    else if (type == "visualRenderPreset") valid = number_is("purpose", 0.0, 5.0, true);
    else if (type == "visualTuning") valid = string_field("key") &&
        graphics::find_visual_tuning(find_field(fields, "key")->string_value).has_value() &&
        number_is("value", -1.0e6, 1.0e6);
    else if (type == "buildingPlacement") valid = number_is("id", 1.0, 9007199254740991.0, true) &&
        number_is("generation", 0.0, 4294967295.0, true) && number_is("x", -100.0, 100.0) && number_is("z", -100.0, 100.0);
    else if (type == "buildingSurface") valid = number_is("id", 1.0, 9007199254740991.0, true) &&
        number_is("generation", 0.0, 4294967295.0, true) && number_is("surface", 0.0, 4.0, true);
    else if (type == "cityNetworks") valid = string_is("action", {"policy"}) &&
        number_is("freightRoadAllocation",0,1) && number_is("freightRailAllocation",0,1);
    else if (type == "regionalTransport") {
        valid = string_is("action",{"busStop","harbor","airfield","cargoPort","regionalAirport","line","finish","back","cancel","rotate"}) ||
            (string_is("action",{"select","remove"})&&number_is("id",1,9007199254740991.0,true)) ||
            (string_is("action",{"rename"})&&number_is("id",1,9007199254740991.0,true)&&string_field("name")) ||
            (string_is("action",{"buses"})&&number_is("id",1,9007199254740991.0,true)&&number_is("buses",1,32,true)) ||
            (string_is("action",{"toggle"})&&number_is("id",1,9007199254740991.0,true)&&bool_is("enabled"));
    }
    else if (type == "regionalNetwork") {
        const auto municipality = number_is("municipality",1,4294967295.0,true);
        valid = (string_is("action",{"create"}) && string_field("name")) ||
            (string_is("action",{"rename"}) && municipality && string_field("name")) ||
            (string_is("action",{"assignChunk"}) && municipality && number_is("chunk",0,999999,true)) ||
            (string_is("action",{"tax"}) && municipality && number_is("propertyTaxRate",0,.25) &&
                number_is("incomeTaxRate",0,.25) && number_is("salesTaxRate",0,.25)) ||
            (string_is("action",{"agreement"}) && number_is("first",1,4294967295.0,true) &&
                number_is("second",1,4294967295.0,true) && number_is("service",0,2,true) && number_is("costShareFirst",0,1)) ||
            (string_is("action",{"removeAgreement"}) && number_is("id",1,9007199254740991.0,true)) ||
            (string_is("action",{"remove"}) && municipality);
    }
    else if (type == "municipalityBrush") valid = bool_is("active") &&
        (find_field(fields, "mode") == nullptr || string_is("mode", {"paint", "erase"})) &&
        (find_field(fields, "radius") == nullptr || number_is("radius", 8.0, 256.0)) &&
        (find_field(fields, "target") == nullptr || number_is("target", 0.0, 4294967295.0, true));
    else if (type == "areaTool") valid =
        (string_is("action", {"select"}) && string_is("mode", {"Parking", "Waste", "Remove"})) ||
        string_is("action", {"finish", "undo", "cancel", "close"}) ||
        (string_is("action", {"snap"}) && bool_is("enabled"));
    else if (type == "municipalityHistory") valid = string_is("action", {"undo"});
    else if (type == "selectMunicipality") valid = number_is("municipality", 1.0, 4294967295.0, true);
    else if (type == "financeTax") valid = number_is("category", 0.0, 3.0, true) && number_is("rate", 0.0, 0.20);
    else if (type == "financeFunding") valid = number_is("service", 0.0, 3.0, true) && number_is("funding", 0.0, 2.0);
    else if (type == "financeDebt") {
        const auto issue = string_is("action", {"issue"});
        const auto redeem = string_is("action", {"redeem"});
        const auto refinance = string_is("action", {"refinance"});
        const auto valid_term = number_is("termYears", 5.0, 5.0, true) ||
            number_is("termYears", 10.0, 10.0, true) ||
            number_is("termYears", 20.0, 20.0, true);
        const auto valid_bond = number_is("bondId", 1.0, 9'007'199'254'740'991.0, true);
        const auto valid_amount = number_is("amount", std::numeric_limits<double>::min(), 1.0e15);
        valid = (issue && valid_amount && valid_term) ||
            (redeem && valid_bond && valid_amount) ||
            (refinance && valid_bond && valid_term) ||
            (string_is("action", {"restructure"}) &&
                number_is("haircut", 0.0, 0.5) && number_is("termYears", 1.0, 30.0, true));
    }
    else if (type == "disaster") valid = string_is("action", {"repairRoads", "resumeRail", "repairPower", "clearRubble"}) ||
        (string_is("action", {"meltdown"}) && number_is("generatorId", 1, 9'007'199'254'740'991.0, true) && number_is("severity", .01, 1)) ||
        (string_is("action", {"trigger"}) && number_is("kind", 0, 4, true) && number_is("radius", 1, 50000) && number_is("severity", .01, 1));
    else if (type == "zoneAuto") valid = string_is("preset", {"RCIO", "RCO", "RC"}) && bool_is("roadside") &&
        (!find_field(fields, "activate") || bool_is("activate"));
    else if (type == "constructionFreeze") valid = bool_is("frozen");
    else if (type == "infrastructurePlan") valid =
        (string_is("action", {"announce"}) && number_is("kind", 0, 1, true) && number_is("radius", 50, 5000)) ||
        (string_is("action", {"cancel"}) && number_is("id", 1, 9007199254740991.0, true));
    else if (type == "municipalLand") valid = string_is("action", {"purchase", "sell"}) &&
        number_is("id", 1, 9007199254740991.0, true) && number_is("generation", 0, 4294967295.0, true);
    else if (type == "zoneStyle") valid = number_is("density", 0.0, 4.0, true);
    else if (type == "utilityFacility") valid = string_is("kind", {"Power", "Water", "Sewage", "WaterIntakePump", "WellPump", "SewageOutfall", "SewageLiftStation", "WaterTowerSmall", "WaterTowerMedium", "WaterTowerLarge", "SewagePlantCompact", "Landfill", "WasteIncinerator", "RecyclingCenter", "PocketPark", "StationPlaza", "DistrictPark", "DisasterPark", "MegaSolar", "WindTurbine", "LargeWindTurbine", "NuclearPowerPlant", "RadioMast", "TelecomTower", "ServerFarm"});
    else if (type == "directConstruction") valid = string_field("id") && number_is("price", .01, 1e15);
    else if (type == "propTool") valid = string_is("kind", {"VendingMachine", "Tree", "Bench", "RecyclingBins", "FlowerBed", "Driftwood", "SandFence", "BeachSign", "Tetrapod", "FishingBoat", "Boardwalk", "Remove"});
    else if (type == "propSettings") valid = string_is("mode", {"Single", "Row"}) &&
        number_is("spacing", .5, 30) && bool_is("align");
    else if (type == "photoMode") valid = bool_is("enabled");
    else if (type == "photoFocus") valid = number_is("u",0.0,1.0) && number_is("v",0.0,1.0);
    else if (type == "photoSettings") valid = bool_is("autofocus") && number_is("depth",1.0,100000.0) &&
        number_is("range",1.0,2000.0) && number_is("blur",0.0,2.0) && number_is("grade",0.0,1.0);
    else if (type == "photoTime") valid = number_is("minutes",0.0,1439.0,true) && bool_is("running");
    else if (type == "photoWeather") valid = string_is("weather", {"Clear", "Rain", "Snow"});
    else if (type == "photoDetail") valid = bool_is("enabled");
    else if (type == "photoCamera") valid =
        (string_is("key", {"fov"}) && number_is("value",30.0,80.0)) ||
        (string_is("key", {"yaw"}) && number_is("value",0.0,360.0)) ||
        (string_is("key", {"pitch"}) && number_is("value",0.0,90.0)) ||
        (string_is("key", {"height"}) && number_is("value",2.0,250000.0));
    else if (type == "zoningDepth") valid = number_is("depth", 1.0, 12.0, true);
    else if (type == "railStationPlatformCars") {
        valid = number_is("cars", 3.0, 3.0, true) || number_is("cars", 8.0, 8.0, true) ||
            number_is("cars", 10.0, 10.0, true) || number_is("cars", 12.0, 12.0, true) ||
            number_is("cars", 15.0, 15.0, true);
    }
    else if (type == "railTrackConfig") {
        // Height-only edits retain the gesture and track count. Empty commands
        // and malformed optional fields must still be rejected.
        valid = (find_field(fields, "height") || find_field(fields, "tracks") || find_field(fields, "elevation")) &&
            (!find_field(fields, "height") || number_is("height", -12.0, 30.0)) &&
            (!find_field(fields, "tracks") || (number_is("tracks", 1.0, 2.0, true) || number_is("tracks", 4.0, 4.0, true))) &&
            (!find_field(fields, "elevation") || string_is("elevation", {"Surface", "Elevated", "Underground"}));
    }
    else if (type == "roadElevation") valid = number_is("height", -12.0, 30.0);
    else if (type == "roadHeightMode") valid = string_is("mode", {"KeepEndpoints", "FollowTerrain"});
    else if (type == "infoOverlayOpacity") valid = number_is("value", .25, 1.5) && bool_is("commit");
    else if (type == "roadGridSpacing") valid = number_is("spacing", 4.0, 512.0);
    else if (type == "terrainTool") valid = string_is("mode", {"Raise", "Lower", "Level", "Smooth", "Slope", "None"});
    else if (type == "terrainSettings") valid = number_is("radius", 1.0, 64.0) && number_is("strength", 0.05, 1.0) && string_is("falloff", {"Smooth", "Linear", "Constant"});
    else if (type == "terrainHistory" || type == "infrastructureHistory") valid = string_is("action", {"undo", "redo"});
    else if (type == "undergroundView") valid = bool_is("enabled");
    else if (type == "tutorialShown") valid = number_is("step", 0.0, 64.0, true);
    else if (type == "financeCitizenPolicy") valid = string_is("policy", {"healthcareFee", "householdSupport"}) && number_is("tier", 0.0, 2.0, true) && number_is("value", 0.0, 1000000.0);
    else if (type == "financeCitizenPolicyPreview") valid =
        number_is("fee0", 0.0, 2.0) && number_is("fee1", 0.0, 2.0) && number_is("fee2", 0.0, 2.0) &&
        number_is("support0", 0.0, 500.0) && number_is("support1", 0.0, 500.0) && number_is("support2", 0.0, 500.0);
    else if (type == "tutorialSelect") valid = string_is("course", {"FirstSteps", "CityFoundation", "FirstCity"});
    else if (type == "tutorialFinance") valid = string_is("action", {"closed", "debt", "maintenance", "tax", "citizen"});
    else if (type == "roadBuilder") valid = string_is("action", {"addElement", "close", "duplicateElement", "editAsset", "moveElement", "openPreset", "removeElement", "save", "selectAsset", "selectElement", "selectNarrowLane", "selectStationStreet", "setAccess", "setDirection", "setName", "setSpeed", "setWidth", "setZoning", "toggleMode"});
    else if (type == "assetBuilder") {
        valid = string_is("action", {"addAppearance", "addBox", "addCylinder", "addPlane", "clearStationPreset",
            "clearTrainPreset", "close", "deleteAppearance", "deleteObject", "duplicateAppearance",
            "duplicateObject", "frameAsset", "frameEntrance", "generateStation", "generateTrain", "load", "loadProject", "loadStationPreset",
            "loadTowerMk2", "loadTrainPreset", "moveComponent", "new", "open", "place", "placeComponent",
            "preview", "publish", "save", "saveAs", "select", "selectAppearance", "selectAppearanceSlot",
            "selectObject", "setAppearance"});
        if (string_is("action", {"placeComponent", "moveComponent"})) {
            valid = valid && number_is("componentKind",5.0,8.0,true) && number_is("yaw",-36000.0,36000.0);
            for (const auto* axis : {"startX","startY","startZ","endX","endY","endZ"})
                valid = valid && number_is(axis,-100000.0,100000.0);
        }
    }
    else if (type == "trainSelection") {
        const auto* token = find_field(fields, "selectionToken");
        valid = string_is("action", {"clear", "delete", "cabView"}) &&
            token != nullptr && token->kind == ValueKind::String &&
            !token->string_value.empty() && token->string_value.size() <= 64U;
    }
    else if (type == "stationExtension") {
        valid = string_is("action", {"preview", "apply", "cancel"});
        if (!string_is("action", {"cancel"})) {
            const auto* cars = find_field(fields, "cars");
            valid = valid && number_is("stationId", 1.0, 9007199254740991.0, true) &&
                cars && cars->kind == ValueKind::Number &&
                (cars->number_value == 3.0 || cars->number_value == 8.0 ||
                    cars->number_value == 10.0 || cars->number_value == 12.0 || cars->number_value == 15.0);
            if (string_is("action", {"apply"})) valid = valid &&
                number_is("previewRevision", 1.0, 9007199254740991.0, true);
        }
    }
    else if (type == "stationModule") {
        valid=string_is("action",{"preview","previewRemove","apply","cancel"});
        const auto absent=[&](std::string_view key){return find_field(fields,key)==nullptr;};
        if(string_is("action",{"cancel"})) {
            valid=valid&&absent("stationId")&&absent("kind")&&absent("slotId")&&absent("moduleId")&&absent("previewRevision");
        } else {
            valid=valid&&number_is("stationId",1.0,4294967295.0,true);
            if(string_is("action",{"preview"}))
                valid=valid&&number_is("kind",0.0,1.0,true)&&number_is("slotId",1.0,4294967295.0,true)&&absent("moduleId")&&absent("previewRevision");
            else if(string_is("action",{"previewRemove"}))
                valid=valid&&number_is("moduleId",1.0,9007199254740991.0,true)&&absent("kind")&&absent("slotId")&&absent("previewRevision");
            else if(string_is("action",{"apply"}))
                valid=valid&&number_is("previewRevision",1.0,9007199254740991.0,true)&&absent("kind")&&absent("slotId")&&absent("moduleId");
        }
    }
    else if (type == "railService") {
        valid = string_is("action", {"addType", "deleteLine", "deleteType", "duplicateType", "rename", "renameLine", "renameType", "select", "setColor", "setFare", "setFormation", "setReservationFactor", "setStationStop", "setStopPlatform", "setTrainsets", "setVehicle", "start", "suspend", "toggle", "toggleStop", "trainsetsDown", "trainsetsUp"}) &&
            number_is("serviceId", 1.0, 4'294'967'295.0, true);
        const auto vehicle_type_valid = [&] {
            const auto* field = find_field(fields, "vehicleType");
            return field != nullptr && field->kind == ValueKind::String &&
                !field->string_value.empty() && field->string_value.size() <= 64U;
        };
        if (string_is("action", {"rename", "renameLine", "renameType"})) valid = valid && string_field("name");
        else if (string_is("action", {"setColor"})) valid = valid &&
            number_is("red", 0.0, 1.0) && number_is("green", 0.0, 1.0) &&
            number_is("blue", 0.0, 1.0);
        else if (string_is("action", {"setFare"})) valid = valid && number_is("fare", 0.0, 1.0e6);
        // Car counts are validated by the engine against the vehicle catalog.
        else if (string_is("action", {"setFormation"})) valid = valid && number_is("cars", 1.0, 64.0, true);
        else if (string_is("action", {"setVehicle"})) valid = valid &&
            vehicle_type_valid() && number_is("cars", 1.0, 64.0, true);
        else if (string_is("action", {"setStopPlatform"})) valid = valid &&
            number_is("stopIndex", 0.0, 1.0e6, true) &&
            (number_is("delta", 1.0, 1.0, true) || number_is("delta", -1.0, -1.0, true));
        else if (string_is("action", {"setStationStop"})) valid = valid &&
            number_is("stationId", 1.0, 4'294'967'295.0, true) && bool_is("stop");
        else if (string_is("action", {"setReservationFactor"})) valid = valid &&
            number_is("factor", 1.0, 10.0, true);
        else if (string_is("action", {"setTrainsets"})) valid = valid && number_is("trainsets", 0.0, 0.0, true);
        else if (string_is("action", {"toggleStop"})) valid = valid && number_is("stopIndex", 0.0, 1.0e6, true);
        else if (string_is("action", {"addType"})) valid = valid && string_is("serviceType", {"Local", "Rapid", "Express", "Freight", "Custom"});
    }
    else if (type == "railLine") valid = string_is("action", {"back", "cancel", "finish"});
    else if (type == "networkUpgrade") valid = string_is("kind", {"Road", "Track"}) && bool_is("enabled");
    else if (type == "cityName") valid = string_field("value");
    else if (type == "loadSave" || type == "deleteSave") valid = string_field("id");
    else if (type == "deleteAllSaves") valid = true;
    else if (type == "focusRoad") valid = number_is("segmentId",1.0,9007199254740991.0,true);
    else if (type == "audioTest") valid = true;
    else if (type == "uiLocale") {
        const auto* language_field = find_field(fields, "language");
        valid = language_field != nullptr && language_field->kind == ValueKind::String &&
            is_supported_language(language_field->string_value);
    }
    else if (type == "utilityImport") valid = bool_is("enabled");
    else if (type == "utilityReport") valid = bool_is("enabled");
    else if (type == "focusUtility") valid = string_is("target", {"district","facility"}) &&
        number_is("id",1.0,9007199254740991.0,true) && number_is("network",0.0,4.0,true);
    else if (type == "focusBuilding") valid = number_is("id", 1.0, 9007199254740991.0, true) && number_is("generation", 1.0, 4294967295.0, true);
    else if (type == "control") valid = string_field("name");
    else if (type == "assist") valid = string_is("name", {"Anarchy", "RailSnap", "FacilityPositionSnap", "FacilityAngleSnap", "Snap", "SnapMaster", "スナップ", "SnapNode", "SnapSegment", "Angle", "SnapGuideline", "角度", "SnapOrthogonal", "Length", "SnapLength", "長さ", "SnapGrid", "GridMode", "FreeMode", "Brush", "Marquee", "Fill", "Rotate", "Parallel", "並行", "RoadGrid", "Straight", "Curve", "曲面"});
    else if (type == "speed") valid = number_is("value", 0.0, 10.0, true);
    else if (type == "nativeGlassBegin" || type == "nativeGlassSurface" || type == "nativeGlassCommit") {
        valid = number_is("version",2.0,2.0,true) && number_is("serial",1.0,4294967295.0,true) &&
            number_is("epoch",1.0,9007199254740991.0,true) && number_is("nonce",1.0,4294967295.0,true);
        if (type == "nativeGlassBegin") {
            valid = valid && number_is("count",0.0,32.0,true) && string_is("theme",{"modern","glass","glass-low"}) &&
                number_is("viewportWidth",1.0,16384.0) && number_is("viewportHeight",1.0,16384.0) &&
                number_is("dpr",.5,4.0) && number_is("opacity",0.0,1.0) &&
                bool_is("reducedMotion") && bool_is("highContrast") && bool_is("reduceTransparency");
            if (valid && (!string_is("theme",{"glass"}) || find_field(fields,"reduceTransparency")->boolean_value ||
                find_field(fields,"highContrast")->boolean_value))
                valid = number_is("count",0.0,0.0,true);
        } else if (type == "nativeGlassSurface") {
            valid = valid && number_is("index",0.0,31.0,true) && number_is("id",1.0,4294967295.0,true) &&
                number_is("parentId",0.0,0.0,true) && number_is("zOrder",0.0,31.0,true) &&
                number_is("x",0.0,16384.0) && number_is("y",0.0,16384.0) &&
                number_is("width",8.0,16384.0) && number_is("height",8.0,16384.0) &&
                number_is("radius",0.0,8192.0) && number_is("clipLeft",0.0,16384.0) &&
                number_is("clipTop",0.0,16384.0) && number_is("clipRight",0.0,16384.0) &&
                number_is("clipBottom",0.0,16384.0) && bool_is("hovered") && bool_is("pressed");
            if (valid) {
                const auto n=[&](std::string_view key){return find_field(fields,key)->number_value;};
                // Compound ancestor clips are deliberately rejected. Only a
                // complete uniform rounded rectangle can release its CSS plate.
                valid = n("radius")<=std::min(n("width"),n("height"))*.5+.01 &&
                    std::abs(n("clipLeft")-n("x"))<=.01 && std::abs(n("clipTop")-n("y"))<=.01 &&
                    std::abs(n("clipRight")-n("x")-n("width"))<=.01 &&
                    std::abs(n("clipBottom")-n("y")-n("height"))<=.01;
            }
        } else valid = valid && number_is("count",0.0,32.0,true);
    }
    else if (type == "nativeGlassToolbar") {
        valid = number_is("version",1.0,1.0,true) &&
            number_is("serial",1.0,4294967295.0,true) &&
            number_is("epoch",1.0,9007199254740991.0,true) &&
            number_is("nonce",1.0,4294967295.0,true) &&
            string_is("theme",{"modern","glass","glass-low"}) &&
            bool_is("visible") && bool_is("hovered") && bool_is("pressed") &&
            number_is("viewportWidth",1.0,16384.0) && number_is("viewportHeight",1.0,16384.0) &&
            number_is("dpr",.5,4.0) && number_is("x",-100000.0,100000.0) &&
            number_is("y",-100000.0,100000.0) && number_is("width",0.0,100000.0) &&
            number_is("height",0.0,100000.0) && number_is("radius",0.0,100000.0) &&
            number_is("clipLeft",-100000.0,100000.0) && number_is("clipTop",-100000.0,100000.0) &&
            number_is("clipRight",-100000.0,100000.0) && number_is("clipBottom",-100000.0,100000.0);
        if (valid && find_field(fields,"visible")->boolean_value) {
            const auto number = [&](std::string_view key) { return find_field(fields,key)->number_value; };
            valid = string_is("theme",{"glass"}) && number("x") >= 0.0 && number("y") >= 0.0 &&
                number("width") >= 8.0 && number("height") >= 8.0 &&
                number("x")+number("width") <= number("viewportWidth")+.01 &&
                number("y")+number("height") <= number("viewportHeight")+.01 &&
                number("radius") <= std::min(number("width"),number("height"))*.5+.01 &&
                number("clipLeft") >= 0.0 && number("clipTop") >= 0.0 &&
                number("clipRight") <= number("viewportWidth") && number("clipBottom") <= number("viewportHeight") &&
                number("clipLeft") < number("clipRight") && number("clipTop") < number("clipBottom") &&
                number("clipLeft") < number("x")+number("width") && number("clipRight") > number("x") &&
                number("clipTop") < number("y")+number("height") && number("clipBottom") > number("y");
        }
    }
    else if (type == "retainedConstruction") valid = string_is("action", {"escape"}) ||
        (string_is("action", {"style"}) && number_is("scale", .25, 4) && number_is("bottom", 0, 100000) &&
            number_is("opacity", 0, 1) && bool_is("glass") && bool_is("reducedMotion") && bool_is("highContrast") &&
            bool_is("reduceTransparency") && bool_is("featureOpen") && number_is("viewportWidth", 1, 100000) && number_is("viewportHeight", 1, 100000));
    else if (type == "uiInputCapture") valid = bool_is("modal") &&
        bool_is("text") && bool_is("pointer");
    else if (type == "worldHover") valid = bool_is("active");
    else if (type == "pointer") valid = string_is("phase", {"down", "move", "up", "cancel"}) && number_is("button", 0.0, 2.0, true) && number_is("x", -100000.0, 100000.0) && number_is("y", -100000.0, 100000.0) && number_is("viewportWidth", 1.0, 100000.0) && number_is("viewportHeight", 1.0, 100000.0);
    else if (type == "wheel") valid = number_is("delta", -8.0, 8.0) && number_is("x", -100000.0, 100000.0) && number_is("y", -100000.0, 100000.0) && number_is("viewportWidth", 1.0, 100000.0) && number_is("viewportHeight", 1.0, 100000.0);
    else if (type == "key") valid = string_is("phase", {"down", "up"}) && number_is("key", 0.0, 255.0, true);
    if (!valid) error = "message field type, enum, or numeric range is invalid";
    return valid;
}

void append_escaped(std::string& output, std::string_view value) {
    output.push_back('"');
    for (const unsigned char character : value) {
        switch (character) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (character < 0x20U) {
                constexpr char hex[] = "0123456789abcdef";
                output += "\\u00";
                output.push_back(hex[character >> 4U]);
                output.push_back(hex[character & 0x0FU]);
            } else output.push_back(static_cast<char>(character));
        }
    }
    output.push_back('"');
}

std::string canonical_json(const std::vector<Field>& fields) {
    std::string output{"{"};
    for (std::size_t index = 0U; index < fields.size(); ++index) {
        if (index != 0U) output.push_back(',');
        append_escaped(output, fields[index].key);
        output.push_back(':');
        if (fields[index].kind == ValueKind::String) {
            append_escaped(output, fields[index].string_value);
        } else if (fields[index].kind == ValueKind::Boolean) {
            output += fields[index].boolean_value ? "true" : "false";
        } else {
            char buffer[64]{};
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer),
                fields[index].number_value, std::chars_format::general,
                std::numeric_limits<double>::max_digits10);
            output.append(buffer, result.ptr);
        }
    }
    output.push_back('}');
    return output;
}

} // namespace

std::optional<std::string> ValidatedWebCommand::string(std::string_view key) const {
    const auto* field = find_field(fields_, key);
    if (field && field->kind == ValueKind::String) return field->string_value;
    return {};
}

std::optional<double> ValidatedWebCommand::number(std::string_view key) const noexcept {
    const auto* field = find_field(fields_, key);
    if (field && field->kind == ValueKind::Number) return field->number_value;
    return {};
}

std::optional<bool> ValidatedWebCommand::boolean(std::string_view key) const noexcept {
    const auto* field = find_field(fields_, key);
    if (field && field->kind == ValueKind::Boolean) return field->boolean_value;
    return {};
}

std::string ValidatedWebCommand::to_json() const {
    return canonical_json(fields_);
}

WebMessageValidationResult validate_web_message(std::string_view json) noexcept {
    WebMessageValidationResult result;
    try {
        if (json.empty() || json.size() > maximum_message_bytes) {
            result.error = "message byte length is outside the allowed range";
            return result;
        }
        std::vector<Field> fields;
        Parser parser(json);
        if (!parser.parse(fields, result.error)) return result;
        const auto* type = find_field(fields, "type");
        if (type == nullptr || type->kind != ValueKind::String || type->string_value.size() > 48U) {
            result.error = "message requires a short string type";
            return result;
        }
        result.type = type->string_value;
        if ((result.type == "nativeGlassToolbar" || result.type == "nativeGlassBegin" ||
            result.type == "nativeGlassSurface" || result.type == "nativeGlassCommit") && json.size() > 2048U) {
            result.error = "native glass metadata exceeds its byte limit";
            return result;
        }
        if (!validate_schema(fields, result.type, result.error)) return result;
        for (const auto& field : fields) {
            const auto limit = field.key == "meshPath" || field.key.ends_with("Texture") ?
                1024U : (field.key == "name" || field.key == "value" ||
                    field.key == "objectName" ? 128U : maximum_string_bytes);
            if (field.kind == ValueKind::String && field.string_value.size() > limit) {
                result.error = "string field exceeds its byte limit";
                return result;
            }
        }
        result.command = ValidatedWebCommand(std::move(fields));
        result.accepted = true;
    } catch (const std::exception& exception) {
        result.error = exception.what();
    } catch (...) {
        result.error = "unexpected message validation failure";
    }
    return result;
}

} // namespace metroplex::ui
