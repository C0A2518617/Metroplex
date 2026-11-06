#pragma once

#include "engine/transport/physical_road_access.h"
#include "engine/transport/regional_transport.h"
#include "engine/utilities/road_distribution.h"

#include <algorithm>
#include <optional>
#include <span>
#include <vector>

namespace metroplex::utilities {

// The contract preference is owned by RoadDistributionState. This derived
// helper only determines whether its import node can actually reach an
// external road through the current road component.
class PhysicalUtilityImport {
public:
    PhysicalUtilityImport(const transport::RoadNetworkSource& roads,
        std::span<const transport::OutsideConnection> connections)
        : roads_(roads), regional_(!connections.empty()) {
        if (!regional_) return;
        access_.emplace(roads);
        for (const auto& outside : connections) {
            if (!outside.enabled || outside.kind != transport::OutsideConnectionKind::Road) continue;
            const auto anchor = access_->locate(outside.position.x,outside.position.z,48.0);
            if (anchor.segment) external_.push_back(anchor.segment);
        }
    }

    [[nodiscard]] bool district_connected(const RoadUtilityDistrict& district) {
        if (!regional_) return true;
        for (const auto local : district.roads) for (const auto external : external_)
            if (access_->connected(local,external)) return true;
        return false;
    }

    [[nodiscard]] bool district_near(const RoadUtilityDistrict& district,
        transport::RoadWorldPosition position) const {
        if (!regional_) return true;
        return std::any_of(district.roads.begin(),district.roads.end(),[&](const auto id) {
            const auto* segment = roads_.find_segment(id);
            return segment && access_->locate_on_segment(*segment,position.x,position.y).distance <= 12.0;
        });
    }

    [[nodiscard]] bool can_supply(bool requested, const RoadUtilityDistrict& district,
        transport::RoadWorldPosition position) {
        return requested && district_connected(district) && district_near(district,position);
    }

private:
    const transport::RoadNetworkSource& roads_;
    std::optional<transport::PhysicalRoadAccess> access_;
    bool regional_;
    std::vector<transport::RoadSegmentId> external_;
};

} // namespace metroplex::utilities
