#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets::reference_batch::target_0091_pass07 {
// Delta applied AFTER the frozen pass06 Near/public-Far document is built.
// Fail closed if any of the three independently generated decorations differs.
inline bool selected(const AssetObject& object) {
    const bool hood = (object.id == 103U || object.id == 104U) &&
        object.name == "Reference barber upper window hood" &&
        object.position == std::array<float,3>{object.id == 103U ? -1.1F : 1.1F,5.24F,2.14F} &&
        object.dimensions == std::array<float,3>{1.75F,.06F,.46F} &&
        object.rotation_degrees == std::array<float,3>{8.F,0.F,0.F} &&
        object.face_materials == std::array<std::uint16_t,6>{17U,17U,17U,17U,17U,17U};
    const bool condenser = object.id == 110U &&
        object.name == "Detail reference barber rooftop condenser" &&
        object.position == std::array<float,3>{1.35F,5.96F,-1.85F} &&
        object.dimensions == std::array<float,3>{.66F,.45F,.42F} &&
        object.rotation_degrees == std::array<float,3>{0.F,0.F,0.F} &&
        object.face_materials == std::array<std::uint16_t,6>{19U,19U,19U,19U,19U,19U};
    return (hood || condenser) && object.kind == AssetObjectKind::Box &&
        object.array_count == std::array<std::uint32_t,3>{1U,1U,1U} &&
        object.array_spacing == std::array<float,3>{0.F,0.F,0.F} && object.segments == 12U;
}
inline void apply(AssetDocument& document, bool distant) {
    // Frozen public Far has no selected decorations; it stays an exact no-op.
    if (document.id.words != std::array<std::uint32_t,4>{0x41424ca0U,0x47524f57U,0xb580ffa0U,0x820e0504U} ||
        document.name != "Nakamura Neighborhood Barber" || document.materials.size() != (distant ? 29U : 28U)) return;
    std::array<unsigned,3> counts{};
    for (const auto& object : document.objects) {
        if (object.id == 103U || object.id == 104U || object.id == 110U) {
            if (!selected(object)) return;
            ++counts[object.id == 103U ? 0U : object.id == 104U ? 1U : 2U];
        }
    }
    if (counts != std::array<unsigned,3>{1U,1U,1U}) return;
    std::erase_if(document.objects, selected);
}
}
