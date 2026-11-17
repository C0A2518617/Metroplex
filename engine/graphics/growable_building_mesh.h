#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"

#include <cstdint>
#include <cmath>
#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <memory>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::graphics {

struct BuildingGroundingSample;

inline float growable_skyline_vertical_scale(std::uint16_t floors) noexcept {
    // The three metropolis landmarks extend the existing bounded tower range.
    // Keep every pre-existing <=56-floor asset and footprint unchanged.
    if (floors > 56U) return std::min(2.60F,1.70F+static_cast<float>(floors-56U)*0.055F);
    return floors >= 40U ? std::min(1.70F,1.15F+static_cast<float>(floors-40U)*0.035F) : 1.0F;
}

inline float growable_authored_vertical_scale(std::uint16_t floors,
    float authored_height,float fitted_scale,float height_variation,
    bool metropolitan_authored, bool fixed_storeys = false,
    bool procedural_storeys = false) noexcept {
    // Large public facilities contain metre-authored entrances and storeys.
    // Preserve their proportions even when an old save fits the new asset to
    // a smaller parcel or carries an unrelated simulation floor count.
    if (fixed_storeys && std::isfinite(height_variation) && height_variation > 0.F)
        return 1.F / height_variation;
    // Procedural facades have explicit metre-authored storeys. Lot fitting is
    // horizontal, so preserve their authored doors and floor spacing despite
    // both lot fitting and the generic height variation.
    if (procedural_storeys && std::isfinite(fitted_scale) && fitted_scale > 0.F &&
        std::isfinite(height_variation) && height_variation > 0.F) {
        // The model already contains its complete tower. A simulation floor
        // count must not stretch the facade, entrances or roof vertically.
        return 1.F / (fitted_scale * height_variation);
    }
    const auto legacy=growable_skyline_vertical_scale(floors);
    // Metre-authored towers already contain their occupied storeys, doors and
    // crowns. A 72-floor simulation binding must not stretch a 46m tenant
    // building into a 170m tower with the same ten window rows. Correct only
    // the legacy metropolis scaling range; small cities remain unchanged.
    if (!metropolitan_authored || floors<40U || !std::isfinite(authored_height) ||
        !std::isfinite(fitted_scale) || !std::isfinite(height_variation) ||
        authored_height<=0.F || fitted_scale<=0.F || height_variation<=0.F) return legacy;
    const auto target_height=std::min(authored_height*1.20F,static_cast<float>(floors)*3.60F);
    // The horizontal parcel fit is unchanged. Remove excess vertical stretch
    // from the complete transform, including its deterministic height band.
    return std::min(legacy,target_height/(authored_height*fitted_scale*height_variation));
}

struct GrowableBuildingMeshMetrics {
    std::uint64_t authored_buildings = 0U;
    std::uint64_t body_vertices = 0U;
    std::uint64_t compact_buildings = 0U;
    std::uint64_t construction_proxies = 0U;
    std::uint64_t missing_revisions = 0U;
    std::uint64_t skipped_limits = 0U;
    std::uint64_t unbound = 0U;
    std::uint64_t no_candidate = 0U;
    std::uint64_t skipped_steep_terrain = 0U;
    // Low-poly, deterministic lot dressing instances appended around the
    // authored building (including the existing plinth and roof accents).
    std::uint64_t dressed_props = 0U;
    // Phase-2 roof vocabulary counters. These are diagnostics only and do not
    // participate in simulation/save state.
    std::uint64_t solar_panel_props = 0U;
    std::uint64_t roof_fence_props = 0U;
    std::uint64_t emergency_stair_props = 0U;
    // Medium/high urban masses receive one broad podium cornice and eligible
    // flat roofs receive a four-sided coping. These are deliberately tracked
    // separately from small equipment because their job is block-camera
    // architectural depth, not prop density.
    std::uint64_t facade_cornice_props = 0U;
    std::uint64_t roof_coping_props = 0U;
    // Phase-3 industrial identity counters. These are diagnostics only; the
    // props remain ordinary low-poly mesh geometry and do not become entities.
    std::uint64_t industrial_loading_yard_props = 0U;
    std::uint64_t industrial_tank_props = 0U;
    std::uint64_t industrial_stack_props = 0U;
    std::uint64_t industrial_exhaust_props = 0U;
    std::uint64_t industrial_activity_light_props = 0U;
    // Usage-specific facade cues. These are mesh diagnostics only; the
    // geometry remains presentation-only and never enters simulation state.
    std::uint64_t residential_balcony_props = 0U;
    std::uint64_t commercial_sign_props = 0U;
    std::uint64_t localized_sign_props = 0U;
    std::uint64_t night_sign_props = 0U;
    std::uint64_t office_mullion_props = 0U;
    std::uint64_t industrial_pipe_bridge_props = 0U;
    // Stable IDs for bodies that were actually emitted into the returned
    // mesh.  Presentation passes use this instead of guessing from the asset
    // binding: a valid binding can still be rejected by terrain or the hard
    // mesh budget, and dressing an empty lot would expose that rejection as a
    // floating car park or garden.
    std::vector<building::BuildingId> rendered_building_ids;
};

