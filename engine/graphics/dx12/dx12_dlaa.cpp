#include "engine/graphics/dx12/dx12_dlaa.h"

#include "engine/core/log.h"

#ifdef METROPLEX_HAS_NGX
#include <nvsdk_ngx_helpers_d3d.h>
#endif

namespace metroplex::graphics {

bool Dx12Dlaa::initialize(ID3D12Device* device, const std::filesystem::path& directory) {
#ifdef METROPLEX_HAS_NGX
    std::error_code error;
    if (!std::filesystem::is_regular_file(directory / "nvngx_dlss.dll", error)) {
        core::log(core::LogLevel::Info, "DLAA unavailable: NVIDIA runtime DLL missing");
        return false;
    }
    const auto path = directory.wstring();
    const wchar_t* paths[]{path.c_str()};
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo.Path = paths;
    info.PathListInfo.Length = 1;
    const auto result = NVSDK_NGX_D3D12_Init_with_ProjectID(
        "7fc544e8-0a45-46f5-a72a-c0532634cf1b", NVSDK_NGX_ENGINE_TYPE_CUSTOM,
        "Metroplex", path.c_str(), device, &info);
    if (NVSDK_NGX_FAILED(result)) {
        core::log_format(core::LogLevel::Warning, "DLAA initialization failed: {}", unsigned(result));
        return false;
    }
    device_ = device;
    int supported = 0;
    if (NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&parameters_)) ||
        NVSDK_NGX_FAILED(parameters_->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &supported)) ||
        !supported) {
        shutdown();
        core::log(core::LogLevel::Info, "DLAA unavailable on this device");
        return false;
    }
#else
    (void)device;
    (void)directory;
#endif
    return available();
}

bool Dx12Dlaa::prepare(ID3D12GraphicsCommandList* commands, unsigned render_width, unsigned render_height,
    unsigned target_width, unsigned target_height) {
#ifdef METROPLEX_HAS_NGX
    if (!available() || render_width == 0U || render_height == 0U ||
        target_width == 0U || target_height == 0U) return false;
    if (feature_) {
        if (render_width == width_ && render_height == height_ &&
            target_width == target_width_ && target_height == target_height_) return true;
        release_feature();
    }
    const bool native = render_width == target_width && render_height == target_height;
    const float scale = static_cast<float>(render_width) / static_cast<float>(target_width);
    const auto quality = native ? NVSDK_NGX_PerfQuality_Value_DLAA
        : scale >= 0.65F ? NVSDK_NGX_PerfQuality_Value_MaxQuality
        : scale >= 0.56F ? NVSDK_NGX_PerfQuality_Value_Balanced
        : NVSDK_NGX_PerfQuality_Value_MaxPerf;
    parameters_->Set(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
        unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_K));
    parameters_->Set(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
        unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_K));
    parameters_->Set(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
        unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_K));
    parameters_->Set(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
        unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_K));
    NVSDK_NGX_DLSS_Create_Params create{};
    create.Feature.InWidth = render_width;
    create.Feature.InHeight = render_height;
    create.Feature.InTargetWidth = target_width;
    create.Feature.InTargetHeight = target_height;
    create.Feature.InPerfQualityValue = quality;
    create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR |
        NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    const auto result = NGX_D3D12_CREATE_DLSS_EXT(commands, 1U, 1U, &feature_, parameters_, &create);
    if (NVSDK_NGX_FAILED(result)) {
        failed_ = true;
        core::log_format(core::LogLevel::Warning, "DLSS/DLAA feature creation failed: {}", unsigned(result));
        return false;
    }
    width_ = render_width;
    height_ = render_height;
    target_width_ = target_width;
    target_height_ = target_height;
    return true;
#else
    (void)commands; (void)render_width; (void)render_height; (void)target_width; (void)target_height;
    return false;
#endif
}

bool Dx12Dlaa::evaluate(ID3D12GraphicsCommandList* commands, ID3D12Resource* color,
    ID3D12Resource* motion, ID3D12Resource* depth, ID3D12Resource* reactive,
    ID3D12Resource* output, float jitter_x, float jitter_y, bool reset, float frame_ms) {
#ifdef METROPLEX_HAS_NGX
    NVSDK_NGX_D3D12_DLSS_Eval_Params eval{};
    eval.Feature.pInColor = color;
    eval.Feature.pInOutput = output;
    eval.pInDepth = depth;
    eval.pInMotionVectors = motion;
    eval.pInBiasCurrentColorMask = reactive;
    eval.InJitterOffsetX = jitter_x;
    eval.InJitterOffsetY = jitter_y;
    eval.InRenderSubrectDimensions = {width_, height_};
    eval.InReset = reset;
    eval.InFrameTimeDeltaInMsec = frame_ms;
    const auto result = NGX_D3D12_EVALUATE_DLSS_EXT(commands, feature_, parameters_, &eval);
    if (NVSDK_NGX_FAILED(result)) {
        failed_ = true;
        core::log_format(core::LogLevel::Warning, "DLAA evaluation failed: {}", unsigned(result));
        return false;
    }
    if (!logged_active_) {
        core::log_format(core::LogLevel::Info, "DLSS active: requested Preset K, {}x{} -> {}x{}",
            width_, height_, target_width_, target_height_);
        logged_active_ = true;
    }
    return true;
#else
    (void)commands; (void)color; (void)motion; (void)depth; (void)reactive;
    (void)output; (void)jitter_x; (void)jitter_y; (void)reset; (void)frame_ms;
    return false;
#endif
}

void Dx12Dlaa::release_feature() noexcept {
#ifdef METROPLEX_HAS_NGX
    if (feature_) NVSDK_NGX_D3D12_ReleaseFeature(feature_);
    feature_ = nullptr;
    width_ = height_ = target_width_ = target_height_ = 0;
    logged_active_ = false;
#endif
}

void Dx12Dlaa::shutdown() noexcept {
#ifdef METROPLEX_HAS_NGX
    release_feature();
    if (parameters_) NVSDK_NGX_D3D12_DestroyParameters(parameters_);
    if (device_) NVSDK_NGX_D3D12_Shutdown1(device_);
    parameters_ = nullptr;
    device_ = nullptr;
    failed_ = false;
    logged_active_ = false;
#endif
}

}
