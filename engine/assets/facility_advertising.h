#pragma once
#include "engine/assets/kansa_building_rebuild.h"

namespace metroplex::assets::facility_advertising {
// A prototype mounting kit. The caller supplies an authored blank wall slot;
// it does not scatter advertisements over occupied windows or entrances.
inline void panel(kansa_buildings::Author& a, const char* texture,
                  float x, float y, float z, float width, float height,
                  bool hanging = false, bool side = false) {
    const auto first = a.d.objects.size();
    const auto ink = a.material("Campaign sign print", texture, {1,1,1,1});
    a.d.materials[ink].roughness = hanging ? .92F : .68F;
    auto& print = a.box(hanging ? "Campaign tensioned fabric [face +Z]" :
        "Campaign rigid graphic [face +Z]", 0, 0, .18F, width, height,
        hanging ? .025F : .085F, 7);
    print.face_materials[0] = static_cast<std::uint16_t>(ink);
    // Frames project from the wall, with physical brackets and weighted rails.
    for (float end : {-1.F, 1.F}) {
        a.box("Campaign top and bottom rails", 0, end * (height * .5F + .065F),
              .20F, width + .26F, .10F, .12F, 7);
        a.box("Campaign stand off brackets", end * (width * .5F - .12F),
              height * .5F, .02F, .085F, .15F, .40F, 7);
        a.repeat(1, 2, 1, 0, -height, 0);
        a.box(hanging ? "Campaign tension cable" : "Campaign side frame",
              end * (width * .5F + .07F), 0, .18F,
              hanging ? .025F : .08F, height + .20F, .07F, 7);
        if (hanging) {
            a.box("Campaign edge fasteners", end * (width * .5F - .045F),
                  -height * .5F + .12F, .205F, .085F, .065F, .04F, 10);
            a.repeat(1, 6, 1, 0, (height - .24F) / 5.F, 0);
        }
    }
    for (auto i = first; i < a.d.objects.size(); ++i) {
        auto& o = a.d.objects[i];
        const auto p = o.position;
        if (side) {
            o.position = {x + p[2], y + p[1], z - p[0]};
            o.rotation_degrees[1] = 90.F;
        } else o.position = {x + p[0], y + p[1], z + p[2]};
    }
}
} // namespace metroplex::assets::facility_advertising
