#include "tools/asset_compiler/ui_icon_compiler.h"

#include "engine/assets/runtime_asset.h"
#include "engine/ui/ui_icon.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace metroplex::tools::ui_icons {
namespace {

constexpr std::uint64_t maximum_svg_bytes = 512ULL * 1024ULL;
constexpr std::size_t maximum_svg_points = 65'536U;
constexpr std::uint32_t atlas_width = 512U;
constexpr std::uint32_t maximum_atlas_height = 4096U;
constexpr std::uint32_t atlas_padding = 2U;
constexpr std::uint32_t supersample = 4U;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

std::string_view trim(std::string_view value) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '\r' || value.front() == '\n')) value.remove_prefix(1U);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r' || value.back() == '\n')) value.remove_suffix(1U);
    return value;
}

bool read_text_file(const std::filesystem::path& path, std::uint64_t maximum_bytes, std::string& text, std::string* error) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return fail(error, "cannot open file: " + path.string());
    const auto end = stream.tellg();
    if (end < 0) return fail(error, "cannot determine file size: " + path.string());
    const auto size = static_cast<std::uint64_t>(end);
    if (size == 0U || size > maximum_bytes || size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "file is empty or exceeds the safe size limit: " + path.string());
    }
    text.resize(static_cast<std::size_t>(size));
    stream.seekg(0);
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) return fail(error, "cannot read file: " + path.string());
    return true;
}

bool portable_relative_path(const std::filesystem::path& path) {
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& part : path) {
        if (part == ".." || part == "." || part.empty()) return false;
    }
    return true;
}

bool contained_file(const std::filesystem::path& root, const std::filesystem::path& relative,
    std::filesystem::path& resolved, std::string* error) {
    if (!portable_relative_path(relative) || relative.extension() != ".svg") {
        return fail(error, "icon source must be a portable relative .svg path: " + relative.string());
    }
    std::error_code ec;
    const auto canonical_root = std::filesystem::weakly_canonical(root, ec);
    if (ec || canonical_root.empty()) return fail(error, "cannot resolve icon source root: " + root.string());
    const auto candidate = std::filesystem::weakly_canonical(canonical_root / relative, ec);
    if (ec || candidate.empty()) return fail(error, "cannot resolve icon source: " + relative.string());
    const auto within = std::filesystem::relative(candidate, canonical_root, ec);
    if (ec || within.empty() || within.is_absolute()) return fail(error, "icon source escapes its source root: " + relative.string());
    for (const auto& part : within) {
        if (part == "..") return fail(error, "icon source escapes its source root: " + relative.string());
    }
    if (!std::filesystem::is_regular_file(candidate, ec) || ec) return fail(error, "icon source does not exist: " + candidate.string());
    resolved = candidate;
    return true;
}

bool consume(std::string_view line, std::size_t& cursor, char expected) noexcept {
    while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
    if (cursor >= line.size() || line[cursor] != expected) return false;
    ++cursor;
    return true;
}

bool parse_quoted(std::string_view line, std::size_t& cursor, std::string& result) {
    if (!consume(line, cursor, '"')) return false;
    result.clear();
    while (cursor < line.size()) {
        const char value = line[cursor++];
        if (value == '"') return true;
        if (value == '\\') {
            if (cursor >= line.size()) return false;
            const char escaped = line[cursor++];
            if (escaped == '\\' || escaped == '"') result.push_back(escaped);
            else if (escaped == 'n') result.push_back('\n');
            else if (escaped == 't') result.push_back('\t');
            else return false;
        } else {
            if (static_cast<unsigned char>(value) < 0x20U) return false;
            result.push_back(value);
        }
    }
    return false;
}

struct ManifestEntry {
    ui::UiIcon icon = ui::UiIcon::None;
    std::filesystem::path source;
    std::string tooltip;
};

