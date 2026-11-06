#pragma once

#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_mesh_presentation.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::app {

struct RailVerticalSliceMeshMetrics {
    std::size_t vertices = 0U;
    std::size_t indices = 0U;
    std::size_t additional_upload_bytes = 0U;
    std::uint32_t additional_draws = 0U;
    std::uint32_t additional_uploads = 0U;
};

class RailVerticalSliceRuntime {
public:
    bool generate_station(assets::AssetRevision dependency,
        const assets::PublishedAssetCatalog& catalog,
        const std::filesystem::path& artifact, std::string* error = nullptr);
    bool generate_train(assets::AssetRevision dependency, rail::RailServiceId service,
        const rail::RailNetwork& network, const assets::PublishedAssetCatalog& catalog,
        const std::filesystem::path& artifact, std::string* error = nullptr);
    // Rebuilds the deterministic ten-car generated preset from the immutable
    // revision stored on RailService. City loading must not depend on the
    // optional authoring .mtrain file still existing on disk.
    bool restore_generated_train(assets::AssetRevision dependency,
        rail::RailServiceId service, const rail::RailNetwork& network,
        std::string* error = nullptr);
    bool load_station(const std::filesystem::path& artifact,
        const assets::PublishedAssetCatalog& catalog, std::string* error = nullptr);
    bool load_train(const std::filesystem::path& artifact, const rail::RailNetwork& network,
        const assets::PublishedAssetCatalog& catalog, std::string* error = nullptr);

    // Called once for each simulation step.  The vehicle runtime owns its
    // own fixed tick, so wall-clock rendering never advances a train.
    void tick(const rail::RailNetwork& network);

    void clear_station() noexcept;
    void clear_train() noexcept;

    [[nodiscard]] bool station_visible() const noexcept { return station_visible_; }
    // A loaded artifact is not necessarily safe to render.  A train becomes
    // visible only while its service is active, depot-connected, and has a
    // valid bound route.
    [[nodiscard]] bool train_visible() const noexcept { return train_visible_; }
    // Generic fleet rendering excludes only a train that this authored slice
    // is actually drawing. Selecting a route in the management UI must never
    // hide its ordinary generated consist.
    [[nodiscard]] rail::RailServiceId visible_train_service_id() const noexcept {
        return train_visible_ ? train_document_.service_id : 0U;
    }
    [[nodiscard]] bool train_loaded() const noexcept { return train_loaded_; }
    [[nodiscard]] bool train_operating() const noexcept { return train_visible_; }
    // Read-only access lets selection share the exact formation route poses.
    [[nodiscard]] const rail::RailVehicleRuntime* train_vehicle_runtime() const noexcept {
        return train_vehicle_runtime_.get();
    }
    [[nodiscard]] std::uint64_t train_binding_revision() const noexcept {
        return train_binding_revision_;
    }
    bool remove_trainset(rail::RailNetwork&, std::uint32_t trainset_index);
    [[nodiscard]] std::span<const rail::RailVehiclePose> train_poses() const noexcept;
    // Same vehicle ordering as train_poses(); no presentation copy or clock.
    [[nodiscard]] std::span<const rail::RailVehicleState> train_states() const noexcept;
    [[nodiscard]] double visual_dwell_seconds(const rail::RailNetwork&,
        std::size_t vehicle_index) const noexcept;
    [[nodiscard]] std::optional<rail::RailVehicleRuntimePersistentState>
    capture_train_runtime_state() const;
    [[nodiscard]] bool restore_train_runtime_state(const rail::RailNetwork&,
        const rail::RailVehicleRuntimePersistentState&, std::string* error = nullptr);
    [[nodiscard]] assets::AssetRevision dependency() const noexcept { return dependency_; }
    // The ready station preset is an immutable binding candidate.  Placement
    // owns the resulting copy on its individual RailStation; it is never a
    // global visual applied to whichever station happens to be first.
    [[nodiscard]] std::optional<rail::StationDocumentRevision>
    active_station_binding() const noexcept { return station_binding_; }
    // The immutable rail/station layer and the moving train layer deliberately
    // have independent cache keys.  A fixed-tick vehicle pose must never make
    // the renderer rebuild the (potentially large) terrain-clipped rail mesh.
    [[nodiscard]] std::uint64_t static_visual_revision() const noexcept {
        return static_visual_revision_;
    }
    [[nodiscard]] std::uint64_t train_visual_revision() const noexcept {
        return train_visual_revision_;
    }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    [[nodiscard]] const rail::StationDocument& station_document() const noexcept {
        return station_document_;
    }
    [[nodiscard]] const rail::TrainRuntimeSpec& train_spec() const noexcept { return train_runtime_; }
    [[nodiscard]] const rail::TrainDocument& train_document() const noexcept {
        return train_document_;
    }

    // OBJ decoding is an explicit, bounded authoring/loading step. Rendering
    // only consumes entries made ready here and therefore never opens an
    // asset file while rebuilding the static rail mesh. The active station
    // preset is primed first, followed by unique placed-station revisions.
    // At most eight immutable decorators are retained; additional or missing
    // assets keep their generated structural station visual.
    bool prime_station_asset_decorators(const rail::RailNetwork& network,
        const assets::PublishedAssetCatalog& catalog,
        const std::filesystem::path& asset_root, std::string* error = nullptr);

