#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>

namespace metroplex::graphics {
struct RoadRenderMesh;

// Scalar provenance only: no duplicate geometry or borrowed world pointers.
struct ActorGeometryContext {
    std::string_view stage = "unknown";
    std::uint64_t source_stamp = 0, terrain_seed = 0, tick = 0, frame = 0;
    std::uint64_t geometry_revision = 0, actor_id = 0;
    std::uint32_t generator_version = 0, template_key = ~0U;
    std::uint64_t maximum_vehicles = 0, maximum_pedestrians = 0, baked_byte_budget = 0;
    double visual_time = 0;
    std::array<double, 4> bounds{};
    std::array<double, 3> camera{};
    bool compact_instances = false, cache_centerlines = false, tick_known = false;
};

struct ActorGeometryMonitorStats {
    std::uint64_t checked_vertices = 0, full_checks = 0, anomalies = 0;
};

// Set once after logging initialization. No filesystem work on healthy scans.
// At most eight reports per configuration/session; retain the newest 32 files.
void configure_actor_geometry_reporting(const std::filesystem::path& directory,
    std::string_view build_identity);

class ActorGeometryMonitor {
public:
    ActorGeometryMonitor();
    ~ActorGeometryMonitor();
    ActorGeometryMonitor(const ActorGeometryMonitor&) = delete;
    ActorGeometryMonitor& operator=(const ActorGeometryMonitor&) = delete;

    // Generation/publication boundaries; shared templates are scanned once
    // per ownership identity. Callers own/serialize access to their monitor.
    void check_generated(const RoadRenderMesh&, const ActorGeometryContext&) noexcept;
    void check_shared(const std::shared_ptr<const RoadRenderMesh>&,
        const ActorGeometryContext&) noexcept;

    // Hard vertex budget, rotating without copying or hashing whole buffers.
    std::size_t sample_mesh(const RoadRenderMesh&, std::uint64_t revision,
        const ActorGeometryContext&, std::size_t budget) noexcept;
    std::size_t sample_shared(const std::shared_ptr<const RoadRenderMesh>&,
        const ActorGeometryContext&, std::size_t budget) noexcept;
    [[nodiscard]] ActorGeometryMonitorStats stats() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace metroplex::graphics
