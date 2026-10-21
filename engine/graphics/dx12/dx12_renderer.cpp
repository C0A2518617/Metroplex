#include "shaders/parcel_material.h"
#include "shaders/vehicle_material.h"
#include "shaders/junction_signal_phase.h"
#include "shaders/retail_operations.h"
#include <atomic>
#include <bit>
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/day_night.h"
#include "engine/graphics/color_space.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/road_art_contract.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/street_lighting.h"
#include "engine/graphics/forest_lod.h"
#include "engine/graphics/sun_shadow.h"
#include "engine/graphics/terrain_shadow_coverage.h"
#include "engine/graphics/authored_surface_tags.h"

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
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

namespace {

constexpr DXGI_FORMAT scene_color_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT ssao_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr std::size_t staged_road_allocation_limit = 2U;
constexpr std::size_t staged_road_creation_limit = 3U;
constexpr std::size_t staged_resource_creation_limit = 6U;

std::vector<std::uint32_t> vehicle_glazing_indices(const RoadRenderMesh& mesh) {
    std::vector<std::uint32_t> indices;
    if(mesh.structural_values.size()!=mesh.vertices.size())return indices;
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto vertex=mesh.indices[i];
        if(vertex>=mesh.vertices.size() ||
            !is_vehicle_clear_glazing(mesh.structural_values[vertex],mesh.vertices[vertex].road_flags))continue;
        indices.insert(indices.end(),{mesh.indices[i],mesh.indices[i+1U],mesh.indices[i+2U]});
    }
    return indices;
}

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
    create_material_normal_maps();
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
    static_assert(shadow_cascade_count_ == sun_shadow_cascade_count);
    for (auto& key : shadow_cache_keys_) key.clear();
    D3D12_DESCRIPTOR_HEAP_DESC dsv_heap_description{};
    dsv_heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsv_heap_description.NumDescriptors = shadow_cascade_count_;
    throw_if_failed(device_->CreateDescriptorHeap(&dsv_heap_description,
        IID_PPV_ARGS(&shadow_dsv_heap_)), "CreateDescriptorHeap(shadow DSV)");
    throw_if_failed(device_->CreateDescriptorHeap(&dsv_heap_description,
        IID_PPV_ARGS(&static_shadow_dsv_heap_)), "CreateDescriptorHeap(static shadow DSV)");

    D3D12_HEAP_PROPERTIES heap_properties{};
    heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    description.Width = shadow_map_size_;
    description.Height = shadow_map_size_;
    description.DepthOrArraySize = shadow_cascade_count_;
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
    throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE,
        &description, D3D12_RESOURCE_STATE_COPY_SOURCE, &clear_value,
        IID_PPV_ARGS(&static_shadow_map_)), "CreateCommittedResource(static directional shadow map)");
    D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
    dsv.Texture2DArray.ArraySize = 1U;
    auto handle = shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT cascade = 0; cascade < shadow_cascade_count_; ++cascade) {
        dsv.Texture2DArray.FirstArraySlice = cascade;
        device_->CreateDepthStencilView(shadow_map_.Get(), &dsv, handle);
        handle.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    }
    handle = static_shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT cascade = 0; cascade < shadow_cascade_count_; ++cascade) {
        dsv.Texture2DArray.FirstArraySlice = cascade;
        device_->CreateDepthStencilView(static_shadow_map_.Get(), &dsv, handle);
        handle.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    }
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
    constexpr float scene_clear[]{0.035F, 0.055F, 0.10F, 0.0F};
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
    std::unique_ptr<Dx12Buffer> result;
    try {
        result = std::make_unique<Dx12Buffer>(device_.Get(), description, initial_data);
    } catch (...) {
        // E_OUTOFMEMORY can mean system commit exhaustion in an UPLOAD heap,
        // not just local VRAM. Record both budgets at the failed allocation;
        // checking free VRAM after the process exits cannot distinguish them.
        MEMORYSTATUSEX system_memory{};
        system_memory.dwLength = sizeof(system_memory);
        const bool system_available = GlobalMemoryStatusEx(&system_memory) != FALSE;
        DXGI_QUERY_VIDEO_MEMORY_INFO local{},nonlocal{};
        ComPtr<IDXGIAdapter3> adapter;
        const bool adapter_available = factory_ && device_ && SUCCEEDED(
            factory_->EnumAdapterByLuid(device_->GetAdapterLuid(), IID_PPV_ARGS(&adapter)));
        const bool local_available = adapter_available && SUCCEEDED(adapter->QueryVideoMemoryInfo(
            0U, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local));
        const bool nonlocal_available = adapter_available && SUCCEEDED(adapter->QueryVideoMemoryInfo(
            0U, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonlocal));
        update_resource_pool_metrics();
        core::log_format(core::LogLevel::Error,
            "DX12 buffer allocation failed: bytes={} heap={} category={} frame={} "
            "camera_height={:.2f} pitch={:.3f} system_valid={} commit_available={} physical_available={} "
            "local_valid={} local_usage={} local_budget={} nonlocal_valid={} nonlocal_usage={} nonlocal_budget={} "
            "default_live={} default_retired={} default_pooled={} upload_pending={} upload_in_flight={} upload_pooled={} "
            "authored_used={} rail_vertices={} train_vertices={} road_actor_vertices={} actor_templates={}",
            description.size_bytes, description.cpu_visible ? "UPLOAD" : "DEFAULT",
            static_cast<unsigned>(resource_category_), frame_serial_, camera_.world_height, camera_.pitch,
            system_available, system_memory.ullAvailPageFile, system_memory.ullAvailPhys,
            local_available, local.CurrentUsage, local.Budget,
            nonlocal_available, nonlocal.CurrentUsage, nonlocal.Budget,
            frame_metrics_.live_default_bytes, frame_metrics_.retired_default_bytes,
            frame_metrics_.pooled_default_bytes, frame_metrics_.pending_upload_bytes,
            frame_metrics_.in_flight_upload_bytes, frame_metrics_.pooled_upload_bytes,
            authored_building_used_bytes_, pending_rail_.vertices.size(), pending_rail_train_.vertices.size(),
            road_actors_.pending.vertices.size(), road_actor_instance_templates_.size());
        throw;
    }
    frame_metrics_.resource_creation_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return result;
}

void Dx12Renderer::create_graphics_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "basic_vs.cso");
    const auto foliage_instance_vertex_shader = read_binary_file(
        shader_directory / "foliage_instanced_vs.cso");
    const auto road_actor_vertex_shader = read_binary_file(
        shader_directory / "road_actor_vs.cso");
    const auto road_actor_instance_vertex_shader = read_binary_file(
        shader_directory / "road_actor_instanced_vs.cso");
    const auto foliage_transition_pixel_shader = read_binary_file(
        shader_directory / "foliage_transition_ps.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "basic_ps.cso");
    const auto authored_opaque_pixel_shader = read_binary_file(
        shader_directory / "authored_opaque_ps.cso");
    const auto opaque_overlay_pixel_shader = read_binary_file(
        shader_directory / "opaque_overlay_ps.cso");
    const auto opaque_overlay_depth_shader = read_binary_file(
        shader_directory / "opaque_overlay_depth_ps.cso");
    const auto transparent_overlay_pixel_shader = read_binary_file(
        shader_directory / "transparent_overlay_ps.cso");
    const auto foliage_depth_shader = read_binary_file(shader_directory / "foliage_depth_ps.cso");

    D3D12_ROOT_PARAMETER camera_parameter{};
    camera_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    camera_parameter.Constants.ShaderRegister = 0;
    camera_parameter.Constants.RegisterSpace = 0;
    camera_parameter.Constants.Num32BitValues = 20;
    camera_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE texture_ranges[3]{};
    texture_ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_ranges[0].NumDescriptors = 4;
    texture_ranges[0].BaseShaderRegister = 0;
    texture_ranges[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    texture_ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_ranges[1].NumDescriptors = 1;
    texture_ranges[1].BaseShaderRegister = 7;
    texture_ranges[1].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    texture_ranges[2].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_ranges[2].NumDescriptors = 2;
    texture_ranges[2].BaseShaderRegister = 8;
    texture_ranges[2].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[9]{}; parameters[0] = camera_parameter;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; parameters[1].DescriptorTable.NumDescriptorRanges = 3; parameters[1].DescriptorTable.pDescriptorRanges = texture_ranges; parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[2].Constants.ShaderRegister = 1; parameters[2].Constants.Num32BitValues = 1; parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[3].Constants.ShaderRegister = 2; parameters[3].Constants.Num32BitValues = 10; parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[4].Descriptor.ShaderRegister = 3;
    parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[5].Descriptor.ShaderRegister = 4U;
    parameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[6].Constants.ShaderRegister = 4U;
    parameters[6].Constants.Num32BitValues = 2U;
    parameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[7].Descriptor.ShaderRegister = 5U;
    parameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[8].Descriptor.ShaderRegister = 6U;
    parameters[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const std::array<std::uint32_t, 8U> empty_material_field{};
    terrain_material_field_empty_ = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{sizeof(empty_material_field), true}, std::as_bytes(std::span(empty_material_field)));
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
    shadow_description.RasterizerState.DepthBias = 60;
    shadow_description.RasterizerState.DepthBiasClamp = 0.00008F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 1.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&road_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(road shadow)");
    auto opaque_overlay_shadow_description=shadow_description;
    opaque_overlay_shadow_description.PS={opaque_overlay_depth_shader.data(),
        opaque_overlay_depth_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &opaque_overlay_shadow_description,
        IID_PPV_ARGS(&opaque_overlay_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(opaque dynamic overlay shadow)");
    throw_if_failed(device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&pipeline_state_)), "CreateGraphicsPipelineState");
    auto authored_opaque_description=pipeline_description;
    authored_opaque_description.PS={authored_opaque_pixel_shader.data(),
        authored_opaque_pixel_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&authored_opaque_description,
        IID_PPV_ARGS(&authored_opaque_pipeline_state_)),
        "CreateGraphicsPipelineState(authored opaque)");
    constexpr D3D12_INPUT_ELEMENT_DESC foliage_instance_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TRAFFIC",0,DXGI_FORMAT_R8_UINT,1,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"INSTANCE_POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_SCALE",0,DXGI_FORMAT_R32_FLOAT,2,12,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_YAW",0,DXGI_FORMAT_R32_FLOAT,2,16,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_COVER",0,DXGI_FORMAT_R32_UINT,2,20,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_ID",0,DXGI_FORMAT_R32G32_UINT,2,24,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1}
    };
    auto foliage_description = pipeline_description;
    foliage_description.InputLayout = {foliage_instance_elements,
        static_cast<UINT>(std::size(foliage_instance_elements))};
    foliage_description.VS = {foliage_instance_vertex_shader.data(), foliage_instance_vertex_shader.size()};
    foliage_description.PS = {foliage_transition_pixel_shader.data(), foliage_transition_pixel_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&foliage_description,
        IID_PPV_ARGS(&foliage_instance_pipeline_state_)),
        "CreateGraphicsPipelineState(instanced foliage)");
    auto foliage_shadow_description = shadow_description;
    foliage_shadow_description.InputLayout = foliage_description.InputLayout;
    foliage_shadow_description.VS = foliage_description.VS;
    throw_if_failed(device_->CreateGraphicsPipelineState(&foliage_shadow_description,
        IID_PPV_ARGS(&foliage_instance_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(instanced foliage shadow)");
    auto water_description = pipeline_description;
    water_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    auto& water_blend = water_description.BlendState.RenderTarget[0];
    water_blend.BlendEnable = TRUE;
    // Transmission is already evaluated by the water shader. Blending the
    // riverbed again here made resident pages 6% browner than their continuation.
    water_blend.SrcBlend = D3D12_BLEND_ONE;
    water_blend.DestBlend = D3D12_BLEND_ZERO;
    water_blend.BlendOp = D3D12_BLEND_OP_ADD;
    water_blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    // Water supplies its own SSR and must clear the opaque reflection guide.
    water_blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    water_blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &water_description, IID_PPV_ARGS(&water_pipeline_state_)),
        "CreateGraphicsPipelineState(water reflection)");
    // Reserve resident water pixels before drawing the opaque landscape. Its
    // refraction source must contain the riverbed, never a second water layer.
    auto water_coverage = pipeline_description;
    water_coverage.PS = {};
    water_coverage.BlendState.RenderTarget[0].RenderTargetWriteMask = 0U;
    water_coverage.DepthStencilState.DepthEnable = FALSE;
    water_coverage.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    water_coverage.DepthStencilState.StencilEnable = TRUE;
    water_coverage.DepthStencilState.StencilReadMask = 2U;
    water_coverage.DepthStencilState.StencilWriteMask = 2U;
    water_coverage.DepthStencilState.FrontFace = {D3D12_STENCIL_OP_KEEP,
        D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS};
    water_coverage.DepthStencilState.BackFace = water_coverage.DepthStencilState.FrontFace;
    throw_if_failed(device_->CreateGraphicsPipelineState(&water_coverage,
        IID_PPV_ARGS(&water_coverage_pipeline_state_)),
        "CreateGraphicsPipelineState(resident water coverage)");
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
    pipeline_description.PS = {opaque_overlay_pixel_shader.data(),
        opaque_overlay_pixel_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&opaque_overlay_pipeline_state_)),
        "CreateGraphicsPipelineState(opaque overlay reflection guide)");
    constexpr D3D12_INPUT_ELEMENT_DESC actor_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TRAFFIC",0,DXGI_FORMAT_R8_UINT,1,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"POSITION",1,DXGI_FORMAT_R32G32B32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}
    };
    auto actor_description = pipeline_description;
    actor_description.InputLayout = {actor_elements, static_cast<UINT>(std::size(actor_elements))};
    actor_description.VS = {road_actor_vertex_shader.data(), road_actor_vertex_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &actor_description, IID_PPV_ARGS(&road_actor_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated road actors)");
    auto actor_shadow_description = opaque_overlay_shadow_description;
    actor_shadow_description.InputLayout = actor_description.InputLayout;
    actor_shadow_description.VS = actor_description.VS;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &actor_shadow_description, IID_PPV_ARGS(&road_actor_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated road actor shadow)");
    constexpr D3D12_INPUT_ELEMENT_DESC actor_instance_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TRAFFIC",0,DXGI_FORMAT_R8_UINT,1,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"INSTANCE_POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_YAW",0,DXGI_FORMAT_R32_UINT,2,12,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_PREVIOUS_POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,2,16,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_PREVIOUS_YAW",0,DXGI_FORMAT_R32_UINT,2,28,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_TINT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,2,32,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_ID",0,DXGI_FORMAT_R32G32_UINT,2,48,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_TEMPLATE",0,DXGI_FORMAT_R32_UINT,2,56,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
        {"INSTANCE_GAIT",0,DXGI_FORMAT_R32_UINT,2,60,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1}
    };
    auto actor_instance_description=actor_description;
    actor_instance_description.InputLayout={actor_instance_elements,static_cast<UINT>(std::size(actor_instance_elements))};
    actor_instance_description.VS={road_actor_instance_vertex_shader.data(),road_actor_instance_vertex_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&actor_instance_description,
        IID_PPV_ARGS(&road_actor_instance_pipeline_state_)),"CreateGraphicsPipelineState(instanced road actors)");
    auto actor_instance_shadow=actor_shadow_description;
    actor_instance_shadow.InputLayout=actor_instance_description.InputLayout;
    actor_instance_shadow.VS=actor_instance_description.VS;
    throw_if_failed(device_->CreateGraphicsPipelineState(&actor_instance_shadow,
        IID_PPV_ARGS(&road_actor_instance_shadow_pipeline_state_)),"CreateGraphicsPipelineState(instanced actor shadow)");
    pipeline_description.PS = {transparent_overlay_pixel_shader.data(),
        transparent_overlay_pixel_shader.size()};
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
    auto authored_glass_description=pipeline_description;
    authored_glass_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    throw_if_failed(device_->CreateGraphicsPipelineState(&authored_glass_description,
        IID_PPV_ARGS(&authored_glass_pipeline_state_)),
        "CreateGraphicsPipelineState(authored clear glazing)");
    auto actor_transparent_description = pipeline_description;
    actor_transparent_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    actor_transparent_description.InputLayout = actor_description.InputLayout;
    actor_transparent_description.VS = actor_description.VS;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &actor_transparent_description, IID_PPV_ARGS(&road_actor_transparent_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated transparent road actors)");
    auto actor_instance_transparent=actor_transparent_description;
    actor_instance_transparent.InputLayout=actor_instance_description.InputLayout;
    actor_instance_transparent.VS=actor_instance_description.VS;
    throw_if_failed(device_->CreateGraphicsPipelineState(&actor_instance_transparent,
        IID_PPV_ARGS(&road_actor_instance_transparent_pipeline_state_)),"CreateGraphicsPipelineState(instanced transparent actors)");
    // The overview blend PSO contains ordinary opaque semantic layers as well
    // as soft city-light quads; restore the unsplit shader after constructing
    // the explicit mixed-overlay pair above.
    pipeline_description.PS = {pixel_shader.data(), pixel_shader.size()};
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
    shadow_description.RasterizerState.DepthBias = 60;
    shadow_description.RasterizerState.DepthBiasClamp = 0.00008F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 1.0F;
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&terrain_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain shadow)");
    const auto fallback_shadow_shader = read_binary_file(shader_directory / "terrain_shadow_ps.cso");
    shadow_description.PS = {fallback_shadow_shader.data(), fallback_shadow_shader.size()};
    throw_if_failed(device_->CreateGraphicsPipelineState(&shadow_description,
        IID_PPV_ARGS(&terrain_fallback_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain geographic shadow coverage)");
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
    // Read only the preceding representation's ownership bits. Reading the
    // bit this draw writes rejects its own later, nearer triangles and leaves
    // hard triangular holes on overlapping mountain slopes.
    stencil.StencilReadMask = 1U;
    stencil.StencilWriteMask = 4U;
    stencil.FrontFace.StencilPassOp = D3D12_STENCIL_OP_REPLACE;
    stencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_EQUAL;
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&terrain_fallback_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain adaptive fallback)");
    stencil.StencilReadMask = 1U | 4U;
    stencil.StencilWriteMask = 8U;
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&terrain_overview_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain overview)");
    // Independent ownership bit: ground coverage must not cut holes in water,
    // and neither overview may render beneath ready transparent water pages.
    stencil.StencilReadMask = 2U;
    stencil.StencilWriteMask = 2U;
    stencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_NOT_EQUAL;
    stencil.BackFace = stencil.FrontFace;
    // Water is opaque radiance; alpha carries its post-process reflection tag.
    pipeline_description.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    pipeline_description.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    throw_if_failed(device_->CreateGraphicsPipelineState(
        &pipeline_description, IID_PPV_ARGS(&terrain_water_pipeline_state_)),
        "CreateGraphicsPipelineState(landscape water coverage)");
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
    shadow_description.RasterizerState.DepthBias = 60;
    shadow_description.RasterizerState.DepthBiasClamp = 0.00008F;
    shadow_description.RasterizerState.SlopeScaledDepthBias = 1.0F;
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
            auto chain=make_mip_chain(std::move(pixels));
            if (texture.id==56U && chain.back().size()==4U) {
                const auto terminal=alpha_weighted_terminal_mip(
                    std::span<const std::byte>{chain.front()});
                for (std::size_t channel=0U;channel<4U;++channel)
                    chain.back()[channel]=std::byte{terminal[channel]};
            }
            images.push_back(std::move(chain));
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
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{}; heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap_desc.NumDescriptors = 7; heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&building_texture_heap_)), "CreateDescriptorHeap(building textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2DArray.MipLevels = mip_levels; srv.Texture2DArray.ArraySize = building_texture_slices_; device_->CreateShaderResourceView(building_texture_array_.Get(), &srv, building_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = building_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{}; shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2DArray.MipLevels = 1U; shadow_srv.Texture2DArray.ArraySize = shadow_cascade_count_;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    write_scene_sampling_descriptors();
    // Road textures are already initialized. Expose the Mid prop atlas from
    // the building array at t8 in both heaps: parcel tiles mix road/ground
    // material IDs and cards in one draw, with no duplicate mesh submission.
    if (building_texture_array_ && building_texture_slices_ != 0U) {
        D3D12_SHADER_RESOURCE_VIEW_DESC prop_atlas{};
        prop_atlas.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        prop_atlas.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        prop_atlas.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        prop_atlas.Texture2DArray.MipLevels = building_texture_array_->GetDesc().MipLevels;
        prop_atlas.Texture2DArray.FirstArraySlice =
            building_texture_slices_ >= 121U ? 120U : 0U;
        prop_atlas.Texture2DArray.ArraySize = 1U;
        const auto descriptor_step = device_->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
            if (!heap) continue;
            auto handle = heap->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<SIZE_T>(5U) * descriptor_step;
            device_->CreateShaderResourceView(building_texture_array_.Get(),
                &prop_atlas, handle);
        }
    }
    // One road-array slice is exposed independently at t9 in both heaps.
    // Public-space tiles also contain authored building/ground materials, so
    // their sign artwork cannot assume that the interchangeable t0 is roads.
    if (road_texture_array_ && road_texture_slices_ > road_japanese_sign_texture_slice) {
        D3D12_SHADER_RESOURCE_VIEW_DESC sign_atlas{};
        sign_atlas.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        sign_atlas.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        sign_atlas.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sign_atlas.Texture2DArray.MipLevels = road_texture_array_->GetDesc().MipLevels;
        sign_atlas.Texture2DArray.FirstArraySlice = road_japanese_sign_texture_slice;
        sign_atlas.Texture2DArray.ArraySize = 1U;
        const auto descriptor_step = device_->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
            if (!heap) continue;
            auto handle = heap->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<SIZE_T>(6U) * descriptor_step;
            device_->CreateShaderResourceView(road_texture_array_.Get(), &sign_atlas, handle);
        }
    }
    factory.Reset(); if (uninitialize_com) CoUninitialize(); core::log(core::LogLevel::Info, "manifest building textures uploaded to a mipmapped shared DX12 texture array");
}

void Dx12Renderer::create_road_textures() {
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "CoCreateInstance(WIC road textures)");
    constexpr std::uint32_t width = 1024U;
    constexpr std::uint32_t height = 1024U;
    constexpr std::uint32_t bytes_per_pixel = 4U;
    constexpr std::uint32_t mip_levels = 11U;
    const auto fallback = [](std::size_t slice) {
        std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        // Reserved road art stays transparent until explicitly assigned. A
        // missing approved texture must never produce an opaque grey decal.
        if (slice == 17U || slice == 18U || slice == road_japanese_sign_texture_slice) return pixels;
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
                if (slice == 15U) { red = 90U; green = 65U; blue = 48U; }
                if (slice == 16U) { red = 120U; green = 112U; blue = 104U; }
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
    // Keep slice identities stable: the higher fidelity sources replace only
    // the pixels behind the established asphalt/concrete-paver slots.
    const std::array<std::filesystem::path, 24> paths{texture_root / "asphalt_fine_japan_02.png", texture_root / "dirt.png",
        texture_root / "white_line.png", texture_root / "concrete.png",
        texture_root / "pavement_concrete_japan_02.png", texture_root / "grass.png",
        texture_root / "tenji_circle.png", texture_root / "tenji_stripe.png",
        texture_root / "terrain_meadow_lowland_03.png", texture_root / "terrain_dry_grass_01.png",
        texture_root / "terrain_soil_hillside_01.png", texture_root / "terrain_rock_weathered_01.png",
        texture_root / "terrain_shore_alluvium_02.png",
        texture_root / "foliage_broadleaf_spray_02.png", texture_root / "bark_zelkova_01.png",
        texture_root / "terrain_forest_floor_01.png", texture_root / "terrain_scree_angular_01.png",
        road_stop_word_art_assigned ? texture_root / "marking_tomare_01.png" : std::filesystem::path{},
        road_speed_digit_art_assigned ? texture_root / "sign_speed_digits_01.png" : std::filesystem::path{},
        texture_root / "decals/asphalt_patch_atlas_01.png",
        texture_root / "masks/asphalt_wheel_wear_01.png",
        texture_root / "masks/road_marking_chipping_01.png",
        texture_root / "japanese_road_signs_01.png",
        texture_root / "station_equipment_atlas_01.png"};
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
        auto chain=make_mip_chain(std::move(pixels));
        if (slice==13U && chain.back().size()==4U) {
            const auto terminal=alpha_weighted_terminal_mip(
                std::span<const std::byte>{chain.front()});
            for (std::size_t channel=0U;channel<4U;++channel)
                chain.back()[channel]=std::byte{terminal[channel]};
        }
        images.push_back(std::move(chain));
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
    heap_desc.NumDescriptors = 7U;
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
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2DArray.MipLevels = 1U;
    shadow_srv.Texture2DArray.ArraySize = shadow_cascade_count_;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    write_scene_sampling_descriptors();
    factory.Reset();
    if (uninitialize_com) CoUninitialize();
    core::log(core::LogLevel::Info,
        "Japanese road presentation textures uploaded to a shared DX12 texture array");
}

void Dx12Renderer::create_material_normal_maps() {
    core::log(core::LogLevel::Info, "normal maps: begin WIC setup");
    constexpr UINT width = 512U, height = 512U, mip_levels = 10U;
    constexpr std::size_t bytes_per_pixel = 4U;
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "CoCreateInstance(normal-map WIC)");
    const auto root = shipping::RuntimePaths::from_process().asset_root / "textures";
    const auto upload_one = [&](const std::filesystem::path& path,
        ComPtr<ID3D12Resource>& texture, ID3D12DescriptorHeap* heap) {
        core::log(core::LogLevel::Info,
            std::format("normal maps: begin {}", path.filename().string()));
        std::vector<std::byte> base(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        for (std::size_t offset = 0; offset < base.size(); offset += bytes_per_pixel) {
            base[offset] = std::byte{128}; base[offset + 1U] = std::byte{128};
            base[offset + 2U] = std::byte{255}; base[offset + 3U] = std::byte{255};
        }
        ComPtr<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder))) {
            ComPtr<IWICBitmapFrameDecode> frame;
            UINT source_width = 0U, source_height = 0U;
            if (SUCCEEDED(decoder->GetFrame(0U, &frame)) &&
                SUCCEEDED(frame->GetSize(&source_width, &source_height)) &&
                source_width && source_height) {
                IWICBitmapSource* source = frame.Get();
                ComPtr<IWICBitmapScaler> scaler;
                if (source_width != width || source_height != height) {
                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(source, width, height,
                            WICBitmapInterpolationModeFant))) source = scaler.Get();
                    else source = nullptr;
                }
                ComPtr<IWICFormatConverter> converter;
                if (source && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                    SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA,
                        WICBitmapDitherTypeNone, nullptr, 0.0,
                        WICBitmapPaletteTypeCustom)))
                    (void)converter->CopyPixels(nullptr, width * bytes_per_pixel,
                        static_cast<UINT>(base.size()), reinterpret_cast<BYTE*>(base.data()));
            }
        } else {
            core::log(core::LogLevel::Warning,
                std::format("normal map unavailable: {}; using flat normal", path.string()));
        }
        core::log(core::LogLevel::Info, "normal maps: source decoded or flat fallback");
        std::array<std::vector<std::byte>, mip_levels> mips{};
        mips[0] = std::move(base);
        for (UINT level = 1U; level < mip_levels; ++level) {
            const UINT source_width = width >> (level - 1U);
            const UINT destination_width = width >> level;
            const UINT destination_height = height >> level;
            auto& destination = mips[level];
            const auto& source = mips[level - 1U];
            destination.resize(static_cast<std::size_t>(destination_width) *
                destination_height * bytes_per_pixel);
            for (UINT y = 0U; y < destination_height; ++y)
                for (UINT x = 0U; x < destination_width; ++x) {
                    std::array<float, 3> normal{};
                    for (UINT oy = 0U; oy < 2U; ++oy)
                        for (UINT ox = 0U; ox < 2U; ++ox) {
                            const auto source_offset =
                                (static_cast<std::size_t>(2U * y + oy) * source_width +
                                    2U * x + ox) * bytes_per_pixel;
                            for (UINT channel = 0U; channel < 3U; ++channel)
                                normal[channel] += (std::to_integer<unsigned>(
                                    source[source_offset + channel]) / 255.0F * 2.0F - 1.0F);
                        }
                    const float length = std::sqrt(normal[0] * normal[0] +
                        normal[1] * normal[1] + normal[2] * normal[2]);
                    if (length > 1.0e-6F) for (auto& component : normal) component /= length;
                    else normal = {0.0F, 0.0F, 1.0F};
                    const auto offset = (static_cast<std::size_t>(y) * destination_width + x) *
                        bytes_per_pixel;
                    for (UINT channel = 0U; channel < 3U; ++channel)
                        destination[offset + channel] = std::byte{static_cast<unsigned char>(
                            std::clamp(std::round((normal[channel] * .5F + .5F) * 255.0F),
                                0.0F, 255.0F))};
                    destination[offset + 3U] = std::byte{255};
                }
        }
        core::log(core::LogLevel::Info, "normal maps: normalized mip chain complete");
        D3D12_HEAP_PROPERTIES default_heap{};
        default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC description{};
        description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        description.Width = width; description.Height = height;
        description.DepthOrArraySize = 1U; description.MipLevels = mip_levels;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // normals are linear data
        description.SampleDesc.Count = 1U;
        description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
            &description, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&texture)), "CreateCommittedResource(normal map)");
        core::log(core::LogLevel::Info, "normal maps: default resource allocated");
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, mip_levels> layouts{};
        std::array<UINT, mip_levels> row_counts{};
        std::array<UINT64, mip_levels> row_sizes{};
        UINT64 upload_size = 0U;
        device_->GetCopyableFootprints(&description, 0U, mip_levels, 0U,
            layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
        D3D12_HEAP_PROPERTIES upload_heap{};
        upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC upload_description{};
        upload_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        upload_description.Width = upload_size;
        upload_description.Height = 1U; upload_description.DepthOrArraySize = 1U;
        upload_description.MipLevels = 1U; upload_description.SampleDesc.Count = 1U;
        upload_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> upload;
        throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE,
            &upload_description, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&upload)), "CreateCommittedResource(normal map upload)");
        std::byte* mapped = nullptr;
        D3D12_RANGE no_read{0U, 0U};
        throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
            "Map(normal map upload)");
        core::log(core::LogLevel::Info, "normal maps: upload resource mapped");
        for (UINT level = 0U; level < mip_levels; ++level) {
            const UINT mip_width = width >> level, mip_height = height >> level;
            for (UINT y = 0U; y < mip_height; ++y)
                std::memcpy(mapped + layouts[level].Offset +
                    static_cast<std::size_t>(y) * layouts[level].Footprint.RowPitch,
                    mips[level].data() + static_cast<std::size_t>(y) * mip_width *
                        bytes_per_pixel,
                    static_cast<std::size_t>(mip_width) * bytes_per_pixel);
        }
        upload->Unmap(0U, nullptr);
        throw_if_failed(command_allocators_[0]->Reset(), "Reset normal map allocator");
        throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr),
            "Reset normal map command list");
        for (UINT level = 0U; level < mip_levels; ++level) {
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = texture.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = level;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = upload.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint = layouts[level];
            command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture.Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U, &barrier);
        throw_if_failed(command_list_->Close(), "Close normal map command list");
        ID3D12CommandList* lists[]{command_list_.Get()};
        command_queue_->ExecuteCommandLists(1U, lists);
        core::log(core::LogLevel::Info, "normal maps: copy submitted");
        wait_idle();
        core::log(core::LogLevel::Info, "normal maps: copy fence completed");
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = mip_levels;
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(4U) *
            device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device_->CreateShaderResourceView(texture.Get(), &view, handle);
        core::log(core::LogLevel::Info, "normal maps: SRV created");
    };
    upload_one(root / "roads/normal_asphalt_fine_japan_02.png", road_normal_map_,
        road_texture_heap_.Get());
    upload_one(root / "buildings/normal_concrete_fine_01.png", building_normal_map_,
        building_texture_heap_.Get());
    core::log(core::LogLevel::Info, "normal maps: both textures ready");
    // WIC interfaces must be released while this apartment is still active.
    // The existing colour-texture paths do the same before CoUninitialize.
    factory.Reset();
    if (uninitialize_com) CoUninitialize();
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
    retire_default_buffer(packed_road_vertices_);
    retire_default_buffer(packed_road_indices_);
    retire_default_buffer(packed_road_traffic_);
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
    for (auto& arena : staged_road_arenas_) arena = {};
    active_road_lod_ = CorridorRenderLod::Near;
    terrain_pages_.clear();
    water_pages_.clear();
    for (auto& buffer : fire_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : fire_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : fire_traffic_buffers_) retire_default_buffer(buffer);
    for (auto& revision : fire_buffer_revisions_) revision = 0;
    for (auto& buffer : preview_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : preview_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : preview_traffic_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : water_vertex_buffers_) buffer.reset();
    for (auto& buffer : water_index_buffers_) buffer.reset();
    for (auto& buffer : water_traffic_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_vertex_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_index_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_traffic_buffers_) buffer.reset();
    pending_fire_ = {};
    selected_fire_events_.clear();
    ++fire_revision_;
    pending_preview_ = {};
    pending_water_ = {};
    pending_disaster_water_ = {};
    ++disaster_water_revision_;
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

