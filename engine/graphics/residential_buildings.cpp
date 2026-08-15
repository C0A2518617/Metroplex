#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/static_instances.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace metroplex::graphics {
namespace {

constexpr double pi = 3.14159265358979323846;

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

std::uint64_t hash_coord(world::ChunkCoord coord) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U) ^
        static_cast<std::uint32_t>(coord.y);
}

double clamp01(double value) noexcept { return std::clamp(value, 0.0, 1.0); }

std::uint8_t visual_class(double value) noexcept {
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::floor(clamp01(value) * 4.0)), 0, 3));
}

std::uint8_t select_lod(const BuildingArchetype& asset, std::uint8_t desired) noexcept {
    desired = std::min<std::uint8_t>(desired, 2U);
    if ((asset.lod_mask & static_cast<std::uint8_t>(1U << desired)) != 0U) return desired;
    for (std::uint8_t lod = 0; lod < 3U; ++lod) {
        if ((asset.lod_mask & static_cast<std::uint8_t>(1U << lod)) != 0U) return lod;
    }
    return 2U;
}

std::uint8_t density_bit(land_use::DensityClass density) noexcept {
    switch (density) {
    case land_use::DensityClass::Low: return static_cast<std::uint8_t>(BuildingDensityMask::Low);
    case land_use::DensityClass::Medium: return static_cast<std::uint8_t>(BuildingDensityMask::Medium);
    case land_use::DensityClass::High: return static_cast<std::uint8_t>(BuildingDensityMask::High);
    }
    return static_cast<std::uint8_t>(BuildingDensityMask::Any);
}

std::uint64_t stable_instance_id(std::uint64_t seed, world::ChunkCoord coord, std::uint32_t slot) noexcept {
    return splitmix64(seed ^ hash_coord(coord) ^ (static_cast<std::uint64_t>(slot) * 0xD6E8FEB86659FD93ULL));
}

struct Candidate {
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
    bool road_frontage = false;
    transport::RoadSegmentId road_id = 0;
};

struct Aabb {
    double x = 0.0;
    double z = 0.0;
    double half_width = 0.0;
    double half_depth = 0.0;
};

bool intersects(const Aabb& left, const Aabb& right, double spacing) noexcept {
    return std::abs(left.x - right.x) < left.half_width + right.half_width + spacing &&
        std::abs(left.z - right.z) < left.half_depth + right.half_depth + spacing;
}

std::int64_t cell_key(std::int64_t x, std::int64_t z) noexcept {
    return static_cast<std::int64_t>((static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U) ^
        static_cast<std::uint32_t>(z));
}

std::uint64_t local_road_hash(
    const transport::RoadNetworkSource* roads,
    double minimum_x,
    double minimum_z,
    double maximum_x,
    double maximum_z) noexcept {
    if (roads == nullptr) return 0;
    const transport::RoadWorldPosition minimum{minimum_x - 8.0, minimum_z - 8.0};
    const transport::RoadWorldPosition maximum{maximum_x + 8.0, maximum_z + 8.0};
    auto segment_ids = roads->segments_in_bounds(minimum, maximum);
    std::sort(segment_ids.begin(), segment_ids.end());
    segment_ids.erase(std::unique(segment_ids.begin(), segment_ids.end()), segment_ids.end());
    std::uint64_t hash = 0x524F414450414745ULL;
    for (const auto id : segment_ids) {
        const auto* segment = roads->find_segment(id);
        if (segment == nullptr) continue;
        hash = mix(hash, segment->id);
        hash = mix(hash, static_cast<std::uint8_t>(segment->profile));
        hash = mix(hash, static_cast<std::uint8_t>(segment->grade));
        hash = mix(hash, static_cast<std::uint8_t>(segment->elevation_mode));
        for (const auto& point : segment->geometry) {
            hash = mix(hash, std::bit_cast<std::uint64_t>(point.x));
            hash = mix(hash, std::bit_cast<std::uint64_t>(point.y));
        }
    }
    auto node_ids = roads->nodes_in_bounds(minimum, maximum);
    std::sort(node_ids.begin(), node_ids.end());
    for (const auto id : node_ids) {
        const auto* node = roads->find_node(id);
        if (node == nullptr) continue;
        hash = mix(hash, node->id);
        hash = mix(hash, std::bit_cast<std::uint64_t>(node->position.x));
        hash = mix(hash, std::bit_cast<std::uint64_t>(node->position.y));
    }
    return hash;
}

