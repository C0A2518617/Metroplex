#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <limits>

namespace metroplex::terrain {
namespace {
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t coord_hash(std::int64_t x, std::int64_t z) noexcept {
    auto hash = 0x574154455247454FULL;
    hash = mix(hash, static_cast<std::uint64_t>(x));
    return mix(hash, static_cast<std::uint64_t>(z));
}

bool same_body_type(const WaterCell& left, const WaterCell& right) noexcept { return left.type == right.type; }

} // namespace

std::uint64_t water_accumulation_threshold(
    TerrainFixture fixture, const HydrologyConfig& config, bool overview) noexcept {
    if (fixture == TerrainFixture::Flat) return std::numeric_limits<std::uint64_t>::max();
    if (terrain_fixture_is_japan(fixture)) return std::numeric_limits<std::uint64_t>::max();
    if (fixture == TerrainFixture::RiverValley) {
        return overview ? config.major_river_accumulation : config.river_accumulation;
    }
    const auto scale = overview ? 8U : 4U;
    if (config.major_river_accumulation > std::numeric_limits<std::uint64_t>::max() / scale) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return config.major_river_accumulation * scale;
}

WaterClassification classify_water_sample(
    TerrainFixture fixture,
    double water_level,
    float height,
    std::uint64_t accumulation,
    std::uint64_t stream_accumulation,
    std::int64_t global_x) noexcept {
    WaterClassification result{};
    if (!std::isfinite(height) || !std::isfinite(water_level)) return result;
    const bool surface_water = terrain_has_standing_water(fixture) &&
        static_cast<double>(height) <= water_level;
    // River Valley's hydrology accumulation is a drainage signal, not a
    // shoreline. Without a lowland gate every sufficiently large catchment
    // becomes a water quad, flooding the entire resident terrain. Keep the
    // generated river in the shallow valley corridor while retaining the
    // broader accumulation-driven behavior for the other presets.
    const bool river_channel = fixture != TerrainFixture::RiverValley ||
        static_cast<double>(height) <= water_level + 2.5;
    // RiverValley is an authored continuous channel, not a residency-dependent
    // D8 threshold. Use the same shore at close and overview resolutions.
    const bool river_water = fixture == TerrainFixture::RiverValley ? river_channel :
        fixture != TerrainFixture::Flat && accumulation >= stream_accumulation && !surface_water;
    if (!surface_water && !river_water) return result;
    result.water = true;
    result.surface_level = river_water ?
        std::max(static_cast<float>(water_level), height + 0.30F) :
        static_cast<float>(water_level + 0.02);
    // RiverValley's authored standing-water corridor is the river even where
    // a coarse Overview sample has no local accumulation record. Keeping that
    // semantic stable across detailed and Overview LODs prevents the same
    // connected channel switching between lake and river materials at a page
    // boundary.
    result.type = (river_water || fixture == TerrainFixture::RiverValley) ? WaterBodyType::River :
        (fixture == TerrainFixture::Coastal && global_x < 0 ? WaterBodyType::Ocean : WaterBodyType::Lake);
    return result;
}

WaterClassification classify_water_sample(
    const TerrainHeightfield& terrain,
    double world_x,
    double world_z,
    float height,
    std::uint64_t accumulation,
    std::uint64_t stream_accumulation,
    std::int64_t global_x) noexcept {
    const auto authored = terrain.sample_authored_surface(world_x, world_z);
    if (!authored.available) {
        return classify_water_sample(terrain.config().fixture,
            terrain.config().water_level, height, accumulation,
            stream_accumulation, global_x);
    }
    if (!authored.water || !std::isfinite(height) ||
        static_cast<double>(height) > authored.water_surface + 0.25) return {};
    return {true, authored.water_kind == TerrainWaterKind::Ocean ? WaterBodyType::Ocean :
        authored.water_kind == TerrainWaterKind::Lake ? WaterBodyType::Lake : WaterBodyType::River,
        static_cast<float>(authored.water_surface + 0.02)};
}

std::size_t WaterCellKeyHash::operator()(WaterCellKey key) const noexcept {
    return static_cast<std::size_t>(coord_hash(key.x, key.z));
}

WaterGeographySnapshot WaterGeographySnapshot::build(
    const TerrainHeightfield& terrain, const HydrologySnapshot& hydrology) {
    WaterGeographySnapshot result{};
    const auto spacing = terrain.config().sample_spacing;
    const auto& config = terrain.config();
    for (const auto& cell : hydrology.cells()) {
        if (!cell.valid) continue;
        if(hydrology.sparse())result.resident_cells_.push_back({cell.global_x,cell.global_z});
        const auto classified = classify_water_sample(terrain,
            static_cast<double>(cell.global_x) * spacing,
            static_cast<double>(cell.global_z) * spacing,
            cell.height, cell.accumulation,
            water_accumulation_threshold(config.fixture, hydrology.config()), cell.global_x);
        if (!classified.water) continue;
        WaterCell water{};
        water.global_x = cell.global_x;
        water.global_z = cell.global_z;
        water.surface_level = classified.surface_level;
        water.type = classified.type;
        result.lookup_.emplace(WaterCellKey{water.global_x, water.global_z}, result.cells_.size());
        result.cells_.push_back(water);
    }
    std::sort(result.cells_.begin(), result.cells_.end(), [](const auto& left, const auto& right) {
        return left.global_z != right.global_z ? left.global_z < right.global_z : left.global_x < right.global_x;
    });
    result.lookup_.clear();
    result.lookup_.reserve(result.cells_.size());
    for (std::size_t index = 0; index < result.cells_.size(); ++index) result.lookup_.emplace(
        WaterCellKey{result.cells_[index].global_x, result.cells_[index].global_z}, index);

    std::vector<bool> visited(result.cells_.size(), false);
    constexpr std::int64_t offsets[][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const auto body_id_for = [](std::size_t index) { return static_cast<std::uint64_t>(index + 1U); };
    for (std::size_t start = 0; start < result.cells_.size(); ++start) {
        if (visited[start]) continue;
        const auto type = result.cells_[start].type;
        WaterBody body{};
        body.id = body_id_for(result.bodies_.size());
        body.type = type;
        body.minimum_x = body.maximum_x = static_cast<double>(result.cells_[start].global_x) * spacing;
        body.minimum_z = body.maximum_z = static_cast<double>(result.cells_[start].global_z) * spacing;
        std::deque<std::size_t> pending;
        pending.push_back(start);
        visited[start] = true;
        while (!pending.empty()) {
            const auto index = pending.front(); pending.pop_front();
            auto& cell = result.cells_[index];
            cell.body_id = body.id;
            ++body.cell_count;
            body.minimum_x = std::min(body.minimum_x, static_cast<double>(cell.global_x) * spacing);
            body.maximum_x = std::max(body.maximum_x, static_cast<double>(cell.global_x) * spacing);
            body.minimum_z = std::min(body.minimum_z, static_cast<double>(cell.global_z) * spacing);
            body.maximum_z = std::max(body.maximum_z, static_cast<double>(cell.global_z) * spacing);
            for (const auto& offset : offsets) {
                const auto found = result.lookup_.find({cell.global_x + offset[0], cell.global_z + offset[1]});
                if (found == result.lookup_.end() || visited[found->second] || !same_body_type(cell, result.cells_[found->second])) continue;
                visited[found->second] = true;
                pending.push_back(found->second);
            }
        }
        body.area = static_cast<double>(body.cell_count) * spacing * spacing;
        result.bodies_.push_back(body);
    }
    result.metrics_.cells = result.cells_.size();
    result.metrics_.bodies = result.bodies_.size();
    for (const auto& cell : result.cells_) {
        if (cell.type == WaterBodyType::Ocean) ++result.metrics_.ocean_cells;
        else if (cell.type == WaterBodyType::Lake) ++result.metrics_.lake_cells;
        else ++result.metrics_.river_cells;
    }
    result.metrics_.water_area = static_cast<double>(result.cells_.size()) * spacing * spacing;
    if (!hydrology.cells().empty()) {
        result.minimum_x_ = result.maximum_x_ = hydrology.cells().front().global_x;
        result.minimum_z_ = result.maximum_z_ = hydrology.cells().front().global_z;
        for (const auto& cell : hydrology.cells()) {
            if (!cell.valid) continue;
            result.minimum_x_ = std::min(result.minimum_x_, cell.global_x);
            result.maximum_x_ = std::max(result.maximum_x_, cell.global_x);
            result.minimum_z_ = std::min(result.minimum_z_, cell.global_z);
            result.maximum_z_ = std::max(result.maximum_z_, cell.global_z);
        }
    }
    result.state_hash_ = 0x5741544552484153ULL;
    for (const auto& cell : result.cells_) {
        result.state_hash_ = mix(result.state_hash_, static_cast<std::uint64_t>(cell.global_x));
        result.state_hash_ = mix(result.state_hash_, static_cast<std::uint64_t>(cell.global_z));
        result.state_hash_ = mix(result.state_hash_, static_cast<std::uint8_t>(cell.type));
        result.state_hash_ = mix(result.state_hash_, std::bit_cast<std::uint32_t>(cell.surface_level));
    }
    return result;
}

bool WaterGeographySnapshot::covers(std::int64_t global_x, std::int64_t global_z) const noexcept {
    if(!resident_cells_.empty()) {
        const WaterCellKey key{global_x,global_z};
        const auto found=std::lower_bound(resident_cells_.begin(),resident_cells_.end(),key,[](const auto& a,const auto& b){
            return a.z!=b.z?a.z<b.z:a.x<b.x;});
        return found!=resident_cells_.end()&&found->x==global_x&&found->z==global_z;
    }
    return global_x >= minimum_x_ && global_x <= maximum_x_ &&
        global_z >= minimum_z_ && global_z <= maximum_z_;
}

const WaterCell* WaterGeographySnapshot::find(std::int64_t global_x, std::int64_t global_z) const noexcept {
    const auto found = lookup_.find({global_x, global_z});
    return found == lookup_.end() ? nullptr : &cells_[found->second];
}

WaterShorelineSample WaterGeographySnapshot::shoreline(std::int64_t global_x, std::int64_t global_z, int radius) const noexcept {
    WaterShorelineSample result{};
    if (radius < 0) radius = 0;
    if (const auto* cell = find(global_x, global_z)) {
        result.near_water = true;
        result.type = cell->type;
        result.proximity01 = 0.0F;
        result.surface_level = cell->surface_level;
        return result;
    }
    for (int ring = 1; ring <= radius; ++ring) {
        for (int dz = -ring; dz <= ring; ++dz) {
            for (int dx = -ring; dx <= ring; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;
                const auto* cell = find(global_x + dx, global_z + dz);
                if (cell == nullptr) continue;
                result.near_water = true;
                result.type = cell->type;
                result.proximity01 = radius == 0 ? 0.0F : static_cast<float>(ring) / static_cast<float>(radius);
                result.surface_level = cell->surface_level;
                return result;
            }
        }
    }
    return result;
}

WaterSample WaterGeographySnapshot::sample(double world_x, double world_z, double spacing) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || !std::isfinite(spacing) || spacing <= 0.0)
        return {WaterSampleStatus::InvalidCoordinate};
    const auto x = static_cast<std::int64_t>(std::floor(world_x / spacing));
    const auto z = static_cast<std::int64_t>(std::floor(world_z / spacing));
    if (!covers(x,z)) return {WaterSampleStatus::NotResident};
    const auto* cell = find(x, z);
    if (cell == nullptr) return {WaterSampleStatus::Dry};
    return {WaterSampleStatus::Water, cell->type, cell->body_id, cell->surface_level};
}

bool WaterGeographySnapshot::validate() const noexcept {
    if (lookup_.size() != cells_.size() || metrics_.cells != cells_.size() || metrics_.bodies != bodies_.size()) return false;
    for (const auto& cell : cells_) {
        if (cell.body_id == 0 || !std::isfinite(cell.surface_level) || find(cell.global_x, cell.global_z) == nullptr) return false;
    }
    return true;
}

} // namespace metroplex::terrain
