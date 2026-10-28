#pragma once

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl.h>

#include <array>
#include <cstdint>
#include <stdexcept>

namespace metroplex::tools {

// The HUD probe needs real DX12 presentation beneath WebView2, not a city.
// Keep the swapchain, resource barriers and fence lifecycle while avoiding
// unrelated world PSOs, authored meshes and texture uploads at probe startup.
class HudPresenter final {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    static constexpr unsigned frame_count = 2;
    ComPtr<IDXGIFactory4> factory_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<IDXGISwapChain3> swapchain_;
    ComPtr<ID3D12DescriptorHeap> heap_;
    std::array<ComPtr<ID3D12Resource>, frame_count> targets_;
    std::array<ComPtr<ID3D12CommandAllocator>, frame_count> allocators_;
    ComPtr<ID3D12GraphicsCommandList> commands_;
    ComPtr<ID3D12Fence> fence_;
    std::array<std::uint64_t, frame_count> fences_{};
    HANDLE event_ = nullptr;
    UINT stride_ = 0;
    std::uint32_t width_ = 0, height_ = 0;
    std::uint64_t sequence_ = 0, frames_ = 0;

    static void check(HRESULT result) {
        if (FAILED(result)) throw std::runtime_error("HUD DX12 presenter operation failed");
    }
    void wait(std::uint64_t value) {
        if (fence_->GetCompletedValue() >= value) return;
        check(fence_->SetEventOnCompletion(value, event_));
        if (WaitForSingleObject(event_, 10'000U) != WAIT_OBJECT_0)
            throw std::runtime_error("HUD DX12 presentation fence timed out");
    }
    void targets() {
        auto handle = heap_->GetCPUDescriptorHandleForHeapStart();
        for (unsigned i = 0; i < frame_count; ++i) {
            check(swapchain_->GetBuffer(i, IID_PPV_ARGS(&targets_[i])));
            device_->CreateRenderTargetView(targets_[i].Get(), nullptr, handle);
            handle.ptr += stride_;
        }
    }
public:
    HudPresenter() = default;
    HudPresenter(const HudPresenter&) = delete;
    HudPresenter& operator=(const HudPresenter&) = delete;
    HudPresenter(HudPresenter&&) = delete;
    HudPresenter& operator=(HudPresenter&&) = delete;
    ~HudPresenter() { shutdown(); }
    void initialize(HWND window, std::uint32_t width, std::uint32_t height) {
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory_)));
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; ; ++i) {
            const HRESULT enumerated = factory_->EnumAdapters1(i, &adapter);
            if (enumerated == DXGI_ERROR_NOT_FOUND) break;
            check(enumerated);
            DXGI_ADAPTER_DESC1 description{};
            check(adapter->GetDesc1(&description));
            if (!(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) break;
            adapter.Reset();
        }
        if (!device_) throw std::runtime_error("HUD probe requires a DX12 hardware adapter");
        D3D12_COMMAND_QUEUE_DESC queue{};
        check(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_)));
        DXGI_SWAP_CHAIN_DESC1 description{};
        description.Width = width;
        description.Height = height;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        description.BufferCount = frame_count;
        description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> swapchain;
        check(factory_->CreateSwapChainForHwnd(queue_.Get(), window, &description, nullptr, nullptr, &swapchain));
        check(swapchain.As(&swapchain_));
        check(factory_->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER));
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = frame_count;
        check(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&heap_)));
        stride_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        targets();
        for (auto& allocator : allocators_)
            check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators_[0].Get(),
            nullptr, IID_PPV_ARGS(&commands_)));
        check(commands_->Close());
        check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event_) throw std::runtime_error("HUD DX12 fence event creation failed");
        width_ = width;
        height_ = height;
    }
    void resize(std::uint32_t width, std::uint32_t height) {
        if (!swapchain_ || !fence_ || !width || !height || (width == width_ && height == height_)) return;
        check(queue_->Signal(fence_.Get(), ++sequence_));
        wait(sequence_);
        for (auto& target : targets_) target.Reset();
        check(swapchain_->ResizeBuffers(frame_count, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 0));
        targets();
        width_ = width;
        height_ = height;
    }
    void render_frame() {
        const UINT index = swapchain_->GetCurrentBackBufferIndex();
        wait(fences_[index]);
        check(allocators_[index]->Reset());
        check(commands_->Reset(allocators_[index].Get(), nullptr));
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = targets_[index].Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        commands_->ResourceBarrier(1, &barrier);
        auto handle = heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(index) * stride_;
        constexpr float background[]{.025F, .04F, .055F, 1.F};
        commands_->ClearRenderTargetView(handle, background, 0, nullptr);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        commands_->ResourceBarrier(1, &barrier);
        check(commands_->Close());
        ID3D12CommandList* lists[]{commands_.Get()};
        queue_->ExecuteCommandLists(1, lists);
        check(swapchain_->Present(0, 0));
        check(queue_->Signal(fence_.Get(), ++sequence_));
        fences_[index] = sequence_;
        ++frames_;
    }
    [[nodiscard]] std::uint64_t frame_serial() const noexcept { return frames_; }
    void shutdown() noexcept {
        if (queue_ && fence_ && event_ && SUCCEEDED(queue_->Signal(fence_.Get(), ++sequence_)) &&
            SUCCEEDED(fence_->SetEventOnCompletion(sequence_, event_)))
            (void)WaitForSingleObject(event_, 10'000U);
        commands_.Reset();
        for (auto& target : targets_) target.Reset();
        for (auto& allocator : allocators_) allocator.Reset();
        swapchain_.Reset();
        heap_.Reset();
        fence_.Reset();
        queue_.Reset();
        device_.Reset();
        factory_.Reset();
        if (event_) { CloseHandle(event_); event_ = nullptr; }
    }
};
} // namespace metroplex::tools