std::uint64_t local_terrain_hash(
    const terrain::TerrainHeightfield* terrain,
    double minimum_x,
    double minimum_z,
    double maximum_x,
    double maximum_z) noexcept {
    if (terrain == nullptr) return 0;
    const auto first = terrain->page_coord(minimum_x, minimum_z);
    const auto last = terrain->page_coord(maximum_x, maximum_z);
    std::uint64_t hash = 0x5445525241494E50ULL;
    for (std::int64_t z = first.z; z <= last.z; ++z) {
        for (std::int64_t x = first.x; x <= last.x; ++x) {
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                z < std::numeric_limits<std::int32_t>::min() || z > std::numeric_limits<std::int32_t>::max()) continue;
            if (const auto* page = terrain->find_page({static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)})) hash = mix(hash, page->state_hash());
        }
    }
    return hash;
}

} // namespace

BuildingGroundingSample sample_building_grounding(
    const terrain::TerrainHeightfield* terrain,
    double center_x, double center_z, double rotation,
    double footprint_width, double footprint_depth) noexcept {
    BuildingGroundingSample result{};
    if (terrain == nullptr) {
        result.valid = true;
        return result;
    }
    if (!std::isfinite(center_x) || !std::isfinite(center_z) || !std::isfinite(rotation) ||
        !std::isfinite(footprint_width) || !std::isfinite(footprint_depth) ||
        footprint_width <= 0.0 || footprint_depth <= 0.0) return result;

    const double half_x = footprint_width * 0.5;
    const double half_z = footprint_depth * 0.5;
    constexpr std::array<std::array<double, 2>, 9> normalized{{
        {{0.0, 0.0}}, {{-1.0, -1.0}}, {{1.0, -1.0}}, {{1.0, 1.0}}, {{-1.0, 1.0}},
        {{0.0, -1.0}}, {{1.0, 0.0}}, {{0.0, 1.0}}, {{-1.0, 0.0}}
    }};
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    double minimum = std::numeric_limits<double>::max();
    double maximum = std::numeric_limits<double>::lowest();
    for (const auto point : normalized) {
        const double local_x = point[0] * half_x;
        const double local_z = point[1] * half_z;
        const double x = center_x + local_x * c - local_z * s;
        const double z = center_z + local_x * s + local_z * c;
        const double height = static_cast<double>(terrain->sample_render_height(x, z));
        if (!std::isfinite(height)) return result;
        minimum = std::min(minimum, height);
        maximum = std::max(maximum, height);
    }
    constexpr double placement_clearance = 0.02;
    constexpr double foundation_embed = 0.16;
    result.valid = true;
    result.minimum_height = static_cast<float>(minimum);
    result.maximum_height = static_cast<float>(maximum);
    result.placement_height = static_cast<float>(maximum + placement_clearance);
    result.foundation_depth = static_cast<float>(std::max(0.18, maximum - minimum + foundation_embed + placement_clearance));
    result.footprint_slope = (maximum - minimum) / std::max(1.0, std::hypot(footprint_width, footprint_depth));
    return result;
}

BuildingAssetCatalog BuildingAssetCatalog::make_procedural_residential() {
    BuildingAssetCatalog catalog;
    catalog.archetypes_ = {
        {1, "detached", static_cast<std::uint8_t>(BuildingDensityMask::Low), static_cast<std::uint8_t>(BuildingUseMask::Residential), 8.0F, 5.0F, 6.0F, 4.0F, 1, 12},
        {2, "row_house", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), static_cast<std::uint8_t>(BuildingUseMask::Residential), 18.0F, 5.0F, 12.0F, 7.0F, 2, 12},
        {3, "walkup", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), static_cast<std::uint8_t>(BuildingUseMask::Residential), 36.0F, 12.0F, 16.0F, 14.0F, 3, 12},
        {4, "apartment_tower", static_cast<std::uint8_t>(BuildingDensityMask::High), static_cast<std::uint8_t>(BuildingUseMask::Residential), 90.0F, 18.0F, 22.0F, 34.0F, 4, 12},
    };
    return catalog;
}

