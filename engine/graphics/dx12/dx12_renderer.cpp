#include "engine/graphics/dx12/dx12_renderer.h"

#include "engine/core/log.h"

#include <format>
#include <stdexcept>
#include <string_view>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

Dx12Renderer::~Dx12Renderer() { shutdown(); }

void Dx12Renderer::throw_if_failed(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::format("{} failed (HRESULT 0x{:08X})", operation, static_cast<unsigned long>(result)));
    }
}

void Dx12Renderer::initialize(HWND window, std::uint32_t width, std::uint32_t height) {
    if (initialized_) return;
    window_ = window;
    extent_ = {width, height};
    create_device();
    create_swapchain(window, width, height);
    create_render_targets();
    initialized_ = true;
    core::log(core::LogLevel::Info, "DirectX 12 device, swapchain, render targets, and synchronization initialized");
}

void Dx12Renderer::create_device() {
    UINT factory_flags = 0;
#if defined(_DEBUG) && defined(METROPLEX_ENABLE_DX12_DEBUG_LAYER)
    ComPtr<ID3D12Debug> debug_controller;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_controller)))) {
        debug_controller->EnableDebugLayer();
#if defined(METROPLEX_ENABLE_GPU_VALIDATION)
        ComPtr<ID3D12Debug1> debug_controller1;
        if (SUCCEEDED(debug_controller.As(&debug_controller1))) debug_controller1->SetEnableGPUBasedValidation(TRUE);
#endif
        factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
        core::log(core::LogLevel::Info, "DirectX 12 debug layer enabled");
    } else {
        core::log(core::LogLevel::Warning, "DirectX 12 debug layer is unavailable");
    }
#endif

    throw_if_failed(CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&factory_)), "CreateDXGIFactory2");
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT index = 0; factory_->EnumAdapters1(index, &adapter) != DXGI_ERROR_NOT_FOUND; ++index) {
        DXGI_ADAPTER_DESC1 description{};
        adapter->GetDesc1(&description);
        if ((description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            adapter.Reset();
            continue;
        }
        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) break;
        adapter.Reset();
    }
    if (!device_) throw std::runtime_error("no DirectX 12-capable hardware adapter found");

    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    throw_if_failed(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&command_queue_)), "CreateCommandQueue");
    for (auto& allocator : command_allocators_) {
        throw_if_failed(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "CreateCommandAllocator");
    }
    throw_if_failed(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, command_allocators_[0].Get(), nullptr, IID_PPV_ARGS(&command_list_)), "CreateCommandList");
    throw_if_failed(command_list_->Close(), "Close initial command list");
    throw_if_failed(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
    fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fence_event_) throw std::runtime_error("CreateEventW failed");
    rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
}

void Dx12Renderer::create_swapchain(HWND window, std::uint32_t width, std::uint32_t height) {
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = width;
    description.Height = height;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferCount = frame_count;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.SampleDesc.Count = 1;
    ComPtr<IDXGISwapChain1> swapchain;
    throw_if_failed(factory_->CreateSwapChainForHwnd(command_queue_.Get(), window, &description, nullptr, nullptr, &swapchain), "CreateSwapChainForHwnd");
    throw_if_failed(factory_->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation");
    throw_if_failed(swapchain.As(&swapchain_), "Query IDXGISwapChain3");
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    D3D12_DESCRIPTOR_HEAP_DESC heap_description{};
    heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap_description.NumDescriptors = frame_count;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_description, IID_PPV_ARGS(&rtv_heap_)), "CreateDescriptorHeap");
}

void Dx12Renderer::create_render_targets() {
    auto handle = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    for (std::uint32_t index = 0; index < frame_count; ++index) {
        throw_if_failed(swapchain_->GetBuffer(index, IID_PPV_ARGS(&render_targets_[index])), "GetBuffer");
        device_->CreateRenderTargetView(render_targets_[index].Get(), nullptr, handle);
        handle.ptr += rtv_descriptor_size_;
    }
}

void Dx12Renderer::release_render_targets() noexcept {
    for (auto& target : render_targets_) target.Reset();
}

void Dx12Renderer::wait_for_frame(std::uint32_t frame) {
    const auto value = fence_values_[frame];
    if (value == 0 || fence_->GetCompletedValue() >= value) return;
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion");
    WaitForSingleObject(fence_event_, INFINITE);
}

void Dx12Renderer::render_frame() {
    if (!initialized_ || extent_.width == 0 || extent_.height == 0) return;
    wait_for_frame(frame_index_);
    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset command allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), nullptr), "Reset command list");

    D3D12_RESOURCE_BARRIER barrier_to_render{};
    barrier_to_render.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier_to_render.Transition.pResource = render_targets_[frame_index_].Get();
    barrier_to_render.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier_to_render.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier_to_render.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &barrier_to_render);
    auto rtv = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(frame_index_) * rtv_descriptor_size_;
    constexpr float clear_color[] = {0.035f, 0.055f, 0.10f, 1.0f};
    command_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    command_list_->ClearRenderTargetView(rtv, clear_color, 0, nullptr);
    D3D12_RESOURCE_BARRIER barrier_to_present{};
    barrier_to_present.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier_to_present.Transition.pResource = render_targets_[frame_index_].Get();
    barrier_to_present.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier_to_present.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    barrier_to_present.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &barrier_to_present);
    throw_if_failed(command_list_->Close(), "Close command list");
    ID3D12CommandList* lists[] = {command_list_.Get()};
    command_queue_->ExecuteCommandLists(1, lists);
    throw_if_failed(swapchain_->Present(1, 0), "Present");
    const auto submitted_value = next_fence_value_++;
    throw_if_failed(command_queue_->Signal(fence_.Get(), submitted_value), "Signal fence");
    fence_values_[frame_index_] = submitted_value;
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
}

void Dx12Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (!initialized_ || width == 0 || height == 0) return;
    if (extent_.width == width && extent_.height == height) return;
    wait_idle();
    release_render_targets();
    throw_if_failed(swapchain_->ResizeBuffers(frame_count, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 0), "ResizeBuffers");
    extent_ = {width, height};
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    create_render_targets();
}

void Dx12Renderer::wait_idle() {
    if (!command_queue_ || !fence_) return;
    const auto value = next_fence_value_++;
    throw_if_failed(command_queue_->Signal(fence_.Get(), value), "Signal idle fence");
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion idle fence");
    WaitForSingleObject(fence_event_, INFINITE);
}

void Dx12Renderer::shutdown() noexcept {
    if (!initialized_ && !device_) return;
    try { wait_idle(); } catch (...) { core::log(core::LogLevel::Error, "DirectX 12 wait during shutdown failed"); }
    release_render_targets();
    command_list_.Reset();
    for (auto& allocator : command_allocators_) allocator.Reset();
    if (fence_event_) { CloseHandle(fence_event_); fence_event_ = nullptr; }
    fence_.Reset();
    rtv_heap_.Reset();
    swapchain_.Reset();
    command_queue_.Reset();
    device_.Reset();
    factory_.Reset();
    initialized_ = false;
}

} // namespace metroplex::graphics::dx12
