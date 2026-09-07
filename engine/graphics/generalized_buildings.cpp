#include "engine/graphics/generalized_buildings.h"
#include "engine/building/building_development.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <chrono>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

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

std::uint64_t coord_hash(world::ChunkCoord coord) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U) ^ static_cast<std::uint32_t>(coord.y);
}

std::uint8_t density_mask(land_use::DensityClass density) noexcept {
    switch (density) {
    case land_use::DensityClass::Low: return static_cast<std::uint8_t>(BuildingDensityMask::Low);
    case land_use::DensityClass::Medium: return static_cast<std::uint8_t>(BuildingDensityMask::Medium);
    case land_use::DensityClass::High: return static_cast<std::uint8_t>(BuildingDensityMask::High);
    }
    return static_cast<std::uint8_t>(BuildingDensityMask::Any);
}

std::uint8_t use_bit(land_use::LandUseComponent component) noexcept {
    switch (component) {
    case land_use::LandUseComponent::Residential: return static_cast<std::uint8_t>(BuildingUse::Residential);
    case land_use::LandUseComponent::Commercial: return static_cast<std::uint8_t>(BuildingUse::Commercial);
    case land_use::LandUseComponent::Industrial: return static_cast<std::uint8_t>(BuildingUse::Industrial);
    case land_use::LandUseComponent::Civic: return static_cast<std::uint8_t>(BuildingUse::Civic);
    case land_use::LandUseComponent::Office: return static_cast<std::uint8_t>(BuildingUse::Office);
    }
    return 0;
}

std::uint64_t local_terrain_hash(const terrain::TerrainHeightfield* terrain,
    double minimum_x, double minimum_z, double maximum_x, double maximum_z) noexcept {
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

struct Aabb {
    double x = 0.0;
    double z = 0.0;
    double half_width = 0.0;
    double half_depth = 0.0;
};

float capacity_for(const BuildingArchetype& asset, land_use::LandUseComponent component) noexcept {
    switch (component) {
    case land_use::LandUseComponent::Residential: return asset.residential_visual_capacity > 0.0F ? asset.residential_visual_capacity : asset.visual_capacity;
    case land_use::LandUseComponent::Commercial: return asset.commercial_visual_capacity;
    case land_use::LandUseComponent::Industrial: return asset.industrial_visual_capacity;
    case land_use::LandUseComponent::Civic: return asset.civic_visual_capacity;
    case land_use::LandUseComponent::Office: return asset.commercial_visual_capacity > 0.0F ? asset.commercial_visual_capacity : asset.visual_capacity;
    }
    return 0.0F;
}

std::uint8_t visual_class(double value) noexcept {
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::floor(std::clamp(value, 0.0, 0.999999) * 4.0)), 0, 3));
}

std::uint8_t select_lod(const BuildingArchetype& asset, std::uint8_t desired) noexcept {
    desired = std::min<std::uint8_t>(desired, 2U);
    if ((asset.lod_mask & static_cast<std::uint8_t>(1U << desired)) != 0U) return desired;
    for (std::uint8_t lod = 0; lod < 3U; ++lod) {
        if ((asset.lod_mask & static_cast<std::uint8_t>(1U << lod)) != 0U) return lod;
    }
    return 2U;
}

} // namespace

