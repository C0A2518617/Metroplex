#include "engine/rail/station_builder.h"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace metroplex::rail {
namespace {
constexpr std::uintmax_t max_document_bytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t max_line_bytes = 64ULL * 1024ULL;
constexpr std::size_t max_components = 100000;
constexpr std::size_t max_connections = 100000;

std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v; return h * 1099511628211ULL; }
bool has(const std::vector<std::uint32_t>& ids, std::uint32_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

bool valid_line_field(std::string_view value) {
    return !value.empty() && std::none_of(value.begin(), value.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    });
}

bool read_line(std::istream& input, std::string& line, std::string* error, const char* description) {
    if (!std::getline(input, line)) return fail(error, std::string("missing ") + description);
    if (line.size() > max_line_bytes) return fail(error, std::string(description) + " exceeds 64 KiB");
    return true;
}

bool parse_unsigned(std::string_view text, std::uint64_t maximum, std::uint64_t& value) {
    if (text.empty() || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoull(std::string(text), &consumed, 10);
        if (consumed != text.size() || parsed > maximum) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_signed_32(std::string_view text, std::int32_t& value) {
    if (text.empty()) return false;
    const auto digits = text.front() == '-' ? text.substr(1) : text;
    if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoll(std::string(text), &consumed, 10);
        if (consumed != text.size() || parsed < std::numeric_limits<std::int32_t>::min() || parsed > std::numeric_limits<std::int32_t>::max()) return false;
        value = static_cast<std::int32_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_finite_double(std::string_view text, double& value) {
    if (text.empty() || std::any_of(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c) != 0; })) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stod(std::string(text), &consumed);
        if (consumed != text.size() || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    for (;;) {
        const auto end = line.find('\t', begin);
        fields.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return fields;
}

bool replace_file(const std::filesystem::path& temporary, const std::filesystem::path& destination, std::string* error) {
    auto backup = destination;
    backup += L".backup";
    std::error_code ec;
    std::filesystem::remove(backup, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return fail(error, "cannot remove stale station backup");
    }
    const bool had_destination = std::filesystem::exists(destination, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return fail(error, "cannot inspect station destination");
    }
    if (had_destination) {
        std::filesystem::rename(destination, backup, ec);
        if (ec) {
            std::filesystem::remove(temporary, ec);
            return fail(error, "cannot create station backup");
        }
    }
    std::filesystem::rename(temporary, destination, ec);
    if (ec) {
        std::error_code restore_error;
        if (had_destination) std::filesystem::rename(backup, destination, restore_error);
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, restore_error ? "station replace and restore failed" : "station replace failed");
    }
    std::error_code cleanup_error;
    std::filesystem::remove(backup, cleanup_error);
    return true;
}
}

StationDocument make_surface_side_platform_station_preset(
    assets::AssetRevision platform_asset, assets::AssetRevision concourse_asset,
    assets::AssetRevision entrance_asset) {
    StationDocument result{"Surface Side Platform Station", {}};
    result.components = {
        {StationComponentType::Platform, 1, 5, 0, 0.0, RailElevationMode::Surface, platform_asset, {3}},
        {StationComponentType::Platform, 2, 5, 0, 0.0, RailElevationMode::Surface, platform_asset, {4}},
        {StationComponentType::Track, 3, 0, 0, 0.0, RailElevationMode::Surface, {}, {1}},
        {StationComponentType::Track, 4, 0, 0, 0.0, RailElevationMode::Surface, {}, {2}},
        {StationComponentType::Concourse, 5, 0, 1, 4.5, RailElevationMode::Elevated, concourse_asset, {1, 2, 6}},
        {StationComponentType::Entrance, 6, 5, 0, 0.0, RailElevationMode::Surface, entrance_asset, {5}},
    };
    return result;
}
bool validate_station(const StationDocument& d, std::string* error) {
    auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (!valid_line_field(d.name) || d.name.size() > max_line_bytes || d.components.empty() || d.components.size() > max_components) return fail("invalid station");
    std::size_t connection_count = 0;
    for (const auto& component : d.components) {
        if (component.connections.size() > max_connections - connection_count) return fail("too many station connections");
        connection_count += component.connections.size();
    }
    std::vector<std::uint32_t> ids;
    for (const auto& c : d.components) {
        if (!c.id || has(ids, c.id) || !std::isfinite(c.elevation)) return fail("invalid component id/elevation");
        ids.push_back(c.id);
    }
    for (const auto& c : d.components) {
        if (c.parent == c.id || (c.parent && !has(ids, c.parent))) return fail("invalid parent");
        std::vector<std::uint32_t> unique = c.connections; std::sort(unique.begin(), unique.end()); if (std::adjacent_find(unique.begin(), unique.end()) != unique.end()) return fail("duplicate connection");
        for (auto target : c.connections) if (target == c.id || !has(ids, target)) return fail("invalid connection target");
        if (static_cast<unsigned>(c.type) > static_cast<unsigned>(StationComponentType::Connection)) return fail("unknown component type");
        if (static_cast<unsigned>(c.elevation_mode) > static_cast<unsigned>(RailElevationMode::Bridge)) return fail("unknown elevation mode");
        const bool assetRequired = c.type == StationComponentType::Platform || c.type == StationComponentType::Concourse || c.type == StationComponentType::Entrance || c.type == StationComponentType::Building;
        if (assetRequired && (c.asset.id == assets::AssetUuid{} || c.asset.revision == 0)) return fail("component needs published asset");
    }
    for (const auto& c : d.components) {
        std::uint32_t slow = c.id, fast = c.id;
        for (std::size_t i = 0; i < d.components.size(); ++i) {
            auto findParent = [&](std::uint32_t id) { for (const auto& x : d.components) if (x.id == id) return x.parent; return 0U; };
            slow = findParent(slow); fast = findParent(findParent(fast));
            if (slow && slow == fast) return fail("parent cycle");
            if (!slow || !fast) break;
        }
    }
    return true;
}

bool compile_station(const StationDocument& d, StationRuntimeDescriptor& out, std::string* error) {
    if (!validate_station(d, error)) return false;
    StationRuntimeDescriptor compiled{}; compiled.name = d.name; compiled.components = d.components;
    std::sort(compiled.components.begin(), compiled.components.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    for (auto& c : compiled.components) std::sort(c.connections.begin(), c.connections.end());
    std::vector<const StationComponent*> ordered; for (const auto& c : d.components) ordered.push_back(&c);
    std::sort(ordered.begin(), ordered.end(), [](auto* a, auto* b) { return a->id < b->id; });
    std::uint64_t h = 1469598103934665603ULL;
    h = mix(h, d.name.size());
    for (unsigned char c : d.name) h = mix(h, c);
    for (auto* c : ordered) {
        h = mix(h, static_cast<std::uint64_t>(c->type)); h = mix(h, c->id); h = mix(h, c->parent); h = mix(h, static_cast<std::uint32_t>(c->level));
        h = mix(h, static_cast<std::uint64_t>(c->elevation_mode)); h = mix(h, std::bit_cast<std::uint64_t>(c->elevation));
        for (auto w : c->asset.id.words) h = mix(h, w); h = mix(h, c->asset.revision);
        std::vector<std::uint32_t> links = c->connections; std::sort(links.begin(), links.end()); for (auto x : links) h = mix(h, x);
        if (c->type == StationComponentType::Platform) ++compiled.platforms;
        if (c->type == StationComponentType::Track) ++compiled.tracks;
        if (c->elevation_mode == RailElevationMode::Underground) compiled.elevation_mode = RailElevationMode::Underground;
        else if (c->elevation_mode == RailElevationMode::Elevated && compiled.elevation_mode == RailElevationMode::Surface) compiled.elevation_mode = RailElevationMode::Elevated;
    }
    if (!compiled.platforms || !compiled.tracks) { if (error) *error = "station needs platform and track"; return false; }
    compiled.layout_hash = h; out = std::move(compiled); return true;
}

bool compile_station(const StationDocument& document, const assets::PublishedAssetCatalog& catalog, StationRuntimeDescriptor& out, std::string* error) {
    for (const auto& component : document.components) {
        const bool required = component.type == StationComponentType::Platform || component.type == StationComponentType::Concourse || component.type == StationComponentType::Entrance || component.type == StationComponentType::Building;
        if (required && catalog.resolve(component.asset) == nullptr) { if (error) *error = "station references unpublished asset revision"; return false; }
    }
    StationRuntimeDescriptor candidate;
    if (!compile_station(document, candidate, error)) return false;
    out = std::move(candidate); return true;
}

bool bind_station(RailNetwork& network, const StationRuntimeDescriptor& d, double x, double z, const terrain::TerrainHeightfield& terrain, RailStationId& out, std::string*) {
    // StationBuilder is authoring-only for Demo 1. Preserve its historical
    // compact topology when a developer explicitly binds an old artifact;
    // player construction uses the two fixed gameplay layouts instead.
    out = network.add_station(x, z, d.name, terrain, d.platforms,
        d.elevation_mode, {}, RailStationLayout::LegacyCompact);
    return out != 0;
}

bool save_station_document(const std::filesystem::path& path, const StationDocument& document, std::string* error) {
    if (error) error->clear();
    if (!validate_station(document, error)) return false;

    std::ostringstream serialized;
    serialized << std::setprecision(std::numeric_limits<double>::max_digits10)
               << "MPLX_STATION 1\n" << document.name << '\n' << document.components.size() << '\n';
    for (const auto& component : document.components) {
        std::ostringstream line;
        line << std::setprecision(std::numeric_limits<double>::max_digits10)
             << static_cast<unsigned>(component.type) << '\t' << component.id << '\t' << component.parent << '\t'
             << component.level << '\t' << component.elevation << '\t' << static_cast<unsigned>(component.elevation_mode) << '\t'
             << assets::to_string(component.asset.id) << '\t' << component.asset.revision << '\t';
        for (std::size_t i = 0; i < component.connections.size(); ++i) {
            if (i != 0) line << ',';
            line << component.connections[i];
        }
        const auto component_line = line.str();
        if (component_line.size() > max_line_bytes) return fail(error, "station component line exceeds 64 KiB");
        serialized << component_line << '\n';
    }
    const auto bytes = serialized.str();
    if (bytes.size() > max_document_bytes) return fail(error, "station document exceeds 16 MiB");

    auto temporary = path;
    temporary += L".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) return fail(error, "cannot open station temporary file");
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) {
        output.close();
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, "cannot write station temporary file");
    }
    output.close();
    if (!output) {
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, "cannot close station temporary file");
    }
    return replace_file(temporary, path, error);
}

