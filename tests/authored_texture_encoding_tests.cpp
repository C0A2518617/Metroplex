#include "engine/graphics/road_render.h"
#include <array>
#include <iostream>
#include <limits>

int main() {
    using namespace metroplex::graphics;
    const auto check=[](bool value,const char* message) {
        if (!value) std::cerr << message << '\n';
        return value;
    };
    bool passed=true;
    for (const auto id : std::array<std::uint32_t,8>{1U,127U,128U,176U,255U,256U,2000U,
            0x000fffffU}) {
        // Explicit identity survives every legacy discriminator, cutoff and
        // lighting flag, including the old 7-bit wrap boundaries.
        for (const auto material : std::array<std::uint32_t,5>{0U,0x00800080U,
                0x40000080U,0x8000ff03U,0xffffffffU})
            passed &= check(decode_authored_texture_id(0xffffffffU,material,id)==id,
                "explicit stable texture ID changed under legacy metadata");
    }
    passed &= check(decode_authored_texture_id(16U<<24U,0U,0xabc00000U)==16U &&
        decode_authored_texture_id(0U,0U,0xabc007d0U)==2000U,
        "building metadata changed texture identity");
    passed &= check(decode_authored_texture_id(16U<<24U,1U<<7U,0U)==16U,
        "window seed became a photographic texture bit");
    passed &= check(decode_authored_texture_id(16U<<24U,0x00800080U,0U)==144U,
        "legacy photographic texture lost its eighth bit");
    passed &= check(decode_authored_texture_id(16U<<24U,0x40800080U,0U)==16U,
        "clear glazing acquired a photographic texture bit");
    for (std::uint32_t band=0;band<4U;++band) for (std::uint32_t cls=0;cls<16U;++cls)
        for (std::uint32_t seed=0;seed<64U;++seed) {
            const auto word=pack_authored_building_metadata(2000U,band,
                static_cast<AuthoredBuildingMaterial>(cls),seed);
            passed &= check((word & authored_texture_id_mask)==2000U &&
                authored_building_band(word)==band &&
                static_cast<std::uint32_t>(authored_building_material(word))==cls &&
                authored_building_seed(word)==seed &&
                decode_authored_texture_id(0U,0U,word)==2000U,
                "building metadata and texture ID overlap");
        }
    passed &= check(!authored_texture_needs_explicit_id(127U,0U) &&
        authored_texture_needs_explicit_id(128U,0U) &&
        !authored_texture_needs_explicit_id(128U,0x00800000U) &&
        !authored_texture_needs_explicit_id(176U,0x00800000U) &&
        authored_texture_needs_explicit_id(177U,0x00800000U) &&
        authored_texture_needs_explicit_id(2000U,0U),
        "generic/legacy material transport boundary is ambiguous");
    return passed ? 0 : 1;
}
