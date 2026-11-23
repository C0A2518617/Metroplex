#pragma once

#include "engine/terrain/terrain_blueprint.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::terrain {

class TerrainBlueprintHeightCache;
class NaturalTerrain;

struct TerrainPageCoord {
    std::int32_t x = 0;
    std::int32_t z = 0;
    friend bool operator==(const TerrainPageCoord&, const TerrainPageCoord&) = default;
};

struct TerrainPageCoordHash {
    [[nodiscard]] std::size_t operator()(TerrainPageCoord coord) const noexcept;
};

enum class TerrainFixture : std::uint8_t { Flat, Rolling, Ridge, Coastal, RiverValley, Japan, JapanFull, Natural };
enum class TerrainSampleStatus : std::uint8_t { Resident, NotResident, InvalidCoordinate };

inline constexpr std::uint32_t terrain_generator_legacy_version = 1U;
inline constexpr std::uint32_t terrain_generator_current_version = 3U;
// V6 replaces the discontinuous V4 river/lake cross sections. V4 saves are
// deliberately unsupported; loading them as another generator is unsafe.
inline constexpr std::uint32_t terrain_generator_blueprint_version = 6U;
inline constexpr std::uint32_t terrain_generator_hachiyo_version = 5U;
inline constexpr std::uint32_t terrain_generator_landform_blueprint_version = 7U;
inline constexpr std::uint32_t terrain_generator_landform_hachiyo_version = 8U;
inline constexpr std::uint32_t terrain_generator_alpine_blueprint_version = 9U;
inline constexpr std::uint32_t terrain_generator_alpine_hachiyo_version = 10U;
inline constexpr std::uint32_t terrain_generator_confluence_blueprint_version = 11U;
inline constexpr std::uint32_t terrain_generator_erosion_blueprint_version = 12U;
inline constexpr std::uint32_t terrain_generator_expansive_blueprint_version = 13U;
inline constexpr std::uint32_t terrain_generator_japan_dem_version = 14U;
inline constexpr std::uint32_t terrain_generator_japan_full_version = 15U;
inline constexpr std::uint32_t terrain_generator_new200k_version = 16U;
// Opt-in NaturalTerrainV1 recipe. Never reinterpret this version after shipping;
// future geography changes require a new version, preserving saved worlds.
inline constexpr std::uint32_t terrain_generator_natural_version = 17U;
// Expansive atlas with ridged, domain-warped mountains, mesa terraces and
// ridged outer ranges (Blueprint v7). V13 worlds keep their exact surface.
inline constexpr std::uint32_t terrain_generator_dramatic_blueprint_version = 18U;
inline constexpr std::uint32_t terrain_generator_japanese_coast_version = 19U;
// V19 remains the recipe for existing saves. New coast worlds use V20.
inline constexpr std::uint32_t terrain_generator_japanese_coast_v20_version = 20U;
inline constexpr std::uint32_t terrain_generator_max_supported_version =
    terrain_generator_japanese_coast_v20_version;
[[nodiscard]] inline constexpr bool terrain_generator_is_japanese_coast(std::uint32_t version) noexcept {
    return version == terrain_generator_japanese_coast_version ||
        version == terrain_generator_japanese_coast_v20_version;
}
[[nodiscard]] inline bool terrain_generator_is_expansive(std::uint32_t version) noexcept {
    return version == terrain_generator_expansive_blueprint_version ||
        version == terrain_generator_dramatic_blueprint_version;
}
// Blueprint recipe revision for a blueprint generator version.
[[nodiscard]] inline std::uint32_t terrain_blueprint_recipe_version(std::uint32_t version) noexcept {
    return version == terrain_generator_dramatic_blueprint_version ? 7U :
        version == terrain_generator_expansive_blueprint_version ? 6U :
        version == terrain_generator_erosion_blueprint_version ? 5U :
        version == terrain_generator_confluence_blueprint_version ? 4U :
        version == terrain_generator_alpine_blueprint_version ? 3U :
        version == terrain_generator_landform_blueprint_version ? 2U : 1U;
}
[[nodiscard]] inline bool terrain_fixture_is_japan(TerrainFixture fixture) noexcept {
    return fixture == TerrainFixture::Japan || fixture == TerrainFixture::JapanFull;
}
[[nodiscard]] inline bool terrain_generator_is_alpine_blueprint(std::uint32_t version) noexcept {
    return version == terrain_generator_alpine_blueprint_version ||
        version == terrain_generator_confluence_blueprint_version ||
        version == terrain_generator_erosion_blueprint_version ||
        terrain_generator_is_expansive(version);
}
[[nodiscard]] inline bool terrain_generator_is_blueprint(std::uint32_t version) noexcept {
    return version == terrain_generator_blueprint_version ||
        version == terrain_generator_landform_blueprint_version ||
        terrain_generator_is_alpine_blueprint(version);
}
[[nodiscard]] inline bool terrain_generator_is_hachiyo(std::uint32_t version) noexcept {
    return version == terrain_generator_hachiyo_version ||
        version == terrain_generator_landform_hachiyo_version ||
        version == terrain_generator_alpine_hachiyo_version;
}

