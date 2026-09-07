#pragma once

#include <string>
#include <string_view>

namespace metroplex::ui {

struct WebMessageValidationResult {
    bool accepted = false;
    std::string type;
    std::string canonical_json;
    std::string error;
};

// Validates the complete WebView-to-native command boundary. Product messages
// are deliberately flat JSON objects containing only string, finite number,
// and boolean values. The returned canonical form prevents later field lookup
// from mistaking JSON-looking text inside a string for another property.
[[nodiscard]] WebMessageValidationResult validate_web_message(
    std::string_view json) noexcept;

} // namespace metroplex::ui
