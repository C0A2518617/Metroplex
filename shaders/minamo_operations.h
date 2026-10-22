#ifndef METROPLEX_MINAMO_OPERATIONS_H
#define METROPLEX_MINAMO_OPERATIONS_H
#include "retail_operations.h"
#ifdef __cplusplus
namespace metroplex::graphics {
#define MO_FN inline
#define MO_UINT std::uint32_t
#define MO_FLOOR std::floor
#define MO_FINITE std::isfinite
#else
#define MO_FN
#define MO_UINT uint
#define MO_FLOOR floor
#define MO_FINITE isfinite
#endif
// Presentation circuits derive from the existing authored schedule, including
// overnight/24h tenants. No second clock, economy state or saved state machine.
MO_FN float minamo_circuit_factor(MO_UINT role,MO_UINT schedule,float hour) {
    if(!MO_FINITE(hour))return 0.0f;
    const MO_UINT state=retail_state(schedule,hour);
    float day=hour-MO_FLOOR(hour/24.0f)*24.0f;
    const RetailSchedule s=retail_schedule(schedule);
    if(schedule!=3U && retail_schedule_valid(s)) {
        const float opening=float(s.open_minutes)/60.0f;
        const float closing=float(s.close_minutes)/60.0f;
        const float prepare=opening>=.25f?opening-.25f:opening+23.75f;
        const float lastcall=closing>=.25f?closing-.25f:closing+23.75f;
        if(role==5U && state==0U && retail_in_hours(day,prepare,opening))return .30f;
        if(role==7U && state==1U && retail_in_hours(day,lastcall,closing))return .75f;
    }
    return retail_light_factor(role,state);
}
#undef MO_FN
#undef MO_UINT
#undef MO_FLOOR
#undef MO_FINITE
#ifdef __cplusplus
}
#endif
#endif
