#pragma once

#include "engine/world/chunk_coords.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::transport {

using RoadSegmentId = std::uint64_t;
using RoadSourceNodeId = std::uint64_t;

enum class SyntheticNetworkProfile : std::uint8_t {
    ExtremeOverload,
    LowCapacity,
    Balanced,
    HighCapacity,
    Hierarchical,
};

enum class RoadDirectionality : std::uint8_t {
    TwoWay,
    OneWay,
};

enum class RoadGrade : std::uint8_t {
    AtGrade,
    GradeSeparated,
};

enum class RoadProfile : std::uint8_t {
    Local,
    Arterial,
    HighCapacity,
    Collector,
    Highway = HighCapacity,
};

enum class RoadElevationMode : std::uint8_t {
    FollowTerrain,
    Fixed,
};

enum class RoadStructuralType : std::uint8_t {
    Surface,
    Bridge,
    Tunnel,
};

struct RoadProfileDefinition {
    double free_flow_cost = 1.0;
    double capacity = 128.0;
};

[[nodiscard]] RoadProfileDefinition road_profile_definition(RoadProfile profile) noexcept;

struct RoadWorldPosition {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const RoadWorldPosition&) const = default;
};

struct RoadGeometryPoint {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const RoadGeometryPoint&) const = default;
};

struct RoadCubicBezier {
    RoadGeometryPoint p0{};
    RoadGeometryPoint p1{};
    RoadGeometryPoint p2{};
    RoadGeometryPoint p3{};
    bool operator==(const RoadCubicBezier&) const = default;
};

struct RoadSpatialBucket {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const RoadSpatialBucket&, const RoadSpatialBucket&) = default;
};

struct RoadSpatialBucketHash {
    std::size_t operator()(const RoadSpatialBucket& bucket) const noexcept;
};

struct RoadSourceNode {
    RoadSourceNodeId id = 0;
    RoadWorldPosition position{};
    std::vector<RoadSegmentId> connected_segments;
};

struct RoadSourceSegment {
    RoadSegmentId id = 0;
    RoadSourceNodeId from_node = 0;
    RoadSourceNodeId to_node = 0;
    RoadProfile profile = RoadProfile::Local;
    RoadDirectionality directionality = RoadDirectionality::TwoWay;
    double capacity = 128.0;
    double free_flow_cost = 1.0;
    std::vector<RoadGeometryPoint> geometry;
    RoadGrade grade = RoadGrade::AtGrade;
    std::optional<RoadCubicBezier> curve;
    RoadElevationMode elevation_mode = RoadElevationMode::FollowTerrain;
    double fixed_elevation = 0.0;
    bool linear_vertical_profile = false;
    double fixed_elevation_end = 0.0;
};

struct RoadNetworkSourcePersistentState {
    std::vector<RoadSourceNode> nodes;
    std::vector<RoadSourceSegment> segments;
    double spatial_bucket_size = 64.0;
    std::uint32_t grid_width = 0;
    std::uint32_t grid_height = 0;
    std::uint64_t topology_version = 1;
    std::uint64_t cost_capacity_version = 1;
    RoadSourceNodeId next_node_id = 1;
    RoadSegmentId next_segment_id = 1;
};

struct RoadSpatialIndexUpdateMetrics {
    std::size_t buckets_touched = 0;
    std::size_t entries_inserted = 0;
    std::size_t entries_removed = 0;
    double update_ms = 0.0;
};

struct RoadSourceTransactionMetrics {
    std::size_t journal_entries = 0;
    std::size_t rollback_metadata_bytes = 0;
    std::size_t copied_source_bytes = 0;
    double journal_creation_ms = 0.0;
};

class RoadSourceEditTransaction;

class RoadNetworkSource {
public:
    RoadNetworkSource() = default;
    RoadNetworkSource(const RoadNetworkSource& other);
    RoadNetworkSource& operator=(const RoadNetworkSource& other);
    RoadNetworkSource(RoadNetworkSource&& other);
    RoadNetworkSource& operator=(RoadNetworkSource&& other);

    static RoadNetworkSource make_grid(
        std::uint32_t width,
        std::uint32_t height,
        std::uint64_t seed,
        SyntheticNetworkProfile profile,
        double capacity_scale);
    static RoadNetworkSource make_irregular_fixture();
    static RoadNetworkSource make_bridge_fixture();
    static RoadNetworkSource make_benchmark(std::uint64_t segment_count, std::uint64_t seed = 0);

