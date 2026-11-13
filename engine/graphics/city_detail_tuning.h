#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {
struct CityDetailTuning {
    float parcel_density = 1.0F;
    float service_density = 1.0F;
    float road_density = 1.0F;
    float curb_height = .14F;
    // Per-request quality multiplier; never changes permanent equipment layout.
    float optional_density = 1.F;
};
// One packed atomic is a coherent presentation snapshot for background mesh
// builders. Millimetres / 0.001 density exceed Inspector slider precision.
inline std::atomic<std::uint64_t> city_detail_tuning_bits{
    1000ULL | (1000ULL<<16U) | (1000ULL<<32U) | (140ULL<<48U)};
inline thread_local const CityDetailTuning* active_city_detail_tuning = nullptr;
inline thread_local const std::uint64_t* active_city_detail_tuning_revision = nullptr;
[[nodiscard]] inline std::uint64_t city_detail_tuning_revision() noexcept {
    if (active_city_detail_tuning_revision) return *active_city_detail_tuning_revision;
    return city_detail_tuning_bits.load(std::memory_order_relaxed);
}
[[nodiscard]] inline CityDetailTuning unpack_city_detail_tuning(std::uint64_t bits) noexcept {
    return {float(bits&65535U)/1000.F,float((bits>>16U)&65535U)/1000.F,
        float((bits>>32U)&65535U)/1000.F,float((bits>>48U)&65535U)/1000.F};
}
[[nodiscard]] inline CityDetailTuning city_detail_tuning() noexcept {
    if(active_city_detail_tuning)return *active_city_detail_tuning;
    return unpack_city_detail_tuning(city_detail_tuning_revision());
}
// Pin a whole generated mesh to one setting even if the UI changes while its
// worker is running. Nested calls inherit the parent mesh's snapshot.
class CityDetailTuningScope {
    CityDetailTuning value_ = city_detail_tuning();
    const CityDetailTuning* previous_ = active_city_detail_tuning;
    std::uint64_t revision_ = 0;
    const std::uint64_t* previous_revision_ = active_city_detail_tuning_revision;
public:
    CityDetailTuningScope() noexcept { active_city_detail_tuning=&value_; }
    explicit CityDetailTuningScope(std::uint64_t revision) noexcept
        : value_(unpack_city_detail_tuning(revision)), revision_(revision) {
        active_city_detail_tuning=&value_;
        active_city_detail_tuning_revision=&revision_;
    }
    explicit CityDetailTuningScope(float service_multiplier) noexcept {
        value_.optional_density*=std::isfinite(service_multiplier)?std::clamp(service_multiplier,0.F,2.F):1.F;
        active_city_detail_tuning=&value_;
    }
    ~CityDetailTuningScope() {
        active_city_detail_tuning=previous_;
        active_city_detail_tuning_revision=previous_revision_;
    }
    CityDetailTuningScope(const CityDetailTuningScope&)=delete;
    CityDetailTuningScope& operator=(const CityDetailTuningScope&)=delete;
};
inline bool set_city_detail_tuning(CityDetailTuning value) noexcept {
    if(!std::isfinite(value.parcel_density)||!std::isfinite(value.service_density)||
        !std::isfinite(value.road_density)||!std::isfinite(value.curb_height))return false;
    const auto pack=[](float v,float low,float high) {
        return static_cast<std::uint64_t>(std::lround(std::clamp(v,low,high)*1000.F));
    };
    const auto bits=pack(value.parcel_density,0,2)|(pack(value.service_density,0,2)<<16U)|
        (pack(value.road_density,0,2)<<32U)|(pack(value.curb_height,.04F,.3F)<<48U);
    return city_detail_tuning_bits.exchange(bits,std::memory_order_relaxed)!=bits;
}
} // namespace metroplex::graphics
