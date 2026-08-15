#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/static_instances.h"

#include "engine/assets/material_runtime.h"
#include "engine/core/assertions.h"
#include "engine/core/log.h"
#include "engine/shipping/runtime_paths.h"

#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

namespace {

struct BuildingVertex {
    float position[3]{};
    float uv[2]{};
    std::uint32_t surface = 0;
};

enum class BuildingSurface : std::uint32_t { Wall, Roof, Window, Entrance, Attachment };

struct ProceduralBuildingMesh {
    std::vector<BuildingVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::array<std::uint32_t, 3> lod_index_counts{};
};

void append_quad(ProceduralBuildingMesh& mesh, const std::array<std::array<float, 3>, 4>& positions, BuildingSurface surface) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    constexpr std::array<std::array<float, 2>, 4> uv{{{{0.0F, 1.0F}}, {{1.0F, 1.0F}}, {{1.0F, 0.0F}}, {{0.0F, 0.0F}}}};
    for (std::size_t index = 0; index < 4U; ++index) mesh.vertices.push_back({{positions[index][0], positions[index][1], positions[index][2]}, {uv[index][0], uv[index][1]}, static_cast<std::uint32_t>(surface)});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

void append_box(ProceduralBuildingMesh& mesh, float x0, float y0, float z0, float x1, float y1, float z1, BuildingSurface surface) {
    append_quad(mesh, {{{{x0,y0,z0}},{{x1,y0,z0}},{{x1,y1,z0}},{{x0,y1,z0}}}}, surface);
    append_quad(mesh, {{{{x1,y0,z1}},{{x0,y0,z1}},{{x0,y1,z1}},{{x1,y1,z1}}}}, surface);
    append_quad(mesh, {{{{x0,y0,z1}},{{x0,y0,z0}},{{x0,y1,z0}},{{x0,y1,z1}}}}, surface);
    append_quad(mesh, {{{{x1,y0,z0}},{{x1,y0,z1}},{{x1,y1,z1}},{{x1,y1,z0}}}}, surface);
    append_quad(mesh, {{{{x0,y1,z0}},{{x1,y1,z0}},{{x1,y1,z1}},{{x0,y1,z1}}}}, surface);
    append_quad(mesh, {{{{x0,y0,z1}},{{x1,y0,z1}},{{x1,y0,z0}},{{x0,y0,z0}}}}, surface);
}

ProceduralBuildingMesh make_procedural_building_mesh() {
    ProceduralBuildingMesh mesh; mesh.vertices.reserve(192U); mesh.indices.reserve(288U);
    append_box(mesh, -0.5F, 0.0F, -0.5F, 0.5F, 0.94F, 0.5F, BuildingSurface::Wall);
    mesh.lod_index_counts[2] = static_cast<std::uint32_t>(mesh.indices.size());
    append_box(mesh, -0.54F, 0.94F, -0.54F, 0.54F, 1.02F, 0.54F, BuildingSurface::Roof);
    mesh.lod_index_counts[1] = static_cast<std::uint32_t>(mesh.indices.size());
    append_box(mesh, -0.39F, 0.35F, -0.506F, -0.08F, 0.69F, -0.495F, BuildingSurface::Window);
    append_box(mesh, 0.08F, 0.35F, -0.506F, 0.39F, 0.69F, -0.495F, BuildingSurface::Window);
    append_box(mesh, -0.506F, 0.35F, -0.37F, -0.495F, 0.69F, -0.06F, BuildingSurface::Window);
    append_box(mesh, 0.495F, 0.35F, 0.06F, 0.506F, 0.69F, 0.37F, BuildingSurface::Window);
    append_box(mesh, -0.12F, 0.0F, -0.512F, 0.12F, 0.31F, -0.493F, BuildingSurface::Entrance);
    append_box(mesh, -0.13F, 1.02F, -0.13F, 0.13F, 1.13F, 0.13F, BuildingSurface::Attachment);
    mesh.lod_index_counts[0] = static_cast<std::uint32_t>(mesh.indices.size()); return mesh;
}

std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return ((value + alignment - 1U) / alignment) * alignment;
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

void Dx12Buffer::update(std::span<const std::byte> data) {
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
    create_graphics_pipeline();
    create_terrain_pipeline();
    create_building_pipeline();
    create_ui_pipeline();
    create_building_mesh();
    create_building_textures();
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
    timestamp_heap.Count = frame_count * 2U;
    throw_if_failed(device_->CreateQueryHeap(&timestamp_heap, IID_PPV_ARGS(&timestamp_query_heap_)), "CreateQueryHeap(timestamp)");
    D3D12_HEAP_PROPERTIES readback_heap{};
    readback_heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC readback_desc{};
    readback_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    readback_desc.Width = sizeof(std::uint64_t) * frame_count * 2U;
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
    heap_description.NumDescriptors = 1;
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
    resource_description.Format = DXGI_FORMAT_D32_FLOAT;
    resource_description.SampleDesc.Count = 1;
    resource_description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resource_description.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear_value{};
    clear_value.Format = DXGI_FORMAT_D32_FLOAT;
    clear_value.DepthStencil.Depth = 1.0F;
    clear_value.DepthStencil.Stencil = 0;
    throw_if_failed(device_->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &resource_description,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear_value, IID_PPV_ARGS(&depth_buffer_)), "CreateCommittedResource(depth)");
    D3D12_DEPTH_STENCIL_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_D32_FLOAT;
    view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    view.Flags = D3D12_DSV_FLAG_NONE;
    device_->CreateDepthStencilView(depth_buffer_.Get(), &view, dsv_heap_->GetCPUDescriptorHandleForHeapStart());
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

