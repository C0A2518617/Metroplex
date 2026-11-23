#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/core/single_flight_cache.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/natural_terrain.h"
#include "engine/terrain/new200k_region.h"
#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/japan_playable_dem.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <unordered_set>

namespace metroplex::terrain {
namespace {
constexpr float maximum_safe_height = 1'000'000.0f;

class OptionalPageTimer {
public:
    explicit OptionalPageTimer(double* total) : total_(total) {
        if (total_ != nullptr) started_ = std::chrono::steady_clock::now();
    }
    ~OptionalPageTimer() {
        if (total_ != nullptr)
            *total_ += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started_).count();
    }
private:
    double* total_;
    std::chrono::steady_clock::time_point started_{};
};
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

double seed_phase(std::uint64_t seed, std::uint64_t shift) noexcept {
    const auto bits = (seed >> shift) & 0xFFFFU;
    return static_cast<double>(bits) * (6.283185307179586 / 65536.0);
}

std::uint64_t hash_grid(std::int64_t x, std::int64_t z, std::uint64_t seed) noexcept {
    std::uint64_t value = seed ^ 0x9E3779B97F4A7C15ULL;
    value ^= static_cast<std::uint64_t>(x) + 0xBF58476D1CE4E5B9ULL + (value << 6U) + (value >> 2U);
    value ^= static_cast<std::uint64_t>(z) + 0x94D049BB133111EBULL + (value << 6U) + (value >> 2U);
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double value_noise(double world_x, double world_z, std::uint64_t seed, double cell_size) noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || !std::isfinite(cell_size) || cell_size <= 0.0) return 0.0;
    const double grid_x = std::clamp(world_x / cell_size, -4.0e9, 4.0e9);
    const double grid_z = std::clamp(world_z / cell_size, -4.0e9, 4.0e9);
    const auto cell_x = static_cast<std::int64_t>(std::floor(grid_x));
    const auto cell_z = static_cast<std::int64_t>(std::floor(grid_z));
    const double tx = grid_x - static_cast<double>(cell_x);
    const double tz = grid_z - static_cast<double>(cell_z);
    const auto smooth = [](double value) { return value * value * (3.0 - 2.0 * value); };
    const auto sample = [seed](std::int64_t x, std::int64_t z) {
        const auto bits = hash_grid(x, z, seed);
        return static_cast<double>((bits >> 11U) & 0x1FFFFFULL) / 1048575.5 - 1.0;
    };
    const double sx = smooth(tx);
    const double sz = smooth(tz);
    const double west = sample(cell_x, cell_z) + (sample(cell_x, cell_z + 1) - sample(cell_x, cell_z)) * sz;
    const double east = sample(cell_x + 1, cell_z) + (sample(cell_x + 1, cell_z + 1) - sample(cell_x + 1, cell_z)) * sz;
    return west + (east - west) * sx;
}

double fractal_noise(double world_x, double world_z, std::uint64_t seed, double largest_cell,
    int octaves, double persistence = 0.5) noexcept {
    if (octaves <= 0 || !std::isfinite(largest_cell) || largest_cell <= 0.0 ||
        !std::isfinite(persistence) || persistence <= 0.0 || persistence >= 1.0) return 0.0;
    double result = 0.0;
    double amplitude = 1.0;
    double normalizer = 0.0;
    double cell_size = largest_cell;
    for (int octave = 0; octave < octaves; ++octave) {
        result += value_noise(world_x, world_z, seed + static_cast<std::uint64_t>(octave) * 0x9E3779B97F4A7C15ULL,
            cell_size) * amplitude;
        normalizer += amplitude;
        amplitude *= persistence;
        cell_size *= 0.5;
    }
    return normalizer > 0.0 ? result / normalizer : 0.0;
}

