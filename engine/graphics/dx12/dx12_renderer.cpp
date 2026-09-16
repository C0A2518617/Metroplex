#include <atomic>
#include <bit>
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/day_night.h"
#include "engine/graphics/color_space.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/street_lighting.h"

#include "engine/assets/material_runtime.h"
#include "engine/core/assertions.h"
#include "engine/core/log.h"
#include "engine/shipping/runtime_paths.h"

#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

namespace {

constexpr DXGI_FORMAT scene_color_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT ssao_format = DXGI_FORMAT_R8_UNORM;
constexpr std::size_t staged_road_allocation_limit = 2U;
constexpr std::size_t staged_road_creation_limit = 3U;
constexpr std::size_t staged_resource_creation_limit = 6U;

std::vector<std::array<float,3>> collect_lamp_positions(const RoadRenderMesh& mesh) {
    return collect_street_lamp_positions(mesh);
}

bool invert_clip_rows(const std::array<float, 16U>& rows,
    std::array<float, 16U>& inverse) noexcept {
    double augmented[4][8]{};
    for (std::size_t row = 0U; row < 4U; ++row) {
        for (std::size_t column = 0U; column < 4U; ++column)
            augmented[row][column] = rows[row * 4U + column];
        augmented[row][row + 4U] = 1.0;
    }
    for (std::size_t pivot = 0U; pivot < 4U; ++pivot) {
        std::size_t best = pivot;
        for (std::size_t row = pivot + 1U; row < 4U; ++row) {
            if (std::abs(augmented[row][pivot]) > std::abs(augmented[best][pivot]))
                best = row;
        }
        if (std::abs(augmented[best][pivot]) < 1.0e-10) return false;
        if (best != pivot) std::swap(augmented[best], augmented[pivot]);
        const auto divisor = augmented[pivot][pivot];
        for (auto& value : augmented[pivot]) value /= divisor;
        for (std::size_t row = 0U; row < 4U; ++row) {
            if (row == pivot) continue;
            const auto scale = augmented[row][pivot];
            for (std::size_t column = 0U; column < 8U; ++column)
                augmented[row][column] -= augmented[pivot][column] * scale;
        }
    }
    for (std::size_t row = 0U; row < 4U; ++row) {
        for (std::size_t column = 0U; column < 4U; ++column)
            inverse[row * 4U + column] = static_cast<float>(augmented[row][column + 4U]);
    }
    return true;
}

std::array<float, 2U> temporal_jitter(std::uint64_t frame_serial) noexcept {
    // An eight-sample centered Halton pattern. The sub-pixel amplitude is kept
    // below half a pixel so thin rail and fence geometry converges without
    // making UI-free world captures look soft.
    constexpr std::array<std::array<float, 2U>, 8U> pattern{{
        {{0.0F, -0.1666667F}}, {{-0.25F, 0.1666667F}},
        {{0.25F, -0.3888889F}}, {{-0.375F, -0.0555556F}},
        {{0.125F, 0.2777778F}}, {{-0.125F, -0.2777778F}},
        {{0.375F, 0.0555556F}}, {{-0.4375F, 0.3888889F}}
    }};
    return pattern[static_cast<std::size_t>(frame_serial % pattern.size())];
}

constexpr std::size_t road_lod_index(CorridorRenderLod lod) noexcept {
    switch (lod) {
    case CorridorRenderLod::Near: return 0U;
    case CorridorRenderLod::Medium: return 1U;
    case CorridorRenderLod::Far: return 2U;
    }
    return 0U;
}

using BuildingVertex = FallbackBuildingMeshVertex;

const FallbackBuildingMeshPrototype* find_building_mesh_prototype(
    std::span<const FallbackBuildingMeshPrototype> prototypes,
    std::uint32_t asset_id) noexcept {
    const auto found = std::find_if(prototypes.begin(), prototypes.end(),
        [asset_id](const auto& prototype) { return prototype.asset_id == asset_id; });
    return found == prototypes.end() ? nullptr : &*found;
}

std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return ((value + alignment - 1U) / alignment) * alignment;
}

bool checked_add(std::size_t left, std::size_t right, std::size_t& result) noexcept {
    if (right > std::numeric_limits<std::size_t>::max() - left) return false;
    result = left + right;
    return true;
}

bool checked_aligned_capacity(
    std::size_t bytes, bool include_growth, std::size_t& capacity) noexcept {
    std::size_t requested = bytes;
    if (include_growth && !checked_add(requested, bytes / 4U, requested)) return false;
    requested = std::max<std::size_t>(4096U, requested);
    if (requested > std::numeric_limits<std::size_t>::max() - 4095U) return false;
    capacity = align_up(requested, 4096U);
    return true;
}

bool checked_upload_capacity(std::size_t bytes, std::size_t& capacity) noexcept {
    const auto requested = std::max<std::size_t>(256U, bytes);
    if (requested > std::numeric_limits<std::size_t>::max() - 255U) return false;
    capacity = align_up(requested, 256U);
    return true;
}

bool checked_sum(std::initializer_list<std::size_t> values, std::size_t& result) noexcept {
    result = 0U;
    for (const auto value : values) {
        if (!checked_add(result, value, result)) return false;
    }
    return true;
}

std::string utf8_from_wide(std::wstring_view value) {
    if (value.empty()) return {};
    const int required = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr);
    if (required <= 0) return {};
    std::string result(static_cast<std::size_t>(required), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
            result.data(), required, nullptr, nullptr) <= 0) return {};
    return result;
}

std::string format_driver_version(std::uint64_t packed) {
    return std::format("{}.{}.{}.{}", (packed >> 48U) & 0xFFFFU, (packed >> 32U) & 0xFFFFU,
        (packed >> 16U) & 0xFFFFU, packed & 0xFFFFU);
}

std::uint64_t hash_pixels(std::span<const std::byte> pixels) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto value : pixels) {
        hash ^= static_cast<std::uint8_t>(value);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::vector<std::byte> read_binary_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("failed to open shader: " + path.string());
    const auto size = stream.tellg();
    if (size <= 0) throw std::runtime_error("shader is empty: " + path.string());
    stream.seekg(0);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw std::runtime_error("failed to read shader: " + path.string());
    return bytes;
}

std::filesystem::path executable_directory() {
    std::wstring path(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0) throw std::runtime_error("GetModuleFileNameW failed");
    path.resize(length);
    return std::filesystem::path(path).parent_path();
}

} // namespace

Dx12Buffer::Dx12Buffer(ID3D12Device* device, const rhi::BufferDesc& description, std::span<const std::byte> initial_data)
    : size_bytes_(description.size_bytes), cpu_visible_(description.cpu_visible) {
    mark_updated();
    METROPLEX_ASSERT(device != nullptr);
    METROPLEX_ASSERT(size_bytes_ > 0);
    if (device == nullptr || size_bytes_ == 0) throw std::invalid_argument("DX12 buffer requires a device and non-zero size");
    if (!description.cpu_visible && !initial_data.empty()) throw std::invalid_argument("initial data requires a CPU-visible upload buffer");
    if (initial_data.size_bytes() > size_bytes_) throw std::invalid_argument("initial data exceeds buffer size");

    D3D12_HEAP_PROPERTIES heap_properties{};
    heap_properties.Type = description.cpu_visible ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC resource_description{};
    resource_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource_description.Width = size_bytes_;
    resource_description.Height = 1;
    resource_description.DepthOrArraySize = 1;
    resource_description.MipLevels = 1;
    resource_description.SampleDesc.Count = 1;
    resource_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto initial_state = description.cpu_visible ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    Dx12Renderer::throw_if_failed(device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &resource_description, initial_state, nullptr, IID_PPV_ARGS(&resource_)), "CreateCommittedResource(buffer)");

    if (!initial_data.empty()) {
        void* mapped = nullptr;
        D3D12_RANGE read_range{0, 0};
        Dx12Renderer::throw_if_failed(resource_->Map(0, &read_range, &mapped), "Map(buffer)");
        std::memcpy(mapped, initial_data.data(), initial_data.size_bytes());
        resource_->Unmap(0, nullptr);
    }
}

D3D12_VERTEX_BUFFER_VIEW Dx12Buffer::vertex_buffer_view(std::uint32_t stride_bytes) const noexcept {
    D3D12_VERTEX_BUFFER_VIEW view{};
    view.BufferLocation = resource_->GetGPUVirtualAddress();
    view.SizeInBytes = static_cast<UINT>(size_bytes_);
    view.StrideInBytes = stride_bytes;
    return view;
}

D3D12_INDEX_BUFFER_VIEW Dx12Buffer::index_buffer_view() const noexcept {
    D3D12_INDEX_BUFFER_VIEW view{};
    view.BufferLocation = resource_->GetGPUVirtualAddress();
    view.SizeInBytes = static_cast<UINT>(size_bytes_);
    view.Format = DXGI_FORMAT_R32_UINT;
    return view;
}

void Dx12Buffer::mark_updated() {
    static std::atomic<std::uint64_t> next{1};
    revision_ = next.fetch_add(1, std::memory_order_relaxed);
}

void Dx12Buffer::update(std::span<const std::byte> data) {
    mark_updated();
    if (!cpu_visible_) throw std::logic_error("DEFAULT heap buffer cannot be mapped");
    if (data.size_bytes() > size_bytes_) throw std::invalid_argument("buffer update exceeds allocation");
    void* mapped = nullptr;
    D3D12_RANGE read_range{0, 0};
    Dx12Renderer::throw_if_failed(resource_->Map(0, &read_range, &mapped), "Map(buffer update)");
    std::memcpy(mapped, data.data(), data.size_bytes());
    resource_->Unmap(0, nullptr);
}

Dx12Renderer::~Dx12Renderer() { shutdown(); }

void Dx12Renderer::throw_if_failed(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::format("{} failed (HRESULT 0x{:08X})", operation, static_cast<unsigned long>(result)));
    }
}

void Dx12Renderer::throw_if_device_failed(HRESULT result, const char* operation) const {
    if (SUCCEEDED(result)) return;
    const HRESULT removed_reason = device_ ? device_->GetDeviceRemovedReason() : S_OK;
    throw std::runtime_error(std::format(
        "{} failed (HRESULT 0x{:08X}, adapter '{}', device-removed reason 0x{:08X})",
        operation, static_cast<unsigned long>(result), adapter_name_,
        static_cast<unsigned long>(removed_reason)));
}

void Dx12Renderer::wait_for_gpu_fence(const char* operation) const {
    const DWORD result = WaitForSingleObject(fence_event_, 10'000U);
    if (result == WAIT_OBJECT_0) return;
    const HRESULT removed_reason = device_ ? device_->GetDeviceRemovedReason() : S_OK;
    throw std::runtime_error(std::format(
        "{} did not complete within 10 seconds (wait {}, adapter '{}', device-removed reason 0x{:08X})",
        operation, static_cast<unsigned long>(result), adapter_name_,
        static_cast<unsigned long>(removed_reason)));
}

void Dx12Renderer::initialize(HWND window, std::uint32_t width, std::uint32_t height) {
    METROPLEX_ASSERT(window != nullptr);
    METROPLEX_ASSERT(width > 0 && height > 0);
    if (initialized_) return;
    window_ = window;
    extent_ = {width, height};
    create_device();
    create_swapchain(window, width, height);
    create_render_targets();
    create_depth_buffer();
    create_shadow_resources();
    create_post_process_resources();
    create_graphics_pipeline();
    create_terrain_pipeline();
    create_building_pipeline();
    create_post_process_pipeline();
    create_ui_pipeline();
    create_building_mesh(BuildingAssetCatalog::make_procedural_generalized());
    create_road_textures();
    create_building_textures();
    initialized_ = true;
    core::log(core::LogLevel::Info, "DirectX 12 device, swapchain, render targets, and synchronization initialized");
}

std::uint64_t Dx12Renderer::local_video_memory_usage() const noexcept {
    if (!device_ || !factory_) return 0;
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (FAILED(factory_->EnumAdapterByLuid(device_->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return 0;
    return info.CurrentUsage;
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
        core::log(core::LogLevel::Warning,
            "DirectX 12 debug layer is enabled; this can make the game several times slower than a Release build");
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
    DXGI_ADAPTER_DESC1 selected_description{};
    throw_if_failed(adapter->GetDesc1(&selected_description), "GetDesc1(selected adapter)");
    adapter_name_ = utf8_from_wide(selected_description.Description);
    adapter_vendor_id_ = selected_description.VendorId;
    adapter_device_id_ = selected_description.DeviceId;
    adapter_dedicated_video_memory_ = selected_description.DedicatedVideoMemory;
    LARGE_INTEGER driver_version{};
    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver_version))) {
        adapter_driver_version_ = format_driver_version(static_cast<std::uint64_t>(driver_version.QuadPart));
    } else {
        adapter_driver_version_ = "unknown";
    }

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
    throw_if_failed(command_queue_->GetTimestampFrequency(&timestamp_frequency_), "GetTimestampFrequency");
    D3D12_QUERY_HEAP_DESC timestamp_heap{};
    timestamp_heap.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timestamp_heap.Count = frame_count * timestamps_per_frame;
    throw_if_failed(device_->CreateQueryHeap(&timestamp_heap, IID_PPV_ARGS(&timestamp_query_heap_)), "CreateQueryHeap(timestamp)");
    D3D12_HEAP_PROPERTIES readback_heap{};
    readback_heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC readback_desc{};
    readback_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    readback_desc.Width = sizeof(std::uint64_t) * frame_count * timestamps_per_frame;
    readback_desc.Height = 1;
    readback_desc.DepthOrArraySize = 1;
    readback_desc.MipLevels = 1;
    readback_desc.SampleDesc.Count = 1;
    readback_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    throw_if_failed(device_->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE, &readback_desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&timestamp_readback_)), "CreateCommittedResource(timestamp readback)");
    rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
}

void Dx12Renderer::create_swapchain(HWND window, std::uint32_t width, std::uint32_t height) {
    BOOL allow_tearing = FALSE;
    if (FAILED(factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing)))) {
        allow_tearing = FALSE;
    }
    tearing_supported_ = allow_tearing == TRUE;
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = width;
    description.Height = height;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferCount = frame_count;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.SampleDesc.Count = 1;
    description.Flags = tearing_supported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0U;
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

void Dx12Renderer::create_depth_buffer() {
    D3D12_DESCRIPTOR_HEAP_DESC heap_description{};
    heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    heap_description.NumDescriptors = 2;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_description, IID_PPV_ARGS(&dsv_heap_)), "CreateDescriptorHeap(DSV)");
    dsv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    D3D12_HEAP_PROPERTIES heap_properties{};
    heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC resource_description{};
    resource_description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resource_description.Width = extent_.width;
    resource_description.Height = extent_.height;
    resource_description.DepthOrArraySize = 1;
    resource_description.MipLevels = 1;
    resource_description.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
    resource_description.SampleDesc.Count = 1;
    resource_description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resource_description.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear_value{};
    clear_value.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    clear_value.DepthStencil.Depth = 1.0F;
    clear_value.DepthStencil.Stencil = 0;
    throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &resource_description,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear_value, IID_PPV_ARGS(&depth_buffer_)), "CreateCommittedResource(depth)");
    D3D12_DEPTH_STENCIL_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    view.Flags = D3D12_DSV_FLAG_NONE;
    device_->CreateDepthStencilView(depth_buffer_.Get(), &view, dsv_heap_->GetCPUDescriptorHandleForHeapStart());
    view.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL;
    auto read_only = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    read_only.ptr += dsv_descriptor_size_;
    device_->CreateDepthStencilView(depth_buffer_.Get(), &view, read_only);
}

void Dx12Renderer::create_shadow_resources() {
    shadow_cache_key_.clear();
    D3D12_DESCRIPTOR_HEAP_DESC dsv_heap_description{};
    dsv_heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsv_heap_description.NumDescriptors = 1U;
    throw_if_failed(device_->CreateDescriptorHeap(&dsv_heap_description,
        IID_PPV_ARGS(&shadow_dsv_heap_)), "CreateDescriptorHeap(shadow DSV)");

    D3D12_HEAP_PROPERTIES heap_properties{};
    heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    description.Width = shadow_map_size_;
    description.Height = shadow_map_size_;
    description.DepthOrArraySize = 1U;
    description.MipLevels = 1U;
    description.Format = DXGI_FORMAT_R32_TYPELESS;
    description.SampleDesc.Count = 1U;
    description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    description.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear_value{};
    clear_value.Format = DXGI_FORMAT_D32_FLOAT;
    clear_value.DepthStencil.Depth = 1.0F;
    throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE,
        &description, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear_value,
        IID_PPV_ARGS(&shadow_map_)), "CreateCommittedResource(directional shadow map)");
    D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device_->CreateDepthStencilView(shadow_map_.Get(), &dsv,
        shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart());
}

void Dx12Renderer::create_post_process_resources() {
    D3D12_DESCRIPTOR_HEAP_DESC rtv_heap_description{};
    rtv_heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtv_heap_description.NumDescriptors = 9U;
    throw_if_failed(device_->CreateDescriptorHeap(&rtv_heap_description,
        IID_PPV_ARGS(&post_process_rtv_heap_)), "CreateDescriptorHeap(post-process RTV)");
    post_process_rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC srv_heap_description{};
    srv_heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srv_heap_description.NumDescriptors = 10U;
    srv_heap_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    for (auto& heap : post_process_srv_heaps_) {
        throw_if_failed(device_->CreateDescriptorHeap(&srv_heap_description,
            IID_PPV_ARGS(&heap)), "CreateDescriptorHeap(post-process SRV)");
    }
    post_process_srv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_HEAP_PROPERTIES heap_properties{};
    heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    const auto create_target = [&](DXGI_FORMAT format, std::uint32_t width,
        std::uint32_t height, const float clear[4], ComPtr<ID3D12Resource>& target,
        const char* operation) {
        D3D12_RESOURCE_DESC description{};
        description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        description.Width = width;
        description.Height = height;
        description.DepthOrArraySize = 1U;
        description.MipLevels = 1U;
        description.Format = format;
        description.SampleDesc.Count = 1U;
        description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        description.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear_value{};
        clear_value.Format = format;
        std::copy_n(clear, 4U, clear_value.Color);
        throw_if_failed(device_->CreateCommittedResource(&heap_properties,
            D3D12_HEAP_FLAG_NONE, &description,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear_value,
            IID_PPV_ARGS(&target)), operation);
    };
    constexpr float scene_clear[]{0.035F, 0.055F, 0.10F, 1.0F};
    constexpr float ao_clear[]{1.0F, 1.0F, 1.0F, 1.0F};
    create_target(scene_color_format, extent_.width, extent_.height, scene_clear,
        hdr_scene_target_, "CreateCommittedResource(HDR scene target)");
    create_target(scene_color_format, extent_.width, extent_.height, scene_clear,
        water_scene_copy_, "CreateCommittedResource(water opaque scene copy)");
    const auto ao_width = std::max(1U, (extent_.width + 1U) / 2U);
    const auto ao_height = std::max(1U, (extent_.height + 1U) / 2U);
    create_target(ssao_format, ao_width, ao_height, ao_clear, ssao_target_,
        "CreateCommittedResource(half-resolution SSAO target)");
    for (auto& target : temporal_targets_) {
        create_target(scene_color_format, extent_.width, extent_.height, scene_clear,
            target, "CreateCommittedResource(temporal scene target)");
    }
    const auto bloom_half_width = std::max(1U, (extent_.width + 1U) / 2U);
    const auto bloom_half_height = std::max(1U, (extent_.height + 1U) / 2U);
    const auto bloom_quarter_width = std::max(1U, (extent_.width + 3U) / 4U);
    const auto bloom_quarter_height = std::max(1U, (extent_.height + 3U) / 4U);
    constexpr float bloom_clear[]{0.0F, 0.0F, 0.0F, 1.0F};
    create_target(scene_color_format, bloom_half_width, bloom_half_height, bloom_clear,
        bloom_half_target_, "CreateCommittedResource(half-resolution bloom target)");
    create_target(scene_color_format, bloom_quarter_width, bloom_quarter_height, bloom_clear,
        bloom_quarter_target_, "CreateCommittedResource(quarter-resolution bloom target)");
    create_target(scene_color_format, extent_.width, extent_.height, bloom_clear,
        photo_prepared_target_, "CreateCommittedResource(photo lit scene and signed CoC)");
    create_target(scene_color_format, bloom_half_width, bloom_half_height, bloom_clear,
        photo_far_target_, "CreateCommittedResource(photo far layer)");
    create_target(scene_color_format, bloom_half_width, bloom_half_height, bloom_clear,
        photo_near_target_, "CreateCommittedResource(photo near coverage layer)");

    auto rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(hdr_scene_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(ssao_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(temporal_targets_[0].Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(temporal_targets_[1].Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(bloom_half_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(bloom_quarter_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(photo_prepared_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(photo_far_target_.Get(), nullptr, rtv);
    rtv.ptr += post_process_rtv_descriptor_size_;
    device_->CreateRenderTargetView(photo_near_target_.Get(), nullptr, rtv);

    const auto write_srv = [&](ID3D12Resource* resource, DXGI_FORMAT format,
        D3D12_CPU_DESCRIPTOR_HANDLE& descriptor) {
        D3D12_SHADER_RESOURCE_VIEW_DESC description{};
        description.Format = format;
        description.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        description.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        description.Texture2D.MipLevels = 1U;
        device_->CreateShaderResourceView(resource, &description, descriptor);
        descriptor.ptr += post_process_srv_descriptor_size_;
    };
    for (std::size_t current = 0U; current < 2U; ++current) {
        auto srv = post_process_srv_heaps_[current]->GetCPUDescriptorHandleForHeapStart();
        write_srv(hdr_scene_target_.Get(), scene_color_format, srv);
        write_srv(depth_buffer_.Get(), DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, srv);
        write_srv(ssao_target_.Get(), ssao_format, srv);
        write_srv(temporal_targets_[1U - current].Get(), scene_color_format, srv);
        write_srv(temporal_targets_[current].Get(), scene_color_format, srv);
        write_srv(bloom_half_target_.Get(), scene_color_format, srv);
        write_srv(bloom_quarter_target_.Get(), scene_color_format, srv);
        write_srv(photo_prepared_target_.Get(), scene_color_format, srv);
        write_srv(photo_far_target_.Get(), scene_color_format, srv);
        write_srv(photo_near_target_.Get(), scene_color_format, srv);
    }
    temporal_history_valid_ = false;
    write_scene_sampling_descriptors();
}

void Dx12Renderer::create_post_process_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "post_process_vs.cso");
    const auto ssao_shader = read_binary_file(shader_directory / "ssao_ps.cso");
    const auto temporal_shader = read_binary_file(shader_directory / "temporal_ps.cso");
    const auto bloom_extract_shader = read_binary_file(shader_directory / "bloom_extract_ps.cso");
    const auto bloom_downsample_shader = read_binary_file(shader_directory / "bloom_downsample_ps.cso");
    const auto tone_map_shader = read_binary_file(shader_directory / "tone_map_ps.cso");
    const auto photo_prepare_shader = read_binary_file(shader_directory / "photo_prepare_ps.cso");
    const auto photo_bokeh_shader = read_binary_file(shader_directory / "photo_bokeh_ps.cso");

    D3D12_DESCRIPTOR_RANGE texture_range{};
    texture_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_range.NumDescriptors = 10U;
    texture_range.BaseShaderRegister = 0U;
    texture_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1U;
    parameters[0].DescriptorTable.pDescriptorRanges = &texture_range;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    // A frame-local CBV leaves room for lens controls without exceeding the
    // 64 DWORD root signature limit. Each swapchain slot is fence-protected.
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].Descriptor.ShaderRegister = 0U;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MinLOD = 0.0F;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC root_description{};
    root_description.NumParameters = static_cast<UINT>(std::size(parameters));
    root_description.pParameters = parameters;
    root_description.NumStaticSamplers = 1U;
    root_description.pStaticSamplers = &sampler;
    ComPtr<ID3DBlob> serialized_root;
    ComPtr<ID3DBlob> root_errors;
    throw_if_failed(D3D12SerializeRootSignature(&root_description,
        D3D_ROOT_SIGNATURE_VERSION_1, &serialized_root, &root_errors),
        "D3D12SerializeRootSignature(post-process)");
    throw_if_failed(device_->CreateRootSignature(0U, serialized_root->GetBufferPointer(),
        serialized_root->GetBufferSize(), IID_PPV_ARGS(&post_process_root_signature_)),
        "CreateRootSignature(post-process)");

    D3D12_GRAPHICS_PIPELINE_STATE_DESC description{};
    description.pRootSignature = post_process_root_signature_.Get();
    description.VS = {vertex_shader.data(), vertex_shader.size()};
    description.PS = {ssao_shader.data(), ssao_shader.size()};
    description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    description.RasterizerState.DepthClipEnable = TRUE;
    description.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    description.SampleMask = UINT_MAX;
    description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    description.NumRenderTargets = 1U;
    description.RTVFormats[0] = ssao_format;
    description.SampleDesc.Count = 1U;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&ssao_pipeline_state_)), "CreateGraphicsPipelineState(SSAO)");
    description.PS = {temporal_shader.data(), temporal_shader.size()};
    description.RTVFormats[0] = scene_color_format;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&temporal_pipeline_state_)), "CreateGraphicsPipelineState(temporal resolve)");
    description.PS = {bloom_extract_shader.data(), bloom_extract_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&bloom_extract_pipeline_state_)), "CreateGraphicsPipelineState(bloom extract)");
    description.PS = {bloom_downsample_shader.data(), bloom_downsample_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&bloom_downsample_pipeline_state_)), "CreateGraphicsPipelineState(bloom downsample)");
    description.PS = {photo_prepare_shader.data(), photo_prepare_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&photo_prepare_pipeline_state_)), "CreateGraphicsPipelineState(photo prepare)");
    description.PS = {photo_bokeh_shader.data(), photo_bokeh_shader.size()};
    description.NumRenderTargets = 2U;
    description.RTVFormats[1] = scene_color_format;
    description.BlendState.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&photo_bokeh_pipeline_state_)), "CreateGraphicsPipelineState(photo bokeh layers)");
    description.NumRenderTargets = 1U;
    description.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
    description.PS = {tone_map_shader.data(), tone_map_shader.size()};
    description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description,
        IID_PPV_ARGS(&tone_map_pipeline_state_)), "CreateGraphicsPipelineState(tone map)");
    core::log(core::LogLevel::Info,
        "DirectX 12 HDR, TAA, multiscale bloom, half-resolution SSAO, and tone-map pipelines initialized");
}

std::unique_ptr<rhi::Buffer> Dx12Renderer::create_buffer(const rhi::BufferDesc& description, std::span<const std::byte> initial_data) {
    const auto started = std::chrono::steady_clock::now();
    ++frame_metrics_.resource_creations;
    switch (resource_category_) {
    case ResourceCategory::Terrain: ++frame_metrics_.resource_creations_terrain; break;
    case ResourceCategory::Water: ++frame_metrics_.resource_creations_water; break;
    case ResourceCategory::Staging: ++frame_metrics_.resource_creations_staging; break;
    case ResourceCategory::Ui: ++frame_metrics_.resource_creations_ui; break;
    case ResourceCategory::Screenshot: ++frame_metrics_.resource_creations_screenshot; break;
    case ResourceCategory::Other: ++frame_metrics_.resource_creations_other; break;
    }
    auto result = std::make_unique<Dx12Buffer>(device_.Get(), description, initial_data);
    frame_metrics_.resource_creation_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return result;
}