// Presentation-only profile derived from authoritative industrial occupancy.
// Four bands keep mesh rebuilds bounded while making stopped and operating
// factories visibly different. The seed offsets plume arrangements so a row
// of active plants does not read as one synchronized effect.
struct IndustrialActivityVisualProfile {
    std::uint8_t band = 0U;
    std::uint8_t plume_count = 0U;
    bool yard_lights = false;
};

[[nodiscard]] IndustrialActivityVisualProfile industrial_activity_visual_profile(
    const building::BuildingEntity& building) noexcept;

struct GrowableBuildingGalleryLayout {
    std::size_t building_count = 0U;
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double maximum_height = 0.0;
};

using BuildingDataOverlayColor = std::array<float, 4U>;
using BuildingDataOverlayChunk =
    std::array<BuildingDataOverlayColor, building::BuildingUseCount>;

// Hash only inputs that can change authored world geometry or parcel-life
// selection. Continuous occupancy is reduced to the same four activity states
// used by dressing, and construction progress is likewise quantized, so a
// growing city cannot rebuild every authored building every tick.
[[nodiscard]] std::uint64_t growable_building_mesh_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick);

// Body/architectural mesh excludes occupancy-driven parcel-life props.
struct GrowableBuildingRevisions { std::uint64_t body = 0, scene = 0; };
// Caller-owned grounding memo, bounded to 32,768 footprints. A revision pass
// prepares it once against terrain content before sampling individual buildings.
class GrowableRevisionCache {
public:
    GrowableRevisionCache();
    ~GrowableRevisionCache();
    void prepare(const terrain::TerrainHeightfield* terrain);
    BuildingGroundingSample sample(const terrain::TerrainHeightfield* terrain,
        building::BuildingId id, const building::ParcelFootprint& footprint);
    [[nodiscard]] std::size_t size() const noexcept;
private:
    friend struct GrowableRevisionCacheAccess;
    struct State;
    std::unique_ptr<State> state_;
};
[[nodiscard]] GrowableBuildingRevisions growable_building_revisions(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick,
    GrowableRevisionCache* cache = nullptr, const assets::GrowableBuildingCatalog* catalog = nullptr);
[[nodiscard]] std::uint64_t growable_building_body_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick, GrowableRevisionCache* cache = nullptr,
    const assets::GrowableBuildingCatalog* catalog = nullptr);

struct GrowableBuildingTileRevision {
    std::int32_t x = 0, z = 0;
    std::uint64_t revision = 0;
};
// One city traversal; exactly the body revision inputs, grouped by half-open
// 128 m parcel-centre ownership. Callers must additionally track terrain
// content, because mesh grounding may probe a smaller fitted asset footprint.
// Missing/deleted tiles are absent from this list.
[[nodiscard]] std::vector<GrowableBuildingTileRevision> growable_building_tile_revisions(
    const building::ParcelBuildingSystem&, const terrain::TerrainHeightfield*,
    std::uint64_t tick, GrowableRevisionCache* cache = nullptr,
    const assets::GrowableBuildingCatalog* catalog = nullptr);

struct GrowableDetailFocus {
    bool enabled = false;
    double x = 0, z = 0, radius = 260.0;
};

// Combined meshes below the streamed-detail threshold still need room for
// every authored body.  The former fixed 5M ceiling truncated the 200K city
// at roughly 1,800 buildings even though the renderer's finite hard limit is
// substantially larger.  Details remain a later, best-effort phase.
[[nodiscard]] constexpr std::size_t growable_combined_body_vertex_budget(
    std::size_t building_count, bool detail_focus_enabled) noexcept {
    if (detail_focus_enabled) return building_count >= 16'000U ? 24'000'000U : 12'000'000U;
    return building_count >= 1'500U ? 8'000'000U : 5'000'000U;
}

// CompactBase owns complete bodies and permanent ground contact (foundations,
// entrance slabs, loading docks). NearDetails only adds optional geometry;
// removing a streamed detail tile never removes the building's ground support.
// FarBase keeps the same placement and permanent ground, using the authored
// distant shell where available and falling back to CompactBase otherwise.
enum class GrowableMeshLayer { Combined, CompactBase, NearDetails, MidDetails, FarBase };

