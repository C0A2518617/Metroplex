#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/graphics/road_render.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace metroplex::graphics {

struct PreviewTextureContext;
// Reuse a validated manifest within one synchronous batch. Outside a scope,
// previews continue to reload it on every call so editor changes are visible.
class AssetPreviewTextureScope {
public:
    AssetPreviewTextureScope();
    ~AssetPreviewTextureScope();
    AssetPreviewTextureScope(const AssetPreviewTextureScope&) = delete;
    AssetPreviewTextureScope& operator=(const AssetPreviewTextureScope&) = delete;
private:
    std::unique_ptr<PreviewTextureContext> context_;
    PreviewTextureContext* previous_ = nullptr;
};

struct AssetPreviewLimits {
    std::size_t max_input_bytes = 8U * 1024U * 1024U;
    std::size_t max_vertices = 100000;
    std::size_t max_indices = 300000;
    // Distant city facade: retain the outward face of sub-20cm applied
    // panels, including its exact material/UVs. Large masses are untouched.
    bool compact_facade_panels = false;
    // Exact complement of compact geometry; never repeats its outward faces.
    bool facade_detail_only = false;
    // Preview normal condition by default; negative includes every variant.
    int condition_band = 0;
    bool mid_detail_only = false;
};

// Builds the complete editable document (procedural objects, arrays, and an
// optional legacy OBJ) into the shared runtime preview mesh.
[[nodiscard]] bool build_asset_preview_mesh(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, RoadRenderMesh& output,
    std::string* error = nullptr, AssetPreviewLimits limits = {});

// Streamed life detail (service fittings, domestic items) that compact city
// bodies omit; it may extend past the compact silhouette.
[[nodiscard]] bool is_authored_life_detail_part(std::string_view name) noexcept;

// Loads a safe, root-relative ASCII OBJ and converts it to the existing basic
// preview mesh contract (authored normals are used for face shading because
// RoadRenderVertex has no normal attribute). The importer is render-only: it never
// writes simulation/save state and rejects absolute/parent-traversal paths.
[[nodiscard]] bool load_asset_preview_obj(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, RoadRenderMesh& output,
    std::string* error = nullptr, AssetPreviewLimits limits = {});

// Applies the world transform used by placed/previewed Asset Builder models.
// RoadRenderVertex carries baked face shading rather than normals, so rotating
// its positions is sufficient for the shared basic pipeline.
void transform_asset_preview_mesh(RoadRenderMesh& mesh, double world_x,
    double world_y, double world_z, double rotation_radians) noexcept;

} // namespace metroplex::graphics