bool load_station_document(const std::filesystem::path& path, StationDocument& out, std::string* error) {
    if (error) error->clear();
    std::error_code size_error;
    const auto size = std::filesystem::file_size(path, size_error);
    if (size_error) return fail(error, "cannot inspect station document");
    if (size > max_document_bytes) return fail(error, "station document exceeds 16 MiB");
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail(error, "cannot open station document");

    StationDocument candidate;
    std::string line;
    if (!read_line(input, line, error, "station version") || line != "MPLX_STATION 1") return fail(error, "unsupported station document version");
    if (!read_line(input, candidate.name, error, "station name") || !valid_line_field(candidate.name)) return fail(error, "invalid station name");
    if (!read_line(input, line, error, "station component count")) return false;
    std::uint64_t count = 0;
    if (!parse_unsigned(line, max_components, count)) return fail(error, "invalid station component count");

    std::size_t total_connections = 0;
    candidate.components.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t index = 0; index < count; ++index) {
        if (!read_line(input, line, error, "station component")) return false;
        const auto fields = split_tabs(line);
        if (fields.size() != 9) return fail(error, "station component must contain exactly 9 fields");

        StationComponent component;
        std::uint64_t parsed = 0;
        if (!parse_unsigned(fields[0], static_cast<unsigned>(StationComponentType::Connection), parsed)) return fail(error, "invalid station component type");
        component.type = static_cast<StationComponentType>(parsed);
        if (!parse_unsigned(fields[1], std::numeric_limits<std::uint32_t>::max(), parsed)) return fail(error, "invalid station component id");
        component.id = static_cast<std::uint32_t>(parsed);
        if (!parse_unsigned(fields[2], std::numeric_limits<std::uint32_t>::max(), parsed)) return fail(error, "invalid station parent id");
        component.parent = static_cast<std::uint32_t>(parsed);
        if (!parse_signed_32(fields[3], component.level)) return fail(error, "invalid station level");
        if (!parse_finite_double(fields[4], component.elevation)) return fail(error, "invalid station elevation");
        if (!parse_unsigned(fields[5], static_cast<unsigned>(RailElevationMode::Bridge), parsed)) return fail(error, "invalid station elevation mode");
        component.elevation_mode = static_cast<RailElevationMode>(parsed);
        if (fields[6] != "00000000-00000000-00000000-00000000" && !assets::parse_uuid(fields[6], component.asset.id)) return fail(error, "invalid station asset UUID");
        if (!parse_unsigned(fields[7], std::numeric_limits<std::uint64_t>::max(), component.asset.revision)) return fail(error, "invalid station asset revision");

        if (!fields[8].empty()) {
            std::size_t begin = 0;
            for (;;) {
                const auto end = fields[8].find(',', begin);
                const auto token = std::string_view(fields[8]).substr(begin, end == std::string::npos ? end : end - begin);
                if (!parse_unsigned(token, std::numeric_limits<std::uint32_t>::max(), parsed)) return fail(error, "invalid station connection id");
                if (total_connections == max_connections) return fail(error, "too many station connections");
                component.connections.push_back(static_cast<std::uint32_t>(parsed));
                ++total_connections;
                if (end == std::string::npos) break;
                begin = end + 1;
            }
        }
        candidate.components.push_back(std::move(component));
    }
    if (std::getline(input, line)) return fail(error, "unexpected data after station document");
    if (!input.eof()) return fail(error, "cannot finish reading station document");
    if (!validate_station(candidate, error)) {
        if (error && error->empty()) *error = "invalid station document";
        return false;
    }
    out = std::move(candidate);
    return true;
}
}