const BuildingArchetype* BuildingAssetCatalog::find(std::uint16_t id) const noexcept {
    const auto found = std::find_if(archetypes_.begin(), archetypes_.end(), [id](const auto& asset) { return asset.id == id; });
    return found == archetypes_.end() ? nullptr : &*found;
}

bool BuildingAssetCatalog::validate() const noexcept {
    if (archetypes_.empty()) return false;
    for (std::size_t i = 0; i < archetypes_.size(); ++i) {
        const auto& asset = archetypes_[i];
        if (asset.id == 0 || asset.name == nullptr || asset.name[0] == '\0' || asset.density_mask == 0 || asset.usage_mask == 0 ||
            !std::isfinite(asset.visual_capacity) || asset.visual_capacity < 0.0F ||
            (!std::isfinite(asset.residential_visual_capacity) || asset.residential_visual_capacity < 0.0F) ||
            (!std::isfinite(asset.commercial_visual_capacity) || asset.commercial_visual_capacity < 0.0F) ||
            (!std::isfinite(asset.industrial_visual_capacity) || asset.industrial_visual_capacity < 0.0F) ||
            (!std::isfinite(asset.civic_visual_capacity) || asset.civic_visual_capacity < 0.0F) ||
            asset.lod_mask == 0U || asset.material_variant_count == 0U ||
            (asset.visual_capacity <= 0.0F && asset.residential_visual_capacity <= 0.0F &&
                asset.commercial_visual_capacity <= 0.0F && asset.industrial_visual_capacity <= 0.0F && asset.civic_visual_capacity <= 0.0F) ||
            !std::isfinite(asset.footprint_width) || asset.footprint_width <= 0.0F ||
            !std::isfinite(asset.footprint_depth) || asset.footprint_depth <= 0.0F ||
            !std::isfinite(asset.height) || asset.height <= 0.0F || asset.triangle_count == 0) return false;
        if (!std::isfinite(asset.floor_height) || asset.floor_height <= 0.0F || !std::isfinite(asset.world_scale) || asset.world_scale <= 0.0F ||
            static_cast<std::uint8_t>(asset.shape) > static_cast<std::uint8_t>(BuildingShapeFamily::PitchedHouse) ||
            static_cast<std::uint8_t>(asset.roof) > static_cast<std::uint8_t>(BuildingRoofFamily::Tile) ||
            static_cast<std::uint8_t>(asset.facade) > static_cast<std::uint8_t>(BuildingFacadeFamily::MixedUse)) return false;
        for (std::size_t j = 0; j < i; ++j) if (archetypes_[j].id == asset.id) return false;
    }
    return true;
}

std::uint64_t BuildingAssetCatalog::state_hash() const noexcept {
    std::uint64_t hash = 0x4255494C44494E47ULL;
    for (const auto& asset : archetypes_) {
        hash = mix(hash, asset.id);
        hash = mix(hash, asset.density_mask);
        hash = mix(hash, asset.usage_mask);
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.visual_capacity));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.footprint_width));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.footprint_depth));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.height));
        hash = mix(hash, asset.material_id);
        hash = mix(hash, asset.triangle_count);
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.residential_visual_capacity));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.commercial_visual_capacity));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.industrial_visual_capacity));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.civic_visual_capacity));
        hash = mix(hash, asset.lod_mask);
        hash = mix(hash, asset.material_variant_count);
        hash = mix(hash, static_cast<std::uint8_t>(asset.shape));
        hash = mix(hash, static_cast<std::uint8_t>(asset.roof));
        hash = mix(hash, static_cast<std::uint8_t>(asset.facade));
        hash = mix(hash, asset.attachment_mask);
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.floor_height));
        hash = mix(hash, std::bit_cast<std::uint32_t>(asset.world_scale));
    }
    return hash;
}

std::size_t BuildingAssetCatalog::shared_mesh_bytes() const noexcept {
    std::size_t bytes = 0;
    for (const auto& asset : archetypes_) bytes += static_cast<std::size_t>(asset.triangle_count) * 3U * (sizeof(float) * 3U + sizeof(float) * 4U);
    return bytes;
}