    bool add_node(RoadSourceNode node);
    bool remove_node(RoadSourceNodeId node_id);
    bool add_segment(RoadSourceSegment segment);
    bool remove_segment(RoadSegmentId segment_id);
    bool update_segment_profile(RoadSegmentId segment_id, RoadProfile profile);
    bool update_segment_capacity(RoadSegmentId segment_id, double capacity);
    bool update_segment_free_flow_cost(RoadSegmentId segment_id, double free_flow_cost);
    bool update_segment_directionality(RoadSegmentId segment_id, RoadDirectionality directionality);

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] bool validate_spatial_index(std::string* error = nullptr) const;
    [[nodiscard]] std::uint64_t state_hash() const;
    // Process-local cache identity, not serialized or included in deterministic hashes.
    // Changes on mutation, assignment, restore and rollback, even when saved versions repeat.
    [[nodiscard]] std::uint64_t change_stamp() const noexcept { return change_stamp_; }
    // Identity of committed road content outside a transaction; while an edit
    // is active, expose the live mutation identity instead. Preview rollbacks
    // return to the former committed identity. Caches of storage indices must
    // use change_stamp() because rollback may reorder the source's vectors.
    [[nodiscard]] std::uint64_t committed_change_stamp() const noexcept {
        return active_transaction_ == nullptr ? committed_change_stamp_ : change_stamp_;
    }
    [[nodiscard]] std::span<const RoadSourceNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const RoadSourceSegment> segments() const noexcept { return segments_; }
    [[nodiscard]] const RoadSourceNode* find_node(RoadSourceNodeId node_id) const noexcept;
    [[nodiscard]] const RoadSourceSegment* find_segment(RoadSegmentId segment_id) const noexcept;
    [[nodiscard]] std::size_t node_storage_index(RoadSourceNodeId node_id) const noexcept { return find_node_index(node_id); }
    [[nodiscard]] std::size_t node_degree(RoadSourceNodeId node_id) const noexcept;
    [[nodiscard]] std::vector<RoadSegmentId> segments_in_bucket(RoadSpatialBucket bucket) const;
    [[nodiscard]] std::vector<RoadSourceNodeId> nodes_in_bounds(RoadWorldPosition minimum, RoadWorldPosition maximum) const;
    [[nodiscard]] RoadSpatialBucket spatial_bucket_for_position(RoadWorldPosition position) const noexcept;
    [[nodiscard]] std::vector<RoadSegmentId> segments_in_bounds(RoadWorldPosition minimum, RoadWorldPosition maximum) const;
    [[nodiscard]] std::size_t source_memory_bytes() const noexcept;
    [[nodiscard]] std::size_t spatial_index_memory_bytes() const noexcept;
    [[nodiscard]] std::size_t routing_relevant_memory_bytes() const noexcept;
    [[nodiscard]] double spatial_bucket_size() const noexcept { return spatial_bucket_size_; }
    [[nodiscard]] std::uint64_t topology_version() const noexcept { return topology_version_; }
    [[nodiscard]] std::uint64_t cost_capacity_version() const noexcept { return cost_capacity_version_; }
    [[nodiscard]] std::uint32_t grid_width() const noexcept { return grid_width_; }
    [[nodiscard]] std::uint32_t grid_height() const noexcept { return grid_height_; }
    [[nodiscard]] RoadSourceNodeId next_node_id() const noexcept { return next_node_id_; }
    [[nodiscard]] RoadSegmentId next_segment_id() const noexcept { return next_segment_id_; }
    [[nodiscard]] const RoadSpatialIndexUpdateMetrics& spatial_update_metrics() const noexcept { return spatial_update_metrics_; }
    [[nodiscard]] RoadNetworkSourcePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const RoadNetworkSourcePersistentState& state, std::string* error = nullptr);

    void set_spatial_bucket_size(double world_units);
    void refresh_spatial_index();
    void reset_spatial_update_metrics() noexcept { spatial_update_metrics_ = {}; }

