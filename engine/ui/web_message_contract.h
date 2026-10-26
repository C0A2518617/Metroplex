#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace metroplex::ui {

namespace detail {
enum class WebValueKind : std::uint8_t { String, Number, Boolean };
struct WebCommandField {
    std::string key;
    WebValueKind kind = WebValueKind::String;
    std::string string_value;
    double number_value = 0.0;
    bool boolean_value = false;
};
} // namespace detail

struct WebMessageValidationResult;

// Owns decoded, schema-checked values. Only validate_web_message can construct
// a command: consumers cannot mutate fields or accidentally enqueue raw JSON.
class ValidatedWebCommand final {
public:
    [[nodiscard]] std::optional<std::string> string(std::string_view key) const;
    [[nodiscard]] std::optional<double> number(std::string_view key) const noexcept;
    [[nodiscard]] std::optional<bool> boolean(std::string_view key) const noexcept;
    // Diagnostic/export adapter only; the application never re-parses this text.
    [[nodiscard]] std::string to_json() const;

private:
    explicit ValidatedWebCommand(std::vector<detail::WebCommandField> fields)
        : fields_(std::move(fields)) {}
    std::vector<detail::WebCommandField> fields_;
    friend WebMessageValidationResult validate_web_message(std::string_view) noexcept;
};

struct WebMessageValidationResult {
    bool accepted = false;
    std::string type;
    std::optional<ValidatedWebCommand> command;
    std::string error;
};

// Validates the complete UI-to-native command boundary once. Product messages
// are flat JSON objects containing only strings, finite numbers and booleans.
// Rejected input never produces a command. Decoded storage belongs to the result
// and can be moved from the WebView/RmlUi ingress to the application queue.
[[nodiscard]] WebMessageValidationResult validate_web_message(
    std::string_view json) noexcept;

} // namespace metroplex::ui
