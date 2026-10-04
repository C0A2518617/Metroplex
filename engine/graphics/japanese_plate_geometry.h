#pragma once

#include "engine/graphics/product_geometry.h"

namespace metroplex::graphics::product {

// Small, opaque two-line Japanese registration lettering. Project each ink
// cell onto the caller's actual fascia so curved bumpers cannot bury it.
// The fictional registration is intentionally independent of transport IDs.
// Surface u increases toward the outside observer's screen right: +Z at
// the positive-X bumper, -Z at the negative-X bumper in the road camera.
template<class Surface>
inline void append_japanese_plate_ink(Builder b, const Surface& surface,
    bool rear, float alpha = 1.0F, double size = 1.0) {
    b.flags = vehicle_material_with(b.flags, vehicle_material_plastic);
    b.flags &= ~(vehicle_clear_glazing_flag | vehicle_clearcoat_flag);
    const Color ink{.055F,.13F,.10F,alpha};
    const auto cell = [&](double x, double y, double width, double height) {
        const auto a = surface(x * size, y * size);
        const auto c = surface((x + width) * size, y * size);
        const auto d = surface((x + width) * size, (y + height) * size);
        const auto e = surface(x * size, (y + height) * size);
        // Indexed ink quads retain four vertices rather than duplicating the
        // diagonal. Registration must stay inside the fleet's model budget.
        const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
        const Point normal{rear?-1.0:1.0,0,0};
        for(const auto& p:{a,c,d,e})b.vertex(p,normal,ink);
        b.mesh.indices.insert(b.mesh.indices.end(),
            {first,first+2U,first+1U,first,first+3U,first+2U});
    };
    const auto glyph = [&](double x, double y, std::span<const unsigned> rows,
                           unsigned columns, double pitch) {
        for (unsigned row = 0; row < rows.size(); ++row)
            for (unsigned column = 0; column < columns;) {
                if ((rows[row] & (1U << (columns - 1U - column)))==0U) {++column;continue;}
                const auto begin=column++;
                while(column<columns && (rows[row] & (1U << (columns - 1U - column))))++column;
                cell(x + begin * pitch, y + (rows.size() - 1U - row) * pitch,
                    (column-begin-.09)*pitch, pitch * .91);
            }
    };
    constexpr std::array<unsigned,7> shinagawa_shina{28,20,28,0,119,85,119};
    constexpr std::array<unsigned,7> shinagawa_kawa{73,73,73,73,73,73,81};
    constexpr std::array<unsigned,7> hiragana_a{8,62,8,30,42,77,50};
    constexpr std::array<std::array<unsigned,5>,10> digits{{
        {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
        {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7}}};
    glyph(-.105,.014,shinagawa_shina,7,.0055);
    glyph(-.060,.014,shinagawa_kawa,7,.0055);
    glyph(-.005,.022,digits[5],3,.0065);
    glyph(.025,.022,digits[0],3,.0065);
    glyph(.055,.022,digits[0],3,.0065);
    glyph(-.128,-.049,hiragana_a,7,.0065);
    glyph(-.060,-.049,digits[1],3,.0095);
    glyph(-.018,-.049,digits[2],3,.0095);
    cell(.019,-.028,.014,.004);
    glyph(.043,-.049,digits[3],3,.0095);
    glyph(.085,-.049,digits[4],3,.0095);
}

} // namespace metroplex::graphics::product