void Dx12Renderer::create_graphics_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "basic_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "basic_ps.cso");
    const auto foliage_depth_shader = read_binary_file(shader_directory / "foliage_depth_ps.cso");

    D3D12_ROOT_PARAMETER camera_parameter{};
    camera_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    camera_parameter.Constants.ShaderRegister = 0;
    camera_parameter.Constants.RegisterSpace = 0;
    camera_parameter.Constants.Num32BitValues = 20;
    camera_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE texture_range{}; texture_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; texture_range.NumDescriptors = 4; texture_range.BaseShaderRegister = 0; texture_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[5]{}; parameters[0] = camera_parameter;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; parameters[1].DescriptorTable.NumDescriptorRanges = 1; parameters[1].DescriptorTable.pDescriptorRanges = &texture_range; parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[2].Constants.ShaderRegister = 1; parameters[2].Constants.Num32BitValues = 1; parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[3].Constants.ShaderRegister = 2; parameters[3].Constants.Num32BitValues = 10; parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[4].Constants.ShaderRegister = 3; parameters[4].Constants.Num32BitValues = 32; parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC sampler{}; sampler.Filter = D3D12_FILTER_ANISOTROPIC; sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS; sampler.MaxAnisotropy = 8; sampler.MinLOD = 0.0F; sampler.MaxLOD = D3D12_FLOAT32_MAX; sampler.ShaderRegister = 0; sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC shadow_sampler{};
    shadow_sampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    shadow_sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadow_sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadow_sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadow_sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    shadow_sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    shadow_sampler.MinLOD = 0.0F;
    shadow_sampler.MaxLOD = D3D12_FLOAT32_MAX;
    shadow_sampler.ShaderRegister = 1U;
    shadow_sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_STATIC_SAMPLER_DESC samplers[]{sampler, shadow_sampler};
    D3D12_ROOT_SIGNATURE_DESC root_description{};
    root_description.NumParameters = static_cast<UINT>(std::size(parameters));
    root_description.pParameters = parameters;
    root_description.NumStaticSamplers = static_cast<UINT>(std::size(samplers)); root_description.pStaticSamplers = samplers;
    root_description.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> serialized_root;
    ComPtr<ID3DBlob> root_errors;
    throw_if_failed(D3D12SerializeRootSignature(&root_description, D3D_ROOT_SIGNATURE_VERSION_1, &serialized_root, &root_errors), "D3D12SerializeRootSignature");
    throw_if_failed(device_->CreateRootSignature(0, serialized_root->GetBufferPointer(), serialized_root->GetBufferSize(), IID_PPV_ARGS(&root_signature_)), "CreateRootSignature");

    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ROAD_PROFILE", 0, DXGI_FORMAT_R32_UINT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ROAD_FLAGS", 0, DXGI_FORMAT_R32_UINT, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ASSET_MATERIAL", 0, DXGI_FORMAT_R32_UINT, 0, 44, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TRAFFIC", 0, DXGI_FORMAT_R8_UINT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline_description{};
    pipeline_description.InputLayout = {input_elements, static_cast<UINT>(std::size(input_elements))};
    pipeline_description.pRootSignature = root_signature_.Get();
    pipeline_description.VS = {vertex_shader.data(), vertex_shader.size()};
    pipeline_description.PS = {pixel_shader.data(), pixel_shader.size()};
    pipeline_description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline_description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline_description.RasterizerState.FrontCounterClockwise = FALSE;
    pipeline_description.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    pipeline_description.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    pipeline_description.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    pipeline_description.RasterizerState.DepthClipEnable = TRUE;
    pipeline_description.RasterizerState.MultisampleEnable = FALSE;
    pipeline_description.RasterizerState.AntialiasedLineEnable = FALSE;
    pipeline_description.RasterizerState.ForcedSampleCount = 0;
    pipeline_description.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
    pipeline_description.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline_description.DepthStencilState.DepthEnable = TRUE;
    pipeline_description.DepthStencilState.StencilEnable = FALSE;
    pipeline_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pipeline_description.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pipeline_description.SampleMask = UINT_MAX;
    pipeline_description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline_description.NumRenderTargets = 1;
    pipeline_description.RTVFormats[0] = scene_color_format;
    pipeline_description.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    pipeline_description.SampleDesc.Count = 1;
    auto shadow_description = pipeline_description;
    shadow_description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    shadow_description.PS = {foliage_depth_shader.data(),foliage_depth_shader.size()};
    shadow_description.NumRenderTargets = 0U;
    shadow_description.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
    // Road pages also contain narrow signal poles, mast arms and lamp heads.
    // The previous terrain-sized bias erased those thin casters from the map.
    shadow_description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    shadow_description.RasterizerState.DepthBias = 550;
    shadow_description.RasterizerState.DepthBiasClamp = 0.004F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 1.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&road_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(road shadow)");
    throw_if_failed(device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&pipeline_state_)), "CreateGraphicsPipelineState");
    auto water_description = pipeline_description;
    water_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    auto& water_blend = water_description.BlendState.RenderTarget[0];
    water_blend.BlendEnable = TRUE;
    water_blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    water_blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    water_blend.BlendOp = D3D12_BLEND_OP_ADD;
    water_blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    // Water supplies its own SSR and must clear the opaque reflection guide.
    water_blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    water_blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &water_description, IID_PPV_ARGS(&water_pipeline_state_)),
        "CreateGraphicsPipelineState(water reflection)");
    // Road geometry is already separated from terrain by the height contract.
    // This buffer also holds poles and wires. Slope bias displaced their depth
    // far from their visible surface, corrupting reconstructed local lighting.
    // The geometry height contract supplies separation from the terrain.
    pipeline_description.RasterizerState.DepthBias = 0;
    pipeline_description.RasterizerState.DepthBiasClamp = 0.0F;
    pipeline_description.RasterizerState.SlopeScaledDepthBias = 0.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&road_pipeline_state_)),
        "CreateGraphicsPipelineState(road height contract)");
    pipeline_description.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    pipeline_description.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    pipeline_description.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    auto& preview_blend = pipeline_description.BlendState.RenderTarget[0];
    preview_blend.BlendEnable = TRUE;
    preview_blend.LogicOpEnable = FALSE;
    preview_blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    preview_blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    preview_blend.BlendOp = D3D12_BLEND_OP_ADD;
    preview_blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    preview_blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    preview_blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    preview_blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&preview_pipeline_state_)),
        "CreateGraphicsPipelineState(alpha preview)");
    // The far overview packs roads, rail, density cells, and hubs into one
    // low-draw mesh. Let all semantic layers test against terrain without
    // writing depth into each other; otherwise near-coplanar crossings turn
    // into striped wedges at Metropolitan precision. Alpha remains enabled so
    // national city-light quads can have soft edges; existing overview roads,
    // structures and stations all carry alpha 1 and remain opaque.
    pipeline_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&overview_overlay_pipeline_state_)),
        "CreateGraphicsPipelineState(overview overlay)");
    core::log(core::LogLevel::Info, "DirectX 12 indexed road pipeline initialized");
}

void Dx12Renderer::create_terrain_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "terrain_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "terrain_ps.cso");
    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TRAFFIC", 0, DXGI_FORMAT_R8_UINT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline_description{};
    pipeline_description.InputLayout = {input_elements, static_cast<UINT>(std::size(input_elements))};
    pipeline_description.pRootSignature = root_signature_.Get();
    pipeline_description.VS = {vertex_shader.data(), vertex_shader.size()};
    pipeline_description.PS = {pixel_shader.data(), pixel_shader.size()};
    pipeline_description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    // Terrain is a one-sided surface. Rendering both winding directions makes
    // the underside of the finite world visible while orbiting or streaming.
    pipeline_description.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    pipeline_description.RasterizerState.FrontCounterClockwise = FALSE;
    pipeline_description.RasterizerState.DepthClipEnable = TRUE;
    auto& terrain_blend = pipeline_description.BlendState.RenderTarget[0];
    terrain_blend.BlendEnable = TRUE;
    terrain_blend.LogicOpEnable = FALSE;
    terrain_blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    terrain_blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    terrain_blend.BlendOp = D3D12_BLEND_OP_ADD;
    terrain_blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    terrain_blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    terrain_blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    terrain_blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    terrain_blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline_description.DepthStencilState.DepthEnable = TRUE;
    pipeline_description.DepthStencilState.StencilEnable = FALSE;
    pipeline_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pipeline_description.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pipeline_description.SampleMask = UINT_MAX;
    pipeline_description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline_description.NumRenderTargets = 1;
    pipeline_description.RTVFormats[0] = scene_color_format;
    pipeline_description.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    pipeline_description.SampleDesc.Count = 1;
    auto shadow_description = pipeline_description;
    shadow_description.PS = {};
    shadow_description.NumRenderTargets = 0U;
    shadow_description.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
    shadow_description.BlendState = {};
    shadow_description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    shadow_description.RasterizerState.DepthBias = 1800;
    shadow_description.RasterizerState.DepthBiasClamp = 0.015F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 2.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&terrain_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain shadow)");
    throw_if_failed(device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&terrain_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain)");
    // Detail marks coverage in stencil. Overview then fills only unclaimed
    // pixels, with real depth. Previously its colour sat on the safety plane's
    // depth, making AO/fog expose a large rectangle around resident terrain.
    auto& stencil = pipeline_description.DepthStencilState;
    stencil.StencilEnable = TRUE;
    stencil.StencilReadMask = 1U;
    stencil.StencilWriteMask = 1U;
    stencil.FrontFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
        D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS};
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&terrain_detail_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain detail coverage)");
    stencil.StencilWriteMask = 0U;
    stencil.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    stencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_NOT_EQUAL;
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&terrain_overview_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain overview)");
    core::log(core::LogLevel::Info, "DirectX 12 terrain material pipeline initialized");
}

void Dx12Renderer::create_building_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "building_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "building_ps.cso");
    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"SURFACE", 0, DXGI_FORMAT_R32_UINT, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"INSTANCE_POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_ROTATION", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 12, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_SIZE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 20, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_ASSET", 0, DXGI_FORMAT_R32_UINT, 1, 32, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_FLAGS", 0, DXGI_FORMAT_R32_UINT, 1, 36, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_FOUNDATION", 0, DXGI_FORMAT_R32_FLOAT, 1, 40, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC description{};
    description.InputLayout = {input_elements, static_cast<UINT>(std::size(input_elements))};
    description.pRootSignature = root_signature_.Get();
    description.VS = {vertex_shader.data(), vertex_shader.size()};
    description.PS = {pixel_shader.data(), pixel_shader.size()};
    description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    description.RasterizerState.FrontCounterClockwise = FALSE;
    description.RasterizerState.DepthClipEnable = TRUE;
    description.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    description.DepthStencilState.DepthEnable = TRUE;
    description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    description.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    description.SampleMask = UINT_MAX;
    description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    description.NumRenderTargets = 1;
    description.RTVFormats[0] = scene_color_format;
    description.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    description.SampleDesc.Count = 1;
    auto shadow_description = description;
    shadow_description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    shadow_description.PS = {};
    shadow_description.NumRenderTargets = 0U;
    shadow_description.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
    shadow_description.RasterizerState.DepthBias = 1800;
    shadow_description.RasterizerState.DepthBiasClamp = 0.015F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 2.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&building_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(building shadow)");
    const auto pipeline_result = device_->CreateGraphicsPipelineState(&description, IID_PPV_ARGS(&building_pipeline_state_));
#if defined(_DEBUG)
    if (FAILED(pipeline_result)) {
        ComPtr<ID3D12InfoQueue> info_queue; if (SUCCEEDED(device_.As(&info_queue))) {
            const auto count = info_queue->GetNumStoredMessages();
            for (UINT64 index = 0; index < count; ++index) { SIZE_T length = 0; info_queue->GetMessage(index, nullptr, &length); std::vector<std::byte> storage(length); auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data()); if (SUCCEEDED(info_queue->GetMessage(index, message, &length))) core::log(core::LogLevel::Error, message->pDescription); }
        }
    }
#endif
    throw_if_failed(pipeline_result, "CreateGraphicsPipelineState(buildings)");
}

void Dx12Renderer::create_ui_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "ui_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "ui_ps.cso");

    D3D12_DESCRIPTOR_RANGE texture_range{};
    texture_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_range.NumDescriptors = 2U;
    texture_range.BaseShaderRegister = 0U;
    texture_range.RegisterSpace = 0U;
    texture_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER texture_parameter{};
    texture_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    texture_parameter.DescriptorTable.NumDescriptorRanges = 1U;
    texture_parameter.DescriptorTable.pDescriptorRanges = &texture_range;
    texture_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1U;
    sampler.MinLOD = 0.0F;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = 0U;
    sampler.RegisterSpace = 0U;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root_description{};
    root_description.NumParameters = 1U;
    root_description.pParameters = &texture_parameter;
    root_description.NumStaticSamplers = 1U;
    root_description.pStaticSamplers = &sampler;
    root_description.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> serialized_root;
    ComPtr<ID3DBlob> root_errors;
    throw_if_failed(D3D12SerializeRootSignature(&root_description, D3D_ROOT_SIGNATURE_VERSION_1,
        &serialized_root, &root_errors), "D3D12SerializeRootSignature(UI)");
    throw_if_failed(device_->CreateRootSignature(0U, serialized_root->GetBufferPointer(),
        serialized_root->GetBufferSize(), IID_PPV_ARGS(&ui_root_signature_)), "CreateRootSignature(UI)");

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 2U;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&ui_texture_heap_)),
        "CreateDescriptorHeap(UI textures)");
    ui_srv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto descriptor = ui_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC null_font{};
    null_font.Format = DXGI_FORMAT_R8_UNORM;
    null_font.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    null_font.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    null_font.Texture2D.MipLevels = 1U;
    device_->CreateShaderResourceView(nullptr, &null_font, descriptor);
    descriptor.ptr += ui_srv_descriptor_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC null_icons{};
    null_icons.Format = DXGI_FORMAT_R8_UNORM;
    null_icons.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    null_icons.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    null_icons.Texture2DArray.MipLevels = 1U;
    null_icons.Texture2DArray.ArraySize = 1U;
    device_->CreateShaderResourceView(nullptr, &null_icons, descriptor);

    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXMODE", 0, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXLAYER", 0, DXGI_FORMAT_R32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC description{};
    description.InputLayout = {input_elements, static_cast<UINT>(std::size(input_elements))};
    description.pRootSignature = ui_root_signature_.Get();
    description.VS = {vertex_shader.data(), vertex_shader.size()};
    description.PS = {pixel_shader.data(), pixel_shader.size()};
    description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    description.RasterizerState.DepthClipEnable = TRUE;
    auto& blend = description.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    description.DepthStencilState.DepthEnable = FALSE;
    description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    description.DepthStencilState.StencilEnable = FALSE;
    description.SampleMask = UINT_MAX;
    description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    description.NumRenderTargets = 1;
    description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    description.SampleDesc.Count = 1;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description, IID_PPV_ARGS(&ui_pipeline_state_)),
        "CreateGraphicsPipelineState(UI)");
    core::log(core::LogLevel::Info, "DirectX 12 alpha-blended screen-space UI pipeline initialized");
}

void Dx12Renderer::create_building_mesh(const BuildingAssetCatalog& assets) {
    FallbackBuildingMeshAtlas mesh;
    std::string error;
    if (!build_fallback_building_mesh_atlas(assets, mesh, &error))
        throw std::runtime_error("could not build fallback building mesh atlas: " + error);
    const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.vertices.data()),
        mesh.vertices.size() * sizeof(BuildingVertex));
    const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.indices.data()),
        mesh.indices.size() * sizeof(std::uint32_t));
    auto vertices = create_buffer({vertex_bytes.size_bytes(), true}, vertex_bytes);
    auto indices = create_buffer({index_bytes.size_bytes(), true}, index_bytes);
    building_vertex_buffer_.reset(static_cast<Dx12Buffer*>(vertices.release()));
    building_index_buffer_.reset(static_cast<Dx12Buffer*>(indices.release()));
    building_mesh_prototypes_ = std::move(mesh.prototypes);
    building_mesh_catalog_hash_ = assets.state_hash();
}

void Dx12Renderer::create_building_textures() {
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "CoCreateInstance(WIC)");
    // Building photography and the curated facade set carry readable panel,
    // tile and window structure above 256 px.  Keeping one 512 px array slice
    // is still modest for the Demo 1 catalog, while avoiding the smeared
    // close-up surfaces that made otherwise improved geometry look temporary.
    constexpr std::uint32_t width = 512U, height = 512U, bytes_per_pixel = 4U;
    constexpr std::uint32_t mip_levels = 10U;
    const auto fallback = [=] {
        std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        for (std::uint32_t y = 0; y < height; ++y) for (std::uint32_t x = 0; x < width; ++x) {
            const bool magenta = ((x / 32U) + (y / 32U)) % 2U == 0U; const auto offset = (static_cast<std::size_t>(y) * width + x) * bytes_per_pixel;
            pixels[offset] = std::byte{static_cast<unsigned char>(magenta ? 255U : 24U)}; pixels[offset + 1U] = std::byte{0}; pixels[offset + 2U] = std::byte{static_cast<unsigned char>(magenta ? 255U : 24U)}; pixels[offset + 3U] = std::byte{255};
        } return pixels;
    };
    const auto decode = [&](const std::filesystem::path& path, std::vector<std::byte>& pixels) {
        ComPtr<IWICBitmapDecoder> decoder; if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))) return false;
        ComPtr<IWICBitmapFrameDecode> frame; if (FAILED(decoder->GetFrame(0, &frame))) return false; UINT source_width = 0, source_height = 0;
        if (FAILED(frame->GetSize(&source_width, &source_height)) || source_width == 0U || source_height == 0U) return false;
        IWICBitmapSource* source = frame.Get();
        ComPtr<IWICBitmapScaler> scaler;
        if (source_width != width || source_height != height) {
            if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
                FAILED(scaler->Initialize(source, width, height, WICBitmapInterpolationModeFant))) return false;
            source = scaler.Get();
        }
        ComPtr<IWICFormatConverter> converter; if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
        pixels.resize(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        return SUCCEEDED(converter->CopyPixels(nullptr, width * bytes_per_pixel, static_cast<UINT>(pixels.size()), reinterpret_cast<BYTE*>(pixels.data())));
    };
    const auto make_mip_chain = [=](std::vector<std::byte> base) {
        std::vector<std::vector<std::byte>> chain;
        chain.reserve(mip_levels);
        chain.push_back(std::move(base));
        auto source_width = width;
        auto source_height = height;
        for (std::uint32_t mip = 1U; mip < mip_levels; ++mip) {
            const auto destination_width = std::max(1U, source_width / 2U);
            const auto destination_height = std::max(1U, source_height / 2U);
            std::vector<std::byte> destination(
                static_cast<std::size_t>(destination_width) * destination_height * bytes_per_pixel);
            const auto& source = chain.back();
            for (std::uint32_t y = 0U; y < destination_height; ++y) {
                for (std::uint32_t x = 0U; x < destination_width; ++x) {
                    for (std::uint32_t channel = 0U; channel < bytes_per_pixel; ++channel) {
                        std::array<unsigned, 4> samples{};
                        for (std::uint32_t offset_y = 0U; offset_y < 2U; ++offset_y) {
                            for (std::uint32_t offset_x = 0U; offset_x < 2U; ++offset_x) {
                                const auto source_x = std::min(source_width - 1U, x * 2U + offset_x);
                                const auto source_y = std::min(source_height - 1U, y * 2U + offset_y);
                                const auto source_offset =
                                    (static_cast<std::size_t>(source_y) * source_width + source_x) *
                                        bytes_per_pixel +
                                    channel;
                                samples[offset_y * 2U + offset_x] = std::to_integer<unsigned>(source[source_offset]);
                            }
                        }
                        const auto destination_offset =
                            (static_cast<std::size_t>(y) * destination_width + x) *
                                bytes_per_pixel +
                            channel;
                        destination[destination_offset] =
                            std::byte{colour_mip_average(samples, channel == 3U)};
                    }
                }
            }
            chain.push_back(std::move(destination));
            source_width = destination_width;
            source_height = destination_height;
        }
        return chain;
    };
    std::vector<std::vector<std::vector<std::byte>>> images;
    assets::TextureRegistry registry;
    std::string error;
    const auto manifest = shipping::RuntimePaths::from_process().asset_root / "textures/buildings/textures.manifest";
    if (registry.load_manifest(manifest, &error)) {
        for (const auto& texture : registry.definitions()) {
            if (texture.id == assets::fallback_texture_id) continue; std::vector<std::byte> pixels;
            if (!decode(texture.source_path, pixels)) { pixels = fallback(); core::log(core::LogLevel::Warning, "building texture decode failed; using generated fallback"); }
            images.push_back(make_mip_chain(std::move(pixels)));
        }
    }
    if (images.empty()) { images.push_back(make_mip_chain(fallback())); core::log(core::LogLevel::Warning, "building texture manifest unavailable; using generated fallback"); }
    building_texture_slices_ = static_cast<std::uint32_t>(images.size());
    building_texture_bytes_ = 0U;
    for (const auto& image : images) {
        for (const auto& mip : image) building_texture_bytes_ += mip.size();
    }

    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{}; texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; texture_desc.Width = width; texture_desc.Height = height; texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size()); texture_desc.MipLevels = static_cast<UINT16>(mip_levels); texture_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; texture_desc.SampleDesc.Count = 1; texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&building_texture_array_)), "CreateCommittedResource(building texture array)");
    const auto subresource_count = static_cast<UINT>(images.size() * mip_levels);
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(subresource_count); std::vector<UINT> row_counts(subresource_count); std::vector<UINT64> row_sizes(subresource_count); UINT64 upload_size = 0;
    device_->GetCopyableFootprints(&texture_desc, 0, subresource_count, 0, layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{}; upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD; D3D12_RESOURCE_DESC upload_desc{}; upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; upload_desc.Width = upload_size; upload_desc.Height = 1; upload_desc.DepthOrArraySize = 1; upload_desc.MipLevels = 1; upload_desc.SampleDesc.Count = 1; upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload; throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)), "CreateCommittedResource(building texture upload)");
    std::byte* mapped = nullptr; D3D12_RANGE no_read{0, 0}; throw_if_failed(upload->Map(0, &no_read, reinterpret_cast<void**>(&mapped)), "Map(building texture upload)");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<std::size_t>(slice * mip_levels + mip);
            const auto mip_width = std::max(1U, width >> mip);
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < mip_height; ++row) {
                std::memcpy(
                    mapped + layouts[subresource].Offset +
                        static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * mip_width * bytes_per_pixel,
                    static_cast<std::size_t>(mip_width) * bytes_per_pixel);
            }
        }
    }
    upload->Unmap(0, nullptr);
    throw_if_failed(command_allocators_[0]->Reset(), "Reset texture command allocator"); throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr), "Reset texture command list");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<UINT>(slice * mip_levels + mip);
            D3D12_TEXTURE_COPY_LOCATION destination{}; destination.pResource = building_texture_array_.Get(); destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; destination.SubresourceIndex = subresource; D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload.Get(); source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = layouts[subresource]; command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        }
    }
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource = building_texture_array_.Get(); barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; command_list_->ResourceBarrier(1, &barrier);
    throw_if_failed(command_list_->Close(), "Close texture command list"); ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1, lists); wait_idle();
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{}; heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap_desc.NumDescriptors = 4; heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&building_texture_heap_)), "CreateDescriptorHeap(building textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2DArray.MipLevels = mip_levels; srv.Texture2DArray.ArraySize = building_texture_slices_; device_->CreateShaderResourceView(building_texture_array_.Get(), &srv, building_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = building_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{}; shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; shadow_srv.Texture2D.MipLevels = 1U;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    write_scene_sampling_descriptors();
    factory.Reset(); if (uninitialize_com) CoUninitialize(); core::log(core::LogLevel::Info, "manifest building textures uploaded to a mipmapped shared DX12 texture array");
}

void Dx12Renderer::create_road_textures() {
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "CoCreateInstance(WIC road textures)");
    constexpr std::uint32_t width = 512U;
    constexpr std::uint32_t height = 512U;
    constexpr std::uint32_t bytes_per_pixel = 4U;
    constexpr std::uint32_t mip_levels = 10U;
    const auto fallback = [](std::size_t slice) {
        std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                const auto hash = (x * 1664525U + y * 1013904223U +
                    static_cast<std::uint32_t>(slice) * 2246822519U) ^ (x * y);
                const auto noise = static_cast<unsigned char>((hash >> 25U) & 0x1fU);
                unsigned char red = 48U, green = 49U, blue = 50U;
                if (slice == 1U) { red = 91U; green = 70U; blue = 47U; }
                if (slice == 2U) { red = 222U; green = 222U; blue = 214U; }
                if (slice == 3U) { red = 174U; green = 174U; blue = 170U; }
                if (slice == 4U) { red = 158U; green = 159U; blue = 156U; }
                if (slice == 5U) { red = 70U; green = 103U; blue = 42U; }
                if (slice == 6U || slice == 7U) { red = 210U; green = 168U; blue = 28U; }
                // Procedural terrain material slices. Their variation is
                // deliberately broad and low contrast: high-frequency random
                // pixels were the source of the former dirty/noisy facades and
                // ground close-ups. Alpha stores perceptual roughness.
                if (slice == 8U) { red = 74U; green = 112U; blue = 48U; }
                if (slice == 9U) { red = 116U; green = 105U; blue = 58U; }
                if (slice == 10U) { red = 105U; green = 77U; blue = 47U; }
                if (slice == 11U) { red = 105U; green = 108U; blue = 104U; }
                if (slice == 12U) { red = 160U; green = 143U; blue = 96U; }
                const auto offset = (static_cast<std::size_t>(y) * width + x) * bytes_per_pixel;
                const double broad = std::sin(static_cast<double>(x) * 0.031 +
                    static_cast<double>(slice)) * 0.55 +
                    std::cos(static_cast<double>(y) * 0.027 - static_cast<double>(slice)) * 0.45;
                const auto variation = slice >= 8U ?
                    static_cast<int>(std::round(broad * 7.0)) : static_cast<int>(noise) - 15;
                pixels[offset] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(red) + variation, 0, 255))};
                pixels[offset + 1U] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(green) + variation, 0, 255))};
                pixels[offset + 2U] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(blue) + variation, 0, 255))};
                // These synthetic terrain coefficients were authored as linear
                // values. Store RGB encoded, just like decoded colour images.
                if (slice >= 8U) for (unsigned channel = 0; channel < 3U; ++channel)
                    pixels[offset + channel] = std::byte{linear_to_srgb_byte(
                        std::to_integer<unsigned>(pixels[offset + channel]) / 255.0F)};
                const unsigned char roughness = slice == 11U ? 176U :
                    slice == 12U ? 218U : slice >= 8U ? 228U : 255U;
                pixels[offset + 3U] = std::byte{roughness};
            }
        }
        return pixels;
    };
    const auto decode = [&](const std::filesystem::path& path, std::vector<std::byte>& pixels) {
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder))) return false;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0U, &frame))) return false;
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(
            frame.Get(), width, height, WICBitmapInterpolationModeFant))) return false;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(
            scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
            nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
        pixels.resize(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        return SUCCEEDED(converter->CopyPixels(nullptr, width * bytes_per_pixel,
            static_cast<UINT>(pixels.size()), reinterpret_cast<BYTE*>(pixels.data())));
    };
    const auto make_mip_chain = [=](std::vector<std::byte> base) {
        std::vector<std::vector<std::byte>> chain;
        chain.reserve(mip_levels);
        chain.push_back(std::move(base));
        auto source_width = width;
        auto source_height = height;
        for (std::uint32_t mip = 1U; mip < mip_levels; ++mip) {
            const auto destination_width = std::max(1U, source_width / 2U);
            const auto destination_height = std::max(1U, source_height / 2U);
            std::vector<std::byte> destination(
                static_cast<std::size_t>(destination_width) * destination_height * bytes_per_pixel);
            const auto& source = chain.back();
            for (std::uint32_t y = 0U; y < destination_height; ++y) {
                for (std::uint32_t x = 0U; x < destination_width; ++x) {
                    for (std::uint32_t channel = 0U; channel < bytes_per_pixel; ++channel) {
                        std::array<unsigned, 4> samples{};
                        for (std::uint32_t offset_y = 0U; offset_y < 2U; ++offset_y) {
                            for (std::uint32_t offset_x = 0U; offset_x < 2U; ++offset_x) {
                                const auto source_x = std::min(source_width - 1U, x * 2U + offset_x);
                                const auto source_y = std::min(source_height - 1U, y * 2U + offset_y);
                                samples[offset_y * 2U + offset_x] = std::to_integer<unsigned>(source[
                                    (static_cast<std::size_t>(source_y) * source_width + source_x) *
                                        bytes_per_pixel + channel]);
                            }
                        }
                        destination[(static_cast<std::size_t>(y) * destination_width + x) *
                            bytes_per_pixel + channel] =
                            std::byte{colour_mip_average(samples, channel == 3U)};
                    }
                }
            }
            chain.push_back(std::move(destination));
            source_width = destination_width;
            source_height = destination_height;
        }
        return chain;
    };
    const auto texture_root = shipping::RuntimePaths::from_process().asset_root / "textures/roads";
    const std::array<std::filesystem::path, 13> paths{texture_root / "asphalt.png", texture_root / "dirt.png",
        texture_root / "white_line.png", texture_root / "concrete.png",
        texture_root / "concrete_tile.png", texture_root / "grass.png",
        texture_root / "tenji_circle.png", texture_root / "tenji_stripe.png",
        std::filesystem::path{}, std::filesystem::path{}, std::filesystem::path{},
        std::filesystem::path{}, texture_root / "terrain_shore_alluvium_01.png"};
    std::vector<std::vector<std::vector<std::byte>>> images;
    images.reserve(paths.size());
    for (std::size_t slice = 0U; slice < paths.size(); ++slice) {
        std::vector<std::byte> pixels;
        if (slice >= 8U && paths[slice].empty()) {
            pixels = fallback(slice);
        } else if (!decode(paths[slice], pixels)) {
            pixels = fallback(slice);
            core::log(core::LogLevel::Warning,
                std::format("road texture decode failed for {}; using generated fallback", paths[slice].string()));
        }
        images.push_back(make_mip_chain(std::move(pixels)));
    }
    road_texture_slices_ = static_cast<std::uint32_t>(images.size());
    road_texture_bytes_ = 0U;
    for (const auto& image : images) for (const auto& mip : image)
        road_texture_bytes_ += mip.size();

    D3D12_HEAP_PROPERTIES default_heap{};
    default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = width;
    texture_desc.Height = height;
    texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size());
    texture_desc.MipLevels = static_cast<UINT16>(mip_levels);
    texture_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
        &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
        IID_PPV_ARGS(&road_texture_array_)), "CreateCommittedResource(road texture array)");
    const auto subresource_count = static_cast<UINT>(images.size() * mip_levels);
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(subresource_count);
    std::vector<UINT> row_counts(subresource_count);
    std::vector<UINT64> row_sizes(subresource_count);
    UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, subresource_count, 0U,
        layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{};
    upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC upload_desc{};
    upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    upload_desc.Width = upload_size;
    upload_desc.Height = 1U;
    upload_desc.DepthOrArraySize = 1U;
    upload_desc.MipLevels = 1U;
    upload_desc.SampleDesc.Count = 1U;
    upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload;
    throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE,
        &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
        IID_PPV_ARGS(&upload)), "CreateCommittedResource(road texture upload)");
    std::byte* mapped = nullptr;
    D3D12_RANGE no_read{0U, 0U};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
        "Map(road texture upload)");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<std::size_t>(slice * mip_levels + mip);
            const auto mip_width = std::max(1U, width >> mip);
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < mip_height; ++row) {
                std::memcpy(mapped + layouts[subresource].Offset +
                    static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * mip_width * bytes_per_pixel,
                    static_cast<std::size_t>(mip_width) * bytes_per_pixel);
            }
        }
    }
    upload->Unmap(0U, nullptr);
    throw_if_failed(command_allocators_[0]->Reset(), "Reset road texture command allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr),
        "Reset road texture command list");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<UINT>(slice * mip_levels + mip);
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = road_texture_array_.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = subresource;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = upload.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint = layouts[subresource];
            command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
        }
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = road_texture_array_.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close road texture command list");
    ID3D12CommandList* lists[]{command_list_.Get()};
    command_queue_->ExecuteCommandLists(1U, lists);
    wait_idle();

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 4U;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_desc,
        IID_PPV_ARGS(&road_texture_heap_)), "CreateDescriptorHeap(road textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MipLevels = mip_levels;
    srv.Texture2DArray.ArraySize = road_texture_slices_;
    device_->CreateShaderResourceView(road_texture_array_.Get(), &srv,
        road_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = road_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{};
    shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2D.MipLevels = 1U;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    write_scene_sampling_descriptors();
    factory.Reset();
    if (uninitialize_com) CoUninitialize();
    core::log(core::LogLevel::Info,
        "Japanese road presentation textures uploaded to a shared DX12 texture array");
}

