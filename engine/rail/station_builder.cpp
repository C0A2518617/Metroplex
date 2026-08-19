#include "engine/rail/station_builder.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace metroplex::rail {
namespace {
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v; return h * 1099511628211ULL; }
bool has(const std::vector<std::uint32_t>& ids, std::uint32_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }
}

bool validate_station(const StationDocument& d, std::string* error) {
    auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (d.name.empty() || d.components.empty() || d.components.size() > 100000) return fail("invalid station");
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

bool bind_station(RailNetwork& network, const StationRuntimeDescriptor& d, double x, double z, const terrain::TerrainHeightfield& terrain, RailStationId& out, std::string*) { out = network.add_station(x, z, d.name, terrain, d.platforms); return out != 0; }
}
