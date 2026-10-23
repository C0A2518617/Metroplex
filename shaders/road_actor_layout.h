#ifndef METROPLEX_ROAD_ACTOR_LAYOUT_H
#define METROPLEX_ROAD_ACTOR_LAYOUT_H

// Render-only template layout shared by CPU grouping and the instance shader.
// These keys are never saved as simulation state. Keep vehicle tint and the
// optional authored gait gate on this contract when crowd appearances change.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using RoadActorWord = std::uint32_t;
#define RA_CONSTANT inline constexpr
#define RA_FUNCTION inline constexpr
#else
#define RoadActorWord uint
#define RA_CONSTANT static const
#define RA_FUNCTION
#endif

RA_CONSTANT RoadActorWord road_actor_vehicle_steering_count = 9U;
RA_CONSTANT RoadActorWord road_actor_vehicle_templates_per_style = 4U * road_actor_vehicle_steering_count;
RA_CONSTANT RoadActorWord road_actor_vehicle_templates_per_lod = 7U * road_actor_vehicle_templates_per_style;
RA_CONSTANT RoadActorWord road_actor_citizen_appearance_count = 10U;
RA_CONSTANT RoadActorWord road_actor_citizen_gait_phase_count = 8U;
// Reserved pages use eight slots. Middle/far realize only four/two poses, so
// citizens occupy at most 10*(8+4+2)=140 cached meshes rather than all 240 slots.
RA_CONSTANT RoadActorWord road_actor_templates_per_lod =
    road_actor_vehicle_templates_per_lod +
    road_actor_citizen_appearance_count * road_actor_citizen_gait_phase_count;
RA_CONSTANT RoadActorWord road_actor_authored_pedestrian_base =
    3U * road_actor_templates_per_lod;
RA_CONSTANT RoadActorWord road_actor_template_count =
    road_actor_authored_pedestrian_base + 3U;

RA_FUNCTION bool road_actor_instance_template_is_vehicle(RoadActorWord key) {
    return key < road_actor_authored_pedestrian_base &&
        key % road_actor_templates_per_lod < road_actor_vehicle_templates_per_lod;
}
RA_FUNCTION bool road_actor_instance_template_is_citizen(RoadActorWord key) {
    return key < road_actor_authored_pedestrian_base &&
        key % road_actor_templates_per_lod >= road_actor_vehicle_templates_per_lod;
}
RA_FUNCTION bool road_actor_instance_template_is_authored_pedestrian(RoadActorWord key) {
    return key >= road_actor_authored_pedestrian_base && key < road_actor_template_count;
}

#undef RA_CONSTANT
#undef RA_FUNCTION
#ifdef __cplusplus
} // namespace metroplex::graphics
#else
#undef RoadActorWord
#endif
#endif