    D3D12_ROOT_PARAMETER camera_parameter{};
    camera_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    camera_parameter.Constants.ShaderRegister = 0;
    camera_parameter.Constants.RegisterSpace = 0;
    camera_parameter.Constants.Num32BitValues = 20;
    camera_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE texture_range{}; texture_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; texture_range.NumDescriptors = 1; texture_range.BaseShaderRegister = 0; texture_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[4]{}; parameters[0] = camera_parameter;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; parameters[1].DescriptorTable.NumDescriptorRanges = 1; parameters[1].DescriptorTable.pDescriptorRanges = &texture_range; parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[2].Constants.ShaderRegister = 1; parameters[2].Constants.Num32BitValues = 1; parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; parameters[3].Constants.ShaderRegister = 2; parameters[3].Constants.Num32BitValues = 10; parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC sampler{}; sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS; sampler.MaxAnisotropy = 1; sampler.MinLOD = 0.0F; sampler.MaxLOD = D3D12_FLOAT32_MAX; sampler.ShaderRegister = 0; sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root_description{};
    root_description.NumParameters = static_cast<UINT>(std::size(parameters));
    root_description.pParameters = parameters;
    root_description.NumStaticSamplers = 1; root_description.pStaticSamplers = &sampler;
    root_description.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> serialized_root;
    ComPtr<ID3DBlob> root_errors;
    throw_if_failed(D3D12SerializeRootSignature(&root_description, D3D_ROOT_SIGNATURE_VERSION_1, &serialized_root, &root_errors), "D3D12SerializeRootSignature");
    throw_if_failed(device_->CreateRootSignature(0, serialized_root->GetBufferPointer(), serialized_root->GetBufferSize(), IID_PPV_ARGS(&root_signature_)), "CreateRootSignature");

    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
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
    pipeline_description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipeline_description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pipeline_description.SampleDesc.Count = 1;
    throw_if_failed(device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&pipeline_state_)), "CreateGraphicsPipelineState");
    core::log(core::LogLevel::Info, "DirectX 12 indexed road pipeline initialized");
}

void Dx12Renderer::create_terrain_pipeline() {
    const auto shader_directory = executable_directory() / "shaders";
    const auto vertex_shader = read_binary_file(shader_directory / "terrain_vs.cso");
    const auto pixel_shader = read_binary_file(shader_directory / "terrain_ps.cso");
    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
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
    pipeline_description.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline_description.DepthStencilState.DepthEnable = TRUE;
    pipeline_description.DepthStencilState.StencilEnable = FALSE;
    pipeline_description.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pipeline_description.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pipeline_description.SampleMask = UINT_MAX;
    pipeline_description.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline_description.NumRenderTargets = 1;
    pipeline_description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipeline_description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pipeline_description.SampleDesc.Count = 1;
    throw_if_failed(device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&terrain_pipeline_state_)),
        "CreateGraphicsPipelineState(terrain)");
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
    description.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    description.SampleDesc.Count = 1;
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
    constexpr D3D12_INPUT_ELEMENT_DESC input_elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC description{};
    description.InputLayout = {input_elements, static_cast<UINT>(std::size(input_elements))};
    description.pRootSignature = root_signature_.Get();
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
    description.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    description.SampleDesc.Count = 1;
    throw_if_failed(device_->CreateGraphicsPipelineState(&description, IID_PPV_ARGS(&ui_pipeline_state_)),
        "CreateGraphicsPipelineState(UI)");
    core::log(core::LogLevel::Info, "DirectX 12 alpha-blended screen-space UI pipeline initialized");
}

void Dx12Renderer::create_building_mesh() {
    const auto mesh = make_procedural_building_mesh();
    const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.vertices.data()),
        mesh.vertices.size() * sizeof(BuildingVertex));
    const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(mesh.indices.data()),
        mesh.indices.size() * sizeof(std::uint32_t));
    auto vertices = create_buffer({vertex_bytes.size_bytes(), true}, vertex_bytes);
    auto indices = create_buffer({index_bytes.size_bytes(), true}, index_bytes);
    building_vertex_buffer_.reset(static_cast<Dx12Buffer*>(vertices.release()));
    building_index_buffer_.reset(static_cast<Dx12Buffer*>(indices.release()));
    building_index_counts_ = mesh.lod_index_counts;
}