BuildingAssetCatalog BuildingAssetCatalog::make_procedural_generalized() {
    BuildingAssetCatalog catalog;
    const auto residential = static_cast<std::uint8_t>(BuildingUse::Residential);
    const auto commercial = static_cast<std::uint8_t>(BuildingUse::Commercial);
    const auto industrial = static_cast<std::uint8_t>(BuildingUse::Industrial);
    const auto mixed = static_cast<std::uint8_t>(BuildingUse::Mixed);
    const auto office = static_cast<std::uint8_t>(BuildingUse::Office);
    catalog.archetypes_ = {
        {1, "detached", static_cast<std::uint8_t>(BuildingDensityMask::Low), residential, 8.0F, 5.0F, 6.0F, 4.0F, 1, 12, 8.0F, 0.0F, 0.0F, 0.0F},
        {2, "row_house", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), residential, 18.0F, 5.0F, 12.0F, 7.0F, 2, 12, 18.0F, 0.0F, 0.0F, 0.0F},
        {3, "walkup", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), residential, 36.0F, 12.0F, 16.0F, 14.0F, 3, 12, 36.0F, 0.0F, 0.0F, 0.0F},
        {4, "apartment_tower", static_cast<std::uint8_t>(BuildingDensityMask::High), residential, 90.0F, 18.0F, 22.0F, 34.0F, 4, 12, 90.0F, 0.0F, 0.0F, 0.0F},
        {5, "low_residential_pitched", static_cast<std::uint8_t>(BuildingDensityMask::Low), residential, 12.0F, 7.0F, 8.0F, 5.0F, 5, 12, 12.0F, 0.0F, 0.0F, 0.0F},
        {6, "mid_residential_balcony", static_cast<std::uint8_t>(BuildingDensityMask::Medium), residential, 44.0F, 14.0F, 18.0F, 16.0F, 6, 12, 44.0F, 0.0F, 0.0F, 0.0F},
        {7, "high_residential_podium", static_cast<std::uint8_t>(BuildingDensityMask::High), residential, 118.0F, 24.0F, 26.0F, 42.0F, 7, 12, 118.0F, 0.0F, 0.0F, 0.0F},
        {10, "small_shop", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), commercial, 0.0F, 10.0F, 10.0F, 5.0F, 10, 12, 0.0F, 30.0F, 0.0F, 0.0F},
        {11, "small_office", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), commercial, 0.0F, 14.0F, 14.0F, 11.0F, 11, 12, 0.0F, 72.0F, 0.0F, 0.0F},
        {12, "commercial_block", static_cast<std::uint8_t>(BuildingDensityMask::High), commercial, 0.0F, 20.0F, 18.0F, 22.0F, 12, 12, 0.0F, 140.0F, 0.0F, 0.0F},
        {13, "office_tower", static_cast<std::uint8_t>(BuildingDensityMask::High), commercial, 0.0F, 24.0F, 22.0F, 40.0F, 13, 12, 0.0F, 260.0F, 0.0F, 0.0F},
        {14, "mixed_street_retail", static_cast<std::uint8_t>(BuildingDensityMask::Medium), commercial, 0.0F, 16.0F, 12.0F, 13.0F, 14, 12, 0.0F, 92.0F, 0.0F, 0.0F},
        {40, "office_lowrise", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), office, 0.0F, 14.0F, 14.0F, 8.0F, 40, 12, 0.0F, 64.0F, 0.0F, 0.0F},
        {41, "office_midrise", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), office, 0.0F, 20.0F, 18.0F, 18.0F, 41, 12, 0.0F, 150.0F, 0.0F, 0.0F},
        {42, "office_tower_grid", static_cast<std::uint8_t>(BuildingDensityMask::High), office, 0.0F, 24.0F, 22.0F, 42.0F, 42, 12, 0.0F, 280.0F, 0.0F, 0.0F},
        {20, "workshop", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), industrial, 0.0F, 18.0F, 16.0F, 6.0F, 20, 12, 0.0F, 0.0F, 42.0F, 0.0F},
        {21, "warehouse", static_cast<std::uint8_t>(BuildingDensityMask::Medium), industrial, 0.0F, 26.0F, 22.0F, 8.0F, 21, 12, 0.0F, 0.0F, 90.0F, 0.0F},
        {22, "factory_shed", static_cast<std::uint8_t>(BuildingDensityMask::High), industrial, 0.0F, 30.0F, 26.0F, 12.0F, 22, 12, 0.0F, 0.0F, 150.0F, 0.0F},
        {23, "logistics_facility", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), industrial, 0.0F, 36.0F, 30.0F, 10.0F, 23, 12, 0.0F, 0.0F, 240.0F, 0.0F},
        {30, "mixed_shop_house", static_cast<std::uint8_t>(BuildingDensityMask::Low) | static_cast<std::uint8_t>(BuildingDensityMask::Medium), mixed, 0.0F, 12.0F, 14.0F, 10.0F, 30, 12, 24.0F, 18.0F, 0.0F, 0.0F},
        {31, "mixed_midrise", static_cast<std::uint8_t>(BuildingDensityMask::Medium) | static_cast<std::uint8_t>(BuildingDensityMask::High), mixed, 0.0F, 18.0F, 18.0F, 18.0F, 31, 12, 52.0F, 48.0F, 0.0F, 0.0F},
        {32, "mixed_podium_tower", static_cast<std::uint8_t>(BuildingDensityMask::High), mixed, 0.0F, 24.0F, 24.0F, 32.0F, 32, 12, 110.0F, 100.0F, 0.0F, 0.0F},
        {33, "civic_market_hall", static_cast<std::uint8_t>(BuildingDensityMask::Medium), mixed, 0.0F, 28.0F, 20.0F, 12.0F, 33, 12, 48.0F, 120.0F, 0.0F, 30.0F},
    };
    for (auto& asset : catalog.archetypes_) {
        asset.floor_height = asset.height >= 30.0F ? 3.2F : asset.height <= 8.0F ? 3.8F : 3.0F;
        asset.material_variant_count = asset.id >= 20U ? 4U : 3U;
        // These fields are consumed by the shared fallback mesh atlas. Keep the
        // catalog explicit: broad id-range defaults previously made shops look
        // like offices and silently discarded several advertised attachments.
        switch (asset.id) {
        case 1U:
            asset.shape = BuildingShapeFamily::PitchedHouse;
            asset.roof = BuildingRoofFamily::Pitched;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc | AttachmentChimney;
            break;
        case 2U:
            asset.shape = BuildingShapeFamily::Rectangle;
            asset.roof = BuildingRoofFamily::Tile;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc;
            break;
        case 3U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc | AttachmentBalcony;
            break;
        case 4U:
            asset.shape = BuildingShapeFamily::TwinBlock;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc | AttachmentBalcony | AttachmentAntenna;
            break;
        case 5U:
            asset.shape = BuildingShapeFamily::PitchedHouse;
            asset.roof = BuildingRoofFamily::Pitched;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentChimney | AttachmentSolar;
            break;
        case 6U:
            asset.shape = BuildingShapeFamily::Stepped;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc | AttachmentBalcony;
            break;
        case 7U:
            asset.shape = BuildingShapeFamily::PodiumTower;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentHvac | AttachmentAntenna | AttachmentBalcony;
            break;
        case 10U:
            asset.shape = BuildingShapeFamily::Rectangle;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Storefront;
            asset.attachment_mask = AttachmentAwning | AttachmentSign;
            break;
        case 11U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::OfficeGrid;
            asset.attachment_mask = AttachmentHvac | AttachmentSign;
            break;
        case 12U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Storefront;
            asset.attachment_mask = AttachmentHvac | AttachmentAwning | AttachmentSign;
            break;
        case 13U:
            asset.shape = BuildingShapeFamily::PodiumTower;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::OfficeGrid;
            asset.attachment_mask = AttachmentHvac | AttachmentAntenna | AttachmentSign;
            break;
        case 14U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Tile;
            asset.facade = BuildingFacadeFamily::Storefront;
            asset.attachment_mask = AttachmentAc | AttachmentAwning | AttachmentSign;
            break;
        case 20U:
            asset.shape = BuildingShapeFamily::Rectangle;
            asset.roof = BuildingRoofFamily::Industrial;
            asset.facade = BuildingFacadeFamily::IndustrialSparse;
            asset.attachment_mask = AttachmentHvac | AttachmentChimney;
            break;
        case 21U:
            asset.shape = BuildingShapeFamily::ShallowWarehouse;
            asset.roof = BuildingRoofFamily::Industrial;
            asset.facade = BuildingFacadeFamily::IndustrialSparse;
            asset.attachment_mask = AttachmentHvac | AttachmentTank;
            break;
        case 22U:
            asset.shape = BuildingShapeFamily::TwinBlock;
            asset.roof = BuildingRoofFamily::Industrial;
            asset.facade = BuildingFacadeFamily::IndustrialSparse;
            asset.attachment_mask = AttachmentHvac | AttachmentTank | AttachmentChimney;
            break;
        case 23U:
            asset.shape = BuildingShapeFamily::ShallowWarehouse;
            asset.roof = BuildingRoofFamily::Industrial;
            asset.facade = BuildingFacadeFamily::IndustrialSparse;
            asset.attachment_mask = AttachmentHvac | AttachmentTank | AttachmentSolar;
            break;
        case 30U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Tile;
            asset.facade = BuildingFacadeFamily::MixedUse;
            asset.attachment_mask = AttachmentAc | AttachmentAwning | AttachmentSign;
            break;
        case 31U:
            asset.shape = BuildingShapeFamily::Stepped;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::MixedUse;
            asset.attachment_mask = AttachmentHvac | AttachmentAwning | AttachmentSign | AttachmentBalcony;
            break;
        case 32U:
            asset.shape = BuildingShapeFamily::PodiumTower;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::MixedUse;
            asset.attachment_mask = AttachmentHvac | AttachmentAntenna | AttachmentSign | AttachmentBalcony;
            break;
        case 33U:
            asset.shape = BuildingShapeFamily::ShallowWarehouse;
            asset.roof = BuildingRoofFamily::Industrial;
            asset.facade = BuildingFacadeFamily::MixedUse;
            asset.attachment_mask = AttachmentHvac | AttachmentAwning | AttachmentSign | AttachmentSolar;
            break;
        case 40U:
            asset.shape = BuildingShapeFamily::LShape;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::OfficeGrid;
            asset.attachment_mask = AttachmentHvac | AttachmentSign;
            break;
        case 41U:
            asset.shape = BuildingShapeFamily::Stepped;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::OfficeGrid;
            asset.attachment_mask = AttachmentHvac | AttachmentSolar;
            break;
        case 42U:
            asset.shape = BuildingShapeFamily::PodiumTower;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::OfficeGrid;
            asset.attachment_mask = AttachmentHvac | AttachmentAntenna | AttachmentSolar;
            break;
        default:
            asset.shape = BuildingShapeFamily::Rectangle;
            asset.roof = BuildingRoofFamily::Flat;
            asset.facade = BuildingFacadeFamily::Residential;
            asset.attachment_mask = AttachmentAc;
            break;
        }
    }
    return catalog;
}

