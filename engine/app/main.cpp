#include "engine/core/log.h"
#include "engine/core/profiling.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/road_render.h"
#include "engine/platform/windows/win32_window.h"
#include "engine/transport/congestion_assignment.h"
#include "engine/transport/road_tool.h"

#include <Windows.h>

#include <exception>
#include <format>
#include <chrono>
#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <thread>
#include <optional>

namespace {
void append_mesh(metroplex::graphics::RoadRenderMesh& target, const metroplex::graphics::RoadRenderMesh& source) {
    const auto base = static_cast<std::uint32_t>(target.vertices.size());
    target.vertices.insert(target.vertices.end(), source.vertices.begin(), source.vertices.end());
    for (const auto index : source.indices) target.indices.push_back(base + index);
}

metroplex::graphics::RoadRenderMesh preview_mesh(const metroplex::transport::RoadPlacementRequest& request) {
    using namespace metroplex::transport;
    if (request.points.size() < 2U) return {};
    RoadNetworkSource preview;
    preview.add_node({1, request.points.front(), {}});
    preview.add_node({2, request.points.back(), {}});
    RoadSourceSegment segment{1, 1, 2, request.profile, request.directionality, request.capacity,
        request.free_flow_cost, {}, request.grade, request.curve};
    preview.add_segment(segment);
    auto mesh = metroplex::graphics::build_road_segment_mesh(preview, *preview.find_segment(1));
    for (auto& vertex : mesh.vertices) { vertex.color[0] = 0.15f; vertex.color[1] = 0.85f; vertex.color[2] = 1.0f; }
    return mesh;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR command_line, int) {
    using namespace metroplex;
    core::initialize_logging();
    try {
        const bool smoke_test = command_line != nullptr && std::wstring_view(command_line).find(L"--smoke-test") != std::wstring_view::npos;
        platform::windows::Win32Window window;
        graphics::dx12::Dx12Renderer renderer;
        if (!window.create(L"Metroplex", 1280, 720, [&renderer](std::uint32_t width, std::uint32_t height) {
                renderer.resize(width, height);
            })) {
            core::log(core::LogLevel::Fatal, "Metroplex window creation failed");
            core::shutdown_logging();
            return 1;
        }
        renderer.initialize(window.native_handle(), window.width(), window.height());
        window.show();
        core::log_format(core::LogLevel::Info, "Metroplex started with {} backend", renderer.backend_name());

        transport::RoadNetworkSource road_source = transport::RoadNetworkSource::make_irregular_fixture();
        transport::RoadNetwork routing = transport::RoadNetwork::compile(road_source);
        graphics::RoadRenderCache road_cache;
        road_cache.mark_all_dirty(road_source);
        transport::RoadPlacementTool road_tool;
        graphics::RoadCamera camera{5.5, 4.0, 16.0};
        std::optional<transport::RoadSegmentId> selected;
        bool upload_required = true;
        const auto rebuild_traffic = [&] {
            routing = transport::RoadNetwork::compile(road_source);
            if (routing.nodes().size() >= 2U) {
                transport::ChunkAccessMapping mapping{{0U, static_cast<transport::RoadNodeId>(routing.nodes().size() - 1U)}, 1U};
                const transport::PassengerODFlow demand{0U, 1U, 420.0, 0.0};
                transport::AggregateCongestionAssignment assignment({.max_iterations = 4U});
                assignment.assign(routing, mapping, std::span<const transport::PassengerODFlow>(&demand, 1U), {});
                core::log_format(core::LogLevel::Info, "Road routing rebuilt: {} nodes, {} edges, max V/C {:.3f}",
                    routing.nodes().size(), routing.edges().size(), assignment.metrics().max_volume_capacity);
            }
            road_cache.mark_all_dirty(road_source);
            upload_required = true;
        };
        rebuild_traffic();
        core::log(core::LogLevel::Info, "Road tool: click-click place; 1/2/3 profile; O one-way; G grade; C curve; F select; Delete remove; WASD pan; Q/E zoom");

        std::uint32_t rendered_frames = 0;
        while (window.pump_messages()) {
            METROPLEX_ZONE_SCOPED("frame");
            {
                METROPLEX_ZONE_SCOPED("simulation");
                METROPLEX_ZONE_SCOPED("world update");
                const auto cursor = camera.screen_to_world(window.mouse_x(), window.mouse_y(), window.width(), window.height());
                road_tool.move(cursor);
                if (window.consume_key('1')) { road_tool.set_profile(transport::RoadProfile::Local); upload_required = true; }
                if (window.consume_key('2')) { road_tool.set_profile(transport::RoadProfile::Arterial); upload_required = true; }
                if (window.consume_key('3')) { road_tool.set_profile(transport::RoadProfile::HighCapacity); upload_required = true; }
                if (window.consume_key('O')) road_tool.toggle_one_way();
                if (window.consume_key('G')) road_tool.toggle_grade();
                if (window.consume_key('C')) road_tool.toggle_mode();
                const double pan = camera.world_height * 0.08;
                if (window.consume_key('A')) { camera.center_x -= pan; upload_required = true; }
                if (window.consume_key('D')) { camera.center_x += pan; upload_required = true; }
                if (window.consume_key('W')) { camera.center_y += pan; upload_required = true; }
                if (window.consume_key('S')) { camera.center_y -= pan; upload_required = true; }
                if (window.consume_key('F')) {
                    selected = graphics::pick_road_segment(road_source, cursor, camera.world_height * 0.015);
                    if (selected) {
                        const auto* segment = road_source.find_segment(*selected);
                        const auto stats = routing.segment_statistics(*selected);
                        const auto* from = segment ? road_source.find_node(segment->from_node) : nullptr;
                        const auto* to = segment ? road_source.find_node(segment->to_node) : nullptr;
                        double length = 0.0;
                        double passenger = 0.0;
                        double freight = 0.0;
                        if (segment && from && to) length = transport::polyline_length(transport::segment_centerline(*segment, from->position, to->position));
                        for (const auto& edge : routing.edges()) if (edge.source_segment_id == *selected) {
                            passenger += edge.passenger_flow;
                            freight += edge.freight_flow;
                        }
                        core::log_format(core::LogLevel::Info,
                            "Selected road {} profile={} direction={} length={:.2f} capacity={:.1f} passenger={:.1f} freight={:.1f} V/C={:.3f}",
                            *selected, static_cast<int>(segment->profile), static_cast<int>(segment->directionality), length,
                            segment->capacity, passenger, freight, stats.combined_vc);
                    }
                }
                if (window.consume_key('Q')) { camera.world_height *= 1.2; upload_required = true; }
                if (window.consume_key('E')) { camera.world_height = std::max(2.0, camera.world_height / 1.2); upload_required = true; }
                if (window.consume_key(VK_DELETE) && selected) {
                    const auto edit = transport::remove_segment_edit(road_source, *selected);
                    if (edit.success) { for (const auto id : edit.removed_segments) road_cache.mark_removed(id); selected.reset(); rebuild_traffic(); }
                }
                if (window.consume_left_click()) {
                    const auto result = road_tool.commit(road_source, cursor);
                    if (result.network_dirty) {
                        for (const auto id : result.edit.created_segments) road_cache.mark_created(id);
                        for (const auto id : result.edit.removed_segments) road_cache.mark_removed(id);
                        for (const auto id : result.edit.replaced_segments) road_cache.mark_modified(id);
                        rebuild_traffic();
                    }
                    upload_required = true;
                }
            }
            {
                METROPLEX_ZONE_SCOPED("rendering");
                if (upload_required || road_tool.placing()) {
                    road_cache.rebuild(road_source, &routing);
                    auto world_mesh = road_cache.mesh();
                    if (road_tool.placing()) append_mesh(world_mesh, preview_mesh(road_tool.preview_request()));
                    renderer.set_road_mesh(graphics::road_mesh_to_clip(world_mesh, camera, window.width(), window.height()));
                    upload_required = false;
                }
                renderer.render_frame();
            }
            if (smoke_test && ++rendered_frames >= 3U) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        renderer.shutdown();
        core::shutdown_logging();
        return 0;
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Fatal, "Metroplex terminated with error: {}", error.what());
        core::shutdown_logging();
        return 1;
    }
}
