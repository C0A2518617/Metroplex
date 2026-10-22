#pragma once
#include "engine/building/parcel_building.h"
#include <array>
#include <optional>

namespace metroplex::building {
// Presentation-only totals. Preserve the legacy per-chunk accumulation order
// and eligibility rules; retain just four doubles, not another city snapshot.
class CompletedJobTotalsCache {
public:
    const std::array<double,4>& get(const ParcelBuildingSystem& system,std::uint64_t edit_generation) {
        const auto revision=system.completed_capacity_revision();
        if (!revision || !valid_ || revision!=revision_ || edit_generation!=edit_generation_ ||
            system.chunk_count()!=chunk_count_) {
            totals_={};
            for (const auto& capacity:system.completed_job_capacity_by_chunk()) {
                totals_[1]+=capacity.commercial;
                totals_[2]+=capacity.industrial;
                totals_[3]+=capacity.office;
            }
            revision_=revision;edit_generation_=edit_generation;chunk_count_=system.chunk_count();
            valid_=true;++rebuilds_;
        }
        return totals_;
    }
    [[nodiscard]] std::uint64_t rebuilds() const noexcept { return rebuilds_; }
private:
    std::array<double,4> totals_{};
    std::optional<std::uint64_t> revision_;
    std::uint64_t edit_generation_=0,rebuilds_=0;
    std::size_t chunk_count_=0;
    bool valid_=false;
};
}