void Dx12Renderer::create_building_textures() {
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "CoCreateInstance(WIC)");
    constexpr std::uint32_t width = 256U, height = 256U, bytes_per_pixel = 4U;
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
        if (FAILED(frame->GetSize(&source_width, &source_height)) || source_width != width || source_height != height) return false;
        ComPtr<IWICFormatConverter> converter; if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
        pixels.resize(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        return SUCCEEDED(converter->CopyPixels(nullptr, width * bytes_per_pixel, static_cast<UINT>(pixels.size()), reinterpret_cast<BYTE*>(pixels.data())));
    };
    std::vector<std::vector<std::byte>> images; assets::TextureRegistry registry; std::string error;
    const auto manifest = shipping::RuntimePaths::from_process().asset_root / "textures/buildings/textures.manifest";
    if (registry.load_manifest(manifest, &error)) {
        for (const auto& texture : registry.definitions()) {
            if (texture.id == assets::fallback_texture_id) continue; std::vector<std::byte> pixels;
            if (!decode(texture.source_path, pixels)) { pixels = fallback(); core::log(core::LogLevel::Warning, "building texture decode failed; using generated fallback"); }
            images.push_back(std::move(pixels));
        }
    }
    if (images.empty()) { images.push_back(fallback()); core::log(core::LogLevel::Warning, "building texture manifest unavailable; using generated fallback"); }
    building_texture_slices_ = static_cast<std::uint32_t>(images.size()); building_texture_bytes_ = images.size() * static_cast<std::size_t>(width) * height * bytes_per_pixel;

    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{}; texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; texture_desc.Width = width; texture_desc.Height = height; texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size()); texture_desc.MipLevels = 1; texture_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; texture_desc.SampleDesc.Count = 1; texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&building_texture_array_)), "CreateCommittedResource(building texture array)");
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(images.size()); std::vector<UINT> row_counts(images.size()); std::vector<UINT64> row_sizes(images.size()); UINT64 upload_size = 0;
    device_->GetCopyableFootprints(&texture_desc, 0, static_cast<UINT>(images.size()), 0, layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{}; upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD; D3D12_RESOURCE_DESC upload_desc{}; upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; upload_desc.Width = upload_size; upload_desc.Height = 1; upload_desc.DepthOrArraySize = 1; upload_desc.MipLevels = 1; upload_desc.SampleDesc.Count = 1; upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload; throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)), "CreateCommittedResource(building texture upload)");
    std::byte* mapped = nullptr; D3D12_RANGE no_read{0, 0}; throw_if_failed(upload->Map(0, &no_read, reinterpret_cast<void**>(&mapped)), "Map(building texture upload)");
    for (std::size_t slice = 0; slice < images.size(); ++slice) for (std::uint32_t row = 0; row < height; ++row) std::memcpy(mapped + layouts[slice].Offset + static_cast<std::size_t>(row) * layouts[slice].Footprint.RowPitch, images[slice].data() + static_cast<std::size_t>(row) * width * bytes_per_pixel, static_cast<std::size_t>(width) * bytes_per_pixel);
    upload->Unmap(0, nullptr);
    throw_if_failed(command_allocators_[0]->Reset(), "Reset texture command allocator"); throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr), "Reset texture command list");
    for (std::size_t slice = 0; slice < images.size(); ++slice) { D3D12_TEXTURE_COPY_LOCATION destination{}; destination.pResource = building_texture_array_.Get(); destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; destination.SubresourceIndex = static_cast<UINT>(slice); D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload.Get(); source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = layouts[slice]; command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr); }
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource = building_texture_array_.Get(); barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; command_list_->ResourceBarrier(1, &barrier);
    throw_if_failed(command_list_->Close(), "Close texture command list"); ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1, lists); wait_idle();
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{}; heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap_desc.NumDescriptors = 1; heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&building_texture_heap_)), "CreateDescriptorHeap(building textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2DArray.MipLevels = 1; srv.Texture2DArray.ArraySize = building_texture_slices_; device_->CreateShaderResourceView(building_texture_array_.Get(), &srv, building_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    factory.Reset(); if (uninitialize_com) CoUninitialize(); core::log(core::LogLevel::Info, "manifest building textures uploaded to a shared DX12 texture array");
}

void Dx12Renderer::set_road_mesh(const RoadRenderMesh& mesh) {
    if (!initialized_) throw std::logic_error("road mesh upload requires an initialized renderer");
    wait_idle();
    default_resident_.clear();
    pending_default_copies_.clear();
    pending_default_staging_.clear();
    for (auto& staging : in_flight_default_staging_) staging.clear();
    vertex_buffer_.reset();
    index_buffer_.reset();
    traffic_buffer_.reset();
    road_pages_.clear();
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
    bool needs_idle = false;
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.insert(page->id);
        const auto found = road_pages_.find(page->id);
        if (found == road_pages_.end() || found->second.geometry_revision != page->geometry_revision ||
            found->second.traffic_revision != page->traffic_revision) changed = true;
        if (found != road_pages_.end() && (found->second.geometry_revision != page->geometry_revision ||
            found->second.traffic_revision != page->traffic_revision)) needs_idle = true;
    }
    for (const auto& [id, page] : road_pages_) { (void)page; if (!incoming.contains(id)) { changed = true; needs_idle = true; } }
    if (!changed) return;
    if (needs_idle) wait_idle();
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
        if (gpu.geometry_revision != page->geometry_revision) {
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.vertices || gpu.vertices->cpu_visible() || gpu.vertices->size_bytes() < vertex_bytes.size_bytes()) {
                replace_default_buffer(gpu.vertices, vertex_capacity);
            }
            if (!gpu.indices || gpu.indices->cpu_visible() || gpu.indices->size_bytes() < index_bytes.size_bytes()) {
                replace_default_buffer(gpu.indices, index_capacity);
            }
            const auto traffic_capacity = align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U), 4096U);
            if (!gpu.traffic || gpu.traffic->size_bytes() < traffic_bytes.size_bytes()) {
                auto buffer = create_buffer({traffic_capacity, true});
                gpu.traffic.reset(static_cast<Dx12Buffer*>(buffer.release()));
            }
            queue_default_upload(*gpu.vertices, vertex_bytes);
            queue_default_upload(*gpu.indices, index_bytes);
            gpu.traffic->update(traffic_bytes);
            frame_metrics_.last_upload_bytes += vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
            ++frame_metrics_.rebuild_count;
            gpu.geometry_revision = page->geometry_revision;
            gpu.traffic_revision = page->traffic_revision;
        } else if (gpu.traffic_revision != page->traffic_revision) {
            gpu.traffic->update(traffic_bytes);
            frame_metrics_.last_upload_bytes += traffic_bytes.size_bytes();
            gpu.traffic_revision = page->traffic_revision;
        }
        gpu.bounds = page->bounds;
        gpu.index_count = static_cast<std::uint32_t>(page->mesh.indices.size());
        gpu.used_bytes = vertex_bytes.size_bytes() + index_bytes.size_bytes() + traffic_bytes.size_bytes();
    }
    for (auto iterator = road_pages_.begin(); iterator != road_pages_.end();) {
        if (!active.contains(iterator->first)) {
            if (iterator->second.vertices) default_resident_.erase(iterator->second.vertices->native_resource());
            if (iterator->second.indices) default_resident_.erase(iterator->second.indices->native_resource());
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

void Dx12Renderer::update_terrain_pages(std::span<const TerrainRenderPage* const> pages) {
    if (!initialized_) throw std::logic_error("terrain page upload requires an initialized renderer");
    const auto started = std::chrono::steady_clock::now();
    resource_category_ = ResourceCategory::Terrain;
    bool changed = terrain_pages_.size() != pages.size();
    bool needs_idle = false;
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.insert(page->id);
        const auto found = terrain_pages_.find(page->id);
        if (found == terrain_pages_.end() || found->second.source_version != page->source_version) changed = true;
        if (found != terrain_pages_.end() && found->second.source_version != page->source_version) needs_idle = true;
    }
    // Removing a page does not require an immediate GPU idle. Its buffers are
    // retired behind the last submitted fence below, so camera streaming does
    // not stall the whole queue every time the residency ring moves.
    for (const auto& [id, page] : terrain_pages_) { (void)page; if (!incoming.contains(id)) changed = true; }
    if (!changed) { resource_category_ = ResourceCategory::Other; frame_metrics_.terrain_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); return; }
    if (needs_idle) wait_idle();
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> active;
    active.reserve(pages.size());
    for (const auto* page : pages) {
        active.insert(page->id);
        auto& gpu = terrain_pages_[page->id];
        if (gpu.source_version != page->source_version) {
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
        }
        gpu.bounds = page->bounds;
    }
    for (auto iterator = terrain_pages_.begin(); iterator != terrain_pages_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.visual_values);
            iterator = terrain_pages_.erase(iterator);
        } else ++iterator;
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
    resource_category_ = ResourceCategory::Other;
    frame_metrics_.terrain_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
}