GeneralizedLandUseVisualProjection::GeneralizedLandUseVisualProjection(
    const world::ChunkWorld& world,
    const land_use::GeneralizedLandUseSystem& land_use,
    GeneralizedVisualProjectionConfig config,
    BuildingAssetCatalog assets)
    : GeneralizedLandUseVisualProjection(world, land_use, config, std::move(assets), nullptr) {}

GeneralizedLandUseVisualProjection::GeneralizedLandUseVisualProjection(
    const world::ChunkWorld& world,
    const land_use::GeneralizedLandUseSystem& land_use,
    GeneralizedVisualProjectionConfig config,
    BuildingAssetCatalog assets,
    const building::BuildingDevelopmentSystem* development)
    : world_(world), land_use_(land_use), config_(config), assets_(std::move(assets)), development_(development), pages_(world.chunks().size()), lots_(world.chunks().size()) {
    if (!assets_.validate()) throw std::invalid_argument("invalid generalized building asset catalog");
    if (config_.chunk_world_size <= 0.0 || config_.maximum_lots_per_page == 0U || config_.maximum_buildings_per_page == 0U ||
        config_.lots.minimum_frontage <= 0.0 || config_.lots.maximum_frontage < config_.lots.minimum_frontage || config_.lots.lot_depth <= 0.0) {
        throw std::invalid_argument("invalid generalized visual projection configuration");
    }
    for (std::size_t index = 0; index < pages_.size(); ++index) {
        pages_[index].chunk_index = static_cast<std::uint32_t>(index);
        pages_[index].coord = world_.chunks()[index].coord();
        pages_[index].minimum_x = static_cast<double>(pages_[index].coord.x) * config_.chunk_world_size;
        pages_[index].minimum_z = static_cast<double>(pages_[index].coord.y) * config_.chunk_world_size;
        pages_[index].maximum_x = pages_[index].minimum_x + config_.chunk_world_size;
        pages_[index].maximum_z = pages_[index].minimum_z + config_.chunk_world_size;
    }
}