void Dx12Renderer::write_scene_sampling_descriptors() {
    if (!device_ || !water_scene_copy_ || !depth_buffer_) return;
    const auto increment = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto write = [&](ID3D12DescriptorHeap* heap) {
        if (!heap) return;
        auto descriptor = heap->GetCPUDescriptorHandleForHeapStart();
        descriptor.ptr += static_cast<SIZE_T>(increment) * 2U;
        D3D12_SHADER_RESOURCE_VIEW_DESC scene{};
        scene.Format = scene_color_format;
        scene.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        scene.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        scene.Texture2D.MipLevels = 1U;
        device_->CreateShaderResourceView(water_scene_copy_.Get(), &scene, descriptor);
        descriptor.ptr += increment;
        D3D12_SHADER_RESOURCE_VIEW_DESC depth{};
        depth.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        depth.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        depth.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        depth.Texture2D.MipLevels = 1U;
        device_->CreateShaderResourceView(depth_buffer_.Get(), &depth, descriptor);
    };
    write(road_texture_heap_.Get());
    write(building_texture_heap_.Get());
}

void Dx12Renderer::set_road_mesh(const RoadRenderMesh& mesh) {
    legacy_lamp_positions_=collect_lamp_positions(mesh);
    if (!initialized_) throw std::logic_error("road mesh upload requires an initialized renderer");
    wait_idle();
    // Reset only resources owned by the legacy road/world mesh. Overview and
    // building DEFAULT buffers may have pending uploads of their own, so their
    // state and copy queues must survive this public API call.
    retire_default_buffer(vertex_buffer_);
    retire_default_buffer(index_buffer_);
    traffic_buffer_.reset();
    for (auto& [id, page] : road_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    cancel_staged_road_lods();
    for (auto& [id, page] : staged_terrain_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.visual_values);
    }
    staged_terrain_pages_.clear();
    for (auto& [id, page] : terrain_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.visual_values);
    }
    for (auto& [id, page] : water_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    road_pages_.clear();
    for (auto& staged : staged_road_pages_) staged.clear();
    active_road_lod_ = CorridorRenderLod::Near;
    terrain_pages_.clear();
    water_pages_.clear();
    for (auto& buffer : preview_vertex_buffers_) buffer.reset();
    for (auto& buffer : preview_index_buffers_) buffer.reset();
    for (auto& buffer : preview_traffic_buffers_) buffer.reset();
    for (auto& buffer : water_vertex_buffers_) buffer.reset();
    for (auto& buffer : water_index_buffers_) buffer.reset();
    for (auto& buffer : water_traffic_buffers_) buffer.reset();
    pending_preview_ = {};
    pending_water_ = {};
    index_count_ = 0;
    if (mesh.vertices.empty() || mesh.indices.empty()) return;
    const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.vertices.data()),
        mesh.vertices.size() * sizeof(RoadRenderVertex));
    const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.indices.data()),
        mesh.indices.size() * sizeof(std::uint32_t));
    const std::vector<std::uint8_t> traffic_values(mesh.vertices.size(), 0U);
    const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
    replace_default_buffer(vertex_buffer_, vertex_bytes.size_bytes());
    replace_default_buffer(index_buffer_, index_bytes.size_bytes());
    auto traffic = create_buffer({traffic_bytes.size_bytes(), true}, traffic_bytes);
    traffic_buffer_.reset(static_cast<Dx12Buffer*>(traffic.release()));
    queue_default_upload(*vertex_buffer_, vertex_bytes);
    queue_default_upload(*index_buffer_, index_bytes);
    index_count_ = static_cast<std::uint32_t>(mesh.indices.size());
    ++frame_metrics_.rebuild_count;
}

void Dx12Renderer::update_road_pages(std::span<const RoadRenderPage* const> pages) {
    if (!initialized_) throw std::logic_error("road page upload requires an initialized renderer");
    bool changed = road_pages_.size() != pages.size();
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.insert(page->id);
        const auto found = road_pages_.find(page->id);
        if (found == road_pages_.end() || found->second.geometry_revision != page->geometry_revision ||
            found->second.traffic_revision != page->traffic_revision) changed = true;
    }
    for (const auto& [id, page] : road_pages_) { (void)page; if (!incoming.contains(id)) changed = true; }
    if (!changed) return;
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> active;
    active.reserve(pages.size());
    for (const auto* page : pages) {
        active.insert(page->id);
        auto& gpu = road_pages_[page->id];
        const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
            page->mesh.vertices.size() * sizeof(RoadRenderVertex));
        const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
            page->mesh.indices.size() * sizeof(std::uint32_t));
        const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(page->traffic_values));
        if (!gpu.vertices || gpu.geometry_revision != page->geometry_revision) {
            gpu.lamp_positions=collect_lamp_positions(page->mesh);
            gpu.visibility_bounds = mesh_vertex_bounds(page->mesh.vertices);
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes()) {
                replace_default_buffer(gpu.vertices, vertex_capacity);
            }
            if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes()) {
                replace_default_buffer(gpu.indices, index_capacity);
            }
            const auto traffic_capacity = align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.traffic || gpu.traffic->cpu_visible() || gpu.traffic->size_bytes() < traffic_bytes.size_bytes()) {
                replace_default_buffer(gpu.traffic, traffic_capacity);
            }
            queue_default_upload(*gpu.vertices, vertex_bytes);
            queue_default_upload(*gpu.indices, index_bytes);
            queue_default_upload(*gpu.traffic, traffic_bytes);
            frame_metrics_.last_upload_bytes += vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
            ++frame_metrics_.rebuild_count;
            gpu.geometry_revision = page->geometry_revision;
            gpu.traffic_revision = page->traffic_revision;
        } else if (gpu.traffic_revision != page->traffic_revision) {
            if (!gpu.traffic || gpu.traffic->cpu_visible() ||
                gpu.traffic->size_bytes() < traffic_bytes.size_bytes()) {
                const auto traffic_capacity = align_up(std::max<std::size_t>(4096U,
                    traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U), 4096U);
                replace_default_buffer(gpu.traffic, traffic_capacity);
            }
            queue_default_upload(*gpu.traffic, traffic_bytes);
            frame_metrics_.last_upload_bytes += traffic_bytes.size_bytes();
            gpu.traffic_revision = page->traffic_revision;
        }
        gpu.bounds = page->bounds;
        gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
        gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
    }
    for (auto iterator = road_pages_.begin(); iterator != road_pages_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.traffic);
            iterator = road_pages_.erase(iterator);
        } else ++iterator;
    }
    frame_metrics_.allocated_buffer_bytes = 0U;
    frame_metrics_.used_buffer_bytes = 0U;
    for (const auto& [id, page] : road_pages_) {
        (void)id;
        frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values) continue;
        frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.visual_values->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
}

void Dx12Renderer::begin_prewarm_frame() {
    if (prewarm_reservation_frame_serial_ == frame_serial_) return;
    // Query only when prewarming is active, at most once per 60 frames.
    if (prewarm_budget_query_frame_ == std::numeric_limits<std::uint64_t>::max() ||
        frame_serial_ - prewarm_budget_query_frame_ >= 60U) {
        prewarm_budget_query_frame_ = frame_serial_;
        ComPtr<IDXGIAdapter3> adapter;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        std::size_t tracked = 0U;
        if (checked_sum({frame_metrics_.live_default_bytes, frame_metrics_.retired_default_bytes,
                frame_metrics_.pooled_default_bytes, frame_metrics_.pooled_upload_bytes,
                frame_metrics_.pending_upload_bytes, frame_metrics_.in_flight_upload_bytes}, tracked) &&
            SUCCEEDED(factory_->EnumAdapterByLuid(device_->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
            SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
            prewarm_memory_limit_ = static_cast<std::size_t>(
                prewarm_buffer_limit(info.Budget, info.CurrentUsage, tracked));
        } else prewarm_memory_limit_ = 512U * 1024U * 1024U;
    }
    prewarm_reservation_frame_serial_ = frame_serial_;
    prewarm_reserved_bytes_this_frame_ = 0U;
    prewarm_default_allocations_this_frame_ = 0U;
    prewarm_upload_creations_this_frame_ = 0U;
    prewarm_external_resource_creations_this_frame_ =
        frame_metrics_.resource_creations >= resource_creations_after_last_frame_ ?
            frame_metrics_.resource_creations - resource_creations_after_last_frame_ :
            frame_metrics_.resource_creations;
}

bool Dx12Renderer::stage_road_lod(CorridorRenderLod lod,
    std::span<const RoadRenderPage* const> pages, std::size_t upload_budget_bytes,
    std::size_t* uploaded_bytes, bool* capacity_rejected) {
    if (uploaded_bytes != nullptr) *uploaded_bytes = 0U;
    if (capacity_rejected != nullptr) *capacity_rejected = false;
    if (!initialized_ || upload_budget_bytes == 0U || pages.empty()) return false;
    begin_prewarm_frame();
    const auto lod_index = road_lod_index(lod);
    auto& staged = staged_road_pages_[lod_index];
    const bool preserve_streaming_pool = !staged_road_lod_has_allocated_[lod_index];
    std::size_t uploaded = 0U;
    bool upload_capacity_rejected = false;
    bool upload_creation_deferred = false;
    std::size_t total_buffer_bytes = 0U;
    if (!checked_sum({frame_metrics_.live_default_bytes,
            frame_metrics_.retired_default_bytes, frame_metrics_.pooled_default_bytes,
            frame_metrics_.pooled_upload_bytes, frame_metrics_.pending_upload_bytes,
            frame_metrics_.in_flight_upload_bytes}, total_buffer_bytes)) {
        if (capacity_rejected != nullptr) *capacity_rejected = true;
        ++prewarm_capacity_rejections_;
        return false;
    }
    std::size_t untracked_staged_bytes = 0U;
    if (!staged_untracked_default_bytes(untracked_staged_bytes) ||
        !checked_add(total_buffer_bytes, untracked_staged_bytes, total_buffer_bytes)) {
        if (capacity_rejected != nullptr) *capacity_rejected = true;
        ++prewarm_capacity_rejections_;
        return false;
    }
    for (const auto* page : pages) {
        if (page == nullptr) continue;
        const auto vertex_bytes = std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
            page->mesh.vertices.size() * sizeof(RoadRenderVertex));
        const auto index_bytes = std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
            page->mesh.indices.size() * sizeof(std::uint32_t));
        const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(page->traffic_values));
        auto& gpu = staged[page->id];
        if (gpu.vertices && gpu.indices && gpu.traffic &&
            gpu.geometry_revision == page->geometry_revision &&
            gpu.traffic_revision == page->traffic_revision &&
            gpu.staged_vertex_bytes == vertex_bytes.size_bytes() &&
            gpu.staged_index_bytes == index_bytes.size_bytes() &&
            gpu.staged_traffic_bytes == traffic_bytes.size_bytes()) continue;
        std::size_t vertex_capacity = 0U;
        std::size_t index_capacity = 0U;
        std::size_t traffic_capacity = 0U;
        if (!checked_aligned_capacity(vertex_bytes.size_bytes(), true, vertex_capacity) ||
            !checked_aligned_capacity(index_bytes.size_bytes(), true, index_capacity) ||
            !checked_aligned_capacity(traffic_bytes.size_bytes(), true, traffic_capacity)) {
            if (capacity_rejected != nullptr) *capacity_rejected = true;
            ++prewarm_capacity_rejections_;
            break;
        }
        const bool begin_geometry_stage =
            gpu.staging_geometry_revision != page->geometry_revision;
        if (begin_geometry_stage) {
            gpu.lamp_positions=collect_lamp_positions(page->mesh);
            gpu.visibility_bounds = mesh_vertex_bounds(page->mesh.vertices);
            gpu.geometry_revision = 0U;
            gpu.traffic_revision = 0U;
            gpu.staging_geometry_revision = page->geometry_revision;
            gpu.staging_traffic_revision = page->traffic_revision;
            gpu.staged_vertex_bytes = 0U;
            gpu.staged_index_bytes = 0U;
            gpu.staged_traffic_bytes = 0U;
        } else if (gpu.staging_traffic_revision != page->traffic_revision) {
            gpu.traffic_revision = 0U;
            gpu.staging_traffic_revision = page->traffic_revision;
            gpu.staged_traffic_bytes = 0U;
        }
        const bool need_vertices = !gpu.vertices ||
            gpu.vertices->size_bytes() < vertex_bytes.size_bytes();
        const bool need_indices = !gpu.indices ||
            gpu.indices->size_bytes() < index_bytes.size_bytes();
        const bool need_traffic = !gpu.traffic ||
            gpu.traffic->size_bytes() < traffic_bytes.size_bytes();
        const auto occupied_creation_slots = std::min(staged_resource_creation_limit,
            prewarm_external_resource_creations_this_frame_ +
                prewarm_default_allocations_this_frame_ +
                prewarm_upload_creations_this_frame_);
        const auto available_creation_slots = staged_resource_creation_limit - occupied_creation_slots;
        auto allocation_slots = std::min(staged_road_allocation_limit, available_creation_slots);
        const auto take_allocation_slot = [&allocation_slots](bool needed) {
            if (!needed || allocation_slots == 0U) return false;
            --allocation_slots;
            return true;
        };
        const bool allocate_vertices = take_allocation_slot(need_vertices);
        const bool allocate_indices = take_allocation_slot(need_indices);
        const bool allocate_traffic = take_allocation_slot(need_traffic);
        const auto selected_allocations = static_cast<std::size_t>(allocate_vertices) +
            static_cast<std::size_t>(allocate_indices) + static_cast<std::size_t>(allocate_traffic);
        if ((need_vertices || need_indices || need_traffic) && selected_allocations == 0U) break;
        std::size_t added_capacity = 0U;
        if (!checked_sum({
                allocate_vertices ? vertex_capacity : 0U,
                allocate_indices ? index_capacity : 0U,
                allocate_traffic ? traffic_capacity : 0U},
                added_capacity)) {
            if (capacity_rejected != nullptr) *capacity_rejected = true;
            ++prewarm_capacity_rejections_;
            break;
        }
        std::size_t projected_buffer_bytes = 0U;
        if (!checked_sum({total_buffer_bytes, prewarm_reserved_bytes_this_frame_, added_capacity},
                projected_buffer_bytes) || projected_buffer_bytes > prewarm_memory_limit_) {
            if (capacity_rejected != nullptr) *capacity_rejected = true;
            ++prewarm_capacity_rejections_;
            break;
        }
        if (selected_allocations != 0U) {
            const auto allocate = [this, preserve_streaming_pool](
                std::unique_ptr<Dx12Buffer>& buffer, std::size_t capacity) {
                if (!preserve_streaming_pool) {
                    replace_default_buffer(buffer, capacity);
                    return;
                }
                retire_default_buffer(buffer);
                auto created = create_buffer({capacity, false});
                buffer.reset(static_cast<Dx12Buffer*>(created.release()));
            };
            if (allocate_vertices) allocate(gpu.vertices, vertex_capacity);
            if (allocate_indices) allocate(gpu.indices, index_capacity);
            if (allocate_traffic) allocate(gpu.traffic, traffic_capacity);
            prewarm_default_allocations_this_frame_ += selected_allocations;
            if (!checked_add(prewarm_reserved_bytes_this_frame_, added_capacity,
                    prewarm_reserved_bytes_this_frame_)) {
                if (capacity_rejected != nullptr) *capacity_rejected = true;
                ++prewarm_capacity_rejections_;
                break;
            }
        }
        if (!gpu.vertices || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
            !gpu.indices || gpu.indices->size_bytes() < index_bytes.size_bytes() ||
            !gpu.traffic || gpu.traffic->size_bytes() < traffic_bytes.size_bytes()) break;
        const auto upload_chunk = [&](Dx12Buffer& destination, std::span<const std::byte> bytes,
                                      std::size_t& progress) {
            if (upload_capacity_rejected || upload_creation_deferred ||
                progress >= bytes.size_bytes() ||
                uploaded >= upload_budget_bytes) return;
            const auto count = std::min(bytes.size_bytes() - progress,
                upload_budget_bytes - uploaded);
            std::size_t staging_capacity = 0U;
            std::size_t upload_projected_bytes = 0U;
            if (!checked_upload_capacity(count, staging_capacity) ||
                !checked_sum({total_buffer_bytes, prewarm_reserved_bytes_this_frame_, staging_capacity},
                    upload_projected_bytes) || upload_projected_bytes > prewarm_memory_limit_) {
                upload_capacity_rejected = true;
                if (capacity_rejected != nullptr) *capacity_rejected = true;
                ++prewarm_capacity_rejections_;
                return;
            }
            const bool creates_upload_buffer = std::none_of(reusable_upload_buffers_.begin(),
                reusable_upload_buffers_.end(), [staging_capacity](const auto& buffer) {
                    return buffer->size_bytes() >= staging_capacity;
                });
            const auto staged_creations = prewarm_default_allocations_this_frame_ +
                prewarm_upload_creations_this_frame_;
            const auto all_creations = prewarm_external_resource_creations_this_frame_ +
                staged_creations;
            if (creates_upload_buffer &&
                (staged_creations >= staged_road_creation_limit ||
                    all_creations >= staged_resource_creation_limit)) {
                upload_creation_deferred = true;
                return;
            }
            queue_default_upload(destination, bytes.subspan(progress, count), progress, true);
            if (creates_upload_buffer) ++prewarm_upload_creations_this_frame_;
            (void)checked_add(prewarm_reserved_bytes_this_frame_, staging_capacity,
                prewarm_reserved_bytes_this_frame_);
            progress += count;
            uploaded += count;
            frame_metrics_.last_upload_bytes += count;
        };
        upload_chunk(*gpu.vertices, vertex_bytes, gpu.staged_vertex_bytes);
        upload_chunk(*gpu.indices, index_bytes, gpu.staged_index_bytes);
        upload_chunk(*gpu.traffic, traffic_bytes, gpu.staged_traffic_bytes);
        if (upload_capacity_rejected || upload_creation_deferred) break;
        if (gpu.staged_vertex_bytes == vertex_bytes.size_bytes() &&
            gpu.staged_index_bytes == index_bytes.size_bytes()) {
            gpu.geometry_revision = page->geometry_revision;
        }
        if (gpu.geometry_revision == page->geometry_revision &&
            gpu.staged_traffic_bytes == traffic_bytes.size_bytes()) {
            gpu.traffic_revision = page->traffic_revision;
            gpu.bounds = page->bounds;
            gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
            gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
        }
        if (uploaded >= upload_budget_bytes) break;
    }
    if (uploaded_bytes != nullptr) *uploaded_bytes = uploaded;
    if (staged.size() != pages.size()) return false;
    for (const auto* page : pages) {
        if (page == nullptr) return false;
        const auto found = staged.find(page->id);
        if (found == staged.end() || !found->second.vertices || !found->second.indices ||
            !found->second.traffic || found->second.geometry_revision != page->geometry_revision ||
            found->second.traffic_revision != page->traffic_revision ||
            found->second.staged_vertex_bytes !=
                page->mesh.vertices.size() * sizeof(RoadRenderVertex) ||
            found->second.staged_index_bytes !=
                page->mesh.indices.size() * sizeof(std::uint32_t) ||
            found->second.staged_traffic_bytes != page->traffic_values.size()) return false;
    }
    staged_road_lod_has_allocated_[lod_index] = true;
    return true;
}

void Dx12Renderer::invalidate_staged_road_lod_traffic(CorridorRenderLod lod) noexcept {
    for (auto& [id, page] : staged_road_pages_[road_lod_index(lod)]) {
        (void)id;
        page.traffic_revision = 0U;
        page.staging_traffic_revision = 0U;
        page.staged_traffic_bytes = 0U;
    }
}

bool Dx12Renderer::activate_staged_road_lod(CorridorRenderLod lod) {
    auto& staged = staged_road_pages_[road_lod_index(lod)];
    if (staged.empty()) return false;
    if (lod == active_road_lod_) {
        // The application and renderer can briefly disagree about the active
        // LOD when a camera mode changes between CPU prewarm and GPU
        // activation.  The freshly staged pages are authoritative, so replace
        // the active set in place instead of rejecting the transition and
        // forcing the application to terminate.
        for (auto& [id, page] : road_pages_) {
            (void)id;
            retire_default_buffer(page.vertices);
            retire_default_buffer(page.indices);
            retire_default_buffer(page.traffic);
        }
        road_pages_.clear();
        road_pages_.swap(staged);
        return true;
    }
    auto& previous = staged_road_pages_[road_lod_index(active_road_lod_)];
    for (auto& [id, page] : previous) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    previous.clear();
    road_pages_.swap(staged);
    previous.swap(staged);
    active_road_lod_ = lod;
    return true;
}