bool parse_manifest(const std::filesystem::path& manifest, const std::filesystem::path& source_root,
    std::vector<ManifestEntry>& entries, std::string* error) {
    std::string text;
    if (!read_text_file(manifest, 1024ULL * 1024ULL, text, error)) return false;
    std::istringstream stream(text);
    std::string raw_line;
    std::size_t line_number = 0U;
    std::unordered_set<std::uint16_t> semantic_ids;
    entries.clear();
    while (std::getline(stream, raw_line)) {
        ++line_number;
        const auto line = trim(raw_line);
        if (line.empty() || line.starts_with("//")) continue;
        constexpr std::string_view prefix = "METROPLEX_UI_ICON";
        if (!line.starts_with(prefix)) return fail(error, "invalid UI icon manifest line " + std::to_string(line_number));
        std::size_t cursor = prefix.size();
        if (!consume(line, cursor, '(')) return fail(error, "missing '(' in UI icon manifest line " + std::to_string(line_number));
        while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
        const auto symbol_begin = cursor;
        if (cursor >= line.size() || !((line[cursor] >= 'A' && line[cursor] <= 'Z') || line[cursor] == '_')) {
            return fail(error, "invalid semantic symbol in UI icon manifest line " + std::to_string(line_number));
        }
        while (cursor < line.size() && ((line[cursor] >= 'A' && line[cursor] <= 'Z') ||
            (line[cursor] >= 'a' && line[cursor] <= 'z') || (line[cursor] >= '0' && line[cursor] <= '9') || line[cursor] == '_')) ++cursor;
        const std::string symbol(line.substr(symbol_begin, cursor - symbol_begin));
        if (!consume(line, cursor, ',')) return fail(error, "missing source separator in UI icon manifest line " + std::to_string(line_number));
        std::string source;
        if (!parse_quoted(line, cursor, source) || !consume(line, cursor, ',')) {
            return fail(error, "invalid source string in UI icon manifest line " + std::to_string(line_number));
        }
        std::string tooltip;
        if (!parse_quoted(line, cursor, tooltip) || !consume(line, cursor, ')')) {
            return fail(error, "invalid tooltip string in UI icon manifest line " + std::to_string(line_number));
        }
        if (!trim(line.substr(cursor)).empty()) return fail(error, "trailing tokens in UI icon manifest line " + std::to_string(line_number));
        const auto semantic = ui::ui_icon_from_name(symbol);
        if (!semantic || *semantic == ui::UiIcon::None || !ui::is_valid_ui_icon(*semantic)) {
            return fail(error, "unknown semantic symbol in UI icon manifest line " + std::to_string(line_number) + ": " + symbol);
        }
        const auto raw = static_cast<std::uint16_t>(*semantic);
        if (!semantic_ids.insert(raw).second) return fail(error, "duplicate semantic symbol in UI icon manifest: " + symbol);
        if (tooltip.empty() || tooltip != ui::ui_icon_tooltip(*semantic)) {
            return fail(error, "manifest tooltip does not match the compiled semantic definition: " + symbol);
        }
        std::filesystem::path resolved;
        if (!contained_file(source_root, std::filesystem::path(source), resolved, error)) return false;
        entries.push_back({*semantic, std::move(resolved), std::move(tooltip)});
    }
    const auto expected = static_cast<std::size_t>(ui::UiIcon::Count) - 1U;
    if (entries.size() != expected) return fail(error, "UI icon manifest does not define every semantic icon exactly once");
    for (std::uint16_t raw = 1U; raw < static_cast<std::uint16_t>(ui::UiIcon::Count); ++raw) {
        if (!semantic_ids.contains(raw)) return fail(error, "UI icon manifest is missing semantic ID " + std::to_string(raw));
    }
    return true;
}

struct Point { double x = 0.0; double y = 0.0; };

struct VectorPath {
    std::vector<Point> points;
    double stroke_width = 2.0;
    bool stroke = true;
    bool fill = false;
    bool closed = false;
};

struct SvgIcon { std::vector<VectorPath> paths; };

using Attributes = std::unordered_map<std::string, std::string>;

