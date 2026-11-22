#pragma once

#include "engine/graphics/corridor_render.h"
#include "engine/graphics/visual_tuning_schema.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace metroplex::graphics {

// Detail bands describe object quality. MetroZoomBand remains the independent
// six-band map/ground-coverage contract, including its National overview.
enum class VisualDetailBand : unsigned char { UltraNear, Near, Mid, Far, Metro };

class VisualTuningValues {
public:
    constexpr VisualTuningValues() noexcept {
        for (const auto& descriptor : visual_tuning_descriptor_table)
            values_[static_cast<std::size_t>(descriptor.id)] = descriptor.default_value;
    }

    [[nodiscard]] constexpr float get(VisualTuningId id) const noexcept {
        const auto index = static_cast<std::size_t>(id);
        return index < values_.size() ? values_[index] : 0.0F;
    }

    // Invalid persisted values and unknown keys cannot poison render constants.
    [[nodiscard]] bool set(VisualTuningId id, float value) noexcept {
        const auto index = static_cast<std::size_t>(id);
        if (index >= values_.size() || !std::isfinite(value)) return false;
        const auto& descriptor = visual_tuning_descriptor_table[index];
        const float bounded = std::clamp(value, descriptor.minimum, descriptor.maximum);
        const float steps = std::round((bounded - descriptor.minimum) / descriptor.step);
        values_[index] = std::clamp(descriptor.minimum + steps * descriptor.step,
            descriptor.minimum, descriptor.maximum);
        return true;
    }

    [[nodiscard]] bool set(std::string_view key, float value) noexcept {
        const auto id = find_visual_tuning(key);
        return id && set(*id, value);
    }

private:
    std::array<float, static_cast<std::size_t>(VisualTuningId::Count)> values_{};
};

// Purpose is independent of the existing Low/Medium/High/Cinematic enum.
// Keep the stored custom controls intact; derive effective values each frame.
[[nodiscard]] inline VisualTuningValues visual_tuning_for_purpose(const VisualTuningValues& stored) {
    auto effective=stored;
    const auto purpose=static_cast<unsigned>(stored.get(VisualTuningId::RenderPurpose));
    if (purpose==0U) return effective;
    const bool low=purpose==1U, photo=purpose==3U;
    const bool enhanced=purpose==2U || purpose>=3U;
    const auto set=[&](VisualTuningId id,float value){(void)effective.set(id,value);};
    // Always overwrite expensive switches, including when leaving photo mode.
    set(VisualTuningId::GlassSceneReflection,enhanced ? 1.F : 0.F);
    set(VisualTuningId::GlassPhysicalTransmission,low ? 0.F : 1.F);
    set(VisualTuningId::InteriorSkyOcclusion,low ? .55F : enhanced ? 1.F : .85F);
    set(VisualTuningId::GpuMaterialQualityLimit,low ? .5F : 1.F);
    set(VisualTuningId::GpuPostQualityLimit,low ? .5F : 1.F);
    set(VisualTuningId::GpuShadowCascadeLimit,low ? 1.F : 3.F);
    set(VisualTuningId::SoftShadowFilter,low ? 0.F : 1.F);
    set(VisualTuningId::BloomLowCost,enhanced ? 0.F : 1.F);
    set(VisualTuningId::MaterialMicroDetail,low ? 0.F : .5F);
    set(VisualTuningId::SpecularAntiAliasing,low ? 0.F : 1.25F);
    set(VisualTuningId::AoRadius,enhanced ? 1.5F : 1.15F);
    set(VisualTuningId::ContactStrength,enhanced ? 1.15F : .85F);
    set(VisualTuningId::AoMinimumVisibility,enhanced ? .2F : .4F);
    set(VisualTuningId::ShadowFarResolution,enhanced ? 1.F : .5F);
    set(VisualTuningId::ShadowDetailPixels,enhanced ? 0.F : .5F);
    set(VisualTuningId::DistantShadowFilter,enhanced ? 0.F : 1.F);
    // Trees dominate GPU time on forested land; High and above keep at least
    // the full detail distance while preserving XHigh/Max extensions.
    set(VisualTuningId::VegetationDetail,enhanced ? std::max(1.F, stored.get(VisualTuningId::VegetationDetail)) : low ? .5F : stored.get(VisualTuningId::VegetationDetail));
    if (enhanced) {
        set(VisualTuningId::VegetationLodBias,1.F);
        set(VisualTuningId::VegetationBillboardPixels,12.F);
        set(VisualTuningId::VegetationBillboardShade,1.F);
    }
    // Mid and Low may drop the adaptive 3D scale further to hold the frame
    // target; High and above keep at least the 65% floor while preserving
    // stricter preset floors (e.g. 85% High, 90% XHigh, 100% Max).
    set(VisualTuningId::DynamicResolutionMinimum,enhanced ? std::max(.67F, stored.get(VisualTuningId::DynamicResolutionMinimum)) : stored.get(VisualTuningId::DynamicResolutionMinimum));
    // Roof moss and wall rain streaks: off on Low, full on High and above.
    set(VisualTuningId::BuildingWeather,low ? 0.F : enhanced ? 1.F : stored.get(VisualTuningId::BuildingWeather));
    set(VisualTuningId::TerrainDetailBudget,enhanced ? 1.F : low ? .5F : .85F);
    set(VisualTuningId::PostDetailBudget,enhanced ? 1.F : low ? .5F : .85F);
    // Photo and Max used to be unlimited (0), which also switched the quality governor off: on a weak GPU a
    // sky-heavy view could take seconds per frame and never recover. They now keep a 100 ms ceiling so the
    // governor can step the quality down; stills (photo presentation, accumulation capture, or
    // METROPLEX_UNLIMITED_GPU_BUDGET=1) are still unlimited in the renderer.
    set(VisualTuningId::GpuTimeBudgetMs,photo || purpose==5U ? 100.F : 16.F);
    return effective;
}