std::uint32_t pack_building_visual_flags(const BuildingInstance& instance) noexcept {
    return static_cast<std::uint32_t>(instance.lod & 0x03U) |
        (static_cast<std::uint32_t>(instance.value_class & 0x03U) << 2U) |
        (static_cast<std::uint32_t>(instance.age_class & 0x03U) << 4U) |
        (static_cast<std::uint32_t>(instance.condition_class & 0x03U) << 6U) |
        (static_cast<std::uint32_t>(instance.material_variant & 0x0FU) << 8U) |
        (static_cast<std::uint32_t>(instance.roof_variant & 0x0FU) << 12U) |
        (static_cast<std::uint32_t>(instance.window_variant & 0x0FU) << 16U) |
        (static_cast<std::uint32_t>(instance.prop_variant & 0x0FU) << 20U);
}

std::vector<BuildingInstanceBatch> build_building_batches(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets) {
    const auto update = build_static_instance_update(pages, assets);
    std::vector<BuildingInstanceBatch> batches;
    batches.reserve(update.batches.size());
    for (const auto& batch : update.batches) {
        batches.push_back({{static_cast<std::uint16_t>(batch.key.prototype_id), batch.key.material_id, batch.key.lod},
            batch.instance_count});
    }
    return batches;
}

ResidentialVisualProjection::ResidentialVisualProjection(
    const world::ChunkWorld& world,
    const land_use::ResidentialHousingSystem& housing,
    ResidentialVisualProjectionConfig config,
    BuildingAssetCatalog assets)
    : world_(world), housing_(housing), config_(config), assets_(std::move(assets)) {
    if (!assets_.validate()) throw std::invalid_argument("invalid residential building asset catalog");
    if (!config_.enabled) return;
    if (!std::isfinite(config_.units_per_building) || config_.units_per_building <= 0.0 ||
        !std::isfinite(config_.chunk_world_size) || config_.chunk_world_size <= 0.0 ||
        !std::isfinite(config_.minimum_spacing) || config_.minimum_spacing < 0.0 ||
        !std::isfinite(config_.maximum_slope) || config_.maximum_slope < 0.0 ||
        config_.candidate_grid_side == 0 || config_.maximum_candidates_per_page == 0) {
        throw std::invalid_argument("invalid residential visual projection configuration");
    }
    pages_.resize(world_.chunks().size());
    for (std::size_t index = 0; index < pages_.size(); ++index) {
        pages_[index].chunk_index = static_cast<std::uint32_t>(index);
        pages_[index].coord = world_.chunks()[index].coord();
        pages_[index].minimum_x = static_cast<double>(pages_[index].coord.x) * config_.chunk_world_size;
        pages_[index].minimum_z = static_cast<double>(pages_[index].coord.y) * config_.chunk_world_size;
        pages_[index].maximum_x = pages_[index].minimum_x + config_.chunk_world_size;
        pages_[index].maximum_z = pages_[index].minimum_z + config_.chunk_world_size;
    }
}

void ResidentialVisualProjection::set_road_source(const transport::RoadNetworkSource* roads) noexcept {
    roads_ = roads;
    for (auto& page : pages_) page.input_hash = 0;
}

void ResidentialVisualProjection::set_terrain(const terrain::TerrainHeightfield* terrain) noexcept {
    terrain_ = terrain;
    for (auto& page : pages_) page.input_hash = 0;
}

std::uint64_t ResidentialVisualProjection::page_input_hash(std::size_t chunk_index) const noexcept {
    if (chunk_index >= pages_.size() || chunk_index >= housing_.chunks().size()) return 0;
    const auto& state = housing_.chunks()[chunk_index];
    std::uint64_t hash = mix(config_.seed, hash_coord(pages_[chunk_index].coord));
    hash = mix(hash, config_.asset_version);
    hash = mix(hash, state.residential_capacity);
    hash = mix(hash, std::bit_cast<std::uint64_t>(state.developed_fraction));
    hash = mix(hash, static_cast<std::uint8_t>(state.density_class));
    hash = mix(hash, local_road_hash(roads_, pages_[chunk_index].minimum_x, pages_[chunk_index].minimum_z,
        pages_[chunk_index].maximum_x, pages_[chunk_index].maximum_z));
    hash = mix(hash, local_terrain_hash(terrain_, pages_[chunk_index].minimum_x, pages_[chunk_index].minimum_z,
        pages_[chunk_index].maximum_x, pages_[chunk_index].maximum_z));
    return hash;
}

