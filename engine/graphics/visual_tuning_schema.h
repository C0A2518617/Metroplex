#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace metroplex::graphics {

// Shared setting identifiers/descriptors only: no render meshes or runtime
// tuning application is required to validate an incoming setting key.
enum class VisualTuningId : std::size_t {
    DrawDistance, DetailPixelThreshold, DetailRadius, DetailHysteresis, ShadowDistance,
    ShadowStrength, ShadowBias, ContactStrength, MaterialRoughness, MaterialBump,
    DecalFadeDistance, DecalStrength,
    Exposure, BloomStrength, AtmosphereStrength, CloudCoverage,
    WaterReflection, PlayDof, PlayBlur, PlayGrade, PlayFocusDepth,
    PlayFocusRange, TrainMotorGain, ParcelDetailDensity,
    BuildingServiceDetailDensity, RoadDetailDensity, RoadCurbHeight,
    DisasterCameraShake, DisasterBuildingSway, VegetationDetail, VegetationLodBias, VegetationBillboardPixels, VegetationBillboardShade,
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
    BloomThreshold, BloomKnee, BloomRadius, NightBloomStrength,
    IndirectLight, ShadowSoftness, GlassReflection, GlassTransmission, MaterialMicroDetail, SpecularAntiAliasing, AoRadius, AoMinimumVisibility, TemporalStability, SoftShadowFilter, BloomLowCost, GlassSceneReflection, GlassPhysicalTransmission, RenderPurpose, InteriorSkyOcclusion, RenderScale, DynamicResolutionMinimum, ShadowFarResolution, ShadowDetailPixels, DistantShadowFilter, TerrainDetailBudget, PostDetailBudget, ShadowResolution, DynamicResolutionTargetMs, DynamicResolutionAutoTarget, ShadowLength, UpscaleMode, UpscaleSharpness, BuildingWeather, LookGradeStrength, TiltShift, TiltShiftStrength, TiltShiftCenter, TiltShiftWidth, SunAzimuthOffset, EveningSunStrength, Dlaa, MotionBlur, PlayAutoFocus, Count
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
    {VisualTuningId::VegetationDetail, "vegetationDetail", "lod", "植生の細部距離", .5F, 2.0F, .05F, .5F},
    {VisualTuningId::VegetationLodBias, "vegetationLodBias", "lod", "木のLOD距離倍率", .25F, 1.0F, .05F, 1.0F},
    {VisualTuningId::VegetationBillboardPixels, "vegetationBillboardPixels", "lod", "木のビルボード移行画素", 12.F, 48.F, 1.F, 18.F},
    {VisualTuningId::VegetationBillboardShade, "vegetationBillboardShade", "lod", "木のビルボード明るさ", .3F, 1.F, .01F, .45F},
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
    {VisualTuningId::GpuTimeBudgetMs, "gpuTimeBudgetMs", "performance", "GPU時間予算（0=無制限、50以上は最大画質の安全上限）", 0.0F, 250.0F, .5F, 16.0F},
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
    {VisualTuningId::NightBloomStrength, "nightBloomStrength", "lighting", "夜間の発光のにじみ倍率", 0.0F, 3.0F, .05F, 1.6F},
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
    {VisualTuningId::RenderPurpose, "renderPurpose", "performance", "0 Mid/custom / 1 Low / 2 High / 3 photo / 4 XHigh / 5 Max", 0.0F, 5.0F, 1.0F, 0.0F},
    {VisualTuningId::InteriorSkyOcclusion, "interiorSkyOcclusion", "lighting", "Interior sky visibility", 0.0F, 1.0F, .05F, 0.0F},
    {VisualTuningId::RenderScale, "renderScale", "performance", "3D render scale", .65F, 1.F, .05F, 1.F},
    {VisualTuningId::DynamicResolutionMinimum, "dynamicResolutionMinimum", "performance", "Adaptive 3D minimum", .65F, 1.F, .05F, .65F},
    {VisualTuningId::ShadowFarResolution, "shadowFarResolution", "performance", "Far shadow resolution ratio", .5F, 1.F, .5F, .5F},
    {VisualTuningId::ShadowDetailPixels, "shadowDetailPixels", "performance", "Shadow detail minimum pixels", 0.F, 2.F, .25F, .5F},
    {VisualTuningId::DistantShadowFilter, "distantShadowFilter", "performance", "Reduced distant shadow filter", 0.F, 1.F, 1.F, 1.F},
    {VisualTuningId::TerrainDetailBudget, "terrainDetailBudget", "performance", "Terrain detail budget", .25F, 1.F, .05F, .75F},
    {VisualTuningId::PostDetailBudget, "postDetailBudget", "performance", "Post detail budget", .25F, 1.F, .05F, .75F},
    {VisualTuningId::ShadowResolution, "shadowResolution", "performance", "Shadow map resolution ratio", .25F, 2.F, .25F, 1.F},
    {VisualTuningId::DynamicResolutionTargetMs, "dynamicResolutionTargetMs", "performance", "Adaptive 3D scale GPU target ms (0=off)", 0.F, 33.F, .5F, 15.5F},
    {VisualTuningId::DynamicResolutionAutoTarget, "dynamicResolutionAutoTarget", "performance", "Match adaptive GPU target to FPS limit", 0.F, 1.F, 1.F, 1.F},
    {VisualTuningId::ShadowLength, "shadowLength", "shadow", "影の長さ倍率", .5F, 2.F, .1F, 1.F},
    {VisualTuningId::UpscaleMode, "upscaleMode", "performance", "Upscaler when the 3D scale is below 1 (0 bilinear, 1 FSR1 EASU)", 0.F, 1.F, 1.F, 1.F},
    {VisualTuningId::UpscaleSharpness, "upscaleSharpness", "performance", "FSR1 sharpening after upscaling", 0.F, 1.F, .05F, .35F},
    {VisualTuningId::BuildingWeather, "buildingWeather", "material", "建物の汚れ(屋根の苔・壁の雨だれ)", 0.F, 2.F, .05F, .6F},
    {VisualTuningId::LookGradeStrength, "lookGradeStrength", "lighting", "昼・夕方の柔らかな色調", 0.F, 1.F, .05F, .75F},
    {VisualTuningId::TiltShift, "tiltShift", "camera", "ミニチュアの帯ぼけ", 0.F, 1.F, 1.F, 0.F},
    {VisualTuningId::TiltShiftStrength, "tiltShiftStrength", "camera", "帯ぼけの強さ", 0.F, 1.F, .01F, .12F},
    {VisualTuningId::TiltShiftCenter, "tiltShiftCenter", "camera", "合焦帯の位置（上から）", 0.F, 1.F, .01F, .52F},
    {VisualTuningId::TiltShiftWidth, "tiltShiftWidth", "camera", "合焦帯の幅", .05F, 1.F, .01F, .36F},
    {VisualTuningId::SunAzimuthOffset, "sunAzimuthOffset", "lighting", "Sun azimuth offset (degrees)", -180.F, 180.F, 1.F, 0.F},
    {VisualTuningId::EveningSunStrength, "eveningSunStrength", "lighting", "Evening sun strength", 0.F, 3.F, .05F, 1.65F},
    {VisualTuningId::Dlaa, "dlaa", "performance", "NVIDIA DLAA (Preset K)", 0.F, 1.F, 1.F, 0.F},
    {VisualTuningId::MotionBlur, "motionBlur", "camera", "カメラのモーションブラー", 0.F, .25F, .05F, 0.F},
    {VisualTuningId::PlayAutoFocus, "playAutoFocus", "camera", "通常プレイの自動焦点", 0.F, 1.F, 1.F, 1.F},
}};

[[nodiscard]] constexpr std::span<const VisualTuningDescriptor> visual_tuning_descriptors() noexcept {
    return visual_tuning_descriptor_table;
}

[[nodiscard]] constexpr std::optional<VisualTuningId> find_visual_tuning(std::string_view key) noexcept {
    for (const auto& descriptor : visual_tuning_descriptor_table)
        if (descriptor.key == key) return descriptor.id;
    return std::nullopt;
}

} // namespace metroplex::graphics
