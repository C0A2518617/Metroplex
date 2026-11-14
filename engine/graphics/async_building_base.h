#pragma once
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
// Quantized camera demand for immutable base pages. A disabled view retains
// the full compact shell (used by captures and callers without a live view).
struct BuildingBaseView {
    bool enabled = false;
    RoadCamera camera{};
    std::uint32_t viewport_height = 0;
};
[[nodiscard]] BuildingBaseView building_base_view(const RoadCamera&, std::uint32_t viewport_height) noexcept;
[[nodiscard]] std::uint64_t building_base_view_revision(const BuildingBaseView&) noexcept;

enum class BuildingBaseLod : std::uint8_t { Compact, Far, District };
struct BuildingBaseTile {
    BuildingDetailTile tile;
    std::uint64_t revision = 0;
    // World/material content before representation LOD or worker identity.
    // Optional detail residency depends on this, never on a camera LOD swap.
    std::uint64_t content_revision = 0;
    BuildingBaseLod lod = BuildingBaseLod::Compact;
    RoadRenderMesh mesh;
    GrowableBuildingMeshMetrics metrics;
    MeshVisibilityRange bounds;
    std::vector<std::uint8_t> surface_tags;
    std::vector<MeshVisibilityRange> smoke_ranges;
    // CPU cache only. The GPU receives the original bytes, one decoded tile
    // at a time. This storage is never serialized into a city save.
    std::vector<std::byte> compressed_geometry;
    std::size_t packed_vertices = 0, packed_indices = 0, packed_structural = 0;
    std::size_t source_geometry_capacity_bytes = 0;
    std::uint64_t geometry_checksum = 0;
    double compression_probe_ms=0, compression_encode_ms=0, compression_hash_ms=0;
    double compression_total_ms=0, compression_cpu_ms=0, prepare_ms=0, prepare_cpu_ms=0;
    [[nodiscard]] std::size_t vertex_count() const noexcept {
        return compressed_geometry.empty() ? mesh.vertices.size() : packed_vertices;
    }
    [[nodiscard]] std::size_t index_count() const noexcept {
        return compressed_geometry.empty() ? mesh.indices.size() : packed_indices;
    }
    [[nodiscard]] std::size_t cpu_geometry_bytes() const noexcept {
        return compressed_geometry.capacity() + mesh.vertices.capacity()*sizeof(RoadRenderVertex) +
            mesh.indices.capacity()*sizeof(std::uint32_t) + mesh.structural_values.capacity();
    }
    // Failure retains the complete original mesh. Successful compression is
    // used only when it saves storage; decompression validates all bytes.
    bool compress_geometry();
    // Unpublished tile only. Release source vectors before handing the raw
    // block to the bounded compressor; failure reconstructs every byte.
    [[nodiscard]] std::vector<std::byte> detach_compression_input();
    bool compress_detached_geometry(std::vector<std::byte> raw);
    [[nodiscard]] RoadRenderMesh decoded_geometry() const;
};
struct BuildingBaseScene {
    std::uint64_t epoch = 0, revision = 0, static_revision = 0;
    GrowableBuildingMeshMetrics metrics;
    std::vector<std::shared_ptr<const BuildingBaseTile>> tiles;
    // Relative to the last scene returned by poll(), including tile moves.
    std::vector<BuildingDetailTile> removed_tiles;
    std::size_t rebuilt_tiles = 0, reused_tiles = 0, package_tiles = 0;
    double build_ms = 0;
    double geometry_ms=0, tags_ms=0, compression_ms=0;
    double geometry_cpu_ms=0, compression_cpu_ms=0, worker_cpu_ms=0, compression_wait_ms=0;
    std::uint64_t content_hash=0;
    std::uint64_t package_fingerprint=0;
    double compression_probe_ms=0, compression_encode_ms=0, compression_hash_ms=0;
};
struct BuildingBaseResult {
    std::shared_ptr<const BuildingBaseScene> scene;
    std::string error;
};
// One active job and one latest pending model snapshot. No geometry copies on
// the owner thread. poll() never waits; a scene publishes only when complete.
// Increment scene_epoch on load/reset/catalog or asset-root replacement.
class AsyncBuildingBase {
public:
    explicit AsyncBuildingBase(bool overlap_compression=true);
    ~AsyncBuildingBase();
    void request(const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
        const std::filesystem::path&, const terrain::TerrainHeightfield&,
        std::uint64_t tick, std::uint64_t scene_epoch,
        GrowableMeshLayer layer = GrowableMeshLayer::CompactBase,
        GrowableDetailFocus body_focus = {}, BuildingBaseView view = {});
    // Share an immutable owner snapshot with the lot/overview pipeline.
    void request_shared(std::shared_ptr<const building::ParcelBuildingSystem>,
        const assets::GrowableBuildingCatalog&, const std::filesystem::path&,
        const terrain::TerrainHeightfield&, std::uint64_t tick, std::uint64_t scene_epoch,
        GrowableMeshLayer layer = GrowableMeshLayer::CompactBase,
        GrowableDetailFocus body_focus = {},
        std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot = {},
        BuildingBaseView view = {}, bool report_progress = false,
        std::filesystem::path package_path = {}, bool write_package = false,
        std::filesystem::path cache_package_path = {});
    // Bounded immutable staging hints for the current request. A hint is never
    // a publication: callers must still commit only a complete valid scene.
    [[nodiscard]] std::shared_ptr<const BuildingBaseTile> poll_progress();
    void invalidate();
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::optional<BuildingBaseResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