void Dx12Renderer::reset_road_lod(CorridorRenderLod lod) noexcept {
    for (auto& [id, page] : road_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    road_pages_.clear();
    cancel_staged_road_lods();
    active_road_lod_ = lod;
}

void Dx12Renderer::cancel_staged_road_lods() noexcept {
    for (auto& staged : staged_road_pages_) {
        for (auto& [id, page] : staged) {
            (void)id;
            retire_default_buffer(page.vertices);
            retire_default_buffer(page.indices);
            retire_default_buffer(page.traffic);
        }
        staged.clear();
    }
}

bool Dx12Renderer::staged_untracked_default_bytes(std::size_t& bytes) const noexcept {
    bytes = 0U;
    std::unordered_set<ID3D12Resource*> seen;
    const auto add = [this, &bytes, &seen](const std::unique_ptr<Dx12Buffer>& buffer) {
        if (!buffer || default_resident_.contains(buffer->native_resource()) ||
            !seen.insert(buffer->native_resource()).second) return true;
        return checked_add(bytes, static_cast<std::size_t>(buffer->size_bytes()), bytes);
    };
    for (const auto& pages : staged_road_pages_) {
        for (const auto& [id, page] : pages) {
            (void)id;
            if (!add(page.vertices) || !add(page.indices) || !add(page.traffic)) return false;
        }
    }
    for (const auto& [id,page]:staged_terrain_pages_) {
        (void)id;
        if (!add(page.vertices) || !add(page.indices) || !add(page.visual_values)) return false;
    }
    if (!add(staged_metro_overview_.terrain_vertices) ||
        !add(staged_metro_overview_.terrain_indices) || !add(staged_metro_overview_.terrain_visual) ||
        !add(staged_metro_overview_.overlay_vertices) || !add(staged_metro_overview_.overlay_indices) ||
        !add(staged_metro_overview_.overlay_traffic)) return false;
    for (const auto& copy : pending_default_copies_) {
        if (copy.destination == nullptr || default_resident_.contains(copy.destination) ||
            !seen.insert(copy.destination).second) continue;
        if (copy.destination_capacity > std::numeric_limits<std::size_t>::max() ||
            !checked_add(bytes, static_cast<std::size_t>(copy.destination_capacity), bytes)) return false;
    }
    // frame_metrics_ describes the last update_resource_pool_metrics snapshot.
    // Uploads queued by normal update_* calls in the current CPU frame have
    // not reached pending_upload_bytes yet, so include their actual capacities
    // here without counting any resource twice.
    for (const auto& staging : pending_default_staging_) {
        if (!staging || !seen.insert(staging->native_resource()).second) continue;
        if (!checked_add(bytes, static_cast<std::size_t>(staging->size_bytes()), bytes)) return false;
    }
    return true;
}

bool Dx12Renderer::update_terrain_pages(std::span<const TerrainRenderPage* const> pages,
    std::size_t maximum_updates) {
    if (!initialized_) throw std::logic_error("terrain page upload requires an initialized renderer");
    const auto started = std::chrono::steady_clock::now();
    resource_category_ = ResourceCategory::Terrain;
    std::unordered_map<terrain::TerrainPageCoord, std::uint64_t, terrain::TerrainPageCoordHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.emplace(page->id,page->source_version);
    }
    // Discard superseded staging, not the still-visible old layout. This also
    // bounds staging by the current request while the camera keeps moving.
    for (auto iterator = staged_terrain_pages_.begin(); iterator != staged_terrain_pages_.end();) {
        const auto wanted=incoming.find(iterator->first);
        if (wanted==incoming.end() || wanted->second!=iterator->second.source_version) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.visual_values);
            iterator = staged_terrain_pages_.erase(iterator);
        } else ++iterator;
    }
    std::size_t updated=0;
    bool complete=true;
    for (const auto* page : pages) {
        if (const auto active=terrain_pages_.find(page->id); active!=terrain_pages_.end() &&
            active->second.source_version==page->source_version) continue;
        if (const auto ready=staged_terrain_pages_.find(page->id); ready!=staged_terrain_pages_.end() &&
            ready->second.source_version==page->source_version) continue;
        if (maximum_updates!=0 && updated>=maximum_updates) { complete=false; continue; }
        auto& gpu = staged_terrain_pages_[page->id];
        if (!gpu.vertices || gpu.source_version != page->source_version) {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
                page->mesh.vertices.size() * sizeof(TerrainRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
                page->mesh.indices.size() * sizeof(std::uint32_t));
            const auto visual_bytes = std::as_bytes(std::span<const std::uint8_t>(page->visual_values));
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            const auto visual_capacity = align_up(std::max<std::size_t>(4096U, visual_bytes.size_bytes() + visual_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
                gpu.geometry_version != page->geometry_version) {
                if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes()) {
                    replace_default_buffer(gpu.vertices, vertex_capacity);
                }
                if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes()) {
                    replace_default_buffer(gpu.indices, index_capacity);
                }
                queue_default_upload(*gpu.vertices, vertex_bytes);
                queue_default_upload(*gpu.indices, index_bytes);
                gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
                gpu.geometry_version = page->geometry_version;
            }
            if (!gpu.visual_values || gpu.visual_values->cpu_visible() || gpu.visual_values->size_bytes() < visual_bytes.size_bytes() ||
                gpu.visual_version != page->visual_version) {
                if (!gpu.visual_values || gpu.visual_values->cpu_visible() || gpu.visual_values->size_bytes() < visual_bytes.size_bytes()) {
                    replace_default_buffer(gpu.visual_values, visual_capacity);
                }
                queue_default_upload(*gpu.visual_values, visual_bytes);
                gpu.visual_version = page->visual_version;
            }
            gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + visual_bytes.size_bytes();
            gpu.source_version = page->source_version;
            frame_metrics_.last_upload_bytes += gpu.used_bytes;
            frame_metrics_.terrain_upload_bytes += gpu.used_bytes;
            ++frame_metrics_.terrain_upload_pages;
            ++frame_metrics_.rebuild_count;
            ++updated;
        }
        gpu.bounds = page->bounds;
    }
    if (complete) {
        decltype(terrain_pages_) next;
        next.reserve(pages.size());
        for (const auto* page:pages) {
            if (auto ready=staged_terrain_pages_.find(page->id); ready!=staged_terrain_pages_.end()) {
                next.emplace(page->id,std::move(ready->second));
                staged_terrain_pages_.erase(ready);
            } else if (auto active=terrain_pages_.find(page->id); active!=terrain_pages_.end()) {
                next.emplace(page->id,std::move(active->second));
                terrain_pages_.erase(active);
            }
        }
        for (auto& [id,page]:terrain_pages_) {
            (void)id;
            retire_default_buffer(page.vertices);
            retire_default_buffer(page.indices);
            retire_default_buffer(page.visual_values);
        }
        terrain_pages_=std::move(next);
    }
    frame_metrics_.allocated_buffer_bytes = 0U; frame_metrics_.used_buffer_bytes = 0U;
    for (const auto& [id, page] : road_pages_) {
        (void)id; frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values) continue;
        frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.visual_values->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    for (const auto& [id,page]:staged_terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values) continue;
        frame_metrics_.allocated_buffer_bytes+=page.vertices->size_bytes()+page.indices->size_bytes()+page.visual_values->size_bytes();
        frame_metrics_.used_buffer_bytes+=page.used_bytes;
    }
    resource_category_ = ResourceCategory::Other;
    frame_metrics_.terrain_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return complete;
}

void Dx12Renderer::update_water_pages(std::span<const WaterRenderPage* const> pages) {
    if (!initialized_) throw std::logic_error("water page upload requires an initialized renderer");
    const auto started = std::chrono::steady_clock::now();
    resource_category_ = ResourceCategory::Water;
    bool changed = water_pages_.size() != pages.size();
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.insert(page->id);
        const auto found = water_pages_.find(page->id);
        if (found == water_pages_.end() || found->second.source_version != page->source_version ||
            found->second.index_count != static_cast<std::uint32_t>(page->mesh.indices.size())) changed = true;
    }
    // Water page removals use the same fence-backed retirement as Terrain.
    for (const auto& [id, page] : water_pages_) { (void)page; if (!incoming.contains(id)) changed = true; }
    if (!changed) { resource_category_ = ResourceCategory::Other; frame_metrics_.water_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); return; }
    for (auto iterator = water_pages_.begin(); iterator != water_pages_.end();) {
        if (!incoming.contains(iterator->first)) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.traffic);
            iterator = water_pages_.erase(iterator);
        } else ++iterator;
    }
    for (const auto* page : pages) {
        auto& gpu = water_pages_[page->id];
        const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
            page->mesh.vertices.size() * sizeof(RoadRenderVertex));
        const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
            page->mesh.indices.size() * sizeof(std::uint32_t));
        const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(page->traffic_values));
        if (gpu.source_version != page->source_version || gpu.index_count != static_cast<std::uint32_t>(page->mesh.indices.size())) {
            if (page->mesh.indices.empty() || page->mesh.vertices.empty()) {
                retire_default_buffer(gpu.vertices);
                retire_default_buffer(gpu.indices);
                retire_default_buffer(gpu.traffic);
                gpu = {};
                gpu.source_version = page->source_version;
                gpu.bounds = page->bounds;
                continue;
            }
            const auto cells_per_side = page->source_resolution > 1U ?
                static_cast<std::size_t>(page->source_resolution - 1U) : 0U;
            const auto maximum_cells = cells_per_side * cells_per_side;
            // Hydrology may first publish a partially classified water page and
            // later fill more cells. Allocate the bounded all-wet capacity once
            // so content completion cannot trigger a late GPU resource grow.
            const auto maximum_vertex_bytes = maximum_cells * 4U * sizeof(RoadRenderVertex);
            const auto maximum_index_bytes = maximum_cells * 6U * sizeof(std::uint32_t);
            const auto maximum_traffic_bytes = maximum_cells * 4U * sizeof(std::uint8_t);
            const auto vertex_capacity = align_up(std::max({std::size_t{4096U},
                vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U,
                maximum_vertex_bytes}), 4096U);
            const auto index_capacity = align_up(std::max({std::size_t{4096U},
                index_bytes.size_bytes() + index_bytes.size_bytes() / 4U,
                maximum_index_bytes}), 4096U);
            const auto traffic_capacity = align_up(std::max({std::size_t{4096U},
                traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U,
                maximum_traffic_bytes}), 4096U);
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes()) {
                replace_default_buffer(gpu.vertices, vertex_capacity);
            }
            if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes()) {
                replace_default_buffer(gpu.indices, index_capacity);
            }
            if (!gpu.traffic || gpu.traffic->cpu_visible() || gpu.traffic->size_bytes() < traffic_bytes.size_bytes()) {
                replace_default_buffer(gpu.traffic, traffic_capacity);
            }
            queue_default_upload(*gpu.vertices, vertex_bytes);
            queue_default_upload(*gpu.indices, index_bytes);
            queue_default_upload(*gpu.traffic, traffic_bytes);
            gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
            gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
            gpu.source_version = page->source_version;
            frame_metrics_.last_upload_bytes += gpu.used_bytes;
            ++frame_metrics_.rebuild_count;
        }
        gpu.bounds = page->bounds;
    }
    resource_category_ = ResourceCategory::Other;
    frame_metrics_.water_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
}

void Dx12Renderer::update_building_pages(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets) {
    if (!initialized_) throw std::logic_error("building page upload requires an initialized renderer");
    if (building_mesh_catalog_hash_ != assets.state_hash()) {
        wait_idle();
        create_building_mesh(assets);
    }
    std::vector<StaticInstanceDrawBatch> previous;
    previous.reserve(instance_batches_.size());
    for (const auto& [key, gpu] : instance_batches_) {
        StaticInstanceDrawBatch batch{};
        batch.key = key;
        batch.content_hash = gpu.content_hash;
        batch.instance_count = gpu.instance_count;
        previous.push_back(std::move(batch));
    }
    const auto update = build_static_instance_update(pages, assets, previous);
    if (update.dirty_batches == 0U && update.batches.size() == instance_batches_.size()) return;
    if (!instance_batches_.empty()) wait_idle();
    std::unordered_set<StaticInstanceBatchKey, StaticInstanceBatchKeyHash> active;
    active.reserve(update.batches.size());
    for (auto& batch : update.batches) {
        active.insert(batch.key);
        auto& gpu = instance_batches_[batch.key];
        if (!batch.dirty) {
            gpu.bounds = batch.bounds;
            continue;
        }
        const auto bytes = std::as_bytes(std::span<const BuildingGpuInstance>(batch.instances));
        if (bytes.empty()) {
            retire_default_buffer(gpu.instances);
            gpu = {};
            continue;
        }
        const auto capacity = align_up(std::max<std::size_t>(4096U, bytes.size_bytes() + bytes.size_bytes() / 4U), 4096U);
        if (!gpu.instances || gpu.instances->cpu_visible() || gpu.instances->size_bytes() < bytes.size_bytes()) {
            replace_default_buffer(gpu.instances, capacity);
        }
        queue_default_upload(*gpu.instances, bytes);
        gpu.used_bytes = bytes.size_bytes();
        gpu.instance_count = batch.instance_count;
        gpu.bounds = batch.bounds;
        gpu.content_hash = batch.content_hash;
        frame_metrics_.last_upload_bytes += bytes.size_bytes();
        ++frame_metrics_.rebuild_count;
    }
    for (auto iterator = instance_batches_.begin(); iterator != instance_batches_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.instances);
            iterator = instance_batches_.erase(iterator);
        } else ++iterator;
    }
    frame_metrics_.allocated_buffer_bytes = 0U;
    frame_metrics_.used_buffer_bytes = 0U;
    for (const auto& [id, page] : road_pages_) {
        (void)id;
        frame_metrics_.allocated_buffer_bytes += page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes();
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        frame_metrics_.allocated_buffer_bytes += page.vertices->size_bytes() + page.indices->size_bytes() + page.visual_values->size_bytes();
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    for (const auto& [key, batch] : instance_batches_) {
        (void)key;
        if (batch.instances) frame_metrics_.allocated_buffer_bytes += batch.instances->size_bytes();
        frame_metrics_.used_buffer_bytes += batch.used_bytes;
    }
}

void Dx12Renderer::set_preview_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    pending_preview_ = mesh;
    ++preview_revision_;
}

void Dx12Renderer::clear_building_details() {
    for (auto& [key,tile] : building_details_) {
        retire_default_buffer(tile.vertices);
        retire_default_buffer(tile.indices);
        retire_default_buffer(tile.traffic);
        retire_default_buffer(tile.next_vertices);
        retire_default_buffer(tile.next_indices);
        retire_default_buffer(tile.next_traffic);
    }
    building_details_.clear();
    selected_building_details_.clear();
    ++building_detail_revision_;
}

void Dx12Renderer::refresh_building_details() noexcept {
    ++building_detail_generation_;
    if (building_detail_generation_ == 0U) building_detail_generation_ = 1U;
    // Do not touch ready resources here. stage_building_detail uploads a new
    // generation beside them and swaps only when the whole tile is complete.
    for (auto& [key, tile] : building_details_) {
        (void)key;
        retire_default_buffer(tile.next_vertices);
        retire_default_buffer(tile.next_indices);
        retire_default_buffer(tile.next_traffic);
        tile.progress = {};
        tile.traffic_values.clear();
        tile.next_smoke_ranges.clear();
        tile.next_bytes = 0;
    }
}

void Dx12Renderer::select_building_details(std::span<const std::uint64_t> keys) {
    ++building_detail_clock_;
    if (selected_building_details_.size() != keys.size() ||
        !std::equal(keys.begin(),keys.end(),selected_building_details_.begin())) {
        selected_building_details_.assign(keys.begin(),keys.end());
        ++building_detail_revision_;
    }
    for (auto& [key,tile] : building_details_) {
        tile.active = std::find(keys.begin(),keys.end(),key) != keys.end();
        if (tile.active) tile.last_used = building_detail_clock_;
    }
}

bool Dx12Renderer::has_building_detail(std::uint64_t key) const {
    const auto it = building_details_.find(key);
    return it != building_details_.end() && it->second.ready &&
        it->second.generation == building_detail_generation_;
}

bool Dx12Renderer::stage_building_detail(std::uint64_t key, const RoadRenderMesh& mesh, std::size_t budget) {
    if (!initialized_ || !budget) return false;
    if (has_building_detail(key)) return true;
    const auto bytes = align_up(mesh.vertices.size()*sizeof(RoadRenderVertex),4096U) +
        align_up(mesh.indices.size()*sizeof(std::uint32_t),4096U) + align_up(mesh.vertices.size(),4096U);
    constexpr std::size_t capacity = 256U*1024U*1024U;
    if (bytes > capacity) return false;
    if (!building_details_.contains(key)) {
        std::size_t used = 0;
        for (const auto& [id,tile] : building_details_) used += tile.bytes;
        while (building_details_.size() >= 128U || used + bytes > capacity) {
            auto victim = building_details_.end();
            for (auto it=building_details_.begin(); it!=building_details_.end(); ++it)
                if (!it->second.active && (victim==building_details_.end() ||
                    it->second.last_used < victim->second.last_used)) victim=it;
            if (victim==building_details_.end()) return false;
            used -= victim->second.bytes;
            retire_default_buffer(victim->second.vertices);
            retire_default_buffer(victim->second.indices);
            retire_default_buffer(victim->second.traffic);
            retire_default_buffer(victim->second.next_vertices);
            retire_default_buffer(victim->second.next_indices);
            retire_default_buffer(victim->second.next_traffic);
            building_details_.erase(victim);
        }
        // Resident and replacement buffers overlap transactionally. A new
        // tile must respect the same explicit transient ceiling as a refresh;
        // otherwise camera motion during a city rebuild could bypass it.
        constexpr std::size_t transient_capacity = capacity + 128U*1024U*1024U;
        std::size_t transient_used = 0;
        for (const auto& [id, resident] : building_details_) {
            (void)id;
            transient_used += resident.bytes + resident.next_bytes;
        }
        if (transient_used + bytes > transient_capacity) return false;
        auto& tile = building_details_[key];
        tile.bytes = bytes;
        tile.traffic_values.resize(mesh.vertices.size(),254U);
        tile.smoke_ranges=industrial_smoke_ranges(mesh.vertices,mesh.indices);
        tile.active = std::find(selected_building_details_.begin(),selected_building_details_.end(),key) != selected_building_details_.end();
        tile.last_used = building_detail_clock_;
    }
    auto& tile = building_details_.at(key);
    const bool replacing = tile.ready && tile.generation != building_detail_generation_;
    if (tile.traffic_values.empty()) {
        if (replacing) {
            // A complete old tile and a complete replacement coexist only
            // during upload. Bound that temporary overlap separately from the
            // 256 MiB resident cache instead of silently counting one copy.
            constexpr std::size_t transient_capacity = capacity + 128U*1024U*1024U;
            std::size_t used = 0;
            for (const auto& [id, resident] : building_details_) {
                (void)id;
                used += resident.bytes + resident.next_bytes;
            }
            if (used + bytes > transient_capacity) return false;
            tile.next_bytes = bytes;
        } else tile.bytes = bytes;
        tile.traffic_values.resize(mesh.vertices.size(),254U);
        auto ranges=industrial_smoke_ranges(mesh.vertices,mesh.indices);
        if (replacing) tile.next_smoke_ranges=std::move(ranges);
        else tile.smoke_ranges=std::move(ranges);
        tile.progress = {};
    }
    const std::array<std::span<const std::byte>,3> sources{
        std::as_bytes(std::span(mesh.vertices)),std::as_bytes(std::span(mesh.indices)),
        std::as_bytes(std::span(tile.traffic_values))};
    const std::array<std::unique_ptr<Dx12Buffer>*,3> buffers = replacing ?
        std::array<std::unique_ptr<Dx12Buffer>*,3>{&tile.next_vertices,&tile.next_indices,&tile.next_traffic} :
        std::array<std::unique_ptr<Dx12Buffer>*,3>{&tile.vertices,&tile.indices,&tile.traffic};
    begin_prewarm_frame();
    // Share the renderer's six-resource limit and a short CPU allocation budget.
    // Requiring three separate frames for a tiny tile cannot keep up with pan.
    const auto allocation_started = std::chrono::steady_clock::now();
    bool allocated = false;
    for (std::size_t i=0;i<3;++i) {
        if (sources[i].empty() || *buffers[i]) continue;
        if (prewarm_external_resource_creations_this_frame_ + prewarm_default_allocations_this_frame_ +
            prewarm_upload_creations_this_frame_ >= staged_resource_creation_limit) return false;
        // Do not borrow an arbitrarily oversized retired city buffer: the
        // tile cache's byte bound must also bound actual GPU allocations.
        auto created = create_buffer({align_up(sources[i].size(),4096U),false});
        buffers[i]->reset(static_cast<Dx12Buffer*>(created.release()));
        ++prewarm_default_allocations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += (*buffers[i])->size_bytes();
        allocated = true;
        if (std::chrono::steady_clock::now()-allocation_started >= std::chrono::milliseconds(1)) return false;
    }
    if (allocated) return false;
    for (std::size_t i=0;i<3 && budget;++i) {
        const auto count = std::min(budget,sources[i].size()-tile.progress[i]);
        if (!count) continue;
        std::size_t staging_capacity=0;
        if (!checked_upload_capacity(count,staging_capacity)) return false;
        const bool creates = std::none_of(reusable_upload_buffers_.begin(),reusable_upload_buffers_.end(),
            [=](const auto& b) { return b->size_bytes()>=staging_capacity; });
        if (creates && prewarm_external_resource_creations_this_frame_ + prewarm_default_allocations_this_frame_ +
            prewarm_upload_creations_this_frame_ >= staged_resource_creation_limit) return false;
        queue_default_upload(**buffers[i],sources[i].subspan(tile.progress[i],count),tile.progress[i],true);
        if (creates) ++prewarm_upload_creations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += staging_capacity;
        tile.progress[i] += count;
        budget -= count;
        frame_metrics_.last_upload_bytes += count;
    }
    for (std::size_t i=0;i<3;++i) if (tile.progress[i]!=sources[i].size()) return false;
    tile.count = static_cast<std::uint32_t>(mesh.indices.size());
    if (replacing) {
        retire_default_buffer(tile.vertices);
        retire_default_buffer(tile.indices);
        retire_default_buffer(tile.traffic);
        tile.vertices = std::move(tile.next_vertices);
        tile.indices = std::move(tile.next_indices);
        tile.traffic = std::move(tile.next_traffic);
        tile.smoke_ranges = std::move(tile.next_smoke_ranges);
        tile.bytes = tile.next_bytes;
        tile.next_bytes = 0;
    }
    tile.ready = true;
    tile.generation = building_detail_generation_;
    tile.traffic_values.clear();
    ++building_detail_revision_;
    return true;
}

void Dx12Renderer::set_authored_building_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    ++authored_visibility_revision_;
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        retire_default_buffer(authored_building_vertex_buffer_);
        retire_default_buffer(authored_building_index_buffer_);
        retire_default_buffer(authored_building_traffic_buffer_);
        authored_building_index_count_ = 0U;
        authored_visibility_ranges_.clear();
        authored_smoke_ranges_.clear();
        authored_spatial_cache_.clear();
        authored_stable_indices_.clear();
    authored_stable_indices_.clear();
        authored_building_used_bytes_ = 0U;
        authored_vertex_delta_.clear(); authored_index_delta_.clear(); authored_traffic_delta_.clear();
        return;
    }

    const auto spatial_started = std::chrono::steady_clock::now();
    auto spatial = authored_spatial_cache_.update(mesh, authored_vertex_delta_.contents(), full_spatial_rebuilds_);
    authored_upload_metrics_.spatial_reused += authored_spatial_cache_.reused;
    authored_upload_metrics_.spatial_rebuilt += authored_spatial_cache_.rebuilt;
    const auto vertex_bytes = std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
    const auto ordered_indices=stable_authored_indices_ ? authored_stable_indices_.update(spatial) :
        std::span<const std::uint32_t>(spatial.indices);
    const auto index_bytes = std::as_bytes(ordered_indices);
    authored_smoke_ranges_=industrial_smoke_ranges(mesh.vertices,ordered_indices);
    authored_upload_metrics_.spatial_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - spatial_started).count();
    const std::vector<std::uint8_t> traffic_values(mesh.vertices.size(), 254U);
    const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
    const auto capacity_for = [](std::size_t bytes) {
        return align_up(std::max<std::size_t>(4096U, bytes + bytes / 4U), 4096U);
    };
    const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer,
        UploadDeltaTracker& tracker, std::span<const std::byte> data) {
        const bool replaced = !buffer || buffer->cpu_visible() || buffer->size_bytes() < data.size();
        if (replaced) replace_default_buffer(buffer, capacity_for(data.size()));
        const auto ranges = stable_authored_indices_ ? tracker.update_ranges(data, replaced || full_authored_uploads_) :
            std::vector<UploadRange>{tracker.update(data, replaced || full_authored_uploads_)};
        for (const auto& range : ranges) {
            if (range.bytes != 0) {
                // The mirror includes earlier queued deltas; preserve them.
                queue_default_upload(*buffer, data.subspan(range.offset, range.bytes), range.offset,
                    !full_authored_uploads_);
            }
            authored_upload_metrics_.transferred += range.bytes;
            frame_metrics_.last_upload_bytes += range.bytes;
        }
        authored_upload_metrics_.requested += data.size();
    };
    upload(authored_building_vertex_buffer_, authored_vertex_delta_, vertex_bytes);
    upload(authored_building_index_buffer_, authored_index_delta_, index_bytes);
    upload(authored_building_traffic_buffer_, authored_traffic_delta_, traffic_bytes);
    authored_visibility_ranges_ = std::move(spatial.ranges);
    ++authored_upload_metrics_.updates;
    authored_building_index_count_ = static_cast<std::uint32_t>(mesh.indices.size());
    authored_building_used_bytes_ = vertex_bytes.size_bytes() + index_bytes.size_bytes() +
        traffic_bytes.size_bytes();
    ++frame_metrics_.rebuild_count;
}

bool Dx12Renderer::verify_authored_uploads() {
    const std::array<Dx12Buffer*, 3> buffers{authored_building_vertex_buffer_.get(),
        authored_building_index_buffer_.get(), authored_building_traffic_buffer_.get()};
    const std::array<std::span<const std::byte>, 3> expected{authored_vertex_delta_.contents(),
        authored_index_delta_.contents(), authored_traffic_delta_.contents()};
    return verify_buffer_uploads(buffers, expected);
}

bool Dx12Renderer::verify_staged_metro_uploads(const MetroOverviewMesh& overview) {
    const auto& slot = staged_metro_overview_;
    if (slot.content_hash != overview.content_hash) return false;
    auto traffic = overview.overlay.structural_values;
    traffic.resize(overview.overlay.vertices.size(), 0U);
    const std::array<Dx12Buffer*, 6> buffers{slot.terrain_vertices.get(), slot.terrain_indices.get(),
        slot.terrain_visual.get(), slot.overlay_vertices.get(), slot.overlay_indices.get(),
        slot.overlay_traffic.get()};
    const std::array<std::span<const std::byte>, 6> expected{
        std::as_bytes(std::span(overview.terrain.vertices)), std::as_bytes(std::span(overview.terrain.indices)),
        std::as_bytes(std::span(overview.terrain_visual)), std::as_bytes(std::span(overview.overlay.vertices)),
        std::as_bytes(std::span(overview.overlay.indices)), std::as_bytes(std::span(traffic))};
    return verify_buffer_uploads(buffers, expected);
}

bool Dx12Renderer::verify_buffer_uploads(std::span<Dx12Buffer* const> buffers,
    std::span<const std::span<const std::byte>> expected) {
    if (!initialized_ || !pending_default_copies_.empty()) return false;
    wait_idle();
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    throw_if_failed(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
        IID_PPV_ARGS(&allocator)), "Create upload verification allocator");
    throw_if_failed(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        allocator.Get(), nullptr, IID_PPV_ARGS(&commands)), "Create upload verification list");
    std::vector<ComPtr<ID3D12Resource>> readback(buffers.size());
    for (std::size_t i = 0; i < buffers.size(); ++i) {
        if (expected[i].empty()) continue;
        if (!buffers[i] || !default_resident_.contains(buffers[i]->native_resource())) return false;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = expected[i].size(); desc.Height = 1;
        desc.DepthOrArraySize = 1; desc.MipLevels = 1;
        desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        throw_if_failed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback[i])),
            "Create upload verification readback");
        // GENERIC_READ includes COPY_SOURCE; restore/transition is unnecessary.
        commands->CopyBufferRegion(readback[i].Get(), 0, buffers[i]->native_resource(), 0, expected[i].size());
    }
    throw_if_failed(commands->Close(), "Close upload verification list");
    ID3D12CommandList* lists[]{commands.Get()};
    command_queue_->ExecuteCommandLists(1, lists);
    wait_idle();
    bool matches = true;
    for (std::size_t i = 0; i < buffers.size(); ++i) {
        if (expected[i].empty()) continue;
        D3D12_RANGE range{0, expected[i].size()};
        void* data = nullptr;
        throw_if_failed(readback[i]->Map(0, &range, &data), "Map upload verification");
        matches = matches && std::memcmp(data, expected[i].data(), expected[i].size()) == 0;
        D3D12_RANGE written{0, 0}; readback[i]->Unmap(0, &written);
    }
    return matches;
}

void Dx12Renderer::set_water_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    pending_water_ = mesh;
    ++water_revision_;
}

void Dx12Renderer::set_rail_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    pending_rail_ = mesh;
    ++rail_revision_;
}

void Dx12Renderer::set_rail_train_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    pending_rail_train_ = mesh;
    ++rail_train_revision_;
}

void Dx12Renderer::set_rail_train_mesh(RoadRenderMesh&& mesh) {
    if (!initialized_) return;
    pending_rail_train_ = std::move(mesh);
    ++rail_train_revision_;
}

void Dx12Renderer::set_player_ui_mesh(const ui::PlayerUiMesh& mesh) {
    if (!initialized_) throw std::logic_error("UI mesh upload requires an initialized renderer");
    if (mesh.font_atlas && (!ui_font_texture_ || mesh.font_atlas->generation != ui_font_generation_)) {
        upload_ui_font_atlas(*mesh.font_atlas);
    }
    if (mesh.icon_atlas && (!ui_icon_texture_ || mesh.icon_atlas->content_hash != ui_icon_content_hash_)) {
        upload_ui_icon_atlas(*mesh.icon_atlas);
    }
    pending_ui_ = mesh;
    ++ui_revision_;
}

