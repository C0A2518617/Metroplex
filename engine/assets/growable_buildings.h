#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace metroplex::assets {

struct PublishedBuildingAsset {
    AssetRevision revision{};
    AssetDocument document{};
};

struct GrowableBuildingSelection {
    AssetRevision revision{};
    float scale = 1.0F;
};

class GrowableBuildingCatalog {
public:
    void reset_to_builtins();
    void append(const PublishedAssetCatalog& catalog);
    [[nodiscard]] std::optional<GrowableBuildingSelection> select(
        GrowableBuildingUse use, GrowableBuildingDensity density,
        std::uint8_t level, float site_width, float site_depth,
        std::uint64_t variation_seed,
        float site_x = std::numeric_limits<float>::quiet_NaN(),
        float site_z = std::numeric_limits<float>::quiet_NaN()) const;
    [[nodiscard]] const AssetDocument* resolve(const AssetRevision& revision) const noexcept;
    [[nodiscard]] std::span<const PublishedBuildingAsset> assets() const noexcept { return assets_; }
    [[nodiscard]] std::size_t size() const noexcept { return assets_.size(); }

private:
    void rebuild_revision_index();
    std::vector<PublishedBuildingAsset> assets_;
    // Historical built-in revisions resolve saved bindings, but never appear
    // as extra palette entries or new-growth candidates.
    std::vector<PublishedBuildingAsset> legacy_revisions_;
    // Indices (not pointers) preserve lookup validity when the catalog is copied.
    std::vector<std::size_t> revision_index_;
};

[[nodiscard]] std::vector<PublishedBuildingAsset> make_builtin_growable_buildings();

} // namespace metroplex::assets