struct VisualGpuBudgetStatus {
    float ema_ms = 0.0F;
    std::uint32_t tier = 0U;
    float detail_scale = 1.0F;
    float material_scale = 1.0F;
    float post_scale = 1.0F;
    std::uint32_t shadow_cascades = 3U;
    bool measured = false;
};

// Timestamp feedback is deliberately slower than camera LOD hysteresis.
// A single streaming/capture spike cannot lower detail, and recovery waits
// longer than reduction. A zero target bypasses the controller entirely.
class VisualGpuBudgetController {
public:
    // CPU pressure lowers geometry detail. GPU timestamps govern the pixel
    // workload and cascade count independently.
    void observe_cpu(float cpu_ms,float budget_ms) noexcept {
        if (!(budget_ms>0.F)) {cpu_tier_=cpu_over_=cpu_under_=0U;cpu_tail_ms_=0.F;return;}
        if (!std::isfinite(cpu_ms) || cpu_ms<=0.F || cpu_ms>250.F) return;
        cpu_tail_ms_=std::max(std::min(cpu_ms,80.F),cpu_tail_ms_*.97F);
        if (cpu_tail_ms_>budget_ms*1.15F) {
            cpu_under_=0U;
            if (++cpu_over_>=24U && cpu_tier_<2U) {++cpu_tier_;cpu_over_=0U;}
        } else {
            cpu_over_=0U;
            if (++cpu_under_>=240U && cpu_tier_>0U) {--cpu_tier_;cpu_under_=0U;}
        }
    }
    void observe(float gpu_ms, float budget_ms) noexcept {
        if (!std::isfinite(budget_ms) || budget_ms < 0.0F) return;
        if (budget_ms != target_ms_) {
            reset();
            target_ms_ = budget_ms;
        }
        // A ceiling budget (>= 50 ms, the Max/photo safety net) must see extreme frames: a view that takes
        // seconds per frame would otherwise be ignored as an outlier and never lower the quality.
        const bool ceiling = budget_ms >= 50.0F;
        if (!(gpu_ms > 0.0F) || !std::isfinite(gpu_ms) || (gpu_ms > 250.0F && !ceiling))
            return;
        gpu_ms = std::min(gpu_ms, 250.0F);
        ema_ms_ = measured_ ? ema_ms_ * .92F + gpu_ms * .08F : gpu_ms;
        measured_ = true;
        if (budget_ms == 0.0F) return;
        if (ema_ms_ > budget_ms * 1.10F + .25F) {
            // Frames far beyond a ceiling budget escalate in a few frames instead of 45.
            over_samples_ += ceiling && gpu_ms > budget_ms * 1.8F ? 16U : 1U;
            under_samples_ = 0U;
            if (over_samples_ >= 45U && tier_ < 3U) {
                ++tier_;
                over_samples_ = 0U;
            }
        } else if (ema_ms_ < budget_ms * .72F) {
            ++under_samples_;
            over_samples_ = 0U;
            if (under_samples_ >= 360U && tier_ > 0U) {
                --tier_;
                under_samples_ = 0U;
            }
        } else {
            over_samples_ = 0U;
            under_samples_ = 0U;
        }
    }

    void reset() noexcept {
        cpu_tier_=cpu_over_=cpu_under_=0U;
        cpu_tail_ms_=0.F;
        target_ms_ = 0.0F;
        ema_ms_ = 0.0F;
        tier_ = 0U;
        over_samples_ = 0U;
        under_samples_ = 0U;
        measured_ = false;
    }