std::uint64_t ResidentialVisualProjection::page_placement_hash(std::size_t chunk_index) const noexcept {
    if (chunk_index >= pages_.size() || chunk_index >= housing_.chunks().size()) return 0;
    const auto& state = housing_.chunks()[chunk_index];
    std::uint64_t hash = mix(config_.seed, hash_coord(pages_[chunk_index].coord));
    hash = mix(hash, config_.asset_version);
    hash = mix(hash, static_cast<std::uint8_t>(state.density_class));
    hash = mix(hash, local_road_hash(roads_, pages_[chunk_index].minimum_x, pages_[chunk_index].minimum_z,
        pages_[chunk_index].maximum_x, pages_[chunk_index].maximum_z));
    hash = mix(hash, local_terrain_hash(terrain_, pages_[chunk_index].minimum_x, pages_[chunk_index].minimum_z,
        pages_[chunk_index].maximum_x, pages_[chunk_index].maximum_z));
    return hash;
}

bool ResidentialVisualProjection::project_chunk(std::size_t chunk_index) {
    if (!config_.enabled || chunk_index >= pages_.size() || chunk_index >= housing_.chunks().size()) return false;
    auto& page = pages_[chunk_index];
    const auto& housing_state = housing_.chunks()[chunk_index];
    const auto input_hash = page_input_hash(chunk_index);
    if (page.resident && page.input_hash == input_hash) return false;

    const auto old_placement_hash = page.placement_hash;
    const auto new_placement_hash = page_placement_hash(chunk_index);
    const auto old_instances = page.instances;
    std::unordered_map<std::uint32_t, BuildingInstance> old_by_slot;
    if (old_placement_hash == new_placement_hash) {
        old_by_slot.reserve(old_instances.size());
        for (const auto& instance : old_instances) old_by_slot.emplace(instance.candidate_index, instance);
    }
    page.resident = true;
    page.input_hash = input_hash;
    page.placement_hash = new_placement_hash;
    page.target_capacity = housing_state.residential_capacity;
    const auto chunk_origin_x = static_cast<double>(page.coord.x) * config_.chunk_world_size;
    const auto chunk_origin_z = static_cast<double>(page.coord.y) * config_.chunk_world_size;
    page.minimum_x = chunk_origin_x;
    page.minimum_z = chunk_origin_z;
    page.maximum_x = chunk_origin_x + config_.chunk_world_size;
    page.maximum_z = chunk_origin_z + config_.chunk_world_size;
    page.rejected_slope = 0;
    page.rejected_overlap = 0;
    page.rejected_intersection = 0;
    page.rejected_grade_separated = 0;
    page.instances.clear();
    page.visual_capacity = 0;
    std::vector<const BuildingArchetype*> available;
    const auto density = density_bit(housing_state.density_class);
    for (const auto& asset : assets_.archetypes()) if ((asset.density_mask & density) != 0U) available.push_back(&asset);
    if (available.empty()) return false;
    const auto average_visual_capacity = std::accumulate(available.begin(), available.end(), 0.0,
        [](double total, const auto* asset) { return total + static_cast<double>(asset->visual_capacity); }) /
        static_cast<double>(available.size());
    const auto target_count_double = std::ceil(static_cast<double>(page.target_capacity) /
        std::max(config_.units_per_building, average_visual_capacity));
    const auto target_count = target_count_double >= static_cast<double>(std::numeric_limits<std::uint32_t>::max()) ?
        config_.maximum_candidates_per_page : static_cast<std::uint32_t>(target_count_double);
    const auto desired_count = std::min(target_count, config_.maximum_candidates_per_page);
    if (desired_count == 0) {
        page.projection_hash = page_projection_hash(page);
        return true;
    }

    const auto coverage = 0.20 + 0.80 * clamp01(housing_state.developed_fraction);
    const auto grid_side = std::max<std::uint32_t>(1U, config_.candidate_grid_side);
    const auto cell = config_.chunk_world_size / static_cast<double>(grid_side);
    const auto candidate_budget = std::min<std::uint64_t>(config_.maximum_candidates_per_page,
        static_cast<std::uint64_t>(static_cast<double>(desired_count) *
            (1.0 + static_cast<double>(config_.candidate_retry_multiplier) * coverage)) + 32ULL);

    std::vector<transport::RoadSegmentId> road_ids;
    std::unordered_set<transport::RoadSourceNodeId> intersection_nodes;
    if (roads_ != nullptr) {
        const transport::RoadWorldPosition minimum{chunk_origin_x - config_.road_width, chunk_origin_z - config_.road_width};
        const transport::RoadWorldPosition maximum{chunk_origin_x + config_.chunk_world_size + config_.road_width,
            chunk_origin_z + config_.chunk_world_size + config_.road_width};
        road_ids = roads_->segments_in_bounds(minimum, maximum);
        std::sort(road_ids.begin(), road_ids.end());
        road_ids.erase(std::unique(road_ids.begin(), road_ids.end()), road_ids.end());
        for (const auto node_id : roads_->nodes_in_bounds(minimum, maximum)) intersection_nodes.insert(node_id);
    }

    std::vector<Aabb> footprints;
    footprints.reserve(desired_count);
    std::unordered_map<std::int64_t, std::vector<std::size_t>> occupancy;
    occupancy.reserve(static_cast<std::size_t>(desired_count) * 2U + 1U);
    std::uint64_t rejected_slope = 0;
    std::uint64_t rejected_overlap = 0;
    std::uint64_t rejected_intersection = 0;
    std::uint64_t rejected_grade_separated = 0;
    for (std::uint32_t slot = 0; slot < candidate_budget && page.instances.size() < desired_count; ++slot) {
        Candidate candidate{};
        const auto asset_hash = splitmix64(config_.seed ^ hash_coord(page.coord) ^ slot);
        const auto fallback_x = (static_cast<double>(slot % grid_side) + 0.5) * cell;
        const auto fallback_z = (static_cast<double>((slot / grid_side) % grid_side) + 0.5) * cell;
        candidate.x = chunk_origin_x + std::clamp(fallback_x, cell * 0.5, config_.chunk_world_size - cell * 0.5);
        candidate.z = chunk_origin_z + std::clamp(fallback_z, cell * 0.5, config_.chunk_world_size - cell * 0.5);
        candidate.rotation = static_cast<double>(asset_hash & 0xFFFFU) / 65536.0 * pi * 2.0;
        if (!road_ids.empty()) {
            const auto* road = roads_->find_segment(road_ids[slot % road_ids.size()]);
            if (road != nullptr && road->grade == transport::RoadGrade::GradeSeparated) {
                ++rejected_grade_separated;
                continue;
            }
            if (road != nullptr && road->geometry.size() >= 2U) {
                const auto point_index = static_cast<std::size_t>(slot % (road->geometry.size() - 1U));
                const auto& first = road->geometry[point_index];
                const auto& second = road->geometry[point_index + 1U];
                const auto dx = second.x - first.x;
                const auto dz = second.y - first.y;
                const auto length = std::hypot(dx, dz);
                if (length > 1.0e-6) {
                    const auto t = static_cast<double>((asset_hash >> 16U) & 0xFFFFU) / 65536.0;
                    const auto side = (slot & 1U) == 0U ? 1.0 : -1.0;
                    const auto setback = config_.road_width * 0.5 + config_.road_setback;
                    candidate.x = first.x + dx * t - dz / length * setback * side;
                    candidate.z = first.y + dz * t + dx / length * setback * side;
                    candidate.rotation = std::atan2(dz, dx);
                    candidate.road_frontage = true;
                    candidate.road_id = road->id;
                }
            }
        }
        const auto in_page = candidate.x >= chunk_origin_x && candidate.x <= chunk_origin_x + config_.chunk_world_size &&
            candidate.z >= chunk_origin_z && candidate.z <= chunk_origin_z + config_.chunk_world_size;
        if (!in_page) continue;

        if (old_placement_hash == new_placement_hash) {
            const auto old = old_by_slot.find(slot);
            if (old != old_by_slot.end()) {
                candidate.x = old->second.position_x;
                candidate.z = old->second.position_z;
                candidate.rotation = old->second.rotation;
                candidate.road_frontage = (old->second.flags & 1U) != 0U;
            }
        }

        if (roads_ != nullptr && candidate.road_frontage) {
            for (const auto node_id : intersection_nodes) {
                const auto* node = roads_->find_node(node_id);
                if (node != nullptr && std::hypot(node->position.x - candidate.x, node->position.y - candidate.z) < config_.intersection_exclusion_radius) {
                    ++rejected_intersection;
                    candidate.road_frontage = false;
                    break;
                }
            }
        }
        const auto gradient = terrain_ == nullptr ? terrain::TerrainGradientSample{} : terrain_->sample_gradient(candidate.x, candidate.z);
        if (terrain_ != nullptr && gradient && std::hypot(gradient.dx, gradient.dz) > config_.maximum_slope) {
            ++rejected_slope;
            continue;
        }

        const auto* asset = available[asset_hash % available.size()];
        const Aabb footprint{candidate.x, candidate.z, static_cast<double>(asset->footprint_width) * 0.5,
            static_cast<double>(asset->footprint_depth) * 0.5};
        const auto cell_x = static_cast<std::int64_t>(std::floor(candidate.x / std::max(config_.minimum_spacing, 1.0)));
        const auto cell_z = static_cast<std::int64_t>(std::floor(candidate.z / std::max(config_.minimum_spacing, 1.0)));
        bool overlap = false;
        for (std::int64_t z = cell_z - 2; z <= cell_z + 2 && !overlap; ++z) {
            for (std::int64_t x = cell_x - 2; x <= cell_x + 2 && !overlap; ++x) {
                const auto found = occupancy.find(cell_key(x, z));
                if (found == occupancy.end()) continue;
                for (const auto footprint_index : found->second) if (intersects(footprint, footprints[footprint_index], config_.minimum_spacing)) {
                    overlap = true;
                    break;
                }
            }
        }
        if (overlap) {
            ++rejected_overlap;
            continue;
        }
        const auto scale = 0.90 + static_cast<double>((asset_hash >> 32U) & 0xFFU) / 255.0 * 0.20;
        const auto grounding = sample_building_grounding(terrain_, candidate.x, candidate.z,
            candidate.rotation, static_cast<double>(asset->footprint_width) * scale,
            static_cast<double>(asset->footprint_depth) * scale);
        if (!grounding.valid || grounding.footprint_slope > config_.maximum_slope) {
            ++rejected_slope;
            continue;
        }
        const auto value_class = visual_class((housing_state.housing_price_index - 0.5) / 1.5);
        const auto age_class = visual_class(1.0 - housing_state.developed_fraction);
        const auto condition_class = visual_class(housing_state.suitability);
        const auto desired_lod = static_cast<std::uint8_t>(housing_state.density_class == land_use::DensityClass::High ? BuildingVisualLod::Near :
            housing_state.density_class == land_use::DensityClass::Medium ? BuildingVisualLod::Medium : BuildingVisualLod::Far);
        const auto lod = select_lod(*asset, desired_lod);
        BuildingInstance instance{
            stable_instance_id(config_.seed, page.coord, slot), asset_hash, static_cast<std::uint32_t>(chunk_index), slot,
            asset->id, candidate.road_frontage ? 1U : 0U, lod, value_class, age_class, condition_class,
            static_cast<std::uint8_t>((asset_hash >> 8U) & 0x03U), static_cast<std::uint8_t>((asset_hash >> 16U) & 0x03U),
            static_cast<std::uint8_t>((asset_hash >> 24U) & 0x03U), static_cast<std::uint8_t>((asset_hash >> 32U) & 0x03U),
            static_cast<float>(candidate.x), grounding.placement_height, static_cast<float>(candidate.z),
            static_cast<float>(candidate.rotation), static_cast<float>(scale)};
        instance.foundation_depth = grounding.foundation_depth;
        page.instances.push_back(instance);
        const auto footprint_index = footprints.size();
        footprints.push_back(footprint);
        occupancy[cell_key(cell_x, cell_z)].push_back(footprint_index);
    }
    page.visual_capacity = 0;
    for (const auto& instance : page.instances) {
        const auto* asset = assets_.find(instance.asset_id);
        if (asset != nullptr) page.visual_capacity += static_cast<std::uint64_t>(std::llround(asset->visual_capacity));
    }
    page.projection_hash = page_projection_hash(page);
    page.rejected_slope = rejected_slope;
    page.rejected_overlap = rejected_overlap;
    page.rejected_intersection = rejected_intersection;
    page.rejected_grade_separated = rejected_grade_separated;
    return true;
}