std::array<D3D12_VERTEX_BUFFER_VIEW, 2U> Dx12Renderer::road_page_vertex_views(
    const GpuRoadPage& page) const noexcept {
    if (!page.packed) return {page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
        page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
    auto vertices = packed_road_vertices_->vertex_buffer_view(sizeof(RoadRenderVertex));
    auto traffic = packed_road_traffic_->vertex_buffer_view(sizeof(std::uint8_t));
    vertices.BufferLocation += page.packed_vertex_offset;
    vertices.SizeInBytes = page.packed_vertex_bytes;
    traffic.BufferLocation += page.packed_traffic_offset;
    traffic.SizeInBytes = page.packed_traffic_bytes;
    return {vertices, traffic};
}

D3D12_INDEX_BUFFER_VIEW Dx12Renderer::road_page_index_view(const GpuRoadPage& page) const noexcept {
    if (!page.packed) return page.indices->index_buffer_view();
    auto indices = packed_road_indices_->index_buffer_view();
    indices.BufferLocation += page.packed_index_offset;
    indices.SizeInBytes = page.index_count * sizeof(std::uint32_t);
    return indices;
}

void Dx12Renderer::update_road_pages(std::span<const RoadRenderPage* const> pages) {
    if (!initialized_) throw std::logic_error("road page upload requires an initialized renderer");
    if (std::any_of(pages.begin(), pages.end(), [](const auto* page) { return page == nullptr; }))
        throw std::invalid_argument("road page upload contains a null page");
    const auto started = std::chrono::steady_clock::now();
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
    // A large initial city has thousands of independently cullable pages but
    // only a few MiB of road data. Keep page metadata/draws independent while
    // placing their immutable initial streams in three shared resources. This
    // avoids three committed resources and three copy/barrier records per page.
    std::size_t packed_vertex_count = 0U, packed_index_count = 0U, packed_traffic_count = 0U;
    bool pack_initial = road_pages_.empty() && !pages.empty();
    if (pack_initial) {
        for (const auto* page : pages) {
            pack_initial = pack_initial && checked_add(packed_vertex_count,
                page->mesh.vertices.size(), packed_vertex_count) &&
                checked_add(packed_index_count, page->mesh.indices.size(), packed_index_count) &&
                checked_add(packed_traffic_count, page->traffic_values.size(), packed_traffic_count);
        }
        // D3D12 buffer views expose a 32-bit byte size. Fall back to the
        // mature per-page path rather than truncate an offset or view.
        constexpr std::size_t maximum_packed_bytes = UINT_MAX - 4095U;
        pack_initial = pack_initial &&
            packed_vertex_count <= maximum_packed_bytes / sizeof(RoadRenderVertex) &&
            packed_index_count <= maximum_packed_bytes / sizeof(std::uint32_t) &&
            packed_traffic_count <= maximum_packed_bytes;
    }
    // Large initial cities must not duplicate all mesh streams on the CPU or
    // retain a second city-sized UPLOAD heap until the first frame. Preserve
    // all page geometry and offsets; upload existing page spans in bounded,
    // fence-completed chunks instead.
    const bool stream_initial = pack_initial &&
        (packed_vertex_count * sizeof(RoadRenderVertex) +
         packed_index_count * sizeof(std::uint32_t) + packed_traffic_count > 64U * 1024U * 1024U);
    if (stream_initial) {
        std::vector<std::span<const std::byte>> vertices, indices, traffic;
        vertices.reserve(pages.size()); indices.reserve(pages.size()); traffic.reserve(pages.size());
        road_pages_.reserve(pages.size());
        std::size_t vertex_offset=0U, index_offset=0U, traffic_offset=0U;
        for (const auto* page : pages) {
            vertices.push_back(std::as_bytes(std::span(page->mesh.vertices)));
            indices.push_back(std::as_bytes(std::span(page->mesh.indices)));
            traffic.push_back(std::as_bytes(std::span(page->traffic_values)));
            auto& gpu=road_pages_[page->id];
            gpu.packed_vertex_offset=vertex_offset;
            gpu.packed_index_offset=index_offset;
            gpu.packed_traffic_offset=traffic_offset;
            gpu.packed_vertex_bytes=static_cast<std::uint32_t>(vertices.back().size());
            gpu.packed_traffic_bytes=static_cast<std::uint32_t>(traffic.back().size());
            gpu.lamp_positions=collect_lamp_positions(page->mesh);
            gpu.visibility_bounds=mesh_vertex_bounds(page->mesh.vertices);
            gpu.bounds=page->bounds;
            gpu.index_count=static_cast<std::uint32_t>(page->mesh.indices.size());
            gpu.used_bytes=vertices.back().size()+indices.back().size()+traffic.back().size();
            gpu.geometry_revision=page->geometry_revision;
            gpu.traffic_revision=page->traffic_revision;
            gpu.packed=true;
            vertex_offset+=vertices.back().size();
            index_offset+=indices.back().size();
            traffic_offset+=traffic.back().size();
        }
        const auto capacity=[](std::size_t bytes) {
            return align_up(std::max<std::size_t>(4096U,bytes),4096U);
        };
        replace_default_buffer(packed_road_vertices_,capacity(vertex_offset));
        replace_default_buffer(packed_road_indices_,capacity(index_offset));
        replace_default_buffer(packed_road_traffic_,capacity(traffic_offset));
        upload_default_streaming(*packed_road_vertices_,vertices);
        upload_default_streaming(*packed_road_indices_,indices);
        upload_default_streaming(*packed_road_traffic_,traffic);
        frame_metrics_.last_upload_bytes+=vertex_offset+index_offset+traffic_offset;
        ++frame_metrics_.rebuild_count;
        core::log_format(core::LogLevel::Info,
            "initial road bounded upload: pages={} bytes={} chunk_bytes={}",
            pages.size(),vertex_offset+index_offset+traffic_offset,16U*1024U*1024U);
    } else if (pack_initial) {
        std::vector<RoadRenderVertex> vertices; vertices.reserve(packed_vertex_count);
        std::vector<std::uint32_t> indices; indices.reserve(packed_index_count);
        std::vector<std::uint8_t> traffic; traffic.reserve(packed_traffic_count);
        road_pages_.reserve(pages.size());
        for (const auto* page : pages) {
            auto& gpu = road_pages_[page->id];
            gpu.packed_vertex_offset = vertices.size() * sizeof(RoadRenderVertex);
            gpu.packed_index_offset = indices.size() * sizeof(std::uint32_t);
            gpu.packed_traffic_offset = traffic.size();
            gpu.packed_vertex_bytes = static_cast<std::uint32_t>(
                page->mesh.vertices.size() * sizeof(RoadRenderVertex));
            gpu.packed_traffic_bytes = static_cast<std::uint32_t>(page->traffic_values.size());
            vertices.insert(vertices.end(), page->mesh.vertices.begin(), page->mesh.vertices.end());
            indices.insert(indices.end(), page->mesh.indices.begin(), page->mesh.indices.end());
            traffic.insert(traffic.end(), page->traffic_values.begin(), page->traffic_values.end());
            gpu.lamp_positions = collect_lamp_positions(page->mesh);
            gpu.visibility_bounds = mesh_vertex_bounds(page->mesh.vertices);
            gpu.bounds = page->bounds;
            gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
            gpu.used_bytes = page->mesh.vertices.size() * sizeof(RoadRenderVertex) +
                page->mesh.indices.size() * sizeof(std::uint32_t) + page->traffic_values.size();
            gpu.geometry_revision = page->geometry_revision;
            gpu.traffic_revision = page->traffic_revision;
            gpu.packed = true;
        }
        const auto vertex_bytes = std::as_bytes(std::span(vertices));
        const auto index_bytes = std::as_bytes(std::span(indices));
        const auto traffic_bytes = std::as_bytes(std::span(traffic));
        const auto capacity = [](std::size_t bytes) {
            // The packed arena is immutable; growth uses per-page overrides.
            return align_up(std::max<std::size_t>(4096U, bytes), 4096U);
        };
        replace_default_buffer(packed_road_vertices_, capacity(vertex_bytes.size()));
        replace_default_buffer(packed_road_indices_, capacity(index_bytes.size()));
        replace_default_buffer(packed_road_traffic_, capacity(traffic_bytes.size()));
        queue_default_upload(*packed_road_vertices_, vertex_bytes);
        queue_default_upload(*packed_road_indices_, index_bytes);
        queue_default_upload(*packed_road_traffic_, traffic_bytes);
        frame_metrics_.last_upload_bytes += vertex_bytes.size() + index_bytes.size() + traffic_bytes.size();
        ++frame_metrics_.rebuild_count;
    }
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
        if (gpu.packed && (gpu.geometry_revision != page->geometry_revision ||
            gpu.traffic_revision != page->traffic_revision)) {
            // An edited page leaves the immutable arena and follows the
            // ordinary path below, including lamp and XYZ-bounds refresh.
            gpu.packed = false;
        }
        if (!gpu.packed && (!gpu.vertices || gpu.geometry_revision != page->geometry_revision)) {
            gpu.lamp_positions=collect_lamp_positions(page->mesh);
            gpu.visibility_bounds = mesh_vertex_bounds(page->mesh.vertices);
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
                (gpu.vertices->size_bytes()>65536U && vertex_bytes.size_bytes()<gpu.vertices->size_bytes()/4U)) {
                replace_default_buffer(gpu.vertices, vertex_capacity, vertex_capacity * 2U);
            }
            if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes() ||
                (gpu.indices->size_bytes()>65536U && index_bytes.size_bytes()<gpu.indices->size_bytes()/4U)) {
                replace_default_buffer(gpu.indices, index_capacity, index_capacity * 2U);
            }
            const auto traffic_capacity = align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.traffic || gpu.traffic->cpu_visible() || gpu.traffic->size_bytes() < traffic_bytes.size_bytes() ||
                (gpu.traffic->size_bytes()>65536U && traffic_bytes.size_bytes()<gpu.traffic->size_bytes()/4U)) {
                replace_default_buffer(gpu.traffic, traffic_capacity, traffic_capacity * 2U);
            }
            queue_default_upload(*gpu.vertices, vertex_bytes);
            queue_default_upload(*gpu.indices, index_bytes);
            queue_default_upload(*gpu.traffic, traffic_bytes);
            frame_metrics_.last_upload_bytes += vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
            ++frame_metrics_.rebuild_count;
            gpu.geometry_revision = page->geometry_revision;
            gpu.traffic_revision = page->traffic_revision;
        } else if (!gpu.packed && gpu.traffic_revision != page->traffic_revision) {
            if (!gpu.traffic || gpu.traffic->cpu_visible() ||
                gpu.traffic->size_bytes() < traffic_bytes.size_bytes() ||
                (gpu.traffic->size_bytes()>65536U && traffic_bytes.size_bytes()<gpu.traffic->size_bytes()/4U)) {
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
    if (packed_road_vertices_ && std::none_of(road_pages_.begin(), road_pages_.end(),
        [](const auto& entry) { return entry.second.packed; })) {
        retire_default_buffer(packed_road_vertices_);
        retire_default_buffer(packed_road_indices_);
        retire_default_buffer(packed_road_traffic_);
    }
    frame_metrics_.allocated_buffer_bytes = 0U;
    frame_metrics_.used_buffer_bytes = 0U;
    for (const auto& [id, page] : road_pages_) {
        (void)id;
        if (!page.packed) frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    if (packed_road_vertices_) frame_metrics_.allocated_buffer_bytes += packed_road_vertices_->size_bytes();
    if (packed_road_indices_) frame_metrics_.allocated_buffer_bytes += packed_road_indices_->size_bytes();
    if (packed_road_traffic_) frame_metrics_.allocated_buffer_bytes += packed_road_traffic_->size_bytes();
    for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values) continue;
        frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.visual_values->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    if (!initial_road_pages_timing_logged_ && !pages.empty()) {
        initial_road_pages_timing_logged_ = true;
        core::log_format(core::LogLevel::Info,
            "initial road pages CPU: pages={} resident={} packed={} resources={} total={:.3f}ms",
            pages.size(), road_pages_.size(), pack_initial, pack_initial ? 3U : pages.size() * 3U,
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count());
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
        std::size_t tracked = 0U, untracked = 0U;
        if (checked_sum({frame_metrics_.live_default_bytes, frame_metrics_.retired_default_bytes,
                frame_metrics_.pooled_default_bytes, frame_metrics_.pooled_upload_bytes,
                frame_metrics_.pending_upload_bytes, frame_metrics_.in_flight_upload_bytes}, tracked) &&
            staged_untracked_default_bytes(untracked) && checked_add(tracked, untracked, tracked) &&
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

bool Dx12Renderer::stage_packed_road_lod(CorridorRenderLod lod,
    std::span<const RoadRenderPage* const> pages, std::size_t upload_budget_bytes,
    std::size_t* uploaded_bytes, bool* capacity_rejected) {
    begin_prewarm_frame();
    const auto index=road_lod_index(lod);
    auto& staged=staged_road_pages_[index];
    auto& arena=staged_road_arenas_[index];
    std::size_t vertices=0,indices=0,traffic=0;
    bool same_layout=staged.size()==pages.size();
    for(const auto* page:pages) {
        const auto found=staged.find(page->id);
        same_layout=same_layout&&found!=staged.end()&&found->second.packed&&
            found->second.packed_vertex_offset==vertices&&
            found->second.packed_index_offset==indices&&
            found->second.packed_traffic_offset==traffic&&
            found->second.packed_vertex_bytes==page->mesh.vertices.size()*sizeof(RoadRenderVertex)&&
            found->second.index_count==page->mesh.indices.size()&&
            found->second.packed_traffic_bytes==page->traffic_values.size();
        vertices+=page->mesh.vertices.size()*sizeof(RoadRenderVertex);
        indices+=page->mesh.indices.size()*sizeof(std::uint32_t);
        traffic+=page->traffic_values.size();
    }
    if(!same_layout) {
        release_staged_road_lod(index);
        std::size_t vertex_offset=0,index_offset=0,traffic_offset=0;
        for(const auto* page:pages) {
            auto& gpu=staged[page->id];
            gpu.packed=true;
            gpu.packed_vertex_offset=vertex_offset;
            gpu.packed_index_offset=index_offset;
            gpu.packed_traffic_offset=traffic_offset;
            gpu.packed_vertex_bytes=static_cast<std::uint32_t>(page->mesh.vertices.size()*sizeof(RoadRenderVertex));
            gpu.packed_traffic_bytes=static_cast<std::uint32_t>(page->traffic_values.size());
            gpu.index_count=static_cast<std::uint32_t>(page->mesh.indices.size());
            vertex_offset+=gpu.packed_vertex_bytes;
            index_offset+=page->mesh.indices.size()*sizeof(std::uint32_t);
            traffic_offset+=gpu.packed_traffic_bytes;
        }
    }
    std::size_t tracked=0,untracked=0;
    const auto reject=[&]() {
        if(capacity_rejected)*capacity_rejected=true;
        ++prewarm_capacity_rejections_;
    };
    if(!checked_sum({frame_metrics_.live_default_bytes,frame_metrics_.retired_default_bytes,
        frame_metrics_.pooled_default_bytes,frame_metrics_.pooled_upload_bytes,
        frame_metrics_.pending_upload_bytes,frame_metrics_.in_flight_upload_bytes},tracked)||
        !staged_untracked_default_bytes(untracked)||!checked_add(tracked,untracked,tracked)) {
        reject();return false;
    }
    const auto allocate=[&](std::unique_ptr<Dx12Buffer>& buffer,std::size_t bytes) {
        if(buffer)return true;
        const auto creations=prewarm_external_resource_creations_this_frame_+
            prewarm_default_allocations_this_frame_+prewarm_upload_creations_this_frame_;
        if(creations>=staged_resource_creation_limit)return false;
        std::size_t capacity=0,projected=0;
        if(!checked_aligned_capacity(bytes,false,capacity)||
            !checked_sum({tracked,prewarm_reserved_bytes_this_frame_,capacity},projected)||
            projected>prewarm_memory_limit_) {reject();return false;}
        replace_default_buffer(buffer,capacity,capacity);
        prewarm_reserved_bytes_this_frame_+=capacity;
        ++prewarm_default_allocations_this_frame_;
        return true;
    };
    if(!allocate(arena.vertices,vertices)||!allocate(arena.indices,indices)||
        !allocate(arena.traffic,traffic))return false;
    std::size_t uploaded=0;
    bool blocked=false,complete=true;
    const auto upload=[&](Dx12Buffer& buffer,std::span<const std::byte> bytes,
        std::size_t offset,std::size_t& progress) {
        if(blocked||progress==bytes.size()||uploaded==upload_budget_bytes)return;
        const auto count=std::min(bytes.size()-progress,upload_budget_bytes-uploaded);
        std::size_t capacity=0,projected=0;
        if(!checked_upload_capacity(count,capacity)||
            !checked_sum({tracked,prewarm_reserved_bytes_this_frame_,capacity},projected)||
            projected>prewarm_memory_limit_) {reject();blocked=true;return;}
        const bool creates=std::none_of(reusable_upload_buffers_.begin(),reusable_upload_buffers_.end(),
            [capacity](const auto& item){return item->size_bytes()>=capacity;});
        if(creates&&(prewarm_default_allocations_this_frame_+prewarm_upload_creations_this_frame_>=
            staged_road_creation_limit||prewarm_external_resource_creations_this_frame_+
            prewarm_default_allocations_this_frame_+prewarm_upload_creations_this_frame_>=
            staged_resource_creation_limit)) {blocked=true;return;}
        queue_default_upload(buffer,bytes.subspan(progress,count),offset+progress,true);
        if(creates)++prewarm_upload_creations_this_frame_;
        prewarm_reserved_bytes_this_frame_+=capacity;
        progress+=count;uploaded+=count;frame_metrics_.last_upload_bytes+=count;
    };
    for(const auto* page:pages) {
        auto& gpu=staged.at(page->id);
        const auto vertex_bytes=std::as_bytes(std::span(page->mesh.vertices));
        const auto index_bytes=std::as_bytes(std::span(page->mesh.indices));
        const auto traffic_bytes=std::as_bytes(std::span(page->traffic_values));
        if(gpu.staging_geometry_revision!=page->geometry_revision) {
            gpu.geometry_revision=0;
            gpu.staging_geometry_revision=page->geometry_revision;
            gpu.staged_vertex_bytes=gpu.staged_index_bytes=0;
            gpu.lamp_positions=collect_lamp_positions(page->mesh);
            gpu.visibility_bounds=mesh_vertex_bounds(page->mesh.vertices);
        }
        if(gpu.staging_traffic_revision!=page->traffic_revision) {
            gpu.traffic_revision=0;
            gpu.staging_traffic_revision=page->traffic_revision;
            gpu.staged_traffic_bytes=0;
        }
        upload(*arena.vertices,vertex_bytes,gpu.packed_vertex_offset,gpu.staged_vertex_bytes);
        upload(*arena.indices,index_bytes,gpu.packed_index_offset,gpu.staged_index_bytes);
        upload(*arena.traffic,traffic_bytes,gpu.packed_traffic_offset,gpu.staged_traffic_bytes);
        if(gpu.staged_vertex_bytes==vertex_bytes.size()&&gpu.staged_index_bytes==index_bytes.size())
            gpu.geometry_revision=page->geometry_revision;
        if(gpu.staged_vertex_bytes==vertex_bytes.size()&&
            gpu.staged_index_bytes==index_bytes.size()&&gpu.staged_traffic_bytes==traffic_bytes.size()) {
            gpu.traffic_revision=page->traffic_revision;
            gpu.bounds=page->bounds;
            gpu.used_bytes=vertex_bytes.size()+index_bytes.size()+traffic_bytes.size();
        } else complete=false;
    }
    if(uploaded_bytes)*uploaded_bytes=uploaded;
    staged_road_lod_has_allocated_[index]=true;
    staged_road_lod_ready_[index]=complete;
    return complete;
}

bool Dx12Renderer::stage_road_lod(CorridorRenderLod lod,
    std::span<const RoadRenderPage* const> pages, std::size_t upload_budget_bytes,
    std::size_t* uploaded_bytes, bool* capacity_rejected) {
    if (uploaded_bytes != nullptr) *uploaded_bytes = 0U;
    if (capacity_rejected != nullptr) *capacity_rejected = false;
    staged_road_lod_ready_[road_lod_index(lod)] = false;
    if (!initialized_ || upload_budget_bytes == 0U || pages.empty()) return false;
    // Initial road uploads already use packed arenas. Camera LOD transitions
    // must use the same representation: thousands of tiny committed buffers
    // otherwise consume hundreds of MiB of allocation granularity alone.
    std::size_t packed_vertices=0,packed_indices=0,packed_traffic=0;
    bool pack=true;
    for(const auto* page:pages) {
        if(!page) { pack=false; break; }
        pack=pack&&checked_add(packed_vertices,page->mesh.vertices.size(),packed_vertices)&&
            checked_add(packed_indices,page->mesh.indices.size(),packed_indices)&&
            checked_add(packed_traffic,page->traffic_values.size(),packed_traffic);
    }
    constexpr std::size_t maximum_packed_bytes=UINT_MAX-4095U;
    if(pack&&packed_vertices<=maximum_packed_bytes/sizeof(RoadRenderVertex)&&
        packed_indices<=maximum_packed_bytes/sizeof(std::uint32_t)&&packed_traffic<=maximum_packed_bytes)
        return stage_packed_road_lod(lod,pages,upload_budget_bytes,uploaded_bytes,capacity_rejected);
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
            !gpu.traffic || gpu.traffic->size_bytes() < traffic_bytes.size_bytes() ||
                (gpu.traffic->size_bytes()>65536U && traffic_bytes.size_bytes()<gpu.traffic->size_bytes()/4U)) break;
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
    staged_road_lod_ready_[lod_index] = true;
    return true;
}

void Dx12Renderer::invalidate_staged_road_lod_traffic(CorridorRenderLod lod) noexcept {
    staged_road_lod_ready_[road_lod_index(lod)] = false;
    for (auto& [id, page] : staged_road_pages_[road_lod_index(lod)]) {
        (void)id;
        page.traffic_revision = 0U;
        page.staging_traffic_revision = 0U;
        page.staged_traffic_bytes = 0U;
    }
}

bool Dx12Renderer::activate_staged_road_lod(CorridorRenderLod lod) {
    const auto index=road_lod_index(lod);
    auto& staged=staged_road_pages_[index];
    if(staged.empty()||!staged_road_lod_ready_[index])return false;
    const auto previous_index=road_lod_index(active_road_lod_);
    if(previous_index==index) {
        for(auto& [id,page]:road_pages_) {
            retire_default_buffer(page.vertices);
            retire_default_buffer(page.indices);
            retire_default_buffer(page.traffic);
        }
        road_pages_.clear();
        retire_default_buffer(packed_road_vertices_);
        retire_default_buffer(packed_road_indices_);
        retire_default_buffer(packed_road_traffic_);
    } else {
        release_staged_road_lod(previous_index);
        staged_road_pages_[previous_index].swap(road_pages_);
        auto& previous=staged_road_arenas_[previous_index];
        previous.vertices=std::move(packed_road_vertices_);
        previous.indices=std::move(packed_road_indices_);
        previous.traffic=std::move(packed_road_traffic_);
        staged_road_lod_ready_[previous_index]=!staged_road_pages_[previous_index].empty();
    }
    road_pages_.swap(staged);
    auto& arena=staged_road_arenas_[index];
    packed_road_vertices_=std::move(arena.vertices);
    packed_road_indices_=std::move(arena.indices);
    packed_road_traffic_=std::move(arena.traffic);
    active_road_lod_=lod;
    staged_road_lod_ready_[index]=false;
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
    retire_default_buffer(packed_road_vertices_);
    retire_default_buffer(packed_road_indices_);
    retire_default_buffer(packed_road_traffic_);
    cancel_staged_road_lods();
    active_road_lod_ = lod;
}

void Dx12Renderer::release_staged_road_lod(std::size_t index) noexcept {
    for(auto& [id,page]:staged_road_pages_[index]) {
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    staged_road_pages_[index].clear();
    auto& arena=staged_road_arenas_[index];
    retire_default_buffer(arena.vertices);
    retire_default_buffer(arena.indices);
    retire_default_buffer(arena.traffic);
    staged_road_lod_has_allocated_[index]=false;
    staged_road_lod_ready_[index]=false;
}

void Dx12Renderer::cancel_staged_road_lods() noexcept {
    for(std::size_t i=0;i<staged_road_pages_.size();++i)release_staged_road_lod(i);
}

void Dx12Renderer::release_other_staged_road_lods(CorridorRenderLod keep) noexcept {
    for(std::size_t i=0;i<staged_road_pages_.size();++i)
        if(i!=road_lod_index(keep))release_staged_road_lod(i);
    // Only completed reusable buffers are freed; in-flight resources retain
    // their fence retirement. Refresh the dynamic budget after that release.
    reusable_default_buffers_.clear();
    reusable_upload_buffers_.clear();
    update_resource_pool_metrics();
    prewarm_budget_query_frame_=std::numeric_limits<std::uint64_t>::max();
}

bool Dx12Renderer::staged_untracked_default_bytes(std::size_t& bytes) const noexcept {
    bytes = 0U;
    std::unordered_set<ID3D12Resource*> seen;
    const auto add = [this, &bytes, &seen](const std::unique_ptr<Dx12Buffer>& buffer) {
        if (!buffer || default_resident_.contains(buffer->native_resource()) ||
            !seen.insert(buffer->native_resource()).second) return true;
        return checked_add(bytes, static_cast<std::size_t>(buffer->size_bytes()), bytes);
    };
    for(const auto& arena:staged_road_arenas_)
        if(!add(arena.vertices)||!add(arena.indices)||!add(arena.traffic))return false;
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
        gpu.contains_edited_terrain = page->contains_edited_terrain;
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
                if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
                (gpu.vertices->size_bytes()>65536U && vertex_bytes.size_bytes()<gpu.vertices->size_bytes()/4U)) {
                    replace_default_buffer(gpu.vertices, vertex_capacity);
                }
                if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes() ||
                (gpu.indices->size_bytes()>65536U && index_bytes.size_bytes()<gpu.indices->size_bytes()/4U)) {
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
        (void)id; if (!page.packed) frame_metrics_.allocated_buffer_bytes += static_cast<std::size_t>(
            page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes());
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    if (packed_road_vertices_) frame_metrics_.allocated_buffer_bytes += packed_road_vertices_->size_bytes();
    if (packed_road_indices_) frame_metrics_.allocated_buffer_bytes += packed_road_indices_->size_bytes();
    if (packed_road_traffic_) frame_metrics_.allocated_buffer_bytes += packed_road_traffic_->size_bytes();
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
    if (!initial_terrain_pages_timing_logged_ && !pages.empty()) {
        initial_terrain_pages_timing_logged_ = true;
        core::log_format(core::LogLevel::Info,
            "initial terrain pages CPU: pages={} updated={} complete={} resident={} staged={} "
            "upload_pages={} upload_bytes={} total={:.3f}ms",
            pages.size(), updated, complete, terrain_pages_.size(), staged_terrain_pages_.size(),
            frame_metrics_.terrain_upload_pages, frame_metrics_.terrain_upload_bytes,
            frame_metrics_.terrain_install_ms);
    }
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
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
                (gpu.vertices->size_bytes()>65536U && vertex_bytes.size_bytes()<gpu.vertices->size_bytes()/4U)) {
                replace_default_buffer(gpu.vertices, vertex_capacity);
            }
            if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes() ||
                (gpu.indices->size_bytes()>65536U && index_bytes.size_bytes()<gpu.indices->size_bytes()/4U)) {
                replace_default_buffer(gpu.indices, index_capacity);
            }
            if (!gpu.traffic || gpu.traffic->cpu_visible() || gpu.traffic->size_bytes() < traffic_bytes.size_bytes() ||
                (gpu.traffic->size_bytes()>65536U && traffic_bytes.size_bytes()<gpu.traffic->size_bytes()/4U)) {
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
    const auto total_started = std::chrono::steady_clock::now();
    double catalog_wait_ms = 0.0, catalog_build_ms = 0.0;
    std::size_t uploaded_bytes = 0U, created_buffers = 0U;
    if (building_mesh_catalog_hash_ != assets.state_hash()) {
        const auto wait_started = std::chrono::steady_clock::now();
        wait_idle();
        const auto wait_finished = std::chrono::steady_clock::now();
        create_building_mesh(assets);
        const auto build_finished = std::chrono::steady_clock::now();
        catalog_wait_ms = std::chrono::duration<double, std::milli>(wait_finished - wait_started).count();
        catalog_build_ms = std::chrono::duration<double, std::milli>(build_finished - wait_finished).count();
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
    const auto batch_started = std::chrono::steady_clock::now();
    const auto update = build_static_instance_update(pages, assets, previous);
    const auto batch_build_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - batch_started).count();
    if (update.dirty_batches == 0U && update.batches.size() == instance_batches_.size()) {
        if (!initial_building_pages_timing_logged_) {
            initial_building_pages_timing_logged_ = true;
            core::log_format(core::LogLevel::Info,
                "initial building pages CPU: pages={} batches={} dirty=0 catalog_wait={:.3f}ms "
                "catalog_build={:.3f}ms batch_build={:.3f}ms total={:.3f}ms",
                pages.size(), update.batches.size(), catalog_wait_ms, catalog_build_ms,
                batch_build_ms, std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - total_started).count());
        }
        return;
    }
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
            ++created_buffers;
        }
        queue_default_upload(*gpu.instances, bytes);
        uploaded_bytes += bytes.size_bytes();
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
        if (!page.packed) frame_metrics_.allocated_buffer_bytes +=
            page.vertices->size_bytes() + page.indices->size_bytes() + page.traffic->size_bytes();
        frame_metrics_.used_buffer_bytes += page.used_bytes;
    }
    if (packed_road_vertices_) frame_metrics_.allocated_buffer_bytes += packed_road_vertices_->size_bytes();
    if (packed_road_indices_) frame_metrics_.allocated_buffer_bytes += packed_road_indices_->size_bytes();
    if (packed_road_traffic_) frame_metrics_.allocated_buffer_bytes += packed_road_traffic_->size_bytes();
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
    if (!initial_building_pages_timing_logged_) {
        initial_building_pages_timing_logged_ = true;
        core::log_format(core::LogLevel::Info,
            "initial building pages CPU: pages={} batches={} dirty={} created_buffers={} "
            "upload_bytes={} catalog_wait={:.3f}ms catalog_build={:.3f}ms "
            "batch_build={:.3f}ms total={:.3f}ms",
            pages.size(), update.batches.size(), update.dirty_batches, created_buffers,
            uploaded_bytes, catalog_wait_ms, catalog_build_ms, batch_build_ms,
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - total_started).count());
    }
}

