#include "engine/transport/road_network_source.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <numeric>

namespace metroplex::transport {
namespace {

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

std::int32_t bucket_coordinate(double value, double bucket_size) noexcept {
    const auto coordinate = std::floor(value / bucket_size);
    if (coordinate <= static_cast<double>(std::numeric_limits<std::int32_t>::min())) {
        return std::numeric_limits<std::int32_t>::min();
    }
    if (coordinate >= static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return std::numeric_limits<std::int32_t>::max();
    }
    return static_cast<std::int32_t>(coordinate);
}

bool finite_position(double value) noexcept {
    return std::isfinite(value);
}

bool valid_profile(RoadProfile profile) noexcept {
    return profile == RoadProfile::Local || profile == RoadProfile::Arterial || profile == RoadProfile::HighCapacity;
}

bool valid_directionality(RoadDirectionality directionality) noexcept {
    return directionality == RoadDirectionality::TwoWay || directionality == RoadDirectionality::OneWay;
}

bool valid_grade(RoadGrade grade) noexcept {
    return grade == RoadGrade::AtGrade || grade == RoadGrade::GradeSeparated;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

} // namespace

std::size_t RoadSpatialBucketHash::operator()(const RoadSpatialBucket& bucket) const noexcept {
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(bucket.x));
    const auto y = static_cast<std::uint64_t>(static_cast<std::uint32_t>(bucket.y));
    return static_cast<std::size_t>(splitmix64((x << 32U) ^ y));
}

RoadProfileDefinition road_profile_definition(RoadProfile profile) noexcept {
    switch (profile) {
    case RoadProfile::Local: return {1.50, 128.0};
    case RoadProfile::Arterial: return {1.10, 256.0};
    case RoadProfile::HighCapacity: return {0.85, 512.0};
    }
    return {1.0, 128.0};
}

RoadNetworkSource RoadNetworkSource::make_grid(
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t seed,
    SyntheticNetworkProfile profile,
    double capacity_scale) {
    if (width == 0 || height == 0) throw std::invalid_argument("road source grid dimensions must be positive");
    if (!std::isfinite(capacity_scale) || capacity_scale <= 0.0) throw std::invalid_argument("road source capacity scale must be finite and positive");
    const auto node_count = static_cast<std::uint64_t>(width) * height;
    if (node_count > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("road source grid is too large");

    RoadNetworkSource source;
    source.grid_width_ = width;
    source.grid_height_ = height;
    source.nodes_.reserve(static_cast<std::size_t>(node_count));
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            source.add_node({static_cast<RoadSourceNodeId>(y) * width + x + 1U, {static_cast<double>(x), static_cast<double>(y)}, {}});
        }
    }

    RoadSegmentId segment_id = 1;
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to) {
        const auto variation = splitmix64(seed ^ segment_id) % 5ULL;
        const auto base_capacity = 128.0 + static_cast<double>(variation * 16ULL);
        const auto from_node = source.nodes_[source.find_node_index(from)];
        const auto to_node = source.nodes_[source.find_node_index(to)];
        double profile_scale = 1.0;
        double free_flow_cost = 1.0;
        RoadProfile road_profile = RoadProfile::Local;
        if (profile == SyntheticNetworkProfile::LowCapacity) profile_scale = 2.0;
        else if (profile == SyntheticNetworkProfile::Balanced) profile_scale = 8.0;
        else if (profile == SyntheticNetworkProfile::HighCapacity) profile_scale = 64.0;
        else if (profile == SyntheticNetworkProfile::Hierarchical) {
            const auto horizontal = from_node.position.y == to_node.position.y;
            const auto corridor = horizontal ? from_node.position.y : from_node.position.x;
            const auto major = horizontal ? static_cast<double>(height / 2U) : static_cast<double>(width / 2U);
            if (corridor == major) {
                profile_scale = 32.0;
                free_flow_cost = 0.85;
                road_profile = RoadProfile::HighCapacity;
            } else if (std::fmod(corridor, 8.0) == 0.0) {
                profile_scale = 16.0;
                free_flow_cost = 1.10;
                road_profile = RoadProfile::Arterial;
            } else {
                profile_scale = 8.0;
                free_flow_cost = 1.50;
            }
        }
        source.add_segment({segment_id, from, to, road_profile, RoadDirectionality::TwoWay,
            base_capacity * profile_scale * capacity_scale, free_flow_cost, {}});
        ++segment_id;
    };
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto node = static_cast<RoadSourceNodeId>(y) * width + x + 1U;
            if (x + 1U < width) {
                add_segment(node, node + 1U);
            }
            if (y + 1U < height) {
                add_segment(node, node + width);
            }
        }
    }
    return source;
}

