#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"

#include <cstdint>
#include <limits>
#include <memory>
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

// Exact historical catalogue for reviewing the immutable models predating the
// reference batch. Ordinary worlds always use Current (the default).
enum class BuiltinBuildingRevisions { Current, BeforeReferenceBatch };
// Environment preserves the production configuration; explicit modes do not consult it.
enum class GeneratedBuildingMode { Environment, Off, Mix, Only };

class GrowableBuildingCatalog {
public:
    void reset_to_builtins(BuiltinBuildingRevisions revisions = BuiltinBuildingRevisions::Current);
    void reset_to_builtins(BuiltinBuildingRevisions revisions, GeneratedBuildingMode mode);
    void append(const PublishedAssetCatalog& catalog);
    [[nodiscard]] std::optional<GrowableBuildingSelection> select(
        GrowableBuildingUse use, GrowableBuildingDensity density,
        std::uint8_t level, float site_width, float site_depth,
        std::uint64_t variation_seed,
        float site_x = std::numeric_limits<float>::quiet_NaN(),
        float site_z = std::numeric_limits<float>::quiet_NaN()) const;
    [[nodiscard]] const AssetDocument* resolve(const AssetRevision& revision) const noexcept;
    [[nodiscard]] std::span<const PublishedBuildingAsset> assets() const noexcept { return data().assets; }
    [[nodiscard]] std::size_t size() const noexcept { return data().assets.size(); }
    [[nodiscard]] bool shares_snapshot_with(const GrowableBuildingCatalog& other) const noexcept { return data_ == other.data_; }

private:
    struct Data {
        std::vector<PublishedBuildingAsset> assets;
        // Saved bindings can resolve old revisions without adding palette entries.
        std::vector<PublishedBuildingAsset> legacy_revisions;
        std::vector<std::size_t> revision_index;
    };
    static void rebuild_revision_index(Data&);
    [[nodiscard]] const Data& data() const noexcept {
        static const Data empty;
        return data_ ? *data_ : empty;
    }
    // Workers share a complete immutable catalog. Publishing/resetting builds a
    // replacement; it cannot mutate documents still held by an older snapshot.
    // A moved-from catalog has the same safe query surface as an empty catalog.
    std::shared_ptr<const Data> data_;
};

[[nodiscard]] std::vector<PublishedBuildingAsset> make_builtin_growable_buildings(
    BuiltinBuildingRevisions revisions = BuiltinBuildingRevisions::Current);

[[nodiscard]] std::vector<PublishedBuildingAsset> make_builtin_growable_buildings(
    BuiltinBuildingRevisions revisions, GeneratedBuildingMode mode);

} // namespace metroplex::assets