void Dx12Renderer::set_building_visual_events(std::span<const BuildingVisualEvent> events) {
    auto selected = select_building_visual_events(events, camera_);
    if (selected == selected_fire_events_) return;
    selected_fire_events_ = std::move(selected);
    pending_fire_ = build_building_visual_event_mesh(selected_fire_events_);
    ++fire_revision_;
}

void Dx12Renderer::set_preview_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    pending_preview_ = mesh;
    preview_pass_mask_=0;
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& vertex=mesh.vertices[i];
        const bool vehicle_glass=mesh.structural_values.size()==mesh.vertices.size() &&
            is_vehicle_clear_glazing(mesh.structural_values[i],vertex.road_flags);
        preview_pass_mask_|=vertex.color[3]<.999F || vehicle_glass ||
            vertex.asset_material==industrial_smoke_marker ? 2U : 1U;
        if(preview_pass_mask_==3U) break;
    }
    ++preview_revision_;
}

bool Dx12Renderer::has_authored_building_tile(std::uint64_t key, std::uint64_t revision) const {
    const auto found = authored_building_tiles_.find(key);
    return found != authored_building_tiles_.end() && found->second.published &&
        found->second.revision == revision;
}

void Dx12Renderer::set_information_regions(std::span<const InformationColorRegion> regions,
    std::uint64_t revision) {
    if(!initialized_) return;
    if(regions.empty()) { clear_information_regions(); return; }
    if(information_region_valid_ && information_region_revision_==revision) return;
    auto grid=build_information_color_grid(regions);
    if(grid.region_count==0U) {clear_information_regions();return;}
    const auto bytes=std::as_bytes(std::span(grid.words));
    std::unique_ptr<Dx12Buffer> next;
    replace_default_buffer(next,align_up(bytes.size_bytes(),4096U),align_up(bytes.size_bytes(),4096U));
    queue_default_upload(*next,bytes);
    // Upload queue owns the staging copy; the old view remains live until the
    // replacement is complete and normal frame submission flushes its copy.
    retire_default_buffer(information_region_buffer_);
    information_region_buffer_=std::move(next);
    information_region_revision_=revision;information_region_valid_=true;
    information_region_metrics_.regions=grid.region_count;
    information_region_metrics_.cells=grid.cell_count;
    information_region_metrics_.references=grid.reference_count;
    information_region_metrics_.bytes=bytes.size_bytes();
    ++information_region_metrics_.updates;information_region_metrics_.transferred+=bytes.size_bytes();
    frame_metrics_.last_upload_bytes+=bytes.size_bytes();
}

void Dx12Renderer::clear_information_regions() {
    retire_default_buffer(information_region_buffer_);
    information_region_valid_=false;
    information_region_metrics_.regions=information_region_metrics_.cells=0;
    information_region_metrics_.references=information_region_metrics_.bytes=0;
}

bool Dx12Renderer::authored_building_tile_ready(std::uint64_t key, std::uint64_t revision) const {
    const auto found = authored_building_tiles_.find(key);
    return found != authored_building_tiles_.end() &&
        ((found->second.published && found->second.revision == revision) ||
         (found->second.staging && found->second.ready && found->second.next_revision == revision));
}

bool Dx12Renderer::stage_authored_building_tile(std::uint64_t key, std::uint64_t revision,
    const RoadRenderMesh& mesh, const MeshVisibilityRange& bounds,
    std::span<const std::uint8_t> surface_tags,
    std::span<const MeshVisibilityRange> smoke_ranges, std::size_t budget, bool loading) {
    if (!initialized_) return false;
    const bool empty = mesh.indices.empty();
    if ((!empty && (mesh.vertices.empty() || surface_tags.size() != mesh.vertices.size())) ||
        mesh.vertices.size() > UINT_MAX / sizeof(RoadRenderVertex) ||
        mesh.indices.size() > UINT_MAX / sizeof(std::uint32_t)) return false;
    if (authored_tile_budget_frame_ != frame_serial_) {
        authored_tile_budget_frame_ = frame_serial_;
        authored_tile_frame_bytes_ = 0;
        authored_tile_frame_ms_ = 0;
    }
    const auto started = std::chrono::steady_clock::now();
    struct ChargeTime {
        double& accumulated;
        std::chrono::steady_clock::time_point started;
        ~ChargeTime() { accumulated += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count(); }
    } charge{authored_tile_frame_ms_, started};
    auto& tile = authored_building_tiles_[key];
    const auto cancel = [&] {
        for (auto& buffer : tile.next_buffers) retire_default_buffer(buffer);
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        tile.next_bytes = 0;
        tile.progress = {};
        tile.next_smoke_ranges.clear();
        tile.next_glass_ranges.clear();
        tile.staging = tile.ready = false;
        ++authored_tile_metrics_.cancelled;
    };
    if (tile.published && tile.revision == revision) {
        if (tile.staging) cancel();
        return true;
    }
    if (tile.staging && tile.next_revision != revision) cancel();
    if (tile.staging && tile.ready) return true;
    const std::array<std::span<const std::byte>, 3> sources = empty ?
        std::array<std::span<const std::byte>, 3>{} :
        std::array<std::span<const std::byte>, 3>{std::as_bytes(std::span(mesh.vertices)),
            std::as_bytes(std::span(mesh.indices)), std::as_bytes(surface_tags)};
    if (!tile.staging) {
        tile.staging = true;
        tile.next_revision = revision;
        tile.next_count = static_cast<std::uint32_t>(mesh.indices.size());
        tile.next_bounds = bounds;
        tile.next_bounds.first = 0;
        tile.next_bounds.count = tile.next_count;
        tile.next_smoke_ranges.assign(smoke_ranges.begin(), smoke_ranges.end());
        tile.next_glass_ranges.clear();
        for (std::size_t i = 0; i + 2U < mesh.indices.size(); i += 3U) {
            const auto vertex = mesh.indices[i];
            if (vertex >= mesh.vertices.size() ||
                (!is_authored_clear_glazing(surface_tags[vertex],mesh.vertices[vertex].road_profile,
                    mesh.vertices[vertex].asset_material) &&
                 !is_vehicle_clear_glazing(surface_tags[vertex],mesh.vertices[vertex].road_flags)))
                continue;
            if (!tile.next_glass_ranges.empty() &&
                tile.next_glass_ranges.back().first + tile.next_glass_ranges.back().second == i)
                tile.next_glass_ranges.back().second += 3U;
            else tile.next_glass_ranges.emplace_back(static_cast<std::uint32_t>(i), 3U);
        }
        for (std::size_t i = 0; i < sources.size(); ++i) {
            tile.sizes[i] = sources[i].size();
            authored_tile_metrics_.requested += sources[i].size();
        }
    }
    for (std::size_t i = 0; i < sources.size(); ++i)
        if (tile.sizes[i] != sources[i].size()) return false;
    if (empty) { tile.ready = true; return true; }
    // Only the hidden startup loader opts into the wider throughput budget.
    // Counters remain shared across all tile calls in this rendered frame.
    const std::size_t frame_byte_limit = (loading ? 32U : 8U) * 1024U * 1024U;
    const double frame_time_limit_ms = loading ? 8.0 : 1.5;
    const std::size_t creation_limit = loading ? 48U : staged_resource_creation_limit;
    if (budget == 0 || authored_tile_frame_bytes_ >= frame_byte_limit ||
        authored_tile_frame_ms_ >= frame_time_limit_ms) return false;
    budget = std::min(budget, frame_byte_limit - authored_tile_frame_bytes_);
    begin_prewarm_frame();
    const auto exhausted = [&] {
        return authored_tile_frame_ms_ + std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count() >= frame_time_limit_ms;
    };
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (tile.next_buffers[i]) continue;
        if (exhausted() || prewarm_external_resource_creations_this_frame_ +
            prewarm_default_allocations_this_frame_ + prewarm_upload_creations_this_frame_ >=
            creation_limit) return false;
        const auto capacity = align_up(sources[i].size(), 4096U);
        replace_default_buffer(tile.next_buffers[i], capacity, capacity + capacity / 4U);
        ++prewarm_default_allocations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += capacity;
        tile.next_bytes += static_cast<std::size_t>(tile.next_buffers[i]->size_bytes());
        authored_tile_metrics_.staging_bytes += static_cast<std::size_t>(tile.next_buffers[i]->size_bytes());
    }
    for (std::size_t i = 0; i < sources.size(); ++i) {
        while (tile.progress[i] < sources[i].size()) {
            if (!budget || exhausted()) return false;
            // Small slices bound CPU memcpy time even for an unusually dense tile.
            const auto count = std::min({budget, sources[i].size() - tile.progress[i],
                std::size_t{512U * 1024U}});
            const auto capacity = align_up(std::max<std::size_t>(256U, count), 256U);
            const bool creates = std::none_of(reusable_upload_buffers_.begin(), reusable_upload_buffers_.end(),
                [&](const auto& item) { return item->size_bytes() >= capacity; });
            if (creates && prewarm_external_resource_creations_this_frame_ +
                prewarm_default_allocations_this_frame_ + prewarm_upload_creations_this_frame_ >=
                creation_limit) return false;
            queue_default_upload(*tile.next_buffers[i], sources[i].subspan(tile.progress[i], count),
                tile.progress[i], true);
            if (creates) ++prewarm_upload_creations_this_frame_;
            prewarm_reserved_bytes_this_frame_ += capacity;
            tile.progress[i] += count;
            budget -= count;
            authored_tile_frame_bytes_ += count;
            authored_tile_metrics_.transferred += count;
            frame_metrics_.last_upload_bytes += count;
        }
    }
    tile.ready = true;
    return true;
}

bool Dx12Renderer::commit_authored_building_tiles(
    std::span<const std::pair<std::uint64_t, std::uint64_t>> tiles) {
    // Validate the entire transaction before retiring a single visible buffer.
    std::unordered_map<std::uint64_t, std::uint64_t> revisions;
    revisions.reserve(tiles.size());
    for (const auto& [key, revision] : tiles) {
        const auto [found, inserted] = revisions.try_emplace(key, revision);
        if (!inserted && found->second != revision) return false;
        if (!authored_building_tile_ready(key, revision)) return false;
    }
    bool changed = false;
    for (const auto& [key, revision] : tiles) {
        auto& tile = authored_building_tiles_.at(key);
        if (tile.published && tile.revision == revision) continue;
        if (tile.count) --authored_tile_metrics_.resident_tiles;
        authored_tile_metrics_.resident_bytes -= tile.bytes;
        for (auto& buffer : tile.buffers) retire_default_buffer(buffer);
        tile.buffers = std::move(tile.next_buffers);
        tile.bytes = tile.next_bytes;
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        authored_tile_metrics_.resident_bytes += tile.bytes;
        tile.next_bytes = 0;
        tile.count = tile.next_count;
        if (tile.count) ++authored_tile_metrics_.resident_tiles;
        tile.bounds = tile.next_bounds;
        tile.smoke_ranges = std::move(tile.next_smoke_ranges);
        tile.glass_ranges = std::move(tile.next_glass_ranges);
        tile.revision = revision;
        tile.published = true;
        tile.staging = tile.ready = false;
        tile.progress = {};
        ++authored_tile_metrics_.updates;
        changed = true;
    }
    if (changed) ++authored_tile_revision_;
    return true;
}

void Dx12Renderer::set_authored_building_tiles_visible(bool visible) noexcept {
    if (authored_building_tiles_visible_ == visible) return;
    authored_building_tiles_visible_ = visible;
    ++authored_tile_revision_;
}

void Dx12Renderer::cancel_authored_building_tile_updates() {
    for (auto& [key, tile] : authored_building_tiles_) {
        if (!tile.staging) continue;
        for (auto& buffer : tile.next_buffers) retire_default_buffer(buffer);
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        tile.next_bytes = 0;
        tile.progress = {};
        tile.next_smoke_ranges.clear();
        tile.next_glass_ranges.clear();
        tile.staging = tile.ready = false;
        ++authored_tile_metrics_.cancelled;
    }
}

void Dx12Renderer::clear_authored_building_tiles() {
    for (auto& [key, tile] : authored_building_tiles_) {
        for (auto& buffer : tile.buffers) retire_default_buffer(buffer);
        for (auto& buffer : tile.next_buffers) retire_default_buffer(buffer);
    }
    authored_building_tiles_.clear();
    authored_tile_metrics_.resident_tiles = 0;
    authored_tile_metrics_.resident_bytes = authored_tile_metrics_.staging_bytes = 0;
    authored_building_tiles_visible_ = false;
    ++authored_tile_revision_;
}

bool Dx12Renderer::verify_authored_building_tile(std::uint64_t key, std::uint64_t revision,
    const RoadRenderMesh& mesh, std::span<const std::uint8_t> surface_tags) {
    if (!has_authored_building_tile(key, revision)) return false;
    const auto& tile = authored_building_tiles_.at(key);
    if (tile.count != mesh.indices.size()) return false;
    const std::array<Dx12Buffer*, 3> buffers{tile.buffers[0].get(), tile.buffers[1].get(), tile.buffers[2].get()};
    const std::array<std::span<const std::byte>, 3> sources{std::as_bytes(std::span(mesh.vertices)),
        std::as_bytes(std::span(mesh.indices)), std::as_bytes(surface_tags)};
    return verify_buffer_uploads(buffers, sources);
}

void Dx12Renderer::discard_building_details(std::span<const std::uint64_t> keys) {
    bool changed = false;
    for (const auto key : keys) {
        const auto found = building_details_.find(key);
        if (found == building_details_.end()) continue;
        auto& tile = found->second;
        retire_default_buffer(tile.vertices);
        retire_default_buffer(tile.indices);
        retire_default_buffer(tile.traffic);
        retire_default_buffer(tile.next_vertices);
        retire_default_buffer(tile.next_indices);
        retire_default_buffer(tile.next_traffic);
        building_details_.erase(found);
        changed = true;
    }
    if (changed) ++building_detail_revision_;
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
        tile.traffic_values = authored_surface_tags(mesh);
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
        tile.traffic_values = authored_surface_tags(mesh);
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
        retire_default_buffer(authored_glass_index_buffer_);
        retire_default_buffer(authored_building_traffic_buffer_);
        authored_building_index_count_ = 0U;
        authored_glass_index_count_ = 0U;
        authored_visibility_ranges_.clear();
        authored_smoke_ranges_.clear();
        authored_spatial_cache_.clear();
        authored_stable_indices_.clear();
    authored_stable_indices_.clear();
        authored_building_used_bytes_ = 0U;
        authored_vertex_delta_.clear(); authored_index_delta_.clear(); authored_traffic_delta_.clear();
        authored_glass_index_delta_.clear();
        return;
    }

    const auto total_started = std::chrono::steady_clock::now();
    const bool log_initial_timing = authored_upload_metrics_.updates == 0U;
    const auto spatial_started = total_started;
    auto spatial = authored_spatial_cache_.update(mesh, authored_vertex_delta_.contents(), full_spatial_rebuilds_);
    const auto spatial_finished = std::chrono::steady_clock::now();
    authored_upload_metrics_.spatial_reused += authored_spatial_cache_.reused;
    authored_upload_metrics_.spatial_rebuilt += authored_spatial_cache_.rebuilt;
    const auto vertex_bytes = std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
    const auto ordered_indices=stable_authored_indices_ ? authored_stable_indices_.update(spatial) :
        std::span<const std::uint32_t>(spatial.indices);
    std::vector<std::uint32_t> glass_indices;
    for (std::size_t i=0U;i+2U<ordered_indices.size();i+=3U) {
        const auto vertex=ordered_indices[i];
        if (vertex<mesh.vertices.size() &&
            (is_authored_clear_glazing(254U,mesh.vertices[vertex].road_profile,
                mesh.vertices[vertex].asset_material) ||
             (mesh.structural_values.size()==mesh.vertices.size() &&
              is_vehicle_clear_glazing(mesh.structural_values[vertex],mesh.vertices[vertex].road_flags))))
            glass_indices.insert(glass_indices.end(),
                {ordered_indices[i],ordered_indices[i+1U],ordered_indices[i+2U]});
    }
    const auto stable_finished = std::chrono::steady_clock::now();
    const auto index_bytes = std::as_bytes(ordered_indices);
    const auto glass_index_bytes=std::as_bytes(std::span<const std::uint32_t>(glass_indices));
    // Most authored cities contain no smoke emitters. Fold detection into the
    // already-required surface-tag pass below, avoiding a full index scan in
    // that common case.
    authored_upload_metrics_.spatial_ms += std::chrono::duration<double, std::milli>(
        stable_finished - spatial_started).count();
    bool has_smoke = false;
    auto traffic_values = authored_surface_tags(mesh, industrial_smoke_marker, &has_smoke);
    const auto tags_finished = std::chrono::steady_clock::now();
    if (has_smoke) authored_smoke_ranges_ = industrial_smoke_ranges(mesh.vertices, ordered_indices);
    else authored_smoke_ranges_.clear();
    const auto smoke_finished = std::chrono::steady_clock::now();
    const auto spatial_tiles = spatial.ranges.size();
    const auto smoke_ranges = authored_smoke_ranges_.size();
    const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
    const auto capacity_for = [](std::size_t bytes) {
        // A regional city vertex arena is gigabytes. Percentage-only reserve
        // costs hundreds of MiB before any visible detail or actor is uploaded.
        // Keep ordinary growth amortized, but bound unused arena headroom.
        constexpr std::size_t maximum_headroom = 64U * 1024U * 1024U;
        return align_up(std::max<std::size_t>(4096U,
            bytes + std::min(bytes / 4U, maximum_headroom)), 4096U);
    };
    double allocation_ms = 0.0, delta_ms = 0.0, queue_ms = 0.0;
    const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer,
        UploadDeltaTracker& tracker, std::span<const std::byte> data) {
        const bool replaced = !buffer || buffer->cpu_visible() || buffer->size_bytes() < data.size();
        const auto allocation_started = std::chrono::steady_clock::now();
        if (replaced) replace_default_buffer(buffer, capacity_for(data.size()));
        const auto allocation_finished = std::chrono::steady_clock::now();
        const auto ranges = stable_authored_indices_ ? tracker.update_ranges(data, replaced || full_authored_uploads_) :
            std::vector<UploadRange>{tracker.update(data, replaced || full_authored_uploads_)};
        const auto delta_finished = std::chrono::steady_clock::now();
        for (const auto& range : ranges) {
            if (range.bytes != 0) {
                // The mirror includes earlier queued deltas; preserve them.
                queue_default_upload(*buffer, data.subspan(range.offset, range.bytes), range.offset,
                    !full_authored_uploads_);
            }
            authored_upload_metrics_.transferred += range.bytes;
            frame_metrics_.last_upload_bytes += range.bytes;
        }
        const auto queue_finished = std::chrono::steady_clock::now();
        allocation_ms += std::chrono::duration<double, std::milli>(
            allocation_finished - allocation_started).count();
        delta_ms += std::chrono::duration<double, std::milli>(
            delta_finished - allocation_finished).count();
        queue_ms += std::chrono::duration<double, std::milli>(
            queue_finished - delta_finished).count();
        authored_upload_metrics_.requested += data.size();
    };
    const auto uploads_started = std::chrono::steady_clock::now();
    upload(authored_building_vertex_buffer_, authored_vertex_delta_, vertex_bytes);
    upload(authored_building_index_buffer_, authored_index_delta_, index_bytes);
    upload(authored_building_traffic_buffer_, authored_traffic_delta_, traffic_bytes);
    if (glass_indices.empty()) {
        retire_default_buffer(authored_glass_index_buffer_);
        authored_glass_index_delta_.clear();
    } else upload(authored_glass_index_buffer_,authored_glass_index_delta_,glass_index_bytes);
    authored_visibility_ranges_ = std::move(spatial.ranges);
    ++authored_upload_metrics_.updates;
    authored_building_index_count_ = static_cast<std::uint32_t>(mesh.indices.size());
    authored_glass_index_count_=static_cast<std::uint32_t>(glass_indices.size());
    authored_building_used_bytes_ = vertex_bytes.size_bytes() + index_bytes.size_bytes() +
        traffic_bytes.size_bytes()+glass_index_bytes.size_bytes();
    ++frame_metrics_.rebuild_count;
    if (log_initial_timing) {
        const auto finished = std::chrono::steady_clock::now();
        core::log_format(core::LogLevel::Info,
            "initial authored mesh CPU: vertices={} indices={} ordered_indices={} tiles={} "
            "smoke={} smoke_ranges={} rebuilt_blocks={} "
            "spatial={:.3f}ms stable={:.3f}ms tags={:.3f}ms smoke_scan={:.3f}ms "
            "uploads={:.3f}ms (allocate={:.3f}ms delta={:.3f}ms queue={:.3f}ms) total={:.3f}ms",
            mesh.vertices.size(), mesh.indices.size(), ordered_indices.size(), spatial_tiles,
            has_smoke, smoke_ranges, authored_spatial_cache_.rebuilt,
            std::chrono::duration<double, std::milli>(spatial_finished - spatial_started).count(),
            std::chrono::duration<double, std::milli>(stable_finished - spatial_finished).count(),
            std::chrono::duration<double, std::milli>(tags_finished - stable_finished).count(),
            std::chrono::duration<double, std::milli>(smoke_finished - tags_finished).count(),
            std::chrono::duration<double, std::milli>(finished - uploads_started).count(),
            allocation_ms, delta_ms, queue_ms,
            std::chrono::duration<double, std::milli>(finished - total_started).count());
    }
}

bool Dx12Renderer::verify_authored_uploads() {
    const std::array<Dx12Buffer*, 4> buffers{authored_building_vertex_buffer_.get(),
        authored_building_index_buffer_.get(), authored_building_traffic_buffer_.get(),
        authored_glass_index_buffer_.get()};
    const std::array<std::span<const std::byte>, 4> expected{authored_vertex_delta_.contents(),
        authored_index_delta_.contents(), authored_traffic_delta_.contents(),
        authored_glass_index_delta_.contents()};
    return verify_buffer_uploads(buffers, expected);
}

void Dx12Renderer::clear_resident_vegetation() {
    vegetation_color_draws_.clear();
    for (auto& draws : vegetation_shadow_draws_) draws.clear();
    for (auto& [key,tile] : resident_vegetation_tiles_) {
        (void)key;
        retire_default_buffer(tile.buffer);
    }
    resident_vegetation_tiles_.clear();
    vegetation_retained_tiles_.clear();
    active_vegetation_scene_.reset();
    staging_vegetation_scene_.reset();
    queued_vegetation_scene_.reset();
    vegetation_staging_cursor_ = 0U;
    resident_vegetation_mode_ = false;
    ++vegetation_scene_revision_;
    vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
    vegetation_visibility_metrics_.resident_instances = 0U;
    vegetation_visibility_metrics_.resident_tiles = 0U;
    vegetation_visibility_metrics_.pending_tiles = 0U;
}

void Dx12Renderer::set_terrain_vegetation_scene(
    std::shared_ptr<const PreparedVegetationScene> scene) {
    if (!initialized_) return;
    if (!scene) { clear_resident_vegetation(); return; }
    if (!resident_vegetation_mode_) {
        // The compatibility path also initializes the immutable tree prototypes.
        // Production never sends a million-instance array through this path.
        set_terrain_vegetation_tiles({});
        resident_vegetation_mode_ = true;
    }
    if (scene == queued_vegetation_scene_) return;
    if (scene == staging_vegetation_scene_) { queued_vegetation_scene_.reset(); return; }
    if (scene == active_vegetation_scene_ && !staging_vegetation_scene_ &&
        !queued_vegetation_scene_) return;
    queued_vegetation_scene_ = std::move(scene);
    vegetation_visibility_metrics_.pending_tiles = queued_vegetation_scene_->tiles.size() +
        (staging_vegetation_scene_ ? staging_vegetation_scene_->tiles.size()-vegetation_staging_cursor_ : 0U);
    ++vegetation_visibility_metrics_.scene_submissions;
}

void Dx12Renderer::stage_resident_vegetation() {
    if (!staging_vegetation_scene_ && queued_vegetation_scene_) {
        staging_vegetation_scene_ = std::move(queued_vegetation_scene_);
        vegetation_staging_cursor_ = 0U;
        vegetation_retained_tiles_.clear();
        for(const auto& tile:staging_vegetation_scene_->tiles)
            vegetation_retained_tiles_.insert(tile.get());
        if(active_vegetation_scene_)
            for(const auto& tile:active_vegetation_scene_->tiles)
                vegetation_retained_tiles_.insert(tile.get());
    }
    if (!staging_vegetation_scene_) {
        std::size_t retired=0U;
        for(auto it=resident_vegetation_tiles_.begin();it!=resident_vegetation_tiles_.end() && retired<32U;) {
            if(vegetation_retained_tiles_.contains(it->first)) {++it;continue;}
            retire_default_buffer(it->second.buffer);
            it=resident_vegetation_tiles_.erase(it);
            ++retired;
        }
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    constexpr std::size_t byte_budget = 8U * 1024U * 1024U;
    constexpr std::size_t allocation_budget = 32U;
    std::size_t uploaded = 0U, allocations = 0U;
    bool budget_exhausted = false;
    const auto& wanted = staging_vegetation_scene_->tiles;
    while (vegetation_staging_cursor_ < wanted.size() && !budget_exhausted) {
        const auto& data = wanted[vegetation_staging_cursor_];
        auto [found,inserted] = resident_vegetation_tiles_.try_emplace(data.get());
        auto& tile = found->second;
        if (inserted) tile.data = data;
        if (tile.uploaded_mask == 15U) {
            ++vegetation_visibility_metrics_.tile_reuses;
            ++vegetation_staging_cursor_;
            continue;
        }
        const auto bytes=std::as_bytes(std::span<const TerrainVegetationInstance>(data->packed_instances));
        if (!bytes.empty()) {
            if(uploaded!=0U && (uploaded+bytes.size()>byte_budget || allocations>=allocation_budget ||
                std::chrono::steady_clock::now()-started>=std::chrono::milliseconds(2))) {
                budget_exhausted=true;
                break;
            }
            std::size_t count=0U;
            for(std::size_t variant=0U;variant<4U;++variant) {
                tile.offsets[variant]=static_cast<std::uint32_t>(count);
                count+=data->instances[variant].size();
            }
            const auto capacity=align_up(bytes.size(),4096U);
            replace_default_buffer(tile.buffer,capacity,capacity*2U);
            queue_default_upload(*tile.buffer,bytes,0U,false);
            uploaded+=bytes.size();
            ++allocations;
        }
        tile.uploaded_mask=15U;
        if (tile.uploaded_mask == 15U) {
            ++vegetation_visibility_metrics_.tile_uploads;
            ++vegetation_staging_cursor_;
            // Publish the ready tile this frame; the remaining target tiles
            // continue to upload within the ordinary per-frame budget.
            ++vegetation_scene_revision_;
            vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
        }
    }
    auto& metrics = vegetation_visibility_metrics_;
    ++metrics.staging_frames;
    metrics.upload_bytes += uploaded;
    metrics.staging_max_bytes = std::max<std::uint64_t>(metrics.staging_max_bytes,uploaded);
    frame_metrics_.last_upload_bytes += uploaded;
    metrics.pending_tiles = wanted.size() - vegetation_staging_cursor_ +
        (queued_vegetation_scene_ ? queued_vegetation_scene_->tiles.size() : 0U);
    if (vegetation_staging_cursor_ == wanted.size()) {
        active_vegetation_scene_ = std::move(staging_vegetation_scene_);
        ++vegetation_scene_revision_;
        ++metrics.scene_installs;
        metrics.resident_tiles = active_vegetation_scene_->tiles.size();
        metrics.resident_instances = active_vegetation_scene_->instance_count;
        vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
        vegetation_color_draws_.clear();
        for (auto& draws : vegetation_shadow_draws_) draws.clear();
        // The next queued view may already share tiles with this completed one.
        // Retain those too; all other resources retire behind the GPU fence.
        auto& keep=vegetation_retained_tiles_;
        keep.clear();
        keep.reserve(active_vegetation_scene_->tiles.size() +
            (queued_vegetation_scene_ ? queued_vegetation_scene_->tiles.size() : 0U));
        for (const auto& tile : active_vegetation_scene_->tiles) keep.insert(tile.get());
        if (queued_vegetation_scene_)
            for (const auto& tile : queued_vegetation_scene_->tiles) keep.insert(tile.get());
    }
    // Retire obsolete tiles incrementally rather than freeing an entire old
    // forest at the atomic install boundary. Never evict the staging target.
    std::size_t retired=0U;
    for (auto it=resident_vegetation_tiles_.begin();it!=resident_vegetation_tiles_.end() && retired<32U;) {
        if(vegetation_retained_tiles_.contains(it->first)) {++it;continue;}
        retire_default_buffer(it->second.buffer);
        it=resident_vegetation_tiles_.erase(it);
        ++retired;
    }
    const auto elapsed = std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-started).count();
    metrics.staging_ms += elapsed;
    metrics.staging_max_ms = std::max(metrics.staging_max_ms,elapsed);
}