[[nodiscard]] inline bool terrain_has_standing_water(TerrainFixture fixture) noexcept {
    return fixture == TerrainFixture::Coastal || fixture == TerrainFixture::RiverValley ||
        terrain_fixture_is_japan(fixture) || fixture == TerrainFixture::Natural;
}

// New-world map content. Maps are authored with every layer (connections and
// settlements with their farmland); this choice filters what a world keeps.
enum class TerrainMapContent : std::uint8_t { Wild, Connections, Settlements };

struct TerrainConfig {
    std::uint32_t resolution = 33;
    double sample_spacing = 1.0;
    TerrainFixture fixture = TerrainFixture::Rolling;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    double amplitude = 4.0;
    double frequency = 0.08;
    double water_level = 0.0;
    std::uint32_t generator_version = terrain_generator_current_version;
    TerrainBlueprintPreset blueprint_preset = TerrainBlueprintPreset::RiverTerrace;
    TerrainMapContent map_content = TerrainMapContent::Connections;

    // Transient diagnostic terrain, only enabled by the city capture option.
    bool diagnostic_tilt_enabled = false;
    double diagnostic_tilt_percent = 4.0;
    double diagnostic_tilt_azimuth = 90.0;
    bool diagnostic_hills_enabled = false;
    double diagnostic_hills_percent = 8.0;
    double diagnostic_hills_wavelength = 140.0;
    double diagnostic_hills_center_x = 0.0;
    double diagnostic_hills_center_z = 0.0;

    friend bool operator==(const TerrainConfig&, const TerrainConfig&) = default;
};

struct TerrainPage {
    TerrainPageCoord coord{};
    std::uint32_t resolution = 0;
    double sample_spacing = 0.0;
    std::vector<float> heights;
    std::uint64_t version = 1;
    bool dirty = true;
    bool edited = false;
    // Immutable, generated presentation metadata at the same canonical grid
    // samples as heights. Page generation already runs off the main thread;
    // retaining these values prevents every render LOD from repeating the
    // Blueprint spline/land-cover query for each vertex. Edited/legacy pages
    // may leave these empty and renderers must use the canonical fallback.
    std::vector<float> authored_bank_distances;
    // Optional render-only adjacent water datum, generated alongside the
    // bank distance. Not serialized; older/edited pages fall back to sampling.
    std::vector<float> authored_water_surfaces;
    std::vector<std::uint8_t> authored_land_covers;
    // bit 0 available, bit 1 water, bits 2..5 TerrainLandform, bits 6..7 TerrainWaterKind
    std::vector<std::uint8_t> authored_flags;