double smoothstep(double edge0, double edge1, double value) noexcept {
    if (!(edge1 > edge0)) return value >= edge1 ? 1.0 : 0.0;
    const double t = std::clamp((value - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Ground cover for the 1:1 Japan DEM. The DEM is a smooth ~800 m bilinear
// surface, so height alone made every valley one flat cover. Slope, a lowland
// wetness estimate and patch noise (all pure functions of world position, so
// nothing is stored in saves) give rock faces, marsh, and a mosaic of forest,
// sparse woodland and meadow. `moisture` feeds vegetation density and tint.
TerrainLandCover japan_full_land_cover(double world_x, double world_z, double height,
    double& moisture) noexcept {
    constexpr double step = 60.0;
    const double dx = (static_cast<double>(japan_full_height(world_x + step, world_z)) -
        static_cast<double>(japan_full_height(world_x - step, world_z))) / (2.0 * step);
    const double dz = (static_cast<double>(japan_full_height(world_x, world_z + step)) -
        static_cast<double>(japan_full_height(world_x, world_z - step))) / (2.0 * step);
    const double slope = std::hypot(dx, dz);
    constexpr std::uint64_t seed = 0x4A50434F56455201ULL;
    // Noise is in [-1, 1]. The fine term breaks the straight edges that the
    // piecewise-linear DEM would otherwise leave on slope thresholds.
    const double patch = fractal_noise(world_x, world_z, seed, 1'100.0, 3);
    const double fine = value_noise(world_x, world_z, seed ^ 0x51ULL, 170.0);
    const double wet_noise = fractal_noise(world_x, world_z, seed ^ 0x77ULL, 700.0, 2);
    const double effective_slope = slope + fine * 0.10;
    if (height > 1'850.0 + patch * 220.0 || effective_slope > 0.85) {
        moisture = 0.25;
        return TerrainLandCover::Rock;
    }
    // Flat, low ground collects water: marsh patches in valley floors and
    // behind the coast.
    const double lowland = 1.0 - smoothstep(25.0, 140.0, height);
    const double flat = 1.0 - smoothstep(0.015, 0.07, slope);
    const double wetness = lowland * flat * (0.55 + 0.45 * wet_noise);
    moisture = std::clamp(0.40 + wetness * 0.55 + patch * 0.10, 0.05, 0.98);
    // Marsh is a patchy minority of flat lowland, not most of a coastal plain.
    if (wetness > 0.78) return TerrainLandCover::Wetland;
    // Treeline wanders with exposure; steep shoulders thin out into scree.
    const double forest_floor = 650.0 + patch * 140.0;
    if (height > forest_floor) {
        if (effective_slope > 0.62) return TerrainLandCover::Rock;
        return fine > 0.35 ? TerrainLandCover::SparseForest : TerrainLandCover::Forest;
    }
    // Foothills and lowlands: a mosaic rather than one cover per elevation.
    if (height > 120.0) {
        if (patch > 0.18) return TerrainLandCover::Forest;
        if (patch > -0.10) return TerrainLandCover::SparseForest;
        return TerrainLandCover::Grassland;
    }
    if (patch > 0.42) return TerrainLandCover::SparseForest;
    if (patch > 0.05) return TerrainLandCover::Grassland;
    return TerrainLandCover::OpenLand;
}

bool page_is_sampleable(const TerrainPage& page) noexcept {
    return page.resolution >= 2U && std::isfinite(page.sample_spacing) && page.sample_spacing > 0.0 &&
        page.heights.size() == static_cast<std::size_t>(page.resolution) * page.resolution;
}

double sample_page_height(const TerrainPage& page, double page_extent, double world_x, double world_z) noexcept {
    const double origin_x = static_cast<double>(page.coord.x) * page_extent;
    const double origin_z = static_cast<double>(page.coord.z) * page_extent;
    const double gx = std::clamp((world_x - origin_x) / page.sample_spacing, 0.0,
        static_cast<double>(page.resolution - 1U));
    const double gz = std::clamp((world_z - origin_z) / page.sample_spacing, 0.0,
        static_cast<double>(page.resolution - 1U));
    const auto x0 = static_cast<std::uint32_t>(std::floor(gx));
    const auto z0 = static_cast<std::uint32_t>(std::floor(gz));
    const auto x1 = std::min(x0 + 1U, page.resolution - 1U);
    const auto z1 = std::min(z0 + 1U, page.resolution - 1U);
    const double tx = gx - x0;
    const double tz = gz - z0;
    const auto at = [&](std::uint32_t x, std::uint32_t z) {
        return static_cast<double>(page.heights[static_cast<std::size_t>(z) * page.resolution + x]);
    };
    const double a = at(x0, z0) + (at(x1, z0) - at(x0, z0)) * tx;
    const double b = at(x0, z1) + (at(x1, z1) - at(x0, z1)) * tx;
    return a + (b - a) * tz;
}

bool is_supported_terrain_config(const TerrainConfig& config) noexcept {
    const bool valid_blueprint_preset = config.blueprint_preset >=
        TerrainBlueprintPreset::RiverTerrace && config.blueprint_preset <=
        TerrainBlueprintPreset::LakesideBasin;
    return config.fixture <= TerrainFixture::Natural &&
        config.generator_version >= terrain_generator_legacy_version &&
        config.generator_version <= terrain_generator_max_supported_version &&
        config.generator_version != 4U &&
        (!terrain_generator_is_japanese_coast(config.generator_version) ||
            config.fixture == TerrainFixture::Coastal) &&
        valid_blueprint_preset &&
        (terrain_generator_is_blueprint(config.generator_version) ||
            config.blueprint_preset == TerrainBlueprintPreset::RiverTerrace) &&
        (!terrain_generator_is_blueprint(config.generator_version) ||
            config.fixture == TerrainFixture::RiverValley) &&
        ((config.fixture == TerrainFixture::Japan) ==
            (config.generator_version == terrain_generator_japan_dem_version)) &&
        ((config.fixture == TerrainFixture::JapanFull) ==
            (config.generator_version == terrain_generator_japan_full_version)) &&
        ((config.fixture == TerrainFixture::Natural) ==
            (config.generator_version == terrain_generator_natural_version)) &&
        (config.fixture != TerrainFixture::Natural || config.water_level == 0.0);
}

std::shared_ptr<const TerrainBlueprint> build_blueprint(const TerrainConfig& config) {
    if (!terrain_generator_is_blueprint(config.generator_version)) return {};
    TerrainBlueprintConfig blueprint_config{};
    blueprint_config.seed = config.seed;
    blueprint_config.preset = config.blueprint_preset;
    blueprint_config.blueprint_version = terrain_blueprint_recipe_version(config.generator_version);
    return std::make_shared<const TerrainBlueprint>(TerrainBlueprint::generate(blueprint_config));
}

double blueprint_authored_half_extent(const TerrainBlueprint& blueprint) noexcept {
    return blueprint.config().macro_region_size *
        (static_cast<double>(blueprint.config().macro_region_radius) + 0.5);
}

bool blueprint_contains_authored_point(const TerrainBlueprint& blueprint,
    double canonical_x, double canonical_z) noexcept {
    const double half = blueprint_authored_half_extent(blueprint);
    return std::abs(canonical_x) <= half && std::abs(canonical_z) <= half;
}

struct ExpansiveBiome {
    double mountain = 0.0;
    double moisture = 0.0;
    double detail = 0.0;
};

ExpansiveBiome expansive_biome(double x, double z, std::uint64_t seed) noexcept {
    // Continuous, world-addressed fields allow pages to be generated in any
    // order without a mutable macro-tile registry or edge ownership state.
    const double relief = fractal_noise(x, z, seed ^ 0x455850414E444D54ULL,
        24'576.0, 4, 0.55);
    const double wetness = fractal_noise(x, z, seed ^ 0x455850414E444657ULL,
        12'288.0, 4, 0.55);
    return {smoothstep(-0.20, 0.28, relief),
        std::clamp(0.50 + wetness * 0.65, 0.0, 1.0),
        fractal_noise(x, z, seed ^ 0x455850414E444454ULL, 2'048.0, 4, 0.50)};
}

float clamp_blueprint_height(const TerrainBlueprint& blueprint, double world_x,
    double world_z, bool expansive = false) noexcept {
    // Runtime worlds are anchored on the Blueprint's validated buildable
    // start site. The canonical Blueprint remains in macro-region coordinates,
    // while roads, zoning, utilities and save data retain Metroplex's existing
    // world-origin convention.
    const auto& origin = blueprint.start_site().center;
    const double canonical_x = world_x + origin.x;
    const double canonical_z = world_z + origin.z;
    const double half = blueprint_authored_half_extent(blueprint);
    const double authored_x = std::clamp(canonical_x, -half, half);
    const double authored_z = std::clamp(canonical_z, -half, half);
    const double dx = canonical_x - authored_x;
    const double dz = canonical_z - authored_z;
    const double outside_distance = std::hypot(dx, dz);
    // The finite atlas matters at its boundary. Fade its edge height to a
    // stable outer datum before sampling pages far away; a full river/terrace
    // preview for every remote height sample makes streaming prohibitively slow.
    constexpr double outer_datum = 32.0;
    const double atlas_weight = expansive ?
        1.0 - smoothstep(4'096.0, 8'192.0, outside_distance) : 1.0;
    double value = atlas_weight > 0.0 ?
        blueprint.sample_preview(authored_x, authored_z).design_height : outer_datum;
    if (expansive && atlas_weight > 0.0 && atlas_weight < 1.0)
        value = std::lerp(outer_datum, value, atlas_weight);
    if (outside_distance > 0.0) {
        // The authored 3x3 atlas has an explicit semantic boundary. Continue
        // the physical surface outside it without extending its final river
        // portal or land-cover classification forever. The zero-width blend
        // at the atlas edge preserves exact height continuity for streaming.
        const double blend = smoothstep(0.0,
            blueprint.config().macro_region_size * 0.25, outside_distance);
        const double rolling = fractal_noise(canonical_x, canonical_z,
            blueprint.config().seed ^ 0x4F555445525634ULL, 6'400.0, 4, 0.52);
        const double outward_relief = std::min(outside_distance * 0.003, 110.0);
        value += blend * (rolling * 42.0 + outward_relief);
        if (expansive) {
            const auto biome = expansive_biome(canonical_x, canonical_z,
                blueprint.config().seed);
            double mountain = biome.mountain *
                (290.0 + 170.0 * std::abs(biome.detail));
            double ridge = biome.mountain * biome.detail * 72.0;
            if (blueprint.config().blueprint_version >= 7U) {
                // Outer ranges: warped ridged crests up to ~1.5 km, so the
                // horizon carries snow-capped, branching ridgelines.
                const auto seed = blueprint.config().seed;
                const double wx = terrain_gradient_noise(seed ^ 0x4F57524BULL,
                    canonical_x, canonical_z, 5'200.0) * 1'100.0;
                const double wz = terrain_gradient_noise(seed ^ 0x4F57524CULL,
                    canonical_x, canonical_z, 5'200.0) * 1'100.0;
                const double crest = terrain_ridged_noise(seed ^ 0x4F5249444745ULL,
                    canonical_x + wx, canonical_z + wz, 4'800.0, 9U);
                // Low green valley floors, crests reaching the snowline.
                mountain = biome.mountain * (110.0 + 1'650.0 * std::pow(crest, 1.7));
                ridge = 0.0;
            }
            value += smoothstep(0.0, 4'096.0, outside_distance) *
                (mountain + ridge);
        }
    }
    return std::isfinite(value) ? static_cast<float>(std::clamp(value, -5'000.0, 8'000.0)) : 0.0F;
}

const TerrainBlueprint* cached_blueprint(const TerrainConfig& config) noexcept {
    struct Cache {
        std::uint64_t seed = 0U;
        std::uint32_t version = 0U;
        TerrainBlueprintPreset preset = TerrainBlueprintPreset::RiverTerrace;
        std::optional<TerrainBlueprint> blueprint;
    };
    thread_local Cache cache{};
    if (!terrain_generator_is_blueprint(config.generator_version) ||
        config.fixture != TerrainFixture::RiverValley) return nullptr;
    if (!cache.blueprint.has_value() || cache.seed != config.seed ||
        cache.preset != config.blueprint_preset || cache.version != config.generator_version) {
        try {
            TerrainBlueprintConfig blueprint_config{};
            blueprint_config.seed = config.seed;
            blueprint_config.preset = config.blueprint_preset;
            blueprint_config.blueprint_version = terrain_blueprint_recipe_version(config.generator_version);
            cache.blueprint = TerrainBlueprint::generate(blueprint_config);
            cache.seed = config.seed;
            cache.preset = config.blueprint_preset;
            cache.version = config.generator_version;
        } catch (...) {
            cache.blueprint.reset();
            return nullptr;
        }
    }
    return &*cache.blueprint;
}
}

// V4's canonical Blueprint sampler performs several spline and landform
// queries per point. Render pages ask for many of the same immutable design
// samples at different LODs, so rasterize the primary macro once on a 32 m
// lattice. The lattice is anchored to runtime-world multiples of 32 m; page
// seams and exact lattice samples therefore remain bit-identical. Authored
// water/land-cover semantics continue to come from the canonical Blueprint.
class TerrainBlueprintHeightCache {
public:
    explicit TerrainBlueprintHeightCache(const TerrainBlueprint& blueprint) {
        constexpr double spacing = 32.0;
        spacing_ = spacing;
        const auto& origin = blueprint.start_site().center;
        const double half = blueprint.config().macro_region_size * 0.5;
        minimum_x_ = std::floor((-half - origin.x) / spacing) * spacing;
        minimum_z_ = std::floor((-half - origin.z) / spacing) * spacing;
        const double maximum_x = std::ceil((half - origin.x) / spacing) * spacing;
        const double maximum_z = std::ceil((half - origin.z) / spacing) * spacing;
        width_ = static_cast<std::size_t>(std::llround((maximum_x - minimum_x_) / spacing)) + 1U;
        height_ = static_cast<std::size_t>(std::llround((maximum_z - minimum_z_) / spacing)) + 1U;
        heights_.resize(width_ * height_);
        shores_.resize(width_ * height_);
        for (std::size_t z = 0U; z < height_; ++z) {
            for (std::size_t x = 0U; x < width_; ++x) {
                const auto sample = blueprint.sample_preview(
                    minimum_x_ + static_cast<double>(x) * spacing_ + origin.x,
                    minimum_z_ + static_cast<double>(z) * spacing_ + origin.z);
                heights_[z * width_ + x] = static_cast<float>(std::clamp(
                    sample.design_height, -double(maximum_safe_height), double(maximum_safe_height)));
                shores_[z * width_ + x] = std::abs(sample.river_bank_distance) < 64.0;
            }
        }
    }

    [[nodiscard]] bool sample(double world_x, double world_z, float& result) const noexcept {
        const double gx = (world_x - minimum_x_) / spacing_;
        const double gz = (world_z - minimum_z_) / spacing_;
        if (!std::isfinite(gx) || !std::isfinite(gz) || gx < 0.0 || gz < 0.0 ||
            gx > static_cast<double>(width_ - 1U) || gz > static_cast<double>(height_ - 1U)) return false;
        const auto x0 = static_cast<std::size_t>(std::floor(gx));
        const auto z0 = static_cast<std::size_t>(std::floor(gz));
        const auto x1 = std::min(x0 + 1U, width_ - 1U);
        const auto z1 = std::min(z0 + 1U, height_ - 1U);
        // Shallow beaches have little relief but require exact contours. A
        // height-range test alone would rasterize them into 32 m cells.
        if (shores_[z0 * width_ + x0] || shores_[z0 * width_ + x1] ||
            shores_[z1 * width_ + x0] || shores_[z1 * width_ + x1]) return false;
        const float h00 = heights_[z0 * width_ + x0];
        const float h10 = heights_[z0 * width_ + x1];
        const float h01 = heights_[z1 * width_ + x0];
        const float h11 = heights_[z1 * width_ + x1];
        const auto [minimum, maximum] = std::minmax({h00, h10, h01, h11});
        // Preserve narrow river banks, terrace scarps and ridge shoulders. A
        // cache cell with substantial relief is cheap to identify here and is
        // delegated to the canonical sampler instead of being over-smoothed.
        if (maximum - minimum > 0.5F) return false;
        const double tx = gx - static_cast<double>(x0);
        const double tz = gz - static_cast<double>(z0);
        const double north = static_cast<double>(h00) +
            (static_cast<double>(h10) - h00) * tx;
        const double south = static_cast<double>(h01) +
            (static_cast<double>(h11) - h01) * tx;
        result = static_cast<float>(north + (south - north) * tz);
        return std::isfinite(result);
    }

private:
    double minimum_x_ = 0.0;
    double minimum_z_ = 0.0;
    double spacing_ = 32.0;
    std::size_t width_ = 0U;
    std::size_t height_ = 0U;
    std::vector<float> heights_;
    std::vector<bool> shores_;
};

namespace {
struct SharedBlueprintResources {
    std::shared_ptr<const TerrainBlueprint> blueprint;
    std::shared_ptr<const TerrainBlueprintHeightCache> height_cache;
};

SharedBlueprintResources shared_blueprint_resources(const TerrainConfig& config) {
    if (!terrain_generator_is_blueprint(config.generator_version) ||
        config.fixture != TerrainFixture::RiverValley) return {};
    struct Key {
        std::uint64_t seed;
        std::uint32_t version;
        TerrainBlueprintPreset preset;
        bool operator==(const Key&) const = default;
    };
    struct Hash {
        std::size_t operator()(const Key& key) const noexcept {
            return static_cast<std::size_t>(mix(mix(key.seed, key.version),
                static_cast<std::uint32_t>(key.preset)));
        }
    };
    static core::SingleFlightWeakCache<Key, SharedBlueprintResources, Hash> cache;
    const auto shared = cache.get({config.seed, config.generator_version, config.blueprint_preset}, [&] {
        auto blueprint = build_blueprint(config);
        if (!blueprint) return std::shared_ptr<const SharedBlueprintResources>{};
        auto heights = std::make_shared<const TerrainBlueprintHeightCache>(*blueprint);
        return std::make_shared<const SharedBlueprintResources>(
            SharedBlueprintResources{std::move(blueprint), std::move(heights)});
    });
    if (!shared) return {};
    // Aliasing ownership keeps the cache's pair alive while either immutable
    // resource is used; independent requests can reuse both without rebuilding.
    return {std::shared_ptr<const TerrainBlueprint>(shared, shared->blueprint.get()),
        std::shared_ptr<const TerrainBlueprintHeightCache>(shared, shared->height_cache.get())};
}
}

std::size_t TerrainPageCoordHash::operator()(TerrainPageCoord coord) const noexcept {
    std::uint64_t value = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U) ^
        static_cast<std::uint32_t>(coord.z);
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL; value ^= value >> 27U;
    return static_cast<std::size_t>(value);
}

bool TerrainPage::validate() const noexcept {
    if (resolution < 2U || !std::isfinite(sample_spacing) || sample_spacing <= 0.0 ||
        heights.size() != static_cast<std::size_t>(resolution) * resolution) return false;
    const auto count = heights.size();
    if ((!authored_bank_distances.empty() && authored_bank_distances.size() != count) ||
        (!authored_water_surfaces.empty() && authored_water_surfaces.size() != count) ||
        (!authored_land_covers.empty() && authored_land_covers.size() != count) ||
        (!authored_flags.empty() && authored_flags.size() != count)) return false;
    return std::all_of(heights.begin(), heights.end(), [](float value) {
        return std::isfinite(value) && std::abs(value) <= maximum_safe_height;
    }) && std::all_of(authored_bank_distances.begin(), authored_bank_distances.end(),
        [](float value) { return std::isfinite(value); }) &&
        std::all_of(authored_water_surfaces.begin(), authored_water_surfaces.end(),
            [](float value) { return std::isfinite(value); });
}

std::uint64_t TerrainPage::state_hash() const noexcept {
    std::uint64_t hash = 0x5445525241494E50ULL;
    hash = mix(hash, static_cast<std::uint32_t>(coord.x));
    hash = mix(hash, static_cast<std::uint32_t>(coord.z));
    hash = mix(hash, resolution);
    hash = mix(hash, std::bit_cast<std::uint64_t>(sample_spacing));
    hash = mix(hash, version);
    hash = mix(hash, edited ? 1U : 0U);
    for (const auto height : heights) hash = mix(hash, std::bit_cast<std::uint32_t>(height));
    return hash;
}

std::uint64_t TerrainPage::cached_state_hash() const noexcept {
    if (cached_state_hash_.valid.load(std::memory_order_acquire))
        return cached_state_hash_.value.load(std::memory_order_relaxed);
    const auto computed = state_hash();
    cached_state_hash_.value.store(computed, std::memory_order_relaxed);
    cached_state_hash_.valid.store(true, std::memory_order_release);
    return computed;
}

struct TerrainHeightfield::FixedWaterConnectivity {
    struct Sample {
        std::int64_t x = 0;
        std::int64_t z = 0;
        friend bool operator==(const Sample&, const Sample&) = default;
    };
    struct Hash {
        std::size_t operator()(Sample sample) const noexcept {
            auto hash = static_cast<std::uint64_t>(sample.x) * 0x9E3779B97F4A7C15ULL;
            hash ^= static_cast<std::uint64_t>(sample.z) + 0xC2B2AE3D27D4EB4FULL +
                (hash << 6U) + (hash >> 2U);
            return static_cast<std::size_t>(hash);
        }
    };
    std::uint64_t edit_revision = 0U;
    std::unordered_set<Sample, Hash> connected;
};

TerrainHeightfield::TerrainHeightfield(TerrainConfig config) : config_(config) {
    if (config_.resolution < 2U || config_.resolution > 4097U || !std::isfinite(config_.sample_spacing) ||
        config_.sample_spacing <= 0.0 || !std::isfinite(config_.amplitude) || !std::isfinite(config_.frequency) ||
        config_.frequency < 0.0 || !std::isfinite(config_.water_level) ||
        !is_supported_terrain_config(config_))
        throw std::invalid_argument("invalid terrain heightfield configuration");
    page_extent_ = static_cast<double>(config_.resolution - 1U) * config_.sample_spacing;
    if (!std::isfinite(page_extent_) || page_extent_ <= 0.0) throw std::invalid_argument("terrain page extent is not representable");
    if (config_.fixture == TerrainFixture::Japan && !japan_playable_dem_ready())
        throw std::runtime_error("Japan playable DEM was not installed");
    if (config_.fixture == TerrainFixture::JapanFull && !japan_full_dem_ready())
        throw std::runtime_error("full-scale Japan DEM was not installed");
    if (config_.fixture == TerrainFixture::Natural) natural_ = shared_natural_terrain(config_.seed);
    auto resources = shared_blueprint_resources(config_);
    blueprint_ = std::move(resources.blueprint);
    blueprint_height_cache_ = std::move(resources.height_cache);
}

TerrainHeightfield::TerrainHeightfield(const TerrainHeightfield& other)
    : config_(other.config_), blueprint_(other.blueprint_),
      blueprint_height_cache_(other.blueprint_height_cache_), natural_(other.natural_),
      page_extent_(other.page_extent_), pages_(other.pages_), stored_pages_(other.stored_pages_),
      residency_metrics_(other.residency_metrics_), render_revision_(other.render_revision_),
      fixed_water_edit_revision_(other.fixed_water_edit_revision_), fixed_water_source_(other.fixed_water_source_) {
    // Never copy the cache/mutex or pointers into the source page map.
    publish_pages(false);
}

TerrainHeightfield::TerrainHeightfield(const TerrainHeightfield& other, RegionCopy region)
    : config_(other.config_), blueprint_(other.blueprint_),
      blueprint_height_cache_(other.blueprint_height_cache_), natural_(other.natural_),
      page_extent_(other.page_extent_), stored_pages_(other.stored_pages_),
      residency_metrics_(other.residency_metrics_), render_revision_(other.render_revision_),
      fixed_water_edit_revision_(other.fixed_water_edit_revision_), fixed_water_source_(other.fixed_water_source_) {
    for (const auto& [coord, page] : other.pages_)
        if (coord.x >= region.low.x && coord.x <= region.high.x &&
            coord.z >= region.low.z && coord.z <= region.high.z) pages_.emplace(coord, page);
    publish_pages(false);
}

std::shared_ptr<const TerrainHeightfield> TerrainHeightfield::render_region_snapshot(
    double min_x, double min_z, double max_x, double max_z) const {
    if (!std::isfinite(min_x) || !std::isfinite(min_z) || !std::isfinite(max_x) ||
        !std::isfinite(max_z) || min_x > max_x || min_z > max_z) return render_world_snapshot();
    const auto low = page_coord(min_x, min_z), high = page_coord(max_x, max_z);
    return std::shared_ptr<const TerrainHeightfield>(new TerrainHeightfield(*this, RegionCopy{low, high}));
}

TerrainHeightfield& TerrainHeightfield::operator=(const TerrainHeightfield& other) {
    if (this != &other) {
        TerrainHeightfield replacement(other);
        swap_contents(replacement);
    }
    return *this;
}

TerrainHeightfield::TerrainHeightfield(TerrainHeightfield&& other) noexcept {
    swap_contents(other);
}

TerrainHeightfield& TerrainHeightfield::operator=(TerrainHeightfield&& other) noexcept {
    if (this != &other) {
        TerrainHeightfield replacement(std::move(other));
        swap_contents(replacement);
    }
    return *this;
}

void TerrainHeightfield::swap_contents(TerrainHeightfield& other) noexcept {
    std::scoped_lock lock(world_snapshot_mutex_, other.world_snapshot_mutex_,
        fixed_water_mutex_, other.fixed_water_mutex_, render_content_hash_mutex_, other.render_content_hash_mutex_);
    using std::swap;
    swap(config_, other.config_);
    swap(blueprint_, other.blueprint_);
    swap(blueprint_height_cache_, other.blueprint_height_cache_);
    swap(natural_, other.natural_);
    swap(page_extent_, other.page_extent_);
    swap(pages_, other.pages_);
    swap(stored_pages_, other.stored_pages_);
    eviction_valid_ = other.eviction_valid_ = false;
    swap(page_views_, other.page_views_);
    swap(residency_metrics_, other.residency_metrics_);
    swap(render_revision_, other.render_revision_);
    swap(render_content_hash_valid_, other.render_content_hash_valid_);
    swap(render_content_hash_value_, other.render_content_hash_value_);
    swap(fixed_water_edit_revision_, other.fixed_water_edit_revision_);
    swap(fixed_water_connectivity_, other.fixed_water_connectivity_);
    swap(fixed_water_source_, other.fixed_water_source_);
    swap(world_snapshot_, other.world_snapshot_);
    swap(world_snapshot_content_hash_, other.world_snapshot_content_hash_);
}

std::vector<TerrainPageCoord> TerrainHeightfield::edited_page_coords() const {
    std::vector<TerrainPageCoord> result;
    result.reserve(stored_pages_.size());
    for (const auto& [coord, page] : pages_) if (page.edited) result.push_back(coord);
    for (const auto& [coord, page] : stored_pages_) if (page.edited) result.push_back(coord);
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    return result;
}

TerrainPersistentState TerrainHeightfield::capture_persistent_state() const {
    TerrainPersistentState result{};
    result.config = config_;
    result.edited_pages.reserve(pages_.size() + stored_pages_.size());
    for (const auto& [coord, page] : pages_) { (void)coord; if (page.edited) result.edited_pages.push_back(page); }
    for (const auto& [coord, page] : stored_pages_) { (void)coord; if (page.edited) result.edited_pages.push_back(page); }
    std::sort(result.edited_pages.begin(), result.edited_pages.end(), [](const auto& left, const auto& right) {
        return left.coord.z != right.coord.z ? left.coord.z < right.coord.z : left.coord.x < right.coord.x;
    });
    return result;
}

bool TerrainHeightfield::restore_persistent_state(const TerrainPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.config.resolution < 2U || state.config.resolution > 4097U || !std::isfinite(state.config.sample_spacing) || state.config.sample_spacing <= 0.0 ||
        !std::isfinite(state.config.amplitude) || !std::isfinite(state.config.frequency) || state.config.frequency < 0.0 || !std::isfinite(state.config.water_level) ||
        !is_supported_terrain_config(state.config)) return fail("invalid terrain configuration");
    SharedBlueprintResources restored_resources;
    std::shared_ptr<const NaturalTerrain> restored_natural;
    try {
        restored_resources = shared_blueprint_resources(state.config);
        if (state.config.fixture == TerrainFixture::Natural)
            restored_natural = shared_natural_terrain(state.config.seed);
    } catch (const std::exception&) {
        return fail("invalid terrain blueprint configuration");
    }
    // Validate the entire page set before replacing any of the live terrain.
    std::unordered_set<TerrainPageCoord, TerrainPageCoordHash> edited_coords;
    edited_coords.reserve(state.edited_pages.size());
    for (const auto& saved : state.edited_pages) {
        if (!saved.edited || !saved.validate() || saved.resolution != state.config.resolution ||
            std::abs(saved.sample_spacing - state.config.sample_spacing) > 1.0e-12 ||
            !edited_coords.insert(saved.coord).second) return fail("invalid edited terrain page");
    }
    invalidate_render_content_hash();
    config_ = state.config;
    natural_ = std::move(restored_natural);
    blueprint_ = std::move(restored_resources.blueprint);
    blueprint_height_cache_ = std::move(restored_resources.height_cache);
    page_extent_ = static_cast<double>(config_.resolution - 1U) * config_.sample_spacing;
    pages_.clear();
    stored_pages_.clear();
    for (const auto& saved : state.edited_pages) {
        auto& page = ensure_resident(saved.coord);
        // Only saved height/edit authority replaces the freshly generated
        // page. Reconstruct all derived bank/body metadata after load instead
        // of discarding it with the serialization-only page's empty vectors.
        page.heights = saved.heights;
        page.version = saved.version;
        page.dirty = saved.dirty;
        page.edited = saved.edited;
        release(saved.coord);
    }
    publish_pages();
    return true;
}

float procedural_height(const TerrainConfig& config, double world_x, double world_z) noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z)) return 0.0f;
    if (config.diagnostic_hills_enabled) {
        constexpr double pi = 3.14159265358979323846;
        const double k = 2.0 * pi / config.diagnostic_hills_wavelength;
        const double amplitude = config.diagnostic_hills_percent * 0.01 / k;
        const double x = world_x - config.diagnostic_hills_center_x;
        const double z = world_z - config.diagnostic_hills_center_z;
        const double phase0 = seed_phase(config.seed, 0U);
        const double phase1 = seed_phase(config.seed, 16U);
        // Both phases can simultaneously reach a cosine extremum because the
        // wave directions are independent. Normalize the vector sum of the
        // two unit gradients, whose length is sqrt(2 + sqrt(2)). Subtracting
        // the center value leaves the gradient unchanged and the height bounded.
        constexpr double diagonal = 0.7071067811865475244;
        constexpr double normalization = 0.5411961001461969844;
        const double relief = normalization * (std::sin(k * x + phase0) - std::sin(phase0) +
            std::sin(k * (diagonal * x + diagonal * z) + phase1) - std::sin(phase1));
        return static_cast<float>(amplitude * relief);
    }
    if (config.diagnostic_tilt_enabled) {
        constexpr double pi = 3.14159265358979323846;
        const double angle = config.diagnostic_tilt_azimuth * pi / 180.0;
        const double plane = config.diagnostic_tilt_percent * 0.01 *
            (world_x * std::sin(angle) - world_z * std::cos(angle));
        const double phase0 = seed_phase(config.seed, 0U);
        const double phase1 = seed_phase(config.seed, 16U);
        const double relief = 0.5 * std::sin(2.0 * pi * world_x / 90.0 + phase0) *
            std::cos(2.0 * pi * world_z / 120.0 + phase1) +
            0.5 * std::sin(2.0 * pi * (world_x + world_z) / 120.0 + phase1);
        return static_cast<float>(plane + relief);
    }
    if (config.fixture == TerrainFixture::Natural &&
        config.generator_version == terrain_generator_natural_version) {
        // Free-function callers do not own a heightfield. Retain one immutable
        // recipe per thread, rather than constructing drainage for every sample.
        thread_local std::shared_ptr<const NaturalTerrain> recipe;
        thread_local std::uint64_t recipe_seed = 0;
        try {
            if (!recipe || recipe_seed != config.seed) {
                recipe = shared_natural_terrain(config.seed);
                recipe_seed = config.seed;
            }
            return static_cast<float>(recipe->sample(world_x, world_z).height);
        } catch (...) { return 0.0F; }
    }
    if (config.generator_version == terrain_generator_new200k_version)
        return static_cast<float>(new200k_height(world_x, world_z));
    if (config.fixture == TerrainFixture::Japan)
        return japan_playable_height(world_x, world_z);
    if (config.fixture == TerrainFixture::JapanFull)
        return japan_full_height(world_x, world_z);
    if (terrain_generator_is_hachiyo(config.generator_version))
        return static_cast<float>(config.generator_version == terrain_generator_alpine_hachiyo_version ?
            hachiyo_alpine_height(world_x, world_z) :
            config.generator_version == terrain_generator_landform_hachiyo_version ?
            hachiyo_landform_height(world_x, world_z) : hachiyo_height(world_x, world_z));
    if (terrain_generator_is_blueprint(config.generator_version)) {
        const auto* blueprint = cached_blueprint(config);
        return blueprint == nullptr ? 0.0F : clamp_blueprint_height(*blueprint,
            world_x, world_z,
            terrain_generator_is_expansive(config.generator_version));
    }
    if (terrain_generator_is_japanese_coast(config.generator_version))
        return static_cast<float>(japanese_coast_sample(config,world_x,world_z).terrain_height);
    if (config.fixture == TerrainFixture::Flat) return 0.0f;
    const double p0 = seed_phase(config.seed, 0U);
    const double p1 = seed_phase(config.seed, 16U);
    const double freq = config.frequency;
    const double amp = config.amplitude;
    const double macro_freq = 2.0 * 3.141592653589793 / 18000.0;
    const double relief = std::max(40.0, std::abs(amp) * 48.0);
    double regional = 0.0;
    double local = 0.0;
    if (config.fixture == TerrainFixture::Rolling) {
        if (config.generator_version == terrain_generator_legacy_version) {
            const double macro_noise = value_noise(world_x, world_z, config.seed ^ 0x4D4143524FULL, 18000.0);
            const double local_noise = value_noise(world_x, world_z, config.seed ^ 0x4C4F43414CULL, 240.0);
            regional = relief * 0.45 * (0.62 * std::sin(world_x * macro_freq + p0) +
                0.38 * std::cos(world_z * macro_freq * 0.73 + p1) + 0.18 * macro_noise);
            local = amp * (0.62 * std::sin(world_x * freq + p0) +
                0.38 * std::cos(world_z * freq * 0.73 + p1) + 0.25 * local_noise);
            const double value = regional + local;
            return std::isfinite(value) ? static_cast<float>(std::clamp(value, -5000.0, 8000.0)) : 0.0F;
        }
        if (config.generator_version == 2U) {
        // Build the world in several scales instead of repeating sine waves. The
        // large warp prevents drainage from lining up into parallel bands while
        // preserving stable, seed-driven terrain across streamed pages.
        const double warp_x = world_x + 1600.0 * value_noise(world_x, world_z,
            config.seed ^ 0x574152505F584FULL, 7000.0);
        const double warp_z = world_z + 1600.0 * value_noise(world_x, world_z,
            config.seed ^ 0x574152505F5AULL, 7000.0);
        const double continental = fractal_noise(warp_x, warp_z, config.seed ^ 0x434F4E54494E454EULL,
            24000.0, 3, 0.55);
        const double region = fractal_noise(warp_x, warp_z, config.seed ^ 0x524547494F4E414CULL,
            6500.0, 2, 0.52);
        const double hills = fractal_noise(warp_x, warp_z, config.seed ^ 0x48494C4C535F4E4FULL,
            std::max(320.0, 4.0 / std::max(freq, 0.002)), 2, 0.52);
        const double detail = fractal_noise(warp_x, warp_z, config.seed ^ 0x44455441494C5FULL,
            48.0, 3, 0.5);
        // Continental noise controls the broad landform, while the other layers
        // add biome-sized variation and playable local relief. Avoiding a raw
        // sine term here is what removes the repeated decorative pattern.
        const double rolling_relief = std::max(28.0, std::abs(amp) * 14.0);
        const double plains = 1.0 - smoothstep(0.18, 0.72, std::abs(region));
        const double spawn_plain = std::exp(-(world_x * world_x + world_z * world_z) / (1400.0 * 1400.0));
        const double local_scale = std::clamp(1.0 - plains * 0.68 - spawn_plain * 0.82, 0.08, 1.0);
        regional = rolling_relief * (0.52 * continental + 0.26 * region + 0.08 * hills);
        local = amp * (0.72 * hills + 0.28 * detail) * local_scale;
        } else {
            // V3 combines a broad domain-warped landform with flow-like
            // incision and deposition masks. It produces buildable terraces,
            // drainage valleys and asymmetric hills without baking a finite
            // height map, so streamed page borders remain exact.
            const double warp_x = world_x + 2100.0 * fractal_noise(world_x, world_z,
                config.seed ^ 0x56335741525058ULL, 11000.0, 2, 0.52);
            const double warp_z = world_z + 2100.0 * fractal_noise(world_x, world_z,
                config.seed ^ 0x5633574152505AULL, 11000.0, 2, 0.52);
            const double continent = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x5633434F4E544EULL, 26000.0, 4, 0.54);
            const double landform = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x56334C414E4446ULL, 7200.0, 4, 0.51);
            const double ridged = 1.0 - std::abs(fractal_noise(warp_x, warp_z,
                config.seed ^ 0x56335249444745ULL, 2400.0, 3, 0.55));
            const double flow_a = std::abs(fractal_noise(warp_x + 330.0, warp_z - 190.0,
                config.seed ^ 0x5633464C4F5741ULL, 1750.0, 2, 0.58));
            const double flow_b = std::abs(fractal_noise(warp_x - 240.0, warp_z + 410.0,
                config.seed ^ 0x5633464C4F5742ULL, 980.0, 2, 0.56));
            const double channels = std::pow(std::max(0.0, 1.0 - flow_a * 2.8), 3.0) * 0.70 +
                std::pow(std::max(0.0, 1.0 - flow_b * 3.8), 4.0) * 0.30;
            const double terraces = std::round(landform * 7.0) / 7.0;
            const double terrace_mix = 0.12 * (1.0 - smoothstep(0.12, 0.72, std::abs(landform)));
            const double spawn_plain = std::exp(-(world_x * world_x + world_z * world_z) /
                (1500.0 * 1500.0));
            const double relief_scale = std::clamp(1.0 - spawn_plain * 0.78, 0.16, 1.0);
            const double rolling_relief = std::max(34.0, std::abs(amp) * 16.0);
            regional = rolling_relief * (continent * 0.46 +
                (landform + (terraces - landform) * terrace_mix) * 0.36 +
                (ridged - 0.62) * 0.17) * relief_scale;
            local = amp * (fractal_noise(warp_x, warp_z,
                config.seed ^ 0x563344455441494CULL, 96.0, 4, 0.46) * 0.42 -
                channels * 1.8) * relief_scale;
        }
    } else if (config.fixture == TerrainFixture::Ridge) {
        if (config.generator_version == terrain_generator_legacy_version) {
            const double macro_noise = value_noise(world_x, world_z, config.seed ^ 0x4D4143524FULL, 18000.0);
            const double local_noise = value_noise(world_x, world_z, config.seed ^ 0x4C4F43414CULL, 240.0);
            const double center_r = std::sin(world_x * macro_freq * 0.45 + p0) * 18000.0;
            const double distance_r = (world_z - center_r) / 12000.0;
            const double mountain_relief = std::max(120.0, relief * 1.8);
            regional = mountain_relief * 0.85 * (1.35 * std::exp(-distance_r * distance_r * 1.8) - 0.18 +
                0.12 * std::sin(world_x * macro_freq * 1.7 + p1) + 0.10 * macro_noise);
            const double center = std::sin(world_x * freq * 0.45 + p0) * 12.0;
            const double distance = (world_z - center) * freq * 0.55;
            local = amp * 0.35 * (1.35 * std::exp(-distance * distance * 1.8) - 0.25 +
                0.12 * std::sin(world_x * freq * 1.7 + p1) + 0.20 * local_noise);
        } else if (config.generator_version == 2U) {
            // A broad, warped range supplies a readable silhouette while two
            // lower-frequency noise layers break the old repeated Gaussian
            // ribbon into foothills and rock faces. Keep the origin subdued so
            // a mountainous start still has a practical first construction area.
            const double warp_x = world_x + 900.0 * value_noise(world_x, world_z,
                config.seed ^ 0x5249444745574158ULL, 6200.0);
            const double warp_z = world_z + 700.0 * value_noise(world_x, world_z,
                config.seed ^ 0x524944474557415AULL, 6200.0);
            const double range_noise = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x52414E474543454EULL, 9000.0, 1, 0.52);
            const double center = 1400.0 * std::sin(warp_x / 6200.0 + p0) + 900.0 * range_noise;
            const double cross_range = (warp_z - center) / 2800.0;
            const double ridge = std::exp(-cross_range * cross_range * 1.25);
            const double foothills = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x464F4F5448494C4CULL, 3200.0, 1, 0.54);
            const double rock_faces = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x524F434B46414345ULL, 850.0, 2, 0.50);
            const double detail = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x5249444745444554ULL, 150.0, 1, 0.48);
            const double mountain_relief = std::max(260.0, std::abs(amp) * 105.0);
            const double spawn_plain = std::exp(-(world_x * world_x + world_z * world_z) /
                (900.0 * 900.0));
            const double relief_scale = 1.0 - spawn_plain * 0.90;
            regional = mountain_relief * (1.20 * ridge - 0.22 + 0.22 * foothills) * relief_scale;
            local = amp * (16.0 * ridge * rock_faces + 2.5 * detail) * relief_scale;
        } else {
            const double warp_x = world_x + 1450.0 * fractal_noise(world_x, world_z,
                config.seed ^ 0x5633525741525058ULL, 9200.0, 3, 0.54);
            const double warp_z = world_z + 1200.0 * fractal_noise(world_x, world_z,
                config.seed ^ 0x563352574152505AULL, 9200.0, 3, 0.54);
            const double spine_noise = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x5633525350494E45ULL, 12500.0, 2, 0.55);
            const double center = spine_noise * 2100.0;
            const double cross = (warp_z - center) / 3300.0;
            const double main_ridge = std::exp(-cross * cross * 1.12);
            const double ridge_detail = 1.0 - std::abs(fractal_noise(warp_x, warp_z,
                config.seed ^ 0x5633524445544149ULL, 1900.0, 4, 0.56));
            const double drainage = std::pow(std::max(0.0, 1.0 - std::abs(fractal_noise(
                warp_x + 270.0, warp_z - 510.0, config.seed ^ 0x563352445241494EULL,
                1250.0, 3, 0.60)) * 3.1), 3.0);
            const double foothills = fractal_noise(warp_x, warp_z,
                config.seed ^ 0x563352464F4F54ULL, 4300.0, 3, 0.52);
            const double spawn_plain = std::exp(-(world_x * world_x + world_z * world_z) /
                (1100.0 * 1100.0));
            const double relief_scale = 1.0 - spawn_plain * 0.88;
            const double mountain_relief = std::max(300.0, std::abs(amp) * 112.0);
            regional = mountain_relief * (main_ridge * (0.92 + ridge_detail * 0.38) -
                0.20 + foothills * 0.17) * relief_scale;
            local = amp * (ridge_detail * 9.0 - drainage * 12.0) *
                (0.25 + main_ridge * 0.75) * relief_scale;
        }
    } else if (config.fixture == TerrainFixture::Coastal) {
        if (config.generator_version >= 3U) {
            const double along = world_z + 850.0 * fractal_noise(world_x, world_z,
                config.seed ^ 0x5633434F415354ULL, 6600.0, 3, 0.54);
            const double coast_offset = 620.0 * fractal_noise(along, 0.0,
                config.seed ^ 0x5633434F41535432ULL, 3900.0, 3, 0.56);
            const double coast_x = world_x - coast_offset;
            const double shelf = 105.0 * std::tanh(coast_x / 2400.0);
            const double dunes = std::exp(-(coast_x * coast_x) / (650.0 * 650.0)) *
                (4.0 + 5.0 * fractal_noise(world_x, world_z,
                    config.seed ^ 0x563344554E4553ULL, 210.0, 3, 0.50));
            const double hinterland = fractal_noise(world_x, world_z,
                config.seed ^ 0x563348494E5445ULL, 5200.0, 4, 0.53);
            const double estuary = std::pow(std::max(0.0, 1.0 - std::abs(fractal_noise(
                world_x, world_z, config.seed ^ 0x5633455354554152ULL, 1500.0, 2, 0.58)) * 3.5), 3.0);
            regional = shelf + std::max(24.0, std::abs(amp) * 12.0) * hinterland *
                smoothstep(-500.0, 2600.0, coast_x);
            local = dunes - estuary * 7.0 * smoothstep(-200.0, 1600.0, coast_x);
        } else {
        const double macro_noise = value_noise(world_x, world_z, config.seed ^ 0x4D4143524FULL, 18000.0);
        const double local_noise = value_noise(world_x, world_z, config.seed ^ 0x4C4F43414CULL, 240.0);
        const double beach = world_x * 0.08 * std::exp(-(world_x * world_x) / (400.0 * 400.0));
        const double shelf = 120.0 * std::tanh(world_x / 3200.0);
        regional = shelf + relief * 0.18 * std::sin(world_z * macro_freq * 0.8 + p0) +
            relief * 0.10 * std::cos(world_x * macro_freq * 1.7 + p1) + 14.0 * macro_noise;
        local = beach + amp * 0.22 * std::sin(world_z * freq * 0.8 + p0) +
            amp * 0.12 * std::cos(world_x * freq * 1.7 + p1) + amp * 0.18 * local_noise;
        }
    } else {
        if (config.generator_version >= 3U) {
            const double meander = 210.0 * fractal_noise(world_z, world_z * 0.17,
                config.seed ^ 0x56335249564552ULL, 2100.0, 3, 0.56);
            const double river_distance = world_x - meander;
            const double floodplain = std::exp(-(river_distance * river_distance) / (410.0 * 410.0));
            const double channel = std::exp(-(river_distance * river_distance) / (74.0 * 74.0));
            const double valley_sides = std::min(42.0, std::abs(river_distance) * 0.026);
            const double terraces = std::floor(valley_sides / 5.5) * 5.5;
            const double basin_noise = fractal_noise(world_x, world_z,
                config.seed ^ 0x56335256414C4C59ULL, 3600.0, 3, 0.52);
            const double alluvium = fractal_noise(world_x, world_z,
                config.seed ^ 0x5633414C4C555649ULL, 260.0, 3, 0.48);
            regional = 18.0 + valley_sides + (terraces - valley_sides) * 0.28 + basin_noise * 8.0;
            local = -channel * 24.0 - floodplain * 4.0 + alluvium * amp * 0.22;
        } else {
        const double macro_noise = value_noise(world_x, world_z, config.seed ^ 0x4D4143524FULL, 18000.0);
        const double local_noise = value_noise(world_x, world_z, config.seed ^ 0x4C4F43414CULL, 240.0);
        // Keep the river corridor broad and buildable: a shallow, smooth basin
        // gives water a readable route without turning the valley walls into
        // cliffs that make early construction frustrating.
        const double valley = -26.0 * std::exp(-(world_x * world_x) / (140.0 * 140.0));
        regional = 24.0 + valley + relief * 0.02 * std::cos(world_z * macro_freq * 0.55 + p1) + 2.0 * macro_noise;
        local = std::abs(world_x) * 0.02 * std::exp(-(world_x * world_x) / (700.0 * 700.0)) +
            amp * 0.16 * std::cos(world_z * freq * 0.55 + p1) - amp * 0.35 * std::exp(-(world_x * world_x) * 0.006) +
            amp * 0.08 * local_noise;
        }
    }
    const double value = regional + local;
    if (!std::isfinite(value)) return 0.0f;
    return static_cast<float>(std::clamp(value, -5000.0, 8000.0));
}

float TerrainHeightfield::sample_generated_height(double world_x, double world_z) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || config_.sample_spacing <= 0.0) return 0.0f;
    const auto sample_x = static_cast<std::int64_t>(std::llround(world_x / config_.sample_spacing));
    const auto sample_z = static_cast<std::int64_t>(std::llround(world_z / config_.sample_spacing));
    // This inspection API exposes the canonical generator rather than the
    // render acceleration lattice. Page generation below is free to use the
    // lattice because edited pages remain authoritative once materialized.
    if (blueprint_ != nullptr) {
        return clamp_blueprint_height(*blueprint_,
            static_cast<double>(sample_x) * config_.sample_spacing,
            static_cast<double>(sample_z) * config_.sample_spacing,
            terrain_generator_is_expansive(config_.generator_version));
    }
    return generated_height(sample_x, sample_z);
}