static float vegetation_lod_scale_for_camera(const RoadCamera& camera,
    unsigned viewport_height, const VisualTuningValues& tuning) noexcept {
    const bool perspective = camera.projection == CameraProjection::Perspective;
    const float feature_pixels = visual_detail_feature_pixels(10.0,
        viewport_height, 800.0, camera.vertical_fov, camera.world_height, perspective);
    const double eye_above_target = std::max(0.0,
        camera.eye_position()[1] - camera.target_height);
    const float altitude_factor = perspective ? static_cast<float>(std::sqrt(
        std::max(.25, 1.0 - std::pow(eye_above_target / 800.0, 2.0)))) : 1.0F;
    return std::clamp(feature_pixels / 14.0F * altitude_factor *
        (.25F / tuning.get(VisualTuningId::DetailPixelThreshold)) *
        tuning.get(VisualTuningId::DetailRadius) *
        tuning.get(VisualTuningId::VegetationDetail), .5F, 2.0F);
}

void Dx12Renderer::update_resident_vegetation_visibility() {
    stage_resident_vegetation();
    if (!active_vegetation_scene_ && !staging_vegetation_scene_) return;
    const double aspect = extent_.height ? static_cast<double>(extent_.width)/extent_.height : 1.0;
    const auto constants = camera_root_constants(camera_,aspect,false);
    const auto solar_hour = std::round(wrap_hour(time_of_day_hours_)*10.0)/10.0;
    const auto light = evaluate_solar_lighting(static_cast<float>(solar_hour));
    std::array<std::uint32_t,24U> key{};
    for (std::size_t i=0U;i<20U;++i) key[i]=std::bit_cast<std::uint32_t>(constants[i]);
    for (std::size_t i=0U;i<3U;++i) key[20U+i]=std::bit_cast<std::uint32_t>(light.direction[i]);
    key[23U]=visual_quality_ ^ std::bit_cast<std::uint32_t>(
        visual_tuning_.get(VisualTuningId::ShadowDistance));
    if (!vegetation_visibility_dirty_ && key==vegetation_visibility_key_) return;
    const auto started=std::chrono::steady_clock::now();
    vegetation_visibility_key_=key;
    vegetation_visibility_dirty_=false;
    vegetation_shadow_visibility_dirty_=false;
    vegetation_color_draws_.clear();
    for (auto& draws:vegetation_shadow_draws_) draws.clear();
    const MeshVisibilityFrustum camera_frustum(constants);
    const auto cascade_cameras=sun_shadow_cameras(camera_,light.direction,shadow_map_size_,
        visual_tuning_.get(VisualTuningId::ShadowCascadeSpread));
    const std::array<MeshVisibilityFrustum,3U> shadow_frusta{
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[0U],1.0),false),
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[1U],1.0),false),
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[2U],1.0),false)};
    const std::size_t cascade_count=visual_quality_==0U?2U:3U;
    const bool shadow_active=camera_.world_height<=(visual_quality_==0U?2400.0:12000.0) *
        visual_tuning_.get(VisualTuningId::ShadowDistance) &&
        metro_zoom_band(camera_.world_height,aspect)<=MetroZoomBand::Block;
    auto& metrics=vegetation_visibility_metrics_;
    const auto append=[&](auto& draws,const ResidentVegetationTile& tile,std::uint32_t variant,
        const VegetationVisibilityChunk& chunk,std::uint32_t geometry_lod) {
        if (!draws.empty()) {
            auto& previous=draws.back();
            if(previous.tile==&tile && previous.variant==variant && previous.geometry_lod==geometry_lod &&
                previous.first+previous.count==chunk.first) {
                previous.count+=static_cast<std::uint32_t>(chunk.count);
                return;
            }
        }
        draws.push_back(VegetationDraw{&tile,variant,static_cast<std::uint32_t>(chunk.first),
            static_cast<std::uint32_t>(chunk.count),geometry_lod});
    };
    struct TileKey {
        TerrainVegetationTileId id{};
        std::uint32_t lod=0U;
        bool operator==(const TileKey&) const = default;
    };
    struct TileKeyHash {
        std::size_t operator()(const TileKey& key) const noexcept {
            std::uint64_t hash=static_cast<std::uint32_t>(key.id.x);
            hash=(hash*0x9E3779B185EBCA87ULL)^static_cast<std::uint32_t>(key.id.z);
            return static_cast<std::size_t>((hash*0xC2B2AE3D27D4EB4FULL)^key.lod);
        }
    };
    // Ready replacement tiles draw at once. Keep each old coordinate/LOD
    // until its exact replacement is uploaded, avoiding both a blank grove
    // and double-drawn trees during a multi-frame publication.
    std::unordered_set<TileKey,TileKeyHash> ready_replacements;
    if (staging_vegetation_scene_) {
        ready_replacements.reserve(vegetation_staging_cursor_);
        for (std::size_t index=0U;index<vegetation_staging_cursor_;++index) {
            const auto& prepared=staging_vegetation_scene_->tiles[index];
            const auto found=resident_vegetation_tiles_.find(prepared.get());
            if (found!=resident_vegetation_tiles_.end() && found->second.uploaded_mask==15U)
                ready_replacements.insert({prepared->id,prepared->lod});
        }
    }
    std::size_t drawn_tiles=0U, drawn_instances=0U;
    const auto visit=[&](const std::shared_ptr<const PreparedVegetationTile>& prepared) {
        const auto found=resident_vegetation_tiles_.find(prepared.get());
        if(found==resident_vegetation_tiles_.end() || found->second.uploaded_mask!=15U) return;
        ++drawn_tiles;
        drawn_instances+=prepared->packed_instances.size();
        const auto& tile=found->second;
        for(std::uint32_t variant=0U;variant<4U;++variant) {
            for(const auto& chunk:prepared->chunks[variant]) {
                metrics.examined_instances+=chunk.count;
                if(camera_frustum.visible(chunk.bounds)) {
                    append(vegetation_color_draws_,tile,variant,chunk,prepared->lod);
                    metrics.visible_instances+=chunk.count;
                    ++metrics.bulk_chunks;
                } else ++metrics.rejected_chunks;
                if(shadow_active && prepared->lod<2U && chunk.has_shadow_owner)
                    for(std::size_t cascade=0U;cascade<cascade_count;++cascade)
                        if(shadow_frusta[cascade].visible(chunk.bounds))
                            append(vegetation_shadow_draws_[cascade],tile,variant,chunk,
                                forest_shadow_geometry_lod(cascade_cameras[cascade].world_height,
                                    shadow_map_size_,chunk.maximum_scale));
            }
        }
    };
    if (active_vegetation_scene_)
        for (const auto& prepared:active_vegetation_scene_->tiles)
            if (!ready_replacements.contains({prepared->id,prepared->lod})) visit(prepared);
    if (staging_vegetation_scene_)
        for (std::size_t index=0U;index<vegetation_staging_cursor_;++index)
            visit(staging_vegetation_scene_->tiles[index]);
    metrics.resident_tiles=drawn_tiles;
    metrics.resident_instances=drawn_instances;
    const auto elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-started).count();
    ++metrics.updates;
    metrics.total_ms+=elapsed;
    metrics.maximum_ms=std::max(metrics.maximum_ms,elapsed);
    metrics.selection_ms+=elapsed;
}

void Dx12Renderer::draw_resident_vegetation(std::span<const VegetationDraw> draws,bool shadow) {
    // b2 DWORD5 is otherwise padding in foliage draws. Explicit markers keep
    // authored vegetation and the compatibility path on their existing policy.
    command_list_->SetGraphicsRoot32BitConstant(3U,shadow?0x56454753U:0x56454743U,5U);
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,4U);
    for(const auto& draw:draws) {
        const auto lod=draw.geometry_lod;
        const auto variant=draw.variant;
        const auto& vertices=lod==0U?foliage_prototype_vertex_buffers_[variant]:
            forest_lod_vertex_buffers_[lod-1U][variant];
        const auto& indices=lod==0U?foliage_prototype_index_buffers_[variant]:
            forest_lod_index_buffers_[lod-1U][variant];
        const auto& traffic=lod==0U?foliage_prototype_traffic_buffers_[variant]:
            forest_lod_traffic_buffers_[lod-1U][variant];
        const auto index_count=lod==0U?foliage_prototype_index_counts_[variant]:
            forest_lod_index_counts_[lod-1U][variant];
        if(!vertices || !indices || !traffic || !draw.tile->buffer || !draw.count) continue;
        auto instance_view=draw.tile->buffer->vertex_buffer_view(sizeof(TerrainVegetationInstance));
        instance_view.BufferLocation+=draw.tile->offsets[variant]*sizeof(TerrainVegetationInstance);
        instance_view.SizeInBytes=static_cast<UINT>(draw.tile->data->instances[variant].size()*sizeof(TerrainVegetationInstance));
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            traffic->vertex_buffer_view(sizeof(std::uint8_t)),instance_view};
        const auto index_view=indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U,3U,views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(index_count,draw.count,0U,0,draw.first);
        if(!shadow) {
            ++frame_metrics_.draw_calls;
            frame_metrics_.vegetation_color_instances+=draw.count;
            frame_metrics_.triangles+=static_cast<std::size_t>(index_count)*draw.count/3U;
        }
    }
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,4U);
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
}

void Dx12Renderer::set_terrain_vegetation_tiles(
    std::span<const TerrainVegetationTile> tiles) {
    if (!initialized_) return;
    if (resident_vegetation_mode_) clear_resident_vegetation();
    forest_mid_shadow_instance_counts_.fill(0U);
    for (auto& instances : foliage_world_instances_) instances.clear();
    for (auto& lod : forest_lod_world_instances_)
        for (auto& instances : lod) instances.clear();
    for (const auto& tile : tiles) for (const auto& instance : tile.instances) {
        const auto lod = (instance.land_cover >> 8U) & 3U;
        if (lod == 0U) foliage_world_instances_[static_cast<std::size_t>(
            instance.stable_id & 3U)].push_back(instance);
        else if (lod <= 2U) forest_lod_world_instances_[lod - 1U][
            static_cast<std::size_t>(instance.stable_id & 3U)].push_back(instance);
    }
    for(std::size_t variant=0U;variant<4U;++variant) {
        auto& ready=vegetation_ready_lods_[variant];
        ready.clear();
        ready.reserve(foliage_world_instances_[variant].size()+
            forest_lod_world_instances_[0U][variant].size()+
            forest_lod_world_instances_[1U][variant].size());
        for(const auto& instance:foliage_world_instances_[variant]) ready[instance.stable_id]|=1U;
        for(std::size_t lod=0U;lod<forest_lod_world_instances_.size();++lod)
            for(const auto& instance:forest_lod_world_instances_[lod][variant])
                ready[instance.stable_id]|=static_cast<std::uint8_t>(1U<<(lod+1U));
        foliage_visibility_chunks_[variant]=vegetation_visibility_chunks(
            foliage_world_instances_[variant],3.85,10.5);
        for(std::size_t lod=0U;lod<2U;++lod)
            forest_lod_visibility_chunks_[lod][variant]=vegetation_visibility_chunks(
                forest_lod_world_instances_[lod][variant],forest_tree_lod_bounds.radius,
                forest_tree_lod_bounds.height);
    }
    for (std::size_t variant = 0U; variant < 4U; ++variant) {
        if (!foliage_prototype_vertex_buffers_[variant]) {
            const auto prototype = build_terrain_tree_prototype(static_cast<unsigned>(variant));
            const auto vertex_bytes = std::as_bytes(std::span<const RoadRenderVertex>(prototype.vertices));
            const auto index_bytes = std::as_bytes(std::span<const std::uint32_t>(prototype.indices));
            const std::vector<std::uint8_t> traffic(prototype.vertices.size(), 254U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic));
            replace_default_buffer(foliage_prototype_vertex_buffers_[variant],
                align_up(vertex_bytes.size(), 4096U));
            replace_default_buffer(foliage_prototype_index_buffers_[variant],
                align_up(index_bytes.size(), 4096U));
            replace_default_buffer(foliage_prototype_traffic_buffers_[variant],
                align_up(traffic_bytes.size(), 4096U));
            queue_default_upload(*foliage_prototype_vertex_buffers_[variant], vertex_bytes, 0U, false);
            queue_default_upload(*foliage_prototype_index_buffers_[variant], index_bytes, 0U, false);
            queue_default_upload(*foliage_prototype_traffic_buffers_[variant], traffic_bytes, 0U, false);
            foliage_prototype_index_counts_[variant] = static_cast<std::uint32_t>(prototype.indices.size());
        }
        const auto bytes = std::as_bytes(std::span<const TerrainVegetationInstance>(
            foliage_world_instances_[variant]));
        foliage_shadow_instance_counts_[variant] = static_cast<std::uint32_t>(
            foliage_world_instances_[variant].size());
        foliage_instance_counts_[variant] = 0U;
        if (bytes.empty()) continue;
        if (!foliage_shadow_instance_buffers_[variant] ||
            foliage_shadow_instance_buffers_[variant]->size_bytes() < bytes.size())
            replace_default_buffer(foliage_shadow_instance_buffers_[variant],
                align_up(bytes.size(), 4096U));
        queue_default_upload(*foliage_shadow_instance_buffers_[variant], bytes, 0U, false);
        frame_metrics_.last_upload_bytes += bytes.size();
    }
    for (std::size_t lod_index = 0U; lod_index < 2U; ++lod_index)
    for (std::size_t variant = 0U; variant < 4U; ++variant) {
        if (!forest_lod_vertex_buffers_[lod_index][variant]) {
            const auto prototype = lod_index == 0U ?
                build_terrain_tree_mid_prototype(static_cast<unsigned>(variant)) :
                build_terrain_tree_far_prototype(static_cast<unsigned>(variant));
            const auto vb = std::as_bytes(std::span<const RoadRenderVertex>(prototype.vertices));
            const auto ib = std::as_bytes(std::span<const std::uint32_t>(prototype.indices));
            const std::vector<std::uint8_t> traffic(prototype.vertices.size(), 254U);
            const auto tb = std::as_bytes(std::span<const std::uint8_t>(traffic));
            replace_default_buffer(forest_lod_vertex_buffers_[lod_index][variant], align_up(vb.size(),4096U));
            replace_default_buffer(forest_lod_index_buffers_[lod_index][variant], align_up(ib.size(),4096U));
            replace_default_buffer(forest_lod_traffic_buffers_[lod_index][variant], align_up(tb.size(),4096U));
            queue_default_upload(*forest_lod_vertex_buffers_[lod_index][variant],vb,0U,false);
            queue_default_upload(*forest_lod_index_buffers_[lod_index][variant],ib,0U,false);
            queue_default_upload(*forest_lod_traffic_buffers_[lod_index][variant],tb,0U,false);
            forest_lod_index_counts_[lod_index][variant]=static_cast<std::uint32_t>(prototype.indices.size());
        }
        forest_lod_instance_counts_[lod_index][variant]=0U;
    }
    vegetation_visibility_dirty_ = true;
    vegetation_shadow_visibility_dirty_ = true;
}

void Dx12Renderer::update_terrain_vegetation_visibility() {
    if (!initialized_) return;
    if (resident_vegetation_mode_) { update_resident_vegetation_visibility(); return; }
    const double aspect = extent_.height == 0U ? 1.0 :
        static_cast<double>(extent_.width) / static_cast<double>(extent_.height);
    const auto camera_constants = camera_root_constants(camera_, aspect, false);
    constexpr double shadow_solar_steps_per_hour=10.0;
    const auto shadow_hour=std::round(wrap_hour(time_of_day_hours_)*shadow_solar_steps_per_hour)/
        shadow_solar_steps_per_hour;
    const auto shadow_lighting=evaluate_solar_lighting(static_cast<float>(shadow_hour));
    const float vegetation_shadow_sun_x=shadow_lighting.direction[0];
    const float vegetation_shadow_sun_y=shadow_lighting.direction[1];
    const float vegetation_shadow_sun_z=shadow_lighting.direction[2];
    std::array<std::uint32_t,24U> key{};
    for (std::size_t index = 0U; index < 20U; ++index)
        key[index] = std::bit_cast<std::uint32_t>(camera_constants[index]);
    key[20U]=std::bit_cast<std::uint32_t>(vegetation_shadow_sun_x);
    key[21U]=std::bit_cast<std::uint32_t>(vegetation_shadow_sun_y);
    key[22U]=std::bit_cast<std::uint32_t>(vegetation_shadow_sun_z);
    key[23U]=visual_quality_;
    if (!vegetation_visibility_dirty_ && key == vegetation_visibility_key_) return;
    const auto visibility_started = std::chrono::steady_clock::now();
    std::uint64_t examined_instances = 0U;
    std::uint64_t visible_instances = 0U;
    std::uint64_t upload_bytes = 0U;
    std::uint64_t exact_tests=0U,bulk_chunks=0U,rejected_chunks=0U,boundary_chunks=0U;
    double selection_ms=0.0,upload_ms=0.0;
    vegetation_visibility_key_ = key;
    vegetation_visibility_dirty_ = false;

    // A completed async view can have a missing desired ring after a quick
    // camera move. The bounded readiness masks built when tiles are published
    // let every available representation compete for exactly one display owner.
    // Chunk bounds conservatively union the complete elevated prototype AABBs.
    // Wholly accepted chunks preserve source order with one contiguous copy;
    // boundary chunks use the former exact instance predicate unchanged.
    const MeshVisibilityFrustum frustum(camera_constants);
    const float vegetation_lod_scale = vegetation_lod_scale_for_camera(camera_,
        extent_.height, effective_visual_tuning());
    const auto upload = [&](const auto& source,const auto& chunks,auto& retained,
        auto& buffers,auto& counts,std::size_t lod) {
        const double radius=lod==0U?3.85:forest_tree_lod_bounds.radius;
        const double height=lod==0U?10.5:forest_tree_lod_bounds.height;
        for (std::size_t variant = 0U; variant < source.size(); ++variant) {
            const auto selection_started=std::chrono::steady_clock::now();
            const auto stats=append_visible_vegetation_instances(source[variant],chunks[variant],frustum,
                camera_.center_x,camera_.center_y,0.0,
                terrain_vegetation_lod_rings.back().resident_maximum,
                radius,height,retained[variant]);
            selection_ms+=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-selection_started).count();
            exact_tests+=stats.exact_tests;bulk_chunks+=stats.bulk_chunks;
            rejected_chunks+=stats.rejected_chunks;boundary_chunks+=stats.boundary_chunks;
            // Preserve the metric's historical meaning (logical candidates),
            // while the helper's exact_tests exposes broad-phase effectiveness
            // to focused unit/performance tests.
            examined_instances+=source[variant].size();
            auto& visible=retained[variant];
            for(auto& instance:visible) {
                const auto found=vegetation_ready_lods_[variant].find(instance.stable_id);
                if(found!=vegetation_ready_lods_[variant].end())
                    instance.land_cover=(instance.land_cover&~terrain_vegetation_ready_mask_bits)|
                        (static_cast<std::uint32_t>(found->second)<<
                            terrain_vegetation_ready_mask_shift);
            }
            std::erase_if(visible,[&](const TerrainVegetationInstance& instance) {
                const auto found=vegetation_ready_lods_[variant].find(instance.stable_id);
                if(found==vegetation_ready_lods_[variant].end()) return true;
                const double distance=std::hypot(
                    static_cast<double>(instance.position[0])-camera_.center_x,
                    static_cast<double>(instance.position[2])-camera_.center_y);
                const auto draw_mask=terrain_vegetation_ready_draw_mask(
                    distance / vegetation_lod_scale, found->second);
                return (draw_mask&(1U<<lod))==0U;
            });
            visible_instances += visible.size();
            counts[variant] = static_cast<std::uint32_t>(visible.size());
            const auto bytes = std::as_bytes(std::span<const TerrainVegetationInstance>(visible));
            if (bytes.empty()) continue;
            if (!buffers[variant] || buffers[variant]->size_bytes() < bytes.size())
                replace_default_buffer(buffers[variant], align_up(bytes.size(), 4096U));
            const auto upload_started=std::chrono::steady_clock::now();
            queue_default_upload(*buffers[variant], bytes, 0U, false);
            upload_ms+=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-upload_started).count();
            frame_metrics_.last_upload_bytes += bytes.size();
            upload_bytes += bytes.size();
        }
    };
    upload(foliage_world_instances_,foliage_visibility_chunks_,foliage_visible_instances_,
        foliage_instance_buffers_,
        foliage_instance_counts_,0U);
    for (std::size_t lod = 0U; lod < forest_lod_world_instances_.size(); ++lod)
        upload(forest_lod_world_instances_[lod],forest_lod_visibility_chunks_[lod],
            forest_lod_visible_instances_[lod],
            forest_lod_instance_buffers_[lod],
            forest_lod_instance_counts_[lod], lod + 1U);

    // The shadow projection reaches into the 650--950 m Near/Mid handoff.
    // Build an independent light-frustum Mid caster set; reusing the colour
    // frustum would lose off-screen casters, while Near alone loses shadows as
    // its complementary dither hands a tree to Mid.
    const double shadow_maximum_height=(visual_quality_==0U?2400.0:12000.0) *
        visual_tuning_.get(VisualTuningId::ShadowDistance);
    const bool mid_shadow_active=camera_.world_height<=shadow_maximum_height &&
        metro_zoom_band(camera_.world_height,aspect)<=MetroZoomBand::Block;
    const auto shadow_cameras=sun_shadow_cameras(camera_,shadow_lighting.direction,shadow_map_size_,
        visual_tuning_.get(VisualTuningId::ShadowCascadeSpread));
    const auto& light_camera=shadow_cameras[visual_quality_==0U?1U:2U];
    const auto light_constants=camera_root_constants(light_camera,1.0);
    const MeshVisibilityFrustum light_frustum(light_constants);
    const auto shadow_key=vegetation_shadow_visibility_key(light_constants,mid_shadow_active);
    const bool rebuild_shadow=vegetation_shadow_visibility_dirty_||
        shadow_key!=vegetation_shadow_visibility_key_;
    if(rebuild_shadow) {
        vegetation_shadow_visibility_key_=shadow_key;
        vegetation_shadow_visibility_dirty_=false;
        for(std::size_t variant=0U;variant<4U;++variant) {
            auto& visible=forest_mid_shadow_visible_instances_[variant];
            VegetationVisibilityStats stats{};
            if(mid_shadow_active) {
                const auto selection_started=std::chrono::steady_clock::now();
                stats=append_visible_vegetation_instances(forest_lod_world_instances_[0U][variant],
                    forest_lod_visibility_chunks_[0U][variant],light_frustum,
                    light_camera.center_x,light_camera.center_y,0.0,
                    std::numeric_limits<double>::max(),forest_tree_lod_bounds.radius,
                    forest_tree_lod_bounds.height,visible);
                selection_ms+=std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-selection_started).count();
                examined_instances+=forest_lod_world_instances_[0U][variant].size();
            } else visible.clear();
            exact_tests+=stats.exact_tests;bulk_chunks+=stats.bulk_chunks;
            rejected_chunks+=stats.rejected_chunks;boundary_chunks+=stats.boundary_chunks;
            forest_mid_shadow_instance_counts_[variant]=static_cast<std::uint32_t>(visible.size());
            const auto bytes=std::as_bytes(std::span<const TerrainVegetationInstance>(visible));
            if(bytes.empty()) continue;
            if(!forest_mid_shadow_instance_buffers_[variant] ||
                forest_mid_shadow_instance_buffers_[variant]->size_bytes()<bytes.size())
                replace_default_buffer(forest_mid_shadow_instance_buffers_[variant],align_up(bytes.size(),4096U));
            const auto upload_started=std::chrono::steady_clock::now();
            queue_default_upload(*forest_mid_shadow_instance_buffers_[variant],bytes,0U,false);
            upload_ms+=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-upload_started).count();
            frame_metrics_.last_upload_bytes+=bytes.size();
            upload_bytes+=bytes.size();
        }
    } else ++vegetation_visibility_metrics_.shadow_cache_hits;
    for(const auto count:forest_mid_shadow_instance_counts_) visible_instances+=count;
    const double visibility_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - visibility_started).count();
    ++vegetation_visibility_metrics_.updates;
    vegetation_visibility_metrics_.total_ms += visibility_ms;
    vegetation_visibility_metrics_.maximum_ms = std::max(
        vegetation_visibility_metrics_.maximum_ms, visibility_ms);
    vegetation_visibility_metrics_.examined_instances += examined_instances;
    vegetation_visibility_metrics_.visible_instances += visible_instances;
    vegetation_visibility_metrics_.upload_bytes += upload_bytes;
    vegetation_visibility_metrics_.exact_tests+=exact_tests;
    vegetation_visibility_metrics_.bulk_chunks+=bulk_chunks;
    vegetation_visibility_metrics_.rejected_chunks+=rejected_chunks;
    vegetation_visibility_metrics_.boundary_chunks+=boundary_chunks;
    vegetation_visibility_metrics_.selection_ms+=selection_ms;
    vegetation_visibility_metrics_.upload_ms+=upload_ms;
}