void GeneralizedLandUseVisualProjection::set_road_source(const transport::RoadNetworkSource* roads) noexcept {
    roads_ = roads;
    for (auto& page : pages_) page.input_hash = 0;
}

void GeneralizedLandUseVisualProjection::set_terrain(const terrain::TerrainHeightfield* terrain) noexcept {
    terrain_ = terrain;
    for (auto& page : pages_) page.input_hash = 0;
}

std::uint64_t GeneralizedLandUseVisualProjection::input_hash(std::size_t chunk_index) const noexcept {
    if (chunk_index >= pages_.size() || chunk_index >= land_use_.chunks().size()) return 0;
    const auto& state = land_use_.chunks()[chunk_index];
    std::uint64_t hash = mix(config_.seed, coord_hash(pages_[chunk_index].coord));
    hash = mix(hash, config_.asset_version);
    for (const auto value : state.existing.shares) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    for (const auto value : state.capacity) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    if (development_ != nullptr) hash = mix(hash, development_->state_hash());
    hash = mix(hash, placement_hash(chunk_index));
    hash = mix(hash, local_terrain_hash(terrain_, pages_[chunk_index].minimum_x, pages_[chunk_index].minimum_z,
        pages_[chunk_index].maximum_x, pages_[chunk_index].maximum_z));
    return hash;
}

std::uint64_t GeneralizedLandUseVisualProjection::placement_hash(std::size_t chunk_index) const noexcept {
    if (chunk_index >= pages_.size()) return 0;
    std::uint64_t hash = mix(config_.lots.seed, coord_hash(pages_[chunk_index].coord));
    if (roads_ == nullptr) return hash;
    const auto minimum = transport::RoadWorldPosition{pages_[chunk_index].minimum_x - config_.lots.road_width,
        pages_[chunk_index].minimum_z - config_.lots.road_width};
    const auto maximum = transport::RoadWorldPosition{pages_[chunk_index].maximum_x + config_.lots.road_width,
        pages_[chunk_index].maximum_z + config_.lots.road_width};
    auto ids = roads_->segments_in_bounds(minimum, maximum);
    const auto has_endpoint_only_segments = std::any_of(roads_->segments().begin(), roads_->segments().end(),
        [](const auto& segment) { return segment.geometry.empty(); });
    if (ids.empty() || has_endpoint_only_segments) for (const auto& segment : roads_->segments()) ids.push_back(segment.id);
    std::sort(ids.begin(), ids.end());
    for (const auto id : ids) {
        const auto* segment = roads_->find_segment(id);
        if (segment == nullptr) continue;
        hash = mix(hash, id);
        hash = mix(hash, static_cast<std::uint8_t>(segment->grade));
        for (const auto point : segment->geometry) {
            hash = mix(hash, std::bit_cast<std::uint64_t>(point.x));
            hash = mix(hash, std::bit_cast<std::uint64_t>(point.y));
        }
        if (segment->geometry.empty()) {
            if (const auto* from = roads_->find_node(segment->from_node)) {
                hash = mix(hash, std::bit_cast<std::uint64_t>(from->position.x));
                hash = mix(hash, std::bit_cast<std::uint64_t>(from->position.y));
            }
            if (const auto* to = roads_->find_node(segment->to_node)) {
                hash = mix(hash, std::bit_cast<std::uint64_t>(to->position.x));
                hash = mix(hash, std::bit_cast<std::uint64_t>(to->position.y));
            }
        }
    }
    return hash;
}