void Dx12Renderer::upload_ui_font_atlas(const ui::UiFontAtlas& atlas) {
    if (!device_ || atlas.width == 0U || atlas.height == 0U || atlas.pixels.empty()) return;
    wait_idle();
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = atlas.width;
    texture_desc.Height = atlas.height;
    texture_desc.DepthOrArraySize = 1U;
    texture_desc.MipLevels = 1U;
    texture_desc.Format = DXGI_FORMAT_R8_UNORM;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), "CreateCommittedResource(UI font)");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0U; UINT64 row_size = 0U; UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, 1U, 0U, &footprint, &rows, &row_size, &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{}; upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC upload_desc{}; upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    upload_desc.Width = upload_size; upload_desc.Height = 1U; upload_desc.DepthOrArraySize = 1U;
    upload_desc.MipLevels = 1U; upload_desc.SampleDesc.Count = 1U; upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> upload;
    throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)), "CreateCommittedResource(UI font upload)");
    std::byte* mapped = nullptr; D3D12_RANGE no_read{0, 0};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)), "Map(UI font upload)");
    const auto source_pitch = static_cast<std::size_t>(atlas.width);
    for (UINT row = 0U; row < rows; ++row) {
        const auto source_offset = static_cast<std::size_t>(row) * source_pitch;
        const auto destination_offset = static_cast<std::size_t>(footprint.Offset) +
            static_cast<std::size_t>(row) * footprint.Footprint.RowPitch;
        std::memcpy(mapped + destination_offset, atlas.pixels.data() + source_offset, source_pitch);
    }
    upload->Unmap(0U, nullptr);
    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset UI font allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), nullptr), "Reset UI font command list");
    D3D12_TEXTURE_COPY_LOCATION destination{}; destination.pResource = texture.Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; destination.SubresourceIndex = 0U;
    D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload.Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = footprint;
    command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture.Get(); barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close UI font command list");
    ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1U, lists); wait_idle();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1U;
    device_->CreateShaderResourceView(texture.Get(), &srv,
        ui_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    ui_font_texture_ = std::move(texture); ui_font_generation_ = atlas.generation;
    ++frame_metrics_.resource_creations_ui;
}

void Dx12Renderer::upload_ui_icon_atlas(const ui::UiIconAtlas& atlas) {
    const auto page_count = static_cast<std::size_t>(atlas.page_count);
    const auto page_bytes = static_cast<std::size_t>(atlas.width) * atlas.height;
    if (!device_ || !ui_texture_heap_ || atlas.width == 0U || atlas.height == 0U ||
        page_count == 0U || page_count > std::numeric_limits<UINT16>::max() ||
        page_bytes > std::numeric_limits<std::size_t>::max() / page_count ||
        atlas.pixels.size() < page_bytes * page_count) {
        core::log(core::LogLevel::Warning,
            "UI icon atlas is invalid; keeping the safe null icon descriptor");
        return;
    }

    wait_idle();
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = atlas.width;
    texture_desc.Height = atlas.height;
    texture_desc.DepthOrArraySize = static_cast<UINT16>(page_count);
    texture_desc.MipLevels = 1U;
    texture_desc.Format = DXGI_FORMAT_R8_UNORM;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_HEAP_PROPERTIES default_heap{};
    default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> texture;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
        &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)),
        "CreateCommittedResource(UI icons)");

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(page_count);
    std::vector<UINT> rows(page_count);
    std::vector<UINT64> row_sizes(page_count);
    UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, static_cast<UINT>(page_count), 0U,
        footprints.data(), rows.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{};
    upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC upload_desc{};
    upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    upload_desc.Width = upload_size;
    upload_desc.Height = 1U;
    upload_desc.DepthOrArraySize = 1U;
    upload_desc.MipLevels = 1U;
    upload_desc.SampleDesc.Count = 1U;
    upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload;
    throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE,
        &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)),
        "CreateCommittedResource(UI icon upload)");
    std::byte* mapped = nullptr;
    const D3D12_RANGE no_read{0U, 0U};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
        "Map(UI icon upload)");
    for (std::size_t page = 0U; page < page_count; ++page) {
        for (UINT row = 0U; row < rows[page]; ++row) {
            const auto source_offset = page * page_bytes +
                static_cast<std::size_t>(row) * atlas.width;
            const auto destination_offset = static_cast<std::size_t>(footprints[page].Offset) +
                static_cast<std::size_t>(row) * footprints[page].Footprint.RowPitch;
            std::memcpy(mapped + destination_offset,
                atlas.pixels.data() + source_offset, atlas.width);
        }
    }
    upload->Unmap(0U, nullptr);

    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset UI icon allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), nullptr),
        "Reset UI icon command list");
    for (std::size_t page = 0U; page < page_count; ++page) {
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = texture.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = static_cast<UINT>(page);
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = upload.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint = footprints[page];
        command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close UI icon command list");
    ID3D12CommandList* lists[]{command_list_.Get()};
    command_queue_->ExecuteCommandLists(1U, lists);
    wait_idle();

    auto descriptor = ui_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    descriptor.ptr += ui_srv_descriptor_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MipLevels = 1U;
    srv.Texture2DArray.ArraySize = static_cast<UINT>(page_count);
    device_->CreateShaderResourceView(texture.Get(), &srv, descriptor);
    ui_icon_texture_ = std::move(texture);
    ui_icon_content_hash_ = atlas.content_hash;
    ui_icon_atlas_pages_ = static_cast<std::uint32_t>(page_count);
    ui_icon_atlas_bytes_ = page_bytes * page_count;
    ++frame_metrics_.resource_creations_ui;
    core::log_format(core::LogLevel::Info,
        "UI icon atlas uploaded: {} pages, {} bytes, one shared descriptor",
        ui_icon_atlas_pages_, ui_icon_atlas_bytes_);
}

void Dx12Renderer::update_metro_ground_fallback(const MetroOverviewMesh& overview) {
    if (!initialized_) throw std::logic_error("metro ground fallback upload requires an initialized renderer");
    upload_metro_overview(metro_ground_fallback_, overview);
}

void Dx12Renderer::set_rail_mesh(RoadRenderMesh&& mesh) {
    if (!initialized_) return;
    pending_rail_ = std::move(mesh);
    ++rail_revision_;
}

void Dx12Renderer::update_metro_overview(const MetroOverviewMesh& overview) {
    if (!initialized_) throw std::logic_error("metro overview upload requires an initialized renderer");
    upload_metro_overview(metro_overview_, overview);
}

bool Dx12Renderer::stage_metro_overview(
    const MetroOverviewMesh& overview, std::size_t upload_budget_bytes,
    bool* capacity_rejected, std::size_t* uploaded_bytes) {
    if (capacity_rejected != nullptr) *capacity_rejected = false;
    if (uploaded_bytes != nullptr) *uploaded_bytes = 0U;
    if (!initialized_ || upload_budget_bytes == 0U) return false;
    begin_prewarm_frame();
    auto& slot = staged_metro_overview_;
    if (slot.staging_content_hash != overview.content_hash) {
        cancel_staged_metro_overview();
        slot.staging_content_hash = overview.content_hash;
        slot.staging_traffic = overview.overlay.structural_values;
        slot.staging_traffic.resize(overview.overlay.vertices.size(), 0U);
    }
    if (slot.content_hash == overview.content_hash && slot.terrain_vertices) return true;
    // An incomplete snapshot must never be activated, including an empty input.
    if (overview.terrain.vertices.empty() || overview.terrain.indices.empty()) return false;
    const std::array<std::span<const std::byte>, 6U> sources{
        std::as_bytes(std::span(overview.terrain.vertices)),
        std::as_bytes(std::span(overview.terrain.indices)),
        std::as_bytes(std::span(overview.terrain_visual)),
        std::as_bytes(std::span(overview.overlay.vertices)),
        std::as_bytes(std::span(overview.overlay.indices)),
        std::as_bytes(std::span(slot.staging_traffic))};
    const std::array<std::unique_ptr<Dx12Buffer>*, 6U> slots{
        &slot.terrain_vertices, &slot.terrain_indices, &slot.terrain_visual,
        &slot.overlay_vertices, &slot.overlay_indices, &slot.overlay_traffic};
    std::size_t total_buffer_bytes = 0U, untracked = 0U;
    const auto reject = [&] {
        if (capacity_rejected != nullptr) *capacity_rejected = true;
        ++prewarm_capacity_rejections_;
        return false;
    };
    if (!checked_sum({frame_metrics_.live_default_bytes, frame_metrics_.retired_default_bytes,
            frame_metrics_.pooled_default_bytes, frame_metrics_.pooled_upload_bytes,
            frame_metrics_.pending_upload_bytes, frame_metrics_.in_flight_upload_bytes},
            total_buffer_bytes) ||
        !staged_untracked_default_bytes(untracked) ||
        !checked_add(total_buffer_bytes, untracked, total_buffer_bytes)) return reject();
    const auto fits = [&](std::size_t capacity) {
        std::size_t projected = 0U;
        return checked_sum({total_buffer_bytes, prewarm_reserved_bytes_this_frame_, capacity},
            projected) && projected <= prewarm_memory_limit_;
    };
    const auto creation_slots = [&] {
        return staged_resource_creation_limit - std::min(staged_resource_creation_limit,
            prewarm_external_resource_creations_this_frame_ +
            prewarm_default_allocations_this_frame_ + prewarm_upload_creations_this_frame_);
    };
    bool allocated = false;
    // Allocate incrementally too: a busy frame must not require all six free slots.
    for (std::size_t index = 0U; index < slots.size(); ++index) {
        if (sources[index].empty() || *slots[index]) continue;
        if (creation_slots() == 0U) return false;
        std::size_t capacity = 0U;
        if (!checked_aligned_capacity(sources[index].size(), false, capacity) ||
            !fits(capacity)) return reject();
        replace_default_buffer(*slots[index], capacity);
        ++prewarm_default_allocations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += capacity;
        allocated = true;
    }
    // Separate allocation from copying and share the road staging creation limit.
    if (allocated || prewarm_default_allocations_this_frame_ != 0U) return false;
    std::size_t uploaded = 0U;
    for (std::size_t index = 0U; index < slots.size(); ++index) {
        auto& progress = slot.staged_bytes[index];
        const auto count = std::min(sources[index].size() - progress, upload_budget_bytes - uploaded);
        if (count == 0U) continue;
        std::size_t capacity = 0U;
        if (!checked_upload_capacity(count, capacity) || !fits(capacity)) return reject();
        const bool creates_upload = std::none_of(reusable_upload_buffers_.begin(),
            reusable_upload_buffers_.end(), [capacity](const auto& buffer) {
                return buffer->size_bytes() >= capacity;
            });
        if (creates_upload && creation_slots() == 0U) return false;
        // Preserve earlier chunks queued for the same destination in this frame.
        queue_default_upload(**slots[index], sources[index].subspan(progress, count), progress, true);
        if (creates_upload) ++prewarm_upload_creations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += capacity;
        progress += count;
        uploaded += count;
        frame_metrics_.last_upload_bytes += count;
        if (uploaded_bytes != nullptr) *uploaded_bytes = uploaded;
    }
    for (std::size_t index = 0U; index < sources.size(); ++index) {
        if (slot.staged_bytes[index] != sources[index].size()) return false;
    }
    slot.terrain_index_count = static_cast<std::uint32_t>(overview.terrain.indices.size());
    slot.water_index_begin = overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    slot.overlay_index_count = static_cast<std::uint32_t>(overview.overlay.indices.size());
    slot.bounds = overview.bounds;
    slot.used_bytes = 0U;
    for (const auto& source : sources) slot.used_bytes += source.size();
    slot.content_hash = overview.content_hash;
    slot.staging_traffic.clear();
    ++frame_metrics_.rebuild_count;
    return true;
}

bool Dx12Renderer::activate_staged_metro_overview(std::uint64_t content_hash) {
    if (staged_metro_overview_.content_hash != content_hash ||
        !staged_metro_overview_.terrain_vertices) return false;
    const auto retire = [this](std::unique_ptr<Dx12Buffer>& slot) { retire_default_buffer(slot); };
    retire(metro_overview_.terrain_vertices);
    retire(metro_overview_.terrain_indices);
    retire(metro_overview_.terrain_visual);
    retire(metro_overview_.overlay_vertices);
    retire(metro_overview_.overlay_indices);
    retire(metro_overview_.overlay_traffic);
    metro_overview_ = std::move(staged_metro_overview_);
    staged_metro_overview_ = {};
    return true;
}

void Dx12Renderer::cancel_staged_metro_overview() noexcept {
    const auto retire = [this](std::unique_ptr<Dx12Buffer>& slot) { retire_default_buffer(slot); };
    retire(staged_metro_overview_.terrain_vertices);
    retire(staged_metro_overview_.terrain_indices);
    retire(staged_metro_overview_.terrain_visual);
    retire(staged_metro_overview_.overlay_vertices);
    retire(staged_metro_overview_.overlay_indices);
    retire(staged_metro_overview_.overlay_traffic);
    staged_metro_overview_ = {};
}

void Dx12Renderer::upload_metro_overview(
    GpuMetroOverview& slot, const MetroOverviewMesh& overview) {
    if (slot.content_hash == overview.content_hash && slot.terrain_vertices &&
        slot.terrain_index_count == static_cast<std::uint32_t>(overview.terrain.indices.size())) return;
    auto clear_slot = [this](std::unique_ptr<Dx12Buffer>& slot) {
        retire_default_buffer(slot);
    };
    if (overview.terrain.vertices.empty() || overview.terrain.indices.empty()) {
        clear_slot(slot.terrain_vertices);
        clear_slot(slot.terrain_indices);
        clear_slot(slot.terrain_visual);
        clear_slot(slot.overlay_vertices);
        clear_slot(slot.overlay_indices);
        clear_slot(slot.overlay_traffic);
        slot = {};
        slot.content_hash = overview.content_hash;
        return;
    }
    const auto terrain_vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(overview.terrain.vertices.data()),
        overview.terrain.vertices.size() * sizeof(TerrainRenderVertex));
    const auto terrain_index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(overview.terrain.indices.data()),
        overview.terrain.indices.size() * sizeof(std::uint32_t));
    const auto terrain_visual_bytes = std::as_bytes(std::span<const std::uint8_t>(overview.terrain_visual));
    const auto terrain_vertex_capacity = align_up(std::max<std::size_t>(4096U, terrain_vertex_bytes.size_bytes()), 4096U);
    const auto terrain_index_capacity = align_up(std::max<std::size_t>(4096U, terrain_index_bytes.size_bytes()), 4096U);
    const auto terrain_visual_capacity = align_up(std::max<std::size_t>(4096U, terrain_visual_bytes.size_bytes()), 4096U);
    if (!slot.terrain_vertices || slot.terrain_vertices->size_bytes() < terrain_vertex_bytes.size_bytes()) {
        replace_default_buffer(slot.terrain_vertices, terrain_vertex_capacity);
    }
    if (!slot.terrain_indices || slot.terrain_indices->size_bytes() < terrain_index_bytes.size_bytes()) {
        replace_default_buffer(slot.terrain_indices, terrain_index_capacity);
    }
    if (!slot.terrain_visual || slot.terrain_visual->size_bytes() < terrain_visual_bytes.size_bytes()) {
        replace_default_buffer(slot.terrain_visual, terrain_visual_capacity);
    }
    queue_default_upload(*slot.terrain_vertices, terrain_vertex_bytes);
    queue_default_upload(*slot.terrain_indices, terrain_index_bytes);
    queue_default_upload(*slot.terrain_visual, terrain_visual_bytes);
    slot.terrain_index_count = static_cast<std::uint32_t>(overview.terrain.indices.size());
    slot.water_index_begin = overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    slot.used_bytes = terrain_vertex_bytes.size_bytes() + terrain_index_bytes.size_bytes() + terrain_visual_bytes.size_bytes();

    if (!overview.overlay.vertices.empty() && !overview.overlay.indices.empty()) {
        auto traffic = overview.overlay.structural_values;
        if (traffic.size() < overview.overlay.vertices.size()) traffic.resize(overview.overlay.vertices.size(), 0U);
        const auto overlay_vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(overview.overlay.vertices.data()),
            overview.overlay.vertices.size() * sizeof(RoadRenderVertex));
        const auto overlay_index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(overview.overlay.indices.data()),
            overview.overlay.indices.size() * sizeof(std::uint32_t));
        const auto overlay_traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic));
        const auto overlay_vertex_capacity = align_up(std::max<std::size_t>(4096U, overlay_vertex_bytes.size_bytes()), 4096U);
        const auto overlay_index_capacity = align_up(std::max<std::size_t>(4096U, overlay_index_bytes.size_bytes()), 4096U);
        const auto overlay_traffic_capacity = align_up(std::max<std::size_t>(4096U, overlay_traffic_bytes.size_bytes()), 4096U);
        if (!slot.overlay_vertices || slot.overlay_vertices->size_bytes() < overlay_vertex_bytes.size_bytes()) {
            replace_default_buffer(slot.overlay_vertices, overlay_vertex_capacity);
        }
        if (!slot.overlay_indices || slot.overlay_indices->size_bytes() < overlay_index_bytes.size_bytes()) {
            replace_default_buffer(slot.overlay_indices, overlay_index_capacity);
        }
        if (!slot.overlay_traffic || slot.overlay_traffic->size_bytes() < overlay_traffic_bytes.size_bytes()) {
            replace_default_buffer(slot.overlay_traffic, overlay_traffic_capacity);
        }
        queue_default_upload(*slot.overlay_vertices, overlay_vertex_bytes);
        queue_default_upload(*slot.overlay_indices, overlay_index_bytes);
        queue_default_upload(*slot.overlay_traffic, overlay_traffic_bytes);
        slot.overlay_index_count = static_cast<std::uint32_t>(overview.overlay.indices.size());
        slot.used_bytes += overlay_vertex_bytes.size_bytes() + overlay_index_bytes.size_bytes() + overlay_traffic_bytes.size_bytes();
    } else {
        clear_slot(slot.overlay_vertices);
        clear_slot(slot.overlay_indices);
        clear_slot(slot.overlay_traffic);
        slot.overlay_index_count = 0U;
    }
    slot.bounds = overview.bounds;
    slot.content_hash = overview.content_hash;
    frame_metrics_.last_upload_bytes += slot.used_bytes;
    ++frame_metrics_.rebuild_count;
}

void Dx12Renderer::release_render_targets() noexcept {
    for (auto& target : render_targets_) target.Reset();
}

void Dx12Renderer::release_post_process_resources() noexcept {
    hdr_scene_target_.Reset();
    water_scene_copy_.Reset();
    ssao_target_.Reset();
    for (auto& target : temporal_targets_) target.Reset();
    bloom_half_target_.Reset();
    bloom_quarter_target_.Reset();
    photo_prepared_target_.Reset();
    photo_far_target_.Reset();
    photo_near_target_.Reset();
    post_process_rtv_heap_.Reset();
    for (auto& heap : post_process_srv_heaps_) heap.Reset();
    post_process_rtv_descriptor_size_ = 0U;
    post_process_srv_descriptor_size_ = 0U;
    temporal_history_valid_ = false;
}

void Dx12Renderer::retire_default_buffer(std::unique_ptr<Dx12Buffer>& buffer) {
    if (!buffer) return;
    if (buffer->cpu_visible()) {
        throw std::logic_error("UPLOAD heap buffer cannot enter the DEFAULT buffer retirement pool");
    }
    // A copy queued earlier in this CPU frame has not received a fence yet.
    // Cancel it before the destination can be pooled or destroyed; otherwise
    // flush_default_uploads would retain a dangling raw destination pointer.
    cancel_pending_default_uploads(buffer->native_resource());
    const auto resident = default_resident_.find(buffer->native_resource());
    const bool generic_read_state = resident != default_resident_.end();
    if (generic_read_state) {
        default_resident_bytes_ -= resident->second;
        default_resident_.erase(resident);
    }
    if (!generic_read_state) {
        // A new DEFAULT resource whose first upload was cancelled is still in
        // COPY_DEST state. Do not mix it into the GENERIC_READ reuse pool.
        buffer.reset();
        return;
    }
    const auto last_submitted = next_fence_value_ == 0U ? 0U : next_fence_value_ - 1U;
    const auto completed = fence_ ? fence_->GetCompletedValue() : UINT64_MAX;
    if (last_submitted == 0U || last_submitted <= completed) {
        reusable_default_buffers_.push_back(std::move(buffer));
    } else {
        retired_default_buffers_.push_back({last_submitted, std::move(buffer)});
    }
}

void Dx12Renderer::collect_retired_default_buffers() {
    const auto completed = fence_ ? fence_->GetCompletedValue() : UINT64_MAX;
    for (auto iterator = retired_default_buffers_.begin(); iterator != retired_default_buffers_.end();) {
        if (iterator->fence_value == 0U || iterator->fence_value <= completed) {
            if (iterator->buffer->cpu_visible()) {
                throw std::logic_error("UPLOAD heap buffer found in the DEFAULT buffer retirement queue");
            }
            reusable_default_buffers_.push_back(std::move(iterator->buffer));
            iterator = retired_default_buffers_.erase(iterator);
        } else {
            ++iterator;
        }
    }
    // Retain only a bounded residency high-water mark. Terrain page buffers are
    // deliberately similar in size, so this absorbs normal page churn without
    // keeping VRAM proportional to every location the player has visited.
    constexpr std::size_t maximum_pool_buffers = 768U;
    constexpr std::size_t maximum_pool_bytes = 96U * 1024U * 1024U;
    std::size_t pooled_bytes = 0U;
    for (const auto& item : reusable_default_buffers_) pooled_bytes += static_cast<std::size_t>(item->size_bytes());
    while (reusable_default_buffers_.size() > maximum_pool_buffers || pooled_bytes > maximum_pool_bytes) {
        const auto largest = std::max_element(reusable_default_buffers_.begin(), reusable_default_buffers_.end(),
            [](const auto& left, const auto& right) { return left->size_bytes() < right->size_bytes(); });
        if (largest == reusable_default_buffers_.end()) break;
        pooled_bytes -= static_cast<std::size_t>((*largest)->size_bytes());
        reusable_default_buffers_.erase(largest);
    }
}

void Dx12Renderer::wait_for_frame(std::uint32_t frame) {
    const auto value = fence_values_[frame];
    if (value == 0 || fence_->GetCompletedValue() >= value) return;
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion");
    wait_for_gpu_fence("Frame fence");
}

void Dx12Renderer::replace_default_buffer(std::unique_ptr<Dx12Buffer>& slot, std::size_t capacity) {
    retire_default_buffer(slot);
    auto best = reusable_default_buffers_.end();
    for (auto iterator = reusable_default_buffers_.begin(); iterator != reusable_default_buffers_.end(); ++iterator) {
        if ((*iterator)->cpu_visible()) {
            throw std::logic_error("UPLOAD heap buffer found in the reusable DEFAULT buffer pool");
        }
        if ((*iterator)->size_bytes() < capacity) continue;
        if (best == reusable_default_buffers_.end() || (*iterator)->size_bytes() < (*best)->size_bytes()) best = iterator;
    }
    if (best != reusable_default_buffers_.end()) {
        slot = std::move(*best);
        reusable_default_buffers_.erase(best);
        // Recycled DEFAULT buffers completed their prior GENERIC_READ use.
        // Preserve that state so the next upload transitions to COPY_DEST.
        record_default_resident(slot->native_resource(), slot->size_bytes());
        return;
    }
    auto buffer = create_buffer({capacity, false});
    slot.reset(static_cast<Dx12Buffer*>(buffer.release()));
}

