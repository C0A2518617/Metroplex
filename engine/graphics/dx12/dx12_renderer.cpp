#include "engine/graphics/virtual_material_union.h"
#include "engine/graphics/dx12/virtual_material_atlas_resources.h"
#include "engine/graphics/virtual_material_projection.h"
#include "engine/graphics/virtual_material_ranges.h"
#include "engine/graphics/gpu_work_reduction.h"
#include "engine/graphics/empty_pass_policy.h"
#include "engine/graphics/look_grade.h"
#include "engine/graphics/index_storage.h"
#include "engine/assets/bc7_image.h"
#include "engine/graphics/static_instance_visibility.h"
#include "engine/graphics/contiguous_mesh_visibility.h"
#include "engine/graphics/continuous_water_visibility.h"
#include "engine/graphics/metro_overview_surface_water.h"
#include "engine/graphics/transparent_ranges.h"
#include "shaders/parcel_material.h"
#include "shaders/vehicle_material.h"
#include "shaders/junction_signal_phase.h"
#include "shaders/retail_operations.h"
#include <atomic>
#include <bit>
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/vehicle_order_stock_guard.h"
#include "engine/graphics/day_night.h"
#include "engine/graphics/color_space.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/road_art_contract.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/street_lighting.h"
#include "engine/graphics/vehicle_headlights.h"
#include "engine/graphics/local_lamp_tiles.h"
#include "engine/graphics/forest_lod.h"
#include "engine/graphics/foliage_raster_indices.h"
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
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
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

std::vector<std::uint32_t> requested_texture_ids(const RoadRenderMesh& mesh) {
    std::unordered_set<std::uint32_t> ids;
    for (const auto& vertex : mesh.vertices) {
        const auto id = vertex.authored_texture_id & authored_texture_id_mask;
        if (id != 0U) ids.insert(id);
    }
    std::vector<std::uint32_t> result(ids.begin(),ids.end());
    std::sort(result.begin(), result.end());
    return result;
}

constexpr DXGI_FORMAT scene_color_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT ssao_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr std::size_t staged_road_allocation_limit = 2U;
constexpr std::size_t staged_road_creation_limit = 3U;
constexpr std::size_t staged_resource_creation_limit = 6U;
bool aerial_vehicle_coverage_enabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"METROPLEX_AERIAL_VEHICLE_COVERAGE", value, 2U) != 1U ||
            value[0] != L'0';
    }();
    return enabled;
}
bool max_distant_glass_enabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_MAX_DISTANT_GLASS", value, 2U);
        return validated_render_feature_enabled(length, value[0]);
    }();
    return enabled;
}
bool stable_shadow_snap_enabled() {
    std::array<wchar_t,3> value{};
    const auto length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_COARSE_SHADOW_SNAP",
        value.data(),static_cast<DWORD>(value.size()));
    return validated_render_feature_enabled(length,value[0]);
}

unsigned diagnostic_shadow_snap_step() {
    // Process-immutable so all caster preparation and draw paths use one grid.
    // Any absent/malformed value keeps the validated production step of 32.
    static const unsigned step=[] {
        wchar_t value[4]{};
        const auto length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_SHADOW_SNAP_STEP",value,4);
        return length==2U && value[0]==L'1' && value[1]==L'6' ? 16U : 32U;
    }();
    return step;
}

unsigned shadow_cache_snap_resolution(const RoadCamera& camera,unsigned viewport_height,
    unsigned map_resolution,bool low_materials,bool coarse) {
    if(coarse) return std::max(32U,map_resolution/diagnostic_shadow_snap_step());
    if(!low_materials)return map_resolution;
    const auto pixels=visual_detail_feature_pixels(.35,viewport_height,camera.distance,
        camera.vertical_fov,camera.world_height,camera.projection==CameraProjection::Perspective);
    // Keep world-space shadow texels aligned while allowing an aerial camera
    // to pan inside a larger light-space cell. Static geometry stays exact;
    // moving casters still refresh the live depth on every changed pose.
    return pixels>0.F&&pixels<=.71F?std::max(32U,map_resolution/16U):map_resolution/2U;
}

std::vector<StreetLampEmitter> collect_lamp_positions(const RoadRenderMesh& mesh) {
    return collect_street_lamp_emitters(mesh);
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
    // DEFAULT buffers are populated by uploads before drawing, just like a
    // recycled buffer from our pool. They do not need zero-initialized heaps.
    // Keep UPLOAD behavior unchanged, and fall back on older runtimes/drivers.
    Microsoft::WRL::ComPtr<ID3D12Device8> modern_device;
    const auto heap_flags=!description.cpu_visible && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&modern_device))) ?
        D3D12_HEAP_FLAG_CREATE_NOT_ZEROED : D3D12_HEAP_FLAG_NONE;
    auto allocation_result=device->CreateCommittedResource(&heap_properties,heap_flags,
        &resource_description,initial_state,nullptr,IID_PPV_ARGS(&resource_));
    if (heap_flags!=D3D12_HEAP_FLAG_NONE && (allocation_result==E_INVALIDARG || allocation_result==E_NOTIMPL))
        allocation_result=device->CreateCommittedResource(&heap_properties,D3D12_HEAP_FLAG_NONE,
            &resource_description,initial_state,nullptr,IID_PPV_ARGS(&resource_));
    Dx12Renderer::throw_if_failed(allocation_result,"CreateCommittedResource(buffer)");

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

Dx12Renderer::Dx12Renderer() = default;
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
    scene_extent_ = extent_;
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
    resource_description.Width = scene_extent_.width;
    resource_description.Height = scene_extent_.height;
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
    throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE,
        &resource_description, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear_value,
        IID_PPV_ARGS(&water_depth_copy_)), "CreateCommittedResource(opaque depth copy)");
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
    std::array<wchar_t,3> glass_cull_value{};
    const auto glass_cull_length=GetEnvironmentVariableW(L"METROPLEX_GLASS_RANGE_CULL",
        glass_cull_value.data(),static_cast<DWORD>(glass_cull_value.size()));
    glass_range_cull_=!(glass_cull_length==1U && glass_cull_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Glass range culling default=ON (explicit 0 disables): {}",
        glass_range_cull_);
    std::array<wchar_t,3> glass_collection_value{};
    const auto glass_collection_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_COLLECTION",
        glass_collection_value.data(),static_cast<DWORD>(glass_collection_value.size()));
    experimental_glass_collection_=!(glass_collection_length==1U && glass_collection_value[0]==L'0');
    wchar_t glass_blocks_value[2]{};
    const auto glass_blocks_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_BLOCKS",
        glass_blocks_value,static_cast<DWORD>(std::size(glass_blocks_value)));
    experimental_glass_blocks_=!(glass_blocks_length==1U && glass_blocks_value[0]==L'0');
    std::array<wchar_t,3> glass_bulk_validation_value{};
    const auto glass_bulk_validation_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_BULK_VALIDATION",
        glass_bulk_validation_value.data(),static_cast<DWORD>(glass_bulk_validation_value.size()));
    experimental_glass_bulk_validation_=!(glass_bulk_validation_length==1U && glass_bulk_validation_value[0]==L'0');
    std::array<wchar_t,3> glass_sort_cache_value{};
    const auto glass_sort_cache_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_SORT_CACHE",
        glass_sort_cache_value.data(),static_cast<DWORD>(glass_sort_cache_value.size()));
    experimental_glass_sort_cache_=!(glass_sort_cache_length==1U && glass_sort_cache_value[0]==L'0');
    wchar_t road_indirect_value[2]{};
    road_page_indirect_enabled_ =
        GetEnvironmentVariableW(L"METROPLEX_ROAD_PAGE_INDIRECT", road_indirect_value, 2U) != 1U ||
        road_indirect_value[0] != L'0';
    std::array<wchar_t,3> glass_indirect_value{};
    const auto glass_indirect_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_INDIRECT",
        glass_indirect_value.data(),static_cast<DWORD>(glass_indirect_value.size()));
    experimental_glass_indirect_=glass_indirect_length==1U && glass_indirect_value[0]==L'1';
    std::array<wchar_t,3> glass_far_value{};
    const auto glass_far_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_FAR_UNSORTED",
        glass_far_value.data(),static_cast<DWORD>(glass_far_value.size()));
    glass_far_unsorted_mode_=glass_far_length<glass_far_value.size() ?
        glass_far_unsorted_mode(std::wstring_view(glass_far_value.data(),glass_far_length)) :
        GlassFarUnsortedMode::disabled;
    std::array<wchar_t,64> glass_far_pixels_value{};
    const auto glass_far_pixels_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GLASS_FAR_PIXELS",
        glass_far_pixels_value.data(),static_cast<DWORD>(glass_far_pixels_value.size()));
    experimental_glass_far_pixels_=12.0;
    if (glass_far_pixels_length>0U && glass_far_pixels_length<glass_far_pixels_value.size()) {
        wchar_t* end=nullptr;
        const double pixels=std::wcstod(glass_far_pixels_value.data(),&end);
        if (end!=glass_far_pixels_value.data() && *end==L'\0' && std::isfinite(pixels))
            experimental_glass_far_pixels_=std::clamp(pixels,1.0,64.0);
    }
    std::array<wchar_t,3> dynamic_shadow_value{};
    const auto dynamic_shadow_length=GetEnvironmentVariableW(L"METROPLEX_DYNAMIC_SHADOW_CASCADE_LIMIT",
        dynamic_shadow_value.data(),static_cast<DWORD>(dynamic_shadow_value.size()));
    dynamic_shadow_cascade_limit_=!(dynamic_shadow_length==1U && dynamic_shadow_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Dynamic shadow cascade limit default=ON (explicit 0 disables): {}",
        dynamic_shadow_cascade_limit_);
    std::array<wchar_t,3> dynamic_resolution_value{};
    const auto dynamic_resolution_length=GetEnvironmentVariableW(L"METROPLEX_DYNAMIC_RESOLUTION",
        dynamic_resolution_value.data(),static_cast<DWORD>(dynamic_resolution_value.size()));
    dynamic_resolution_enabled_=!(dynamic_resolution_length==1U && dynamic_resolution_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Dynamic 3D resolution default=ON (explicit 0 disables): {}",
        dynamic_resolution_enabled_);
    static_assert(shadow_cascade_count_ == sun_shadow_cascade_count);
    std::array<wchar_t,3> raster_value{};
    const auto raster_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_RASTER_SHADOW_COPY",
        raster_value.data(),static_cast<DWORD>(raster_value.size()));
    experimental_raster_shadow_copy_=raster_length==1U && raster_value[0]==L'1';
    core::log_format(core::LogLevel::Info,"Experimental raster shadow copy requested: {}",
        experimental_raster_shadow_copy_);
    // Diagnostic A/B: 0 replays original indices through both colour passes.
    std::array<wchar_t,3> overlay_ranges_value{};
    const auto overlay_ranges_length=GetEnvironmentVariableW(L"METROPLEX_OVERLAY_PASS_RANGES",
        overlay_ranges_value.data(),static_cast<DWORD>(overlay_ranges_value.size()));
    overlay_pass_range_bypass_=overlay_ranges_length==1U && overlay_ranges_value[0]==L'0';
    core::log_format(core::LogLevel::Info,"Overlay pass bins bypass={}",overlay_pass_range_bypass_);
    std::array<wchar_t,3> seasonal_value{};
    const auto seasonal_length=GetEnvironmentVariableW(L"METROPLEX_SEASONAL_LIGHT",
        seasonal_value.data(),static_cast<DWORD>(seasonal_value.size()));
    seasonal_light_=!(seasonal_length==1U && seasonal_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Seasonal clear-weather light default=ON (explicit 0 disables): {}",
        seasonal_light_);
    std::array<wchar_t,3> sea_plane_value{};
    const auto sea_plane_length=GetEnvironmentVariableW(L"METROPLEX_SEA_PLANE",
        sea_plane_value.data(),static_cast<DWORD>(sea_plane_value.size()));
    sea_plane_enabled_=!(sea_plane_length==1U && sea_plane_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Sea-level water surface default=ON (explicit 0 disables): {}",
        sea_plane_enabled_);
    std::array<wchar_t,3> actor_glass_value{};
    const auto actor_glass_length=GetEnvironmentVariableW(L"METROPLEX_ACTOR_GLASS_SLICE",
        actor_glass_value.data(),static_cast<DWORD>(actor_glass_value.size()));
    actor_glass_slice_=!(actor_glass_length==1U && actor_glass_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Actor transparent glass-slice default=ON (explicit 0 disables): {}",
        actor_glass_slice_);
    std::array<wchar_t,3> partial_copy_value{};
    const auto partial_copy_length=GetEnvironmentVariableW(L"METROPLEX_PARTIAL_SHADOW_COPY",
        partial_copy_value.data(),static_cast<DWORD>(partial_copy_value.size()));
    partial_shadow_copy_=!(partial_copy_length==1U && partial_copy_value[0]==L'0');
    core::log_format(core::LogLevel::Info,"Reduced-cascade raster shadow copy default=ON (explicit 0 disables): {}",
        partial_shadow_copy_);
    const auto diagnostic_enabled=[](const wchar_t* name) {
        std::array<wchar_t,3> value{};
        const auto length=GetEnvironmentVariableW(name,value.data(),static_cast<DWORD>(value.size()));
        return validated_render_feature_enabled(length,value[0]);
    };
    experimental_static_shadow_bind_=diagnostic_enabled(L"METROPLEX_EXPERIMENTAL_STATIC_SHADOW_BIND");
    experimental_visible_water_=diagnostic_enabled(L"METROPLEX_EXPERIMENTAL_VISIBLE_WATER");
    std::array<wchar_t,3> water_range_value{};
    const auto water_range_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_WATER_RANGE_CULL",
        water_range_value.data(),static_cast<DWORD>(water_range_value.size()));
    experimental_water_range_cull_=validated_render_feature_enabled(water_range_length,water_range_value[0]);
    frame_static_shadow_source_=false;
    core::log_format(core::LogLevel::Info,"Empty-pass defaults=ON (explicit 0 disables): static_shadow_bind={} visible_water={}",
        experimental_static_shadow_bind_,experimental_visible_water_);
    for (auto& key : shadow_cache_keys_) key.clear();
    live_shadow_valid_.fill(false);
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
        &description, D3D12_RESOURCE_STATE_COPY_SOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear_value,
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
    rtv_heap_description.NumDescriptors = 12U;
    throw_if_failed(device_->CreateDescriptorHeap(&rtv_heap_description,
        IID_PPV_ARGS(&post_process_rtv_heap_)), "CreateDescriptorHeap(post-process RTV)");
    post_process_rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC srv_heap_description{};
    srv_heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srv_heap_description.NumDescriptors = 14U;
    srv_heap_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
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
    create_target(scene_color_format, scene_extent_.width, scene_extent_.height, scene_clear,
        hdr_scene_target_, "CreateCommittedResource(HDR scene target)");
    create_target(scene_color_format, scene_extent_.width, scene_extent_.height, scene_clear,
        water_scene_copy_, "CreateCommittedResource(water opaque scene copy)");
    const auto ao_width = std::max(1U, (scene_extent_.width + 1U) / 2U);
    const auto ao_height = std::max(1U, (scene_extent_.height + 1U) / 2U);
    create_target(ssao_format, ao_width, ao_height, ao_clear, ssao_target_,
        "CreateCommittedResource(half-resolution SSAO target)");
    // A depth-tested reprojection of visible opaque land, independent of the
    // original camera's water ray-march range. Holes retain the sky fallback.
    try {
        constexpr float reflection_clear[]{0,0,0,0};
        create_target(scene_color_format,ao_width,ao_height,reflection_clear,
            lake_reflection_target_,"CreateCommittedResource(lake reflection)");
        D3D12_DESCRIPTOR_HEAP_DESC lake_dsv{};
        lake_dsv.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;lake_dsv.NumDescriptors=1U;
        throw_if_failed(device_->CreateDescriptorHeap(&lake_dsv,IID_PPV_ARGS(&lake_reflection_dsv_heap_)),
            "CreateDescriptorHeap(lake reflection depth)");
        D3D12_RESOURCE_DESC lake_depth{};
        lake_depth.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        lake_depth.Width=ao_width;lake_depth.Height=ao_height;lake_depth.DepthOrArraySize=1U;
        lake_depth.MipLevels=1U;lake_depth.Format=DXGI_FORMAT_D32_FLOAT;
        lake_depth.SampleDesc.Count=1U;lake_depth.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE depth_clear{};depth_clear.Format=DXGI_FORMAT_D32_FLOAT;
        depth_clear.DepthStencil.Depth=1.0F;
        throw_if_failed(device_->CreateCommittedResource(&heap_properties,D3D12_HEAP_FLAG_NONE,
            &lake_depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,&depth_clear,IID_PPV_ARGS(&lake_reflection_depth_)),
            "CreateCommittedResource(lake reflection depth)");
        device_->CreateDepthStencilView(lake_reflection_depth_.Get(),nullptr,
            lake_reflection_dsv_heap_->GetCPUDescriptorHandleForHeapStart());
        lake_reflection_grid_step_=2U*std::max(1U,(std::max(scene_extent_.width,scene_extent_.height)+1919U)/1920U);
        const auto columns=(scene_extent_.width-1U+lake_reflection_grid_step_-1U)/lake_reflection_grid_step_+1U;
        const auto rows=(scene_extent_.height-1U+lake_reflection_grid_step_-1U)/lake_reflection_grid_step_+1U;
        std::vector<std::uint32_t> indices;
        indices.reserve(static_cast<std::size_t>(columns-1U)*(rows-1U)*6U);
        for(std::uint32_t y=0;y+1U<rows;++y)for(std::uint32_t x=0;x+1U<columns;++x) {
            const auto a=y*columns+x,b=a+1U,c=a+columns,d=c+1U;
            indices.insert(indices.end(),{a,b,c,c,b,d});
        }
        lake_reflection_index_count_=static_cast<std::uint32_t>(indices.size());
        if(!indices.empty())lake_reflection_grid_=std::make_unique<Dx12Buffer>(device_.Get(),
            rhi::BufferDesc{indices.size()*sizeof(std::uint32_t),true},std::as_bytes(std::span(indices)));
    } catch(const std::exception& error) {
        lake_reflection_target_.Reset();lake_reflection_depth_.Reset();lake_reflection_dsv_heap_.Reset();
        lake_reflection_grid_.reset();lake_reflection_index_count_=0U;
        core::log_format(core::LogLevel::Warning,"Lake reflection unavailable; retaining sky: {}",error.what());
    }
    for (auto& target : temporal_targets_) {
        create_target(scene_color_format, scene_extent_.width, scene_extent_.height, scene_clear,
            target, "CreateCommittedResource(temporal scene target)");
    }
    const auto bloom_half_width = std::max(1U, (scene_extent_.width + 1U) / 2U);
    const auto bloom_half_height = std::max(1U, (scene_extent_.height + 1U) / 2U);
    const auto bloom_quarter_width = std::max(1U, (scene_extent_.width + 3U) / 4U);
    const auto bloom_quarter_height = std::max(1U, (scene_extent_.height + 3U) / 4U);
    constexpr float bloom_clear[]{0.0F, 0.0F, 0.0F, 1.0F};
    create_target(scene_color_format, bloom_half_width, bloom_half_height, bloom_clear,
        bloom_half_target_, "CreateCommittedResource(half-resolution bloom target)");
    create_target(scene_color_format, bloom_quarter_width, bloom_quarter_height, bloom_clear,
        bloom_quarter_target_, "CreateCommittedResource(quarter-resolution bloom target)");
    std::array<wchar_t,3> ground_air_value{};
    const auto ground_air_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_GROUND_AIR_LUT",
        ground_air_value.data(),static_cast<DWORD>(ground_air_value.size()));
    experimental_ground_air_lut_=validated_render_feature_enabled(ground_air_length,ground_air_value[0]);
    core::log_format(core::LogLevel::Info,"Ground air LUT default=ON (explicit 0 disables) requested={}",experimental_ground_air_lut_);
    ground_air_lut_target_.Reset();
    if(experimental_ground_air_lut_) {
        try { create_target(scene_color_format,512U,288U,bloom_clear,ground_air_lut_target_,
            "CreateCommittedResource(ground air LUT)"); }
        catch(const std::exception& error) {
            ground_air_lut_target_.Reset();
            core::log_format(core::LogLevel::Warning,"Ground air LUT unavailable; retaining original: {}",error.what());
        }
    }

    std::array<wchar_t,3> cloud_value{},cloud_scale_value{};
    const auto cloud_value_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT",
        cloud_value.data(),static_cast<DWORD>(cloud_value.size()));
    experimental_cloud_volume_lut_=validated_render_feature_enabled(cloud_value_length,cloud_value[0]);
    cloud_volume_scale_=GetEnvironmentVariableW(L"METROPLEX_CLOUD_VOLUME_SCALE",
        cloud_scale_value.data(),static_cast<DWORD>(cloud_scale_value.size()))==1U && cloud_scale_value[0]==L'2' ? 2U : 4U;
    cloud_volume_width_=std::max(1U,(scene_extent_.width+cloud_volume_scale_-1U)/cloud_volume_scale_);
    cloud_volume_height_=std::max(1U,(scene_extent_.height+cloud_volume_scale_-1U)/cloud_volume_scale_);
    cloud_volume_lut_target_.Reset();
    if(experimental_cloud_volume_lut_)try {
        create_target(scene_color_format,cloud_volume_width_,cloud_volume_height_,bloom_clear,
            cloud_volume_lut_target_,"CreateCommittedResource(cloud volume LUT)");
    } catch(const std::exception& error) {
        cloud_volume_lut_target_.Reset();
        core::log_format(core::LogLevel::Warning,"Cloud volume LUT unavailable; retaining original: {}",error.what());
    }
    core::log_format(core::LogLevel::Info,"Cloud volume LUT default=ON (explicit 0 disables) requested={} scale={} target={}",
        experimental_cloud_volume_lut_,cloud_volume_scale_,cloud_volume_lut_target_.Get()!=nullptr);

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

    if(ground_air_lut_target_) {
        auto ground_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        ground_rtv.ptr+=static_cast<SIZE_T>(9U)*post_process_rtv_descriptor_size_;
        device_->CreateRenderTargetView(ground_air_lut_target_.Get(),nullptr,ground_rtv);
    }

    if(cloud_volume_lut_target_) {
        auto cloud_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        cloud_rtv.ptr+=static_cast<SIZE_T>(10U)*post_process_rtv_descriptor_size_;
        device_->CreateRenderTargetView(cloud_volume_lut_target_.Get(),nullptr,cloud_rtv);
    }
    if(lake_reflection_target_) {
        auto lake_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        lake_rtv.ptr+=static_cast<SIZE_T>(11U)*post_process_rtv_descriptor_size_;
        device_->CreateRenderTargetView(lake_reflection_target_.Get(),nullptr,lake_rtv);
    }

    const auto write_srv = [&](ID3D12Resource* resource, DXGI_FORMAT format,
        D3D12_CPU_DESCRIPTOR_HANDLE& descriptor) {
        D3D12_SHADER_RESOURCE_VIEW_DESC description{};
        description.Format = format;
        description.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        description.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        description.Texture2D.MipLevels = 1U;
        description.Texture2D.PlaneSlice = format==DXGI_FORMAT_X32_TYPELESS_G8X24_UINT ? 1U : 0U;
        device_->CreateShaderResourceView(resource, &description, descriptor);
        descriptor.ptr += post_process_srv_descriptor_size_;
    };
    for (std::size_t current = 0U; current < post_process_srv_heaps_.size(); ++current) {
        const bool direct = current == std::size(temporal_targets_);
        auto srv = post_process_srv_heaps_[current]->GetCPUDescriptorHandleForHeapStart();
        write_srv(hdr_scene_target_.Get(), scene_color_format, srv);
        write_srv(depth_buffer_.Get(), DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, srv);
        write_srv(ssao_target_.Get(), ssao_format, srv);
        write_srv(direct ? nullptr : temporal_targets_[1U - current].Get(), scene_color_format, srv);
        write_srv(direct ? hdr_scene_target_.Get() : temporal_targets_[current].Get(), scene_color_format, srv);
        write_srv(bloom_half_target_.Get(), scene_color_format, srv);
        write_srv(bloom_quarter_target_.Get(), scene_color_format, srv);
        write_srv(photo_prepared_target_.Get(), scene_color_format, srv);
        write_srv(photo_far_target_.Get(), scene_color_format, srv);
        write_srv(photo_near_target_.Get(), scene_color_format, srv);
        write_srv(depth_buffer_.Get(), DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, srv);
        write_srv(ground_air_lut_target_.Get(), scene_color_format, srv);
        write_srv(cloud_volume_lut_target_.Get(), scene_color_format, srv);
        write_srv(lake_reflection_target_.Get(), scene_color_format, srv);
    }
    temporal_history_valid_ = false;
    write_scene_sampling_descriptors();
}

void Dx12Renderer::update_photo_resources() {
    // Keep the shared targets while the miniature setting is on, including
    // when its altitude fade temporarily reaches zero. Crossing the fade
    // boundary must not drain the GPU and reallocate three textures.
    const bool wanted = photo_effects_[1] > 0.0F ||
        (visual_tuning_.get(VisualTuningId::TiltShift)>.5F &&
         visual_tuning_.get(VisualTuningId::TiltShiftStrength)>0.F);
    if (wanted == static_cast<bool>(photo_prepared_target_)) return;
    // Both descriptor heaps and targets may still be read by the other frame.
    // This wait happens only when changing lens/miniature settings, never per frame.
    wait_idle();
    std::array<ComPtr<ID3D12Resource>*, 3> targets{
        &photo_prepared_target_, &photo_far_target_, &photo_near_target_};
    auto rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(6U) * post_process_rtv_descriptor_size_;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto& target = *targets[i];
        target.Reset();
        if (wanted) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = i == 0 ? scene_extent_.width : std::max(1U, (scene_extent_.width + 1U) / 2U);
            desc.Height = i == 0 ? scene_extent_.height : std::max(1U, (scene_extent_.height + 1U) / 2U);
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = scene_color_format;
            desc.SampleDesc.Count = 1;
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = scene_color_format;
            clear.Color[3] = 1.0F;
            throw_if_failed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear,
                IID_PPV_ARGS(&target)), "CreateCommittedResource(lazy DOF)");
            device_->CreateRenderTargetView(target.Get(), nullptr, rtv);
        }
        rtv.ptr += post_process_rtv_descriptor_size_;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = scene_color_format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        for (auto& descriptors : post_process_srv_heaps_) {
            auto handle = descriptors->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += (7U + i) * post_process_srv_descriptor_size_;
            device_->CreateShaderResourceView(target.Get(), &srv, handle);
        }
    }
}

void Dx12Renderer::set_native_glass_timing_enabled(bool enabled) noexcept {
    native_glass_timing_enabled_=enabled;
}
std::optional<Dx12Renderer::NativeGlassGpuTiming> Dx12Renderer::take_native_glass_gpu_timing() noexcept {
    return std::exchange(native_glass_resolved_timing_,std::nullopt);
}

void Dx12Renderer::set_native_glass_enabled(bool enabled) noexcept {
    native_glass_enabled_=enabled;
    if(!enabled){native_glass_ready_=false;native_glass_last_safe_valid_=false;native_glass_snapshot_ready_=false;native_glass_safe_snapshot_valid_=false;}
}
void Dx12Renderer::set_native_glass_toolbar(const NativeGlassToolbar& v) noexcept {
    native_glass_multi_=false;native_glass_snapshot_ready_=false;native_glass_safe_snapshot_valid_=false;
    // Explicit clear (hidden/theme/opt-out/resize epoch) must never leave a plate ghost.
    if(!v.enabled){native_glass_last_safe_valid_=false;native_glass_ready_=false;native_glass_toolbar_=v;native_glass_snapshot_={};native_glass_updated_={};return;}
    const auto& p=native_glass_toolbar_;
    if(v.serial<p.serial)return;
    const bool same=v.enabled==p.enabled && v.x==p.x && v.y==p.y &&
        v.width==p.width && v.height==p.height && v.radius==p.radius &&
        v.clip_left==p.clip_left && v.clip_top==p.clip_top &&
        v.clip_right==p.clip_right && v.clip_bottom==p.clip_bottom &&
        v.hover==p.hover && v.pressed==p.pressed &&
        v.viewport_width==p.viewport_width && v.viewport_height==p.viewport_height;
    if(v.serial==p.serial && !same){native_glass_ready_=false;native_glass_last_safe_valid_=false;native_glass_toolbar_.enabled=false;return;}
    if(v.serial!=p.serial || !same)native_glass_ready_=false;
    native_glass_toolbar_=v;
    native_glass_updated_=std::chrono::steady_clock::now();
    if(!native_glass_geometry_valid())native_glass_last_safe_valid_=false;
}
bool Dx12Renderer::native_glass_surface_valid(const NativeGlassSurface& t) const noexcept {
    const std::array<float,12> f{t.x,t.y,t.width,t.height,t.radius,t.clip_left,t.clip_top,t.clip_right,t.clip_bottom,t.hover,t.pressed,t.opacity};
    for(const auto v:f)if(!std::isfinite(v))return false;
    return t.enabled && t.id && t.serial && extent_.width && extent_.height &&
        t.viewport_width==extent_.width && t.viewport_height==extent_.height &&
        t.width>=1 && t.height>=1 && t.width<=extent_.width*4.F && t.height<=extent_.height*4.F &&
        t.radius>=0 && t.clip_left>=0 && t.clip_top>=0 && t.clip_right<=extent_.width && t.clip_bottom<=extent_.height &&
        std::max(t.x,t.clip_left)<std::min(t.x+t.width,t.clip_right) &&
        std::max(t.y,t.clip_top)<std::min(t.y+t.height,t.clip_bottom) &&
        t.hover>=0 && t.hover<=1 && t.pressed>=0 && t.pressed<=1 && t.opacity>=0 && t.opacity<=1;
}
void Dx12Renderer::set_native_glass_surfaces(const NativeGlassSnapshot& v) noexcept {
    const auto reject=[&] { native_glass_snapshot_ready_=false;native_glass_safe_snapshot_valid_=false;native_glass_snapshot_.count=0; };
    native_glass_multi_=true;native_glass_last_safe_valid_=false;
    if(v.count==0 && v.serial==0){native_glass_snapshot_={};native_glass_toolbar_={};native_glass_updated_={};reject();return;}
    if(v.serial<native_glass_snapshot_.serial)return;
    if(v.count>NativeGlassSnapshot::capacity || !v.serial || v.viewport_width!=extent_.width || v.viewport_height!=extent_.height){reject();return;}
    // Same-serial heartbeats may refresh only byte-for-field identical metadata.
    const auto equal=[](const NativeGlassSurface& a,const NativeGlassSurface& b) {
        return a.enabled==b.enabled && a.x==b.x && a.y==b.y && a.width==b.width && a.height==b.height &&
            a.radius==b.radius && a.clip_left==b.clip_left && a.clip_top==b.clip_top && a.clip_right==b.clip_right && a.clip_bottom==b.clip_bottom &&
            a.hover==b.hover && a.pressed==b.pressed && a.serial==b.serial && a.viewport_width==b.viewport_width && a.viewport_height==b.viewport_height &&
            a.id==b.id && a.parent_id==b.parent_id && a.z_order==b.z_order && a.opacity==b.opacity && a.reduced_motion==b.reduced_motion &&
            a.high_contrast==b.high_contrast && a.reduce_transparency==b.reduce_transparency;
    };
    bool same=v.count==native_glass_snapshot_.count && v.viewport_width==native_glass_snapshot_.viewport_width && v.viewport_height==native_glass_snapshot_.viewport_height;
    for(std::uint32_t i=0;i<v.count;++i) {
        if(!native_glass_surface_valid(v.surfaces[i])){reject();return;}
        for(std::uint32_t j=0;j<i;++j)if(v.surfaces[i].id==v.surfaces[j].id){reject();return;}
        if(i && v.surfaces[i].z_order<v.surfaces[i-1].z_order){reject();return;}
        if(i<native_glass_snapshot_.count)same=same && equal(v.surfaces[i],native_glass_snapshot_.surfaces[i]);
    }
    if(v.serial==native_glass_snapshot_.serial && !same){reject();return;}
    if(!same || v.serial!=native_glass_snapshot_.serial)native_glass_snapshot_ready_=false;
    native_glass_snapshot_=v;native_glass_updated_=std::chrono::steady_clock::now();
    // Full replacement clears removed/hidden geometry immediately; never union stale regions.
    if(!same)native_glass_safe_snapshot_valid_=false;
    native_glass_toolbar_=v.count?static_cast<const NativeGlassToolbar&>(v.surfaces[0]):NativeGlassToolbar{};
}
bool Dx12Renderer::native_glass_surfaces_ready() const noexcept {
    return native_glass_multi_ && native_glass_snapshot_ready_ && native_glass_geometry_valid() && native_glass_drawn_snapshot_serial_==native_glass_snapshot_.serial;
}
Dx12Renderer::NativeGlassSurfacesFrameProof Dx12Renderer::native_glass_surfaces_frame_proof() const noexcept {
    auto p=native_glass_surfaces_proof_;p.observed_completed_fence=fence_?fence_->GetCompletedValue():0;
    p.completed=p.submitted && p.submitted_fence && p.observed_completed_fence!=std::numeric_limits<std::uint64_t>::max() && p.observed_completed_fence>=p.submitted_fence;
    return p;
}
bool Dx12Renderer::native_glass_geometry_valid() const noexcept {
    if(native_glass_multi_) {
        if(!native_glass_enabled_ || !native_glass_snapshot_.count || native_glass_snapshot_.viewport_width!=extent_.width || native_glass_snapshot_.viewport_height!=extent_.height ||
            std::chrono::steady_clock::now()-native_glass_updated_>std::chrono::milliseconds(300))return false;
        for(std::uint32_t i=0;i<native_glass_snapshot_.count;++i)if(!native_glass_surface_valid(native_glass_snapshot_.surfaces[i]))return false;
        return true;
    }
    const auto& t=native_glass_toolbar_;
    if(!native_glass_enabled_ || !t.enabled || !t.serial ||
        !extent_.width || !extent_.height || t.viewport_width!=extent_.width || t.viewport_height!=extent_.height ||
        std::chrono::steady_clock::now()-native_glass_updated_>std::chrono::milliseconds(300))return false;
    const std::array<float,11> f{t.x,t.y,t.width,t.height,t.radius,t.clip_left,t.clip_top,t.clip_right,t.clip_bottom,t.hover,t.pressed};
    for(const auto v:f)if(!std::isfinite(v))return false;
    return t.x>=0 && t.y>=0 && t.width>=8 && t.height>=8 &&
        t.x+t.width<=extent_.width && t.y+t.height<=extent_.height &&
        t.radius>=0 && t.clip_left>=0 && t.clip_top>=0 &&
        t.clip_right<=extent_.width && t.clip_bottom<=extent_.height &&
        std::max(t.x,t.clip_left)<std::min(t.x+t.width,t.clip_right) &&
        std::max(t.y,t.clip_top)<std::min(t.y+t.height,t.clip_bottom) &&
        t.hover>=0 && t.hover<=1 && t.pressed>=0 && t.pressed<=1;
}
bool Dx12Renderer::native_glass_toolbar_ready() const noexcept {
    return native_glass_ready_ && native_glass_geometry_valid() &&
        native_glass_drawn_serial_==native_glass_toolbar_.serial;
}
Dx12Renderer::NativeGlassFrameProof Dx12Renderer::native_glass_frame_proof() const noexcept {
    auto proof=native_glass_frame_proof_;
    proof.observed_completed_fence=fence_?fence_->GetCompletedValue():0;
    proof.completed=proof.submitted && proof.submitted_fence!=0 &&
        proof.observed_completed_fence!=std::numeric_limits<std::uint64_t>::max() &&
        proof.observed_completed_fence>=proof.submitted_fence;
    return proof;
}
void Dx12Renderer::release_native_glass_resources() noexcept {
    native_glass_ready_=false;native_glass_drawn_serial_=0;native_glass_attempted_=false;
    native_glass_last_safe_valid_=false;native_glass_frame_proof_={};
    native_glass_safe_snapshot_valid_=false;native_glass_snapshot_ready_=false;native_glass_surfaces_proof_={};
    native_glass_tone_target_.Reset();native_glass_blur_target_.Reset();
    native_glass_rtv_heap_.Reset();native_glass_srv_heap_.Reset();
    native_glass_root_.Reset();native_glass_blur_pso_.Reset();native_glass_composite_pso_.Reset();
}
bool Dx12Renderer::ensure_native_glass_resources() noexcept {
    if(native_glass_composite_pso_)return true;
    if(native_glass_attempted_ || !device_)return false;
    native_glass_attempted_=true;
    try {
        const auto dir=executable_directory()/"shaders";
        const auto vs=read_binary_file(dir/"post_process_vs.cso");
        const auto blur=read_binary_file(dir/"native_glass_blur_ps.cso");
        const auto composite=read_binary_file(dir/"native_glass_composite_ps.cso");
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=2;
        throw_if_failed(device_->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&native_glass_rtv_heap_)),"native glass RTV heap");
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        throw_if_failed(device_->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&native_glass_srv_heap_)),"native glass SRV heap");
        const auto rtv_step=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        const auto srv_step=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto rtv=native_glass_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        auto srv=native_glass_srv_heap_->GetCPUDescriptorHandleForHeapStart();
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
        const auto target=[&](std::uint32_t w,std::uint32_t h,ComPtr<ID3D12Resource>& resource){
            D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;
            d.DepthOrArraySize=1;d.MipLevels=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.SampleDesc.Count=1;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            throw_if_failed(device_->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&resource)),"native glass GPU target");
            device_->CreateRenderTargetView(resource.Get(),nullptr,rtv);rtv.ptr+=rtv_step;
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=d.Format;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;
            device_->CreateShaderResourceView(resource.Get(),&view,srv);srv.ptr+=srv_step;
        };
        target(extent_.width,extent_.height,native_glass_tone_target_);
        target(std::max(1U,(extent_.width+3U)/4U),std::max(1U,(extent_.height+3U)/4U),native_glass_blur_target_);
        D3D12_DESCRIPTOR_RANGE range{};range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;range.NumDescriptors=2;
        range.OffsetInDescriptorsFromTableStart=D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;parameters[0].DescriptorTable={1,&range};
        parameters[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;parameters[1].Constants={0,0,16};
        parameters[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;sampler.MaxLOD=D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rd{};rd.NumParameters=2;rd.pParameters=parameters;rd.NumStaticSamplers=1;rd.pStaticSamplers=&sampler;
        ComPtr<ID3DBlob> blob,errors;
        throw_if_failed(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&errors),"native glass root serialize");
        throw_if_failed(pipeline_cache_.create_root(device_.Get(),0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&native_glass_root_)),"native glass root");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC ps{};ps.pRootSignature=native_glass_root_.Get();ps.VS={vs.data(),vs.size()};
        ps.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;ps.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;ps.RasterizerState.DepthClipEnable=TRUE;
        ps.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;ps.SampleMask=UINT_MAX;
        ps.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;ps.NumRenderTargets=1;ps.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;ps.SampleDesc.Count=1;
        ps.PS={blur.data(),blur.size()};throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&ps,IID_PPV_ARGS(&native_glass_blur_pso_)),"native glass blur PSO");
        auto& blend=ps.BlendState.RenderTarget[0];blend.BlendEnable=TRUE;
        blend.SrcBlend=D3D12_BLEND_SRC_ALPHA;blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;blend.BlendOp=D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        ps.PS={composite.data(),composite.size()};throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&ps,IID_PPV_ARGS(&native_glass_composite_pso_)),"native glass composite PSO");
        return true;
    } catch (...) {
        release_native_glass_resources();native_glass_attempted_=true;
        try { core::log(core::LogLevel::Warning,"Native glass unavailable; retaining ordinary tone-map and CSS fallback"); } catch (...) {}
        return false;
    }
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
    texture_range.NumDescriptors = 14U;
    texture_range.BaseShaderRegister = 0U;
    texture_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1U;
    parameters[0].DescriptorTable.pDescriptorRanges = &texture_range;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // A frame-local CBV leaves room for lens controls without exceeding the
    // 64 DWORD root signature limit. Each swapchain slot is fence-protected.
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].Descriptor.ShaderRegister = 0U;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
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
    throw_if_failed(pipeline_cache_.create_root(device_.Get(),0U, serialized_root->GetBufferPointer(),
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
    lake_reflection_pipeline_.Reset();
    try {
        const auto lake_vs=read_binary_file(shader_directory/"lake_reflection_vs.cso");
        const auto lake_ps=read_binary_file(shader_directory/"lake_reflection_ps.cso");
        auto lake_description=description;
        lake_description.VS={lake_vs.data(),lake_vs.size()};lake_description.PS={lake_ps.data(),lake_ps.size()};
        lake_description.RTVFormats[0]=scene_color_format;
        lake_description.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        lake_description.DepthStencilState.DepthEnable=TRUE;
        lake_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        lake_description.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&lake_description,
            IID_PPV_ARGS(&lake_reflection_pipeline_)),"CreateGraphicsPipelineState(lake reflection)");
    } catch(const std::exception& error) {
        core::log_format(core::LogLevel::Warning,"Lake reflection pipeline unavailable: {}",error.what());
    }
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&ssao_pipeline_state_)), "CreateGraphicsPipelineState(SSAO)");
    description.PS = {temporal_shader.data(), temporal_shader.size()};
    description.RTVFormats[0] = scene_color_format;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&temporal_pipeline_state_)), "CreateGraphicsPipelineState(temporal resolve)");
    temporal_perspective_pipeline_state_.Reset();
    std::array<wchar_t,3> perspective_value{};
    const auto perspective_value_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_PERSPECTIVE_TEMPORAL",
        perspective_value.data(),static_cast<DWORD>(perspective_value.size()));
    experimental_perspective_temporal_=validated_render_feature_enabled(perspective_value_length,perspective_value[0]);
    if(experimental_perspective_temporal_) {
        try {
            const auto perspective_shader=read_binary_file(shader_directory/"temporal_perspective_ps.cso");
            auto perspective_description=description;
            perspective_description.PS={perspective_shader.data(),perspective_shader.size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&perspective_description,
                IID_PPV_ARGS(&temporal_perspective_pipeline_state_)),"CreateGraphicsPipelineState(perspective temporal resolve)");
        } catch(const std::exception& error) {
            temporal_perspective_pipeline_state_.Reset();
            core::log_format(core::LogLevel::Warning,"Perspective temporal unavailable; retaining generic resolve: {}",error.what());
        }
    }
    core::log_format(core::LogLevel::Info,"Perspective temporal default=ON (explicit 0 disables) requested={} ready={}",
        experimental_perspective_temporal_,temporal_perspective_pipeline_state_.Get()!=nullptr);

    description.PS = {bloom_extract_shader.data(), bloom_extract_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&bloom_extract_pipeline_state_)), "CreateGraphicsPipelineState(bloom extract)");
    description.PS = {bloom_downsample_shader.data(), bloom_downsample_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&bloom_downsample_pipeline_state_)), "CreateGraphicsPipelineState(bloom downsample)");
    description.PS = {photo_prepare_shader.data(), photo_prepare_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&photo_prepare_pipeline_state_)), "CreateGraphicsPipelineState(photo prepare)");
    description.PS = {photo_bokeh_shader.data(), photo_bokeh_shader.size()};
    description.NumRenderTargets = 2U;
    description.RTVFormats[1] = scene_color_format;
    description.BlendState.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&photo_bokeh_pipeline_state_)), "CreateGraphicsPipelineState(photo bokeh layers)");
    description.NumRenderTargets = 1U;
    description.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
    description.PS = {tone_map_shader.data(), tone_map_shader.size()};
    description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
        IID_PPV_ARGS(&tone_map_pipeline_state_)), "CreateGraphicsPipelineState(tone map)");
    tone_map_normal_pipeline_state_.Reset();
    std::array<wchar_t,3> normal_composite_value{};
    const auto normal_composite_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_NORMAL_COMPOSITE",
        normal_composite_value.data(),static_cast<DWORD>(normal_composite_value.size()));
    experimental_normal_composite_=validated_render_feature_enabled(normal_composite_length,normal_composite_value[0]);
    if(experimental_normal_composite_) {
        try {
            const auto shader=read_binary_file(shader_directory/"tone_map_normal_ps.cso");
            auto normal_description=description;
            normal_description.PS={shader.data(),shader.size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&normal_description,
                IID_PPV_ARGS(&tone_map_normal_pipeline_state_)),"CreateGraphicsPipelineState(normal tone map)");
        } catch(const std::exception& error) {
            tone_map_normal_pipeline_state_.Reset();
            core::log_format(core::LogLevel::Warning,"Normal tone map unavailable; retaining generic: {}",error.what());
        }
    }
    ground_air_lut_pipeline_state_.Reset(); tone_map_ground_air_pipeline_state_.Reset();
    if(experimental_ground_air_lut_ && ground_air_lut_target_) {
        try {
            const auto lut=read_binary_file(shader_directory/"ground_air_lut_ps.cso");
            const auto composite=read_binary_file(shader_directory/"tone_map_ground_air_ps.cso");
            auto lut_description=description;
            lut_description.RTVFormats[0]=scene_color_format;
            lut_description.PS={lut.data(),lut.size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&lut_description,
                IID_PPV_ARGS(&ground_air_lut_pipeline_state_)),"CreateGraphicsPipelineState(ground air LUT)");
            auto composite_description=description;
            composite_description.PS={composite.data(),composite.size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&composite_description,
                IID_PPV_ARGS(&tone_map_ground_air_pipeline_state_)),"CreateGraphicsPipelineState(ground air composite)");
        } catch(const std::exception& error) {
            ground_air_lut_pipeline_state_.Reset(); tone_map_ground_air_pipeline_state_.Reset();
            core::log_format(core::LogLevel::Warning,"Ground air LUT PSO unavailable; retaining original: {}",error.what());
        }
    }
    cloud_volume_lut_pipeline_.Reset();tone_map_cloud_pipeline_.Reset();tone_map_normal_cloud_pipeline_.Reset();
    tone_map_ground_air_cloud_pipeline_.Reset();photo_prepare_cloud_pipeline_.Reset();
    if(experimental_cloud_volume_lut_ && cloud_volume_lut_target_)try {
        // Publish all five PSOs only when every consumer and generator exists.
        const char* names[]={"cloud_volume_lut_ps.cso","tone_map_cloud_ps.cso",
            "tone_map_normal_cloud_ps.cso","tone_map_ground_air_cloud_ps.cso","photo_prepare_cloud_ps.cso"};
        std::array<ComPtr<ID3D12PipelineState>,5> ready;
        for(unsigned i=0;i<5;++i) {
            const auto shader=read_binary_file(shader_directory/names[i]);
            auto variant=description;variant.PS={shader.data(),shader.size()};
            variant.RTVFormats[0]=(i==0 || i==4) ? scene_color_format : DXGI_FORMAT_R8G8B8A8_UNORM;
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&variant,IID_PPV_ARGS(&ready[i])),
                "CreateGraphicsPipelineState(cloud volume variant)");
        }
        cloud_volume_lut_pipeline_=std::move(ready[0]);tone_map_cloud_pipeline_=std::move(ready[1]);
        tone_map_normal_cloud_pipeline_=std::move(ready[2]);tone_map_ground_air_cloud_pipeline_=std::move(ready[3]);
        photo_prepare_cloud_pipeline_=std::move(ready[4]);
    } catch(const std::exception& error) {
        core::log_format(core::LogLevel::Warning,"Cloud volume LUT pipelines unavailable; retaining original: {}",error.what());
    }
    core::log_format(core::LogLevel::Info,"Cloud volume LUT pipelines ready={}",cloud_volume_lut_pipeline_.Get()!=nullptr);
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
    const auto overview_road_pixel_shader = read_binary_file(shader_directory / "overview_road_ps.cso");
    const auto authored_opaque_pixel_shader = read_binary_file(
        shader_directory / "authored_opaque_ps.cso");
    const auto aerial_authored_pixel_shader = read_binary_file(shader_directory / "aerial_authored_ps.cso");
    const auto authored_light_pixel_shader = read_binary_file(shader_directory / "authored_opaque_light_ps.cso");
    const auto aerial_authored_light_pixel_shader = read_binary_file(shader_directory / "aerial_authored_light_ps.cso");
    const auto aerial_building_detail_pixel_shader = read_binary_file(shader_directory / "aerial_building_detail_ps.cso");
    const auto authored_prepass_shader = read_binary_file(shader_directory / "authored_prepass_ps.cso");
    const auto aerial_authored_prepass_shader = read_binary_file(shader_directory / "aerial_authored_prepass_ps.cso");
    const auto aerial_glass_pixel_shader = read_binary_file(shader_directory / "aerial_glass_ps.cso");
    const auto aerial_actor_pixel_shader = read_binary_file(shader_directory / "aerial_actor_ps.cso");
    const auto aerial_vehicle_coverage_shader = read_binary_file(shader_directory / "aerial_vehicle_coverage_ps.cso");
    const auto stock_actor_vertex_shader = read_binary_file(shader_directory / "aerial_actor_vs.cso");
    const auto aerial_actor_transparent_shader = read_binary_file(shader_directory / "aerial_actor_transparent_ps.cso");
    const auto opaque_overlay_pixel_shader = read_binary_file(
        shader_directory / "opaque_overlay_ps.cso");
    const auto opaque_overlay_depth_shader = read_binary_file(
        shader_directory / "opaque_overlay_depth_ps.cso");
    const auto transparent_overlay_pixel_shader = read_binary_file(
        shader_directory / "transparent_overlay_ps.cso");
    const auto glazing_pixel_shader = read_binary_file(shader_directory / "authored_glazing_ps.cso");
    const auto photo_glazing_pixel_shader = read_binary_file(shader_directory / "authored_glazing_photo_ps.cso");
    const auto foliage_depth_shader = read_binary_file(shader_directory / "foliage_depth_ps.cso");

    D3D12_ROOT_PARAMETER camera_parameter{};
    camera_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    camera_parameter.Constants.ShaderRegister = 0;
    camera_parameter.Constants.RegisterSpace = 0;
    camera_parameter.Constants.Num32BitValues = 20;
    camera_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE texture_ranges[5]{};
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
    texture_ranges[3].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_ranges[3].NumDescriptors=1U;
    texture_ranges[3].BaseShaderRegister=11U;
    texture_ranges[3].OffsetInDescriptorsFromTableStart=D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    texture_ranges[4].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture_ranges[4].NumDescriptors = TexturePoolRuntime::descriptor_count;
    texture_ranges[4].BaseShaderRegister = 24U;
    texture_ranges[4].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[12]{}; parameters[0] = camera_parameter;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; parameters[1].DescriptorTable.NumDescriptorRanges = 5; parameters[1].DescriptorTable.pDescriptorRanges = texture_ranges; parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[2].Constants.ShaderRegister = 1; parameters[2].Constants.Num32BitValues = 1; parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[3].Constants.ShaderRegister = 2; parameters[3].Constants.Num32BitValues = 11; parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[4].Descriptor.ShaderRegister = 3;
    parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[5].Descriptor.ShaderRegister = 4U;
    parameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[6].Constants.ShaderRegister = 4U;
    parameters[6].Constants.Num32BitValues = 3U;
    parameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[7].Descriptor.ShaderRegister = 5U;
    parameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[8].Descriptor.ShaderRegister = 6U;
    parameters[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[9].Descriptor.ShaderRegister = 10U;
    parameters[9].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_DESCRIPTOR_RANGE terrain_material_range{};
    terrain_material_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    terrain_material_range.NumDescriptors=3U;
    terrain_material_range.BaseShaderRegister=12U;
    parameters[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[10].DescriptorTable={1U,&terrain_material_range};
    parameters[10].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[11].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[11].Descriptor.ShaderRegister=5U;
    parameters[11].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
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
    throw_if_failed(pipeline_cache_.create_root(device_.Get(),0, serialized_root->GetBufferPointer(), serialized_root->GetBufferSize(), IID_PPV_ARGS(&root_signature_)), "CreateRootSignature");

    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ROAD_PROFILE", 0, DXGI_FORMAT_R32_UINT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ROAD_FLAGS", 0, DXGI_FORMAT_R32_UINT, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"ASSET_MATERIAL", 0, DXGI_FORMAT_R32_UINT, 0, 44, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"AUTHORED_TEXTURE_ID",0,DXGI_FORMAT_R32_UINT,0,48,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&shadow_description,
        IID_PPV_ARGS(&road_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(road shadow)");
    // Optional experiment: ordinary receivers keep the original SampleCmp path.
    // Missing shader assets or a rejected PSO leave the exact texture copy active.
    shadow_depth_copy_pipeline_state_.Reset();
    if(experimental_raster_shadow_copy_ || partial_shadow_copy_) {
        try {
            const auto copy_vs=read_binary_file(shader_directory/"shadow_depth_copy_vs.cso");
            const auto copy_ps=read_binary_file(shader_directory/"shadow_depth_copy_ps.cso");
            auto copy_description=shadow_description;
            copy_description.InputLayout={nullptr,0U};
            copy_description.VS={copy_vs.data(),copy_vs.size()};
            copy_description.PS={copy_ps.data(),copy_ps.size()};
            copy_description.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;
            copy_description.RasterizerState.DepthBias=0;
            copy_description.RasterizerState.DepthBiasClamp=0.0F;
            copy_description.RasterizerState.SlopeScaledDepthBias=0.0F;
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&copy_description,
                IID_PPV_ARGS(&shadow_depth_copy_pipeline_state_)),
                "CreateGraphicsPipelineState(raster shadow copy)");
            core::log_format(core::LogLevel::Info,"Experimental raster shadow copy PSO ready");
        } catch(const std::exception& error) {
            shadow_depth_copy_pipeline_state_.Reset();
            core::log_format(core::LogLevel::Warning,"Raster shadow copy unavailable; using texture copy: {}",error.what());
        }
    }
    auto culled_road_shadow_description = shadow_description;
    culled_road_shadow_description.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&culled_road_shadow_description,
        IID_PPV_ARGS(&road_shadow_culled_pipeline_state_)),
        "CreateGraphicsPipelineState(culled road shadow)");
    auto opaque_overlay_shadow_description=shadow_description;
    opaque_overlay_shadow_description.PS={opaque_overlay_depth_shader.data(),
        opaque_overlay_depth_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &opaque_overlay_shadow_description,
        IID_PPV_ARGS(&opaque_overlay_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(opaque dynamic overlay shadow)");
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&pipeline_description, IID_PPV_ARGS(&pipeline_state_)), "CreateGraphicsPipelineState");
    if(wind_hdr_v1_enabled_) {
        const auto wind_vs=read_binary_file(shader_directory/"wind_hdr_v1_vs.cso");
        const auto wind_ps=read_binary_file(shader_directory/"wind_hdr_v1_ps.cso");
        std::vector<D3D12_INPUT_ELEMENT_DESC> wind_inputs(std::begin(input_elements),std::end(input_elements));
        wind_inputs.push_back({"EMISSION_HDR_V",1,DXGI_FORMAT_R32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0});
        auto wind_description=pipeline_description;
        wind_description.InputLayout={wind_inputs.data(),static_cast<UINT>(wind_inputs.size())};
        wind_description.VS={wind_vs.data(),wind_vs.size()};
        wind_description.PS={wind_ps.data(),wind_ps.size()};
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&wind_description,
            IID_PPV_ARGS(&wind_hdr_v1_pipeline_state_)),"CreateGraphicsPipelineState(wind HDRv1 normal opaque)");
    }
    auto authored_opaque_description=pipeline_description;
    authored_opaque_description.PS={authored_opaque_pixel_shader.data(),
        authored_opaque_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&authored_opaque_description,
        IID_PPV_ARGS(&authored_opaque_pipeline_state_)),
        "CreateGraphicsPipelineState(authored opaque)");
    auto authored_opaque_culled_description = authored_opaque_description;
    authored_opaque_culled_description.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&authored_opaque_culled_description,
        IID_PPV_ARGS(&authored_opaque_culled_pipeline_state_)),
        "CreateGraphicsPipelineState(authored opaque backface cull)");
    auto aerial_authored_description=authored_opaque_description;
    aerial_authored_description.PS={aerial_authored_pixel_shader.data(),aerial_authored_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_authored_description,
        IID_PPV_ARGS(&aerial_authored_pipeline_state_)),"CreateGraphicsPipelineState(aerial authored)");
    auto aerial_authored_culled_description=aerial_authored_description;
    aerial_authored_culled_description.RasterizerState.CullMode=D3D12_CULL_MODE_BACK;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_authored_culled_description,
        IID_PPV_ARGS(&aerial_authored_culled_pipeline_state_)),"CreateGraphicsPipelineState(aerial authored culled)");
    std::array<D3D12_GRAPHICS_PIPELINE_STATE_DESC,4> authored_light_descriptions{
        authored_opaque_description,authored_opaque_culled_description,
        aerial_authored_description,aerial_authored_culled_description};
    for(std::size_t slot=0U;slot<authored_light_descriptions.size();++slot) {
        auto& description=authored_light_descriptions[slot];
        const auto& shader=slot>=2U ? aerial_authored_light_pixel_shader : authored_light_pixel_shader;
        description.PS={shader.data(),shader.size()};
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
            IID_PPV_ARGS(&authored_light_pipeline_states_[slot])),"CreateGraphicsPipelineState(authored opaque light)");
    }
    std::array<wchar_t,3> building_light_value{};
    const auto building_light_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_BUILDING_LIGHT_SHADER",
        building_light_value.data(),static_cast<DWORD>(building_light_value.size()));
    building_light_shader_override_=building_light_length==1U && building_light_value[0]==L'1' ? 1 :
        building_light_length==1U && building_light_value[0]==L'0' ? 0 : -1;
    core::log_format(core::LogLevel::Info,"Building light shader mode={} (exact 0=full, 1=light; otherwise budget tier>=2 or material_scale<0.5)",
        building_light_shader_override_==1 ? "light" : building_light_shader_override_==0 ? "full" : "budget");
    std::array<wchar_t,3> building_prepass_value{};
    const auto building_prepass_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_BUILDING_DEPTH_PREPASS",
        building_prepass_value.data(),static_cast<DWORD>(building_prepass_value.size()));
    // On by default (a 9,600 population city: opaque building colour 273 -> 203 ms of GPU on the 7530U; frozen
    // frames differ from the non-prepass image in 1 of 2 million pixels). Only the exact value "0" disables it.
    building_depth_prepass_enabled_=!(building_prepass_length==1U && building_prepass_value[0]==L'0');
    std::array<D3D12_GRAPHICS_PIPELINE_STATE_DESC,4> authored_prepass_descriptions{};
    const auto create_authored_prepass=[&](const D3D12_GRAPHICS_PIPELINE_STATE_DESC& colour,std::size_t slot) {
        auto& depth=authored_prepass_descriptions[slot];
        depth=colour;
        const auto& shader=slot>=2U ? aerial_authored_prepass_shader : authored_prepass_shader;
        depth.PS={shader.data(),shader.size()};
        for(auto& target:depth.BlendState.RenderTarget) {
            target.BlendEnable=FALSE;
            target.LogicOpEnable=FALSE;
            target.RenderTargetWriteMask=0U;
        }
        depth.RasterizerState.DepthBias=1;
        depth.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        // Retain the colour stencil test, but leave all stencil ownership to
        // the colour pass. Current authored PSOs have stencil disabled.
        auto& stencil=depth.DepthStencilState;
        stencil.StencilWriteMask=0U;
        stencil.FrontFace.StencilFailOp=stencil.FrontFace.StencilDepthFailOp=
            stencil.FrontFace.StencilPassOp=D3D12_STENCIL_OP_KEEP;
        stencil.BackFace.StencilFailOp=stencil.BackFace.StencilDepthFailOp=
            stencil.BackFace.StencilPassOp=D3D12_STENCIL_OP_KEEP;
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&depth,
            IID_PPV_ARGS(&authored_prepass_pipeline_states_[slot])),"CreateGraphicsPipelineState(authored depth prepass)");
    };
    create_authored_prepass(authored_opaque_description,0U);
    create_authored_prepass(authored_opaque_culled_description,1U);
    create_authored_prepass(aerial_authored_description,2U);
    create_authored_prepass(aerial_authored_culled_description,3U);
    core::log_format(core::LogLevel::Info,"Experimental building depth prepass enabled={} (default OFF; exact 1 enables)",
        building_depth_prepass_enabled_);
    constexpr D3D12_INPUT_ELEMENT_DESC foliage_instance_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"AUTHORED_TEXTURE_ID",0,DXGI_FORMAT_R32_UINT,0,48,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&foliage_description,
        IID_PPV_ARGS(&foliage_instance_pipeline_state_)),
        "CreateGraphicsPipelineState(instanced foliage)");
    std::array<wchar_t,3> foliage_prepass_value{};
    const auto foliage_prepass_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_FOLIAGE_PREPASS",
        foliage_prepass_value.data(),static_cast<DWORD>(foliage_prepass_value.size()));
    foliage_prepass_enabled_=validated_render_feature_enabled(foliage_prepass_length,foliage_prepass_value[0]);
    std::array<wchar_t,3> unlimited_budget_value{};
    const auto unlimited_budget_length=GetEnvironmentVariableW(L"METROPLEX_UNLIMITED_GPU_BUDGET",
        unlimited_budget_value.data(),static_cast<DWORD>(unlimited_budget_value.size()));
    unlimited_gpu_budget_=unlimited_budget_length>0 && unlimited_budget_value[0]==L'1';
    const auto foliage_prepass_shader=read_binary_file(shader_directory/"foliage_prepass_ps.cso");
    const auto create_foliage_prepass_pair=[&](const D3D12_GRAPHICS_PIPELINE_STATE_DESC& colour,std::size_t slot) {
        auto depth=colour;
        depth.PS={foliage_prepass_shader.data(),foliage_prepass_shader.size()};
        for(auto& target:depth.BlendState.RenderTarget)target.RenderTargetWriteMask=0U;
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&depth,
            IID_PPV_ARGS(&foliage_prepass_pipeline_states_[slot])),"CreateGraphicsPipelineState(foliage prepass)");
        auto shaded=colour;
        shaded.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&shaded,
            IID_PPV_ARGS(&foliage_after_prepass_pipeline_states_[slot])),"CreateGraphicsPipelineState(foliage after prepass)");
    };
    create_foliage_prepass_pair(foliage_description,0U);
    auto foliage_shadow_description = shadow_description;
    foliage_shadow_description.InputLayout = foliage_description.InputLayout;
    foliage_shadow_description.VS = foliage_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&foliage_shadow_description,
        IID_PPV_ARGS(&foliage_instance_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(instanced foliage shadow)");
    const auto billboard_shader=read_binary_file(shader_directory/"foliage_billboard_vs.cso");
    const auto billboard_pixel_shader=read_binary_file(shader_directory/"foliage_billboard_ps.cso");
    std::vector<D3D12_INPUT_ELEMENT_DESC> billboard_elements(std::begin(foliage_instance_elements),
        std::end(foliage_instance_elements));
    billboard_elements.push_back({"INSTANCE_CROWN",0,DXGI_FORMAT_R32G32B32A32_FLOAT,3,0,
        D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1});
    billboard_elements.push_back({"INSTANCE_TINT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,3,16,
        D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1});
    auto billboard_description=foliage_description;
    billboard_description.InputLayout={billboard_elements.data(),static_cast<UINT>(billboard_elements.size())};
    billboard_description.VS={billboard_shader.data(),billboard_shader.size()};
    billboard_description.PS={billboard_pixel_shader.data(),billboard_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&billboard_description,
        IID_PPV_ARGS(&foliage_billboard_pipeline_state_)),"CreateGraphicsPipelineState(foliage silhouette)");
    create_foliage_prepass_pair(billboard_description,1U);
    auto billboard_shadow_description=foliage_shadow_description;
    billboard_shadow_description.InputLayout=billboard_description.InputLayout;
    billboard_shadow_description.VS=billboard_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&billboard_shadow_description,
        IID_PPV_ARGS(&foliage_billboard_shadow_pipeline_state_)),"CreateGraphicsPipelineState(foliage silhouette shadow)");
    auto water_description = pipeline_description;
    water_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(), &water_description,
        IID_PPV_ARGS(&water_pipeline_state_)), "CreateGraphicsPipelineState(water reflection)");
    std::array<wchar_t,3> water_predication_value{};
    const auto water_predication_value_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_WATER_PREDICATION",
        water_predication_value.data(),static_cast<DWORD>(water_predication_value.size()));
    experimental_water_predication_=validated_render_feature_enabled(water_predication_value_length,water_predication_value[0]);
    water_query_pending_.fill(false);
    water_query_last_visible_=false;
    std::array<wchar_t,3> water_query_frequency{};
    water_query_every_frame_=GetEnvironmentVariableW(L"METROPLEX_WATER_QUERY_EVERY_FRAME",
        water_query_frequency.data(),static_cast<DWORD>(water_query_frequency.size()))==1U && water_query_frequency[0]==L'1';
    if(experimental_water_predication_) {
        try {
            auto query_description=water_description;
            // Same VS, depth function, bias and culling as the actual water.
            // Null PS omits pixel discards, giving a conservative visible set.
            query_description.PS={};
            query_description.BlendState.RenderTarget[0].RenderTargetWriteMask=0U;
            query_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            query_description.DepthStencilState.StencilWriteMask=0U;
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&query_description,
                IID_PPV_ARGS(&water_query_pipeline_state_)),"CreateGraphicsPipelineState(water visibility query)");
            D3D12_QUERY_HEAP_DESC heap{};heap.Type=D3D12_QUERY_HEAP_TYPE_OCCLUSION;heap.Count=frame_count;
            throw_if_failed(device_->CreateQueryHeap(&heap,IID_PPV_ARGS(&water_query_heap_)),"CreateQueryHeap(water visibility)");
            D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            buffer.Width=sizeof(std::uint64_t);buffer.Height=1U;buffer.DepthOrArraySize=1U;buffer.MipLevels=1U;
            buffer.SampleDesc.Count=1U;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES properties{};properties.Type=D3D12_HEAP_TYPE_DEFAULT;
            for(auto& predicate:water_predicate_buffers_)
                throw_if_failed(device_->CreateCommittedResource(&properties,D3D12_HEAP_FLAG_NONE,&buffer,
                    D3D12_RESOURCE_STATE_PREDICATION,nullptr,IID_PPV_ARGS(&predicate)),"Create water predicate buffer");
            properties.Type=D3D12_HEAP_TYPE_READBACK;buffer.Width=frame_count*sizeof(std::uint64_t);
            throw_if_failed(device_->CreateCommittedResource(&properties,D3D12_HEAP_FLAG_NONE,&buffer,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&water_query_readback_)),"Create water query readback");
        } catch(const std::exception& error) {
            water_query_pipeline_state_.Reset();water_query_heap_.Reset();water_query_readback_.Reset();
            for(auto& predicate:water_predicate_buffers_)predicate.Reset();
            core::log_format(core::LogLevel::Warning,"Water predication unavailable; retaining unconditional water: {}",error.what());
        }
    }
    core::log_format(core::LogLevel::Info,"Water predication default=ON (explicit 0 disables; visible probe interval=16 unless EVERY_FRAME=1) requested={} ready={}",
        experimental_water_predication_,water_query_pipeline_state_.Get()!=nullptr);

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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&water_coverage,
        IID_PPV_ARGS(&water_coverage_pipeline_state_)),
        "CreateGraphicsPipelineState(resident water coverage)");
    // Road geometry is already separated from terrain by the height contract.
    // This buffer also holds poles and wires. Slope bias displaced their depth
    // far from their visible surface, corrupting reconstructed local lighting.
    // The geometry height contract supplies separation from the terrain.
    pipeline_description.RasterizerState.DepthBias = 0;
    pipeline_description.RasterizerState.DepthBiasClamp = 0.0F;
    pipeline_description.RasterizerState.SlopeScaledDepthBias = 0.0F;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&road_pipeline_state_)),
        "CreateGraphicsPipelineState(road height contract)");
    auto overview_road_description = pipeline_description;
    overview_road_description.PS = {overview_road_pixel_shader.data(), overview_road_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &overview_road_description, IID_PPV_ARGS(&overview_road_pipeline_state_)),
        "CreateGraphicsPipelineState(overview road)");
    pipeline_description.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    pipeline_description.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    pipeline_description.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    pipeline_description.PS = {opaque_overlay_pixel_shader.data(),
        opaque_overlay_pixel_shader.size()};
    auto reactive_overlay_description=pipeline_description;
    const auto mark_temporal_reactive = [](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
        auto& stencil=desc.DepthStencilState;
        stencil.StencilEnable=TRUE;
        stencil.StencilReadMask=16U;
        stencil.StencilWriteMask=16U;
        stencil.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,
            D3D12_STENCIL_OP_REPLACE,D3D12_COMPARISON_FUNC_ALWAYS};
        stencil.BackFace=stencil.FrontFace;
    };
    mark_temporal_reactive(reactive_overlay_description);
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &reactive_overlay_description, IID_PPV_ARGS(&opaque_overlay_pipeline_state_)),
        "CreateGraphicsPipelineState(opaque overlay reflection guide)");
    auto aerial_building_detail_description=reactive_overlay_description;
    aerial_building_detail_description.PS={aerial_building_detail_pixel_shader.data(),
        aerial_building_detail_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &aerial_building_detail_description, IID_PPV_ARGS(&aerial_building_detail_pipeline_state_)),
        "CreateGraphicsPipelineState(aerial building details)");
    constexpr D3D12_INPUT_ELEMENT_DESC actor_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"AUTHORED_TEXTURE_ID",0,DXGI_FORMAT_R32_UINT,0,48,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TRAFFIC",0,DXGI_FORMAT_R8_UINT,1,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"POSITION",1,DXGI_FORMAT_R32G32B32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}
    };
    auto actor_description = pipeline_description;
    mark_temporal_reactive(actor_description);
    actor_description.InputLayout = {actor_elements, static_cast<UINT>(std::size(actor_elements))};
    actor_description.VS = {road_actor_vertex_shader.data(), road_actor_vertex_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &actor_description, IID_PPV_ARGS(&road_actor_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated road actors)");
    auto actor_shadow_description = opaque_overlay_shadow_description;
    actor_shadow_description.InputLayout = actor_description.InputLayout;
    actor_shadow_description.VS = actor_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &actor_shadow_description, IID_PPV_ARGS(&road_actor_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated road actor shadow)");
    constexpr D3D12_INPUT_ELEMENT_DESC actor_instance_elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_PROFILE",0,DXGI_FORMAT_R32_UINT,0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ROAD_FLAGS",0,DXGI_FORMAT_R32_UINT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"ASSET_MATERIAL",0,DXGI_FORMAT_R32_UINT,0,44,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"AUTHORED_TEXTURE_ID",0,DXGI_FORMAT_R32_UINT,0,48,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&actor_instance_description,
        IID_PPV_ARGS(&road_actor_instance_pipeline_state_)),"CreateGraphicsPipelineState(instanced road actors)");
    auto aerial_actor_description=actor_instance_description;
    aerial_actor_description.PS={aerial_actor_pixel_shader.data(),aerial_actor_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_actor_description,
        IID_PPV_ARGS(&aerial_actor_pipeline_state_)),"CreateGraphicsPipelineState(aerial actors)");
    auto aerial_vehicle_coverage=aerial_actor_description;
    aerial_vehicle_coverage.PS={aerial_vehicle_coverage_shader.data(),aerial_vehicle_coverage_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_vehicle_coverage,
        IID_PPV_ARGS(&aerial_vehicle_coverage_pipeline_state_)),"CreateGraphicsPipelineState(aerial vehicle coverage)");
    aerial_vehicle_coverage.VS={stock_actor_vertex_shader.data(),stock_actor_vertex_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_vehicle_coverage,
        IID_PPV_ARGS(&stock_vehicle_coverage_pipeline_state_)),"CreateGraphicsPipelineState(stock vehicle coverage)");
    auto actor_instance_shadow=actor_shadow_description;
    actor_instance_shadow.InputLayout=actor_instance_description.InputLayout;
    actor_instance_shadow.VS=actor_instance_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&actor_instance_shadow,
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&preview_pipeline_state_)),
        "CreateGraphicsPipelineState(alpha preview)");
    auto authored_glass_description=pipeline_description;
    authored_glass_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&authored_glass_description,
        IID_PPV_ARGS(&authored_glass_pipeline_state_)),
        "CreateGraphicsPipelineState(authored clear glazing)");
    auto aerial_glass_description=authored_glass_description;
    aerial_glass_description.PS={aerial_glass_pixel_shader.data(),aerial_glass_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_glass_description,
        IID_PPV_ARGS(&aerial_glass_pipeline_state_)),"CreateGraphicsPipelineState(aerial glazing)");
    auto tinted_glass_description=authored_glass_description;
    tinted_glass_description.PS={glazing_pixel_shader.data(),glazing_pixel_shader.size()};
    tinted_glass_description.BlendState.RenderTarget[0].SrcBlend=D3D12_BLEND_ONE;
    tinted_glass_description.BlendState.RenderTarget[0].DestBlend=D3D12_BLEND_SRC1_COLOR;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&tinted_glass_description,
        IID_PPV_ARGS(&tinted_glass_pipeline_state_)),
        "CreateGraphicsPipelineState(coloured clear glazing)");
    auto photo_glass_description=tinted_glass_description;
    photo_glass_description.PS={photo_glazing_pixel_shader.data(),photo_glazing_pixel_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&photo_glass_description,
        IID_PPV_ARGS(&photo_glass_pipeline_state_)),
        "CreateGraphicsPipelineState(photo clear glazing)");
    auto actor_transparent_description = pipeline_description;
    actor_transparent_description.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    actor_transparent_description.InputLayout = actor_description.InputLayout;
    actor_transparent_description.VS = actor_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &actor_transparent_description, IID_PPV_ARGS(&road_actor_transparent_pipeline_state_)),
        "CreateGraphicsPipelineState(interpolated transparent road actors)");
    auto actor_instance_transparent=actor_transparent_description;
    actor_instance_transparent.InputLayout=actor_instance_description.InputLayout;
    actor_instance_transparent.VS=actor_instance_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&actor_instance_transparent,
        IID_PPV_ARGS(&road_actor_instance_transparent_pipeline_state_)),"CreateGraphicsPipelineState(instanced transparent actors)");
    auto aerial_actor_transparent=actor_instance_transparent;
    aerial_actor_transparent.PS={aerial_actor_transparent_shader.data(),aerial_actor_transparent_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_actor_transparent,
        IID_PPV_ARGS(&aerial_actor_transparent_pipeline_state_)),"CreateGraphicsPipelineState(aerial transparent actors)");
    aerial_actor_description.VS={stock_actor_vertex_shader.data(),stock_actor_vertex_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_actor_description,
        IID_PPV_ARGS(&stock_actor_pipeline_state_)),"CreateGraphicsPipelineState(stock aerial actors)");
    aerial_actor_transparent.VS=aerial_actor_description.VS;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&aerial_actor_transparent,
        IID_PPV_ARGS(&stock_actor_transparent_pipeline_state_)),"CreateGraphicsPipelineState(stock aerial transparent actors)");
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&overview_overlay_pipeline_state_)),
        "CreateGraphicsPipelineState(overview overlay)");
    // Only the input storage/VS changes. Reuse the exact original pixel,
    // blending, depth and shadow contracts for every authored-tile pass.
    const auto dictionary_vs=read_binary_file(shader_directory/"tile_dictionary_vs.cso");
    const auto shared_shape_vs=read_binary_file(shader_directory/"tile_shared_shape_vs.cso");
    constexpr D3D12_INPUT_ELEMENT_DESC dictionary_inputs[]{
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TILE_ATTRIBUTE",0,DXGI_FORMAT_R32_UINT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
    tile_dictionary_pipelines_.clear();
    tile_shared_shape_pipelines_.clear();
    const auto make_dictionary_pipeline=[&](ID3D12PipelineState* original,
        D3D12_GRAPHICS_PIPELINE_STATE_DESC description) {
        description.InputLayout={dictionary_inputs,static_cast<UINT>(std::size(dictionary_inputs))};
        description.VS={dictionary_vs.data(),dictionary_vs.size()};
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
            IID_PPV_ARGS(&tile_dictionary_pipelines_[original])),"CreateGraphicsPipelineState(lossless tile dictionary)");
        description.InputLayout={nullptr,0};
        description.VS={shared_shape_vs.data(),shared_shape_vs.size()};
        throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description,
            IID_PPV_ARGS(&tile_shared_shape_pipelines_[original])),"CreateGraphicsPipelineState(shared tile shapes)");
    };
    make_dictionary_pipeline(road_shadow_pipeline_state_.Get(),shadow_description);
    make_dictionary_pipeline(authored_opaque_pipeline_state_.Get(),authored_opaque_description);
    make_dictionary_pipeline(authored_opaque_culled_pipeline_state_.Get(),authored_opaque_culled_description);
    make_dictionary_pipeline(aerial_authored_pipeline_state_.Get(),aerial_authored_description);
    make_dictionary_pipeline(aerial_authored_culled_pipeline_state_.Get(),aerial_authored_culled_description);
    for(std::size_t slot=0U;slot<authored_light_pipeline_states_.size();++slot)
        make_dictionary_pipeline(authored_light_pipeline_states_[slot].Get(),authored_light_descriptions[slot]);
    for(std::size_t slot=0U;slot<authored_prepass_pipeline_states_.size();++slot)
        make_dictionary_pipeline(authored_prepass_pipeline_states_[slot].Get(),authored_prepass_descriptions[slot]);
    make_dictionary_pipeline(aerial_glass_pipeline_state_.Get(),aerial_glass_description);
    make_dictionary_pipeline(authored_glass_pipeline_state_.Get(),authored_glass_description);
    make_dictionary_pipeline(tinted_glass_pipeline_state_.Get(),tinted_glass_description);
    make_dictionary_pipeline(photo_glass_pipeline_state_.Get(),photo_glass_description);
    make_dictionary_pipeline(overview_overlay_pipeline_state_.Get(),pipeline_description);
    core::log(core::LogLevel::Info, "DirectX 12 indexed road pipeline initialized");
}

void Dx12Renderer::create_terrain_pipeline() {
    core::log_format(core::LogLevel::Info,"Stable shadow snap default=ON (explicit 0 disables) requested={} texel_step={} (default 32; explicit 16 restores prior grid); resolution-phase and cinema gates retained",
        stable_shadow_snap_enabled(),diagnostic_shadow_snap_step());
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "terrain_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "terrain_ps.cso");
    terrain_normal_pipelines_.clear();
    terrain_material_pipelines_.clear();
    std::array<wchar_t,3> cache_value{};
    const auto cache_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",
        cache_value.data(),static_cast<DWORD>(cache_value.size()));
    terrain_material_cache_enabled_=validated_render_feature_enabled(cache_length,cache_value[0]);
    std::vector<std::byte> material_read_shader,material_write_shader;
    if(terrain_material_cache_enabled_) {
        try {
            material_read_shader=read_binary_file(shader_directory/"terrain_material_read_ps.cso");
            material_write_shader=read_binary_file(shader_directory/"terrain_material_write_ps.cso");
        } catch(const std::exception& error) {
            material_read_shader.clear();material_write_shader.clear();
            core::log_format(core::LogLevel::Warning,"Terrain material cache unavailable; original material retained: {}",error.what());
        }
    }
    std::array<wchar_t,3> specialized_value{};
    const auto specialized_value_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN",
        specialized_value.data(),static_cast<DWORD>(specialized_value.size()));
    experimental_specialized_terrain_=validated_render_feature_enabled(specialized_value_length,specialized_value[0]);
    std::vector<std::byte> normal_pixel_shader;
    if(experimental_specialized_terrain_) {
        try {normal_pixel_shader=read_binary_file(shader_directory/"terrain_normal_ps.cso");}
        catch(const std::exception& error) {
            core::log_format(core::LogLevel::Warning,"Specialized terrain unavailable; retaining generic shader: {}",error.what());
        }
    }
    std::array<wchar_t,3> atlas_value{};
    const auto atlas_value_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",
        atlas_value.data(),static_cast<DWORD>(atlas_value.size()));
    D3D12_FEATURE_DATA_ARCHITECTURE1 architecture{};
    const bool unified_memory = SUCCEEDED(device_->CheckFeatureSupport(
        D3D12_FEATURE_ARCHITECTURE1, &architecture, sizeof(architecture))) && architecture.UMA;
    virtual_material_enabled_=validated_render_feature_enabled(atlas_value_length,atlas_value[0]);
    native_edited_terrain_on_uma_=atlas_value_length==0 && unified_memory;
    std::array<wchar_t,3> density_value{};
    const auto density_length=GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_SCREEN_DENSITY",
        density_value.data(),static_cast<DWORD>(density_value.size()));
    virtual_material_screen_density_=validated_render_feature_enabled(density_length,density_value[0]);
    virtual_material_pipelines_.clear();virtual_material_mip_pipeline_.Reset();
    std::array<std::vector<std::byte>,5> virtual_shaders;
    if(virtual_material_enabled_)try {
        const char* names[]={"terrain_virtual_bake_vs.cso","terrain_virtual_bake_ps.cso","terrain_virtual_resident_ps.cso",
            "terrain_virtual_fullscreen_vs.cso","terrain_virtual_resident_mip_ps.cso"};
        const char* packed_names[]={"terrain_virtual_bake_vs.cso","terrain_virtual_packed_bake_ps.cso","terrain_virtual_packed_resident_ps.cso",
            "terrain_virtual_fullscreen_vs.cso","terrain_virtual_packed_resident_mip_ps.cso"};
        const char* compact_names[]={"terrain_virtual_bake_vs.cso","terrain_virtual_compact_bake_ps.cso","terrain_virtual_compact_resident_ps.cso",
            "terrain_virtual_fullscreen_vs.cso","terrain_virtual_compact_resident_mip_ps.cso"};
        for(unsigned i=0;i<5;++i)virtual_shaders[i]=read_binary_file(shader_directory/
            (VirtualMaterialAtlasResources::compact()?compact_names[i]:VirtualMaterialAtlasResources::packed_normal()?packed_names[i]:names[i]));
    } catch(const std::exception& error) {
        virtual_material_enabled_=false;
        core::log_format(core::LogLevel::Warning,"Virtual material unavailable; original retained: {}",error.what());
    }
    core::log_format(core::LogLevel::Info,
        "Virtual material resident unified_memory={} enabled={} native_edited_terrain={} color_mip_bytes={} max_fills={}",
        unified_memory,virtual_material_enabled_,native_edited_terrain_on_uma_,
        VirtualMaterialAtlasResources::color_bytes(),VirtualMaterialAtlasResources::fill_budget());
    core::log_format(core::LogLevel::Info,"Virtual material packed normal default=ON (explicit 0 disables) selected={} total_bytes={}",
        VirtualMaterialAtlasResources::packed_normal(),VirtualMaterialAtlasResources::storage_bytes());
    core::log_format(core::LogLevel::Info,"Virtual material compact default=ON (explicit 0 disables) selected={} total_bytes={}",
        VirtualMaterialAtlasResources::compact(),VirtualMaterialAtlasResources::storage_bytes());
    std::array<std::vector<std::byte>,3> small_noise_shaders;
    if(virtual_material_enabled_ && TerrainSmallNoisePrefixResources::requested())try {
        if(!virtual_atlas_)virtual_atlas_=std::make_unique<VirtualMaterialAtlasResources>();
        virtual_atlas_->small_noise=std::make_unique<TerrainSmallNoisePrefixResources>();
        const char* files[]={"terrain_small_noise_prefix_ps.cso","terrain_small_noise_generate_vs.cso","terrain_small_noise_generate_ps.cso"};
        for(unsigned i=0;i<3;++i)small_noise_shaders[i]=read_binary_file(shader_directory/files[i]);
        virtual_atlas_->small_noise->enabled=true;
    } catch(const std::exception& error) {
        core::log_format(core::LogLevel::Warning,"Small noise prefix unavailable; native fallback retained: {}",error.what());
    }
    core::log_format(core::LogLevel::Info,"Small noise prefix default=ON (explicit 0 disables) requested={} bytes={} rows_per_frame=128",
        TerrainSmallNoisePrefixResources::requested(),TerrainSmallNoisePrefixPolicy::allocation_bytes);
    const auto create_normal_variant=[&](ID3D12PipelineState* generic,const D3D12_GRAPHICS_PIPELINE_STATE_DESC& original) {
        if(virtual_atlas_ && virtual_atlas_->small_noise && virtual_atlas_->small_noise->enabled && generic!=terrain_water_pipeline_state_.Get())try {
            auto& noise=*virtual_atlas_->small_noise;
            auto desc=original;ComPtr<ID3D12PipelineState> consumer;
            desc.PS={small_noise_shaders[0].data(),small_noise_shaders[0].size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&consumer)),"Create small noise consumer");
            noise.pipelines.emplace(generic,std::move(consumer));
            if(!noise.generate) {
                desc.VS={small_noise_shaders[1].data(),small_noise_shaders[1].size()};
                desc.PS={small_noise_shaders[2].data(),small_noise_shaders[2].size()};desc.InputLayout={};
                desc.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
                desc.DepthStencilState.DepthEnable=FALSE;desc.DepthStencilState.StencilEnable=FALSE;
                desc.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
                desc.DSVFormat=DXGI_FORMAT_UNKNOWN;desc.NumRenderTargets=2;desc.BlendState.IndependentBlendEnable=TRUE;
                for(unsigned i=0;i<2;++i) {
                    desc.RTVFormats[i]=DXGI_FORMAT_R16G16B16A16_FLOAT;
                    desc.BlendState.RenderTarget[i]=original.BlendState.RenderTarget[0];
                    desc.BlendState.RenderTarget[i].BlendEnable=FALSE;desc.BlendState.RenderTarget[i].LogicOpEnable=FALSE;
                    desc.BlendState.RenderTarget[i].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
                }
                throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&noise.generate)),"Create small noise generator");
            }
        } catch(const std::exception& error) {
            virtual_atlas_->small_noise->enabled=false;
            core::log_format(core::LogLevel::Warning,"Small noise PSO unavailable; native fallback retained: {}",error.what());
        }

        if(virtual_material_enabled_)try {
            VirtualMaterialPipelines pair;auto desc=original;
            desc.PS={virtual_shaders[2].data(),virtual_shaders[2].size()};
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&pair.read)),"Create virtual pure reader");
            desc.VS={virtual_shaders[0].data(),virtual_shaders[0].size()};
            desc.PS={virtual_shaders[1].data(),virtual_shaders[1].size()};
            // XZ bake reverses projected Y compared to native +Z-up projection.
            desc.RasterizerState.FrontCounterClockwise=!original.RasterizerState.FrontCounterClockwise;
            desc.NumRenderTargets=2;desc.BlendState.IndependentBlendEnable=TRUE;
            for(unsigned i=0;i<2;++i) {
                desc.RTVFormats[i]=VirtualMaterialAtlasResources::format(i);
                desc.BlendState.RenderTarget[i]=original.BlendState.RenderTarget[0];
                desc.BlendState.RenderTarget[i].BlendEnable=FALSE;desc.BlendState.RenderTarget[i].LogicOpEnable=FALSE;
                desc.BlendState.RenderTarget[i].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
            }
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&pair.bake)),"Create virtual material bake");
            virtual_material_pipelines_.emplace(generic,std::move(pair));
            if(!virtual_material_mip_pipeline_) {
                desc.VS={virtual_shaders[3].data(),virtual_shaders[3].size()};
                desc.PS={virtual_shaders[4].data(),virtual_shaders[4].size()};desc.InputLayout={};
                desc.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
                desc.DepthStencilState.DepthEnable=FALSE;desc.DepthStencilState.StencilEnable=FALSE;
                desc.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;desc.DSVFormat=DXGI_FORMAT_UNKNOWN;
                throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&virtual_material_mip_pipeline_)),"Create virtual material mips");
            }
        } catch(const std::exception& error) {
            virtual_material_enabled_=false;virtual_material_pipelines_.clear();virtual_material_mip_pipeline_.Reset();
            core::log_format(core::LogLevel::Warning,"Virtual material PSO unavailable; original retained: {}",error.what());
        }

        if(!material_read_shader.empty() && !material_write_shader.empty()) {
            try {
                TerrainMaterialPipelines pair;
                auto desc=original;
                desc.PS={material_read_shader.data(),material_read_shader.size()};
                throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&pair.read)),
                    "CreateGraphicsPipelineState(terrain material read)");
                desc.PS={material_write_shader.data(),material_write_shader.size()};
                desc.NumRenderTargets=4U;
                desc.BlendState.IndependentBlendEnable=TRUE;
                for(UINT i=1U;i<4U;++i) {
                    desc.RTVFormats[i]=i==3U ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT;
                    desc.BlendState.RenderTarget[i]=original.BlendState.RenderTarget[0];
                    desc.BlendState.RenderTarget[i].BlendEnable=FALSE;
                    desc.BlendState.RenderTarget[i].LogicOpEnable=FALSE;
                    desc.BlendState.RenderTarget[i].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
                }
                throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&desc,IID_PPV_ARGS(&pair.write)),
                    "CreateGraphicsPipelineState(terrain material write)");
                terrain_material_pipelines_.emplace(generic,std::move(pair));
            } catch(const std::exception& error) {
                terrain_material_pipelines_.clear();material_read_shader.clear();material_write_shader.clear();
                core::log_format(core::LogLevel::Warning,"Terrain material cache PSO unavailable; original retained: {}",error.what());
            }
        }
        if(normal_pixel_shader.empty())return;
        try {
            auto specialized=original;
            specialized.PS={normal_pixel_shader.data(),normal_pixel_shader.size()};
            ComPtr<ID3D12PipelineState> pipeline;
            throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&specialized,IID_PPV_ARGS(&pipeline)),
                "CreateGraphicsPipelineState(specialized normal terrain)");
            terrain_normal_pipelines_.emplace(generic,std::move(pipeline));
        } catch(const std::exception& error) {
            // Already-created variants remain safe; missing entries select the
            // exact generic PSO. Stop retrying a rejected bytecode this startup.
            normal_pixel_shader.clear();
            core::log_format(core::LogLevel::Warning,"Specialized terrain PSO unavailable; retaining generic: {}",error.what());
        }
    };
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
    // Terrain radiance is opaque. Its alpha is 1, or 2.5 to tag terrain-owned
    // water for the post-process reflection. Source-alpha blending turned that
    // tag into 2.5*src-1.5*dst, painting resident lake/sea ground pure black
    // wherever a brighter overview had already been drawn beneath it.
    terrain_blend.SrcBlend = D3D12_BLEND_ONE;
    terrain_blend.DestBlend = D3D12_BLEND_ZERO;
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&shadow_description,
        IID_PPV_ARGS(&terrain_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain shadow)");
    const auto fallback_shadow_shader = read_binary_file(shader_directory / "terrain_shadow_ps.cso");
    shadow_description.PS = {fallback_shadow_shader.data(), fallback_shadow_shader.size()};
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&shadow_description,
        IID_PPV_ARGS(&terrain_fallback_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain geographic shadow coverage)");
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&pipeline_description, IID_PPV_ARGS(&terrain_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain)");
    create_normal_variant(terrain_pipeline_state_.Get(),pipeline_description);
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&terrain_detail_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain detail coverage)");
    create_normal_variant(terrain_detail_pipeline_state_.Get(),pipeline_description);
    // Read only the preceding representation's ownership bits. Reading the
    // bit this draw writes rejects its own later, nearer triangles and leaves
    // hard triangular holes on overlapping mountain slopes.
    stencil.StencilReadMask = 1U;
    stencil.StencilWriteMask = 4U;
    stencil.FrontFace.StencilPassOp = D3D12_STENCIL_OP_REPLACE;
    stencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_EQUAL;
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&terrain_fallback_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain adaptive fallback)");
    create_normal_variant(terrain_fallback_pipeline_state_.Get(),pipeline_description);
    stencil.StencilReadMask = 1U | 4U;
    stencil.StencilWriteMask = 8U;
    stencil.BackFace = stencil.FrontFace;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&terrain_overview_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain overview)");
    create_normal_variant(terrain_overview_pipeline_state_.Get(),pipeline_description);
    // Independent ownership bit: ground coverage must not cut holes in water,
    // and neither overview may render beneath ready transparent water pages.
    stencil.StencilReadMask = 2U;
    stencil.StencilWriteMask = 2U;
    stencil.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_NOT_EQUAL;
    stencil.BackFace = stencil.FrontFace;
    // Water is opaque radiance; alpha carries its post-process reflection tag
    // (the shared terrain blend above is already ONE/ZERO for the same reason).
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),
        &pipeline_description, IID_PPV_ARGS(&terrain_water_pipeline_state_)),
        "CreateGraphicsPipelineState(landscape water coverage)");
    create_normal_variant(terrain_water_pipeline_state_.Get(),pipeline_description);
    core::log_format(core::LogLevel::Info,"DirectX 12 terrain material pipeline initialized; specialized_default=ON (explicit 0 disables) specialized_requested={} variants={}",
        experimental_specialized_terrain_,terrain_normal_pipelines_.size());
}

void Dx12Renderer::release_terrain_material_cache() {
    for(auto& target:terrain_material_targets_)target.Reset();
    terrain_material_srv_heap_.Reset();terrain_material_rtv_heap_.Reset();
    terrain_material_extent_={};terrain_material_cache_policy_.reset();
}

bool Dx12Renderer::ensure_terrain_material_cache() {
    if(terrain_material_targets_[0] && terrain_material_extent_.width==scene_extent_.width &&
        terrain_material_extent_.height==scene_extent_.height)return true;
    // The resources are shared by sequential submissions, not rewritten CPU
    // descriptors. Drain old users only when resizing/replacing the allocation.
    if(terrain_material_targets_[0])wait_idle();
    release_terrain_material_cache();
    try {
        D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.NumDescriptors=3U;
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        throw_if_failed(device_->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&terrain_material_rtv_heap_)),"Create material RTV heap");
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        throw_if_failed(device_->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&terrain_material_srv_heap_)),"Create material SRV heap");
        D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=scene_extent_.width;desc.Height=scene_extent_.height;desc.DepthOrArraySize=1U;desc.MipLevels=1U;
        desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.SampleDesc.Count=1U;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES properties{};properties.Type=D3D12_HEAP_TYPE_DEFAULT;
        auto rtv=terrain_material_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        auto srv=terrain_material_srv_heap_->GetCPUDescriptorHandleForHeapStart();
        const auto rtv_stride=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        const auto srv_stride=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=desc.Format;
        view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels=1U;
        for(unsigned i=0U;i<terrain_material_targets_.size();++i) {
            auto& target=terrain_material_targets_[i];
            desc.Format=i==2U ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT;
            view.Format=desc.Format;
            throw_if_failed(device_->CreateCommittedResource(&properties,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&target)),"Create material cache target");
            device_->CreateRenderTargetView(target.Get(),nullptr,rtv);
            device_->CreateShaderResourceView(target.Get(),&view,srv);
            rtv.ptr+=rtv_stride;srv.ptr+=srv_stride;
        }
        terrain_material_extent_=scene_extent_;
        return true;
    } catch(const std::exception& error) {
        release_terrain_material_cache();terrain_material_cache_enabled_=false;
        core::log_format(core::LogLevel::Warning,"Terrain material cache allocation failed; original retained: {}",error.what());
        return false;
    }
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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&shadow_description,
        IID_PPV_ARGS(&building_shadow_pipeline_state_)),
        "CreateGraphicsPipelineState(building shadow)");
    auto depth_description = description;
    depth_description.PS = {};
    depth_description.BlendState.RenderTarget[0].RenderTargetWriteMask = 0U;
    // A conservative one-ULP positive bias cannot reject a colour sample that
    // was visible before the prepass. Final colour retains the original order.
    depth_description.RasterizerState.DepthBias = 1;
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&depth_description,
        IID_PPV_ARGS(&building_depth_pipeline_state_)), "CreateGraphicsPipelineState(building depth prepass)");
    const auto pipeline_result = pipeline_cache_.create_graphics(device_.Get(),&description, IID_PPV_ARGS(&building_pipeline_state_));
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
    texture_range.NumDescriptors = 3U;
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
    throw_if_failed(pipeline_cache_.create_root(device_.Get(),0U, serialized_root->GetBufferPointer(),
        serialized_root->GetBufferSize(), IID_PPV_ARGS(&ui_root_signature_)), "CreateRootSignature(UI)");

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 3U;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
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
    descriptor.ptr += ui_srv_descriptor_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC null_rgba = null_font;
    null_rgba.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    device_->CreateShaderResourceView(nullptr, &null_rgba, descriptor);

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
    throw_if_failed(pipeline_cache_.create_graphics(device_.Get(),&description, IID_PPV_ARGS(&ui_pipeline_state_)),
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
    update_geometry_buffer(building_vertex_buffer_, vertex_bytes);
    update_geometry_buffer(building_index_buffer_, index_bytes);
    building_mesh_bounds_.clear();
    for (const auto& prototype : mesh.prototypes) {
        auto& lods = building_mesh_bounds_[prototype.asset_id];
        for (std::size_t lod = 0; lod < lods.size(); ++lod) {
            auto& bounds = lods[lod];
            bounds.minimum.fill(std::numeric_limits<float>::infinity());
            bounds.maximum.fill(-std::numeric_limits<float>::infinity());
            const auto& range = prototype.lods[lod];
            for (std::uint32_t i = 0; i < range.index_count; ++i) {
                const auto& vertex = mesh.vertices.at(mesh.indices.at(range.first_index + i));
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    bounds.minimum[axis] = std::min(bounds.minimum[axis], vertex.position[axis]);
                    bounds.maximum[axis] = std::max(bounds.maximum[axis], vertex.position[axis]);
                }
            }
        }
    }
    building_mesh_prototypes_ = mesh.prototypes;
    fallback_building_atlas_ = std::move(mesh);
    building_mesh_catalog_hash_ = assets.state_hash();
}

void Dx12Renderer::create_building_textures() {
    static_assert(TexturePoolRuntime::frames == frame_count);
    constexpr std::uint32_t width = 512U, height = 512U, mip_levels = 10U;
    constexpr bool use_bc7 = true;
    constexpr auto texture_format = DXGI_FORMAT_BC7_UNORM_SRGB;
    assets::TextureRegistry registry;
    std::string error;
    const auto root = shipping::RuntimePaths::from_process().asset_root;
    const bool manifest_loaded = registry.load_manifest(root / "textures/buildings/textures.manifest", &error);
    std::unordered_map<std::uint32_t, std::uint32_t> ordinals;
    std::uint32_t ordinal = 0, legacy_count = manifest_loaded ? assets::legacy_texture_count : 1U;
    for (const auto& texture : registry.definitions()) {
        if (texture.id == assets::fallback_texture_id) continue;
        if (texture.id <= UINT32_MAX) ordinals.emplace(static_cast<std::uint32_t>(texture.id), ordinal);
        ++ordinal;
        // Private offline-certified bake atlases retain their historical slots.
        if (texture.id >= 177U && texture.id <= 182U &&
            (texture.name.starts_with("certified_lod_") || texture.name.starts_with("probe_")))
            legacy_count = std::max(legacy_count, static_cast<std::uint32_t>(texture.id));
    }
    // Valid mode-6 BC7 neutral blocks stand in for damaged legacy slices until
    // the original image reaches its independent RGBA pool. The array never
    // falls back wholesale, nor grows with the source catalog.
    std::array<std::byte, 16> neutral{};
    const auto bits = [&](unsigned offset, unsigned count, unsigned value) {
        for (unsigned bit = 0; bit < count; ++bit) if ((value >> bit) & 1U)
            neutral[(offset + bit) / 8] |= std::byte(1U << ((offset + bit) % 8));
    };
    bits(6, 1, 1); // mode 6: one subset, RGBA endpoints, four-bit indices
    for (unsigned channel = 0; channel < 4; ++channel) {
        bits(7 + channel * 14, 7, channel == 3 ? 127 : 64);
        bits(14 + channel * 14, 7, channel == 3 ? 127 : 64);
    }
    bits(63, 2, 3);
    const auto fallback = [&] {
        std::vector<std::vector<std::byte>> chain;
        for (unsigned mip = 0; mip < mip_levels; ++mip) {
            const auto dimension = std::max(1U, width >> mip);
            auto& data = chain.emplace_back(std::size_t(std::max(1U, (dimension + 3U) / 4U)) *
                std::max(1U, (dimension + 3U) / 4U) * 16U);
            for (std::size_t offset = 0; offset < data.size(); offset += 16)
                std::copy(neutral.begin(), neutral.end(), data.begin() + offset);
        }
        return chain;
    };
    std::vector<std::vector<std::vector<std::byte>>> images;
    std::vector<std::uint32_t> legacy_redirects;
    for (std::uint32_t slice = 0; slice < legacy_count; ++slice) {
        std::vector<std::vector<std::byte>> image;
        const auto found = ordinals.find(slice + 1U);
        const bool valid = found != ordinals.end() && assets::load_bc7_image(
            root / "textures/bc7/buildings" / (std::to_string(found->second) + ".dds"),
            width, height, mip_levels, image, &error);
        if (!valid) {
            image = fallback();
            if (found != ordinals.end() && slice < assets::legacy_texture_count)
                legacy_redirects.push_back(slice + 1U);
        }
        images.push_back(std::move(image));
    }
    building_texture_slices_ = static_cast<std::uint32_t>(images.size());
    building_texture_bytes_ = 0U;
    for (const auto& image : images) {
        for (const auto& mip : image) building_texture_bytes_ += mip.size();
    }

    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{}; texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; texture_desc.Width = width; texture_desc.Height = height; texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size()); texture_desc.MipLevels = static_cast<UINT16>(mip_levels); texture_desc.Format = texture_format; texture_desc.SampleDesc.Count = 1; texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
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
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < (use_bc7 ? std::max(1U, (mip_height+3U)/4U) : mip_height); ++row) {
                std::memcpy(
                    mapped + layouts[subresource].Offset +
                        static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * static_cast<std::size_t>(row_sizes[subresource]),
                    static_cast<std::size_t>(row_sizes[subresource]));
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
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{}; heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap_desc.NumDescriptors = 8 + TexturePoolRuntime::descriptor_count; heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE; throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&building_texture_heap_)), "CreateDescriptorHeap(building textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = texture_format; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2DArray.MipLevels = mip_levels; srv.Texture2DArray.ArraySize = building_texture_slices_; device_->CreateShaderResourceView(building_texture_array_.Get(), &srv, building_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = building_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{}; shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2DArray.MipLevels = 1U; shadow_srv.Texture2DArray.ArraySize = shadow_cascade_count_;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    std::uint64_t pool_budget = 256ULL * 1024U * 1024U;
    wchar_t budget_text[32]{};
    if (GetEnvironmentVariableW(L"METROPLEX_TEXTURE_POOL_BUDGET_MB", budget_text, 32) > 0) {
        wchar_t* end = nullptr;
        const auto mb = std::wcstoull(budget_text, &end, 10);
        if (end && *end == 0 && mb >= 1 && mb <= 4096) pool_budget = mb * 1024ULL * 1024ULL;
    }
    texture_pool_runtime_ = std::make_unique<TexturePoolRuntime>(device_.Get(),
        shipping::RuntimePaths::from_process().asset_root, registry, legacy_redirects, pool_budget);
    for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
        texture_pool_runtime_->write_descriptors(device_.Get(), heap, 8U, frame_index_);
        write_prop_atlas_fallback(heap);
    }
    write_scene_sampling_descriptors();
    // One road-array slice is exposed independently at t9 in both heaps.
    // Public-space tiles also contain authored building/ground materials, so
    // their sign artwork cannot assume that the interchangeable t0 is roads.
    if (road_texture_array_ && road_texture_slices_ > road_japanese_sign_texture_slice) {
        D3D12_SHADER_RESOURCE_VIEW_DESC sign_atlas{};
        sign_atlas.Format = road_texture_array_->GetDesc().Format;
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
    core::log(core::LogLevel::Info, "pinned legacy BC7 array and bounded material pools initialized");
}

void Dx12Renderer::create_road_textures() {
    terrain_material_cache_policy_.reset();
    if(virtual_atlas_) {
        for(unsigned i=0;i<virtual_atlas_->plan.slots.size();++i)virtual_atlas_->plan.invalidate(i);
        virtual_atlas_->material_key.clear();
        virtual_atlas_->seam_graph.clear();
    }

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
        if (slice == 17U || slice == 18U || slice == road_japanese_sign_texture_slice || slice == 26U || slice == 27U || slice == 28U) return pixels;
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
    const std::array<std::filesystem::path, 29> paths{texture_root / "asphalt_fine_japan_02.png", texture_root / "dirt.png",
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
        texture_root / "station_equipment_atlas_01.png",
        texture_root / "terrain_japanese_beach_sand_01.png",
        texture_root / "foliage_black_pine_spray_01.png",
        texture_root / "../rail/ballast_brown_01.png",
        texture_root / "../rail/sleeper_concrete_02.png",
        texture_root / "../rail/concrete_viaduct_01.png"};
    std::vector<std::vector<std::vector<std::byte>>> images;
    const auto load_array = [&](std::size_t count) {
        if (!count) return false;
        const auto root = shipping::RuntimePaths::from_process().asset_root / "textures/bc7/roads";
        std::vector<std::vector<std::vector<std::byte>>> encoded;
        for (std::size_t slice=0; slice<count; ++slice) {
            std::vector<std::vector<std::byte>> image;
            const auto path=root / (std::to_string(slice)+".dds");
            std::string diagnostic;
            if (!assets::load_bc7_image(path,width,height,mip_levels,image,&diagnostic)) {
                core::log(core::LogLevel::Warning,"BC7 array falls back to PNG/RGBA8: " + path.string() + ": " + diagnostic);
                return false;
            }
            encoded.push_back(std::move(image));
        }
        images=std::move(encoded);
        return true;
    };
    images.reserve(paths.size());
    const bool use_bc7 = load_array(paths.size());
    if (!use_bc7)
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
        if ((slice==13U || slice==25U) && chain.back().size()==4U) {
            const auto terminal=alpha_weighted_terminal_mip(
                std::span<const std::byte>{chain.front()});
            for (std::size_t channel=0U;channel<4U;++channel)
                chain.back()[channel]=std::byte{terminal[channel]};
        }
        images.push_back(std::move(chain));
    }
    if (!use_bc7) core::log(core::LogLevel::Warning,"BC7 road cache unavailable; using RGBA8 fallback");
    const auto texture_format = use_bc7 ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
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
    texture_desc.Format = texture_format;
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
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < (use_bc7 ? std::max(1U, (mip_height+3U)/4U) : mip_height); ++row) {
                std::memcpy(mapped + layouts[subresource].Offset +
                    static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * static_cast<std::size_t>(row_sizes[subresource]),
                    static_cast<std::size_t>(row_sizes[subresource]));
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
    heap_desc.NumDescriptors = 8U + TexturePoolRuntime::descriptor_count;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_desc,
        IID_PPV_ARGS(&road_texture_heap_)), "CreateDescriptorHeap(road textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = texture_format;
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
        // The source is RGB normal data. Alpha records mean normal length
        // for filtered specular, independently of the PNG's alpha channel.
        for (std::size_t alpha = 3U; alpha < base.size(); alpha += bytes_per_pixel)
            base[alpha] = std::byte{255};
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
                            const float mean_length = std::to_integer<unsigned>(
                                source[source_offset + 3U]) / 255.0F;
                            for (UINT channel = 0U; channel < 3U; ++channel)
                                normal[channel] += mean_length * (std::to_integer<unsigned>(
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
                    destination[offset + 3U] = std::byte{static_cast<unsigned char>(
                        std::clamp(std::round(length * (255.0F / 4.0F)), 0.0F, 255.0F))};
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

// Keep sampling independent of the writable scene DSV. Copy all planes so
// the post pass retains the water coverage stencil and the new surface depth.
void Dx12Renderer::snapshot_opaque_depth() {
    D3D12_RESOURCE_BARRIER barriers[2]{};
    barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition = {depth_buffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE};
    barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[1].Transition = {water_depth_copy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    command_list_->ResourceBarrier(2U, barriers);
    command_list_->CopyResource(water_depth_copy_.Get(), depth_buffer_.Get());
    for (auto& barrier : barriers)
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    command_list_->ResourceBarrier(2U, barriers);
}

void Dx12Renderer::write_scene_sampling_descriptors() {
    if (!device_ || !water_scene_copy_ || !water_depth_copy_) return;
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
        device_->CreateShaderResourceView(water_depth_copy_.Get(), &depth, descriptor);
        descriptor=heap->GetCPUDescriptorHandleForHeapStart();
        descriptor.ptr+=static_cast<SIZE_T>(increment)*7U;
        D3D12_SHADER_RESOURCE_VIEW_DESC timeless{};
        timeless.Format=DXGI_FORMAT_R32_FLOAT;
        timeless.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        timeless.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        timeless.Texture2DArray.MipLevels=1U;
        timeless.Texture2DArray.ArraySize=shadow_cascade_count_;
        device_->CreateShaderResourceView(static_shadow_map_.Get(),&timeless,descriptor);
    };
    write(road_texture_heap_.Get());
    write(building_texture_heap_.Get());
}

void Dx12Renderer::set_road_mesh(const RoadRenderMesh& mesh) {
    street_lamp_grid_dirty_ = true;
    legacy_lamp_positions_ = collect_lamp_positions(mesh);
    if (!initialized_) throw std::logic_error("road mesh upload requires an initialized renderer");
    wait_idle();
    ++active_road_pages_revision_;
    ++active_terrain_pages_revision_;
    // Reset only resources owned by the legacy road/world mesh. Overview and
    // building DEFAULT buffers may have pending uploads of their own, so their
    // state and copy queues must survive this public API call.
    retire_default_buffer(vertex_buffer_);
    retire_default_buffer(index_buffer_);
    retire_default_buffer(traffic_buffer_);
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
    road_pages_.clear(); street_lamp_grid_dirty_ = true;
    for (auto& staged : staged_road_pages_) staged.clear();
    for (auto& arena : staged_road_arenas_) arena = {};
    active_road_lod_ = CorridorRenderLod::Near;
    terrain_pages_.clear();
    if(virtual_atlas_) {
        for(unsigned i=0;i<virtual_atlas_->plan.slots.size();++i)virtual_atlas_->plan.invalidate(i);
        virtual_atlas_->material_key.clear();
        virtual_atlas_->seam_graph.clear();
    }
    water_pages_.clear();
    for (auto& buffer : fire_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : fire_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : fire_traffic_buffers_) retire_default_buffer(buffer);
    for (auto& revision : fire_buffer_revisions_) revision = 0;
    for (auto& buffer : preview_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : preview_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : preview_traffic_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : water_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : water_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : water_traffic_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : disaster_water_vertex_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : disaster_water_index_buffers_) retire_default_buffer(buffer);
    for (auto& buffer : disaster_water_traffic_buffers_) retire_default_buffer(buffer);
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
    update_geometry_buffer(traffic_buffer_,traffic_bytes);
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

bool Dx12Renderer::draw_road_pages_gpu(const std::array<float, 20>& camera,
    ID3D12PipelineState* road_pipeline, D3D12_CPU_DESCRIPTOR_HANDLE scene_rtv,
    D3D12_CPU_DESCRIPTOR_HANDLE dsv, bool terrain, const RoadRenderBounds* terrain_ready_bounds) {
    // Keep the GPU path available for controlled A/B until measured.
    static const bool requested = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"METROPLEX_ROAD_GPU_VISIBILITY", value, 2U) == 1U &&
            value[0] == L'1';
    }();
    static const bool occlusion_requested = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"METROPLEX_ROAD_GPU_OCCLUSION", value, 2U) == 1U && value[0] == L'1';
    }();
    static const bool terrain_requested = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"METROPLEX_TERRAIN_GPU_VISIBILITY", value, 2U) == 1U && value[0] == L'1';
    }();
    const auto pass = terrain ? DrawPass::Terrain : DrawPass::Roads;
    if (!(terrain ? terrain_requested : requested) || !road_page_indirect_enabled_ || !road_visibility_gpu_enabled_ ||
        (terrain ? terrain_pages_.size() : road_pages_.size()) < 32U)
        return false;
    static_assert(sizeof(RoadPageDraw) == 72U && offsetof(RoadPageDraw, draw) == 48U);
    struct Bounds { std::array<float, 4> minimum, maximum; };
    std::vector<Bounds> bounds;
    auto& draws = road_page_draw_scratch_;
    draws.clear();
    bounds.reserve(terrain ? terrain_pages_.size() : road_pages_.size());
    if (terrain) for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values || !page.index_count) continue;
        if (terrain_ready_bounds &&
            (page.bounds.minimum_x < terrain_ready_bounds->minimum_x || page.bounds.maximum_x > terrain_ready_bounds->maximum_x ||
             page.bounds.minimum_y < terrain_ready_bounds->minimum_y || page.bounds.maximum_y > terrain_ready_bounds->maximum_y)) continue;
        draws.push_back({{page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))}, page.indices->index_buffer_view(),
            {page.index_count, 1U, 0U, 0, 0U}});
        const auto& b = page.visibility_bounds;
        bounds.push_back({{b.minimum[0], b.minimum[1], b.minimum[2], 0.F},
            {b.maximum[0], b.maximum[1], b.maximum[2], 0.F}});
    }
    else for (const auto& [id, page] : road_pages_) {
        (void)id;
        const bool ready = page.packed ? packed_road_vertices_ && packed_road_indices_ &&
            packed_road_traffic_ : page.vertices && page.indices && page.traffic;
        if (!ready || !page.index_count) continue;
        draws.push_back({road_page_vertex_views(page), road_page_index_view(page),
            {page.index_count, 1U, 0U, 0, 0U}});
        const auto& b = page.visibility_bounds;
        bounds.push_back({{b.minimum[0], b.minimum[1], b.minimum[2], 0.F},
            {b.maximum[0], b.maximum[1], b.maximum[2], 0.F}});
    }
    if (draws.size() < 32U) return false;
    if ((mv_pass_mask_ & (1U << static_cast<unsigned>(pass))) == 0U) return true;
    try {
        if (!road_page_draw_signature_) {
            std::array<D3D12_INDIRECT_ARGUMENT_DESC, 4> args{};
            args[0].Type = args[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
            args[0].VertexBuffer.Slot = 0U; args[1].VertexBuffer.Slot = 1U;
            args[2].Type = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
            args[3].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
            const D3D12_COMMAND_SIGNATURE_DESC desc{sizeof(RoadPageDraw),
                static_cast<UINT>(args.size()), args.data(), 0U};
            throw_if_failed(device_->CreateCommandSignature(&desc, nullptr,
                IID_PPV_ARGS(&road_page_draw_signature_)), "CreateCommandSignature(road pages)");
        }
        if (!road_visibility_pipeline_) {
            std::array<D3D12_ROOT_PARAMETER, 6> params{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; params[0].Descriptor.ShaderRegister = 0U;
            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; params[1].Descriptor.ShaderRegister = 1U;
            params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; params[2].Descriptor.ShaderRegister = 0U;
            params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[3].Constants = {0U, 0U, 24U};
            params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; params[4].Descriptor.ShaderRegister = 1U;
            D3D12_DESCRIPTOR_RANGE depth_range{};
            depth_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; depth_range.NumDescriptors = 1U;
            depth_range.BaseShaderRegister = 2U;
            params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[5].DescriptorTable = {1U, &depth_range};
            D3D12_ROOT_SIGNATURE_DESC root{};
            root.NumParameters = static_cast<UINT>(params.size()); root.pParameters = params.data();
            ComPtr<ID3DBlob> blob, errors;
            throw_if_failed(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1,
                &blob, &errors), "SerializeRootSignature(road visibility)");
            throw_if_failed(device_->CreateRootSignature(0U, blob->GetBufferPointer(), blob->GetBufferSize(),
                IID_PPV_ARGS(&road_visibility_root_)), "CreateRootSignature(road visibility)");
            const auto shader = read_binary_file(executable_directory() / "shaders" / "road_visibility_cs.cso");
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = road_visibility_root_.Get(); desc.CS = {shader.data(), shader.size()};
            throw_if_failed(device_->CreateComputePipelineState(&desc,
                IID_PPV_ARGS(&road_visibility_pipeline_)), "CreateComputePipelineState(road visibility)");
            const auto compact_shader = read_binary_file(executable_directory() / "shaders" / "road_compact_cs.cso");
            desc.CS = {compact_shader.data(), compact_shader.size()};
            throw_if_failed(device_->CreateComputePipelineState(&desc,
                IID_PPV_ARGS(&road_compact_pipeline_)), "CreateComputePipelineState(road compaction)");
        }
        const auto command_bytes = std::as_bytes(std::span(draws));
        const auto bounds_bytes = std::as_bytes(std::span(bounds));
        auto& upload = terrain ? terrain_visibility_draw_uploads_[frame_index_] : road_page_draw_uploads_[frame_index_][0];
        auto& bounds_upload = terrain ? terrain_visibility_bounds_uploads_[frame_index_] : road_visibility_bounds_uploads_[frame_index_];
        if (!upload || upload->size_bytes() < command_bytes.size())
            upload = std::make_unique<Dx12Buffer>(device_.Get(), rhi::BufferDesc{
                align_up(command_bytes.size(), 64U * 1024U), true}, std::span<const std::byte>{});
        if (!bounds_upload || bounds_upload->size_bytes() < bounds_bytes.size())
            bounds_upload = std::make_unique<Dx12Buffer>(device_.Get(), rhi::BufferDesc{
                align_up(bounds_bytes.size(), 64U * 1024U), true}, std::span<const std::byte>{});
        auto& output = terrain ? terrain_visibility_outputs_[frame_index_] : road_visibility_outputs_[frame_index_];
        auto& scratch = terrain ? terrain_visibility_scratch_[frame_index_] : road_visibility_scratch_[frame_index_];
        auto& output_size = terrain ? terrain_visibility_output_sizes_[frame_index_] : road_visibility_output_sizes_[frame_index_];
        const auto required_output = command_bytes.size() + sizeof(std::uint32_t);
        bool new_output = !output || !scratch || output_size < required_output;
        if (new_output) {
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC desc{}; desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = align_up(required_output, 64U * 1024U); desc.Height = 1U;
            desc.DepthOrArraySize = desc.MipLevels = 1U; desc.SampleDesc.Count = 1U;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            ComPtr<ID3D12Resource> replacement;
            throw_if_failed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&replacement)),
                "CreateCommittedResource(road visibility)");
            ComPtr<ID3D12Resource> scratch_replacement;
            throw_if_failed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&scratch_replacement)),
                "CreateCommittedResource(road visibility scratch)");
            output = std::move(replacement); scratch = std::move(scratch_replacement);
            output_size = desc.Width;
        }
        upload->update(command_bytes); bounds_upload->update(bounds_bytes);
        auto depth_table = descriptor_table_start(post_process_srv_heaps_[0].Get());
        depth_table.ptr += post_process_srv_descriptor_size_;
        const bool use_occlusion = !terrain && occlusion_requested && depth_buffer_ && scene_extent_.width && scene_extent_.height;
        D3D12_RESOURCE_BARRIER depth_barrier{};
        depth_barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        depth_barrier.Transition = {depth_buffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
        // The compute root binds the depth SRV even when the shader's
        // occlusion branch is disabled. Keep its resource state valid for
        // GPU-based validation as well as drivers that inspect all bindings.
        command_list_->OMSetRenderTargets(0U, nullptr, FALSE, nullptr);
        command_list_->ResourceBarrier(1U, &depth_barrier);
        D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = output.Get(); barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        if (!new_output) command_list_->ResourceBarrier(1U, &barrier);
        command_list_->SetPipelineState(road_visibility_pipeline_.Get());
        command_list_->SetComputeRootSignature(road_visibility_root_.Get());
        command_list_->SetComputeRootShaderResourceView(0U, upload->native_resource()->GetGPUVirtualAddress());
        command_list_->SetComputeRootShaderResourceView(1U, bounds_upload->native_resource()->GetGPUVirtualAddress());
        command_list_->SetComputeRootUnorderedAccessView(2U, scratch->GetGPUVirtualAddress());
        command_list_->SetComputeRootUnorderedAccessView(4U, output->GetGPUVirtualAddress());
        command_list_->SetComputeRootDescriptorTable(5U, depth_table);
        command_list_->SetComputeRoot32BitConstants(3U, 20U, camera.data(), 0U);
        command_list_->SetComputeRoot32BitConstant(3U, static_cast<UINT>(draws.size()), 20U);
        command_list_->SetComputeRoot32BitConstant(3U, scene_extent_.width, 21U);
        command_list_->SetComputeRoot32BitConstant(3U, scene_extent_.height, 22U);
        command_list_->SetComputeRoot32BitConstant(3U, use_occlusion ? 1U : 0U, 23U);
        command_list_->Dispatch(static_cast<UINT>((draws.size() + 63U) / 64U), 1U, 1U);
        D3D12_RESOURCE_BARRIER scratch_barrier{}; scratch_barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        scratch_barrier.UAV.pResource = scratch.Get();
        command_list_->ResourceBarrier(1U, &scratch_barrier);
        command_list_->SetPipelineState(road_compact_pipeline_.Get());
        command_list_->Dispatch(static_cast<UINT>((draws.size() + 63U) / 64U), 1U, 1U);
        std::swap(depth_barrier.Transition.StateBefore, depth_barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &depth_barrier);
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &barrier);
        command_list_->SetPipelineState(road_pipeline);
        command_list_->ExecuteIndirect(road_page_draw_signature_.Get(), static_cast<UINT>(draws.size()),
            output.Get(), 0U, output.Get(), command_bytes.size());
        ++frame_metrics_.api_draw_calls;
        ++frame_metrics_.api_draw_passes[static_cast<std::size_t>(pass)];
        // GPU results are intentionally not read back; these are submitted upper bounds.
        frame_metrics_.draw_calls += draws.size();
        if (terrain) {
            frame_metrics_.visible_terrain_pages += draws.size();
            frame_metrics_.detailed_terrain_draws += draws.size();
        } else frame_metrics_.visible_pages += draws.size();
        for (const auto& draw : draws) frame_metrics_.triangles += draw.draw.IndexCountPerInstance / 3U;
        return true;
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Warning, "GPU road visibility unavailable: {}", error.what());
        road_visibility_gpu_enabled_ = false;
        return false;
    }
}

template<class Visible>
void Dx12Renderer::draw_road_pages(DrawPass pass, std::size_t slot, Visible&& visible) {
    static_assert(sizeof(D3D12_VERTEX_BUFFER_VIEW) == 16U);
    static_assert(offsetof(RoadPageDraw, indices) == 32U);
    static_assert(offsetof(RoadPageDraw, draw) == 48U);
    const bool ground_pass = pass == DrawPass::Roads;
    const auto count = [&](const RoadPageDraw& item) {
        if (!ground_pass) return;
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.visible_pages;
        frame_metrics_.triangles += item.draw.IndexCountPerInstance / 3U;
    };
    const auto draw_direct = [&](const RoadPageDraw& item) {
        command_list_->IASetVertexBuffers(0U, 2U, item.vertices.data());
        command_list_->IASetIndexBuffer(&item.indices);
        counted_draw_indexed(pass, item.draw.IndexCountPerInstance, 1U, 0U, 0, 0U);
    };
    auto& draws = road_page_draw_scratch_;
    draws.clear();
    for (const auto& [id, page] : road_pages_) {
        (void)id;
        const bool ready = page.packed ? packed_road_vertices_ && packed_road_indices_ &&
            packed_road_traffic_ : page.vertices && page.indices && page.traffic;
        if (!ready || !page.index_count || !visible(page)) continue;
        const RoadPageDraw item{road_page_vertex_views(page), road_page_index_view(page),
            {page.index_count, 1U, 0U, 0, 0U}};
        count(item);
        if (road_page_indirect_enabled_) draws.push_back(item);
        else draw_direct(item);
    }
    constexpr std::size_t minimum_indirect_draws = 32U;
    if (draws.size() < minimum_indirect_draws) {
        for (const auto& item : draws) draw_direct(item);
        return;
    }
    if ((mv_pass_mask_ & (1U << static_cast<unsigned>(pass))) == 0U) return;
    try {
        if (!road_page_draw_signature_) {
            std::array<D3D12_INDIRECT_ARGUMENT_DESC, 4> args{};
            args[0].Type = args[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
            args[0].VertexBuffer.Slot = 0U;
            args[1].VertexBuffer.Slot = 1U;
            args[2].Type = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
            args[3].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
            const D3D12_COMMAND_SIGNATURE_DESC desc{sizeof(RoadPageDraw),
                static_cast<UINT>(args.size()), args.data(), 0U};
            throw_if_failed(device_->CreateCommandSignature(&desc, nullptr,
                IID_PPV_ARGS(&road_page_draw_signature_)), "CreateCommandSignature(road pages)");
        }
        // A separate argument buffer per cascade and frame slot prevents a
        // later draw from changing arguments already recorded by this frame.
        auto& upload = road_page_draw_uploads_[frame_index_][slot];
        const auto bytes = std::as_bytes(std::span(draws));
        if (!upload || upload->size_bytes() < bytes.size())
            upload = std::make_unique<Dx12Buffer>(device_.Get(),
                rhi::BufferDesc{align_up(bytes.size(), 64U * 1024U), true}, std::span<const std::byte>{});
        upload->update(bytes);
        command_list_->ExecuteIndirect(road_page_draw_signature_.Get(),
            static_cast<UINT>(draws.size()), upload->native_resource(), 0U, nullptr, 0U);
        ++frame_metrics_.api_draw_calls;
        ++frame_metrics_.api_draw_passes[static_cast<std::size_t>(pass)];
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Warning, "Road indirect draw unavailable: {}", error.what());
        road_page_indirect_enabled_ = false;
        for (const auto& item : draws) draw_direct(item);
    }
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
    ++active_road_pages_revision_;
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
            street_lamp_grid_dirty_ = true;
            gpu.lamp_positions = collect_lamp_positions(page->mesh);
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
            street_lamp_grid_dirty_ = true;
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
    struct PackedTrafficSlice {
        std::size_t offset;
        std::span<const std::byte> bytes;
    };
    std::vector<PackedTrafficSlice> packed_traffic_updates;
    for (const auto* page : pages) {
        active.insert(page->id);
        auto& gpu = road_pages_[page->id];
        const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
            page->mesh.vertices.size() * sizeof(RoadRenderVertex));
        const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
            page->mesh.indices.size() * sizeof(std::uint32_t));
        const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(page->traffic_values));
        if (gpu.packed && (gpu.geometry_revision != page->geometry_revision ||
            gpu.packed_vertex_bytes != vertex_bytes.size_bytes() ||
            gpu.index_count * sizeof(std::uint32_t) != index_bytes.size_bytes() ||
            gpu.packed_traffic_bytes != traffic_bytes.size_bytes())) {
            // Geometry/layout edits leave the immutable geometry arena and
            // follow the ordinary override path, including lamp/bounds refresh.
            gpu.packed = false;
        }
        if (gpu.packed && gpu.traffic_revision != page->traffic_revision) {
            // Traffic is a mutable attribute, not a geometry publication.
            // Keep the packed vertex/index slices and their physical metadata.
            if(!traffic_bytes.empty())packed_traffic_updates.push_back({
                static_cast<std::size_t>(gpu.packed_traffic_offset),traffic_bytes});
            gpu.traffic_revision = page->traffic_revision;
        }
        if (!gpu.packed && (!gpu.vertices || gpu.geometry_revision != page->geometry_revision)) {
            street_lamp_grid_dirty_ = true;
            gpu.lamp_positions = collect_lamp_positions(page->mesh);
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
    // Coalesce adjacent dirty slices by their stable arena offsets, regardless
    // of input page order. Skip unchanged gaps; never overwrite them with zero.
    // Bound the temporary copy and avoid one staging allocation per road page.
    if(!packed_traffic_updates.empty()) {
        if(!packed_road_traffic_)throw std::logic_error("packed road traffic arena missing");
        std::stable_sort(packed_traffic_updates.begin(),packed_traffic_updates.end(),
            [](const auto& a,const auto& b){return a.offset<b.offset;});
        constexpr std::size_t chunk_limit=512U*1024U;
        std::vector<std::byte> chunk;
        chunk.reserve(chunk_limit);
        std::size_t chunk_offset=0U;
        const auto flush=[&] {
            if(chunk.empty())return;
            // The shared destination may already have a full initial upload or
            // earlier page edits queued this frame. Preserve their FIFO copies.
            queue_default_upload(*packed_road_traffic_,chunk,chunk_offset,true);
            frame_metrics_.last_upload_bytes+=chunk.size();
            chunk.clear();
        };
        for(const auto& slice:packed_traffic_updates) {
            std::size_t copied=0U;
            while(copied<slice.bytes.size()) {
                const auto offset=slice.offset+copied;
                if(!chunk.empty() && chunk_offset+chunk.size()!=offset)flush();
                if(chunk.empty())chunk_offset=offset;
                const auto count=std::min(chunk_limit-chunk.size(),slice.bytes.size()-copied);
                const auto bytes=slice.bytes.subspan(copied,count);
                chunk.insert(chunk.end(),bytes.begin(),bytes.end());
                copied+=count;
                if(chunk.size()==chunk_limit)flush();
            }
        }
        flush();
    }
    for (auto iterator = road_pages_.begin(); iterator != road_pages_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.traffic);
            iterator = road_pages_.erase(iterator); street_lamp_grid_dirty_ = true;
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
        // Do not scan meshes that cannot receive bytes this pass. A cold
        // metropolis may have thousands of pages; eagerly deriving all lamp
        // positions/bounds here defeats the bounded upload scheduler.
        if(blocked || uploaded==upload_budget_bytes) {
            complete=false;
            break;
        }
        auto& gpu=staged.at(page->id);
        const auto vertex_bytes=std::as_bytes(std::span(page->mesh.vertices));
        const auto index_bytes=std::as_bytes(std::span(page->mesh.indices));
        const auto traffic_bytes=std::as_bytes(std::span(page->traffic_values));
        if(gpu.staging_geometry_revision!=page->geometry_revision) {
            ++frame_metrics_.road_prewarm_metadata_pages;
            gpu.geometry_revision=0;
            gpu.staging_geometry_revision=page->geometry_revision;
            gpu.staged_vertex_bytes=gpu.staged_index_bytes=0;
            street_lamp_grid_dirty_ = true;
            gpu.lamp_positions = collect_lamp_positions(page->mesh);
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
            street_lamp_grid_dirty_ = true;
            gpu.lamp_positions = collect_lamp_positions(page->mesh);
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
    ++active_road_pages_revision_;
    const auto previous_index=road_lod_index(active_road_lod_);
    if(previous_index==index) {
        for(auto& [id,page]:road_pages_) {
            retire_default_buffer(page.vertices);
            retire_default_buffer(page.indices);
            retire_default_buffer(page.traffic);
        }
        road_pages_.clear(); street_lamp_grid_dirty_ = true;
        retire_default_buffer(packed_road_vertices_);
        retire_default_buffer(packed_road_indices_);
        retire_default_buffer(packed_road_traffic_);
    } else {
        release_staged_road_lod(previous_index);
        staged_road_pages_[previous_index].swap(road_pages_); street_lamp_grid_dirty_ = true;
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
    ++active_road_pages_revision_;
    for (auto& [id, page] : road_pages_) {
        (void)id;
        retire_default_buffer(page.vertices);
        retire_default_buffer(page.indices);
        retire_default_buffer(page.traffic);
    }
    road_pages_.clear(); street_lamp_grid_dirty_ = true;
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
            auto& visibility = gpu.visibility_bounds;
            visibility.minimum.fill(std::numeric_limits<float>::infinity());
            visibility.maximum.fill(-std::numeric_limits<float>::infinity());
            for (const auto& vertex : page->mesh.vertices) {
                bool valid = true;
                for (unsigned axis = 0; axis < 3U; ++axis) valid &= std::isfinite(vertex.position[axis]);
                if (!valid) {
                    visibility.minimum.fill(-std::numeric_limits<float>::infinity());
                    visibility.maximum.fill(std::numeric_limits<float>::infinity());
                    break;
                }
                for (unsigned axis = 0; axis < 3U; ++axis) {
                    visibility.minimum[axis] = std::min(visibility.minimum[axis], vertex.position[axis]);
                    visibility.maximum[axis] = std::max(visibility.maximum[axis], vertex.position[axis]);
                }
            }
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.vertices.data()),
                page->mesh.vertices.size() * sizeof(TerrainRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(page->mesh.indices.data()),
                page->mesh.indices.size() * sizeof(std::uint32_t));
            const auto visual_bytes = std::as_bytes(std::span<const std::uint8_t>(page->visual_values));
            const auto active = terrain_pages_.find(page->id);
            if (active != terrain_pages_.end() &&
                active->second.geometry_version == page->geometry_version &&
                active->second.vertices && active->second.indices &&
                active->second.vertices->size_bytes() >= vertex_bytes.size_bytes() &&
                active->second.indices->size_bytes() >= index_bytes.size_bytes()) {
                gpu.retained_geometry_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes();
                gpu.geometry_version = page->geometry_version;
                gpu.index_count = active->second.index_count;
            }
            std::size_t uploaded_bytes = 0U;
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            const auto visual_capacity = align_up(std::max<std::size_t>(4096U, visual_bytes.size_bytes() + visual_bytes.size_bytes() / 4U), 4096U);
            if (gpu.retained_geometry_bytes == 0U &&
                (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes() ||
                    gpu.geometry_version != page->geometry_version)) {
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
                uploaded_bytes += vertex_bytes.size_bytes() + index_bytes.size_bytes();
                gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
                gpu.geometry_version = page->geometry_version;
            }
            if (!gpu.visual_values || gpu.visual_values->cpu_visible() || gpu.visual_values->size_bytes() < visual_bytes.size_bytes() ||
                gpu.visual_version != page->visual_version) {
                if (!gpu.visual_values || gpu.visual_values->cpu_visible() || gpu.visual_values->size_bytes() < visual_bytes.size_bytes()) {
                    replace_default_buffer(gpu.visual_values, visual_capacity);
                }
                queue_default_upload(*gpu.visual_values, visual_bytes);
                uploaded_bytes += visual_bytes.size_bytes();
                gpu.visual_version = page->visual_version;
            }
            gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + visual_bytes.size_bytes();
            gpu.source_version = page->source_version;
            frame_metrics_.last_upload_bytes += uploaded_bytes;
            frame_metrics_.terrain_upload_bytes += uploaded_bytes;
            ++frame_metrics_.terrain_upload_pages;
            ++frame_metrics_.rebuild_count;
            ++updated;
        }
        gpu.bounds = page->bounds;
        if (virtual_material_enabled_) {
            gpu.virtual_ranges = page->has_current_virtual_ranges() ? *page->virtual_ranges :
                virtual_material_cache::build_ranges(page->mesh.vertices, page->mesh.indices,
                    page->visual_values, static_cast<std::uint32_t>(page->mesh.indices.size()));
        }
    }
    if (complete) {
        if (terrain_pages_.size() != pages.size() || !staged_terrain_pages_.empty())
            ++active_terrain_pages_revision_;
        decltype(terrain_pages_) next;
        next.reserve(pages.size());
        for (const auto* page:pages) {
            if (auto ready=staged_terrain_pages_.find(page->id); ready!=staged_terrain_pages_.end()) {
                if (ready->second.retained_geometry_bytes != 0U) {
                    auto& active = terrain_pages_.at(page->id);
                    ready->second.vertices = std::move(active.vertices);
                    ready->second.indices = std::move(active.indices);
                    ready->second.retained_geometry_bytes = 0U;
                }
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
        for (const auto* buffer : {page.vertices.get(), page.indices.get(), page.visual_values.get()})
            if (buffer) frame_metrics_.allocated_buffer_bytes += buffer->size_bytes();
        frame_metrics_.used_buffer_bytes += page.used_bytes - page.retained_geometry_bytes;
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
    const bool catalog_changed = building_mesh_catalog_hash_ != assets.state_hash();
    if (catalog_changed) {
        const auto build_started = std::chrono::steady_clock::now();
        create_building_mesh(assets);
        catalog_build_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now()-build_started).count();
    }
    if (catalog_changed) building_page_stamps_.clear();
    const auto batch_started = std::chrono::steady_clock::now();
    StaticInstanceUpdate update;
    std::unordered_set<std::uint32_t> active_pages;
    for (const auto& page : pages) {
        if (!page.resident) continue;
        active_pages.insert(page.chunk_index);
        auto& stamp = building_page_stamps_[page.chunk_index];
        // Some parcel producers have no revision hashes; others omit rotation
        // and foundation metadata. Hash the actual GPU fields without building
        // all batches/vectors again, so both producers retain correct caching.
        std::uint64_t content=0xC15A11CEULL;
        const auto mix_field=[&](std::uint64_t value) {
            content^=value+0x9E3779B97F4A7C15ULL+(content<<6U)+(content>>2U);
            content*=0x100000001B3ULL;
        };
        mix_field(page.instances.size());
        for (const auto& instance:page.instances) {
            mix_field(instance.stable_id);mix_field(instance.asset_id);mix_field(instance.lod);
            mix_field(pack_building_visual_flags(instance));
            for (const float value:{instance.position_x,instance.position_y,instance.position_z,
                instance.rotation,instance.scale,instance.foundation_depth})
                mix_field(std::bit_cast<std::uint32_t>(value));
        }
        const std::array<std::uint64_t, 4> hashes{page.input_hash, page.placement_hash,
            page.projection_hash, content};
        const bool unchanged = stamp.hashes == hashes;
        std::vector<StaticInstanceDrawBatch> previous;
        for (const auto& key : stamp.keys) {
            const auto found = instance_batches_.find(key);
            if (found == instance_batches_.end()) continue;
            StaticInstanceDrawBatch batch;
            batch.key = key; batch.key.page_id = 0;
            batch.content_hash = found->second.content_hash;
            batch.instance_count = found->second.instance_count;
            batch.bounds = found->second.bounds;
            batch.dirty = false;
            previous.push_back(std::move(batch));
        }
        auto page_update = unchanged ? StaticInstanceUpdate{} :
            build_static_instance_update(std::span(&page, 1), assets, previous);
        if (unchanged) page_update.batches = std::move(previous);
        stamp.keys.clear();
        for (auto& batch : page_update.batches) {
            batch.key.page_id = page.chunk_index;
            stamp.keys.push_back(batch.key);
            update.batches.push_back(std::move(batch));
        }
        stamp.hashes = hashes;
        update.dirty_batches += page_update.dirty_batches;
    }
    std::erase_if(building_page_stamps_, [&](const auto& entry) { return !active_pages.contains(entry.first); });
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
    // All initial instance data is ready together. One upload and one default
    // allocation avoid hundreds of 64 KiB committed-resource allocations for
    // sub-kilobyte batches, without deferring any visible page publication.
    std::vector<std::byte> initial_instance_bytes;
    const bool pack_initial=instance_batches_.empty();
    if(pack_initial) {
        std::size_t total=0U;
        for(const auto& batch:update.batches)
            if(batch.dirty) total=align_up(total,16U)+batch.instances.size()*sizeof(BuildingGpuInstance);
        initial_instance_bytes.resize(total);
        if(total) {
            replace_default_buffer(initial_building_instance_arena_,align_up(total,4096U));
            ++created_buffers;
        }
    }
    std::size_t initial_instance_cursor=0U;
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
        if(pack_initial) {
            initial_instance_cursor=align_up(initial_instance_cursor,16U);
            std::memcpy(initial_instance_bytes.data()+initial_instance_cursor,bytes.data(),bytes.size());
            gpu.initial_arena=initial_building_instance_arena_.get();
            gpu.initial_offset=initial_instance_cursor;
            initial_instance_cursor+=bytes.size();
        } else {
            const auto capacity = align_up(std::max<std::size_t>(4096U, bytes.size_bytes() + bytes.size_bytes() / 4U), 4096U);
            if (!gpu.instances || gpu.instances->cpu_visible() || gpu.instances->size_bytes() < bytes.size_bytes()) {
                replace_default_buffer(gpu.instances, capacity);
                ++created_buffers;
            }
            queue_default_upload(*gpu.instances, bytes);
            gpu.initial_arena=nullptr;gpu.initial_offset=0U;
        }
        uploaded_bytes += bytes.size_bytes();
        gpu.used_bytes = bytes.size_bytes();
        gpu.visibility_ranges = static_instance_visibility_ranges(batch.instances,
            building_mesh_bounds_.at(batch.key.prototype_id)[std::min<std::size_t>(batch.key.lod, 2U)]);
        gpu.instance_count = batch.instance_count;
        gpu.bounds = batch.bounds;
        gpu.content_hash = batch.content_hash;
        frame_metrics_.last_upload_bytes += bytes.size_bytes();
        ++frame_metrics_.rebuild_count;
    }
    if(!initial_instance_bytes.empty())
        queue_default_upload(*initial_building_instance_arena_,initial_instance_bytes);
    for (auto iterator = instance_batches_.begin(); iterator != instance_batches_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.instances);
            iterator = instance_batches_.erase(iterator);
        } else ++iterator;
    }
    // Once every survivor has migrated, retire the shared allocation through
    // the normal GPU fence path. No batch keeps an owning/raw reference then.
    if(initial_building_instance_arena_ && std::none_of(instance_batches_.begin(),instance_batches_.end(),
        [](const auto& item){return item.second.initial_arena!=nullptr;}))
        retire_default_buffer(initial_building_instance_arena_);
    frame_metrics_.allocated_buffer_bytes = initial_building_instance_arena_ ?
        initial_building_instance_arena_->size_bytes() : 0U;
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

#include "engine/graphics/dx12/wind_hdr_v1_renderer.inl"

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

void Dx12Renderer::write_prop_atlas_fallback(ID3D12DescriptorHeap* heap) {
    if (!heap) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_BC7_UNORM_SRGB;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2DArray.MipLevels = building_texture_array_ ? building_texture_array_->GetDesc().MipLevels : 1U;
    view.Texture2DArray.FirstArraySlice = building_texture_slices_ >= 121U ? 120U : 0U;
    view.Texture2DArray.ArraySize = 1U;
    auto handle = heap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(5U) * device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    device_->CreateShaderResourceView(building_texture_array_.Get(), &view, handle);
}

Dx12Renderer::PreparedAuthoredBuildingTile Dx12Renderer::prepare_authored_building_tile(
    const RoadRenderMesh& mesh, std::span<const std::uint8_t> surface_tags) {
    PreparedAuthoredBuildingTile result;
    if (mesh.indices.empty()) return result;
    if (surface_tags.size() != mesh.vertices.size())
        throw std::invalid_argument("authored tile surface tag count");
    result.texture_ids = requested_texture_ids(mesh);
    result.colour_ranges = contiguous_mesh_visibility_ranges(mesh,512U);
    if (mesh.vertices.size()>=1024U) {
        const auto started = std::chrono::steady_clock::now();
        result.compact = compact_tile_mesh(mesh,surface_tags);
        result.dictionary = result.compact.dictionary.surface_tags_packed &&
            result.compact.bytes() < mesh.vertices.size()*sizeof(RoadRenderVertex) +
                mesh.indices.size()*sizeof(std::uint32_t)+surface_tags.size();
        result.packing_ms = std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-started).count();
    }
    const auto classify_started=std::chrono::steady_clock::now();
    result.glass_ranges=transparent_mesh_ranges(mesh,mesh.indices,[&](std::uint32_t vertex) {
        return is_authored_clear_glazing(surface_tags[vertex],mesh.vertices[vertex].road_profile,
            mesh.vertices[vertex].asset_material) ||
            is_vehicle_clear_glazing(surface_tags[vertex],mesh.vertices[vertex].road_flags);
    });
    const auto& compact = result.compact;
    if (result.dictionary && compact.shared_shape_mode())
        pack_glass_indices(std::span(compact.shared_shape_indices), result.glass_ranges, result.glass_indices);
    else if (result.dictionary && compact.narrow_indices)
        pack_glass_indices(std::span(compact.indices16), result.glass_ranges, result.glass_indices);
    else if (result.dictionary)
        pack_glass_indices(std::span(compact.indices32), result.glass_ranges, result.glass_indices);
    else
        pack_glass_indices(std::span(mesh.indices), result.glass_ranges, result.glass_indices);
    result.glass_blocks = glass_range_blocks(result.glass_ranges);
    result.classification_ms = std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-classify_started).count();
    return result;
}

bool Dx12Renderer::stage_authored_building_tile(std::uint64_t key, std::uint64_t revision,
    const RoadRenderMesh& mesh, const MeshVisibilityRange& bounds,
    std::span<const std::uint8_t> surface_tags,
    std::span<const MeshVisibilityRange> smoke_ranges, std::size_t budget, bool loading,
    PreparedAuthoredBuildingTile* prepared) {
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
        double& total;
        std::chrono::steady_clock::time_point started;
        ~ChargeTime() { const auto elapsed=std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count(); accumulated+=elapsed;total+=elapsed; }
    } charge{authored_tile_frame_ms_, authored_tile_metrics_.stage_cpu_ms, started};
    auto& tile = authored_building_tiles_[key];
    const auto cancel = [&] {
        material_requests_dirty_ = true;
        for (auto& buffer : tile.next_buffers) retire_default_buffer(buffer);
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        tile.next_bytes = 0;
        tile.progress = {};
        tile.sizes = {};tile.next_compact={};tile.next_dictionary_enabled=false;tile.next_narrow_indices=false;tile.next_shared_shapes=false;
        tile.next_smoke_ranges.clear();
        tile.next_glass_ranges.clear();
        tile.next_glass_blocks.clear();
        tile.next_glass_indices = {};
        tile.next_colour_ranges = std::vector<MeshVisibilityRange>{};
        tile.staging = tile.ready = false;
        ++authored_tile_metrics_.cancelled;
    };
    if (tile.published && tile.revision == revision) {
        if (tile.staging) cancel();
        return true;
    }
    if (tile.staging && tile.next_revision != revision) cancel();
    if (tile.staging && tile.ready) return true;
    // Delay unprepared work once this frame has already used its slice.
    const std::size_t frame_byte_limit = (loading ? 32U : 8U) * 1024U * 1024U;
    const double frame_time_limit_ms = construction_upload_slice_ms(frame_metrics_.wait_for_frame_ms,loading);
    if (!empty && (budget == 0U || authored_tile_frame_bytes_ >= frame_byte_limit ||
        authored_tile_frame_ms_ >= frame_time_limit_ms)) return false;
    if (!tile.staging) {
        auto data = prepared ? std::move(*prepared) : prepare_authored_building_tile(mesh,surface_tags);
        material_requests_dirty_ = true;
        tile.next_texture_ids = std::move(data.texture_ids);
        tile.next_compact = std::move(data.compact);
        tile.next_dictionary_enabled = data.dictionary;
        tile.next_shared_shapes = data.dictionary && tile.next_compact.shared_shape_mode();
        tile.next_narrow_indices = data.dictionary && !tile.next_shared_shapes && tile.next_compact.narrow_indices;
        if (!empty && mesh.vertices.size()>=1024U) {
            authored_tile_metrics_.compact_source_vertices+=mesh.vertices.size();
            authored_tile_metrics_.compact_stored_vertices+=data.dictionary ?
                tile.next_compact.dictionary.vertices.size() : mesh.vertices.size();
            authored_tile_metrics_.compact_source_indices_bytes+=mesh.indices.size()*sizeof(std::uint32_t);
            authored_tile_metrics_.compact_stored_indices_bytes+=data.dictionary ?
                tile.next_compact.index_bytes().size() : mesh.indices.size()*sizeof(std::uint32_t);
            if (!data.dictionary) tile.next_compact={};
            ++authored_tile_metrics_.dictionary_tiles;
            authored_tile_metrics_.dictionary_source_bytes+=mesh.vertices.size()*sizeof(RoadRenderVertex);
            authored_tile_metrics_.dictionary_stored_bytes+=data.dictionary ?
                tile.next_compact.vertex_bytes() : mesh.vertices.size()*sizeof(RoadRenderVertex);
            authored_tile_metrics_.dictionary_build_ms+=data.packing_ms;
        }
        tile.staging = true;
        tile.next_revision = revision;
        tile.next_count = static_cast<std::uint32_t>(mesh.indices.size());
        tile.next_bounds = bounds;
        tile.next_bounds.first = 0;
        tile.next_bounds.count = tile.next_count;
        tile.next_smoke_ranges.assign(smoke_ranges.begin(), smoke_ranges.end());
        tile.next_colour_ranges = std::move(data.colour_ranges);
        tile.next_glass_ranges = std::move(data.glass_ranges);
        tile.next_glass_blocks = std::move(data.glass_blocks);
        tile.next_glass_indices = std::move(data.glass_indices);
        authored_tile_metrics_.classification_ms+=data.classification_ms;
    }
    const std::array<std::span<const std::byte>,5> sources=empty ?
        std::array<std::span<const std::byte>,5>{} :
        std::array<std::span<const std::byte>,5>{tile.next_dictionary_enabled ?
            tile.next_compact.gpu_vertices() : std::as_bytes(std::span(mesh.vertices)),
            tile.next_dictionary_enabled ? tile.next_compact.index_bytes() : std::as_bytes(std::span(mesh.indices)),
            tile.next_dictionary_enabled ? std::as_bytes(tile.next_compact.gpu_surface_tags()) : std::as_bytes(surface_tags),
            tile.next_compact.gpu_attributes(), tile.next_glass_indices};
    if(tile.sizes==std::array<std::size_t,5>{}) {
        for (std::size_t i = 0; i < sources.size(); ++i) {
            tile.sizes[i] = sources[i].size();
            authored_tile_metrics_.requested += sources[i].size();
        }
    }
    for (std::size_t i = 0; i < sources.size(); ++i)
        if (tile.sizes[i] != sources[i].size()) return false;
    if (empty) { tile.ready = true; return true; }
    // Initial city loading uses a wider CPU time slice without increasing
    // the shared byte/resource caps or changing ordinary interactive updates.
    // Counters remain shared across all tile calls in this rendered frame.
    const std::size_t creation_limit = loading ? 48U : staged_resource_creation_limit;
    budget = std::min(budget, frame_byte_limit - authored_tile_frame_bytes_);
    begin_prewarm_frame();
    const auto exhausted = [&] {
        return authored_tile_frame_ms_ + std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count() >= frame_time_limit_ms;
    };
    if (!tile.next_buffers[0]) {
        if (exhausted() || prewarm_external_resource_creations_this_frame_ +
            prewarm_default_allocations_this_frame_ + prewarm_upload_creations_this_frame_ >=
            creation_limit) return false;
        std::size_t bytes=0;
        for(std::size_t i=0;i<sources.size();++i) {
            bytes=align_up(bytes,256U);tile.next_offsets[i]=bytes;bytes+=sources[i].size();
        }
        const auto capacity=align_up(bytes,4096U);
        // One arena per tile: vertex, index, tag and attribute streams retain
        // their exact bytes while sharing allocation/retirement/upload state.
        const auto allocate_started=std::chrono::steady_clock::now();
        replace_default_buffer(tile.next_buffers[0], capacity, capacity + capacity / 4U);
        authored_tile_metrics_.allocation_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-allocate_started).count();
        ++prewarm_default_allocations_this_frame_;
        prewarm_reserved_bytes_this_frame_ += capacity;
        tile.next_bytes=static_cast<std::size_t>(tile.next_buffers[0]->size_bytes());
        authored_tile_metrics_.staging_bytes+=tile.next_bytes;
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
            const auto queue_started=std::chrono::steady_clock::now();
            queue_default_upload(*tile.next_buffers[0], sources[i].subspan(tile.progress[i], count),
                tile.next_offsets[i]+tile.progress[i], true);
            authored_tile_metrics_.queue_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-queue_started).count();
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
    tile.next_compact={}; // Keep only the one currently uploading tile expanded.
    tile.next_glass_indices = {};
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
        tile.offsets=tile.next_offsets;tile.used_sizes=tile.sizes;
        tile.dictionary=tile.next_dictionary_enabled;tile.shared_shapes=tile.next_shared_shapes;
        tile.narrow_indices=tile.next_narrow_indices;
        tile.bytes = tile.next_bytes;
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        authored_tile_metrics_.resident_bytes += tile.bytes;
        tile.next_bytes = 0;
        tile.count = tile.next_count;
        if (tile.count) ++authored_tile_metrics_.resident_tiles;
        tile.bounds = tile.next_bounds;
        tile.colour_ranges = std::move(tile.next_colour_ranges);
        tile.texture_ids = std::move(tile.next_texture_ids);
        tile.smoke_ranges = std::move(tile.next_smoke_ranges);
        tile.glass_ranges = std::move(tile.next_glass_ranges);
        tile.glass_blocks = std::move(tile.next_glass_blocks);
        tile.revision = revision;
        tile.published = true;
        tile.staging = tile.ready = false;
        tile.progress = {};
        tile.sizes = {};
        ++authored_tile_metrics_.updates;
        changed = true;
    }
    if (changed) {
        ++authored_tile_revision_;
        material_requests_dirty_ = true;
    }
    return true;
}

void Dx12Renderer::set_authored_building_tiles_visible(bool visible) noexcept {
    if (authored_building_tiles_visible_ == visible) return;
    authored_building_tiles_visible_ = visible;
    material_requests_dirty_ = true;
    ++authored_tile_revision_;
}

void Dx12Renderer::cancel_authored_building_tile_updates() {
    for (auto& [key, tile] : authored_building_tiles_) {
        if (!tile.staging) continue;
        material_requests_dirty_ = true;
        for (auto& buffer : tile.next_buffers) retire_default_buffer(buffer);
        authored_tile_metrics_.staging_bytes -= tile.next_bytes;
        tile.next_bytes = 0;
        tile.progress = {};
        tile.sizes = {};tile.next_compact={};tile.next_dictionary_enabled=false;tile.next_narrow_indices=false;tile.next_shared_shapes=false;
        tile.next_smoke_ranges.clear();
        tile.next_glass_ranges.clear();
        tile.next_glass_blocks.clear();
        tile.next_glass_indices = {};
        tile.next_colour_ranges = std::vector<MeshVisibilityRange>{};
        tile.staging = tile.ready = false;
        ++authored_tile_metrics_.cancelled;
    }
}

BuildingBodyProof Dx12Renderer::request_authored_body_source(std::uint64_t source,int layer) noexcept {
    if(!body_wanted_.request || body_wanted_.source!=source || body_wanted_.layer!=layer)
        body_wanted_={source,++body_request_serial_,layer,true};
    else body_wanted_.valid=true;
    return body_wanted_;
}

void Dx12Renderer::clear_authored_building_tiles() {
    material_requests_dirty_ = true;
    body_wanted_={};body_published_={};body_scene_complete_=false;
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
    const auto prepared = prepare_authored_building_tile(mesh, surface_tags);
    const auto& compact = prepared.compact;
    const bool shared_shapes = prepared.dictionary && compact.shared_shape_mode();
    const bool narrow_indices = prepared.dictionary && !shared_shapes && compact.narrow_indices;
    if (tile.dictionary != prepared.dictionary || tile.shared_shapes != shared_shapes ||
        tile.narrow_indices != narrow_indices) return false;
    std::array<Dx12Buffer*, 5> buffers;
    buffers.fill(tile.buffers[0].get());
    const std::array<std::span<const std::byte>, 5> sources = mesh.indices.empty() ?
        std::array<std::span<const std::byte>, 5>{} :
        std::array<std::span<const std::byte>, 5>{
            tile.dictionary ? compact.gpu_vertices() : std::as_bytes(std::span(mesh.vertices)),
            tile.dictionary ? compact.index_bytes() : std::as_bytes(std::span(mesh.indices)),
            tile.dictionary ? std::as_bytes(compact.gpu_surface_tags()) : std::as_bytes(surface_tags),
            tile.dictionary ? compact.gpu_attributes() : std::span<const std::byte>{},
            prepared.glass_indices};
    return verify_buffer_uploads(buffers, sources, tile.offsets);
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
    if (changed) {
        ++building_detail_revision_;
        material_requests_dirty_ = true;
    }
}

void Dx12Renderer::clear_building_details() {
    material_requests_dirty_ = true;
    building_detail_capacity_rejections_.clear();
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
    material_requests_dirty_ = true;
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
        tile.next_texture_ids.clear();
        tile.next_overlay_pass_bins = {};
        tile.staging_indices.clear();
        tile.next_bytes = 0;
    }
}

void Dx12Renderer::select_building_details(std::span<const std::uint64_t> keys) {
    ++building_detail_clock_;
    if (selected_building_details_.size() != keys.size() ||
        !std::equal(keys.begin(),keys.end(),selected_building_details_.begin())) {
        selected_building_details_.assign(keys.begin(),keys.end());
        material_requests_dirty_ = true;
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
        it->second.generation == building_detail_generation_ &&
        building_detail_publication_.accepts(it->second.city_epoch);
}

bool Dx12Renderer::overlay_pass_ranges_active() const noexcept {
    return !overlay_pass_range_bypass_;
}

bool Dx12Renderer::stage_building_detail(std::uint64_t key, const RoadRenderMesh& mesh, std::uint64_t city_epoch, std::size_t budget) {
    if (!initialized_ || !budget || !building_detail_publication_.accepts(city_epoch)) return false;
    if (has_building_detail(key)) return true;
    const auto existing = building_details_.find(key);
    const bool prepare = existing == building_details_.end() || existing->second.traffic_values.empty();
    std::vector<std::uint8_t> prepared_traffic;
    std::vector<MeshVisibilityRange> prepared_smoke, prepared_colour;
    OverlayPassBins prepared_bins;
    std::vector<std::uint32_t> prepared_indices;
    if (prepare) {
        prepared_traffic = authored_surface_tags(mesh);
        prepared_smoke = industrial_smoke_ranges(mesh.vertices,mesh.indices);
        prepared_colour = contiguous_mesh_visibility_ranges(mesh,64U);
        prepared_bins = build_overlay_pass_bins(mesh,prepared_traffic,prepared_colour);
        prepared_indices = std::move(prepared_bins.upload_indices);
    }
    const auto staged_count = prepare ?
        (prepared_indices.empty() ? mesh.indices.size() : prepared_indices.size()) :
        (existing->second.staging_indices.empty() ? mesh.indices.size() : existing->second.staging_indices.size());
    const auto bytes = align_up(mesh.vertices.size()*sizeof(RoadRenderVertex),4096U) +
        align_up(staged_count*sizeof(std::uint32_t),4096U) + align_up(mesh.vertices.size(),4096U);
    constexpr std::size_t minimum_capacity = 256U*1024U*1024U;
    constexpr std::size_t maximum_capacity = 1536U*1024U*1024U;
    // Retain the established minimum on small adapters, but let a larger
    // active working set use a conservative share of available local memory.
    // CurrentUsage already includes the resident cache, so add its bytes back
    // before deriving the cache's total limit. Leave substantial headroom for
    // the rest of the renderer and for allocations outside this process.
    std::size_t resident_bytes = 0U;
    for (const auto& [id, resident] : building_details_) {
        (void)id;
        resident_bytes += resident.bytes + resident.next_bytes;
    }
    std::size_t capacity = minimum_capacity;
    ComPtr<IDXGIAdapter3> detail_adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO detail_memory{};
    if (factory_ && device_ &&
        SUCCEEDED(factory_->EnumAdapterByLuid(device_->GetAdapterLuid(), IID_PPV_ARGS(&detail_adapter))) &&
        SUCCEEDED(detail_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &detail_memory))) {
        const auto reserve = std::max<std::uint64_t>(512ULL*1024ULL*1024ULL, detail_memory.Budget / 5U);
        const auto available = detail_memory.Budget > detail_memory.CurrentUsage &&
            detail_memory.Budget - detail_memory.CurrentUsage > reserve ?
            detail_memory.Budget - detail_memory.CurrentUsage - reserve : 0U;
        const auto adaptive = std::min<std::uint64_t>(maximum_capacity,
            static_cast<std::uint64_t>(resident_bytes) + available / 2U);
        capacity = std::max(minimum_capacity, static_cast<std::size_t>(adaptive));
    }
    const std::size_t tile_capacity = std::clamp<std::size_t>(selected_building_details_.size(), 128U, 512U);
    const auto reject_capacity = [&](const char* reason, std::size_t used, std::size_t limit) {
        if (building_detail_capacity_rejections_.insert(key).second)
            core::log_format(core::LogLevel::Warning,
                "Building detail staging capacity: key={} reason={} incoming={} used={} limit={} resident={} selected={}",
                key, reason, bytes, used, limit, building_details_.size(), selected_building_details_.size());
        return false;
    };
    if (bytes > minimum_capacity) return reject_capacity("tile_size", 0U, minimum_capacity);
    if (!building_details_.contains(key)) {
        std::size_t used = 0;
        for (const auto& [id,tile] : building_details_) used += tile.bytes;
        while (building_details_.size() >= tile_capacity || used + bytes > capacity) {
            auto victim = building_details_.end();
            for (auto it=building_details_.begin(); it!=building_details_.end(); ++it)
                if (!it->second.active && (victim==building_details_.end() ||
                    it->second.last_used < victim->second.last_used)) victim=it;
            if (victim==building_details_.end())
                return reject_capacity("all_residents_active", used, capacity);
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
        const std::size_t transient_capacity = capacity + 128U*1024U*1024U;
        std::size_t transient_used = 0;
        for (const auto& [id, resident] : building_details_) {
            (void)id;
            transient_used += resident.bytes + resident.next_bytes;
        }
        if (transient_used + bytes > transient_capacity)
            return reject_capacity("transient_insert", transient_used, transient_capacity);
        auto& tile = building_details_[key];
        material_requests_dirty_ = true;
        tile.bytes = bytes;
        tile.bounds = mesh_vertex_bounds(mesh.vertices);
        tile.texture_ids = requested_texture_ids(mesh);
        tile.traffic_values = std::move(prepared_traffic);
        tile.smoke_ranges = std::move(prepared_smoke);
        tile.colour_ranges = std::move(prepared_colour);
        tile.overlay_pass_bins = std::move(prepared_bins);
        tile.staging_indices = std::move(prepared_indices);
        tile.active = std::find(selected_building_details_.begin(),selected_building_details_.end(),key) != selected_building_details_.end();
        tile.last_used = building_detail_clock_;
    }
    auto& tile = building_details_.at(key);
    const bool replacing = tile.ready && tile.generation != building_detail_generation_;
    if (tile.traffic_values.empty()) {
        if (replacing) {
            // A complete old tile and a complete replacement coexist only
            // during upload. Bound that temporary overlap separately from the
            // resident cache instead of silently counting one copy.
            const std::size_t transient_capacity = capacity + 128U*1024U*1024U;
            std::size_t used = 0;
            for (const auto& [id, resident] : building_details_) {
                (void)id;
                used += resident.bytes + resident.next_bytes;
            }
            if (used + bytes > transient_capacity)
                return reject_capacity("transient_replacement", used, transient_capacity);
            tile.next_bytes = bytes;
        } else tile.bytes = bytes;
        material_requests_dirty_ = true;
        if (replacing) {
            tile.next_bounds = mesh_vertex_bounds(mesh.vertices);
            tile.next_texture_ids = requested_texture_ids(mesh);
        } else {
            tile.bounds = mesh_vertex_bounds(mesh.vertices);
            tile.texture_ids = requested_texture_ids(mesh);
        }
        tile.traffic_values = std::move(prepared_traffic);
        if (replacing) {
            tile.next_smoke_ranges = std::move(prepared_smoke);
            tile.next_colour_ranges = std::move(prepared_colour);
            tile.next_overlay_pass_bins = std::move(prepared_bins);
        } else {
            tile.smoke_ranges = std::move(prepared_smoke);
            tile.colour_ranges = std::move(prepared_colour);
            tile.overlay_pass_bins = std::move(prepared_bins);
        }
        tile.staging_indices = std::move(prepared_indices);
        tile.progress = {};
    }
    const auto index_values = tile.staging_indices.empty() ? std::span<const std::uint32_t>(mesh.indices) :
        std::span<const std::uint32_t>(tile.staging_indices);
    const std::array<std::span<const std::byte>,3> sources{
        std::as_bytes(std::span(mesh.vertices)),std::as_bytes(index_values),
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
        material_requests_dirty_ = true;
        retire_default_buffer(tile.vertices);
        retire_default_buffer(tile.indices);
        retire_default_buffer(tile.traffic);
        tile.vertices = std::move(tile.next_vertices);
        tile.indices = std::move(tile.next_indices);
        tile.traffic = std::move(tile.next_traffic);
        tile.bounds = tile.next_bounds;
        tile.smoke_ranges = std::move(tile.next_smoke_ranges);
        tile.colour_ranges = std::move(tile.next_colour_ranges);
        tile.texture_ids = std::move(tile.next_texture_ids);
        tile.overlay_pass_bins = std::move(tile.next_overlay_pass_bins);
        tile.bytes = tile.next_bytes;
        tile.next_bytes = 0;
    }
    tile.ready = true;
    tile.generation = building_detail_generation_;
    tile.city_epoch = city_epoch;
    building_detail_capacity_rejections_.erase(key);
    // Upload staging owns its copy now; do not retain a second CPU tag array
    // for every ready facade tile while fine visibility metadata is resident.
    std::vector<std::uint8_t>{}.swap(tile.traffic_values);
    std::vector<std::uint32_t>{}.swap(tile.staging_indices);
    ++building_detail_revision_;
    return true;
}

void Dx12Renderer::set_authored_building_mesh(const RoadRenderMesh& mesh) {
    clear_glass_sort_cache();
    if (!initialized_) return;
    authored_texture_requests_ = requested_texture_ids(mesh);
    material_requests_dirty_ = true;
    ++authored_visibility_revision_;
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        retire_default_buffer(authored_building_vertex_buffer_);
        retire_default_buffer(authored_building_index_buffer_);
        retire_default_buffer(authored_glass_index_buffer_);
        retire_default_buffer(authored_building_traffic_buffer_);
        authored_building_index_count_ = 0U;
        authored_glass_index_count_ = 0U;

        authored_glass_ranges_.clear();
        authored_glass_blocks_.clear();
        authored_glass_block_ranges_.clear();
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
    authored_glass_ranges_=transparent_mesh_ranges(mesh,glass_indices,[](std::uint32_t) {return true;});
    authored_glass_blocks_=glass_range_blocks(authored_glass_ranges_);
    authored_glass_block_ranges_.clear();
    authored_glass_block_ranges_.reserve(authored_glass_blocks_.size());
    for (const auto& block:authored_glass_blocks_)
        authored_glass_block_ranges_.push_back(glass_block_contiguous_range(block,authored_glass_ranges_,glass_indices.size()));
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
        retire_default_buffer(tile.billboard_profiles);
    }
    resident_vegetation_tiles_.clear();
    vegetation_retained_tiles_.clear();
    active_vegetation_scene_.reset();
    staging_vegetation_scene_.reset();
    queued_vegetation_scene_.reset();
    vegetation_exclusion_safe_scene_.reset();
    vegetation_exclusion_safe_tiles_.clear();
    vegetation_staging_cursor_ = 0U;
    resident_vegetation_mode_ = false;
    ++vegetation_scene_revision_;
    vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
    vegetation_visibility_metrics_.resident_instances = 0U;
    vegetation_visibility_metrics_.resident_tiles = 0U;
    vegetation_visibility_metrics_.pending_tiles = 0U;
    vegetation_visibility_metrics_.selected_shadow_triangles = {};
}

void Dx12Renderer::set_vegetation_exclusion_safe_scene(
    std::shared_ptr<const PreparedVegetationScene> scene) {
    if (scene == vegetation_exclusion_safe_scene_) return;
    vegetation_exclusion_safe_scene_ = std::move(scene);
    vegetation_exclusion_safe_tiles_.clear();
    if (vegetation_exclusion_safe_scene_ && !vegetation_exclusions_.empty()) {
        vegetation_exclusion_safe_tiles_.reserve(vegetation_exclusion_safe_scene_->tiles.size());
        for (const auto& tile : vegetation_exclusion_safe_scene_->tiles)
            vegetation_exclusion_safe_tiles_.insert(tile.get());
    }
    if (!vegetation_exclusions_.empty())
        vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
}

void Dx12Renderer::set_terrain_vegetation_exclusions(
    std::span<const building::ParcelFootprint> footprints,
    std::shared_ptr<const PreparedVegetationScene> safe_scene,
    std::span<const land_use::PlacedArea> areas) {
    vegetation_exclusions_ = vegetation_facility_exclusions(footprints, areas);
    ++vegetation_exclusion_revision_;
    vegetation_exclusion_safe_scene_.reset();
    vegetation_exclusion_safe_tiles_.clear();
    set_vegetation_exclusion_safe_scene(std::move(safe_scene));
    vegetation_visibility_dirty_ = vegetation_shadow_visibility_dirty_ = true;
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
    // App publications have already been checked against the current sites.
    // Any older active or staging tile still needs the fallback draw mask.
    set_vegetation_exclusion_safe_scene(scene);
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
    const auto started=std::chrono::steady_clock::now();
    const auto retire_some=[&] {
        const auto retirement_started=std::chrono::steady_clock::now();
        std::size_t retired=0U;
        for (auto it=resident_vegetation_tiles_.begin();it!=resident_vegetation_tiles_.end() && retired<2U;) {
            if (vegetation_retained_tiles_.contains(it->first)) {++it;continue;}
            retire_default_buffer(it->second.buffer);
            retire_default_buffer(it->second.billboard_profiles);
            auto data=std::move(it->second.data);
            vegetation_release_jobs_.submit([data=std::move(data)]() mutable {data.reset();});
            it=resident_vegetation_tiles_.erase(it);
            ++retired;
            if (std::chrono::steady_clock::now()-retirement_started>=std::chrono::microseconds(350)) break;
        }
    };
    if (!staging_vegetation_scene_ && queued_vegetation_scene_) {
        staging_vegetation_scene_=std::move(queued_vegetation_scene_);
        vegetation_staging_cursor_=0U;
        vegetation_retained_tiles_.clear();
        for (const auto& tile:staging_vegetation_scene_->tiles) vegetation_retained_tiles_.insert(tile.get());
        if (active_vegetation_scene_)
            for (const auto& tile:active_vegetation_scene_->tiles) vegetation_retained_tiles_.insert(tile.get());
    }
    if (!staging_vegetation_scene_) {retire_some();return;}
    constexpr std::size_t byte_budget=512U*1024U,allocation_budget=2U;
    std::size_t uploaded=0U,allocations=0U;
    const auto exhausted=[&] {return allocations>=allocation_budget || uploaded>=byte_budget ||
        std::chrono::steady_clock::now()-started>=std::chrono::microseconds(1500);};
    const auto& wanted=staging_vegetation_scene_->tiles;
    while (vegetation_staging_cursor_<wanted.size() && !exhausted()) {
        const auto& data=wanted[vegetation_staging_cursor_];
        auto [found,inserted]=resident_vegetation_tiles_.try_emplace(data.get());
        auto& tile=found->second;
        if (inserted) tile.data=data;
        if (tile.uploaded_mask==15U) {
            ++vegetation_visibility_metrics_.tile_reuses;
            ++vegetation_staging_cursor_;
            continue;
        }
        const auto bytes=std::as_bytes(std::span<const TerrainVegetationInstance>(data->packed_instances));
        if (!bytes.empty()) {
            if (!(tile.uploaded_mask&1U)) {
                std::size_t offset=0U;
                for (std::size_t variant=0;variant<vegetation_prototype_count;++variant) {
                    tile.offsets[variant]=static_cast<std::uint32_t>(offset);
                    offset+=data->instances[variant].size();
                }
                const auto capacity=std::bit_ceil(std::max<std::size_t>(4096U,bytes.size()));
                replace_default_buffer(tile.buffer,capacity,capacity*2U);
                queue_default_upload(*tile.buffer,bytes,0U,false);
                tile.uploaded_mask|=1U;
                uploaded+=bytes.size(); ++allocations;
                if (exhausted()) break;
            }
            if (!(tile.uploaded_mask&2U)) {
                static const auto profiles=[] {
                    std::array<ForestBillboardProfile,forest_species.size()> result{};
                    for (unsigned i=0;i<result.size();++i) result[i]=forest_billboard_profile(i);
                    return result;
                }();
                std::vector<ForestBillboardProfile> packed;
                packed.reserve(data->packed_instances.size());
                for (const auto& instance:data->packed_instances) {
                    const auto species=((instance.land_cover&terrain_vegetation_species_mask)>>
                        terrain_vegetation_species_shift)%forest_species.size();
                    packed.push_back(profiles[species]);
                }
                const auto profile_bytes=std::as_bytes(std::span<const ForestBillboardProfile>(packed));
                const auto capacity=std::bit_ceil(std::max<std::size_t>(4096U,profile_bytes.size()));
                replace_default_buffer(tile.billboard_profiles,capacity,capacity*2U);
                queue_default_upload(*tile.billboard_profiles,profile_bytes,0U,false);
                tile.uploaded_mask|=2U;
                uploaded+=profile_bytes.size(); ++allocations;
            }
        }
        tile.uploaded_mask=15U;
        ++vegetation_visibility_metrics_.tile_uploads;
        ++vegetation_staging_cursor_;
        ++vegetation_scene_revision_;
        vegetation_visibility_dirty_=vegetation_shadow_visibility_dirty_=true;
    }
    auto& metrics=vegetation_visibility_metrics_;
    ++metrics.staging_frames;
    metrics.upload_bytes+=uploaded;
    metrics.staging_max_bytes=std::max<std::uint64_t>(metrics.staging_max_bytes,uploaded);
    frame_metrics_.last_upload_bytes+=uploaded;
    metrics.pending_tiles=wanted.size()-vegetation_staging_cursor_+
        (queued_vegetation_scene_?queued_vegetation_scene_->tiles.size():0U);
    if (vegetation_staging_cursor_==wanted.size()) {
        auto previous=std::move(active_vegetation_scene_);
        active_vegetation_scene_=std::move(staging_vegetation_scene_);
        if (previous) vegetation_release_jobs_.submit([previous=std::move(previous)]() mutable {previous.reset();});
        ++vegetation_scene_revision_; ++metrics.scene_installs;
        metrics.resident_tiles=active_vegetation_scene_->tiles.size();
        metrics.resident_instances=active_vegetation_scene_->instance_count;
        vegetation_visibility_dirty_=vegetation_shadow_visibility_dirty_=true;
        vegetation_color_draws_.clear();
        for (auto& draws:vegetation_shadow_draws_) draws.clear();
        auto& keep=vegetation_retained_tiles_;
        keep.clear();
        keep.reserve(active_vegetation_scene_->tiles.size()+
            (queued_vegetation_scene_?queued_vegetation_scene_->tiles.size():0U));
        for (const auto& tile:active_vegetation_scene_->tiles) keep.insert(tile.get());
        if (queued_vegetation_scene_)
            for (const auto& tile:queued_vegetation_scene_->tiles) keep.insert(tile.get());
    }
    retire_some();
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    metrics.staging_ms+=elapsed;
    metrics.staging_max_ms=std::max(metrics.staging_max_ms,elapsed);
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
        tuning.get(VisualTuningId::VegetationDetail), .5F, 2.0F) *
        tuning.get(VisualTuningId::VegetationLodBias);
}

unsigned Dx12Renderer::shadow_cascade_resolution(std::size_t cascade) const noexcept {
    return cascade == 0U || cinematic_ ? shadow_map_size_ :
        static_cast<unsigned>(shadow_map_size_ * visual_tuning_.get(VisualTuningId::ShadowFarResolution));
}

void Dx12Renderer::update_resident_vegetation_visibility() {
    stage_resident_vegetation();
    if (!active_vegetation_scene_ && !staging_vegetation_scene_) return;
    const double aspect = extent_.height ? static_cast<double>(extent_.width)/extent_.height : 1.0;
    const auto constants = camera_root_constants(camera_,aspect,false);
    const auto solar_hour = std::round(wrap_hour(time_of_day_hours_)*10.0)/10.0;
    const auto light = evaluate_solar_lighting(static_cast<float>(solar_hour),visual_season(), visual_tuning_.get(VisualTuningId::SunAzimuthOffset),
        visual_tuning_.get(VisualTuningId::EveningSunStrength));
    std::array<std::uint32_t,26U> key{};
    for (std::size_t i=0U;i<20U;++i) key[i]=std::bit_cast<std::uint32_t>(constants[i]);
    for (std::size_t i=0U;i<3U;++i) key[20U+i]=std::bit_cast<std::uint32_t>(light.direction[i]);
    const bool coarse_shadow_snap = gpu_budget_status().material_scale < .5F;
    key[23U]=visual_quality_ ^ std::bit_cast<std::uint32_t>(
        visual_tuning_.get(VisualTuningId::ShadowDistance)) ^
        std::bit_cast<std::uint32_t>(visual_tuning_.get(VisualTuningId::ShadowLength)) ^
        (active_shadow_cascades() << 24U) ^ (coarse_shadow_snap ? 0x80000000U : 0U) ^
        (presentation_moving_ ? 0x40000000U : 0U) ^
        (presentation_photo_ ? 0x20000000U : 0U);
    const float stand_lod_scale=vegetation_lod_scale_for_camera(camera_,scene_extent_.height,effective_visual_tuning());
    key[24U]=std::bit_cast<std::uint32_t>(stand_lod_scale);
    key[25U]=scene_extent_.height;
    if (!vegetation_visibility_dirty_ && key==vegetation_visibility_key_) return;
    const auto started=std::chrono::steady_clock::now();
    vegetation_visibility_key_=key;
    vegetation_visibility_dirty_=false;
    vegetation_shadow_visibility_dirty_=false;
    vegetation_color_draws_.clear();
    for (auto& draws:vegetation_shadow_draws_) draws.clear();
    const MeshVisibilityFrustum camera_frustum(constants);
    const bool validated_coarse_shadow=stable_shadow_snap_enabled() && coarse_shadow_snap_allowed(shadow_map_size_,shadow_cascade_resolution(1U),cinematic_,diagnostic_shadow_snap_step());
    const auto cascade_cameras=sun_shadow_cameras(camera_,light.direction,
        shadow_cache_snap_resolution(camera_,scene_extent_.height,shadow_map_size_,coarse_shadow_snap&&!cinematic_,
            validated_coarse_shadow),
        visual_tuning_.get(VisualTuningId::ShadowCascadeSpread),
        validated_coarse_shadow,(!cinematic_ && !presentation_photo_ && !deterministic_capture_)?(presentation_moving_?2U:1U):1U,
        active_shadow_cascades(), visual_tuning_.get(VisualTuningId::ShadowDistance), visual_tuning_.get(VisualTuningId::ShadowLength));
    const std::array<MeshVisibilityFrustum,3U> shadow_frusta{
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[0U],1.0),false),
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[1U],1.0),false),
        MeshVisibilityFrustum(camera_root_constants(cascade_cameras[2U],1.0),false)};
    const std::size_t cascade_count=active_shadow_cascades();
    const bool shadow_active=camera_.world_height<=(visual_quality_==0U?2400.0:12000.0) *
        visual_tuning_.get(VisualTuningId::ShadowDistance) &&
        metro_zoom_band(camera_.world_height,aspect)<=MetroZoomBand::Block;
    auto& metrics=vegetation_visibility_metrics_;
    metrics.selected_shadow_triangles = {};
    const auto append=[&](auto& draws,const ResidentVegetationTile& tile,std::uint32_t variant,
        const VegetationVisibilityChunk& chunk,std::uint32_t geometry_lod,
        const VegetationTileExclusionMask* mask,std::uint32_t tiny_weight=0U) {
        std::size_t visible=0U;
        for_each_vegetation_allowed_range(mask,variant,chunk.first,chunk.count,
            [&](std::size_t range_first,std::size_t range_count) {
            const auto first=static_cast<std::uint32_t>(range_first)+
                (geometry_lod==4U?tile.offsets[variant]:0U);
            const auto draw_variant=geometry_lod==4U?0U:variant;
            visible+=range_count;
            if (!draws.empty()) {
                auto& previous=draws.back();
                if(previous.tile==&tile && previous.variant==draw_variant && previous.geometry_lod==geometry_lod &&
                    previous.tiny_weight==tiny_weight && previous.first+previous.count==first) {
                    previous.count+=static_cast<std::uint32_t>(range_count);
                    return;
                }
            }
            draws.push_back(VegetationDraw{&tile,draw_variant,first,
                static_cast<std::uint32_t>(range_count),geometry_lod,tiny_weight});
        });
        return visible;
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
    const double pixel_quality=visual_tuning_.get(VisualTuningId::DetailRadius)*
        visual_tuning_.get(VisualTuningId::VegetationDetail)*
        (.25/visual_tuning_.get(VisualTuningId::DetailPixelThreshold));
    const auto visit=[&](const std::shared_ptr<const PreparedVegetationTile>& prepared) {
        const auto found=resident_vegetation_tiles_.find(prepared.get());
        if(found==resident_vegetation_tiles_.end() || found->second.uploaded_mask!=15U) return;
        ++drawn_tiles;
        drawn_instances+=prepared->packed_instances.size();
        auto& tile=found->second;
        const VegetationTileExclusionMask* mask=nullptr;
        if (!vegetation_exclusions_.empty() &&
            !vegetation_exclusion_safe_tiles_.contains(prepared.get())) {
            if (tile.exclusion_revision != vegetation_exclusion_revision_) {
                auto rebuilt=vegetation_tile_exclusion_mask(*prepared,vegetation_exclusions_);
                tile.exclusion_mask=rebuilt.restricted ?
                    std::make_unique<VegetationTileExclusionMask>(std::move(rebuilt)) : nullptr;
                tile.exclusion_revision=vegetation_exclusion_revision_;
            }
            mask=tile.exclusion_mask.get();
        }
        for(std::uint32_t variant=0U;variant<vegetation_prototype_count;++variant) {
            for(const auto& chunk:prepared->chunks[variant]) {
                metrics.examined_instances+=chunk.count;
                const bool colour_owner=vegetation_chunk_has_colour_owner(chunk,prepared->lod,
                    camera_.center_x,camera_.center_y,stand_lod_scale,variant==vegetation_stand_variant);
                if(colour_owner && camera_frustum.visible(chunk.bounds)) {
                    std::size_t visible=0U;
                    if(variant<forest_species.size()) {
                        const auto selection=vegetation_screen_lod(
                            vegetation_chunk_projected_pixels(chunk,camera_,scene_extent_.height)*pixel_quality,
                            prepared->lod,visual_tuning_.get(VisualTuningId::VegetationBillboardPixels));
                        if(selection.plane_weight<255U) visible=append(vegetation_color_draws_,tile,variant,chunk,
                            selection.geometry_lod,mask,selection.plane_weight);
                        if(selection.plane_weight>0U) visible=append(vegetation_color_draws_,tile,variant,chunk,
                            4U,mask,selection.plane_weight);
                    } else visible=append(vegetation_color_draws_,tile,variant,chunk,prepared->lod,mask);
                    metrics.visible_instances+=visible;
                    ++metrics.bulk_chunks;
                } else ++metrics.rejected_chunks;
                if(shadow_active && prepared->lod<2U && chunk.has_shadow_owner)
                    for(std::size_t cascade=0U;cascade<cascade_count;++cascade)
                        if(shadow_frusta[cascade].visible(chunk.bounds)) {
                            auto lod = forest_shadow_geometry_lod(cascade_cameras[cascade].world_height,
                                shadow_cascade_resolution(cascade),chunk.maximum_scale);
                            const double shadow_pixels=std::hypot(terrain_vegetation_culling_radius*2.0,10.5)*
                                chunk.maximum_scale*shadow_cascade_resolution(cascade)/
                                std::max(1.0,cascade_cameras[cascade].world_height);
                            if(shadow_pixels<12.0 && variant<forest_species.size()) lod=4U;
                            const auto visible=append(vegetation_shadow_draws_[cascade],tile,variant,chunk,
                                lod,mask);
                            const auto indices = lod==4U?foliage_billboard_index_count_:
                                lod == 0U ? foliage_prototype_index_counts_[variant] :
                                forest_lod_index_counts_[lod-1U][variant];
                            metrics.selected_shadow_triangles[cascade] += indices / 3U * visible;
                        }
            }
        }
    };
    if (active_vegetation_scene_)
        for (const auto& prepared:active_vegetation_scene_->tiles)
            if (!ready_replacements.contains({prepared->id,prepared->lod})) visit(prepared);
    if (staging_vegetation_scene_)
        for (std::size_t index=0U;index<vegetation_staging_cursor_;++index)
            visit(staging_vegetation_scene_->tiles[index]);
    const auto batch=[](auto& draws) {
        std::sort(draws.begin(),draws.end(),[](const auto& a,const auto& b) {
            if(a.geometry_lod!=b.geometry_lod) return a.geometry_lod<b.geometry_lod;
            if(a.tile!=b.tile) return std::less<const ResidentVegetationTile*>{}(a.tile,b.tile);
            if(a.variant!=b.variant) return a.variant<b.variant;
            if(a.tiny_weight!=b.tiny_weight) return a.tiny_weight<b.tiny_weight;
            return a.first<b.first;
        });
        std::size_t count=0U;
        for(const auto draw:draws) {
            if(count!=0U) {
                auto& previous=draws[count-1U];
                if(previous.tile==draw.tile && previous.variant==draw.variant &&
                    previous.geometry_lod==draw.geometry_lod && previous.tiny_weight==draw.tiny_weight &&
                    previous.first+previous.count==draw.first) {
                    previous.count+=draw.count;continue;
                }
            }
            draws[count++]=draw;
        }
        draws.resize(count);
    };
    batch(vegetation_color_draws_);
    for(auto& draws:vegetation_shadow_draws_) batch(draws);
    metrics.resident_tiles=drawn_tiles;
    metrics.resident_instances=drawn_instances;
    const auto elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-started).count();
    ++metrics.updates;
    metrics.total_ms+=elapsed;
    metrics.maximum_ms=std::max(metrics.maximum_ms,elapsed);
    metrics.selection_ms+=elapsed;
}

void Dx12Renderer::draw_resident_vegetation(std::span<const VegetationDraw> draws,bool shadow,bool depth_prepass) {
    // b2 DWORD5 is otherwise padding in foliage draws. Explicit markers keep
    // authored vegetation and the compatibility path on their existing policy.
    command_list_->SetGraphicsRoot32BitConstant(3U,shadow?0x56454753U:0x56454743U,5U);
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,4U);
    ID3D12PipelineState* current_pipeline=nullptr;
    for(const auto& draw:draws) {
        const auto lod=draw.geometry_lod;
        const auto variant=draw.variant;
        const bool billboard=lod==4U;
        auto* pipeline=billboard ? (shadow?foliage_billboard_shadow_pipeline_state_.Get():foliage_billboard_pipeline_state_.Get()) :
            (shadow?foliage_instance_shadow_pipeline_state_.Get():foliage_instance_pipeline_state_.Get());
        if(depth_prepass)pipeline=foliage_prepass_pipeline_states_[billboard?1U:0U].Get();
        else if(!shadow && foliage_prepass_drawn_)pipeline=foliage_after_prepass_pipeline_states_[billboard?1U:0U].Get();
        if(current_pipeline!=pipeline) {command_list_->SetPipelineState(pipeline);current_pipeline=pipeline;}
        auto transition=!shadow && variant<forest_species.size() && draw.tiny_weight>0U ?
            ((billboard ? 4U : 2U) | (draw.tiny_weight<<8U)) : 0U;
        if(depth_prepass) transition|=vegetation_resident_prepass_bit;
        command_list_->SetGraphicsRoot32BitConstant(3U,transition,4U);
        const auto& vertices=billboard?foliage_billboard_vertices_:lod==0U?foliage_prototype_vertex_buffers_[variant]:
            forest_lod_vertex_buffers_[lod-1U][variant];
        const auto& indices=billboard?foliage_billboard_indices_:lod==0U?foliage_prototype_index_buffers_[variant]:
            forest_lod_index_buffers_[lod-1U][variant];
        const auto& traffic=billboard?foliage_billboard_traffic_:lod==0U?foliage_prototype_traffic_buffers_[variant]:
            forest_lod_traffic_buffers_[lod-1U][variant];
        const auto index_count=billboard?foliage_billboard_index_count_:lod==0U?foliage_prototype_index_counts_[variant]:
            forest_lod_index_counts_[lod-1U][variant];
        if(!vertices || !indices || !traffic || !draw.tile->buffer || !draw.count) continue;
        auto instance_view=draw.tile->buffer->vertex_buffer_view(sizeof(TerrainVegetationInstance));
        if(!billboard) {
            instance_view.BufferLocation+=draw.tile->offsets[variant]*sizeof(TerrainVegetationInstance);
            instance_view.SizeInBytes=static_cast<UINT>(draw.tile->data->instances[variant].size()*sizeof(TerrainVegetationInstance));
        }
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            traffic->vertex_buffer_view(sizeof(std::uint8_t)),instance_view};
        const auto index_view=indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U,3U,views);
        if(billboard) {
            const auto profile_view=draw.tile->billboard_profiles->vertex_buffer_view(sizeof(ForestBillboardProfile));
            command_list_->IASetVertexBuffers(3U,1U,&profile_view);
        }
        command_list_->IASetIndexBuffer(&index_view);
        counted_draw_indexed(shadow ? DrawPass::ShadowStatic : DrawPass::Vegetation, index_count,draw.count,0U,0,draw.first);
        if(!shadow) {
            ++frame_metrics_.draw_calls;
            if(!depth_prepass)frame_metrics_.vegetation_color_instances+=draw.count;
            if(billboard && !depth_prepass) {
                frame_metrics_.vegetation_billboard_instances+=draw.count;
                ++frame_metrics_.vegetation_billboard_draws;
            }
            frame_metrics_.triangles+=static_cast<std::size_t>(index_count)*draw.count/3U;
        }
    }
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,4U);
    command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
    command_list_->SetPipelineState(shadow?foliage_instance_shadow_pipeline_state_.Get():foliage_instance_pipeline_state_.Get());
}

void Dx12Renderer::set_landscape_foliage(const LandscapeFoliage& foliage) {
    if (!initialized_) return;
    ++landscape_foliage_revision_;
    for (std::size_t variant = 0; variant < foliage.by_segments.size(); ++variant) {
        auto& gpu = landscape_foliage_[variant];
        gpu.cells.clear();
        const auto& source = foliage.by_segments[variant];
        if (source.empty()) {
            retire_default_buffer(gpu.instances);
            continue;
        }
        const auto upload = [&](auto& buffer, const auto& data) {
            const auto bytes = std::as_bytes(std::span{data});
            replace_default_buffer(buffer, align_up(bytes.size(), 4096U));
            queue_default_upload(*buffer, bytes, 0U, false);
        };
        if (!gpu.vertices) {
            RoadRenderMesh prototype;
            append_compact_foliage_crown(prototype, 0.0, 0.0, 0.0, 1.0, 1.0,
                {1.F,1.F,1.F,1.F}, 0U, landscape_foliage_segments[variant], false, true);
            gpu.index_counts = {static_cast<std::uint32_t>(prototype.indices.size()),
                static_cast<std::uint32_t>(prototype.indices.size()/12U*6U),
                static_cast<std::uint32_t>(prototype.indices.size()/24U*6U)};
            // Preserve the full crown's cards, ordered so each LOD prefix
            // keeps cards spread evenly from the base to the tip.
            const auto cards = prototype.indices.size() / 6U;
            std::vector<std::uint32_t> ordered;
            ordered.reserve(prototype.indices.size());
            for (unsigned phase : {0U,2U,1U,3U})
                for (std::size_t card = phase; card < cards; card += 4U)
                    ordered.insert(ordered.end(), prototype.indices.begin()+card*6U,
                        prototype.indices.begin()+(card+1U)*6U);
            upload(gpu.vertices, prototype.vertices);
            upload(gpu.indices, ordered);
            upload(gpu.traffic, prototype.structural_values);
        }
        std::map<std::pair<int, int>, std::vector<LandscapeFoliageInstance>> cells;
        for (const auto& tree : source)
            cells[{static_cast<int>(std::floor(tree.position[0]/32.F)),
                static_cast<int>(std::floor(tree.position[2]/32.F))}].push_back(tree);
        std::vector<LandscapeFoliageInstance> instances;
        instances.reserve(source.size());
        for (const auto& [coordinate, trees] : cells) {
            (void)coordinate;
            MeshVisibilityRange range;
            range.first = static_cast<std::uint32_t>(instances.size());
            range.count = static_cast<std::uint32_t>(trees.size());
            range.minimum.fill(std::numeric_limits<float>::infinity());
            range.maximum.fill(-std::numeric_limits<float>::infinity());
            for (const auto& tree : trees) {
                const auto radius = tree.radius + .15F;
                const std::array low{tree.position[0]-radius, tree.position[1], tree.position[2]-radius};
                const std::array high{tree.position[0]+radius, tree.position[1]+tree.height, tree.position[2]+radius};
                for (unsigned axis = 0; axis < 3; ++axis) {
                    range.minimum[axis] = std::min(range.minimum[axis], low[axis]);
                    range.maximum[axis] = std::max(range.maximum[axis], high[axis]);
                }
                range.optional_fade_end = std::max(range.optional_fade_end, tree.radius * 2.F);
                instances.push_back(tree);
            }
            gpu.cells.push_back(range);
        }
        upload(gpu.instances, instances);
    }
}

void Dx12Renderer::draw_landscape_foliage(const std::array<float, 20>& constants, bool shadow) {
    auto* pipeline = shadow ? foliage_instance_shadow_pipeline_state_.Get() : foliage_instance_pipeline_state_.Get();
    if (!pipeline || std::none_of(landscape_foliage_.begin(), landscape_foliage_.end(),
            [](const auto& batch) { return !batch.cells.empty(); })) return;
    const MeshVisibilityFrustum frustum(constants, !shadow);
    const auto eye = camera_.eye_position();
    const auto projection_scale = extent_.height / (2.0*std::tan(camera_.vertical_fov*.5));
    command_list_->SetPipelineState(pipeline);
    command_list_->SetGraphicsRoot32BitConstant(3U, landscape_foliage_instance_marker, 5U);
    for (const auto& gpu : landscape_foliage_) {
        if (!gpu.instances) continue;
        const D3D12_VERTEX_BUFFER_VIEW views[]{gpu.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            gpu.traffic->vertex_buffer_view(sizeof(std::uint8_t)),
            gpu.instances->vertex_buffer_view(sizeof(LandscapeFoliageInstance))};
        const auto indices = gpu.indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 3U, views);
        command_list_->IASetIndexBuffer(&indices);
        for (const auto& range : gpu.cells) {
            if (disaster_shake_[3]<=0.F && !frustum.visible(range)) continue;
            double distance_squared = 0.0;
            for (unsigned axis = 0; axis < 3; ++axis) {
                const auto distance = eye[axis]-std::clamp(eye[axis], double(range.minimum[axis]), double(range.maximum[axis]));
                distance_squared += distance*distance;
            }
            const auto pixels = range.optional_fade_end * projection_scale /
                std::sqrt(std::max(1.0,distance_squared));
            const unsigned lod = shadow || deterministic_capture_ || presentation_photo_ || pixels >= 24.0 ?
                0U : pixels >= 8.0 ? 1U : 2U;
            const auto count = gpu.index_counts[lod];
            counted_draw_indexed(shadow ? DrawPass::ShadowStatic : DrawPass::Vegetation,
                count, range.count, 0U, 0, range.first);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += static_cast<std::size_t>(count)*range.count/3U;
        }
    }
    command_list_->SetGraphicsRoot32BitConstant(3U, 0U, 5U);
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
            ((instance.land_cover & terrain_vegetation_species_mask) >> terrain_vegetation_species_shift) % forest_species.size())].push_back(instance);
        else if (lod <= 2U) forest_lod_world_instances_[lod - 1U][
            static_cast<std::size_t>(((instance.land_cover & terrain_vegetation_species_mask) >> terrain_vegetation_species_shift) % forest_species.size())].push_back(instance);
    }
    for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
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
            foliage_world_instances_[variant],terrain_vegetation_culling_radius,10.5);
        for(std::size_t lod=0U;lod<2U;++lod)
            forest_lod_visibility_chunks_[lod][variant]=vegetation_visibility_chunks(
                forest_lod_world_instances_[lod][variant],terrain_vegetation_culling_radius,
                forest_tree_lod_bounds.height);
    }
    for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
        if (!foliage_prototype_vertex_buffers_[variant]) {
            auto prototype = build_terrain_tree_prototype(static_cast<unsigned>(variant));
            prototype.indices=foliage_raster_indices(prototype.indices);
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
    if(!foliage_billboard_vertices_) {
        const auto prototype=build_terrain_tree_billboard_prototype();
        const auto vertices=std::as_bytes(std::span<const RoadRenderVertex>(prototype.vertices));
        const auto indices=std::as_bytes(std::span<const std::uint32_t>(prototype.indices));
        const auto traffic=std::as_bytes(std::span<const std::uint8_t>(prototype.structural_values));
        replace_default_buffer(foliage_billboard_vertices_,align_up(vertices.size(),4096U));
        replace_default_buffer(foliage_billboard_indices_,align_up(indices.size(),4096U));
        replace_default_buffer(foliage_billboard_traffic_,align_up(traffic.size(),4096U));
        queue_default_upload(*foliage_billboard_vertices_,vertices,0U,false);
        queue_default_upload(*foliage_billboard_indices_,indices,0U,false);
        queue_default_upload(*foliage_billboard_traffic_,traffic,0U,false);
        foliage_billboard_index_count_=static_cast<std::uint32_t>(prototype.indices.size());
    }
    for (std::size_t lod_index = 0U; lod_index < 3U; ++lod_index)
    for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
        if (!forest_lod_vertex_buffers_[lod_index][variant]) {
            auto prototype = lod_index == 0U ?
                build_terrain_tree_mid_prototype(static_cast<unsigned>(variant)) :
                (variant==vegetation_stand_variant ? build_terrain_forest_stand_prototype() :
                 lod_index==2U ? build_terrain_tree_tiny_prototype(static_cast<unsigned>(variant)) :
                 build_terrain_tree_far_prototype(static_cast<unsigned>(variant)));
            prototype.indices=foliage_raster_indices(prototype.indices);
            const auto vb = std::as_bytes(std::span<const RoadRenderVertex>(prototype.vertices));
            const auto ib = std::as_bytes(std::span<const std::uint32_t>(prototype.indices));
            const std::vector<std::uint8_t> traffic = variant==vegetation_stand_variant && lod_index==1U ?
                prototype.structural_values : std::vector<std::uint8_t>(prototype.vertices.size(),254U);
            const auto tb = std::as_bytes(std::span<const std::uint8_t>(traffic));
            replace_default_buffer(forest_lod_vertex_buffers_[lod_index][variant], align_up(vb.size(),4096U));
            replace_default_buffer(forest_lod_index_buffers_[lod_index][variant], align_up(ib.size(),4096U));
            replace_default_buffer(forest_lod_traffic_buffers_[lod_index][variant], align_up(tb.size(),4096U));
            queue_default_upload(*forest_lod_vertex_buffers_[lod_index][variant],vb,0U,false);
            queue_default_upload(*forest_lod_index_buffers_[lod_index][variant],ib,0U,false);
            queue_default_upload(*forest_lod_traffic_buffers_[lod_index][variant],tb,0U,false);
            forest_lod_index_counts_[lod_index][variant]=static_cast<std::uint32_t>(prototype.indices.size());
        }
        if(lod_index<forest_lod_instance_counts_.size())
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
    const auto shadow_lighting=evaluate_solar_lighting(static_cast<float>(shadow_hour),visual_season(), visual_tuning_.get(VisualTuningId::SunAzimuthOffset),
        visual_tuning_.get(VisualTuningId::EveningSunStrength));
    const float vegetation_shadow_sun_x=shadow_lighting.direction[0];
    const float vegetation_shadow_sun_y=shadow_lighting.direction[1];
    const float vegetation_shadow_sun_z=shadow_lighting.direction[2];
    std::array<std::uint32_t,26U> key{};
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
        const double radius=terrain_vegetation_culling_radius;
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
    const bool validated_coarse_shadow=stable_shadow_snap_enabled() && coarse_shadow_snap_allowed(shadow_map_size_,shadow_cascade_resolution(1U),cinematic_,diagnostic_shadow_snap_step());
    const auto shadow_cameras=sun_shadow_cameras(camera_,shadow_lighting.direction,
        shadow_cache_snap_resolution(camera_,scene_extent_.height,shadow_map_size_,gpu_budget_status().material_scale<.5F&&!cinematic_,
            validated_coarse_shadow),
        visual_tuning_.get(VisualTuningId::ShadowCascadeSpread),
        validated_coarse_shadow,(!cinematic_ && !presentation_photo_ && !deterministic_capture_)?(presentation_moving_?2U:1U):1U,
        active_shadow_cascades(), visual_tuning_.get(VisualTuningId::ShadowDistance), visual_tuning_.get(VisualTuningId::ShadowLength));
    const auto& light_camera=shadow_cameras[active_shadow_cascades()-1U];
    const auto light_constants=camera_root_constants(light_camera,1.0);
    const MeshVisibilityFrustum light_frustum(light_constants);
    const auto shadow_key=vegetation_shadow_visibility_key(light_constants,mid_shadow_active);
    const bool rebuild_shadow=vegetation_shadow_visibility_dirty_||
        shadow_key!=vegetation_shadow_visibility_key_;
    if(rebuild_shadow) {
        vegetation_shadow_visibility_key_=shadow_key;
        vegetation_shadow_visibility_dirty_=false;
        for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
            auto& visible=forest_mid_shadow_visible_instances_[variant];
            VegetationVisibilityStats stats{};
            if(mid_shadow_active) {
                const auto selection_started=std::chrono::steady_clock::now();
                stats=append_visible_vegetation_instances(forest_lod_world_instances_[0U][variant],
                    forest_lod_visibility_chunks_[0U][variant],light_frustum,
                    light_camera.center_x,light_camera.center_y,0.0,
                    std::numeric_limits<double>::max(),terrain_vegetation_culling_radius,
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

void Dx12Renderer::set_near_grass_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        retire_default_buffer(near_grass_vertex_buffer_);
        retire_default_buffer(near_grass_index_buffer_);
        retire_default_buffer(near_grass_traffic_buffer_);
        near_grass_index_count_ = 0U;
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
    ensure(near_grass_vertex_buffer_, vertices.size());
    ensure(near_grass_index_buffer_, indices.size());
    ensure(near_grass_traffic_buffer_, traffic_bytes.size());
    queue_default_upload(*near_grass_vertex_buffer_, vertices, 0U, false);
    queue_default_upload(*near_grass_index_buffer_, indices, 0U, false);
    queue_default_upload(*near_grass_traffic_buffer_, traffic_bytes, 0U, false);
    near_grass_index_count_ = static_cast<std::uint32_t>(mesh.indices.size());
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
    std::span<const std::span<const std::byte>> expected,std::span<const std::size_t> source_offsets) {
    if(buffers.size()!=expected.size() || (!source_offsets.empty() && source_offsets.size()!=buffers.size()))return false;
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
        const auto source_offset=source_offsets.empty()?0U:source_offsets[i];
        if(source_offset>buffers[i]->size_bytes() || expected[i].size()>buffers[i]->size_bytes()-source_offset)return false;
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
        commands->CopyBufferRegion(readback[i].Get(), 0, buffers[i]->native_resource(), source_offset, expected[i].size());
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
    set_rail_mesh(RailMeshPresentation(mesh));
    if (log_initial_timing) core::log_format(core::LogLevel::Info,
        "initial rail mesh CPU copy: vertices={} indices={} structural={} copy={:.3f}ms",
        mesh.vertices.size(), mesh.indices.size(), mesh.structural_values.size(),
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

void Dx12Renderer::set_rail_train_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) return;
    train_texture_requests_ = requested_texture_ids(mesh);
    material_requests_dirty_ = true;
    pending_rail_train_ = mesh;
    ++rail_train_revision_;
}

void Dx12Renderer::set_rail_train_mesh(RoadRenderMesh&& mesh) {
    if (!initialized_) return;
    train_texture_requests_ = requested_texture_ids(mesh);
    material_requests_dirty_ = true;
    pending_rail_train_ = std::move(mesh);
    ++rail_train_revision_;
}

void Dx12Renderer::set_regional_transport_static_mesh(RoadRenderMesh mesh) {
    auto& batch = regional_transport_static_;
    auto ids = requested_texture_ids(mesh);
    if (batch.texture_ids != ids) {
        batch.texture_ids = std::move(ids);
        material_requests_dirty_ = true;
    }
    batch.bounds = mesh_vertex_bounds(mesh.vertices);
    batch.pending = std::move(mesh);
    ++batch.revision;
}

void Dx12Renderer::set_regional_transport_vehicle_mesh(const RoadRenderMesh& mesh) {
    auto& batch = regional_transport_vehicles_;
    auto ids = requested_texture_ids(mesh);
    if (batch.texture_ids != ids) {
        batch.texture_ids = std::move(ids);
        material_requests_dirty_ = true;
    }
    batch.bounds = mesh_vertex_bounds(mesh.vertices);
    batch.pending = mesh;
    ++batch.revision;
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

inline std::array<float,2> vehicle_order_v1_unpack_basis(std::uint32_t p){return {float(p&65535U)/32767.5F-1.F,float(p>>16U)/32767.5F-1.F};}
inline std::array<float,2> vehicle_order_v1_basis(std::uint32_t before,std::uint32_t after,float alpha){
    const auto a=vehicle_order_v1_unpack_basis(before),b=vehicle_order_v1_unpack_basis(after);
    std::array<float,2> basis{};
    if(a[0]*b[0]+a[1]*b[1]<-.95F){
        const float sign=a[0]*b[1]-a[1]*b[0]<0.F?-1.F:1.F;
        const std::array<float,2> mid{-a[1]*sign,a[0]*sign};
        for(unsigned k=0;k<2;++k)basis[k]=alpha<.5F?std::lerp(a[k],mid[k],alpha*2.F):std::lerp(mid[k],b[k],(alpha-.5F)*2.F);
    }else for(unsigned k=0;k<2;++k)basis[k]=std::lerp(a[k],b[k],alpha);
    const float inv=1.F/std::sqrt(std::max(basis[0]*basis[0]+basis[1]*basis[1],1.e-8F));
    basis[0]*=inv;basis[1]*=inv;return basis;
}

void Dx12Renderer::set_vehicle_order_v1(bool enabled) {
    if (initialized_ || device_) throw std::logic_error("vehicle order v1 requires pre-initialize configuration");
    vehicle_order_v1_enabled_=enabled;
}

void Dx12Renderer::prepare_vehicle_order_v1(const std::array<float,20>& camera,
    VehicleOrderV1Reason externalReason, std::uint32_t template_key) {
    using Reason=VehicleOrderV1Reason;
    auto& metrics=vehicle_order_v1_metrics_;
    metrics={};vehicle_order_v1_schedule_.clear();
    metrics.renderer_serial=frame_serial_;
    metrics.enabled=vehicle_order_v1_enabled_;
    if (!metrics.enabled) return;
    metrics.reason=Reason::NoActors;
    metrics.attempted=true;
    const auto fallback=[&](Reason why) {
        metrics.reason=why;metrics.applied=false;vehicle_order_v1_schedule_.clear();
    };
    if (externalReason!=Reason::Safe) {fallback(externalReason);return;}
    if (template_key>=road_actor_instance_templates_.size()) {fallback(Reason::Geometry);return;}
    for (const auto value:camera) if (!std::isfinite(value)) {fallback(Reason::Projection);return;}
    if (camera[12]!=0 || camera[13]!=0 || camera[14]!=0 || camera[15]<=0 ||
        !std::isfinite(road_actor_instance_interpolation_) || road_actor_instance_interpolation_<0 ||
        road_actor_instance_interpolation_>1 || disaster_shake_[2]>0 || disaster_shake_[3]>0) {
        fallback(Reason::Projection);return;
    }
    std::array<double,3> ray{
        double(camera[1])*camera[6]-double(camera[2])*camera[5],
        double(camera[2])*camera[4]-double(camera[0])*camera[6],
        double(camera[0])*camera[5]-double(camera[1])*camera[4]};
    double depthDirection=0,normSquared=0;
    for (std::size_t k=0;k<3;++k) {depthDirection+=camera[8+k]*ray[k];normSquared+=ray[k]*ray[k];}
    if (!std::isfinite(normSquared) || normSquared<1.e-24 || !std::isfinite(depthDirection) ||
        std::abs(depthDirection)<1.e-14) {fallback(Reason::Projection);return;}
    const double inverseNorm=1/std::sqrt(normSquared);
    for (auto& x:ray) x*=depthDirection>0 ? inverseNorm : -inverseNorm;
    metrics.increasing_depth_ray=ray;
    constexpr double floatSlack=128.0*std::numeric_limits<float>::epsilon();
    std::vector<std::array<double,3>> clipMagnitude;
    {
        const auto key=template_key;
        const auto& geometry=road_actor_instance_templates_[key];
        const auto count=geometry.visible_counts[frame_index_][0];
        if (count<2U) {fallback(Reason::InsufficientActors);return;}
        if (count>64U) {fallback(Reason::EnumerationLimit);return;}
        if (!road_actor_instance_template_is_vehicle(static_cast<std::uint32_t>(key))) {
            // Includes legacy non-authored pedestrians whose alpha/material classification is not enumerated here.
            fallback(Reason::OtherTransparent);return;
        }
        if (geometry.instance_offsets[frame_index_][0]%sizeof(GpuRoadActorInstance)!=0U) {fallback(Reason::Geometry);return;}
        const auto first=geometry.instance_offsets[frame_index_][0]/sizeof(GpuRoadActorInstance);
        if (!geometry.geometry || !geometry.packed_geometry || !geometry.index_count ||
            first+count>road_actor_instance_scratch_.size()) {fallback(Reason::Geometry);return;}
        auto& local=vehicle_order_v1_local_bounds_[key];
        if (local.source.get()!=geometry.geometry.get()) {
            local={};local.source=geometry.geometry;local.valid=true;
            local.minimum.fill(std::numeric_limits<double>::infinity());
            local.maximum.fill(-std::numeric_limits<double>::infinity());
            const auto& mesh=*geometry.geometry;
            if (mesh.vertices.empty() || mesh.structural_values.size()!=mesh.vertices.size() ||
                mesh.vertices.size()!=geometry.vertex_count || mesh.indices.size()!=geometry.index_count) local.valid=false;
            if (geometry.index_count%3U!=0U) local.valid=false;
            for (const auto index:mesh.indices)
                if (index>=mesh.vertices.size()) {local.valid=false;break;}
            for (std::size_t v=0;v<mesh.vertices.size() && local.valid;++v) {
                const auto& vertex=mesh.vertices[v];
                if (!vehicle_order_stock_vertex_supported(mesh.structural_values[v],
                    vertex.road_flags,vertex.asset_material)) {local.valid=false;break;}
                for (std::size_t k=0;k<3;++k) {
                    const double value=vertex.position[k];
                    if (!std::isfinite(value)) {local.valid=false;break;}
                    local.minimum[k]=std::min(local.minimum[k],value);
                    local.maximum[k]=std::max(local.maximum[k],value);
                }
            }
        }
        if (!local.valid) {fallback(Reason::Geometry);return;}
        for (std::size_t j=0;j<count;++j) {
            if (metrics.nodes.size()>=256U) {fallback(Reason::EnumerationLimit);return;}
            const auto& packet=road_actor_instance_scratch_[first+j];
            if (packet.template_key!=key || packet.gait_sines!=0U) {fallback(Reason::Geometry);return;}
            VehicleOrderV1Node node{};
            node.stable_id=std::uint64_t(packet.stable_id[0])|(std::uint64_t(packet.stable_id[1])<<32U);
            node.template_key=static_cast<std::uint32_t>(key);node.local_index=static_cast<std::uint32_t>(j);
            node.fade=packet.tint[3];
            const auto basis=vehicle_order_v1_basis(packet.previous_yaw_basis,packet.yaw_basis,road_actor_instance_interpolation_);
            const auto previousBasis=vehicle_order_v1_unpack_basis(packet.previous_yaw_basis);
            const auto currentBasis=vehicle_order_v1_unpack_basis(packet.yaw_basis);
            const float basisDot=previousBasis[0]*currentBasis[0]+previousBasis[1]*currentBasis[1];
            if (!std::isfinite(node.fade) || node.fade<0 || node.fade>1 || !std::isfinite(basis[0]) || !std::isfinite(basis[1]) ||
                std::abs(basisDot+.95F)<1.e-4F ||
                std::abs(previousBasis[0]*previousBasis[0]+previousBasis[1]*previousBasis[1]-1.F)>.0005F ||
                std::abs(currentBasis[0]*currentBasis[0]+currentBasis[1]*currentBasis[1]-1.F)>.0005F) {fallback(Reason::Geometry);return;}
            std::array<double,3> translation{};
            double magnitude=1;
            for (std::size_t k=0;k<3;++k) {
                translation[k]=std::lerp(double(packet.previous_position[k]),double(packet.position[k]),
                    double(road_actor_instance_interpolation_));
                if (!std::isfinite(translation[k])) {fallback(Reason::Geometry);return;}
                magnitude=std::max({magnitude,std::abs(translation[k]),std::abs(double(packet.previous_position[k])),
                    std::abs(double(packet.position[k])),std::abs(local.minimum[k]),std::abs(local.maximum[k])});
            }
            node.world_min.fill(std::numeric_limits<double>::infinity());
            node.world_max.fill(-std::numeric_limits<double>::infinity());
            for (unsigned corner=0;corner<8;++corner) {
                const double x=(corner&1U)?local.maximum[0]:local.minimum[0];
                const double y=(corner&2U)?local.maximum[1]:local.minimum[1];
                const double z=(corner&4U)?local.maximum[2]:local.minimum[2];
                const std::array<double,3> world{x*basis[0]-z*basis[1]+translation[0],y+translation[1],
                    x*basis[1]+z*basis[0]+translation[2]};
                for (std::size_t k=0;k<3;++k) {
                    node.world_min[k]=std::min(node.world_min[k],world[k]);
                    node.world_max[k]=std::max(node.world_max[k],world[k]);
                }
            }
            // Outward pose padding accounts for float lerp/packed-basis nlerp/rsqrt/FMA differences.
            // Nearly antipodal branch boundaries and nonfinite inputs fail closed above.
            const double poseError=4*floatSlack*(1+magnitude);
            for (std::size_t k=0;k<3;++k) {node.world_min[k]-=poseError;node.world_max[k]+=poseError;}
            node.pixel_bounds={std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),
                -std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()};
            std::array<double,3> maxClipMagnitude{};
            for (unsigned corner=0;corner<8;++corner) {
                const double relative[4]{((corner&1U)?node.world_max[0]:node.world_min[0])-camera[16],
                    (corner&2U)?node.world_max[1]:node.world_min[1],
                    ((corner&4U)?node.world_max[2]:node.world_min[2])-camera[17],1};
                double clip[3]{};
                for (std::size_t row=0;row<3;++row) {
                    double sum=0;
                    for (std::size_t k=0;k<4;++k) {clip[row]+=camera[row*4+k]*relative[k];sum+=std::abs(camera[row*4+k]*relative[k]);}
                    maxClipMagnitude[row]=std::max(maxClipMagnitude[row],sum);
                }
                const double margin=floatSlack*(1+maxClipMagnitude[2]);
                if (clip[2]<=margin || clip[2]>=camera[15]-margin) {fallback(Reason::Projection);return;}
                const double x=(clip[0]/camera[15]*.5+.5)*extent_.width;
                const double y=(.5-clip[1]/camera[15]*.5)*extent_.height;
                node.pixel_bounds[0]=std::min(node.pixel_bounds[0],x-2);
                node.pixel_bounds[1]=std::min(node.pixel_bounds[1],y-2);
                node.pixel_bounds[2]=std::max(node.pixel_bounds[2],x+2);
                node.pixel_bounds[3]=std::max(node.pixel_bounds[3],y+2);
            }
            if (std::any_of(metrics.nodes.begin(),metrics.nodes.end(),[&](const auto& prior) { return prior.stable_id==node.stable_id; })) {fallback(Reason::Geometry);return;}
            metrics.nodes.push_back(node);clipMagnitude.push_back(maxClipMagnitude);
        }
    }
    metrics.enumeration_complete=true;
    const std::size_t count=metrics.nodes.size();
    if (!count) {metrics.reason=Reason::NoActors;return;}
    std::vector<std::vector<std::size_t>> edges(count);std::vector<unsigned> indegree(count,0U);
    const auto edge=[&](std::size_t farIndex,std::size_t nearIndex) {
        if (std::find(edges[farIndex].begin(),edges[farIndex].end(),nearIndex)==edges[farIndex].end()) {edges[farIndex].push_back(nearIndex);++indegree[nearIndex];}
    };
    for (std::size_t a=0;a<count;++a) for (std::size_t b=a+1;b<count;++b) {
        const auto& A=metrics.nodes[a];const auto& B=metrics.nodes[b];
        if (A.pixel_bounds[2]<B.pixel_bounds[0] || B.pixel_bounds[2]<A.pixel_bounds[0] ||
            A.pixel_bounds[3]<B.pixel_bounds[1] || B.pixel_bounds[3]<A.pixel_bounds[1]) continue;
        bool certified=false;
        for (std::size_t axis=0;axis<3 && !certified;++axis) {
            if (std::abs(ray[axis])<1.e-8) continue;
            double gap=0;bool positive=false;
            if (A.world_min[axis]>B.world_max[axis]) {gap=A.world_min[axis]-B.world_max[axis];positive=true;}
            else if (B.world_min[axis]>A.world_max[axis]) gap=B.world_min[axis]-A.world_max[axis];
            else continue;
            const std::size_t u=(axis+1U)%3U,v=(axis+2U)%3U;
            const double determinant=double(camera[u])*camera[4+v]-double(camera[v])*camera[4+u];
            if (std::abs(determinant)<1.e-14) continue;
            const double coefficientX=(double(camera[8+u])*camera[4+v]-double(camera[8+v])*camera[4+u])/determinant;
            const double coefficientY=(double(camera[u])*camera[8+v]-double(camera[v])*camera[8+u])/determinant;
            const double axisSlope=double(camera[8+axis])-coefficientX*camera[axis]-coefficientY*camera[4+axis];
            if (!std::isfinite(axisSlope) || axisSlope*ray[axis]<=0) continue;
            // Same ideal pixel => r0.delta=r1.delta=0. Allow outward float error
            // and 2px support per surface, including raster subpixel snapping.
            const double errorX=floatSlack*(2+clipMagnitude[a][0]+clipMagnitude[b][0])+8.0*camera[15]/extent_.width;
            const double errorY=floatSlack*(2+clipMagnitude[a][1]+clipMagnitude[b][1])+8.0*camera[15]/extent_.height;
            const double errorZ=floatSlack*(2+clipMagnitude[a][2]+clipMagnitude[b][2]);
            const double lower=(std::abs(axisSlope)*gap-std::abs(coefficientX)*errorX-
                std::abs(coefficientY)*errorY-errorZ)/camera[15];
            if (!std::isfinite(lower) || lower<=1.e-6) continue;
            const bool aFar=positive==(ray[axis]>0);
            const auto farIndex=aFar?a:b,nearIndex=aFar?b:a;edge(farIndex,nearIndex);
            metrics.certificates.push_back({metrics.nodes[farIndex].stable_id,metrics.nodes[nearIndex].stable_id,
                static_cast<std::uint32_t>(axis),gap,lower});
            certified=true;
        }
        if (!certified) {fallback(Reason::AmbiguousOverlap);return;}
    }
    std::vector<bool> emitted(count,false);
    for (std::size_t step=0;step<count;++step) {
        std::size_t ready=count;
        for (std::size_t n=0;n<count;++n) if (!emitted[n] && indegree[n]==0U) {ready=n;break;}
        if (ready==count) {fallback(Reason::Cycle);return;}
        emitted[ready]=true;vehicle_order_v1_schedule_.push_back(ready);
        for (const auto nearIndex:edges[ready]) --indegree[nearIndex];
    }
    bool changed=false;
    for (std::size_t n=0;n<count;++n) changed=changed || vehicle_order_v1_schedule_[n]!=n;
    if (!changed) {fallback(Reason::AlreadyOrdered);return;}
    metrics.applied=true;metrics.reason=Reason::Safe;metrics.planned_events=count;
}

void Dx12Renderer::clear_actor_instance_residency() {
    if (initialized_) wait_idle();
    // Packed batches have shared template ownership. Remove their tracking
    // before the last owner drops; repeated references find no remaining entry.
    // Only these destinations are cancelled, preserving unrelated staged work.
    for (const auto& entry : road_actor_instance_templates_) {
        if (!entry.packed_geometry) continue;
        auto* resource = entry.packed_geometry->native_resource();
        cancel_pending_default_uploads(resource);
        if (const auto resident = default_resident_.find(resource); resident != default_resident_.end()) {
            default_resident_bytes_ -= resident->second;
            default_resident_.erase(resident);
        }
    }
    for (auto& entry : road_actor_instance_templates_) entry = {};
    for (auto& arena : road_actor_instance_arenas_) arena.reset();
    road_actor_instance_scratch_.clear();
    for (auto& bounds : vehicle_order_v1_local_bounds_) bounds = {};
    vehicle_order_v1_schedule_.clear();
    vehicle_order_v1_batch_reports_.clear();
    actor_geometry_context_ = {};
    actor_geometry_patrol_key_ = 0U;
    ++road_actor_instance_revision_;
    road_actor_instance_interpolation_ = 1.F;
    frame_metrics_.compact_actor_geometry_resources = 0U;
    frame_metrics_.compact_actor_geometry_bytes = 0U;
    frame_metrics_.compact_actor_geometry_device_bytes = 0U;
    frame_metrics_.compact_actor_index_source_bytes = 0U;
    frame_metrics_.compact_actor_index_stored_bytes = 0U;
    frame_metrics_.compact_actor_instance_resources = 0U;
    frame_metrics_.compact_actor_instance_capacity_bytes = 0U;
    frame_metrics_.compact_actor_visible = frame_metrics_.compact_actor_culled = 0U;
    frame_metrics_.compact_actor_draws = 0U;
    frame_metrics_.compact_actor_shadow_visible.fill(0U);
    update_resource_pool_metrics();
}

void Dx12Renderer::set_actor_storage_policy(bool compact_indices, bool device_local) {
    if (std::any_of(road_actor_instance_templates_.begin(), road_actor_instance_templates_.end(),
        [](const auto& entry) { return static_cast<bool>(entry.packed_geometry); }))
        throw std::logic_error("actor storage policy must precede resident templates");
    compact_actor_indices_ = compact_indices;
    device_local_actor_geometry_ = device_local;
}

void Dx12Renderer::set_road_actor_instances(RoadActorInstanceScene&& scene,
    double interpolation_seconds) {
    if (!initialized_) return;
    actor_geometry_context_=scene.diagnostic_context;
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
        auto health_context=actor_geometry_context_;
        health_context.stage="renderer-template-publication";
        health_context.template_key=group.template_key;
        health_context.geometry_revision=road_actor_instance_revision_;
        health_context.actor_id=group.instances.empty()?0U:group.instances.front().stable_id;
        if (group.geometry && !group.geometry->vertices.empty() &&
            !group.geometry->indices.empty() && !destination.geometry) {
            destination.geometry=std::move(group.geometry);
            destination.geometry_context=health_context;
            const auto& mesh=*destination.geometry;
            // Only omit a replay when every source vertex is known opaque.
            // Instance guard fades are checked separately for the visible draw.
            destination.has_transparent_geometry=mesh.structural_values.size()!=mesh.vertices.size();
            destination.maximum_source_alpha=mesh.structural_values.size()==mesh.vertices.size()?0.F:
                std::numeric_limits<float>::infinity();
            for(std::size_t i=0U;i<mesh.vertices.size();++i) {
                const auto tag=i<mesh.structural_values.size()?mesh.structural_values[i]:0U;
                const auto alpha=mesh.vertices[i].color[3];
                // These stock actor tags pass source alpha through the VS.
                // Unknown semantic streams fail open rather than losing a draw.
                if((tag!=50U&&tag!=51U&&tag!=52U&&tag!=53U)||!std::isfinite(alpha))
                    destination.maximum_source_alpha=std::numeric_limits<float>::infinity();
                else destination.maximum_source_alpha=std::max(destination.maximum_source_alpha,alpha);
            }
            for(std::size_t i=0U;i<mesh.vertices.size()&&!destination.has_transparent_geometry;++i) {
                const auto& vertex=mesh.vertices[i];
                const auto tag=mesh.structural_values[i];
                destination.has_transparent_geometry=vertex.color[3]<.999F ||
                    vertex.asset_material==0x534d4b45U ||
                    is_authored_clear_glazing(tag,vertex.road_profile,vertex.asset_material) ||
                    is_vehicle_clear_glazing(tag,vertex.road_flags);
            }
            destination.stock_vertex_compatible=group.template_key<road_actor_authored_pedestrian_base &&
                std::isfinite(destination.maximum_source_alpha) &&
                std::none_of(mesh.vertices.begin(),mesh.vertices.end(),[](const auto& vertex) {
                    return vertex.asset_material==0x534d4b45U || vertex.asset_material==0x57495245U ||
                        (vertex.asset_material&0xfffffff0U)==0x46495210U;
                });
            for(const auto& vertex:destination.geometry->vertices)
                destination.bounds_radius=std::max(destination.bounds_radius,
                    std::sqrt(vertex.position[0]*vertex.position[0]+
                        vertex.position[1]*vertex.position[1]+
                        vertex.position[2]*vertex.position[2]));
        }
        actor_geometry_monitor_.check_shared(destination.geometry,destination.geometry_context);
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
    if (mesh.rgba_atlas && (!ui_rgba_texture_ || mesh.rgba_atlas->generation != ui_rgba_generation_))
        upload_ui_rgba_atlas(*mesh.rgba_atlas);
    if (mesh.font_atlas && (!ui_font_texture_ || mesh.font_atlas->generation != ui_font_generation_)) {
        upload_ui_font_atlas(*mesh.font_atlas);
    }
    if (mesh.icon_atlas && (!ui_icon_texture_ || mesh.icon_atlas->content_hash != ui_icon_content_hash_)) {
        upload_ui_icon_atlas(*mesh.icon_atlas);
    }
    pending_ui_ = mesh;
    ++ui_revision_;
}

void Dx12Renderer::upload_ui_rgba_atlas(const ui::UiRgbaAtlas& atlas) {
    if (!device_ || !atlas.width || !atlas.height ||
        atlas.pixels.size() != static_cast<std::size_t>(atlas.width) * atlas.height * 4U) return;
    wait_idle();
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width=atlas.width; desc.Height=atlas.height;
    desc.DepthOrArraySize=1; desc.MipLevels=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count=1;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> texture,upload;
    throw_if_failed(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&texture)),"Create retained UI atlas");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT rows=0; UINT64 row_size=0,bytes=0;
    device_->GetCopyableFootprints(&desc,0,1,0,&footprint,&rows,&row_size,&bytes);
    D3D12_RESOURCE_DESC buffer{}; buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; buffer.Width=bytes;
    buffer.Height=1; buffer.DepthOrArraySize=1; buffer.MipLevels=1; buffer.SampleDesc.Count=1; buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    throw_if_failed(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)),"Create retained UI upload");
    std::byte* mapped=nullptr; D3D12_RANGE no_read{0,0};
    throw_if_failed(upload->Map(0,&no_read,reinterpret_cast<void**>(&mapped)),"Map retained UI atlas");
    const auto pitch=static_cast<std::size_t>(atlas.width)*4U;
    for(UINT row=0;row<rows;++row)
        std::memcpy(mapped+footprint.Offset+static_cast<std::size_t>(row)*footprint.Footprint.RowPitch,
            atlas.pixels.data()+static_cast<std::size_t>(row)*pitch,pitch);
    upload->Unmap(0,nullptr);
    throw_if_failed(command_allocators_[frame_index_]->Reset(),"Reset retained UI allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(),nullptr),"Reset retained UI upload list");
    D3D12_TEXTURE_COPY_LOCATION destination{},source{};
    destination.pResource=texture.Get(); destination.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    source.pResource=upload.Get(); source.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint=footprint;
    command_list_->CopyTextureRegion(&destination,0,0,0,&source,nullptr);
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource=texture.Get(); barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1,&barrier);
    throw_if_failed(command_list_->Close(),"Close retained UI upload");
    ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1,lists); wait_idle();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format=desc.Format; srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2D.MipLevels=1;
    auto handle=ui_texture_heap_->GetCPUDescriptorHandleForHeapStart(); handle.ptr+=2U*ui_srv_descriptor_size_;
    device_->CreateShaderResourceView(texture.Get(),&srv,handle);
    ui_rgba_texture_=std::move(texture); ui_rgba_generation_=atlas.generation; ++frame_metrics_.resource_creations_ui;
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
    update_terrain_material_field(overview.material_field);
}

void Dx12Renderer::update_terrain_material_field(const std::vector<std::uint32_t>& material_field) {
    if (!initialized_) throw std::logic_error("terrain material field upload requires an initialized renderer");
    std::uint64_t field_hash=1469598103934665603ULL;
    for (const auto word:material_field) field_hash=(field_hash^word)*1099511628211ULL;
    if(virtual_material_enabled_) {
        metro_ground_fallback_.virtual_ranges.field_dry=virtual_material_cache::terrain_field_all_dry(material_field);
        metro_ground_fallback_.virtual_ranges.field_hash=field_hash;
        try {
            if(!virtual_atlas_)virtual_atlas_=std::make_unique<VirtualMaterialAtlasResources>();
            if(virtual_atlas_->local_dry_hash!=field_hash) {
                virtual_atlas_->local_dry=LocalDryProof(material_field);
                virtual_atlas_->local_dry_hash=field_hash;
            }
        } catch(const std::exception& error) {
            // Optional CPU acceleration must not prevent the field upload.
            if(virtual_atlas_) {virtual_atlas_->local_dry={};virtual_atlas_->local_dry_hash=field_hash;}
            core::log_format(core::LogLevel::Warning,"Local dry proof unavailable; conservative fallback retained: {}",error.what());
        }
    }
    if (field_hash!=terrain_material_field_hash_) {
        if (material_field.empty()) retire_default_buffer(terrain_material_field_);
        else {
            const auto bytes=std::as_bytes(std::span(material_field));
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
    set_rail_mesh(RailMeshPresentation(std::move(mesh)));
    if (log_initial_timing) core::log_format(core::LogLevel::Info,
        "initial rail mesh CPU move: vertices={} indices={} structural={} move={:.3f}ms",
        vertices, indices, structural,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

void Dx12Renderer::set_rail_mesh(RailMeshPresentation&& mesh) {
    if (!initialized_) return;
    auto data = std::move(mesh).release();
    pending_rail_ = std::move(data.mesh);
    auto texture_ids = requested_texture_ids(pending_rail_);
    if (rail_texture_requests_ != texture_ids) {
        rail_texture_requests_ = std::move(texture_ids);
        material_requests_dirty_ = true;
    }
    rail_ranges_ = std::move(data.ranges);
    rail_glass_indices_ = std::move(data.glazing);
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
    slot.depth_separation = overview.depth_separation;
    slot.detail_ready_bounds = overview.detail_ready_bounds;
    slot.detail_pages_unrestricted = overview.detail_pages_unrestricted;
    slot.water_index_begin = overview.continuous_water_surface || overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    if(virtual_material_enabled_) {
        const auto core_count=overview.core_index_count ? overview.core_index_count :
            (overview.horizon_skirt_index_count==0 ? std::size_t(slot.water_index_begin) : 0U);
        const auto proof_count=core_count<=slot.water_index_begin ? static_cast<std::uint32_t>(core_count) : 0U;
        const bool prepared_ranges = overview.prepared_virtual_ranges &&
            overview.prepared_virtual_land_count == slot.water_index_begin &&
            overview.prepared_virtual_proof_count == proof_count &&
            overview.prepared_virtual_vertex_count == overview.terrain.vertices.size() &&
            overview.prepared_virtual_index_count == overview.terrain.indices.size();
        if (prepared_ranges) slot.virtual_ranges = *overview.prepared_virtual_ranges;
        else slot.virtual_ranges=virtual_material_cache::build_ranges(overview.terrain.vertices,
            overview.terrain.indices,overview.terrain_visual,slot.water_index_begin,proof_count);
    }
    slot.overlay_index_count = static_cast<std::uint32_t>(overview.overlay.indices.size());
    slot.structure_proxy={overview.structure_index_first,overview.structure_index_count,overview.structure_range_known};
    slot.rock_index_first = overview.rock_index_first;
    slot.rock_index_count = overview.rock_index_count;
    slot.bounds = overview.bounds;
    slot.used_bytes = 0U;
    for (const auto& source : sources) slot.used_bytes += source.size();
    slot.content_hash = overview.content_hash;
    slot.reflection_lake=lake_reflection_plane(overview.terrain,overview.terrain_visual,slot.water_index_begin);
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
    slot.water_index_begin = overview.continuous_water_surface || overview.authored_river_segments || overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        slot.terrain_index_count;
    if(virtual_material_enabled_) {
        const auto core_count=overview.core_index_count ? overview.core_index_count :
            (overview.horizon_skirt_index_count==0 ? std::size_t(slot.water_index_begin) : 0U);
        const auto proof_count=core_count<=slot.water_index_begin ? static_cast<std::uint32_t>(core_count) : 0U;
        const bool prepared_ranges = overview.prepared_virtual_ranges &&
            overview.prepared_virtual_land_count == slot.water_index_begin &&
            overview.prepared_virtual_proof_count == proof_count &&
            overview.prepared_virtual_vertex_count == overview.terrain.vertices.size() &&
            overview.prepared_virtual_index_count == overview.terrain.indices.size();
        if (prepared_ranges) slot.virtual_ranges = *overview.prepared_virtual_ranges;
        else slot.virtual_ranges=virtual_material_cache::build_ranges(overview.terrain.vertices,
            overview.terrain.indices,overview.terrain_visual,slot.water_index_begin,proof_count);
    }
    slot.used_bytes = terrain_vertex_bytes.size_bytes() + terrain_index_bytes.size_bytes() + terrain_visual_bytes.size_bytes();
    slot.reflection_lake=lake_reflection_plane(overview.terrain,overview.terrain_visual,slot.water_index_begin);

    // One continuous surface supplies optical depth to the reflection pass.
    // Resident ground pages may arrive independently without changing water
    // colour along their rectangular boundaries.
    RoadRenderMesh computed_surface_water;
    const auto* prepared_water = prepared_overview_surface_water(overview);
    if (!prepared_water) computed_surface_water = metro_continuous_water_surface(overview);
    const auto& surface_water = prepared_water ? *prepared_water : computed_surface_water;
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
        slot.surface_water_ranges = experimental_water_range_cull_ ? continuous_water_ranges(surface_water) :
            std::vector<MeshVisibilityRange>{};
    } else {
        clear_slot(slot.surface_water_vertices);
        clear_slot(slot.surface_water_indices);
        clear_slot(slot.surface_water_traffic);
        slot.surface_water_index_count = 0U;
        slot.surface_water_ranges.clear();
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
        slot.structure_proxy={overview.structure_index_first,overview.structure_index_count,overview.structure_range_known};
    slot.rock_index_first = overview.rock_index_first;
        slot.rock_index_count = overview.rock_index_count;
        slot.used_bytes += overlay_vertex_bytes.size_bytes() + overlay_index_bytes.size_bytes() + overlay_traffic_bytes.size_bytes();
    } else {
        clear_slot(slot.overlay_vertices);
        clear_slot(slot.overlay_indices);
        clear_slot(slot.overlay_traffic);
        slot.overlay_index_count = 0U;
        slot.structure_proxy={};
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
    release_native_glass_resources();
    hdr_scene_target_.Reset();
    lake_reflection_target_.Reset();lake_reflection_depth_.Reset();lake_reflection_dsv_heap_.Reset();
    lake_reflection_grid_.reset();lake_reflection_index_count_=0U;
    water_scene_copy_.Reset();
    water_depth_copy_.Reset();
    ssao_target_.Reset();
    ground_air_lut_target_.Reset();
    cloud_volume_lut_target_.Reset();cloud_volume_width_=cloud_volume_height_=0U;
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
    // One stable compaction pass: erasing per completed entry was quadratic
    // when a large tile rebuild retired thousands of buffers at once.
    std::size_t kept = 0U;
    for (auto& item : retired_default_buffers_) {
        if (item.fence_value == 0U || item.fence_value <= completed) {
            if (item.buffer->cpu_visible()) {
                throw std::logic_error("UPLOAD heap buffer found in the DEFAULT buffer retirement queue");
            }
            reusable_default_buffers_.push_back(std::move(item.buffer));
        } else {
            if (&retired_default_buffers_[kept] != &item) retired_default_buffers_[kept] = std::move(item);
            ++kept;
        }
    }
    retired_default_buffers_.resize(kept);
    // Retain only a bounded residency high-water mark. Terrain page buffers are
    // deliberately similar in size, so this absorbs normal page churn without
    // keeping VRAM proportional to every location the player has visited.
    constexpr std::size_t maximum_pool_buffers = 768U;
    // Keep a few typical tile buffers for camera churn without reserving
    // another 64 MiB of shared APU memory for resources that are not in use.
    constexpr std::size_t maximum_pool_bytes = 64U * 1024U * 1024U;
    std::size_t pooled_bytes = 0U;
    for (const auto& item : reusable_default_buffers_) pooled_bytes += static_cast<std::size_t>(item->size_bytes());
    if (reusable_default_buffers_.size() <= maximum_pool_buffers && pooled_bytes <= maximum_pool_bytes) return;
    // Evict largest first, as before, but sort once instead of repeating a
    // max_element scan and a middle erase for every evicted buffer.
    std::stable_sort(reusable_default_buffers_.begin(), reusable_default_buffers_.end(),
        [](const auto& left, const auto& right) { return left->size_bytes() < right->size_bytes(); });
    while (!reusable_default_buffers_.empty() &&
        (reusable_default_buffers_.size() > maximum_pool_buffers || pooled_bytes > maximum_pool_bytes)) {
        pooled_bytes -= static_cast<std::size_t>(reusable_default_buffers_.back()->size_bytes());
        reusable_default_buffers_.pop_back();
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
    const auto pending = pending_default_destinations_.find(destination);
    if (pending == pending_default_destinations_.end()) return;
    pending_default_destinations_.erase(pending);
    // Stable compaction keeps the surviving copies in queue order; flush relies
    // on adjacent copies of one destination to share a single barrier pair.
    std::size_t kept = 0U;
    for (std::size_t index = 0U; index < pending_default_copies_.size(); ++index) {
        if (pending_default_copies_[index].destination == destination) {
            reusable_upload_buffers_.push_back(std::move(pending_default_staging_[index]));
            continue;
        }
        if (kept != index) {
            pending_default_copies_[kept] = pending_default_copies_[index];
            pending_default_staging_[kept] = std::move(pending_default_staging_[index]);
        }
        ++kept;
    }
    pending_default_copies_.resize(kept);
    pending_default_staging_.resize(kept);
}

// CPU source heaps never change binding. Tables are copied once into the
// current frame's visible arena; the frame fence protects their lifetime.
D3D12_GPU_DESCRIPTOR_HANDLE Dx12Renderer::descriptor_table_start(ID3D12DescriptorHeap* source) {
    const bool static_shadow=frame_static_shadow_source_ &&
        (source==road_texture_heap_.Get() || source==building_texture_heap_.Get());
    auto& offsets=static_shadow ? frame_static_shadow_descriptor_offsets_ : frame_descriptor_offsets_;
    auto [entry, inserted] = offsets.try_emplace(source, frame_descriptor_cursor_);
    if (inserted) {
        const auto count = source->GetDesc().NumDescriptors;
        if (count > 4096U - frame_descriptor_cursor_) throw std::runtime_error("frame descriptor arena exhausted");
        const auto stride = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto cpu = frame_descriptor_heaps_[frame_index_]->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += static_cast<SIZE_T>(frame_descriptor_cursor_) * stride;
        device_->CopyDescriptorsSimple(count, cpu, source->GetCPUDescriptorHandleForHeapStart(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if(static_shadow) {
            // Allocate a distinct immutable table in the current frame arena.
            // Never rewrite a table referenced by an earlier shadow draw or
            // by another in-flight frame. t11 (slot 7) is the static D32 SRV.
            auto destination=cpu;destination.ptr+=stride;
            auto static_source=source->GetCPUDescriptorHandleForHeapStart();
            static_source.ptr+=static_cast<SIZE_T>(7U)*stride;
            device_->CopyDescriptorsSimple(1U,destination,static_source,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        frame_descriptor_cursor_ += count;
    }
    auto gpu = frame_descriptor_heaps_[frame_index_]->GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += static_cast<UINT64>(entry->second) * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return gpu;
}

void Dx12Renderer::update_geometry_buffer(std::unique_ptr<Dx12Buffer>& buffer, std::span<const std::byte> bytes) {
    if (bytes.empty()) { retire_default_buffer(buffer); return; }
    if (!buffer || buffer->size_bytes() < bytes.size_bytes())
        replace_default_buffer(buffer, align_up(std::max<std::size_t>(4096U, bytes.size_bytes() + bytes.size_bytes()/4U), 4096U));
    queue_default_upload(*buffer, bytes);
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
    ++pending_default_destinations_[dest.native_resource()];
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
    struct UploadSlot {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        std::unique_ptr<Dx12Buffer> staging;
        UINT64 fence_value = 0;
    };
    // Three bounded chunks can overlap CPU packing and GPU copying. Reuse only
    // the oldest slot after its own fence, instead of draining on every chunk.
    std::array<UploadSlot,3> slots;
    const auto wait_slot = [&](const UploadSlot& slot) {
        if (slot.fence_value && fence_->GetCompletedValue()<slot.fence_value) {
            throw_if_failed(fence_->SetEventOnCompletion(slot.fence_value,fence_event_), "Road upload fence");
            WaitForSingleObject(fence_event_,INFINITE);
        }
    };
    std::vector<std::byte> bytes(std::min(chunk_bytes,total));
    std::size_t source_index=0,source_offset=0,destination_offset=0,slot_index=0;
    try {
        while (destination_offset<total) {
            auto& slot=slots[slot_index++%slots.size()];
            wait_slot(slot);
            if (!slot.allocator) {
                throw_if_failed(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                    IID_PPV_ARGS(&slot.allocator)), "Create road upload allocator");
                throw_if_failed(device_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
                    slot.allocator.Get(),nullptr,IID_PPV_ARGS(&slot.list)), "Create road upload list");
                const auto category=resource_category_;
                resource_category_=ResourceCategory::Staging;
                auto raw=create_buffer({std::min(chunk_bytes,total),true});
                resource_category_=category;
                slot.staging.reset(static_cast<Dx12Buffer*>(raw.release()));
            } else {
                throw_if_failed(slot.allocator->Reset(), "Reset road upload allocator");
                throw_if_failed(slot.list->Reset(slot.allocator.Get(),nullptr), "Reset road upload list");
            }
            const auto count=std::min(chunk_bytes,total-destination_offset);
            std::size_t filled=0;
            while (filled<count) {
                const auto stream=streams[source_index];
                const auto copied=std::min(count-filled,stream.size()-source_offset);
                if (copied) std::memcpy(bytes.data()+filled,stream.data()+source_offset,copied);
                filled+=copied;source_offset+=copied;
                if (source_offset==stream.size()) {++source_index;source_offset=0;}
            }
            slot.staging->update(std::span<const std::byte>(bytes.data(),count));
            const auto barrier = [&](D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
                D3D12_RESOURCE_BARRIER value{};
                value.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                value.Transition={dest.native_resource(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
                slot.list->ResourceBarrier(1,&value);
            };
            if (!destination_offset && default_resident_.contains(dest.native_resource()))
                barrier(D3D12_RESOURCE_STATE_GENERIC_READ,D3D12_RESOURCE_STATE_COPY_DEST);
            slot.list->CopyBufferRegion(dest.native_resource(),destination_offset,slot.staging->native_resource(),0,count);
            if (destination_offset+count==total)
                barrier(D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_GENERIC_READ);
            throw_if_failed(slot.list->Close(), "Close road upload list");
            ID3D12CommandList* lists[]{slot.list.Get()};
            command_queue_->ExecuteCommandLists(1,lists);
            const auto value=next_fence_value_++;
            throw_if_failed(command_queue_->Signal(fence_.Get(),value), "Signal road upload fence");
            slot.fence_value=value;
            destination_offset+=count;
        }
    } catch (...) {
        for (const auto& slot:slots) wait_slot(slot);
        throw;
    }
    // Keep the synchronous publication contract, with one final fence drain.
    // Local command allocators and staging remain alive until their copies end.
    for (const auto& slot:slots) wait_slot(slot);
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
    pending_default_destinations_.clear();
    // A frame can flush world geometry first and props/debris later. Earlier
    // copy commands still reference their staging allocations until submission
    // completes; a later flush must append, never replace those owners.
    auto& in_flight = in_flight_default_staging_[frame_index_];
    in_flight.insert(in_flight.end(), std::make_move_iterator(pending_default_staging_.begin()),
        std::make_move_iterator(pending_default_staging_.end()));
    pending_default_staging_.clear();
}

void Dx12Renderer::read_gpu_timestamp(std::uint32_t frame) {
    if (!timestamp_pending_[frame] || timestamp_frequency_ == 0U) return;
    const std::size_t offset = static_cast<std::size_t>(frame) * timestamps_per_frame * sizeof(std::uint64_t);
    const D3D12_RANGE range{offset, offset + timestamps_per_frame * sizeof(std::uint64_t)};
    void* mapped = nullptr;
    throw_if_failed(timestamp_readback_->Map(0, &range, &mapped), "Map(timestamp readback)");
    const auto* values = reinterpret_cast<const std::uint64_t*>(static_cast<const std::byte*>(mapped) + offset);
    frame_metrics_.gpu_between_frames_ms = last_resolved_gpu_end_ != 0U && values[0] >= last_resolved_gpu_end_ ?
        static_cast<double>(values[0] - last_resolved_gpu_end_) * 1000.0 / timestamp_frequency_ : 0.0;
    frame_metrics_.submit_to_gpu_start_ms = submit_gpu_clock_[frame] != 0U && values[0] >= submit_gpu_clock_[frame] ?
        static_cast<double>(values[0] - submit_gpu_clock_[frame]) * 1000.0 / timestamp_frequency_ : 0.0;
    if (values[1] >= values[0]) last_resolved_gpu_end_ = values[1];
    frame_metrics_.gpu_frame_ms = values[1] >= values[0] ?
        static_cast<double>(values[1] - values[0]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    const auto previous_budget_tier = gpu_budget_status().tier;
    gpu_budget_controller_.observe(static_cast<float>(frame_metrics_.gpu_frame_ms),
        gpu_time_budget_ms());
    if (gpu_budget_status().tier != previous_budget_tier) {
        temporal_history_valid_ = false;
        vegetation_visibility_dirty_ = true;
    }
    {
        // Only actual GPU work controls resolution. Fixed-size shadow/UI
        // passes must not be predicted to shrink with the scene's pixel count.
        const auto tuning = effective_visual_tuning();
        const bool photo = presentation_photo_ || photo_effects_[1] > 0.F;
        const auto duration_ms = [&](unsigned first, unsigned last) {
            return values[last] >= values[first] ? static_cast<float>(
                static_cast<double>(values[last] - values[first]) * 1000.0 / timestamp_frequency_) : 0.F;
        };
        (void)dynamic_resolution_.observe(static_cast<float>(frame_metrics_.gpu_frame_ms),
            dynamic_resolution_enabled_ && !photo && !deterministic_capture_ && !adaptive_loading_ ?
                adaptive_resolution_target_ms() : 0.F,
            tuning.get(VisualTuningId::DynamicResolutionMinimum), tuning.get(VisualTuningId::RenderScale),
            duration_ms(4U, 5U) + duration_ms(2U, 3U),
            static_cast<float>(frame_metrics_.gpu_frame_ms + frame_metrics_.gpu_between_frames_ms));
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
    constexpr std::array<std::size_t,4> shadow_timestamps{4U,30U,31U,5U};
    for (std::size_t phase = 0; phase < frame_metrics_.gpu_shadow_detail_ms.size(); ++phase) {
        const auto first = shadow_timestamps[phase];
        const auto last = shadow_timestamps[phase + 1U];
        frame_metrics_.gpu_shadow_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last] - values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::size_t,6> shadow_near_timestamps{32U,33U,34U,35U,36U,37U};
    for (std::size_t phase = 0; phase < frame_metrics_.gpu_shadow_near_detail_ms.size(); ++phase) {
        const auto first = shadow_near_timestamps[phase];
        const auto last = shadow_near_timestamps[phase + 1U];
        frame_metrics_.gpu_shadow_near_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last] - values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::array<std::size_t, 2>, 4> detail_timestamps{{
        {{20,21}}, {{8,18}}, {{18,19}}, {{19,9}}}};
    for (std::size_t phase = 0; phase < detail_timestamps.size(); ++phase) {
        const auto first = detail_timestamps[phase][0], last = detail_timestamps[phase][1];
        frame_metrics_.gpu_scene_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last] - values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::size_t,4> glass_timestamps{19U,38U,39U,9U};
    for (std::size_t phase=0;phase<frame_metrics_.gpu_glass_detail_ms.size();++phase) {
        const auto first=glass_timestamps[phase],last=glass_timestamps[phase+1U];
        frame_metrics_.gpu_glass_detail_ms[phase]=values[last]>=values[first] ?
            static_cast<double>(values[last]-values[first])*1000.0/static_cast<double>(timestamp_frequency_) : 0.0;
    }
    frame_metrics_.gpu_foliage_prepass_ms = values[43] >= values[21] ?
        static_cast<double>(values[43]-values[21]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    constexpr std::array<std::array<std::size_t, 2>, 2> ground_timestamps{{
        {{43,26}}, {{26,7}}}};
    for (std::size_t phase = 0; phase < ground_timestamps.size(); ++phase) {
        const auto [first,last] = ground_timestamps[phase];
        frame_metrics_.gpu_ground_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last]-values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::array<std::size_t, 2>, 2> transport_split_timestamps{{
        {{26,40}}, {{40,7}}}};
    for (std::size_t phase = 0; phase < transport_split_timestamps.size(); ++phase) {
        const auto [first,last] = transport_split_timestamps[phase];
        frame_metrics_.gpu_transport_split_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last]-values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::size_t,4> vegetation_split_timestamps{8U,41U,42U,18U};
    for (std::size_t phase=0;phase<frame_metrics_.gpu_vegetation_split_ms.size();++phase) {
        const auto first=vegetation_split_timestamps[phase],last=vegetation_split_timestamps[phase+1U];
        frame_metrics_.gpu_vegetation_split_ms[phase]=values[last]>=values[first] ?
            static_cast<double>(values[last]-values[first])*1000.0/static_cast<double>(timestamp_frequency_) : 0.0;
    }
    frame_metrics_.gpu_early_building_prepass_ms = building_depth_prepass_enabled_ && opaque_buildings_first_ && values[50] >= values[20] ?
        static_cast<double>(values[50]-values[20]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    constexpr std::array<std::array<std::size_t, 2>, 2> early_building_timestamps{{
        {{50,27}}, {{27,21}}}};
    for (std::size_t phase = 0; phase < early_building_timestamps.size(); ++phase) {
        const auto [first,last] = early_building_timestamps[phase];
        frame_metrics_.gpu_early_building_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last]-values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::size_t,4> early_building_color_timestamps{50U,28U,29U,27U};
    for (std::size_t phase = 0; phase < frame_metrics_.gpu_early_building_color_detail_ms.size(); ++phase) {
        const auto first = early_building_color_timestamps[phase];
        const auto last = early_building_color_timestamps[phase + 1U];
        frame_metrics_.gpu_early_building_color_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last] - values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    constexpr std::array<std::size_t,5> post_markers{12U,22U,23U,24U,25U};
    for(std::size_t phase=0;phase<4U;++phase) {
        const auto first=post_markers[phase],last=post_markers[phase+1U];
        frame_metrics_.gpu_post_detail_ms[phase]=values[last]>=values[first] ?
            static_cast<double>(values[last]-values[first])*1000.0/static_cast<double>(timestamp_frequency_) : 0.0;
    }
    // These three intervals are children of post composite (markers 24-25).
    constexpr std::array<std::array<std::size_t, 2>, 3> composite_timestamps{{
        {{44U, 45U}}, {{46U, 47U}}, {{48U, 49U}}}};
    for (std::size_t phase = 0; phase < composite_timestamps.size(); ++phase) {
        const auto [first, last] = composite_timestamps[phase];
        frame_metrics_.gpu_post_composite_detail_ms[phase] = values[last] >= values[first] ?
            static_cast<double>(values[last] - values[first]) * 1000.0 /
                static_cast<double>(timestamp_frequency_) : 0.0;
    }
    // read_gpu_timestamp is reached only after the existing same-slot fence wait.
    // This is the OLD submitted slot, not the render_frame camera now being built.
    if (native_glass_timestamp_tags_[frame].source_serial!=0U) {
        auto timing=native_glass_timestamp_tags_[frame];
        timing.observed_completed_fence=fence_->GetCompletedValue();
        timing.timestamp_frequency=timestamp_frequency_;
        std::copy_n(values,timing.raw_ticks.size(),timing.raw_ticks.begin());
        timing.valid=timing.submitted_fence!=0U &&
            timing.submitted_fence==fence_values_[frame] &&
            timing.observed_completed_fence>=timing.submitted_fence &&
            timing.observed_completed_fence!=std::numeric_limits<std::uint64_t>::max() &&
            timestamp_frequency_>0U && values[0]>0U && values[0]<=values[14] &&
            values[14]<=values[15] && values[15]<=values[16] &&
            values[16]<=values[17] && values[17]<=values[1];
        if(timing.valid) {
            const double scale=1000.0/static_cast<double>(timestamp_frequency_);
            timing.gpu_frame_ms=static_cast<double>(values[1]-values[0])*scale;
            timing.tone_map_ms=static_cast<double>(values[15]-values[14])*scale;
            timing.tone_and_glass_ms=static_cast<double>(values[17]-values[14])*scale;
            if(timing.issued)timing.glass_ms=static_cast<double>(values[17]-values[16])*scale;
        }
        native_glass_resolved_timing_=std::move(timing);
        native_glass_timestamp_tags_[frame]={};
    }
    const D3D12_RANGE written{0, 0};
    timestamp_readback_->Unmap(0, &written);
    timestamp_pending_[frame] = false;
}

bool Dx12Renderer::request_frame_capture(const std::filesystem::path& path, bool scene_only) {
    if (!initialized_ || path.empty() || pending_frame_capture_) return false;
    pending_frame_capture_ = path;
    pending_frame_capture_scene_only_ = scene_only;
    completed_frame_capture_.reset();
    frame_metrics_.frame_capture_requested = true;
    return true;
}

std::optional<Dx12Renderer::FrameCaptureResult> Dx12Renderer::take_frame_capture_result() {
    auto result = std::move(completed_frame_capture_);
    completed_frame_capture_.reset();
    return result;
}

bool Dx12Renderer::request_accumulation_sample() {
    if (!accumulation_active_ || !initialized_ || pending_frame_capture_) return false;
    accumulation_sample_pending_ = true;
    pending_frame_capture_ = std::filesystem::path(L"accumulation-sample");
    completed_frame_capture_.reset();
    frame_metrics_.frame_capture_requested = true;
    return true;
}

namespace {
float srgb_byte_to_linear(std::uint8_t value) noexcept {
    const float c = static_cast<float>(value) / 255.0F;
    return c <= 0.04045F ? c / 12.92F : std::pow((c + 0.055F) / 1.055F, 2.4F);
}
std::uint8_t linear_to_srgb_byte(float value) noexcept {
    const float c = std::clamp(value, 0.0F, 1.0F);
    const float s = c <= 0.0031308F ? c * 12.92F : 1.055F * std::pow(c, 1.0F / 2.4F) - 0.055F;
    return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0F, 1.0F) * 255.0F));
}
} // namespace

Dx12Renderer::CaptureAccumulationResult Dx12Renderer::finish_capture_accumulation(
    const std::filesystem::path& png) {
    CaptureAccumulationResult result{};
    result.width = accumulation_width_;
    result.height = accumulation_height_;
    result.samples = accumulation_samples_;
    result.restarts = accumulation_restarts_;
    result.buffer_bytes = accumulation_sum_.size() * sizeof(float);
    if (accumulation_samples_ == 0U || accumulation_sum_.empty()) {
        result.error = "no accumulation samples";
        return result;
    }
    const auto width = accumulation_width_;
    const auto height = accumulation_height_;
    const auto row_bytes = static_cast<std::size_t>(width) * 4U;
    std::vector<std::byte> pixels(row_bytes * height);
    const float inverse = 1.0F / static_cast<float>(accumulation_samples_);
    for (std::size_t pixel = 0U; pixel < static_cast<std::size_t>(width) * height; ++pixel) {
        // Stored as R,G,B linear sums; output is top-down BGRA.
        pixels[pixel * 4U + 0U] = std::byte{linear_to_srgb_byte(accumulation_sum_[pixel * 3U + 2U] * inverse)};
        pixels[pixel * 4U + 1U] = std::byte{linear_to_srgb_byte(accumulation_sum_[pixel * 3U + 1U] * inverse)};
        pixels[pixel * 4U + 2U] = std::byte{linear_to_srgb_byte(accumulation_sum_[pixel * 3U + 0U] * inverse)};
        pixels[pixel * 4U + 3U] = std::byte{255};
    }
    std::error_code directory_error;
    if (!png.parent_path().empty()) std::filesystem::create_directories(png.parent_path(), directory_error);
    const auto com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com_result) && com_result != RPC_E_CHANGED_MODE) {
        result.error = "failed to initialize PNG COM apartment";
        return result;
    }
    try {
        ComPtr<IWICImagingFactory> factory;
        throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
            CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "Create accumulation PNG factory");
        ComPtr<IWICStream> output;
        throw_if_failed(factory->CreateStream(&output), "Create accumulation PNG stream");
        throw_if_failed(output->InitializeFromFilename(png.c_str(), GENERIC_WRITE),
            "Open accumulation PNG output");
        ComPtr<IWICBitmapEncoder> encoder;
        throw_if_failed(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder),
            "Create accumulation PNG encoder");
        throw_if_failed(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache),
            "Initialize accumulation PNG encoder");
        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> options;
        throw_if_failed(encoder->CreateNewFrame(&frame, &options), "Create accumulation PNG frame");
        throw_if_failed(frame->Initialize(options.Get()), "Initialize accumulation PNG frame");
        throw_if_failed(frame->SetSize(width, height), "Set accumulation PNG size");
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        throw_if_failed(frame->SetPixelFormat(&format), "Set accumulation PNG pixels");
        if (!IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA))
            throw std::runtime_error("PNG encoder rejected BGRA pixels");
        throw_if_failed(frame->WritePixels(height, static_cast<UINT>(row_bytes),
            static_cast<UINT>(pixels.size()), reinterpret_cast<BYTE*>(pixels.data())),
            "Write accumulation PNG pixels");
        throw_if_failed(frame->Commit(), "Commit accumulation PNG frame");
        throw_if_failed(encoder->Commit(), "Commit accumulation PNG image");
        result.success = true;
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    if (SUCCEEDED(com_result)) CoUninitialize();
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
        static_cast<std::size_t>(footprint.Footprint.RowPitch) * static_cast<std::size_t>(height - 1U) +
        tight_row_bytes;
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
    if (accumulation_sample_pending_) {
        // Timed accumulation: add the scene-only frame (top-down BGRA8) in
        // linear light. A size change restarts the average.
        accumulation_sample_pending_ = false;
        static const auto lut = [] {
            std::array<float, 256U> table{};
            for (std::size_t i = 0U; i < table.size(); ++i)
                table[i] = srgb_byte_to_linear(static_cast<std::uint8_t>(i));
            return table;
        }();
        const std::size_t pixel_count = static_cast<std::size_t>(width) * height;
        if (accumulation_width_ != width || accumulation_height_ != height ||
            accumulation_sum_.size() != pixel_count * 3U) {
            if (accumulation_samples_ != 0U) ++accumulation_restarts_;
            accumulation_width_ = width;
            accumulation_height_ = height;
            accumulation_sum_.assign(pixel_count * 3U, 0.0F);
            accumulation_samples_ = 0U;
        }
        for (std::size_t pixel = 0U; pixel < pixel_count; ++pixel) {
            const auto* bgra = reinterpret_cast<const std::uint8_t*>(non_ui_pixels.data()) + pixel * 4U;
            accumulation_sum_[pixel * 3U + 0U] += lut[bgra[2]];
            accumulation_sum_[pixel * 3U + 1U] += lut[bgra[1]];
            accumulation_sum_[pixel * 3U + 2U] += lut[bgra[0]];
        }
        ++accumulation_samples_;
        metrics.frame_capture_cpu_readback_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readback_started).count();
        result.success = true;
        return result;
    }
    result.pixel_hash = hash_pixels(final_pixels);
    result.non_ui_pixel_hash = hash_pixels(non_ui_pixels);
    metrics.frame_capture_cpu_readback_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readback_started).count();

    if (pending_frame_capture_scene_only_) final_pixels = non_ui_pixels;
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

BuildingDetailDrawIntent Dx12Renderer::compute_building_detail_draw_intent(
    const RoadCamera& view, std::uint32_t width, std::uint32_t height) const noexcept {
    return resolve_building_detail_draw_intent(view, width, height,
        stable_metro_band_, stable_visual_detail_band_, effective_visual_tuning(),
        initialized_ && width == extent_.width && height == extent_.height,
        static_cast<bool>(metro_overview_.overlay_vertices),
        static_cast<bool>(metro_overview_.overlay_indices), metro_overview_.bounds,
        body_wanted_,body_published_,body_scene_complete_ && !pv_overview_overlay_ && static_cast<bool>(metro_overview_.overlay_traffic),
        authored_building_tiles_visible_,std::any_of(authored_building_tiles_.begin(),authored_building_tiles_.end(),
            [](const auto& entry) { const auto& tile=entry.second;
                return tile.published && tile.count>0U && tile.buffers[0] && tile.used_sizes[1] &&
                    (tile.dictionary ? tile.used_sizes[3] : tile.used_sizes[2]); }),
        metro_overview_.structure_proxy,metro_overview_.overlay_index_count,
        {metro_overview_.rock_index_first,metro_overview_.rock_index_count,true});
}
BuildingDetailDrawIntent Dx12Renderer::preview_building_detail_draw_intent(
    const RoadCamera& view, std::uint32_t width, std::uint32_t height) const noexcept {
    return compute_building_detail_draw_intent(view, width, height);
}

void Dx12Renderer::render_frame() {
    glass_draw_scratch_.clear();
    glass_far_draw_scratch_.clear();
    frame_metrics_.glass_far_blocks = frame_metrics_.glass_far_ranges = frame_metrics_.glass_far_draws = 0;
    glass_indirect_runs_scratch_.clear();
    glass_indirect_args_scratch_.clear();
    frame_metrics_.glass_blocks_tested = frame_metrics_.glass_bulk_culled_ranges = frame_metrics_.glass_bulk_accepted_ranges = 0;
    frame_metrics_.glass_bulk_depth_proven_ranges = 0;
    frame_metrics_.glass_sort_cache_used = frame_metrics_.glass_sort_cache_fallback = false;
    if (!initialized_ || extent_.width == 0 || extent_.height == 0) { clear_glass_sort_cache(); return; }
    frame_metrics_.shadow_depth_copy_commands = 0;
    frame_metrics_.shadow_raster_copy_slices = 0;
    frame_metrics_.api_draw_calls = 0;
    frame_metrics_.material_requests_cpu_ms = frame_metrics_.material_stage_cpu_ms = frame_metrics_.material_descriptors_cpu_ms = 0;
    frame_metrics_.glass_range_cull_active = glass_range_cull_ && authored_culling_ && disaster_shake_[3]<=0.F;
    frame_metrics_.glass_range_candidates = frame_metrics_.glass_range_culled = frame_metrics_.glass_range_conservative = 0;
    frame_metrics_.glass_enumeration_ms = frame_metrics_.glass_cull_ms = frame_metrics_.glass_sort_ms = frame_metrics_.glass_submit_ms = 0;
    frame_metrics_.glass_binding_runs = frame_metrics_.glass_binding_run_ranges = frame_metrics_.glass_binding_run_max = 0;
    frame_metrics_.glass_binding_run_draw_max = frame_metrics_.glass_binding_single_draw_runs = 0;
    frame_metrics_.glass_logical_draws = 0;
    frame_metrics_.glass_indirect_calls = frame_metrics_.glass_indirect_commands = frame_metrics_.glass_indirect_bytes = 0;
    frame_metrics_.glass_indirect_fallback = false;
    frame_metrics_.api_draw_passes.fill(0);
    update_scene_resolution();
    update_photo_resources();
    const auto desired_shadow_resolution=static_cast<UINT>(2048.F*visual_tuning_.get(VisualTuningId::ShadowResolution));
    if(desired_shadow_resolution!=shadow_map_size_) {
        // A user quality change, never a per-frame adaptive resize. Drain all
        // readers before replacing either depth map or its shader descriptors.
        wait_idle();
        shadow_map_.Reset();static_shadow_map_.Reset();
        shadow_dsv_heap_.Reset();static_shadow_dsv_heap_.Reset();
        shadow_map_size_=desired_shadow_resolution;
        create_shadow_resources();
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2DArray.MipLevels=1U;srv.Texture2DArray.ArraySize=shadow_cascade_count_;
        for(auto* heap:{road_texture_heap_.Get(),building_texture_heap_.Get()}) if(heap) {
            auto handle=heap->GetCPUDescriptorHandleForHeapStart();
            handle.ptr+=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            device_->CreateShaderResourceView(shadow_map_.Get(),&srv,handle);
        }
        write_scene_sampling_descriptors();
        vegetation_visibility_dirty_=true;vegetation_shadow_visibility_dirty_=true;
        update_terrain_vegetation_visibility();
        temporal_history_valid_=false;
        core::log_format(core::LogLevel::Info,"Shadow depth resolution: {}x{}",shadow_map_size_,shadow_map_size_);
    }
    const auto rendered_frame_serial = ++frame_serial_;
    const auto cpu_start = std::chrono::steady_clock::now();
    auto cpu_phase_start = cpu_start;
    // Bounded CPU-only patrol, including paused play and retained templates.
    // No GPU synchronization, readback, geometry copies or healthy-file I/O.
    auto health_context=actor_geometry_context_;
    health_context.stage="renderer-cpu-resident-patrol";
    health_context.frame=rendered_frame_serial;
    health_context.geometry_revision=road_actors_.revision;
    constexpr std::size_t health_budget=1024U;
    const auto baked_checked=actor_geometry_monitor_.sample_mesh(road_actors_.pending,
        road_actors_.revision,health_context,health_budget/2U);
    for(std::size_t attempt=0;attempt<road_actor_instance_templates_.size();++attempt) {
        const auto key=actor_geometry_patrol_key_++%road_actor_instance_templates_.size();
        const auto& resident=road_actor_instance_templates_[key];
        if(!resident.geometry)continue;
        health_context=resident.geometry_context;
        health_context.stage="renderer-cpu-resident-patrol";
        health_context.frame=rendered_frame_serial;
        health_context.template_key=static_cast<std::uint32_t>(key);
        health_context.geometry_revision=road_actor_instance_revision_;
        if(!resident.pending_instances.empty())health_context.actor_id=
            std::uint64_t(resident.pending_instances.front().stable_id[0])|
            (std::uint64_t(resident.pending_instances.front().stable_id[1])<<32U);
        actor_geometry_monitor_.sample_shared(resident.geometry,health_context,health_budget-baked_checked);
        break;
    }
    // Exact color-draw root0 snapshot, independent of detail culling matrices.
    // Shadow draws continue to use the current cascade root0 without rebinding.
    std::optional<std::array<float,20>> wind_hdr_v1_actual_color_camera;
    wind_hdr_v1_metrics_.color_issued=false;
    wind_hdr_v1_metrics_.shadow_draws=0;
    wind_hdr_v1_metrics_.frame_serial=rendered_frame_serial;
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
    // Fence-completed staging only. Live/in-flight uploads are never trimmed.
    constexpr std::size_t maximum_upload_pool_bytes = 32U * 1024U * 1024U;
    std::size_t pooled_upload_bytes = 0U;
    for (const auto& item : reusable_upload_buffers_) {
        pooled_upload_bytes += static_cast<std::size_t>(item->size_bytes());
    }
    if (reusable_upload_buffers_.size() > maximum_upload_pool_buffers ||
        pooled_upload_bytes > maximum_upload_pool_bytes) {
        std::stable_sort(reusable_upload_buffers_.begin(), reusable_upload_buffers_.end(),
            [](const auto& left, const auto& right) { return left->size_bytes() < right->size_bytes(); });
        while (!reusable_upload_buffers_.empty() &&
            (reusable_upload_buffers_.size() > maximum_upload_pool_buffers ||
                pooled_upload_bytes > maximum_upload_pool_bytes)) {
            pooled_upload_bytes -= static_cast<std::size_t>(reusable_upload_buffers_.back()->size_bytes());
            reusable_upload_buffers_.pop_back();
        }
    }
    update_resource_pool_metrics();
    frame_metrics_.resource_pool_reclaim_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - resource_pool_reclaim_started).count();
    frame_metrics_.water_predication_result_valid=false;
    frame_metrics_.water_predication_result_visible=false;
    if(water_query_pending_[frame_index_] && water_query_readback_) {
        water_query_last_visible_=false; // Failed readback returns to fresh probes.
        const SIZE_T offset=frame_index_*sizeof(std::uint64_t);
        const D3D12_RANGE read_range{offset,offset+sizeof(std::uint64_t)};
        void* mapped=nullptr;
        if(SUCCEEDED(water_query_readback_->Map(0U,&read_range,&mapped)) && mapped) {
            std::uint64_t result=0U;
            std::memcpy(&result,static_cast<const std::byte*>(mapped)+offset,sizeof(result));
            frame_metrics_.water_predication_result_visible=water_query_has_samples(result);
            frame_metrics_.water_predication_result_valid=true;
            water_query_last_visible_=frame_metrics_.water_predication_result_visible;
            const D3D12_RANGE written{0U,0U};water_query_readback_->Unmap(0U,&written);
        }
    }
    water_query_pending_[frame_index_]=false;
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
        const auto scene_description = hdr_scene_target_ ? hdr_scene_target_->GetDesc() : D3D12_RESOURCE_DESC{};
        core::log_format(core::LogLevel::Info,
            "Frame capture dimensions: backbuffer={}x{} scene_hdr={}x{} renderer={}x{}",
            source_description.Width,source_description.Height,scene_description.Width,scene_description.Height,
            extent_.width,extent_.height);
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
    if(wind_hdr_v1_enabled_) upload_wind_hdr_v1();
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
            update_geometry_buffer(vertices,vertex_bytes);
            update_geometry_buffer(indices,index_bytes);
            update_geometry_buffer(traffic,traffic_bytes);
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
            update_geometry_buffer(vertices,vertex_bytes);
            update_geometry_buffer(indices,index_bytes);
            update_geometry_buffer(traffic,traffic_bytes);
        }
        fire_buffer_revisions_[frame_index_] = fire_revision_;
    }
    if (water_buffer_revisions_[0] != water_revision_) {
        auto& vertices = water_vertex_buffers_[0];
        auto& indices = water_index_buffers_[0];
        auto& traffic = water_traffic_buffers_[0];
        if (pending_water_.vertices.empty() || pending_water_.indices.empty()) {
            retire_default_buffer(vertices); retire_default_buffer(indices); retire_default_buffer(traffic);
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_water_.vertices.data()),
                pending_water_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_water_.indices.data()),
                pending_water_.indices.size() * sizeof(std::uint32_t));
            const std::vector<std::uint8_t> traffic_values(pending_water_.vertices.size(), 20U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            update_geometry_buffer(vertices, vertex_bytes);
            update_geometry_buffer(indices, index_bytes);
            update_geometry_buffer(traffic, traffic_bytes);
        }
        water_buffer_revisions_[0] = water_revision_;
    }
    if (disaster_water_buffer_revisions_[0] != disaster_water_revision_) {
        auto& vertices = disaster_water_vertex_buffers_[0];
        auto& indices = disaster_water_index_buffers_[0];
        auto& traffic = disaster_water_traffic_buffers_[0];
        if (pending_disaster_water_.vertices.empty() ||
            pending_disaster_water_.indices.empty()) {
            retire_default_buffer(vertices); retire_default_buffer(indices); retire_default_buffer(traffic);
        } else {
            const auto vertex_bytes = std::as_bytes(std::span(pending_disaster_water_.vertices));
            const auto index_bytes = std::as_bytes(std::span(pending_disaster_water_.indices));
            const std::vector<std::uint8_t> traffic_values(
                pending_disaster_water_.vertices.size(), 20U);
            const auto traffic_bytes = std::as_bytes(std::span(traffic_values));
            update_geometry_buffer(vertices, vertex_bytes);
            update_geometry_buffer(indices, index_bytes);
            update_geometry_buffer(traffic, traffic_bytes);
        }
        disaster_water_buffer_revisions_[0] = disaster_water_revision_;
    }
    if (rail_buffer_revisions_[0] != rail_revision_) {
        const auto rail_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_upload_performed = true;
        frame_metrics_.rail_upload_revision = rail_revision_;
        auto& vertices = rail_vertex_buffers_[0];
        auto& indices = rail_index_buffers_[0];
        auto& glass_indices = rail_glass_index_buffers_[0];
        auto& traffic = rail_traffic_buffers_[0];
        if (pending_rail_.vertices.empty() || pending_rail_.indices.empty()) {
            retire_default_buffer(vertices); retire_default_buffer(indices); retire_default_buffer(traffic); retire_default_buffer(glass_indices);
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.vertices.data()), pending_rail_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.indices.data()), pending_rail_.indices.size() * sizeof(std::uint32_t));
            std::vector<std::uint8_t> traffic_scratch;
            const auto traffic_bytes = std::as_bytes(rail_upload_structural_values(pending_rail_, traffic_scratch));
            update_geometry_buffer(vertices, vertex_bytes);
            update_geometry_buffer(indices, index_bytes);
            update_geometry_buffer(traffic, traffic_bytes);
            const auto glass_bytes=std::as_bytes(std::span<const std::uint32_t>(rail_glass_indices_));
            update_geometry_buffer(glass_indices, glass_bytes);
            frame_metrics_.rail_upload_vertices = pending_rail_.vertices.size();
            frame_metrics_.rail_upload_indices = pending_rail_.indices.size();
            frame_metrics_.rail_upload_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() +
                traffic_bytes.size_bytes()+glass_bytes.size_bytes();
        }
        rail_buffer_revisions_[0] = rail_revision_;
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
        std::uint64_t& uploaded, EmptyOverlayRetention& retention,
        auto& vertices, auto& indices, auto& traffic,
        auto& vertex_staging, auto& index_staging, auto& traffic_staging) {
        // Run even when the empty revision is unchanged. wait_for_frame above
        // has completed this slot's copies/readers; other slots remain owned.
        // DEFAULT retirement still uses the conservative submitted fence.
        if (retention.release_due(mesh.vertices.empty() || mesh.indices.empty(), rendered_frame_serial)) {
            retire_default_buffer(vertices);
            retire_default_buffer(indices);
            retire_default_buffer(traffic);
            vertex_staging.reset();
            index_staging.reset();
            traffic_staging.reset();
            uploaded = revision;
            return;
        }
        if (uploaded == revision) return;
        const auto rail_train_upload_started = std::chrono::steady_clock::now();
        frame_metrics_.rail_train_upload_performed = true;
        frame_metrics_.rail_train_upload_revision = revision;
        // An empty overlay is suppressed by the draw path below. Keep the
        // three device-local buffers alive during the grace period so a briefly
        // hidden train can resume without re-creating GPU resources.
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
        rail_train_empty_retention_[frame_index_],
        rail_train_vertex_buffers_[frame_index_], rail_train_index_buffers_[frame_index_], rail_train_traffic_buffers_[frame_index_],
        rail_train_vertex_staging_[frame_index_], rail_train_index_staging_[frame_index_], rail_train_traffic_staging_[frame_index_]);
    if (road_actors_.uploaded[frame_index_] != road_actors_.revision) {
        if (road_actors_.interpolate && road_actors_.vertices[frame_index_] &&
            road_actors_.uploaded[frame_index_] == road_actors_.interpolation_from_revision)
            std::swap(road_actors_.previous_vertices[frame_index_], road_actors_.vertices[frame_index_]);
        else road_actors_.previous_vertices[frame_index_].reset();
    }
    upload_dynamic_overlay(road_actors_.pending, road_actors_.revision, road_actors_.uploaded[frame_index_],
        road_actors_.empty_retention[frame_index_],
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
    std::vector<std::vector<std::uint32_t>> actor_glass_indices(road_actor_instance_templates_.size());
    std::vector<std::vector<std::uint32_t>> actor_opaque_indices(road_actor_instance_templates_.size());
    for (std::size_t template_key = 0U; template_key < road_actor_instance_templates_.size(); ++template_key) {
        auto& actor_template = road_actor_instance_templates_[template_key];
        const auto& geometry = actor_template.geometry;
        if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
            actor_template.packed_geometry) continue;
        actor_template.glass_slice = false;
        actor_template.glass_index_count = 0U;
        if (actor_glass_slice_ && actor_template.has_transparent_geometry &&
            geometry->structural_values.size() == geometry->vertices.size()) {
            // Mirrors trueOverlayTransparency at instance tint 1. Any vertex may
            // carry the interpolated alpha; the profile-zero variant covers
            // VS-decoded words. Unknown semantic streams fail open (no slice).
            const auto& mesh = *geometry;
            bool known = true;
            const auto may_be_transparent = [&](std::uint32_t vertex) {
                const auto& value = mesh.vertices[vertex];
                const auto tag = mesh.structural_values[vertex];
                if (tag != 50U && tag != 51U && tag != 52U && tag != 53U) known = false;
                return !(value.color[3] >= .999F) || value.asset_material == 0x534d4b45U ||
                    is_authored_clear_glazing(tag, value.road_profile, value.asset_material) ||
                    is_authored_clear_glazing(tag, 0U, value.asset_material) ||
                    is_vehicle_clear_glazing(tag, value.road_flags);
            };
            auto& glass = actor_glass_indices[template_key];
            auto& opaque = actor_opaque_indices[template_key];
            const auto& source = mesh.indices;
            for (std::size_t first = 0U; known && first + 2U < source.size(); first += 3U) {
                if (source[first] >= mesh.vertices.size() || source[first + 1U] >= mesh.vertices.size() ||
                    source[first + 2U] >= mesh.vertices.size()) { known = false; break; }
                if (may_be_transparent(source[first]) || may_be_transparent(source[first + 1U]) ||
                    may_be_transparent(source[first + 2U]))
                    glass.insert(glass.end(), source.begin() + first, source.begin() + first + 3U);
                // Only exclude a triangle when every vertex carries the same
                // explicit clear-glazing semantic. Mixed triangles stay in
                // the opaque list to preserve the shader's coverage rules.
                const auto clear_glazing = [&](std::uint32_t vertex) {
                    return is_vehicle_clear_glazing(mesh.structural_values[vertex],
                        mesh.vertices[vertex].road_flags);
                };
                if (!(clear_glazing(source[first]) && clear_glazing(source[first + 1U]) &&
                    clear_glazing(source[first + 2U])))
                    opaque.insert(opaque.end(), source.begin() + first, source.begin() + first + 3U);
            }
            actor_template.glass_slice = known && source.size() % 3U == 0U;
            if (!actor_template.glass_slice) { glass.clear(); opaque.clear(); }
        }
        actor_template.vertex_offset = append_geometry_slice(geometry->vertices.size(), sizeof(RoadRenderVertex));
        actor_template.index_stride = static_cast<std::uint32_t>(
            index_storage_stride(geometry->indices, compact_actor_indices_));
        actor_template.index_offset = append_geometry_slice(geometry->indices.size(), actor_template.index_stride);
        actor_template.traffic_offset = append_geometry_slice(geometry->vertices.size(), sizeof(std::uint8_t));
        const auto& glass = actor_glass_indices[template_key];
        if (!glass.empty()) actor_template.glass_index_offset =
            append_geometry_slice(glass.size(), actor_template.index_stride);
        actor_template.glass_index_count = static_cast<std::uint32_t>(glass.size());
        const auto& opaque = actor_opaque_indices[template_key];
        actor_template.opaque_index_count = static_cast<std::uint32_t>(opaque.size());
        if (actor_template.glass_slice && opaque.size() < geometry->indices.size() && !opaque.empty())
            actor_template.opaque_index_offset = append_geometry_slice(opaque.size(), actor_template.index_stride);
        else
            actor_template.opaque_index_count = 0U; // zero means use the complete index list
    }
    if (actor_geometry_bytes != 0U) {
        if (actor_geometry_bytes > std::numeric_limits<UINT>::max())
            throw std::runtime_error("compact actor geometry batch exceeds DX12 view size");
        std::vector<std::byte> packed(actor_geometry_bytes);
        for (std::size_t template_key = 0U; template_key < road_actor_instance_templates_.size(); ++template_key) {
            auto& actor_template = road_actor_instance_templates_[template_key];
            const auto& geometry = actor_template.geometry;
            if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
                actor_template.packed_geometry) continue;
            const auto& glass = actor_glass_indices[template_key];
            const auto& opaque = actor_opaque_indices[template_key];
            if (actor_template.opaque_index_count)
                write_index_storage(std::span(packed).subspan(actor_template.opaque_index_offset,
                    opaque.size() * actor_template.index_stride), opaque, actor_template.index_stride);
            if (!glass.empty())
                write_index_storage(std::span(packed).subspan(actor_template.glass_index_offset,
                    glass.size() * actor_template.index_stride), glass, actor_template.index_stride);
            std::memcpy(packed.data() + actor_template.vertex_offset, geometry->vertices.data(),
                geometry->vertices.size() * sizeof(RoadRenderVertex));
            write_index_storage(std::span(packed).subspan(actor_template.index_offset,
                geometry->indices.size() * actor_template.index_stride), geometry->indices,
                actor_template.index_stride);
            auto* traffic = packed.data() + actor_template.traffic_offset;
            std::memset(traffic, rail_track_visual_code, geometry->vertices.size());
            if (!geometry->structural_values.empty())
                std::memcpy(traffic, geometry->structural_values.data(),
                    std::min(geometry->vertices.size(), geometry->structural_values.size()));
        }
        // Immutable templates are read by many instances, passes and frames.
        // Upload once through the fence-protected staging queue, then draw from
        // DEFAULT memory. Dynamic 64-byte instance packets stay CPU writable.
        auto created = create_buffer({align_up(actor_geometry_bytes, 256U), !device_local_actor_geometry_});
        auto batch = std::shared_ptr<Dx12Buffer>(static_cast<Dx12Buffer*>(created.release()));
        if (device_local_actor_geometry_) queue_default_upload(*batch, packed);
        else batch->update(packed);
        ++frame_metrics_.compact_actor_geometry_resources;
        frame_metrics_.compact_actor_geometry_bytes += static_cast<std::size_t>(batch->size_bytes());
        if (device_local_actor_geometry_)
            frame_metrics_.compact_actor_geometry_device_bytes += static_cast<std::size_t>(batch->size_bytes());
        for (auto& actor_template : road_actor_instance_templates_) {
            const auto& geometry = actor_template.geometry;
            if (!geometry || geometry->vertices.empty() || geometry->indices.empty() ||
                actor_template.packed_geometry) continue;
            actor_template.packed_geometry = batch;
            actor_template.vertex_count = static_cast<std::uint32_t>(geometry->vertices.size());
            actor_template.index_count = static_cast<std::uint32_t>(geometry->indices.size());
            frame_metrics_.compact_actor_index_source_bytes += geometry->indices.size() * sizeof(std::uint32_t);
            frame_metrics_.compact_actor_index_stored_bytes += geometry->indices.size() * actor_template.index_stride;
        }
    }
    frame_metrics_.actor_template_upload_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - actor_template_upload_started).count();
    if (ui_buffer_revisions_[0] != ui_revision_) {
        resource_category_ = ResourceCategory::Ui;
        auto& vertices = ui_vertex_buffers_[0];
        auto& indices = ui_index_buffers_[0];
        if (pending_ui_.vertices.empty() || pending_ui_.indices.empty()) {
            retire_default_buffer(vertices);
            retire_default_buffer(indices);
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_ui_.vertices.data()),
                pending_ui_.vertices.size() * sizeof(ui::UiRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_ui_.indices.data()),
                pending_ui_.indices.size() * sizeof(std::uint32_t));
            update_geometry_buffer(vertices, vertex_bytes);
            update_geometry_buffer(indices, index_bytes);
        }
        ui_buffer_revisions_[0] = ui_revision_;
        resource_category_ = ResourceCategory::Other;
    }
    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset command allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), pipeline_state_.Get()), "Reset command list");
    if (texture_pool_runtime_) {
        const auto material_requests_started=std::chrono::steady_clock::now();
        if (preview_texture_request_revision_ != preview_revision_) {
            preview_texture_requests_ = requested_texture_ids(pending_preview_);
            preview_texture_request_revision_ = preview_revision_;
            material_requests_dirty_ = true;
        }
        if (props_texture_request_revision_ != props_revision_) {
            props_texture_requests_ = requested_texture_ids(pending_props_);
            props_texture_request_revision_ = props_revision_;
            material_requests_dirty_ = true;
        }
        if (material_requests_dirty_) {
            material_requests_ = authored_texture_requests_;
            const auto append = [&](const auto& ids) {
                material_requests_.insert(material_requests_.end(), ids.begin(), ids.end());
            };
            append(preview_texture_requests_);
            append(props_texture_requests_);
            append(rail_texture_requests_);
            append(train_texture_requests_);
            append(regional_transport_static_.texture_ids);
            append(regional_transport_vehicles_.texture_ids);
            if (authored_building_tiles_visible_) for (const auto& [key, tile] : authored_building_tiles_) {
                (void)key;
                if (tile.published) append(tile.texture_ids);
                if (tile.staging) append(tile.next_texture_ids);
            }
            for (const auto& [key, tile] : building_details_) if (tile.active) {
                (void)key;
                append(tile.texture_ids);
                append(tile.next_texture_ids);
            }
        }
        const auto old_evictions = texture_pool_runtime_->metrics().evictions;
        const auto material_stage_started=std::chrono::steady_clock::now();
        frame_metrics_.material_requests_cpu_ms=std::chrono::duration<double,std::milli>(
            material_stage_started-material_requests_started).count();
        texture_pool_runtime_->stage(device_.Get(), command_list_.Get(), frame_index_,
            material_requests_, material_requests_dirty_);
        material_requests_dirty_ = false;
        const auto& materials = texture_pool_runtime_->metrics();
        if (materials.upload_bytes || old_evictions != materials.evictions) ++texture_pool_generation_;
        const auto material_descriptors_started=std::chrono::steady_clock::now();
        frame_metrics_.material_stage_cpu_ms=std::chrono::duration<double,std::milli>(
            material_descriptors_started-material_stage_started).count();
        // The staging heaps are CPU-only. Copy this frame's table SRV into the
        // shader-visible frame heap, updating array views only on replacement.
        const auto pool_generation = texture_pool_runtime_->pool_resource_generation();
        const bool pool_views_changed = texture_pool_descriptor_generation_ != pool_generation;
        const auto atlas = texture_pool_runtime_->reference(121U);
        const auto atlas_key = atlas.resident ? (std::uint64_t(atlas.pool) << 32U) | atlas.slice : 0U;
        for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
            texture_pool_runtime_->write_descriptors(device_.Get(), heap, 8U, frame_index_, pool_views_changed);
            if ((pool_views_changed || prop_atlas_reference_key_ != atlas_key) &&
                !texture_pool_runtime_->write_legacy_alias(device_.Get(), heap, 5U, 121U))
                write_prop_atlas_fallback(heap);
        }
        texture_pool_descriptor_generation_ = pool_generation;
        prop_atlas_reference_key_ = atlas_key;
        frame_metrics_.material_descriptors_cpu_ms=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-material_descriptors_started).count();
        frame_metrics_.material_pool_bytes = materials.allocated_bytes;
        frame_metrics_.material_pool_retired_bytes = materials.retired_bytes;
        frame_metrics_.material_pool_staging_bytes = materials.staging_bytes;
        frame_metrics_.material_pool_upload_bytes = materials.upload_bytes;
        frame_metrics_.material_pool_budget_bytes = materials.budget_bytes;
        frame_metrics_.material_pool_evictions = materials.evictions;
        frame_metrics_.material_pool_fallbacks = materials.fallback_count;
        frame_metrics_.material_pool_resident = materials.resident;
        frame_metrics_.material_pool_requested = materials.requested;
        frame_metrics_.material_pool_pending = materials.pending;
        frame_metrics_.material_pool_failed = materials.failed;
    }
    frame_descriptor_offsets_.clear();
    frame_static_shadow_descriptor_offsets_.clear();
    frame_static_shadow_source_=false;
    frame_descriptor_cursor_ = 0;
    if (!frame_descriptor_heaps_[frame_index_]) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = 4096;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        throw_if_failed(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&frame_descriptor_heaps_[frame_index_])), "Create frame descriptor arena");
    }
    ID3D12DescriptorHeap* frame_heaps[]{frame_descriptor_heaps_[frame_index_].Get()};
    command_list_->SetDescriptorHeaps(1, frame_heaps);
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
    const auto solar_lighting = evaluate_solar_lighting(time_of_day_hours_, visual_season(), visual_tuning_.get(VisualTuningId::SunAzimuthOffset),
        visual_tuning_.get(VisualTuningId::EveningSunStrength));
    const float clear_color[] = {mv_override_clear_ ? mv_clear_color_[0] : solar_lighting.sky_color[0],
        mv_override_clear_ ? mv_clear_color_[1] : solar_lighting.sky_color[1],
        mv_override_clear_ ? mv_clear_color_[2] : solar_lighting.sky_color[2], 0.0F};
    const auto dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
    command_list_->ClearRenderTargetView(scene_rtv, clear_color, 0U, nullptr);
    command_list_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0F, 0, 0, nullptr);
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(scene_extent_.width), static_cast<float>(scene_extent_.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(scene_extent_.width), static_cast<LONG>(scene_extent_.height)};
    command_list_->RSSetViewports(1, &viewport);
    command_list_->RSSetScissorRects(1, &scissor);
    command_list_->SetGraphicsRootSignature(root_signature_.Get());
    command_list_->SetGraphicsRootShaderResourceView(5U,information_region_buffer_ ?
        information_region_buffer_->native_resource()->GetGPUVirtualAddress() : 0U);
    const auto bind_information=[&](std::uint32_t mode) {
        // Closing a view must suppress its retained palette immediately, even
        // if a deferred preview refresh has not retired the colour buffer yet.
        const std::array<std::uint32_t,3> values{
            information_region_valid_ && information_view_strength_ > 0.001F ? 1U : 0U,mode,
            std::bit_cast<std::uint32_t>(information_view_opacity_)};
        command_list_->SetGraphicsRoot32BitConstants(6U,3U,values.data(),0U);
    };
    bind_information(0U); // Shadow passes never read display-only colour data.
    const float aspect = static_cast<float>(scene_extent_.width) / static_cast<float>(scene_extent_.height);
    // User decoration is an independent batch: placing one bench must never
    // rebuild or upload the entire authored 100K city.
    if (props_buffer_revisions_[0] != props_revision_) {
        props_pass_bins_ = {};
        props_colour_ranges_.clear();
        if (!pending_props_.indices.empty()) {
            const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, auto bytes) { update_geometry_buffer(buffer, bytes); };
            upload(props_vertex_buffers_[0], std::as_bytes(std::span(pending_props_.vertices)));
            pending_props_.structural_values.resize(pending_props_.vertices.size(), 254U);
            props_colour_ranges_ = contiguous_mesh_visibility_ranges(pending_props_,64U,false);
            props_pass_bins_ = build_overlay_pass_bins(pending_props_,pending_props_.structural_values,props_colour_ranges_);
            const auto indices = props_pass_bins_.upload_indices.empty() ?
                std::span<const std::uint32_t>(pending_props_.indices) :
                std::span<const std::uint32_t>(props_pass_bins_.upload_indices);
            upload(props_index_buffers_[0], std::as_bytes(indices));
            std::vector<std::uint32_t>{}.swap(props_pass_bins_.upload_indices);
            upload(props_traffic_buffers_[0], std::as_bytes(std::span(pending_props_.structural_values)));
        }
        props_buffer_revisions_[0] = props_revision_;
    }
    // Fixed regional infrastructure and moving vehicles are separately
    // revisioned, so neither updates the rail mesh or the other batch.
    for (auto* batch : {&regional_transport_static_, &regional_transport_vehicles_}) {
        if (batch->uploaded_revision == batch->revision) continue;
        if (!batch->pending.indices.empty()) {
            update_geometry_buffer(batch->vertices, std::as_bytes(std::span(batch->pending.vertices)));
            update_geometry_buffer(batch->indices, std::as_bytes(std::span(batch->pending.indices)));
            // Regional meshes carry authored vertex colours, not road
            // congestion values. Preserve recognized actor tags while mapping
            // ordinary geometry to the same 254 sentinel as other assets.
            const auto traffic_values=authored_surface_tags(batch->pending);
            update_geometry_buffer(batch->traffic, std::as_bytes(std::span(traffic_values)));
        }
        batch->uploaded_revision = batch->revision;
    }
    if (debris_buffer_revisions_[0] != debris_revision_) {
        debris_pass_bins_ = {};
        debris_colour_ranges_.clear();
        if (!pending_debris_.indices.empty()) {
            const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, auto bytes) { update_geometry_buffer(buffer, bytes); };
            upload(debris_vertex_buffers_[0], std::as_bytes(std::span(pending_debris_.vertices)));
            pending_debris_.structural_values.resize(pending_debris_.vertices.size(), 254U);
            debris_colour_ranges_ = contiguous_mesh_visibility_ranges(pending_debris_,64U,false);
            debris_pass_bins_ = build_overlay_pass_bins(pending_debris_,pending_debris_.structural_values,debris_colour_ranges_);
            const auto indices = debris_pass_bins_.upload_indices.empty() ?
                std::span<const std::uint32_t>(pending_debris_.indices) :
                std::span<const std::uint32_t>(debris_pass_bins_.upload_indices);
            upload(debris_index_buffers_[0], std::as_bytes(indices));
            std::vector<std::uint32_t>{}.swap(debris_pass_bins_.upload_indices);
            upload(debris_traffic_buffers_[0], std::as_bytes(std::span(pending_debris_.structural_values)));
        }
        debris_buffer_revisions_[0] = debris_revision_;
    }
    flush_default_uploads();
    const auto bind_authored_tile = [&](const auto& tile,ID3D12PipelineState* ordinary, bool glass = false) {
        command_list_->SetPipelineState(tile.shared_shapes ? tile_shared_shape_pipelines_.at(ordinary).Get() :
            tile.dictionary ? tile_dictionary_pipelines_.at(ordinary).Get() : ordinary);
        if(tile.dictionary)command_list_->SetGraphicsRootShaderResourceView(9U,
            tile.buffers[0]->native_resource()->GetGPUVirtualAddress()+tile.offsets[3]);
        D3D12_VERTEX_BUFFER_VIEW views[]{
            tile.buffers[0]->vertex_buffer_view(tile.dictionary ? sizeof(TileDictionaryVertex) : sizeof(RoadRenderVertex)),
            tile.buffers[0]->vertex_buffer_view(sizeof(std::uint8_t))};
        views[0].BufferLocation+=tile.offsets[0];views[0].SizeInBytes=static_cast<UINT>(tile.used_sizes[0]);
        views[1].BufferLocation+=tile.offsets[2];views[1].SizeInBytes=static_cast<UINT>(tile.used_sizes[2]);
        auto indices=tile.buffers[0]->index_buffer_view();
        const auto index_stream = glass ? 4U : 1U;
        indices.BufferLocation+=tile.offsets[index_stream];indices.SizeInBytes=static_cast<UINT>(tile.used_sizes[index_stream]);
        indices.Format=tile.narrow_indices ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
        if (!tile.shared_shapes) command_list_->IASetVertexBuffers(0U,tile.dictionary ? 1U : 2U,views);
        command_list_->IASetIndexBuffer(&indices);
    };
    const auto building_budget=gpu_budget_status();
    const bool building_light_shader=building_light_shader_override_>=0 ? building_light_shader_override_==1 :
        building_budget.tier>=2U || building_budget.material_scale<.5F;
    const auto building_colour_pipeline=[&](std::size_t slot) -> ID3D12PipelineState* {
        if(building_light_shader)return authored_light_pipeline_states_[slot].Get();
        const std::array<ID3D12PipelineState*,4> full{
            authored_opaque_pipeline_state_.Get(),authored_opaque_culled_pipeline_state_.Get(),
            aerial_authored_pipeline_state_.Get(),aerial_authored_culled_pipeline_state_.Get()};
        return full[slot];
    };
    const auto facade_feature_pixels=visual_detail_feature_pixels(.35,scene_extent_.height,
        camera_.distance,camera_.vertical_fov,camera_.world_height,camera_.projection==CameraProjection::Perspective);
    const bool use_overview_materials=!cinematic_ &&
        visual_tuning_.get(VisualTuningId::RenderPurpose)<3.F &&
        facade_feature_pixels>0.F &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && disaster_shake_[3]<=0.F;
    const bool aerial_materials=use_overview_materials && building_budget.material_scale<.5F &&
        facade_feature_pixels<=.71F;
    const bool distant_vehicle_detail = facade_feature_pixels > 0.F && facade_feature_pixels <= 1.F &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && disaster_shake_[3]<=0.F;
    const bool aerial_vehicle_coverage=aerial_vehicle_coverage_enabled() &&
        (use_overview_materials || distant_vehicle_detail) &&
        visual_tuning_.get(VisualTuningId::RenderPurpose)!=3.F && !presentation_photo_ &&
        photo_effects_[1]<=0.F && !deterministic_capture_ &&
        camera_.world_height > road_activity_individual_fade_start_height;
    const bool max_aerial_building_materials = visual_tuning_.get(VisualTuningId::RenderPurpose)==5.F &&
        !presentation_photo_ && !deterministic_capture_ && photo_effects_[1]<=0.F &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && disaster_shake_[3]<=0.F &&
        facade_feature_pixels>0.F && facade_feature_pixels<=.65F;
    const bool aerial_building_materials=building_light_shader_override_!=0 &&
        ((use_overview_materials && facade_feature_pixels<=(building_light_shader ? 3.4F : 1.0F)) ||
            max_aerial_building_materials);
    const bool overview_road_materials=use_overview_materials && !presentation_photo_ &&
        photo_effects_[1]<=0.F &&
        (building_budget.material_scale<=.5F || building_budget.tier>=2U) &&
        facade_feature_pixels<=3.4F;
    const auto draw_authored_tiles = [&](const auto& constants, bool shadows, const auto& colour_constants,
        bool depth_prepass = false) {
        if (!authored_building_tiles_visible_) return;
        // Double-sided cards and deliberately reversed faces remain intact at
        // full material quality. The lowest GPU tier can discard backfaces in
        // solid authored tiles, avoiding invisible fragment shading on UMA GPUs.
        const std::size_t slot=aerial_building_materials ? (authored_culling_ ? 3U : 2U) :
            (building_budget.material_scale<.5F ? 1U : 0U);
        auto* ordinary=shadows ? road_shadow_pipeline_state_.Get() : building_colour_pipeline(slot);
        if(depth_prepass) {
            ordinary=authored_prepass_pipeline_states_[slot].Get();
        }
        const MeshVisibilityFrustum frustum(constants, !shadows);
        const MeshVisibilityFrustum range_frustum(shadows ? constants : colour_constants,!shadows);
        for (const auto& [key, tile] : authored_building_tiles_) {
            if (!tile.published || !tile.count ||
                (authored_culling_ && disaster_shake_[3]<=0.F && !frustum.visible(tile.bounds))) continue;
            bool bound=false;
            draw_selected_ranges(tile.colour_ranges,[&](const auto& range) {
                return (!authored_culling_ || disaster_shake_[3]>0.F || range_frustum.visible(range)) &&
                    (disaster_shake_[3]>0.F || !optional_range_faded(range,shadows ? constants[16] : camera_.center_x,
                        shadows ? constants[17] : camera_.center_y,
                        visual_tuning_.get(VisualTuningId::SmallPropFadeDistance)));
            },
                [&](std::uint32_t first,std::uint32_t count) {
                    if(!bound) { bind_authored_tile(tile,ordinary); bound=true; }
                    counted_draw_indexed(shadows ? DrawPass::ShadowStatic :
                        depth_prepass ? DrawPass::Other : DrawPass::BuildingTiles, count,1U,first,0,0U);
                    ++frame_metrics_.draw_calls;
                    frame_metrics_.triangles += count/3U;
                });
        }
        command_list_->SetPipelineState(ordinary);
    };
    const auto draw_overlay_ranges = [&](const auto& ranges, const OverlayPassBins& bins,
        std::optional<OverlayPass> pass, const auto& accept) {
        const auto submit = [&](std::uint32_t start, std::uint32_t size) {
            counted_draw_indexed(pass ? DrawPass::Details : DrawPass::ShadowStatic, size,1U,start,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += size/3U;
        };
        if (pass && !overlay_pass_range_bypass_ && bins.usable && bins.ranges.size() == ranges.size()) {
            draw_overlay_pass_bins(bins,ranges,*pass,accept,submit);
        } else {
            draw_selected_ranges(ranges,accept,submit);
        }
    };
    // The actual shader fade uses the GPU budget's detail scale as well as the
    // player setting. Bounds include the stable bicycle anchor where required.
    const auto optional_fade_scale = visual_tuning_.get(VisualTuningId::SmallPropFadeDistance) *
        building_budget.detail_scale;
    const auto colour_cull_constants = camera_root_constants(camera_,static_cast<double>(aspect));
    const auto optional_colour_visible = [&](const auto& range, const auto& constants) {
        if (disaster_shake_[3]>0.F) return true;
        if (optional_range_faded(range,camera_.center_x,camera_.center_y,optional_fade_scale)) return false;
        // At this point the existing smooth fade leaves at most about 10%
        // dither coverage; dropping a subpixel cluster avoids visible popping.
        // Use output pixels even when the scene is upscaled, retain cinematic
        // quality, and keep shadow selection independent of this cutoff.
        return cinematic_ || !optional_range_nearly_faded(range,camera_.center_x,camera_.center_y,optional_fade_scale) ||
            !subpixel_optional_range(range,constants,extent_.width,extent_.height,.75F);
    };
    const auto draw_building_details = [&](const auto& constants,bool shadows = false,
        UINT shadow_resolution = 2048U,std::optional<OverlayPass> pass = std::nullopt) {
        // Mid has its own flattened optional-detail tile. Keep the previous
        // complete Near/Mid tile visible while the new band uploads beside it;
        // stage_building_detail swaps only after all three buffers are ready.
        if (stable_visual_detail_band_ > VisualDetailBand::Mid) return;
        const MeshVisibilityFrustum frustum(constants,!shadows);
        for (const auto& [key,tile] : building_details_) {
            if (!tile.active || !tile.ready || !tile.count ||
                !building_detail_publication_.accepts(tile.city_epoch) ||
                (authored_culling_ && disaster_shake_[3]<=0.F && !frustum.visible(tile.bounds))) continue;
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                tile.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                tile.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = tile.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0U,2U,views);
            command_list_->IASetIndexBuffer(&indices);
            draw_overlay_ranges(tile.colour_ranges,tile.overlay_pass_bins,shadows ? std::nullopt : pass,
                [&](const auto& range) {
                return (!authored_culling_ || disaster_shake_[3]>0.F || frustum.visible(range)) &&
                    (shadows ? (disaster_shake_[3]>0.F || !optional_range_faded(range,constants[16],constants[17],
                        optional_fade_scale)) : optional_colour_visible(range,constants)) &&
                    (!shadows || cinematic_ || disaster_shake_[3]>0.F || !subpixel_shadow_range(range,constants,shadow_resolution,
                        visual_tuning_.get(VisualTuningId::ShadowDetailPixels)));
            });
        }
    };
    const auto bind_detail_textures = [&] {
        if (!building_texture_heap_) return;

        command_list_->SetGraphicsRootDescriptorTable(1U,
            descriptor_table_start(building_texture_heap_.Get()));
        command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
    };
    const auto bind_road_textures = [&] {
        if (!road_texture_heap_) return;

        command_list_->SetGraphicsRootDescriptorTable(1U,
            descriptor_table_start(road_texture_heap_.Get()));
        command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
    };
    const auto draw_placed_props = [&](std::optional<OverlayPass> pass = std::nullopt) {
        if (pending_props_.indices.empty() || !props_vertex_buffers_[0]) return;
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            props_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            props_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = props_index_buffers_[0]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, views);
        command_list_->IASetIndexBuffer(&indices);
        if (pass) draw_overlay_ranges(props_colour_ranges_,props_pass_bins_,pass,
            [&](const auto& range) { return optional_colour_visible(range,colour_cull_constants); });
        else {
            counted_draw_indexed(DrawPass::ShadowStatic,static_cast<UINT>(pending_props_.indices.size()),1U,0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += pending_props_.indices.size()/3U;
        }
    };
    const auto draw_regional_transport = [&](const auto& batch, DrawPass pass) {
        if (batch.pending.indices.empty() || !batch.vertices || !batch.indices || !batch.traffic) return;
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            batch.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            batch.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices=batch.indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U,2U,views);
        command_list_->IASetIndexBuffer(&indices);
        counted_draw_indexed(pass,static_cast<UINT>(batch.pending.indices.size()),1U,0U,0,0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles+=batch.pending.indices.size()/3U;
    };
    const auto draw_building_debris = [&](std::optional<OverlayPass> pass = std::nullopt) {
        if (pending_debris_.indices.empty() || !debris_vertex_buffers_[0]) return;
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            debris_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            debris_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = debris_index_buffers_[0]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, views);
        command_list_->IASetIndexBuffer(&indices);
        if (pass) draw_overlay_ranges(debris_colour_ranges_,debris_pass_bins_,pass,
            [&](const auto& range) { return optional_colour_visible(range,colour_cull_constants); });
        else {
            counted_draw_indexed(DrawPass::ShadowStatic,static_cast<UINT>(pending_debris_.indices.size()),1U,0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += pending_debris_.indices.size()/3U;
        }
    };
    auto camera_constants = camera_root_constants(camera_, static_cast<double>(aspect));
    // Cull detailed meshes with their original bounded distance; only the
    // terrain backdrop needs the long, zoom-independent projection horizon.
    auto detail_camera_constants = camera_root_constants(camera_, static_cast<double>(aspect), true);
    if (capture_jitter_) {
        // Timed accumulation capture: explicit sub-pixel offset at any quality.
        const auto jitter_x = (*capture_jitter_)[0] * 2.0F / static_cast<float>(scene_extent_.width);
        const auto jitter_y = (*capture_jitter_)[1] * 2.0F / static_cast<float>(scene_extent_.height);
        for (std::size_t component = 0U; component < 4U; ++component) {
            camera_constants[component] += jitter_x * camera_constants[12U + component];
            camera_constants[4U + component] += jitter_y * camera_constants[12U + component];
        }
        if ((capture_lens_[0] != 0.0F || capture_lens_[1] != 0.0F) &&
            camera_.projection == CameraProjection::Perspective) {
            // Thin lens: move the eye by (lx, ly) in the camera right/up plane and shear the
            // projection so the focus plane stays fixed; nearer and farther points blur.
            const float focus = capture_focus_distance_ > 0.0F ? capture_focus_distance_ :
                static_cast<float>(std::max(1.0, camera_.distance));
            const auto row_scale = [&](std::size_t row) {
                const float x = camera_constants[row * 4U], y = camera_constants[row * 4U + 1U],
                    z = camera_constants[row * 4U + 2U];
                return std::sqrt(x * x + y * y + z * z);
            };
            const float scale_x = row_scale(0U), scale_y = row_scale(1U);
            if (scale_x > 0.0F && scale_y > 0.0F) {
                std::array<float, 3U> eye_offset{};
                for (std::size_t axis = 0U; axis < 3U; ++axis)
                    eye_offset[axis] = capture_lens_[0] * camera_constants[axis] / scale_x +
                        capture_lens_[1] * camera_constants[4U + axis] / scale_y;
                for (std::size_t row = 0U; row < 2U; ++row) {
                    float translation = 0.0F;
                    for (std::size_t axis = 0U; axis < 3U; ++axis)
                        translation += camera_constants[row * 4U + axis] * eye_offset[axis];
                    camera_constants[row * 4U + 3U] -= translation;
                }
                for (std::size_t component = 0U; component < 4U; ++component) {
                    camera_constants[component] += capture_lens_[0] * scale_x / focus * camera_constants[12U + component];
                    camera_constants[4U + component] += capture_lens_[1] * scale_y / focus * camera_constants[12U + component];
                }
            }
        }
    } else if (visual_quality_ == 2U) {
        const auto jitter_phase = temporal_jitter_policy::select(temporal_jitter_state_,
            camera_, scene_extent_.width, scene_extent_.height, capture_path && deterministic_capture_);
        const auto jitter = temporal_jitter(jitter_phase);
        const auto jitter_x = jitter[0] * 2.0F / static_cast<float>(scene_extent_.width);
        const auto jitter_y = jitter[1] * 2.0F / static_cast<float>(scene_extent_.height);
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
            static_cast<float>(scene_extent_.width);
        const float offset_y = pixels * std::sin(disaster_shake_[4] * 4.1F + 1.3F) * 2.0F /
            static_cast<float>(scene_extent_.height);
        for (auto* constants : {&camera_constants, &detail_camera_constants}) {
            for (std::size_t component = 0; component < 4U; ++component) {
                (*constants)[component] += offset_x * (*constants)[12U + component];
                (*constants)[4U + component] += offset_y * (*constants)[12U + component];
            }
        }
    }
    camera_constants[19] = terrain_water_level_;
    command_list_->SetGraphicsRoot32BitConstants(0, 20, camera_constants.data(), 0);
    const auto building_intent = compute_building_detail_draw_intent(camera_, extent_.width, extent_.height);
    stable_metro_band_ = building_intent.metro_band;
    stable_visual_detail_band_ = building_intent.visual_band;
    const auto zoom_band = stable_metro_band_;
    // A 35 cm feature is representative of facade trim and actor silhouette
    // detail. Project it at the focus depth so quality decisions track actual
    // viewport resolution without changing the six map coverage bands.
    const auto effective_tuning = effective_visual_tuning();
    const auto gpu_budget = gpu_budget_status();
    const float environment_post_budget = std::min(gpu_budget.post_scale,
        environment_post_scale(visual_quality_, cinematic_));
    const auto& ground_footprint = building_intent.footprint;
    const bool overview_covers_view = building_intent.overview_covers_view;
    const bool draw_overview = metro_draw_overview(zoom_band);
    const bool no_landscape_overview = debug_no_landscape_overview();
    const bool landscape_ready = !no_landscape_overview && metro_overview_.terrain_vertices &&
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
    const bool adaptive_ground_ready = !no_landscape_overview && metro_bounds_valid(metro_ground_fallback_.detail_ready_bounds) &&
        metro_ground_fallback_.terrain_vertices && metro_ground_fallback_.terrain_indices &&
        metro_ground_fallback_.terrain_visual;
    const bool draw_local_roads = metro_draw_local_roads(zoom_band) || !overview_covers_view;
    const bool draw_buildings = building_intent.draw_buildings;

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
        static_cast<float>(shadow_solar_hour), visual_season(), visual_tuning_.get(VisualTuningId::SunAzimuthOffset),
        visual_tuning_.get(VisualTuningId::EveningSunStrength));
    const float shadow_sun_y = shadow_solar_lighting.direction[1];
    // Separate dawn/dusk thresholds prevent a floating-point value near the
    // horizon from enabling and disabling the complete shadow pass on
    // adjacent frames. The sun still fades continuously through lighting.
    const float shadow_daylight_threshold = shadow_sun_active_ ? .08F : .16F;
    shadow_sun_active_ = solar_lighting.casts_shadows &&
        solar_lighting.daylight >= shadow_daylight_threshold;
    const double shadow_maximum_height = (visual_quality_ == 0U ? 2400.0 : 12000.0) *
        visual_tuning_.get(VisualTuningId::ShadowDistance);
    const bool shadow_enabled = shadow_map_.Get() != nullptr && shadow_sun_active_ &&
        camera_.world_height <= shadow_maximum_height && (draw_local_roads || draw_buildings);
    const bool validated_coarse_shadow=stable_shadow_snap_enabled() && coarse_shadow_snap_allowed(shadow_map_size_,shadow_cascade_resolution(1U),cinematic_,diagnostic_shadow_snap_step());
    const UINT shadow_snap_resolution=shadow_cache_snap_resolution(camera_,scene_extent_.height,
        shadow_map_size_,gpu_budget.material_scale<.5F&&!cinematic_,
        validated_coarse_shadow);
    const auto cascade_cameras = sun_shadow_cameras(camera_, shadow_solar_lighting.direction,
        shadow_snap_resolution, visual_tuning_.get(VisualTuningId::ShadowCascadeSpread),
        validated_coarse_shadow,(!cinematic_ && !presentation_photo_ && !deterministic_capture_)?(presentation_moving_?2U:1U):1U,
        active_shadow_cascades(), visual_tuning_.get(VisualTuningId::ShadowDistance), visual_tuning_.get(VisualTuningId::ShadowLength));
    const UINT active_cascades = active_shadow_cascades();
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
                    // opaqueOverlayDepthPS discards ordinary guard-faded
                    // actors. Reject those packets before all shadow VS work.
                    // Authored pedestrians use a separate coverage dither.
                    if(pass>0U&&template_key<road_actor_authored_pedestrian_base&&
                        actor_template.maximum_source_alpha*instance.tint[3]<.999F)continue;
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
    std::array<float, 140U> light_constants{};
    static_assert(sizeof(light_constants) <= 768U, "Scene light CBV capacity exceeded");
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
    light_constants[78] = vegetation_lod_scale_for_camera(camera_, scene_extent_.height,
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
    light_constants[116] = visual_tuning_.get(VisualTuningId::IndirectLight);
    light_constants[117] = visual_tuning_.get(VisualTuningId::ShadowSoftness);
    light_constants[118] = visual_tuning_.get(VisualTuningId::GlassReflection);
    light_constants[119] = visual_tuning_.get(VisualTuningId::GlassTransmission);
    light_constants[120] = visual_tuning_.get(VisualTuningId::MaterialMicroDetail) * gpu_budget.material_scale;
    light_constants[121] = visual_tuning_.get(VisualTuningId::SpecularAntiAliasing) * gpu_budget.material_scale;
    light_constants[122] = visual_tuning_.get(VisualTuningId::SoftShadowFilter);
    // Exact small integer flags in the previously reserved materialResponse.w.
    static const unsigned building_glass_reflection = [] {
        std::array<wchar_t, 3> value{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_GLASS_REFLECTION", value.data(),
            static_cast<DWORD>(value.size()));
        const unsigned mode = length == 1U && value[0] >= L'0' && value[0] <= L'2' ?
            static_cast<unsigned>(value[0] - L'0') : 2U;
        core::log_format(core::LogLevel::Info,
            "Building glass reflection mode: {} (0 legacy, 1 current, 2 strong; default 2)", mode);
        return mode;
    }();
    static const bool facade_contrast = [] {
        std::array<wchar_t, 3> value{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_FACADE_CONTRAST", value.data(),
            static_cast<DWORD>(value.size()));
        const bool enabled = !(length == 1U && value[0] == L'0');
        core::log_format(core::LogLevel::Info,
            "Building facade contrast: {} (METROPLEX_FACADE_CONTRAST=0 restores legacy fill)",
            enabled ? "ON" : "legacy");
        return enabled;
    }();
    static const unsigned facade_weathering = [] {
        std::array<wchar_t, 3> value{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_FACADE_WEATHERING", value.data(),
            static_cast<DWORD>(value.size()));
        const unsigned mode = length == 1U && value[0] >= L'0' && value[0] <= L'2' ?
            static_cast<unsigned>(value[0] - L'0') : 1U;
        core::log_format(core::LogLevel::Info, "Facade weathering mode: {} (0 off, 1 default, 2 strong)", mode);
        return mode;
    }();
    static const unsigned night_windows = [] {
        std::array<wchar_t, 3> value{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_NIGHT_WINDOWS", value.data(), static_cast<DWORD>(value.size()));
        const unsigned mode = length == 1U && value[0] >= L'0' && value[0] <= L'2' ? static_cast<unsigned>(value[0] - L'0') : 2U;
        core::log_format(core::LogLevel::Info, "Night windows: {} (0 legacy, 1 simplified, 2 detailed)", mode);
        return mode;
    }();
    static const bool aviation_lights = [] {
        std::array<wchar_t, 3> value{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_AVIATION_LIGHTS", value.data(), static_cast<DWORD>(value.size()));
        const bool enabled = !(length == 1U && value[0] == L'0');
        core::log_format(core::LogLevel::Info, "Aviation lights: {}", enabled ? "ON" : "OFF");
        return enabled;
    }();
    light_constants[123] = (facade_contrast ? 0.0F : 16.0F) +
        (night_windows == 0U ? 256.0F : night_windows == 1U ? 512.0F : 0.0F) +
        (aviation_lights ? 0.0F : 1024.0F) +
        (facade_weathering == 0U ? 64.0F : facade_weathering == 2U ? 128.0F : 0.0F) +
        (building_glass_reflection == 0U ? 8.0F : 0.0F) +
        (building_glass_reflection == 2U ? 32.0F : 0.0F) +
        2.0F * visual_tuning_.get(VisualTuningId::GlassSceneReflection) +
        4.0F * visual_tuning_.get(VisualTuningId::GlassPhysicalTransmission) +
        .25F * visual_tuning_.get(VisualTuningId::InteriorSkyOcclusion);
    light_constants[124] = cinematic_ ? 1.F : effective_tuning.get(VisualTuningId::ShadowFarResolution);
    light_constants[125] = cinematic_ ? 0.F : effective_tuning.get(VisualTuningId::DistantShadowFilter);
    light_constants[126] = cinematic_ ? 1.F : effective_tuning.get(VisualTuningId::TerrainDetailBudget);
    light_constants[127] = static_cast<float>(extent_.height); // display pixels, not dynamic render extent
    const bool cached_water_sky=experimental_cloud_volume_lut_ && cloud_volume_lut_target_ &&
        cloud_volume_lut_pipeline_ && tone_map_cloud_pipeline_ && tone_map_normal_cloud_pipeline_ &&
        tone_map_ground_air_cloud_pipeline_ && photo_prepare_cloud_pipeline_ && visual_quality_!=0U &&
        camera_.projection==CameraProjection::Perspective && !underground_view_ &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && information_view_strength_<.001F &&
        photo_effects_[0]>=0.0F;
    light_constants[111]=cached_water_sky?1.0F:0.0F; // formerly reserved disasterExplosion.w
    {
        // Presentation-only seasonal turf; cinematic/photo keeps neutral ground.
        const auto turf = cinematic_ ? SeasonalEnvironment{} : visual_season();
        light_constants[128] = cinematic_ ? 0.F : turf.dormancy;
        light_constants[129] = cinematic_ ? 0.F : turf.autumn;
        light_constants[130] = cinematic_ ? 0.F : turf.humidity;
        light_constants[131] = visual_tuning_.get(VisualTuningId::VegetationBillboardShade);
    }
    // Accumulation capture: cos/sin of the per-sample shadow tap rotation (1, 0 = unchanged).
    light_constants[132] = capture_rotation_[0];
    light_constants[133] = capture_rotation_[1];
    // captureSample.z: building weathering strength (multiplied by the GPU-budgeted decal strength in the shader).
    light_constants[134] = visual_tuning_.get(VisualTuningId::BuildingWeather);
    // captureSample.w: calendar year phase for rice paddies. Fields are scene
    // content, not a colour grade, so they follow the date in every preset.
    light_constants[135] = quantized_year_phase(environment_year_phase_);
    light_constants[136] = snow_cover_;
    light_constants[137] = weather_ == WeatherState::Snow ? 1.0F : 0.0F;
    light_constants[138] = visual_season().dormancy;
    light_constants[139] = terrain_fixture_ == terrain::TerrainFixture::JapanFull ? 1.0F : 0.0F;
    auto& light_buffer = light_constant_buffers_[frame_index_];
    if (!light_buffer) light_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{768U, true}, std::span<const std::byte>{});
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
    const auto detail_shadow_ready = [&](const auto& page) {
        if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U)
            return false;
        const auto& ready = metro_ground_fallback_.detail_ready_bounds;
        return no_landscape_overview || metro_ground_fallback_.detail_pages_unrestricted || !metro_bounds_valid(ready) ||
            (page.bounds.minimum_x >= ready.minimum_x && page.bounds.maximum_x <= ready.maximum_x &&
             page.bounds.minimum_y >= ready.minimum_y && page.bounds.maximum_y <= ready.maximum_y);
    };
    const bool coverage_enabled = adaptive_ground_ready && draw_detailed_terrain;
    const auto& ready_bounds = metro_ground_fallback_.detail_ready_bounds;
    const std::array<double, 4> coverage_ready_bounds{ready_bounds.minimum_x, ready_bounds.minimum_y,
        ready_bounds.maximum_x, ready_bounds.maximum_y};
    if (shadow_enabled && (terrain_shadow_coverage_publication_ != active_terrain_pages_revision_ ||
        terrain_shadow_coverage_enabled_ != coverage_enabled ||
        terrain_shadow_coverage_unrestricted_ != metro_ground_fallback_.detail_pages_unrestricted ||
        terrain_shadow_coverage_no_overview_ != no_landscape_overview ||
        terrain_shadow_coverage_ready_bounds_ != coverage_ready_bounds)) {
        std::vector<RoadRenderBounds> detail_shadow_bounds;
        if (coverage_enabled) {
            detail_shadow_bounds.reserve(terrain_pages_.size());
            for (const auto& [id, page] : terrain_pages_) {
                (void)id;
                if (detail_shadow_ready(page)) detail_shadow_bounds.push_back(page.bounds);
            }
        }
        terrain_shadow_coverage_ = build_terrain_shadow_coverage(detail_shadow_bounds);
        terrain_shadow_coverage_has_pages_ = !detail_shadow_bounds.empty();
        terrain_shadow_coverage_publication_ = active_terrain_pages_revision_;
        terrain_shadow_coverage_enabled_ = coverage_enabled;
        terrain_shadow_coverage_unrestricted_ = metro_ground_fallback_.detail_pages_unrestricted;
        terrain_shadow_coverage_no_overview_ = no_landscape_overview;
        terrain_shadow_coverage_ready_bounds_ = coverage_ready_bounds;
    }
    // Exact dependency snapshot: resource versions include in-place writes and
    // pool reuse; no hash collision or tolerated camera/light drift is involved.
    std::array<bool,shadow_cascade_count_> render_shadow_cascade{};
    std::array<bool,shadow_cascade_count_> partial_shadow_cascade{};
    std::array<D3D12_RECT,shadow_cascade_count_> partial_shadow_rects{};
    frame_metrics_.shadow_invalidation_reasons.fill(0U);
    if (shadow_enabled) {
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
        auto& shadow_key=shadow_key_scratch_[cascade];
        std::array<std::size_t,5> segment_ends{};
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
        shadow_key.push_back(landscape_foliage_revision_);
        shadow_key.push_back(visual_quality_);
        shadow_key.push_back(cinematic_);
        shadow_key.push_back(shadow_cascade_resolution(cascade));
        shadow_key.push_back(std::bit_cast<std::uint32_t>(visual_tuning_.get(VisualTuningId::ShadowDetailPixels)));
        shadow_key.push_back(exact_flat_terrain_ ? 1U : 0U);
        // Prop shadow fades use the effective budget-scaled shader value and
        // this cascade's snapped origin, already represented in the matrix key.
        shadow_key.push_back(std::bit_cast<std::uint32_t>(std::max(.5F,optional_fade_scale)));
        // Alpha-tested foliage depth depends on the resident texture arrays,
        // not only on its vertex and instance buffers.  Rebuilding either
        // array must invalidate cached static depth even when slice ids and
        // caster geometry happen to be unchanged.
        shadow_key.push_back(building_texture_slices_);
        shadow_key.push_back(texture_pool_generation_);
        shadow_key.push_back(building_texture_bytes_);
        shadow_key.push_back(reinterpret_cast<std::uintptr_t>(building_texture_array_.Get()));
        shadow_key.push_back(road_texture_slices_);
        shadow_key.push_back(road_texture_bytes_);
        shadow_key.push_back(reinterpret_cast<std::uintptr_t>(road_texture_array_.Get()));
        segment_ends[0]=shadow_key.size();
        for(float value:cascade_constants[cascade])
            shadow_key.push_back(std::bit_cast<std::uint32_t>(value));
        segment_ends[1]=shadow_key.size();
        const MeshVisibilityFrustum loose_caster_frustum(cascade_constants[cascade],false);
        shadow_key.push_back(disaster_shake_[3]>0.F || loose_caster_frustum.visible(props_bounds_) ? props_revision_ : 0U);
        shadow_key.push_back(disaster_shake_[3]>0.F || loose_caster_frustum.visible(debris_bounds_) ? debris_revision_ : 0U);
        shadow_key.push_back(draw_local_roads && (disaster_shake_[3]>0.F ||
            loose_caster_frustum.visible(regional_transport_static_.bounds)) ? regional_transport_static_.revision : 0U);
        shadow_key.push_back(std::bit_cast<std::uint32_t>(disaster_shake_[3]));
        if(disaster_shake_[3]>0.F)for(unsigned i=80;i<=85;++i)
            shadow_key.push_back(std::bit_cast<std::uint32_t>(light_constants[i]));
        shadow_key.insert(shadow_key.end(), {draw_detailed_terrain,draw_local_roads,
            draw_buildings,authored_culling_});
        const auto cascade_visible=[&](const RoadRenderBounds& value) {
            return shadow_bounds_visible_for(value,cascade_cameras[cascade],
                cascade_cameras[cascade].world_height);
        };
        shadow_key.push_back(adaptive_ground_ready);
        if (adaptive_ground_ready) {
            buffer(metro_ground_fallback_.terrain_vertices);
            buffer(metro_ground_fallback_.terrain_indices);
            shadow_key.push_back(metro_ground_fallback_.content_hash);
            shadow_key.push_back(metro_ground_fallback_.detail_pages_unrestricted);
            bounds(metro_ground_fallback_.detail_ready_bounds);
        }
        // Track only pages in the light footprint. The fallback coverage grid
        // header is global: changes to its coordinate mapping or validity can
        // affect the shader even when the changed page is far away.
        const bool local_terrain = draw_detailed_terrain && !exact_flat_terrain_;
        auto& terrain_dependencies = terrain_shadow_dependencies_[cascade];
        const auto& terrain_camera = cascade_cameras[cascade];
        const std::array<double, 3> terrain_footprint{terrain_camera.center_x, terrain_camera.center_y,
            terrain_camera.world_height / std::max(.07F, shadow_sun_y)};
        if (terrain_dependencies.publication != active_terrain_pages_revision_ ||
            terrain_dependencies.enabled != local_terrain ||
            (local_terrain && terrain_dependencies.footprint != terrain_footprint)) {
            auto& pages = terrain_shadow_dependencies_scratch_;
            pages.clear();
            if (local_terrain) for (const auto& [id, page] : terrain_pages_) {
                (void)id;
                if (!page.vertices || !page.indices || !page.visual_values || !page.index_count ||
                    !cascade_visible(page.bounds)) continue;
                pages.push_back({page.vertices->revision(), page.indices->revision(),
                    page.visual_values->revision(), page.index_count,
                    std::bit_cast<std::uint64_t>(page.bounds.minimum_x),
                    std::bit_cast<std::uint64_t>(page.bounds.minimum_y),
                    std::bit_cast<std::uint64_t>(page.bounds.maximum_x),
                    std::bit_cast<std::uint64_t>(page.bounds.maximum_y)});
            }
            std::sort(pages.begin(), pages.end());
            if (pages != terrain_dependencies.pages) {
                pages.swap(terrain_dependencies.pages);
                ++terrain_dependencies.revision;
            }
            terrain_dependencies.publication = active_terrain_pages_revision_;
            terrain_dependencies.footprint = terrain_footprint;
            terrain_dependencies.enabled = local_terrain;
        }
        shadow_key.push_back(local_terrain ? terrain_dependencies.revision : 0U);
        if (local_terrain && adaptive_ground_ready) {
            shadow_key.push_back(terrain_shadow_coverage_has_pages_);
            for (std::size_t i = 0; i < terrain_shadow_coverage_header_words; ++i)
                shadow_key.push_back(terrain_shadow_coverage_[i]);
        }
        if (local_terrain) {
            // detail_shadow_ready also depends on the fallback's readiness
            // bounds even when the fallback itself is not drawable.
            shadow_key.push_back(no_landscape_overview);
            shadow_key.push_back(metro_ground_fallback_.detail_pages_unrestricted);
            bounds(metro_ground_fallback_.detail_ready_bounds);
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
        const bool include_roads = draw_local_roads && road_shadow_pipeline_state_;
        auto& road_dependencies = road_shadow_dependencies_[cascade];
        const auto& cascade_camera = cascade_cameras[cascade];
        const std::array<double, 3> road_footprint{cascade_camera.center_x, cascade_camera.center_y,
            cascade_camera.world_height / std::max(.07F, shadow_sun_y)};
        if (road_dependencies.publication != active_road_pages_revision_ ||
            road_dependencies.enabled != include_roads ||
            (include_roads && road_dependencies.footprint != road_footprint)) {
            auto& caster_pages = road_shadow_dependencies_scratch_;
            caster_pages.clear();
            if (include_roads) for (const auto& [id, page] : road_pages_) {
                const auto* vertices = page.packed ? packed_road_vertices_.get() : page.vertices.get();
                const auto* indices = page.packed ? packed_road_indices_.get() : page.indices.get();
                const auto* traffic = page.packed ? packed_road_traffic_.get() : page.traffic.get();
                if (!vertices || !indices || !traffic || !page.index_count || !cascade_visible(page.bounds)) continue;
                caster_pages.push_back({vertices->revision(), indices->revision(),
                    page.packed ? page.traffic_revision : traffic->revision(),
                    page.packed ? page.packed_vertex_offset : 0U,
                    page.packed ? page.packed_index_offset : 0U,
                    page.packed ? page.packed_traffic_offset : 0U, page.index_count});
            }
            std::sort(caster_pages.begin(), caster_pages.end());
            if (caster_pages != road_dependencies.pages) {
                caster_pages.swap(road_dependencies.pages);
                ++road_dependencies.revision;
            }
            road_dependencies.publication = active_road_pages_revision_;
            road_dependencies.footprint = road_footprint;
            road_dependencies.enabled = include_roads;
        }
        shadow_key.push_back(road_dependencies.revision);
        // A completed rail publication changes this logical revision. It is
        // safe to invalidate the shadow cache once for that publication,
        // including off-cascade changes, and avoids hashing every indexed
        // rail vertex on the UI thread during camera traversal.
        shadow_key.push_back(draw_local_roads && !pending_rail_.indices.empty() ? rail_revision_ : 0U);
        if (zoom_band <= MetroZoomBand::Block) {
            buffer(riparian_vertex_buffer_); buffer(riparian_index_buffer_);
            buffer(riparian_traffic_buffer_); shadow_key.push_back(riparian_index_count_);
        }
        segment_ends[2]=shadow_key.size();
        const bool has_shadow_foliage=std::any_of(foliage_shadow_instance_counts_.begin(),
            foliage_shadow_instance_counts_.end(),[](std::uint32_t count){return count!=0U;})||
            std::any_of(forest_mid_shadow_instance_counts_.begin(),
                forest_mid_shadow_instance_counts_.end(),
                [](std::uint32_t count){return count!=0U;});
        const bool draw_resident_shadow=resident_vegetation_mode_ &&
            zoom_band<=MetroZoomBand::Block && foliage_instance_shadow_pipeline_state_;
        shadow_key.push_back(draw_resident_shadow);
        if (draw_resident_shadow) {
            // Snapshot exactly the draws consumed below. A completed tile well
            // outside this light frustum cannot change its depth. Include the
            // prototype and packed instance buffer revisions, so replacement,
            // LOD, ownership and in-place upload changes still invalidate it.
            // The resident shadow marker disables camera-distance dithering;
            // the compatibility path below retains its exact view-origin key.
            const auto count_offset=shadow_key.size();shadow_key.push_back(0U);
            for(const auto& draw:vegetation_shadow_draws_[cascade]) {
                const auto lod=draw.geometry_lod,variant=draw.variant;
                const bool billboard=lod==4U;
                const auto& vertices=billboard?foliage_billboard_vertices_:lod==0U?foliage_prototype_vertex_buffers_[variant]:
                    forest_lod_vertex_buffers_[lod-1U][variant];
                const auto& indices=billboard?foliage_billboard_indices_:lod==0U?foliage_prototype_index_buffers_[variant]:
                    forest_lod_index_buffers_[lod-1U][variant];
                const auto& traffic=billboard?foliage_billboard_traffic_:lod==0U?foliage_prototype_traffic_buffers_[variant]:
                    forest_lod_traffic_buffers_[lod-1U][variant];
                if(!vertices || !indices || !traffic || !draw.tile->buffer || !draw.count)continue;
                ++shadow_key[count_offset];
                buffer(vertices);buffer(indices);buffer(traffic);buffer(draw.tile->buffer);
                if(billboard) buffer(draw.tile->billboard_profiles);
                shadow_key.push_back(billboard?0U:draw.tile->offsets[variant]);
                shadow_key.push_back(draw.first);shadow_key.push_back(draw.count);
                shadow_key.push_back(billboard?foliage_billboard_index_count_:lod==0U?foliage_prototype_index_counts_[variant]:
                    forest_lod_index_counts_[lod-1U][variant]);
            }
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
            for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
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
        segment_ends[3]=shadow_key.size();
        buffer(authored_building_vertex_buffer_); buffer(authored_building_index_buffer_);
        buffer(authored_building_traffic_buffer_); shadow_key.push_back(authored_building_index_count_);
        // The active detail band can hide or reveal a resident tile without
        // changing its upload revision. Cached shadows must follow that same
        // Near/Mid/Far decision as the colour pass.
        shadow_key.push_back(static_cast<std::uint64_t>(stable_visual_detail_band_));
        const MeshVisibilityFrustum detail_shadow_frustum(cascade_constants[cascade],false);
        const auto detail_offset=shadow_key.size();shadow_key.push_back(0U);
        if(stable_visual_detail_band_<=VisualDetailBand::Mid) for(const auto& [id,tile]:building_details_) {
            if(!tile.active || !tile.ready || !tile.count ||
                !building_detail_publication_.accepts(tile.city_epoch) ||
                (authored_culling_ && disaster_shake_[3]<=0.F && !detail_shadow_frustum.visible(tile.bounds)))continue;
            bool included=false;
            for(const auto& range:tile.colour_ranges) {
                if(authored_culling_ && disaster_shake_[3]<=0.F && !detail_shadow_frustum.visible(range))continue;
                if(!included){included=true;++shadow_key[detail_offset];shadow_key.push_back(id);
                    buffer(tile.vertices);buffer(tile.indices);buffer(tile.traffic);}
                shadow_key.push_back(optional_range_faded(range,cascade_constants[cascade][16],cascade_constants[cascade][17],
                    optional_fade_scale));
            }
        }
        // A remote tile update cannot alter this cascade's depth. Match the
        // exact caster frustum used by draw_authored_tiles (including its
        // disabled light-space depth clip), rather than invalidating every
        // cascade for each independently committed city tile.
        shadow_key.push_back(authored_building_tiles_visible_);
        const auto tile_key_begin=shadow_key.size();
        const auto authored_caster_count=shadow_key.size();shadow_key.push_back(0U);
        std::vector<ShadowTileSnapshot> tile_snapshots;
        if(authored_building_tiles_visible_) {
            const MeshVisibilityFrustum caster_frustum(cascade_constants[cascade],false);
            for(const auto& [key,tile]:authored_building_tiles_) {
                if(!tile.published || !tile.count ||
                    (authored_culling_ && disaster_shake_[3]<=0.F && !caster_frustum.visible(tile.bounds)))continue;
                ++shadow_key[authored_caster_count];
                shadow_key.push_back(key);shadow_key.push_back(tile.revision);shadow_key.push_back(tile.count);
                ShadowTileSnapshot snapshot{key,tile.bounds.minimum,tile.bounds.maximum,{tile.revision,tile.count}};
                for(const auto& range:tile.colour_ranges) {
                    const auto faded=optional_range_faded(range,cascade_constants[cascade][16],
                        cascade_constants[cascade][17],visual_tuning_.get(VisualTuningId::SmallPropFadeDistance));
                    shadow_key.push_back(faded);
                    snapshot.signature.push_back(faded);
                }
                tile_snapshots.push_back(std::move(snapshot));
            }
        }
        const auto tile_key_end=shadow_key.size();
        if(wind_hdr_v1_enabled_)shadow_key.push_back(wind_hdr_v1_revision_);
        // This exact monotonic revision advances on every authored mesh set,
        // including clear/repartition. No per-frame scan or hash is required.
        shadow_key.push_back(authored_building_index_count_ ? authored_visibility_revision_ : 0U);
        buffer(building_vertex_buffer_); buffer(building_index_buffer_);
        shadow_key.push_back(instance_batches_.size());
        for (const auto& [key,batch] : instance_batches_) {
            if(!cascade_visible(batch.bounds)) continue;
            buffer(batch.instance_buffer()); shadow_key.push_back(batch.instances ? 0U : batch.initial_offset);
            bounds(batch.bounds); shadow_key.push_back(batch.instance_count);
            const auto* prototype = find_building_mesh_prototype(building_mesh_prototypes_, key.prototype_id);
            const auto lod = std::min<std::size_t>(std::max<std::size_t>(key.lod, cinematic_ ? 0U : cascade), 2U);
            shadow_key.push_back(prototype ? prototype->lods[lod].first_index : 0);
            shadow_key.push_back(prototype ? prototype->lods[lod].index_count : 0);
        }
        segment_ends[4]=shadow_key.size();
        frame_metrics_.shadow_invalidation_reasons[cascade]=sun_shadow_dependency_changes(
            shadow_cache_keys_[cascade],shadow_key_segment_ends_[cascade],
            shadow_key,segment_ends,shadow_cache_enabled_);
        auto& old_tiles=shadow_tile_snapshots_[cascade];
        const auto old_offsets=shadow_tile_key_offsets_[cascade];
        const auto& old_key=shadow_cache_keys_[cascade];
        // A partial update is safe only when every dependency outside the
        // authored-tile section is bit-for-bit identical, including the light
        // matrix. Redraw all casters in the cleared area, not just changed ones.
        if (frame_metrics_.shadow_invalidation_reasons[cascade]==(2U<<4U) &&
            disaster_shake_[3]<=0.F && old_offsets[0]<=old_offsets[1] &&
            old_offsets[1]<=old_key.size() && tile_key_begin<=tile_key_end &&
            std::equal(old_key.begin(),old_key.begin()+old_offsets[0],shadow_key.begin(),shadow_key.begin()+tile_key_begin) &&
            std::equal(old_key.begin()+old_offsets[1],old_key.end(),shadow_key.begin()+tile_key_end,shadow_key.end())) {
            std::sort(tile_snapshots.begin(),tile_snapshots.end(),[](const auto& a,const auto& b){return a.key<b.key;});
            std::array<std::int32_t,4> dirty{static_cast<std::int32_t>(shadow_cascade_resolution(cascade)),
                static_cast<std::int32_t>(shadow_cascade_resolution(cascade)),0,0};
            bool valid=true, changed=false;
            const auto include=[&](const ShadowTileSnapshot& tile) {
                std::array<std::int32_t,4> rect{};
                if (!sun_shadow_project_bounds(cascade_constants[cascade],tile.minimum,tile.maximum,
                    shadow_cascade_resolution(cascade),rect)) { valid=false; return; }
                dirty[0]=std::min(dirty[0],rect[0]); dirty[1]=std::min(dirty[1],rect[1]);
                dirty[2]=std::max(dirty[2],rect[2]); dirty[3]=std::max(dirty[3],rect[3]);
            };
            std::size_t a=0,b=0;
            while(a<old_tiles.size() || b<tile_snapshots.size()) {
                if(b==tile_snapshots.size() || (a<old_tiles.size() && old_tiles[a].key<tile_snapshots[b].key)) {
                    changed=true; include(old_tiles[a++]);
                } else if(a==old_tiles.size() || tile_snapshots[b].key<old_tiles[a].key) {
                    changed=true; include(tile_snapshots[b++]);
                } else {
                    if(old_tiles[a].signature!=tile_snapshots[b].signature ||
                        old_tiles[a].minimum!=tile_snapshots[b].minimum || old_tiles[a].maximum!=tile_snapshots[b].maximum) {
                        changed=true; include(old_tiles[a]); include(tile_snapshots[b]);
                    }
                    ++a; ++b;
                }
            }
            const auto resolution=static_cast<std::int64_t>(shadow_cascade_resolution(cascade));
            const auto area=static_cast<std::int64_t>(dirty[2]-dirty[0])*(dirty[3]-dirty[1]);
            if(valid && changed && dirty[0]<dirty[2] && dirty[1]<dirty[3] && area<resolution*resolution) {
                partial_shadow_cascade[cascade]=true;
                partial_shadow_rects[cascade]={dirty[0],dirty[1],dirty[2],dirty[3]};
                ++authored_upload_metrics_.shadow_partial;
            }
        }
        std::sort(tile_snapshots.begin(),tile_snapshots.end(),[](const auto& a,const auto& b){return a.key<b.key;});
        old_tiles.swap(tile_snapshots);
        shadow_tile_key_offsets_[cascade]={tile_key_begin,tile_key_end};
        shadow_key_segment_ends_[cascade]=segment_ends;
        }
        // The segmented diagnostic comparison is already exact. Reuse it
        // for the decision rather than scanning every dependency twice.
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            render_shadow_cascade[cascade]=frame_metrics_.shadow_invalidation_reasons[cascade]!=0U;
            if(render_shadow_cascade[cascade]) {
                shadow_cache_keys_[cascade].swap(shadow_key_scratch_[cascade]);
                ++authored_upload_metrics_.shadow_rendered;
            } else ++authored_upload_metrics_.shadow_reused;
        }
        for(UINT cascade=active_cascades;cascade<shadow_cascade_count_;++cascade)
            shadow_cache_keys_[cascade].clear();
    } else for(auto& key:shadow_cache_keys_)key.clear();
    const bool render_any_shadow=std::any_of(render_shadow_cascade.begin(),
        render_shadow_cascade.begin()+active_cascades,[](bool value){return value;});
    frame_metrics_.shadow_static_redraw_cascades = static_cast<std::uint32_t>(
        std::count(render_shadow_cascade.begin(),
            render_shadow_cascade.begin() + active_cascades, true));
    if (shadow_enabled && render_any_shadow) {
        const auto& coverage = terrain_shadow_coverage_;
        // Unsupported/disconnected huge layouts keep the complete fallback
        // caster. Never clip ground without the matching detailed replacement.
        const bool exact_shadow_coverage = !terrain_shadow_coverage_has_pages_ || coverage.size() > 8U;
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
        to_depth.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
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
            1.0F, 0U, partial_shadow_cascade[cascade] ? 1U : 0U,
            partial_shadow_cascade[cascade] ? &partial_shadow_rects[cascade] : nullptr);
        const D3D12_VIEWPORT shadow_viewport{0.0F, 0.0F,
            static_cast<float>(shadow_cascade_resolution(cascade)), static_cast<float>(shadow_cascade_resolution(cascade)), 0.0F, 1.0F};
        const D3D12_RECT shadow_scissor=partial_shadow_cascade[cascade] ? partial_shadow_rects[cascade] :
            D3D12_RECT{0, 0, static_cast<LONG>(shadow_cascade_resolution(cascade)), static_cast<LONG>(shadow_cascade_resolution(cascade))};
        command_list_->RSSetViewports(1U, &shadow_viewport);
        command_list_->RSSetScissorRects(1U, &shadow_scissor);
        command_list_->SetGraphicsRoot32BitConstants(0U, 20U,
            light_camera_constants.data(), 0U);
        std::array<std::uint32_t, 11U> shadow_terrain_constants{};
        // b0 belongs to the light camera during this pass. Preserve the view
        // camera's exact XZ origin in b2 clipMinX/clipMinZ (DWORD 6/7) so the
        // foliage depth shader uses the same LOD fade as the colour pass.
        shadow_terrain_constants[6U] = std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_x));
        shadow_terrain_constants[7U] = std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_y));
        command_list_->SetGraphicsRoot32BitConstants(3U, 11U,
            shadow_terrain_constants.data(), 0U);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 32U);
        // An authoritative unedited flat heightfield is a coplanar receiver,
        // not a sun occluder. Do not turn finite resident-page edges into
        // shadows on the same plane. Edited and non-flat terrain still cast.
        if (draw_detailed_terrain && !exact_flat_terrain_ && terrain_shadow_pipeline_state_) {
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
                counted_draw_indexed(DrawPass::ShadowStatic, metro_ground_fallback_.water_index_begin, 1U, 0U, 0, 0U);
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
                counted_draw_indexed(DrawPass::ShadowStatic, page.index_count, 1U, 0U, 0, 0U);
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
            counted_draw_indexed(DrawPass::ShadowStatic, metro_overview_.rock_index_count,
                1U, metro_overview_.rock_index_first, 0, 0U);
        }
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 33U);
        if (draw_local_roads && road_shadow_pipeline_state_) {
            command_list_->SetPipelineState(gpu_budget_status().material_scale < .5F ?
                road_shadow_culled_pipeline_state_.Get() : road_shadow_pipeline_state_.Get());
            draw_road_pages(DrawPass::ShadowStatic, 1U + cascade,
                [&](const auto& page) { return shadow_bounds_visible(page.bounds); });
            // The static rail color path uses these same RoadRenderVertex and
            // semantic-byte streams. Draw it with the shared depth shader so
            // stations, rails and opaque validation actors cast real sun
            // shadows; leaf alpha cutouts retain the shader's existing clip.
            if (rail_vertex_buffers_[0] && rail_index_buffers_[0] &&
                rail_traffic_buffers_[0] && !pending_rail_.indices.empty()) {
                command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
                const D3D12_VERTEX_BUFFER_VIEW rail_views[]{
                    rail_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    rail_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto rail_indices=rail_index_buffers_[0]->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,2U,rail_views);
                command_list_->IASetIndexBuffer(&rail_indices);
                draw_visible_mesh_ranges(rail_ranges_,light_camera_constants,false,
                    [&](UINT first,UINT count){counted_draw_indexed(DrawPass::ShadowStatic, count,1U,first,0,0U);},
                    authored_culling_ && disaster_shake_[3]<=0.F);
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
            counted_draw_indexed(DrawPass::ShadowStatic, riparian_index_count_, 1U, 0U, 0, 0U);
        }
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 34U);
        if (zoom_band <= MetroZoomBand::Block && foliage_instance_shadow_pipeline_state_) {
            command_list_->SetPipelineState(foliage_instance_shadow_pipeline_state_.Get());
            // Foliage has dedicated leaf/bark slots in the compact array,
            // including the pine card. Bind the same heap for shadow and
            // colour so both passes resolve the identical alpha silhouette.
            if (road_texture_heap_) {
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    descriptor_table_start(road_texture_heap_.Get()));
                command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
            } else if (building_texture_heap_) {
                command_list_->SetGraphicsRootDescriptorTable(1U,
                    descriptor_table_start(building_texture_heap_.Get()));
                command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
            }
            for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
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
                counted_draw_indexed(DrawPass::ShadowStatic, foliage_prototype_index_counts_[variant],
                    foliage_shadow_instance_counts_[variant], 0U, 0, 0U);
            }
            for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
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
                counted_draw_indexed(DrawPass::ShadowStatic, forest_lod_index_counts_[0U][variant],
                    forest_mid_shadow_instance_counts_[variant],0U,0,0U);
            }
            if (resident_vegetation_mode_)
                draw_resident_vegetation(vegetation_shadow_draws_[cascade],true);
            draw_landscape_foliage(light_camera_constants, true);
            // Following shared basic-pipeline shadow draws also use roads.
            if (road_texture_heap_) {

                command_list_->SetGraphicsRootDescriptorTable(1U,
                    descriptor_table_start(road_texture_heap_.Get()));
                command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
            }
        }
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 35U);
        // Authored city meshes use the same RoadRenderVertex contract as road
        // pages. Include them in the existing shadow map so their height and
        // mass read on surrounding parcels without a second shadow pipeline
        // or any change to the color-pass buffers.
        if (draw_buildings && road_shadow_pipeline_state_ &&
            (authored_building_index_count_ > 0U || authored_building_tiles_visible_ || (wind_hdr_v1_enabled_ && !pending_wind_hdr_v1_.legacy_geometry.indices.empty()))) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            // Authored foliage colour uses the manifest/building texture array.
            // Bind that same array for foliageDepthPS so leaf-card colour,
            // camera depth and sun-shadow coverage all clip against slice 55.
            if (building_texture_heap_) {

                command_list_->SetGraphicsRootDescriptorTable(1U,
                    descriptor_table_start(building_texture_heap_.Get()));
                command_list_->SetGraphicsRoot32BitConstant(2U,
                    building_texture_binding_count(), 0U);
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
                counted_draw_indexed(DrawPass::ShadowStatic, count, 1U, first, 0, 0U);
            };
            // Keep casters outside the view camera. Light-space XY only also
            // retains casters when the shadow rasterizer disables depth clipping.
            draw_visible_mesh_ranges(authored_visibility_ranges_,
                light_camera_constants, false, draw_shadow_range, authored_culling_);
            }
            draw_authored_tiles(light_camera_constants, true, light_camera_constants);
            if(wind_hdr_v1_enabled_)draw_wind_hdr_v1(true);
            // Subsequent road/detail shadow draws use road-array slice ids.
            // Restore both descriptor table and count; leaving the manifest
            // heap live would silently reinterpret their material indices.
            if (road_texture_heap_) {

                command_list_->SetGraphicsRootDescriptorTable(1U,
                    descriptor_table_start(road_texture_heap_.Get()));
                command_list_->SetGraphicsRoot32BitConstant(2U,
                    road_texture_slices_, 0U);
            }
        }
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 36U);
        if (draw_buildings) {
            command_list_->SetPipelineState(road_shadow_pipeline_state_.Get());
            bind_detail_textures();
            draw_building_details(light_camera_constants,true,shadow_cascade_resolution(cascade));
            bind_road_textures();
            draw_placed_props();
            draw_building_debris();
        }
        if (draw_local_roads && opaque_overlay_shadow_pipeline_state_) {
            command_list_->SetPipelineState(opaque_overlay_shadow_pipeline_state_.Get());
            bind_road_textures();
            draw_regional_transport(regional_transport_static_,DrawPass::ShadowStatic);
        }
        if (draw_buildings && building_shadow_pipeline_state_ && building_vertex_buffer_ &&
            building_index_buffer_) {
            command_list_->SetPipelineState(building_shadow_pipeline_state_.Get());
            const auto vertices_view = building_vertex_buffer_->vertex_buffer_view(sizeof(BuildingVertex));
            const auto index_view = building_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 1U, &vertices_view);
            command_list_->IASetIndexBuffer(&index_view);
            for (const auto& [key, batch] : instance_batches_) {
                if (!batch.instance_buffer() || batch.instance_count == 0U ||
                    !shadow_bounds_visible(batch.bounds)) continue;
                const auto lod = std::min<std::size_t>(std::max<std::size_t>(key.lod, cinematic_ ? 0U : cascade), 2U);
                const auto* prototype = find_building_mesh_prototype(
                    building_mesh_prototypes_, key.prototype_id);
                if (prototype == nullptr || prototype->lods[lod].index_count == 0U) continue;
                const auto& range = prototype->lods[lod];
                const auto instance_view = batch.instance_view();
                command_list_->IASetVertexBuffers(1U, 1U, &instance_view);
                counted_draw_indexed(DrawPass::ShadowStatic, range.index_count,
                    batch.instance_count, range.first_index, 0, 0U);
            }
        }
        if (cascade == 0U) command_list_->EndQuery(timestamp_query_heap_.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 37U);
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
    if (!render_shadow_cascade[0]) {
        for (UINT marker = 32U; marker <= 37U; ++marker)
            command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                timestamp_start + marker);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
        timestamp_start + 30U);
    std::array<std::uint8_t,shadow_cascade_count_> dynamic_shadow_routes{};
    for(UINT cascade=0;cascade<active_cascades;++cascade) {
        if(!cinematic_ && !dynamic_shadow_cascade_allowed(dynamic_shadow_cascade_limit_,
            cascade_cameras[cascade].world_height,shadow_cascade_resolution(cascade)))continue;
        if(draw_local_roads&&!pending_rail_train_.indices.empty())dynamic_shadow_routes[cascade]|=1U;
        if(draw_local_roads&&!road_actors_.pending.indices.empty())dynamic_shadow_routes[cascade]|=2U;
        if(draw_local_roads&&!regional_transport_vehicles_.pending.indices.empty())dynamic_shadow_routes[cascade]|=8U;
        if(draw_local_roads&&std::any_of(road_actor_instance_templates_.begin(),road_actor_instance_templates_.end(),
            [&](const auto& value){return value.visible_counts[frame_index_][cascade+1U]!=0U;}))
            dynamic_shadow_routes[cascade]|=4U;
    }
    const bool static_shadow_tables_ready=static_shadow_map_ && road_texture_heap_ && building_texture_heap_ &&
        road_texture_heap_->GetDesc().NumDescriptors>=8U && building_texture_heap_->GetDesc().NumDescriptors>=8U;
    frame_static_shadow_source_=static_shadow_source_allowed(experimental_static_shadow_bind_ && static_shadow_tables_ready,
        shadow_enabled,active_cascades,dynamic_shadow_routes);
    frame_metrics_.static_shadow_bind_enabled=experimental_static_shadow_bind_;
    frame_metrics_.visible_water_gate_enabled=experimental_visible_water_;
    frame_metrics_.shadow_dynamic_caster_cascades=static_cast<std::uint32_t>(
        std::count_if(dynamic_shadow_routes.begin(),dynamic_shadow_routes.begin()+active_cascades,
            [](auto routes){return routes!=0U;}));
    frame_metrics_.shadow_static_bind_cascades=frame_static_shadow_source_ ? active_cascades : 0U;
    std::array<bool,shadow_cascade_count_> refresh_live_shadow{};
    for(UINT cascade=0;cascade<active_cascades;++cascade) {
        const bool train_casters=(dynamic_shadow_routes[cascade]&1U)!=0U;
        const bool baked_casters=(dynamic_shadow_routes[cascade]&2U)!=0U;
        const bool instanced_casters=(dynamic_shadow_routes[cascade]&4U)!=0U;
        const bool regional_casters=(dynamic_shadow_routes[cascade]&8U)!=0U;
        std::vector<std::uint64_t> key{draw_local_roads,
            train_casters?rail_train_revision_:0U,
            baked_casters?road_actors_.revision:0U,
            baked_casters?road_actors_.interpolation_from_revision:0U,
            instanced_casters?road_actor_instance_revision_:0U,
            baked_casters?std::bit_cast<std::uint32_t>(road_actors_.interpolation):0U,
            instanced_casters?std::bit_cast<std::uint32_t>(road_actor_instance_interpolation_):0U,
            regional_casters?regional_transport_vehicles_.revision:0U};
        // Counts only describe drawn casters; a limited cascade draws none.
        if(instanced_casters) for(const auto& value:road_actor_instance_templates_) {
            key.push_back(value.visible_counts[frame_index_][cascade+1U]);
            key.push_back(value.visible_counts[frame_index_][cascade+1U]&&value.packed_geometry ? value.packed_geometry->revision() : 0U);
        }
        // Dynamic cutouts and displaced vertices read these constants too.
        if(train_casters||baked_casters||instanced_casters||regional_casters)
            for(unsigned i: {27U,80U,81U,82U,83U,84U,85U})
                key.push_back(std::bit_cast<std::uint32_t>(light_constants[i]));
        refresh_live_shadow[cascade]=shadow_live_refresh_required(shadow_enabled,frame_static_shadow_source_,
            render_shadow_cascade[cascade],live_shadow_valid_[cascade],live_shadow_keys_[cascade]!=key,shadow_cache_enabled_);
        if(shadow_enabled && !frame_static_shadow_source_) {
            if(refresh_live_shadow[cascade]) {
                ++live_shadow_copies_;
            } else ++live_shadow_reuses_;
        }
        live_shadow_keys_[cascade]=std::move(key);
        // Static-only frames do not maintain live depth. Force a full refresh
        // when any dynamic route returns, including unchanged keys after a gap.
        live_shadow_valid_[cascade]=shadow_enabled && !frame_static_shadow_source_;
    }
    for(UINT cascade=active_cascades;cascade<shadow_cascade_count_;++cascade)live_shadow_valid_[cascade]=false;
    frame_metrics_.shadow_live_refresh_cascades = static_cast<std::uint32_t>(
        std::count(refresh_live_shadow.begin(),
            refresh_live_shadow.begin() + active_cascades, true));
    const bool refresh_any_live=std::any_of(refresh_live_shadow.begin(),refresh_live_shadow.end(),[](bool v){return v;});
    if(frame_static_shadow_source_ && road_texture_heap_) {
        command_list_->SetGraphicsRootDescriptorTable(1U,descriptor_table_start(road_texture_heap_.Get()));
        command_list_->SetGraphicsRoot32BitConstant(2U,road_texture_slices_,0U);
    }
    if (!shadow_enabled || !refresh_any_live)
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 31U);
    if (shadow_enabled && refresh_any_live) {
        // Preserve cached timeless depth exactly, then add the current dynamic
        // casters with the ordinary LESS comparison. This is mathematically
        // the same min-depth result as drawing both sets after one clear, but
        // avoids replaying the 80M city's static building mesh every frame.
        D3D12_RESOURCE_BARRIER live_to_copy{};
        live_to_copy.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        live_to_copy.Transition.pResource=shadow_map_.Get();
        // Texture copies must cover the whole 2048^2 slice even when a reduced
        // cascade samples only its resolution^2 corner. Those slices instead
        // rasterize an exact D32 Load of the used region (ALWAYS, no bias);
        // the full-resolution slice keeps the hardware copy.
        const bool raster_available=shadow_depth_copy_pipeline_state_ && road_texture_heap_;
        std::array<bool,shadow_cascade_count_> raster_slice{};
        for(UINT cascade=0;cascade<shadow_cascade_count_;++cascade)
            raster_slice[cascade]=raster_available && (experimental_raster_shadow_copy_ ||
                (partial_shadow_copy_ && cascade<active_cascades &&
                    shadow_cascade_resolution(cascade)<shadow_map_size_));
        const auto copied_slice=[&](UINT cascade) {
            return cascade<active_cascades && refresh_live_shadow[cascade] && !raster_slice[cascade];
        };
        std::array<D3D12_RESOURCE_BARRIER,shadow_cascade_count_> slice_barriers{};
        for(UINT cascade=0;cascade<shadow_cascade_count_;++cascade) {
            slice_barriers[cascade]=live_to_copy;
            slice_barriers[cascade].Transition.Subresource=cascade;
            slice_barriers[cascade].Transition.StateBefore=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            slice_barriers[cascade].Transition.StateAfter=copied_slice(cascade) ?
                D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_DEPTH_WRITE;
        }
        command_list_->ResourceBarrier(shadow_cascade_count_,slice_barriers.data());
        std::uint32_t copied_count=0U;
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            if(!copied_slice(cascade))continue;
            D3D12_TEXTURE_COPY_LOCATION destination{},source{};
            destination.pResource=shadow_map_.Get();
            destination.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex=cascade;
            source.pResource=static_shadow_map_.Get();
            source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            source.SubresourceIndex=cascade;
            // D3D12 depth/stencil copies must cover the entire subresource.
            command_list_->CopyTextureRegion(&destination,0U,0U,0U,&source,nullptr);
            ++frame_metrics_.shadow_depth_copy_commands;
            slice_barriers[copied_count]=live_to_copy;
            slice_barriers[copied_count].Transition.Subresource=cascade;
            slice_barriers[copied_count].Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
            slice_barriers[copied_count].Transition.StateAfter=D3D12_RESOURCE_STATE_DEPTH_WRITE;
            ++copied_count;
        }
        if(copied_count)command_list_->ResourceBarrier(copied_count,slice_barriers.data());
        bool raster_bound=false;
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            if(!refresh_live_shadow[cascade] || !raster_slice[cascade])continue;
            if(!raster_bound) {
                command_list_->SetPipelineState(shadow_depth_copy_pipeline_state_.Get());
                command_list_->SetGraphicsRootDescriptorTable(1U,descriptor_table_start(road_texture_heap_.Get()));
                command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                raster_bound=true;
            }
            auto copy_dsv=shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
            copy_dsv.ptr+=cascade*device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            command_list_->OMSetRenderTargets(0U,nullptr,FALSE,&copy_dsv);
            // Static generation also clears the full slice, including the
            // region outside a reduced-resolution cascade's viewport.
            command_list_->ClearDepthStencilView(copy_dsv,D3D12_CLEAR_FLAG_DEPTH,1.0F,0U,0U,nullptr);
            const auto resolution=shadow_cascade_resolution(cascade);
            const D3D12_VIEWPORT copy_viewport{0,0,float(resolution),float(resolution),0,1};
            const D3D12_RECT copy_scissor{0,0,LONG(resolution),LONG(resolution)};
            command_list_->RSSetViewports(1U,&copy_viewport);
            command_list_->RSSetScissorRects(1U,&copy_scissor);
            command_list_->SetGraphicsRoot32BitConstant(0U,std::bit_cast<std::uint32_t>(float(cascade)),0U);
            counted_draw(DrawPass::ShadowCopy, 3U,1U,0U,0U);
            command_list_->SetGraphicsRoot32BitConstants(0U,20U,cascade_constants[cascade].data(),0U);
            ++frame_metrics_.shadow_raster_copy_slices;
        }
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 31U);
        const D3D12_VIEWPORT shadow_viewport{0.0F,0.0F,
            static_cast<float>(shadow_map_size_),static_cast<float>(shadow_map_size_),0.0F,1.0F};
        const D3D12_RECT shadow_scissor{0,0,static_cast<LONG>(shadow_map_size_),
            static_cast<LONG>(shadow_map_size_)};
        command_list_->RSSetViewports(1U,&shadow_viewport);
        command_list_->RSSetScissorRects(1U,&shadow_scissor);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(road_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(road_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U,road_texture_slices_,0U);
        }
        std::array<std::uint32_t,11U> dynamic_shadow_terrain_constants{};
        dynamic_shadow_terrain_constants[6U]=std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_x));
        dynamic_shadow_terrain_constants[7U]=std::bit_cast<std::uint32_t>(
            static_cast<float>(camera_.center_y));
        for(UINT cascade=0;cascade<active_cascades;++cascade) {
            if(!refresh_live_shadow[cascade])continue;
            // A static-only refresh (no routes) must not leave moving casters
            // behind: its key omits them, so later frames would reuse them.
            if(dynamic_shadow_routes[cascade]==0U)continue;
            const D3D12_VIEWPORT cascade_viewport{0,0,float(shadow_cascade_resolution(cascade)),float(shadow_cascade_resolution(cascade)),0,1};
            const D3D12_RECT cascade_scissor{0,0,LONG(shadow_cascade_resolution(cascade)),LONG(shadow_cascade_resolution(cascade))};
            command_list_->RSSetViewports(1,&cascade_viewport);command_list_->RSSetScissorRects(1,&cascade_scissor);
            auto shadow_dsv=shadow_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
            shadow_dsv.ptr+=cascade*device_->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            command_list_->OMSetRenderTargets(0U,nullptr,FALSE,&shadow_dsv);
            command_list_->SetGraphicsRoot32BitConstants(0U,20U,
                cascade_constants[cascade].data(),0U);
            // The overlay depth shaders share foliageDepthPS and their VS also
            // reads b2.  Bind it for every dynamic slice rather than inheriting
            // root constants from an optional static redraw earlier this frame.
            command_list_->SetGraphicsRoot32BitConstants(3U,11U,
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
                counted_draw_indexed(DrawPass::ShadowLive,
                    static_cast<UINT>(pending_rail_train_.indices.size()),1U,0U,0,0U);
            }
            if(draw_local_roads&&opaque_overlay_shadow_pipeline_state_) {
                command_list_->SetPipelineState(opaque_overlay_shadow_pipeline_state_.Get());
                draw_regional_transport(regional_transport_vehicles_,DrawPass::ShadowLive);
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
                counted_draw_indexed(DrawPass::ShadowLive,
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
                        shadow_geometry.index_count * shadow_geometry.index_stride,
                        shadow_geometry.index_stride == 2U ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT};
                    command_list_->IASetVertexBuffers(0U,3U,views);command_list_->IASetIndexBuffer(&indices);
                    counted_draw_indexed(DrawPass::ShadowLive, shadow_geometry.index_count,
                        actor_template.visible_counts[frame_index_][cascade+1U],0U,0,0U);
                }
                command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
            }
        }
        live_to_copy.Transition.StateBefore=D3D12_RESOURCE_STATE_DEPTH_WRITE;
        live_to_copy.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        live_to_copy.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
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
        std::uint32_t visualization_mode = 0U;
    };
    static_assert(sizeof(TerrainRootConstants) == 11U * sizeof(std::uint32_t));
    const auto bound_terrain_debug=terrain_debug_mode_==terrain::TerrainMaterialDebugMode::LocalLampOcclusion ? 0U :
        static_cast<std::uint32_t>(terrain_debug_mode_==terrain::TerrainMaterialDebugMode::OverviewAlbedo ?
            terrain::TerrainMaterialDebugMode::SurfaceAlbedo : terrain_debug_mode_);
    const bool use_specialized_terrain=specialized_terrain_allowed(experimental_specialized_terrain_,
        light_constants[31],bound_terrain_debug);
    frame_metrics_.specialized_terrain_enabled=experimental_specialized_terrain_;
    frame_metrics_.specialized_terrain_selected=false;
    bool small_noise_active=false;
    auto material_cache_action=TerrainMaterialCachePolicy::Action::Fallback;
    const auto select_terrain_pipeline=[&](ID3D12PipelineState* generic) {
        if(material_cache_action!=TerrainMaterialCachePolicy::Action::Fallback) {
            const auto found=terrain_material_pipelines_.find(generic);
            if(found!=terrain_material_pipelines_.end()) {
                frame_metrics_.specialized_terrain_selected=true;
                return material_cache_action==TerrainMaterialCachePolicy::Action::Fill ?
                    found->second.write.Get() : found->second.read.Get();
            }
        }
        if(small_noise_active) {
            const auto& pipelines=virtual_atlas_->small_noise->pipelines;
            // The prefix consumer is itself compiled as specialized normal terrain.
            if(const auto found=pipelines.find(generic);found!=pipelines.end()) {
                frame_metrics_.specialized_terrain_selected=true;
                return found->second.Get();
            }
        }
        if(use_specialized_terrain) {
            const auto found=terrain_normal_pipelines_.find(generic);
            if(found!=terrain_normal_pipelines_.end()) {
                frame_metrics_.specialized_terrain_selected=true;
                return found->second.Get();
            }
        }
        return generic;
    };
    const auto bind_terrain_constants = [&](std::uint32_t overview_mesh) {
        TerrainRootConstants constants{};
        // The lamp comparison is a post-process diagnostic: keep the complete
        // production material/fog path identical in both halves.
        constants.debug_mode = bound_terrain_debug;
        constants.visualization_mode = static_cast<std::uint32_t>(terrain_visualization_mode_);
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
        command_list_->SetGraphicsRoot32BitConstants(3, 11, &constants, 0);
    };
    const auto draw_opaque_buildings = [&](bool depth_prepass = false) {
    // Authored opaque meshes use the ordinary basic VS, not the foliage VS.
    // Their HDR alpha above one stores the reflection guide, NOT opacity.
    // Alpha blending it subtracts the wall behind a pane (1 - alpha < 0)
    // and turns otherwise valid glazing radiance into black/blue holes.
    const std::size_t slot=aerial_building_materials ? 2U : 0U;
    command_list_->SetPipelineState(building_colour_pipeline(slot));
    if(depth_prepass) {
        // The merged full-material mesh is double-sided, even when its tiles
        // use the low-budget culled PSO. Match each colour path independently.
        command_list_->SetPipelineState(authored_prepass_pipeline_states_[slot].Get());
    }
    bind_information(1U);
    if (draw_buildings && (authored_building_index_count_ > 0U || authored_building_tiles_visible_ || (wind_hdr_v1_enabled_ && !pending_wind_hdr_v1_.legacy_geometry.indices.empty()))) {
        if (building_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(building_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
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
            counted_draw_indexed(depth_prepass ? DrawPass::Other : DrawPass::BuildingMesh, count, 1, first, 0, 0);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += count / 3U;
        };
        draw_visible_mesh_ranges(authored_visibility_ranges_,
            detail_camera_constants, true, draw_color_range, authored_culling_);
        }
        if(opaque_buildings_first_ && !depth_prepass) command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 28U);
        draw_authored_tiles(detail_camera_constants, false,camera_constants,depth_prepass);
        if(opaque_buildings_first_ && !depth_prepass) command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 29U);
        if(wind_hdr_v1_enabled_ && !depth_prepass) {
            // Ordinary merged/tile wind color uses this SAME general camera.
            // draw_authored_tiles(detail_camera_constants,...) only culls with
            // its argument; it does not change root0. Make the wind bind and
            // the later capture proof explicit using one immutable snapshot.
            wind_hdr_v1_actual_color_camera=camera_constants;
            command_list_->SetGraphicsRoot32BitConstants(0U,20U,
                wind_hdr_v1_actual_color_camera->data(),0U);
            draw_wind_hdr_v1(false);
        }
    } else if(opaque_buildings_first_ && !depth_prepass) {
        // Empty authored scenes still own these query slots. Leaving them
        // unwritten reads stale/zero timestamps and invents enormous wind time.
        command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+28U);
        command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+29U);
    }
    };
    bind_terrain_constants(0U);
    command_list_->SetGraphicsRootShaderResourceView(8U,
        (terrain_material_field_ ? terrain_material_field_.get() : terrain_material_field_empty_.get())->native_resource()->GetGPUVirtualAddress());
    bind_information(2U);
    if (road_texture_heap_) {

        command_list_->SetGraphicsRootDescriptorTable(1U,
            descriptor_table_start(road_texture_heap_.Get()));
        command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
    }
    command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    frame_metrics_.draw_calls = 0U;
    frame_metrics_.triangles = 0U;
    frame_metrics_.scene_draw_calls = 0U;
    frame_metrics_.scene_triangles = 0U;
    frame_metrics_.vegetation_color_instances = 0U;
    frame_metrics_.vegetation_billboard_instances = 0U;
    frame_metrics_.vegetation_billboard_draws = 0U;
    frame_metrics_.instances = 0U;
    frame_metrics_.visible_pages = 0U;
    frame_metrics_.visible_terrain_pages = 0U;
    frame_metrics_.overview_terrain_draws = 0U;
    frame_metrics_.detailed_terrain_draws = 0U;
    frame_metrics_.visible_water_pages = 0U;
    frame_metrics_.water_visible_page_candidates = 0U;
    frame_metrics_.water_scene_copy_passes = 0U;
    frame_metrics_.water_predication_enabled=experimental_water_predication_;
    frame_metrics_.water_predication_issued=false;
    frame_metrics_.water_occlusion_query_draws=0U;
    frame_metrics_.water_empty_passes_skipped = 0U;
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
    const auto draw_fallback_buildings = [&](bool depth_only) {
    bind_information(1U);
    if (draw_buildings && !instance_batches_.empty() && building_vertex_buffer_ &&
        building_index_buffer_ && !building_mesh_prototypes_.empty()) {
        if (building_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(building_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
        }
        command_list_->SetPipelineState(depth_only ? building_depth_pipeline_state_.Get() : building_pipeline_state_.Get());
        const auto building_vertices_view = building_vertex_buffer_->vertex_buffer_view(sizeof(BuildingVertex));
        const auto building_index_view = building_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 1, &building_vertices_view);
        command_list_->IASetIndexBuffer(&building_index_view);
        for (const auto& [key, batch] : instance_batches_) {
            if (!batch.instance_buffer() || batch.instance_count == 0U) continue;
            if (!ground_bounds_visible(batch.bounds)) {
                if (!depth_only) frame_metrics_.culled_buildings += batch.instance_count;
                continue;
            }
            const auto lod = std::min<std::size_t>(key.lod, 2U);
            const auto* prototype = find_building_mesh_prototype(
                building_mesh_prototypes_, key.prototype_id);
            if (prototype == nullptr || prototype->lods[lod].index_count == 0U) continue;
            const auto& range = prototype->lods[lod];
            const auto instance_view = batch.instance_view();
            command_list_->IASetVertexBuffers(1, 1, &instance_view);
            std::uint32_t drawn = 0U;
            const auto draw = [&](std::uint32_t first, std::uint32_t count) {
                counted_draw_indexed(DrawPass::Instances, range.index_count, count,
                    range.first_index, 0, first);
                ++frame_metrics_.draw_calls;
                ++frame_metrics_.instance_draws;
                drawn += count;
            };
            // Use the colour pass's ACTUAL projection. Never use these view
            // ranges for light-space shadows, or during animated disaster sway.
            draw_visible_mesh_ranges(batch.visibility_ranges, camera_constants, true, draw,
                authored_culling_ && disaster_shake_[3] <= 0.0F);
            frame_metrics_.triangles += static_cast<std::size_t>(range.index_count / 3U) * drawn;
            if (depth_only) continue;
            if (drawn) ++frame_metrics_.visible_building_pages;
            frame_metrics_.visible_buildings += drawn;
            frame_metrics_.instances += drawn;
            frame_metrics_.culled_buildings += batch.instance_count - drawn;

            frame_metrics_.building_lod_counts[lod] += drawn;
            if (lod == 0U) frame_metrics_.visible_attachments += drawn;
        }
    } else if (!draw_buildings) {
        for (const auto& [key, batch] : instance_batches_) {
            (void)key;
            if (!depth_only) frame_metrics_.culled_buildings += batch.instance_count;
        }
    }
    };
    const bool has_paged_water = !water_pages_.empty();
    const auto water_page_visible=[&](const auto& page) {
        return page.vertices && page.indices && page.traffic && page.index_count!=0U && ground_bounds_visible(page.bounds);
    };
    bool has_visible_water_pages=false;
    if(experimental_visible_water_) {
        for(const auto& [id,page]:water_pages_) {
            (void)id;
            if(water_page_visible(page))++frame_metrics_.water_visible_page_candidates;
        }
        has_visible_water_pages=frame_metrics_.water_visible_page_candidates!=0U;
    }
    const bool has_continuous_water = metro_ground_fallback_.surface_water_index_count > 0U &&
        metro_ground_fallback_.surface_water_vertices && metro_ground_fallback_.surface_water_indices &&
        metro_ground_fallback_.surface_water_traffic;
    // Compute once so coverage, query and color use the same ordered subset.
    // Empty source ranges mean unsupported and fall back to the full mesh.
    const auto visible_continuous_water_ranges = continuous_water_visible_ranges(
        metro_ground_fallback_.surface_water_ranges, camera_constants);
    frame_metrics_.continuous_water_cull_enabled=experimental_water_range_cull_;
    frame_metrics_.continuous_water_source_indices=has_continuous_water ? metro_ground_fallback_.surface_water_index_count : 0U;
    frame_metrics_.continuous_water_visible_indices=metro_ground_fallback_.surface_water_ranges.empty() ?
        frame_metrics_.continuous_water_source_indices : 0U;
    if(!metro_ground_fallback_.surface_water_ranges.empty())
        for(const auto& range:visible_continuous_water_ranges)frame_metrics_.continuous_water_visible_indices+=range.count;
    if(capture_path)core::log_format(core::LogLevel::Info,
        "Continuous water cull: enabled={} ranges={}/{} indices={}/{}",experimental_water_range_cull_,
        visible_continuous_water_ranges.size(),metro_ground_fallback_.surface_water_ranges.size(),
        frame_metrics_.continuous_water_visible_indices,frame_metrics_.continuous_water_source_indices);
    const auto draw_continuous_water = [&](bool query, bool color) {
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            metro_ground_fallback_.surface_water_vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
            metro_ground_fallback_.surface_water_traffic->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = metro_ground_fallback_.surface_water_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 2U, views);
        command_list_->IASetIndexBuffer(&indices);
        const auto draw_range = [&](std::uint32_t first, std::uint32_t count) {
            counted_draw_indexed(DrawPass::Water, count, 1U, first, 0, 0U);
            if (query) ++frame_metrics_.water_occlusion_query_draws;
            else { ++frame_metrics_.draw_calls; frame_metrics_.triangles += count / 3U; }
        };
        if (metro_ground_fallback_.surface_water_ranges.empty())
            draw_range(0U, metro_ground_fallback_.surface_water_index_count);
        else for (const auto& range : visible_continuous_water_ranges) draw_range(range.first, range.count);
        if (color && (metro_ground_fallback_.surface_water_ranges.empty() || !visible_continuous_water_ranges.empty()))
            ++frame_metrics_.visible_water_pages;
    };
    const bool has_legacy_water = water_vertex_buffers_[0] &&
        water_index_buffers_[0] && water_traffic_buffers_[0] &&
        !pending_water_.indices.empty();
    // V5's terrain carries the same clipped shoreline and water elevation in
    // every LOD. A second resident surface would reintroduce page-boundary
    // changes and competing depth ownership when entering Close.
    const bool draw_resident_water = !terrain_owns_water_surface_ && !underground_view_ && water_pipeline_state_ && water_scene_copy_ &&
        resident_water_draw_candidate(experimental_visible_water_,has_continuous_water,
            draw_detailed_water,has_paged_water,has_visible_water_pages,has_legacy_water);
    // A continuous sheet already owns the entire sea. The legacy safety plane
    // only 3 cm below it loses depth precision at distance, producing bands.
    const bool sea_plane_wanted = sea_plane_enabled_ && !has_continuous_water &&
        !terrain_owns_water_surface_ && !underground_view_ &&
        water_pipeline_state_ && water_scene_copy_ && std::isfinite(terrain_water_level_) &&
        terrain::terrain_has_standing_water(terrain_fixture_) &&
        terrain_fixture_ != terrain::TerrainFixture::Natural &&
        !terrain::terrain_fixture_is_japan(terrain_fixture_) &&
        !terrain::terrain_generator_is_blueprint(terrain_generator_version_);
    if (sea_plane_wanted) ensure_sea_plane();
    const bool draw_sea_plane = sea_plane_wanted && sea_plane_index_count_ != 0U;
    const bool draw_disaster_water = !underground_view_ && water_pipeline_state_ &&
        water_scene_copy_ && disaster_water_vertex_buffers_[0] &&
        disaster_water_index_buffers_[0] &&
        disaster_water_traffic_buffers_[0] &&
        !pending_disaster_water_.indices.empty();
    if(experimental_visible_water_ && !draw_resident_water && !draw_disaster_water &&
        !terrain_owns_water_surface_ && !underground_view_ && water_pipeline_state_ && water_scene_copy_ &&
        resident_water_draw_candidate(false,has_continuous_water,draw_detailed_water,
            has_paged_water,has_visible_water_pages,has_legacy_water))
        ++frame_metrics_.water_empty_passes_skipped;
    if (draw_resident_water) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(water_coverage_pipeline_state_.Get());
        command_list_->OMSetStencilRef(2U);
        if (has_continuous_water) {
            draw_continuous_water(false, false);
        } else if (has_paged_water) {
            for (const auto& [id, page] : water_pages_) {
                (void)id;
                if (!water_page_visible(page)) continue;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto indices = page.indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U, 2U, views);
                command_list_->IASetIndexBuffer(&indices);
                counted_draw_indexed(DrawPass::Water, page.index_count, 1U, 0U, 0, 0U);
                ++frame_metrics_.draw_calls;
                frame_metrics_.triangles += page.index_count / 3U;
            }
        } else {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                water_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                water_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = water_index_buffers_[0]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            counted_draw_indexed(DrawPass::Water, static_cast<UINT>(pending_water_.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += pending_water_.indices.size() / 3U;
        }
    }
    command_list_->OMSetStencilRef(1U);
    // Populate opaque building depth before expensive ground/road shading.
    // Authored colour draws move forward, optionally after their clip-only
    // depth prepass. Fallback instances keep their existing depth-only prepass
    // and colour ordering. All reuse the resident buffers and depth target.
    // Glass follows all opaque colour work; wind HDR v1 has no added prepass.
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 20U);
    const auto opaque_triangles_begin = frame_metrics_.triangles;
    if (opaque_buildings_first_) {
        if(building_depth_prepass_enabled_) draw_opaque_buildings(true);
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 50U);
        draw_opaque_buildings();
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 27U);
        draw_fallback_buildings(true);
        bind_terrain_constants(0U);
        bind_information(2U);
        if (road_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(road_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
        }
    } else {
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 50U);
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 28U);
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 29U);
        command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 27U);
    }
    frame_metrics_.scene_detail_triangles[0] = frame_metrics_.triangles - opaque_triangles_begin;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 21U);
    // Tree crowns hide much of the expensive terrain and their own leaves. Lay
    // their depth down first so both shade only what is actually visible.
    foliage_prepass_drawn_=foliage_prepass_enabled_ && opaque_buildings_first_ && resident_vegetation_mode_ &&
        metro_draw_vegetation(zoom_band) && !vegetation_color_draws_.empty() && road_texture_heap_;
    if(foliage_prepass_drawn_) {
        draw_resident_vegetation(vegetation_color_draws_,false,true);
        bind_terrain_constants(0U);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 43U);
    frame_metrics_.terrain_material_cache_enabled=terrain_material_cache_enabled_;
    frame_metrics_.terrain_material_cache_hit=false;
    frame_metrics_.terrain_material_cache_fill=false;
    frame_metrics_.terrain_material_cache_invalidated=false;
    frame_metrics_.terrain_material_cache_bytes=terrain_material_targets_[0] ?
        std::uint64_t(terrain_material_extent_.width)*terrain_material_extent_.height*40U : 0U;
    const bool material_cache_early_occluders=foliage_prepass_drawn_ || opaque_buildings_first_ && draw_buildings &&
        (authored_building_index_count_>0U || authored_building_tiles_visible_ ||
         !instance_batches_.empty() || (wind_hdr_v1_enabled_ && !pending_wind_hdr_v1_.legacy_geometry.indices.empty()));
    frame_metrics_.terrain_material_cache_early_occluders=material_cache_early_occluders;
    const bool material_cache_eligible=terrain_material_cache_enabled_ && terrain_material_pipelines_.size()==5U &&
        use_specialized_terrain && !underground_view_ && !material_cache_early_occluders &&
        !draw_disaster_water && !information_region_valid_ && information_view_strength_==0.0F &&
        static_cast<unsigned>(terrain_visualization_mode_)==0U;
    std::vector<std::uint64_t> material_key;
    if(material_cache_eligible) {
        // Dependency values are compared verbatim (including exact jittered
        // projection), never approximately or through a collision-prone hash.
        const auto word=[&](auto value) {
            if constexpr(sizeof(value)==4)material_key.push_back(std::bit_cast<std::uint32_t>(value));
            else material_key.push_back(std::bit_cast<std::uint64_t>(value));
        };
        const auto buffer=[&](const std::unique_ptr<Dx12Buffer>& value) {
            material_key.push_back(value ? value->native_resource()->GetGPUVirtualAddress() : 0U);
            material_key.push_back(value ? value->revision() : 0U);
        };
        const auto bounds=[&](const auto& value) {
            word(value.minimum_x);word(value.minimum_y);word(value.maximum_x);word(value.maximum_y);
        };
        material_key={scene_extent_.width,scene_extent_.height,terrain_seed_,static_cast<unsigned>(terrain_fixture_),
            road_texture_slices_,reinterpret_cast<std::uintptr_t>(road_texture_array_.Get()),
            draw_overview,draw_detailed_terrain,draw_detailed_water,draw_resident_water,
            has_continuous_water,draw_resident_water && has_paged_water,experimental_visible_water_};
        for(const auto value:camera_constants)word(value);
        for(const auto value:detail_camera_constants)word(value);
        // Material detail/mip thresholds, camera culling and packed cinema/
        // weather. Daylight, light matrices and animation clocks are excluded:
        // the complete lighting/shadow/water path still executes each frame.
        word(light_constants[31]);word(light_constants[126]);
        for(unsigned i=72U;i<80U;++i)word(light_constants[i]);
        word(camera_.world_height);word(draw_distance_scale_);
        word(visual_tuning_.get(VisualTuningId::DrawDistance));
        buffer(terrain_material_field_);material_key.push_back(terrain_material_field_hash_);
        const auto overview_key=[&](const GpuMetroOverview& value) {
            buffer(value.terrain_vertices);buffer(value.terrain_indices);buffer(value.terrain_visual);
            buffer(value.surface_water_vertices);buffer(value.surface_water_indices);buffer(value.surface_water_traffic);
            material_key.push_back(value.terrain_index_count);material_key.push_back(value.water_index_begin);
            material_key.push_back(value.surface_water_index_count);word(value.depth_separation);
            bounds(value.bounds);bounds(value.detail_ready_bounds);material_key.push_back(value.detail_pages_unrestricted);
        };
        overview_key(metro_ground_fallback_);overview_key(metro_overview_);
        bounds(ground_footprint.bounds);
        material_key.push_back(terrain_pages_.size());
        for(const auto& [id,page]:terrain_pages_) {
            (void)id;buffer(page.vertices);buffer(page.indices);buffer(page.visual_values);
            material_key.push_back(page.index_count);bounds(page.bounds);
        }
        // Water's depth/ownership prepass can expose or hide terrain, even
        // though water animation itself is evaluated after this cached stage.
        if(draw_resident_water && !has_continuous_water) {
            if(has_paged_water) {
                // Only actual depth-prepass draws can affect terrain pixels.
                // Empty/offscreen streamed pages must not invalidate the cache.
                for(const auto& [id,page]:water_pages_) {
                    (void)id;
                    if(!water_page_visible(page))continue;
                    buffer(page.vertices);buffer(page.indices);buffer(page.traffic);
                    material_key.push_back(page.index_count);bounds(page.bounds);
                }
            } else {
                material_key.push_back(water_revision_);
                buffer(water_vertex_buffers_[0]);buffer(water_index_buffers_[0]);buffer(water_traffic_buffers_[0]);
            }
        }
    }
    const bool material_was_valid=!terrain_material_cache_policy_.ready.empty();
    material_cache_action=terrain_material_cache_policy_.select(material_cache_eligible,material_key);
    frame_metrics_.terrain_material_cache_invalidated=material_was_valid &&
        material_cache_action!=TerrainMaterialCachePolicy::Action::Reuse;
    if(material_cache_action!=TerrainMaterialCachePolicy::Action::Fallback) {
        if(!ensure_terrain_material_cache())material_cache_action=TerrainMaterialCachePolicy::Action::Fallback;
        else {
            frame_metrics_.terrain_material_cache_bytes=std::uint64_t(scene_extent_.width)*scene_extent_.height*40U;
            if(material_cache_action==TerrainMaterialCachePolicy::Action::Reuse) {
                command_list_->SetGraphicsRootDescriptorTable(10U,descriptor_table_start(terrain_material_srv_heap_.Get()));
                frame_metrics_.terrain_material_cache_hit=true;
            } else {
                std::array<D3D12_RESOURCE_BARRIER,3> barriers{};
                std::array<D3D12_CPU_DESCRIPTOR_HANDLE,4> targets{};targets[0]=scene_rtv;
                auto rtv=terrain_material_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
                const auto stride=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
                for(unsigned i=0;i<3;++i) {
                    barriers[i].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    barriers[i].Transition={terrain_material_targets_[i].Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
                    targets[i+1]=rtv;rtv.ptr+=stride;
                }
                command_list_->ResourceBarrier(3U,barriers.data());
                command_list_->OMSetRenderTargets(4U,targets.data(),FALSE,&dsv);
                frame_metrics_.terrain_material_cache_fill=true;
            }
        }
    }
    bool atlas_active=false;
    D3D12_GPU_DESCRIPTOR_HANDLE atlas_table{};
    struct AtlasRange {
        const virtual_material_cache::TerrainRange* range;
        int level;
    };
    std::unordered_map<const virtual_material_cache::TerrainRanges*,std::vector<AtlasRange>> atlas_levels;
    std::uint64_t atlas_cached_triangles=0,atlas_fallback_triangles=0,atlas_union_ranges=0;
    unsigned atlas_fills=0,atlas_invalidated=0;
    std::array<std::uint64_t,6> atlas_rejections{};
    std::array<std::uint64_t,7> atlas_projection_rejections{};
    std::array<std::uint64_t,3> atlas_level_requests{},atlas_level_assigned{},atlas_level_ready{},atlas_level_hits{},atlas_level_missing{};
    std::array<double,5> atlas_cpu_ms{};
    std::chrono::steady_clock::time_point atlas_phase_start{};
    if(capture_path)atlas_phase_start=std::chrono::steady_clock::now();
    const auto mark_atlas_cpu=[&](unsigned phase) {
        if(!capture_path)return;
        const auto now=std::chrono::steady_clock::now();
        atlas_cpu_ms[phase]+=std::chrono::duration<double,std::milli>(now-atlas_phase_start).count();atlas_phase_start=now;
    };
    const auto expanded_virtual_bounds=[](const auto& range) {
        auto b=range.bounds;const double epsilon=virtual_material_atlas::bounds_epsilon(b);
        b.min_x-=epsilon;b.max_x+=epsilon;b.min_z-=epsilon;b.max_z+=epsilon;return b;
    };
    const bool terrain_lookup_view = virtual_material_enabled_ && virtual_material_pipelines_.size()==5 &&
        virtual_material_mip_pipeline_ && std::abs(camera_.center_x)<1.e7 && std::abs(camera_.center_y)<1.e7 &&
        use_specialized_terrain &&
        !underground_view_ && !draw_disaster_water && !information_region_valid_ && information_view_strength_==0.F &&
        static_cast<unsigned>(terrain_visualization_mode_)==0 &&
        std::isfinite(camera_.center_x) && std::isfinite(camera_.center_y);
    bool noise_prefix_eligible = terrain_lookup_view &&
        material_cache_action==TerrainMaterialCachePolicy::Action::Fallback;
    // The natural terrain's edited views repeatedly bake atlas tiles on UMA.
    // Keep the atlas for coastal views, where it reduced steady GPU time.
    const bool native_edited_terrain = native_edited_terrain_on_uma_ &&
        terrain_fixture_ == terrain::TerrainFixture::Natural && draw_detailed_terrain &&
        std::any_of(terrain_pages_.begin(),terrain_pages_.end(),[&](const auto& entry) {
            const auto& page = entry.second;
            return page.contains_edited_terrain && page.index_count>0 && ground_bounds_visible(page.bounds);
        });
    if(terrain_lookup_view && !native_edited_terrain && material_cache_action!=TerrainMaterialCachePolicy::Action::Fill)try {
        if(!virtual_atlas_)virtual_atlas_=std::make_unique<VirtualMaterialAtlasResources>();
        if(!virtual_atlas_->colors[0])virtual_atlas_->create(device_.Get());
        auto& atlas=*virtual_atlas_;
        // Doubling the tile size keeps a whole 1080p view inside the 256 slots.
        const double selected_base=virtual_material_atlas::select_base(
            camera_constants[18]*(virtual_material_screen_density_?2.:1.),atlas.plan.base_metres());
        if(selected_base!=atlas.plan.base_metres()) {
            for(const auto& slot:atlas.plan.slots)if(slot.ready)++atlas_invalidated;
            atlas.plan.set_base(selected_base);
        }
        std::vector<std::uint64_t> atlas_material_key{terrain_seed_,static_cast<unsigned>(terrain_fixture_),road_texture_slices_,
            reinterpret_cast<std::uintptr_t>(road_texture_array_.Get()),virtual_material_screen_density_?0U:terrain_material_field_hash_};
        const auto word=[&](auto value) {if constexpr(sizeof(value)==4)atlas_material_key.push_back(std::bit_cast<std::uint32_t>(value));
            else atlas_material_key.push_back(std::bit_cast<std::uint64_t>(value));};
        word(camera_constants[19]);word(light_constants[31]);
        // Bake uses the actual native material LOD/detail parameters. A zoom
        // invalidates old material before any new-base metadata is published.
        if(!virtual_material_screen_density_)word(camera_constants[18]);
        word(light_constants[126]);word(atlas.plan.base_metres());
        for(unsigned i=72;i<80;++i)word(light_constants[i]);
        // The field follows the camera; its content only changes with real edits.
        atlas_material_key.push_back(virtual_material_screen_density_ ? terrain_content_hash_ :
            (terrain_material_field_?terrain_material_field_->revision():0));
        if(atlas_material_key!=atlas.material_key) {
            for(unsigned i=0;i<atlas.plan.slots.size();++i) {
                if(atlas.plan.slots[i].ready)++atlas_invalidated;
                atlas.plan.invalidate(i);
            }
            atlas.material_key=std::move(atlas_material_key);
        }
        // Every level has texel >= base/interior and bake_stretch >= 1.
        // If even level zero exceeds the strict .18m material-fade bound,
        // no owner/range can pass virtual_material_projection's bake proof.
        // Base and material invalidations above still run; geometry keys and
        // seam ownership are revalidated before use when planning resumes.
        if(virtual_material_screen_density_ || selected_base/double(virtual_material_atlas::Layout::interior)<=.18) {
        const auto geometry_key=[&](virtual_material_atlas::Tile tile) {
            const double metres=atlas.plan.metres(tile.level),gutter=metres/8.;
            const double x0=tile.x*metres-gutter,z0=tile.z*metres-gutter,x1=x0+metres+2*gutter,z1=z0+metres+2*gutter;
            // Pages stream in and out over the same ground as the camera moves;
            // baked colour follows real edits, tracked per page just below.
            if(virtual_material_screen_density_)return std::vector<std::uint64_t>{1U};
            std::vector<std::uint64_t> key{draw_overview,draw_detailed_terrain,has_continuous_water,landscape_ready};
            const auto buffer=[&](const std::unique_ptr<Dx12Buffer>& v){key.push_back(v?v->native_resource()->GetGPUVirtualAddress():0);key.push_back(v?v->revision():0);};
            const auto bits=[&](auto value){if constexpr(sizeof(value)==4)key.push_back(std::bit_cast<std::uint32_t>(value));else key.push_back(std::bit_cast<std::uint64_t>(value));};
            bits(atlas.plan.base_metres());
            const auto bounds=[&](const auto& v){bits(v.minimum_x);bits(v.minimum_y);bits(v.maximum_x);bits(v.maximum_y);};
            const auto intersects=[&](const auto& b){return !(b.maximum_x<x0||b.minimum_x>x1||b.maximum_y<z0||b.minimum_y>z1);};
            // Ordered source identity/revision, including fallback ownership.
            // No camera matrices, previous pixel coordinates, or sun state.
            for(const auto& [id,page]:terrain_pages_) {
                (void)id;if(!draw_detailed_terrain || !intersects(page.bounds) ||
                    !page.vertices || !page.indices || !page.visual_values || !page.index_count)continue;
                const auto& ready=metro_ground_fallback_.detail_ready_bounds;
                if(!no_landscape_overview && !metro_ground_fallback_.detail_pages_unrestricted && metro_bounds_valid(ready) &&
                    (page.bounds.minimum_x<ready.minimum_x || page.bounds.maximum_x>ready.maximum_x ||
                     page.bounds.minimum_y<ready.minimum_y || page.bounds.maximum_y>ready.maximum_y))continue;
                buffer(page.vertices);buffer(page.indices);buffer(page.visual_values);key.push_back(page.index_count);bounds(page.bounds);
                key.push_back(page.source_version);key.push_back(page.geometry_version);key.push_back(page.visual_version);
            }
            const auto overview=[&](const GpuMetroOverview& v){
                if(!intersects(v.bounds))return;
                buffer(v.terrain_vertices);buffer(v.terrain_indices);buffer(v.terrain_visual);
                key.push_back(v.terrain_index_count);key.push_back(v.water_index_begin);bits(v.depth_separation);key.push_back(v.content_hash);
                // Ready-region bounds only select detailed pages above; they
                // are not shader material inputs. Hash actual accepted owners
                // rather than invalidating unrelated tiles on every stream commit.
            };
            overview(metro_ground_fallback_);overview(metro_overview_);return key;
        };
        if(virtual_material_screen_density_)for(const auto& [id,page]:terrain_pages_) {
            (void)id;
            const std::array<std::uint64_t,2> versions{page.source_version,page.visual_version};
            const auto [known,inserted]=virtual_density_page_versions_.try_emplace(
                std::pair{page.bounds.minimum_x,page.bounds.minimum_y},versions);
            if(inserted || known->second==versions)continue;
            known->second=versions;
            for(unsigned i=0;i<atlas.plan.slots.size();++i) {
                const auto& slot=atlas.plan.slots[i];
                if(!slot.ready)continue;
                const double metres=atlas.plan.metres(slot.tile.level),gutter=metres/8.;
                const double x0=slot.tile.x*metres-gutter,z0=slot.tile.z*metres-gutter;
                if(page.bounds.maximum_x<x0 || page.bounds.minimum_x>x0+metres+2*gutter ||
                    page.bounds.maximum_y<z0 || page.bounds.minimum_y>z0+metres+2*gutter)continue;
                atlas.plan.invalidate(i);++atlas_invalidated;
            }
        }
        for(unsigned i=0;i<atlas.plan.slots.size();++i) {
            const auto& slot=atlas.plan.slots[i];
            if(slot.ready && slot.geometry_key!=geometry_key(slot.tile)){atlas.plan.invalidate(i);++atlas_invalidated;}
        }
        mark_atlas_cpu(0);
        std::vector<virtual_material_atlas::TileRequest> requests;
        struct RequestHash {
            std::size_t operator()(const virtual_material_atlas::Tile& tile) const noexcept {
                const auto x=std::uint64_t(std::uint32_t(tile.x)),z=std::uint64_t(std::uint32_t(tile.z));
                return std::size_t((x*0x9e3779b97f4a7c15ULL)^(z*0xbf58476d1ce4e5b9ULL)^tile.level);
            }
        };
        std::unordered_map<virtual_material_atlas::Tile,std::size_t,RequestHash> request_indices;
        std::vector<std::size_t> request_order;
        std::size_t request_sequence=0;
        const auto add_request=[&](virtual_material_atlas::Tile tile,double priority) {
            const auto occurrence=request_sequence++;
            const auto [entry,inserted]=request_indices.try_emplace(tile,requests.size());
            if(inserted){requests.push_back({tile,priority});request_order.push_back(occurrence);}
            else if(priority>requests[entry->second].priority) {
                requests[entry->second].priority=priority;request_order[entry->second]=occurrence;
            }
        };
        struct MaterialOwner {
            const virtual_material_cache::TerrainRanges* ranges;
            virtual_material_cache::BoundsXZ bounds;
            unsigned priority;
        };
        std::vector<MaterialOwner> material_owners;
        const auto add_owner=[&](const auto& source,unsigned priority) {
            material_owners.push_back({&source.virtual_ranges,{source.bounds.minimum_x,source.bounds.minimum_y,
                source.bounds.maximum_x,source.bounds.maximum_y},priority});
        };
        // Match the bake's actual source inclusion and stencil precedence.
        if(draw_detailed_terrain && terrain_debug_mode_!=terrain::TerrainMaterialDebugMode::OverviewAlbedo)
            for(const auto& [id,page]:terrain_pages_) {
                (void)id;if(!page.vertices || !page.indices || !page.visual_values || !page.index_count)continue;
                const auto& ready=metro_ground_fallback_.detail_ready_bounds;
                if(!no_landscape_overview && !metro_ground_fallback_.detail_pages_unrestricted && metro_bounds_valid(ready) &&
                    (page.bounds.minimum_x<ready.minimum_x || page.bounds.maximum_x>ready.maximum_x ||
                     page.bounds.minimum_y<ready.minimum_y || page.bounds.maximum_y>ready.maximum_y))continue;
                add_owner(page,0);
            }
        if(draw_overview && !no_landscape_overview && (!terrain::terrain_fixture_is_japan(terrain_fixture_) || !landscape_ready) &&
            metro_ground_fallback_.terrain_vertices && metro_ground_fallback_.terrain_indices &&
            metro_ground_fallback_.terrain_visual && metro_ground_fallback_.terrain_index_count)
            add_owner(metro_ground_fallback_,1);
        if(draw_overview && !no_landscape_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
            metro_overview_.terrain_visual && metro_overview_.terrain_index_count)add_owner(metro_overview_,2);
        std::vector<const virtual_material_cache::Coverage*> owner_coverage;
        owner_coverage.reserve(material_owners.size());
        for(const auto& owner:material_owners)owner_coverage.push_back(owner.ranges->coverage.get());
        std::vector<virtual_material_cache::SeamGraphOwner> seam_owners;seam_owners.reserve(material_owners.size());
        for(const auto& owner:material_owners)seam_owners.push_back({owner.ranges->coverage,owner.bounds,owner.priority});
        const bool seam_graph_rebuilt=atlas.seam_graph.update(seam_owners);
        const auto& owner_neighbours=atlas.seam_graph.neighbours();
        if(capture_path) {
            std::size_t links=0;
            for(const auto& neighbours:owner_neighbours)for(const int neighbour:neighbours)links+=neighbour>=0;
            core::log_format(core::LogLevel::Info,"Virtual material seam graph: owners={} compatible_edges={} rebuilt={}",material_owners.size(),links/2,seam_graph_rebuilt);
        }
        if(capture_path)core::log_format(core::LogLevel::Info,"Virtual material physical base={} camera_height={} material_detail={}",
            atlas.plan.base_metres(),camera_constants[18],light_constants[126]);
        const auto projection_frame=virtual_material_cache::prepare_projection(camera_constants,scene_extent_.width,scene_extent_.height);
        const auto collect=[&](const virtual_material_cache::TerrainRanges& ranges,double source_priority) {
            const auto owner=std::find_if(material_owners.begin(),material_owners.end(),
                [&](const MaterialOwner& item){return item.ranges==&ranges;});
            if(!ranges.valid || owner==material_owners.end() ||
                (!virtual_material_screen_density_ && (!ranges.coverage || !ranges.coverage->valid))) {
                atlas_rejections[1]+=ranges.ranges.size();return;
            }
            for(const auto& range:ranges.ranges) {
                auto eligibility=range;
                eligibility.may_water=!virtual_material_cache::dry_with_field_proof(range,
                    metro_ground_fallback_.virtual_ranges.field_dry,metro_ground_fallback_.virtual_ranges.field_hash,
                    terrain_material_field_hash_);
                if(eligibility.may_water && atlas.local_dry_hash==terrain_material_field_hash_) {
                    const auto dry_bounds=expanded_virtual_bounds(range);
                    eligibility.may_water=!atlas.local_dry.dry(dry_bounds.min_x,dry_bounds.min_z,
                        dry_bounds.max_x,dry_bounds.max_z,range.mesh_dry);
                }
                if(eligibility.may_water){++atlas_rejections[0];continue;}
                if(!eligibility.material_safe){++atlas_rejections[1];continue;}
                // Reject only a wholly outside finite AABB in front of the
                // near plane. Homogeneous tests avoid division by uncertain W.
                // This is cache eligibility only; native fallback still draws.
                const auto b=expanded_virtual_bounds(range);
                const auto owner_index=static_cast<std::size_t>(owner-material_owners.begin());

                bool left=true,right=true,top=true,bottom=true,certain=true;
                for(double x:{b.min_x,b.max_x})for(double z:{b.min_z,b.max_z})for(double y:{range.min_y,range.max_y}) {
                    const double px=x-camera_constants[16],pz=z-camera_constants[17];
                    const double w=camera_constants[12]*px+camera_constants[13]*y+camera_constants[14]*pz+camera_constants[15];
                    const double qx=camera_constants[0]*px+camera_constants[1]*y+camera_constants[2]*pz+camera_constants[3];
                    const double qy=camera_constants[4]*px+camera_constants[5]*y+camera_constants[6]*pz+camera_constants[7];
                    if(!std::isfinite(w)||!std::isfinite(qx)||!std::isfinite(qy)||w<=.001){certain=false;continue;}
                    left&=qx< -1.05*w;right&=qx>1.05*w;bottom&=qy< -1.05*w;top&=qy>1.05*w;
                }
                if(certain && (left||right||top||bottom)){++atlas_rejections[4];continue;}
                unsigned projection_rejection=0;
                const int level=virtual_material_cache::choose_level(eligibility,projection_frame,
                    capture_path?&projection_rejection:nullptr,atlas.plan.base_metres(),virtual_material_screen_density_);
                if(level<0){++atlas_rejections[2];if(capture_path)++atlas_projection_rejections[projection_rejection];continue;}
                // Offscreen or undersampled ranges cannot consume this atlas.
                // Defer seam traversal until those gates pass; preserve both
                // original coverage proofs for every surviving range.
                using SupportProof=decltype(virtual_material_cache::union_supports(owner_coverage,owner_neighbours,
                    owner_index,b,atlas.plan.filter_radius(0)));
                const auto base_support=virtual_material_screen_density_ ? SupportProof{} :
                    virtual_material_cache::union_supports(owner_coverage,owner_neighbours,
                    owner_index,b,atlas.plan.filter_radius(0));
                if(!virtual_material_screen_density_ && !base_support.valid){++atlas_rejections[1];continue;}
                const double metres=atlas.plan.metres(static_cast<unsigned>(level));
                // Max anis8 support is 24 base texels; reserve 8 more for
                // bilinear/mip/raster error. Never borrow coverage across owners.
                const double filter_radius=atlas.plan.filter_radius(static_cast<unsigned>(level));
                const auto support_owners=level==0 || virtual_material_screen_density_ ? base_support :
                    virtual_material_cache::union_supports(owner_coverage,owner_neighbours,owner_index,b,filter_radius);
                if(!virtual_material_screen_density_ && !support_owners.valid) {++atlas_rejections[1];continue;}
                const virtual_material_cache::BoundsXZ support{b.min_x-filter_radius,b.min_z-filter_radius,
                    b.max_x+filter_radius,b.max_z+filter_radius};
                const bool conflicting_owner=!virtual_material_screen_density_ && std::any_of(material_owners.begin(),material_owners.end(),
                    [&](const MaterialOwner& other) {
                        const auto other_index=static_cast<std::size_t>(&other-material_owners.data());
                        if(support_owners.contains(other_index) || other.priority>owner->priority)return false;
                        return !(other.bounds.max_x<support.min_x || other.bounds.min_x>support.max_x ||
                            other.bounds.max_z<support.min_z || other.bounds.min_z>support.max_z);
                    });
                if(!virtual_material_screen_density_ && conflicting_owner){++atlas_rejections[1];continue;}
                const auto x0=virtual_material_atlas::Atlas::coordinate(b.min_x,level,atlas.plan.base_metres()),x1=virtual_material_atlas::Atlas::coordinate(b.max_x,level,atlas.plan.base_metres()),
                    z0=virtual_material_atlas::Atlas::coordinate(b.min_z,level,atlas.plan.base_metres()),z1=virtual_material_atlas::Atlas::coordinate(b.max_z,level,atlas.plan.base_metres());
                if(!x0||!x1||!z0||!z1 || !atlas.plan.in_metadata_window(b,level,camera_.center_x,camera_.center_y) ||
                    std::int64_t(*x1)-*x0>16 || std::int64_t(*z1)-*z0>16){++atlas_rejections[3];continue;}
                atlas_levels[&ranges].push_back({&range,level});
                if(support_owners.count>1)++atlas_union_ranges;
                for(int z=*z0;z<=*z1;++z)for(int x=*x0;x<=*x1;++x) {
                    const double dx=(x+.5)*metres-camera_.center_x,dz=(z+.5)*metres-camera_.center_y;
                    add_request({x,z,unsigned(level)},source_priority/(metres*metres+dx*dx+dz*dz));
                }
            }
        };
        if(draw_detailed_terrain)for(const auto& [id,page]:terrain_pages_) {
            (void)id;if(ground_bounds_visible(page.bounds))collect(page.virtual_ranges,4.);
        }
        if(draw_overview && !no_landscape_overview){collect(metro_ground_fallback_.virtual_ranges,2.);collect(metro_overview_.virtual_ranges,1.);}
        // Same order as stable_sort(all occurrences)+first unique occurrence,
        // including ties after a tile's priority increases in a later range.
        std::vector<std::size_t> ranked(requests.size());
        for(std::size_t i=0;i<ranked.size();++i)ranked[i]=i;
        std::sort(ranked.begin(),ranked.end(),[&](std::size_t a,std::size_t b) {
            return requests[a].priority!=requests[b].priority ? requests[a].priority>requests[b].priority : request_order[a]<request_order[b];
        });
        std::vector<virtual_material_atlas::TileRequest> sorted_requests;sorted_requests.reserve(requests.size());
        for(const auto i:ranked)sorted_requests.push_back(requests[i]);
        requests.swap(sorted_requests);
        if(capture_path)for(const auto& request:requests)++atlas_level_requests[request.tile.level];
        mark_atlas_cpu(1);
        const auto fills=atlas.plan.plan(requests,virtual_material_screen_density_?2U:VirtualMaterialAtlasResources::fill_budget());
        atlas.prepare(frame_index_,camera_.center_x,camera_.center_y);
        atlas_table=descriptor_table_start(atlas.srv[frame_index_].Get());
        mark_atlas_cpu(2);
        for(const auto slot: fills) {
            const auto tile=atlas.plan.slots[slot].tile;
            const double metres=atlas.plan.metres(tile.level),gutter=metres/8.;
            const double tile_min_x=tile.x*metres-gutter,tile_min_z=tile.z*metres-gutter;
            const double tile_max_x=tile_min_x+metres+2*gutter,tile_max_z=tile_min_z+metres+2*gutter;
            const auto draw_tile_geometry=[&](const virtual_material_cache::TerrainRanges& ranges,UINT count,UINT first) {
                if(!ranges.valid){counted_draw_indexed(DrawPass::Terrain, count,1,first,0,0);return;}
                UINT pending_first=0,pending_count=0;
                const auto flush=[&](){if(pending_count)counted_draw_indexed(DrawPass::Terrain, pending_count,1,pending_first,0,0);};
                for(const auto& range:ranges.ranges) {
                    if(range.first<first || std::uint64_t(range.first)+range.count>std::uint64_t(first)+count)continue;
                    const auto& b=range.bounds;
                    const bool intersects=!(b.max_x<tile_min_x||b.min_x>tile_max_x||b.max_z<tile_min_z||b.min_z>tile_max_z);
                    if(!intersects){flush();pending_count=0;continue;}
                    if(pending_count && pending_first+pending_count!=range.first){flush();pending_count=0;}
                    if(!pending_count)pending_first=range.first;
                    pending_count+=range.count;
                }
                flush();
            };
            // All fallible CPU work is completed before transitioning this tile.
            auto publication_key=geometry_key(tile);
            command_list_->SetGraphicsRootConstantBufferView(11,atlas.constants[frame_index_]->GetGPUVirtualAddress()+(slot+3)*256);
            atlas.transition(command_list_.Get(),unsigned(slot),0,true);
            const auto rt=atlas.targets(unsigned(slot),0);const auto vd=atlas.dsv->GetCPUDescriptorHandleForHeapStart();
            const float black[4]={0,0,0,1};
            const std::array<float,4> up=VirtualMaterialAtlasResources::compact()?std::array<float,4>{.5F,.5F,0,1}:
                VirtualMaterialAtlasResources::packed_normal()?std::array<float,4>{.5F,1,.5F,0}:std::array<float,4>{0,1,0,0};
            command_list_->ClearRenderTargetView(rt[0],black,0,nullptr);command_list_->ClearRenderTargetView(rt[1],up.data(),0,nullptr);
            command_list_->ClearDepthStencilView(vd,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,1,0,0,nullptr);
            command_list_->OMSetRenderTargets(2,rt.data(),FALSE,&vd);
            const D3D12_VIEWPORT vv{0,0,float(atlas.extent),float(atlas.extent),0,1};const D3D12_RECT vs{0,0,LONG(atlas.extent),LONG(atlas.extent)};
            command_list_->RSSetViewports(1,&vv);command_list_->RSSetScissorRects(1,&vs);command_list_->OMSetStencilRef(1U);
    // Reference diagnostic only: compare the same material with residency
    // excluded. Production always preserves edited/detail terrain ownership.
    if (!underground_view_ && draw_detailed_terrain &&
        terrain_debug_mode_ != terrain::TerrainMaterialDebugMode::OverviewAlbedo) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(virtual_material_pipelines_.at(terrain_detail_pipeline_state_.Get()).bake.Get());
        for (const auto& [id, page] : terrain_pages_) {
            (void)id;
            if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U) continue;
            if(page.bounds.maximum_x<tile_min_x || page.bounds.minimum_x>tile_max_x ||
                page.bounds.maximum_y<tile_min_z || page.bounds.minimum_y>tile_max_z)continue;

            const auto& ready = metro_ground_fallback_.detail_ready_bounds;
            if (!no_landscape_overview && !metro_ground_fallback_.detail_pages_unrestricted && metro_bounds_valid(ready) &&
                (page.bounds.minimum_x < ready.minimum_x || page.bounds.maximum_x > ready.maximum_x ||
                 page.bounds.minimum_y < ready.minimum_y || page.bounds.maximum_y > ready.maximum_y)) continue;
            const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
                page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view = page.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0, 2, vertex_views);
            command_list_->IASetIndexBuffer(&index_view);
            draw_tile_geometry(page.virtual_ranges,page.index_count,0);
        }
    }
    // The adaptive landscape owns ground before the broad overview. Its local
    // refinement follows the camera, instead of exposing an old overview plane.
    if (!underground_view_ && draw_overview && !no_landscape_overview &&
        (!terrain::terrain_fixture_is_japan(terrain_fixture_) || !landscape_ready) &&
        metro_ground_fallback_.terrain_vertices &&
        metro_ground_fallback_.terrain_indices && metro_ground_fallback_.terrain_visual &&
        metro_ground_fallback_.terrain_index_count > 0U) {
        bind_terrain_constants(2U);
        command_list_->OMSetStencilRef(4U);
        command_list_->SetPipelineState(virtual_material_pipelines_.at(terrain_fallback_pipeline_state_.Get()).bake.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_ground_fallback_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_ground_fallback_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_ground_fallback_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        draw_tile_geometry(metro_ground_fallback_.virtual_ranges,metro_ground_fallback_.water_index_begin,0);
        // The atlas stores land material only; native water retains its own pass.

    }
    if (!underground_view_ && draw_overview && !no_landscape_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
        metro_overview_.terrain_visual && metro_overview_.terrain_index_count > 0U) {
        bind_terrain_constants(1U);
        command_list_->OMSetStencilRef(8U);
        // A real-depth backdrop only where resident terrain did not claim the
        // pixel. Coarse hills cannot occlude roads on the finer resident mesh.
        command_list_->SetPipelineState(virtual_material_pipelines_.at(terrain_overview_pipeline_state_.Get()).bake.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_overview_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        draw_tile_geometry(metro_overview_.virtual_ranges,metro_overview_.water_index_begin,0);
        // Water cannot overwrite cached land or contaminate its mip footprint.

    }

            atlas.transition(command_list_.Get(),unsigned(slot),0,false);
            for(unsigned mip=1;mip<3;++mip) {
                atlas.transition(command_list_.Get(),unsigned(slot),mip,true);
                const auto mr=atlas.targets(unsigned(slot),mip);command_list_->OMSetRenderTargets(2,mr.data(),FALSE,nullptr);
                const UINT e=atlas.extent>>mip;const D3D12_VIEWPORT mv{0,0,float(e),float(e),0,1};const D3D12_RECT ms{0,0,LONG(e),LONG(e)};
                command_list_->RSSetViewports(1,&mv);command_list_->RSSetScissorRects(1,&ms);
                auto source=atlas_table;source.ptr+=UINT64(3+(slot*2+mip-1)*3)*atlas.srv_stride;
                command_list_->SetGraphicsRootDescriptorTable(10,source);command_list_->SetPipelineState(virtual_material_mip_pipeline_.Get());
                command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);counted_draw(DrawPass::Terrain, 3,1,0,0);
                atlas.transition(command_list_.Get(),unsigned(slot),mip,false);
            }
            atlas.plan.publish(slot,std::move(publication_key));++atlas_fills;
        }
        // Scene restoration precedes any further Map/allocation failure.
        command_list_->OMSetRenderTargets(1,&scene_rtv,FALSE,&dsv);
        command_list_->RSSetViewports(1,&viewport);command_list_->RSSetScissorRects(1,&scissor);
        command_list_->OMSetStencilRef(1U);bind_terrain_constants(0U);
        // Constants are identical; newly recorded fills publish only metadata.
        // GPU reads follow the RT->SRV barriers on this same direct queue.
        if(!fills.empty())atlas.prepare(frame_index_,camera_.center_x,camera_.center_y);
        atlas_active=material_cache_action==TerrainMaterialCachePolicy::Action::Fallback;
        if(capture_path)for(const auto& slot:atlas.plan.slots)if(slot.assigned) {
            ++atlas_level_assigned[slot.tile.level];if(slot.ready)++atlas_level_ready[slot.tile.level];
        }
        mark_atlas_cpu(3);
        } else mark_atlas_cpu(0);
    } catch(const std::exception& error) {
        command_list_->OMSetRenderTargets(1,&scene_rtv,FALSE,&dsv);
        command_list_->RSSetViewports(1,&viewport);command_list_->RSSetScissorRects(1,&scissor);
        command_list_->OMSetStencilRef(1U);bind_terrain_constants(0U);
        virtual_material_enabled_=false;atlas_active=false;noise_prefix_eligible=false;
        core::log_format(core::LogLevel::Warning,"Virtual resident unavailable; original retained: {}",error.what());
    }
    if(noise_prefix_eligible && virtual_atlas_ && virtual_atlas_->small_noise && virtual_atlas_->small_noise->enabled &&
        virtual_atlas_->small_noise->generate)try {
        auto& noise=*virtual_atlas_->small_noise;
        if(!noise.targets[0])noise.create(device_.Get());
        if(noise.policy.needs_fill(camera_.center_x,camera_.center_y,terrain_seed_))
            noise.policy.begin_fill(camera_.center_x,camera_.center_y,terrain_seed_);
        noise.prepare(frame_index_);
        command_list_->SetGraphicsRootConstantBufferView(11,noise.constants[frame_index_]->GetGPUVirtualAddress());
        if(noise.policy.filling) {
            const unsigned end_row=noise.policy.fill_end();
            noise.transition(command_list_.Get(),true);
            const D3D12_VIEWPORT nv{0,0,float(noise.policy.extent),float(noise.policy.extent),0,1};
            const D3D12_RECT ns{0,LONG(noise.policy.next_row),LONG(noise.policy.extent),LONG(end_row)};
            const auto rt=noise.rtv->GetCPUDescriptorHandleForHeapStart();
            command_list_->RSSetViewports(1,&nv);command_list_->RSSetScissorRects(1,&ns);
            command_list_->OMSetRenderTargets(2,&rt,TRUE,nullptr);
            command_list_->SetPipelineState(noise.generate.Get());
            command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            counted_draw(DrawPass::Terrain, 3,1,0,0);
            noise.transition(command_list_.Get(),false);
            noise.policy.complete_rows(end_row);
        }
        command_list_->OMSetRenderTargets(1,&scene_rtv,FALSE,&dsv);
        command_list_->RSSetViewports(1,&viewport);command_list_->RSSetScissorRects(1,&scissor);
        command_list_->OMSetStencilRef(1U);bind_terrain_constants(0U);
        small_noise_active=noise.policy.ready;
    } catch(const std::exception& error) {
        command_list_->OMSetRenderTargets(1,&scene_rtv,FALSE,&dsv);
        command_list_->RSSetViewports(1,&viewport);command_list_->RSSetScissorRects(1,&scissor);
        command_list_->OMSetStencilRef(1U);bind_terrain_constants(0U);
        virtual_atlas_->small_noise->enabled=false;
        core::log_format(core::LogLevel::Warning,"Small noise resource unavailable; native fallback retained: {}",error.what());
    }
    const auto bind_small_noise=[&]() {
        if(!small_noise_active)return;
        auto& noise=*virtual_atlas_->small_noise;
        command_list_->SetGraphicsRootDescriptorTable(10,descriptor_table_start(noise.srv.Get()));
        command_list_->SetGraphicsRootConstantBufferView(11,noise.constants[frame_index_]->GetGPUVirtualAddress());
    };
    bind_small_noise();
    if(capture_path)core::log_format(core::LogLevel::Info,"Small noise capture selected={} bytes={} next_row={}",small_noise_active,
        virtual_atlas_ && virtual_atlas_->small_noise && virtual_atlas_->small_noise->targets[0]?TerrainSmallNoisePrefixPolicy::allocation_bytes:0,
        virtual_atlas_ && virtual_atlas_->small_noise?virtual_atlas_->small_noise->policy.next_row:0);
    // Atlas prewarming may replace t12..14 even though this frame renders
    // the exact screen cache. Restore on both success and exception paths.
    if(material_cache_action==TerrainMaterialCachePolicy::Action::Reuse)
        command_list_->SetGraphicsRootDescriptorTable(10U,descriptor_table_start(terrain_material_srv_heap_.Get()));
    const auto draw_virtual_ranges=[&](ID3D12PipelineState* generic,const virtual_material_cache::TerrainRanges& ranges,UINT count,UINT first) {
        if(!atlas_active || !ranges.valid) {
            if(virtual_material_enabled_ && material_cache_action==TerrainMaterialCachePolicy::Action::Fallback)atlas_fallback_triangles+=count/3;
            counted_draw_indexed(DrawPass::Terrain, count,1,first,0,0);return;
        }
        const auto route_start=capture_path?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        auto& atlas=*virtual_atlas_;unsigned submissions=0;
        UINT pending_first=0,pending_count=0;int pending_level=-2;
        const auto flush=[&]() {
            if(!pending_count)return;
            if(pending_level>=0) {
                command_list_->SetPipelineState(virtual_material_pipelines_.at(generic).read.Get());
                command_list_->SetGraphicsRootDescriptorTable(10,atlas_table);
                command_list_->SetGraphicsRootConstantBufferView(11,atlas.constants[frame_index_]->GetGPUVirtualAddress()+pending_level*256);
                atlas_cached_triangles+=pending_count/3;
            } else {
                command_list_->SetPipelineState(select_terrain_pipeline(generic));
                bind_small_noise();
                atlas_fallback_triangles+=pending_count/3;
            }
            counted_draw_indexed(DrawPass::Terrain, pending_count,1,pending_first,0,0);++submissions;
        };
        const auto append = [&](UINT begin, UINT length, int level) {
            if (length == 0) return;
            if (pending_count && level != pending_level) { flush(); pending_count = 0; }
            if (!pending_count) { pending_first = begin; pending_level = level; }
            pending_count += length;
        };
        // Eligibility was collected in original index order. Only check
        // resident tiles for those ranges and submit the gaps as native draws.
        const auto end = std::uint64_t(first) + count;
        UINT next = first;
        if (const auto eligible = atlas_levels.find(&ranges); eligible != atlas_levels.end()) {
            for (const auto& [entry, level] : eligible->second) {
                const auto& range = *entry;
                if (range.first < first || std::uint64_t(range.first) + range.count > end) continue;
                if (!atlas.plan.ready_level(expanded_virtual_bounds(range), level)) {
                    ++atlas_rejections[5];
                    if (capture_path) ++atlas_level_missing[level];
                    continue;
                }
                if (capture_path) ++atlas_level_hits[level];
                append(next, range.first - next, -1);
                append(range.first, range.count, level);
                next = range.first + range.count;
            }
        }
        append(next, static_cast<UINT>(end - next), -1);
        flush();if(submissions>1)frame_metrics_.draw_calls+=submissions-1;
        if(capture_path)atlas_cpu_ms[4]+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-route_start).count();
        // Later water/overlay draws must see the native bindings again.
        command_list_->SetPipelineState(select_terrain_pipeline(generic));
        bind_small_noise();
    };
    // Reference diagnostic only: compare the same material with residency
    // excluded. Production always preserves edited/detail terrain ownership.
    if (!underground_view_ && draw_detailed_terrain &&
        terrain_debug_mode_ != terrain::TerrainMaterialDebugMode::OverviewAlbedo) {
        bind_terrain_constants(0U);
        command_list_->SetPipelineState(select_terrain_pipeline(terrain_detail_pipeline_state_.Get()));
        const auto& terrain_page_ready_bounds = metro_ground_fallback_.detail_ready_bounds;
        const auto* restricted_bounds = !no_landscape_overview && !metro_ground_fallback_.detail_pages_unrestricted &&
            metro_bounds_valid(terrain_page_ready_bounds) ? &terrain_page_ready_bounds : nullptr;
        // A material-cache fill has four render targets; the visibility helper
        // restores the single scene target after reading depth.
        const bool terrain_gpu_drawn = !atlas_active && material_cache_action != TerrainMaterialCachePolicy::Action::Fill &&
            draw_road_pages_gpu(camera_constants,
            select_terrain_pipeline(terrain_detail_pipeline_state_.Get()), scene_rtv, dsv, true, restricted_bounds);
        if (!terrain_gpu_drawn) for (const auto& [id, page] : terrain_pages_) {
            (void)id;
            if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U) continue;
            if (!ground_bounds_visible(page.bounds)) continue;
            const auto& ready = metro_ground_fallback_.detail_ready_bounds;
            if (!no_landscape_overview && !metro_ground_fallback_.detail_pages_unrestricted && metro_bounds_valid(ready) &&
                (page.bounds.minimum_x < ready.minimum_x || page.bounds.maximum_x > ready.maximum_x ||
                 page.bounds.minimum_y < ready.minimum_y || page.bounds.maximum_y > ready.maximum_y)) continue;
            const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
                page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
                page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view = page.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0, 2, vertex_views);
            command_list_->IASetIndexBuffer(&index_view);
            draw_virtual_ranges(terrain_detail_pipeline_state_.Get(),page.virtual_ranges,page.index_count,0);
            ++frame_metrics_.draw_calls; ++frame_metrics_.visible_terrain_pages; ++frame_metrics_.detailed_terrain_draws;
            frame_metrics_.triangles += page.index_count / 3U;
        }
    }
    // The adaptive landscape owns ground before the broad overview. Its local
    // refinement follows the camera, instead of exposing an old overview plane.
    if (!underground_view_ && draw_overview && !no_landscape_overview &&
        (!terrain::terrain_fixture_is_japan(terrain_fixture_) || !landscape_ready) &&
        metro_ground_fallback_.terrain_vertices &&
        metro_ground_fallback_.terrain_indices && metro_ground_fallback_.terrain_visual &&
        metro_ground_fallback_.terrain_index_count > 0U) {
        bind_terrain_constants(2U);
        command_list_->OMSetStencilRef(4U);
        command_list_->SetPipelineState(select_terrain_pipeline(terrain_fallback_pipeline_state_.Get()));
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_ground_fallback_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_ground_fallback_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_ground_fallback_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        draw_virtual_ranges(terrain_fallback_pipeline_state_.Get(),metro_ground_fallback_.virtual_ranges,metro_ground_fallback_.water_index_begin,0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.overview_terrain_draws;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_ground_fallback_.terrain_index_count / 3U;
        if (!has_continuous_water && metro_ground_fallback_.water_index_begin < metro_ground_fallback_.terrain_index_count) {
            bind_terrain_constants(0U);
            command_list_->OMSetStencilRef(2U);
            command_list_->SetPipelineState(select_terrain_pipeline(terrain_water_pipeline_state_.Get()));
            counted_draw_indexed(DrawPass::Terrain, metro_ground_fallback_.terrain_index_count -
                metro_ground_fallback_.water_index_begin, 1, metro_ground_fallback_.water_index_begin, 0, 0);
            ++frame_metrics_.draw_calls;
            command_list_->OMSetStencilRef(1U);
        }
    }
    if (!underground_view_ && draw_overview && !no_landscape_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
        metro_overview_.terrain_visual && metro_overview_.terrain_index_count > 0U) {
        bind_terrain_constants(1U);
        command_list_->OMSetStencilRef(8U);
        // A real-depth backdrop only where resident terrain did not claim the
        // pixel. Coarse hills cannot occlude roads on the finer resident mesh.
        command_list_->SetPipelineState(select_terrain_pipeline(terrain_overview_pipeline_state_.Get()));
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_overview_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        draw_virtual_ranges(terrain_overview_pipeline_state_.Get(),metro_overview_.virtual_ranges,metro_overview_.water_index_begin,0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.overview_terrain_draws;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_overview_.terrain_index_count / 3U;
        if (metro_overview_.water_index_begin < metro_overview_.terrain_index_count) {
            // Resident water owns its pixels even before its transparent pass.
            // This layer supplies only the not-yet-resident water surface.
            bind_terrain_constants(0U);
            command_list_->OMSetStencilRef(2U);
            command_list_->SetPipelineState(select_terrain_pipeline(terrain_water_pipeline_state_.Get()));
            counted_draw_indexed(DrawPass::Terrain, metro_overview_.terrain_index_count -
                metro_overview_.water_index_begin, 1, metro_overview_.water_index_begin, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.overview_terrain_draws;
            command_list_->OMSetStencilRef(1U);
        }
    }
    command_list_->OMSetStencilRef(1U);
    if(material_cache_action==TerrainMaterialCachePolicy::Action::Fill) {
        command_list_->OMSetRenderTargets(1U,&scene_rtv,FALSE,&dsv);
        std::array<D3D12_RESOURCE_BARRIER,3> barriers{};
        for(unsigned i=0;i<3;++i) {
            barriers[i].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barriers[i].Transition={terrain_material_targets_[i].Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        }
        command_list_->ResourceBarrier(3U,barriers.data());
        terrain_material_cache_policy_.published(material_key);
    }
    if(capture_path) core::log_format(core::LogLevel::Info,
        "Terrain material capture: enabled={} hit={} fill={} bytes={}", terrain_material_cache_enabled_,
        frame_metrics_.terrain_material_cache_hit, frame_metrics_.terrain_material_cache_fill,
        frame_metrics_.terrain_material_cache_bytes);
    if(capture_path)core::log_format(core::LogLevel::Info,
        "Virtual range rejection: water={} geometry={} sampling={} window={} viewport={} missing={} field_dry={} field_hash_match={}",
        atlas_rejections[0],atlas_rejections[1],atlas_rejections[2],atlas_rejections[3],atlas_rejections[4],atlas_rejections[5],
        metro_ground_fallback_.virtual_ranges.field_dry,metro_ground_fallback_.virtual_ranges.field_hash==terrain_material_field_hash_);
    if(capture_path) {
        for(unsigned level=0;level<3;++level)core::log_format(core::LogLevel::Info,
            "Virtual level {}: unique_requests={} assigned={} ready={} cached_ranges={} missing_ranges={}",level,
            atlas_level_requests[level],atlas_level_assigned[level],atlas_level_ready[level],atlas_level_hits[level],atlas_level_missing[level]);
        core::log_format(core::LogLevel::Info,
            "Virtual projection rejection: input={} nearplane={} invalid_norm={} determinant={} density={} mip_footprint={}",
            atlas_projection_rejections[1],atlas_projection_rejections[2],atlas_projection_rejections[3],
            atlas_projection_rejections[4],atlas_projection_rejections[5],atlas_projection_rejections[6]);
        core::log_format(core::LogLevel::Info,
            "Virtual CPU capture ms: key={} collect_dedup_sort={} plan_prepare={} bake_record={} native_route={}",
            atlas_cpu_ms[0],atlas_cpu_ms[1],atlas_cpu_ms[2],atlas_cpu_ms[3],atlas_cpu_ms[4]);
    }
    if(capture_path)core::log_format(core::LogLevel::Info,"Virtual material union-supported ranges={}",atlas_union_ranges);
    frame_metrics_.virtual_material_selected=atlas_cached_triangles>0;
    frame_metrics_.virtual_material_fill_count=atlas_fills;
    frame_metrics_.virtual_material_invalidations=atlas_invalidated;
    frame_metrics_.virtual_material_cached_triangles=atlas_cached_triangles;
    frame_metrics_.virtual_material_fallback_triangles=atlas_fallback_triangles;
    frame_metrics_.virtual_material_bytes=virtual_atlas_ && virtual_atlas_->colors[0] ? VirtualMaterialAtlasResources::storage_bytes() : 0;
    if(capture_path)core::log_format(core::LogLevel::Info,
        "Virtual resident capture: enabled={} active={} fills={} invalidated={} cached_triangles={} fallback_triangles={} color_mip_bytes={}",
        virtual_material_enabled_,atlas_active,atlas_fills,atlas_invalidated,atlas_cached_triangles,atlas_fallback_triangles,
        virtual_atlas_ && virtual_atlas_->colors[0]?VirtualMaterialAtlasResources::color_bytes():0);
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
            counted_draw_indexed(DrawPass::Other, count, 1, first, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_pages;
            frame_metrics_.triangles += count / 3U;
        };
        if (pv_overview_overlay_ || metro_draw_overview_overlay(zoom_band)) {
            command_list_->SetPipelineState(pv_overview_overlay_ ?
                opaque_overlay_pipeline_state_.Get() : overview_overlay_pipeline_state_.Get());
            const auto draw_proxy_owner_range=[&](std::uint32_t first,std::uint32_t count) {
                if(!building_intent.native_body_owner) { draw_range(first,count);return; }
                for(const auto& range:exclude_building_proxy(first,count,metro_overview_.structure_proxy))
                    draw_range(range.first,range.count);
            };
            if (rock_count == 0U) draw_proxy_owner_range(0U, metro_overview_.overlay_index_count);
            else {
                draw_proxy_owner_range(0U, rock_first);
                draw_proxy_owner_range(rock_first + rock_count,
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
    if (draw_local_roads && rail_vertex_buffers_[0] && rail_index_buffers_[0] && rail_traffic_buffers_[0] && !pending_rail_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {rail_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)), rail_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_index_buffers_[0]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views); command_list_->IASetIndexBuffer(&index_view);
        const MeshVisibilityFrustum rail_frustum(detail_camera_constants);
        draw_selected_ranges(rail_ranges_,[&](const auto& range){return
            (!authored_culling_ || disaster_shake_[3]>0.F || rail_frustum.visible(range)) &&
            !optional_range_faded(range,camera_.center_x,camera_.center_y,
                visual_tuning_.get(VisualTuningId::SmallPropFadeDistance));},
            [&](UINT first,UINT count){counted_draw_indexed(DrawPass::TransportBase, count,1U,first,0,0U);
                ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3U;});
    }
    // Replay transport transparency only after all opaque world geometry.
    // Drawing clear panes before roads/buildings lets a later opaque draw
    // overwrite their reflected radiance even when it is behind the glass.
    const auto draw_transport_overlays=[&](bool transparent) {
        command_list_->OMSetStencilRef(16U);
    // The authored regional models currently use opaque materials, including
    // their tinted windows, so submit them once in the opaque pass.
    if(!transparent && draw_local_roads && opaque_overlay_pipeline_state_) {
        command_list_->SetPipelineState(opaque_overlay_pipeline_state_.Get());
        draw_regional_transport(regional_transport_static_,DrawPass::TransportOpaque);
        draw_regional_transport(regional_transport_vehicles_,DrawPass::TransportOpaque);
    }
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
            auto* overlay_pipeline=transparent ? (cinematic_ && (visual_tuning_.get(VisualTuningId::GlassPhysicalTransmission) > .5F ||
                visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F) ?
                (visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F ? photo_glass_pipeline_state_.Get() :
                tinted_glass_pipeline_state_.Get()) : authored_glass_pipeline_state_.Get()) :
                opaque_overlay_pipeline_state_.Get();
            command_list_->SetPipelineState(overlay_pipeline);
            counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque,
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
            counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque, static_cast<UINT>(road_actors_.pending.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += road_actors_.pending.indices.size() / 3U;
        }
        command_list_->SetGraphicsRoot32BitConstant(3U, 0U, 5U);
    }
    if(draw_local_roads&&road_actor_instance_pipeline_state_) {
        command_list_->SetGraphicsRoot32BitConstant(3U,
            std::bit_cast<UINT>(road_actor_instance_interpolation_),5U);
        {
            auto* pipeline=aerial_materials ? (transparent ? aerial_actor_transparent_pipeline_state_.Get() :
                aerial_actor_pipeline_state_.Get()) : (transparent ? road_actor_instance_transparent_pipeline_state_.Get() :
                road_actor_instance_pipeline_state_.Get());
            command_list_->SetPipelineState(pipeline);
            for(std::size_t template_key=0U;
                template_key<road_actor_instance_templates_.size();++template_key) {
                const bool coverage=aerial_vehicle_coverage &&
                    road_actor_instance_template_is_vehicle(static_cast<std::uint32_t>(template_key));
                if (transparent && coverage) continue;
                // Exported authored pedestrians are opaque (alpha is always 1).
                // Their transparent pass discarded every pixel but still ran
                // the full vertex animation and rasterization workload.
                if (transparent && template_key >= road_actor_authored_pedestrian_base)
                    continue;
                auto& actor_template=road_actor_instance_templates_[template_key];
                auto* instances = road_actor_instance_arenas_[frame_index_].get();
                const auto count = actor_template.visible_counts[frame_index_][0U];
                if (!instances || !actor_template.packed_geometry || count == 0U || actor_template.index_count == 0U) continue;
                if(transparent&&!actor_template.has_transparent_geometry) {
                    const auto first=actor_template.instance_offsets[frame_index_][0U]/sizeof(GpuRoadActorInstance);
                    const auto begin=road_actor_instance_scratch_.begin()+first;
                    if(std::all_of(begin,begin+count,[](const auto& instance){return instance.tint[3]>=1.F;}))
                        continue;
                }
                const bool stock=(aerial_materials || coverage) && actor_vertex_fast_path_ &&
                    road_actor_instance_templates_[template_key].stock_vertex_compatible;
                auto* actor_pipeline = pipeline;
                if (coverage)
                    actor_pipeline=stock ? stock_vehicle_coverage_pipeline_state_.Get() :
                        aerial_vehicle_coverage_pipeline_state_.Get();
                else if (stock)
                    actor_pipeline=transparent ? stock_actor_transparent_pipeline_state_.Get() :
                        stock_actor_pipeline_state_.Get();
                command_list_->SetPipelineState(actor_pipeline);
                const auto geometry_address = actor_template.packed_geometry->native_resource()->GetGPUVirtualAddress();
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    {geometry_address + actor_template.vertex_offset,
                        actor_template.vertex_count * static_cast<UINT>(sizeof(RoadRenderVertex)), sizeof(RoadRenderVertex)},
                    {geometry_address + actor_template.traffic_offset, actor_template.vertex_count, sizeof(std::uint8_t)},
                    {instances->native_resource()->GetGPUVirtualAddress() + actor_template.instance_offsets[frame_index_][0U],
                        count * static_cast<UINT>(sizeof(GpuRoadActorInstance)), sizeof(GpuRoadActorInstance)}};
                const D3D12_INDEX_BUFFER_VIEW indices{geometry_address + actor_template.index_offset,
                    actor_template.index_count * actor_template.index_stride,
                    actor_template.index_stride == 2U ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT};
                // Permute only this existing template draw; never cross another batch/pass.
                if (transparent && vehicle_order_v1_enabled_ &&
                    road_actor_instance_template_is_vehicle(static_cast<std::uint32_t>(template_key))) {
                    using Reason=VehicleOrderV1Reason;
                    const float purpose=visual_tuning_.get(VisualTuningId::RenderPurpose);
                    const auto why=std::isfinite(purpose) &&
                        (purpose==0.F || purpose==1.F || purpose==2.F) ? Reason::Safe : Reason::PhotoPurpose;
                    prepare_vehicle_order_v1(camera_constants,why,static_cast<std::uint32_t>(template_key));
                    auto& result=vehicle_order_v1_metrics_;
                    ++vehicle_order_v1_batches_seen_;
                    if (result.applied) {
                        for (const auto n:vehicle_order_v1_schedule_) {
                            const auto& node=result.nodes[n];
                            auto ordered_views=std::array{views[0],views[1],views[2]};
                            ordered_views[2].BufferLocation+=static_cast<std::size_t>(node.local_index)*sizeof(GpuRoadActorInstance);
                            ordered_views[2].SizeInBytes=sizeof(GpuRoadActorInstance);
                            command_list_->IASetVertexBuffers(0U,3U,ordered_views.data());
                            command_list_->IASetIndexBuffer(&indices);
                            counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque, actor_template.index_count,1U,0U,0,0U);
                            result.issued_events.push_back({node.stable_id,node.template_key,node.local_index,
                                static_cast<std::uint32_t>(result.issued_events.size()),1U});
                            ++result.ordinary_draws;++frame_metrics_.draw_calls;++frame_metrics_.compact_actor_draws;
                            frame_metrics_.triangles+=actor_template.index_count/3U;
                        }
                        ++vehicle_order_v1_batches_changed_;
                    }
                    if (capture_path || vehicle_order_v1_trace_)
                        vehicle_order_v1_batch_reports_.push_back({static_cast<std::uint32_t>(template_key),count,result});
                    if (result.applied) continue;
                }
                command_list_->IASetVertexBuffers(0U,3U,views);command_list_->IASetIndexBuffer(&indices);
                if(!transparent&&!coverage&&template_key<road_actor_authored_pedestrian_base) {
                    const D3D12_INDEX_BUFFER_VIEW opaque_indices{geometry_address + actor_template.opaque_index_offset,
                        actor_template.opaque_index_count * actor_template.index_stride, indices.Format};
                    const auto opaque_count = actor_template.opaque_index_count ? actor_template.opaque_index_count : actor_template.index_count;
                    if (actor_template.opaque_index_count) command_list_->IASetIndexBuffer(&opaque_indices);
                    const auto first=actor_template.instance_offsets[frame_index_][0U]/sizeof(GpuRoadActorInstance);
                    for(UINT i=0U;i<count;) {
                        if(actor_template.maximum_source_alpha*road_actor_instance_scratch_[first+i].tint[3]<.999F) {++i;continue;}
                        const UINT begin=i++;
                        while(i<count&&!(actor_template.maximum_source_alpha*road_actor_instance_scratch_[first+i].tint[3]<.999F))++i;
                        counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque, opaque_count,i-begin,0U,0,begin);
                        ++frame_metrics_.draw_calls;++frame_metrics_.compact_actor_draws;
                        frame_metrics_.triangles+=opaque_count/3U*(i-begin);
                    }
                    continue;
                }
                if(transparent&&!actor_template.has_transparent_geometry) {
                    const auto first=actor_template.instance_offsets[frame_index_][0U]/sizeof(GpuRoadActorInstance);
                    // Opaque instances contribute no pixels here. Draw only
                    // contiguous fade runs, preserving their original order.
                    for(UINT i=0U;i<count;) {
                        if(road_actor_instance_scratch_[first+i].tint[3]>=1.F) {++i;continue;}
                        const UINT begin=i++;
                        while(i<count&&!(road_actor_instance_scratch_[first+i].tint[3]>=1.F))++i;
                        counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque, actor_template.index_count,i-begin,0U,0,begin);
                        ++frame_metrics_.draw_calls;++frame_metrics_.compact_actor_draws;
                        frame_metrics_.triangles+=actor_template.index_count/3U*(i-begin);
                    }
                    continue;
                }
                if(transparent&&actor_template.glass_slice) {
                    // Opaque-tint instances only need their glass slice; faded
                    // instances keep the whole body. Runs preserve instance order.
                    const auto first=actor_template.instance_offsets[frame_index_][0U]/sizeof(GpuRoadActorInstance);
                    const D3D12_INDEX_BUFFER_VIEW glass_indices{geometry_address + actor_template.glass_index_offset,
                        std::max(1U,actor_template.glass_index_count) * actor_template.index_stride, indices.Format};
                    for(UINT i=0U;i<count;) {
                        const bool opaque_tint=road_actor_instance_scratch_[first+i].tint[3]>=1.F;
                        const UINT begin=i++;
                        while(i<count&&(road_actor_instance_scratch_[first+i].tint[3]>=1.F)==opaque_tint)++i;
                        const auto run_indices=opaque_tint ? actor_template.glass_index_count : actor_template.index_count;
                        if(run_indices==0U)continue;
                        command_list_->IASetIndexBuffer(opaque_tint ? &glass_indices : &indices);
                        counted_draw_indexed(DrawPass::TransportTransparent,run_indices,i-begin,0U,0,begin);
                        ++frame_metrics_.draw_calls;++frame_metrics_.compact_actor_draws;
                        frame_metrics_.triangles+=run_indices/3U*(i-begin);
                    }
                    continue;
                }
                counted_draw_indexed(transparent ? DrawPass::TransportTransparent : DrawPass::TransportOpaque, actor_template.index_count,
                    actor_template.visible_counts[frame_index_][0U],0U,0,0U);
                ++frame_metrics_.draw_calls;
                ++frame_metrics_.compact_actor_draws;
                frame_metrics_.triangles+=actor_template.index_count/3U*
                    actor_template.visible_counts[frame_index_][0U];
            }
        }
        command_list_->SetGraphicsRoot32BitConstant(3U,0U,5U);
    }
        command_list_->OMSetStencilRef(1U);
    };
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
        timestamp_start + 26U);
    draw_transport_overlays(false);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
        timestamp_start + 40U);
    if (draw_local_roads && !road_pages_.empty()) {
        auto* road_pipeline = overview_road_materials ? overview_road_pipeline_state_.Get() : road_pipeline_state_.Get();
        command_list_->SetPipelineState(road_pipeline);
        // Road surfaces must cover the same visible horizon as the ground.
        // The shorter optional-detail range otherwise leaves visible streets empty.
        const MeshVisibilityFrustum road_frustum(camera_constants);
        if (!draw_road_pages_gpu(camera_constants, road_pipeline, scene_rtv, dsv))
            draw_road_pages(DrawPass::Roads, 0U,
                [&](const auto& page) { return road_frustum.visible(page.visibility_bounds); });
    } else if (draw_local_roads && vertex_buffer_ && index_buffer_ && traffic_buffer_ && index_count_ > 0U) {
        command_list_->SetPipelineState(overview_road_materials ? overview_road_pipeline_state_.Get() : road_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)), traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        counted_draw_indexed(DrawPass::Roads, index_count_, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += index_count_ / 3U;
    }
    command_list_->SetPipelineState(preview_pipeline_state_.Get());
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 7U);
    finish_cpu_phase(2);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 8U);
    const auto vegetation_triangles_begin = frame_metrics_.triangles;
    if (zoom_band <= MetroZoomBand::Block && riparian_vertex_buffer_ &&
        riparian_index_buffer_ && riparian_traffic_buffer_ && riparian_index_count_ > 0U) {
        command_list_->SetPipelineState(pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            riparian_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
            riparian_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = riparian_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 2U, views);
        command_list_->IASetIndexBuffer(&indices);
        counted_draw_indexed(DrawPass::Vegetation, riparian_index_count_, 1U, 0U, 0, 0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += riparian_index_count_ / 3U;
    }
    frame_metrics_.vegetation_split_triangles[0] = frame_metrics_.triangles - vegetation_triangles_begin;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 41U);
    if (zoom_band <= MetroZoomBand::Block && near_grass_vertex_buffer_ &&
        near_grass_index_buffer_ && near_grass_traffic_buffer_ && near_grass_index_count_ > 0U) {
        command_list_->SetPipelineState(pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            near_grass_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
            near_grass_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices = near_grass_index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0U, 2U, views);
        command_list_->IASetIndexBuffer(&indices);
        counted_draw_indexed(DrawPass::Vegetation, near_grass_index_count_, 1U, 0U, 0, 0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += near_grass_index_count_ / 3U;
    }
    frame_metrics_.vegetation_split_triangles[1] = frame_metrics_.triangles - vegetation_triangles_begin -
        frame_metrics_.vegetation_split_triangles[0];
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 42U);
    if (metro_draw_vegetation(zoom_band) && foliage_instance_pipeline_state_) {
        command_list_->SetPipelineState(foliage_instance_pipeline_state_.Get());
        if (road_texture_heap_) {
            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(road_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
        } else if (building_texture_heap_) {
            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(building_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
        }
        for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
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
            counted_draw_indexed(DrawPass::Vegetation, foliage_prototype_index_counts_[variant],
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
            counted_draw_indexed(DrawPass::Vegetation, forest_lod_index_counts_[lod][variant],
                forest_lod_instance_counts_[lod][variant],0U,0,0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles+=static_cast<std::size_t>(forest_lod_index_counts_[lod][variant])*
                forest_lod_instance_counts_[lod][variant]/3U;
        }
        if (resident_vegetation_mode_)
            draw_resident_vegetation(vegetation_color_draws_,false);
        draw_landscape_foliage(camera_constants, false);
    }
    frame_metrics_.scene_detail_triangles[1] = frame_metrics_.triangles - vegetation_triangles_begin;
    frame_metrics_.vegetation_split_triangles[2] = frame_metrics_.scene_detail_triangles[1] -
        frame_metrics_.vegetation_split_triangles[0] - frame_metrics_.vegetation_split_triangles[1];
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 18U);
    const auto details_triangles_begin = frame_metrics_.triangles;
    if (!opaque_buildings_first_) {
        if(building_depth_prepass_enabled_) draw_opaque_buildings(true);
        draw_opaque_buildings();
    }
    // Detail/prop streams can mix opaque reflective surfaces with genuine
    // fades. Keep the mutually-exclusive pixel shaders (HDR reflection guide
    // is not opacity). Stable pass bins omit only proven rejected triangles;
    // uncertain triangles are replayed in both original-order streams.
    if (draw_buildings) {
        command_list_->SetPipelineState(aerial_building_materials ? aerial_building_detail_pipeline_state_.Get() :
            opaque_overlay_pipeline_state_.Get());
        bind_information(1U);bind_detail_textures();draw_building_details(camera_constants,false,2048U,OverlayPass::opaque);
        command_list_->SetPipelineState(opaque_overlay_pipeline_state_.Get());
        bind_information(0U);bind_road_textures();draw_placed_props(OverlayPass::opaque);
        draw_building_debris(OverlayPass::opaque);
        command_list_->SetPipelineState(preview_pipeline_state_.Get());
        bind_information(1U);bind_detail_textures();draw_building_details(camera_constants,false,2048U,OverlayPass::transparent);
        bind_information(0U);bind_road_textures();draw_placed_props(OverlayPass::transparent);
        draw_building_debris(OverlayPass::transparent);
    }
    draw_fallback_buildings(false);
    frame_metrics_.scene_detail_triangles[2] = frame_metrics_.triangles - details_triangles_begin;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 19U);
    const auto glass_triangles_begin = frame_metrics_.triangles;
    // Draw clear authored panes over the finished opaque scene. Their own
    // compact index buffer avoids replaying the whole city in a blend pass.
    bind_terrain_constants(0U);
    bind_information(0U);
    bind_road_textures();
    command_list_->SetGraphicsRoot32BitConstants(0U,20U,camera_constants.data(),0U);
    // Reuse the existing HDR snapshot and depth SRVs for clear glazing.
    // No additional render target; water takes its own later snapshot as before.
    const bool glass_reflections_enabled = cinematic_ &&
        visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F;
    bool visible_building_glass = false;
    if (glass_reflections_enabled && draw_buildings) {
        const MeshVisibilityFrustum glass_frustum(camera_constants,true);
        const MeshVisibilityFrustum tile_frustum(detail_camera_constants,true);
        const auto visible_panes = [&](const auto& ranges) {
            return std::any_of(ranges.begin(), ranges.end(), [&](const auto& range) {
                return !frame_metrics_.glass_range_cull_active || !range.glass_cull_safe ||
                    glass_frustum.visible(range);
            });
        };
        visible_building_glass = authored_glass_index_count_ > 0U &&
            authored_building_vertex_buffer_ && authored_building_traffic_buffer_ &&
            authored_glass_index_buffer_ && visible_panes(authored_glass_ranges_);
        if (!visible_building_glass && authored_building_tiles_visible_) {
            for (const auto& [key,tile] : authored_building_tiles_) {
                (void)key;
                if (!tile.published || !tile.count || tile.glass_ranges.empty() ||
                    (authored_culling_ && disaster_shake_[3]<=0.F && !tile_frustum.visible(tile.bounds))) continue;
                if (visible_panes(tile.glass_ranges)) {
                    visible_building_glass = true;
                    break;
                }
            }
        }
    }
    // Dynamic train geometry uses the photo glass shader in the transparent
    // overlay even if there are no authored building or parked-vehicle panes.
    const bool visible_train_overlay = glass_reflections_enabled && draw_local_roads && rail_train_vertex_buffers_[frame_index_] &&
        rail_train_index_buffers_[frame_index_] && rail_train_traffic_buffers_[frame_index_] &&
        !pending_rail_train_.indices.empty();
    const bool visible_rail_glass = glass_reflections_enabled && draw_local_roads && !rail_glass_indices_.empty() &&
        rail_vertex_buffers_[0] && rail_glass_index_buffers_[0] && rail_traffic_buffers_[0];
    const bool glass_scene_inputs = visible_building_glass || visible_rail_glass || visible_train_overlay;
    frame_metrics_.glass_scene_copy_active = glass_scene_inputs;
    D3D12_RESOURCE_BARRIER glass_depth_read{};
    if (glass_scene_inputs) {
        command_list_->OMSetRenderTargets(0U, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barriers[2]{};
        barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[0].Transition = {hdr_scene_target_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[1].Transition = {water_scene_copy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        command_list_->ResourceBarrier(2U, barriers);
        command_list_->CopyResource(water_scene_copy_.Get(), hdr_scene_target_.Get());
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(2U, barriers);
        snapshot_opaque_depth();
        glass_depth_read.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        glass_depth_read.Transition = {depth_buffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, static_cast<D3D12_RESOURCE_STATES>(
                D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        command_list_->ResourceBarrier(1U, &glass_depth_read);
        auto glass_dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        glass_dsv.ptr += dsv_descriptor_size_;
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &glass_dsv);
    }
    vehicle_order_v1_batches_seen_=0;
    vehicle_order_v1_batches_changed_=0;
    vehicle_order_v1_batch_reports_.clear();
    draw_transport_overlays(true);
    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+38U);
    // Public parking and quality specimens are uploaded with rail scenery.
    // A compact pane index buffer shares all vertices and keeps the whole
    // parked fleet to one transparent draw, without depth writes.
    if(draw_local_roads && !rail_glass_indices_.empty() && rail_vertex_buffers_[0] &&
        rail_glass_index_buffers_[0] && rail_traffic_buffers_[0]) {
        command_list_->SetPipelineState(aerial_materials ? aerial_glass_pipeline_state_.Get() : (cinematic_ && (visual_tuning_.get(VisualTuningId::GlassPhysicalTransmission) > .5F ||
                visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F) ?
                (visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F ? photo_glass_pipeline_state_.Get() :
                tinted_glass_pipeline_state_.Get()) : authored_glass_pipeline_state_.Get()));
        const D3D12_VERTEX_BUFFER_VIEW views[]{
            rail_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            rail_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto indices=rail_glass_index_buffers_[0]->index_buffer_view();
        command_list_->IASetVertexBuffers(0U,2U,views);
        command_list_->IASetIndexBuffer(&indices);
        counted_draw_indexed(DrawPass::Glass, static_cast<UINT>(rail_glass_indices_.size()),1U,0U,0,0U);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles+=rail_glass_indices_.size()/3U;
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+39U);
    if (!(draw_buildings && (authored_glass_index_count_ > 0U || authored_building_tiles_visible_))) clear_glass_sort_cache();
    if (draw_buildings && (authored_glass_index_count_ > 0U || authored_building_tiles_visible_)) {
        command_list_->SetPipelineState(aerial_building_materials ? aerial_glass_pipeline_state_.Get() : (cinematic_ && (visual_tuning_.get(VisualTuningId::GlassPhysicalTransmission) > .5F ||
                visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F) ?
                (visual_tuning_.get(VisualTuningId::GlassSceneReflection) > .5F ? photo_glass_pipeline_state_.Get() :
                tinted_glass_pipeline_state_.Get()) : authored_glass_pipeline_state_.Get()));
        command_list_->SetGraphicsRoot32BitConstants(0U,20U,camera_constants.data(),0U);
        bind_information(1U);
        if (building_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(building_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U,building_texture_binding_count(),0U);
        }
        auto* glass_pipeline=aerial_building_materials ? aerial_glass_pipeline_state_.Get() :
            (cinematic_ && (visual_tuning_.get(VisualTuningId::GlassPhysicalTransmission)>.5F ||
            visual_tuning_.get(VisualTuningId::GlassSceneReflection)>.5F) ?
            (visual_tuning_.get(VisualTuningId::GlassSceneReflection)>.5F ? photo_glass_pipeline_state_.Get() :
                tinted_glass_pipeline_state_.Get()) : authored_glass_pipeline_state_.Get());
        auto& draws=glass_draw_scratch_;
        draws.clear();
        auto& far_draws=glass_far_draw_scratch_;
        far_draws.clear();
        const MeshVisibilityFrustum glass_frustum(camera_constants,true);
        const auto depth_of=[&](const auto& range) {
                const double x=(double(range.minimum[0])+range.maximum[0])*.5-camera_.center_x;
                const double y=(double(range.minimum[1])+range.maximum[1])*.5;
                const double z=(double(range.minimum[2])+range.maximum[2])*.5-camera_.center_y;
                const auto row=camera_.projection==CameraProjection::Perspective ? 12U : 8U;
                return detail_camera_constants[row]*x+detail_camera_constants[row+1]*y+
                    detail_camera_constants[row+2]*z+detail_camera_constants[row+3];
        };
        const auto depth_row_index=camera_.projection==CameraProjection::Perspective ? 12U : 8U;
        const std::span<const float,4> depth_row(detail_camera_constants.data()+depth_row_index,4);
        double far_depth=250.0;
        // Max still sorts nearby glazing. Allow the existing block batching
        // only for distant perspective panes, with the stricter six-pixel
        // threshold, and keep the exact path for photos and reference renders.
        const bool max_distant_glass = visual_tuning_.get(VisualTuningId::RenderPurpose)==5.F &&
            max_distant_glass_allowed(max_distant_glass_enabled(), glass_far_unsorted_mode_,
                presentation_photo_ || photo_effects_[1]>0.F, deterministic_capture_,
                camera_.projection==CameraProjection::Perspective);
        const bool glass_far_unsorted=max_distant_glass ||
            glass_far_unsorted_enabled(glass_far_unsorted_mode_,cinematic_,
                presentation_photo_,deterministic_capture_);
        if (glass_far_unsorted && camera_.projection==CameraProjection::Perspective) {
            // The unjittered vertical clip row is focal length times a unit camera-up vector.
            const double focal=std::hypot(double(detail_camera_constants[4]),double(detail_camera_constants[5]),double(detail_camera_constants[6]));
            if (scene_extent_.height && std::isfinite(focal) && focal>0.0)
                far_depth=double(scene_extent_.height)*focal/(max_distant_glass ?
                    std::min(6.0,experimental_glass_far_pixels_) : experimental_glass_far_pixels_);
        }
        if (glass_sort_tile_revision_ != authored_tile_revision_ ||
            glass_sort_legacy_count_ != authored_glass_ranges_.size()) {
            clear_glass_sort_cache();
            glass_sort_tile_revision_ = authored_tile_revision_;
            glass_sort_legacy_count_ = authored_glass_ranges_.size();
            glass_sort_range_count_ = glass_sort_legacy_count_;
            if (authored_building_tiles_visible_) for (auto& [key, tile] : authored_building_tiles_) {
                if (!tile.published) continue;
                tile.glass_sort_base = glass_sort_range_count_;
                glass_sort_range_count_ += tile.glass_ranges.size();
            }
        }
        const auto enumerate=[&](const auto& visit) {
            if (authored_glass_index_count_ && authored_building_vertex_buffer_ &&
                authored_building_traffic_buffer_ && authored_glass_index_buffer_) visit(nullptr,0,authored_glass_ranges_);
            if (authored_building_tiles_visible_) {
                const MeshVisibilityFrustum frustum(detail_camera_constants,true);
                for (const auto& [key,tile]:authored_building_tiles_) {
                    if (!tile.published || !tile.count || tile.glass_ranges.empty() ||
                        (authored_culling_ && disaster_shake_[3]<=0.F && !frustum.visible(tile.bounds))) continue;
                    visit(&tile,key,tile.glass_ranges);
                }
            }
        };
        const auto elapsed=[](auto start) {
            return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        };
        auto phase_start=std::chrono::steady_clock::now();
        bool legacy=false, tile_zero=false, tiles_present=false, finite_depths=true, distinct_keys=true;
        const bool early_cull=experimental_glass_collection_ && frame_metrics_.glass_range_cull_active;
        enumerate([&](const AuthoredBuildingTileGpu* tile,std::uint64_t key,const auto& ranges) {
            tiles_present |= tile!=nullptr;
            legacy |= tile==nullptr;
            tile_zero |= tile!=nullptr && key==0U;
            const auto ordinal_base = tile ? tile->glass_sort_base : 0U;
            const auto& blocks = tile ? tile->glass_blocks : authored_glass_blocks_;
            bool have_first=false;
            std::uint32_t previous_first=0;
            std::size_t slot=0;
            GlassBlockVisibility block_visibility=GlassBlockVisibility::partial;
            bool block_depth_safe=false;
            const bool use_blocks=early_cull && experimental_glass_blocks_ &&
                blocks.size()==ranges.size()/glass_range_block_size+(ranges.size()%glass_range_block_size!=0U);
            while (slot<ranges.size()) {
                if (use_blocks && slot%glass_range_block_size==0U) {
                    const auto block_index = slot/glass_range_block_size;
                    const auto& block=blocks[block_index];
                    block_visibility=glass_block_visibility(block,glass_frustum);
                    block_depth_safe=glass_block_depth_proven(block,camera_.center_x,camera_.center_y,depth_row);
                    ++frame_metrics_.glass_blocks_tested;
                    if (glass_far_unsorted && camera_.projection==CameraProjection::Perspective &&
                        block_visibility!=GlassBlockVisibility::outside &&
                        (tile || (authored_glass_block_ranges_.size()==blocks.size() &&
                            authored_glass_block_ranges_[block_index] &&
                            std::uint64_t(authored_glass_block_ranges_[block_index]->first)+
                                authored_glass_block_ranges_[block_index]->count<=authored_glass_index_count_)) &&
                        block_depth_safe) {
                        const auto min_depth=glass_block_min_depth(block,camera_.center_x,camera_.center_y,depth_row);
                        if (min_depth && *min_depth>far_depth) {
                            const auto& last = ranges[slot + block.count - 1U];
                            const auto span = tile ? GlassIndexRange{ranges[slot].first,
                                last.first + last.count - ranges[slot].first} : *authored_glass_block_ranges_[block_index];
                            if (!far_draws.empty() && far_draws.back().tile==tile &&
                                std::uint64_t(far_draws.back().first)+far_draws.back().count==span.first &&
                                std::uint64_t(far_draws.back().count)+span.count<=std::numeric_limits<UINT>::max())
                                far_draws.back().count+=span.count;
                            else far_draws.push_back({tile, span.first, span.count});
                            ++frame_metrics_.glass_far_blocks;
                            frame_metrics_.glass_far_ranges+=block.count;
                            frame_metrics_.glass_range_candidates+=block.count;
                            if (block_visibility==GlassBlockVisibility::inside)
                                frame_metrics_.glass_bulk_accepted_ranges+=block.count;
                            distinct_keys &= !have_first || ranges[slot].first>previous_first;
                            previous_first=ranges[slot+block.count-1].first; have_first=true;
                            slot+=block.count;
                            continue;
                        }
                    }
                    if (experimental_glass_bulk_validation_ && block_visibility==GlassBlockVisibility::outside &&
                        block_depth_safe) {
                        frame_metrics_.glass_range_candidates+=block.count;
                        frame_metrics_.glass_range_culled+=block.count;
                        frame_metrics_.glass_bulk_culled_ranges+=block.count;
                        frame_metrics_.glass_bulk_depth_proven_ranges+=block.count;
                        distinct_keys &= block.strictly_increasing_first &&
                            (!have_first || ranges[slot].first>previous_first);
                        previous_first=ranges[slot+block.count-1].first; have_first=true;
                        slot+=block.count;
                        continue;
                    }
                    // For a proven inside block the individual tests cannot
                    // reject anything, and its ordered keys and finite depths
                    // are already established by the block metadata.
                    if (block_visibility==GlassBlockVisibility::inside && block_depth_safe &&
                        block.strictly_increasing_first) {
                        frame_metrics_.glass_range_candidates+=block.count;
                        frame_metrics_.glass_bulk_accepted_ranges+=block.count;
                        distinct_keys &= !have_first || ranges[slot].first>previous_first;
                        previous_first=ranges[slot+block.count-1].first; have_first=true;
                        for (std::size_t j=0;j<block.count;++j) {
                            const auto& range=ranges[slot+j];
                            draws.push_back({tile,&range,key,depth_of(range),ordinal_base+slot+j});
                        }
                        slot+=block.count;
                        continue;
                    }
                }
                const auto& range=ranges[slot++];
                ++frame_metrics_.glass_range_candidates;
                if (!range.glass_cull_safe) ++frame_metrics_.glass_range_conservative;
                // A repeated or unordered first index may create an equivalent
                // comparator key. Keep the original sort input in that case.
                if (have_first && range.first<=previous_first) distinct_keys=false;
                previous_first=range.first; have_first=true;
                const bool culled=early_cull && range.glass_cull_safe &&
                    (block_visibility==GlassBlockVisibility::outside ||
                     (block_visibility==GlassBlockVisibility::partial && !glass_frustum.visible(range)));
                // A proven block bounds all original depth calculations, including
                // culled ranges. Other ranges retain the original finite check.
                const double depth=culled && block_depth_safe ? 0.0 : depth_of(range);
                finite_depths &= block_depth_safe || std::isfinite(depth);
                if (culled) {
                    if (block_visibility==GlassBlockVisibility::outside) ++frame_metrics_.glass_bulk_culled_ranges;
                    ++frame_metrics_.glass_range_culled;
                } else {
                    if (block_visibility==GlassBlockVisibility::inside) ++frame_metrics_.glass_bulk_accepted_ranges;
                    draws.push_back({tile,&range,key,depth,ordinal_base+slot-1U});
                }
            }
        });
        frame_metrics_.glass_enumeration_ms=elapsed(phase_start);
        if ((legacy && tile_zero) || !finite_depths) frame_metrics_.glass_range_cull_active=false;
        phase_start=std::chrono::steady_clock::now();
        // Restart with the exact reference input if speculative culling was unsafe.
        if (early_cull && (!frame_metrics_.glass_range_cull_active || !distinct_keys)) {
            draws.clear();
            far_draws.clear();
            frame_metrics_.glass_far_blocks=frame_metrics_.glass_far_ranges=0;
            frame_metrics_.glass_range_culled=0;
            frame_metrics_.glass_bulk_culled_ranges=frame_metrics_.glass_bulk_accepted_ranges=0;
            frame_metrics_.glass_bulk_depth_proven_ranges=0;
            enumerate([&](const AuthoredBuildingTileGpu* tile,std::uint64_t key,const auto& ranges) {
                const auto ordinal_base = tile ? tile->glass_sort_base : 0U;
                for (std::size_t i = 0; i < ranges.size(); ++i)
                    draws.push_back({tile,&ranges[i],key,depth_of(ranges[i]),ordinal_base+i});
            });
        }
        if (frame_metrics_.glass_range_cull_active && (!early_cull || !distinct_keys)) {
            const auto end=std::remove_if(draws.begin(),draws.end(),[&](const auto& draw) {
                if (!draw.range->glass_cull_safe || glass_frustum.visible(*draw.range)) return false;
                ++frame_metrics_.glass_range_culled;
                return true;
            });
            draws.erase(end,draws.end());
        }
        frame_metrics_.glass_cull_ms=elapsed(phase_start);
        phase_start=std::chrono::steady_clock::now();
        const auto glass_less=[](const auto& a,const auto& b) {
            if (a.depth!=b.depth) return a.depth>b.depth;
            return std::tie(a.key,a.range->first)<std::tie(b.key,b.range->first);
        };
        bool ordered=false, eligible=experimental_glass_sort_cache_ && !draws.empty() &&
            finite_depths && distinct_keys && !(legacy && tile_zero);
        constexpr std::size_t cache_limit=64U*1024U*1024U;
        const auto visible_glass_count=draws.size(), range_count=glass_sort_range_count_;
        // Half the limit leaves room for transient vector reallocation as well as retained capacity.
        if (range_count>cache_limit/2U/sizeof(std::uint32_t) ||
            visible_glass_count>cache_limit/2U/(sizeof(GlassDraw)+3U*sizeof(std::uint32_t)) ||
            range_count*sizeof(std::uint32_t)+visible_glass_count*(sizeof(GlassDraw)+3U*sizeof(std::uint32_t))>cache_limit/2U ||
            visible_glass_count>=std::numeric_limits<std::uint32_t>::max()) eligible=false;
        if (eligible) {
            try {
                // Discard old capacities before growing, bounding even transient allocations.
                const auto retained=glass_sort_slots_.capacity()*sizeof(std::uint32_t)+
                    (glass_sort_ordinals_.capacity()+glass_sort_existing_.capacity()+glass_sort_new_.capacity())*sizeof(std::uint32_t)+
                    glass_sort_output_.capacity()*sizeof(GlassDraw);
                const auto needed=range_count*sizeof(std::uint32_t)+visible_glass_count*(sizeof(GlassDraw)+3U*sizeof(std::uint32_t));
                if (retained+needed>cache_limit) release_glass_sort_cache();
                glass_sort_slots_.assign(range_count,0U);
                glass_sort_existing_.clear(); glass_sort_new_.clear(); glass_sort_output_.clear();
                glass_sort_existing_.reserve(visible_glass_count); glass_sort_new_.reserve(visible_glass_count); glass_sort_output_.reserve(visible_glass_count);
                glass_sort_ordinals_.reserve(visible_glass_count);
                const auto allocated=glass_sort_slots_.capacity()*sizeof(std::uint32_t)+
                    (glass_sort_ordinals_.capacity()+glass_sort_existing_.capacity()+glass_sort_new_.capacity())*sizeof(std::uint32_t)+
                    glass_sort_output_.capacity()*sizeof(GlassDraw);
                if (allocated>cache_limit) throw std::length_error("glass sort cache size");
                for (std::size_t i=0;i<visible_glass_count && eligible;++i) {
                    glass_sort_slots_[draws[i].ordinal]=static_cast<std::uint32_t>(i+1U);
                }
                bool same_visible_order=false;
                // A change in camera direction can leave the relative order
                // intact. Check using current depths before merging new draws.
                if (eligible && glass_sort_cache_valid_) {
                    for (const auto ordinal:glass_sort_ordinals_) {
                        if (ordinal>=range_count) { eligible=false; break; }
                        const auto slot=glass_sort_slots_[ordinal];
                        if (slot) { glass_sort_existing_.push_back(slot-1U); glass_sort_slots_[ordinal]=0U; }
                    }
                    if (eligible) {
                        if (glass_sort_existing_.size()!=visible_glass_count) {
                            for (std::size_t i=0;i<visible_glass_count;++i) {
                                if (glass_sort_slots_[draws[i].ordinal])
                                    glass_sort_new_.push_back(static_cast<std::uint32_t>(i));
                            }
                        }
                        const auto slot_less=[&](auto a,auto b) { return glass_less(draws[a],draws[b]); };
                        if (std::is_sorted(glass_sort_existing_.begin(),glass_sort_existing_.end(),slot_less)) {
                            if (glass_sort_new_.empty()) {
                                for (const auto index:glass_sort_existing_) glass_sort_output_.push_back(draws[index]);
                            } else {
                                std::sort(glass_sort_new_.begin(),glass_sort_new_.end(),slot_less);
                                auto a=glass_sort_existing_.begin(), b=glass_sort_new_.begin();
                                while (a!=glass_sort_existing_.end() || b!=glass_sort_new_.end()) {
                                    if (b==glass_sort_new_.end() || (a!=glass_sort_existing_.end() && slot_less(*a,*b)))
                                        glass_sort_output_.push_back(draws[*a++]);
                                    else glass_sort_output_.push_back(draws[*b++]);
                                }
                            }
                            // Keep the cache within its checked capacity even if a
                            // preceding frame grew the independent draw scratch.
                            if (draws.capacity()<=glass_sort_output_.capacity())
                                draws.swap(glass_sort_output_);
                            else
                                std::copy(glass_sort_output_.begin(),glass_sort_output_.end(),draws.begin());
                            ordered=true;
                            same_visible_order=glass_sort_new_.empty() &&
                                glass_sort_existing_.size()==glass_sort_ordinals_.size();
                        }
                    }
                }
                glass_sort_output_.clear(); // no borrowed frame pointers retained
                if (eligible) {
                    if (!ordered) std::sort(draws.begin(),draws.end(),glass_less);
                    if (!same_visible_order) {
                        glass_sort_ordinals_.clear();
                        for (const auto& draw:draws)
                            glass_sort_ordinals_.push_back(static_cast<std::uint32_t>(draw.ordinal));
                    }
                    glass_sort_cache_valid_=true;
                }
            } catch (const std::bad_alloc&) { release_glass_sort_cache(); eligible=false; }
              catch (const std::length_error&) { release_glass_sort_cache(); eligible=false; }
        }
        if (!eligible) {
            if (glass_sort_cache_valid_ || !glass_sort_ordinals_.empty()) clear_glass_sort_cache();
            std::sort(draws.begin(),draws.end(),glass_less);
        }
        frame_metrics_.glass_sort_cache_used=ordered;
        frame_metrics_.glass_sort_cache_fallback=experimental_glass_sort_cache_ && !ordered;
        frame_metrics_.glass_sort_ms=elapsed(phase_start);
        phase_start=std::chrono::steady_clock::now();
        const auto bind_glass_geometry = [&](const AuthoredBuildingTileGpu* tile) {
            if (tile) {
                bind_authored_tile(*tile, glass_pipeline, true);
                return;
            }
            command_list_->SetPipelineState(glass_pipeline);
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                authored_building_vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)),
                authored_building_traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices=authored_glass_index_buffer_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U,2U,views);
            command_list_->IASetIndexBuffer(&indices);
        };
        if (!far_draws.empty()) {
            const AuthoredBuildingTileGpu* bound = nullptr;
            bool bound_any = false;
            for (const auto& span:far_draws) {
                if (!bound_any || bound != span.tile) {
                    bind_glass_geometry(span.tile);
                    bound = span.tile;
                    bound_any = true;
                }
                counted_draw_indexed(DrawPass::Glass,span.count,1U,span.first,0,0U);
                ++frame_metrics_.glass_far_draws;
                ++frame_metrics_.glass_logical_draws;
                ++frame_metrics_.draw_calls;
                frame_metrics_.triangles+=span.count/3U;
            }
        }
        // Prepare everything before recording calls: failure falls back for the whole pass.
        auto& indirect_args=glass_indirect_args_scratch_;
        auto& indirect_runs=glass_indirect_runs_scratch_;
        bool indirect_ready=false;
        constexpr std::size_t indirect_limit=32U*1024U*1024U;
        if (experimental_glass_indirect_ && !draws.empty()) {
            try {
                if (draws.size()>indirect_limit/(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)+sizeof(GlassIndirectRun)) ||
                    draws.size()>std::numeric_limits<UINT>::max()) throw std::length_error("glass indirect size");
                if (draws.size()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)+indirect_runs.capacity()*sizeof(GlassIndirectRun)>indirect_limit ||
                    draws.size()*sizeof(GlassIndirectRun)+indirect_args.capacity()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)>indirect_limit) {
                    std::vector<D3D12_DRAW_INDEXED_ARGUMENTS>().swap(indirect_args);
                    std::vector<GlassIndirectRun>().swap(indirect_runs);
                }
                indirect_args.reserve(draws.size());
                indirect_runs.reserve(draws.size());
                if (indirect_args.capacity()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)+
                    indirect_runs.capacity()*sizeof(GlassIndirectRun)>indirect_limit) {
                    std::vector<D3D12_DRAW_INDEXED_ARGUMENTS>().swap(indirect_args);
                    std::vector<GlassIndirectRun>().swap(indirect_runs);
                    throw std::length_error("glass indirect scratch capacity");
                }
                for (std::size_t i=0;i<draws.size();) {
                    const auto* tile=draws[i].tile;
                    const auto run_first=indirect_args.size();
                    const auto range_first=i;
                    while (i<draws.size() && draws[i].tile==tile) {
                        const UINT first=draws[i].range->first;
                        UINT count=draws[i++].range->count;
                        while (i<draws.size() && draws[i].tile==tile &&
                            count<=std::numeric_limits<UINT>::max()-first &&
                            draws[i].range->first==first+count) {
                            const UINT next=draws[i].range->count;
                            if (next>std::numeric_limits<UINT>::max()-count)
                                throw std::length_error("glass indirect range");
                            count+=next;
                            ++i;
                        }
                        if (count>std::numeric_limits<UINT>::max()-first)
                            throw std::length_error("glass indirect index extent");
                        indirect_args.push_back({count,1U,first,0,0U});
                    }
                    indirect_runs.push_back({tile,run_first,indirect_args.size()-run_first,i-range_first});
                }
                const auto bytes=indirect_args.size()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
                if (bytes>std::min(indirect_limit,glass_indirect_max_bytes_))
                    throw std::length_error("glass indirect diagnostic limit");
                if (!glass_indirect_signature_) {
                    D3D12_INDIRECT_ARGUMENT_DESC argument{};
                    argument.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
                    D3D12_COMMAND_SIGNATURE_DESC desc{};
                    desc.ByteStride=sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
                    desc.NumArgumentDescs=1U;
                    desc.pArgumentDescs=&argument;
                    if (FAILED(device_->CreateCommandSignature(&desc,nullptr,IID_PPV_ARGS(&glass_indirect_signature_))))
                        throw std::runtime_error("glass indirect signature");
                }
                // This frame slot's submitted fence was waited before any uploads.
                auto& upload=glass_indirect_uploads_[frame_index_];
                if (!upload || upload->size_bytes()<bytes) {
                    constexpr std::size_t alignment=64U*1024U;
                    const auto capacity=std::min(indirect_limit,((bytes+alignment-1U)/alignment)*alignment);
                    auto created=create_buffer({capacity,true});
                    upload.reset(static_cast<Dx12Buffer*>(created.release()));
                }
                upload->update(std::as_bytes(std::span(indirect_args)));
                frame_metrics_.glass_indirect_bytes=bytes;
                indirect_ready=true;
            } catch (...) {
                indirect_runs.clear();
                indirect_args.clear();
                frame_metrics_.glass_indirect_fallback=true;
            }
        }
        if (indirect_ready) {
            for (const auto& run : indirect_runs) {
                ++frame_metrics_.glass_binding_runs;
                frame_metrics_.glass_binding_run_max=std::max(frame_metrics_.glass_binding_run_max,run.ranges);
                frame_metrics_.glass_binding_run_draw_max=std::max(frame_metrics_.glass_binding_run_draw_max,run.count);
                if (run.count==1) ++frame_metrics_.glass_binding_single_draw_runs;
                bind_glass_geometry(run.tile);
                if (run.count==1) {
                    const auto& arg=indirect_args[run.first];
                    counted_draw_indexed(DrawPass::Glass,arg.IndexCountPerInstance,1U,arg.StartIndexLocation,0,0U);
                } else if ((mv_pass_mask_ & (1U << static_cast<unsigned>(DrawPass::Glass))) != 0U) {
                    command_list_->ExecuteIndirect(glass_indirect_signature_.Get(),static_cast<UINT>(run.count),
                        glass_indirect_uploads_[frame_index_]->native_resource(),
                        static_cast<UINT64>(run.first)*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),nullptr,0U);
                    ++frame_metrics_.api_draw_calls;
                    ++frame_metrics_.api_draw_passes[static_cast<std::size_t>(DrawPass::Glass)];
                    ++frame_metrics_.glass_indirect_calls;
                    frame_metrics_.glass_indirect_commands+=run.count;
                }
                for (std::size_t j=run.first;j<run.first+run.count;++j) {
                    ++frame_metrics_.glass_logical_draws;
                    ++frame_metrics_.draw_calls;
                    frame_metrics_.triangles+=indirect_args[j].IndexCountPerInstance/3U;
                }
            }
        } else if (!tiles_present && !draws.empty()) {
        // The common resident path has one immutable legacy buffer binding.
        // Preserve the same sorted order and contiguous-index coalescing.
        bind_glass_geometry(nullptr);
        const bool glass_pass_enabled=(mv_pass_mask_ & (1U << static_cast<unsigned>(DrawPass::Glass))) != 0U;
        std::size_t submitted=0, triangles=0;
        for (std::size_t i=0;i<draws.size();) {
            const auto first=draws[i].range->first;
            auto count=draws[i++].range->count;
            while (i<draws.size() && count<=std::numeric_limits<UINT>::max()-first &&
                draws[i].range->first==first+count &&
                draws[i].range->count<=std::numeric_limits<UINT>::max()-count)
                count+=draws[i++].range->count;
            if (glass_pass_enabled) command_list_->DrawIndexedInstanced(count,1U,first,0,0U);
            ++submitted; triangles+=count/3U;
        }
        ++frame_metrics_.glass_binding_runs;
        frame_metrics_.glass_binding_run_max=std::max(frame_metrics_.glass_binding_run_max,draws.size());
        frame_metrics_.glass_binding_run_draw_max=std::max(frame_metrics_.glass_binding_run_draw_max,submitted);
        if (submitted==1U) ++frame_metrics_.glass_binding_single_draw_runs;
        frame_metrics_.glass_logical_draws+=submitted;
        frame_metrics_.draw_calls+=submitted;
        frame_metrics_.triangles+=triangles;
        if (glass_pass_enabled) {
            frame_metrics_.api_draw_calls+=submitted;
            frame_metrics_.api_draw_passes[static_cast<std::size_t>(DrawPass::Glass)]+=submitted;
        }
        } else {
        const AuthoredBuildingTileGpu* bound=nullptr;
        bool bound_any=false;
        std::size_t binding_run=0;
        std::size_t binding_run_draws=0;
        std::size_t submitted_glass_draws=0, submitted_glass_triangles=0;
        const bool glass_pass_enabled=(mv_pass_mask_ & (1U << static_cast<unsigned>(DrawPass::Glass))) != 0U;
        const auto finish_binding_run=[&]() {
            if (!binding_run_draws) return;
            frame_metrics_.glass_binding_run_max=std::max(frame_metrics_.glass_binding_run_max,binding_run);
            frame_metrics_.glass_binding_run_draw_max=std::max(frame_metrics_.glass_binding_run_draw_max,binding_run_draws);
            if (binding_run_draws==1) ++frame_metrics_.glass_binding_single_draw_runs;
        };
        for (std::size_t i=0;i<draws.size();) {
            const auto& draw=draws[i];
            if (!bound_any || bound!=draw.tile) {
                finish_binding_run();
                binding_run=0; binding_run_draws=0;
                ++frame_metrics_.glass_binding_runs;
                bind_glass_geometry(draw.tile);
                bound=draw.tile;bound_any=true;
            }
            const auto first=draw.range->first;
            auto count=draw.range->count;
            ++i;
            ++binding_run;
            // Coalesce only adjacent ranges that remain adjacent after sorting.
            while (i<draws.size() && draws[i].tile==bound &&
                count<=std::numeric_limits<UINT>::max()-first && draws[i].range->first==first+count &&
                draws[i].range->count<=std::numeric_limits<UINT>::max()-count) {
                count+=draws[i++].range->count;
                ++binding_run;
            }
            if (glass_pass_enabled) command_list_->DrawIndexedInstanced(count,1U,first,0,0U);
            ++binding_run_draws;
            ++submitted_glass_draws;
            submitted_glass_triangles+=count/3U;
        }
        finish_binding_run();
        frame_metrics_.glass_logical_draws+=submitted_glass_draws;
        frame_metrics_.draw_calls+=submitted_glass_draws;
        frame_metrics_.triangles+=submitted_glass_triangles;
        if (glass_pass_enabled) {
            frame_metrics_.api_draw_calls+=submitted_glass_draws;
            frame_metrics_.api_draw_passes[static_cast<std::size_t>(DrawPass::Glass)]+=submitted_glass_draws;
        }
        }
        frame_metrics_.glass_binding_run_ranges=draws.size();
        frame_metrics_.glass_submit_ms=elapsed(phase_start);
        // Do not retain references into tiles across streaming updates.
        indirect_runs.clear();
        indirect_args.clear();
        far_draws.clear();
        draws.clear();
    }

    if (glass_scene_inputs) {
        command_list_->OMSetRenderTargets(0U, nullptr, FALSE, nullptr);
        std::swap(glass_depth_read.Transition.StateBefore, glass_depth_read.Transition.StateAfter);
        command_list_->ResourceBarrier(1U, &glass_depth_read);
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 9U);
    frame_metrics_.scene_detail_triangles[3] = frame_metrics_.triangles - glass_triangles_begin;
    bind_information(0U);
    finish_cpu_phase(3);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 10U);
    // Water is a dedicated transparent pass after every opaque world object.
    // Snapshot the opaque HDR scene and expose read-only scene depth so the
    // shader can reflect actual bridges, buildings and shoreline geometry.
    if (draw_resident_water || draw_disaster_water || draw_sea_plane) {
        const auto draw_resident_water_geometry=[&](bool query) {
            const auto draw=[&](const auto& vertices,const auto& indices,const auto& traffic,UINT count,bool page) {
                const D3D12_VERTEX_BUFFER_VIEW views[]{vertices->vertex_buffer_view(sizeof(RoadRenderVertex)),
                    traffic->vertex_buffer_view(sizeof(std::uint8_t))};
                const auto index_view=indices->index_buffer_view();
                command_list_->IASetVertexBuffers(0U,2U,views);command_list_->IASetIndexBuffer(&index_view);
                counted_draw_indexed(DrawPass::Water, count,1U,0U,0,0U);
                if(query)++frame_metrics_.water_occlusion_query_draws;
                else {
                    ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3U;
                    if(page)++frame_metrics_.visible_water_pages;
                }
            };
            if(!draw_resident_water)return;
            if(has_continuous_water) {
                draw_continuous_water(query, !query);
            } else if(has_paged_water) {
                for(const auto& [id,page]:water_pages_) {
                    (void)id;if(!water_page_visible(page))continue;
                    draw(page.vertices,page.indices,page.traffic,page.index_count,true);
                }
            } else {
                draw(water_vertex_buffers_[0],water_index_buffers_[0],water_traffic_buffers_[0],
                    static_cast<UINT>(pending_water_.indices.size()),false);
            }
        };
        TerrainRootConstants water_constants{};
        water_constants.seed_lo = static_cast<std::uint32_t>(terrain_seed_);
        water_constants.seed_hi = static_cast<std::uint32_t>(terrain_seed_ >> 32U);
        const auto water_eye = camera_.eye_position();
        water_constants.clip_min_x = static_cast<float>(water_eye[0] - camera_.center_x);
        water_constants.clip_min_z = static_cast<float>(water_eye[1]);
        water_constants.clip_max_x = static_cast<float>(water_eye[2] - camera_.center_y);
        water_constants.clip_max_z = water_animation_time_;
        command_list_->SetGraphicsRoot32BitConstants(3U, 11U, &water_constants, 0U);
        // The sea surface needs this frame's scene copy even where no
        // resident page passes the occlusion probe.
        const bool predicate_water=!draw_sea_plane && water_predication_allowed(experimental_water_predication_,
            water_query_pipeline_state_ && water_query_heap_ && water_predicate_buffers_[frame_index_] && water_query_readback_,
            draw_resident_water,draw_disaster_water) &&
            water_query_probe_due(water_query_last_visible_,water_query_every_frame_,rendered_frame_serial);
        // Skipping a probe never reuses its predicate: copies and draws below
        // run unconditionally. Only a query issued now can suppress them.
        if(predicate_water) {
            // Same-frame depth, geometry, VS, and root constants: no stale
            // CPU visibility decision or preceding-frame occlusion result.
            command_list_->SetPredication(nullptr,0U,D3D12_PREDICATION_OP_EQUAL_ZERO);
            command_list_->OMSetRenderTargets(1U,&scene_rtv,FALSE,&dsv);
            command_list_->SetPipelineState(water_query_pipeline_state_.Get());
            command_list_->BeginQuery(water_query_heap_.Get(),D3D12_QUERY_TYPE_BINARY_OCCLUSION,frame_index_);
            draw_resident_water_geometry(true);
            command_list_->EndQuery(water_query_heap_.Get(),D3D12_QUERY_TYPE_BINARY_OCCLUSION,frame_index_);
            D3D12_RESOURCE_BARRIER query_barrier{};query_barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            query_barrier.Transition={water_predicate_buffers_[frame_index_].Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_PREDICATION,D3D12_RESOURCE_STATE_COPY_DEST};
            command_list_->ResourceBarrier(1U,&query_barrier);
            command_list_->ResolveQueryData(water_query_heap_.Get(),D3D12_QUERY_TYPE_BINARY_OCCLUSION,
                frame_index_,1U,water_predicate_buffers_[frame_index_].Get(),0U);
            query_barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
            query_barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
            command_list_->ResourceBarrier(1U,&query_barrier);
            command_list_->CopyBufferRegion(water_query_readback_.Get(),frame_index_*sizeof(std::uint64_t),
                water_predicate_buffers_[frame_index_].Get(),0U,sizeof(std::uint64_t));
            query_barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;
            query_barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PREDICATION;
            command_list_->ResourceBarrier(1U,&query_barrier);
            water_query_pending_[frame_index_]=true;
            frame_metrics_.water_predication_issued=true;
            // EQUAL_ZERO suppresses work for zero passing samples. Resource
            // barriers remain unconditional under D3D12 predication.
            command_list_->SetPredication(water_predicate_buffers_[frame_index_].Get(),0U,D3D12_PREDICATION_OP_EQUAL_ZERO);
        }
        ++frame_metrics_.water_scene_copy_passes;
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

        snapshot_opaque_depth();
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        if (road_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(road_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, road_texture_slices_, 0U);
        }
        command_list_->SetPipelineState(water_pipeline_state_.Get());
        draw_resident_water_geometry(false);
        if (draw_sea_plane) {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                sea_plane_vertices_->vertex_buffer_view(sizeof(RoadRenderVertex)),
                sea_plane_traffic_->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = sea_plane_indices_->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            counted_draw_indexed(DrawPass::Water, sea_plane_index_count_, 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            frame_metrics_.triangles += sea_plane_index_count_ / 3U;
        }
        if (draw_disaster_water) {
            const D3D12_VERTEX_BUFFER_VIEW views[]{
                disaster_water_vertex_buffers_[0]->vertex_buffer_view(sizeof(RoadRenderVertex)),
                disaster_water_traffic_buffers_[0]->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto indices = disaster_water_index_buffers_[0]->index_buffer_view();
            command_list_->IASetVertexBuffers(0U, 2U, views);
            command_list_->IASetIndexBuffer(&indices);
            counted_draw_indexed(DrawPass::Water,
                static_cast<UINT>(pending_disaster_water_.indices.size()), 1U, 0U, 0, 0U);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_water_pages;
            frame_metrics_.triangles += pending_disaster_water_.indices.size() / 3U;
        }
        command_list_->OMSetRenderTargets(1U, &scene_rtv, FALSE, &dsv);
        if(predicate_water)command_list_->SetPredication(nullptr,0U,D3D12_PREDICATION_OP_EQUAL_ZERO);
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
                    counted_draw_indexed(DrawPass::Details, count,1,first,0,0);
                    ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3;
                },true);
        };
        draw_smoke(authored_smoke_ranges_,authored_building_vertex_buffer_,
            authored_building_index_buffer_,authored_building_traffic_buffer_);
        if (authored_building_tiles_visible_) {
            for (const auto& [key, tile] : authored_building_tiles_) {
                if (!tile.published || !tile.count || tile.smoke_ranges.empty())continue;
                bind_authored_tile(tile,overview_overlay_pipeline_state_.Get());
                draw_visible_mesh_ranges(tile.smoke_ranges,detail_camera_constants,true,
                    [&](std::uint32_t first,std::uint32_t count) {
                        counted_draw_indexed(DrawPass::Details, count,1,first,0,0);
                        ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3;
                    },true);
            }
            command_list_->SetPipelineState(overview_overlay_pipeline_state_.Get());
        }
        for(const auto& [key,tile]:building_details_) {
            (void)key;
            if(tile.active && tile.ready && building_detail_publication_.accepts(tile.city_epoch))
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
        counted_draw_indexed(DrawPass::Details, static_cast<UINT>(pending_fire_.indices.size()), 1, 0, 0, 0);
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

            command_list_->SetGraphicsRootDescriptorTable(1U,
                descriptor_table_start(building_texture_heap_.Get()));
            command_list_->SetGraphicsRoot32BitConstant(2U, building_texture_binding_count(), 0U);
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
            counted_draw_indexed(DrawPass::Details,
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
    const auto ao_width = std::max(1U, (scene_extent_.width + 1U) / 2U);
    const auto ao_height = std::max(1U, (scene_extent_.height + 1U) / 2U);
    const D3D12_VIEWPORT ao_viewport{0.0F, 0.0F, static_cast<float>(ao_width),
        static_cast<float>(ao_height), 0.0F, 1.0F};
    const D3D12_RECT ao_scissor{0, 0, static_cast<LONG>(ao_width),
        static_cast<LONG>(ao_height)};
    command_list_->RSSetViewports(1U, &ao_viewport);
    command_list_->RSSetScissorRects(1U, &ao_scissor);
    command_list_->SetGraphicsRootSignature(post_process_root_signature_.Get());
    const auto current_temporal_index = static_cast<std::size_t>(rendered_frame_serial & 1U);
    // The standard overview has no temporal AA. Feed its scene directly to
    // bloom and composite, and resolve inexpensive depth-guided AO there.
    const bool direct_post = visual_quality_ < 2U && !cinematic_ && !presentation_photo_ &&
        visual_tuning_.get(VisualTuningId::RenderPurpose)<3.F && gpu_budget.post_scale<.55F &&
        photo_effects_[0]>=0.F && photo_effects_[1]<=0.F &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None &&
        information_view_strength_<.001F;

    command_list_->SetGraphicsRootDescriptorTable(0U,
        descriptor_table_start(post_process_srv_heaps_[direct_post ? std::size(temporal_targets_) : current_temporal_index].Get()));
    const double safe_fov = std::clamp(camera_.vertical_fov,
        0.5235987755982988, camera_.allow_horizon ? 1.3962634015954636 : 0.9599310885968813);
    const double safe_world_height = std::max(1.0, camera_.world_height);
    const double near_plane = camera_.near_clip_distance();
    const double far_plane = camera_.far_clip_distance();
    const auto bloom_half_width = std::max(1U, (scene_extent_.width + 1U) / 2U);
    const auto bloom_half_height = std::max(1U, (scene_extent_.height + 1U) / 2U);
    const auto bloom_quarter_width = std::max(1U, (scene_extent_.width + 3U) / 4U);
    const auto bloom_quarter_height = std::max(1U, (scene_extent_.height + 3U) / 4U);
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
    std::array<float, 1188U> post_constants{};
    constexpr std::size_t post_cbv_bytes=(sizeof(post_constants)+255U)&~std::size_t{255U};
    post_constants[1164] = capture_rotation_[0];
    post_constants[1165] = capture_rotation_[1];
    // FSR1: EASU edge-adaptive upscaling (+ light sharpening) when the 3D target is smaller than the output.
    post_constants[1166] = visual_tuning_.get(VisualTuningId::UpscaleMode) > .5F &&
        scene_extent_.width < extent_.width ? 1.0F : 0.0F;
    post_constants[1167] = visual_tuning_.get(VisualTuningId::UpscaleSharpness);
    post_constants[1168] = snow_cover_;
    post_constants[1169] = weather_ == WeatherState::Snow &&
        information_view_strength_ < .001F && terrain_debug_mode_ == terrain::TerrainMaterialDebugMode::None ? 1.0F : 0.0F;
    post_constants[1170] = direct_post ? 1.0F : 0.0F;
    post_constants[0] = 1.0F / static_cast<float>(scene_extent_.width);
    post_constants[1] = 1.0F / static_cast<float>(scene_extent_.height);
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
    post_constants[8] = (visual_quality_ == 2U ? 2.8F : 2.2F) *
        visual_tuning_.get(VisualTuningId::AoRadius);
    post_constants[9] = visual_quality_ == 2U ? 0.055F : 0.075F;
    // Half-res horizon AO carries its own linear-depth guide. A bounded
    // full-res contact term preserves curbs/legs; the depth-aware composite
    // rejects unrelated foreground/background layers at thin silhouettes.
    const float ao_distance_fade = 1.0F - static_cast<float>(std::clamp(
        (camera_.world_height - 1800.0) / 1700.0, 0.0, 1.0));
    post_constants[10] = information_view_strength_ < .001F && visual_quality_ != 0U ?
        (visual_quality_ == 2U ? .95F : .65F) * ao_distance_fade *
        visual_tuning_.get(VisualTuningId::ContactStrength) : 0.0F;
    {
        // Eye adaptation without a luminance read-back: the view direction
        // predicts the frame key. Bright sky or a sun in view stops down by
        // up to ~0.35 EV; a ground-filled night view opens up by ~0.25 EV.
        // Real-time smoothing (tau 1.2 s) in interactive frames only. Every
        // captured frame uses the converged value, so tests and screenshots
        // never depend on wall-clock time between renders.
        double target = 1.0;
        if (camera_.projection == CameraProjection::Perspective) {
            const auto eye = camera_.eye_position();
            const double fx = camera_.center_x - eye[0];
            const double fy = camera_.target_height - eye[1];
            const double fz = camera_.center_y - eye[2];
            const double length = std::max(1.0e-6, std::sqrt(fx * fx + fy * fy + fz * fz));
            const double fov = std::max(0.1, camera_.vertical_fov);
            const double sky = std::clamp((std::asin(std::clamp(fy / length, -1.0, 1.0)) +
                fov * 0.5) / fov, 0.0, 1.0);
            const auto& sun = solar_lighting.direction;
            const double sun_align = std::pow(std::max(0.0, (fx * sun[0] + fy * sun[1] +
                fz * sun[2]) / length), 6.0);
            target = 1.0 - 0.16 * sky * solar_lighting.daylight -
                0.18 * sun_align * solar_lighting.daylight +
                0.18 * solar_lighting.night * (1.0 - sky);
        }
        target = std::clamp(target, 0.78, 1.20);
        const auto now = std::chrono::steady_clock::now();
        if (!exposure_adaptation_started_ || capture_path) {
            exposure_adaptation_ = static_cast<float>(target);
        } else {
            const double dt = std::clamp(std::chrono::duration<double>(
                now - exposure_adaptation_time_).count(), 0.0, 0.5);
            exposure_adaptation_ += static_cast<float>((target - exposure_adaptation_) *
                (1.0 - std::exp(-dt / 1.2)));
        }
        exposure_adaptation_started_ = true;
        exposure_adaptation_time_ = now;
    }
    const auto look_grade=evaluate_look_grade(time_of_day_hours_);
    const bool look_allowed=information_view_strength_<.001F && !underground_view_ &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && !mv_override_clear_;
    const float look_strength=look_allowed ? visual_tuning_.get(VisualTuningId::LookGradeStrength)*
        (1.F-look_smooth(.90F,1.F,solar_lighting.night)) : 0.F;
    // Expose linear scene radiance before ACES, using the same preset/strength
    // as the print curve. This keeps lamp colour and user exposure responsive.
    post_constants[11] = solar_lighting.exposure * std::lerp(1.F,look_grade.exposure,look_strength) *
        (visual_quality_ == 2U ? 1.04F : 1.0F) * presentation_exposure_ *
        visual_tuning_.get(VisualTuningId::Exposure) * exposure_adaptation_;
    post_constants[12] = solar_lighting.night;
    post_constants[13] = solar_lighting.daylight;
    post_constants[14] = visual_quality_ == 2U ?
        visual_tuning_.get(VisualTuningId::TemporalStability) : 0.0F;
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
    post_constants[343] = mv_override_clear_ ? 1.0F : 0.0F; // MV chroma key: pixels with no scene depth become pure green
    post_constants[344] = visual_tuning_.get(VisualTuningId::BloomStrength) *
        std::lerp(1.0F, visual_tuning_.get(VisualTuningId::NightBloomStrength), solar_lighting.night);
    post_constants[345] = visual_tuning_.get(VisualTuningId::CloudCoverage);
    post_constants[346] = visual_tuning_.get(VisualTuningId::WaterReflection);
    post_constants[347] = visual_tuning_.get(VisualTuningId::CloudDepth);
    post_constants[348] = visual_tuning_.get(VisualTuningId::WaterWaveDetail);
    post_constants[349] = std::min(environment_post_budget,cinematic_ ? 1.F : effective_tuning.get(VisualTuningId::PostDetailBudget));
    post_constants[350] = visual_tuning_.get(VisualTuningId::ColorContrast);
    post_constants[351] = visual_tuning_.get(VisualTuningId::ColorSaturation);
    post_constants[352] = visual_tuning_.get(VisualTuningId::ColorTemperature);
    post_constants[353] = visual_tuning_.get(VisualTuningId::ColorVignette);
    post_constants[354] = visual_tuning_.get(VisualTuningId::ColorGrain);
    std::copy(look_grade.lift.begin(),look_grade.lift.end(),post_constants.begin()+1172U);
    std::copy(look_grade.gamma.begin(),look_grade.gamma.end(),post_constants.begin()+1176U);
    std::copy(look_grade.gain.begin(),look_grade.gain.end(),post_constants.begin()+1180U);
    post_constants[1175]=look_strength;
    post_constants[1179]=look_grade.contrast;
    post_constants[1183]=look_grade.saturation;
    // Keep the usual map and street cameras crisp; a weak miniature look is
    // the default for oblique aerial perspective. Capture may raise strength.
    const bool tilt_allowed=look_allowed && photo_effects_[0]>=0.F &&
        camera_.projection==CameraProjection::Perspective &&
        visual_tuning_.get(VisualTuningId::TiltShift)>.5F;
    const float tilt_strength=tilt_allowed ? visual_tuning_.get(VisualTuningId::TiltShiftStrength)*
        look_smooth(35.F,100.F,static_cast<float>(atmosphere_eye[1]-camera_.target_height)) : 0.F;
    post_constants[1184]=tilt_strength;
    post_constants[1185]=visual_tuning_.get(VisualTuningId::TiltShiftCenter);
    post_constants[1186]=visual_tuning_.get(VisualTuningId::TiltShiftWidth);
    post_constants[1187]=look_allowed ? look_twilight(time_of_day_hours_) : 0.F;
    const auto smart_grade = smart_color_filter(time_of_day_hours_, environment_year_phase_,
        information_view_strength_ < .001F ? smart_color_filter_mode_ : SmartColorFilterMode::Off);
    std::copy(smart_grade.gain.begin(), smart_grade.gain.end(), post_constants.begin() + 356U);
    post_constants[359] = smart_grade.saturation;
    post_constants[360] = visual_tuning_.get(VisualTuningId::BloomThreshold);
    post_constants[361] = visual_tuning_.get(VisualTuningId::BloomKnee);
    post_constants[362] = visual_tuning_.get(VisualTuningId::BloomRadius);
    post_constants[363] = visual_tuning_.get(VisualTuningId::BloomLowCost);
    post_constants[364] = visual_tuning_.get(VisualTuningId::AoMinimumVisibility);
    post_constants[365] = local_lamp_tiling_ ? 1.0F : 0.0F;
    post_constants[366] = static_cast<float>(previous_temporal_camera_.distance +
        std::max(1.0,previous_temporal_camera_.world_height)*8.0);
    post_constants[367] = static_cast<float>(previous_temporal_camera_.distance -
        std::max(1.0,previous_temporal_camera_.world_height)*4.0);
    vehicle_headlight_count_=0U;
    // Real, persistent lamp positions survive the emitter leaving the screen.
    // Select only the near field; the post pass uses final opaque depth for
    // conservative screen-space contact occlusion on every visible material.
    if(information_view_strength_<.001F && solar_lighting.night>.001F && camera_.projection==CameraProjection::Perspective) {
        struct LampCandidate { std::array<float,4> position; std::array<float,3> color; };
        std::vector<LampCandidate> candidates;
        const auto view_position=[&](const auto& p) {
            const float x=static_cast<float>(p[0]-camera_.center_x), y=static_cast<float>(p[1]),
                z=static_cast<float>(p[2]-camera_.center_y);
            const auto row=[&](unsigned r) { return camera_constants[r]*x+camera_constants[r+1]*y+
                camera_constants[r+2]*z+camera_constants[r+3]; };
            return std::array<float,3>{row(0)*post_constants[6]*post_constants[7],
                row(4)*post_constants[6],row(12)};
        };
        const auto view_direction=[&](const auto& d) {
            const auto row=[&](unsigned r) { return camera_constants[r]*d[0]+camera_constants[r+1]*d[1]+
                camera_constants[r+2]*d[2]; };
            return std::array<float,3>{row(0)*post_constants[6]*post_constants[7],
                row(4)*post_constants[6],row(12)};
        };
        const auto append_lamps=[&](const auto& emitters) {
            for(const auto& emitter:emitters) {
                const auto v=view_position(emitter.position);
                if(v[2]<-20 || v[2]>240 || std::abs(v[0])>v[2]*post_constants[6]*post_constants[7]+24 ||
                    std::abs(v[1])>v[2]*post_constants[6]+24) continue;
                candidates.push_back({{v[0],v[1],v[2],20.0F},street_light_colours_enabled_ ?
                    emitter.color : std::array<float,3>{1.F,.79F,.52F}});
            }
        };
        if (capture_lamp_enabled_) {
            const auto v = view_position(capture_lamp_position_);
            // Capture-only fixture: brighter and whiter than a street lamp so rail colour reads under light.
            candidates.push_back({{v[0], v[1], v[2], 20.0F}, {3.F, 2.6F, 2.1F}});
        } else {
            constexpr double lamp_cell_size = 128.0;
            if (street_lamp_grid_dirty_) {
                street_lamp_grid_.clear();
                const auto index = [&](const auto& emitters) {
                    for (const auto& emitter : emitters) {
                        const auto& p = emitter.position;
                        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
                        street_lamp_grid_[{static_cast<int>(std::floor(p[0]/lamp_cell_size)),
                            static_cast<int>(std::floor(p[2]/lamp_cell_size))}].push_back(emitter);
                    }
                };
                if (road_pages_.empty()) index(legacy_lamp_positions_);
                else for (const auto& [id,page] : road_pages_) index(page.lamp_positions);
                street_lamp_grid_dirty_ = false;
            }
            const auto eye = camera_.eye_position();
            // A sphere containing the whole expanded 240 m view frustum, including
            // wide aspect ratios and lamps just behind the eye. Never cull by page
            // centre: emitters may extend beyond their source road page.
            const double half_x = 240.0*post_constants[6]*post_constants[7]+24.0;
            const double half_y = 240.0*post_constants[6]+24.0;
            const double radius = std::sqrt(240.0*240.0+half_x*half_x+half_y*half_y)+20.0;
            const int min_x = static_cast<int>(std::floor((eye[0]-radius)/lamp_cell_size));
            const int max_x = static_cast<int>(std::floor((eye[0]+radius)/lamp_cell_size));
            const int min_z = static_cast<int>(std::floor((eye[2]-radius)/lamp_cell_size));
            const int max_z = static_cast<int>(std::floor((eye[2]+radius)/lamp_cell_size));
            for (int z=min_z; z<=max_z; ++z) for (int x=min_x; x<=max_x; ++x) {
                const auto found = street_lamp_grid_.find({x,z});
                if (found != street_lamp_grid_.end()) append_lamps(found->second);
            }
        }
        const auto nearer=[](const auto& a,const auto& b) {
            const auto distance=[](const auto& p) { return p[0]*p[0]+p[1]*p[1]+p[2]*p[2]; };
            const float da=distance(a.position),db=distance(b.position);
            return da==db ? std::tie(a.position,a.color)<std::tie(b.position,b.color) : da<db;
        };
        const auto selected = std::min<std::size_t>(64, candidates.size());
        std::partial_sort(candidates.begin(), candidates.begin()+selected, candidates.end(), nearer);
        candidates.resize(selected);
        post_constants[332]=camera_constants[1]*post_constants[6]*post_constants[7];
        post_constants[333]=camera_constants[5]*post_constants[6];
        post_constants[334]=camera_constants[13];
        post_constants[335]=240.0F;
        std::vector<std::array<float,4>> lamps;
        for(std::size_t i=0;i<std::min<std::size_t>(64,candidates.size());++i) {
            lamps.push_back(candidates[i].position);
            std::copy(candidates[i].position.begin(),candidates[i].position.end(),post_constants.begin()+76+i*4);
            std::copy(candidates[i].color.begin(),candidates[i].color.end(),post_constants.begin()+496+i*4);
        }
        auto masks=local_lamp_tile_masks(lamps,post_constants[6],post_constants[7]);
        if(!local_lamp_tiling_)masks.fill(UINT32_MAX);
        std::memcpy(post_constants.data()+368U,masks.data(),sizeof(masks));

        // Read the same quantized pose pair and interpolation as the actor VS.
        std::vector<VehicleHeadlightPose> vehicle_poses;
        for(std::size_t key=0;key<road_actor_instance_templates_.size();++key) {
            const auto local_key=key%road_actor_templates_per_lod;
            if(!road_actor_instance_template_is_vehicle(static_cast<std::uint32_t>(key))) continue;
            const auto footprint=road_vehicle_visual_footprint(static_cast<std::uint8_t>(local_key/4U));
            for(const auto& actor:road_actor_instance_templates_[key].pending_instances) {
                VehicleHeadlightPose pose;
                pose.stable_id=std::uint64_t(actor.stable_id[0]) | (std::uint64_t(actor.stable_id[1])<<32U);
                for(std::size_t axis=0;axis<3;++axis) {
                    pose.position[axis]=actor.position[axis];
                    pose.previous_position[axis]=actor.previous_position[axis];
                }
                pose.yaw_basis=vehicle_headlight_unpack_basis(actor.yaw_basis);
                pose.previous_yaw_basis=vehicle_headlight_unpack_basis(actor.previous_yaw_basis);
                pose.width=static_cast<float>(footprint[0]);
                pose.length=static_cast<float>(footprint[1]);
                pose.emitter_height=vehicle_headlight_emitter_height(static_cast<std::uint8_t>(local_key/4U));
                pose.opacity=actor.tint[3];
                const auto v=view_position(pose.position);
                if(v[2]<-36.F || v[2]>216.F || std::abs(v[0])>std::max(0.F,v[2])*post_constants[6]*post_constants[7]+36.F ||
                    std::abs(v[1])>std::max(0.F,v[2])*post_constants[6]+36.F) continue;
                vehicle_poses.push_back(pose);
            }
        }
        const auto beams=select_vehicle_headlights(vehicle_poses,camera_.eye_position(),
            road_actor_instance_interpolation_,vehicle_headlights_enabled_ ? solar_lighting.night : 0.F);
        for(std::size_t i=0;i<beams.count;++i) {
            const auto& beam=beams.emitters[i];
            const auto p=view_position(beam.position),d=view_direction(beam.direction);
            std::copy(p.begin(),p.end(),post_constants.begin()+752+i*4);
            post_constants[755+i*4]=beam.range;
            std::copy(d.begin(),d.end(),post_constants.begin()+880+i*4);
            post_constants[883+i*4]=beam.outer_cosine;
            std::copy(beam.color.begin(),beam.color.end(),post_constants.begin()+1008+i*4);
            post_constants[1011+i*4]=beam.inner_cosine;
        }
        vehicle_headlight_count_=beams.count;
        post_constants[1136]=static_cast<float>(beams.count);
        post_constants[1137]=140.F; post_constants[1138]=180.F; post_constants[1139]=1.F;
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
    // Humid summer air thickens and whitens aerial perspective; dry winter
    // air keeps distant ridges and skylines legible. Cinematic keeps its own.
    const auto season = visual_season();
    post_constants[339] = cinematic_ ? .5F : season.humidity;
    post_constants[55] = pack_information_weather(atmospheric_strength *
        (cinematic_ ? 1.0F : season.haze_scale) *
        visual_tuning_.get(VisualTuningId::AtmosphereStrength) * atmosphere_band_gain,
        weather_, cinematic_ && information_view_strength_ < 0.001F);
    auto& post_buffer = post_constant_buffers_[frame_index_];
    const auto& lake=metro_overview_.reflection_lake.valid ? metro_overview_.reflection_lake :
        metro_ground_fallback_.reflection_lake;
    const bool lake_reflection_ready=lake.valid && lake_reflection_pipeline_ && lake_reflection_target_ &&
        lake_reflection_depth_ && lake_reflection_grid_ && lake_reflection_index_count_>0U && inverse_valid &&
        !underground_view_ && camera_.projection==CameraProjection::Perspective &&
        camera_.eye_position()[1]>static_cast<double>(lake.height)+.5 && photo_effects_[0]>=0.0F &&
        terrain_debug_mode_==terrain::TerrainMaterialDebugMode::None && information_view_strength_<.001F &&
        visual_quality_!=0U && visual_tuning_.get(VisualTuningId::WaterReflection)>.001F;
    post_constants[1140]=lake.height;post_constants[1141]=lake_reflection_ready?1.0F:0.0F;
    post_constants[355]=cached_water_sky?1.0F:0.0F; // visualTuning2.w, reserved cache protocol
    post_constants[1142]=static_cast<float>(lake_reflection_grid_step_);
    post_constants[1143]=static_cast<float>((scene_extent_.width-1U+lake_reflection_grid_step_-1U)/lake_reflection_grid_step_+1U);
    post_constants[1144]=static_cast<float>(lake.bounds.minimum_x-camera_.center_x);
    post_constants[1145]=static_cast<float>(lake.bounds.minimum_y-camera_.center_y);
    post_constants[1146]=static_cast<float>(lake.bounds.maximum_x-camera_.center_x);
    post_constants[1147]=static_cast<float>(lake.bounds.maximum_y-camera_.center_y);
    std::copy(current_clip_rows.begin(),current_clip_rows.end(),post_constants.begin()+1148U);
    if (!post_buffer) post_buffer = std::make_unique<Dx12Buffer>(device_.Get(),
        rhi::BufferDesc{post_cbv_bytes, true}, std::span<const std::byte>{});
    post_buffer->update(std::as_bytes(std::span(post_constants)));
    if (capture_path) {
        core::log_format(core::LogLevel::Info,"Lake planar reprojection ready={} height={} area={} indices={} sky_cache={}",
            lake_reflection_ready,lake.height,lake.area,lake_reflection_index_count_,cached_water_sky);
        core::log_format(core::LogLevel::Info,"GPU work reduction: scene={}x{} shadow_far={} live_copies={} live_reuses={} rail_ranges={} terrain_budget={} post_budget={}",
            scene_extent_.width,scene_extent_.height,light_constants[124],live_shadow_copies_,live_shadow_reuses_,
            rail_ranges_.size(),light_constants[126],post_constants[349]);
        core::log_format(core::LogLevel::Info,
            "Reference purpose: purpose={} flags={} glass_snapshot={} interior_sky={}",
            visual_tuning_.get(VisualTuningId::RenderPurpose), light_constants[123], glass_scene_inputs,
            visual_tuning_.get(VisualTuningId::InteriorSkyOcclusion));
        core::log_format(core::LogLevel::Info,
            "Reference timing device: adapter={} driver={} timestamp_hz={} draw_calls={} triangles={}",
            adapter_name_,adapter_driver_version_,timestamp_frequency_,frame_metrics_.draw_calls,frame_metrics_.triangles);
        core::log_format(core::LogLevel::Info,
            "Reference building handoff: metro={} visual={} valid={} covers={} owner={} complete={} tiled={} pv={} traffic={} wanted={}/{}/{}/{} published={}/{}/{}/{} proxy={}/{}/{} total={}",
            static_cast<int>(building_intent.metro_band),static_cast<int>(building_intent.visual_band),
            building_intent.valid,building_intent.overview_covers_view,building_intent.native_body_owner,
            body_scene_complete_,authored_building_tiles_visible_,pv_overview_overlay_,bool(metro_overview_.overlay_traffic),
            body_wanted_.source,body_wanted_.request,body_wanted_.layer,body_wanted_.valid,
            body_published_.source,body_published_.request,body_published_.layer,body_published_.valid,
            metro_overview_.structure_proxy.first,metro_overview_.structure_proxy.count,metro_overview_.structure_proxy.known,
            metro_overview_.overlay_index_count);
        core::log_format(core::LogLevel::Info,
            "Reference capture GPU inputs: cinematic={} quality={} material_scale={} detail_band={} indirect={} glass_R={} glass_T={} exposure={} post_budget={} bloom_strength={} bloom_threshold={} bloom_knee={} bloom_radius={} contrast={} saturation={} temperature={} ao_floor={} taa_mix={}",
            cinematic_,visual_quality_,gpu_budget.material_scale,light_constants[75],
            light_constants[116],light_constants[118],light_constants[119],post_constants[11],
            post_constants[349],post_constants[344],post_constants[360],post_constants[361],
            post_constants[362],post_constants[350],post_constants[351],post_constants[352],
            post_constants[364],post_constants[14]);
    }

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
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.triangles;
    }

    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+22U);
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
    command_list_->ResourceBarrier(direct_post ? 1U : 2U, temporal_barriers);
    frame_metrics_.perspective_temporal_enabled=experimental_perspective_temporal_;
    frame_metrics_.perspective_temporal_selected=false;
    if (!direct_post) {
        auto temporal_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        temporal_rtv.ptr += static_cast<SIZE_T>(2U + current_temporal_index) *
            post_process_rtv_descriptor_size_;
        command_list_->OMSetRenderTargets(1U, &temporal_rtv, FALSE, nullptr);
        command_list_->RSSetViewports(1U, &viewport);
        command_list_->RSSetScissorRects(1U, &scissor);
        // Use the exact cinematicCamera.w written into this frame's post CBV;
        // lens-enabled perspective (1) is eligible, orthographic (2/3) is not.
        const bool perspective_temporal=perspective_temporal_allowed(experimental_perspective_temporal_,
            temporal_perspective_pipeline_state_.Get()!=nullptr,post_constants[75]);
        frame_metrics_.perspective_temporal_selected=perspective_temporal;
        command_list_->SetPipelineState(perspective_temporal ? temporal_perspective_pipeline_state_.Get() : temporal_pipeline_state_.Get());
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.triangles;
    }

    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+23U);
    // At zero strength the extract shader writes black and composition never
    // samples either bloom texture, so skip both passes. The bloom targets
    // then stay in PIXEL_SHADER_RESOURCE, the state they rest in between frames.
    const bool bloom_enabled = post_constants[344] > 0.0F;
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
    if (!direct_post)
        command_list_->ResourceBarrier(bloom_enabled ? 2U : 1U, bloom_extract_barriers);
    else if (bloom_enabled)
        command_list_->ResourceBarrier(1U, &bloom_extract_barriers[1]);
    const D3D12_VIEWPORT bloom_half_viewport{0.0F, 0.0F,
        static_cast<float>(bloom_half_width), static_cast<float>(bloom_half_height), 0.0F, 1.0F};
    const D3D12_RECT bloom_half_scissor{0, 0, static_cast<LONG>(bloom_half_width),
        static_cast<LONG>(bloom_half_height)};
    if (bloom_enabled) {
        auto bloom_half_rtv = post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        bloom_half_rtv.ptr += static_cast<SIZE_T>(4U) * post_process_rtv_descriptor_size_;
        command_list_->OMSetRenderTargets(1U, &bloom_half_rtv, FALSE, nullptr);
        command_list_->RSSetViewports(1U, &bloom_half_viewport);
        command_list_->RSSetScissorRects(1U, &bloom_half_scissor);
        command_list_->SetPipelineState(bloom_extract_pipeline_state_.Get());
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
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
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.triangles;
    }

    // Reprojection belongs to composition, not bloom. Keep the existing
    // timestamp partition useful when comparing reflection cost.
    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+24U);
    if(lake_reflection_ready) {
        D3D12_RESOURCE_BARRIER lake_barriers[3]{};
        const auto vertex_and_pixel=static_cast<D3D12_RESOURCE_STATES>(
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        for(auto& barrier:lake_barriers)barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        lake_barriers[0].Transition={hdr_scene_target_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,vertex_and_pixel};
        lake_barriers[1].Transition={depth_buffer_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,vertex_and_pixel};
        lake_barriers[2].Transition={lake_reflection_target_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
        command_list_->ResourceBarrier(3U,lake_barriers);
        auto lake_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        lake_rtv.ptr+=static_cast<SIZE_T>(11U)*post_process_rtv_descriptor_size_;
        const auto lake_dsv=lake_reflection_dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        constexpr float clear_lake[]{0,0,0,0};
        command_list_->ClearRenderTargetView(lake_rtv,clear_lake,0U,nullptr);
        command_list_->ClearDepthStencilView(lake_dsv,D3D12_CLEAR_FLAG_DEPTH,1.0F,0U,0U,nullptr);
        command_list_->OMSetRenderTargets(1U,&lake_rtv,FALSE,&lake_dsv);
        command_list_->RSSetViewports(1U,&ao_viewport);
        command_list_->RSSetScissorRects(1U,&ao_scissor);
        command_list_->SetPipelineState(lake_reflection_pipeline_.Get());
        const auto lake_indices=lake_reflection_grid_->index_buffer_view();
        command_list_->IASetIndexBuffer(&lake_indices);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        command_list_->DrawIndexedInstanced(lake_reflection_index_count_,1U,0U,0,0U);
        ++frame_metrics_.draw_calls;frame_metrics_.triangles+=lake_reflection_index_count_/3U;
        for(auto& barrier:lake_barriers)std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(3U,lake_barriers);
    }
    D3D12_RESOURCE_BARRIER composite_barriers[2]{};
    composite_barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    composite_barriers[0].Transition.pResource = render_targets_[frame_index_].Get();
    composite_barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    composite_barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    composite_barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    composite_barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    composite_barriers[1].Transition.pResource = bloom_quarter_target_.Get();
    composite_barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    composite_barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    composite_barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(bloom_enabled ? 2U : 1U, composite_barriers);
    bool cloud_volume_ready=false;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 44U);
    if(experimental_cloud_volume_lut_ && cloud_volume_lut_target_ && cloud_volume_lut_pipeline_ &&
        tone_map_cloud_pipeline_ && tone_map_normal_cloud_pipeline_ && tone_map_ground_air_cloud_pipeline_ &&
        photo_prepare_cloud_pipeline_) {
        D3D12_RESOURCE_BARRIER cloud_barrier{};cloud_barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        cloud_barrier.Transition={cloud_volume_lut_target_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
        command_list_->ResourceBarrier(1U,&cloud_barrier);
        auto cloud_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        cloud_rtv.ptr+=static_cast<SIZE_T>(10U)*post_process_rtv_descriptor_size_;
        const D3D12_VIEWPORT cloud_viewport{0.F,0.F,float(cloud_volume_width_),float(cloud_volume_height_),0.F,1.F};
        const D3D12_RECT cloud_scissor{0,0,LONG(cloud_volume_width_),LONG(cloud_volume_height_)};
        command_list_->OMSetRenderTargets(1U,&cloud_rtv,FALSE,nullptr);
        command_list_->RSSetViewports(1U,&cloud_viewport);command_list_->RSSetScissorRects(1U,&cloud_scissor);
        command_list_->SetPipelineState(cloud_volume_lut_pipeline_.Get());
        counted_draw(DrawPass::Post, 3U,1U,0U,0U);
        ++frame_metrics_.draw_calls;++frame_metrics_.triangles;
        std::swap(cloud_barrier.Transition.StateBefore,cloud_barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(1U,&cloud_barrier);
        cloud_volume_ready=true;
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 45U);
    frame_metrics_.cloud_volume_lut_selected=cloud_volume_ready;
    if (photo_effects_[1] > 0.0F || tilt_strength > 0.0F) {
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
        command_list_->SetPipelineState(cloud_volume_ready ? photo_prepare_cloud_pipeline_.Get() : photo_prepare_pipeline_state_.Get());
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
        transition_photo(photo_prepared_target_.Get(), false);
        transition_photo(photo_far_target_.Get(), true);
        transition_photo(photo_near_target_.Get(), true);
        photo_rtv.ptr += post_process_rtv_descriptor_size_;
        command_list_->OMSetRenderTargets(2U, &photo_rtv, TRUE, nullptr);
        command_list_->RSSetViewports(1U, &bloom_half_viewport);
        command_list_->RSSetScissorRects(1U, &bloom_half_scissor);
        command_list_->SetPipelineState(photo_bokeh_pipeline_state_.Get());
        counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
        transition_photo(photo_far_target_.Get(), false);
        transition_photo(photo_near_target_.Get(), false);
        frame_metrics_.draw_calls += 2U;
        frame_metrics_.triangles += 2U;
    }
    const D3D12_VIEWPORT output_viewport{0,0,static_cast<float>(extent_.width),static_cast<float>(extent_.height),0,1};
    const D3D12_RECT output_scissor{0,0,static_cast<LONG>(extent_.width),static_cast<LONG>(extent_.height)};
    // NATIVE_GLASS_TONEMAP_BEGIN: inactive path retains the original target and PSO.
    const bool retained_glass_valid=native_glass_enabled_ && retained_ui_glass_.count>0 && retained_ui_glass_.count<=NativeGlassSnapshot::capacity &&
        retained_ui_glass_.viewport_width==extent_.width && retained_ui_glass_.viewport_height==extent_.height &&
        std::all_of(retained_ui_glass_.surfaces.begin(),retained_ui_glass_.surfaces.begin()+retained_ui_glass_.count,
            [this](const auto& surface){return native_glass_surface_valid(surface);});
    const bool native_glass_resources_ok=(native_glass_geometry_valid() || retained_glass_valid) && ensure_native_glass_resources();
    const auto native_glass_decision_at=std::chrono::steady_clock::now();
    NativeGlassToolbar native_glass_draw_toolbar=native_glass_toolbar_;
    auto native_glass_draw_updated=native_glass_updated_;
    NativeGlassMode native_glass_draw_mode=NativeGlassMode::Off;
    // Lazy PSO/resource setup may consume time: recheck freshness at the real decision.
    if(native_glass_resources_ok && native_glass_geometry_valid())
        native_glass_draw_mode=NativeGlassMode::Glass;
    else if(native_glass_enabled_ && native_glass_toolbar_.enabled && native_glass_last_safe_valid_ &&
        native_glass_last_safe_.viewport_width==extent_.width && native_glass_last_safe_.viewport_height==extent_.height &&
        native_glass_composite_pso_ && native_glass_tone_target_ && native_glass_blur_target_) {
        native_glass_draw_mode=NativeGlassMode::OpaqueFallback;
        native_glass_draw_toolbar=native_glass_last_safe_;
        native_glass_draw_updated=native_glass_last_safe_updated_;
    }
    NativeGlassSnapshot draw_snapshot{};
    bool multi_fallback=false;
    if(native_glass_multi_) {
        native_glass_draw_updated=native_glass_updated_;
        if(native_glass_resources_ok && native_glass_geometry_valid())draw_snapshot=native_glass_snapshot_;
        else if(native_glass_enabled_ && native_glass_snapshot_.count && native_glass_safe_snapshot_valid_ &&
            native_glass_safe_snapshot_.viewport_width==extent_.width && native_glass_safe_snapshot_.viewport_height==extent_.height &&
            native_glass_composite_pso_ && native_glass_tone_target_ && native_glass_blur_target_) {
            draw_snapshot=native_glass_safe_snapshot_;multi_fallback=true;
        }
        native_glass_draw_mode=!draw_snapshot.count?NativeGlassMode::Off:multi_fallback?NativeGlassMode::OpaqueFallback:NativeGlassMode::Glass;
        if(draw_snapshot.count)native_glass_draw_toolbar=draw_snapshot.surfaces[0];
    } else if(native_glass_draw_mode!=NativeGlassMode::Off) {
        draw_snapshot.count=1;draw_snapshot.serial=native_glass_draw_toolbar.serial;
        draw_snapshot.viewport_width=extent_.width;draw_snapshot.viewport_height=extent_.height;
        static_cast<NativeGlassToolbar&>(draw_snapshot.surfaces[0])=native_glass_draw_toolbar;
        draw_snapshot.surfaces[0].id=1;draw_snapshot.surfaces[0].opacity=.13F;
    }
    // Retained UI bounds are from the very context that produced this frame's
    // foreground mesh. They need neither WebView freshness nor an ACK lease.
    const bool web_glass_ready=native_glass_draw_mode==NativeGlassMode::Glass && native_glass_geometry_valid();
    if(retained_glass_valid && native_glass_resources_ok) {
        // Never promote expired WebView fallback regions back to live glass.
        if(native_glass_draw_mode!=NativeGlassMode::Glass) { draw_snapshot.count=0; draw_snapshot.serial=native_glass_snapshot_.serial; }
        draw_snapshot.viewport_width=extent_.width; draw_snapshot.viewport_height=extent_.height;
        for(std::uint32_t i=0;i<retained_ui_glass_.count && draw_snapshot.count<NativeGlassSnapshot::capacity;++i)
            draw_snapshot.surfaces[draw_snapshot.count++]=retained_ui_glass_.surfaces[i];
        native_glass_draw_mode=NativeGlassMode::Glass;
        native_glass_draw_toolbar=draw_snapshot.surfaces[0];
    }
    bool needs_shared_blur=false;
    for(std::uint32_t i=0;i<draw_snapshot.count;++i)needs_shared_blur=needs_shared_blur ||
        (native_glass_draw_mode==NativeGlassMode::Glass && !draw_snapshot.surfaces[i].reduce_transparency && !draw_snapshot.surfaces[i].high_contrast && draw_snapshot.surfaces[i].opacity<1.F);
    const bool draw_native_glass=native_glass_draw_mode==NativeGlassMode::Glass;
    const bool draw_native_glass_surface=native_glass_draw_mode!=NativeGlassMode::Off;
    const double native_glass_draw_age_ms=native_glass_draw_updated==std::chrono::steady_clock::time_point{}?0.0:
        std::chrono::duration<double,std::milli>(native_glass_decision_at-native_glass_draw_updated).count();
    native_glass_ready_=false;native_glass_snapshot_ready_=false;
    NativeGlassSurfacesFrameProof surfaces_proof{};surfaces_proof.snapshot=draw_snapshot;surfaces_proof.snapshot_serial=draw_snapshot.serial;
    surfaces_proof.width=extent_.width;surfaces_proof.height=extent_.height;surfaces_proof.multi_surface=native_glass_multi_;
    const auto glass_transition=[&](ID3D12Resource* resource,bool to_target){
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource=resource;b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore=to_target?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET;
        b.Transition.StateAfter=to_target?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        command_list_->ResourceBarrier(1,&b);
    };
    auto tone_output_rtv=backbuffer_rtv;
    // Marker14 includes tone-target transition/setup but excludes CPU lazy allocation.
    if(native_glass_timing_enabled_)command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+14U);
    if(draw_native_glass_surface){glass_transition(native_glass_tone_target_.Get(),true);tone_output_rtv=native_glass_rtv_heap_->GetCPUDescriptorHandleForHeapStart();}
    const bool use_ground_air=normal_composite_allowed(experimental_ground_air_lut_,
        ground_air_lut_target_.Get()!=nullptr && ground_air_lut_pipeline_state_.Get()!=nullptr &&
        tone_map_ground_air_pipeline_state_.Get()!=nullptr,
        post_constants[55],post_constants[60],std::max(post_constants[61],tilt_strength),post_constants[62]);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 46U);
    if(use_ground_air) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition={ground_air_lut_target_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
        command_list_->ResourceBarrier(1U,&barrier);
        auto lut_rtv=post_process_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        lut_rtv.ptr+=static_cast<SIZE_T>(9U)*post_process_rtv_descriptor_size_;
        const D3D12_VIEWPORT lut_viewport{0,0,512.F,288.F,0,1};
        const D3D12_RECT lut_scissor{0,0,512,288};
        command_list_->OMSetRenderTargets(1U,&lut_rtv,FALSE,nullptr);
        command_list_->RSSetViewports(1U,&lut_viewport);
        command_list_->RSSetScissorRects(1U,&lut_scissor);
        command_list_->SetPipelineState(ground_air_lut_pipeline_state_.Get());
        counted_draw(DrawPass::Post, 3U,1U,0U,0U);
        ++frame_metrics_.draw_calls; ++frame_metrics_.triangles;
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        command_list_->ResourceBarrier(1U,&barrier);
    }
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 47U);
    command_list_->OMSetRenderTargets(1U, &tone_output_rtv, FALSE, nullptr);
    command_list_->RSSetViewports(1U, &output_viewport);
    command_list_->RSSetScissorRects(1U, &output_scissor);
    const bool normal_composite=normal_composite_allowed(experimental_normal_composite_,
        tone_map_normal_pipeline_state_.Get()!=nullptr,post_constants[55],post_constants[60],
        std::max(post_constants[61],tilt_strength),post_constants[62]);
    frame_metrics_.normal_composite_selected=normal_composite && !use_ground_air;
    frame_metrics_.ground_air_lut_selected=use_ground_air;
    command_list_->SetPipelineState(cloud_volume_ready ?
        (use_ground_air ? tone_map_ground_air_cloud_pipeline_.Get() :
         normal_composite ? tone_map_normal_cloud_pipeline_.Get() : tone_map_cloud_pipeline_.Get()) :
        (use_ground_air ? tone_map_ground_air_pipeline_state_.Get() :
         normal_composite ? tone_map_normal_pipeline_state_.Get() : tone_map_pipeline_state_.Get()));
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 48U);
    counted_draw(DrawPass::Post, 3U, 1U, 0U, 0U);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 49U);
    ++frame_metrics_.draw_calls;
    ++frame_metrics_.triangles;
    // NATIVE_GLASS_TONEMAP_END / NATIVE_GLASS_COMPOSITE_BEGIN.
    command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+25U);
    if(native_glass_timing_enabled_) {
        command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+15U);
        command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+16U);
    }
    if(draw_native_glass_surface){
        glass_transition(native_glass_tone_target_.Get(),false);
        const std::array<float,16> blur_constants{0,0,0,0,0,0,0,0,static_cast<float>(extent_.width),static_cast<float>(extent_.height)};

        command_list_->SetGraphicsRootSignature(native_glass_root_.Get());
        command_list_->SetGraphicsRootDescriptorTable(0,descriptor_table_start(native_glass_srv_heap_.Get()));
        command_list_->SetGraphicsRoot32BitConstants(1,16,blur_constants.data(),0);
        if(needs_shared_blur){
            surfaces_proof.shared_blur_count=1;
            glass_transition(native_glass_blur_target_.Get(),true);
            auto blur_rtv=native_glass_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
            blur_rtv.ptr+=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            command_list_->OMSetRenderTargets(1,&blur_rtv,FALSE,nullptr);
            const auto bw=std::max(1U,(extent_.width+3U)/4U),bh=std::max(1U,(extent_.height+3U)/4U);
            const D3D12_VIEWPORT native_glass_blur_viewport{0,0,static_cast<float>(bw),static_cast<float>(bh),0,1};
            const D3D12_RECT small_scissor{0,0,static_cast<LONG>(bw),static_cast<LONG>(bh)};
            command_list_->RSSetViewports(1,&native_glass_blur_viewport);command_list_->RSSetScissorRects(1,&small_scissor);
            command_list_->SetPipelineState(native_glass_blur_pso_.Get());counted_draw(DrawPass::Post, 3,1,0,0);
            glass_transition(native_glass_blur_target_.Get(),false);
            ++frame_metrics_.draw_calls;++frame_metrics_.triangles;
        }
        command_list_->OMSetRenderTargets(1,&backbuffer_rtv,FALSE,nullptr);
        command_list_->RSSetViewports(1,&output_viewport);command_list_->RSSetScissorRects(1,&output_scissor);
        // Initialize backbuffer once from the world tone image (coverage=0 copy mode).
        // Composite PSO alpha blending needs an initialized destination for every pixel.
        auto copy_constants=blur_constants;copy_constants[13]=-1.F;
        command_list_->SetGraphicsRoot32BitConstants(1,16,copy_constants.data(),0);
        command_list_->SetPipelineState(native_glass_composite_pso_.Get());counted_draw(DrawPass::Post, 3,1,0,0);
        ++frame_metrics_.draw_calls;++frame_metrics_.triangles;
        for(std::uint32_t i=0;i<draw_snapshot.count;++i) {
            const auto& t=draw_snapshot.surfaces[i];
            const bool opaque=native_glass_draw_mode==NativeGlassMode::OpaqueFallback || t.reduce_transparency || t.high_contrast || t.opacity>=1.F;
            const std::array<float,16> constants{t.x,t.y,t.width,t.height,t.clip_left,t.clip_top,t.clip_right,t.clip_bottom,
                static_cast<float>(extent_.width),static_cast<float>(extent_.height),std::min(t.radius,std::min(t.width,t.height)*.5F),
                t.reduced_motion?0.F:t.hover,t.reduced_motion?0.F:t.pressed,opaque?1.F:0.F,t.opacity,t.high_contrast?1.F:0.F};
            const D3D12_RECT region{static_cast<LONG>(std::floor(std::max(t.x,t.clip_left))),static_cast<LONG>(std::floor(std::max(t.y,t.clip_top))),
                static_cast<LONG>(std::ceil(std::min(t.x+t.width,t.clip_right))),static_cast<LONG>(std::ceil(std::min(t.y+t.height,t.clip_bottom)))};
            command_list_->RSSetScissorRects(1,&region);
            command_list_->SetGraphicsRoot32BitConstants(1,16,constants.data(),0);counted_draw(DrawPass::Post, 3,1,0,0);
            ++frame_metrics_.draw_calls;++frame_metrics_.triangles;++surfaces_proof.composite_draw_count;
            surfaces_proof.scissor_pixel_area+=static_cast<std::uint64_t>(region.right-region.left)*(region.bottom-region.top);
            surfaces_proof.modes[i]=opaque?NativeGlassMode::OpaqueFallback:NativeGlassMode::Glass;
            surfaces_proof.ages_ms[i]=native_glass_draw_age_ms;
        }
        command_list_->RSSetScissorRects(1,&output_scissor);
        native_glass_drawn_serial_=native_glass_toolbar_.serial;native_glass_ready_=web_glass_ready;
        if(native_glass_multi_) {
            native_glass_drawn_snapshot_serial_=native_glass_snapshot_.serial;native_glass_snapshot_ready_=web_glass_ready;
            if(web_glass_ready){native_glass_safe_snapshot_=native_glass_snapshot_;native_glass_safe_snapshot_valid_=true;}
        } else if(web_glass_ready){native_glass_last_safe_=native_glass_toolbar_;native_glass_last_safe_updated_=native_glass_updated_;native_glass_last_safe_valid_=true;}

    }
    // NATIVE_GLASS_COMPOSITE_END: native/WebView UI remains in its original later pass.
    if(native_glass_timing_enabled_)command_list_->EndQuery(timestamp_query_heap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,timestamp_start+17U);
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
    if (ui_vertex_buffers_[0] && ui_index_buffers_[0] && !pending_ui_.indices.empty()) {
        command_list_->SetGraphicsRootSignature(ui_root_signature_.Get());
        if (ui_texture_heap_) {

            command_list_->SetGraphicsRootDescriptorTable(0U,
                descriptor_table_start(ui_texture_heap_.Get()));
            frame_metrics_.ui_texture_switches = 1U;
        }
        command_list_->SetPipelineState(ui_pipeline_state_.Get());
        const auto vertex_view = ui_vertex_buffers_[0]->vertex_buffer_view(sizeof(ui::UiRenderVertex));
        const auto index_view = ui_index_buffers_[0]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 1, &vertex_view);
        command_list_->IASetIndexBuffer(&index_view);
        counted_draw_indexed(DrawPass::Ui, static_cast<UINT>(pending_ui_.indices.size()), 1, 0, 0, 0);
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
    command_list_->ResolveQueryData(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start, native_glass_timing_enabled_ ? timestamps_per_frame : 14U,
        timestamp_readback_.Get(), static_cast<UINT64>(timestamp_start) * sizeof(std::uint64_t));
    if (!native_glass_timing_enabled_) {
        command_list_->ResolveQueryData(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            timestamp_start + 18U, timestamps_per_frame - 18U, timestamp_readback_.Get(),
            static_cast<UINT64>(timestamp_start + 18U) * sizeof(std::uint64_t));
    }
    const auto command_list_close_started = std::chrono::steady_clock::now();
    throw_if_failed(command_list_->Close(), "Close command list");
    frame_metrics_.command_list_close_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - command_list_close_started).count();
    ID3D12CommandList* lists[] = {command_list_.Get()};
    const auto execute_started = std::chrono::steady_clock::now();
    frame_metrics_.input_to_submit_ms = input_sample_time_ == std::chrono::steady_clock::time_point{} ?
        0.0 : std::chrono::duration<double, std::milli>(execute_started - input_sample_time_).count();
    input_sample_time_ = {};
    // Calibrated direct-queue time before submission. No GPU work or wait.
    UINT64 calibrated_gpu = 0U, calibrated_cpu = 0U;
    submit_gpu_clock_[frame_index_] = SUCCEEDED(command_queue_->GetClockCalibration(
        &calibrated_gpu, &calibrated_cpu)) ? calibrated_gpu : 0U;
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
    if (capture_path) {
        vehicle_order_v1_metrics_.renderer_serial=rendered_frame_serial;
        vehicle_order_v1_metrics_.submitted_fence=submitted_value;
        vehicle_order_v1_metrics_.enabled=vehicle_order_v1_enabled_;
        if (!mv_quiet_logs_) {
        core::log_format(core::LogLevel::Info,
            "VehicleBatchOrder frame={} fence={} enabled={} batches={} changed={} scope=same_template_only pass=compact_color_transparent purpose={} history={} interpolation={}",
            rendered_frame_serial,submitted_value,vehicle_order_v1_enabled_,vehicle_order_v1_batches_seen_,vehicle_order_v1_batches_changed_,
            visual_tuning_.get(VisualTuningId::RenderPurpose),post_constants[15],road_actor_instance_interpolation_);
        for (std::size_t word=0;word<camera_constants.size();++word)
            core::log_format(core::LogLevel::Info,"VehicleBatchOrder camera frame={} fence={} word={} bits={}",
                rendered_frame_serial,submitted_value,word,std::bit_cast<std::uint32_t>(camera_constants[word]));
        for (std::size_t key=0;key<road_actor_instance_templates_.size();++key) {
            if (!road_actor_instance_template_is_vehicle(static_cast<std::uint32_t>(key))) continue;
            const auto& group=road_actor_instance_templates_[key];
            const auto first=group.instance_offsets[frame_index_][0]/sizeof(GpuRoadActorInstance);
            for (std::size_t local=0;local<group.visible_counts[frame_index_][0];++local) {
                const auto& packet=road_actor_instance_scratch_[first+local];
                const auto id=std::uint64_t(packet.stable_id[0])|(std::uint64_t(packet.stable_id[1])<<32U);
                std::array<std::uint32_t,16> raw{};std::memcpy(raw.data(),&packet,sizeof(packet));
                for (std::size_t word=0;word<raw.size();++word)
                    core::log_format(core::LogLevel::Info,
                        "VehicleBatchOrder arena frame={} fence={} template={} id={} local={} word={} bits={}",
                        rendered_frame_serial,submitted_value,key,id,local,word,raw[word]);
            }
        }
        for (const auto& report:vehicle_order_v1_batch_reports_) {
            const auto& result=report.metrics;
            const auto& group=road_actor_instance_templates_[report.template_key];
            core::log_format(core::LogLevel::Info,
                "VehicleBatchOrder batch frame={} fence={} template={} participants={} applied={} reason={} nodes={} issued={} arena_offset={} arena_bytes={} index_count={}",
                rendered_frame_serial,submitted_value,report.template_key,report.participants,result.applied,
                static_cast<std::uint32_t>(result.reason),result.nodes.size(),result.issued_events.size(),
                group.instance_offsets[frame_index_][0],report.participants*sizeof(GpuRoadActorInstance),group.index_count);
            for (const auto& node:result.nodes)
                core::log_format(core::LogLevel::Info,
                    "VehicleBatchOrder node frame={} fence={} template={} id={} local={} fade={} minx={} miny={} minz={} maxx={} maxy={} maxz={}",
                    rendered_frame_serial,submitted_value,node.template_key,node.stable_id,node.local_index,node.fade,
                    node.world_min[0],node.world_min[1],node.world_min[2],node.world_max[0],node.world_max[1],node.world_max[2]);
            for (const auto& cert:result.certificates)
                core::log_format(core::LogLevel::Info,
                    "VehicleBatchOrder certificate frame={} fence={} template={} far={} near={} axis={} gap={} lower={}",
                    rendered_frame_serial,submitted_value,report.template_key,cert.far_id,cert.near_id,
                    cert.axis,cert.world_gap,cert.minimum_depth_gap);
            for (const auto& issue:result.issued_events)
                core::log_format(core::LogLevel::Info,
                    "VehicleBatchOrder issued frame={} fence={} template={} id={} local={} rank={}",
                    rendered_frame_serial,submitted_value,issue.template_key,issue.stable_id,issue.local_index,issue.rank);
        }
        }
    }
    surfaces_proof.source_serial=rendered_frame_serial;surfaces_proof.submitted_fence=submitted_value;surfaces_proof.submitted=true;
    native_glass_surfaces_proof_=surfaces_proof;
    native_glass_frame_proof_={native_glass_draw_mode,rendered_frame_serial,submitted_value,0,
        native_glass_draw_toolbar,extent_.width,extent_.height,native_glass_draw_age_ms,true,false};
    if((native_glass_enabled_ || native_glass_mode_logged_) &&
        (!native_glass_mode_logged_ || native_glass_logged_mode_!=native_glass_draw_mode ||
            native_glass_logged_serial_!=native_glass_draw_toolbar.serial || capture_path)) {
        core::log_format(core::LogLevel::Info,
            "NativeGlass issued frame={} fence={} mode={} serial={} viewport={}x{} rect={},{},{},{} clip={},{},{},{} age_ms={} capture={} completion_observed=false",
            rendered_frame_serial,submitted_value,static_cast<unsigned>(native_glass_draw_mode),native_glass_draw_toolbar.serial,
            extent_.width,extent_.height,native_glass_draw_toolbar.x,native_glass_draw_toolbar.y,native_glass_draw_toolbar.width,native_glass_draw_toolbar.height,
            native_glass_draw_toolbar.clip_left,native_glass_draw_toolbar.clip_top,native_glass_draw_toolbar.clip_right,native_glass_draw_toolbar.clip_bottom,
            native_glass_draw_age_ms,capture_path.has_value());
        native_glass_mode_logged_=true;native_glass_logged_mode_=native_glass_draw_mode;native_glass_logged_serial_=native_glass_draw_toolbar.serial;
    }
    fence_values_[frame_index_] = submitted_value;
    timestamp_pending_[frame_index_] = true;
    native_glass_timestamp_tags_[frame_index_]={};
    if(native_glass_timing_enabled_) {
        auto& timing=native_glass_timestamp_tags_[frame_index_];
        timing.source_serial=rendered_frame_serial;
        timing.submitted_fence=submitted_value;
        timing.toolbar_serial=native_glass_toolbar_.serial;
        timing.requested=native_glass_enabled_;
        timing.issued=draw_native_glass; // saved command decision, not later TTL/readiness.
        timing.capture_requested=capture_path.has_value();
        timing.deterministic_capture=deterministic_capture_;
        timing.width=extent_.width;timing.height=extent_.height;
        timing.quality=visual_quality_;timing.present_interval=present_interval;timing.present_flags=present_flags;
        timing.camera=camera_;timing.camera_constants=camera_constants;
        timing.post_history=post_constants[15];timing.budget=gpu_budget;
        timing.budget_target_ms=visual_tuning_.get(VisualTuningId::GpuTimeBudgetMs);
        timing.draw_calls=static_cast<std::uint64_t>(frame_metrics_.draw_calls);
        timing.triangles=static_cast<std::uint64_t>(frame_metrics_.triangles);
    }
    if(capture_path && wind_hdr_v1_diagnostics_) {
        const auto& m=wind_hdr_v1_metrics_;
        core::log_format(core::LogLevel::Info,
            "WindHDRv1 actual capture frame={} fence={} width={} height={} enabled={} color_issued={} revision={} buffer_revision={} vertices={} indices={} selected={} hdr={} source_min={} source_max={} stream_hash={} hour_upload={} purpose={} shadow_draws={}",
            rendered_frame_serial,submitted_value,extent_.width,extent_.height,m.enabled,m.color_issued,
            m.revision,wind_hdr_v1_buffer_revisions_[frame_index_],m.vertices,m.indices,m.selected_vertices,
            m.hdr_vertices,m.selected_source_min,m.selected_source_max,m.emission_stream_hash,
            light_constants[27]*24.F,visual_tuning_.get(VisualTuningId::RenderPurpose),m.shadow_draws);
        if(m.color_issued && !wind_hdr_v1_actual_color_camera)
            throw std::runtime_error("wind HDR actual color camera snapshot missing");
        const auto& logged_wind_camera=m.color_issued ? *wind_hdr_v1_actual_color_camera : camera_constants;
        for(std::size_t i=0;i<logged_wind_camera.size();++i)
            core::log_format(core::LogLevel::Info,"WindHDRv1 camera_upload frame={} fence={} word={} bits={}",
                rendered_frame_serial,submitted_value,i,std::bit_cast<std::uint32_t>(logged_wind_camera[i]));
        for(std::size_t i=0;i<light_constants.size();++i)
            core::log_format(core::LogLevel::Info,"WindHDRv1 light_upload frame={} fence={} word={} bits={}",
                rendered_frame_serial,submitted_value,i,std::bit_cast<std::uint32_t>(light_constants[i]));
        for(std::size_t i=0;i<post_constants.size();++i)
            core::log_format(core::LogLevel::Info,"WindHDRv1 post_upload frame={} fence={} word={} bits={}",
                rendered_frame_serial,submitted_value,i,std::bit_cast<std::uint32_t>(post_constants[i]));
    }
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
        completed_frame_capture_->native_glass=native_glass_frame_proof();
        completed_frame_capture_->native_glass_surfaces=native_glass_surfaces_frame_proof();
        if(native_glass_enabled_ || completed_frame_capture_->native_glass.mode!=NativeGlassMode::Off) {
            const auto& proof=completed_frame_capture_->native_glass;
            core::log_format(core::LogLevel::Info,
                "NativeGlass capture_completed frame={} fence={} observed={} completed={} mode={} serial={} age_ms={} scope=native_backbuffer_not_WebView",
                proof.source_serial,proof.submitted_fence,proof.observed_completed_fence,proof.completed,
                static_cast<unsigned>(proof.mode),proof.toolbar.serial,proof.age_ms);
        }
        frame_metrics_.frame_capture_completed = true;
        frame_metrics_.frame_capture_succeeded = completed_frame_capture_->success;
        core::log_format(core::LogLevel::Info,"VehicleBatchOrder completion frame={} fence={} observed={} success={} width={} height={}",rendered_frame_serial,submitted_value,fence_->GetCompletedValue(),completed_frame_capture_->success,extent_.width,extent_.height);
        if(wind_hdr_v1_diagnostics_)core::log_format(core::LogLevel::Info,
            "WindHDRv1 actual completion frame={} submitted_fence={} observed_completed_fence={} success={} width={} height={}",
            rendered_frame_serial,submitted_value,fence_->GetCompletedValue(),completed_frame_capture_->success,extent_.width,extent_.height);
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

void Dx12Renderer::ensure_sea_plane() {
    if (sea_plane_index_count_ != 0U && sea_plane_level_ == terrain_water_level_ &&
        sea_plane_fixture_ == terrain_fixture_) return;
    retire_default_buffer(sea_plane_vertices_);
    retire_default_buffer(sea_plane_indices_);
    retire_default_buffer(sea_plane_traffic_);
    sea_plane_index_count_ = 0U;
    // Coastal standing water renders as one sea (see water_traffic_for_type);
    // River Valley standing water is its river.
    // One centimetre below sea level stays under the +0.02 m resident pages.
    constexpr int cells = 32;
    constexpr double half_extent = 131072.0;
    const double cell = half_extent * 2.0 / cells;
    const float level = terrain_water_level_ - .01F;
    std::vector<RoadRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint8_t> traffic;
    vertices.reserve(cells * cells * 4); indices.reserve(cells * cells * 6); traffic.reserve(cells * cells * 4);
    for (int z = 0; z < cells; ++z) for (int x = 0; x < cells; ++x) {
        const double x0 = -half_extent + x * cell, z0 = -half_extent + z * cell;
        const std::uint8_t kind = terrain_fixture_ == terrain::TerrainFixture::RiverValley ? water_traffic_river :
            terrain_fixture_ == terrain::TerrainFixture::Coastal ? water_traffic_ocean : water_traffic_lake;
        const auto base = static_cast<std::uint32_t>(vertices.size());
        for (const auto [dx, dz] : {std::pair{0.0, 0.0}, std::pair{cell, 0.0}, std::pair{cell, cell}, std::pair{0.0, cell}}) {
            RoadRenderVertex vertex{{static_cast<float>(x0 + dx), level, static_cast<float>(z0 + dz)},
                {0.07F, 0.22F, 0.40F, 0.94F}};
            // Fallback optical depth only; the shader prefers the scene bed.
            // Y marks the sea-level surface: beyond resident pages its bed is
            // the coarse landscape, whose smooth slopes would otherwise paint
            // kilometres of false turquoise shallows.
            vertex.road_coordinates[0] = 4.0F;
            vertex.road_coordinates[1] = 1.0F;
            vertices.push_back(vertex);
            traffic.push_back(kind);
        }
        indices.insert(indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    const auto upload = [&](std::unique_ptr<Dx12Buffer>& buffer, std::span<const std::byte> bytes) {
        auto created = create_buffer({align_up(bytes.size(), 256U), true}, bytes);
        buffer.reset(static_cast<Dx12Buffer*>(created.release()));
    };
    upload(sea_plane_vertices_, std::as_bytes(std::span(vertices)));
    upload(sea_plane_indices_, std::as_bytes(std::span(indices)));
    upload(sea_plane_traffic_, std::as_bytes(std::span(traffic)));
    sea_plane_index_count_ = static_cast<std::uint32_t>(indices.size());
    sea_plane_level_ = terrain_water_level_;
    sea_plane_fixture_ = terrain_fixture_;
}

void Dx12Renderer::update_scene_resolution() {
    const auto tuning = effective_visual_tuning();
    const bool photo = presentation_photo_ || photo_effects_[1]>0.F;
    // CPU-driven detail tiers never reduce scene resolution. A single
    // GPU-time controller owns the scale, including when quality tiers change.
    auto scale = photo ? 1.F : tuning.get(VisualTuningId::RenderScale);
    // Deterministic sequences retain the explicitly selected manual scale;
    // only GPU-time feedback is suspended between their fixed camera shots.
    frame_metrics_.dynamic_resolution_active = dynamic_resolution_enabled_ && !photo && !deterministic_capture_ && !adaptive_loading_ &&
        tuning.get(VisualTuningId::DynamicResolutionTargetMs)>0.F;
    if(frame_metrics_.dynamic_resolution_active)scale=std::min(scale,dynamic_resolution_.scale());
    frame_metrics_.render_scale = scale;
    frame_metrics_.render_scale_changes = 0U;
    const rhi::Extent2D desired{std::max(1U,static_cast<unsigned>(std::lround(extent_.width*scale))),
        std::max(1U,static_cast<unsigned>(std::lround(extent_.height*scale)))};
    if(desired.width==scene_extent_.width && desired.height==scene_extent_.height)return;
    // Budget tiers already require sustained overload/recovery. Retire all
    // frame users before replacing shared targets and descriptor heaps.
    wait_idle();
    release_post_process_resources();
    water_depth_copy_.Reset();
    depth_buffer_.Reset();dsv_heap_.Reset();
    scene_extent_=desired;
    create_depth_buffer();create_post_process_resources();
    frame_metrics_.render_scale_changes = 1U;
    vegetation_visibility_dirty_=true;
    core::log_format(core::LogLevel::Info,"3D render resolution: {}x{} output={}x{} scale={}",
        desired.width,desired.height,extent_.width,extent_.height,scale);
}

void Dx12Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (!initialized_ || width == 0 || height == 0) return;
    if (extent_.width == width && extent_.height == height) return;
    wait_idle();
    vegetation_visibility_dirty_=vegetation_shadow_visibility_dirty_=true;
    release_render_targets();
    release_post_process_resources();
    water_depth_copy_.Reset();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    const UINT swapchain_flags = tearing_supported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0U;
    throw_if_device_failed(swapchain_->ResizeBuffers(frame_count, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM, swapchain_flags), "ResizeBuffers");
    extent_ = {width, height};
    scene_extent_ = extent_;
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
    release_glass_sort_cache();
    glass_draw_scratch_.clear();
    glass_indirect_runs_scratch_.clear();
    glass_indirect_args_scratch_.clear();
    if (!initialized_ && !device_) return;
    try { wait_idle(); } catch (...) { core::log(core::LogLevel::Error, "DirectX 12 wait during shutdown failed"); }
    for (auto& upload : glass_indirect_uploads_) upload.reset();
    glass_indirect_signature_.Reset();
    for (auto& frame : road_page_draw_uploads_)
        for (auto& upload : frame) upload.reset();
    road_page_draw_signature_.Reset();
    road_visibility_pipeline_.Reset();
    road_compact_pipeline_.Reset();
    road_visibility_root_.Reset();
    for (auto& upload : road_visibility_bounds_uploads_) upload.reset();
    for (auto& output : road_visibility_outputs_) output.Reset();
    for (auto& scratch : road_visibility_scratch_) scratch.Reset();
    road_visibility_output_sizes_.fill(0U);
    for (auto& upload : terrain_visibility_draw_uploads_) upload.reset();
    for (auto& upload : terrain_visibility_bounds_uploads_) upload.reset();
    for (auto& output : terrain_visibility_outputs_) output.Reset();
    for (auto& scratch : terrain_visibility_scratch_) scratch.Reset();
    terrain_visibility_output_sizes_.fill(0U);
    road_page_draw_scratch_.clear();
    std::fill(std::begin(fence_values_), std::end(fence_values_), 0ULL);
    std::fill(std::begin(timestamp_pending_), std::end(timestamp_pending_), false);
    last_resolved_gpu_end_ = 0U;
    submit_gpu_clock_ = {};
    native_glass_timestamp_tags_={};native_glass_resolved_timing_.reset();
    next_fence_value_ = 1U;
    pending_default_copies_.clear();
    pending_default_staging_.clear();
    pending_default_destinations_.clear();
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
    road_pages_.clear(); street_lamp_grid_dirty_ = true;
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
    initial_building_instance_arena_.reset();
    building_page_stamps_.clear();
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
    wind_hdr_v1_pipeline_state_.Reset();
    for(std::size_t i=0;i<frame_count;++i) {
        wind_hdr_v1_vertices_[i].reset();wind_hdr_v1_indices_[i].reset();
        wind_hdr_v1_traffic_[i].reset();wind_hdr_v1_emission_[i].reset();
        wind_hdr_v1_buffer_revisions_[i]=0;
    }
    authored_building_vertex_buffer_.reset();
    authored_building_tiles_.clear();
    authored_tile_metrics_ = {};
    authored_building_tiles_visible_ = false;
    authored_tile_revision_ = 0;
    ++active_road_pages_revision_;
    ++active_terrain_pages_revision_;
    road_shadow_dependencies_ = {};
    road_shadow_dependencies_scratch_.clear();
    terrain_shadow_dependencies_ = {};
    terrain_shadow_dependencies_scratch_.clear();
    terrain_shadow_coverage_publication_ = 0;
    terrain_shadow_coverage_.clear();
    for (auto& tiles : shadow_tile_snapshots_) tiles.clear();
    shadow_tile_key_offsets_ = {};
    glass_sort_tile_revision_ = UINT64_MAX;
    authored_tile_budget_frame_ = UINT64_MAX;
    authored_tile_frame_bytes_ = 0;
    authored_tile_frame_ms_ = 0;
    building_detail_publication_ = {};
    building_details_.clear();
    building_detail_capacity_rejections_.clear();
    selected_building_details_.clear();
    authored_building_index_buffer_.reset();
    authored_glass_index_buffer_.reset();
    authored_building_traffic_buffer_.reset();
    authored_building_index_count_ = 0U;
    authored_glass_index_count_ = 0U;
        authored_glass_ranges_.clear();
        authored_glass_blocks_.clear();
        authored_glass_block_ranges_.clear();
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
    near_grass_vertex_buffer_.reset();
    near_grass_index_buffer_.reset();
    near_grass_traffic_buffer_.reset();
    near_grass_index_count_ = 0U;
    authored_visibility_ranges_.clear();
    authored_smoke_ranges_.clear();
    authored_spatial_cache_.clear();
    authored_stable_indices_.clear();
    authored_stable_indices_.clear();
    authored_building_used_bytes_ = 0U;
    texture_pool_runtime_.reset();
    authored_texture_requests_.clear();
    train_texture_requests_.clear();
    preview_texture_requests_.clear(); props_texture_requests_.clear();
    preview_texture_request_revision_ = props_texture_request_revision_ = UINT64_MAX;
    texture_pool_generation_ = 0;
    texture_pool_descriptor_generation_ = UINT64_MAX;
    prop_atlas_reference_key_ = UINT64_MAX;
    material_requests_dirty_ = true;
    material_requests_.clear();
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
    rail_texture_requests_.clear();
    rail_glass_indices_.clear();
    initial_rail_upload_timing_logged_ = false;
    pending_rail_train_ = {};
    for (auto& retention : rail_train_empty_retention_) retention = {};
    road_actors_ = {};
    for (auto& actor_template : road_actor_instance_templates_) actor_template = {};
    for (auto& arena : road_actor_instance_arenas_) arena.reset();
    std::vector<GpuRoadActorInstance>().swap(road_actor_instance_scratch_);
    frame_metrics_.compact_actor_geometry_resources = 0U;
    frame_metrics_.compact_actor_geometry_bytes = 0U;
    frame_metrics_.compact_actor_geometry_device_bytes = 0U;
    frame_metrics_.compact_actor_index_source_bytes = 0U;
    frame_metrics_.compact_actor_index_stored_bytes = 0U;
    frame_metrics_.compact_actor_instance_resources = 0U;
    frame_metrics_.compact_actor_instance_capacity_bytes = 0U;
    pending_props_ = {};
    regional_transport_static_ = {};
    regional_transport_vehicles_ = {};
    props_pass_bins_ = {};
    props_colour_ranges_.clear();
    for (auto& buffer : props_vertex_buffers_) buffer.reset();
    for (auto& buffer : props_index_buffers_) buffer.reset();
    for (auto& buffer : props_traffic_buffers_) buffer.reset();
    std::fill(std::begin(props_buffer_revisions_), std::end(props_buffer_revisions_), 0);
    pending_debris_ = {};
    debris_pass_bins_ = {};
    debris_colour_ranges_.clear();
    gpu_budget_controller_.reset();
    disaster_shake_ = {};
    disaster_wave_ = {};
    disaster_explosion_ = {};
    for (auto& buffer : debris_vertex_buffers_) buffer.reset();
    for (auto& buffer : debris_index_buffers_) buffer.reset();
    for (auto& buffer : debris_traffic_buffers_) buffer.reset();
    std::fill(std::begin(debris_buffer_revisions_), std::end(debris_buffer_revisions_), 0);
    pending_ui_ = {};
    ui_rgba_texture_.Reset(); ui_rgba_generation_=0; retained_ui_glass_={};
    index_count_ = 0;
    building_mesh_prototypes_.clear();
    fallback_building_atlas_ = {};
    building_mesh_catalog_hash_ = 0U;
    building_texture_slices_ = 0;
    building_texture_bytes_ = 0;
    road_texture_slices_ = 0;
    road_texture_bytes_ = 0;
    building_pipeline_state_.Reset();
    building_depth_pipeline_state_.Reset();
    for(auto& pipeline:authored_prepass_pipeline_states_)pipeline.Reset();
    for(auto& pipeline:authored_light_pipeline_states_)pipeline.Reset();
    foliage_instance_pipeline_state_.Reset();
    for (auto& batch : landscape_foliage_) batch = {};
    foliage_instance_shadow_pipeline_state_.Reset();
    foliage_billboard_pipeline_state_.Reset();
    for(auto& pipeline:foliage_prepass_pipeline_states_)pipeline.Reset();
    for(auto& pipeline:foliage_after_prepass_pipeline_states_)pipeline.Reset();
    foliage_billboard_shadow_pipeline_state_.Reset();
    foliage_billboard_vertices_.reset();foliage_billboard_indices_.reset();foliage_billboard_traffic_.reset();
    foliage_billboard_index_count_=0U;
    building_shadow_pipeline_state_.Reset();
    ui_pipeline_state_.Reset();
    ssao_pipeline_state_.Reset();
    temporal_pipeline_state_.Reset();
    temporal_perspective_pipeline_state_.Reset();
    bloom_extract_pipeline_state_.Reset();
    bloom_downsample_pipeline_state_.Reset();
    tone_map_pipeline_state_.Reset();
    lake_reflection_pipeline_.Reset();
    tone_map_normal_pipeline_state_.Reset();
    experimental_normal_composite_=false;
    ground_air_lut_pipeline_state_.Reset(); tone_map_ground_air_pipeline_state_.Reset();
    cloud_volume_lut_pipeline_.Reset();tone_map_cloud_pipeline_.Reset();tone_map_normal_cloud_pipeline_.Reset();
    tone_map_ground_air_cloud_pipeline_.Reset();photo_prepare_cloud_pipeline_.Reset();
    experimental_cloud_volume_lut_=true;
    experimental_ground_air_lut_=true;
    photo_prepare_pipeline_state_.Reset();
    photo_bokeh_pipeline_state_.Reset();
    post_process_root_signature_.Reset();
    for (auto& buffer : post_constant_buffers_) buffer.reset();
    for (auto& buffer : light_constant_buffers_) buffer.reset();
    for (auto& buffer : terrain_shadow_coverage_buffers_) buffer.reset();
    terrain_material_field_.reset();
    terrain_material_field_empty_.reset();
    terrain_material_field_hash_=0U;
    water_depth_copy_.Reset();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    shadow_map_.Reset();
    static_shadow_map_.Reset();
    for (auto& key : shadow_cache_keys_) key.clear();
    live_shadow_valid_.fill(false);
    shadow_dsv_heap_.Reset();
    static_shadow_dsv_heap_.Reset();
    pipeline_state_.Reset();
    authored_opaque_pipeline_state_.Reset();
    authored_opaque_culled_pipeline_state_.Reset();
    authored_glass_pipeline_state_.Reset();
    road_pipeline_state_.Reset();
    overview_road_pipeline_state_.Reset();
    road_shadow_pipeline_state_.Reset();
    shadow_depth_copy_pipeline_state_.Reset();
    road_shadow_culled_pipeline_state_.Reset();
    opaque_overlay_pipeline_state_.Reset();
    aerial_building_detail_pipeline_state_.Reset();
    opaque_overlay_shadow_pipeline_state_.Reset();
    road_actor_pipeline_state_.Reset();
    road_actor_transparent_pipeline_state_.Reset();
    road_actor_shadow_pipeline_state_.Reset();
    road_actor_instance_pipeline_state_.Reset();
    road_actor_instance_transparent_pipeline_state_.Reset();
    aerial_vehicle_coverage_pipeline_state_.Reset();
    stock_vehicle_coverage_pipeline_state_.Reset();
    road_actor_instance_shadow_pipeline_state_.Reset();
    preview_pipeline_state_.Reset();
    terrain_normal_pipelines_.clear();
    terrain_material_pipelines_.clear();
    release_terrain_material_cache();
    virtual_atlas_.reset();virtual_material_pipelines_.clear();virtual_material_mip_pipeline_.Reset();
    terrain_pipeline_state_.Reset();
    terrain_shadow_pipeline_state_.Reset();
    terrain_fallback_shadow_pipeline_state_.Reset();
    terrain_overview_pipeline_state_.Reset();
    terrain_fallback_pipeline_state_.Reset();
    terrain_water_pipeline_state_.Reset();
    terrain_detail_pipeline_state_.Reset();
    water_pipeline_state_.Reset();
    water_coverage_pipeline_state_.Reset();
    water_query_pipeline_state_.Reset();water_query_heap_.Reset();water_query_readback_.Reset();
    for(auto& predicate:water_predicate_buffers_)predicate.Reset();
    water_query_pending_.fill(false);
    water_query_last_visible_=false;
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
    for (auto& heap : frame_descriptor_heaps_) heap.Reset();
    frame_descriptor_offsets_.clear();
    frame_static_shadow_descriptor_offsets_.clear();
    frame_static_shadow_source_=false;
    street_lamp_grid_.clear();
    device_.Reset();
    factory_.Reset();
    initialized_ = false;
}

} // namespace metroplex::graphics::dx12
