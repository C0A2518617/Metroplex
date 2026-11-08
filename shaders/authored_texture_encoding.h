#ifndef METROPLEX_AUTHORED_TEXTURE_ENCODING_H
#define METROPLEX_AUTHORED_TEXTURE_ENCODING_H

// Render-only stable texture identity. Existing authored material words keep
// their historical meaning; wider IDs use a separate vertex attribute.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using AuthoredTextureWord = std::uint32_t;
#define AUTHORED_TEXTURE_FUNCTION inline constexpr
#else
#define AuthoredTextureWord uint
#define AUTHORED_TEXTURE_FUNCTION
#endif

static const AuthoredTextureWord authored_texture_legacy_count = 176U;
static const AuthoredTextureWord authored_texture_building_domain = 0x80000000U;
static const AuthoredTextureWord authored_texture_legacy_redirects = 0x40000000U;
static const AuthoredTextureWord authored_texture_count_mask = 0x3fffffffU;
static const AuthoredTextureWord authored_texture_missing_pool = 0xffffffffU;
static const AuthoredTextureWord authored_texture_resident_state = 1U;

AUTHORED_TEXTURE_FUNCTION AuthoredTextureWord decode_authored_texture_id(
    AuthoredTextureWord roadFlags, AuthoredTextureWord assetMaterial,
    AuthoredTextureWord explicitId) {
    explicitId &= 0x000fffffU;
    if (explicitId != 0U) return explicitId;
    const bool extended = (assetMaterial & 0x40800080U) == 0x00800080U;
    return ((roadFlags >> 24U) & 127U) | (extended ? 128U : 0U);
}

// The old eighth bit belongs only to named photographic materials. A generic
// surface using the same ID must not acquire storefront/window semantics.
AUTHORED_TEXTURE_FUNCTION bool authored_texture_needs_explicit_id(
    AuthoredTextureWord id, AuthoredTextureWord assetMaterial) {
    return id > authored_texture_legacy_count ||
        (id > 127U && (assetMaterial & 0x40800000U) != 0x00800000U);
}

#undef AUTHORED_TEXTURE_FUNCTION
#ifdef __cplusplus
} // namespace metroplex::graphics
#else
#undef AuthoredTextureWord
#endif
#endif