void GeneralizedLandUseVisualProjection::generate_lots(std::size_t chunk_index, std::vector<VisualLot>& output,
    std::uint64_t& rejected_intersection, std::uint64_t& rejected_grade_separated) const {
    output.clear();
    if (chunk_index >= pages_.size()) return;
    const auto& page = pages_[chunk_index];
    if (roads_ == nullptr) {
        const auto side = static_cast<std::uint32_t>(std::sqrt(static_cast<double>(config_.maximum_lots_per_page)));
        const auto spacing = config_.chunk_world_size / static_cast<double>(std::max(1U, side));
        for (std::uint32_t index = 0; index < side * side && output.size() < config_.maximum_lots_per_page; ++index) {
            const auto x = page.minimum_x + (static_cast<double>(index % side) + 0.5) * spacing;
            const auto z = page.minimum_z + (static_cast<double>(index / side) + 0.5) * spacing;
            output.push_back({mix(config_.lots.seed, coord_hash(page.coord) ^ index), static_cast<std::uint32_t>(chunk_index), index, 0,
                0.0, spacing, spacing, config_.lots.lot_depth, config_.lots.residential_setback, 0.0, x, z,
                static_cast<std::uint8_t>(BuildingUse::Residential), splitmix64(config_.lots.seed ^ index)});
        }
        return;
    }
    const auto minimum = transport::RoadWorldPosition{page.minimum_x - config_.lots.road_width, page.minimum_z - config_.lots.road_width};
    const auto maximum = transport::RoadWorldPosition{page.maximum_x + config_.lots.road_width, page.maximum_z + config_.lots.road_width};
    auto ids = roads_->segments_in_bounds(minimum, maximum);
    const auto has_endpoint_only_segments = std::any_of(roads_->segments().begin(), roads_->segments().end(),
        [](const auto& segment) { return segment.geometry.empty(); });
    if (ids.empty() || has_endpoint_only_segments) for (const auto& segment : roads_->segments()) ids.push_back(segment.id);
    std::sort(ids.begin(), ids.end());
    std::unordered_set<transport::RoadSourceNodeId> nodes;
    for (const auto node : roads_->nodes_in_bounds(minimum, maximum)) nodes.insert(node);
    for (const auto road_id : ids) {
        const auto* road = roads_->find_segment(road_id);
        if (road == nullptr || road->grade == transport::RoadGrade::GradeSeparated) {
            if (road != nullptr && road->grade == transport::RoadGrade::GradeSeparated) ++rejected_grade_separated;
            continue;
        }
        std::vector<transport::RoadGeometryPoint> geometry = road->geometry;
        if (geometry.empty()) {
            const auto* from = roads_->find_node(road->from_node);
            const auto* to = roads_->find_node(road->to_node);
            if (from == nullptr || to == nullptr) continue;
            geometry = {{from->position.x, from->position.y}, {to->position.x, to->position.y}};
        }
        for (std::size_t point = 0; point + 1U < geometry.size() && output.size() < config_.maximum_lots_per_page; ++point) {
            const auto& first = geometry[point];
            const auto& second = geometry[point + 1U];
            const auto dx = second.x - first.x;
            const auto dz = second.y - first.y;
            const auto length = std::hypot(dx, dz);
            if (length < 1.0e-6) continue;
            const auto count = static_cast<std::uint32_t>(std::floor(length / config_.lots.maximum_frontage));
            const auto actual_count = std::max(1U, count);
            const auto width = std::clamp(length / static_cast<double>(actual_count), config_.lots.minimum_frontage, config_.lots.maximum_frontage);
            for (std::uint32_t interval = 0; interval < actual_count && output.size() < config_.maximum_lots_per_page; ++interval) {
                for (std::uint32_t side = 0; side < 2U && output.size() < config_.maximum_lots_per_page; ++side) {
                    const auto t = (static_cast<double>(interval) + 0.5) / static_cast<double>(actual_count);
                    const auto x = first.x + dx * t;
                    const auto z = first.y + dz * t;
                    bool near_intersection = false;
                    for (const auto node : nodes) {
                        const auto* road_node = roads_->find_node(node);
                        if (road_node != nullptr && std::hypot(road_node->position.x - x, road_node->position.y - z) < config_.lots.intersection_exclusion_radius) {
                            near_intersection = true;
                            break;
                        }
                    }
                    if (near_intersection) { ++rejected_intersection; continue; }
                    const auto side_sign = side == 0U ? 1.0 : -1.0;
                    const auto normal_x = -dz / length * side_sign;
                    const auto normal_z = dx / length * side_sign;
                    const auto offset = config_.lots.road_width * 0.5 + config_.lots.residential_setback + config_.lots.lot_depth * 0.5;
                    const auto center_x = x + normal_x * offset;
                    const auto center_z = z + normal_z * offset;
                    if (center_x < page.minimum_x || center_x > page.maximum_x || center_z < page.minimum_z || center_z > page.maximum_z) continue;
                    const auto stable_seed = splitmix64(config_.lots.seed ^ road_id ^ (static_cast<std::uint64_t>(point) << 32U) ^
                        (static_cast<std::uint64_t>(interval * 2U + side)));
                    output.push_back({mix(config_.lots.seed, stable_seed), static_cast<std::uint32_t>(chunk_index), interval * 2U + side,
                        road_id, t * length - width * 0.5, t * length + width * 0.5, width, config_.lots.lot_depth,
                        config_.lots.residential_setback,
                        std::atan2(dz, dx) + (side == 0U ? pi : 0.0), center_x, center_z,
                        static_cast<std::uint8_t>(BuildingUseMask::Any), stable_seed});
                }
            }
        }
    }
}