void Dx12Renderer::update_water_pages(std::span<const WaterRenderPage* const> pages) {
    if (!initialized_) throw std::logic_error("water page upload requires an initialized renderer");
    const auto started = std::chrono::steady_clock::now();
    resource_category_ = ResourceCategory::Water;
    bool changed = water_pages_.size() != pages.size();
    bool needs_idle = false;
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> incoming;
    incoming.reserve(pages.size());
    for (const auto* page : pages) {
        incoming.insert(page->id);
        const auto found = water_pages_.find(page->id);
        if (found == water_pages_.end() || found->second.source_version != page->source_version ||
            found->second.index_count != static_cast<std::uint32_t>(page->mesh.indices.size())) changed = true;
        if (found != water_pages_.end() && found->second.source_version != page->source_version) needs_idle = true;
    }
    // Water page removals use the same fence-backed retirement as Terrain.
    for (const auto& [id, page] : water_pages_) { (void)page; if (!incoming.contains(id)) changed = true; }
    if (!changed) { resource_category_ = ResourceCategory::Other; frame_metrics_.water_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); return; }
    if (needs_idle) wait_idle();
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> active;
    active.reserve(pages.size());
    for (const auto* page : pages) {
        active.insert(page->id);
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
            const auto vertex_capacity = align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes() + vertex_bytes.size_bytes() / 4U), 4096U);
            const auto index_capacity = align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes() + index_bytes.size_bytes() / 4U), 4096U);
            const auto traffic_capacity = align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes() + traffic_bytes.size_bytes() / 4U), 4096U);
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
    for (auto iterator = water_pages_.begin(); iterator != water_pages_.end();) {
        if (!active.contains(iterator->first)) {
            retire_default_buffer(iterator->second.vertices);
            retire_default_buffer(iterator->second.indices);
            retire_default_buffer(iterator->second.traffic);
            iterator = water_pages_.erase(iterator);
        } else ++iterator;
    }
    resource_category_ = ResourceCategory::Other;
    frame_metrics_.water_install_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
}

