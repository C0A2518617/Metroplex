#pragma once
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
namespace metroplex::assets::json {
// Shared JSON parser used by asset commands and procedural specifications.
constexpr std::size_t maximum_json_bytes = 1024U * 1024U;
constexpr std::size_t maximum_json_depth = 16U;
constexpr std::size_t maximum_json_nodes = 16384U;


inline bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

struct JsonValue {
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    using Array = std::vector<JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage value = nullptr;
    std::string number_token;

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
        output.number_token.assign(input_.data() + start, offset_ - start);
        return true;
    }

    std::string_view input_;
    std::size_t offset_ = 0U;
    std::size_t nodes_ = 0U;
};


} // namespace metroplex::assets::json
