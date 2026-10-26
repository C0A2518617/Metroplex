#include "engine/terrain/terrain_world_preview.h"

#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/natural_terrain.h"
#include "engine/terrain/japan_playable_dem.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace metroplex::terrain {
namespace {

constexpr std::string_view preview_alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

struct PreviewSample {
    double height = 0.0;
    bool water = false;
    bool authored = false;
    TerrainLandCover land_cover = TerrainLandCover::OpenLand;
};

std::uint8_t preview_cover(const PreviewSample& sample, double slope,
    double normalized_height) noexcept {
    if (sample.water) return 0U;
    if (sample.authored) {
        switch (sample.land_cover) {
        case TerrainLandCover::Wetland: return 1U;
        case TerrainLandCover::OpenLand: return 2U;
        case TerrainLandCover::Grassland: return 3U;
        case TerrainLandCover::RiparianForest: return 4U;
        case TerrainLandCover::Forest: return 5U;
        case TerrainLandCover::SparseForest: return 6U;
        case TerrainLandCover::Rock: return 7U;
        case TerrainLandCover::Water: return 0U;
        }
    }
    if (slope > 0.30 || normalized_height > 0.86) return 7U;
    if (slope > 0.15 || normalized_height > 0.70) return 6U;
    return normalized_height < 0.30 ? 2U : 3U;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

} // namespace

TerrainWorldPreview build_terrain_world_preview(const TerrainConfig& config,
    std::uint32_t width, std::uint32_t height) {
    if (terrain_fixture_is_japan(config.fixture) || config.fixture == TerrainFixture::Natural) height = width;
    if (width < 16U || height < 9U || width > 128U || height > 128U) {
        throw std::invalid_argument("terrain world preview dimensions are outside the supported range");
    }
    const bool blueprint_enabled = terrain_generator_is_blueprint(config.generator_version) && config.fixture == TerrainFixture::RiverValley;
    std::optional<TerrainBlueprint> blueprint;
    if (blueprint_enabled) {
        TerrainBlueprintConfig blueprint_config{};
        blueprint_config.seed = config.seed;
        blueprint_config.preset = config.blueprint_preset;
        blueprint_config.blueprint_version = config.generator_version >= terrain_generator_expansive_blueprint_version ? 6U :
            config.generator_version >= terrain_generator_erosion_blueprint_version ? 5U :
            config.generator_version == terrain_generator_confluence_blueprint_version ? 4U :
            config.generator_version == terrain_generator_alpine_blueprint_version ? 3U :
            config.generator_version == terrain_generator_landform_blueprint_version ? 2U : 1U;
        blueprint = TerrainBlueprint::generate(blueprint_config);
    }

    const auto natural = config.fixture == TerrainFixture::Natural ? shared_natural_terrain(config.seed) : nullptr;
    TerrainWorldPreview result{};
    result.width = width;
    result.height = height;
    result.world_width = config.fixture == TerrainFixture::Japan ? 48'000.0 :
        config.fixture == TerrainFixture::JapanFull ? 2'250'000.0 :
        (blueprint_enabled || natural) ? 49'152.0 : 32'768.0;
    result.world_height = (terrain_fixture_is_japan(config.fixture) || natural) ? result.world_width :
        result.world_width * static_cast<double>(height) /
            static_cast<double>(width);
    const double minimum_x = result.world_width * -0.5 - (natural ? natural->stats().start_offset_x : 0.0);
    const double minimum_z = result.world_height * -0.5 - (natural ? natural->stats().start_offset_z : 0.0);
    const double spacing_x = result.world_width / static_cast<double>(width - 1U);
    const double spacing_z = result.world_height / static_cast<double>(height - 1U);
    if (natural) {
        result.start_u = -minimum_x / result.world_width;
        result.start_v = -minimum_z / result.world_height;
    } else if (blueprint) {
        result.start_u = std::clamp(
            (blueprint->start_site().center.x - minimum_x) / result.world_width, 0.0, 1.0);
        result.start_v = std::clamp(
            (blueprint->start_site().center.z - minimum_z) / result.world_height, 0.0, 1.0);
    } else if (terrain_fixture_is_japan(config.fixture)) {
        const bool full = config.fixture == TerrainFixture::JapanFull;
        result.start_u = ((full ? japan_full_world_x(139.76) :
            japan_playable_world_x(139.76)) - minimum_x) / result.world_width;
        result.start_v = (result.world_height * 0.5 -
            (full ? japan_full_world_z(35.68) : japan_playable_world_z(35.68))) /
            result.world_height;
    }

    const auto sample_at = [&](double world_x, double world_z) {
        PreviewSample sample{};
        if (natural) {
            const auto authored = natural->sample(world_x, world_z);
            sample = {authored.height, authored.is_water, true, authored.land_cover};
        } else if (terrain_fixture_is_japan(config.fixture)) {
            const bool full = config.fixture == TerrainFixture::JapanFull;
            sample.height = full ? japan_full_height(world_x, world_z) :
                japan_playable_height(world_x, world_z);
            sample.water = full ? japan_full_water(world_x, world_z) :
                japan_playable_water(world_x, world_z);
            sample.authored = true;
            sample.land_cover = sample.water ? TerrainLandCover::Water :
                sample.height > (full ? 1'800.0 : 55.0) ? TerrainLandCover::Rock :
                sample.height > (full ? 650.0 : 22.0) ? TerrainLandCover::Forest :
                sample.height > (full ? 120.0 : 8.0) ? TerrainLandCover::Grassland :
                TerrainLandCover::OpenLand;
        } else if (blueprint) {
            const auto authored = blueprint->sample_preview(world_x, world_z);
            sample.height = authored.design_height;
            // The physical V4 channel can be narrower than one 48x27 preview
            // cell. Preserve the real generated height, but widen the main
            // river as a cartographic symbol so a valid seed never appears to
            // have no river in the New World screen.
            const double river_symbol_half_width = std::hypot(spacing_x, spacing_z) * 0.52;
            sample.water = authored.water ||
                std::abs(authored.signed_river_distance) <= river_symbol_half_width;
            sample.authored = true;
            sample.land_cover = authored.land_cover;
        } else {
            sample.height = static_cast<double>(overview_height(config, world_x, world_z));
            sample.water = config.fixture != TerrainFixture::Flat &&
                sample.height <= config.water_level + 0.25;
        }
        return sample;
    };

    const std::size_t cell_count = static_cast<std::size_t>(width) * height;
    std::vector<PreviewSample> samples;
    samples.reserve(cell_count);
    result.minimum_height = std::numeric_limits<double>::infinity();
    result.maximum_height = -std::numeric_limits<double>::infinity();
    for (std::uint32_t z = 0U; z < height; ++z) {
        for (std::uint32_t x = 0U; x < width; ++x) {
            const double world_z = terrain_fixture_is_japan(config.fixture) ?
                result.world_height * 0.5 - static_cast<double>(z) * spacing_z :
                minimum_z + static_cast<double>(z) * spacing_z;
            auto sample = sample_at(minimum_x + static_cast<double>(x) * spacing_x,
                world_z);
            result.minimum_height = std::min(result.minimum_height, sample.height);
            result.maximum_height = std::max(result.maximum_height, sample.height);
            samples.push_back(sample);
        }
    }
    result.relief = result.maximum_height - result.minimum_height;
    result.encoded_cells.reserve(cell_count);
    std::size_t water_cells = 0U;
    std::size_t buildable_cells = 0U;
    std::size_t challenging_cells = 0U;
    std::size_t steep_cells = 0U;
    constexpr double gradient_probe = 96.0;
    for (std::uint32_t z = 0U; z < height; ++z) {
        const double world_z = terrain_fixture_is_japan(config.fixture) ?
            result.world_height * 0.5 - static_cast<double>(z) * spacing_z :
            minimum_z + static_cast<double>(z) * spacing_z;
        for (std::uint32_t x = 0U; x < width; ++x) {
            const double world_x = minimum_x + static_cast<double>(x) * spacing_x;
            const auto& sample = samples[static_cast<std::size_t>(z) * width + x];
            const double dx = (sample_at(world_x + gradient_probe, world_z).height -
                sample_at(world_x - gradient_probe, world_z).height) / (gradient_probe * 2.0);
            const double dz = (sample_at(world_x, world_z + gradient_probe).height -
                sample_at(world_x, world_z - gradient_probe).height) / (gradient_probe * 2.0);
            const double slope = std::hypot(dx, dz);
            const double normalized_height = result.relief > 1.0e-9 ?
                std::clamp((sample.height - result.minimum_height) / result.relief, 0.0, 1.0) : 0.5;
            const auto cover = preview_cover(sample, slope, normalized_height);
            const auto shade = static_cast<std::uint8_t>(std::clamp(
                std::lround(normalized_height * 7.0), 0L, 7L));
            result.encoded_cells.push_back(preview_alphabet[cover * 8U + shade]);
            if (sample.water) ++water_cells;
            else if (slope <= 0.08) ++buildable_cells;
            else if (slope <= 0.15) ++challenging_cells;
            else ++steep_cells;
        }
    }

    const double denominator = static_cast<double>(cell_count);
    result.water_fraction = static_cast<double>(water_cells) / denominator;
    result.buildable_fraction = static_cast<double>(buildable_cells) / denominator;
    result.challenging_fraction = static_cast<double>(challenging_cells) / denominator;
    result.steep_fraction = static_cast<double>(steep_cells) / denominator;
    result.state_hash = mix(0x5445525250524556ULL, config.seed);
    result.state_hash = mix(result.state_hash, static_cast<std::uint64_t>(config.fixture));
    result.state_hash = mix(result.state_hash, config.generator_version);
    result.state_hash = mix(result.state_hash,
        static_cast<std::uint64_t>(config.blueprint_preset));
    result.state_hash = mix(result.state_hash, width);
    result.state_hash = mix(result.state_hash, height);
    for (const char value : result.encoded_cells) {
        result.state_hash = mix(result.state_hash, static_cast<std::uint8_t>(value));
    }
    return result;
}

} // namespace metroplex::terrain