void Dx12Renderer::cancel_pending_default_uploads(ID3D12Resource* destination) {
    if (destination == nullptr) return;
    if (pending_default_copies_.size() != pending_default_staging_.size()) {
        throw std::logic_error("DEFAULT upload copy/staging queues are out of sync");
    }
    for (std::size_t index = 0U; index < pending_default_copies_.size();) {
        if (pending_default_copies_[index].destination != destination) {
            ++index;
            continue;
        }
        reusable_upload_buffers_.push_back(std::move(pending_default_staging_[index]));
        pending_default_copies_.erase(pending_default_copies_.begin() + static_cast<std::ptrdiff_t>(index));
        pending_default_staging_.erase(pending_default_staging_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void Dx12Renderer::queue_default_upload(Dx12Buffer& dest, std::span<const std::byte> data,
    std::size_t destination_offset, bool preserve_pending) {
    if (data.empty()) return;
    dest.mark_updated();
    if (dest.cpu_visible()) throw std::logic_error("DEFAULT upload destination must not be CPU-visible");
    if (destination_offset > dest.size_bytes() ||
        data.size_bytes() > dest.size_bytes() - destination_offset)
        throw std::out_of_range("DEFAULT upload exceeds destination capacity");
    // Ordinary updates supersede pending work. The LOD prewarmer explicitly
    // preserves non-overlapping chunks queued for the same destination.
    if (!preserve_pending) cancel_pending_default_uploads(dest.native_resource());
    const auto capacity = align_up(std::max<std::size_t>(256U, data.size_bytes()), 256U);
    auto best = reusable_upload_buffers_.end();
    for (auto iterator = reusable_upload_buffers_.begin(); iterator != reusable_upload_buffers_.end(); ++iterator) {
        if ((*iterator)->size_bytes() < capacity) continue;
        if (best == reusable_upload_buffers_.end() || (*iterator)->size_bytes() < (*best)->size_bytes()) best = iterator;
    }
    std::unique_ptr<Dx12Buffer> staging;
    if (best != reusable_upload_buffers_.end()) {
        staging = std::move(*best);
        reusable_upload_buffers_.erase(best);
        staging->update(data);
    } else {
        const auto owner_category = resource_category_;
        resource_category_ = ResourceCategory::Staging;
        auto created = create_buffer({capacity, true}, data);
        resource_category_ = owner_category;
        staging.reset(static_cast<Dx12Buffer*>(created.release()));
    }
    pending_default_copies_.push_back({dest.native_resource(), staging->native_resource(),
        static_cast<UINT64>(data.size_bytes()), static_cast<UINT64>(destination_offset),
        dest.size_bytes()});
    pending_default_staging_.push_back(std::move(staging));
}

void Dx12Renderer::record_default_resident(ID3D12Resource* resource, UINT64 bytes) {
    const auto [it, inserted] = default_resident_.try_emplace(resource, bytes);
    if (!inserted) {
        default_resident_bytes_ -= it->second;
        it->second = bytes;
    }
    default_resident_bytes_ += bytes;
}

bool Dx12Renderer::verify_resource_pool_accounting() const noexcept {
    UINT64 total = 0;
    for (const auto& [resource, bytes] : default_resident_) total += bytes;
    return total == default_resident_bytes_;
}

void Dx12Renderer::update_resource_pool_metrics() noexcept {
    frame_metrics_.live_default_resources = default_resident_.size();
    frame_metrics_.retired_default_resources = retired_default_buffers_.size();
    frame_metrics_.pooled_default_resources = reusable_default_buffers_.size();
    frame_metrics_.pooled_upload_resources = reusable_upload_buffers_.size();
    frame_metrics_.pending_upload_resources = pending_default_staging_.size();
    frame_metrics_.in_flight_upload_resources = 0U;
    // Residency changes at upload/retirement, not when a frame is presented.
    // Avoid walking every road/terrain allocation twice per rendered frame.
    frame_metrics_.live_default_bytes = static_cast<std::size_t>(default_resident_bytes_);
    frame_metrics_.retired_default_bytes = 0U;
    frame_metrics_.pooled_default_bytes = 0U;
    frame_metrics_.pooled_upload_bytes = 0U;
    frame_metrics_.pending_upload_bytes = 0U;
    frame_metrics_.in_flight_upload_bytes = 0U;
    for (const auto& item : retired_default_buffers_) {
        frame_metrics_.retired_default_bytes += static_cast<std::size_t>(item.buffer->size_bytes());
    }
    for (const auto& item : reusable_default_buffers_) {
        frame_metrics_.pooled_default_bytes += static_cast<std::size_t>(item->size_bytes());
    }
    for (const auto& item : reusable_upload_buffers_) {
        frame_metrics_.pooled_upload_bytes += static_cast<std::size_t>(item->size_bytes());
    }
    for (const auto& item : pending_default_staging_) {
        if (item) frame_metrics_.pending_upload_bytes += static_cast<std::size_t>(item->size_bytes());
    }
    for (const auto& frame_staging : in_flight_default_staging_) {
        for (const auto& item : frame_staging) {
            if (item) {
                ++frame_metrics_.in_flight_upload_resources;
                frame_metrics_.in_flight_upload_bytes += static_cast<std::size_t>(item->size_bytes());
            }
        }
    }
}

void Dx12Renderer::flush_default_uploads() {
    if (pending_default_copies_.empty()) return;
    for (std::size_t i = 0; i < pending_default_copies_.size(); ++i) {
        const auto& copy = pending_default_copies_[i];
        const bool first = i == 0 || pending_default_copies_[i-1].destination != copy.destination;
        const bool last = i+1 == pending_default_copies_.size() || pending_default_copies_[i+1].destination != copy.destination;
        if (first && default_resident_.contains(copy.destination)) {
            D3D12_RESOURCE_BARRIER to_copy{};
            to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            to_copy.Transition.pResource = copy.destination;
            to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_GENERIC_READ;
            to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
            to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            command_list_->ResourceBarrier(1, &to_copy);
        }
        command_list_->CopyBufferRegion(
            copy.destination, copy.destination_offset, copy.source, 0, copy.bytes);
        // Adjacent deltas share one transition pair; copy order is unchanged.
        if (last) {
            D3D12_RESOURCE_BARRIER to_read{};
            to_read.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            to_read.Transition.pResource = copy.destination;
            to_read.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            to_read.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
            to_read.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            command_list_->ResourceBarrier(1, &to_read);
            record_default_resident(copy.destination, copy.destination_capacity);
        }
    }
    pending_default_copies_.clear();
    in_flight_default_staging_[frame_index_] = std::move(pending_default_staging_);
}

void Dx12Renderer::read_gpu_timestamp(std::uint32_t frame) {
    if (!timestamp_pending_[frame] || timestamp_frequency_ == 0U) return;
    const std::size_t offset = static_cast<std::size_t>(frame) * timestamps_per_frame * sizeof(std::uint64_t);
    const D3D12_RANGE range{offset, offset + timestamps_per_frame * sizeof(std::uint64_t)};
    void* mapped = nullptr;
    throw_if_failed(timestamp_readback_->Map(0, &range, &mapped), "Map(timestamp readback)");
    const auto* values = reinterpret_cast<const std::uint64_t*>(static_cast<const std::byte*>(mapped) + offset);
    frame_metrics_.gpu_frame_ms = values[1] >= values[0] ?
        static_cast<double>(values[1] - values[0]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    frame_metrics_.ui_gpu_ms = values[3] >= values[2] ?
        static_cast<double>(values[3] - values[2]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    for (std::size_t phase = 0; phase < 6; ++phase) {
        const auto first = phase == 5 ? 2 : 4 + phase * 2;
        frame_metrics_.gpu_phase_ms[phase] = values[first+1] >= values[first] ?
            static_cast<double>(values[first+1] - values[first]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    }
    const D3D12_RANGE written{0, 0};
    timestamp_readback_->Unmap(0, &written);
    timestamp_pending_[frame] = false;
}

bool Dx12Renderer::request_frame_capture(const std::filesystem::path& path) {
    if (!initialized_ || path.empty() || pending_frame_capture_) return false;
    pending_frame_capture_ = path;
    completed_frame_capture_.reset();
    frame_metrics_.frame_capture_requested = true;
    return true;
}

std::optional<Dx12Renderer::FrameCaptureResult> Dx12Renderer::take_frame_capture_result() {
    auto result = std::move(completed_frame_capture_);
    completed_frame_capture_.reset();
    return result;
}

Dx12Renderer::FrameCaptureResult Dx12Renderer::finish_frame_capture(
    const std::filesystem::path& path,
    ID3D12Resource* final_readback,
    ID3D12Resource* non_ui_readback,
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint,
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t frame_serial,
    FrameMetrics& metrics) {
    FrameCaptureResult result{};
    result.width = width;
    result.height = height;
    result.frame_serial = frame_serial;
    if (!final_readback || !non_ui_readback || width == 0U || height == 0U) {
        result.error = "capture readback is unavailable";
        return result;
    }

    const auto tight_row_bytes = static_cast<std::size_t>(width) * 4U;
    const auto pixel_bytes = tight_row_bytes * static_cast<std::size_t>(height);
    const auto map_end = static_cast<std::size_t>(footprint.Offset) +
        static_cast<std::size_t>(footprint.Footprint.RowPitch) * static_cast<std::size_t>(height);
    const auto read_pixels = [&](ID3D12Resource* readback, std::vector<std::byte>& pixels) -> bool {
        void* mapped = nullptr;
        const D3D12_RANGE read_range{static_cast<SIZE_T>(footprint.Offset), static_cast<SIZE_T>(map_end)};
        if (FAILED(readback->Map(0, &read_range, &mapped)) || !mapped) return false;
        pixels.resize(pixel_bytes);
        const auto* source = static_cast<const std::byte*>(mapped) + footprint.Offset;
        for (std::uint32_t row = 0; row < height; ++row) {
            auto* destination_row = pixels.data() + static_cast<std::size_t>(row) * tight_row_bytes;
            const auto* source_row = source + static_cast<std::size_t>(row) * footprint.Footprint.RowPitch;
            std::memcpy(destination_row, source_row, tight_row_bytes);
            for (std::size_t column = 0; column < tight_row_bytes; column += 4U) {
                std::swap(destination_row[column], destination_row[column + 2U]);
            }
        }
        const D3D12_RANGE written{0, 0};
        readback->Unmap(0, &written);
        return true;
    };

    const auto readback_started = std::chrono::steady_clock::now();
    std::vector<std::byte> final_pixels;
    std::vector<std::byte> non_ui_pixels;
    if (!read_pixels(final_readback, final_pixels) || !read_pixels(non_ui_readback, non_ui_pixels)) {
        metrics.frame_capture_cpu_readback_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readback_started).count();
        result.error = "failed to map capture readback";
        return result;
    }
    result.pixel_hash = hash_pixels(final_pixels);
    result.non_ui_pixel_hash = hash_pixels(non_ui_pixels);
    metrics.frame_capture_cpu_readback_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readback_started).count();

    const auto bmp_write_started = std::chrono::steady_clock::now();
    std::error_code directory_error;
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), directory_error);
    if (directory_error) {
        metrics.frame_capture_bmp_write_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bmp_write_started).count();
        result.error = "failed to create capture directory: " + directory_error.message();
        return result;
    }
    BITMAPFILEHEADER file_header{};
    BITMAPINFOHEADER info_header{};
    file_header.bfType = 0x4D42U;
    file_header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    file_header.bfSize = static_cast<DWORD>(file_header.bfOffBits + final_pixels.size());
    info_header.biSize = sizeof(BITMAPINFOHEADER);
    info_header.biWidth = static_cast<LONG>(width);
    info_header.biHeight = -static_cast<LONG>(height);
    info_header.biPlanes = 1U;
    info_header.biBitCount = 32U;
    info_header.biCompression = BI_RGB;
    info_header.biSizeImage = static_cast<DWORD>(final_pixels.size());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        metrics.frame_capture_bmp_write_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bmp_write_started).count();
        result.error = "failed to open capture output";
        return result;
    }
    stream.write(reinterpret_cast<const char*>(&file_header), sizeof(file_header));
    stream.write(reinterpret_cast<const char*>(&info_header), sizeof(info_header));
    stream.write(reinterpret_cast<const char*>(final_pixels.data()), static_cast<std::streamsize>(final_pixels.size()));
    if (!stream) {
        metrics.frame_capture_bmp_write_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bmp_write_started).count();
        result.error = "failed to write capture output";
        return result;
    }
    metrics.frame_capture_bmp_write_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bmp_write_started).count();
    result.success = true;
    return result;
}