bool GeneralizedLandUseVisualProjection::project_chunk(std::size_t chunk_index) {
    if (!config_.enabled || chunk_index >= pages_.size() || chunk_index >= land_use_.chunks().size()) return false;
    auto& page = pages_[chunk_index];
    const auto current_input_hash = input_hash(chunk_index);
    if (page.resident && page.input_hash == current_input_hash) return false;
    const auto old_placement_hash = page.placement_hash;
    const auto new_placement_hash = placement_hash(chunk_index);
    std::unordered_map<std::uint32_t, BuildingInstance> old_by_slot;
    if (old_placement_hash == new_placement_hash) for (const auto& instance : page.instances) old_by_slot.emplace(instance.candidate_index, instance);
    std::uint64_t rejected_intersection = 0;
    std::uint64_t rejected_grade = 0;
    generate_lots(chunk_index, lots_[chunk_index], rejected_intersection, rejected_grade);
    const auto& land_state = land_use_.chunks()[chunk_index];
    page.resident = true;
    page.input_hash = current_input_hash;
    page.placement_hash = new_placement_hash;
    page.target_capacity = static_cast<std::uint64_t>(std::llround(land_state.capacity[static_cast<std::size_t>(land_use::LandUseComponent::Residential)]));
    page.target_use_capacity = {};
    for (std::size_t component = 0; component < land_use::LandUseComponentCount; ++component) {
        page.target_use_capacity[component] = land_state.capacity[component];
    }
    page.instances.clear();
    page.visual_capacity = 0;
    page.visual_use_capacity = {};
    page.rejected_intersection = rejected_intersection;
    page.rejected_grade_separated = rejected_grade;
    page.rejected_slope = 0;
    page.rejected_overlap = 0;
    std::vector<Aabb> footprints;
    const auto density = density_mask(world_.chunks()[chunk_index].coord().x % 3 == 0 ? land_use::DensityClass::High :
        world_.chunks()[chunk_index].coord().x % 2 == 0 ? land_use::DensityClass::Medium : land_use::DensityClass::Low);
    const auto shares = land_state.existing.shares;
    std::array<const building::BuildingRecord*, building::BuildingUseCount> records{};
    if (development_ != nullptr) {
        for (const auto& record : development_->buildings()) {
            if (record.chunk_index != chunk_index) continue;
            const auto use = static_cast<std::size_t>(record.use);
            if (use < records.size()) records[use] = &record;
        }
    }
    double chunk_value = 0.5;
    if (const auto* land_value = land_use_.land_value_system(); land_value != nullptr && chunk_index < land_value->chunks().size()) {
        chunk_value = land_value->chunks()[chunk_index].general_value;
    }
    for (const auto& lot : lots_[chunk_index]) {
        if (page.instances.size() >= config_.maximum_buildings_per_page) break;
        const auto lot_seed = splitmix64(config_.seed ^ lot.stable_seed);
        land_use::LandUseComponent component = land_use::LandUseComponent::Residential;
        const auto mixed_eligible = shares[0] >= 0.10 && shares[1] >= 0.10;
        const auto use_mixed = mixed_eligible && (lot_seed % 4U == 0U);
        if (!use_mixed) {
            const auto sample = static_cast<double>((lot_seed >> 16U) & 0xFFFFU) / 65535.0 * std::max(0.0001, shares[0] + shares[1] + shares[2] + shares[4]);
            if (sample >= shares[0] + shares[1] + shares[2]) component = land_use::LandUseComponent::Office;
            else if (sample >= shares[0] + shares[1]) component = land_use::LandUseComponent::Industrial;
            else if (sample >= shares[0]) component = land_use::LandUseComponent::Commercial;
        }
        const auto requested_mask = use_mixed ? static_cast<std::uint8_t>(BuildingUse::Mixed) : use_bit(component);
        if ((lot.allowed_use_mask & requested_mask) == 0U) continue;
        const auto record_index = use_mixed ? static_cast<std::size_t>(building::BuildingUse::Mixed) :
            (component == land_use::LandUseComponent::Residential ? static_cast<std::size_t>(building::BuildingUse::Residential) :
             component == land_use::LandUseComponent::Commercial ? static_cast<std::size_t>(building::BuildingUse::Commercial) :
             component == land_use::LandUseComponent::Industrial ? static_cast<std::size_t>(building::BuildingUse::Industrial) :
             component == land_use::LandUseComponent::Office ? static_cast<std::size_t>(building::BuildingUse::Office) :
             static_cast<std::size_t>(building::BuildingUse::Residential));
        const auto* record = record_index < records.size() ? records[record_index] : nullptr;
        const auto value_class = visual_class(chunk_value);
        const auto condition = record != nullptr ? std::clamp(record->condition, 0.0, 1.0) : std::clamp(land_state.suitability, 0.0, 1.0);
        const auto condition_class = visual_class(condition);
        const auto current_tick = development_ != nullptr ? development_->metrics().tick : land_state.development_update_count * 32U;
        const auto age_signal = record != nullptr && current_tick >= record->creation_tick ?
            std::min(1.0, static_cast<double>(current_tick - record->creation_tick) / 2048.0) : std::clamp(1.0 - land_state.developed_fraction, 0.0, 1.0);
        const auto age_class = visual_class(age_signal);
        std::vector<const BuildingArchetype*> candidates;
        for (const auto& asset : assets_.archetypes()) if ((asset.usage_mask & requested_mask) != 0U && (asset.density_mask & density) != 0U &&
            static_cast<double>(asset.footprint_width) + config_.minimum_spacing <= lot.frontage_width &&
            static_cast<double>(asset.footprint_depth) + config_.minimum_spacing <= lot.depth) candidates.push_back(&asset);
        if (candidates.empty()) { ++page.rejected_overlap; continue; }
        auto candidate_index = static_cast<std::size_t>(lot_seed % candidates.size());
        if (value_class >= 3U && candidates.size() > 1U) candidate_index = (candidate_index + candidates.size() - 1U) % candidates.size();
        const auto* asset = candidates[candidate_index];
        const auto aabb = Aabb{lot.center_x, lot.center_z, static_cast<double>(asset->footprint_width) * 0.5,
            static_cast<double>(asset->footprint_depth) * 0.5};
        bool overlap = false;
        for (const auto& prior : footprints) if (std::abs(aabb.x - prior.x) < aabb.half_width + prior.half_width + config_.minimum_spacing &&
            std::abs(aabb.z - prior.z) < aabb.half_depth + prior.half_depth + config_.minimum_spacing) { overlap = true; break; }
        if (overlap) { ++page.rejected_overlap; continue; }
        if (terrain_ != nullptr) {
            const auto gradient = terrain_->sample_gradient(lot.center_x, lot.center_z);
            if (gradient && std::hypot(gradient.dx, gradient.dz) > config_.lots.maximum_slope) { ++page.rejected_slope; continue; }
        }
        const auto old = old_by_slot.find(lot.interval_index);
        const auto x = old != old_by_slot.end() ? old->second.position_x : static_cast<float>(lot.center_x);
        const auto z = old != old_by_slot.end() ? old->second.position_z : static_cast<float>(lot.center_z);
        const auto variation_seed = splitmix64(lot_seed ^ (static_cast<std::uint64_t>(asset->id) << 24U));
        const auto rotation = old != old_by_slot.end() ? old->second.rotation : static_cast<float>(lot.orientation +
            (static_cast<double>(variation_seed & 0xFFU) / 255.0 - 0.5) * 0.10);
        const auto scale = static_cast<float>(0.94 + static_cast<double>((variation_seed >> 32U) & 0xFFU) / 255.0 * 0.12);
        const auto grounding = sample_building_grounding(terrain_, x, z, rotation,
            static_cast<double>(asset->footprint_width) * scale,
            static_cast<double>(asset->footprint_depth) * scale);
        if (!grounding.valid || grounding.footprint_slope > config_.lots.maximum_slope) {
            ++page.rejected_slope;
            continue;
        }
        // The projection owns no camera-distance input. Density is an asset
        // eligibility constraint, not a substitute for distance LOD; retain
        // close facade/roof details until the renderer can choose by camera.
        constexpr auto desired_lod = static_cast<std::uint8_t>(BuildingVisualLod::Near);
        const auto lod = select_lod(*asset, desired_lod);
        const auto residential_capacity = capacity_for(*asset, land_use::LandUseComponent::Residential);
        const auto commercial_capacity = capacity_for(*asset, land_use::LandUseComponent::Commercial);
        const auto industrial_capacity = capacity_for(*asset, land_use::LandUseComponent::Industrial);
        const auto civic_capacity = capacity_for(*asset, land_use::LandUseComponent::Civic);
        BuildingInstance instance{mix(config_.seed, lot.stable_id), lot_seed, static_cast<std::uint32_t>(chunk_index), lot.interval_index,
            asset->id, static_cast<std::uint16_t>(1U | (use_mixed ? 2U : 0U)), lod, value_class, age_class, condition_class,
            static_cast<std::uint8_t>(variation_seed % std::max<std::uint8_t>(1U, asset->material_variant_count)),
            static_cast<std::uint8_t>((variation_seed >> 8U) & 0x03U), static_cast<std::uint8_t>((variation_seed >> 16U) & 0x03U),
            static_cast<std::uint8_t>((variation_seed >> 24U) & 0x03U), x, grounding.placement_height, z, rotation, scale,
            residential_capacity, commercial_capacity, industrial_capacity, civic_capacity};
        instance.foundation_depth = grounding.foundation_depth;
        page.instances.push_back(instance);
        footprints.push_back(aabb);
        page.visual_use_capacity[0] += residential_capacity;
        page.visual_use_capacity[1] += commercial_capacity;
        page.visual_use_capacity[2] += industrial_capacity;
        page.visual_use_capacity[3] += civic_capacity;
    }
    page.visual_capacity = static_cast<std::uint64_t>(std::llround(page.visual_use_capacity[0]));
    page.projection_hash = projection_hash(page);
    return true;
}