void Dx12Renderer::set_riparian_dressing_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        retire_default_buffer(riparian_vertex_buffer_);
        retire_default_buffer(riparian_index_buffer_);
        retire_default_buffer(riparian_traffic_buffer_);
        riparian_index_count_ = 0U;
        return;
    }
    const auto vertices = std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
    const auto indices = std::as_bytes(std::span<const std::uint32_t>(mesh.indices));
    const std::vector<std::uint8_t> traffic(mesh.vertices.size(), 254U);
    const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic));
    const auto ensure = [&](std::unique_ptr<Dx12Buffer>& buffer, std::size_t bytes) {
        if (!buffer || buffer->cpu_visible() || buffer->size_bytes() < bytes)
            replace_default_buffer(buffer, align_up(std::max<std::size_t>(4096U, bytes), 4096U));
    };
    ensure(riparian_vertex_buffer_, vertices.size());
    ensure(riparian_index_buffer_, indices.size());
    ensure(riparian_traffic_buffer_, traffic_bytes.size());
    queue_default_upload(*riparian_vertex_buffer_, vertices, 0U, false);
    queue_default_upload(*riparian_index_buffer_, indices, 0U, false);
    queue_default_upload(*riparian_traffic_buffer_, traffic_bytes, 0U, false);
    riparian_index_count_ = static_cast<std::uint32_t>(mesh.indices.size());
    frame_metrics_.last_upload_bytes += vertices.size() + indices.size() + traffic_bytes.size();
    ++frame_metrics_.rebuild_count;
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
    const auto started = std::chrono::steady_clock::now();
    const bool log_initial_timing = rail_revision_ == 1U;
    pending_rail_ = mesh;
    rail_glass_indices_=vehicle_glazing_indices(pending_rail_);
    ++rail_revision_;
    if (log_initial_timing) core::log_format(core::LogLevel::Info,
        "initial rail mesh CPU copy: vertices={} indices={} structural={} copy={:.3f}ms",
        mesh.vertices.size(), mesh.indices.size(), mesh.structural_values.size(),
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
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

void Dx12Renderer::set_road_actor_mesh(RoadRenderMesh&& mesh, std::uint64_t topology_hash,
    std::uint64_t actor_identity_signature, double interpolation_seconds) {
    if (!initialized_) return;
    if (topology_hash == 0U) topology_hash = road_activity_topology_hash(mesh);
    road_actors_.interpolate = actor_identity_signature != 0U &&
        !road_actors_.pending.vertices.empty() &&
        road_actors_.pending.vertices.size() == mesh.vertices.size() &&
        road_actors_.topology_hash == topology_hash &&
        road_actors_.actor_identity_signature == actor_identity_signature;
    if (!mesh.vertices.empty()) {
        ++road_actor_publications_;
        if (road_actors_.interpolate) ++road_actor_interpolation_eligible_;
    }
    road_actors_.interpolation = road_actors_.interpolate ? 0.0F : 1.0F;
    road_actors_.interpolation_from_revision = road_actors_.interpolate ? road_actors_.revision : 0U;
    road_actors_.topology_hash = topology_hash;
    road_actors_.actor_identity_signature = actor_identity_signature;
    road_actors_.interpolation_seconds = std::isfinite(interpolation_seconds) &&
        interpolation_seconds > 0.0 ? interpolation_seconds : 0.05;
    road_actors_.pending = std::move(mesh);
    ++road_actors_.revision;
}

void Dx12Renderer::set_road_actor_instances(RoadActorInstanceScene&& scene,
    double interpolation_seconds) {
    if (!initialized_) return;
    // Compact actors publish instance packets rather than an expanded mesh.
    // Include that normal-play path in the publication counter as well.
    if (scene.actor_count != 0U) ++road_actor_publications_;
    // This work is proportional to actors, rather than to every vertex in
    // every colour and shadow pass. Keep both pairs in the 64-byte instance.
    const auto quantize_unit=[](double value) -> std::uint32_t {
        return static_cast<std::uint32_t>(std::lround(
            (std::clamp(value,-1.0,1.0)+1.0)*32767.5));
    };
    const auto pack_yaw=[&](float yaw) -> std::uint32_t {
        return quantize_unit(std::cos(static_cast<double>(yaw))) |
            (quantize_unit(std::sin(static_cast<double>(yaw)))<<16U);
    };
    const auto pack_gait=[&](std::uint32_t phases) -> std::uint32_t {
        if (phases==0U) return 0U;
        constexpr double turns_to_radians=6.2831853071795864769/65535.0;
        const double previous=static_cast<double>(phases&65535U)*turns_to_radians;
        const double current=static_cast<double>(phases>>16U)*turns_to_radians;
        return quantize_unit(std::sin(previous)) |
            (quantize_unit(std::sin(current))<<16U);
    };
    for (auto& entry:road_actor_instance_templates_) entry.pending_instances.clear();
    for (auto& group:scene.groups) {
        if (group.template_key>=road_actor_instance_templates_.size()) continue;
        auto& destination=road_actor_instance_templates_[group.template_key];
        if (group.geometry && !group.geometry->vertices.empty() &&
            !group.geometry->indices.empty() && !destination.geometry) {
            destination.geometry=std::move(group.geometry);
            for(const auto& vertex:destination.geometry->vertices)
                destination.bounds_radius=std::max(destination.bounds_radius,
                    std::sqrt(vertex.position[0]*vertex.position[0]+
                        vertex.position[1]*vertex.position[1]+
                        vertex.position[2]*vertex.position[2]));
        }
        destination.pending_instances.reserve(group.instances.size());
        for (const auto& source:group.instances) {
            GpuRoadActorInstance instance{};
            std::copy(source.position.begin(),source.position.end(),instance.position);
            instance.yaw_basis=pack_yaw(source.yaw);
            std::copy(source.previous_position.begin(),source.previous_position.end(),instance.previous_position);
            instance.previous_yaw_basis=pack_yaw(source.previous_yaw);
            std::copy(source.tint.begin(),source.tint.end(),instance.tint);
            instance.stable_id[0]=static_cast<std::uint32_t>(source.stable_id);
            instance.stable_id[1]=static_cast<std::uint32_t>(source.stable_id>>32U);
            instance.template_key=group.template_key;
            instance.gait_sines=pack_gait(source.gait_phases);
            destination.pending_instances.push_back(instance);
        }
    }
    road_actor_instance_interpolation_seconds_=std::isfinite(interpolation_seconds)&&
        interpolation_seconds>0.0?interpolation_seconds:0.05;
    road_actor_instance_interpolation_=0.0F;
    ++road_actor_instance_revision_;
}

void Dx12Renderer::advance_road_actor_interpolation(double visual_seconds) noexcept {
    if (!std::isfinite(visual_seconds) || visual_seconds <= 0.0) return;
    if (road_actors_.interpolate) road_actors_.interpolation = std::min(1.0F,
        road_actors_.interpolation + static_cast<float>(visual_seconds / road_actors_.interpolation_seconds));
    road_actor_instance_interpolation_=std::min(1.0F,road_actor_instance_interpolation_+
        static_cast<float>(visual_seconds/road_actor_instance_interpolation_seconds_));
}

bool Dx12Renderer::verify_dynamic_transport_uploads() {
    const auto verify = [&](const RoadRenderMesh& mesh, std::uint64_t revision,
        const std::uint64_t* uploaded, const auto& vertices, const auto& indices, const auto& traffic) {
        if (mesh.indices.empty() || mesh.vertices.empty()) return true;
        auto codes = mesh.structural_values;
        codes.resize(mesh.vertices.size(), rail_track_visual_code);
        const std::array<std::span<const std::byte>, 3> expected{
            std::as_bytes(std::span(mesh.vertices)), std::as_bytes(std::span(mesh.indices)),
            std::as_bytes(std::span(codes))};
        bool verified = false;
        for (std::size_t slot = 0; slot < frame_count; ++slot) {
            if (uploaded[slot] != revision) continue;
            const std::array<Dx12Buffer*, 3> buffers{vertices[slot].get(), indices[slot].get(), traffic[slot].get()};
            if (!verify_buffer_uploads(buffers, expected)) return false;
            verified = true;
        }
        return verified;
    };
    return verify(pending_rail_train_, rail_train_revision_, rail_train_buffer_revisions_,
        rail_train_vertex_buffers_, rail_train_index_buffers_, rail_train_traffic_buffers_) &&
        verify(road_actors_.pending, road_actors_.revision, road_actors_.uploaded,
            road_actors_.vertices, road_actors_.indices, road_actors_.traffic);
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
    std::uint64_t field_hash=1469598103934665603ULL;
    for (const auto word:overview.material_field) field_hash=(field_hash^word)*1099511628211ULL;
    if (field_hash!=terrain_material_field_hash_) {
        if (overview.material_field.empty()) retire_default_buffer(terrain_material_field_);
        else {
            const auto bytes=std::as_bytes(std::span(overview.material_field));
            // Retire even equal-size replacements: queued frames may still
            // sample the previous field while this focus update uploads.
            replace_default_buffer(terrain_material_field_,align_up(bytes.size_bytes(),4096U));
            queue_default_upload(*terrain_material_field_,bytes);
        }
        terrain_material_field_hash_=field_hash;
    }
}

void Dx12Renderer::set_rail_mesh(RoadRenderMesh&& mesh) {
    if (!initialized_) return;
    const auto started = std::chrono::steady_clock::now();
    const bool log_initial_timing = rail_revision_ == 1U;
    const auto vertices = mesh.vertices.size();
    const auto indices = mesh.indices.size();
    const auto structural = mesh.structural_values.size();
    pending_rail_ = std::move(mesh);
    rail_glass_indices_=vehicle_glazing_indices(pending_rail_);
    ++rail_revision_;
    if (log_initial_timing) core::log_format(core::LogLevel::Info,
        "initial rail mesh CPU move: vertices={} indices={} structural={} move={:.3f}ms",
        vertices, indices, structural,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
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
    slot.depth_separation = overview.depth_separation;
    slot.detail_ready_bounds = overview.detail_ready_bounds;
    slot.detail_pages_unrestricted = overview.detail_pages_unrestricted;
    slot.water_index_begin = overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    slot.overlay_index_count = static_cast<std::uint32_t>(overview.overlay.indices.size());
    slot.rock_index_first = overview.rock_index_first;
    slot.rock_index_count = overview.rock_index_count;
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
        clear_slot(slot.surface_water_vertices);
        clear_slot(slot.surface_water_indices);
        clear_slot(slot.surface_water_traffic);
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
    slot.depth_separation = overview.depth_separation;
    slot.detail_ready_bounds = overview.detail_ready_bounds;
    slot.detail_pages_unrestricted = overview.detail_pages_unrestricted;
    slot.water_index_begin = overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    slot.used_bytes = terrain_vertex_bytes.size_bytes() + terrain_index_bytes.size_bytes() + terrain_visual_bytes.size_bytes();

    // One continuous surface supplies optical depth to the reflection pass.
    // Resident ground pages may arrive independently without changing water
    // colour along their rectangular boundaries.
    const auto surface_water = metro_continuous_water_surface(overview);
    if (!surface_water.indices.empty()) {
        const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, std::span<const std::byte> bytes) {
            if (!buffer || buffer->size_bytes() < bytes.size_bytes())
                replace_default_buffer(buffer, align_up(std::max<std::size_t>(4096U, bytes.size_bytes()), 4096U));
            queue_default_upload(*buffer, bytes);
            slot.used_bytes += bytes.size_bytes();
        };
        upload(slot.surface_water_vertices, std::as_bytes(std::span(surface_water.vertices)));
        upload(slot.surface_water_indices, std::as_bytes(std::span(surface_water.indices)));
        upload(slot.surface_water_traffic, std::as_bytes(std::span(surface_water.structural_values)));
        slot.surface_water_index_count = static_cast<std::uint32_t>(surface_water.indices.size());
    } else {
        clear_slot(slot.surface_water_vertices);
        clear_slot(slot.surface_water_indices);
        clear_slot(slot.surface_water_traffic);
        slot.surface_water_index_count = 0U;
    }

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
        slot.rock_index_first = overview.rock_index_first;
        slot.rock_index_count = overview.rock_index_count;
        slot.used_bytes += overlay_vertex_bytes.size_bytes() + overlay_index_bytes.size_bytes() + overlay_traffic_bytes.size_bytes();
    } else {
        clear_slot(slot.overlay_vertices);
        clear_slot(slot.overlay_indices);
        clear_slot(slot.overlay_traffic);
        slot.overlay_index_count = 0U;
        slot.rock_index_first = 0U;
        slot.rock_index_count = 0U;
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

void Dx12Renderer::replace_default_buffer(std::unique_ptr<Dx12Buffer>& slot, std::size_t capacity,
    std::size_t maximum_reuse_capacity) {
    retire_default_buffer(slot);
    auto best = reusable_default_buffers_.end();
    for (auto iterator = reusable_default_buffers_.begin(); iterator != reusable_default_buffers_.end(); ++iterator) {
        if ((*iterator)->cpu_visible()) {
            throw std::logic_error("UPLOAD heap buffer found in the reusable DEFAULT buffer pool");
        }
        if ((*iterator)->size_bytes() < capacity || (*iterator)->size_bytes() > maximum_reuse_capacity) continue;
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

void Dx12Renderer::upload_default_streaming(Dx12Buffer& dest,
    std::span<const std::span<const std::byte>> streams) {
    // This path is used before the initial road scene is submitted. Its own
    // allocator/list leaves pending building/terrain uploads untouched.
    constexpr std::size_t chunk_bytes=16U*1024U*1024U;
    std::size_t total=0U;
    for (const auto stream:streams)
        if (!checked_add(total,stream.size(),total)) throw std::overflow_error("road upload byte count");
    if (total==0U) return;
    if (dest.cpu_visible() || total>dest.size_bytes())
        throw std::out_of_range("streamed DEFAULT upload destination");
    cancel_pending_default_uploads(dest.native_resource());
    dest.mark_updated();
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    throw_if_failed(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
        IID_PPV_ARGS(allocator.GetAddressOf())),"Create road upload allocator");
    throw_if_failed(device_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
        allocator.Get(),nullptr,IID_PPV_ARGS(list.GetAddressOf())),"Create road upload list");
    const auto category=resource_category_;
    resource_category_=ResourceCategory::Staging;
    auto raw=create_buffer({std::min(chunk_bytes,total),true});
    resource_category_=category;
    std::unique_ptr<Dx12Buffer> staging(static_cast<Dx12Buffer*>(raw.release()));
    std::vector<std::byte> bytes(std::min(chunk_bytes,total));
    std::size_t source_index=0U, source_offset=0U, destination_offset=0U;
    while (destination_offset<total) {
        const auto count=std::min(chunk_bytes,total-destination_offset);
        std::size_t filled=0U;
        while (filled<count) {
            const auto stream=streams[source_index];
            const auto copied=std::min(count-filled,stream.size()-source_offset);
            if (copied) std::memcpy(bytes.data()+filled,stream.data()+source_offset,copied);
            filled+=copied;source_offset+=copied;
            if (source_offset==stream.size()) {++source_index;source_offset=0U;}
        }
        staging->update(std::span<const std::byte>(bytes.data(),count));
        if (destination_offset==0U && default_resident_.contains(dest.native_resource())) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition={dest.native_resource(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_GENERIC_READ,D3D12_RESOURCE_STATE_COPY_DEST};
            list->ResourceBarrier(1,&barrier);
        }
        list->CopyBufferRegion(dest.native_resource(),destination_offset,
            staging->native_resource(),0,count);
        const bool last=destination_offset+count==total;
        if (last) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition={dest.native_resource(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_GENERIC_READ};
            list->ResourceBarrier(1,&barrier);
        }
        throw_if_failed(list->Close(),"Close bounded road upload");
        ID3D12CommandList* lists[]{list.Get()};
        command_queue_->ExecuteCommandLists(1,lists);
        // The staging allocation and allocator cannot be reused until this
        // exact submission completes. No city-sized pending queue accumulates.
        wait_idle();
        destination_offset+=count;
        if (!last) {
            throw_if_failed(allocator->Reset(),"Reset road upload allocator");
            throw_if_failed(list->Reset(allocator.Get(),nullptr),"Reset road upload list");
        }
    }
    record_default_resident(dest.native_resource(),dest.size_bytes());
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

void Dx12Renderer::record_default_copy(const PendingDefaultCopy& copy, bool first, bool last) {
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

void Dx12Renderer::flush_default_uploads() {
    if (pending_default_copies_.empty()) return;
    for (std::size_t i = 0; i < pending_default_copies_.size(); ++i) {
        const auto& copy = pending_default_copies_[i];
        const bool first = i == 0 || pending_default_copies_[i-1].destination != copy.destination;
        const bool last = i+1 == pending_default_copies_.size() || pending_default_copies_[i+1].destination != copy.destination;
        record_default_copy(copy, first, last);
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
    const auto previous_budget_tier = gpu_budget_status().tier;
    gpu_budget_controller_.observe(static_cast<float>(frame_metrics_.gpu_frame_ms),
        visual_tuning_.get(VisualTuningId::GpuTimeBudgetMs));
    if (gpu_budget_status().tier != previous_budget_tier) {
        temporal_history_valid_ = false;
        vegetation_visibility_dirty_ = true;
    }
    frame_metrics_.overlay_gpu_ms = values[12] >= values[11] ?
        static_cast<double>(values[12]-values[11])*1000.0/static_cast<double>(timestamp_frequency_) : 0.0;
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
    if (path.extension() == L".png" || path.extension() == L".PNG") {
        const auto com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(com_result) && com_result != RPC_E_CHANGED_MODE) {
            result.error = "failed to initialize PNG capture COM apartment";
        } else {
            // The renderer's readback is tightly packed, top-down BGRA. An
            // opaque PNG is a direct frame export, with no intermediate BMP.
            try {
                ComPtr<IWICImagingFactory> factory;
                throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                    CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "Create PNG capture factory");
                ComPtr<IWICStream> output;
                throw_if_failed(factory->CreateStream(&output), "Create PNG capture stream");
                throw_if_failed(output->InitializeFromFilename(path.c_str(), GENERIC_WRITE),
                    "Open PNG capture output");
                ComPtr<IWICBitmapEncoder> encoder;
                throw_if_failed(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder),
                    "Create PNG capture encoder");
                throw_if_failed(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache),
                    "Initialize PNG capture encoder");
                ComPtr<IWICBitmapFrameEncode> frame;
                ComPtr<IPropertyBag2> options;
                throw_if_failed(encoder->CreateNewFrame(&frame, &options), "Create PNG capture frame");
                throw_if_failed(frame->Initialize(options.Get()), "Initialize PNG capture frame");
                throw_if_failed(frame->SetSize(width, height), "Set PNG capture size");
                WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
                throw_if_failed(frame->SetPixelFormat(&format), "Set PNG capture pixels");
                if (!IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA))
                    throw std::runtime_error("PNG capture encoder rejected BGRA pixels");
                for (std::size_t pixel = 3U; pixel < final_pixels.size(); pixel += 4U)
                    final_pixels[pixel] = std::byte{255};
                throw_if_failed(frame->WritePixels(height, static_cast<UINT>(tight_row_bytes),
                    static_cast<UINT>(final_pixels.size()), reinterpret_cast<BYTE*>(final_pixels.data())),
                    "Write PNG capture pixels");
                throw_if_failed(frame->Commit(), "Commit PNG capture frame");
                throw_if_failed(encoder->Commit(), "Commit PNG capture image");
                result.success = true;
            } catch (const std::exception& error) {
                result.error = error.what();
            }
            if (SUCCEEDED(com_result)) CoUninitialize();
        }
        // Keep the existing capture timing field stable for benchmark readers.
        metrics.frame_capture_bmp_write_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bmp_write_started).count();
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

void Dx12Renderer::prepare_input_frame() {
    if (!initialized_ || extent_.width == 0 || extent_.height == 0) return;
    const auto started = std::chrono::steady_clock::now();
    wait_for_frame(frame_index_);
    pending_input_frame_wait_ms_ = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started).count();
}