void Dx12Renderer::render_frame() {
    if (!initialized_ || extent_.width == 0 || extent_.height == 0) return;
    const auto rendered_frame_serial = ++frame_serial_;
    const auto cpu_start = std::chrono::steady_clock::now();
    auto cpu_phase_start = cpu_start;
    const auto finish_cpu_phase = [&](std::size_t phase) {
        const auto now = std::chrono::steady_clock::now();
        cpu_phase_ms_[phase] = std::chrono::duration<double, std::milli>(now - cpu_phase_start).count();
        cpu_phase_start = now;
    };
    const auto wait_started = std::chrono::steady_clock::now();
    wait_for_frame(frame_index_);
    frame_metrics_.wait_for_frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_started).count();
    collect_retired_default_buffers();
    for (auto& staging : in_flight_default_staging_[frame_index_]) {
        if (staging) reusable_upload_buffers_.push_back(std::move(staging));
    }
    in_flight_default_staging_[frame_index_].clear();
    constexpr std::size_t maximum_upload_pool_buffers = 512U;
    constexpr std::size_t maximum_upload_pool_bytes = 64U * 1024U * 1024U;
    std::size_t pooled_upload_bytes = 0U;
    for (const auto& item : reusable_upload_buffers_) {
        pooled_upload_bytes += static_cast<std::size_t>(item->size_bytes());
    }
    while (reusable_upload_buffers_.size() > maximum_upload_pool_buffers ||
        pooled_upload_bytes > maximum_upload_pool_bytes) {
        const auto largest = std::max_element(reusable_upload_buffers_.begin(), reusable_upload_buffers_.end(),
            [](const auto& left, const auto& right) { return left->size_bytes() < right->size_bytes(); });
        if (largest == reusable_upload_buffers_.end()) break;
        pooled_upload_bytes -= static_cast<std::size_t>((*largest)->size_bytes());
        reusable_upload_buffers_.erase(largest);
    }
    update_resource_pool_metrics();
    read_gpu_timestamp(frame_index_);
    const auto capture_path = pending_frame_capture_;
    const auto capture_started = std::chrono::steady_clock::now();
    ComPtr<ID3D12Resource> final_capture_readback;
    ComPtr<ID3D12Resource> non_ui_capture_readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT capture_footprint{};
    if (capture_path) {
        frame_metrics_.frame_capture_requested = true;
        const auto creation_started = std::chrono::steady_clock::now();
        const auto source_description = render_targets_[frame_index_]->GetDesc();
        UINT64 readback_bytes = 0U;
        device_->GetCopyableFootprints(&source_description, 0U, 1U, 0U, &capture_footprint,
            nullptr, nullptr, &readback_bytes);
        D3D12_HEAP_PROPERTIES heap_properties{};
        heap_properties.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer_description{};
        buffer_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer_description.Width = readback_bytes;
        buffer_description.Height = 1U;
        buffer_description.DepthOrArraySize = 1U;
        buffer_description.MipLevels = 1U;
        buffer_description.SampleDesc.Count = 1U;
        buffer_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE,
            &buffer_description, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&final_capture_readback)), "CreateCommittedResource(final capture readback)");
        throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE,
            &buffer_description, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&non_ui_capture_readback)), "CreateCommittedResource(non-UI capture readback)");
        frame_metrics_.resource_creations += 2U;
        frame_metrics_.resource_creations_screenshot += 2U;
        frame_metrics_.frame_capture_readback_resources += 2U;
        frame_metrics_.frame_capture_readback_bytes += static_cast<std::size_t>(readback_bytes) * 2U;
        const auto creation_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - creation_started).count();
        frame_metrics_.resource_creation_ms += creation_ms;
        frame_metrics_.frame_capture_readback_creation_ms += creation_ms;
    }
    if (preview_buffer_revisions_[frame_index_] != preview_revision_) {
        auto& vertices = preview_vertex_buffers_[frame_index_];
        auto& indices = preview_index_buffers_[frame_index_];
        auto& traffic = preview_traffic_buffers_[frame_index_];
        if (pending_preview_.vertices.empty() || pending_preview_.indices.empty()) {
            vertices.reset();
            indices.reset();
            traffic.reset();
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_preview_.vertices.data()),
                pending_preview_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_preview_.indices.data()),
                pending_preview_.indices.size() * sizeof(std::uint32_t));
            const std::vector<std::uint8_t> traffic_values(pending_preview_.vertices.size(), 254U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true});
                vertices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true});
                indices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes()), 4096U), true});
                traffic.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            vertices->update(vertex_bytes);
            indices->update(index_bytes);
            traffic->update(traffic_bytes);
        }
        preview_buffer_revisions_[frame_index_] = preview_revision_;
    }
    if (water_buffer_revisions_[frame_index_] != water_revision_) {
        auto& vertices = water_vertex_buffers_[frame_index_];
        auto& indices = water_index_buffers_[frame_index_];
        auto& traffic = water_traffic_buffers_[frame_index_];
        if (pending_water_.vertices.empty() || pending_water_.indices.empty()) {
            vertices.reset(); indices.reset(); traffic.reset();
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_water_.vertices.data()),
                pending_water_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_water_.indices.data()),
                pending_water_.indices.size() * sizeof(std::uint32_t));
            const std::vector<std::uint8_t> traffic_values(pending_water_.vertices.size(), 20U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true});
                vertices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true});
                indices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes()), 4096U), true});
                traffic.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            vertices->update(vertex_bytes); indices->update(index_bytes); traffic->update(traffic_bytes);
        }
        water_buffer_revisions_[frame_index_] = water_revision_;
    }
    if (rail_buffer_revisions_[frame_index_] != rail_revision_) {
        const auto rail_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_upload_performed = true;
        frame_metrics_.rail_upload_revision = rail_revision_;
        auto& vertices = rail_vertex_buffers_[frame_index_];
        auto& indices = rail_index_buffers_[frame_index_];
        auto& traffic = rail_traffic_buffers_[frame_index_];
        if (pending_rail_.vertices.empty() || pending_rail_.indices.empty()) {
            vertices.reset(); indices.reset(); traffic.reset();
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.vertices.data()), pending_rail_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.indices.data()), pending_rail_.indices.size() * sizeof(std::uint32_t));
            auto traffic_values = pending_rail_.structural_values;
            if (traffic_values.size() < pending_rail_.vertices.size()) {
                traffic_values.resize(pending_rail_.vertices.size(), rail_track_visual_code);
            } else if (traffic_values.size() > pending_rail_.vertices.size()) {
                traffic_values.resize(pending_rail_.vertices.size());
            }
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true}); vertices.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true}); indices.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes()), 4096U), true}); traffic.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            vertices->update(vertex_bytes); indices->update(index_bytes); traffic->update(traffic_bytes);
            frame_metrics_.rail_upload_vertices = pending_rail_.vertices.size();
            frame_metrics_.rail_upload_indices = pending_rail_.indices.size();
            frame_metrics_.rail_upload_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() +
                traffic_bytes.size_bytes();
        }
        rail_buffer_revisions_[frame_index_] = rail_revision_;
        frame_metrics_.rail_upload_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - rail_upload_started).count();
    }
    if (rail_train_buffer_revisions_[frame_index_] != rail_train_revision_) {
        const auto rail_train_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_train_upload_performed = true;
        frame_metrics_.rail_train_upload_revision = rail_train_revision_;
        auto& vertices = rail_train_vertex_buffers_[frame_index_];
        auto& indices = rail_train_index_buffers_[frame_index_];
        auto& traffic = rail_train_traffic_buffers_[frame_index_];
        // An empty overlay is suppressed by the draw path below. Keep the
        // three upload buffers alive in that case so a temporarily hidden
        // train can resume without re-creating GPU resources.
        if (!pending_rail_train_.vertices.empty() && !pending_rail_train_.indices.empty()) {
            const auto vertex_bytes = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(pending_rail_train_.vertices.data()),
                pending_rail_train_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(pending_rail_train_.indices.data()),
                pending_rail_train_.indices.size() * sizeof(std::uint32_t));
            std::span<const std::uint8_t> traffic_values = pending_rail_train_.structural_values;
            std::vector<std::uint8_t> fallback_traffic_values;
            if (traffic_values.size() != pending_rail_train_.vertices.size()) {
                fallback_traffic_values = pending_rail_train_.structural_values;
                fallback_traffic_values.resize(pending_rail_train_.vertices.size(),
                    rail_track_visual_code);
                traffic_values = fallback_traffic_values;
            }
            const auto traffic_bytes = std::as_bytes(traffic_values);
            const auto create_dynamic_buffer = [&](std::unique_ptr<Dx12Buffer>& buffer,
                std::size_t size) {
                auto created = create_buffer({align_up(std::max<std::size_t>(4096U, size), 4096U),
                    true});
                buffer.reset(static_cast<Dx12Buffer*>(created.release()));
                ++frame_metrics_.rail_train_upload_resource_creations;
            };
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes())
                create_dynamic_buffer(vertices, vertex_bytes.size_bytes());
            if (!indices || indices->size_bytes() < index_bytes.size_bytes())
                create_dynamic_buffer(indices, index_bytes.size_bytes());
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes())
                create_dynamic_buffer(traffic, traffic_bytes.size_bytes());
            vertices->update(vertex_bytes);
            indices->update(index_bytes);
            traffic->update(traffic_bytes);
            frame_metrics_.rail_train_upload_vertices = pending_rail_train_.vertices.size();
            frame_metrics_.rail_train_upload_indices = pending_rail_train_.indices.size();
            frame_metrics_.rail_train_upload_bytes = vertex_bytes.size_bytes() +
                index_bytes.size_bytes() + traffic_bytes.size_bytes();
            frame_metrics_.rail_train_upload_capacity_bytes =
                static_cast<std::size_t>(vertices->size_bytes()) +
                static_cast<std::size_t>(indices->size_bytes()) +
                static_cast<std::size_t>(traffic->size_bytes());
        }
        rail_train_buffer_revisions_[frame_index_] = rail_train_revision_;
        frame_metrics_.rail_train_upload_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - rail_train_upload_started).count();
    }
    if (ui_buffer_revisions_[frame_index_] != ui_revision_) {
        resource_category_ = ResourceCategory::Ui;
        auto& vertices = ui_vertex_buffers_[frame_index_];
        auto& indices = ui_index_buffers_[frame_index_];
        if (pending_ui_.vertices.empty() || pending_ui_.indices.empty()) {
            vertices.reset();
            indices.reset();
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_ui_.vertices.data()),
                pending_ui_.vertices.size() * sizeof(ui::UiRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_ui_.indices.data()),
                pending_ui_.indices.size() * sizeof(std::uint32_t));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true});
                vertices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) {
                auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true});
                indices.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            vertices->update(vertex_bytes);
            indices->update(index_bytes);
        }
        ui_buffer_revisions_[frame_index_] = ui_revision_;
        resource_category_ = ResourceCategory::Other;
    }
    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset command allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), pipeline_state_.Get()), "Reset command list");
    flush_default_uploads();
    const UINT timestamp_start = frame_index_ * timestamps_per_frame;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start);

    D3D12_RESOURCE_BARRIER scene_to_render{};
    scene_to_render.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    scene_to_render.Transition.pResource = hdr_scene_target_.Get();
    scene_to_render.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    scene_to_render.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    scene_to_render.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &scene_to_render);
    const auto scene_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    auto backbuffer_rtv = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    backbuffer_rtv.ptr += static_cast<SIZE_T>(frame_index_) * rtv_descriptor_size_;
    const auto solar_lighting = evaluate_solar_lighting(time_of_day_hours_);
    const float clear_color[] = {solar_lighting.sky_color[0], solar_lighting.sky_color[1],
        solar_lighting.sky_color[2], 1.0F};
    const auto dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
    command_list_->ClearRenderTargetView(scene_rtv, clear_color, 0U, nullptr);
    command_list_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0F, 0, 0, nullptr);
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(extent_.width), static_cast<float>(extent_.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent_.width), static_cast<LONG>(extent_.height)};
    command_list_->RSSetViewports(1, &viewport);
    command_list_->RSSetScissorRects(1, &scissor);
    command_list_->SetGraphicsRootSignature(root_signature_.Get());
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    // User decoration is an independent batch: placing one bench must never
    // rebuild or upload the entire authored 100K city.
    if (props_buffer_revisions_[frame_index_] != props_revision_) {
        if (!pending_props_.indices.empty()) {
            const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, auto bytes) {
                if (!buffer || buffer->size_bytes() < bytes.size_bytes()) {
                    auto created = create_buffer({align_up(std::max<std::size_t>(4096, bytes.size_bytes()), 4096), true});
                    buffer.reset(static_cast<Dx12Buffer*>(created.release()));
                }
                buffer->update(bytes);
            };
            upload(props_vertex_buffers_[frame_index_], std::as_bytes(std::span(pending_props_.vertices)));
            upload(props_index_buffers_[frame_index_], std::as_bytes(std::span(pending_props_.indices)));
            pending_props_.structural_values.resize(pending_props_.vertices.size(), 254U);
            upload(props_traffic_buffers_[frame_index_], std::as_bytes(std::span(pending_props_.structural_values)));
        }
        props_buffer_revisions_[frame_index_] = props_revision_;
    }
    const auto draw_building_details = [&] {
        for (const auto& [key,tile] : building_details_) {
            if (!tile.active || !tile.ready || !tile.count) continue;
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                tile.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                tile.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = tile.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0U,2U,views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(tile.count,1U,0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += tile.count/3U;
        }
    };
    const auto draw_placed_props = [&] {
        if (pending_props_.indices.empty() || !props_vertex_buffers_[frame_index_]) return;
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            props_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            props_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = props_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_props_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += pending_props_.indices.size()/3;
    };
    auto camera_constants = camera_root_constants(camera_, static_cast<double>(aspect));
    // Cull detailed meshes with their original bounded distance; only the
    // terrain backdrop needs the long, zoom-independent projection horizon.
    const auto detail_camera_constants = camera_root_constants(camera_, static_cast<double>(aspect), true);
    if (visual_quality_ == 2U) {
        const auto jitter = temporal_jitter(rendered_frame_serial);
        const auto jitter_x = jitter[0] * 2.0F / static_cast<float>(extent_.width);
        const auto jitter_y = jitter[1] * 2.0F / static_cast<float>(extent_.height);
        for (std::size_t component = 0U; component < 4U; ++component) {
            camera_constants[component] += jitter_x * camera_constants[12U + component];
            camera_constants[4U + component] += jitter_y * camera_constants[12U + component];
        }
    }
    camera_constants[19] = terrain_water_level_;
    command_list_->SetGraphicsRoot32BitConstants(0, 20, camera_constants.data(), 0);
    const auto zoom_band = metro_zoom_band(camera_.world_height, static_cast<double>(aspect));
    const auto ground_footprint = metro_camera_ground_footprint(
        camera_, extent_.width, extent_.height, camera_.target_height);
    const bool overview_covers_view = metro_overview_.overlay_vertices &&
        metro_overview_.overlay_indices && metro_overview_covers_footprint(metro_overview_.bounds, ground_footprint);
    const bool draw_overview = metro_draw_overview(zoom_band);
    const bool draw_detailed_terrain = metro_draw_detailed_terrain(zoom_band);
    const bool draw_detailed_water = metro_draw_detailed_water(zoom_band);
    const bool draw_local_roads = metro_draw_local_roads(zoom_band) || !overview_covers_view;
    const bool draw_buildings = metro_draw_buildings(zoom_band, overview_covers_view);

    // One stable close-range directional shadow map is deliberately used
    // instead of city-scale cascades.  It gives poles, signs, curbs and nearby
    // buildings contact with the ground while avoiding shimmer at map zoom.
    const float sun_x = solar_lighting.direction[0];
    const float sun_y = solar_lighting.direction[1];
    const float sun_z = solar_lighting.direction[2];
    // Direct light colour may move continuously, but a shadow texture cannot
    // reuse a projection whose sun matrix changes by a few floating-point bits
    // every frame. Six-minute solar buckets make the cached map stable while
    // the visible lighting still transitions continuously.
    constexpr double shadow_solar_steps_per_hour = 10.0;
    const auto shadow_solar_hour = std::round(wrap_hour(time_of_day_hours_) *
        shadow_solar_steps_per_hour) / shadow_solar_steps_per_hour;
    const auto shadow_solar_lighting = evaluate_solar_lighting(
        static_cast<float>(shadow_solar_hour));
    const float shadow_sun_x = shadow_solar_lighting.direction[0];
    const float shadow_sun_y = shadow_solar_lighting.direction[1];
    const float shadow_sun_z = shadow_solar_lighting.direction[2];
    // Separate dawn/dusk thresholds prevent a floating-point value near the
    // horizon from enabling and disabling the complete shadow pass on
    // adjacent frames. The sun still fades continuously through lighting.
    if (shadow_sun_active_) {
        if (solar_lighting.daylight < 0.08F) shadow_sun_active_ = false;
    } else if (solar_lighting.daylight > 0.16F) {
        shadow_sun_active_ = true;
    }
    const double shadow_maximum_height = visual_quality_ == 0U ? 420.0 :
        visual_quality_ == 2U ? 1200.0 : 720.0;
    const bool shadow_enabled = shadow_map_.Get() != nullptr && shadow_sun_active_ &&
        camera_.world_height <= shadow_maximum_height && (draw_local_roads || draw_buildings);
    RoadCamera light_camera{};
    // Keep the shadow projection stable inside a camera region. Tracking every
    // sub-metre pan and every wheel interpolation step invalidated the complete
    // 2K shadow pass every frame. The 12.5% span ladder remains wider than the
    // view, while the centre grid leaves enough guard area for all casters.
    constexpr double minimum_shadow_span = 160.0;
    constexpr double shadow_span_step = 1.125;
    const auto requested_shadow_span = std::clamp(
        camera_.world_height * 2.15, minimum_shadow_span, 1500.0);
    const auto shadow_span_level = std::max(0.0, std::ceil(std::log(
        requested_shadow_span / minimum_shadow_span) / std::log(shadow_span_step)));
    const auto shadow_span = std::min(1500.0, minimum_shadow_span *
        std::pow(shadow_span_step, shadow_span_level));
    const auto shadow_center_step = shadow_span / 16.0;
    light_camera.center_x = std::round(camera_.center_x / shadow_center_step) * shadow_center_step;
    light_camera.center_y = std::round(camera_.center_y / shadow_center_step) * shadow_center_step;
    light_camera.target_height = std::round(camera_.target_height * 2.0) * 0.5;
    light_camera.world_height = shadow_span;
    light_camera.distance = shadow_span * 1.5;
    light_camera.projection = CameraProjection::Orthographic;
    light_camera.pitch = std::acos(std::clamp(static_cast<double>(shadow_sun_y), 0.035, 0.999));
    light_camera.yaw = std::atan2(static_cast<double>(-shadow_sun_x), static_cast<double>(-shadow_sun_z));
    const auto light_camera_constants = camera_root_constants(light_camera, 1.0);
    std::array<float, 32U> light_constants{};
    std::copy_n(light_camera_constants.begin(), 16U, light_constants.begin());
    light_constants[16] = light_camera_constants[16];
    light_constants[17] = light_camera_constants[17];
    light_constants[18] = shadow_enabled ? 1.0F : 0.0F;
    light_constants[19] = visual_quality_ == 0U ? 0.60F : visual_quality_ == 2U ? 0.78F : 0.70F;
    light_constants[20] = sun_x;
    light_constants[21] = sun_y;
    light_constants[22] = sun_z;
    light_constants[23] = 1.0F / static_cast<float>(shadow_map_size_);
    light_constants[24] = static_cast<float>(visual_quality_);
    light_constants[25] = solar_lighting.daylight;
    light_constants[26] = solar_lighting.night;
    light_constants[27] = wrap_hour(time_of_day_hours_) / 24.0F;
    light_constants[28] = solar_lighting.sun_color[0];
    light_constants[29] = solar_lighting.sun_color[1];
    light_constants[30] = solar_lighting.sun_color[2];
    light_constants[31] = pack_information_weather(
        information_view_strength_, weather_, cinematic_ && information_view_strength_ < 0.001F &&
            terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None);
    command_list_->SetGraphicsRoot32BitConstants(4U, 32U, light_constants.data(), 0U);

    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 4U);
    finish_cpu_phase(0);
    // Use the same light-space footprint for dependencies and drawing. Changes
    // outside it cannot affect this shadow map; view-camera culling is NOT valid
    // here because off-screen objects can still cast visible shadows.
    const auto shadow_bounds_visible = [&](const RoadRenderBounds& bounds) {
        const auto half = shadow_span * 0.62;
        return bounds.maximum_x >= light_camera.center_x - half &&
            bounds.minimum_x <= light_camera.center_x + half &&
            bounds.maximum_y >= light_camera.center_y - half &&
            bounds.minimum_y <= light_camera.center_y + half;
    };
    // Exact dependency snapshot: resource versions include in-place writes and
    // pool reuse; no hash collision or tolerated camera/light drift is involved.
    auto& shadow_key = shadow_key_scratch_;
    shadow_key.clear();
    if (shadow_enabled) {
        for (float value : light_camera_constants) shadow_key.push_back(std::bit_cast<std::uint32_t>(value));
        shadow_key.push_back(props_revision_);
        shadow_key.insert(shadow_key.end(), {std::bit_cast<std::uint64_t>(shadow_span),
            std::bit_cast<std::uint64_t>(light_camera.center_x), std::bit_cast<std::uint64_t>(light_camera.center_y),
            draw_detailed_terrain, draw_local_roads, draw_buildings, authored_culling_});
        const auto buffer = [&](const auto& value) { shadow_key.push_back(value ? value->revision() : 0); };
        const auto bounds = [&](const RoadRenderBounds& value) {
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.minimum_x));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.minimum_y));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.maximum_x));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.maximum_y));
        };
        const auto terrain_count_offset = shadow_key.size();
        shadow_key.push_back(0);
        if (draw_detailed_terrain && terrain_shadow_pipeline_state_)
        for (const auto& [id,page] : terrain_pages_) {
            if (!shadow_bounds_visible(page.bounds) || !page.vertices || !page.indices ||
                !page.visual_values || page.index_count == 0U) continue;
            ++shadow_key[terrain_count_offset];
            buffer(page.vertices); buffer(page.indices); buffer(page.visual_values);
            shadow_key.push_back(page.index_count); bounds(page.bounds);
        }
        const auto road_count_offset = shadow_key.size();
        shadow_key.push_back(0);
        if (draw_local_roads && road_shadow_pipeline_state_)
        for (const auto& [id,page] : road_pages_) {
            if (!shadow_bounds_visible(page.bounds) || !page.vertices || !page.indices ||
                !page.traffic || page.index_count == 0U) continue;
            ++shadow_key[road_count_offset];
            buffer(page.vertices); buffer(page.indices); buffer(page.traffic);
            shadow_key.push_back(page.index_count); bounds(page.bounds);
        }
        buffer(authored_building_vertex_buffer_); buffer(authored_building_index_buffer_);
        buffer(authored_building_traffic_buffer_); shadow_key.push_back(authored_building_index_count_);
        shadow_key.push_back(building_detail_revision_);
        // This exact monotonic revision advances on every authored mesh set,
        // including clear/repartition. No per-frame scan or hash is required.
        shadow_key.push_back(authored_visibility_revision_);
        buffer(building_vertex_buffer_); buffer(building_index_buffer_);
        shadow_key.push_back(instance_batches_.size());
        for (const auto& [key,batch] : instance_batches_) {
            buffer(batch.instances); bounds(batch.bounds); shadow_key.push_back(batch.instance_count);
            const auto* prototype = find_building_mesh_prototype(building_mesh_prototypes_, key.prototype_id);
            const auto lod = std::min<std::size_t>(key.lod, 2U);
            shadow_key.push_back(prototype ? prototype->lods[lod].first_index : 0);
            shadow_key.push_back(prototype ? prototype->lods[lod].index_count : 0);
        }
    } else shadow_cache_key_.clear();
    const bool reuse_shadow = shadow_enabled && shadow_cache_enabled_ && shadow_key == shadow_cache_key_;
    if (reuse_shadow) ++authored_upload_metrics_.shadow_reused;
    if (shadow_enabled && !reuse_shadow) {
        ++authored_upload_metrics_.shadow_rendered;
        shadow_cache_key_.swap(shadow_key);
        D3D12_RESOURCE_BARRIER to_depth{};
        to_depth.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_depth.Transition.pResource = shadow_map_.Get();
        to_depth.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        to_depth.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        to_depth.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U, &to_depth);
        const auto shadow_dsv = shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        command_list_->OMSetRenderTargets(0U, nullptr, FALSE, &shadow_dsv);
        command_list_->ClearDepthStencilView(shadow_dsv, D3D12_CLEAR_FLAG_DEPTH,
            1.0F, 0U, 0U, nullptr);
        const D3D12_VIEWPORT shadow_viewport{0.0F, 0.0F,
            static_cast<float>(shadow_map_size_), static_cast<float>(shadow_map_size_), 0.0F, 1.0F};
        const D3D12_RECT shadow_scissor{0, 0,
            static_cast<LONG>(shadow_map_size_), static_cast<LONG>(shadow_map_size_)};
        command_list_->RSSetViewports(1U, &shadow_viewport);
        command_list_->RSSetScissorRects(1U, &shadow_scissor);
        command_list_->SetGraphicsRoot32BitConstants(0U, 20U,
            light_camera_constants.data(), 0U);
        const std::array<std::uint32_t, 10U> shadow_terrain_constants{};
        command_list_->SetGraphicsRoot32BitConstants(3U, 10U,
            shadow_terrain_constants.data(), 0U);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (draw_detailed_terrain && terrain_shadow_pipeline_state_) {
            command_list_->SetPipelineState(terrain_shadow_pipeline_state_.Get());
            for (const auto& [id, page] : terrain_pages_) {
                (void)id;
                if (!page.vertices || !page.indices || !page.visual_values ||
                    page.index_count == 0U || !shadow_bounds_visible(page.bounds)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                    page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto index_view = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&index_view);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
            }
        }
        if (draw_local_roads && road_shadow_pipeline_state_) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            for (const auto& [id, page] : road_pages_) {
                (void)id;
                if (!page.vertices || !page.indices || !page.traffic ||
                    page.index_count == 0U || !shadow_bounds_visible(page.bounds)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto index_view = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&index_view);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
            }
        }
        // Authored city meshes use the same RoadRenderVertex contract as road
        // pages. Include them in the existing shadow map so their height and
        // mass read on surrounding parcels without a second shadow pipeline
        // or any change to the color-pass buffers.
        if (draw_buildings && road_shadow_pipeline_state_ &&
            authored_building_vertex_buffer_ && authored_building_index_buffer_ &&
            authored_building_traffic_buffer_ && authored_building_index_count_ > 0U) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            const D3D12_VERTEX_BUFFER_VIEW authored_views[] = {
                authored_building_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
                authored_building_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto authored_index_view = authored_building_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, authored_views);
            command_list_->IASetIndexBuffer(&authored_index_view);
            const auto draw_shadow_range = [&](std::uint32_t first, std::uint32_t count) {
                command_list_->DrawIndexedInstanced(count, 1U, first, 0, 0U);
            };
            // Keep casters outside the view camera. Light-space XY only also
            // retains casters when the shadow rasterizer disables depth clipping.
            draw_visible_mesh_ranges(authored_visibility_ranges_,
                light_camera_constants, false, draw_shadow_range, authored_culling_);
        }
        if (draw_buildings) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            draw_building_details();
            draw_placed_props();
        }
        if (draw_buildings && building_shadow_pipeline_state_ && building_vertex_buffer_ &&
            building_index_buffer_) {
            command_list_->SetPipelineState(building_shadow_pipeline_state_.Get());
            const auto vertices_view = building_vertex_buffer_->vertex_buffer_view(sizeof(BuildingVertex));
            const auto index_view = building_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 1U, &vertices_view);
            command_list_->IASetIndexBuffer(&index_view);
            for (const auto& [key, batch] : instance_batches_) {
                if (!batch.instances || batch.instance_count == 0U ||
                    !shadow_bounds_visible(batch.bounds)) continue;
                const auto lod = std::min<std::size_t>(key.lod, 2U);
                const auto* prototype = find_building_mesh_prototype(
                    building_mesh_prototypes_, key.prototype_id);
                if (prototype == nullptr || prototype->lods[lod].index_count == 0U) continue;
                const auto& range = prototype->lods[lod];
                const auto instance_view = batch.instances->vertex_buffer_view(sizeof(BuildingGpuInstance));
                command_list_->IASetVertexBuffers(1U, 1U, &instance_view);
                command_list_->DrawIndexedInstanced(range.index_count,
                    batch.instance_count, range.first_index, 0, 0U);
            }
        }
        std::swap(to_depth.Transition.StateBefore, to_depth.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &to_depth);
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        command_list_->RSSetViewports(1U, &viewport);
        command_list_->RSSetScissorRects(1U, &scissor);
        command_list_->SetGraphicsRoot32BitConstants(0U, 20U, camera_constants.data(), 0U);
        command_list_->SetGraphicsRoot32BitConstants(4U, 32U, light_constants.data(), 0U);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 5U);
    finish_cpu_phase(1);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 6U);
    struct TerrainRootConstants {
        std::uint32_t debug_mode = 0;
        std::uint32_t fixture = 0;
        std::uint32_t seed_lo = 0;
        std::uint32_t seed_hi = 0;
        std::uint32_t clip_enabled = 0;
        std::uint32_t overview_mesh = 0;
        float clip_min_x = 0.0F;
        float clip_min_z = 0.0F;
        float clip_max_x = 0.0F;
        float clip_max_z = 0.0F;
    };
    const auto bind_terrain_constants = [&](std::uint32_t overview_mesh) {
        TerrainRootConstants constants{};
        constants.debug_mode = static_cast<std::uint32_t>(terrain_debug_mode_);
        constants.fixture = static_cast<std::uint32_t>(terrain_fixture_);
        constants.seed_lo = static_cast<std::uint32_t>(terrain_seed_);
        constants.seed_hi = static_cast<std::uint32_t>(terrain_seed_ >> 32U);
        constants.overview_mesh = overview_mesh;
        // Terrain water needs the same exact camera-relative eye as resident
        // water. The former world-height approximation shifted reflections
        // with zoom because world_height is a view span, not eye elevation.
        const auto terrain_eye = camera_.eye_position();
        constants.clip_min_x = static_cast<float>(terrain_eye[0] - camera_.center_x);
        constants.clip_min_z = static_cast<float>(terrain_eye[1]);
        constants.clip_max_x = static_cast<float>(terrain_eye[2] - camera_.center_y);
        // The otherwise unused fourth extent carries the presentation clock;
        // streaming must not reset wave phase.
        constants.clip_max_z = overview_mesh==industrial_smoke_pass ? smoke_animation_time_ : water_animation_time_;
        command_list_->SetGraphicsRoot32BitConstants(3, 10, &constants, 0);
    };
    bind_terrain_constants(0U);
    if (road_texture_heap_) {
        ID3D12DescriptorHeap* descriptor_heaps[]{road_texture_heap_.Get()};
        command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
        command_list_->SetGraphicsRootDescriptorTable(1U,
            road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
        command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
    }
    command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    frame_metrics_.draw_calls = 0U;
    frame_metrics_.triangles = 0U;
    frame_metrics_.scene_draw_calls = 0U;
    frame_metrics_.scene_triangles = 0U;
    frame_metrics_.instances = 0U;
    frame_metrics_.visible_pages = 0U;
    frame_metrics_.visible_terrain_pages = 0U;
    frame_metrics_.overview_terrain_draws = 0U;
    frame_metrics_.detailed_terrain_draws = 0U;
    frame_metrics_.visible_water_pages = 0U;
    frame_metrics_.visible_building_pages = 0U;
    frame_metrics_.visible_buildings = 0U;
    frame_metrics_.culled_buildings = 0U;
    frame_metrics_.resident_instances = 0U;
    frame_metrics_.instance_draws = 0U;
    frame_metrics_.instance_batches = instance_batches_.size();
    frame_metrics_.building_lod_counts = {};
    frame_metrics_.visible_attachments = 0U;
    frame_metrics_.resident_building_textures = building_texture_slices_;
    frame_metrics_.building_texture_bytes = building_texture_bytes_;
    frame_metrics_.building_instance_bytes = 0U;
    frame_metrics_.ui_draw_calls = 0U;
    frame_metrics_.ui_vertices = 0U;
    frame_metrics_.ui_icon_atlas_bytes = ui_icon_atlas_bytes_;
    frame_metrics_.ui_icon_atlas_pages = ui_icon_atlas_pages_;
    frame_metrics_.ui_texture_descriptors = ui_texture_heap_ ? 2U : 0U;
    frame_metrics_.ui_texture_switches = 0U;
    for (const auto& [key, batch] : instance_batches_) {
        (void)key;
        frame_metrics_.building_instance_bytes += batch.used_bytes;
        frame_metrics_.resident_instances += batch.instance_count;
    }
    // Terrain, water, roads, and buildings all use the same target-plane
    // footprint. A per-page plus height-scaled margin conservatively retains
    // elevated silhouettes at the screen edge; Overview remains underneath if
    // a detailed page has not streamed yet.
    const auto ground_bounds_visible = [&](const RoadRenderBounds& bounds) {
        if (!metro_bounds_valid(bounds)) return false;
        if (!ground_footprint.valid || !metro_bounds_valid(ground_footprint.bounds)) return true;
        const double page_span = std::max(bounds.maximum_x - bounds.minimum_x,
            bounds.maximum_y - bounds.minimum_y);
        const double margin = std::max({8.0, page_span,
            camera_.world_height * 0.08 * std::max(1.0, draw_distance_scale_)});
        const auto visible = metro_expand_bounds(ground_footprint.bounds, margin);
        return bounds.maximum_x >= visible.minimum_x && bounds.minimum_x <= visible.maximum_x &&
            bounds.maximum_y >= visible.minimum_y && bounds.minimum_y <= visible.maximum_y;
    };
    // The Metropolitan fallback is a separate permanent GPU layer. It remains
    // visible while a finer overview is being generated or swapped, so an old
    // finite mesh can never expose the clear colour beneath the world.
    if (!underground_view_ && draw_overview && metro_ground_fallback_.terrain_vertices &&
        metro_ground_fallback_.terrain_indices && metro_ground_fallback_.terrain_visual &&
        metro_ground_fallback_.terrain_index_count > 0U) {
        bind_terrain_constants(2U);
        // The vertex shader places this loading backdrop just inside far
        // depth. It can never hide real valleys, but remains ground rather
        // than the post processor's depth==sky sentinel.
        command_list_->SetPipelineState(terrain_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_ground_fallback_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_ground_fallback_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_ground_fallback_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(
            metro_ground_fallback_.terrain_index_count, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.overview_terrain_draws;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_ground_fallback_.terrain_index_count / 3U;
    }
    command_list_->OMSetStencilRef(1U);
    if (!underground_view_ && draw_detailed_terrain) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(terrain_detail_pipeline_state_.Get());
        for (const auto& [id, page] : terrain_pages_) {
            (void)id;
            if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U) continue;
            if (!ground_bounds_visible(page.bounds)) continue;
            const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
                page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view = page.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0, 2, vertex_views);
            command_list_->IASetIndexBuffer(&index_view);
            command_list_->DrawIndexedInstanced(page.index_count, 1, 0, 0, 0);
            ++frame_metrics_.draw_calls; ++frame_metrics_.visible_terrain_pages; ++frame_metrics_.detailed_terrain_draws;
            frame_metrics_.triangles += page.index_count / 3U;
        }
    }
    if (!underground_view_ && draw_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
        metro_overview_.terrain_visual && metro_overview_.terrain_index_count > 0U) {
        bind_terrain_constants(1U);
        // A real-depth backdrop only where resident terrain did not claim the
        // pixel. Coarse hills cannot occlude roads on the finer resident mesh.
        command_list_->SetPipelineState(terrain_overview_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_overview_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(metro_overview_.water_index_begin, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.overview_terrain_draws;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_overview_.terrain_index_count / 3U;
        if (metro_overview_.water_index_begin < metro_overview_.terrain_index_count) {
            // Water is a real surface above the bed, not background terrain.
            // A resident ground stencil must not punch page-shaped holes in it.
            // Real depth still hides it behind edited dry ground; the detailed
            // +0.02 m water surface subsequently wins over this -0.02 m fallback.
            bind_terrain_constants(0U);
            command_list_->SetPipelineState(terrain_pipeline_state_.Get());
            command_list_->DrawIndexedInstanced(metro_overview_.terrain_index_count -
                metro_overview_.water_index_begin, 1, metro_overview_.water_index_begin, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.overview_terrain_draws;
        }
    }
    if (metro_draw_overview_overlay(zoom_band) && metro_overview_.overlay_vertices && metro_overview_.overlay_indices &&
        metro_overview_.overlay_traffic && metro_overview_.overlay_index_count > 0U) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(overview_overlay_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.overlay_vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            metro_overview_.overlay_traffic->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.overlay_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(metro_overview_.overlay_index_count, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.visible_pages;
        frame_metrics_.triangles += metro_overview_.overlay_index_count / 3U;
    }
    bind_terrain_constants(0U);
    command_list_->SetPipelineState(pipeline_state_.Get());
    if (draw_local_roads && rail_vertex_buffers_[frame_index_] && rail_index_buffers_[frame_index_] && rail_traffic_buffers_[frame_index_] && !pending_rail_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {rail_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)), rail_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views); command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_rail_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += static_cast<std::size_t>(pending_rail_.indices.size()) / 3U;
    }
    if (draw_local_roads && rail_train_vertex_buffers_[frame_index_] &&
        rail_train_index_buffers_[frame_index_] && rail_train_traffic_buffers_[frame_index_] &&
        !pending_rail_train_.indices.empty()) {
        // The dynamic transport overlay contains opaque trains plus road users
        // and far-flow ribbons whose alpha fades at the camera guard boundary.
        // Using the existing alpha PSO makes entry/exit continuous; opaque
        // train vertices remain unchanged at alpha 1.
        command_list_->SetPipelineState(preview_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            rail_train_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            rail_train_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_train_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_rail_train_.indices.size()),
            1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles +=
            static_cast<std::size_t>(pending_rail_train_.indices.size()) / 3U;
    }
    if (draw_local_roads && !road_pages_.empty()) {
        command_list_->SetPipelineState(road_pipeline_state_.Get());
        const MeshVisibilityFrustum road_frustum(detail_camera_constants);
        for (const auto& [id, page] : road_pages_) {
            (void)id;
            // Actual XYZ geometry bounds include bridges, slopes, poles and
            // wires. A target-plane footprint with a whole-page margin drew
            // hundreds of off-screen pages in a large city.
            if (!road_frustum.visible(page.visibility_bounds)) continue;
            const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
                page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)), page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view = page.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0, 2, vertex_views);
            command_list_->IASetIndexBuffer(&index_view);
            command_list_->DrawIndexedInstanced(page.index_count, 1, 0, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_pages;
            frame_metrics_.triangles += page.index_count / 3U;
        }
    } else if (draw_local_roads && vertex_buffer_ && index_buffer_ && traffic_buffer_ && index_count_ > 0U) {
        command_list_->SetPipelineState(road_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)), traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(index_count_, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += index_count_ / 3U;
    }
    command_list_->SetPipelineState(preview_pipeline_state_.Get());
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 7U);
    finish_cpu_phase(2);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 8U);
    if (draw_buildings && authored_building_vertex_buffer_ && authored_building_index_buffer_ &&
        authored_building_traffic_buffer_ && authored_building_index_count_ > 0U) {
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
        }
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            authored_building_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
            authored_building_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = authored_building_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        const auto draw_color_range = [&](std::uint32_t first, std::uint32_t count) {
            command_list_->DrawIndexedInstanced(count, 1, first, 0, 0);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += count / 3U;
        };
        draw_visible_mesh_ranges(authored_visibility_ranges_,
            detail_camera_constants, true, draw_color_range, authored_culling_);
    }
    if (draw_buildings) { draw_building_details(); draw_placed_props(); }
    if (draw_buildings && !instance_batches_.empty() && building_vertex_buffer_ &&
        building_index_buffer_ && !building_mesh_prototypes_.empty()) {
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
        }
        command_list_->SetPipelineState(building_pipeline_state_.Get());
        const auto building_vertices_view = building_vertex_buffer_->vertex_buffer_view(sizeof(BuildingVertex));
        const auto building_index_view = building_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 1, &building_vertices_view);
        command_list_->IASetIndexBuffer(&building_index_view);
        for (const auto& [key, batch] : instance_batches_) {
            if (!batch.instances || batch.instance_count == 0U) continue;
            if (!ground_bounds_visible(batch.bounds)) {
                frame_metrics_.culled_buildings += batch.instance_count;
                continue;
            }
            const auto lod = std::min<std::size_t>(key.lod, 2U);
            const auto* prototype = find_building_mesh_prototype(
                building_mesh_prototypes_, key.prototype_id);
            if (prototype == nullptr || prototype->lods[lod].index_count == 0U) continue;
            const auto& range = prototype->lods[lod];
            const auto instance_view = batch.instances->vertex_buffer_view(sizeof(BuildingGpuInstance));
            command_list_->IASetVertexBuffers(1, 1, &instance_view);
            command_list_->DrawIndexedInstanced(range.index_count, batch.instance_count,
                range.first_index, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.instance_draws;
            ++frame_metrics_.visible_building_pages;
            frame_metrics_.visible_buildings += batch.instance_count;
            frame_metrics_.instances += batch.instance_count;
            frame_metrics_.triangles += static_cast<std::size_t>(range.index_count / 3U) * batch.instance_count;
            frame_metrics_.building_lod_counts[lod] += batch.instance_count;
            if (lod == 0U) frame_metrics_.visible_attachments += batch.instance_count;
        }
    } else if (!draw_buildings) {
        for (const auto& [key, batch] : instance_batches_) {
            (void)key;
            frame_metrics_.culled_buildings += batch.instance_count;
        }
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 9U);
    finish_cpu_phase(3);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 10U);
    // Water is a dedicated transparent pass after every opaque world object.
    // Snapshot the opaque HDR scene and expose read-only scene depth so the
    // shader can reflect actual bridges, buildings and shoreline geometry.
    const bool has_paged_water = !water_pages_.empty();
    const bool has_legacy_water = water_vertex_buffers_[frame_index_] &&
        water_index_buffers_[frame_index_] && water_traffic_buffers_[frame_index_] &&
        !pending_water_.indices.empty();
    if (!underground_view_ && draw_detailed_water && water_pipeline_state_ &&
        water_scene_copy_ && (has_paged_water || has_legacy_water)) {
        command_list_->OMSetRenderTargets(0U, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER copy_barriers[2]{};
        copy_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copy_barriers[0].Transition.pResource = hdr_scene_target_.Get();
        copy_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        copy_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        copy_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        copy_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copy_barriers[1].Transition.pResource = water_scene_copy_.Get();
        copy_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        copy_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        copy_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(2U, copy_barriers);
        command_list_->CopyResource(water_scene_copy_.Get(), hdr_scene_target_.Get());
        std::swap(copy_barriers[0].Transition.StateBefore, copy_barriers[0].Transition.StateAfter);
        std::swap(copy_barriers[1].Transition.StateBefore, copy_barriers[1].Transition.StateAfter);
        command_list_->ResourceBarrier(2U, copy_barriers);

        D3D12_RESOURCE_BARRIER depth_read{};
        depth_read.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        depth_read.Transition.pResource = depth_buffer_.Get();
        depth_read.Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        depth_read.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(
            D3D12_RESOURCE_STATE_DEPTH_READ |
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        depth_read.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U, &depth_read);
        auto read_only_dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        read_only_dsv.ptr += dsv_descriptor_size_;
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &read_only_dsv);
        if (road_texture_heap_) {
            ID3D12DescriptorHeap* heaps[]{road_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
        }
        TerrainRootConstants water_constants{};
        water_constants.seed_lo = static_cast<std::uint32_t>(terrain_seed_);
        water_constants.seed_hi = static_cast<std::uint32_t>(terrain_seed_ >> 32U);
        const auto water_eye = camera_.eye_position();
        water_constants.clip_min_x = static_cast<float>(water_eye[0] - camera_.center_x);
        water_constants.clip_min_z = static_cast<float>(water_eye[1]);
        water_constants.clip_max_x = static_cast<float>(water_eye[2] - camera_.center_y);
        water_constants.clip_max_z = water_animation_time_;
        command_list_->SetGraphicsRoot32BitConstants(3U, 10U, &water_constants, 0U);
        command_list_->SetPipelineState(water_pipeline_state_.Get());
        if (has_paged_water) {
            for (const auto& [id, page] : water_pages_) {
                (void)id;
                if (page.index_count == 0U || !page.vertices || !page.indices || !page.traffic ||
                    !ground_bounds_visible(page.bounds)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
                ++frame_metrics_.draw_calls;
                ++frame_metrics_.visible_water_pages;
                frame_metrics_.triangles += page.index_count / 3U;
            }
        } else {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                water_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                water_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = water_index_buffers_[frame_index_]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_water_.indices.size()),
                1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += pending_water_.indices.size() / 3U;
        }
        std::swap(depth_read.Transition.StateBefore, depth_read.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &depth_read);
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        bind_terrain_constants(0U);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 11U);
    finish_cpu_phase(4);
    // Bounded smoke-only index spans, after opaque buildings and water. The
    // existing alpha/no-depth-write PSO is also suitable for these particles.
    if(draw_buildings && !underground_view_) {
        bind_terrain_constants(industrial_smoke_pass);
        command_list_->SetPipelineState(overview_overlay_pipeline_state_.Get());
        const auto draw_smoke=[&](const auto& ranges,const auto& vertices,const auto& indices,const auto& traffic) {
            if(ranges.empty() || !vertices || !indices || !traffic) return;
            const D3D12_VERTEX_BUFFER_VIEW views[]{vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view=indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0,2,views);command_list_->IASetIndexBuffer(&index_view);
            draw_visible_mesh_ranges(ranges,detail_camera_constants,true,
                [&](std::uint32_t first,std::uint32_t count) {
                    command_list_->DrawIndexedInstanced(count,1,first,0,0);
                    ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3;
                },true);
        };
        draw_smoke(authored_smoke_ranges_,authored_building_vertex_buffer_,
            authored_building_index_buffer_,authored_building_traffic_buffer_);
        for(const auto& [key,tile]:building_details_) {
            (void)key;
            if(tile.active && tile.ready)
                draw_smoke(tile.smoke_ranges,tile.vertices,tile.indices,tile.traffic);
        }
        bind_terrain_constants(0);
    }
    // Preview/data geometry is composited last. Exact building-data shells can
    // therefore tint authored facades without being hidden by a later fallback
    // instancing pass, while depth still protects unrelated foreground geometry.
    if (preview_vertex_buffers_[frame_index_] && preview_index_buffers_[frame_index_] &&
        preview_traffic_buffers_[frame_index_] && !pending_preview_.indices.empty()) {
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
        }
        command_list_->SetPipelineState(preview_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            preview_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            preview_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = preview_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_preview_.indices.size()),
            1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles +=
            static_cast<std::size_t>(pending_preview_.indices.size()) / 3U;
    }

    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 12U);
    D3D12_RESOURCE_BARRIER post_barriers[3]{};
    post_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post_barriers[0].Transition.pResource = hdr_scene_target_.Get();
    post_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    post_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    post_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    post_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post_barriers[1].Transition.pResource = depth_buffer_.Get();
    post_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    post_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    post_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    post_barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post_barriers[2].Transition.pResource = ssao_target_.Get();
    post_barriers[2].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    post_barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    post_barriers[2].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(static_cast<UINT>(std::size(post_barriers)), post_barriers);

    auto ao_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    ao_rtv.ptr += post_process_rtv_descriptor_size_;
    constexpr float clear_ao[]{1.0F, 1.0F, 1.0F, 1.0F};
    command_list_->OMSetRenderTargets(1U, &ao_rtv, FALSE, nullptr);
    command_list_->ClearRenderTargetView(ao_rtv, clear_ao, 0U, nullptr);
    const auto ao_width = std::max(1U, (extent_.width + 1U) / 2U);
    const auto ao_height = std::max(1U, (extent_.height + 1U) / 2U);
    const D3D12_VIEWPORT ao_viewport{0.0F, 0.0F, static_cast<float>(ao_width),
        static_cast<float>(ao_height), 0.0F, 1.0F};
    const D3D12_RECT ao_scissor{0, 0, static_cast<LONG>(ao_width),
        static_cast<LONG>(ao_height)};
    command_list_->RSSetViewports(1U, &ao_viewport);
    command_list_->RSSetScissorRects(1U, &ao_scissor);
    command_list_->SetGraphicsRootSignature(post_process_root_signature_.Get());
    const auto current_temporal_index = static_cast<std::size_t>(rendered_frame_serial & 1U);
    ID3D12DescriptorHeap* post_heaps[]{post_process_srv_heaps_[current_temporal_index].Get()};
    command_list_->SetDescriptorHeaps(1U, post_heaps);
    command_list_->SetGraphicsRootDescriptorTable(0U,
        post_process_srv_heaps_[current_temporal_index]->GetGPUDescriptorHandleForHeapStart());
    const double safe_fov = std::clamp(camera_.vertical_fov,
        0.5235987755982988, camera_.allow_horizon ? 1.3962634015954636 : 0.9599310885968813);
    const double safe_world_height = std::max(1.0, camera_.world_height);
    const double camera_distance = safe_world_height / (2.0 * std::tan(safe_fov * 0.5));
    const double near_plane = std::max(0.1, camera_distance * 0.001);
    const double far_plane = camera_.far_clip_distance();
    const auto bloom_half_width = std::max(1U, (extent_.width + 1U) / 2U);
    const auto bloom_half_height = std::max(1U, (extent_.height + 1U) / 2U);
    const auto bloom_quarter_width = std::max(1U, (extent_.width + 3U) / 4U);
    const auto bloom_quarter_height = std::max(1U, (extent_.height + 3U) / 4U);
    std::array<float, 16U> current_clip_rows{};
    std::copy_n(camera_constants.begin(), current_clip_rows.size(), current_clip_rows.begin());
    std::array<float, 16U> current_inverse_rows{};
    const bool inverse_valid = invert_clip_rows(current_clip_rows, current_inverse_rows);
    const auto center_delta = std::hypot(camera_.center_x - previous_temporal_camera_.center_x,
        camera_.center_y - previous_temporal_camera_.center_y);
    const auto height_ratio = camera_.world_height /
        std::max(1.0, previous_temporal_camera_.world_height);
    const auto yaw_delta = std::abs(std::remainder(camera_.yaw -
        previous_temporal_camera_.yaw, 6.2831853071795864769));
    const bool camera_history_compatible = center_delta <= camera_.world_height * 0.38 &&
        height_ratio >= 0.70 && height_ratio <= 1.42 && yaw_delta <= 0.38 &&
        std::abs(camera_.pitch - previous_temporal_camera_.pitch) <= 0.28 &&
        camera_.projection == previous_temporal_camera_.projection;
    const bool use_temporal_history = visual_quality_ == 2U && inverse_valid &&
        temporal_history_valid_ && camera_history_compatible;
    std::array<float, 336U> post_constants{};
    post_constants[0] = 1.0F / static_cast<float>(extent_.width);
    post_constants[1] = 1.0F / static_cast<float>(extent_.height);
    post_constants[2] = 1.0F / static_cast<float>(ao_width);
    post_constants[3] = 1.0F / static_cast<float>(ao_height);
    post_constants[4] = static_cast<float>(far_plane / (far_plane - near_plane));
    post_constants[5] = static_cast<float>(near_plane * far_plane / (far_plane - near_plane));
    post_constants[6] = static_cast<float>(std::tan(safe_fov * 0.5));
    post_constants[7] = aspect;
    post_constants[8] = visual_quality_ == 2U ? 2.8F : 2.2F;
    post_constants[9] = visual_quality_ == 2U ? 0.055F : 0.075F;
    // Keep half-resolution SSAO deliberately restrained: it is here to anchor
    // buildings, vehicles, and curbs to the ground, not to draw dark outlines
    // around the low-poly silhouettes. The depth-aware composite below removes
    // most cross-surface bleed while the lower medium preset protects fill rate.
    post_constants[10] = cinematic_ && information_view_strength_ < 0.001F ? 0.85F : visual_quality_ == 2U ? 0.40F : 0.28F;
    post_constants[11] = solar_lighting.exposure *
        (visual_quality_ == 2U ? 1.04F : 1.0F) * presentation_exposure_;
    post_constants[12] = solar_lighting.night;
    post_constants[13] = solar_lighting.daylight;
    post_constants[14] = visual_quality_ == 2U ? 0.84F : 0.0F;
    post_constants[15] = use_temporal_history ? 1.0F : 0.0F;
    post_constants[16] = 1.0F / static_cast<float>(bloom_half_width);
    post_constants[17] = 1.0F / static_cast<float>(bloom_half_height);
    post_constants[18] = 1.0F / static_cast<float>(bloom_quarter_width);
    post_constants[19] = 1.0F / static_cast<float>(bloom_quarter_height);
    std::copy(current_inverse_rows.begin(), current_inverse_rows.end(),
        post_constants.begin() + 20U);
    std::copy(previous_temporal_clip_rows_.begin(), previous_temporal_clip_rows_.end(),
        post_constants.begin() + 36U);
    post_constants[52] = static_cast<float>(camera_.center_x) - previous_temporal_origin_xz_[0];
    post_constants[53] = static_cast<float>(camera_.center_y) - previous_temporal_origin_xz_[1];
    post_constants[54] = static_cast<float>(safe_world_height);
    std::copy(solar_lighting.direction.begin(), solar_lighting.direction.end(),
        post_constants.begin() + 56U);
    // Sky shader needs clock phase to distinguish dawn from dusk even when
    // their skylight intensities are equal. This lane is not a shadow flag.
    post_constants[59] = wrap_hour(time_of_day_hours_) / 24.0F;
    std::copy(photo_effects_.begin(),photo_effects_.end(),post_constants.begin()+60U);
    post_constants[63] = photo_sharp_range_;
    post_constants[64] = photo_cursor_[0];
    post_constants[65] = photo_cursor_[1];
    post_constants[66] = photo_autofocus_ ? 1.0F : 0.0F;
    post_constants[67] = horizon_haze_ ? 1.0F : 0.0F;
    post_constants[68] = static_cast<float>(-camera_.center_x);
    post_constants[69] = static_cast<float>(-camera_.center_y);
    post_constants[70] = horizon_city_size_[0] - static_cast<float>(camera_.center_x);
    post_constants[71] = horizon_city_size_[1] - static_cast<float>(camera_.center_y);
    post_constants[72] = static_cast<float>(camera_.center_x);
    post_constants[73] = static_cast<float>(camera_.center_y);
    post_constants[74] = water_animation_time_;
    post_constants[75] = (cinematic_lens_ ? 1.0F : 0.0F) +
        (camera_.projection == CameraProjection::Perspective ? 0.0F : 2.0F);
    // Real, persistent lamp positions survive the emitter leaving the screen.
    // Select only the near field; the post pass uses final opaque depth for
    // conservative screen-space contact occlusion on every visible material.
    if(information_view_strength_<.001F && solar_lighting.night>.001F && camera_.projection==CameraProjection::Perspective) {
        std::vector<std::array<float,4>> lamps;
        const auto append_lamps=[&](const auto& positions) {
            for(const auto& p:positions) {
                const float x=p[0]-static_cast<float>(camera_.center_x),y=p[1],z=p[2]-static_cast<float>(camera_.center_y);
                const auto row=[&](unsigned r) {return camera_constants[r]*x+camera_constants[r+1]*y+
                    camera_constants[r+2]*z+camera_constants[r+3];};
                const float vz=row(12),vx=row(0)*post_constants[6]*post_constants[7],vy=row(4)*post_constants[6];
                if(vz< -20 || vz>240 || std::abs(vx)>vz*post_constants[6]*post_constants[7]+24 ||
                    std::abs(vy)>vz*post_constants[6]+24) continue;
                lamps.push_back({vx,vy,vz,20.0F});
            }
        };
        if(road_pages_.empty()) append_lamps(legacy_lamp_positions_);
        else for(const auto& [id,page]:road_pages_) { (void)id; append_lamps(page.lamp_positions); }
        std::sort(lamps.begin(),lamps.end(),[](const auto& a,const auto& b) {
            const float da=a[0]*a[0]+a[1]*a[1]+a[2]*a[2],db=b[0]*b[0]+b[1]*b[1]+b[2]*b[2];
            return da==db ? a<b : da<db;
        });
        post_constants[332]=camera_constants[1]*post_constants[6]*post_constants[7];
        post_constants[333]=camera_constants[5]*post_constants[6];
        post_constants[334]=camera_constants[13];
        post_constants[335]=240.0F;
        // Never dim every retained lamp when an unrelated nearby lamp enters
        // the selection. Receiver-depth fade matches the far road field.
        for(std::size_t i=0;i<std::min<std::size_t>(64,lamps.size());++i)
            std::copy(lamps[i].begin(),lamps[i].end(),post_constants.begin()+76+i*4);
    }
    const auto atmospheric_strength =
        terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None ?
            (cinematic_ && information_view_strength_ < 0.001F ? 0.065F :
                visual_quality_ == 2U ? 0.20F : visual_quality_ == 1U ? 0.14F : 0.09F) :
            0.0F;
    post_constants[55] = pack_information_weather(atmospheric_strength, weather_,
        cinematic_ && information_view_strength_ < 0.001F &&
            terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None);
    auto& post_buffer = post_constant_buffers_[frame_index_];
    if (!post_buffer) post_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{1536U, true}, std::span<const std::byte>{});
    post_buffer->update(std::as_bytes(std::span(post_constants)));
    command_list_->SetGraphicsRootConstantBufferView(1U,
        post_buffer->native_resource()->GetGPUVirtualAddress());
    const bool ao_enabled = visual_quality_ != 0U &&
        terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None &&
        camera_.world_height <= (visual_quality_ == 2U ? 1200.0 : 720.0);
    if (ao_enabled) {
        command_list_->SetPipelineState(ssao_pipeline_state_.Get());
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        command_list_->DrawInstanced(3U, 1U, 0U, 0U);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.triangles;
    }

    D3D12_RESOURCE_BARRIER temporal_barriers[2]{};
    temporal_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    temporal_barriers[0].Transition.pResource = ssao_target_.Get();
    temporal_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    temporal_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    temporal_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    temporal_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    temporal_barriers[1].Transition.pResource = temporal_targets_[current_temporal_index].Get();
    temporal_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    temporal_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    temporal_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(static_cast<UINT>(std::size(temporal_barriers)),
        temporal_barriers);
    auto temporal_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    temporal_rtv.ptr += static_cast<SIZE_T>(2U + current_temporal_index) *
        post_process_rtv_descriptor_size_;
    command_list_->OMSetRenderTargets(1U, &temporal_rtv, FALSE, nullptr);
    command_list_->RSSetViewports(1U, &viewport);
    command_list_->RSSetScissorRects(1U, &scissor);
    command_list_->SetPipelineState(temporal_pipeline_state_.Get());
    command_list_->DrawInstanced(3U, 1U, 0U, 0U);
    ++frame_metrics_.draw_calls;
    ++frame_metrics_.triangles;

    D3D12_RESOURCE_BARRIER bloom_extract_barriers[2]{};
    bloom_extract_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bloom_extract_barriers[0].Transition.pResource = temporal_targets_[current_temporal_index].Get();
    bloom_extract_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bloom_extract_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bloom_extract_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bloom_extract_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bloom_extract_barriers[1].Transition.pResource = bloom_half_target_.Get();
    bloom_extract_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bloom_extract_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bloom_extract_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(static_cast<UINT>(std::size(bloom_extract_barriers)),
        bloom_extract_barriers);
    auto bloom_half_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    bloom_half_rtv.ptr += static_cast<SIZE_T>(4U) * post_process_rtv_descriptor_size_;
    const D3D12_VIEWPORT bloom_half_viewport{0.0F, 0.0F,
        static_cast<float>(bloom_half_width), static_cast<float>(bloom_half_height), 0.0F, 1.0F};
    const D3D12_RECT bloom_half_scissor{0, 0, static_cast<LONG>(bloom_half_width),
        static_cast<LONG>(bloom_half_height)};
    command_list_->OMSetRenderTargets(1U, &bloom_half_rtv, FALSE, nullptr);
    command_list_->RSSetViewports(1U, &bloom_half_viewport);
    command_list_->RSSetScissorRects(1U, &bloom_half_scissor);
    command_list_->SetPipelineState(bloom_extract_pipeline_state_.Get());
    command_list_->DrawInstanced(3U, 1U, 0U, 0U);
    ++frame_metrics_.draw_calls;
    ++frame_metrics_.triangles;

    D3D12_RESOURCE_BARRIER bloom_downsample_barriers[2]{};
    bloom_downsample_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bloom_downsample_barriers[0].Transition.pResource = bloom_half_target_.Get();
    bloom_downsample_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bloom_downsample_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bloom_downsample_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bloom_downsample_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bloom_downsample_barriers[1].Transition.pResource = bloom_quarter_target_.Get();
    bloom_downsample_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bloom_downsample_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bloom_downsample_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(static_cast<UINT>(std::size(bloom_downsample_barriers)),
        bloom_downsample_barriers);
    auto bloom_quarter_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    bloom_quarter_rtv.ptr += static_cast<SIZE_T>(5U) * post_process_rtv_descriptor_size_;
    const D3D12_VIEWPORT bloom_quarter_viewport{0.0F, 0.0F,
        static_cast<float>(bloom_quarter_width), static_cast<float>(bloom_quarter_height), 0.0F, 1.0F};
    const D3D12_RECT bloom_quarter_scissor{0, 0, static_cast<LONG>(bloom_quarter_width),
        static_cast<LONG>(bloom_quarter_height)};
    command_list_->OMSetRenderTargets(1U, &bloom_quarter_rtv, FALSE, nullptr);
    command_list_->RSSetViewports(1U, &bloom_quarter_viewport);
    command_list_->RSSetScissorRects(1U, &bloom_quarter_scissor);
    command_list_->SetPipelineState(bloom_downsample_pipeline_state_.Get());
    command_list_->DrawInstanced(3U, 1U, 0U, 0U);
    ++frame_metrics_.draw_calls;
    ++frame_metrics_.triangles;

    D3D12_RESOURCE_BARRIER composite_barriers[2]{};
    composite_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    composite_barriers[0].Transition.pResource = bloom_quarter_target_.Get();
    composite_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    composite_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    composite_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    composite_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    composite_barriers[1].Transition.pResource = render_targets_[frame_index_].Get();
    composite_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    composite_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    composite_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(static_cast<UINT>(std::size(composite_barriers)),
        composite_barriers);
    if (photo_effects_[1] > 0.0F) {
        const auto transition_photo = [&](ID3D12Resource* resource, bool to_render) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = resource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = to_render ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE :
                D3D12_RESOURCE_STATE_RENDER_TARGET;
            barrier.Transition.StateAfter = to_render ? D3D12_RESOURCE_STATE_RENDER_TARGET :
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            command_list_->ResourceBarrier(1U, &barrier);
        };
        auto photo_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        photo_rtv.ptr += static_cast<SIZE_T>(6U) * post_process_rtv_descriptor_size_;
        transition_photo(photo_prepared_target_.Get(), true);
        command_list_->OMSetRenderTargets(1U, &photo_rtv, FALSE, nullptr);
        command_list_->RSSetViewports(1U, &viewport);
        command_list_->RSSetScissorRects(1U, &scissor);
        command_list_->SetPipelineState(photo_prepare_pipeline_state_.Get());
        command_list_->DrawInstanced(3U, 1U, 0U, 0U);
        transition_photo(photo_prepared_target_.Get(), false);
        transition_photo(photo_far_target_.Get(), true);
        transition_photo(photo_near_target_.Get(), true);
        photo_rtv.ptr += post_process_rtv_descriptor_size_;
        command_list_->OMSetRenderTargets(2U, &photo_rtv, TRUE, nullptr);
        command_list_->RSSetViewports(1U, &bloom_half_viewport);
        command_list_->RSSetScissorRects(1U, &bloom_half_scissor);
        command_list_->SetPipelineState(photo_bokeh_pipeline_state_.Get());
        command_list_->DrawInstanced(3U, 1U, 0U, 0U);
        transition_photo(photo_far_target_.Get(), false);
        transition_photo(photo_near_target_.Get(), false);
        frame_metrics_.draw_calls += 2U;
        frame_metrics_.triangles += 2U;
    }
    command_list_->OMSetRenderTargets(1U, &backbuffer_rtv, FALSE, nullptr);
    command_list_->RSSetViewports(1U, &viewport);
    command_list_->RSSetScissorRects(1U, &scissor);
    command_list_->SetPipelineState(tone_map_pipeline_state_.Get());
    command_list_->DrawInstanced(3U, 1U, 0U, 0U);
    ++frame_metrics_.draw_calls;
    ++frame_metrics_.triangles;
    previous_temporal_clip_rows_ = current_clip_rows;
    previous_temporal_origin_xz_ = {static_cast<float>(camera_.center_x),
        static_cast<float>(camera_.center_y)};
    previous_temporal_camera_ = camera_;
    temporal_history_valid_ = visual_quality_ == 2U && inverse_valid;
    D3D12_RESOURCE_BARRIER depth_to_write{};
    depth_to_write.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    depth_to_write.Transition.pResource = depth_buffer_.Get();
    depth_to_write.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    depth_to_write.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    depth_to_write.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &depth_to_write);

    const auto copy_backbuffer = [&](ID3D12Resource* destination, D3D12_RESOURCE_STATES final_state) {
        D3D12_RESOURCE_BARRIER to_copy{};
        to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_copy.Transition.pResource = render_targets_[frame_index_].Get();
        to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &to_copy);
        D3D12_TEXTURE_COPY_LOCATION destination_location{};
        destination_location.pResource = destination;
        destination_location.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination_location.PlacedFootprint = capture_footprint;
        D3D12_TEXTURE_COPY_LOCATION source_location{};
        source_location.pResource = render_targets_[frame_index_].Get();
        source_location.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source_location.SubresourceIndex = 0U;
        command_list_->CopyTextureRegion(&destination_location, 0U, 0U, 0U, &source_location, nullptr);
        std::swap(to_copy.Transition.StateBefore, to_copy.Transition.StateAfter);
        to_copy.Transition.StateAfter = final_state;
        command_list_->ResourceBarrier(1, &to_copy);
    };
    frame_metrics_.scene_draw_calls = frame_metrics_.draw_calls;
    frame_metrics_.scene_triangles = frame_metrics_.triangles;
    if (non_ui_capture_readback) {
        copy_backbuffer(non_ui_capture_readback.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 13U);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 2U);
    if (ui_vertex_buffers_[frame_index_] && ui_index_buffers_[frame_index_] && !pending_ui_.indices.empty()) {
        command_list_->SetGraphicsRootSignature(ui_root_signature_.Get());
        if (ui_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{ui_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(0U,
                ui_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            frame_metrics_.ui_texture_switches = 1U;
        }
        command_list_->SetPipelineState(ui_pipeline_state_.Get());
        const auto vertex_view = ui_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(ui::UiRenderVertex));
        const auto index_view = ui_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 1, &vertex_view);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_ui_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.ui_draw_calls = 1U;
        frame_metrics_.ui_vertices = pending_ui_.vertices.size();
        frame_metrics_.triangles += static_cast<std::size_t>(pending_ui_.indices.size()) / 3U;
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 3U);
    if (final_capture_readback) {
        copy_backbuffer(final_capture_readback.Get(), D3D12_RESOURCE_STATE_PRESENT);
    } else {
        D3D12_RESOURCE_BARRIER barrier_to_present{};
        barrier_to_present.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier_to_present.Transition.pResource = render_targets_[frame_index_].Get();
        barrier_to_present.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier_to_present.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        barrier_to_present.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &barrier_to_present);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 1U);
    command_list_->ResolveQueryData(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start, timestamps_per_frame,
        timestamp_readback_.Get(), static_cast<UINT64>(timestamp_start) * sizeof(std::uint64_t));
    const auto command_list_close_started = std::chrono::steady_clock::now();
    throw_if_failed(command_list_->Close(), "Close command list");
    frame_metrics_.command_list_close_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - command_list_close_started).count();
    ID3D12CommandList* lists[] = {command_list_.Get()};
    const auto execute_started = std::chrono::steady_clock::now();
    command_queue_->ExecuteCommandLists(1, lists);
    frame_metrics_.execute_command_lists_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - execute_started).count();
    const UINT present_interval = vsync_ ? 1U : 0U;
    const UINT present_flags = (!vsync_ && tearing_supported_) ? DXGI_PRESENT_ALLOW_TEARING : 0U;
    const auto present_started = std::chrono::steady_clock::now();
    throw_if_device_failed(swapchain_->Present(present_interval, present_flags), "Present");
    frame_metrics_.present_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - present_started).count();
    const auto submitted_value = next_fence_value_++;
    const auto queue_signal_started = std::chrono::steady_clock::now();
    throw_if_device_failed(command_queue_->Signal(fence_.Get(), submitted_value), "Signal fence");
    frame_metrics_.queue_signal_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - queue_signal_started).count();
    fence_values_[frame_index_] = submitted_value;
    timestamp_pending_[frame_index_] = true;
    if (capture_path) {
        const auto capture_wait_started = std::chrono::steady_clock::now();
        if (fence_->GetCompletedValue() < submitted_value) {
            throw_if_failed(fence_->SetEventOnCompletion(submitted_value, fence_event_),
                "SetEventOnCompletion capture fence");
            wait_for_gpu_fence("Capture fence");
        }
        frame_metrics_.frame_capture_fence_wait_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - capture_wait_started).count();
        completed_frame_capture_ = finish_frame_capture(*capture_path, final_capture_readback.Get(),
            non_ui_capture_readback.Get(), capture_footprint, extent_.width, extent_.height,
            rendered_frame_serial, frame_metrics_);
        frame_metrics_.frame_capture_completed = true;
        frame_metrics_.frame_capture_succeeded = completed_frame_capture_->success;
        frame_metrics_.frame_capture_total_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - capture_started).count();
        pending_frame_capture_.reset();
    }
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    update_resource_pool_metrics();
    resource_creations_after_last_frame_ = frame_metrics_.resource_creations;
    finish_cpu_phase(5);
    frame_metrics_.cpu_submission_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cpu_start).count();
}