    [[nodiscard]] VisualGpuBudgetStatus status(
        const VisualTuningValues& tuning) const noexcept {
        constexpr std::array<float, 4U> detail{1.0F, .82F, .64F, .48F};
        constexpr std::array<float, 4U> material{1.0F, .85F, .65F, .45F};
        constexpr std::array<float, 4U> post{1.0F, .80F, .60F, .40F};
        constexpr std::array<std::uint32_t, 4U> cascades{3U, 3U, 2U, 1U};
        const bool enabled = tuning.get(VisualTuningId::GpuTimeBudgetMs) > 0.0F;
        const auto tier = enabled ? tier_ : 0U;
        const auto detail_tier = enabled ? std::max(tier, cpu_tier_) : 0U;
        return {ema_ms_, tier,
            tuning.get(VisualTuningId::GpuNearRadiusLimit) * detail[detail_tier],
            tuning.get(VisualTuningId::GpuMaterialQualityLimit) * material[tier],
            tuning.get(VisualTuningId::GpuPostQualityLimit) * post[tier],
            std::min(static_cast<std::uint32_t>(tuning.get(
                VisualTuningId::GpuShadowCascadeLimit)), cascades[tier]), measured_};
    }

private:
    float cpu_tail_ms_=0.F;
    std::uint32_t cpu_tier_=0U,cpu_over_=0U,cpu_under_=0U;
    float target_ms_ = 0.0F;
    float ema_ms_ = 0.0F;
    std::uint32_t tier_ = 0U;
    std::uint32_t over_samples_ = 0U;
    std::uint32_t under_samples_ = 0U;
    bool measured_ = false;
};

[[nodiscard]] inline VisualDetailBand visual_detail_band(float projected_feature_pixels,
    VisualDetailBand previous, const VisualTuningValues& tuning) noexcept {
    if (!std::isfinite(projected_feature_pixels) || projected_feature_pixels < 0.0F)
        return VisualDetailBand::Metro;
    const float near_pixels = tuning.get(VisualTuningId::DetailPixelThreshold);
    const std::array<float, 4> boundaries{near_pixels * 8.0F, near_pixels,
        near_pixels * .4F, near_pixels * .08F};
    const auto raw = [&] {
        for (std::size_t i = 0; i < boundaries.size(); ++i)
            if (projected_feature_pixels >= boundaries[i])
                return static_cast<VisualDetailBand>(i);
        return VisualDetailBand::Metro;
    }();
    const int raw_index = static_cast<int>(raw);
    const int previous_index = static_cast<int>(previous);
    if (previous_index < 0 || previous_index > 4 || std::abs(raw_index - previous_index) > 1)
        return raw;
    if (raw == previous) return raw;
    const float margin = tuning.get(VisualTuningId::DetailHysteresis);
    if (raw_index > previous_index)
        return projected_feature_pixels < boundaries[previous_index] * (1.0F - margin) ? raw : previous;
    return projected_feature_pixels >= boundaries[raw_index] * (1.0F + margin) ? raw : previous;
}

[[nodiscard]] inline float visual_detail_feature_pixels(double feature_m,
    unsigned viewport_height, double focus_distance_m, double vertical_fov_radians,
    double visible_world_height_m, bool perspective) noexcept {
    if (!(feature_m > 0.0) || viewport_height == 0U) return 0.0F;
    const double projected = perspective ?
        feature_m * static_cast<double>(viewport_height) /
            (2.0 * std::tan(std::clamp(vertical_fov_radians, .05, 3.0) * .5) *
                std::max(1.0, focus_distance_m)) :
        feature_m * static_cast<double>(viewport_height) /
            std::max(1.0, visible_world_height_m);
    return std::isfinite(projected) ? static_cast<float>(projected) : 0.0F;
}

[[nodiscard]] inline VisualDetailBand visual_detail_band_for_camera(
    unsigned viewport_height, double focus_distance_m, double vertical_fov_radians,
    double visible_world_height_m, bool perspective, VisualDetailBand previous,
    const VisualTuningValues& tuning) noexcept {
    return visual_detail_band(visual_detail_feature_pixels(.35, viewport_height,
        focus_distance_m, vertical_fov_radians, visible_world_height_m, perspective),
        previous, tuning);
}

[[nodiscard]] constexpr CorridorRenderLod corridor_lod_for_visual_detail(
    VisualDetailBand band) noexcept {
    if (band <= VisualDetailBand::Near) return CorridorRenderLod::Near;
    if (band == VisualDetailBand::Mid) return CorridorRenderLod::Medium;
    return CorridorRenderLod::Far;
}

} // namespace metroplex::graphics