void ResidentialVisualProjection::project_all() {
    if (!config_.enabled) return;
    for (std::size_t index = 0; index < pages_.size(); ++index) project_chunk(index);
}

bool ResidentialVisualProjection::mark_chunk_dirty(std::size_t chunk_index) noexcept {
    if (chunk_index >= pages_.size()) return false;
    pages_[chunk_index].input_hash = 0;
    return true;
}

bool ResidentialVisualProjection::evict_chunk(std::size_t chunk_index) noexcept {
    if (chunk_index >= pages_.size() || !pages_[chunk_index].resident) return false;
    pages_[chunk_index].instances.clear();
    pages_[chunk_index].resident = false;
    return true;
}

bool ResidentialVisualProjection::reload_chunk(std::size_t chunk_index) {
    if (chunk_index >= pages_.size()) return false;
    pages_[chunk_index].input_hash = 0;
    return project_chunk(chunk_index);
}

void ResidentialVisualProjection::synchronize() {
    for (std::size_t index = 0; index < pages_.size(); ++index) {
        auto& page = pages_[index];
        if (page.resident && page.input_hash != page_input_hash(index)) project_chunk(index);
    }
}

const BuildingVisualPage* ResidentialVisualProjection::page(std::size_t chunk_index) const noexcept {
    return chunk_index < pages_.size() ? &pages_[chunk_index] : nullptr;
}