void Dx12Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (!initialized_ || width == 0 || height == 0) return;
    if (extent_.width == width && extent_.height == height) return;
    wait_idle();
    release_render_targets();
    release_post_process_resources();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    const UINT swapchain_flags = tearing_supported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0U;
    throw_if_device_failed(swapchain_->ResizeBuffers(frame_count, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM, swapchain_flags), "ResizeBuffers");
    extent_ = {width, height};
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    create_render_targets();
    create_depth_buffer();
    create_post_process_resources();
}

void Dx12Renderer::wait_idle() {
    if (!command_queue_ || !fence_) return;
    ++frame_metrics_.wait_idle_calls;
    const auto value = next_fence_value_++;
    throw_if_device_failed(command_queue_->Signal(fence_.Get(), value), "Signal idle fence");
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion idle fence");
    wait_for_gpu_fence("Idle fence");
}

void Dx12Renderer::simulate_device_failure_for_test() const {
    throw_if_device_failed(DXGI_ERROR_DEVICE_REMOVED, "Simulated GPU operation");
}

void Dx12Renderer::shutdown() noexcept {
    if (!initialized_ && !device_) return;
    try { wait_idle(); } catch (...) { core::log(core::LogLevel::Error, "DirectX 12 wait during shutdown failed"); }
    pending_default_copies_.clear();
    pending_default_staging_.clear();
    for (auto& staging : in_flight_default_staging_) staging.clear();
    retired_default_buffers_.clear();
    reusable_default_buffers_.clear();
    reusable_upload_buffers_.clear();
    default_resident_.clear();
    default_resident_bytes_ = 0;
    pending_frame_capture_.reset();
    completed_frame_capture_.reset();
    release_render_targets();
    release_post_process_resources();
    vertex_buffer_.reset();
    index_buffer_.reset();
    traffic_buffer_.reset();
    road_pages_.clear();
    for (auto& staged : staged_road_pages_) staged.clear();
    staged_road_lod_has_allocated_.fill(false);
    active_road_lod_ = CorridorRenderLod::Near;
    terrain_pages_.clear();
    staged_terrain_pages_.clear();
    water_pages_.clear();
    metro_ground_fallback_ = {};
    metro_overview_ = {};
    staged_metro_overview_ = {};
    instance_batches_.clear();
    building_vertex_buffer_.reset();
    building_index_buffer_.reset();
    authored_vertex_delta_.clear(); authored_index_delta_.clear(); authored_traffic_delta_.clear();
    authored_upload_metrics_ = {};
    authored_building_vertex_buffer_.reset();
    building_details_.clear();
    selected_building_details_.clear();
    authored_building_index_buffer_.reset();
    authored_building_traffic_buffer_.reset();
    authored_building_index_count_ = 0U;
    authored_visibility_ranges_.clear();
    authored_smoke_ranges_.clear();
    authored_spatial_cache_.clear();
    authored_stable_indices_.clear();
    authored_stable_indices_.clear();
    authored_building_used_bytes_ = 0U;
    building_texture_array_.Reset();
    building_texture_heap_.Reset();
    road_texture_array_.Reset();
    road_texture_heap_.Reset();
    ui_font_texture_.Reset();
    ui_icon_texture_.Reset();
    ui_texture_heap_.Reset();
    ui_root_signature_.Reset();
    ui_font_generation_ = 0U;
    ui_icon_content_hash_ = 0U;
    ui_icon_atlas_bytes_ = 0U;
    ui_icon_atlas_pages_ = 0U;
    ui_srv_descriptor_size_ = 0U;
    for (auto& buffer : preview_vertex_buffers_) buffer.reset();
    for (auto& buffer : preview_index_buffers_) buffer.reset();
    for (auto& buffer : preview_traffic_buffers_) buffer.reset();
    for (auto& buffer : water_vertex_buffers_) buffer.reset();
    for (auto& buffer : water_index_buffers_) buffer.reset();
    for (auto& buffer : water_traffic_buffers_) buffer.reset();
    for (auto& buffer : rail_vertex_buffers_) buffer.reset();
    for (auto& buffer : rail_index_buffers_) buffer.reset();
    for (auto& buffer : rail_traffic_buffers_) buffer.reset();
    for (auto& buffer : rail_train_vertex_buffers_) buffer.reset();
    for (auto& buffer : rail_train_index_buffers_) buffer.reset();
    for (auto& buffer : rail_train_traffic_buffers_) buffer.reset();
    for (auto& buffer : ui_vertex_buffers_) buffer.reset();
    for (auto& buffer : ui_index_buffers_) buffer.reset();
    pending_preview_ = {};
    pending_water_ = {};
    pending_rail_ = {};
    pending_rail_train_ = {};
    pending_props_ = {};
    for (auto& buffer : props_vertex_buffers_) buffer.reset();
    for (auto& buffer : props_index_buffers_) buffer.reset();
    for (auto& buffer : props_traffic_buffers_) buffer.reset();
    std::fill(std::begin(props_buffer_revisions_), std::end(props_buffer_revisions_), 0);
    pending_ui_ = {};
    index_count_ = 0;
    building_mesh_prototypes_.clear();
    building_mesh_catalog_hash_ = 0U;
    building_texture_slices_ = 0;
    building_texture_bytes_ = 0;
    road_texture_slices_ = 0;
    road_texture_bytes_ = 0;
    building_pipeline_state_.Reset();
    building_shadow_pipeline_state_.Reset();
    ui_pipeline_state_.Reset();
    ssao_pipeline_state_.Reset();
    temporal_pipeline_state_.Reset();
    bloom_extract_pipeline_state_.Reset();
    bloom_downsample_pipeline_state_.Reset();
    tone_map_pipeline_state_.Reset();
    photo_prepare_pipeline_state_.Reset();
    photo_bokeh_pipeline_state_.Reset();
    post_process_root_signature_.Reset();
    for (auto& buffer : post_constant_buffers_) buffer.reset();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    shadow_map_.Reset();
    shadow_cache_key_.clear();
    shadow_dsv_heap_.Reset();
    pipeline_state_.Reset();
    road_pipeline_state_.Reset();
    road_shadow_pipeline_state_.Reset();
    preview_pipeline_state_.Reset();
    terrain_pipeline_state_.Reset();
    terrain_shadow_pipeline_state_.Reset();
    terrain_overview_pipeline_state_.Reset();
    terrain_detail_pipeline_state_.Reset();
    overview_overlay_pipeline_state_.Reset();
    root_signature_.Reset();
    command_list_.Reset();
    for (auto& allocator : command_allocators_) allocator.Reset();
    if (fence_event_) { CloseHandle(fence_event_); fence_event_ = nullptr; }
    fence_.Reset();
    timestamp_readback_.Reset();
    timestamp_query_heap_.Reset();
    rtv_heap_.Reset();
    swapchain_.Reset();
    command_queue_.Reset();
    device_.Reset();
    factory_.Reset();
    initialized_ = false;
}

} // namespace metroplex::graphics::dx12