void GeneralizedLandUseVisualProjection::project_all() { for (std::size_t index = 0; index < pages_.size(); ++index) project_chunk(index); }

bool GeneralizedLandUseVisualProjection::mark_chunk_dirty(std::size_t chunk_index) noexcept {
    if (chunk_index >= pages_.size()) return false;
    pages_[chunk_index].input_hash = 0;
    return true;
}

bool GeneralizedLandUseVisualProjection::evict_chunk(std::size_t chunk_index) noexcept {
    if (chunk_index >= pages_.size() || !pages_[chunk_index].resident) return false;
    pages_[chunk_index].instances.clear();
    lots_[chunk_index].clear();
    pages_[chunk_index].resident = false;
    return true;
}

bool GeneralizedLandUseVisualProjection::reload_chunk(std::size_t chunk_index) {
    if (chunk_index >= pages_.size()) return false;
    pages_[chunk_index].input_hash = 0;
    return project_chunk(chunk_index);
}

void GeneralizedLandUseVisualProjection::synchronize() {
    for (std::size_t index = 0; index < pages_.size(); ++index) if (pages_[index].resident && pages_[index].input_hash != input_hash(index)) project_chunk(index);
}

const BuildingVisualPage* GeneralizedLandUseVisualProjection::page(std::size_t chunk_index) const noexcept {
    return chunk_index < pages_.size() ? &pages_[chunk_index] : nullptr;
}