    // render_content_hash() runs several times per frame, and hashing every height of every edited page made
    // it cost milliseconds that grew with the amount of terrain the player had edited. The page hash is kept
    // until the page is handed out mutably (TerrainHeightfield::ensure_resident invalidates it).
    struct CachedStateHash {
        mutable std::atomic<std::uint64_t> value{0U};
        mutable std::atomic<bool> valid{false};
        CachedStateHash() noexcept = default;
        CachedStateHash(const CachedStateHash& other) noexcept
            : value(other.value.load(std::memory_order_relaxed)),
              valid(other.valid.load(std::memory_order_acquire)) {}
        CachedStateHash(CachedStateHash&& other) noexcept
            : value(other.value.load(std::memory_order_relaxed)),
              valid(other.valid.load(std::memory_order_acquire)) {}
        CachedStateHash& operator=(const CachedStateHash& other) noexcept {
            value.store(other.value.load(std::memory_order_relaxed), std::memory_order_relaxed);
            valid.store(other.valid.load(std::memory_order_acquire), std::memory_order_release);
            return *this;
        }
        CachedStateHash& operator=(CachedStateHash&& other) noexcept {
            value.store(other.value.load(std::memory_order_relaxed), std::memory_order_relaxed);
            valid.store(other.valid.load(std::memory_order_acquire), std::memory_order_release);
            return *this;
        }
    };
    CachedStateHash cached_state_hash_{};
    void invalidate_state_hash() const noexcept {
        cached_state_hash_.valid.store(false, std::memory_order_release);
    }
    [[nodiscard]] std::uint64_t cached_state_hash() const noexcept;

    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] std::size_t height_bytes() const noexcept {
        return heights.capacity() * sizeof(float) +
            authored_bank_distances.capacity() * sizeof(float) +
            authored_water_surfaces.capacity() * sizeof(float) +
            authored_land_covers.capacity() + authored_flags.capacity();
    }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
};

struct TerrainPersistentState {
    TerrainConfig config{};
    std::vector<TerrainPage> edited_pages;
};

struct TerrainHeightSample {
    TerrainSampleStatus status = TerrainSampleStatus::NotResident;
    double height = 0.0;
    [[nodiscard]] explicit operator bool() const noexcept { return status == TerrainSampleStatus::Resident; }
};

struct TerrainGradientSample {
    TerrainSampleStatus status = TerrainSampleStatus::NotResident;
    double dx = 0.0;
    double dz = 0.0;
    double normal_x = 0.0;
    double normal_y = 1.0;
    double normal_z = 0.0;
    [[nodiscard]] explicit operator bool() const noexcept { return status == TerrainSampleStatus::Resident; }
};

// Optional semantic information owned by a finite authored terrain generator.
// Legacy generators deliberately return available=false so their existing
// hydrology and water-level contracts remain unchanged.
struct TerrainAuthoredSurfaceSample {
    bool available = false;
    bool water = false;
    TerrainWaterKind water_kind = TerrainWaterKind::None;
    double terrain_height = 0.0;
    double water_surface = 0.0;
    double moisture = 0.0;
    TerrainLandform landform = TerrainLandform::Floodplain;
    TerrainLandCover land_cover = TerrainLandCover::OpenLand;
    double river_bank_distance = 0.0;
};

struct TerrainOverviewSurfaceSample {
    float height = 0.0F;
    TerrainAuthoredSurfaceSample authored{};
};

struct TerrainSuggestedStart {
    bool available = false;
    double world_x = 0.0;
    double world_z = 0.0;
    double elevation = 0.0;
};

struct TerrainAuthoredRiverPoint {
    double world_x = 0.0;
    double world_z = 0.0;
    double water_surface = 0.0;
    double width = 0.0;
};

struct TerrainAuthoredWaterway {
    std::vector<TerrainAuthoredRiverPoint> centerline;
    bool main_channel = false;
};

struct TerrainAuthoredLake {
    double world_x = 0.0;
    double world_z = 0.0;
    double major_radius = 0.0;
    double minor_radius = 0.0;
    double rotation = 0.0;
    double water_surface = 0.0;
    double shoreline_width = 0.0;
};

// Optional diagnostics for a caller that materializes a set of pages.
struct TerrainPageLoadTimings {
    std::size_t calls = 0;
    std::size_t already_resident = 0;
    std::size_t restored = 0;
    std::size_t generated = 0;
    double ensure_ms = 0.0;
    double generation_ms = 0.0;
    double publication_ms = 0.0;
};

struct TerrainResidencyMetrics {
    std::size_t resident_pages = 0;
    std::size_t pages_created = 0;
    std::size_t pages_destroyed = 0;
    std::size_t height_bytes = 0;
    double update_ms = 0.0;
    double install_ms = 0.0;
    double evict_ms = 0.0;
    double publish_ms = 0.0;
    double metrics_ms = 0.0;
};