bool parse_attributes(std::string_view text, Attributes& attributes, std::string* error) {
    attributes.clear();
    std::size_t cursor = 0U;
    while (cursor < text.size()) {
        while (cursor < text.size() && (text[cursor] == ' ' || text[cursor] == '\t' || text[cursor] == '\r' || text[cursor] == '\n')) ++cursor;
        if (cursor == text.size()) break;
        const auto name_begin = cursor;
        while (cursor < text.size()) {
            const char value = text[cursor];
            if ((value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
                (value >= '0' && value <= '9') || value == '-' || value == ':' || value == '_') ++cursor;
            else break;
        }
        if (cursor == name_begin) return fail(error, "invalid SVG attribute name");
        const std::string name(text.substr(name_begin, cursor - name_begin));
        while (cursor < text.size() && (text[cursor] == ' ' || text[cursor] == '\t' || text[cursor] == '\r' || text[cursor] == '\n')) ++cursor;
        if (cursor >= text.size() || text[cursor++] != '=') return fail(error, "SVG attribute is missing '=': " + name);
        while (cursor < text.size() && (text[cursor] == ' ' || text[cursor] == '\t' || text[cursor] == '\r' || text[cursor] == '\n')) ++cursor;
        if (cursor >= text.size() || (text[cursor] != '"' && text[cursor] != '\'')) return fail(error, "SVG attribute must be quoted: " + name);
        const char quote = text[cursor++];
        const auto value_begin = cursor;
        while (cursor < text.size() && text[cursor] != quote) {
            if (text[cursor] == '<' || text[cursor] == '>' || text[cursor] == '&') return fail(error, "unsafe SVG attribute content: " + name);
            ++cursor;
        }
        if (cursor >= text.size()) return fail(error, "unterminated SVG attribute: " + name);
        std::string value(text.substr(value_begin, cursor - value_begin));
        ++cursor;
        if (!attributes.emplace(name, std::move(value)).second) return fail(error, "duplicate SVG attribute: " + name);
    }
    return true;
}

bool parse_number_list(std::string_view text, std::vector<double>& values) {
    values.clear();
    std::string owned(text);
    const char* cursor = owned.c_str();
    const char* const end = cursor + owned.size();
    while (cursor < end) {
        while (cursor < end && (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n' || *cursor == ',')) ++cursor;
        if (cursor == end) break;
        errno = 0;
        char* parsed_end = nullptr;
        const double value = std::strtod(cursor, &parsed_end);
        if (parsed_end == cursor || errno == ERANGE || !std::isfinite(value) || std::abs(value) > 1.0e6) return false;
        values.push_back(value);
        cursor = parsed_end;
    }
    return !values.empty();
}

class SvgPathParser final {
public:
    SvgPathParser(std::string_view data, double stroke_width, bool stroke, bool fill) :
        storage_(data), cursor_(storage_.c_str()), end_(cursor_ + storage_.size()),
        stroke_width_(stroke_width), stroke_(stroke), fill_(fill) {}

    bool parse(std::vector<VectorPath>& output, std::string* error) {
        char command = '\0';
        while (true) {
            skip_separators();
            if (cursor_ == end_) break;
            if (is_command(*cursor_)) command = *cursor_++;
            else if (command == '\0') return fail(error, "SVG path data starts without a command");
            const bool relative = command >= 'a' && command <= 'z';
            switch (command) {
            case 'M': case 'm': {
                Point value{};
                if (!point(value)) return fail(error, "invalid SVG move command");
                if (relative) { value.x += current_.x; value.y += current_.y; }
                finish(output);
                current_ = value;
                start_ = value;
                active_.points.push_back(value);
                command = relative ? 'l' : 'L';
                break;
            }
            case 'L': case 'l': {
                if (!has_active()) return fail(error, "SVG line command has no current subpath");
                Point value{};
                if (!point(value)) return fail(error, "invalid SVG line command");
                if (relative) { value.x += current_.x; value.y += current_.y; }
                append(value);
                break;
            }
            case 'H': case 'h': {
                if (!has_active()) return fail(error, "SVG horizontal command has no current subpath");
                double x = 0.0;
                if (!number(x)) return fail(error, "invalid SVG horizontal command");
                append({relative ? current_.x + x : x, current_.y});
                break;
            }
            case 'V': case 'v': {
                if (!has_active()) return fail(error, "SVG vertical command has no current subpath");
                double y = 0.0;
                if (!number(y)) return fail(error, "invalid SVG vertical command");
                append({current_.x, relative ? current_.y + y : y});
                break;
            }
            case 'C': case 'c': {
                if (!has_active()) return fail(error, "SVG cubic command has no current subpath");
                Point first{}, second{}, destination{};
                if (!point(first) || !point(second) || !point(destination)) return fail(error, "invalid SVG cubic command");
                if (relative) {
                    first.x += current_.x; first.y += current_.y;
                    second.x += current_.x; second.y += current_.y;
                    destination.x += current_.x; destination.y += current_.y;
                }
                cubic(first, second, destination);
                break;
            }
            case 'A': case 'a': {
                if (!has_active()) return fail(error, "SVG arc command has no current subpath");
                double rx = 0.0, ry = 0.0, rotation = 0.0, large = 0.0, sweep = 0.0;
                Point destination{};
                if (!number(rx) || !number(ry) || !number(rotation) || !number(large) || !number(sweep) || !point(destination) ||
                    (large != 0.0 && large != 1.0) || (sweep != 0.0 && sweep != 1.0)) {
                    return fail(error, "invalid SVG arc command");
                }
                if (relative) { destination.x += current_.x; destination.y += current_.y; }
                arc(rx, ry, rotation, large != 0.0, sweep != 0.0, destination);
                break;
            }
            case 'Z': case 'z':
                if (!has_active()) return fail(error, "SVG close command has no current subpath");
                active_.closed = true;
                current_ = start_;
                finish(output);
                command = '\0';
                break;
            default:
                return fail(error, std::string("unsupported SVG path command: ") + command);
            }
            if (total_points_ > maximum_svg_points) return fail(error, "SVG path exceeds the safe point limit");
        }
        finish(output);
        return !output.empty();
    }

private:
    static bool is_command(char value) noexcept {
        return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
    }
    void skip_separators() noexcept {
        while (cursor_ < end_ && (*cursor_ == ' ' || *cursor_ == '\t' || *cursor_ == '\r' || *cursor_ == '\n' || *cursor_ == ',')) ++cursor_;
    }
    bool number(double& value) {
        skip_separators();
        if (cursor_ == end_ || is_command(*cursor_)) return false;
        errno = 0;
        char* parsed_end = nullptr;
        value = std::strtod(cursor_, &parsed_end);
        if (parsed_end == cursor_ || errno == ERANGE || !std::isfinite(value) || std::abs(value) > 1.0e6) return false;
        cursor_ = parsed_end;
        return true;
    }
    bool point(Point& value) { return number(value.x) && number(value.y); }
    bool has_active() const noexcept { return !active_.points.empty(); }
    void append(Point value) {
        active_.points.push_back(value);
        current_ = value;
        ++total_points_;
    }
    void finish(std::vector<VectorPath>& output) {
        if (active_.points.size() >= 2U) {
            active_.stroke_width = stroke_width_;
            active_.stroke = stroke_;
            active_.fill = fill_;
            output.push_back(std::move(active_));
        }
        active_ = {};
    }
    void cubic(Point first, Point second, Point destination) {
        const Point origin = current_;
        constexpr std::uint32_t segments = 24U;
        for (std::uint32_t index = 1U; index <= segments; ++index) {
            const double t = static_cast<double>(index) / segments;
            const double inverse = 1.0 - t;
            append({inverse * inverse * inverse * origin.x + 3.0 * inverse * inverse * t * first.x +
                    3.0 * inverse * t * t * second.x + t * t * t * destination.x,
                inverse * inverse * inverse * origin.y + 3.0 * inverse * inverse * t * first.y +
                    3.0 * inverse * t * t * second.y + t * t * t * destination.y});
        }
    }
    static double vector_angle(double ux, double uy, double vx, double vy) noexcept {
        const double dot = ux * vx + uy * vy;
        const double determinant = ux * vy - uy * vx;
        return std::atan2(determinant, dot);
    }
    void arc(double rx_value, double ry_value, double degrees, bool large, bool sweep, Point destination) {
        double rx = std::abs(rx_value);
        double ry = std::abs(ry_value);
        if (rx <= 0.000001 || ry <= 0.000001 ||
            (std::abs(destination.x - current_.x) <= 0.000001 && std::abs(destination.y - current_.y) <= 0.000001)) {
            append(destination);
            return;
        }
        const double radians = std::fmod(degrees, 360.0) * std::numbers::pi / 180.0;
        const double cosine = std::cos(radians);
        const double sine = std::sin(radians);
        const double half_x = (current_.x - destination.x) * 0.5;
        const double half_y = (current_.y - destination.y) * 0.5;
        const double transformed_x = cosine * half_x + sine * half_y;
        const double transformed_y = -sine * half_x + cosine * half_y;
        const double lambda = transformed_x * transformed_x / (rx * rx) + transformed_y * transformed_y / (ry * ry);
        if (lambda > 1.0) {
            const double scale = std::sqrt(lambda);
            rx *= scale;
            ry *= scale;
        }
        const double rx_squared = rx * rx;
        const double ry_squared = ry * ry;
        const double x_squared = transformed_x * transformed_x;
        const double y_squared = transformed_y * transformed_y;
        const double denominator = rx_squared * y_squared + ry_squared * x_squared;
        const double numerator = std::max(0.0, rx_squared * ry_squared - denominator);
        const double coefficient = denominator <= 0.0 ? 0.0 : (large == sweep ? -1.0 : 1.0) * std::sqrt(numerator / denominator);
        const double center_x_prime = coefficient * (rx * transformed_y / ry);
        const double center_y_prime = coefficient * (-ry * transformed_x / rx);
        const double center_x = cosine * center_x_prime - sine * center_y_prime + (current_.x + destination.x) * 0.5;
        const double center_y = sine * center_x_prime + cosine * center_y_prime + (current_.y + destination.y) * 0.5;
        const double ux = (transformed_x - center_x_prime) / rx;
        const double uy = (transformed_y - center_y_prime) / ry;
        const double vx = (-transformed_x - center_x_prime) / rx;
        const double vy = (-transformed_y - center_y_prime) / ry;
        double start_angle = vector_angle(1.0, 0.0, ux, uy);
        double delta = vector_angle(ux, uy, vx, vy);
        if (!sweep && delta > 0.0) delta -= 2.0 * std::numbers::pi;
        else if (sweep && delta < 0.0) delta += 2.0 * std::numbers::pi;
        const auto segments = std::clamp(static_cast<std::uint32_t>(std::ceil(std::abs(delta) / (std::numbers::pi / 24.0))), 1U, 256U);
        for (std::uint32_t index = 1U; index <= segments; ++index) {
            const double t = static_cast<double>(index) / segments;
            const double angle = start_angle + delta * t;
            const double ellipse_x = rx * std::cos(angle);
            const double ellipse_y = ry * std::sin(angle);
            append({cosine * ellipse_x - sine * ellipse_y + center_x,
                sine * ellipse_x + cosine * ellipse_y + center_y});
        }
        current_ = destination;
        active_.points.back() = destination;
    }

    std::string storage_;
    const char* cursor_ = nullptr;
    const char* end_ = nullptr;
    double stroke_width_ = 2.0;
    bool stroke_ = true;
    bool fill_ = false;
    Point current_{};
    Point start_{};
    VectorPath active_{};
    std::size_t total_points_ = 0U;
};

bool strip_xml_comments(std::string_view input, std::string& output, std::string* error) {
    output.clear();
    std::size_t cursor = 0U;
    while (cursor < input.size()) {
        const auto begin = input.find("<!--", cursor);
        if (begin == std::string_view::npos) {
            output.append(input.substr(cursor));
            break;
        }
        output.append(input.substr(cursor, begin - cursor));
        const auto end = input.find("-->", begin + 4U);
        if (end == std::string_view::npos) return fail(error, "unterminated SVG XML comment");
        cursor = end + 3U;
    }
    return true;
}

bool required_attribute(const Attributes& attributes, std::string_view name, std::string_view expected, std::string* error) {
    const auto found = attributes.find(std::string(name));
    if (found == attributes.end() || found->second != expected) {
        return fail(error, "SVG attribute '" + std::string(name) + "' must equal '" + std::string(expected) + "'");
    }
    return true;
}

bool validate_allowed_attributes(const Attributes& attributes, std::span<const std::string_view> allowed, std::string* error) {
    for (const auto& [name, value] : attributes) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), name) == allowed.end()) return fail(error, "unsupported SVG attribute: " + name);
    }
    return true;
}

