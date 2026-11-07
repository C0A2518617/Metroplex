#pragma once

#include "engine/building/parcel_footprint.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/vegetation_facility_exclusion.h"
#include <memory>
#include <optional>
#include <set>
#include <span>

namespace metroplex::graphics {

struct TerrainVegetationView {
    RoadRenderBounds bounds{};
    transport::RoadWorldPosition center{};
    std::optional<RoadRenderBounds> excluded_bounds;
    // Hachiyo's baked landscape owns flat parks/fields only. Natural V5
    // hillsides inside that envelope use the canonical instanced population.
    // Opt-in: asset audits and other authored cities retain strict exclusion.
    bool hachiyo_hillside_handoff = false;
    // Physical facility sites; independent of authored-city ownership.
    std::vector<building::ParcelFootprint> excluded_footprints;
    std::vector<land_use::PlacedArea> excluded_areas;
};

// Immediately filter affected resident tiles while the async worker rebuilds.
// Unaffected tile payloads remain shared with the original scene.
[[nodiscard]] std::shared_ptr<const PreparedVegetationScene> exclude_vegetation_footprints(
    const std::shared_ptr<const PreparedVegetationScene>& scene,
    std::span<const building::ParcelFootprint> footprints,
    std::span<const land_use::PlacedArea> areas = {});

struct TerrainVegetationResult {
    enum class Publication : std::uint8_t { Replace, NearDelta };
    std::vector<TerrainVegetationTile> tiles;
    // Async publications contain the complete retained scene here and leave
    // tiles empty; synchronous population builders retain their raw contract.
    std::shared_ptr<const PreparedVegetationScene> render_scene;
    TerrainVegetationMetrics population{};
    TerrainVegetationView view{};
    std::size_t instances = 0;
    std::uint64_t generated_tiles = 0;
    Publication publication = Publication::Replace;
};

// Worker epochs never mix different excluded footprints. A matching view is
// already safe; a superseded publication must be checked before display.
[[nodiscard]] std::shared_ptr<const PreparedVegetationScene> prepare_terrain_vegetation_publication(
    const TerrainVegetationResult& result, std::span<const building::ParcelFootprint> footprints,
    std::span<const land_use::PlacedArea> areas = {});

// Same canonical population, rings and quotas as the synchronous renderer.
[[nodiscard]] TerrainVegetationResult build_terrain_vegetation_view(
    TerrainVegetationCanonicalCache& cache, const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, const TerrainVegetationView& view);
[[nodiscard]] TerrainVegetationResult build_terrain_vegetation_bootstrap(
    TerrainVegetationCanonicalCache& cache, const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, const TerrainVegetationView& view);
void apply_terrain_vegetation_publication(
    std::vector<TerrainVegetationTile>& resident,TerrainVegetationResult&& publication);

// Keeps only the two most recently used camera regions. Flattening resolves
// overlapping tile/LOD records newest-first, so renderer readiness never sees
// duplicate instances while a quick return retains the previous full view.
class TerrainVegetationPublicationCache {
public:
    void clear() noexcept;
    void apply(TerrainVegetationResult&& publication, bool rebuild_now=true);
    [[nodiscard]] std::vector<TerrainVegetationTile> tiles_for_ids(
        const std::set<std::array<std::int32_t,2U>>& ids) const;
    [[nodiscard]] std::set<std::array<std::int32_t,3U>> active_keys() const;
    [[nodiscard]] const std::vector<TerrainVegetationTile>& tiles() const noexcept {
        return flattened_;
    }
    [[nodiscard]] std::size_t regions() const noexcept { return entries_.size(); }
private:
    struct Entry {
        std::array<std::int32_t,2U> region{};
        std::vector<TerrainVegetationTile> tiles;
    };
    std::vector<Entry> entries_; // least to most recently used; maximum two
    std::vector<TerrainVegetationTile> flattened_;
    void rebuild();
};

struct AsyncTerrainVegetationMetrics {
    std::uint64_t submitted = 0, completed = 0, discarded = 0, coalesced = 0;
    std::uint64_t scene_snapshots = 0, generated_tiles = 0;
    std::size_t running = 0, queued = 0, last_instances = 0;
    double snapshot_ms = 0, maximum_snapshot_ms = 0;
    double worker_ms = 0, maximum_worker_ms = 0;
};

// One serial worker owns the canonical cache. One latest-only queued camera
// view; inputs never borrow live road/page storage. Camera movement retains
// the published population until another ready view arrives. Content changes
// reject old-world jobs; they must never put trees back onto edited roads.
class AsyncTerrainVegetation {
public:
    AsyncTerrainVegetation();
    ~AsyncTerrainVegetation();
    AsyncTerrainVegetation(const AsyncTerrainVegetation&) = delete;
    AsyncTerrainVegetation& operator=(const AsyncTerrainVegetation&) = delete;
    // Returns true when displayed old-world vegetation must be cleared.
    bool request(const terrain::TerrainHeightfield& terrain,
        const transport::RoadNetworkSource& roads, std::uint64_t road_revision,
        TerrainVegetationView view);
    [[nodiscard]] std::optional<TerrainVegetationResult> poll();
    void invalidate(); // Nonblocking, including while a job is running.
    [[nodiscard]] const AsyncTerrainVegetationMetrics& metrics() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
    void launch();
};

} // namespace metroplex::graphics