class TerrainHeightfield {
public:
    explicit TerrainHeightfield(TerrainConfig config = {});
    TerrainHeightfield(const TerrainHeightfield& other);
    TerrainHeightfield& operator=(const TerrainHeightfield& other);
    TerrainHeightfield(TerrainHeightfield&& other) noexcept;
private:
    struct RegionCopy { TerrainPageCoord low, high; };
    TerrainHeightfield(const TerrainHeightfield& other, RegionCopy region);
public:
    TerrainHeightfield& operator=(TerrainHeightfield&& other) noexcept;
    // Batch-local memoization of immutable procedural samples. Resident and
    // stored edits are still consulted for every point. Do not retain across
    // generator changes; construct one sampler for each mesh build.
    class RenderSampler {
    public:
        explicit RenderSampler(const TerrainHeightfield& terrain) : terrain_(terrain) {}
        float sample(double world_x, double world_z);
    private:
        const TerrainHeightfield& terrain_;
        struct Key { std::int64_t x,z; friend bool operator==(const Key&,const Key&)=default; };
        struct Hash { std::size_t operator()(Key key) const noexcept {
            auto h=static_cast<std::uint64_t>(key.x)*0x9E3779B97F4A7C15ULL ^ static_cast<std::uint64_t>(key.z);
            h^=h>>30; h*=0xBF58476D1CE4E5B9ULL; h^=h>>27; return static_cast<std::size_t>(h);
        } };
        std::unordered_map<Key,float,Hash> generated_;
    };

    TerrainPage& ensure_resident(TerrainPageCoord coord);
    TerrainPage& ensure_resident(TerrainPageCoord coord, TerrainPageLoadTimings* timings);
    bool release(TerrainPageCoord coord);
    const TerrainResidencyMetrics& update_residency(double world_x, double world_z, std::uint32_t radius_pages,
        std::uint32_t keep_radius_pages = 0U, std::uint32_t max_pages_created = 0U);
    [[nodiscard]] TerrainPage generate_page_copy(TerrainPageCoord coord) const;
    // Immutable, bounded input for off-thread derived render-mesh work. Only
    // the requested source tile is resident in the snapshot. Edited halo
    // pages are retained as stored samples; unedited halo samples come from
    // the shared canonical generator resources. The requested halo is a
    // minimum; shoreline and normal dependencies are always retained.
    [[nodiscard]] std::shared_ptr<const TerrainHeightfield> render_snapshot(
        TerrainPageCoord tile, std::uint32_t tile_size,
        std::uint32_t edited_halo_pages = 1U, std::uint32_t render_step = 0U) const;
    // Own resident/edited samples while sharing immutable generator resources.
    // Reuse the latest copy only while content, config and residency match.
    // Concurrent snapshot requests are serialized; terrain mutation still belongs
    // to the owner thread and must not overlap readers of the live heightfield.
    [[nodiscard]] std::shared_ptr<const TerrainHeightfield> render_world_snapshot() const;
    // Same as render_world_snapshot, but only resident pages overlapping the
    // inclusive world rectangle are copied (every edited stored page is kept).
    // Workers bounded to a region need not copy the whole residency set,
    // which changes, and was copied again, on almost every panning frame.
    [[nodiscard]] std::shared_ptr<const TerrainHeightfield> render_region_snapshot(
        double min_x, double min_z, double max_x, double max_z) const;
    [[nodiscard]] std::int64_t render_normal_sample_step(std::uint32_t render_step) const noexcept;
    [[nodiscard]] std::int64_t render_shore_sample_step() const noexcept;
    [[nodiscard]] std::uint64_t render_dependency_halo_pages(std::uint32_t render_step = 0U) const noexcept;
    // Work is bounded by the smaller of halo area and existing page entries.
    // Results are sorted by coordinates, independent of map insertion order.
    [[nodiscard]] std::vector<const TerrainPage*> render_edited_dependencies(
        TerrainPageCoord tile, std::uint32_t tile_size, std::uint32_t render_step,
        std::uint32_t minimum_halo_pages = 0U, std::size_t* examined_entries = nullptr) const;
    [[nodiscard]] std::uint64_t render_dependency_hash(TerrainPageCoord coord) const noexcept;
    [[nodiscard]] std::vector<TerrainPageCoord> missing_residency_pages(double world_x, double world_z,
        std::uint32_t radius_pages, std::size_t max_results = 0U) const;
    const TerrainResidencyMetrics& apply_streaming_pages(double world_x, double world_z,
        std::uint32_t keep_radius_pages, std::span<TerrainPage> completed_pages);