bool parse_svg(const std::filesystem::path& source, SvgIcon& icon, std::string* error) {
    std::string original;
    if (!read_text_file(source, maximum_svg_bytes, original, error)) return false;
    std::string xml;
    if (!strip_xml_comments(original, xml, error)) return false;
    constexpr std::array forbidden{"<!DOCTYPE", "<!ENTITY", "<?xml", "<script", "<style", "<image", "<use", "href=", "url("};
    for (const auto token : forbidden) {
        if (xml.find(token) != std::string::npos) return fail(error, "unsafe or unsupported SVG construct in " + source.string() + ": " + token);
    }
    icon = {};
    bool root_open = false;
    bool root_closed = false;
    std::size_t cursor = 0U;
    while (cursor < xml.size()) {
        const auto begin = xml.find('<', cursor);
        const auto text = trim(std::string_view(xml).substr(cursor, begin == std::string::npos ? xml.size() - cursor : begin - cursor));
        if (!text.empty()) return fail(error, "SVG contains unsupported text content: " + source.string());
        if (begin == std::string::npos) break;
        std::size_t end = begin + 1U;
        char quote = '\0';
        for (; end < xml.size(); ++end) {
            const char value = xml[end];
            if (quote != '\0') {
                if (value == quote) quote = '\0';
            } else if (value == '"' || value == '\'') quote = value;
            else if (value == '>') break;
        }
        if (end >= xml.size()) return fail(error, "unterminated SVG tag: " + source.string());
        auto body = trim(std::string_view(xml).substr(begin + 1U, end - begin - 1U));
        cursor = end + 1U;
        bool closing = false;
        if (!body.empty() && body.front() == '/') { closing = true; body.remove_prefix(1U); body = trim(body); }
        bool self_closing = false;
        if (!body.empty() && body.back() == '/') { self_closing = true; body.remove_suffix(1U); body = trim(body); }
        const auto name_end = body.find_first_of(" \t\r\n");
        const std::string name(body.substr(0U, name_end));
        const auto attribute_text = name_end == std::string_view::npos ? std::string_view{} : body.substr(name_end + 1U);
        if (name.empty()) return fail(error, "empty SVG tag: " + source.string());
        if (closing) {
            if (name != "svg" || !root_open || root_closed || !attribute_text.empty() || self_closing) {
                return fail(error, "invalid SVG closing tag: " + source.string());
            }
            root_closed = true;
            root_open = false;
            continue;
        }
        Attributes attributes;
        if (!parse_attributes(attribute_text, attributes, error)) return false;
        if (name == "svg") {
            if (root_open || root_closed || self_closing) return fail(error, "SVG must contain one non-empty root element");
            constexpr std::array<std::string_view, 9> allowed{"xmlns", "width", "height", "viewBox", "fill", "stroke", "stroke-width", "stroke-linecap", "stroke-linejoin"};
            if (!validate_allowed_attributes(attributes, allowed, error) ||
                !required_attribute(attributes, "xmlns", "http://www.w3.org/2000/svg", error) ||
                !required_attribute(attributes, "width", "24", error) || !required_attribute(attributes, "height", "24", error) ||
                !required_attribute(attributes, "viewBox", "0 0 24 24", error) || !required_attribute(attributes, "fill", "none", error) ||
                !required_attribute(attributes, "stroke", "currentColor", error) || !required_attribute(attributes, "stroke-width", "2", error) ||
                !required_attribute(attributes, "stroke-linecap", "round", error) || !required_attribute(attributes, "stroke-linejoin", "round", error)) return false;
            root_open = true;
        } else if (name == "path") {
            if (!root_open || root_closed || !self_closing) return fail(error, "SVG path must be a self-closing child of the root");
            constexpr std::array<std::string_view, 2> allowed{"d", "fill"};
            if (!validate_allowed_attributes(attributes, allowed, error)) return false;
            const auto data = attributes.find("d");
            if (data == attributes.end() || data->second.empty()) return fail(error, "SVG path has no path data");
            bool fill = false;
            if (const auto fill_attribute = attributes.find("fill"); fill_attribute != attributes.end()) {
                if (fill_attribute->second == "currentColor") fill = true;
                else if (fill_attribute->second != "none") return fail(error, "unsupported SVG path fill");
            }
            SvgPathParser parser(data->second, 2.0, true, fill);
            if (!parser.parse(icon.paths, error)) return false;
        } else {
            return fail(error, "unsupported SVG element: " + name);
        }
    }
    if (root_open || !root_closed || icon.paths.empty()) return fail(error, "SVG root is incomplete or has no drawable paths: " + source.string());
    return true;
}

