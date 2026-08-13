#include "engine/assets/mtx_asset.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

namespace metroplex::assets {
namespace {

bool fail(std::string* error, const std::string& message) { if (error != nullptr) *error = message; return false; }
std::vector<std::string> split(const std::string& value, char delimiter) { std::vector<std::string> out; std::stringstream stream(value); std::string field; while (std::getline(stream, field, delimiter)) out.push_back(field); if (!value.empty() && value.back() == delimiter) out.emplace_back(); return out; }
std::string join(const std::vector<std::string>& values) { std::string result; for (const auto& value : values) { if (!result.empty()) result += ','; result += value; } return result; }
template <typename T> bool number(const std::string& text, T& value) { const auto result = std::from_chars(text.data(), text.data() + text.size(), value); return result.ec == std::errc{} && result.ptr == text.data() + text.size(); }
bool floating(const std::string& text, float& value) { try { std::size_t used = 0; value = std::stof(text, &used); return used == text.size() && std::isfinite(value); } catch (...) { return false; } }

const char* archetype_name(BuildingArchetype value) {
    switch (value) { case BuildingArchetype::DetachedHouse: return "DetachedHouse"; case BuildingArchetype::Apartment: return "Apartment"; case BuildingArchetype::Office: return "Office"; case BuildingArchetype::Retail: return "Retail"; case BuildingArchetype::Factory: return "Factory"; case BuildingArchetype::Warehouse: return "Warehouse"; case BuildingArchetype::Civic: return "Civic"; } return "DetachedHouse";
}
bool parse_archetype(const std::string& text, BuildingArchetype& value) {
    constexpr BuildingArchetype all[]{BuildingArchetype::DetachedHouse, BuildingArchetype::Apartment, BuildingArchetype::Office, BuildingArchetype::Retail, BuildingArchetype::Factory, BuildingArchetype::Warehouse, BuildingArchetype::Civic};
    for (const auto candidate : all) if (text == archetype_name(candidate)) { value = candidate; return true; } return false;
}

} // namespace

bool write_mtx(const std::filesystem::path& path, const MtxBuildingAsset& asset, std::string* error) {
    if (path.has_parent_path()) { std::error_code ec; std::filesystem::create_directories(path.parent_path(), ec); if (ec) return fail(error, "cannot create MTX directory"); }
    std::ofstream stream(path, std::ios::trunc); if (!stream) return fail(error, "cannot write MTX: " + path.string());
    stream << "METROPLEX_MTX|1\n" << "building|" << asset.id << '|' << asset.name << '|' << archetype_name(asset.archetype) << '|'
        << asset.lod.near_mesh << '|' << asset.lod.medium_mesh << '|' << asset.lod.far_mesh << '|' << asset.lod.near_distance << '|' << asset.lod.medium_distance << '|'
        << asset.wall_material << '|' << asset.roof_material << '|' << asset.window_material << '|' << asset.footprint_width << '|' << asset.footprint_depth << '|'
        << asset.minimum_floors << '|' << asset.maximum_floors << '|' << join(asset.attachment_slots) << '|' << join(asset.tags) << '|'
        << asset.provenance.author << '|' << asset.provenance.source << '|' << asset.provenance.license << '\n';
    return static_cast<bool>(stream) || fail(error, "failed while writing MTX");
}

bool read_mtx(const std::filesystem::path& path, MtxBuildingAsset& asset, std::string* error) {
    std::ifstream stream(path); if (!stream) return fail(error, "cannot open MTX: " + path.string()); std::string header, line;
    if (!std::getline(stream, header) || header != "METROPLEX_MTX|1") return fail(error, "unsupported MTX header: " + path.string());
    if (!std::getline(stream, line)) return fail(error, "MTX asset record missing"); const auto fields = split(line, '|');
    if (fields.size() != 21U || fields[0] != "building") return fail(error, "invalid MTX building record"); MtxBuildingAsset candidate{};
    if (!number(fields[1], candidate.id) || candidate.id == 0U || fields[2].empty() || !parse_archetype(fields[3], candidate.archetype)) return fail(error, "invalid MTX identity/archetype");
    candidate.name = fields[2]; candidate.lod.near_mesh = fields[4]; candidate.lod.medium_mesh = fields[5]; candidate.lod.far_mesh = fields[6];
    if (candidate.lod.near_mesh.empty() || candidate.lod.medium_mesh.empty() || candidate.lod.far_mesh.empty() || !floating(fields[7], candidate.lod.near_distance) || !floating(fields[8], candidate.lod.medium_distance) || candidate.lod.near_distance <= 0.0F || candidate.lod.medium_distance <= candidate.lod.near_distance) return fail(error, "invalid MTX LOD");
    if (!number(fields[9], candidate.wall_material) || !number(fields[10], candidate.roof_material) || !number(fields[11], candidate.window_material) || !floating(fields[12], candidate.footprint_width) || !floating(fields[13], candidate.footprint_depth) || !number(fields[14], candidate.minimum_floors) || !number(fields[15], candidate.maximum_floors)) return fail(error, "invalid MTX geometry/material values");
    if (candidate.footprint_width <= 0.0F || candidate.footprint_depth <= 0.0F || candidate.minimum_floors == 0U || candidate.maximum_floors < candidate.minimum_floors) return fail(error, "invalid MTX footprint/floors");
    if (!fields[16].empty()) candidate.attachment_slots = split(fields[16], ','); if (!fields[17].empty()) candidate.tags = split(fields[17], ','); candidate.provenance = {fields[18], fields[19], fields[20]};
    std::string extra; if (std::getline(stream, extra) && !extra.empty() && extra[0] != '#') return fail(error, "MTX contains multiple records"); asset = std::move(candidate); return true;
}

bool AssetRuntimeRegistry::register_asset(MtxBuildingAsset asset, const MaterialRegistry& materials, std::string* error) {
    if (asset.id == 0U || asset.name.empty() || find(asset.id) != nullptr || find(asset.name) != nullptr) return fail(error, "duplicate or invalid building asset");
    if (materials.find(asset.wall_material) == nullptr || materials.find(asset.roof_material) == nullptr || materials.find(asset.window_material) == nullptr) return fail(error, "building asset references unknown material");
    building_assets_.push_back(std::move(asset)); std::sort(building_assets_.begin(), building_assets_.end(), [](const auto& a, const auto& b) { return a.id < b.id; }); refresh_metrics(); return true;
}

bool AssetRuntimeRegistry::load_directory(const std::filesystem::path& directory, const MaterialRegistry& materials, std::string* error) {
    std::error_code ec; if (!std::filesystem::is_directory(directory, ec)) return fail(error, "MTX directory is unavailable: " + directory.string());
    std::vector<std::filesystem::path> paths; for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) if (entry.is_regular_file() && entry.path().extension() == ".mtx") paths.push_back(entry.path());
    if (ec) return fail(error, "cannot enumerate MTX directory"); std::sort(paths.begin(), paths.end()); AssetRuntimeRegistry candidate;
    for (const auto& path : paths) { MtxBuildingAsset asset{}; if (!read_mtx(path, asset, error) || !candidate.register_asset(std::move(asset), materials, error)) return false; }
    if (candidate.building_assets_.empty()) return fail(error, "MTX directory contains no building assets"); *this = std::move(candidate); return true;
}

const MtxBuildingAsset* AssetRuntimeRegistry::find(AssetId id) const noexcept { const auto it = std::lower_bound(building_assets_.begin(), building_assets_.end(), id, [](const auto& value, auto key) { return value.id < key; }); return it != building_assets_.end() && it->id == id ? &*it : nullptr; }
const MtxBuildingAsset* AssetRuntimeRegistry::find(const std::string& name) const noexcept { const auto it = std::find_if(building_assets_.begin(), building_assets_.end(), [&](const auto& value) { return value.name == name; }); return it == building_assets_.end() ? nullptr : &*it; }

void AssetRuntimeRegistry::refresh_metrics() {
    metrics_ = {}; metrics_.building_assets = building_assets_.size(); std::set<std::string> meshes;
    for (const auto& asset : building_assets_) { metrics_.attachment_slots += asset.attachment_slots.size(); meshes.insert(asset.lod.near_mesh); meshes.insert(asset.lod.medium_mesh); meshes.insert(asset.lod.far_mesh); }
    metrics_.unique_mesh_lods = meshes.size();
}

} // namespace metroplex::assets