void Dx12Renderer::set_junction_signal_time_seconds(double visual_seconds) noexcept {
    if (!std::isfinite(visual_seconds)) visual_seconds = 0.0;
    auto phase = std::fmod(visual_seconds, junction_signal_cycle_seconds);
    if (phase < 0.0) phase += junction_signal_cycle_seconds;
    junction_signal_time_seconds_ = static_cast<float>(phase);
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
    frame_metrics_.input_frame_wait_ms = std::exchange(pending_input_frame_wait_ms_, 0.0);
    frame_metrics_.wait_for_frame_ms = frame_metrics_.input_frame_wait_ms +
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_started).count();
    const auto resource_pool_reclaim_started = std::chrono::steady_clock::now();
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
    frame_metrics_.resource_pool_reclaim_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - resource_pool_reclaim_started).count();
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
            retire_default_buffer(vertices);
            retire_default_buffer(indices);
            retire_default_buffer(traffic);
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_preview_.vertices.data()),
                pending_preview_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_preview_.indices.data()),
                pending_preview_.indices.size() * sizeof(std::uint32_t));
            const auto traffic_values=authored_surface_tags(pending_preview_);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) {
                replace_default_buffer(vertices,align_up(std::max<std::size_t>(4096U,vertex_bytes.size_bytes()),4096U));
            }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) {
                replace_default_buffer(indices,align_up(std::max<std::size_t>(4096U,index_bytes.size_bytes()),4096U));
            }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) {
                replace_default_buffer(traffic,align_up(std::max<std::size_t>(4096U,traffic_bytes.size_bytes()),4096U));
            }
            queue_default_upload(*vertices,vertex_bytes);
            queue_default_upload(*indices,index_bytes);
            queue_default_upload(*traffic,traffic_bytes);
        }
        preview_buffer_revisions_[frame_index_] = preview_revision_;
    }
    if (fire_buffer_revisions_[frame_index_] != fire_revision_) {
        auto& vertices = fire_vertex_buffers_[frame_index_];
        auto& indices = fire_index_buffers_[frame_index_];
        auto& traffic = fire_traffic_buffers_[frame_index_];
        if (pending_fire_.vertices.empty() || pending_fire_.indices.empty()) {
            retire_default_buffer(vertices);
            retire_default_buffer(indices);
            retire_default_buffer(traffic);
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_fire_.vertices.data()),
                pending_fire_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_fire_.indices.data()),
                pending_fire_.indices.size() * sizeof(std::uint32_t));
            const std::vector<std::uint8_t> traffic_values(pending_fire_.vertices.size(), 254U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) {
                replace_default_buffer(vertices,align_up(std::max<std::size_t>(4096U,vertex_bytes.size_bytes()),4096U));
            }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) {
                replace_default_buffer(indices,align_up(std::max<std::size_t>(4096U,index_bytes.size_bytes()),4096U));
            }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) {
                replace_default_buffer(traffic,align_up(std::max<std::size_t>(4096U,traffic_bytes.size_bytes()),4096U));
            }
            queue_default_upload(*vertices,vertex_bytes);
            queue_default_upload(*indices,index_bytes);
            queue_default_upload(*traffic,traffic_bytes);
        }
        fire_buffer_revisions_[frame_index_] = fire_revision_;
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
    if (disaster_water_buffer_revisions_[frame_index_] != disaster_water_revision_) {
        auto& vertices = disaster_water_vertex_buffers_[frame_index_];
        auto& indices = disaster_water_index_buffers_[frame_index_];
        auto& traffic = disaster_water_traffic_buffers_[frame_index_];
        if (pending_disaster_water_.vertices.empty() ||
            pending_disaster_water_.indices.empty()) {
            vertices.reset(); indices.reset(); traffic.reset();
        } else {
            const auto vertex_bytes = std::as_bytes(std::span(pending_disaster_water_.vertices));
            const auto index_bytes = std::as_bytes(std::span(pending_disaster_water_.indices));
            const std::vector<std::uint8_t> traffic_values(
                pending_disaster_water_.vertices.size(), 20U);
            const auto traffic_bytes = std::as_bytes(std::span(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes())
                vertices.reset(static_cast<Dx12Buffer*>(create_buffer({
                    align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true}).release()));
            if (!indices || indices->size_bytes() < index_bytes.size_bytes())
                indices.reset(static_cast<Dx12Buffer*>(create_buffer({
                    align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true}).release()));
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes())
                traffic.reset(static_cast<Dx12Buffer*>(create_buffer({
                    align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes()), 4096U), true}).release()));
            vertices->update(vertex_bytes);
            indices->update(index_bytes);
            traffic->update(traffic_bytes);
        }
        disaster_water_buffer_revisions_[frame_index_] = disaster_water_revision_;
    }
    if (rail_buffer_revisions_[frame_index_] != rail_revision_) {
        const auto rail_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_upload_performed = true;
        frame_metrics_.rail_upload_revision = rail_revision_;
        auto& vertices = rail_vertex_buffers_[frame_index_];
        auto& indices = rail_index_buffers_[frame_index_];
        auto& glass_indices = rail_glass_index_buffers_[frame_index_];
        auto& traffic = rail_traffic_buffers_[frame_index_];
        if (pending_rail_.vertices.empty() || pending_rail_.indices.empty()) {
            vertices.reset(); indices.reset(); traffic.reset(); glass_indices.reset();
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
            const auto glass_bytes=std::as_bytes(std::span<const std::uint32_t>(rail_glass_indices_));
            if(glass_bytes.empty())glass_indices.reset();
            else {
                if(!glass_indices || glass_indices->size_bytes()<glass_bytes.size_bytes())
                    glass_indices.reset(static_cast<Dx12Buffer*>(create_buffer({
                        align_up(std::max<std::size_t>(4096U,glass_bytes.size_bytes()),4096U),true}).release()));
                glass_indices->update(glass_bytes);
            }
            frame_metrics_.rail_upload_vertices = pending_rail_.vertices.size();
            frame_metrics_.rail_upload_indices = pending_rail_.indices.size();
            frame_metrics_.rail_upload_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() +
                traffic_bytes.size_bytes()+glass_bytes.size_bytes();
        }
        rail_buffer_revisions_[frame_index_] = rail_revision_;
        frame_metrics_.rail_upload_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - rail_upload_started).count();
        if (!initial_rail_upload_timing_logged_ && !pending_rail_.vertices.empty() &&
            !pending_rail_.indices.empty()) {
            initial_rail_upload_timing_logged_ = true;
            core::log_format(core::LogLevel::Info,
                "initial rail render upload: vertices={} indices={} bytes={} upload={:.3f}ms",
                frame_metrics_.rail_upload_vertices, frame_metrics_.rail_upload_indices,
                frame_metrics_.rail_upload_bytes, frame_metrics_.rail_upload_ms);
        }
    }
    std::array<PendingDefaultCopy, 6> dynamic_actor_copies{};
    std::size_t dynamic_actor_copy_count = 0U;
    const auto upload_dynamic_overlay = [&](const RoadRenderMesh& mesh, std::uint64_t revision,
        std::uint64_t& uploaded, auto& vertices, auto& indices, auto& traffic,
        auto& vertex_staging, auto& index_staging, auto& traffic_staging) {
        if (uploaded == revision) return;
        const auto rail_train_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_train_upload_performed = true;
        frame_metrics_.rail_train_upload_revision = revision;
        // An empty overlay is suppressed by the draw path below. Keep the
        // three device-local buffers alive in that case so a temporarily hidden
        // train can resume without re-creating GPU resources.
        if (!mesh.vertices.empty() && !mesh.indices.empty()) {
            const auto vertex_bytes = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(mesh.vertices.data()),
                mesh.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(mesh.indices.data()),
                mesh.indices.size() * sizeof(std::uint32_t));
            std::span<const std::uint8_t> traffic_values = mesh.structural_values;
            std::vector<std::uint8_t> fallback_traffic_values;
            if (traffic_values.size() != mesh.vertices.size()) {
                fallback_traffic_values = mesh.structural_values;
                fallback_traffic_values.resize(mesh.vertices.size(),
                    rail_track_visual_code);
                traffic_values = fallback_traffic_values;
            }
            const auto traffic_bytes = std::as_bytes(traffic_values);
            const auto create_dynamic_buffer = [&](std::unique_ptr<Dx12Buffer>& buffer,
                std::size_t size) {
                // A changing vehicle mix varies the mesh by a few vertices.
                // Reserve headroom so each slightly larger pose does not
                // allocate another >100 MiB destination and staging pair.
                // Each frame slot also retains a staging copy. Bound slack
                // in both copies when a shallow camera sees many actors.
                constexpr std::size_t maximum_headroom = 16U * 1024U * 1024U;
                replace_default_buffer(buffer,
                    align_up(std::max<std::size_t>(4096U,
                        size + std::min(size / 4U, maximum_headroom)), 4096U));
                ++frame_metrics_.rail_train_upload_resource_creations;
            };
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes())
                create_dynamic_buffer(vertices, vertex_bytes.size_bytes());
            if (!indices || indices->size_bytes() < index_bytes.size_bytes())
                create_dynamic_buffer(indices, index_bytes.size_bytes());
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes())
                create_dynamic_buffer(traffic, traffic_bytes.size_bytes());
            // Detailed actors are millions of vertices, not the former tiny
            // train overlay. Reading UPLOAD memory in every shadow/colour pass
            // saturated the host link once actor publication was repaired.
            // Copy only new revisions; render from DEFAULT/VRAM thereafter.
            // wait_for_frame above protects staging and destinations. Keep
            // staging outside the small shared pool; actors exceed its budget.
            const auto stage_actor_buffer = [&](Dx12Buffer& destination,
                std::unique_ptr<Dx12Buffer>& staging, std::span<const std::byte> bytes) {
                if (!staging || staging->size_bytes() < bytes.size_bytes()) {
                    const auto category = resource_category_;
                    resource_category_ = ResourceCategory::Staging;
                    auto created = create_buffer({destination.size_bytes(), true});
                    resource_category_ = category;
                    staging.reset(static_cast<Dx12Buffer*>(created.release()));
                    ++frame_metrics_.rail_train_upload_resource_creations;
                }
                staging->update(bytes);
                destination.mark_updated();
                dynamic_actor_copies[dynamic_actor_copy_count++] = {
                    destination.native_resource(), staging->native_resource(),
                    static_cast<UINT64>(bytes.size_bytes()), 0U, destination.size_bytes()};
            };
            stage_actor_buffer(*vertices, vertex_staging, vertex_bytes);
            stage_actor_buffer(*indices, index_staging, index_bytes);
            stage_actor_buffer(*traffic, traffic_staging, traffic_bytes);
            frame_metrics_.rail_train_upload_vertices += mesh.vertices.size();
            frame_metrics_.rail_train_upload_indices += mesh.indices.size();
            frame_metrics_.rail_train_upload_bytes += vertex_bytes.size_bytes() +
                index_bytes.size_bytes() + traffic_bytes.size_bytes();
            frame_metrics_.rail_train_upload_capacity_bytes +=
                static_cast<std::size_t>(vertices->size_bytes()) +
                static_cast<std::size_t>(indices->size_bytes()) +
                static_cast<std::size_t>(traffic->size_bytes());
        }
        uploaded = revision;
        frame_metrics_.rail_train_upload_ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - rail_train_upload_started).count();
    };
    upload_dynamic_overlay(pending_rail_train_, rail_train_revision_, rail_train_buffer_revisions_[frame_index_],
        rail_train_vertex_buffers_[frame_index_], rail_train_index_buffers_[frame_index_], rail_train_traffic_buffers_[frame_index_],
        rail_train_vertex_staging_[frame_index_], rail_train_index_staging_[frame_index_], rail_train_traffic_staging_[frame_index_]);
    if (road_actors_.uploaded[frame_index_] != road_actors_.revision) {
        if (road_actors_.interpolate && road_actors_.vertices[frame_index_] &&
            road_actors_.uploaded[frame_index_] == road_actors_.interpolation_from_revision)
            std::swap(road_actors_.previous_vertices[frame_index_], road_actors_.vertices[frame_index_]);
        else road_actors_.previous_vertices[frame_index_].reset();
    }
    upload_dynamic_overlay(road_actors_.pending, road_actors_.revision, road_actors_.uploaded[frame_index_],
        road_actors_.vertices[frame_index_], road_actors_.indices[frame_index_], road_actors_.traffic[frame_index_],
        road_actors_.vertex_staging[frame_index_], road_actors_.index_staging[frame_index_], road_actors_.traffic_staging[frame_index_]);
    const auto actor_template_upload_started = std::chrono::steady_clock::now();
    // Pack the complete newly discovered batch in one immutable allocation.
    // Existing batches remain resident through their shared template ownership,
    // so discovering a new LOD never rewrites memory used by an in-flight frame.
    std::size_t actor_geometry_bytes = 0U;
    const auto append_geometry_slice = [&](std::size_t count, std::size_t stride) {
        constexpr auto maximum = std::numeric_limits<UINT>::max();
        if (count > maximum / stride)
            throw std::runtime_error("compact actor geometry slice exceeds DX12 view size");
        // R32 indices and every vertex attribute need four-byte alignment;
        // the one-byte traffic stream may end on an arbitrary byte boundary.
        const auto offset = align_up(actor_geometry_bytes, 4U);
        const auto bytes = count * stride;
        if (offset > maximum || bytes > maximum - offset)
            throw std::runtime_error("compact actor geometry batch exceeds DX12 view size");
        actor_geometry_bytes = offset + bytes;
        return offset;
    };
    for (auto& actor_template : road_actor_instance_templates_) {
        const auto& geometry = actor_template.geometry;
        if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
            actor_template.packed_geometry) continue;
        actor_template.vertex_offset = append_geometry_slice(geometry->vertices.size(), sizeof(RoadRenderVertex));
        actor_template.index_offset = append_geometry_slice(geometry->indices.size(), sizeof(std::uint32_t));
        actor_template.traffic_offset = append_geometry_slice(geometry->vertices.size(), sizeof(std::uint8_t));
    }
    if (actor_geometry_bytes != 0U) {
        if (actor_geometry_bytes > std::numeric_limits<UINT>::max())
            throw std::runtime_error("compact actor geometry batch exceeds DX12 view size");
        std::vector<std::byte> packed(actor_geometry_bytes);
        for (auto& actor_template : road_actor_instance_templates_) {
            const auto& geometry = actor_template.geometry;
            if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
                actor_template.packed_geometry) continue;
            std::memcpy(packed.data() + actor_template.vertex_offset, geometry->vertices.data(),
                geometry->vertices.size() * sizeof(RoadRenderVertex));
            std::memcpy(packed.data() + actor_template.index_offset, geometry->indices.data(),
                geometry->indices.size() * sizeof(std::uint32_t));
            auto* traffic = packed.data() + actor_template.traffic_offset;
            std::memset(traffic, rail_track_visual_code, geometry->vertices.size());
            if (!geometry->structural_values.empty())
                std::memcpy(traffic, geometry->structural_values.data(),
                    std::min(geometry->vertices.size(), geometry->structural_values.size()));
        }
        auto created = create_buffer({align_up(actor_geometry_bytes, 256U), true});
        auto batch = std::shared_ptr<Dx12Buffer>(static_cast<Dx12Buffer*>(created.release()));
        batch->update(packed);
        ++frame_metrics_.compact_actor_geometry_resources;
        frame_metrics_.compact_actor_geometry_bytes += static_cast<std::size_t>(batch->size_bytes());
        for (auto& actor_template : road_actor_instance_templates_) {
            const auto& geometry = actor_template.geometry;
            if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
                actor_template.packed_geometry) continue;
            actor_template.packed_geometry = batch;
            actor_template.vertex_count = static_cast<std::uint32_t>(geometry->vertices.size());
            actor_template.index_count = static_cast<std::uint32_t>(geometry->indices.size());
        }
    }
    frame_metrics_.actor_template_upload_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - actor_template_upload_started).count();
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
    for (std::size_t i = 0U; i < dynamic_actor_copy_count; ++i) {
        record_default_copy(dynamic_actor_copies[i], true, true);
    }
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
        solar_lighting.sky_color[2], 0.0F};
    const auto dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
    command_list_->ClearRenderTargetView(scene_rtv, clear_color, 0U, nullptr);
    command_list_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0F, 0, 0, nullptr);
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(extent_.width), static_cast<float>(extent_.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent_.width), static_cast<LONG>(extent_.height)};
    command_list_->RSSetViewports(1, &viewport);
    command_list_->RSSetScissorRects(1, &scissor);
    command_list_->SetGraphicsRootSignature(root_signature_.Get());
    command_list_->SetGraphicsRootShaderResourceView(5U,information_region_buffer_ ?
        information_region_buffer_->native_resource()->GetGPUVirtualAddress() : 0U);
    const auto bind_information=[&](std::uint32_t mode) {
        // Closing a view must suppress its retained palette immediately, even
        // if a deferred preview refresh has not retired the colour buffer yet.
        const std::array<std::uint32_t,2> values{
            information_region_valid_ && information_view_strength_ > 0.001F ? 1U : 0U,mode};
        command_list_->SetGraphicsRoot32BitConstants(6U,2U,values.data(),0U);
    };
    bind_information(0U); // Shadow passes never read display-only colour data.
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
    if (debris_buffer_revisions_[frame_index_] != debris_revision_) {
        if (!pending_debris_.indices.empty()) {
            const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, auto bytes) {
                if (!buffer || buffer->size_bytes() < bytes.size_bytes()) {
                    auto created = create_buffer({align_up(std::max<std::size_t>(4096, bytes.size_bytes()), 4096), true});
                    buffer.reset(static_cast<Dx12Buffer*>(created.release()));
                }
                buffer->update(bytes);
            };
            upload(debris_vertex_buffers_[frame_index_], std::as_bytes(std::span(pending_debris_.vertices)));
            upload(debris_index_buffers_[frame_index_], std::as_bytes(std::span(pending_debris_.indices)));
            pending_debris_.structural_values.resize(pending_debris_.vertices.size(), 254U);
            upload(debris_traffic_buffers_[frame_index_], std::as_bytes(std::span(pending_debris_.structural_values)));
        }
        debris_buffer_revisions_[frame_index_] = debris_revision_;
    }
    const auto draw_authored_tiles = [&](const auto& constants, bool shadows) {
        if (!authored_building_tiles_visible_) return;
        const MeshVisibilityFrustum frustum(constants, !shadows);
        for (const auto& [key, tile] : authored_building_tiles_) {
            if (!tile.published || !tile.count ||
                (authored_culling_ && !frustum.visible(tile.bounds))) continue;
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                tile.buffers[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                tile.buffers[2]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = tile.buffers[1]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(tile.count, 1U, 0U, 0, 0U);
            if (!shadows) {
                ++frame_metrics_.draw_calls;
                frame_metrics_.triangles += tile.count / 3U;
            }
        }
    };
    const auto draw_building_details = [&] {
        // Mid has its own flattened optional-detail tile. Keep the previous
        // complete Near/Mid tile visible while the new band uploads beside it;
        // stage_building_detail swaps only after all three buffers are ready.
        if (stable_visual_detail_band_ > VisualDetailBand::Mid) return;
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
    const auto bind_detail_textures = [&] {
        if (!building_texture_heap_) return;
        ID3D12DescriptorHeap* heaps[]{building_texture_heap_.Get()};
        command_list_->SetDescriptorHeaps(1U, heaps);
        command_list_->SetGraphicsRootDescriptorTable(1U,
            building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
        command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
    };
    const auto bind_road_textures = [&] {
        if (!road_texture_heap_) return;
        ID3D12DescriptorHeap* heaps[]{road_texture_heap_.Get()};
        command_list_->SetDescriptorHeaps(1U, heaps);
        command_list_->SetGraphicsRootDescriptorTable(1U,
            road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
        command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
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
    const auto draw_building_debris = [&] {
        if (pending_debris_.indices.empty() || !debris_vertex_buffers_[frame_index_]) return;
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            debris_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            debris_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = debris_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_debris_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += pending_debris_.indices.size()/3;
    };
    auto camera_constants = camera_root_constants(camera_, static_cast<double>(aspect));
    // Cull detailed meshes with their original bounded distance; only the
    // terrain backdrop needs the long, zoom-independent projection horizon.
    auto detail_camera_constants = camera_root_constants(camera_, static_cast<double>(aspect), true);
    if (visual_quality_ == 2U) {
        const auto jitter = temporal_jitter(capture_path && deterministic_capture_ ? 1U : rendered_frame_serial);
        const auto jitter_x = jitter[0] * 2.0F / static_cast<float>(extent_.width);
        const auto jitter_y = jitter[1] * 2.0F / static_cast<float>(extent_.height);
        for (std::size_t component = 0U; component < 4U; ++component) {
            camera_constants[component] += jitter_x * camera_constants[12U + component];
            camera_constants[4U + component] += jitter_y * camera_constants[12U + component];
        }
    }
    const float shake_radius = disaster_shake_[2];
    const float shake_strength = disaster_shake_[3];
    if (shake_radius > 0.0F && shake_strength > 0.0F &&
        std::isfinite(shake_radius) && std::isfinite(shake_strength)) {
        const float distance = static_cast<float>(std::hypot(
            camera_.center_x - disaster_shake_[0], camera_.center_y - disaster_shake_[1]));
        const float proximity = std::clamp(1.0F - distance / shake_radius, 0.0F, 1.0F);
        const float gain = std::min(2.0F, visual_tuning_.get(VisualTuningId::DisasterCameraShake));
        const float pixels = std::min(14.0F, shake_strength * proximity * gain * 7.0F);
        const float offset_x = pixels * std::sin(disaster_shake_[4] * 2.9F) * 2.0F /
            static_cast<float>(extent_.width);
        const float offset_y = pixels * std::sin(disaster_shake_[4] * 4.1F + 1.3F) * 2.0F /
            static_cast<float>(extent_.height);
        for (auto* constants : {&camera_constants, &detail_camera_constants}) {
            for (std::size_t component = 0; component < 4U; ++component) {
                (*constants)[component] += offset_x * (*constants)[12U + component];
                (*constants)[4U + component] += offset_y * (*constants)[12U + component];
            }
        }
    }
    camera_constants[19] = terrain_water_level_;
    command_list_->SetGraphicsRoot32BitConstants(0, 20, camera_constants.data(), 0);
    stable_metro_band_ = metro_zoom_band(camera_.world_height, static_cast<double>(aspect), stable_metro_band_);
    const auto zoom_band = stable_metro_band_;
    // A 35 cm feature is representative of facade trim and actor silhouette
    // detail. Project it at the focus depth so quality decisions track actual
    // viewport resolution without changing the six map coverage bands.
    const auto effective_tuning = effective_visual_tuning();
    const auto gpu_budget = gpu_budget_status();
    const float environment_post_budget = std::min(gpu_budget.post_scale,
        environment_post_scale(visual_quality_, cinematic_));
    stable_visual_detail_band_ = visual_detail_band_for_camera(extent_.height,
        camera_.distance, camera_.vertical_fov, camera_.world_height,
        camera_.projection == CameraProjection::Perspective,
        stable_visual_detail_band_, effective_tuning);
    const auto ground_footprint = metro_camera_ground_footprint(
        camera_, extent_.width, extent_.height, camera_.target_height);
    const bool overview_covers_view = metro_overview_.overlay_vertices &&
        metro_overview_.overlay_indices && metro_overview_covers_footprint(metro_overview_.bounds, ground_footprint);
    const bool draw_overview = metro_draw_overview(zoom_band);
    const bool landscape_ready = metro_overview_.terrain_vertices &&
        metro_overview_covers_footprint(metro_overview_.bounds, ground_footprint);
    // Edited resident pages own constructed road cuts in every detailed band.
    // Japan's broad DEM overview cannot replace these at Block: its uncut
    // hills would cover the road while leaving tall roadside poles visible.
    const bool draw_detailed_terrain =
        metro_draw_detailed_terrain(zoom_band) || !landscape_ready;
    // Draw the inexpensive unedited resident neighbours as well. Restricting
    // ownership to edited tiles creates a rectangular height discontinuity
    // against Japan's independently decimated overview. Unedited pages retain
    // their requested coarse render step; only earthworks use source precision.
    const bool draw_detailed_water = metro_draw_detailed_water(zoom_band) || !landscape_ready;
    const bool adaptive_ground_ready = metro_bounds_valid(metro_ground_fallback_.detail_ready_bounds) &&
        metro_ground_fallback_.terrain_vertices && metro_ground_fallback_.terrain_indices &&
        metro_ground_fallback_.terrain_visual;
    const bool draw_local_roads = metro_draw_local_roads(zoom_band) || !overview_covers_view;
    const bool draw_buildings = metro_draw_buildings(zoom_band, overview_covers_view);

    // Nested light-space cascades preserve metre-scale contact and district
    // silhouettes together. Receiver coverage selects/blends the three maps;
    // light-space texel snapping stabilizes each map independently.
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
    const float shadow_sun_y = shadow_solar_lighting.direction[1];
    // Separate dawn/dusk thresholds prevent a floating-point value near the
    // horizon from enabling and disabling the complete shadow pass on
    // adjacent frames. The sun still fades continuously through lighting.
    if (shadow_sun_active_) {
        if (solar_lighting.daylight < 0.08F) shadow_sun_active_ = false;
    } else if (solar_lighting.daylight > 0.16F) {
        shadow_sun_active_ = true;
    }
    const double shadow_maximum_height = (visual_quality_ == 0U ? 2400.0 : 12000.0) *
        visual_tuning_.get(VisualTuningId::ShadowDistance);
    const bool shadow_enabled = shadow_map_.Get() != nullptr && shadow_sun_active_ &&
        camera_.world_height <= shadow_maximum_height && (draw_local_roads || draw_buildings);
    const auto cascade_cameras = sun_shadow_cameras(camera_, shadow_solar_lighting.direction,
        shadow_map_size_, visual_tuning_.get(VisualTuningId::ShadowCascadeSpread));
    const UINT active_cascades = std::min<UINT>(visual_quality_ == 0U ? 2U :
        shadow_cascade_count_, gpu_budget.shadow_cascades);
    std::array<std::array<float,20>, shadow_cascade_count_> cascade_constants{};
    for (std::size_t i=0; i<cascade_constants.size(); ++i)
        cascade_constants[i] = camera_root_constants(cascade_cameras[i], 1.0);
    // Compact actors are culled as swept pose bounds, so interpolation cannot
    // pop at a frustum edge. Each shadow cascade gets its own stream instead
    // of replaying every city actor into all three maps.
    const auto compact_actor_update_started = std::chrono::steady_clock::now();
    std::array<MeshVisibilityFrustum,1U+shadow_cascade_count_> actor_frusta{
        MeshVisibilityFrustum(detail_camera_constants),
        MeshVisibilityFrustum(cascade_constants[0]),MeshVisibilityFrustum(cascade_constants[1]),
        MeshVisibilityFrustum(cascade_constants[2])};
    // Culling happens before the ordinary draw-metric reset below, so reset
    // its per-frame counters at the point where they begin accumulating.
    frame_metrics_.compact_actor_visible=0U;
    frame_metrics_.compact_actor_culled=0U;
    frame_metrics_.compact_actor_shadow_visible={};
    auto& visible = road_actor_instance_scratch_;
    visible.clear();
    std::size_t actor_population = 0U;
    constexpr std::size_t maximum_actor_population = std::numeric_limits<UINT>::max() /
        (sizeof(GpuRoadActorInstance) * (1U + shadow_cascade_count_));
    for (const auto& actor_template : road_actor_instance_templates_) {
        if (actor_template.pending_instances.size() > maximum_actor_population - actor_population)
            throw std::runtime_error("compact actor population exceeds DX12 view size");
        actor_population += actor_template.pending_instances.size();
    }
    const auto scratch_capacity = actor_population * actor_frusta.size();
    if (visible.capacity() < scratch_capacity) visible.reserve(std::bit_ceil(scratch_capacity));
    for(std::size_t template_key=0U;template_key<road_actor_instance_templates_.size();
        ++template_key) {
        auto& actor_template=road_actor_instance_templates_[template_key];
        const float radius=actor_template.bounds_radius;
        const bool authored_crowd_shadow =
            template_key <= road_actor_authored_pedestrian_base;
        for(std::size_t pass=0U;pass<actor_frusta.size();++pass) {
            const auto first = visible.size();
            actor_template.instance_offsets[frame_index_][pass] = first * sizeof(GpuRoadActorInstance);
            // The authored crowd uses its near mesh only as a shadow caster.
            // Mid/far silhouettes still render in colour but do not allocate
            // shadow streams or repeat their vertex work in every cascade.
            if (pass == 0U || (shadow_enabled && pass <= active_cascades &&
                stable_visual_detail_band_ <= VisualDetailBand::Near &&
                authored_crowd_shadow)) {
                for(const auto& instance:actor_template.pending_instances) {
                    MeshVisibilityRange bounds{};
                    for(std::size_t axis=0U;axis<3U;++axis) {
                        bounds.minimum[axis]=std::min(instance.position[axis],
                            instance.previous_position[axis])-radius;
                        bounds.maximum[axis]=std::max(instance.position[axis],
                            instance.previous_position[axis])+radius;
                    }
                    if(actor_frusta[pass].visible(bounds)) visible.push_back(instance);
                }
            }
            const auto count = visible.size() - first;
            actor_template.visible_counts[frame_index_][pass] = static_cast<std::uint32_t>(count);
            if(pass==0U) {
                frame_metrics_.compact_actor_visible+=count;
                frame_metrics_.compact_actor_culled+=actor_template.pending_instances.size()-count;
            } else frame_metrics_.compact_actor_shadow_visible[pass-1U]+=count;
        }
    }
    if (!visible.empty()) {
        const auto bytes = std::as_bytes(std::span(visible));
        if (bytes.size_bytes() > std::numeric_limits<UINT>::max())
            throw std::runtime_error("compact actor instance arena exceeds DX12 view size");
        auto& arena = road_actor_instance_arenas_[frame_index_];
        if (!arena || arena->size_bytes() < bytes.size_bytes()) {
            const auto capacity = std::bit_ceil(std::max<std::size_t>(bytes.size_bytes(), 4096U));
            auto created = create_buffer({capacity, true});
            arena.reset(static_cast<Dx12Buffer*>(created.release()));
        }
        arena->update(bytes);
    }
    frame_metrics_.compact_actor_instance_resources = 0U;
    frame_metrics_.compact_actor_instance_capacity_bytes = 0U;
    for (const auto& arena : road_actor_instance_arenas_) {
        if (!arena) continue;
        ++frame_metrics_.compact_actor_instance_resources;
        frame_metrics_.compact_actor_instance_capacity_bytes += static_cast<std::size_t>(arena->size_bytes());
    }
    frame_metrics_.compact_actor_update_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - compact_actor_update_started).count();
    // Dependency collection uses the union (outer map); drawing below uses
    // each map's own frustum. Offscreen casters must not be camera-culled.
    auto light_camera = cascade_cameras[active_cascades-1];
    auto light_camera_constants = cascade_constants[active_cascades-1];
    auto shadow_span = light_camera.world_height;
    std::array<float, 116U> light_constants{};
    std::copy_n(cascade_constants[0].begin(), 18U, light_constants.begin());
    for (std::size_t i=1; i<cascade_constants.size(); ++i) {
        std::copy_n(cascade_constants[i].begin(),16U,light_constants.begin()+32U+(i-1)*16U);
        light_constants[64U+(i-1)*2U]=cascade_constants[i][16];
        light_constants[65U+(i-1)*2U]=cascade_constants[i][17];
    }
    for (std::size_t i=0; i<cascade_cameras.size(); ++i)
        light_constants[68U+i]=static_cast<float>(cascade_cameras[i].world_height);
    light_constants[71]=static_cast<float>(active_cascades);
    light_constants[18] = shadow_enabled ? 1.0F : 0.0F;
    // Keep blue-sky fill legible under trees and low-angle terrain occlusion.
    // PCF softness remains independent of this direct-light strength.
    light_constants[19] = std::min(0.98F, (visual_quality_ == 0U ? 0.56F :
        visual_quality_ == 2U ?
        0.84F + (cinematic_ ? 0.04F * solar_lighting.daylight : 0.0F) : 0.70F) *
        visual_tuning_.get(VisualTuningId::ShadowStrength));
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
        information_view_strength_, weather_, cinematic_ && information_view_strength_ < 0.001F);
    light_constants[72] = visual_tuning_.get(VisualTuningId::MaterialRoughness);
    light_constants[73] = effective_tuning.get(VisualTuningId::MaterialBump);
    light_constants[74] = visual_tuning_.get(VisualTuningId::ShadowBias);
    light_constants[75] = static_cast<float>(static_cast<unsigned char>(stable_visual_detail_band_));
    light_constants[76] = effective_tuning.get(VisualTuningId::DecalFadeDistance);
    light_constants[77] = effective_tuning.get(VisualTuningId::DecalStrength);
    light_constants[78] = vegetation_lod_scale_for_camera(camera_, extent_.height,
        effective_tuning);
    light_constants[79] = visual_tuning_.get(VisualTuningId::TerrainMacroColor);
    light_constants[80] = disaster_shake_[0];
    light_constants[81] = disaster_shake_[1];
    light_constants[82] = std::max(0.0F, disaster_shake_[2]);
    light_constants[83] = std::max(0.0F, disaster_shake_[3]);
    light_constants[84] = disaster_shake_[4];
    light_constants[85] = visual_tuning_.get(VisualTuningId::DisasterBuildingSway);
    light_constants[86] = visual_tuning_.get(VisualTuningId::TerrainRelief);
    light_constants[87] = visual_tuning_.get(VisualTuningId::NightWindowStrength);
    light_constants[88] = visual_tuning_.get(VisualTuningId::WaterWaveDetail);
    light_constants[89] = visual_tuning_.get(VisualTuningId::SmallPropFadeDistance) *
        gpu_budget.detail_scale;
    light_constants[90] = junction_signal_time_seconds_;
    light_constants[91] = water_animation_time_;
    light_constants[92] = visual_tuning_.get(VisualTuningId::NightResidentialDensity);
    light_constants[93] = visual_tuning_.get(VisualTuningId::NightCommercialDensity);
    light_constants[94] = visual_tuning_.get(VisualTuningId::NightIndustrialDensity);
    light_constants[95] = visual_tuning_.get(VisualTuningId::NightOfficeDensity);
    light_constants[96] = visual_tuning_.get(VisualTuningId::NightMixedDensity);
    light_constants[97] = visual_tuning_.get(VisualTuningId::NightNearDensity);
    light_constants[98] = visual_tuning_.get(VisualTuningId::NightFarDensity);
    light_constants[99] = visual_tuning_.get(VisualTuningId::NightAmbient);
    light_constants[100] = disaster_wave_[0];
    light_constants[101] = disaster_wave_[1];
    light_constants[102] = std::max(0.0F, disaster_wave_[2]);
    light_constants[103] = std::max(0.1F, disaster_wave_[3]);
    light_constants[104] = std::max(0.0F, disaster_wave_[4]) *
        visual_tuning_.get(VisualTuningId::TsunamiWaveHeight);
    light_constants[105] = disaster_wave_[5];
    light_constants[106] = disaster_explosion_[0];
    light_constants[107] = disaster_explosion_[1];
    light_constants[108] = std::max(0.1F, disaster_explosion_[2]);
    light_constants[109] = std::max(0.0F, disaster_explosion_[3]) *
        visual_tuning_.get(VisualTuningId::ExplosionFlash);
    light_constants[110] = disaster_explosion_[4];
    light_constants[112] = visual_tuning_.get(VisualTuningId::VegetationColorVariation);
    light_constants[113] = visual_tuning_.get(VisualTuningId::VegetationFarBlend);
    // Reuse reserved CBV lanes; the scene root signature remains 64 DWORDs.
    light_constants[114] = environment_post_budget >= .90F ? 3.0F :
        environment_post_budget >= .70F ? 2.0F : environment_post_budget >= .50F ? 1.0F : 0.0F;
    light_constants[115] = visual_tuning_.get(VisualTuningId::CloudCoverage);
    auto& light_buffer = light_constant_buffers_[frame_index_];
    if (!light_buffer) light_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{512U, true}, std::span<const std::byte>{});
    light_buffer->update(std::as_bytes(std::span(light_constants)));
    command_list_->SetGraphicsRootConstantBufferView(4U,
        light_buffer->native_resource()->GetGPUVirtualAddress());

    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 4U);
    finish_cpu_phase(0);
    // Use the same light-space footprint for dependencies and drawing. Changes
    // outside it cannot affect this shadow map; view-camera culling is NOT valid
    // here because off-screen objects can still cast visible shadows.
    const auto shadow_bounds_visible_for = [&](const RoadRenderBounds& bounds,
        const RoadCamera& cascade_camera, double cascade_span) {
        // Long morning/evening shadows can enter from well outside the ground
        // footprint. Light-frustum culling below is authoritative for meshes.
        const auto half = cascade_span / std::max(.07F, shadow_sun_y);
        return bounds.maximum_x >= cascade_camera.center_x - half &&
            bounds.minimum_x <= cascade_camera.center_x + half &&
            bounds.maximum_y >= cascade_camera.center_y - half &&
            bounds.minimum_y <= cascade_camera.center_y + half;
    };
    const auto shadow_bounds_visible = [&](const RoadRenderBounds& bounds) {
        return shadow_bounds_visible_for(bounds, light_camera, shadow_span);
    };
    // Exact dependency snapshot: resource versions include in-place writes and
    // pool reuse; no hash collision or tolerated camera/light drift is involved.
    std::array<bool,shadow_cascade_count_> render_shadow_cascade{};
    if (shadow_enabled) {
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
        auto& shadow_key=shadow_key_scratch_[cascade];
        shadow_key.clear();
        const auto buffer = [&](const auto& value) {
            shadow_key.push_back(value ? value->revision() : 0);
        };
        const auto bounds = [&](const RoadRenderBounds& value) {
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.minimum_x));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.minimum_y));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.maximum_x));
            shadow_key.push_back(std::bit_cast<std::uint64_t>(value.maximum_y));
        };
        // Grocery is the only authored operational store currently registered.
        // Its three daily transitions refresh depth, not the immutable mesh.
        // Do not include the unused overnight example schedule in this key.
        shadow_key.push_back(retail_shadow_signature(light_constants[27]*24.0F,5U));
        shadow_key.push_back(active_cascades);
        shadow_key.push_back(visual_quality_);
        // Alpha-tested foliage depth depends on the resident texture arrays,
        // not only on its vertex and instance buffers.  Rebuilding either
        // array must invalidate cached static depth even when slice ids and
        // caster geometry happen to be unchanged.
        shadow_key.push_back(building_texture_slices_);
        shadow_key.push_back(building_texture_bytes_);
        shadow_key.push_back(reinterpret_cast<std::uintptr_t>(building_texture_array_.Get()));
        shadow_key.push_back(road_texture_slices_);
        shadow_key.push_back(road_texture_bytes_);
        shadow_key.push_back(reinterpret_cast<std::uintptr_t>(road_texture_array_.Get()));
        for(float value:cascade_constants[cascade])
            shadow_key.push_back(std::bit_cast<std::uint32_t>(value));
        shadow_key.push_back(props_revision_);
        shadow_key.push_back(debris_revision_);
        shadow_key.insert(shadow_key.end(), {draw_detailed_terrain,draw_local_roads,
            draw_buildings,authored_culling_});
        const auto cascade_visible=[&](const RoadRenderBounds& value) {
            return shadow_bounds_visible_for(value,cascade_cameras[cascade],
                cascade_cameras[cascade].world_height);
        };
        const auto terrain_count_offset = shadow_key.size();
        shadow_key.push_back(0);
        if (adaptive_ground_ready) {
            ++shadow_key[terrain_count_offset];
            buffer(metro_ground_fallback_.terrain_vertices);
            buffer(metro_ground_fallback_.terrain_indices);
            shadow_key.push_back(metro_ground_fallback_.content_hash);
            shadow_key.push_back(metro_ground_fallback_.detail_pages_unrestricted);
            bounds(metro_ground_fallback_.detail_ready_bounds);
            // The coverage layout is global: even an off-cascade page can
            // change its origin, cell size, or fail-closed size limit.
            if (draw_detailed_terrain) {
                const auto coverage_count_offset = shadow_key.size();
                shadow_key.push_back(0);
                for (const auto& [id, page] : terrain_pages_) {
                    (void)id;
                    if (!page.vertices || !page.indices || !page.visual_values ||
                        page.index_count == 0U) continue;
                    ++shadow_key[coverage_count_offset];
                    bounds(page.bounds);
                }
            }
        }
        if (draw_detailed_terrain && terrain_shadow_pipeline_state_)
        for (const auto& [id,page] : terrain_pages_) {
            if (!cascade_visible(page.bounds) || !page.vertices || !page.indices ||
                !page.visual_values || page.index_count == 0U) continue;
            ++shadow_key[terrain_count_offset];
            buffer(page.vertices); buffer(page.indices); buffer(page.visual_values);
            shadow_key.push_back(page.index_count); bounds(page.bounds);
        }
        const bool overview_rocks_shadow_ready = zoom_band <= MetroZoomBand::Block &&
            opaque_overlay_shadow_pipeline_state_ && metro_overview_.overlay_vertices &&
            metro_overview_.overlay_indices && metro_overview_.overlay_traffic &&
            metro_overview_.rock_index_count > 0U &&
            metro_overview_.rock_index_first <= metro_overview_.overlay_index_count &&
            metro_overview_.rock_index_count <= metro_overview_.overlay_index_count -
                metro_overview_.rock_index_first;
        shadow_key.push_back(overview_rocks_shadow_ready);
        if (overview_rocks_shadow_ready) {
            buffer(metro_overview_.overlay_vertices);
            buffer(metro_overview_.overlay_indices);
            buffer(metro_overview_.overlay_traffic);
            shadow_key.push_back(metro_overview_.rock_index_first);
            shadow_key.push_back(metro_overview_.rock_index_count);
        }
        const auto road_count_offset = shadow_key.size();
        shadow_key.push_back(0);
        if (draw_local_roads && road_shadow_pipeline_state_)
        for (const auto& [id,page] : road_pages_) {
            const bool ready = page.packed ? packed_road_vertices_ && packed_road_indices_ &&
                packed_road_traffic_ : page.vertices && page.indices && page.traffic;
            if (!cascade_visible(page.bounds) || !ready || page.index_count == 0U) continue;
            ++shadow_key[road_count_offset];
            if (page.packed) {
                buffer(packed_road_vertices_); buffer(packed_road_indices_); buffer(packed_road_traffic_);
                shadow_key.push_back(page.packed_vertex_offset);
                shadow_key.push_back(page.packed_index_offset);
            } else { buffer(page.vertices); buffer(page.indices); buffer(page.traffic); }
            shadow_key.push_back(page.index_count); bounds(page.bounds);
        }
        // Static rail also carries stations and the semantic road-actor
        // specimens used by model-quality capture. Key the logical upload
        // revision instead of the rotating frame buffers so the shadow cache
        // remains reusable after every buffered copy has caught up.
        shadow_key.push_back(draw_local_roads ? rail_revision_ : 0U);
        shadow_key.push_back(draw_local_roads ? pending_rail_.indices.size() : 0U);
        if (zoom_band <= MetroZoomBand::Block) {
            buffer(riparian_vertex_buffer_); buffer(riparian_index_buffer_);
            buffer(riparian_traffic_buffer_); shadow_key.push_back(riparian_index_count_);
        }
        const bool has_shadow_foliage=std::any_of(foliage_shadow_instance_counts_.begin(),
            foliage_shadow_instance_counts_.end(),[](std::uint32_t count){return count!=0U;})||
            std::any_of(forest_mid_shadow_instance_counts_.begin(),
                forest_mid_shadow_instance_counts_.end(),
                [](std::uint32_t count){return count!=0U;});
        if (resident_vegetation_mode_) {
            shadow_key.push_back(vegetation_scene_revision_);
            // Readiness deduplicates Near/Mid source records. Geometry LOD
            // depends only on immutable instance scale and this cascade's
            // texel size: the scene revision and light matrices already key
            // both ownership and prototype changes, with no colour dither.
        }
        if (zoom_band <= MetroZoomBand::Block && foliage_instance_shadow_pipeline_state_ &&
            has_shadow_foliage) {
            // foliageDepthPS evaluates the complementary Near/Mid/Far dither from
            // b2 clipMinX/clipMinZ, which are the exact float view origin below.
            // The caster buffers may remain valid inside a quantized light cell,
            // but the cached shadow texture may not outlive a dither-origin change.
            shadow_key.push_back(std::bit_cast<std::uint32_t>(
                static_cast<float>(camera_.center_x)));
            shadow_key.push_back(std::bit_cast<std::uint32_t>(
                static_cast<float>(camera_.center_y)));
            for (std::size_t variant = 0U; variant < 4U; ++variant) {
                buffer(foliage_prototype_vertex_buffers_[variant]);
                buffer(foliage_prototype_index_buffers_[variant]);
                buffer(foliage_prototype_traffic_buffers_[variant]);
                buffer(foliage_shadow_instance_buffers_[variant]);
                shadow_key.push_back(foliage_prototype_index_counts_[variant]);
                shadow_key.push_back(foliage_shadow_instance_counts_[variant]);
                buffer(forest_mid_shadow_instance_buffers_[variant]);
                shadow_key.push_back(forest_lod_index_counts_[0U][variant]);
                shadow_key.push_back(forest_mid_shadow_instance_counts_[variant]);
            }
        }
        buffer(authored_building_vertex_buffer_); buffer(authored_building_index_buffer_);
        buffer(authored_building_traffic_buffer_); shadow_key.push_back(authored_building_index_count_);
        // The active detail band can hide or reveal a resident tile without
        // changing its upload revision. Cached shadows must follow that same
        // Near/Mid/Far decision as the colour pass.
        shadow_key.push_back(static_cast<std::uint64_t>(stable_visual_detail_band_));
        shadow_key.push_back(building_detail_revision_);
        shadow_key.push_back(authored_tile_revision_);
        // This exact monotonic revision advances on every authored mesh set,
        // including clear/repartition. No per-frame scan or hash is required.
        shadow_key.push_back(authored_visibility_revision_);
        buffer(building_vertex_buffer_); buffer(building_index_buffer_);
        shadow_key.push_back(instance_batches_.size());
        for (const auto& [key,batch] : instance_batches_) {
            if(!cascade_visible(batch.bounds)) continue;
            buffer(batch.instances); bounds(batch.bounds); shadow_key.push_back(batch.instance_count);
            const auto* prototype = find_building_mesh_prototype(building_mesh_prototypes_, key.prototype_id);
            const auto lod = std::min<std::size_t>(key.lod, 2U);
            shadow_key.push_back(prototype ? prototype->lods[lod].first_index : 0);
            shadow_key.push_back(prototype ? prototype->lods[lod].index_count : 0);
        }
        }
        render_shadow_cascade=update_shadow_cascade_cache_keys(shadow_cache_keys_,
            shadow_key_scratch_,active_cascades,shadow_cache_enabled_);
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            if(render_shadow_cascade[cascade]) ++authored_upload_metrics_.shadow_rendered;
            else ++authored_upload_metrics_.shadow_reused;
        }
    } else for(auto& key:shadow_cache_keys_)key.clear();
    const bool render_any_shadow=std::any_of(render_shadow_cascade.begin(),
        render_shadow_cascade.begin()+active_cascades,[](bool value){return value;});
    if (shadow_enabled && render_any_shadow) {
        std::vector<RoadRenderBounds> detail_shadow_bounds;
        const auto detail_shadow_ready = [&](const auto& page) {
            if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U)
                return false;
            const auto& ready = metro_ground_fallback_.detail_ready_bounds;
            return metro_ground_fallback_.detail_pages_unrestricted || !metro_bounds_valid(ready) ||
                (page.bounds.minimum_x >= ready.minimum_x && page.bounds.maximum_x <= ready.maximum_x &&
                 page.bounds.minimum_y >= ready.minimum_y && page.bounds.maximum_y <= ready.maximum_y);
        };
        if (adaptive_ground_ready && draw_detailed_terrain) {
            detail_shadow_bounds.reserve(terrain_pages_.size());
            for (const auto& [id,page] : terrain_pages_) {
                (void)id;
                if (detail_shadow_ready(page)) detail_shadow_bounds.push_back(page.bounds);
            }
        }
        const auto coverage = build_terrain_shadow_coverage(detail_shadow_bounds);
        // Unsupported/disconnected huge layouts keep the complete fallback
        // caster. Never clip ground without the matching detailed replacement.
        const bool exact_shadow_coverage = detail_shadow_bounds.empty() || coverage.size() > 8U;
        if (adaptive_ground_ready && draw_detailed_terrain) {
            const auto bytes = std::as_bytes(std::span(coverage));
            auto& coverage_buffer = terrain_shadow_coverage_buffers_[frame_index_];
            if (!coverage_buffer || coverage_buffer->size_bytes() < bytes.size_bytes())
                coverage_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
                    rhi::BufferDesc{align_up(bytes.size_bytes(),256U),true}, std::span<const std::byte>{});
            coverage_buffer->update(bytes);
            command_list_->SetGraphicsRootShaderResourceView(7U,
                coverage_buffer->native_resource()->GetGPUVirtualAddress());
        }
        D3D12_RESOURCE_BARRIER to_depth{};
        to_depth.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_depth.Transition.pResource = static_shadow_map_.Get();
        to_depth.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        to_depth.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        to_depth.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U, &to_depth);
        for (UINT cascade=0; cascade<active_cascades; ++cascade) {
        if(!render_shadow_cascade[cascade]) continue;
        light_camera=cascade_cameras[cascade];
        light_camera_constants=cascade_constants[cascade];
        shadow_span=light_camera.world_height;
        auto shadow_dsv = static_shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        shadow_dsv.ptr += cascade * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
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
        std::array<std::uint32_t, 10U> shadow_terrain_constants{};
        // b0 belongs to the light camera during this pass. Preserve the view
        // camera's exact XZ origin in b2 clipMinX/clipMinZ (DWORD 6/7) so the
        // foliage depth shader uses the same LOD fade as the colour pass.
        shadow_terrain_constants[6U] = std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_x));
        shadow_terrain_constants[7U] = std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_y));
        command_list_->SetGraphicsRoot32BitConstants(3U, 10U,
            shadow_terrain_constants.data(), 0U);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (draw_detailed_terrain && terrain_shadow_pipeline_state_) {
            command_list_->SetPipelineState(terrain_shadow_pipeline_state_.Get());
            if (adaptive_ground_ready) {
                // Only the uncovered geographic surface casts fallback shadows.
                // Otherwise its coarse facets can self-shadow the finer ground
                // as a long sawtooth along the resident-page boundary.
                command_list_->SetPipelineState(terrain_fallback_shadow_pipeline_state_.Get());
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    metro_ground_fallback_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                    metro_ground_fallback_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices = metro_ground_fallback_.terrain_indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(metro_ground_fallback_.water_index_begin, 1U, 0U, 0, 0U);
            }
            command_list_->SetPipelineState(terrain_shadow_pipeline_state_.Get());
            if (!adaptive_ground_ready || exact_shadow_coverage)
            for (const auto& [id, page] : terrain_pages_) {
                (void)id;
                if (!detail_shadow_ready(page) || !shadow_bounds_visible(page.bounds)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                    page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto index_view = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&index_view);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
            }
        }
        if (zoom_band <= MetroZoomBand::Block && opaque_overlay_shadow_pipeline_state_ &&
            metro_overview_.overlay_vertices && metro_overview_.overlay_indices &&
            metro_overview_.overlay_traffic && metro_overview_.rock_index_count > 0U &&
            metro_overview_.rock_index_first <= metro_overview_.overlay_index_count &&
            metro_overview_.rock_index_count <= metro_overview_.overlay_index_count -
                metro_overview_.rock_index_first) {
            command_list_->SetPipelineState(opaque_overlay_shadow_pipeline_state_.Get());
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                metro_overview_.overlay_vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                metro_overview_.overlay_traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = metro_overview_.overlay_indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(metro_overview_.rock_index_count,
                1U, metro_overview_.rock_index_first, 0, 0U);
        }
        if (draw_local_roads && road_shadow_pipeline_state_) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            for (const auto& [id, page] : road_pages_) {
                (void)id;
                const bool ready = page.packed ? packed_road_vertices_ && packed_road_indices_ &&
                    packed_road_traffic_ : page.vertices && page.indices && page.traffic;
                if (!ready || page.index_count == 0U || !shadow_bounds_visible(page.bounds)) continue;
                const auto views = road_page_vertex_views(page);
                const auto index_view = road_page_index_view(page);
                command_list_->IASetVertexBuffers(0U, 2U, views.data());
                command_list_->IASetIndexBuffer(&index_view);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
            }
            // The static rail color path uses these same RoadRenderVertex and
            // semantic-byte streams. Draw it with the shared depth shader so
            // stations, rails and opaque validation actors cast real sun
            // shadows; leaf alpha cutouts retain the shader's existing clip.
            if (rail_vertex_buffers_[frame_index_] && rail_index_buffers_[frame_index_] &&
                rail_traffic_buffers_[frame_index_] && !pending_rail_.indices.empty()) {
                const D3D12_VERTEX_BUFFER_VIEW rail_views[]{
                    rail_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    rail_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto rail_indices=rail_index_buffers_[frame_index_]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,2U,rail_views);
                command_list_->IASetIndexBuffer(&rail_indices);
                command_list_->DrawIndexedInstanced(
                    static_cast<UINT>(pending_rail_.indices.size()),1U,0U,0,0U);
            }
        }
        if (zoom_band <= MetroZoomBand::Block && road_shadow_pipeline_state_ &&
            riparian_vertex_buffer_ && riparian_index_buffer_ && riparian_traffic_buffer_ &&
            riparian_index_count_ > 0U) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                riparian_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
                riparian_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = riparian_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(riparian_index_count_, 1U, 0U, 0, 0U);
        }
        if (zoom_band <= MetroZoomBand::Block && foliage_instance_shadow_pipeline_state_) {
            command_list_->SetPipelineState(foliage_instance_shadow_pipeline_state_.Get());
            if (building_texture_heap_) {
                ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
                command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
                command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
            }
            for (std::size_t variant = 0U; variant < 4U; ++variant) {
                if (!foliage_shadow_instance_buffers_[variant] ||
                    foliage_shadow_instance_counts_[variant] == 0U ||
                    !foliage_prototype_vertex_buffers_[variant] ||
                    !foliage_prototype_index_buffers_[variant] ||
                    !foliage_prototype_traffic_buffers_[variant]) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    foliage_prototype_vertex_buffers_[variant]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    foliage_prototype_traffic_buffers_[variant]->vertex_buffer_view(sizeof(std::uint8_t)),
                    foliage_shadow_instance_buffers_[variant]->vertex_buffer_view(
                        sizeof(TerrainVegetationInstance))};
                const auto indices = foliage_prototype_index_buffers_[variant]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 3U, views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(foliage_prototype_index_counts_[variant],
                    foliage_shadow_instance_counts_[variant], 0U, 0, 0U);
            }
            for(std::size_t variant=0U;variant<4U;++variant) {
                if(!forest_mid_shadow_instance_buffers_[variant] ||
                    forest_mid_shadow_instance_counts_[variant]==0U ||
                    !forest_lod_vertex_buffers_[0U][variant] ||
                    !forest_lod_index_buffers_[0U][variant] ||
                    !forest_lod_traffic_buffers_[0U][variant]) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    forest_lod_vertex_buffers_[0U][variant]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    forest_lod_traffic_buffers_[0U][variant]->vertex_buffer_view(sizeof(std::uint8_t)),
                    forest_mid_shadow_instance_buffers_[variant]->vertex_buffer_view(sizeof(TerrainVegetationInstance))};
                const auto indices=forest_lod_index_buffers_[0U][variant]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,3U,views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(forest_lod_index_counts_[0U][variant],
                    forest_mid_shadow_instance_counts_[variant],0U,0,0U);
            }
            if (resident_vegetation_mode_)
                draw_resident_vegetation(vegetation_shadow_draws_[cascade],true);
            // Foliage uses manifest leaf/bark slices. Every following shared
            // basic-pipeline shadow draw expects the compact road array.
            if (road_texture_heap_) {
                ID3D12DescriptorHeap* descriptor_heaps[]{road_texture_heap_.Get()};
                command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
                command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
            }
        }
        // Authored city meshes use the same RoadRenderVertex contract as road
        // pages. Include them in the existing shadow map so their height and
        // mass read on surrounding parcels without a second shadow pipeline
        // or any change to the color-pass buffers.
        if (draw_buildings && road_shadow_pipeline_state_ &&
            (authored_building_index_count_ > 0U || authored_building_tiles_visible_)) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            // Authored foliage colour uses the manifest/building texture array.
            // Bind that same array for foliageDepthPS so leaf-card colour,
            // camera depth and sun-shadow coverage all clip against slice 55.
            if (building_texture_heap_) {
                ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
                command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
                command_list_->SetGraphicsRoot32BitConstant(2U,
                    building_texture_slices_, 0U);
            }
            if (authored_building_vertex_buffer_ && authored_building_index_buffer_ &&
                authored_building_traffic_buffer_ && authored_building_index_count_ > 0U) {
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
            draw_authored_tiles(light_camera_constants, true);
            // Subsequent road/detail shadow draws use road-array slice ids.
            // Restore both descriptor table and count; leaving the manifest
            // heap live would silently reinterpret their material indices.
            if (road_texture_heap_) {
                ID3D12DescriptorHeap* descriptor_heaps[]{road_texture_heap_.Get()};
                command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
                command_list_->SetGraphicsRoot32BitConstant(2U,
                    road_texture_slices_, 0U);
            }
        }
        if (draw_buildings) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            bind_detail_textures();
            draw_building_details();
            bind_road_textures();
            draw_placed_props();
            draw_building_debris();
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
        } // shadow cascade
        std::swap(to_depth.Transition.StateBefore, to_depth.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &to_depth);
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        command_list_->RSSetViewports(1U, &viewport);
        command_list_->RSSetScissorRects(1U, &scissor);
        command_list_->SetGraphicsRoot32BitConstants(0U, 20U, camera_constants.data(), 0U);
        command_list_->SetGraphicsRootConstantBufferView(4U,
            light_buffer->native_resource()->GetGPUVirtualAddress());
    }
    if (shadow_enabled) {
        // Preserve cached timeless depth exactly, then add the current dynamic
        // casters with the ordinary LESS comparison. This is mathematically
        // the same min-depth result as drawing both sets after one clear, but
        // avoids replaying the 80M city's static building mesh every frame.
        D3D12_RESOURCE_BARRIER live_to_copy{};
        live_to_copy.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        live_to_copy.Transition.pResource=shadow_map_.Get();
        live_to_copy.Transition.StateBefore=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        live_to_copy.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
        live_to_copy.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U,&live_to_copy);
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            D3D12_TEXTURE_COPY_LOCATION destination{},source{};
            destination.pResource=shadow_map_.Get();
            destination.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex=cascade;
            source.pResource=static_shadow_map_.Get();
            source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            source.SubresourceIndex=cascade;
            command_list_->CopyTextureRegion(&destination,0U,0U,0U,&source,nullptr);
        }
        live_to_copy.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
        live_to_copy.Transition.StateAfter=D3D12_RESOURCE_STATE_DEPTH_WRITE;
        command_list_->ResourceBarrier(1U,&live_to_copy);
        const D3D12_VIEWPORT shadow_viewport{0.0F,0.0F,
            static_cast<float>(shadow_map_size_),static_cast<float>(shadow_map_size_),0.0F,1.0F};
        const D3D12_RECT shadow_scissor{0,0,static_cast<LONG>(shadow_map_size_),
            static_cast<LONG>(shadow_map_size_)};
        command_list_->RSSetViewports(1U,&shadow_viewport);
        command_list_->RSSetScissorRects(1U,&shadow_scissor);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(road_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{road_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U,descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                road_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U,road_texture_slices_,0U);
        }
        std::array<std::uint32_t,10U> dynamic_shadow_terrain_constants{};
        dynamic_shadow_terrain_constants[6U]=std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_x));
        dynamic_shadow_terrain_constants[7U]=std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_y));
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            auto shadow_dsv=shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
            shadow_dsv.ptr+=cascade*device_->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            command_list_->OMSetRenderTargets(0U,nullptr,FALSE,&shadow_dsv);
            command_list_->SetGraphicsRoot32BitConstants(0U,20U,
                cascade_constants[cascade].data(),0U);
            // The overlay depth shaders share foliageDepthPS and their VS also
            // reads b2.  Bind it for every dynamic slice rather than inheriting
            // root constants from an optional static redraw earlier this frame.
            command_list_->SetGraphicsRoot32BitConstants(3U,10U,
                dynamic_shadow_terrain_constants.data(),0U);
            if(draw_local_roads&&opaque_overlay_shadow_pipeline_state_&&
                rail_train_vertex_buffers_[frame_index_]&&
                rail_train_index_buffers_[frame_index_]&&
                rail_train_traffic_buffers_[frame_index_]&&
                !pending_rail_train_.indices.empty()) {
                command_list_->SetPipelineState(opaque_overlay_shadow_pipeline_state_.Get());
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    rail_train_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    rail_train_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices=rail_train_index_buffers_[frame_index_]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,2U,views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(
                    static_cast<UINT>(pending_rail_train_.indices.size()),1U,0U,0,0U);
            }
            if(draw_local_roads&&opaque_overlay_shadow_pipeline_state_&&
                road_actors_.vertices[frame_index_]&&road_actors_.indices[frame_index_]&&
                road_actors_.traffic[frame_index_]&&!road_actors_.pending.indices.empty()) {
                auto* previous = road_actors_.previous_vertices[frame_index_] ?
                    road_actors_.previous_vertices[frame_index_].get() : road_actors_.vertices[frame_index_].get();
                const float interpolation = road_actors_.previous_vertices[frame_index_] ?
                    road_actors_.interpolation : 1.0F;
                command_list_->SetGraphicsRoot32BitConstant(3U, std::bit_cast<UINT>(interpolation), 5U);
                command_list_->SetPipelineState(road_actor_shadow_pipeline_state_.Get());
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    road_actors_.vertices[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    road_actors_.traffic[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t)),
                    previous->vertex_buffer_view(sizeof(RoadRenderVertex))};
                const auto indices=road_actors_.indices[frame_index_]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,3U,views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(
                    static_cast<UINT>(road_actors_.pending.indices.size()),1U,0U,0,0U);
                command_list_->SetGraphicsRoot32BitConstant(3U, 0U, 5U);
            }
            if(draw_local_roads&&road_actor_instance_shadow_pipeline_state_) {
                command_list_->SetGraphicsRoot32BitConstant(3U,
                    std::bit_cast<UINT>(road_actor_instance_interpolation_),5U);
                command_list_->SetPipelineState(road_actor_instance_shadow_pipeline_state_.Get());
                const auto& far_pedestrian = road_actor_instance_templates_[
                    road_actor_authored_pedestrian_base+2U];
                for(std::size_t template_key=0U;
                    template_key<road_actor_instance_templates_.size();++template_key) {
                    auto& actor_template=road_actor_instance_templates_[template_key];
                    auto* instances = road_actor_instance_arenas_[frame_index_].get();
                    const auto count = actor_template.visible_counts[frame_index_][cascade+1U];
                    // Keep the near pedestrian's instance positions, but use
                    // its much smaller distant silhouette for shadow geometry.
                    // The near mesh remains a fallback until the distant LOD
                    // has been uploaded by a visible instance.
                    const auto& shadow_geometry =
                        template_key == road_actor_authored_pedestrian_base &&
                        far_pedestrian.packed_geometry && far_pedestrian.index_count != 0U ?
                        far_pedestrian : actor_template;
                    if (!instances || !shadow_geometry.packed_geometry || count == 0U ||
                        shadow_geometry.index_count == 0U) continue;
                    const auto geometry_address =
                        shadow_geometry.packed_geometry->native_resource()->GetGPUVirtualAddress();
                    const D3D12_VERTEX_BUFFER_VIEW views[]{
                        {geometry_address + shadow_geometry.vertex_offset,
                            shadow_geometry.vertex_count * static_cast<UINT>(sizeof(RoadRenderVertex)), sizeof(RoadRenderVertex)},
                        {geometry_address + shadow_geometry.traffic_offset, shadow_geometry.vertex_count, sizeof(std::uint8_t)},
                        {instances->native_resource()->GetGPUVirtualAddress() + actor_template.instance_offsets[frame_index_][cascade+1U],
                            count * static_cast<UINT>(sizeof(GpuRoadActorInstance)), sizeof(GpuRoadActorInstance)}};
                    const D3D12_INDEX_BUFFER_VIEW indices{geometry_address + shadow_geometry.index_offset,
                        shadow_geometry.index_count * static_cast<UINT>(sizeof(std::uint32_t)), DXGI_FORMAT_R32_UINT};
                    command_list_->IASetVertexBuffers(0U,3U,views);command_list_->IASetIndexBuffer(&indices);
                    command_list_->DrawIndexedInstanced(shadow_geometry.index_count,
                        actor_template.visible_counts[frame_index_][cascade+1U],0U,0,0U);
                }
                command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
            }
        }
        live_to_copy.Transition.StateBefore=D3D12_RESOURCE_STATE_DEPTH_WRITE;
        live_to_copy.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        command_list_->ResourceBarrier(1U,&live_to_copy);
        command_list_->OMSetRenderTargets(1U,&scene_rtv,FALSE,&dsv);
        command_list_->RSSetViewports(1U,&viewport);
        command_list_->RSSetScissorRects(1U,&scissor);
        command_list_->SetGraphicsRoot32BitConstants(0U,20U,camera_constants.data(),0U);
        command_list_->SetGraphicsRootConstantBufferView(4U,
            light_buffer->native_resource()->GetGPUVirtualAddress());
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 5U);
    finish_cpu_phase(1);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 6U);
    struct TerrainRootConstants {
        std::uint32_t debug_mode = 0;
        std::uint32_t fixture = 0;
        std::uint32_t seed_lo = 0;
        std::uint32_t seed_hi = 0;
        float overview_depth_separation = 0.0F;
        std::uint32_t overview_mesh = 0;
        float clip_min_x = 0.0F;
        float clip_min_z = 0.0F;
        float clip_max_x = 0.0F;
        float clip_max_z = 0.0F;
    };
    const auto bind_terrain_constants = [&](std::uint32_t overview_mesh) {
        TerrainRootConstants constants{};
        // The lamp comparison is a post-process diagnostic: keep the complete
        // production material/fog path identical in both halves.
        constants.debug_mode = terrain_debug_mode_ ==
                terrain::TerrainMaterialDebugMode::LocalLampOcclusion ? 0U :
            static_cast<std::uint32_t>(terrain_debug_mode_);
        if (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::OverviewAlbedo)
            constants.debug_mode = static_cast<std::uint32_t>(terrain::TerrainMaterialDebugMode::SurfaceAlbedo);
        constants.fixture = static_cast<std::uint32_t>(terrain_fixture_);
        constants.seed_lo = static_cast<std::uint32_t>(terrain_seed_);
        constants.seed_hi = static_cast<std::uint32_t>(terrain_seed_ >> 32U);
        constants.overview_mesh = overview_mesh;
        constants.overview_depth_separation = overview_mesh == 1U ? metro_overview_.depth_separation : 0.0F;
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
    command_list_->SetGraphicsRootShaderResourceView(8U,
        (terrain_material_field_ ? terrain_material_field_.get() : terrain_material_field_empty_.get())->native_resource()->GetGPUVirtualAddress());
    bind_information(2U);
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
    frame_metrics_.vegetation_color_instances = 0U;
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
    frame_metrics_.compact_actor_draws = 0U;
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
            camera_.world_height * 0.08 * std::max(1.0,
                draw_distance_scale_ * visual_tuning_.get(VisualTuningId::DrawDistance))});
        const auto visible = metro_expand_bounds(ground_footprint.bounds, margin);
        return bounds.maximum_x >= visible.minimum_x && bounds.minimum_x <= visible.maximum_x &&
            bounds.maximum_y >= visible.minimum_y && bounds.minimum_y <= visible.maximum_y;
    };
    const bool has_paged_water = !water_pages_.empty();
    const bool has_continuous_water = metro_ground_fallback_.surface_water_index_count > 0U &&
        metro_ground_fallback_.surface_water_vertices && metro_ground_fallback_.surface_water_indices &&
        metro_ground_fallback_.surface_water_traffic;
    const auto draw_continuous_water = [&] {
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            metro_ground_fallback_.surface_water_vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            metro_ground_fallback_.surface_water_traffic->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = metro_ground_fallback_.surface_water_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 2U, views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(metro_ground_fallback_.surface_water_index_count, 1U, 0U, 0, 0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += metro_ground_fallback_.surface_water_index_count / 3U;
    };
    const bool has_legacy_water = water_vertex_buffers_[frame_index_] &&
        water_index_buffers_[frame_index_] && water_traffic_buffers_[frame_index_] &&
        !pending_water_.indices.empty();
    // V5's terrain carries the same clipped shoreline and water elevation in
    // every LOD. A second resident surface would reintroduce page-boundary
    // changes and competing depth ownership when entering Close.
    const bool draw_resident_water = !terrain_owns_water_surface_ && !underground_view_ && water_pipeline_state_ && water_scene_copy_ &&
        (has_continuous_water || (draw_detailed_water && (has_paged_water || has_legacy_water)));
    const bool draw_disaster_water = !underground_view_ && water_pipeline_state_ &&
        water_scene_copy_ && disaster_water_vertex_buffers_[frame_index_] &&
        disaster_water_index_buffers_[frame_index_] &&
        disaster_water_traffic_buffers_[frame_index_] &&
        !pending_disaster_water_.indices.empty();
    if (draw_resident_water) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(water_coverage_pipeline_state_.Get());
        command_list_->OMSetStencilRef(2U);
        if (has_continuous_water) {
            draw_continuous_water();
        } else if (has_paged_water) {
            for (const auto& [id, page] : water_pages_) {
                (void)id;
                if (!page.vertices || !page.indices || !page.traffic || page.index_count == 0U ||
                    !ground_bounds_visible(page.bounds)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(page.index_count, 1U, 0U, 0, 0U);
                ++frame_metrics_.draw_calls;
                frame_metrics_.triangles += page.index_count / 3U;
            }
        } else {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                water_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                water_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = water_index_buffers_[frame_index_]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_water_.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += pending_water_.indices.size() / 3U;
        }
    }
    command_list_->OMSetStencilRef(1U);
    // Reference diagnostic only: compare the same material with residency
    // excluded. Production always preserves edited/detail terrain ownership.
    if (!underground_view_ && draw_detailed_terrain &&
        terrain_debug_mode_ != terrain::TerrainMaterialDebugMode::OverviewAlbedo) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(terrain_detail_pipeline_state_.Get());
        for (const auto& [id, page] : terrain_pages_) {
            (void)id;
            if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U) continue;
            if (!ground_bounds_visible(page.bounds)) continue;
            const auto& ready = metro_ground_fallback_.detail_ready_bounds;
            if (!metro_ground_fallback_.detail_pages_unrestricted && metro_bounds_valid(ready) &&
                (page.bounds.minimum_x < ready.minimum_x || page.bounds.maximum_x > ready.maximum_x ||
                 page.bounds.minimum_y < ready.minimum_y || page.bounds.maximum_y > ready.maximum_y)) continue;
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
    // The adaptive landscape owns ground before the broad overview. Its local
    // refinement follows the camera, instead of exposing an old overview plane.
    if (!underground_view_ && draw_overview &&
        (!terrain::terrain_fixture_is_japan(terrain_fixture_) || !landscape_ready) &&
        metro_ground_fallback_.terrain_vertices &&
        metro_ground_fallback_.terrain_indices && metro_ground_fallback_.terrain_visual &&
        metro_ground_fallback_.terrain_index_count > 0U) {
        bind_terrain_constants(2U);
        command_list_->OMSetStencilRef(4U);
        command_list_->SetPipelineState(terrain_fallback_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_ground_fallback_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_ground_fallback_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_ground_fallback_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(metro_ground_fallback_.water_index_begin, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.overview_terrain_draws;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_ground_fallback_.terrain_index_count / 3U;
        if (!has_continuous_water && metro_ground_fallback_.water_index_begin < metro_ground_fallback_.terrain_index_count) {
            bind_terrain_constants(0U);
            command_list_->OMSetStencilRef(2U);
            command_list_->SetPipelineState(terrain_water_pipeline_state_.Get());
            command_list_->DrawIndexedInstanced(metro_ground_fallback_.terrain_index_count -
                metro_ground_fallback_.water_index_begin, 1, metro_ground_fallback_.water_index_begin, 0, 0);
            ++frame_metrics_.draw_calls;
            command_list_->OMSetStencilRef(1U);
        }
    }
    if (!underground_view_ && draw_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
        metro_overview_.terrain_visual && metro_overview_.terrain_index_count > 0U) {
        bind_terrain_constants(1U);
        command_list_->OMSetStencilRef(8U);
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
            // Resident water owns its pixels even before its transparent pass.
            // This layer supplies only the not-yet-resident water surface.
            bind_terrain_constants(0U);
            command_list_->OMSetStencilRef(2U);
            command_list_->SetPipelineState(terrain_water_pipeline_state_.Get());
            command_list_->DrawIndexedInstanced(metro_overview_.terrain_index_count -
                metro_overview_.water_index_begin, 1, metro_overview_.water_index_begin, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.overview_terrain_draws;
            command_list_->OMSetStencilRef(1U);
        }
    }
    command_list_->OMSetStencilRef(1U);
    const bool overview_overlay_ready = metro_overview_.overlay_vertices &&
        metro_overview_.overlay_indices && metro_overview_.overlay_traffic &&
        metro_overview_.overlay_index_count > 0U;
    if (overview_overlay_ready) {
        bind_terrain_constants(0U);
        bind_information(3U);
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.overlay_vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            metro_overview_.overlay_traffic->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.overlay_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        const auto rock_first = std::min(metro_overview_.rock_index_first,
            metro_overview_.overlay_index_count);
        const auto rock_count = std::min(metro_overview_.rock_index_count,
            metro_overview_.overlay_index_count - rock_first);
        const auto draw_range = [&](std::uint32_t first, std::uint32_t count) {
            if (count == 0U) return;
            command_list_->DrawIndexedInstanced(count, 1, first, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_pages;
            frame_metrics_.triangles += count / 3U;
        };
        if (pv_overview_overlay_ || metro_draw_overview_overlay(zoom_band)) {
            command_list_->SetPipelineState(pv_overview_overlay_ ?
                opaque_overlay_pipeline_state_.Get() : overview_overlay_pipeline_state_.Get());
            if (rock_count == 0U) draw_range(0U, metro_overview_.overlay_index_count);
            else {
                draw_range(0U, rock_first);
                draw_range(rock_first + rock_count,
                    metro_overview_.overlay_index_count - rock_first - rock_count);
            }
        }
        if (zoom_band <= MetroZoomBand::Block && rock_count > 0U) {
            // Rocks remain physical close-up geometry when the horizon has
            // expanded the overview band and hidden symbolic city overlays.
            command_list_->SetPipelineState(opaque_overlay_pipeline_state_.Get());
            draw_range(rock_first, rock_count);
        }
    }
    bind_terrain_constants(0U);
    bind_information(0U);
    command_list_->SetPipelineState(pipeline_state_.Get());
    if (draw_local_roads && rail_vertex_buffers_[frame_index_] && rail_index_buffers_[frame_index_] && rail_traffic_buffers_[frame_index_] && !pending_rail_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {rail_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)), rail_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views); command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_rail_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += static_cast<std::size_t>(pending_rail_.indices.size()) / 3U;
    }
    // Replay transport transparency only after all opaque world geometry.
    // Drawing clear panes before roads/buildings lets a later opaque draw
    // overwrite their reflected radiance even when it is behind the glass.
    const auto draw_transport_overlays=[&](bool transparent) {
    if (draw_local_roads && rail_train_vertex_buffers_[frame_index_] &&
        rail_train_index_buffers_[frame_index_] && rail_train_traffic_buffers_[frame_index_] &&
        !pending_rail_train_.indices.empty()) {
        // The dynamic transport overlay contains opaque trains plus road users
        // and far-flow ribbons whose alpha fades at the camera guard boundary.
        // Mutually-exclusive pixel shaders below preserve both contracts.
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            rail_train_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            rail_train_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_train_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        {
            auto* overlay_pipeline=transparent ? authored_glass_pipeline_state_.Get() :
                opaque_overlay_pipeline_state_.Get();
            command_list_->SetPipelineState(overlay_pipeline);
            command_list_->DrawIndexedInstanced(
                static_cast<UINT>(pending_rail_train_.indices.size()),1,0,0,0);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles +=
                static_cast<std::size_t>(pending_rail_train_.indices.size()) / 3U;
        }
    }
    if (draw_local_roads && road_actors_.vertices[frame_index_] &&
        road_actors_.indices[frame_index_] && road_actors_.traffic[frame_index_] &&
        !road_actors_.pending.indices.empty()) {
        auto* previous = road_actors_.previous_vertices[frame_index_] ?
            road_actors_.previous_vertices[frame_index_].get() : road_actors_.vertices[frame_index_].get();
        const float interpolation = road_actors_.previous_vertices[frame_index_] ?
            road_actors_.interpolation : 1.0F;
        command_list_->SetGraphicsRoot32BitConstant(3U, std::bit_cast<UINT>(interpolation), 5U);
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            road_actors_.vertices[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            road_actors_.traffic[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t)),
            previous->vertex_buffer_view(sizeof(RoadRenderVertex))};
        const auto indices = road_actors_.indices[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 3U, views);
        command_list_->IASetIndexBuffer(&indices);
        {
            auto* pipeline=transparent ? road_actor_transparent_pipeline_state_.Get() :
                road_actor_pipeline_state_.Get();
            command_list_->SetPipelineState(pipeline);
            command_list_->DrawIndexedInstanced(static_cast<UINT>(road_actors_.pending.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += road_actors_.pending.indices.size() / 3U;
        }
        command_list_->SetGraphicsRoot32BitConstant(3U, 0U, 5U);
    }
    if(draw_local_roads&&road_actor_instance_pipeline_state_) {
        command_list_->SetGraphicsRoot32BitConstant(3U,
            std::bit_cast<UINT>(road_actor_instance_interpolation_),5U);
        {
            auto* pipeline=transparent ? road_actor_instance_transparent_pipeline_state_.Get() :
                road_actor_instance_pipeline_state_.Get();
            command_list_->SetPipelineState(pipeline);
            for(std::size_t template_key=0U;
                template_key<road_actor_instance_templates_.size();++template_key) {
                // Exported authored pedestrians are opaque (alpha is always 1).
                // Their transparent pass discarded every pixel but still ran
                // the full vertex animation and rasterization workload.
                if (transparent && template_key >= road_actor_authored_pedestrian_base)
                    continue;
                auto& actor_template=road_actor_instance_templates_[template_key];
                auto* instances = road_actor_instance_arenas_[frame_index_].get();
                const auto count = actor_template.visible_counts[frame_index_][0U];
                if (!instances || !actor_template.packed_geometry || count == 0U || actor_template.index_count == 0U) continue;
                const auto geometry_address = actor_template.packed_geometry->native_resource()->GetGPUVirtualAddress();
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    {geometry_address + actor_template.vertex_offset,
                        actor_template.vertex_count * static_cast<UINT>(sizeof(RoadRenderVertex)), sizeof(RoadRenderVertex)},
                    {geometry_address + actor_template.traffic_offset, actor_template.vertex_count, sizeof(std::uint8_t)},
                    {instances->native_resource()->GetGPUVirtualAddress() + actor_template.instance_offsets[frame_index_][0U],
                        count * static_cast<UINT>(sizeof(GpuRoadActorInstance)), sizeof(GpuRoadActorInstance)}};
                const D3D12_INDEX_BUFFER_VIEW indices{geometry_address + actor_template.index_offset,
                    actor_template.index_count * static_cast<UINT>(sizeof(std::uint32_t)), DXGI_FORMAT_R32_UINT};
                command_list_->IASetVertexBuffers(0U,3U,views);command_list_->IASetIndexBuffer(&indices);
                command_list_->DrawIndexedInstanced(actor_template.index_count,
                    actor_template.visible_counts[frame_index_][0U],0U,0,0U);
                ++frame_metrics_.draw_calls;
                ++frame_metrics_.compact_actor_draws;
                frame_metrics_.triangles+=actor_template.index_count/3U*
                    actor_template.visible_counts[frame_index_][0U];
            }
        }
        command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
    }
    };
    draw_transport_overlays(false);
    if (draw_local_roads && !road_pages_.empty()) {
        command_list_->SetPipelineState(road_pipeline_state_.Get());
        // Road surfaces must cover the same visible horizon as the ground.
        // The shorter optional-detail range otherwise leaves visible streets empty.
        const MeshVisibilityFrustum road_frustum(camera_constants);
        for (const auto& [id, page] : road_pages_) {
            (void)id;
            const bool ready = page.packed ? packed_road_vertices_ && packed_road_indices_ &&
                packed_road_traffic_ : page.vertices && page.indices && page.traffic;
            // Actual XYZ geometry bounds include bridges, slopes, poles and
            // wires. A target-plane footprint with a whole-page margin drew
            // hundreds of off-screen pages in a large city.
            if (!ready || page.index_count == 0U || !road_frustum.visible(page.visibility_bounds)) continue;
            const auto vertex_views = road_page_vertex_views(page);
            const auto index_view = road_page_index_view(page);
            command_list_->IASetVertexBuffers(0, 2, vertex_views.data());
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
    if (zoom_band <= MetroZoomBand::Block && riparian_vertex_buffer_ &&
        riparian_index_buffer_ && riparian_traffic_buffer_ && riparian_index_count_ > 0U) {
        command_list_->SetPipelineState(pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            riparian_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
            riparian_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = riparian_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 2U, views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(riparian_index_count_, 1U, 0U, 0, 0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += riparian_index_count_ / 3U;
    }
    if (metro_draw_vegetation(zoom_band) && foliage_instance_pipeline_state_) {
        command_list_->SetPipelineState(foliage_instance_pipeline_state_.Get());
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
        }
        for (std::size_t variant = 0U; variant < 4U; ++variant) {
            if (!foliage_instance_buffers_[variant] || foliage_instance_counts_[variant] == 0U ||
                !foliage_prototype_vertex_buffers_[variant] ||
                !foliage_prototype_index_buffers_[variant] ||
                !foliage_prototype_traffic_buffers_[variant]) continue;
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                foliage_prototype_vertex_buffers_[variant]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                foliage_prototype_traffic_buffers_[variant]->vertex_buffer_view(sizeof(std::uint8_t)),
                foliage_instance_buffers_[variant]->vertex_buffer_view(sizeof(TerrainVegetationInstance))};
            const auto indices = foliage_prototype_index_buffers_[variant]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 3U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(foliage_prototype_index_counts_[variant],
                foliage_instance_counts_[variant], 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += static_cast<std::size_t>(foliage_prototype_index_counts_[variant]) *
                foliage_instance_counts_[variant] / 3U;
        }
        for (std::size_t lod = 0U; lod < 2U; ++lod)
        for (std::size_t variant = 0U; variant < forest_lod_instance_buffers_[lod].size(); ++variant) {
            if (!forest_lod_instance_buffers_[lod][variant] ||
                forest_lod_instance_counts_[lod][variant] == 0U ||
                !forest_lod_vertex_buffers_[lod][variant] ||
                !forest_lod_index_buffers_[lod][variant] ||
                !forest_lod_traffic_buffers_[lod][variant]) continue;
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                forest_lod_vertex_buffers_[lod][variant]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                forest_lod_traffic_buffers_[lod][variant]->vertex_buffer_view(sizeof(std::uint8_t)),
                forest_lod_instance_buffers_[lod][variant]->vertex_buffer_view(sizeof(TerrainVegetationInstance))};
            const auto indices=forest_lod_index_buffers_[lod][variant]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U,3U,views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(forest_lod_index_counts_[lod][variant],
                forest_lod_instance_counts_[lod][variant],0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles+=static_cast<std::size_t>(forest_lod_index_counts_[lod][variant])*
                forest_lod_instance_counts_[lod][variant]/3U;
        }
        if (resident_vegetation_mode_)
            draw_resident_vegetation(vegetation_color_draws_,false);
    }
    // Authored opaque meshes use the ordinary basic VS, not the foliage VS.
    // Their HDR alpha above one stores the reflection guide, NOT opacity.
    // Alpha blending it subtracts the wall behind a pane (1 - alpha < 0)
    // and turns otherwise valid glazing radiance into black/blue holes.
    command_list_->SetPipelineState(authored_opaque_pipeline_state_.Get());
    bind_information(1U);
    if (draw_buildings && (authored_building_index_count_ > 0U || authored_building_tiles_visible_)) {
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U, descriptor_heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_slices_, 0U);
        }
        if (authored_building_vertex_buffer_ && authored_building_index_buffer_ &&
            authored_building_traffic_buffer_ && authored_building_index_count_ > 0U) {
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
        draw_authored_tiles(detail_camera_constants, false);
    }
    // Detail/prop streams can mix opaque reflective surfaces with genuine
    // fades. Replay the bounded buffers through mutually-exclusive pixel
    // shaders so HDR reflection guide and physical opacity never alias.
    if (draw_buildings) {
        command_list_->SetPipelineState(opaque_overlay_pipeline_state_.Get());
        bind_information(1U);bind_detail_textures();draw_building_details();
        bind_information(0U);bind_road_textures();draw_placed_props();
        draw_building_debris();
        command_list_->SetPipelineState(preview_pipeline_state_.Get());
        bind_information(1U);bind_detail_textures();draw_building_details();
        bind_information(0U);bind_road_textures();draw_placed_props();
        draw_building_debris();
    }
    bind_information(1U);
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
    // Draw clear authored panes over the finished opaque scene. Their own
    // compact index buffer avoids replaying the whole city in a blend pass.
    bind_terrain_constants(0U);
    bind_information(0U);
    bind_road_textures();
    command_list_->SetGraphicsRoot32BitConstants(0U,20U,camera_constants.data(),0U);
    draw_transport_overlays(true);
    // Public parking and quality specimens are uploaded with rail scenery.
    // A compact pane index buffer shares all vertices and keeps the whole
    // parked fleet to one transparent draw, without depth writes.
    if(draw_local_roads && !rail_glass_indices_.empty() && rail_vertex_buffers_[frame_index_] &&
        rail_glass_index_buffers_[frame_index_] && rail_traffic_buffers_[frame_index_]) {
        command_list_->SetPipelineState(authored_glass_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            rail_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            rail_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices=rail_glass_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0U,2U,views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(rail_glass_indices_.size()),1U,0U,0,0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles+=rail_glass_indices_.size()/3U;
    }
    if (draw_buildings && (authored_glass_index_count_ > 0U || authored_building_tiles_visible_)) {
        command_list_->SetPipelineState(authored_glass_pipeline_state_.Get());
        command_list_->SetGraphicsRoot32BitConstants(0U,20U,camera_constants.data(),0U);
        bind_information(1U);
        if (building_texture_heap_) {
            ID3D12DescriptorHeap* heaps[]{building_texture_heap_.Get()};
            command_list_->SetDescriptorHeaps(1U,heaps);
            command_list_->SetGraphicsRootDescriptorTable(1U,
                building_texture_heap_->GetGPUDescriptorHandleForHeapStart());
            command_list_->SetGraphicsRoot32BitConstant(2U,building_texture_slices_,0U);
        }
        if (authored_glass_index_count_ > 0U && authored_building_vertex_buffer_ &&
            authored_building_traffic_buffer_ && authored_glass_index_buffer_) {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                authored_building_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
                authored_building_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices=authored_glass_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U,2U,views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(authored_glass_index_count_,1U,0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles+=authored_glass_index_count_/3U;
        }
        if (authored_building_tiles_visible_) {
            const MeshVisibilityFrustum frustum(detail_camera_constants, true);
            for (const auto& [key, tile] : authored_building_tiles_) {
                if (!tile.published || !tile.count || tile.glass_ranges.empty() ||
                    (authored_culling_ && !frustum.visible(tile.bounds))) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    tile.buffers[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    tile.buffers[2]->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices = tile.buffers[1]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&indices);
                for (const auto& [first, count] : tile.glass_ranges) {
                    command_list_->DrawIndexedInstanced(count, 1U, first, 0, 0U);
                    ++frame_metrics_.draw_calls;
                    frame_metrics_.triangles += count / 3U;
                }
            }
        }
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 9U);
    bind_information(0U);
    finish_cpu_phase(3);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 10U);
    // Water is a dedicated transparent pass after every opaque world object.
    // Snapshot the opaque HDR scene and expose read-only scene depth so the
    // shader can reflect actual bridges, buildings and shoreline geometry.
    if (draw_resident_water || draw_disaster_water) {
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
        if (draw_resident_water && has_continuous_water) {
            draw_continuous_water();
            ++frame_metrics_.visible_water_pages;
        } else if (draw_resident_water && has_paged_water) {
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
        } else if (draw_resident_water) {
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
        if (draw_disaster_water) {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                disaster_water_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                disaster_water_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = disaster_water_index_buffers_[frame_index_]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            command_list_->DrawIndexedInstanced(
                static_cast<UINT>(pending_disaster_water_.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_water_pages;
            frame_metrics_.triangles += pending_disaster_water_.indices.size() / 3U;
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
        if (authored_building_tiles_visible_) {
            for (const auto& [key, tile] : authored_building_tiles_)
                if (tile.published && tile.count)
                    draw_smoke(tile.smoke_ranges, tile.buffers[0], tile.buffers[1], tile.buffers[2]);
        }
        for(const auto& [key,tile]:building_details_) {
            (void)key;
            if(tile.active && tile.ready)
                draw_smoke(tile.smoke_ranges,tile.vertices,tile.indices,tile.traffic);
        }
        bind_terrain_constants(0);
    }
    // Fire emitters use the same HDR alpha/no-depth-write path as smoke.
    // They have their own bounded geometry, independent of city rebuilds.
    if (!underground_view_ && !pending_fire_.indices.empty() &&
        fire_vertex_buffers_[frame_index_] && fire_index_buffers_[frame_index_] &&
        fire_traffic_buffers_[frame_index_]) {
        bind_terrain_constants(industrial_smoke_pass);
        command_list_->SetPipelineState(overview_overlay_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            fire_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            fire_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = fire_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, views);
        command_list_->IASetIndexBuffer(&indices);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_fire_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += pending_fire_.indices.size() / 3;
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
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            preview_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            preview_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = preview_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        const std::array<ID3D12PipelineState*,2> preview_pipelines{
            opaque_overlay_pipeline_state_.Get(),preview_pipeline_state_.Get()};
        for (std::size_t pass=0;pass<preview_pipelines.size();++pass) {
            if((preview_pass_mask_&(1U<<pass))==0U) continue;
            auto* overlay_pipeline=preview_pipelines[pass];
            command_list_->SetPipelineState(overlay_pipeline);
            command_list_->DrawIndexedInstanced(
                static_cast<UINT>(pending_preview_.indices.size()),1,0,0,0);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles +=
                static_cast<std::size_t>(pending_preview_.indices.size()) / 3U;
        }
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
    const double near_plane = camera_.near_clip_distance();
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
    const bool use_temporal_history = !(capture_path && deterministic_capture_) && visual_quality_ == 2U && inverse_valid &&
        temporal_history_valid_ && camera_history_compatible;
    std::array<float, 360U> post_constants{};
    post_constants[0] = 1.0F / static_cast<float>(extent_.width);
    post_constants[1] = 1.0F / static_cast<float>(extent_.height);
    post_constants[2] = 1.0F / static_cast<float>(ao_width);
    post_constants[3] = 1.0F / static_cast<float>(ao_height);
    post_constants[4] = static_cast<float>(far_plane / (far_plane - near_plane));
    post_constants[5] = static_cast<float>(near_plane * far_plane / (far_plane - near_plane));
    if (camera_.projection == CameraProjection::Orthographic) {
        post_constants[4] = static_cast<float>(camera_.distance + safe_world_height * 8.0);
        post_constants[5] = static_cast<float>(camera_.distance - safe_world_height * 4.0);
    }
    post_constants[6] = static_cast<float>(std::tan(safe_fov * 0.5));
    post_constants[7] = aspect;
    post_constants[8] = visual_quality_ == 2U ? 2.8F : 2.2F;
    post_constants[9] = visual_quality_ == 2U ? 0.055F : 0.075F;
    // Half-res horizon AO carries its own linear-depth guide. A bounded
    // full-res contact term preserves curbs/legs; the depth-aware composite
    // rejects unrelated foreground/background layers at thin silhouettes.
    const float ao_distance_fade = 1.0F - static_cast<float>(std::clamp(
        (camera_.world_height - 1800.0) / 1700.0, 0.0, 1.0));
    post_constants[10] = information_view_strength_ < .001F && visual_quality_ != 0U ?
        (visual_quality_ == 2U ? .95F : .65F) * ao_distance_fade *
        visual_tuning_.get(VisualTuningId::ContactStrength) : 0.0F;
    post_constants[11] = solar_lighting.exposure *
        (visual_quality_ == 2U ? 1.04F : 1.0F) * presentation_exposure_ *
        visual_tuning_.get(VisualTuningId::Exposure);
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
    // Inspect the actual production material (including Cinematic), without
    // tone mapping, AO, haze, temporal history or lens effects hiding its seams.
    if (terrain_debug_mode_ != terrain::TerrainMaterialDebugMode::None)
        post_constants[60] = -5.0F;
    if (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::SceneDepth)
        post_constants[60] = -6.0F;
    if (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::AmbientOcclusion)
        post_constants[60] = -7.0F;
    if (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::PostStages)
        post_constants[60] = -8.0F;
    if (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::LocalLampOcclusion)
        post_constants[60] = -9.0F;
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
    // Cloud layers need the physical eye, not the camera's visible world span.
    const auto atmosphere_eye = camera_.eye_position();
    post_constants[336] = static_cast<float>(atmosphere_eye[0]);
    post_constants[337] = static_cast<float>(atmosphere_eye[1]);
    post_constants[338] = static_cast<float>(atmosphere_eye[2]);
    post_constants[340] = clear_color[0];
    post_constants[341] = clear_color[1];
    post_constants[342] = clear_color[2];
    post_constants[344] = visual_tuning_.get(VisualTuningId::BloomStrength);
    post_constants[345] = visual_tuning_.get(VisualTuningId::CloudCoverage);
    post_constants[346] = visual_tuning_.get(VisualTuningId::WaterReflection);
    post_constants[347] = visual_tuning_.get(VisualTuningId::CloudDepth);
    post_constants[348] = visual_tuning_.get(VisualTuningId::WaterWaveDetail);
    post_constants[349] = environment_post_budget;
    post_constants[350] = visual_tuning_.get(VisualTuningId::ColorContrast);
    post_constants[351] = visual_tuning_.get(VisualTuningId::ColorSaturation);
    post_constants[352] = visual_tuning_.get(VisualTuningId::ColorTemperature);
    post_constants[353] = visual_tuning_.get(VisualTuningId::ColorVignette);
    post_constants[354] = visual_tuning_.get(VisualTuningId::ColorGrain);
    const auto smart_grade = smart_color_filter(time_of_day_hours_, environment_year_phase_,
        information_view_strength_ < .001F ? smart_color_filter_mode_ : SmartColorFilterMode::Off);
    std::copy(smart_grade.gain.begin(), smart_grade.gain.end(), post_constants.begin() + 356U);
    post_constants[359] = smart_grade.saturation;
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
        cinematic_ && information_view_strength_ < 0.001F ? 0.065F :
            visual_quality_ == 2U ? 0.20F : visual_quality_ == 1U ? 0.14F : 0.09F;
    // Each MetroZoomBand has an independent gain, with a continuous 15% blend
    // around the ground-footprint boundary. Camera hysteresis remains separate
    // for discrete geometry LOD while aerial perspective never snaps there.
    constexpr std::array atmosphere_boundaries{500.0, 3000.0, 15000.0,
        50000.0, 160000.0};
    constexpr std::array atmosphere_bands{VisualTuningId::AtmosphereClose,
        VisualTuningId::AtmosphereBlock, VisualTuningId::AtmosphereDistrict,
        VisualTuningId::AtmosphereCity, VisualTuningId::AtmosphereMetropolitan,
        VisualTuningId::AtmosphereNational};
    const auto visible_width = visible_world_width(camera_.world_height,
        static_cast<double>(aspect));
    float atmosphere_band_gain = visual_tuning_.get(atmosphere_bands[0]);
    for (std::size_t band = 0; band < atmosphere_boundaries.size(); ++band) {
        const auto boundary = atmosphere_boundaries[band];
        const auto blend = std::clamp((visible_width - boundary * .85) /
            (boundary * .30), 0.0, 1.0);
        const auto smooth = blend * blend * (3.0 - 2.0 * blend);
        atmosphere_band_gain = std::lerp(atmosphere_band_gain,
            visual_tuning_.get(atmosphere_bands[band + 1]),
            static_cast<float>(smooth));
    }
    post_constants[55] = pack_information_weather(atmospheric_strength *
        visual_tuning_.get(VisualTuningId::AtmosphereStrength) * atmosphere_band_gain,
        weather_, cinematic_ && information_view_strength_ < 0.001F);
    auto& post_buffer = post_constant_buffers_[frame_index_];
    if (!post_buffer) post_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{1536U, true}, std::span<const std::byte>{});
    post_buffer->update(std::as_bytes(std::span(post_constants)));
    command_list_->SetGraphicsRootConstantBufferView(1U,
        post_buffer->native_resource()->GetGPUVirtualAddress());
    const bool ao_enabled = visual_quality_ != 0U &&
        (terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None ||
            terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::AmbientOcclusion ||
            terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::PostStages ||
            terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::LocalLampOcclusion) &&
        post_constants[10] > 0.0F;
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
    frame_metrics_.input_to_submit_ms = input_sample_time_ == std::chrono::steady_clock::time_point{} ?
        0.0 : std::chrono::duration<double, std::milli>(execute_started - input_sample_time_).count();
    input_sample_time_ = {};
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
    vegetation_visibility_dirty_=vegetation_shadow_visibility_dirty_=true;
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
    std::fill(std::begin(fence_values_), std::end(fence_values_), 0ULL);
    std::fill(std::begin(timestamp_pending_), std::end(timestamp_pending_), false);
    next_fence_value_ = 1U;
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
    resident_vegetation_tiles_.clear();
    vegetation_retained_tiles_.clear();
    active_vegetation_scene_.reset();
    staging_vegetation_scene_.reset();
    queued_vegetation_scene_.reset();
    vegetation_color_draws_.clear();
    for(auto& draws:vegetation_shadow_draws_) draws.clear();
    resident_vegetation_mode_=false;
    vegetation_staging_cursor_=0U;
    release_render_targets();
    release_post_process_resources();
    vertex_buffer_.reset();
    index_buffer_.reset();
    traffic_buffer_.reset();
    road_pages_.clear();
    packed_road_vertices_.reset();
    packed_road_indices_.reset();
    packed_road_traffic_.reset();
    for (auto& staged : staged_road_pages_) staged.clear();
    for (auto& arena : staged_road_arenas_) arena = {};
    staged_road_lod_has_allocated_.fill(false);
    staged_road_lod_ready_.fill(false);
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
    authored_glass_index_delta_.clear();
    authored_upload_metrics_ = {};
    information_region_buffer_.reset();
    information_region_metrics_={};
    information_region_valid_=false;
    information_region_revision_=0;
    preview_pass_mask_=0;
    authored_building_vertex_buffer_.reset();
    authored_building_tiles_.clear();
    authored_tile_metrics_ = {};
    authored_building_tiles_visible_ = false;
    authored_tile_revision_ = 0;
    authored_tile_budget_frame_ = UINT64_MAX;
    authored_tile_frame_bytes_ = 0;
    authored_tile_frame_ms_ = 0;
    building_details_.clear();
    selected_building_details_.clear();
    authored_building_index_buffer_.reset();
    authored_glass_index_buffer_.reset();
    authored_building_traffic_buffer_.reset();
    authored_building_index_count_ = 0U;
    authored_glass_index_count_ = 0U;
    initial_building_pages_timing_logged_ = false;
    initial_road_pages_timing_logged_ = false;
    initial_terrain_pages_timing_logged_ = false;
    for (auto& buffer : foliage_prototype_vertex_buffers_) buffer.reset();
    for (auto& buffer : foliage_prototype_index_buffers_) buffer.reset();
    for (auto& buffer : foliage_prototype_traffic_buffers_) buffer.reset();
    for (auto& buffer : foliage_instance_buffers_) buffer.reset();
    foliage_prototype_index_counts_.fill(0U);
    foliage_instance_counts_.fill(0U);
    for (auto& lod : forest_lod_vertex_buffers_) for (auto& buffer : lod) buffer.reset();
    for (auto& lod : forest_lod_index_buffers_) for (auto& buffer : lod) buffer.reset();
    for (auto& lod : forest_lod_traffic_buffers_) for (auto& buffer : lod) buffer.reset();
    for (auto& lod : forest_lod_instance_buffers_) for (auto& buffer : lod) buffer.reset();
    for(auto& buffer:forest_mid_shadow_instance_buffers_) buffer.reset();
    for (auto& lod : forest_lod_index_counts_) lod.fill(0U);
    for (auto& lod : forest_lod_instance_counts_) lod.fill(0U);
    forest_mid_shadow_instance_counts_.fill(0U);
    riparian_vertex_buffer_.reset();
    riparian_index_buffer_.reset();
    riparian_traffic_buffer_.reset();
    riparian_index_count_ = 0U;
    authored_visibility_ranges_.clear();
    authored_smoke_ranges_.clear();
    authored_spatial_cache_.clear();
    authored_stable_indices_.clear();
    authored_stable_indices_.clear();
    authored_building_used_bytes_ = 0U;
    building_texture_array_.Reset();
    building_normal_map_.Reset();
    building_texture_heap_.Reset();
    road_texture_array_.Reset();
    road_normal_map_.Reset();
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
    for (auto& buffer : fire_vertex_buffers_) buffer.reset();
    for (auto& buffer : fire_index_buffers_) buffer.reset();
    for (auto& buffer : fire_traffic_buffers_) buffer.reset();
    for (auto& revision : fire_buffer_revisions_) revision = 0;
    for (auto& buffer : preview_vertex_buffers_) buffer.reset();
    for (auto& buffer : preview_index_buffers_) buffer.reset();
    for (auto& buffer : preview_traffic_buffers_) buffer.reset();
    for (auto& buffer : water_vertex_buffers_) buffer.reset();
    for (auto& buffer : water_index_buffers_) buffer.reset();
    for (auto& buffer : water_traffic_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_vertex_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_index_buffers_) buffer.reset();
    for (auto& buffer : disaster_water_traffic_buffers_) buffer.reset();
    for (auto& buffer : rail_vertex_buffers_) buffer.reset();
    for (auto& buffer : rail_index_buffers_) buffer.reset();
    for (auto& buffer : rail_glass_index_buffers_) buffer.reset();
    for (auto& buffer : rail_traffic_buffers_) buffer.reset();
    for (auto& buffer : rail_train_vertex_buffers_) buffer.reset();
    for (auto& buffer : rail_train_vertex_staging_) buffer.reset();
    for (auto& buffer : rail_train_index_staging_) buffer.reset();
    for (auto& buffer : rail_train_traffic_staging_) buffer.reset();
    for (auto& buffer : rail_train_index_buffers_) buffer.reset();
    for (auto& buffer : rail_train_traffic_buffers_) buffer.reset();
    for (auto& buffer : ui_vertex_buffers_) buffer.reset();
    for (auto& buffer : ui_index_buffers_) buffer.reset();
    pending_fire_ = {};
    selected_fire_events_.clear();
    ++fire_revision_;
    pending_preview_ = {};
    pending_water_ = {};
    pending_disaster_water_ = {};
    ++disaster_water_revision_;
    pending_rail_ = {};
    rail_glass_indices_.clear();
    initial_rail_upload_timing_logged_ = false;
    pending_rail_train_ = {};
    road_actors_ = {};
    for (auto& actor_template : road_actor_instance_templates_) actor_template = {};
    for (auto& arena : road_actor_instance_arenas_) arena.reset();
    std::vector<GpuRoadActorInstance>().swap(road_actor_instance_scratch_);
    frame_metrics_.compact_actor_geometry_resources = 0U;
    frame_metrics_.compact_actor_geometry_bytes = 0U;
    frame_metrics_.compact_actor_instance_resources = 0U;
    frame_metrics_.compact_actor_instance_capacity_bytes = 0U;
    pending_props_ = {};
    for (auto& buffer : props_vertex_buffers_) buffer.reset();
    for (auto& buffer : props_index_buffers_) buffer.reset();
    for (auto& buffer : props_traffic_buffers_) buffer.reset();
    std::fill(std::begin(props_buffer_revisions_), std::end(props_buffer_revisions_), 0);
    pending_debris_ = {};
    gpu_budget_controller_.reset();
    disaster_shake_ = {};
    disaster_wave_ = {};
    disaster_explosion_ = {};
    for (auto& buffer : debris_vertex_buffers_) buffer.reset();
    for (auto& buffer : debris_index_buffers_) buffer.reset();
    for (auto& buffer : debris_traffic_buffers_) buffer.reset();
    std::fill(std::begin(debris_buffer_revisions_), std::end(debris_buffer_revisions_), 0);
    pending_ui_ = {};
    index_count_ = 0;
    building_mesh_prototypes_.clear();
    building_mesh_catalog_hash_ = 0U;
    building_texture_slices_ = 0;
    building_texture_bytes_ = 0;
    road_texture_slices_ = 0;
    road_texture_bytes_ = 0;
    building_pipeline_state_.Reset();
    foliage_instance_pipeline_state_.Reset();
    foliage_instance_shadow_pipeline_state_.Reset();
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
    for (auto& buffer : light_constant_buffers_) buffer.reset();
    for (auto& buffer : terrain_shadow_coverage_buffers_) buffer.reset();
    terrain_material_field_.reset();
    terrain_material_field_empty_.reset();
    terrain_material_field_hash_=0U;
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    shadow_map_.Reset();
    static_shadow_map_.Reset();
    for (auto& key : shadow_cache_keys_) key.clear();
    shadow_dsv_heap_.Reset();
    static_shadow_dsv_heap_.Reset();
    pipeline_state_.Reset();
    authored_opaque_pipeline_state_.Reset();
    authored_glass_pipeline_state_.Reset();
    road_pipeline_state_.Reset();
    road_shadow_pipeline_state_.Reset();
    opaque_overlay_pipeline_state_.Reset();
    opaque_overlay_shadow_pipeline_state_.Reset();
    road_actor_pipeline_state_.Reset();
    road_actor_transparent_pipeline_state_.Reset();
    road_actor_shadow_pipeline_state_.Reset();
    road_actor_instance_pipeline_state_.Reset();
    road_actor_instance_transparent_pipeline_state_.Reset();
    road_actor_instance_shadow_pipeline_state_.Reset();
    preview_pipeline_state_.Reset();
    terrain_pipeline_state_.Reset();
    terrain_shadow_pipeline_state_.Reset();
    terrain_fallback_shadow_pipeline_state_.Reset();
    terrain_overview_pipeline_state_.Reset();
    terrain_fallback_pipeline_state_.Reset();
    terrain_water_pipeline_state_.Reset();
    terrain_detail_pipeline_state_.Reset();
    water_pipeline_state_.Reset();
    water_coverage_pipeline_state_.Reset();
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