void Dx12Renderer::update_building_pages(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets) {
    if (!initialized_) throw std::logic_error("building page upload requires an initialized renderer");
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
            if (gpu.instances) default_resident_.erase(gpu.instances->native_resource());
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
            if (iterator->second.instances) default_resident_.erase(iterator->second.instances->native_resource());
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

void Dx12Renderer::set_player_ui_mesh(const ui::PlayerUiMesh& mesh) {
    if (!initialized_) throw std::logic_error("UI mesh upload requires an initialized renderer");
    pending_ui_ = mesh;
    ++ui_revision_;
}

void Dx12Renderer::update_metro_overview(const MetroOverviewMesh& overview) {
    if (!initialized_) throw std::logic_error("metro overview upload requires an initialized renderer");
    if (metro_overview_.content_hash == overview.content_hash && metro_overview_.terrain_vertices &&
        metro_overview_.terrain_index_count == static_cast<std::uint32_t>(overview.terrain.indices.size())) return;
    wait_idle();
    auto clear_slot = [this](std::unique_ptr<Dx12Buffer>& slot) {
        if (slot) {
            default_resident_.erase(slot->native_resource());
            slot.reset();
        }
    };
    if (overview.terrain.vertices.empty() || overview.terrain.indices.empty()) {
        clear_slot(metro_overview_.terrain_vertices);
        clear_slot(metro_overview_.terrain_indices);
        clear_slot(metro_overview_.terrain_visual);
        clear_slot(metro_overview_.overlay_vertices);
        clear_slot(metro_overview_.overlay_indices);
        clear_slot(metro_overview_.overlay_traffic);
        metro_overview_ = {};
        metro_overview_.content_hash = overview.content_hash;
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
    if (!metro_overview_.terrain_vertices || metro_overview_.terrain_vertices->size_bytes() < terrain_vertex_bytes.size_bytes()) {
        replace_default_buffer(metro_overview_.terrain_vertices, terrain_vertex_capacity);
    }
    if (!metro_overview_.terrain_indices || metro_overview_.terrain_indices->size_bytes() < terrain_index_bytes.size_bytes()) {
        replace_default_buffer(metro_overview_.terrain_indices, terrain_index_capacity);
    }
    if (!metro_overview_.terrain_visual || metro_overview_.terrain_visual->size_bytes() < terrain_visual_bytes.size_bytes()) {
        replace_default_buffer(metro_overview_.terrain_visual, terrain_visual_capacity);
    }
    queue_default_upload(*metro_overview_.terrain_vertices, terrain_vertex_bytes);
    queue_default_upload(*metro_overview_.terrain_indices, terrain_index_bytes);
    queue_default_upload(*metro_overview_.terrain_visual, terrain_visual_bytes);
    metro_overview_.terrain_index_count = static_cast<std::uint32_t>(overview.terrain.indices.size());
    metro_overview_.used_bytes = terrain_vertex_bytes.size_bytes() + terrain_index_bytes.size_bytes() + terrain_visual_bytes.size_bytes();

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
        if (!metro_overview_.overlay_vertices || metro_overview_.overlay_vertices->size_bytes() < overlay_vertex_bytes.size_bytes()) {
            replace_default_buffer(metro_overview_.overlay_vertices, overlay_vertex_capacity);
        }
        if (!metro_overview_.overlay_indices || metro_overview_.overlay_indices->size_bytes() < overlay_index_bytes.size_bytes()) {
            replace_default_buffer(metro_overview_.overlay_indices, overlay_index_capacity);
        }
        if (!metro_overview_.overlay_traffic || metro_overview_.overlay_traffic->size_bytes() < overlay_traffic_bytes.size_bytes()) {
            replace_default_buffer(metro_overview_.overlay_traffic, overlay_traffic_capacity);
        }
        queue_default_upload(*metro_overview_.overlay_vertices, overlay_vertex_bytes);
        queue_default_upload(*metro_overview_.overlay_indices, overlay_index_bytes);
        queue_default_upload(*metro_overview_.overlay_traffic, overlay_traffic_bytes);
        metro_overview_.overlay_index_count = static_cast<std::uint32_t>(overview.overlay.indices.size());
        metro_overview_.used_bytes += overlay_vertex_bytes.size_bytes() + overlay_index_bytes.size_bytes() + overlay_traffic_bytes.size_bytes();
    } else {
        clear_slot(metro_overview_.overlay_vertices);
        clear_slot(metro_overview_.overlay_indices);
        clear_slot(metro_overview_.overlay_traffic);
        metro_overview_.overlay_index_count = 0U;
    }
    metro_overview_.bounds = overview.bounds;
    metro_overview_.content_hash = overview.content_hash;
    frame_metrics_.last_upload_bytes += metro_overview_.used_bytes;
    ++frame_metrics_.rebuild_count;
}

void Dx12Renderer::release_render_targets() noexcept {
    for (auto& target : render_targets_) target.Reset();
}

void Dx12Renderer::retire_default_buffer(std::unique_ptr<Dx12Buffer>& buffer) {
    if (!buffer) return;
    default_resident_.erase(buffer->native_resource());
    const auto last_submitted = next_fence_value_ == 0U ? 0U : next_fence_value_ - 1U;
    retired_default_buffers_.push_back({last_submitted, std::move(buffer)});
}

void Dx12Renderer::collect_retired_default_buffers() {
    const auto completed = fence_ ? fence_->GetCompletedValue() : UINT64_MAX;
    retired_default_buffers_.erase(std::remove_if(retired_default_buffers_.begin(), retired_default_buffers_.end(),
        [completed](const RetiredDefaultBuffer& retired) {
            return retired.fence_value == 0U || retired.fence_value <= completed;
        }), retired_default_buffers_.end());
}

void Dx12Renderer::wait_for_frame(std::uint32_t frame) {
    const auto value = fence_values_[frame];
    if (value == 0 || fence_->GetCompletedValue() >= value) return;
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion");
    WaitForSingleObject(fence_event_, INFINITE);
}

void Dx12Renderer::replace_default_buffer(std::unique_ptr<Dx12Buffer>& slot, std::size_t capacity) {
    if (slot) default_resident_.erase(slot->native_resource());
    auto buffer = create_buffer({capacity, false});
    slot.reset(static_cast<Dx12Buffer*>(buffer.release()));
}

void Dx12Renderer::queue_default_upload(Dx12Buffer& dest, std::span<const std::byte> data) {
    if (data.empty()) return;
    resource_category_ = ResourceCategory::Staging;
    auto staging = create_buffer({align_up(std::max<std::size_t>(256U, data.size_bytes()), 256U), true}, data);
    resource_category_ = ResourceCategory::Other;
    pending_default_copies_.push_back({dest.native_resource(), static_cast<Dx12Buffer*>(staging.get())->native_resource(),
        static_cast<UINT64>(data.size_bytes())});
    pending_default_staging_.emplace_back(static_cast<Dx12Buffer*>(staging.release()));
}

void Dx12Renderer::flush_default_uploads() {
    if (pending_default_copies_.empty()) return;
    for (const auto& copy : pending_default_copies_) {
        if (default_resident_.contains(copy.destination)) {
            D3D12_RESOURCE_BARRIER to_copy{};
            to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            to_copy.Transition.pResource = copy.destination;
            to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_GENERIC_READ;
            to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
            to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            command_list_->ResourceBarrier(1, &to_copy);
        }
        command_list_->CopyBufferRegion(copy.destination, 0, copy.source, 0, copy.bytes);
        D3D12_RESOURCE_BARRIER to_read{};
        to_read.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_read.Transition.pResource = copy.destination;
        to_read.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        to_read.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
        to_read.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &to_read);
        default_resident_.insert(copy.destination);
    }
    pending_default_copies_.clear();
    in_flight_default_staging_[frame_index_] = std::move(pending_default_staging_);
}

