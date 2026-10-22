#ifndef METROPLEX_RETAIL_OPERATIONS_H
#define METROPLEX_RETAIL_OPERATIONS_H
// Shared with the CPU review adapter: limit only the supported sign-wash pool.
#define RETAIL_SIGN_WASH_INTENSITY_SCALE 0.25
// Shared render-only authored hours. No economy, save schema or per-frame mesh state.
#ifdef __cplusplus
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
#define RT_FN inline
#define RT_CONST inline constexpr
#define RT_UINT std::uint32_t
#define RT_FINITE std::isfinite
#define RT_FLOOR std::floor
#else
#define RT_FN
#define RT_CONST
#define RT_UINT uint
#define RT_FINITE isfinite
#define RT_FLOOR floor
#endif
struct RetailSchedule { RT_UINT open_minutes; RT_UINT close_minutes; RT_UINT closing_minutes; };
RT_CONST RetailSchedule retail_schedule(RT_UINT index) {
    RetailSchedule s;
    s.open_minutes=0U;s.close_minutes=0U;s.closing_minutes=0U;
    // Explicit store-type configuration, not a randomized opening hour.
    if(index==0U){s.open_minutes=480U;s.close_minutes=1200U;s.closing_minutes=30U;}
    if(index==1U){s.open_minutes=1200U;s.close_minutes=120U;s.closing_minutes=30U;}
    if(index==2U){s.open_minutes=480U;s.close_minutes=1350U;s.closing_minutes=30U;}
    return s; // Index3 is handled explicitly as 24-hour retail by retail_state.
}
RT_CONST bool retail_schedule_valid(RetailSchedule s) {
    if(s.open_minutes>=1440U||s.close_minutes>=1440U||s.open_minutes==s.close_minutes||
       s.closing_minutes>=1440U)return false;
    const RT_UINT open_duration=(s.close_minutes+1440U-s.open_minutes)%1440U;
    return open_duration+s.closing_minutes<1440U;
}
// Compare cyclic hour intervals directly: subtracting an overnight opening
// minute from nextafter(closeHour, -inf) can round away the boundary delta.
RT_CONST bool retail_in_hours(float hour,float start,float end) {
    if(start==end)return false;
    return start<end?(hour>=start&&hour<end):(hour>=start||hour<end);
}
// Closed0, Open1, Closing2. Half-open intervals make boundaries unambiguous.
RT_FN RT_UINT retail_state_for_schedule(RetailSchedule s,float hour) {
    if(!retail_schedule_valid(s)||!RT_FINITE(hour))return 0U;
    float day=hour;
    if(day<0.0f||day>=24.0f)day=hour-RT_FLOOR(hour/24.0f)*24.0f;
    // A negative subnormal wraps to just below24, but subtraction may round
    // to24. Preserve its side of midnight; exact24 multiples produce0 above.
    if(day>=24.0f)day=23.9999980926513671875f;
    const float open=float(s.open_minutes)/60.0f;
    const float close=float(s.close_minutes)/60.0f;
    const float closed=float((s.close_minutes+s.closing_minutes)%1440U)/60.0f;
    if(retail_in_hours(day,open,close))return 1U;
    if(s.closing_minutes!=0U&&retail_in_hours(day,close,closed))return 2U;
    return 0U;
}
RT_FN RT_UINT retail_state(RT_UINT schedule,float hour) {
    // Explicit 24-hour retail: no closing leaves, including at midnight.
    if(schedule==3U)return RT_FINITE(hour)?1U:0U;
    return retail_state_for_schedule(retail_schedule(schedule),hour);
}
RT_CONST bool retail_role_visible(RT_UINT role,RT_UINT state) {
    if(role==1U)return state==1U;
    if(role==2U)return state==1U||state==2U;
    if(role==3U)return state==0U;
    if(role==4U)return state!=1U;
    return true; // Static shell and physical lamp/sign housings remain.
}
RT_CONST float retail_light_factor(RT_UINT role,RT_UINT state) {
    if(role==6U)return state==0U?1.0f:0.0f;
    if(role==7U)return state==1U?1.0f:0.0f; // Sales/sign circuit switches off for closing work.
    return state==1U?1.0f:state==2U?.5f:0.0f;
}
RT_FN RT_UINT retail_shadow_signature(float hour,RT_UINT schedule_mask) {
    RT_UINT signature=0U;
    for(RT_UINT schedule=0U;schedule<4U;++schedule)
        if((schedule_mask&(1U<<schedule))!=0U)signature|=retail_state(schedule,hour)<<(schedule*2U);
    return signature;
}
RT_FN RT_UINT retail_shadow_signature(float hour) { return retail_shadow_signature(hour,1U); }
RT_CONST bool retail_profile(RT_UINT profile,RT_UINT material) {
    return ((profile&0xf0000000U)==0x10000000U || (profile&0xf0000000U)==0x30000000U ||
        ((profile&0xf0000000U)==0x50000000U && (material&0x02000004U)==0x02000004U)) &&
        (material&0x80000000U)!=0U;
}
RT_CONST RT_UINT retail_role(RT_UINT profile){return (profile&0xf0000000U)==0x30000000U?0U:(profile>>23U)&7U;}
RT_CONST RT_UINT retail_schedule_index(RT_UINT profile){return (profile>>26U)&3U;}
#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#undef RT_FN
#undef RT_CONST
#undef RT_UINT
#undef RT_FINITE
#undef RT_FLOOR
#endif