// Contiguous body vertices emitted for one successfully rendered building.
// Permanent ground and any appended tenant plaque are outside these spans.
struct GrowableBuildingBodySpan {
    building::BuildingId building_id = 0;
    std::size_t first_vertex = 0, vertex_count = 0;
};

struct GrowableBuildingPhysicalBounds {
    building::BuildingId building_id = 0;
    double center_x = 0, center_z = 0, width = 0, depth = 0, rotation = 0;
    double base_elevation = 0, height = 0;
    std::uint64_t visual_seed = 0;
    building::BuildingUse use = building::BuildingUse::Residential;
    std::array<std::array<float,3>,8> fire_surface_sources{};
    std::uint8_t fire_surface_source_count = 0;
};
struct GrowablePhysicalBoundsMetrics {
    std::size_t template_builds = 0, template_scans = 0, cache_hits = 0;
};
// Oriented bounds of the actual compact authored body/construction proxy.
// Uses renderer placement/height transforms; excludes optional lot dressing.
// Template reductions are retained in a bounded, caller-thread cache.
// False reports failure or an observed stop. When supplied, cancelled is true
// only for an observed stop, which leaves output, metrics and error unchanged.
// A completed preview or non-finite bounds failure takes priority over a
// concurrent stop. The optional cancelled output is reset to false on entry.
// Individual asset generation and I/O remain non-interruptible; no deadline is
// implied. The default token preserves the ordinary complete-capture path.
[[nodiscard]] bool capture_growable_building_physical_bounds(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick,
    std::vector<GrowableBuildingPhysicalBounds>& output,
    GrowablePhysicalBoundsMetrics* metrics = nullptr, std::string* error = nullptr,
    std::stop_token stop_token = {}, bool* cancelled = nullptr);

[[nodiscard]] bool build_growable_building_mesh(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick,
    RoadRenderMesh& output,
    GrowableBuildingMeshMetrics* metrics = nullptr,
    std::string* error = nullptr,
    GrowableDetailFocus detail_focus = {},
    GrowableMeshLayer layer = GrowableMeshLayer::Combined,
    const RoadRenderBounds* region = nullptr,
    building::BuildingId only_building = 0,
    bool include_destroyed_body = false,
    std::span<const building::BuildingEntity* const> tile_members = {},
    std::vector<GrowableBuildingBodySpan>* body_spans = nullptr,
    bool experimental_far_house_shell = false);

// Capture one actual transformed authored body, excluding yard/roof props.
// Call before demolition removes its asset binding; intended for bounded
// destruction fragments, not a second whole-city render pass.
[[nodiscard]] bool capture_growable_building_body_mesh(
    const building::ParcelBuildingSystem& system, const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick, building::BuildingId building_id, RoadRenderMesh& output,
    std::string* error = nullptr);

// Builds only the authored building bodies, preserving their exact world
// transforms while replacing material color with a simulation-data color.
// Lot dressing stays in the subdued base scene, so trees, cars and props do
// not masquerade as land-price samples.
[[nodiscard]] bool build_growable_building_data_overlay_mesh(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick,
    std::span<const BuildingDataOverlayChunk> chunk_colors,
    std::optional<building::BuildingUse> use_override,
    RoadRenderMesh& output,
    std::string* error = nullptr,
    const std::unordered_map<std::uint64_t, BuildingDataOverlayColor>* road_colors = nullptr,
    const RoadRenderBounds* region = nullptr);

// Builds one deterministic instance of every published growable asset. This
// is a renderer QA gallery, not simulation state; it is used by the automated
// midnight/noon visual capture command.
[[nodiscard]] bool build_growable_building_gallery_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* layout = nullptr,
    std::string* error = nullptr);

// Builds a camera-aligned one-row detail page from a consecutive slice of the
// catalog.  It is used for close material/contact-sheet captures where the
// complete gallery would make individual facades too small to inspect.
[[nodiscard]] bool build_growable_building_gallery_page_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    std::size_t first_asset,
    std::size_t maximum_buildings,
    RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* layout = nullptr,
    std::string* error = nullptr,
    bool operating_industrial = false,
    std::string_view appearance_id = {},
    std::uint64_t reference_revision = 0U);

// Repeated-model stress fixture using runtime transforms, material seeds and lot dressing.
[[nodiscard]] bool build_growable_building_street_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t asset_index,
    RoadRenderMesh& output, std::string* error = nullptr);

// Mixed renderer-QA street. Each catalog index is instantiated exactly once,
// in caller order, through the same preview mesh and lot-dressing path as the
// repeated street fixture. This is not a second building selection system.
[[nodiscard]] bool build_growable_building_mixed_street_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    std::span<const std::size_t> asset_indices,
    RoadRenderMesh& output, std::string* error = nullptr);
} // namespace metroplex::graphics
