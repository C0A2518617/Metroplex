#pragma once
#include "engine/assets/raised_lettering.h"
#include "engine/assets/facility_advertising.h"
#include "engine/assets/department_store.h"

namespace metroplex::assets {
inline constexpr bool is_japan_large_facility(std::size_t index) noexcept {
    return index == 28U || index == 33U;
}

namespace japan_large_facilities {
using kansa_buildings::Author;

// All dimensions are metres. Ground, public frontage and upper floors are
// authored separately so enlarging the site never enlarges doors or storeys.
inline void mass(Author& a, const char* name, float x, float z, float w, float d,
                 float bottom, float top, unsigned material) {
    auto& object = a.box(name, x, (bottom + top) * .5F, z, w, top - bottom, d, material);
    object.face_materials[4] = 1;
}

inline void curtain_wall(Author& a, float x, float z, float w, float d,
                         float bottom, float top, unsigned floors, unsigned pier = 9,
                         bool campaign_bay = false) {
    const float h = top - bottom, pitch = h / static_cast<float>(floors);
    for (const float side : {-1.F, 1.F}) {
        const float front = z + side * (d * .5F + .035F);
        if (campaign_bay && side > 0) {
            // Lower service bay is an opaque exhibition wall. The occupied
            // panes end at its edge, and resume above it at 27 metres.
            a.box("Office curtain glazing [face +Z]", -3.2F, (bottom + top) * .5F,
                  front, 17.28F, h - .16F, .06F, 6);
            a.box("Office glazing above exhibition bay [face +Z]", 7.64F, 44.96F,
                  front, 4.40F, 35.92F, .06F, 6);
            a.box("Office dedicated exhibition wall", 7.65F, 19.F, front + .02F,
                  4.42F, 16.F, .12F, 5);
        } else {
            a.box("Office curtain glazing [face +Z]", x, (bottom + top) * .5F, front,
                  w - .32F, h - .16F, .06F, 6);
            if (side < 0) a.d.objects.back().name = "Office curtain glazing [face -Z]";
        }
        a.box("Office recessed floor spandrels", x, bottom + .37F, front + side * .04F,
              w - .28F, .56F, .09F, 4);
        a.repeat(1, floors, 1, 0, pitch, 0);
        a.box("Office fine horizontal transoms", x, bottom + .70F, front + side * .065F,
              w - .25F, .085F, .09F, 7);
        a.repeat(1, floors, 1, 0, pitch, 0);
        const unsigned bays = std::max(3U, static_cast<unsigned>(w / 3.8F));
        const float dx = (w - .36F) / static_cast<float>(bays);
        a.box("Office full height facade fins", x - w * .5F + .18F,
              (bottom + top) * .5F, front + side * .15F, .20F, h, .32F, pier);
        a.repeat(bays + 1, 1, 1, dx, 0, 0);
        a.box("Office intermediate glazing mullions", x - w * .5F + .18F + dx * .5F,
              (bottom + top) * .5F, front + side * .075F, .065F, h, .10F, 7);
        a.repeat(bays, 1, 1, dx, 0, 0);

        const float flank = x + side * (w * .5F + .035F);
        a.box("Office side curtain glazing", flank, (bottom + top) * .5F, z,
              .06F, h - .16F, d - .32F, 6);
        a.box("Office side recessed spandrels", flank + side * .04F, bottom + .37F, z,
              .09F, .56F, d - .28F, 4);
        a.repeat(1, floors, 1, 0, pitch, 0);
        a.box("Office side fine transoms", flank + side * .065F, bottom + .70F, z,
              .09F, .085F, d - .25F, 7);
        a.repeat(1, floors, 1, 0, pitch, 0);
        const unsigned side_bays = std::max(3U, static_cast<unsigned>(d / 3.8F));
        const float dz = (d - .36F) / static_cast<float>(side_bays);
        a.box("Office side full height fins", flank + side * .15F, (bottom + top) * .5F,
              z - d * .5F + .18F, .32F, h, .20F, pier);
        a.repeat(1, 1, side_bays + 1, 0, 0, dz);
        a.box("Office side intermediate mullions", flank + side * .075F,
              (bottom + top) * .5F, z - d * .5F + .18F + dz * .5F, .10F, h, .065F, 7);
        a.repeat(1, 1, side_bays, 0, 0, dz);
    }
}

inline void planter(Author& a, float x, float z, float width, float y) {
    a.box("Integrated plaza planter", x, y + .30F, z, width, .60F, 1.05F, 5);
    a.box("Clipped terrace planting", x, y + .73F, z, width - .20F, .35F, .84F, 13);
}

inline void guard(Author& a, float x, float z, float width, float y) {
    const unsigned pickets = std::max(2U, static_cast<unsigned>(width / .16F));
    const float spacing = width / static_cast<float>(pickets);
    for (unsigned first = 0; first <= pickets; first += 64) {
        a.box("Terrace slender metal pickets", x - width * .5F + first * spacing,
              y + .57F, z, .025F, 1.10F, .045F, 7);
        a.repeat(std::min(64U, pickets + 1 - first), 1, 1, spacing, 0, 0);
    }
    a.box("Terrace lower rail", x, y + .09F, z, width, .045F, .075F, 7);
    a.box("Terrace continuous handrail", x, y + 1.14F, z, width + .08F, .06F, .09F, 7);
    a.box("Terrace balustrade posts", x - width * .5F, y + .55F, z, .065F, 1.1F, .10F, 7);
    a.repeat(5, 1, 1, width * .25F, 0, 0);
}

inline void bench(Author& a, float x, float z, float width, float y) {
    a.box("Plaza bench timber seat", x, y + .45F, z, width, .12F, .52F, 8);
    a.box("Plaza bench stone feet", x - width * .32F, y + .21F, z, .20F, .42F, .42F, 5);
    a.repeat(2, 1, 1, width * .64F, 0, 0);
}

inline void plant_screen(Author& a, float x, float z, float w, float d, float y, float h) {
    for (float side : {-1.F, 1.F}) {
        a.box("Mechanical screen louver blades", x, y + .20F, z + side * d * .5F,
              w, .14F, .14F, 7);
        a.repeat(1, static_cast<unsigned>(h / .32F), 1, 0, .32F, 0);
        a.box("Mechanical screen side louvers", x + side * w * .5F, y + .20F, z,
              .14F, .14F, d, 7);
        a.repeat(1, static_cast<unsigned>(h / .32F), 1, 0, .32F, 0);
        a.box("Mechanical screen supporting uprights", x + side * w * .5F, y + h * .5F,
              z - d * .5F, .18F, h, .18F, 9);
        a.repeat(1, 1, 2, 0, 0, d);
    }
}

inline void ground(Author& a) {
    a.box("Public stone forecourt", 0, .055F, 0, a.w - .12F, .11F, a.depth - .12F, 2);
    const float front = a.depth * .5F - .35F;
    a.box("Frontage drainage channel", 0, .119F, front, a.w - 1.F, .016F, .12F, 7);
    a.box("Forecourt stone paving joints", -a.w * .5F + 2.F, .115F, a.depth * .5F - 2.F,
          .024F, .012F, 3.4F, 10);
    a.repeat(static_cast<unsigned>((a.w - 2.F) / 2.F), 1, 1, 2.F, 0, 0);
    for (float side : {-1.F, 1.F}) {
        a.cylinder("Entrance approach bollards", side * 5.F, .54F, front - .30F, .16F, .85F, 7, 8);
        planter(a, side * (a.w * .5F - 3.F), front - 1.25F, 3.4F, .11F);
        bench(a, side * (a.w * .5F - 3.F), front - 2.15F, 2.3F, .11F);
    }
}

inline void service(Author& a, float back, float x) {
    a.box("Recessed rear loading portal", x, 2.05F, back - .05F, 4.2F, 3.85F, .12F, 11);
    a.box("Loading shutter slats", x, .35F, back - .125F, 3.9F, .18F, .055F, 10);
    a.repeat(1, 17, 1, 0, .21F, 0);
    a.box("Loading portal lintel", x, 4.05F, back - .26F, 4.65F, .28F, .62F, 5);
    a.box("Rear service door", x + 3.F, 1.28F, back - .04F, 1.10F, 2.3F, .09F, 7);
    a.box("Rear service ventilation", x - 4.F, 3.3F, back - .055F, 2.15F, .08F, .07F, 7);
    a.repeat(1, 7, 1, 0, .16F, 0);
}

inline void office(Author& a, unsigned lobby, unsigned luminaire) {
    ground(a);
    // Six-metre lobby is behind an open, column-supported entrance arcade.
    mass(a, "Office recessed double height lobby", 0, -2.F, 25.F, 15.F, .11F, 6.F, 5);
    mass(a, "Office public podium upper floor", 0, -1.5F, 27.F, 18.F, 6.F, 11.F, 5);
    a.box("Metropolitan lobby glazing", 0, 3.1F, 5.54F, 23.8F, 5.6F, .07F, lobby);
    a.box("Lobby structural stone piers", -11.7F, 3.05F, 5.68F, .45F, 5.9F, .42F, 9);
    a.repeat(5, 1, 1, 5.85F, 0, 0);
    a.box("Office entrance canopy", 0, 5.85F, 7.55F, 26.F, .32F, 4.7F, 9);
    a.box("Entrance canopy bronze fascia", 0, 5.88F, 9.91F, 26.F, .38F, .10F, 4);
    a.box("Canopy recessed soffit light", -9.F, 5.67F, 7.6F, 5.F, .025F, .12F, luminaire);
    a.repeat(3, 1, 1, 9.F, 0, 0);
    a.box("Entrance arcade columns", -11.8F, 2.94F, 8.65F, .52F, 5.66F, .52F, 5);
    a.repeat(2, 1, 1, 23.6F, 0, 0);
    for (float x : {-2.4F, 2.4F}) {
        a.box("Office automatic entrance doors", x, 1.65F, 5.64F, 3.2F, 3.F, .085F, lobby);
        a.box("Entrance sliding door meeting rail", x, 1.65F, 5.72F, .055F, 3.F, .075F, 7);
        a.box("Entrance door head", x, 3.18F, 5.72F, 3.3F, .13F, .14F, 7);
    }
    // Public upper storey reads as a broad shoulder below the slender shaft.
    a.box("Office podium gallery glazing", -11.85F, 8.35F, 7.54F, 1.9F, 3.35F, .07F, 6);
    a.box("Office podium gallery glazing", 7.25F, 8.35F, 7.54F, 11.1F, 3.35F, .07F, 6);
    a.box("Office dedicated directory wall", -4.6F, 8.35F, 7.55F, 12.6F, 3.6F, .12F, 5);
    a.box("Office podium gallery fins", -12.5F, 8.40F, 7.7F, .23F, 4.1F, .40F, 9);
    a.repeat(9, 1, 1, 3.125F, 0, 0);
    for (float side : {-1.F, 1.F}) {
        a.box("Office podium side glazing", side * 13.535F, 8.35F, -1.5F, .07F, 3.35F, 16.6F, 6);
        a.box("Office lobby side glazing", side * 12.535F, 3.15F, -2.F, .07F, 5.4F, 13.6F, lobby);
        a.box("Office podium side piers", side * 13.65F, 8.4F, -9.5F, .30F, 4.2F, .23F, 9);
        a.repeat(1, 1, 6, 0, 0, 3.2F);
    }
    mass(a, "Office primary occupied shaft", -1.F, -2.F, 22.F, 15.F, 11.F, 63.F, 4);
    curtain_wall(a, -1.F, -2.F, 22.F, 15.F, 11.F, 63.F, 14, 9, true);
    a.box("Office first shoulder roof slab", -1.F, 63.12F, -2.F, 22.5F, .24F, 15.5F, 9);
    mass(a, "Office occupied upper setback", -2.F, -2.5F, 18.F, 12.F, 63.24F, 77.F, 4);
    curtain_wall(a, -2.F, -2.5F, 18.F, 12.F, 63.24F, 77.F, 4);
    a.box("Office upper shoulder roof slab", -2.F, 77.12F, -2.5F, 18.4F, .24F, 12.4F, 9);
    mass(a, "Office recessed crown lantern", -2.F, -2.5F, 14.F, 9.F, 77.24F, 81.F, 4);
    curtain_wall(a, -2.F, -2.5F, 14.F, 9.F, 77.24F, 81.F, 1, 7);
    a.box("Office crown overhang", -2.F, 81.15F, -2.5F, 15.2F, .30F, 10.2F, 9);
    plant_screen(a, -2.F, -2.5F, 11.F, 7.F, 81.3F, 2.7F);
    service(a, -9.5F, 4.F);
    a.hvac(-4.F, 81.3F, -3.F, 1.5F);
    a.hvac(0.F, 81.3F, -3.F, 1.5F);
    // The front shoulder is usable terrace, with planting and safe edges.
    guard(a, -1.F, 5.54F, 21.F, 63.24F);
    planter(a, 4.7F, 4.70F, 6.2F, 63.24F);
    guard(a, 0, 7.40F, 25.5F, 11.F);
    planter(a, -8.F, 6.45F, 5.8F, 11.F);
    planter(a, 8.F, 6.45F, 5.8F, 11.F);
    a.box("Office entrance identity lintel", 0, 4.4F, 5.67F, 17.F, 1.25F, .22F, 5);
    raised_lettering::word(a, "METROPLEX", {0, 4.4F, 5.78F}, .90F,
                          raised_lettering::Treatment::Channel);
    a.box("Office public directory plinth", 8.6F, .94F, 10.7F, 3.4F, 1.66F, .50F, 5);
    a.sign(8.6F, 1.25F, 10.99F, 3.F, "sign_metroplex_tower");
    facility_advertising::panel(a, "sign_campaign_office_directory",
        -4.6F, 8.35F, 8.02F, 12.F, 3.F);
    facility_advertising::panel(a, "sign_campaign_office_exhibition",
        7.65F, 19.F, 5.99F, 2.7F, 10.8F, true);
}

} // namespace japan_large_facilities

inline void rebuild_japan_large_facility(AssetDocument& document, std::size_t index) {
    using namespace japan_large_facilities;
    const bool is_office = index == 28U;
    Author a(document);
    document.provenance = "Metroplex metropolitan architecture v3; Japanese large facilities";
    document.growable.theme = "japan";
    document.growable.minimum_scale = .75F;
    document.growable.maximum_scale = 1.15F;
    document.materials[0].texture = "wall_precast_concrete_cool_03";
    document.materials[0].texture_scale_m = 4.F;
    document.materials[4].name = "Metropolitan ceramic accent";
    document.materials[4].base_color = is_office ? std::array<float,4>{.19F,.29F,.34F,1} :
        std::array<float,4>{.34F,.25F,.16F,1};
    document.materials[5].name = "Metropolitan podium stone";
    document.materials[5].texture.clear();
    // Honed architectural stone stays outside the renderer's low-reflectance
    // brown organic/bark family, which would paint vertical wood-like fissures.
    document.materials[5].reflectivity = .12F;
    document.materials[5].base_color = is_office ? std::array<float,4>{.73F,.75F,.73F,1} :
        std::array<float,4>{.79F,.71F,.57F,1};
    document.materials[6].base_color = {.19F,.32F,.38F,1};
    document.materials[6].emission = .12F;
    document.materials[6].roughness = .24F;
    document.materials[7].base_color = {.28F,.32F,.33F,1};
    document.materials[9].base_color = is_office ? std::array<float,4>{.78F,.81F,.79F,1} :
        std::array<float,4>{.72F,.61F,.43F,1};
    document.materials[2].base_color = {.69F,.68F,.63F,1};
    document.materials[2].texture_scale_m = 3.F;
    document.materials[13].texture = "hedge_clipped_broadleaf_japan_01";
    document.materials[13].base_color = {.65F,.69F,.59F,1};
    document.materials[13].texture_scale_m = 1.3F;
    const auto lobby = a.material("Metropolitan public glazing lobby", "", {.46F,.40F,.31F,1});
    document.materials[lobby].emission = .32F;
    document.materials[lobby].reflectivity = .40F;
    document.materials[lobby].roughness = .26F;
    const auto skylight = a.material("Metropolitan public glazing skylight", "", {.19F,.28F,.32F,1});
    document.materials[skylight].reflectivity = .48F;
    document.materials[skylight].roughness = .24F;
    const auto luminaire = a.material("Metropolitan continuous emission soffit", "", {.98F,.87F,.66F,1});
    document.materials[luminaire].emission = .72F;
    const auto shop = a.material("Storefront glazing: retail", "", {.53F,.43F,.30F,1});
    // Storefront family recognition uses an exact semantic name.
    document.materials[shop].name = "Storefront glazing: retail";
    document.materials[shop].emission = .38F;
    document.materials[shop].roughness = .25F;
    if (is_office) office(a, lobby, luminaire);
    else department_store::build(a, lobby, luminaire);
    for (auto& material : document.materials)
        if (material.name.starts_with("Channel letter luminous face"))
            material.name = "Metropolitan continuous emission lettering";
}
} // namespace metroplex::assets
