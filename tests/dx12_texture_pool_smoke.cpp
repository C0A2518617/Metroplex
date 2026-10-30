#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/platform/windows/win32_window.h"
#include "engine/shipping/runtime_paths.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace metroplex::graphics::dx12 {
struct TexturePoolRuntimeTestAccess {
    // Deterministically deliver both async decodes in one staging batch. This
    // synchronization exists only in the test, never on the render path.
    static void finish_preparation(TexturePoolRuntime& runtime) {
        for (auto& pending : runtime.pending_) pending.result.wait();
    }
};
}

namespace {
using namespace metroplex::graphics;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void partial_alignment_batch() {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D12Device> device;
    require(SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))),
        "alignment test device creation failed");
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    require(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))), "alignment test queue failed");
    ComPtr<ID3D12CommandAllocator> allocator;
    require(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))),
        "alignment test allocator failed");
    ComPtr<ID3D12GraphicsCommandList> commands;
    require(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
        IID_PPV_ARGS(&commands))), "alignment test command list failed");
    ComPtr<ID3D12Fence> fence;
    require(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "alignment test fence failed");
    std::uint64_t serial = 0;
    const auto submit = [&] {
        require(SUCCEEDED(commands->Close()), "alignment test close failed");
        ID3D12CommandList* lists[]{commands.Get()};
        queue->ExecuteCommandLists(1, lists);
        require(SUCCEEDED(queue->Signal(fence.Get(), ++serial)), "alignment test signal failed");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (fence->GetCompletedValue() < serial && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(fence->GetCompletedValue() >= serial, "alignment test GPU fence timed out");
        require(SUCCEEDED(allocator->Reset()) && SUCCEEDED(commands->Reset(allocator.Get(), nullptr)),
            "alignment test reset failed");
    };
    const auto root = metroplex::shipping::RuntimePaths::from_process().asset_root;
    metroplex::assets::TextureRegistry registry;
    std::string error;
    require(registry.load_manifest(root / "textures/buildings/textures.manifest", &error), "alignment test manifest failed");
    // Exactly two payloads fit the CPU planner, but driver allocation alignment
    // requires more bytes for two slices. One slice still fits this budget.
    constexpr auto budget = 2 * metroplex::assets::texture_mip_bytes(512, false);
    dx12::TexturePoolRuntime runtime(device.Get(), root, registry, {}, budget);
    const std::array<std::uint32_t, 2> both{2001, 2002};
    runtime.stage(device.Get(), commands.Get(), 0, both);
    dx12::TexturePoolRuntimeTestAccess::finish_preparation(runtime);
    runtime.stage(device.Get(), commands.Get(), 0, both);
    submit();
    require(runtime.metrics().resident == 1 && runtime.metrics().pending == 1,
        "alignment overflow rejected the fitting member of a prepared batch");
    require(runtime.metrics().allocated_bytes <= budget, "aligned batch exceeded its GPU budget");
    runtime.stage(device.Get(), commands.Get(), 1, both);
    submit();
    require(runtime.metrics().resident == 1 && runtime.metrics().upload_bytes == 0,
        "stable budget-blocked demand disturbed the resident material");
    const std::array<std::uint32_t, 1> remaining{2002};
    runtime.stage(device.Get(), commands.Get(), 0, remaining);
    dx12::TexturePoolRuntimeTestAccess::finish_preparation(runtime);
    runtime.stage(device.Get(), commands.Get(), 0, remaining);
    submit();
    require(runtime.metrics().resident == 1 && runtime.metrics().pending == 0 && runtime.metrics().evictions == 1,
        "changed demand could not reuse a slice after alignment prevented growth");
    require(runtime.metrics().allocated_bytes <= budget, "alignment reload exceeded its GPU budget");
}
RoadRenderMesh panel(std::uint32_t id) {
    RoadRenderMesh mesh;
    for (const auto& point : std::array<std::array<float, 3>, 4>{{{-5, 0, -5}, {5, 0, -5}, {5, 0, 5}, {-5, 0, 5}}}) {
        RoadRenderVertex vertex{};
        std::copy(point.begin(), point.end(), vertex.position);
        std::fill(std::begin(vertex.color), std::end(vertex.color), 1.0F);
        vertex.road_coordinates[0] = (point[0] + 5) / 10;
        vertex.road_coordinates[1] = (point[2] + 5) / 10;
        vertex.road_flags = 0x8000b300U;
        vertex.authored_texture_id = id;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 2, 1, 0, 3, 2};
    return mesh;
}
void frame(dx12::Dx12Renderer& renderer) {
    renderer.begin_resource_uploads();
    renderer.render_frame();
    const auto& m = renderer.frame_metrics();
    require(m.wait_idle_calls == 0, "material staging forced global GPU idle");
    require(m.material_pool_bytes <= m.material_pool_budget_bytes, "material pool exceeded live GPU budget");
    require(m.material_pool_bytes + m.material_pool_retired_bytes <= 2 * m.material_pool_budget_bytes,
        "material pool exceeded deferred resource ceiling");
}
std::uint64_t capture(dx12::Dx12Renderer& renderer, const std::filesystem::path& path) {
    renderer.begin_resource_uploads();
    require(renderer.request_frame_capture(path), "material capture rejected");
    renderer.render_frame();
    const auto capture = renderer.take_frame_capture_result();
    require(capture && capture->success, "material capture failed");
    return capture->non_ui_pixel_hash;
}
void loaded(dx12::Dx12Renderer& renderer) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        frame(renderer);
        if (!renderer.frame_metrics().material_pool_pending && renderer.frame_metrics().material_pool_resident == 2) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("asynchronous material loading did not settle");
}
}
int main() {
    try {
        partial_alignment_batch();
        metroplex::platform::windows::Win32Window window;
        require(window.create(L"Metroplex material streaming smoke", 320, 240), "window creation failed");
        dx12::Dx12Renderer renderer;
        renderer.initialize(window.native_handle(), window.width(), window.height());
        renderer.set_vsync(false);
        renderer.set_visual_quality(0);
        renderer.set_time_of_day(12);
        renderer.set_animation_time(0);
        RoadCamera camera;
        camera.pitch = .95; camera.distance = 18; camera.world_height = 18;
        camera.target_height = 0;
        renderer.set_camera(camera, MetroZoomBand::Close);
        const auto output = std::filesystem::current_path();
        renderer.set_preview_mesh(panel(2001));
        loaded(renderer);
        const auto first = capture(renderer, output / "material-2001.bmp");
        require(renderer.frame_metrics().resident_building_textures == 176,
            "large catalog expanded the pinned legacy array");
        require(renderer.frame_metrics().building_texture_bytes < 64ULL * 1024 * 1024,
            "one bad sidecar expanded the whole legacy array to RGBA");
        require(renderer.frame_metrics().material_pool_fallbacks >= 2,
            "legacy and new source did not use independent RGBA fallback");
        const auto evictions = renderer.frame_metrics().material_pool_evictions;
        renderer.set_preview_mesh(panel(2002));
        loaded(renderer);
        const auto second = capture(renderer, output / "material-2002.bmp");
        require(first != second, "stable ID greater than 255 did not select different GPU artwork");
        require(renderer.frame_metrics().material_pool_evictions > evictions, "small budget did not evict previous material");
        renderer.set_preview_mesh(panel(2001));
        loaded(renderer);
        const auto restored = capture(renderer, output / "material-2001-restored.bmp");
        require(restored == first, "evicted material did not reload into the same rendered result");
        const auto fallbacks = renderer.frame_metrics().material_pool_fallbacks;
        renderer.set_preview_mesh(panel(2003));
        loaded(renderer);
        const auto compressed = capture(renderer, output / "material-2003-bc7-1024.bmp");
        require(compressed != first && compressed != second, "1024 emissive BC7 pool did not reach the framebuffer");
        require(renderer.frame_metrics().material_pool_fallbacks == fallbacks,
            "valid 1024 BC7 source unexpectedly entered RGBA fallback");
        std::cout << "2500 sparse IDs registered; GPU IDs 2001/2002/2003, local fallback, eviction, reload and 1024 BC7 passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
