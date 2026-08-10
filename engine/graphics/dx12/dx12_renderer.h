#pragma once

#include "engine/graphics/rhi/rhi.h"

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>

namespace metroplex::graphics::dx12 {

class Dx12Renderer final : public rhi::RenderDevice {
public:
    static constexpr std::uint32_t frame_count = 2;

    Dx12Renderer() = default;
    ~Dx12Renderer() override;

    Dx12Renderer(const Dx12Renderer&) = delete;
    Dx12Renderer& operator=(const Dx12Renderer&) = delete;

    void initialize(HWND window, std::uint32_t width, std::uint32_t height);
    void shutdown() noexcept;
    void render_frame();
    void resize(std::uint32_t width, std::uint32_t height);
    void wait_idle() override;
    [[nodiscard]] std::string_view backend_name() const noexcept override { return "DirectX 12"; }

private:
    void create_device();
    void create_swapchain(HWND window, std::uint32_t width, std::uint32_t height);
    void create_render_targets();
    void release_render_targets() noexcept;
    void wait_for_frame(std::uint32_t frame);
    static void throw_if_failed(HRESULT result, const char* operation);

    Microsoft::WRL::ComPtr<IDXGIFactory7> factory_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> command_queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swapchain_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> command_list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    Microsoft::WRL::ComPtr<ID3D12Resource> render_targets_[frame_count];
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> command_allocators_[frame_count];
    std::uint64_t fence_values_[frame_count]{};
    HANDLE fence_event_ = nullptr;
    HWND window_ = nullptr;
    rhi::Extent2D extent_{};
    std::uint32_t frame_index_ = 0;
    std::uint64_t next_fence_value_ = 1;
    std::uint32_t rtv_descriptor_size_ = 0;
    bool initialized_ = false;
};

} // namespace metroplex::graphics::dx12