    [[nodiscard]] TerrainHeightSample sample_height(double world_x, double world_z) const noexcept;
    [[nodiscard]] float sample_generated_height(double world_x, double world_z) const noexcept;
    // Rendering and camera collision need a continuous world surface even when
    // a page is not resident. Preserve edited authority by consulting the
    // read-only stored-page cache before falling back to procedural samples.
    // This method never changes residency or persistent state.
    [[nodiscard]] float sample_render_height(double world_x, double world_z) const noexcept;
    // Curvature as the material expects it: the render height minus the mean of the
    // four neighbours 32 m away, over 80 m, centred on 0.5. Every representation of 1:1
    // Japan (resident pages, overview, adaptive fallback) packs this same definition.
    [[nodiscard]] float macro_curvature(double world_x, double world_z) const noexcept;
    [[nodiscard]] TerrainGradientSample sample_gradient(double world_x, double world_z) const noexcept;
    [[nodiscard]] TerrainAuthoredSurfaceSample sample_authored_surface(
        double world_x, double world_z) const noexcept;
    // Map-scale rendering needs height and semantic cover for the same point.
    // This combines both queries, preserves resident/stored edits, and avoids
    // four repeated canonical V4 samples for a bilinear one-pixel result.
    [[nodiscard]] TerrainOverviewSurfaceSample sample_overview_surface(
        double world_x, double world_z) const noexcept;
    // Same physical surface used by collision, construction and water clipping.
    [[nodiscard]] TerrainOverviewSurfaceSample sample_landscape_surface(
        double world_x, double world_z) const noexcept;
    [[nodiscard]] TerrainSuggestedStart suggested_start() const noexcept;
    [[nodiscard]] std::vector<TerrainAuthoredRiverPoint> authored_river_centerline() const;
    [[nodiscard]] std::vector<TerrainAuthoredWaterway> authored_waterways() const;
    [[nodiscard]] std::vector<TerrainAuthoredLake> authored_lakes() const;
    [[nodiscard]] TerrainPageCoord page_coord(double world_x, double world_z) const noexcept;
    [[nodiscard]] const TerrainPage* find_page(TerrainPageCoord coord) const noexcept;
    [[nodiscard]] bool has_edited_surface(double world_x, double world_z) const noexcept;
    [[nodiscard]] std::span<const TerrainPage* const> resident_pages() const noexcept { return page_views_; }
    // Includes resident and evicted edits without copying their height arrays.
    // Deterministic z/x ordering matches capture_persistent_state().
    [[nodiscard]] std::vector<TerrainPageCoord> edited_page_coords() const;
    [[nodiscard]] const TerrainConfig& config() const noexcept { return config_; }
    [[nodiscard]] double page_extent() const noexcept { return page_extent_; }
    [[nodiscard]] const TerrainResidencyMetrics& residency_metrics() const noexcept { return residency_metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    // Detect direct page edits as well as residency and authored metadata changes.
    [[nodiscard]] std::uint64_t water_input_checksum() const;
    [[nodiscard]] std::size_t stored_edited_pages() const noexcept { return stored_pages_.size(); }
    // Geometry depends on the generator and edits, not camera-driven residency.
    [[nodiscard]] std::uint64_t render_content_hash() const noexcept;
    // Generator and edited height content in an inclusive world-space rectangle.
    // Uses the same per-page mutation contract as render_content_hash().
    // Invalid or very large bounds conservatively fall back to the whole world.
    [[nodiscard]] std::uint64_t render_height_region_hash(
        double min_x, double min_z, double max_x, double max_z) const noexcept;
    // The same value computed from scratch, for tests that verify the per-page hash cache.
    [[nodiscard]] std::uint64_t render_content_hash_uncached() const noexcept;
    [[nodiscard]] std::uint64_t render_revision() const noexcept { return render_revision_; }
    // The sanctioned signal after a page was changed through a retained mutable reference: it also drops every
    // cached per-page hash (ensure_resident drops the hash of the page it hands out, but a reference kept
    // across calls bypasses that).
    void notify_render_content_changed() noexcept {
        ++render_revision_;
        ++fixed_water_edit_revision_;
        invalidate_render_content_hash();
        // A bounded worker snapshot may share the complete immutable coast
        // classification. Once mutated, it must use its own terrain instead.
        fixed_water_source_.reset();
        for (auto& entry : pages_) entry.second.invalidate_state_hash();
        for (auto& entry : stored_pages_) entry.second.invalidate_state_hash();
    }
    [[nodiscard]] TerrainPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const TerrainPersistentState& state, std::string* error = nullptr);

private:
    struct FixedWaterConnectivity;
    [[nodiscard]] std::uint64_t render_config_hash() const noexcept;
    [[nodiscard]] std::uint64_t hash_pages(bool edited_only, bool use_page_cache = false) const noexcept;
    void invalidate_render_content_hash() const noexcept {
        std::lock_guard lock(render_content_hash_mutex_);
        render_content_hash_valid_ = false;
    }
    [[nodiscard]] TerrainPage generate_page(TerrainPageCoord coord) const;
    [[nodiscard]] TerrainAuthoredSurfaceSample apply_fixed_water_edits(
        TerrainAuthoredSurfaceSample surface, double world_x, double world_z) const noexcept;
    [[nodiscard]] bool fixed_water_connected(double world_x, double world_z) const noexcept;
    [[nodiscard]] float generated_height(std::int64_t sample_x, std::int64_t sample_z) const noexcept;
    void publish_pages(bool changed = true);
    void swap_contents(TerrainHeightfield& other) noexcept;