std::span<const VisualLot> GeneralizedLandUseVisualProjection::lots(std::size_t chunk_index) const noexcept {
    return chunk_index < lots_.size() ? std::span<const VisualLot>(lots_[chunk_index]) : std::span<const VisualLot>{};
}

std::uint64_t GeneralizedLandUseVisualProjection::projection_hash(const BuildingVisualPage& page) const noexcept {
    std::uint64_t hash = mix(config_.seed, coord_hash(page.coord));
    for (const auto& instance : page.instances) {
        hash = mix(hash, instance.stable_id);
        hash = mix(hash, instance.asset_id);
        hash = mix(hash, instance.candidate_index);
        hash = mix(hash, instance.lod); hash = mix(hash, instance.value_class); hash = mix(hash, instance.age_class);
        hash = mix(hash, instance.condition_class); hash = mix(hash, instance.material_variant); hash = mix(hash, instance.roof_variant);
        hash = mix(hash, instance.window_variant); hash = mix(hash, instance.prop_variant);
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.position_x));
        hash = mix(hash, std::bit_cast<std::uint32_t>(instance.position_z));
    }
    return hash;
}

GeneralizedVisualProjectionMetrics GeneralizedLandUseVisualProjection::metrics() const {
    GeneralizedVisualProjectionMetrics result{};
    for (const auto& page : pages_) {
        for (std::size_t component = 0; component < land_use::LandUseComponentCount; ++component) {
            result.target_capacity[component] += static_cast<std::uint64_t>(std::llround(page.target_use_capacity[component]));
            result.visual_capacity[component] += static_cast<std::uint64_t>(std::llround(page.visual_use_capacity[component]));
        }
        result.lots += lots_[page.chunk_index].size();
        result.building_instances += page.instances.size();
        result.cpu_instance_bytes += page.instances.capacity() * sizeof(BuildingInstance);
        result.lot_bytes += lots_[page.chunk_index].capacity() * sizeof(VisualLot);
        result.rejected_slope += page.rejected_slope;
        result.rejected_overlap += page.rejected_overlap;
        result.rejected_intersection += page.rejected_intersection;
        result.rejected_grade_separated += page.rejected_grade_separated;
    }
    result.gpu_instance_bytes = result.building_instances * sizeof(BuildingGpuInstance);
    result.draw_count = resident_page_count() * assets_.archetypes().size();
    return result;
}

std::uint64_t GeneralizedLandUseVisualProjection::state_hash() const noexcept {
    std::uint64_t hash = mix(config_.seed, assets_.state_hash());
    for (const auto& page : pages_) hash = mix(hash, page.projection_hash);
    for (const auto& lot_page : lots_) for (const auto& lot : lot_page) hash = mix(hash, lot.stable_id);
    return hash;
}

std::size_t GeneralizedLandUseVisualProjection::resident_page_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(pages_.begin(), pages_.end(), [](const auto& page) { return page.resident; }));
}

} // namespace metroplex::graphics