void Dx12Renderer::read_gpu_timestamp(std::uint32_t frame) {
    if (!timestamp_pending_[frame] || timestamp_frequency_ == 0U) return;
    const std::size_t offset = static_cast<std::size_t>(frame) * 2U * sizeof(std::uint64_t);
    const D3D12_RANGE range{offset, offset + 2U * sizeof(std::uint64_t)};
    void* mapped = nullptr;
    throw_if_failed(timestamp_readback_->Map(0, &range, &mapped), "Map(timestamp readback)");
    const auto* values = reinterpret_cast<const std::uint64_t*>(static_cast<const std::byte*>(mapped) + offset);
    frame_metrics_.gpu_frame_ms = values[1] >= values[0] ?
        static_cast<double>(values[1] - values[0]) * 1000.0 / static_cast<double>(timestamp_frequency_) : 0.0;
    const D3D12_RANGE written{0, 0};
    timestamp_readback_->Unmap(0, &written);
    timestamp_pending_[frame] = false;
}

void Dx12Renderer::render_frame() {
    if (!initialized_ || extent_.width == 0 || extent_.height == 0) return;
    const auto cpu_start = std::chrono::steady_clock::now();
    const auto wait_started = std::chrono::steady_clock::now();
    wait_for_frame(frame_index_);
    frame_metrics_.wait_for_frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_started).count();
    collect_retired_default_buffers();
    in_flight_default_staging_[frame_index_].clear();
    read_gpu_timestamp(frame_index_);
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
            const std::vector<std::uint8_t> traffic_values(pending_preview_.vertices.size(), 255U);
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
        auto& vertices = rail_vertex_buffers_[frame_index_];
        auto& indices = rail_index_buffers_[frame_index_];
        auto& traffic = rail_traffic_buffers_[frame_index_];
        if (pending_rail_.vertices.empty() || pending_rail_.indices.empty()) {
            vertices.reset(); indices.reset(); traffic.reset();
        } else {
            const auto vertex_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.vertices.data()), pending_rail_.vertices.size() * sizeof(RoadRenderVertex));
            const auto index_bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(pending_rail_.indices.data()), pending_rail_.indices.size() * sizeof(std::uint32_t));
            const std::vector<std::uint8_t> traffic_values(pending_rail_.vertices.size(), 255U);
            const auto traffic_bytes = std::as_bytes(std::span<const std::uint8_t>(traffic_values));
            if (!vertices || vertices->size_bytes() < vertex_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, vertex_bytes.size_bytes()), 4096U), true}); vertices.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            if (!indices || indices->size_bytes() < index_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, index_bytes.size_bytes()), 4096U), true}); indices.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            if (!traffic || traffic->size_bytes() < traffic_bytes.size_bytes()) { auto buffer = create_buffer({align_up(std::max<std::size_t>(4096U, traffic_bytes.size_bytes()), 4096U), true}); traffic.reset(static_cast<Dx12Buffer*>(buffer.release())); }
            vertices->update(vertex_bytes); indices->update(index_bytes); traffic->update(traffic_bytes);
        }
        rail_buffer_revisions_[frame_index_] = rail_revision_;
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
    const UINT timestamp_start = frame_index_ * 2U;
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start);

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
    const auto dsv = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
    command_list_->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    command_list_->ClearRenderTargetView(rtv, clear_color, 0, nullptr);
    command_list_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0F, 0, 0, nullptr);
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(extent_.width), static_cast<float>(extent_.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent_.width), static_cast<LONG>(extent_.height)};
    command_list_->RSSetViewports(1, &viewport);
    command_list_->RSSetScissorRects(1, &scissor);
    command_list_->SetGraphicsRootSignature(root_signature_.Get());
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    auto camera_constants = camera_root_constants(camera_, static_cast<double>(aspect));
    camera_constants[19] = terrain_water_level_;
    command_list_->SetGraphicsRoot32BitConstants(0, 20, camera_constants.data(), 0);
    const auto zoom_band = metro_zoom_band(camera_.world_height, static_cast<double>(aspect));
    const bool draw_overview = metro_draw_overview(zoom_band);
    const bool draw_detailed_terrain = metro_draw_detailed_terrain(zoom_band);
    const bool draw_local_roads = metro_draw_local_roads(zoom_band);
    const bool draw_buildings = metro_draw_buildings(zoom_band);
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
    const auto bind_terrain_constants = [&](bool overview_mesh) {
        TerrainRootConstants constants{};
        constants.debug_mode = static_cast<std::uint32_t>(terrain_debug_mode_);
        constants.fixture = static_cast<std::uint32_t>(terrain_fixture_);
        constants.seed_lo = static_cast<std::uint32_t>(terrain_seed_);
        constants.seed_hi = static_cast<std::uint32_t>(terrain_seed_ >> 32U);
        constants.overview_mesh = overview_mesh ? 1U : 0U;
        command_list_->SetGraphicsRoot32BitConstants(3, 10, &constants, 0);
    };
    bind_terrain_constants(false);
    if (building_texture_heap_) {
        ID3D12DescriptorHeap* descriptor_heaps[]{building_texture_heap_.Get()}; command_list_->SetDescriptorHeaps(1, descriptor_heaps);
        command_list_->SetGraphicsRootDescriptorTable(1, building_texture_heap_->GetGPUDescriptorHandleForHeapStart()); command_list_->SetGraphicsRoot32BitConstant(2, building_texture_slices_, 0);
    }
    command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    frame_metrics_.draw_calls = 0U;
    frame_metrics_.triangles = 0U;
    frame_metrics_.instances = 0U;
    frame_metrics_.visible_pages = 0U;
    frame_metrics_.visible_terrain_pages = 0U;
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
    for (const auto& [key, batch] : instance_batches_) {
        (void)key;
        frame_metrics_.building_instance_bytes += batch.used_bytes;
        frame_metrics_.resident_instances += batch.instance_count;
    }
    const double half_height = camera_.world_height * 0.5 * draw_distance_scale_;
    const double half_width = half_height * static_cast<double>(aspect);
    const double sin_yaw = std::sin(camera_.yaw);
    const double cos_yaw = std::cos(camera_.yaw);
    const double cos_pitch = std::cos(camera_.pitch);
    // Terrain pages only carry horizontal bounds. Include the full procedural
    // height range in the vertical projection so ridges and edited elevations
    // cannot be rejected as sky by the ground-page frustum test.
    constexpr double terrain_height_extent = 16384.0;
    // Test page bounds in camera right/up space instead of using the enclosing
    // circle.  The circle was safe but submitted a large amount of terrain and
    // water outside the screen, especially during zoomed-out movement.
    const auto ground_bounds_visible = [&](const RoadRenderBounds& bounds) {
        const double center_x = (bounds.minimum_x + bounds.maximum_x) * 0.5 - camera_.center_x;
        const double center_z = (bounds.minimum_y + bounds.maximum_y) * 0.5 - camera_.center_y;
        const double radius_x = (bounds.maximum_x - bounds.minimum_x) * 0.5;
        const double radius_z = (bounds.maximum_y - bounds.minimum_y) * 0.5;
        const double right_center = center_x * cos_yaw - center_z * sin_yaw;
        const double up_center = (center_x * sin_yaw + center_z * cos_yaw) * cos_pitch;
        const double right_radius = radius_x * std::abs(cos_yaw) + radius_z * std::abs(sin_yaw);
        const double up_radius = (radius_x * std::abs(sin_yaw) + radius_z * std::abs(cos_yaw)) * std::abs(cos_pitch) +
            terrain_height_extent * std::abs(std::sin(camera_.pitch)) + 8.0;
        return std::abs(right_center) <= half_width + right_radius &&
            std::abs(up_center) <= half_height + up_radius;
    };
    if (draw_overview && metro_overview_.terrain_vertices && metro_overview_.terrain_indices &&
        metro_overview_.terrain_visual && metro_overview_.terrain_index_count > 0U) {
        bind_terrain_constants(true);
        command_list_->SetPipelineState(terrain_pipeline_state_.Get());
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            metro_overview_.terrain_vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)),
            metro_overview_.terrain_visual->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = metro_overview_.terrain_indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(metro_overview_.terrain_index_count, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += metro_overview_.terrain_index_count / 3U;
    }
    if (draw_detailed_terrain) {
        bind_terrain_constants(false);
        command_list_->SetPipelineState(terrain_pipeline_state_.Get());
        for (const auto& [id, page] : terrain_pages_) {
        (void)id;
        if (!page.vertices || !page.indices || !page.visual_values || page.index_count == 0U) continue;
        if (!ground_bounds_visible(page.bounds)) continue;
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            page.vertices->vertex_buffer_view(sizeof(TerrainRenderVertex)), page.visual_values->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = page.indices->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views); command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(page.index_count, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls; ++frame_metrics_.visible_terrain_pages;
        frame_metrics_.triangles += page.index_count / 3U;
        }
    }
    bind_terrain_constants(false);
    command_list_->SetPipelineState(pipeline_state_.Get());
    if (draw_detailed_terrain && !water_pages_.empty()) {
        for (const auto& [id, page] : water_pages_) {
            (void)id;
            if (page.index_count == 0U || !page.vertices || !page.indices || !page.traffic) continue;
            if (!ground_bounds_visible(page.bounds)) continue;
            const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
                page.vertices->vertex_buffer_view(sizeof(RoadRenderVertex)), page.traffic->vertex_buffer_view(sizeof(std::uint8_t))};
            const auto index_view = page.indices->index_buffer_view();
            command_list_->IASetVertexBuffers(0, 2, vertex_views);
            command_list_->IASetIndexBuffer(&index_view);
            command_list_->DrawIndexedInstanced(page.index_count, 1, 0, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.visible_water_pages;
            frame_metrics_.triangles += page.index_count / 3U;
        }
    } else if (draw_detailed_terrain && water_vertex_buffers_[frame_index_] && water_index_buffers_[frame_index_] && water_traffic_buffers_[frame_index_] && !pending_water_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            water_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            water_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = water_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_water_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += static_cast<std::size_t>(pending_water_.indices.size()) / 3U;
    }
    if (draw_overview && metro_overview_.overlay_vertices && metro_overview_.overlay_indices &&
        metro_overview_.overlay_traffic && metro_overview_.overlay_index_count > 0U) {
        bind_terrain_constants(false);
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
    bind_terrain_constants(false);
    if (draw_local_roads && rail_vertex_buffers_[frame_index_] && rail_index_buffers_[frame_index_] && rail_traffic_buffers_[frame_index_] && !pending_rail_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {rail_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)), rail_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = rail_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views); command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_rail_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += static_cast<std::size_t>(pending_rail_.indices.size()) / 3U;
    }
    if (draw_local_roads && !road_pages_.empty()) {
        for (const auto& [id, page] : road_pages_) {
            (void)id;
            if (!ground_bounds_visible(page.bounds)) continue;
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
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {
            vertex_buffer_->vertex_buffer_view(sizeof(RoadRenderVertex)), traffic_buffer_->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = index_buffer_->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(index_count_, 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += index_count_ / 3U;
    }
    if (preview_vertex_buffers_[frame_index_] && preview_index_buffers_[frame_index_] &&
        preview_traffic_buffers_[frame_index_] && !pending_preview_.indices.empty()) {
        const D3D12_VERTEX_BUFFER_VIEW vertex_views[] = {preview_vertex_buffers_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
            preview_traffic_buffers_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t))};
        const auto index_view = preview_index_buffers_[frame_index_]->index_buffer_view();
        command_list_->IASetVertexBuffers(0, 2, vertex_views);
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(static_cast<UINT>(pending_preview_.indices.size()), 1, 0, 0, 0);
        ++frame_metrics_.draw_calls;
        frame_metrics_.triangles += static_cast<std::size_t>(pending_preview_.indices.size()) / 3U;
    }
    if (draw_buildings && !instance_batches_.empty() && building_vertex_buffer_ && building_index_buffer_ && building_index_counts_[0] > 0U) {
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
            if (building_index_counts_[lod] == 0U) continue;
            const auto instance_view = batch.instances->vertex_buffer_view(sizeof(BuildingGpuInstance));
            command_list_->IASetVertexBuffers(1, 1, &instance_view);
            command_list_->DrawIndexedInstanced(building_index_counts_[lod], batch.instance_count, 0, 0, 0);
            ++frame_metrics_.draw_calls;
            ++frame_metrics_.instance_draws;
            ++frame_metrics_.visible_building_pages;
            frame_metrics_.visible_buildings += batch.instance_count;
            frame_metrics_.instances += batch.instance_count;
            frame_metrics_.triangles += static_cast<std::size_t>(building_index_counts_[lod] / 3U) * batch.instance_count;
            frame_metrics_.building_lod_counts[lod] += batch.instance_count;
            if (lod == 0U) frame_metrics_.visible_attachments += batch.instance_count;
        }
    } else if (!draw_buildings) {
        for (const auto& [key, batch] : instance_batches_) {
            (void)key;
            frame_metrics_.culled_buildings += batch.instance_count;
        }
    }
    if (ui_vertex_buffers_[frame_index_] && ui_index_buffers_[frame_index_] && !pending_ui_.indices.empty()) {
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
    D3D12_RESOURCE_BARRIER barrier_to_present{};
    barrier_to_present.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier_to_present.Transition.pResource = render_targets_[frame_index_].Get();
    barrier_to_present.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier_to_present.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    barrier_to_present.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &barrier_to_present);
    command_list_->EndQuery(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start + 1U);
    command_list_->ResolveQueryData(timestamp_query_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestamp_start, 2U,
        timestamp_readback_.Get(), static_cast<UINT64>(timestamp_start) * sizeof(std::uint64_t));
    throw_if_failed(command_list_->Close(), "Close command list");
    ID3D12CommandList* lists[] = {command_list_.Get()};
    command_queue_->ExecuteCommandLists(1, lists);
    const UINT present_interval = vsync_ ? 1U : 0U;
    const UINT present_flags = (!vsync_ && tearing_supported_) ? DXGI_PRESENT_ALLOW_TEARING : 0U;
    throw_if_failed(swapchain_->Present(present_interval, present_flags), "Present");
    const auto submitted_value = next_fence_value_++;
    throw_if_failed(command_queue_->Signal(fence_.Get(), submitted_value), "Signal fence");
    fence_values_[frame_index_] = submitted_value;
    timestamp_pending_[frame_index_] = true;
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    frame_metrics_.cpu_submission_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cpu_start).count();
}

