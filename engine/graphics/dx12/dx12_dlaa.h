#pragma once

#include <d3d12.h>
#include <filesystem>

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;

namespace metroplex::graphics {

class Dx12Dlaa {
public:
    bool initialize(ID3D12Device*, const std::filesystem::path& runtime_directory);
    bool prepare(ID3D12GraphicsCommandList*, unsigned render_width, unsigned render_height,
        unsigned target_width, unsigned target_height);
    bool evaluate(ID3D12GraphicsCommandList*, ID3D12Resource* color,
        ID3D12Resource* motion, ID3D12Resource* depth, ID3D12Resource* reactive,
        ID3D12Resource* output, float jitter_x, float jitter_y, bool reset, float frame_ms);
    // The renderer drains the queue before calling either release operation.
    void release_feature() noexcept;
    void shutdown() noexcept;
    [[nodiscard]] bool available() const noexcept { return parameters_ && !failed_; }
private:
    ID3D12Device* device_ = nullptr;
    NVSDK_NGX_Parameter* parameters_ = nullptr;
    NVSDK_NGX_Handle* feature_ = nullptr;
    unsigned width_ = 0, height_ = 0;
    unsigned target_width_ = 0, target_height_ = 0;
    bool failed_ = false, logged_active_ = false;
};

}