double distance_squared(Point sample, Point begin, Point end) noexcept {
    const double dx = end.x - begin.x;
    const double dy = end.y - begin.y;
    const double length_squared = dx * dx + dy * dy;
    if (length_squared <= 1.0e-16) {
        const double sx = sample.x - begin.x;
        const double sy = sample.y - begin.y;
        return sx * sx + sy * sy;
    }
    const double ratio = std::clamp(((sample.x - begin.x) * dx + (sample.y - begin.y) * dy) / length_squared, 0.0, 1.0);
    const double nearest_x = begin.x + ratio * dx;
    const double nearest_y = begin.y + ratio * dy;
    const double sx = sample.x - nearest_x;
    const double sy = sample.y - nearest_y;
    return sx * sx + sy * sy;
}

bool point_in_polygon(Point sample, std::span<const Point> points) noexcept {
    if (points.size() < 3U) return false;
    bool inside = false;
    std::size_t previous = points.size() - 1U;
    for (std::size_t current = 0U; current < points.size(); ++current) {
        const auto& a = points[current];
        const auto& b = points[previous];
        if ((a.y > sample.y) != (b.y > sample.y)) {
            const double crossing = (b.x - a.x) * (sample.y - a.y) / (b.y - a.y) + a.x;
            if (sample.x < crossing) inside = !inside;
        }
        previous = current;
    }
    return inside;
}

