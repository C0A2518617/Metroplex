#pragma once

#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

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
    bool load_station(const std::filesystem::path& artifact,
        const assets::PublishedAssetCatalog& catalog, std::string* error = nullptr);
    bool load_train(const std::filesystem::path& artifact, const rail::RailNetwork& network,
        const assets::PublishedAssetCatalog& catalog, std::string* error = nullptr);

    void clear_station() noexcept;
    void clear_train() noexcept;

    [[nodiscard]] bool station_visible() const noexcept { return station_visible_; }
    [[nodiscard]] bool train_visible() const noexcept { return train_visible_; }
    [[nodiscard]] assets::AssetRevision dependency() const noexcept { return dependency_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    [[nodiscard]] const rail::StationDocument& station_document() const noexcept {
        return station_document_;
    }
    [[nodiscard]] const rail::TrainDocument& train_document() const noexcept {
        return train_document_;
    }

    bool append_visuals(graphics::RoadRenderMesh& rail_mesh,
        const rail::RailNetwork& network, double visual_time_seconds,
        double fallback_x, double fallback_z, double fallback_elevation,
        RailVerticalSliceMeshMetrics* metrics = nullptr) const;

private:
    bool fail(std::string message, std::string* error);

    bool station_visible_ = false;
    bool train_visible_ = false;
    assets::AssetRevision dependency_{};
    rail::StationDocument station_document_{};
    rail::StationRuntimeDescriptor station_runtime_{};
    rail::TrainDocument train_document_{};
    rail::TrainRuntimeSpec train_runtime_{};
    std::string status_ = "Rail presets are not generated";
    std::uint64_t revision_ = 0U;
};

} // namespace metroplex::app
