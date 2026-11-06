#pragma once

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network_source.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

namespace metroplex::transport {

struct PhysicalRoadAnchor {
    RoadSegmentId segment = 0;
    double fraction = 0.0;
    double distance = std::numeric_limits<double>::infinity();
};

// Resolves physical road segments and undirected infrastructure connectivity.
// Utilities follow the corridor regardless of road travel direction; freight
// applies the compiled directed edges separately.
class PhysicalRoadAccess {
public:
    explicit PhysicalRoadAccess(const RoadNetworkSource& roads) : roads_(roads) {
        for (const auto& segment : roads.segments()) {
            if (segment.capacity <= 0.0) continue;
            parents_.try_emplace(segment.from_node, segment.from_node);
            parents_.try_emplace(segment.to_node, segment.to_node);
            const auto a = root(segment.from_node), b = root(segment.to_node);
            if (a != b) parents_[std::max(a, b)] = std::min(a, b);
        }
    }

    [[nodiscard]] PhysicalRoadAnchor locate(double x, double z, double radius) const {
        PhysicalRoadAnchor best;
        if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(radius) || radius < 0.0) return best;
        for (const auto id : roads_.segments_in_bounds({x - radius, z - radius}, {x + radius, z + radius})) {
            const auto* segment = roads_.find_segment(id);
            if (!segment || segment->capacity <= 0.0) continue;
            const auto candidate = locate_on_segment(*segment, x, z);
            if (candidate.distance <= radius && (candidate.distance < best.distance - 1e-9 ||
                (std::abs(candidate.distance - best.distance) <= 1e-9 && candidate.segment < best.segment)))
                best = candidate;
        }
        return best;
    }

    [[nodiscard]] PhysicalRoadAnchor locate_on_segment(
        const RoadSourceSegment& segment, double x, double z) const {
        PhysicalRoadAnchor result;
        const auto* from = roads_.find_node(segment.from_node);
        const auto* to = roads_.find_node(segment.to_node);
        if (!from || !to || segment.capacity <= 0.0 || !std::isfinite(x) || !std::isfinite(z)) return result;
        const auto points = segment_centerline(segment, from->position, to->position);
        double length = 0.0, best_along = 0.0;
        for (std::size_t i = 1; i < points.size(); ++i) {
            const auto dx = points[i].x - points[i - 1U].x, dz = points[i].y - points[i - 1U].y;
            const auto span = std::hypot(dx, dz);
            if (span <= 1e-9) continue;
            const auto t = std::clamp(((x - points[i - 1U].x) * dx +
                (z - points[i - 1U].y) * dz) / (span * span), 0.0, 1.0);
            const auto d = std::hypot(x - points[i - 1U].x - t * dx,
                z - points[i - 1U].y - t * dz);
            if (d < result.distance) { result.distance = d; best_along = length + t * span; }
            length += span;
        }
        if (length > 1e-9 && std::isfinite(result.distance)) {
            result.segment = segment.id;
            result.fraction = best_along / length;
        }
        return result;
    }

    [[nodiscard]] bool connected(RoadSegmentId a, RoadSegmentId b) {
        const auto* first = roads_.find_segment(a);
        const auto* second = roads_.find_segment(b);
        return first && second && first->capacity > 0.0 && second->capacity > 0.0 &&
            root(first->from_node) == root(second->from_node);
    }

private:
    RoadSourceNodeId root(RoadSourceNodeId node) {
        auto found = parents_.find(node);
        if (found == parents_.end()) return 0;
        while (found->second != node) {
            node = found->second;
            found = parents_.find(node);
            if (found == parents_.end()) return 0;
        }
        return node;
    }

    const RoadNetworkSource& roads_;
    std::unordered_map<RoadSourceNodeId, RoadSourceNodeId> parents_;
};

} // namespace metroplex::transport