bool covered(const SvgIcon& icon, Point sample) noexcept {
    for (const auto& path : icon.paths) {
        if (path.fill && point_in_polygon(sample, path.points)) return true;
        if (!path.stroke) continue;
        const double radius_squared = path.stroke_width * path.stroke_width * 0.25;
        for (std::size_t index = 1U; index < path.points.size(); ++index) {
            if (distance_squared(sample, path.points[index - 1U], path.points[index]) <= radius_squared) return true;
        }
        if (path.closed && distance_squared(sample, path.points.back(), path.points.front()) <= radius_squared) return true;
    }
    return false;
}

bool rasterize(const SvgIcon& icon, std::uint16_t size, std::vector<std::uint8_t>& pixels, std::string* error) {
    pixels.assign(static_cast<std::size_t>(size) * size, 0U);
    bool any = false;
    constexpr std::uint32_t sample_count = supersample * supersample;
    for (std::uint32_t y = 0U; y < size; ++y) {
        for (std::uint32_t x = 0U; x < size; ++x) {
            std::uint32_t hits = 0U;
            for (std::uint32_t sample_y = 0U; sample_y < supersample; ++sample_y) {
                for (std::uint32_t sample_x = 0U; sample_x < supersample; ++sample_x) {
                    const double px = static_cast<double>(x) + (static_cast<double>(sample_x) + 0.5) / supersample;
                    const double py = static_cast<double>(y) + (static_cast<double>(sample_y) + 0.5) / supersample;
                    if (covered(icon, {px * 24.0 / size, py * 24.0 / size})) ++hits;
                }
            }
            const auto alpha = static_cast<std::uint8_t>((hits * 255U + sample_count / 2U) / sample_count);
            pixels[static_cast<std::size_t>(y) * size + x] = alpha;
            any = any || alpha != 0U;
        }
    }
    if (!any) return fail(error, "SVG rasterized to an empty icon");
    return true;
}

struct RasterItem {
    ui::UiIcon icon = ui::UiIcon::None;
    std::uint16_t size = 0U;
    std::vector<std::uint8_t> pixels;
    std::uint32_t x = 0U;
    std::uint32_t y = 0U;
};

std::uint32_t next_power_of_two(std::uint32_t value) noexcept {
    std::uint32_t result = 1U;
    while (result < value && result < maximum_atlas_height) result <<= 1U;
    return result;
}

bool build_atlas(const std::filesystem::path& manifest, const std::filesystem::path& source_root,
    ui::UiIconAtlas& atlas, std::size_t& icon_count, std::string* error) {
    std::vector<ManifestEntry> manifest_entries;
    if (!parse_manifest(manifest, source_root, manifest_entries, error)) return false;
    icon_count = manifest_entries.size();

    std::unordered_map<std::string, SvgIcon> svg_cache;
    std::unordered_map<std::string, std::array<std::vector<std::uint8_t>, ui::ui_icon_raster_sizes.size()>> raster_cache;
    std::vector<RasterItem> items;
    items.reserve(manifest_entries.size() * ui::ui_icon_raster_sizes.size());
    for (const auto& manifest_entry : manifest_entries) {
        const auto key = manifest_entry.source.generic_string();
        auto svg = svg_cache.find(key);
        if (svg == svg_cache.end()) {
            SvgIcon parsed{};
            if (!parse_svg(manifest_entry.source, parsed, error)) {
                if (error != nullptr) *error = manifest_entry.source.string() + ": " + *error;
                return false;
            }
            svg = svg_cache.emplace(key, std::move(parsed)).first;
        }
        auto raster = raster_cache.find(key);
        if (raster == raster_cache.end()) {
            std::array<std::vector<std::uint8_t>, ui::ui_icon_raster_sizes.size()> variants{};
            for (std::size_t index = 0U; index < ui::ui_icon_raster_sizes.size(); ++index) {
                if (!rasterize(svg->second, ui::ui_icon_raster_sizes[index], variants[index], error)) {
                    if (error != nullptr) *error = manifest_entry.source.string() + ": " + *error;
                    return false;
                }
            }
            raster = raster_cache.emplace(key, std::move(variants)).first;
        }
        for (std::size_t index = 0U; index < ui::ui_icon_raster_sizes.size(); ++index) {
            items.push_back({manifest_entry.icon, ui::ui_icon_raster_sizes[index], raster->second[index], 0U, 0U});
        }
    }

    std::sort(items.begin(), items.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.size != rhs.size) return lhs.size > rhs.size;
        return static_cast<std::uint16_t>(lhs.icon) < static_cast<std::uint16_t>(rhs.icon);
    });
    std::uint32_t cursor_x = atlas_padding;
    std::uint32_t cursor_y = atlas_padding;
    std::uint32_t row_height = 0U;
    for (auto& item : items) {
        const auto cell = static_cast<std::uint32_t>(item.size) + atlas_padding * 2U;
        if (cursor_x + cell > atlas_width) {
            cursor_x = atlas_padding;
            cursor_y += row_height;
            row_height = 0U;
        }
        if (cursor_y + cell + atlas_padding > maximum_atlas_height) return fail(error, "selected UI icons do not fit in the single-page atlas limit");
        item.x = cursor_x + atlas_padding;
        item.y = cursor_y + atlas_padding;
        cursor_x += cell;
        row_height = std::max(row_height, cell);
    }
    const auto used_height = cursor_y + row_height + atlas_padding;
    const auto packed_height = std::max(64U, next_power_of_two(used_height));
    if (packed_height < used_height || packed_height > maximum_atlas_height) return fail(error, "UI icon atlas height exceeds the supported limit");

    atlas = {};
    atlas.width = atlas_width;
    atlas.height = packed_height;
    atlas.page_count = 1U;
    atlas.pixels.assign(static_cast<std::size_t>(atlas.width) * atlas.height, 0U);
    atlas.entries.reserve(items.size());
    for (const auto& item : items) {
        for (std::uint32_t y = 0U; y < item.size; ++y) {
            const auto source_offset = static_cast<std::size_t>(y) * item.size;
            const auto destination_offset = static_cast<std::size_t>(item.y + y) * atlas.width + item.x;
            std::copy_n(item.pixels.begin() + static_cast<std::ptrdiff_t>(source_offset), item.size,
                atlas.pixels.begin() + static_cast<std::ptrdiff_t>(destination_offset));
        }
        atlas.entries.push_back({item.icon, 0U, item.size, item.size, item.x, item.y,
            static_cast<float>(item.x) / atlas.width,
            static_cast<float>(item.y) / atlas.height,
            static_cast<float>(item.x + item.size) / atlas.width,
            static_cast<float>(item.y + item.size) / atlas.height});
    }
    return ui::validate_ui_icon_atlas(atlas, error);
}