    TerrainConfig config_{};
    std::shared_ptr<const TerrainBlueprint> blueprint_;
    std::shared_ptr<const TerrainBlueprintHeightCache> blueprint_height_cache_;
    std::shared_ptr<const NaturalTerrain> natural_;
    double page_extent_ = 0.0;
    std::unordered_map<TerrainPageCoord, TerrainPage, TerrainPageCoordHash> pages_;
    std::unordered_map<TerrainPageCoord, TerrainPage, TerrainPageCoordHash> stored_pages_;
    std::vector<const TerrainPage*> page_views_;
    TerrainResidencyMetrics residency_metrics_{};
    // Streaming eviction state: with the same centre page and radius, and no
    // page added or removed outside apply_streaming_pages, nothing can lie
    // outside the keep square, so the full residency scan is skipped.
    bool eviction_valid_ = false;
    TerrainPageCoord eviction_center_{};
    std::uint32_t eviction_radius_ = 0U;
    std::size_t eviction_size_ = 0U;
    std::uint64_t render_revision_ = 1U;
    mutable std::mutex render_content_hash_mutex_;
    mutable bool render_content_hash_valid_ = false;
    mutable std::uint64_t render_content_hash_value_ = 0U;
    // Lazily derived when an edited, originally dry fixed-datum waterway is
    // below its water level. It is not save data and changes no terrain heights.
    std::uint64_t fixed_water_edit_revision_ = 1U;
    mutable std::mutex fixed_water_mutex_;
    mutable std::shared_ptr<const FixedWaterConnectivity> fixed_water_connectivity_;
    // Tile snapshots keep only a local edited halo. Share the whole-world
    // immutable source so a canal connected several pages away stays connected.
    std::shared_ptr<const TerrainHeightfield> fixed_water_source_;
    // Copies start with an empty cache and their own mutex. Workers may retain
    // earlier snapshots after this one-entry cache is replaced.
    mutable std::mutex world_snapshot_mutex_;
    mutable std::shared_ptr<const TerrainHeightfield> world_snapshot_;
    mutable std::uint64_t world_snapshot_content_hash_ = 0U;
};

struct TerrainQuantizationMetrics {
    std::size_t float32_bytes = 0;
    std::size_t uint16_bytes = 0;
    double max_error = 0.0;
    double mean_error = 0.0;
};

[[nodiscard]] float procedural_height(const TerrainConfig& config, double world_x, double world_z) noexcept;
[[nodiscard]] float overview_height(const TerrainConfig& config, double world_x, double world_z) noexcept;
[[nodiscard]] TerrainQuantizationMetrics compare_uint16_quantization(std::span<const float> heights) noexcept;

} // namespace metroplex::terrain
