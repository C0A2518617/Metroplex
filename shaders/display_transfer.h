// Shared scalar output transform for the UNORM SDR swapchain. Keep the CPU
// reference and actual pixel shader on the same transfer function.
#ifndef METROPLEX_DISPLAY_TRANSFER_H
#define METROPLEX_DISPLAY_TRANSFER_H
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
namespace metroplex::graphics {
inline float linear_to_display(float value) noexcept {
    const float x = std::clamp(value, 0.0F, 1.0F);
    return x <= 0.0031308F ? 12.92F * x :
        1.055F * std::pow(x, 1.0F / 2.4F) - 0.055F;
}
}
#else
float linear_to_display(float value) {
    const float x = saturate(value);
    return x <= 0.0031308f ? 12.92f * x :
        1.055f * pow(x, 1.0f / 2.4f) - 0.055f;
}
#endif
#endif