private:
    friend class RoadSourceEditTransaction;
    static std::uint64_t next_change_stamp() noexcept;
    void mark_changed() noexcept {
        change_stamp_ = next_change_stamp();
        if (active_transaction_ == nullptr) committed_change_stamp_ = change_stamp_;
    }
    using NodeIndexMap = std::unordered_map<RoadSourceNodeId, std::size_t>;
    using SegmentIndexMap = std::unordered_map<RoadSegmentId, std::size_t>;
    using SpatialIndex = std::unordered_map<RoadSpatialBucket, std::vector<RoadSegmentId>, RoadSpatialBucketHash>;
    using NodeSpatialIndex = std::unordered_map<RoadSpatialBucket, std::vector<RoadSourceNodeId>, RoadSpatialBucketHash>;

    [[nodiscard]] std::size_t find_node_index(RoadSourceNodeId node_id) const noexcept;
    [[nodiscard]] std::size_t find_segment_index(RoadSegmentId segment_id) const noexcept;
    void rebuild_spatial_index();
    void index_segment(const RoadSourceSegment& segment);
    void unindex_segment(const RoadSourceSegment& segment);
    void index_node(const RoadSourceNode& node);
    void unindex_node(const RoadSourceNode& node);
    [[nodiscard]] std::vector<RoadSpatialBucket> segment_buckets(const RoadSourceSegment& segment) const;
    void rebuild_maps();
    void set_error(std::string* error, const char* message) const;

    std::vector<RoadSourceNode> nodes_;
    std::vector<RoadSourceSegment> segments_;
    NodeIndexMap node_indices_;
    SegmentIndexMap segment_indices_;
    SpatialIndex spatial_index_;
    NodeSpatialIndex node_spatial_index_;
    double spatial_bucket_size_ = 64.0;
    std::uint32_t grid_width_ = 0;
    std::uint32_t grid_height_ = 0;
    std::uint64_t topology_version_ = 1;
    std::uint64_t cost_capacity_version_ = 1;
    RoadSourceNodeId next_node_id_ = 1;
    RoadSegmentId next_segment_id_ = 1;
    RoadSpatialIndexUpdateMetrics spatial_update_metrics_{};
    RoadSourceEditTransaction* active_transaction_ = nullptr;
    std::uint64_t change_stamp_ = next_change_stamp();
    std::uint64_t committed_change_stamp_ = change_stamp_;
};

class RoadSourceEditTransaction {
public:
    explicit RoadSourceEditTransaction(RoadNetworkSource& source);
    ~RoadSourceEditTransaction();
    RoadSourceEditTransaction(const RoadSourceEditTransaction&) = delete;
    RoadSourceEditTransaction& operator=(const RoadSourceEditTransaction&) = delete;

    [[nodiscard]] bool validate_local(std::string* error = nullptr) const;
    void commit() noexcept;
    void rollback() noexcept;
    [[nodiscard]] const RoadSourceTransactionMetrics& metrics() const noexcept { return metrics_; }

private:
    friend class RoadNetworkSource;
    enum class UndoKind : std::uint8_t {
        RemoveNode,
        RestoreNode,
        RemoveSegment,
        RestoreSegment,
        RestoreSegmentValue,
    };
    struct UndoRecord {
        UndoKind kind = UndoKind::RemoveNode;
        RoadSourceNode node{};
        RoadSourceSegment segment{};
    };

    void record_node_created(const RoadSourceNode& node);
    void record_node_removed(const RoadSourceNode& node);
    void record_segment_created(const RoadSourceSegment& segment);
    void record_segment_removed(const RoadSourceSegment& segment);
    void record_segment_updated(const RoadSourceSegment& segment);
    void touch_segment(const RoadSourceSegment& segment);

    RoadNetworkSource* source_ = nullptr;
    std::vector<UndoRecord> journal_;
    std::vector<RoadSourceNodeId> affected_nodes_;
    std::vector<RoadSegmentId> affected_segments_;
    std::vector<RoadSpatialBucket> affected_buckets_;
    std::uint64_t topology_version_ = 0;
    std::uint64_t cost_capacity_version_ = 0;
    RoadSourceNodeId next_node_id_ = 0;
    RoadSegmentId next_segment_id_ = 0;
    std::uint64_t initial_change_stamp_ = 0;
    double spatial_bucket_size_ = 0.0;
    RoadSpatialIndexUpdateMetrics spatial_metrics_{};
    RoadSourceTransactionMetrics metrics_{};
    bool replaying_ = false;
};

} // namespace metroplex::transport
