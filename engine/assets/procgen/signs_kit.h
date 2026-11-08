#pragma once
// Owner B's private kit interface. The shared contract remains unchanged.
#include "engine/assets/procgen/procgen_contract.h"

namespace metroplex::assets::procgen::signs {
struct CatalogEntry {
    std::string_view text, industry, style;
    SignKind kind;
    std::string_view clean, worn;
    float aspect;
};
// Unknown text resolves by trade word, then storefront trade, then generic.
// Only entries of the requested kind are eligible (no stretched sleeve signs).
// Catalog styles: ink-white, navy-white, red-white, green-white, enamel, tent,
// backlit, outlined, shadow. Exact available (text, style, kind) tuples are in
// sign_catalog.inc. Vertical/square subsets fall back to their generic design
// if that trade has no dedicated design in the requested format.
const CatalogEntry& lookup(const SignSpec&, std::string_view storefront_type);
void append(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&);
void append_tenant_signs(DocumentBuilder&, const BuildingSpec&);
void canopy(DocumentBuilder&, float x, float y, float front, float width, bool canvas);
} // namespace metroplex::assets::procgen::signs
