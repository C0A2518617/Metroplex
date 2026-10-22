#pragma once

#include "engine/graphics/corridor_render.h"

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

enum class VisualTuningId : std::size_t {
    DrawDistance, DetailPixelThreshold, DetailRadius, DetailHysteresis, ShadowDistance,
    ShadowStrength, ShadowBias, ContactStrength, MaterialRoughness, MaterialBump,
    DecalFadeDistance, DecalStrength,
    Exposure, BloomStrength, AtmosphereStrength, CloudCoverage,
    WaterReflection, PlayDof, PlayBlur, PlayGrade, PlayFocusDepth,
    PlayFocusRange, TrainMotorGain, ParcelDetailDensity,
    BuildingServiceDetailDensity, RoadDetailDensity, RoadCurbHeight,
    DisasterCameraShake, DisasterBuildingSway, VegetationDetail,
    TerrainMacroColor, TerrainRelief, CloudDepth, NightWindowStrength,
    WaterWaveDetail, SmallPropFadeDistance,
    NightResidentialDensity, NightCommercialDensity, NightIndustrialDensity,
    NightOfficeDensity, NightMixedDensity, TsunamiWaveHeight,
    ExplosionFlash, UltraNearDetailDensity, NearDetailDensity,
    GpuTimeBudgetMs, GpuNearRadiusLimit, GpuMaterialQualityLimit,
    GpuShadowCascadeLimit, ShadowCascadeSpread,
    VegetationColorVariation, VegetationFarBlend, NightNearDensity, NightFarDensity,
    AtmosphereClose, AtmosphereBlock, AtmosphereDistrict, AtmosphereCity,
    AtmosphereMetropolitan, AtmosphereNational, GpuPostQualityLimit,
    TsunamiBandWidth, MidDetailDensity, NightAmbient,
    ColorContrast, ColorSaturation, ColorTemperature, ColorVignette, ColorGrain,
    BloomThreshold, BloomKnee, BloomRadius,
    IndirectLight, ShadowSoftness, GlassReflection, GlassTransmission, MaterialMicroDetail, SpecularAntiAliasing, AoRadius, AoMinimumVisibility, TemporalStability, SoftShadowFilter, BloomLowCost, GlassSceneReflection, GlassPhysicalTransmission, RenderPurpose, InteriorSkyOcclusion, RenderScale, DynamicResolutionMinimum, ShadowFarResolution, ShadowDetailPixels, DistantShadowFilter, TerrainDetailBudget, PostDetailBudget, ShadowResolution, Count
};

struct VisualTuningDescriptor {
    VisualTuningId id;
    std::string_view key;
    std::string_view group;
    std::string_view label;
    float minimum;
    float maximum;
    float step;
    float default_value;
};

