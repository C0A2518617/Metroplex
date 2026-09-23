#pragma once

#include "engine/assets/growable_buildings.h"

#include <optional>

namespace metroplex::asset_cli {

// A built-in revision may already be bound into saved cities. Authoring starts
// from its geometry and palette, but must never reuse that immutable identity.
inline std::optional<assets::AssetDocument> editable_builtin(
    const assets::GrowableBuildingCatalog& catalog, std::size_t index) {
    if (index >= catalog.size()) return std::nullopt;
    auto document = catalog.assets()[index].document;
    const auto builtin_id = catalog.assets()[index].revision.id;
    do { document.id = assets::make_asset_uuid(); } while (document.id == builtin_id);
    document.revision = 0U;
    return document;
}

} // namespace metroplex::asset_cli