bool TerrainHeightfield::fixed_water_connected(double world_x, double world_z) const noexcept {
    if (fixed_water_source_) return fixed_water_source_->fixed_water_connected(world_x, world_z);
    try {
        using Sample = FixedWaterConnectivity::Sample;
        std::lock_guard lock(fixed_water_mutex_);
        if (!fixed_water_connectivity_ || fixed_water_connectivity_->edit_revision != fixed_water_edit_revision_) {
            auto result = std::make_shared<FixedWaterConnectivity>();
            result->edit_revision = fixed_water_edit_revision_;
            const bool coast = terrain_generator_is_japanese_coast(config_.generator_version);
            const double water_level = coast ? config_.water_level : hachiyo_water_level;
            std::unordered_set<Sample, FixedWaterConnectivity::Hash> candidates;
            const auto stride = static_cast<std::int64_t>(config_.resolution - 1U);
            const auto append = [&](const auto& pages) {
                for (const auto& [coord, page] : pages) {
                    if (!page.edited || page.resolution != config_.resolution ||
                        page.heights.size() != static_cast<std::size_t>(config_.resolution) * config_.resolution) continue;
                    for (std::uint32_t z = 0U; z < page.resolution; ++z) {
                        for (std::uint32_t x = 0U; x < page.resolution; ++x) {
                            const auto height = page.heights[static_cast<std::size_t>(z) * page.resolution + x];
                            if (!std::isfinite(height) || height > water_level) continue;
                            const Sample sample{static_cast<std::int64_t>(coord.x) * stride + x,
                                static_cast<std::int64_t>(coord.z) * stride + z};
                            // The page on a shared edge may no longer own that
                            // sample after streaming. Use the same physical
                            // sampler as every water mesh and terrain query.
                            if (sample_render_height(static_cast<double>(sample.x) * config_.sample_spacing,
                                    static_cast<double>(sample.z) * config_.sample_spacing) <= water_level)
                                candidates.insert(sample);
                        }
                    }
                }
            };
            append(pages_);
            append(stored_pages_);
            std::vector<Sample> pending;
            pending.reserve(candidates.size());
            // Match the NE--SW diagonal used by the actual terrain triangles.
            // Opposite corners across the other diagonal do not meet through
            // an otherwise dry saddle merely because they touch a grid cell.
            constexpr std::array<std::array<int, 2>, 6> offsets{{
                {{0,-1}},{{1,-1}},{{-1,0}},
                {{1,0}},{{-1,1}},{{0,1}}}};
            const auto seed = [&](Sample sample) {
                if (result->connected.insert(sample).second) pending.push_back(sample);
            };
            const auto originally_wet = [&](Sample sample) {
                if (coast) {
                    const double x = static_cast<double>(sample.x) * config_.sample_spacing;
                    const double z = static_cast<double>(sample.z) * config_.sample_spacing;
                    return x <= japanese_coast_x_for_config(config_,z);
                }
                return generated_height(sample.x,sample.z) < water_level;
            };
            for (const auto sample : candidates) {
                const double x = static_cast<double>(sample.x) * config_.sample_spacing;
                const double z = static_cast<double>(sample.z) * config_.sample_spacing;
                if (originally_wet(sample)) { seed(sample); continue; }
                // A new channel may touch an unedited water grid node without
                // changing that node itself.
                if (coast && x > japanese_coast_x_for_config(config_, z) +
                        2.0 * config_.sample_spacing) continue;
                for (const auto& offset : offsets) {
                    const Sample neighbor{sample.x + offset[0], sample.z + offset[1]};
                    const double nx = static_cast<double>(neighbor.x) * config_.sample_spacing;
                    const double nz = static_cast<double>(neighbor.z) * config_.sample_spacing;
                    if (originally_wet(neighbor) && sample_render_height(nx, nz) <= water_level) {
                        seed(sample);
                        break;
                    }
                }
            }
            for (std::size_t cursor = 0U; cursor < pending.size(); ++cursor) {
                const auto sample = pending[cursor];
                for (const auto& offset : offsets) {
                    const Sample next{sample.x + offset[0], sample.z + offset[1]};
                    if (candidates.contains(next)) seed(next);
                }
            }
            fixed_water_connectivity_ = std::move(result);
        }
        const double sample_x = world_x / config_.sample_spacing;
        const double sample_z = world_z / config_.sample_spacing;
        const double gx = std::floor(sample_x);
        const double gz = std::floor(sample_z);
        constexpr double limit = static_cast<double>(std::numeric_limits<std::int64_t>::max() / 2);
        if (!std::isfinite(gx) || !std::isfinite(gz) || std::abs(gx) >= limit || std::abs(gz) >= limit)
            return false;
        const auto x = static_cast<std::int64_t>(gx), z = static_cast<std::int64_t>(gz);
        const bool first_triangle = (sample_x-gx)+(sample_z-gz) <= 1.0;
        const std::array<Sample,3> corners = first_triangle ?
            std::array<Sample,3>{{{x,z},{x+1,z},{x,z+1}}} :
            std::array<Sample,3>{{{x+1,z},{x,z+1},{x+1,z+1}}};
        for (const auto corner : corners)
            if (fixed_water_connectivity_->connected.contains(corner)) return true;
    } catch (...) {
        // Sampling is noexcept. If the derived cache cannot be allocated,
        // conservatively keep disconnected edited ground dry.
    }
    return false;
}