RoadNetworkSource RoadNetworkSource::make_irregular_fixture() {
    RoadNetworkSource source;
    const std::vector<RoadSourceNode> nodes{
        {1, {0.0, 0.0}, {}}, {2, {4.0, 1.0}, {}}, {3, {8.0, 0.0}, {}},
        {4, {3.0, 4.5}, {}}, {5, {-1.0, 8.0}, {}}, {6, {8.0, 7.0}, {}},
        {7, {12.0, 3.0}, {}},
    };
    for (const auto& node : nodes) source.add_node(node);
    source.add_segment({1, 1, 2, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({2, 2, 3, RoadProfile::Arterial, RoadDirectionality::OneWay, 256.0, 1.1, {}});
    source.add_segment({3, 2, 4, RoadProfile::Arterial, RoadDirectionality::TwoWay, 256.0, 1.1, {{4.0, 1.0}, {3.0, 2.0}, {3.0, 4.5}}});
    source.add_segment({4, 4, 5, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({5, 4, 6, RoadProfile::HighCapacity, RoadDirectionality::TwoWay, 512.0, 0.85, {}});
    source.add_segment({6, 6, 3, RoadProfile::Arterial, RoadDirectionality::TwoWay, 256.0, 1.1, {}});
    source.add_segment({7, 3, 7, RoadProfile::HighCapacity, RoadDirectionality::OneWay, 512.0, 0.85, {}});
    source.add_segment({8, 7, 6, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    return source;
}

RoadNetworkSource RoadNetworkSource::make_bridge_fixture() {
    RoadNetworkSource source;
    for (const auto& node : std::vector<RoadSourceNode>{
        {1, {0.0, 0.0}, {}}, {2, {5.0, 0.0}, {}}, {3, {10.0, 0.0}, {}},
        {4, {0.0, 5.0}, {}}, {5, {5.0, 5.0}, {}}, {6, {10.0, 5.0}, {}},
        {7, {50.0, 50.0}, {}}}) source.add_node(node);
    source.add_segment({1, 1, 2, RoadProfile::Arterial, RoadDirectionality::TwoWay, 256.0, 1.1, {}});
    source.add_segment({2, 2, 3, RoadProfile::Arterial, RoadDirectionality::TwoWay, 256.0, 1.1, {}});
    source.add_segment({3, 1, 4, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({4, 4, 5, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({5, 5, 6, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({6, 6, 3, RoadProfile::Local, RoadDirectionality::TwoWay, 128.0, 1.5, {}});
    source.add_segment({7, 2, 5, RoadProfile::Local, RoadDirectionality::OneWay, 128.0, 1.5, {}});
    return source;
}

RoadNetworkSource RoadNetworkSource::make_benchmark(std::uint64_t segment_count, std::uint64_t seed) {
    if (segment_count == 0 || segment_count >= std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("road benchmark segment count must be in the supported range");
    }
    RoadNetworkSource source;
    source.nodes_.reserve(static_cast<std::size_t>(segment_count + 1U));
    for (std::uint64_t index = 0; index <= segment_count; ++index) {
        const auto x = static_cast<double>(index % 1024U) + static_cast<double>(splitmix64(seed ^ index) % 17U) * 0.01;
        const auto y = static_cast<double>(index / 1024U) + static_cast<double>(splitmix64(seed + index) % 13U) * 0.01;
        source.add_node({index + 1U, {x, y}, {}});
    }
    source.segments_.reserve(static_cast<std::size_t>(segment_count));
    for (std::uint64_t index = 0; index < segment_count; ++index) {
        source.add_segment({index + 1U, index + 1U, index + 2U, index % 5U == 0U ? RoadProfile::Arterial : RoadProfile::Local,
            index % 17U == 0U ? RoadDirectionality::OneWay : RoadDirectionality::TwoWay,
            index % 5U == 0U ? 256.0 : 128.0, index % 5U == 0U ? 1.1 : 1.5, {}});
    }
    return source;
}

std::uint64_t RoadNetworkSource::state_hash() const {
    std::uint64_t hash = 1469598103934665603ULL;
    hash = mix(hash, topology_version_);
    hash = mix(hash, cost_capacity_version_);
    hash = mix(hash, grid_width_);
    hash = mix(hash, grid_height_);
    hash = mix(hash, double_bits(spatial_bucket_size_));
    std::vector<std::size_t> node_order(nodes_.size());
    std::iota(node_order.begin(), node_order.end(), 0U);
    std::sort(node_order.begin(), node_order.end(), [this](auto left, auto right) { return nodes_[left].id < nodes_[right].id; });
    for (const auto index : node_order) {
        const auto& node = nodes_[index];
        hash = mix(hash, node.id);
        hash = mix(hash, double_bits(node.position.x));
        hash = mix(hash, double_bits(node.position.y));
        hash = mix(hash, node.connected_segments.size());
        for (const auto segment_id : node.connected_segments) hash = mix(hash, segment_id);
    }
    std::vector<std::size_t> segment_order(segments_.size());
    std::iota(segment_order.begin(), segment_order.end(), 0U);
    std::sort(segment_order.begin(), segment_order.end(), [this](auto left, auto right) { return segments_[left].id < segments_[right].id; });
    for (const auto index : segment_order) {
        const auto& segment = segments_[index];
        hash = mix(hash, segment.id);
        hash = mix(hash, segment.from_node);
        hash = mix(hash, segment.to_node);
        hash = mix(hash, static_cast<std::uint8_t>(segment.profile));
        hash = mix(hash, static_cast<std::uint8_t>(segment.directionality));
        hash = mix(hash, static_cast<std::uint8_t>(segment.grade));
        hash = mix(hash, double_bits(segment.capacity));
        hash = mix(hash, double_bits(segment.free_flow_cost));
        hash = mix(hash, segment.geometry.size());
        for (const auto point : segment.geometry) {
            hash = mix(hash, double_bits(point.x));
            hash = mix(hash, double_bits(point.y));
        }
        if (segment.curve.has_value()) {
            hash = mix(hash, 1U);
            for (const auto point : {segment.curve->p0, segment.curve->p1, segment.curve->p2, segment.curve->p3}) {
                hash = mix(hash, double_bits(point.x));
                hash = mix(hash, double_bits(point.y));
            }
        } else hash = mix(hash, 0U);
    }
    return hash;
}

std::size_t RoadNetworkSource::find_node_index(RoadSourceNodeId node_id) const noexcept {
    const auto found = node_indices_.find(node_id);
    return found == node_indices_.end() ? std::numeric_limits<std::size_t>::max() : found->second;
}

std::size_t RoadNetworkSource::find_segment_index(RoadSegmentId segment_id) const noexcept {
    const auto found = segment_indices_.find(segment_id);
    return found == segment_indices_.end() ? std::numeric_limits<std::size_t>::max() : found->second;
}

const RoadSourceNode* RoadNetworkSource::find_node(RoadSourceNodeId node_id) const noexcept {
    const auto index = find_node_index(node_id);
    return index == std::numeric_limits<std::size_t>::max() ? nullptr : &nodes_[index];
}

const RoadSourceSegment* RoadNetworkSource::find_segment(RoadSegmentId segment_id) const noexcept {
    const auto index = find_segment_index(segment_id);
    return index == std::numeric_limits<std::size_t>::max() ? nullptr : &segments_[index];
}

std::size_t RoadNetworkSource::node_degree(RoadSourceNodeId node_id) const noexcept {
    const auto* node = find_node(node_id);
    return node == nullptr ? 0U : node->connected_segments.size();
}

void RoadNetworkSource::set_error(std::string* error, const char* message) const {
    if (error != nullptr) *error = message;
}

bool RoadNetworkSource::add_node(RoadSourceNode node) {
    if (node.id == 0 || !finite_position(node.position.x) || !finite_position(node.position.y) || node_indices_.contains(node.id)) return false;
    node.connected_segments.clear();
    node_indices_[node.id] = nodes_.size();
    nodes_.push_back(std::move(node));
    next_node_id_ = nodes_.back().id == std::numeric_limits<RoadSourceNodeId>::max() ? 0U :
        std::max(next_node_id_, nodes_.back().id + 1U);
    ++topology_version_;
    return true;
}

bool RoadNetworkSource::remove_node(RoadSourceNodeId node_id) {
    const auto index = find_node_index(node_id);
    if (index == std::numeric_limits<std::size_t>::max() || !nodes_[index].connected_segments.empty()) return false;
    const auto last = nodes_.size() - 1U;
    node_indices_.erase(node_id);
    if (index != last) {
        nodes_[index] = std::move(nodes_[last]);
        node_indices_[nodes_[index].id] = index;
    }
    nodes_.pop_back();
    ++topology_version_;
    return true;
}

bool RoadNetworkSource::add_segment(RoadSourceSegment segment) {
    if (segment.id == 0 || segment_indices_.contains(segment.id) || segment.from_node == segment.to_node ||
        find_node_index(segment.from_node) == std::numeric_limits<std::size_t>::max() ||
        find_node_index(segment.to_node) == std::numeric_limits<std::size_t>::max() ||
        !valid_profile(segment.profile) || !valid_directionality(segment.directionality) || !valid_grade(segment.grade) ||
        !std::isfinite(segment.capacity) || segment.capacity <= 0.0 ||
        !std::isfinite(segment.free_flow_cost) || segment.free_flow_cost <= 0.0 ||
        (segment.curve.has_value() && !segment.geometry.empty())) return false;
    for (const auto& point : segment.geometry) {
        if (!finite_position(point.x) || !finite_position(point.y)) return false;
    }
    const auto from_index = find_node_index(segment.from_node);
    const auto to_index = find_node_index(segment.to_node);
    if (segment.curve.has_value()) {
        for (const auto& point : {segment.curve->p0, segment.curve->p1, segment.curve->p2, segment.curve->p3}) {
            if (!finite_position(point.x) || !finite_position(point.y)) return false;
        }
        const auto& from_position = nodes_[from_index].position;
        const auto& to_position = nodes_[to_index].position;
        if (std::hypot(segment.curve->p0.x - from_position.x, segment.curve->p0.y - from_position.y) > 1.0e-6 ||
            std::hypot(segment.curve->p3.x - to_position.x, segment.curve->p3.y - to_position.y) > 1.0e-6) return false;
    }
    const auto segment_id = segment.id;
    segment_indices_[segment_id] = segments_.size();
    segments_.push_back(std::move(segment));
    nodes_[from_index].connected_segments.push_back(segment_id);
    nodes_[to_index].connected_segments.push_back(segment_id);
    index_segment(segments_.back());
    next_segment_id_ = segment_id == std::numeric_limits<RoadSegmentId>::max() ? 0U :
        std::max(next_segment_id_, segment_id + 1U);
    ++topology_version_;
    return true;
}

bool RoadNetworkSource::remove_segment(RoadSegmentId segment_id) {
    const auto index = find_segment_index(segment_id);
    if (index == std::numeric_limits<std::size_t>::max()) return false;
    const auto segment = segments_[index];
    unindex_segment(segment);
    for (const auto node_id : {segment.from_node, segment.to_node}) {
        const auto node_index = find_node_index(node_id);
        auto& connected = nodes_[node_index].connected_segments;
        connected.erase(std::remove(connected.begin(), connected.end(), segment_id), connected.end());
    }
    const auto last = segments_.size() - 1U;
    segment_indices_.erase(segment_id);
    if (index != last) {
        segments_[index] = std::move(segments_[last]);
        segment_indices_[segments_[index].id] = index;
    }
    segments_.pop_back();
    ++topology_version_;
    return true;
}

bool RoadNetworkSource::update_segment_profile(RoadSegmentId segment_id, RoadProfile profile) {
    const auto index = find_segment_index(segment_id);
    if (index == std::numeric_limits<std::size_t>::max() || !valid_profile(profile)) return false;
    const auto definition = road_profile_definition(profile);
    segments_[index].profile = profile;
    segments_[index].capacity = definition.capacity;
    segments_[index].free_flow_cost = definition.free_flow_cost;
    ++cost_capacity_version_;
    return true;
}

bool RoadNetworkSource::update_segment_capacity(RoadSegmentId segment_id, double capacity) {
    const auto index = find_segment_index(segment_id);
    if (index == std::numeric_limits<std::size_t>::max() || !std::isfinite(capacity) || capacity <= 0.0) return false;
    segments_[index].capacity = capacity;
    ++cost_capacity_version_;
    return true;
}

bool RoadNetworkSource::update_segment_directionality(RoadSegmentId segment_id, RoadDirectionality directionality) {
    const auto index = find_segment_index(segment_id);
    if (index == std::numeric_limits<std::size_t>::max() || !valid_directionality(directionality)) return false;
    segments_[index].directionality = directionality;
    ++topology_version_;
    return true;
}

bool RoadNetworkSource::validate(std::string* error) const {
    std::unordered_set<RoadSourceNodeId> node_ids;
    std::unordered_set<RoadSegmentId> segment_ids;
    for (const auto& node : nodes_) {
        if (node.id == 0 || !finite_position(node.position.x) || !finite_position(node.position.y) || !node_ids.insert(node.id).second) {
            set_error(error, "source contains an invalid or duplicate node");
            return false;
        }
    }
    for (const auto& segment : segments_) {
        if (segment.id == 0 || !segment_ids.insert(segment.id).second ||
            !node_ids.contains(segment.from_node) || !node_ids.contains(segment.to_node) ||
            segment.from_node == segment.to_node || !valid_profile(segment.profile) ||
            !valid_directionality(segment.directionality) || !valid_grade(segment.grade) || !std::isfinite(segment.capacity) || segment.capacity <= 0.0 ||
            !std::isfinite(segment.free_flow_cost) || segment.free_flow_cost <= 0.0 ||
            (segment.curve.has_value() && !segment.geometry.empty())) {
            set_error(error, "source contains an invalid segment");
            return false;
        }
        for (const auto& point : segment.geometry) {
            if (!finite_position(point.x) || !finite_position(point.y)) {
                set_error(error, "source contains invalid segment geometry");
                return false;
            }
        }
        if (segment.curve.has_value()) {
            for (const auto& point : {segment.curve->p0, segment.curve->p1, segment.curve->p2, segment.curve->p3}) {
                if (!finite_position(point.x) || !finite_position(point.y)) {
                    set_error(error, "source contains invalid curve geometry");
                    return false;
                }
            }
            const auto& from_position = node_ids.contains(segment.from_node) ? nodes_[node_indices_.at(segment.from_node)].position : RoadWorldPosition{};
            const auto& to_position = node_ids.contains(segment.to_node) ? nodes_[node_indices_.at(segment.to_node)].position : RoadWorldPosition{};
            if (std::hypot(segment.curve->p0.x - from_position.x, segment.curve->p0.y - from_position.y) > 1.0e-6 ||
                std::hypot(segment.curve->p3.x - to_position.x, segment.curve->p3.y - to_position.y) > 1.0e-6) {
                set_error(error, "curve endpoints do not match segment nodes");
                return false;
            }
        }
    }
    set_error(error, "");
    return true;
}

bool RoadNetworkSource::validate_spatial_index(std::string* error) const {
    RoadNetworkSource expected = *this;
    expected.rebuild_spatial_index();
    if (expected.spatial_index_.size() != spatial_index_.size()) {
        set_error(error, "spatial index bucket count mismatch");
        return false;
    }
    for (const auto& [bucket, expected_ids] : expected.spatial_index_) {
        const auto found = spatial_index_.find(bucket);
        if (found == spatial_index_.end()) {
            set_error(error, "spatial index is missing a segment bucket");
            return false;
        }
        auto actual_ids = found->second;
        std::sort(actual_ids.begin(), actual_ids.end());
        actual_ids.erase(std::unique(actual_ids.begin(), actual_ids.end()), actual_ids.end());
        if (actual_ids != expected_ids) {
            set_error(error, "spatial index segment membership mismatch");
            return false;
        }
    }
    set_error(error, "");
    return true;
}

std::vector<RoadSpatialBucket> RoadNetworkSource::segment_buckets(const RoadSourceSegment& segment) const {
    const auto from = nodes_[find_node_index(segment.from_node)].position;
    const auto to = nodes_[find_node_index(segment.to_node)].position;
    double min_x = std::min(from.x, to.x);
    double max_x = std::max(from.x, to.x);
    double min_y = std::min(from.y, to.y);
    double max_y = std::max(from.y, to.y);
    for (const auto& point : segment.geometry) {
        min_x = std::min(min_x, point.x);
        max_x = std::max(max_x, point.x);
        min_y = std::min(min_y, point.y);
        max_y = std::max(max_y, point.y);
    }
    if (segment.curve.has_value()) {
        for (const auto& point : {segment.curve->p0, segment.curve->p1, segment.curve->p2, segment.curve->p3}) {
            min_x = std::min(min_x, point.x);
            max_x = std::max(max_x, point.x);
            min_y = std::min(min_y, point.y);
            max_y = std::max(max_y, point.y);
        }
    }
    const auto min_bucket_x = bucket_coordinate(min_x, spatial_bucket_size_);
    const auto max_bucket_x = bucket_coordinate(max_x, spatial_bucket_size_);
    const auto min_bucket_y = bucket_coordinate(min_y, spatial_bucket_size_);
    const auto max_bucket_y = bucket_coordinate(max_y, spatial_bucket_size_);
    std::vector<RoadSpatialBucket> result;
    const auto width = static_cast<std::uint64_t>(static_cast<std::int64_t>(max_bucket_x) - min_bucket_x + 1);
    const auto height = static_cast<std::uint64_t>(static_cast<std::int64_t>(max_bucket_y) - min_bucket_y + 1);
    if (width <= std::numeric_limits<std::size_t>::max() / std::max<std::uint64_t>(1U, height)) {
        result.reserve(static_cast<std::size_t>(width * height));
    }
    for (std::int64_t x = min_bucket_x; x <= max_bucket_x; ++x) {
        for (std::int64_t y = min_bucket_y; y <= max_bucket_y; ++y) {
            result.push_back({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
        }
    }
    return result;
}

void RoadNetworkSource::index_segment(const RoadSourceSegment& segment) {
    const auto start = std::chrono::steady_clock::now();
    const auto buckets = segment_buckets(segment);
    spatial_update_metrics_.buckets_touched += buckets.size();
    for (const auto bucket_id : buckets) {
        auto& bucket = spatial_index_[bucket_id];
        const auto position = std::lower_bound(bucket.begin(), bucket.end(), segment.id);
        if (position == bucket.end() || *position != segment.id) {
            bucket.insert(position, segment.id);
            ++spatial_update_metrics_.entries_inserted;
        }
    }
    spatial_update_metrics_.update_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
}

void RoadNetworkSource::unindex_segment(const RoadSourceSegment& segment) {
    const auto start = std::chrono::steady_clock::now();
    const auto buckets = segment_buckets(segment);
    spatial_update_metrics_.buckets_touched += buckets.size();
    for (const auto bucket_id : buckets) {
        auto found = spatial_index_.find(bucket_id);
        if (found == spatial_index_.end()) continue;
        const auto position = std::lower_bound(found->second.begin(), found->second.end(), segment.id);
        if (position != found->second.end() && *position == segment.id) {
            found->second.erase(position);
            ++spatial_update_metrics_.entries_removed;
        }
        if (found->second.empty()) spatial_index_.erase(found);
    }
    spatial_update_metrics_.update_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
}

void RoadNetworkSource::rebuild_spatial_index() {
    spatial_index_.clear();
    reset_spatial_update_metrics();
    for (const auto& segment : segments_) index_segment(segment);
}

void RoadNetworkSource::rebuild_maps() {
    node_indices_.clear();
    segment_indices_.clear();
    for (std::size_t index = 0; index < nodes_.size(); ++index) node_indices_[nodes_[index].id] = index;
    for (std::size_t index = 0; index < segments_.size(); ++index) segment_indices_[segments_[index].id] = index;
}

std::vector<RoadSegmentId> RoadNetworkSource::segments_in_bucket(RoadSpatialBucket bucket) const {
    const auto found = spatial_index_.find(bucket);
    if (found == spatial_index_.end()) return {};
    return found->second;
}

RoadSpatialBucket RoadNetworkSource::spatial_bucket_for_position(RoadWorldPosition position) const noexcept {
    return {bucket_coordinate(position.x, spatial_bucket_size_), bucket_coordinate(position.y, spatial_bucket_size_)};
}

std::vector<RoadSegmentId> RoadNetworkSource::segments_in_bounds(RoadWorldPosition minimum, RoadWorldPosition maximum) const {
    if (!finite_position(minimum.x) || !finite_position(minimum.y) || !finite_position(maximum.x) || !finite_position(maximum.y)) return {};
    if (minimum.x > maximum.x) std::swap(minimum.x, maximum.x);
    if (minimum.y > maximum.y) std::swap(minimum.y, maximum.y);
    const auto min_bucket = spatial_bucket_for_position(minimum);
    const auto max_bucket = spatial_bucket_for_position(maximum);
    std::vector<RoadSegmentId> result;
    for (std::int64_t x = min_bucket.x; x <= max_bucket.x; ++x) {
        for (std::int64_t y = min_bucket.y; y <= max_bucket.y; ++y) {
            const auto found = spatial_index_.find({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
            if (found != spatial_index_.end()) result.insert(result.end(), found->second.begin(), found->second.end());
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::size_t RoadNetworkSource::source_memory_bytes() const noexcept {
    std::size_t bytes = nodes_.capacity() * sizeof(RoadSourceNode) + segments_.capacity() * sizeof(RoadSourceSegment);
    for (const auto& node : nodes_) bytes += node.connected_segments.capacity() * sizeof(RoadSegmentId);
    for (const auto& segment : segments_) bytes += segment.geometry.capacity() * sizeof(RoadGeometryPoint);
    bytes += node_indices_.size() * (sizeof(RoadSourceNodeId) + sizeof(std::size_t));
    bytes += segment_indices_.size() * (sizeof(RoadSegmentId) + sizeof(std::size_t));
    return bytes;
}

std::size_t RoadNetworkSource::spatial_index_memory_bytes() const noexcept {
    std::size_t bytes = spatial_index_.size() * sizeof(RoadSpatialBucket);
    for (const auto& [bucket, segment_ids] : spatial_index_) bytes += segment_ids.capacity() * sizeof(RoadSegmentId);
    return bytes;
}

std::size_t RoadNetworkSource::routing_relevant_memory_bytes() const noexcept {
    return nodes_.capacity() * (sizeof(RoadSourceNodeId) + sizeof(RoadWorldPosition)) +
        segments_.capacity() * sizeof(RoadSourceSegment);
}

void RoadNetworkSource::set_spatial_bucket_size(double world_units) {
    if (!std::isfinite(world_units) || world_units <= 0.0) throw std::invalid_argument("road spatial bucket size must be finite and positive");
    spatial_bucket_size_ = world_units;
    rebuild_spatial_index();
}

void RoadNetworkSource::refresh_spatial_index() {
    rebuild_spatial_index();
}

} // namespace metroplex::transport