    // Static preset visuals (currently station components) are appended to
    // the rail topology mesh.  They change only when an authoring/preset
    // action changes their content or visibility. The catalog and root are
    // lookup keys for already-primed decorators; this method performs no
    // filesystem reads and safely falls back to structural station geometry.
    bool append_static_visuals(graphics::RoadRenderMesh& rail_mesh,
        const rail::RailNetwork& network, double fallback_x, double fallback_z,
        double fallback_elevation, RailVerticalSliceMeshMetrics* metrics = nullptr,
        const graphics::RoadRenderBounds* render_bounds = nullptr,
        const assets::PublishedAssetCatalog* asset_catalog = nullptr,
        const std::filesystem::path& asset_root = {},
        std::vector<graphics::RailObjectRenderRange>* object_ranges = nullptr) const;
    // Same live inputs as the legacy composition; only the immutable prefix's
    // range/glazing work has already run on a worker.
    bool append_static_visuals(graphics::RailMeshPresentation& rail_mesh,
        const rail::RailNetwork& network, double fallback_x, double fallback_z,
        double fallback_elevation, RailVerticalSliceMeshMetrics* metrics = nullptr,
        const graphics::RoadRenderBounds* render_bounds = nullptr,
        const assets::PublishedAssetCatalog* asset_catalog = nullptr,
        const std::filesystem::path& asset_root = {},
        std::vector<graphics::RailObjectRenderRange>* object_ranges = nullptr) const;
    // The train is a tiny independently uploaded overlay.  Its geometry is
    // rebuilt only at the simulation pose cadence and is never appended to
    // the static topology mesh.
    bool build_train_visuals(graphics::RoadRenderMesh& train_mesh,
        const rail::RailNetwork& network,
        RailVerticalSliceMeshMetrics* metrics = nullptr,
        rail::RailServiceId hidden_service = 0U,
        std::uint32_t hidden_trainset = ~0U,
        double fixed_tick_interpolation = 1.0,
        const terrain::TerrainHeightfield* terrain = nullptr,
        const graphics::RoadRenderBounds* render_bounds = nullptr,
        rail::RailServiceId selected_service = 0U,
        std::uint32_t selected_trainset = ~0U,
        const rail::StationPedestrianRuntime* pedestrians = nullptr,
        graphics::RoadRenderMesh* selected_geometry = nullptr,
        rail::RailServiceId hovered_service = 0U,
        std::uint32_t hovered_trainset = ~0U,
        graphics::RoadRenderMesh* hovered_geometry = nullptr,
        std::vector<graphics::IndividualVisualRange>* individuals = nullptr) const;

    // Compatibility composition used by focused non-renderer tests.  Runtime
    // rendering should call the two methods above independently.
    bool append_visuals(graphics::RoadRenderMesh& rail_mesh,
        const rail::RailNetwork& network, double visual_time_seconds,
        double fallback_x, double fallback_z, double fallback_elevation,
        RailVerticalSliceMeshMetrics* metrics = nullptr) const;

private:
    bool build_static_visuals(graphics::RoadRenderMesh& station_mesh,
        const rail::RailNetwork&, double fallback_x, double fallback_z, double fallback_elevation,
        RailVerticalSliceMeshMetrics*, const graphics::RoadRenderBounds*,
        const assets::PublishedAssetCatalog*, const std::filesystem::path&,
        std::vector<graphics::RailObjectRenderRange>*) const;
    bool fail(std::string message, std::string* error);
    [[nodiscard]] bool bind_train_runtime(const rail::RailNetwork&, std::string& error);
    [[nodiscard]] std::optional<rail::StationDocumentRevision>
    make_station_binding(const rail::StationDocument&,
        const rail::StationRuntimeDescriptor&) const;
    [[nodiscard]] static std::optional<rail::StationRuntimeDescriptor>
    runtime_for_station_binding(const rail::StationDocumentRevision&);
    [[nodiscard]] std::uint64_t binding_signature(const rail::RailNetwork&) const noexcept;
    void refresh_train_presentation(const rail::RailNetwork&,
        const rail::RailVehicleTickResult* tick_result = nullptr);
    void set_train_presentation(bool visible, std::string_view status);
    void invalidate_static_visual() noexcept;
    void invalidate_train_visual() noexcept;

    struct StationDecoratorCacheEntry {
        assets::AssetRevision revision{};
        std::uint64_t document_hash = 0U;
        std::filesystem::path asset_root;
        graphics::RoadRenderMesh mesh;
    };
    [[nodiscard]] const graphics::RoadRenderMesh* ready_station_asset_decorator(
        const rail::StationDocumentRevision&, const assets::PublishedAssetCatalog*,
        const std::filesystem::path&) const;

    std::uint64_t train_binding_revision_ = 0U;
    bool station_visible_ = false;
    bool train_visible_ = false;
    bool train_loaded_ = false;
    assets::AssetRevision dependency_{};
    rail::StationDocument station_document_{};
    rail::StationRuntimeDescriptor station_runtime_{};
    std::optional<rail::StationDocumentRevision> station_binding_;
    rail::TrainDocument train_document_{};
    rail::TrainRuntimeSpec train_runtime_{};
    std::unique_ptr<rail::RailVehicleRuntime> train_vehicle_runtime_;
    std::string train_binding_error_;
    std::uint64_t pending_binding_signature_ = 0U;
    bool binding_attempted_ = false;
    bool topology_rebind_attempted_ = false;
    std::string status_ = "Rail presets are not generated";
    std::uint64_t static_visual_revision_ = 0U;
    std::uint64_t train_visual_revision_ = 0U;
    std::uint64_t revision_ = 0U;
    // Published revisions are immutable. Cache a small number of explicitly
    // primed local-space decorators; const render paths can only read it.
    std::vector<StationDecoratorCacheEntry> station_decorator_cache_;
};

} // namespace metroplex::app