TerrainAuthoredSurfaceSample TerrainHeightfield::apply_fixed_water_edits(
    TerrainAuthoredSurfaceSample surface, double world_x, double world_z) const noexcept {
    // The recipe remains immutable for saved worlds. Player edits own the
    // physical surface, including reclaimed land and excavated sea beds.
    const auto coord=page_coord(world_x,world_z);
    const auto* resident=find_page(coord);
    const auto stored=stored_pages_.find(coord);
    if ((resident && resident->edited) ||
        (stored!=stored_pages_.end() && stored->second.edited)) {
        surface.terrain_height=sample_render_height(world_x,world_z);
        surface.water=surface.terrain_height<=surface.water_surface &&
            (surface.water || fixed_water_connected(world_x,world_z));
        if(surface.water) {
            surface.water_kind=terrain_generator_is_japanese_coast(config_.generator_version) ?
                TerrainWaterKind::Ocean : TerrainWaterKind::River;
            surface.land_cover=TerrainLandCover::Water;
        } else if(surface.land_cover==TerrainLandCover::Water) {
            surface.land_cover=TerrainLandCover::OpenLand;
        }
    }
    return surface;
}

TerrainAuthoredSurfaceSample TerrainHeightfield::sample_authored_surface(
    double world_x, double world_z) const noexcept {
    if (terrain_generator_is_japanese_coast(config_.generator_version)) {
        return apply_fixed_water_edits(japanese_coast_sample(config_,world_x,world_z), world_x, world_z);
    }
    if (natural_ && std::isfinite(world_x) && std::isfinite(world_z)) {
        const auto sample = natural_->sample(world_x, world_z);
        return {true, sample.is_water, sample.water_kind, sample.height,
            sample.water_surface_height, sample.wetness, sample.landform,
            sample.land_cover, sample.river_bank_distance};
    }
    if (config_.generator_version == terrain_generator_new200k_version &&
        std::isfinite(world_x) && std::isfinite(world_z)) {
        const double height = new200k_height(world_x, world_z);
        const bool water = height < new200k_water_level;
        const double distance = std::abs(world_x - new200k_river_x(world_z));
        return {true, water, water ? TerrainWaterKind::River : TerrainWaterKind::None,
            height, new200k_water_level, .65, TerrainLandform::Terrace,
            water ? TerrainLandCover::Water : world_z > 1240 ? TerrainLandCover::Forest :
                distance < 48 ? TerrainLandCover::RiparianForest : TerrainLandCover::OpenLand,
            distance - 29.0};
    }
    if (terrain_fixture_is_japan(config_.fixture)) {
        const bool full = config_.fixture == TerrainFixture::JapanFull;
        const double height = full ? japan_full_height(world_x, world_z) :
            japan_playable_height(world_x, world_z);
        const bool water = full ? japan_full_water(world_x, world_z) :
            japan_playable_water(world_x, world_z);
        double moisture = 0.55;
        TerrainLandCover cover = water ? TerrainLandCover::Water :
            height > (full ? 1'800.0 : 55.0) ? TerrainLandCover::Rock :
            height > (full ? 650.0 : 22.0) ? TerrainLandCover::Forest :
            height > (full ? 120.0 : 8.0) ? TerrainLandCover::Grassland : TerrainLandCover::OpenLand;
        if (full && !water) cover = japan_full_land_cover(world_x, world_z, height, moisture);
        return {true, water, water ? TerrainWaterKind::Ocean : TerrainWaterKind::None,
            height, 0.0, moisture, height > (full ? 650.0 : 22.0) ? TerrainLandform::Mountain :
                TerrainLandform::Terrace, cover, water ? -8.0 : 8.0};
    }
    if (terrain_generator_is_hachiyo(config_.generator_version) &&
        std::isfinite(world_x) && std::isfinite(world_z)) {
        const double h = config_.generator_version == terrain_generator_alpine_hachiyo_version ?
            hachiyo_alpine_height(world_x, world_z) :
            config_.generator_version == terrain_generator_landform_hachiyo_version ?
            hachiyo_landform_height(world_x, world_z) : hachiyo_height(world_x, world_z);
        const bool water = h < hachiyo_water_level;
        const double river = std::abs(world_x - hachiyo_river_x(world_z));
        const double signed_bank_distance = std::min(
            river - hachiyo_river_water_bank_radius,
            hachiyo_coast_x(world_z) - world_x - hachiyo_coast_water_bank_offset);
        const bool woodland=h>1.0 || std::sin(world_x/310.0)+std::cos(world_z/390.0)+
            .5*std::sin((world_x+world_z)/180.0)>.85;
        const bool settled=hachiyo_settled_ground(world_x,world_z);
        // Floating remainder keeps this read-only API safe for any finite coordinate.
        // Both axes affect the checker; a multiple of the modulus made long stripes.
        const double field=std::fmod(std::floor(world_x/160.0),5.0)+
            3.0*std::fmod(std::floor(world_z/128.0),5.0);
        const auto cover = water ? TerrainLandCover::Water : settled && h<1.0 ?
            TerrainLandCover::OpenLand : woodland ?
            TerrainLandCover::Forest : river < 160.0 ? TerrainLandCover::RiparianForest :
            std::abs(std::fmod(field,5.0))<2.0 ? TerrainLandCover::OpenLand : TerrainLandCover::Grassland;
        return apply_fixed_water_edits({true, water,
            water ? TerrainWaterKind::River : TerrainWaterKind::None,
            h, hachiyo_water_level, river < 160.0 ? .9 : .45,
            h > 14.0 ? TerrainLandform::Foothill : TerrainLandform::Terrace, cover,
            signed_bank_distance}, world_x, world_z);
    }
    if (blueprint_ == nullptr || !std::isfinite(world_x) || !std::isfinite(world_z)) return {};
    const auto& origin = blueprint_->start_site().center;
    const double canonical_x = world_x + origin.x;
    const double canonical_z = world_z + origin.z;
    if (!blueprint_contains_authored_point(*blueprint_, canonical_x, canonical_z)) {
        if (!terrain_generator_is_expansive(config_.generator_version))
            return {};
        const double half = blueprint_authored_half_extent(*blueprint_);
        const double dx = canonical_x - std::clamp(canonical_x, -half, half);
        const double dz = canonical_z - std::clamp(canonical_z, -half, half);
        const double outside_distance = std::hypot(dx, dz);
        const auto biome = expansive_biome(canonical_x, canonical_z, config_.seed);
        TerrainLandform landform = biome.mountain > 0.65 ? TerrainLandform::Mountain :
            biome.mountain > 0.35 ? TerrainLandform::Foothill : TerrainLandform::Terrace;
        TerrainLandCover cover = biome.mountain > 0.80 && biome.moisture < 0.65 ?
            TerrainLandCover::Rock : biome.moisture > 0.57 ?
                TerrainLandCover::Forest : biome.moisture > 0.40 ?
                    TerrainLandCover::SparseForest : TerrainLandCover::OpenLand;
        if (outside_distance < 4'096.0) {
            // Preserve the atlas edge's cover while the new physical relief
            // gradually grows away from that exact shared boundary.
            const auto nearest = blueprint_->sample_preview(
                std::clamp(canonical_x, -half, half),
                std::clamp(canonical_z, -half, half));
            const double transition = smoothstep(1'024.0, 4'096.0,
                outside_distance);
            if (transition < 0.5) cover = nearest.water ?
                TerrainLandCover::OpenLand : nearest.land_cover;
        }
        return {true, false, TerrainWaterKind::None,
            clamp_blueprint_height(*blueprint_, world_x, world_z, true),
            config_.water_level, biome.moisture, landform, cover,
            outside_distance + 128.0};
    }
    const auto sample = blueprint_->sample_preview(canonical_x, canonical_z);
    if (!std::isfinite(sample.design_height) || !std::isfinite(sample.water_surface)) return {};
    return {true, sample.water, sample.water_kind, sample.design_height, sample.water_surface,
        sample.moisture, sample.landform, sample.land_cover, sample.river_bank_distance};
}

TerrainOverviewSurfaceSample TerrainHeightfield::sample_landscape_surface(
    double world_x, double world_z) const noexcept {
    // No presentation-only grading: collision, construction, water clipping
    // and every terrain LOD now derive from the same continuous V6 surface.
    TerrainOverviewSurfaceSample result{};
    result.authored = sample_authored_surface(world_x, world_z);
    result.height = sample_render_height(world_x, world_z);
    return result;
}

TerrainOverviewSurfaceSample TerrainHeightfield::sample_overview_surface(
    double world_x, double world_z) const noexcept {
    TerrainOverviewSurfaceSample result{};
    result.authored = sample_authored_surface(world_x, world_z);
    const auto resident = sample_height(world_x, world_z);
    if (resident.status == TerrainSampleStatus::InvalidCoordinate) return result;
    if (resident.status == TerrainSampleStatus::Resident && std::isfinite(resident.height)) {
        result.height = static_cast<float>(resident.height);
        return result;
    }
    const auto coord = page_coord(world_x, world_z);
    if (const auto stored = stored_pages_.find(coord);
        stored != stored_pages_.end() && stored->second.edited && page_is_sampleable(stored->second)) {
        const auto height = sample_page_height(stored->second, page_extent_, world_x, world_z);
        if (std::isfinite(height)) {
            result.height = static_cast<float>(height);
            return result;
        }
    }
    if (result.authored.available && std::isfinite(result.authored.terrain_height)) {
        result.height = static_cast<float>(result.authored.terrain_height);
        return result;
    }
    if (blueprint_ != nullptr) {
        result.height = clamp_blueprint_height(*blueprint_, world_x, world_z,
            terrain_generator_is_expansive(config_.generator_version));
        return result;
    }
    result.height = sample_render_height(world_x, world_z);
    return result;
}

TerrainSuggestedStart TerrainHeightfield::suggested_start() const noexcept {
    if(terrain_generator_is_japanese_coast(config_.generator_version))
        return {true,0.0,0.0,japanese_coast_sample(config_,0.0,0.0).terrain_height};
    if (natural_) return {natural_->stats().start_valid, 0.0, 0.0, natural_->stats().start_height};
    if (terrain_fixture_is_japan(config_.fixture)) {
        const bool full = config_.fixture == TerrainFixture::JapanFull;
        const double x = full ? japan_full_world_x(139.76) :
            japan_playable_world_x(139.76);
        const double z = full ? japan_full_world_z(35.68) :
            japan_playable_world_z(35.68);
        return {true, x, z, full ? japan_full_height(x, z) : japan_playable_height(x, z)};
    }
    if (blueprint_ == nullptr) return {};
    const auto& start = blueprint_->start_site();
    if (!std::isfinite(start.center.x) || !std::isfinite(start.center.z) ||
        !std::isfinite(start.elevation)) return {};
    return {true, 0.0, 0.0, start.elevation};
}

std::vector<TerrainAuthoredRiverPoint> TerrainHeightfield::authored_river_centerline() const {
    const auto waterways = authored_waterways();
    return waterways.empty() ? std::vector<TerrainAuthoredRiverPoint>{} : waterways.front().centerline;
}

std::vector<TerrainAuthoredWaterway> TerrainHeightfield::authored_waterways() const {
    std::vector<TerrainAuthoredWaterway> result;
    if (natural_) {
        const auto& start = natural_->stats();
        result.reserve(natural_->rivers().size());
        for (const auto& segment : natural_->rivers()) {
            TerrainAuthoredWaterway waterway{};
            waterway.main_channel = true;
            // Core width is a bank radius; authored ribbons use full wet width.
            waterway.centerline = {{segment.x0 - start.start_offset_x,
                segment.z0 - start.start_offset_z, segment.surface0, segment.width * 1.6},
                {segment.x1 - start.start_offset_x, segment.z1 - start.start_offset_z,
                segment.surface1, segment.width * 1.6}};
            result.push_back(std::move(waterway));
        }
        return result;
    }
    if (config_.generator_version == terrain_generator_new200k_version) {
        TerrainAuthoredWaterway river;river.main_channel=true;
        for(double z=-1024;z<=3072;z+=16)
            river.centerline.push_back({new200k_river_x(z),z,new200k_water_level,58.0});
        result.push_back(std::move(river));
        return result;
    }
    if (terrain_generator_is_hachiyo(config_.generator_version)) {
        TerrainAuthoredWaterway river{};
        river.main_channel=true;
        for (double z=-512.0;z<=hachiyo_depth+512.0;z+=64.0)
            river.centerline.push_back({hachiyo_river_x(z),z,hachiyo_water_level,144.0});
        result.push_back(std::move(river));
        return result;
    }
    if (blueprint_ == nullptr || blueprint_->rivers().empty()) return result;
    const auto& origin = blueprint_->start_site().center;
    const auto append = [&](const std::vector<TerrainSplinePoint>& source,
        bool main_channel, double elevation_offset, double width_scale) {
        TerrainAuthoredWaterway waterway{};
        waterway.main_channel = main_channel;
        waterway.centerline.reserve(source.size());
        for (const auto& point : source) {
            if (!std::isfinite(point.position.x) || !std::isfinite(point.position.z) ||
                !std::isfinite(point.elevation) || !std::isfinite(point.width)) continue;
            double width = point.width * width_scale;
            if (!main_channel) {
                const auto& mouth = source.back().position;
                const double mouth_distance = std::hypot(
                    point.position.x - mouth.x, point.position.z - mouth.z);
                const double spread = config_.generator_version >=
                    terrain_generator_erosion_blueprint_version ?
                    42.0 * (1.0 - smoothstep(40.0, 220.0, mouth_distance)) : 0.0;
                width = (std::clamp(width, 6.0, 18.0) + spread) *
                    smoothstep(0.38, 0.56, point.longitudinal);
            }
            if (width <= 0.05) continue;
            waterway.centerline.push_back({point.position.x - origin.x,
                point.position.z - origin.z, point.elevation + elevation_offset, width});
        }
        if (waterway.centerline.size() >= 2U) result.push_back(std::move(waterway));
    };
    append(blueprint_->rivers().front().centerline, true, 0.0, 1.0);
    for (std::size_t index = 1U; index < blueprint_->valleys().size(); ++index) {
        append(blueprint_->valleys()[index].centerline, false, -2.9, 0.10);
    }
    return result;
}

std::vector<TerrainAuthoredLake> TerrainHeightfield::authored_lakes() const {
    std::vector<TerrainAuthoredLake> result;
    if (blueprint_ == nullptr) return result;
    const auto& origin = blueprint_->start_site().center;
    result.reserve(blueprint_->lakes().size());
    for (const auto& lake : blueprint_->lakes()) {
        if (!std::isfinite(lake.center.x) || !std::isfinite(lake.center.z) ||
            !std::isfinite(lake.major_radius) || !std::isfinite(lake.minor_radius) ||
            !std::isfinite(lake.major_axis.x) || !std::isfinite(lake.major_axis.z) ||
            !std::isfinite(lake.water_surface) ||
            lake.major_radius <= 0.0 || lake.minor_radius <= 0.0) continue;
        result.push_back({lake.center.x - origin.x, lake.center.z - origin.z,
            lake.major_radius, lake.minor_radius,
            std::atan2(lake.major_axis.z, lake.major_axis.x), lake.water_surface, lake.shoreline_width});
    }
    return result;
}

float overview_height(const TerrainConfig& config, double world_x, double world_z) noexcept {
    return procedural_height(config, world_x, world_z);
}

float TerrainHeightfield::generated_height(std::int64_t sample_x, std::int64_t sample_z) const noexcept {
    const double x = static_cast<double>(sample_x) * config_.sample_spacing;
    const double z = static_cast<double>(sample_z) * config_.sample_spacing;
    if (natural_) return static_cast<float>(natural_->sample(x, z).height);
    if (blueprint_ != nullptr) {
        float cached = 0.0F;
        if (blueprint_height_cache_ != nullptr && blueprint_height_cache_->sample(x, z, cached)) return cached;
        // The camera collision footprint queries the same lattice vertices
        // every frame while looking across the V13 authored atlas. Its exact
        // Blueprint fallback is expensive, especially along river banks where
        // the coarse height cache deliberately declines interpolation. Keep a
        // small per-thread cache of only immutable generated samples; resident
        // and edited heights are still selected before this function.
        if (terrain_generator_is_expansive(config_.generator_version)) {
            struct Entry {
                std::int64_t x = 0, z = 0;
                std::uint64_t seed = 0, spacing = 0;
                TerrainBlueprintPreset preset = TerrainBlueprintPreset::RiverTerrace;
                float height = 0.0F;
                bool valid = false;
            };
            thread_local std::array<Entry, 256U> entries{};
            const auto spacing = std::bit_cast<std::uint64_t>(config_.sample_spacing);
            const auto slot = hash_grid(sample_x, sample_z, config_.seed) & (entries.size() - 1U);
            auto& entry = entries[slot];
            if (entry.valid && entry.x == sample_x && entry.z == sample_z &&
                entry.seed == config_.seed && entry.spacing == spacing &&
                entry.preset == config_.blueprint_preset) return entry.height;
            const auto height = clamp_blueprint_height(*blueprint_, x, z, true);
            entry = {sample_x, sample_z, config_.seed, spacing,
                config_.blueprint_preset, height, true};
            return height;
        }
        return clamp_blueprint_height(*blueprint_, x, z,
            terrain_generator_is_expansive(config_.generator_version));
    }
    return procedural_height(config_, x, z);
}

TerrainPage TerrainHeightfield::generate_page(TerrainPageCoord coord) const {
    TerrainPage page{coord, config_.resolution, config_.sample_spacing};
    const auto count = static_cast<std::size_t>(config_.resolution) * config_.resolution;
    page.heights.resize(count);
    if (natural_ || blueprint_ != nullptr || terrain_fixture_is_japan(config_.fixture) ||
        config_.generator_version == terrain_generator_new200k_version ||
        terrain_generator_is_japanese_coast(config_.generator_version)) {
        page.authored_bank_distances.resize(count);
        page.authored_water_surfaces.resize(count);
        page.authored_land_covers.resize(count);
        page.authored_flags.resize(count);
    }
    const auto stride = static_cast<std::int64_t>(config_.resolution - 1U);
    const auto base_x = static_cast<std::int64_t>(coord.x) * stride;
    const auto base_z = static_cast<std::int64_t>(coord.z) * stride;
    const bool coast = terrain_generator_is_japanese_coast(config_.generator_version);
    const bool combined_sample = natural_ || (!blueprint_ &&
        !config_.diagnostic_hills_enabled && !config_.diagnostic_tilt_enabled &&
        (terrain_fixture_is_japan(config_.fixture) ||
            config_.generator_version == terrain_generator_new200k_version ||
            terrain_generator_is_hachiyo(config_.generator_version)));
    for (std::uint32_t z = 0; z < config_.resolution; ++z) {
        const auto sample_z = base_z + z;
        const auto coast_row = coast ?
            japanese_coast_row(config_, static_cast<double>(sample_z) * config_.sample_spacing) :
            JapaneseCoastRow{};
        for (std::uint32_t x = 0; x < config_.resolution; ++x) {
            const auto index = static_cast<std::size_t>(z) * config_.resolution + x;
            const auto sample_x = base_x + x;
            TerrainAuthoredSurfaceSample authored{};
            if (coast) {
                const double world_x = static_cast<double>(sample_x) * config_.sample_spacing;
                const double world_z = static_cast<double>(sample_z) * config_.sample_spacing;
                const auto generated = japanese_coast_sample_on_row(config_, world_x, coast_row);
                // Height is always the immutable recipe, even where an edited
                // neighbouring page owns the metadata query at a shared edge.
                page.heights[index] = static_cast<float>(generated.terrain_height);
                authored = apply_fixed_water_edits(generated, world_x, world_z);
            } else if (combined_sample && !page.authored_flags.empty()) {
                // Here the authored recipe owns the height too. Reuse the
                // same sample instead of evaluating the procedural relief twice.
                authored = sample_authored_surface(
                    static_cast<double>(sample_x) * config_.sample_spacing,
                    static_cast<double>(sample_z) * config_.sample_spacing);
                page.heights[index] = static_cast<float>(authored.terrain_height);
            } else {
                page.heights[index] = generated_height(sample_x, sample_z);
                if (!page.authored_flags.empty())
                    authored = sample_authored_surface(
                        static_cast<double>(sample_x) * config_.sample_spacing,
                        static_cast<double>(sample_z) * config_.sample_spacing);
            }
            if (!page.authored_flags.empty()) {
                page.authored_bank_distances[index] = static_cast<float>(
                    authored.available ? authored.river_bank_distance : 0.0);
                page.authored_water_surfaces[index] = static_cast<float>(authored.water_surface);
                page.authored_land_covers[index] = static_cast<std::uint8_t>(authored.land_cover);
                page.authored_flags[index] = static_cast<std::uint8_t>(
                    (authored.available ? 1U : 0U) | (authored.water ? 2U : 0U) |
                    (static_cast<std::uint8_t>(authored.landform) << 2U) |
                    (static_cast<std::uint8_t>(authored.water_kind) << 6U));
            }
        }
    }
    if (!page.validate()) throw std::runtime_error("procedural terrain generator produced an invalid page");
    return page;
}

TerrainPage TerrainHeightfield::generate_page_copy(TerrainPageCoord coord) const {
    return generate_page(coord);
}

std::shared_ptr<const TerrainHeightfield> TerrainHeightfield::render_snapshot(
    TerrainPageCoord tile, std::uint32_t tile_size, std::uint32_t edited_halo_pages,
    std::uint32_t render_step) const {
    if (tile_size == 0U || tile_size > 4U || edited_halo_pages > 4U)
        throw std::invalid_argument("invalid terrain render snapshot request");
    auto snapshot = std::make_shared<TerrainHeightfield>(config_);
    // Only the requested tile is dense. Even a tiny-spacing physical halo
    // must never enumerate millions of absent page coordinates.
    for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
        for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
            const auto x = static_cast<std::int64_t>(tile.x) + dx;
            const auto z = static_cast<std::int64_t>(tile.z) + dz;
            if (x > std::numeric_limits<std::int32_t>::max() ||
                z > std::numeric_limits<std::int32_t>::max())
                throw std::invalid_argument("terrain render snapshot target is out of range");
            const TerrainPageCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            const auto* source = find_page(coord);
            if (source == nullptr) throw std::invalid_argument("terrain render snapshot target is not resident");
            snapshot->pages_.emplace(coord, *source);
        }
    }
    for (const auto* source : render_edited_dependencies(tile, tile_size, render_step, edited_halo_pages)) {
        if (!snapshot->pages_.contains(source->coord))
            snapshot->stored_pages_.emplace(source->coord, *source);
    }
    if (terrain_generator_is_japanese_coast(config_.generator_version) ||
        terrain_generator_is_hachiyo(config_.generator_version)) {
        const double water_level = terrain_generator_is_japanese_coast(config_.generator_version) ?
            config_.water_level : hachiyo_water_level;
        const auto has_low_edit = [&](const auto& pages) {
            return std::any_of(pages.begin(), pages.end(), [&](const auto& entry) {
                const auto& page = entry.second;
                return page.edited && std::any_of(page.heights.begin(), page.heights.end(),
                    [&](float height) { return height <= water_level; });
            });
        };
        if (has_low_edit(snapshot->pages_) || has_low_edit(snapshot->stored_pages_)) {
            // The connected ocean may be outside this tile's normal rendering
            // halo. The shared world snapshot is immutable and cached by the
            // owner; building its connectivity remains on the worker.
            snapshot->fixed_water_source_ = fixed_water_source_ ? fixed_water_source_ : render_world_snapshot();
        }
    }
    snapshot->publish_pages();
    return snapshot;
}