void Dx12Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (!initialized_ || width == 0 || height == 0) return;
    if (extent_.width == width && extent_.height == height) return;
    wait_idle();
    release_render_targets();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    const UINT swapchain_flags = tearing_supported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0U;
    throw_if_failed(swapchain_->ResizeBuffers(frame_count, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, swapchain_flags), "ResizeBuffers");
    extent_ = {width, height};
    frame_index_ = swapchain_->GetCurrentBackBufferIndex();
    create_render_targets();
    create_depth_buffer();
}

void Dx12Renderer::wait_idle() {
    if (!command_queue_ || !fence_) return;
    ++frame_metrics_.wait_idle_calls;
    const auto value = next_fence_value_++;
    throw_if_failed(command_queue_->Signal(fence_.Get(), value), "Signal idle fence");
    throw_if_failed(fence_->SetEventOnCompletion(value, fence_event_), "SetEventOnCompletion idle fence");
    WaitForSingleObject(fence_event_, INFINITE);
}

void Dx12Renderer::shutdown() noexcept {
    if (!initialized_ && !device_) return;
    try { wait_idle(); } catch (...) { core::log(core::LogLevel::Error, "DirectX 12 wait during shutdown failed"); }
    pending_default_copies_.clear();
    pending_default_staging_.clear();
    for (auto& staging : in_flight_default_staging_) staging.clear();
    retired_default_buffers_.clear();
    default_resident_.clear();
    release_render_targets();
    vertex_buffer_.reset();
    index_buffer_.reset();
    traffic_buffer_.reset();
    road_pages_.clear();
    terrain_pages_.clear();
    water_pages_.clear();
    metro_overview_ = {};
    instance_batches_.clear();
    building_vertex_buffer_.reset();
    building_index_buffer_.reset();
    building_texture_array_.Reset();
    building_texture_heap_.Reset();
    for (auto& buffer : preview_vertex_buffers_) buffer.reset();
    for (auto& buffer : preview_index_buffers_) buffer.reset();
    for (auto& buffer : preview_traffic_buffers_) buffer.reset();
    for (auto& buffer : water_vertex_buffers_) buffer.reset();
    for (auto& buffer : water_index_buffers_) buffer.reset();
    for (auto& buffer : water_traffic_buffers_) buffer.reset();
    for (auto& buffer : rail_vertex_buffers_) buffer.reset();
    for (auto& buffer : rail_index_buffers_) buffer.reset();
    for (auto& buffer : rail_traffic_buffers_) buffer.reset();
    for (auto& buffer : ui_vertex_buffers_) buffer.reset();
    for (auto& buffer : ui_index_buffers_) buffer.reset();
    pending_preview_ = {};
    pending_water_ = {};
    pending_rail_ = {};
    pending_ui_ = {};
    index_count_ = 0;
    building_index_counts_ = {};
    building_texture_slices_ = 0;
    building_texture_bytes_ = 0;
    building_pipeline_state_.Reset();
    ui_pipeline_state_.Reset();
    depth_buffer_.Reset();
    dsv_heap_.Reset();
    pipeline_state_.Reset();
    terrain_pipeline_state_.Reset();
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
