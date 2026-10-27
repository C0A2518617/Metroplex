#pragma once
#include <array>
#include <cstdint>
#include <cmath>
namespace metroplex::graphics {
// Validated render paths are enabled unless an exact environment value "0"
// explicitly opts out. Missing/empty/unrecognized values retain the default.
constexpr bool validated_render_feature_enabled(std::uint32_t value_length,wchar_t first) noexcept {
    return !(value_length==1U && first==L'0');
}
inline bool normal_composite_allowed(bool enabled,bool pipeline_ready,float packed_weather,
    float focus,float blur,float grade) noexcept {
    return enabled && pipeline_ready && std::isfinite(packed_weather) && packed_weather < 4.0F &&
        std::isfinite(focus) && focus >= 0.0F && std::isfinite(blur) && blur == 0.0F &&
        std::isfinite(grade) && grade == 0.0F;
}

constexpr bool perspective_temporal_allowed(bool enabled,bool pipeline_ready,float bound_camera_mode) noexcept {
    return enabled && pipeline_ready && bound_camera_mode<2.0F;
}

constexpr bool water_predication_allowed(bool enabled,bool resources_ready,bool resident_water,bool disaster_water) noexcept {
    return enabled && resources_ready && resident_water && !disaster_water;
}
// A stale positive result can only choose unconditional rendering. Hidden or
// unknown surfaces always need a fresh same-frame query before any suppression.
constexpr bool water_query_probe_due(bool last_result_visible,bool every_frame,std::uint64_t serial) noexcept {
    return every_frame || !last_result_visible || serial%16U==0U;
}
// D3D12 EQUAL_ZERO predicates (suppresses) work when this result is false.
constexpr bool water_query_has_samples(std::uint64_t binary_result) noexcept {return binary_result!=0U;}

// Match the shader's actual packed cinema bit, after information-view gating,
// and the remapped b2 debug constant, not the user's raw quality/debug setting.
constexpr bool specialized_terrain_allowed(bool enabled,float packed_light,unsigned bound_debug) noexcept {
    return enabled && !(packed_light>=4.0F) && bound_debug==0U;
}

// Bits enumerate train, baked and compact actor routes. Conservative false
// positives are allowed; a missing route would make static-only sampling unsafe.
constexpr bool static_shadow_source_allowed(bool enabled,bool shadow_enabled,
    unsigned active,const std::array<std::uint8_t,3>& dynamic_routes) noexcept {
    if(!enabled || !shadow_enabled || active==0 || active>dynamic_routes.size())return false;
    for(unsigned i=0;i<active;++i)if(dynamic_routes[i])return false;
    return true;
}
constexpr bool shadow_live_refresh_required(bool shadows,bool static_source,
    bool static_changed,bool live_valid,bool dynamic_changed,bool cache_enabled) noexcept {
    return shadows && !static_source && (static_changed || !live_valid || dynamic_changed || !cache_enabled);
}
// Preserve source precedence: resident pages suppress legacy fallback even
// when every page is outside the view. Continuous water always takes priority.
constexpr bool resident_water_draw_candidate(bool visible_gate,bool continuous,
    bool detailed,bool pages_exist,bool visible_pages,bool legacy) noexcept {
    return continuous || (detailed && (pages_exist ? (!visible_gate || visible_pages) : legacy));
}
}