std::shared_ptr<const TerrainHeightfield> TerrainHeightfield::render_world_snapshot() const {
    std::lock_guard lock(world_snapshot_mutex_);
    // Cached hashes only visit edited-page heights after invalidation. Do not
    // use water_input_checksum(), which rehashes every resident height/metadata.
    const auto content_hash = render_content_hash();
    if (world_snapshot_ && world_snapshot_content_hash_ == content_hash &&
        world_snapshot_->render_revision_ == render_revision_ && world_snapshot_->config_ == config_ &&
        world_snapshot_->pages_.size() == pages_.size()) {
        // Exact set comparison: even equal-sized residency replacements must
        // never return the old camera footprint. No height arrays are scanned.
        const auto cached_pages = world_snapshot_->resident_pages();
        if (std::equal(page_views_.begin(), page_views_.end(), cached_pages.begin(),
                [](const auto* a, const auto* b) { return a->coord == b->coord; }))
            return world_snapshot_;
    }
    world_snapshot_ = std::make_shared<TerrainHeightfield>(*this);
    world_snapshot_content_hash_ = content_hash;
    return world_snapshot_;
}

std::int64_t TerrainHeightfield::render_normal_sample_step(std::uint32_t render_step) const noexcept {
    const auto step = render_step == 0U ? (config_.resolution >= 33U ? 2U : 1U) : render_step;
    const bool continuous = natural_ != nullptr || terrain_generator_is_hachiyo(config_.generator_version) ||
        terrain_generator_is_blueprint(config_.generator_version);
    const double metres = continuous ? 8.0 : step >= 8U ? 96.0 : step >= 4U ? 32.0 : 0.0;
    return metres > 0.0 ? std::max<std::int64_t>(continuous ? 1 : step,
        static_cast<std::int64_t>(std::llround(metres / std::max(1.0e-6, config_.sample_spacing)))) : step;
}

