#pragma once
#include "engine/graphics/metro_view.h"
#include "engine/graphics/building_body_handoff.h"
#include "engine/graphics/visual_tuning.h"
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {
// Recomputed from the current camera and active renderer resources; never a
// cached visibility decision or a guess from an application overview hash.
struct BuildingDetailDrawIntent {
    CameraProjection projection = CameraProjection::Orthographic;
    MetroZoomBand metro_band = MetroZoomBand::Close;
    VisualDetailBand visual_band = VisualDetailBand::UltraNear;
    MetroGroundFootprint footprint;
    bool valid = false, overview_covers_view = false;
    bool draw_buildings = true, optional_details_may_draw = true;
    bool native_body_owner=false;
    [[nodiscard]] bool may_request_optional() const noexcept {
        // Preserve all Perspective prewarm behavior. Unknown state fails open.
        return projection != CameraProjection::Orthographic || !valid || optional_details_may_draw;
    }
};

[[nodiscard]] inline BuildingDetailDrawIntent resolve_building_detail_draw_intent(
    const RoadCamera& camera, std::uint32_t width, std::uint32_t height,
    MetroZoomBand previous_metro, VisualDetailBand previous_visual,
    const VisualTuningValues& tuning, bool current_view_resources_known,
    bool overlay_vertices_present, bool overlay_indices_present,
    const RoadRenderBounds& active_overview_bounds,
    BuildingBodyProof wanted={},BuildingBodyProof published={},bool complete_scene=false,
    bool tiled_visible=false,bool native_nonempty=false,BuildingProxyRange proxy={},
    std::uint32_t overlay_count=0,BuildingProxyRange rock={}) noexcept {
    BuildingDetailDrawIntent result;
    result.projection = camera.projection;
    if (!width || !height) return result;
    // Retain the renderer's original float aspect and selector hysteresis.
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    result.metro_band = metro_zoom_band(camera.world_height, static_cast<double>(aspect), previous_metro);
    result.visual_band = visual_detail_band_for_camera(height, camera.distance, camera.vertical_fov,
        camera.world_height, camera.projection == CameraProjection::Perspective, previous_visual, tuning);
    result.footprint = metro_camera_ground_footprint(camera, width, height, camera.target_height);
    result.overview_covers_view = overlay_vertices_present && overlay_indices_present &&
        metro_overview_covers_footprint(active_overview_bounds, result.footprint);
    result.draw_buildings = metro_draw_buildings(result.metro_band, result.overview_covers_view);
    result.optional_details_may_draw = result.draw_buildings && result.visual_band <= VisualDetailBand::Mid;
    result.valid = current_view_resources_known && result.footprint.valid &&
        (!(overlay_vertices_present && overlay_indices_present) || metro_bounds_valid(active_overview_bounds)) &&
        std::isfinite(camera.world_height) && camera.world_height > 0.0 &&
        std::isfinite(camera.distance) && std::isfinite(camera.pitch) && std::isfinite(camera.yaw) &&
        std::isfinite(camera.center_x) && std::isfinite(camera.center_y) &&
        std::isfinite(camera.target_height) && std::isfinite(camera.vertical_fov);
    result.native_body_owner=district_native_body_owner(camera.projection==CameraProjection::Orthographic,
        static_cast<int>(result.metro_band),static_cast<int>(result.visual_band),result.overview_covers_view,
        result.valid,complete_scene,tiled_visible,native_nonempty,proxy,overlay_count,rock,wanted,published);
    if(result.native_body_owner) {
        result.draw_buildings=true;
        result.optional_details_may_draw=result.visual_band<=VisualDetailBand::Mid;
    }
    return result;
}
} // namespace metroplex::graphics