std::uint64_t ResidentialVisualProjection::page_projection_hash(const BuildingVisualPage& page) const noexcept {
    std::uint64_t hash = mix(0x4255494C44494E47ULL, hash_coord(page.coord));
    hash = mix(hash, page.target_capacity);
    hash = mix(hash, page.visual_capacity);
    for (const auto& instance : page.instances) {
        hash = mix(hash, instance.stable_id);
        hash = mix(hash, instance.visual_seed);
        hash = mix(hash, instance.asset_id);
        hash = mix(hash, instance.candidate_index);
        hash = mix(hash, instance.lod); hash = mix(hash, instance.value_class); hash = mix(hash, instance.age_class);
        hash = mix(hash, instance.condition_class); hash = mix(hash, instance.material_variant); hash = mix(hash, instance.roof_variant);
        hash = mix(hash, instance.window_variant); hash = mix(hash, instance.prop_variant);
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.scale));
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.position_x));
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.position_y));
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.position_z));
    }
    return hash;
}

ResidentialVisualProjectionMetrics ResidentialVisualProjection::metrics() const {
    ResidentialVisualProjectionMetrics result{};
    std::vector<double> errors;
    errors.reserve(pages_.size());
    for (const auto& page : pages_) {
        result.target_capacity += page.target_capacity;
        result.visual_capacity += page.visual_capacity;
        result.building_instances += page.instances.size();
        if (page.resident) result.resident_buildings += page.instances.size();
        if (page.resident) ++result.projected_pages;
        if (page.resident && page.input_hash != page_input_hash(page.chunk_index)) ++result.dirty_pages;
        result.rejected_slope += page.rejected_slope;
        result.rejected_overlap += page.rejected_overlap;
        result.rejected_intersection += page.rejected_intersection;
        result.rejected_grade_separated += page.rejected_grade_separated;
        const auto error = page.target_capacity == 0 ? 0.0 : std::abs(static_cast<double>(page.visual_capacity) - page.target_capacity) / static_cast<double>(page.target_capacity);
        errors.push_back(error);
        result.cpu_instance_bytes += page.instances.capacity() * sizeof(BuildingInstance);
    }
    result.gpu_instance_bytes = result.resident_buildings * sizeof(BuildingInstance);
    result.upload_bytes = result.gpu_instance_bytes;
    result.draw_count = result.projected_pages * assets_.archetypes().size();
    if (!errors.empty()) {
        std::sort(errors.begin(), errors.end());
        result.mean_capacity_error = std::accumulate(errors.begin(), errors.end(), 0.0) / static_cast<double>(errors.size());
        result.median_capacity_error = errors[errors.size() / 2U];
        result.p95_capacity_error = errors[std::min(errors.size() - 1U, errors.size() * 95U / 100U)];
        result.maximum_capacity_error = errors.back();
    }
    return result;
}

std::uint64_t ResidentialVisualProjection::state_hash() const noexcept {
    std::uint64_t hash = mix(config_.seed, assets_.state_hash());
    for (const auto& page : pages_) hash = mix(hash, page.projection_hash);
    return hash;
}

std::size_t ResidentialVisualProjection::resident_page_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(pages_.begin(), pages_.end(), [](const auto& page) { return page.resident; }));
}

} // namespace metroplex::graphics