std::int64_t TerrainHeightfield::render_shore_sample_step() const noexcept {
    const auto preset = terrain_material_preset(config_.fixture);
    const double width = std::max({preset.ocean_shore_width, preset.lake_shore_width, 22.F});
    // This exceeds the entire addressable source grid. Saturation prevents
    // out-of-range float-to-integer conversions for tiny valid spacings;
    // probes outside that grid are skipped by the renderer.
    constexpr std::int64_t maximum_step = std::int64_t{1} << 48U;
    return static_cast<std::int64_t>(std::clamp(std::ceil(width /
        (4.0 * config_.sample_spacing)), 1.0, static_cast<double>(maximum_step)));
}

std::uint64_t TerrainHeightfield::render_dependency_halo_pages(std::uint32_t render_step) const noexcept {
    auto reach = std::max<std::int64_t>(1, render_normal_sample_step(render_step));
    const bool unauthored_dry = config_.generator_version <= terrain_generator_current_version &&
        !terrain_has_standing_water(config_.fixture);
    if (!unauthored_dry) reach = std::max(reach, 4 * render_shore_sample_step());
    // Source-grid arithmetic covers exact positive-boundary probes without
    // dividing by a potentially subnormal physical page extent.
    const auto pages = static_cast<std::uint64_t>(reach) / (config_.resolution - 1U) + 1U;
    // A larger radius cannot add an addressable page. Sparse traversal below
    // makes this conservative full-domain bound cheap even for tiny spacing.
    return std::min(pages, std::uint64_t{1} << 32U);
}

std::vector<const TerrainPage*> TerrainHeightfield::render_edited_dependencies(
    TerrainPageCoord tile, std::uint32_t tile_size, std::uint32_t render_step,
    std::uint32_t minimum_halo_pages, std::size_t* examined_entries) const {
    if (examined_entries != nullptr) *examined_entries = 0U;
    const auto halo = static_cast<std::int64_t>(std::max<std::uint64_t>(
        minimum_halo_pages, render_dependency_halo_pages(render_step)));
    const auto low_x = std::max(static_cast<std::int64_t>(tile.x) - halo,
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()));
    const auto low_z = std::max(static_cast<std::int64_t>(tile.z) - halo,
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()));
    const auto high_x = std::min(static_cast<std::int64_t>(tile.x) + tile_size + halo,
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1);
    const auto high_z = std::min(static_cast<std::int64_t>(tile.z) + tile_size + halo,
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1);
    const auto width = static_cast<std::uint64_t>(high_x - low_x);
    const auto height = static_cast<std::uint64_t>(high_z - low_z);
    const auto entries = pages_.size() + stored_pages_.size();
    std::vector<const TerrainPage*> result;
    // Division avoids overflow when a halo spans all 2^32 coordinates.
    if (height != 0U && width <= entries / height) {
        for (auto z = low_z; z < high_z; ++z) for (auto x = low_x; x < high_x; ++x) {
            if (examined_entries != nullptr) ++*examined_entries;
            const TerrainPageCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            const TerrainPage* page = find_page(coord);
            if (page == nullptr) {
                if (const auto found = stored_pages_.find(coord); found != stored_pages_.end())
                    page = &found->second;
            }
            if (page != nullptr && page->edited) result.push_back(page);
        }
    } else {
        const auto append = [&](const auto& pages) {
            for (const auto& [coord, page] : pages) {
                if (examined_entries != nullptr) ++*examined_entries;
                if (page.edited && coord.x >= low_x && coord.x < high_x &&
                    coord.z >= low_z && coord.z < high_z) result.push_back(&page);
            }
        };
        append(pages_);
        append(stored_pages_);
    }
    std::sort(result.begin(), result.end(), [](const auto* a, const auto* b) {
        return a->coord.z != b->coord.z ? a->coord.z < b->coord.z : a->coord.x < b->coord.x;
    });
    return result;
}

