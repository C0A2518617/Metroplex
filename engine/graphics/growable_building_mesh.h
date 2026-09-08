#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"

#include <cstdint>
#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace metroplex::graphics {

struct GrowableBuildingMeshMetrics {
    std::uint64_t authored_buildings = 0U;
    std::uint64_t construction_proxies = 0U;
    std::uint64_t missing_revisions = 0U;
    std::uint64_t skipped_limits = 0U;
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
    // Usage-specific facade cues. These are mesh diagnostics only; the
    // geometry remains presentation-only and never enters simulation state.
    std::uint64_t residential_balcony_props = 0U;
    std::uint64_t commercial_sign_props = 0U;
    std::uint64_t office_mullion_props = 0U;
    std::uint64_t industrial_pipe_bridge_props = 0U;
    // Stable IDs for bodies that were actually emitted into the returned
    // mesh.  Presentation passes use this instead of guessing from the asset
    // binding: a valid binding can still be rejected by terrain or the hard
    // mesh budget, and dressing an empty lot would expose that rejection as a
    // floating car park or garden.
    std::vector<building::BuildingId> rendered_building_ids;
};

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
[[nodiscard]] GrowableBuildingRevisions growable_building_revisions(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick);
[[nodiscard]] std::uint64_t growable_building_body_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick);

[[nodiscard]] bool build_growable_building_mesh(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick,
    RoadRenderMesh& output,
    GrowableBuildingMeshMetrics* metrics = nullptr,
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
    std::string* error = nullptr);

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
    std::string* error = nullptr);

// Repeated-model stress fixture using runtime transforms, material seeds and lot dressing.
[[nodiscard]] bool build_growable_building_street_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t asset_index,
    RoadRenderMesh& output, std::string* error = nullptr);
} // namespace metroplex::graphics