void fill_report(const ui::UiIconAtlas& atlas, std::size_t icon_count,
    const std::filesystem::path& path, UiIconCompileReport* report) {
    if (report == nullptr) return;
    report->icon_count = icon_count;
    report->entry_count = atlas.entries.size();
    report->atlas_width = atlas.width;
    report->atlas_height = atlas.height;
    report->page_count = atlas.page_count;
    report->pixel_bytes = atlas.pixels.size();
    report->content_hash = atlas.content_hash;
    std::error_code ec;
    report->asset_bytes = std::filesystem::file_size(path, ec);
    if (ec) report->asset_bytes = 0U;
}

std::string javascript_string(std::string_view value) {
    std::string result;
    result.reserve(value.size() + 2U);
    result.push_back('"');
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char c : value) {
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\b': result += "\\b"; break;
        case '\f': result += "\\f"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c < 0x20U) {
                result += "\\u00";
                result.push_back(hex[c >> 4U]);
                result.push_back(hex[c & 0x0fU]);
            } else {
                result.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    result.push_back('"');
    return result;
}

bool write_web_metadata(const std::filesystem::path& output, const ui::UiIconAtlas& atlas,
    std::string* error) {
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) return fail(error, "cannot create Web UI icon metadata: " + output.string());
    stream << "// Generated from metroplex_ui_icons.masset. Do not edit.\n"
              "window.MetroplexIconAtlas=Object.freeze({version:1,image:\"metroplex_ui_icons.png\",width:"
           << atlas.width << ",height:" << atlas.height << ",contentHash:\"" << std::hex
           << atlas.content_hash << std::dec << "\",sizes:[";
    for (std::size_t i = 0U; i < ui::ui_icon_raster_sizes.size(); ++i) {
        if (i != 0U) stream << ',';
        stream << ui::ui_icon_raster_sizes[i];
    }
    stream << "],icons:{";
    bool first_icon = true;
    for (std::uint16_t raw = static_cast<std::uint16_t>(ui::UiIcon::Missing);
         raw < static_cast<std::uint16_t>(ui::UiIcon::Count); ++raw) {
        const auto icon = static_cast<ui::UiIcon>(raw);
        if (!first_icon) stream << ',';
        first_icon = false;
        stream << javascript_string(ui::ui_icon_name(icon)) << ":{tooltip:"
               << javascript_string(ui::ui_icon_tooltip(icon)) << ",entries:{";
        bool first_entry = true;
        for (const auto& entry : atlas.entries) {
            if (entry.icon != icon) continue;
            if (!first_entry) stream << ',';
            first_entry = false;
            stream << '"' << entry.pixel_width << "\":[" << entry.x << ',' << entry.y << ','
                   << entry.pixel_width << ',' << entry.pixel_height << ']';
        }
        stream << "}}";
    }
    stream << "}});\n";
    if (!stream) return fail(error, "cannot write Web UI icon metadata: " + output.string());
    return true;
}