std::uint64_t TerrainHeightfield::render_dependency_hash(TerrainPageCoord coord) const noexcept {
    const TerrainPage* page = find_page(coord);
    if (page == nullptr) {
        if (const auto stored = stored_pages_.find(coord);
            stored != stored_pages_.end() && stored->second.edited) page = &stored->second;
    }
    if (page == nullptr || !page->edited) return 0U;
    std::uint64_t hash = page->version;
    hash ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U;
    hash ^= static_cast<std::uint32_t>(coord.z);
    return hash == 0U ? 1U : hash;
}

std::vector<TerrainPageCoord> TerrainHeightfield::missing_residency_pages(double world_x, double world_z,
    std::uint32_t radius_pages, std::size_t max_results) const {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || radius_pages > 1024U)
        throw std::invalid_argument("invalid terrain residency request");
    const auto center = page_coord(world_x, world_z);
    std::vector<TerrainPageCoord> result;
    const auto diameter = static_cast<std::size_t>(radius_pages) * 2U + 1U;
    result.reserve(diameter * diameter);
    for (std::int64_t z = static_cast<std::int64_t>(center.z) - radius_pages;
        z <= static_cast<std::int64_t>(center.z) + radius_pages; ++z) {
        for (std::int64_t x = static_cast<std::int64_t>(center.x) - radius_pages;
            x <= static_cast<std::int64_t>(center.x) + radius_pages; ++x) {
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                z < std::numeric_limits<std::int32_t>::min() || z > std::numeric_limits<std::int32_t>::max()) continue;
            const TerrainPageCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            if (!pages_.contains(coord)) result.push_back(coord);
        }
    }
    const auto closer = [&](TerrainPageCoord left, TerrainPageCoord right) {
        const auto left_distance = std::max(std::abs(static_cast<std::int64_t>(left.x) - center.x),
            std::abs(static_cast<std::int64_t>(left.z) - center.z));
        const auto right_distance = std::max(std::abs(static_cast<std::int64_t>(right.x) - center.x),
            std::abs(static_cast<std::int64_t>(right.z) - center.z));
        if (left_distance != right_distance) return left_distance < right_distance;
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    };
    // Streaming asks for a short window of a large missing ring each frame.
    if (max_results != 0U && result.size() > max_results) {
        std::partial_sort(result.begin(), result.begin() + static_cast<std::ptrdiff_t>(max_results),
            result.end(), closer);
        result.resize(max_results);
    } else std::sort(result.begin(), result.end(), closer);
    return result;
}

const TerrainResidencyMetrics& TerrainHeightfield::apply_streaming_pages(double world_x, double world_z,
    std::uint32_t keep_radius_pages, std::span<TerrainPage> completed_pages) {
    const auto start = std::chrono::steady_clock::now();
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || keep_radius_pages > 1024U)
        throw std::invalid_argument("invalid terrain residency request");
    const auto center = page_coord(world_x, world_z);
    const auto inside_keep = [&](TerrainPageCoord coord) {
        return std::abs(static_cast<std::int64_t>(coord.x) - center.x) <= keep_radius_pages &&
            std::abs(static_cast<std::int64_t>(coord.z) - center.z) <= keep_radius_pages;
    };
    std::size_t created = 0U;
    for (auto& page : completed_pages) {
        if (!inside_keep(page.coord) || pages_.contains(page.coord)) continue;
        if (const auto stored = stored_pages_.find(page.coord); stored != stored_pages_.end()) {
            pages_.emplace(page.coord, std::move(stored->second));
            stored_pages_.erase(stored);
            ++created;
            continue;
        }
        if (!page.validate() || page.resolution != config_.resolution ||
            std::abs(page.sample_spacing - config_.sample_spacing) > 1.0e-12 || page.edited) continue;
        pages_.emplace(page.coord, std::move(page));
        ++created;
    }
    const auto installed = std::chrono::steady_clock::now();
    std::size_t destroyed = 0U;
    const bool eviction_needed = !eviction_valid_ || !(eviction_center_ == center) ||
        eviction_radius_ != keep_radius_pages || pages_.size() != eviction_size_ + created;
    if (eviction_needed) for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (inside_keep(iterator->first)) {
            ++iterator;
            continue;
        }
        if (iterator->second.edited) stored_pages_[iterator->first] = std::move(iterator->second);
        iterator = pages_.erase(iterator);
        ++destroyed;
    }
    eviction_valid_ = true; eviction_center_ = center;
    eviction_radius_ = keep_radius_pages; eviction_size_ = pages_.size();
    const auto evicted = std::chrono::steady_clock::now();
    publish_pages(created != 0U || destroyed != 0U);
    const auto published = std::chrono::steady_clock::now();
    const auto previous_height_bytes = residency_metrics_.height_bytes;
    const bool previous_count = residency_metrics_.resident_pages == pages_.size();
    residency_metrics_ = {};
    residency_metrics_.resident_pages = pages_.size();
    residency_metrics_.pages_created = created;
    residency_metrics_.pages_destroyed = destroyed;
    if (created == 0U && destroyed == 0U && previous_count) residency_metrics_.height_bytes = previous_height_bytes;
    else for (const auto& [coord, page] : pages_) { (void)coord; residency_metrics_.height_bytes += page.height_bytes(); }
    const auto metrics_finished = std::chrono::steady_clock::now();
    residency_metrics_.install_ms = std::chrono::duration<double, std::milli>(installed - start).count();
    residency_metrics_.evict_ms = std::chrono::duration<double, std::milli>(evicted - installed).count();
    residency_metrics_.publish_ms = std::chrono::duration<double, std::milli>(published - evicted).count();
    residency_metrics_.metrics_ms = std::chrono::duration<double, std::milli>(metrics_finished - published).count();
    residency_metrics_.update_ms = std::chrono::duration<double, std::milli>(metrics_finished - start).count();
    return residency_metrics_;
}

TerrainPage& TerrainHeightfield::ensure_resident(TerrainPageCoord coord) {
    return ensure_resident(coord, nullptr);
}

TerrainPage& TerrainHeightfield::ensure_resident(TerrainPageCoord coord, TerrainPageLoadTimings* timings) {
    OptionalPageTimer ensure_timer(timings ? &timings->ensure_ms : nullptr);
    invalidate_render_content_hash();
    if (timings != nullptr) ++timings->calls;
    // A caller can change even an unedited page (or render metadata) through
    // this reference. Retained references must use notify_render_content_changed().
    {
        std::lock_guard lock(world_snapshot_mutex_);
        world_snapshot_.reset();
    }
    if (const auto stored = stored_pages_.find(coord); stored != stored_pages_.end()) {
        if (timings != nullptr) ++timings->restored;
        auto [iterator, inserted] = pages_.emplace(coord, std::move(stored->second));
        (void)inserted;
        stored_pages_.erase(stored);
        {
            OptionalPageTimer timer(timings ? &timings->publication_ms : nullptr);
            publish_pages();
        }
        iterator->second.invalidate_state_hash();
        return iterator->second;
    }
    auto [iterator, inserted] = pages_.try_emplace(coord);
    if (inserted) {
        if (timings != nullptr) ++timings->generated;
        {
            OptionalPageTimer timer(timings ? &timings->generation_ms : nullptr);
            iterator->second = generate_page(coord);
        }
        {
            OptionalPageTimer timer(timings ? &timings->publication_ms : nullptr);
            publish_pages();
        }
    } else if (timings != nullptr) {
        ++timings->already_resident;
    }
    iterator->second.invalidate_state_hash();
    return iterator->second;
}

bool TerrainHeightfield::release(TerrainPageCoord coord) {
    const auto found = pages_.find(coord);
    if (found == pages_.end()) return false;
    if (found->second.edited) stored_pages_[coord] = std::move(found->second);
    pages_.erase(found);
    publish_pages();
    return true;
}

TerrainPageCoord TerrainHeightfield::page_coord(double world_x, double world_z) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z)) return {};
    const double px = std::floor(world_x / page_extent_);
    const double pz = std::floor(world_z / page_extent_);
    if (px < static_cast<double>(std::numeric_limits<std::int32_t>::min()) || px > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
        pz < static_cast<double>(std::numeric_limits<std::int32_t>::min()) || pz > static_cast<double>(std::numeric_limits<std::int32_t>::max())) return {};
    return {static_cast<std::int32_t>(px), static_cast<std::int32_t>(pz)};
}

const TerrainPage* TerrainHeightfield::find_page(TerrainPageCoord coord) const noexcept {
    const auto found = pages_.find(coord);
    return found == pages_.end() ? nullptr : &found->second;
}

bool TerrainHeightfield::has_edited_surface(double world_x, double world_z) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z)) return false;
    const auto coord = page_coord(world_x, world_z);
    const auto* resident = find_page(coord);
    if (resident && resident->edited) return true;
    const auto stored = stored_pages_.find(coord);
    return stored != stored_pages_.end() && stored->second.edited;
}

TerrainHeightSample TerrainHeightfield::sample_height(double world_x, double world_z) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z)) return {TerrainSampleStatus::InvalidCoordinate, 0.0};
    const double page_x = std::floor(world_x / page_extent_);
    const double page_z = std::floor(world_z / page_extent_);
    if (page_x < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        page_x > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
        page_z < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        page_z > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return {TerrainSampleStatus::InvalidCoordinate, 0.0};
    }
    const auto coord = page_coord(world_x, world_z);
    const auto* page = find_page(coord);
    if (page == nullptr) return {TerrainSampleStatus::NotResident, 0.0};
    return {TerrainSampleStatus::Resident, sample_page_height(*page, page_extent_, world_x, world_z)};
}

float TerrainHeightfield::macro_curvature(double world_x, double world_z) const noexcept {
    constexpr double reach = 32.0;
    const float mean = (sample_render_height(world_x, world_z - reach) +
        sample_render_height(world_x, world_z + reach) + sample_render_height(world_x - reach, world_z) +
        sample_render_height(world_x + reach, world_z)) * 0.25F;
    return std::clamp((sample_render_height(world_x, world_z) - mean) / 80.0F + 0.5F, 0.0F, 1.0F);
}

float TerrainHeightfield::sample_render_height(double world_x, double world_z) const noexcept {
    const auto resident = sample_height(world_x, world_z);
    if (resident.status == TerrainSampleStatus::InvalidCoordinate) return 0.0F;
    if (resident.status == TerrainSampleStatus::Resident && std::isfinite(resident.height)) {
        return static_cast<float>(resident.height);
    }

    const auto coord = page_coord(world_x, world_z);
    if (const auto stored = stored_pages_.find(coord);
        stored != stored_pages_.end() && stored->second.edited && page_is_sampleable(stored->second)) {
        const double edited_height = sample_page_height(stored->second, page_extent_, world_x, world_z);
        if (std::isfinite(edited_height)) return static_cast<float>(edited_height);
    }

    // Match the bilinear surface of a generated resident page. Using the older
    // nearest-grid helper here would make collision and Overview jump by up to
    // one sample when an otherwise unedited page changes residency.
    const double grid_x = world_x / config_.sample_spacing;
    const double grid_z = world_z / config_.sample_spacing;
    const auto x0 = static_cast<std::int64_t>(std::floor(grid_x));
    const auto z0 = static_cast<std::int64_t>(std::floor(grid_z));
    const double tx = grid_x - static_cast<double>(x0);
    const double tz = grid_z - static_cast<double>(z0);
    const double a0 = static_cast<double>(generated_height(x0, z0));
    // Overview vertices and the physical normal stencil usually lie exactly
    // on the canonical lattice. Do not evaluate three zero-weight mountain
    // samples (each may traverse the drainage network) at every such point.
    if (tx == 0.0 && tz == 0.0) return static_cast<float>(a0);
    if (tx == 0.0) {
        const double b0 = static_cast<double>(generated_height(x0, z0 + 1));
        return static_cast<float>(a0 + (b0 - a0) * tz);
    }
    const double a1 = static_cast<double>(generated_height(x0 + 1, z0));
    if (tz == 0.0) return static_cast<float>(a0 + (a1 - a0) * tx);
    const double b0 = static_cast<double>(generated_height(x0, z0 + 1));
    const double b1 = static_cast<double>(generated_height(x0 + 1, z0 + 1));
    const double a = a0 + (a1 - a0) * tx;
    const double b = b0 + (b1 - b0) * tx;
    const double height = a + (b - a) * tz;
    return std::isfinite(height) ? static_cast<float>(height) : 0.0F;
}

float TerrainHeightfield::RenderSampler::sample(double world_x, double world_z) {
    if (terrain_.config_.fixture == TerrainFixture::Flat) return terrain_.sample_render_height(world_x,world_z);
    const auto resident = terrain_.sample_height(world_x, world_z);
    if (resident.status == TerrainSampleStatus::InvalidCoordinate) return 0.0F;
    if (resident.status == TerrainSampleStatus::Resident && std::isfinite(resident.height)) {
        return static_cast<float>(resident.height);
    }

    const auto coord = terrain_.page_coord(world_x, world_z);
    if (const auto stored = terrain_.stored_pages_.find(coord);
        stored != terrain_.stored_pages_.end() && stored->second.edited && page_is_sampleable(stored->second)) {
        const double edited_height = sample_page_height(stored->second, terrain_.page_extent_, world_x, world_z);
        if (std::isfinite(edited_height)) return static_cast<float>(edited_height);
    }

    // Match the bilinear surface of a generated resident page. Using the older
    // nearest-grid helper here would make collision and Overview jump by up to
    // one sample when an otherwise unedited page changes residency.
    const double grid_x = world_x / terrain_.config_.sample_spacing;
    const double grid_z = world_z / terrain_.config_.sample_spacing;
    const auto x0 = static_cast<std::int64_t>(std::floor(grid_x));
    const auto z0 = static_cast<std::int64_t>(std::floor(grid_z));
    const double tx = grid_x - static_cast<double>(x0);
    const double tz = grid_z - static_cast<double>(z0);
    const auto generated_height = [&](std::int64_t x, std::int64_t z) {
        const Key key{x,z};
        if (const auto found=generated_.find(key); found!=generated_.end()) return found->second;
        const auto value=terrain_.generated_height(x,z);
        generated_.emplace(key,value);
        return value;
    };
    const double a0 = static_cast<double>(generated_height(x0, z0));
    const double a1 = static_cast<double>(generated_height(x0 + 1, z0));
    const double b0 = static_cast<double>(generated_height(x0, z0 + 1));
    const double b1 = static_cast<double>(generated_height(x0 + 1, z0 + 1));
    const double a = a0 + (a1 - a0) * tx;
    const double b = b0 + (b1 - b0) * tx;
    const double height = a + (b - a) * tz;
    return std::isfinite(height) ? static_cast<float>(height) : 0.0F;
}

