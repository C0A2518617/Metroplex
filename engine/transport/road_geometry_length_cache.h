#pragma once
#include "engine/transport/road_geometry.h"
#include <cmath>
#include <limits>
#include <optional>
namespace metroplex::transport {
// Presentation-only lengths. A source stamp changes on edits, restore, copy,
// assignment and rollback, even when serialized revisions repeat.
class RoadGeometryLengthCache {
public:
    void prepare(const RoadNetworkSource& source) {
        if (stamp_ == source.change_stamp() && lengths_.size() == source.segments().size()) return;
        lengths_.resize(source.segments().size());
        for (std::size_t i=0; i<source.segments().size(); ++i) {
            const auto& segment=source.segments()[i];
            const auto* from=source.find_node(segment.from_node);
            const auto* to=source.find_node(segment.to_node);
            lengths_[i]=from && to ? polyline_length(segment_centerline(segment,from->position,to->position)) :
                std::numeric_limits<double>::quiet_NaN();
        }
        stamp_=source.change_stamp();
    }
    [[nodiscard]] std::optional<double> find(const RoadNetworkSource& source, RoadSegmentId id) const {
        const auto* segment=source.find_segment(id);
        if (!segment || stamp_!=source.change_stamp()) return std::nullopt;
        const auto index=static_cast<std::size_t>(segment-source.segments().data());
        if (index>=lengths_.size() || !std::isfinite(lengths_[index])) return std::nullopt;
        return lengths_[index];
    }
    [[nodiscard]] std::size_t memory_bytes() const noexcept {return lengths_.capacity()*sizeof(double);}
private:
    std::uint64_t stamp_=0;
    std::vector<double> lengths_;
};
} // namespace metroplex::transport