inline constexpr std::array<VisualTuningDescriptor,
    static_cast<std::size_t>(VisualTuningId::Count)> visual_tuning_descriptor_table{{
    {VisualTuningId::DrawDistance, "drawDistance", "lod", "描画距離", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::DetailPixelThreshold, "detailPixelThreshold", "lod", "細部の最小画素", .1F, 3.0F, .05F, .25F},
    {VisualTuningId::DetailRadius, "detailRadius", "lod", "近景細部の半径", .1F, 2.0F, .05F, 1.0F},
    {VisualTuningId::DetailHysteresis, "detailHysteresis", "lod", "LOD切替の余裕", 0.0F, .3F, .01F, .08F},
    {VisualTuningId::ShadowDistance, "shadowDistance", "shadow", "影の表示距離", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::ShadowStrength, "shadowStrength", "shadow", "影の濃さ", .25F, 1.5F, .05F, 1.0F},
    {VisualTuningId::ShadowBias, "shadowBias", "shadow", "影の接地補正", .25F, 2.0F, .05F, 1.0F},
    {VisualTuningId::ContactStrength, "contactStrength", "shadow", "接地影の強さ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::MaterialRoughness, "materialRoughness", "material", "材質の粗さ", .5F, 1.5F, .05F, 1.0F},
    {VisualTuningId::MaterialBump, "materialBump", "material", "表面凹凸の強さ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::DecalFadeDistance, "decalFadeDistance", "material", "汚れの表示距離", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::DecalStrength, "decalStrength", "material", "汚れの強さ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::Exposure, "exposure", "lighting", "露出", .5F, 1.5F, .05F, 1.0F},
    {VisualTuningId::BloomStrength, "bloomStrength", "lighting", "発光のにじみ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereStrength, "atmosphereStrength", "atmosphere", "遠景の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::CloudCoverage, "cloudCoverage", "atmosphere", "雲の量", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::WaterReflection, "waterReflection", "water", "水面の反射", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::PlayDof, "playDof", "camera", "通常プレイの被写界深度", 0.0F, 1.0F, 1.0F, 0.0F},
    {VisualTuningId::PlayBlur, "playBlur", "camera", "通常プレイのぼけ量", 0.0F, 1.0F, .05F, .15F},
    {VisualTuningId::PlayGrade, "playGrade", "camera", "通常プレイの色調", -1.0F, 1.0F, .05F, 0.0F},
    {VisualTuningId::PlayFocusDepth, "playFocusDepth", "camera", "通常プレイの焦点距離", 1.0F, 5000.0F, 1.0F, 120.0F},
    {VisualTuningId::PlayFocusRange, "playFocusRange", "camera", "通常プレイの合焦範囲", 1.0F, 1000.0F, 1.0F, 80.0F},
    {VisualTuningId::TrainMotorGain, "trainMotorGain", "audio", "電車モーター音量", 0.0F, 4.0F, .1F, 1.5F},
    {VisualTuningId::ParcelDetailDensity, "parcel_detail_density", "cityDetail", "敷地小物の密度", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::BuildingServiceDetailDensity, "building_service_detail_density", "cityDetail", "建物設備の密度", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::RoadDetailDensity, "road_detail_density", "cityDetail", "道路設備の密度", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::RoadCurbHeight, "road_curb_height", "cityDetail", "縁石の高さ", .04F, .3F, .01F, .14F},
    {VisualTuningId::DisasterCameraShake, "disasterCameraShake", "disaster", "災害時のカメラ揺れ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::DisasterBuildingSway, "disasterBuildingSway", "disaster", "災害時の建物揺れ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::VegetationDetail, "vegetationDetail", "lod", "植生の細部距離", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::TerrainMacroColor, "terrainMacroColor", "terrain", "遠景地表の色差", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::TerrainRelief, "terrainRelief", "terrain", "遠景起伏の陰影", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::CloudDepth, "cloudDepth", "atmosphere", "雲の立体感", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightWindowStrength, "nightWindowStrength", "lighting", "夜間の窓明かり", 0.0F, 2.0F, .05F, 1.2F},
    {VisualTuningId::WaterWaveDetail, "waterWaveDetail", "water", "水面の波模様", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::SmallPropFadeDistance, "smallPropFadeDistance", "lod", "道路小物の消失距離", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightResidentialDensity, "nightResidentialDensity", "lighting", "住宅の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightCommercialDensity, "nightCommercialDensity", "lighting", "商業の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightIndustrialDensity, "nightIndustrialDensity", "lighting", "工業の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightOfficeDensity, "nightOfficeDensity", "lighting", "オフィスの夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightMixedDensity, "nightMixedDensity", "lighting", "複合用途の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::TsunamiWaveHeight, "tsunamiWaveHeight", "disaster", "津波の波高", 0.0F, 3.0F, .05F, 1.0F},
    {VisualTuningId::ExplosionFlash, "explosionFlash", "disaster", "爆発の閃光", 0.0F, 3.0F, .05F, 1.0F},
    {VisualTuningId::UltraNearDetailDensity, "ultraNearDetailDensity", "cityDetail", "超近景の小物密度", 0.0F, 2.0F, .05F, 1.3F},
    {VisualTuningId::NearDetailDensity, "nearDetailDensity", "cityDetail", "近景の小物密度", 0.0F, 2.0F, .05F, .7F},
    {VisualTuningId::GpuTimeBudgetMs, "gpuTimeBudgetMs", "performance", "GPU時間予算（0=無制限）", 0.0F, 33.0F, .5F, 0.0F},
    {VisualTuningId::GpuNearRadiusLimit, "gpuNearRadiusLimit", "performance", "近景半径の上限比", .25F, 1.0F, .05F, 1.0F},
    {VisualTuningId::GpuMaterialQualityLimit, "gpuMaterialQualityLimit", "performance", "材質品質の上限比", .25F, 1.0F, .05F, 1.0F},
    {VisualTuningId::GpuShadowCascadeLimit, "gpuShadowCascadeLimit", "performance", "影カスケードの上限", 1.0F, 3.0F, 1.0F, 3.0F},
    {VisualTuningId::ShadowCascadeSpread, "shadowCascadeSpread", "shadow", "影カスケードの広がり", 2.0F, 4.0F, .25F, 3.0F},
    {VisualTuningId::VegetationColorVariation, "vegetationColorVariation", "vegetation", "樹木の色のばらつき", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::VegetationFarBlend, "vegetationFarBlend", "vegetation", "遠景樹木と地形のなじみ", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightNearDensity, "nightNearDensity", "lighting", "近景の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::NightFarDensity, "nightFarDensity", "lighting", "遠景の夜間点灯率", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereClose, "atmosphereClose", "atmosphere", "超近景の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereBlock, "atmosphereBlock", "atmosphere", "街区の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereDistrict, "atmosphereDistrict", "atmosphere", "地区の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereCity, "atmosphereCity", "atmosphere", "都市の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereMetropolitan, "atmosphereMetropolitan", "atmosphere", "広域都市の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::AtmosphereNational, "atmosphereNational", "atmosphere", "全国俯瞰の霞", 0.0F, 2.0F, .05F, 1.0F},
    {VisualTuningId::GpuPostQualityLimit, "gpuPostQualityLimit", "performance", "後処理品質の上限比", .25F, 1.0F, .05F, 1.0F},
    {VisualTuningId::TsunamiBandWidth, "tsunamiBandWidth", "disaster", "津波の波面幅", .25F, 3.0F, .05F, 1.0F},
    {VisualTuningId::MidDetailDensity, "midDetailDensity", "cityDetail", "中景の小物密度", 0.0F, 2.0F, .05F, .35F},
    {VisualTuningId::NightAmbient, "nightAmbient", "lighting", "夜間の環境光", .25F, 1.5F, .05F, .65F},
    {VisualTuningId::ColorContrast, "colorContrast", "lighting", "コントラスト", .5F, 1.5F, .05F, 1.05F},
    {VisualTuningId::ColorSaturation, "colorSaturation", "lighting", "彩度", 0.0F, 2.0F, .05F, .95F},
    {VisualTuningId::ColorTemperature, "colorTemperature", "lighting", "色温度", -1.0F, 1.0F, .05F, .05F},
    {VisualTuningId::ColorVignette, "colorVignette", "lighting", "周辺減光", 0.0F, 1.0F, .05F, 0.0F},
    {VisualTuningId::ColorGrain, "colorGrain", "lighting", "フィルム粒子", 0.0F, 1.0F, .05F, 0.0F},
    {VisualTuningId::BloomThreshold, "bloomThreshold", "lighting", "Bloom threshold", .5F, 2.0F, .05F, 1.0F},
    {VisualTuningId::BloomKnee, "bloomKnee", "lighting", "Bloom soft knee", .1F, 2.0F, .05F, 1.0F},
    {VisualTuningId::BloomRadius, "bloomRadius", "lighting", "Bloom radius", .25F, 2.0F, .05F, 1.0F},
    {VisualTuningId::IndirectLight, "indirectLight", "lighting", "Indirect sky light", 0.50F, 1.50F, 0.05F, 1.00F},
    {VisualTuningId::ShadowSoftness, "shadowSoftness", "shadow", "Sun penumbra", 0.50F, 3.00F, 0.05F, 1.00F},
    {VisualTuningId::GlassReflection, "glassReflection", "material", "Clear glass reflection", 0.50F, 1.50F, 0.05F, 1.00F},
    {VisualTuningId::GlassTransmission, "glassTransmission", "material", "Clear glass transmission", 0.50F, 1.25F, 0.05F, 1.00F},
    {VisualTuningId::MaterialMicroDetail, "materialMicroDetail", "material", "Opaque surface grain", 0.00F, 1.00F, 0.05F, 0.00F},
    {VisualTuningId::SpecularAntiAliasing, "specularAntiAliasing", "material", "Specular antialiasing", 0.00F, 2.00F, 0.05F, 0.00F},
    {VisualTuningId::AoRadius, "aoRadius", "shadow", "Ambient occlusion radius", 0.50F, 2.00F, 0.05F, 1.00F},
    {VisualTuningId::AoMinimumVisibility, "aoMinimumVisibility", "shadow", "Ambient visibility floor", 0.00F, 0.75F, 0.05F, 0.00F},
    {VisualTuningId::TemporalStability, "temporalStability", "lighting", "Temporal stability", 0.50F, 0.95F, 0.01F, 0.84F},
    {VisualTuningId::SoftShadowFilter, "softShadowFilter", "shadow", "Disk sun shadow filter", 0.0F, 1.0F, 1.0F, 0.0F},
    {VisualTuningId::BloomLowCost, "bloomLowCost", "lighting", "Low budget bloom filter", 0.0F, 1.0F, 1.0F, 0.0F},
    {VisualTuningId::GlassSceneReflection, "glassSceneReflection", "material", "Clear glass scene reflection", 0.0F, 1.0F, 1.0F, 0.0F},
    {VisualTuningId::GlassPhysicalTransmission, "glassPhysicalTransmission", "material", "Clear glass absorption", 0.0F, 1.0F, 1.0F, 0.0F},
    {VisualTuningId::RenderPurpose, "renderPurpose", "performance", "Purpose: 0 custom / 1 low PC / 2 high PC / 3 photo", 0.0F, 3.0F, 1.0F, 0.0F},
    {VisualTuningId::InteriorSkyOcclusion, "interiorSkyOcclusion", "lighting", "Interior sky visibility", 0.0F, 1.0F, .05F, 0.0F},
    {VisualTuningId::RenderScale, "renderScale", "performance", "3D render scale", .5F, 1.F, .05F, 1.F},
    {VisualTuningId::DynamicResolutionMinimum, "dynamicResolutionMinimum", "performance", "Adaptive 3D minimum", .5F, 1.F, .05F, .7F},
    {VisualTuningId::ShadowFarResolution, "shadowFarResolution", "performance", "Far shadow resolution ratio", .5F, 1.F, .5F, .5F},
    {VisualTuningId::ShadowDetailPixels, "shadowDetailPixels", "performance", "Shadow detail minimum pixels", 0.F, 2.F, .25F, .5F},
    {VisualTuningId::DistantShadowFilter, "distantShadowFilter", "performance", "Reduced distant shadow filter", 0.F, 1.F, 1.F, 1.F},
    {VisualTuningId::TerrainDetailBudget, "terrainDetailBudget", "performance", "Terrain detail budget", .25F, 1.F, .05F, .75F},
    {VisualTuningId::PostDetailBudget, "postDetailBudget", "performance", "Post detail budget", .25F, 1.F, .05F, .75F},
    {VisualTuningId::ShadowResolution, "shadowResolution", "performance", "Shadow map resolution ratio", .25F, 1.F, .25F, 1.F},
}};

[[nodiscard]] constexpr std::span<const VisualTuningDescriptor> visual_tuning_descriptors() noexcept {
    return visual_tuning_descriptor_table;
}

[[nodiscard]] constexpr std::optional<VisualTuningId> find_visual_tuning(std::string_view key) noexcept {
    for (const auto& descriptor : visual_tuning_descriptor_table)
        if (descriptor.key == key) return descriptor.id;
    return std::nullopt;
}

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
    const auto set=[&](VisualTuningId id,float value){(void)effective.set(id,value);};
    // Always overwrite expensive switches, including when leaving photo mode.
    set(VisualTuningId::GlassSceneReflection,photo ? 1.F : 0.F);
    set(VisualTuningId::GlassPhysicalTransmission,low ? 0.F : 1.F);
    set(VisualTuningId::InteriorSkyOcclusion,low ? .55F : photo ? 1.F : .85F);
    set(VisualTuningId::GpuMaterialQualityLimit,low ? .5F : 1.F);
    set(VisualTuningId::GpuPostQualityLimit,low ? .5F : 1.F);
    set(VisualTuningId::GpuShadowCascadeLimit,low ? 1.F : 3.F);
    set(VisualTuningId::SoftShadowFilter,low ? 0.F : 1.F);
    set(VisualTuningId::BloomLowCost,photo ? 0.F : 1.F);
    set(VisualTuningId::MaterialMicroDetail,low ? 0.F : .5F);
    set(VisualTuningId::SpecularAntiAliasing,low ? 0.F : 1.25F);
    set(VisualTuningId::AoRadius,photo ? 1.5F : 1.15F);
    set(VisualTuningId::ContactStrength,photo ? 1.15F : .85F);
    set(VisualTuningId::AoMinimumVisibility,photo ? .2F : .4F);
    set(VisualTuningId::ShadowFarResolution,photo ? 1.F : .5F);
    set(VisualTuningId::ShadowDetailPixels,photo ? 0.F : .5F);
    set(VisualTuningId::DistantShadowFilter,photo ? 0.F : 1.F);
    set(VisualTuningId::TerrainDetailBudget,photo ? 1.F : low ? .5F : .85F);
    set(VisualTuningId::PostDetailBudget,photo ? 1.F : low ? .5F : .85F);
    set(VisualTuningId::GpuTimeBudgetMs,low ? 33.F : 0.F);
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
    void observe(float gpu_ms, float budget_ms) noexcept {
        if (!std::isfinite(budget_ms) || budget_ms < 0.0F) return;
        if (budget_ms != target_ms_) {
            reset();
            target_ms_ = budget_ms;
        }
        if (!(gpu_ms > 0.0F) || !std::isfinite(gpu_ms) || gpu_ms > 250.0F)
            return;
        ema_ms_ = measured_ ? ema_ms_ * .92F + gpu_ms * .08F : gpu_ms;
        measured_ = true;
        if (budget_ms == 0.0F) return;
        if (ema_ms_ > budget_ms * 1.10F + .25F) {
            ++over_samples_;
            under_samples_ = 0U;
            if (over_samples_ >= 120U && tier_ < 3U) {
                ++tier_;
                over_samples_ = 0U;
            }
        } else if (ema_ms_ < budget_ms * .72F) {
            ++under_samples_;
            over_samples_ = 0U;
            if (under_samples_ >= 240U && tier_ > 0U) {
                --tier_;
                under_samples_ = 0U;
            }
        } else {
            over_samples_ = 0U;
            under_samples_ = 0U;
        }
    }

    void reset() noexcept {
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
        const auto tier = tuning.get(VisualTuningId::GpuTimeBudgetMs) > 0.0F ? tier_ : 0U;
        return {ema_ms_, tier,
            tuning.get(VisualTuningId::GpuNearRadiusLimit) * detail[tier],
            tuning.get(VisualTuningId::GpuMaterialQualityLimit) * material[tier],
            tuning.get(VisualTuningId::GpuPostQualityLimit) * post[tier],
            std::min(static_cast<std::uint32_t>(tuning.get(
                VisualTuningId::GpuShadowCascadeLimit)), cascades[tier]), measured_};
    }

private:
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
