#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets::reference_batch::target_0091_pass07_v2 {
// Delta applied AFTER the frozen pass06 Near/public-Far document is built.
// E-v2: retain the right-front planter105/106 because reference pole occludes it.
// Fail closed if any of the six independently generated decorations differs.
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
    const bool left_planter = object.id == 107U &&
        object.name == "Detail reference grounded planter" &&
        object.position == std::array<float,3>{2.5F,.23F,3.13F} &&
        object.dimensions == std::array<float,3>{.33F,.22F,.30F} &&
        object.face_materials == std::array<std::uint16_t,6>{18U,18U,18U,18U,18U,18U};
    const bool left_foliage = object.id == 108U &&
        object.name == "Detail reference planted foliage" &&
        object.position == std::array<float,3>{2.5F,.43F,3.13F} &&
        object.dimensions == std::array<float,3>{.2838F,.26F,.29F} &&
        object.face_materials == std::array<std::uint16_t,6>{21U,21U,21U,21U,21U,21U};
    const bool mailbox = object.id == 109U &&
        object.name == "Reference barber mail box" &&
        object.position == std::array<float,3>{2.16F,1.20F,2.78F} &&
        object.dimensions == std::array<float,3>{.31F,.27F,.21F} &&
        object.face_materials == std::array<std::uint16_t,6>{22U,22U,22U,22U,22U,22U};
    const bool additional = (left_planter || left_foliage || mailbox) &&
        object.rotation_degrees == std::array<float,3>{0.F,0.F,0.F};
    const bool shape = left_foliage ? object.kind == AssetObjectKind::Sphere && object.segments == 6U :
        object.kind == AssetObjectKind::Box && object.segments == 12U;
    return (hood || condenser || additional) && shape &&
        object.array_count == std::array<std::uint32_t,3>{1U,1U,1U} &&
        object.array_spacing == std::array<float,3>{0.F,0.F,0.F};
}
inline void apply(AssetDocument& document, bool distant) {
    // Frozen public Far has no selected decorations; it stays an exact no-op.
    if (document.id.words != std::array<std::uint32_t,4>{0x41424ca0U,0x47524f57U,0xb580ffa0U,0x820e0504U} ||
        document.name != "Nakamura Neighborhood Barber" || document.materials.size() != (distant ? 29U : 28U)) return;
    const std::array<std::uint32_t,6> ids{103U,104U,107U,108U,109U,110U};
    std::array<unsigned,6> counts{};
    for (const auto& object : document.objects) {
        const auto found = std::find(ids.begin(),ids.end(),object.id);
        if (found != ids.end()) {
            if (!selected(object)) return;
            ++counts[static_cast<std::size_t>(found-ids.begin())];
        }
    }
    if (counts != std::array<unsigned,6>{1U,1U,1U,1U,1U,1U}) return;
    std::erase_if(document.objects, selected);
}
}