TerrainGradientSample TerrainHeightfield::sample_gradient(double world_x, double world_z) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z)) return {TerrainSampleStatus::InvalidCoordinate};
    const double page_x = std::floor(world_x / page_extent_);
    const double page_z = std::floor(world_z / page_extent_);
    if (page_x < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        page_x > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
        page_z < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        page_z > static_cast<double>(std::numeric_limits<std::int32_t>::max())) return {TerrainSampleStatus::InvalidCoordinate};
    const auto coord = page_coord(world_x, world_z);
    const auto* page = find_page(coord);
    if (page == nullptr) return {TerrainSampleStatus::NotResident};
    const double origin_x = static_cast<double>(coord.x) * page_extent_;
    const double origin_z = static_cast<double>(coord.z) * page_extent_;
    const double gx = std::clamp((world_x - origin_x) / config_.sample_spacing, 0.0, static_cast<double>(config_.resolution - 1U));
    const double gz = std::clamp((world_z - origin_z) / config_.sample_spacing, 0.0, static_cast<double>(config_.resolution - 1U));
    const auto x0 = std::min(static_cast<std::uint32_t>(std::floor(gx)), config_.resolution - 2U);
    const auto z0 = std::min(static_cast<std::uint32_t>(std::floor(gz)), config_.resolution - 2U);
    const double tx = std::clamp(gx - x0, 0.0, 1.0);
    const double tz = std::clamp(gz - z0, 0.0, 1.0);
    const auto at = [&](std::uint32_t x, std::uint32_t z) { return static_cast<double>(page->heights[static_cast<std::size_t>(z) * config_.resolution + x]); };
    const double dx = ((at(x0 + 1U, z0) - at(x0, z0)) * (1.0 - tz) +
        (at(x0 + 1U, z0 + 1U) - at(x0, z0 + 1U)) * tz) / config_.sample_spacing;
    const double dz = ((at(x0, z0 + 1U) - at(x0, z0)) * (1.0 - tx) +
        (at(x0 + 1U, z0 + 1U) - at(x0 + 1U, z0)) * tx) / config_.sample_spacing;
    const double length = std::sqrt(dx * dx + 1.0 + dz * dz);
    return {TerrainSampleStatus::Resident, dx, dz, -dx / length, 1.0 / length, -dz / length};
}

const TerrainResidencyMetrics& TerrainHeightfield::update_residency(double world_x, double world_z, std::uint32_t radius_pages,
    std::uint32_t keep_radius_pages, std::uint32_t max_pages_created) {
    const auto start = std::chrono::steady_clock::now();
    if (keep_radius_pages == 0U) keep_radius_pages = radius_pages;
    if (keep_radius_pages < radius_pages) keep_radius_pages = radius_pages;
    if (!std::isfinite(world_x) || !std::isfinite(world_z) || radius_pages > 1024U || keep_radius_pages > 1024U)
        throw std::invalid_argument("invalid terrain residency request");
    const auto center = page_coord(world_x, world_z);
    std::vector<TerrainPageCoord> desired;
    std::unordered_set<TerrainPageCoord, TerrainPageCoordHash> keep_set;
    const auto diameter = static_cast<std::size_t>(radius_pages) * 2U + 1U;
    const auto keep_diameter = static_cast<std::size_t>(keep_radius_pages) * 2U + 1U;
    desired.reserve(diameter * diameter);
    keep_set.reserve(keep_diameter * keep_diameter);
    for (std::int64_t z = static_cast<std::int64_t>(center.z) - keep_radius_pages; z <= static_cast<std::int64_t>(center.z) + keep_radius_pages; ++z) {
        for (std::int64_t x = static_cast<std::int64_t>(center.x) - keep_radius_pages; x <= static_cast<std::int64_t>(center.x) + keep_radius_pages; ++x) {
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                z < std::numeric_limits<std::int32_t>::min() || z > std::numeric_limits<std::int32_t>::max()) continue;
            const TerrainPageCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            keep_set.insert(coord);
            if (x >= static_cast<std::int64_t>(center.x) - radius_pages && x <= static_cast<std::int64_t>(center.x) + radius_pages &&
                z >= static_cast<std::int64_t>(center.z) - radius_pages && z <= static_cast<std::int64_t>(center.z) + radius_pages)
                desired.push_back(coord);
        }
    }
    std::sort(desired.begin(), desired.end(), [&](TerrainPageCoord left, TerrainPageCoord right) {
        const auto left_distance = std::max(std::abs(static_cast<std::int64_t>(left.x) - center.x),
            std::abs(static_cast<std::int64_t>(left.z) - center.z));
        const auto right_distance = std::max(std::abs(static_cast<std::int64_t>(right.x) - center.x),
            std::abs(static_cast<std::int64_t>(right.z) - center.z));
        if (left_distance != right_distance) return left_distance < right_distance;
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    std::size_t created = 0;
    for (const auto coord : desired) {
        if (pages_.contains(coord)) continue;
        if (max_pages_created != 0U && created >= max_pages_created) break;
        if (const auto stored = stored_pages_.find(coord); stored != stored_pages_.end()) {
            pages_.emplace(coord, std::move(stored->second)); stored_pages_.erase(stored);
        } else pages_.emplace(coord, generate_page(coord));
        ++created;
    }
    std::size_t destroyed = 0;
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!keep_set.contains(iterator->first)) {
            if (iterator->second.edited) stored_pages_[iterator->first] = std::move(iterator->second);
            iterator = pages_.erase(iterator); ++destroyed;
        }
        else ++iterator;
    }
    publish_pages(created != 0U || destroyed != 0U);
    residency_metrics_ = {};
    residency_metrics_.resident_pages = pages_.size();
    residency_metrics_.pages_created = created;
    residency_metrics_.pages_destroyed = destroyed;
    for (const auto& [coord, page] : pages_) { (void)coord; residency_metrics_.height_bytes += page.height_bytes(); }
    residency_metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return residency_metrics_;
}

void TerrainHeightfield::publish_pages(bool changed) {
    if (changed) { ++render_revision_; invalidate_render_content_hash(); }
    // Node pointers of an unchanged map stay valid; streaming calls this
    // every frame while the camera moves, sorting every resident page.
    else if (page_views_.size() == pages_.size()) return;
    page_views_.clear(); page_views_.reserve(pages_.size());
    // Sort (key, pointer) pairs directly; looking every coordinate up again
    // after the sort cost as much as the sort while pages stream in.
    std::vector<std::pair<std::uint64_t, const TerrainPage*>> order; order.reserve(pages_.size());
    for (const auto& [coord, page] : pages_)
        order.emplace_back((static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.z) ^ 0x80000000U) << 32U) |
            (static_cast<std::uint32_t>(coord.x) ^ 0x80000000U), &page);
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [key, page] : order) { (void)key; page_views_.push_back(page); }
}

std::uint64_t TerrainHeightfield::state_hash() const noexcept {
    return hash_pages(false);
}

std::uint64_t TerrainHeightfield::water_input_checksum() const {
    std::uint64_t hash = 0x5741544552494E50ULL;
    hash = mix(hash, config_.resolution);
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.sample_spacing));
    hash = mix(hash, static_cast<std::uint8_t>(config_.fixture));
    hash = mix(hash, config_.seed);
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.amplitude));
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.frequency));
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.water_level));
    hash = mix(hash, config_.generator_version);
    hash = mix(hash, static_cast<std::uint64_t>(config_.blueprint_preset));
    if (config_.map_content == TerrainMapContent::Settlements) hash = mix(hash, 0x5345544CULL);
    if (config_.diagnostic_hills_enabled) {
        hash = mix(hash, 0x48494C4C53ULL);
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_percent));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_wavelength));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_center_x));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_center_z));
    }
    const auto append_pages = [&](const auto& source) {
        std::vector<std::pair<TerrainPageCoord, const TerrainPage*>> ordered;
        ordered.reserve(source.size());
        for (const auto& [coord, page] : source) ordered.emplace_back(coord, &page);
        std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
            return a.first.z != b.first.z ? a.first.z < b.first.z : a.first.x < b.first.x;
        });
        hash = mix(hash, ordered.size());
        for (const auto& [coord, page] : ordered) {
            hash = mix(hash, static_cast<std::uint32_t>(coord.x));
            hash = mix(hash, static_cast<std::uint32_t>(coord.z));
            hash = mix(hash, page->state_hash());
            const auto append_floats = [&](const auto& values) {
                hash = mix(hash, values.size());
                for (const auto value : values) hash = mix(hash, std::bit_cast<std::uint32_t>(value));
            };
            const auto append_bytes = [&](const auto& values) {
                hash = mix(hash, values.size());
                for (const auto value : values) hash = mix(hash, value);
            };
            append_floats(page->authored_bank_distances);
            append_floats(page->authored_water_surfaces);
            append_bytes(page->authored_land_covers);
            append_bytes(page->authored_flags);
        }
    };
    append_pages(pages_);
    append_pages(stored_pages_);
    return hash;
}

std::uint64_t TerrainHeightfield::render_config_hash() const noexcept {
    std::uint64_t hash = 0x5445525241494E48ULL;
    hash = mix(hash, config_.resolution);
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.sample_spacing));
    hash = mix(hash, static_cast<std::uint8_t>(config_.fixture));
    hash = mix(hash, config_.seed);
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.amplitude));
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.frequency));
    hash = mix(hash, std::bit_cast<std::uint64_t>(config_.water_level));
    hash = mix(hash, config_.generator_version);
    if (terrain_generator_is_blueprint(config_.generator_version)) {
        hash = mix(hash, static_cast<std::uint64_t>(config_.blueprint_preset));
    }
    if (config_.map_content == TerrainMapContent::Settlements) hash = mix(hash, 0x5345544CULL);
    if (config_.diagnostic_hills_enabled) {
        hash = mix(hash, 0x48494C4C53ULL);
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_percent));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_wavelength));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_center_x));
        hash = mix(hash, std::bit_cast<std::uint64_t>(config_.diagnostic_hills_center_z));
    }
    return hash;
}

std::uint64_t TerrainHeightfield::render_content_hash() const noexcept {
    std::lock_guard lock(render_content_hash_mutex_);
    if (!render_content_hash_valid_) {
        render_content_hash_value_ = hash_pages(true, true);
        render_content_hash_valid_ = true;
    }
    return render_content_hash_value_;
}

std::uint64_t TerrainHeightfield::render_height_region_hash(
    double min_x, double min_z, double max_x, double max_z) const noexcept {
    if (!std::isfinite(min_x) || !std::isfinite(min_z) ||
        !std::isfinite(max_x) || !std::isfinite(max_z) ||
        min_x > max_x || min_z > max_z) return render_content_hash();

    const double x0 = std::floor(min_x / page_extent_);
    const double z0 = std::floor(min_z / page_extent_);
    const double x1 = std::floor(max_x / page_extent_);
    const double z1 = std::floor(max_z / page_extent_);
    constexpr double lower = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    constexpr double upper = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    if (!std::isfinite(x0) || !std::isfinite(z0) ||
        !std::isfinite(x1) || !std::isfinite(z1) ||
        x0 < lower || z0 < lower || x1 > upper || z1 > upper ||
        (x1 - x0 + 1.0) * (z1 - z0 + 1.0) > 65'536.0)
        return render_content_hash();

    auto hash = render_config_hash();
    for (const auto value : {x0, z0, x1, z1})
        hash = mix(hash, static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));

    for (auto z = static_cast<std::int64_t>(z0); z <= static_cast<std::int64_t>(z1); ++z) {
        for (auto x = static_cast<std::int64_t>(x0); x <= static_cast<std::int64_t>(x1); ++x) {
            const TerrainPageCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            const TerrainPage* page = find_page(coord);
            if (page == nullptr) {
                if (const auto stored = stored_pages_.find(coord); stored != stored_pages_.end())
                    page = &stored->second;
            }
            if (page != nullptr && page->edited)
                hash = mix(hash, page->cached_state_hash());
        }
    }
    return hash;
}

std::uint64_t TerrainHeightfield::render_content_hash_uncached() const noexcept {
    return hash_pages(true, false);
}

std::uint64_t TerrainHeightfield::hash_pages(bool edited_only, bool use_page_cache) const noexcept {
    auto hash = render_config_hash();
    std::vector<const TerrainPage*> pages;
    pages.reserve(pages_.size() + stored_pages_.size());
    for (const auto& [coord, page] : pages_) { (void)coord; if (!edited_only || page.edited) pages.push_back(&page); }
    for (const auto& [coord, page] : stored_pages_) { (void)coord; if (!edited_only || page.edited) pages.push_back(&page); }
    std::sort(pages.begin(), pages.end(), [](const auto* left, const auto* right) {
        return left->coord.z != right->coord.z ? left->coord.z < right->coord.z : left->coord.x < right->coord.x;
    });
    for (const auto* page : pages) hash = mix(hash, use_page_cache ? page->cached_state_hash() : page->state_hash());
    return hash;
}

TerrainQuantizationMetrics compare_uint16_quantization(std::span<const float> heights) noexcept {
    TerrainQuantizationMetrics metrics{heights.size_bytes(), heights.size() * sizeof(std::uint16_t), 0.0, 0.0};
    if (heights.empty()) return metrics;
    const auto [minimum, maximum] = std::minmax_element(heights.begin(), heights.end());
    const double range = static_cast<double>(*maximum) - *minimum;
    for (const auto value : heights) {
        const auto quantized = range <= 0.0 ? 0U : static_cast<std::uint16_t>(std::lround((static_cast<double>(value) - *minimum) * 65535.0 / range));
        const double restored = range <= 0.0 ? *minimum : static_cast<double>(*minimum) + static_cast<double>(quantized) * range / 65535.0;
        const double error = std::abs(restored - value);
        metrics.max_error = std::max(metrics.max_error, error); metrics.mean_error += error;
    }
    metrics.mean_error /= static_cast<double>(heights.size());
    return metrics;
}

} // namespace metroplex::terrain