#if defined(_WIN32)
bool write_web_png(const std::filesystem::path& output, const ui::UiIconAtlas& atlas,
    std::string* error) {
    const HRESULT initialization = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialization) && initialization != RPC_E_CHANGED_MODE) {
        return fail(error, "cannot initialize COM for Web UI icon PNG export");
    }
    // This command is a short-lived process. Keep COM initialized until process
    // teardown so WIC interfaces are released before the apartment disappears.

    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.GetAddressOf()));
    ComPtr<IWICStream> wic_stream;
    if (SUCCEEDED(hr)) hr = factory->CreateStream(wic_stream.GetAddressOf());
    if (SUCCEEDED(hr)) hr = wic_stream->InitializeFromFilename(output.c_str(), GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> encoder;
    if (SUCCEEDED(hr)) hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf());
    if (SUCCEEDED(hr)) hr = encoder->Initialize(wic_stream.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> properties;
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(frame.GetAddressOf(), properties.GetAddressOf());
    if (SUCCEEDED(hr)) hr = frame->Initialize(properties.Get());
    if (SUCCEEDED(hr)) hr = frame->SetSize(atlas.width, atlas.height);
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr) && format != GUID_WICPixelFormat32bppBGRA) hr = WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;

    std::vector<std::uint8_t> bgra;
    if (SUCCEEDED(hr)) {
        bgra.resize(atlas.pixels.size() * 4U);
        for (std::size_t i = 0U; i < atlas.pixels.size(); ++i) {
            bgra[i * 4U + 0U] = 255U;
            bgra[i * 4U + 1U] = 255U;
            bgra[i * 4U + 2U] = 255U;
            bgra[i * 4U + 3U] = atlas.pixels[i];
        }
        const auto stride = atlas.width * 4U;
        hr = frame->WritePixels(atlas.height, stride, static_cast<UINT>(bgra.size()), bgra.data());
    }
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    if (FAILED(hr)) return fail(error, "cannot encode Web UI icon PNG: " + output.string());
    return true;
}
#else
bool write_web_png(const std::filesystem::path&, const ui::UiIconAtlas&, std::string* error) {
    return fail(error, "Web UI icon PNG export currently requires Windows Imaging Component");
}
#endif

} // namespace

bool compile_ui_icon_asset(const std::filesystem::path& manifest, const std::filesystem::path& source_root,
    const std::filesystem::path& output, UiIconCompileReport* report, std::string* error) {
    ui::UiIconAtlas atlas{};
    std::size_t icon_count = 0U;
    if (!build_atlas(manifest, source_root, atlas, icon_count, error)) return false;
    if (!ui::write_ui_icon_atlas(output, atlas, error)) return false;
    ui::UiIconAtlas checked{};
    if (!ui::read_ui_icon_atlas(output, checked, error)) return false;
    fill_report(checked, icon_count, output, report);
    return true;
}

bool verify_ui_icon_asset(const std::filesystem::path& manifest, const std::filesystem::path& source_root,
    const std::filesystem::path& existing, UiIconCompileReport* report, std::string* error) {
    ui::UiIconAtlas expected{};
    std::size_t icon_count = 0U;
    if (!build_atlas(manifest, source_root, expected, icon_count, error)) return false;
    const auto expected_payload = ui::encode_ui_icon_atlas_payload(expected, error);
    if (expected_payload.empty()) return false;
    assets::RuntimeAsset actual{};
    try {
        actual = assets::read_runtime_asset(existing);
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
    if (actual.header.type != static_cast<std::uint16_t>(assets::AssetType::UiIconAtlas)) {
        return fail(error, "existing runtime asset has the wrong asset type");
    }
    ui::UiIconAtlas decoded{};
    if (!ui::decode_ui_icon_atlas_payload(actual.payload, decoded, error)) return false;
    if (actual.payload != expected_payload) return fail(error, "existing UI icon atlas is not the deterministic output of its manifest and sources");
    fill_report(decoded, icon_count, existing, report);
    return true;
}

bool inspect_ui_icon_asset(const std::filesystem::path& input, UiIconCompileReport* report, std::string* error) {
    ui::UiIconAtlas atlas{};
    if (!ui::read_ui_icon_atlas(input, atlas, error)) return false;
    std::unordered_set<std::uint16_t> icons;
    for (const auto& entry : atlas.entries) icons.insert(static_cast<std::uint16_t>(entry.icon));
    fill_report(atlas, icons.size(), input, report);
    return true;
}

bool export_web_ui_icon_assets(const std::filesystem::path& input,
    const std::filesystem::path& png_output, const std::filesystem::path& metadata_output,
    std::string* error) {
    ui::UiIconAtlas atlas{};
    if (!ui::read_ui_icon_atlas(input, atlas, error)) return false;
    if (atlas.page_count != 1U) return fail(error, "Web UI icon export requires a single-page atlas");
    std::error_code ec;
    if (!png_output.parent_path().empty()) std::filesystem::create_directories(png_output.parent_path(), ec);
    if (ec) return fail(error, "cannot create Web UI icon output directory: " + ec.message());
    if (!metadata_output.parent_path().empty()) std::filesystem::create_directories(metadata_output.parent_path(), ec);
    if (ec) return fail(error, "cannot create Web UI icon metadata directory: " + ec.message());
    if (!write_web_png(png_output, atlas, error)) return false;
    return write_web_metadata(metadata_output, atlas, error);
}

} // namespace metroplex::tools::ui_icons
