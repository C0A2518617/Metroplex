#pragma once
#include "engine/graphics/road_render.h"
#include <map>

namespace metroplex::graphics {
// The fill is intentionally quiet; only the union boundary and buildings
// carry saturated colour. Cells from different districts never merge.
using UtilityInfoColor = std::array<float, 4>;
inline UtilityInfoColor utility_building_color(bool connected, double service) {
    if (!connected || !(service >= .99999)) return {.87F,.12F,.16F,1.F};
    return {.02F,.57F,1.F,1.F};
}
class UtilityAreaMask {
public:
    explicit UtilityAreaMask(double cell_size = 4.0) : cell_size_(cell_size) {}
    void add_patch(double x, double z, double width, double depth, double rotation,
        std::uint64_t district);
    RoadRenderMesh mesh(const terrain::TerrainHeightfield& terrain) const;
    std::size_t cell_count() const { return cells_.size(); }
    std::size_t boundary_count() const;
private:
    double cell_size_;
    std::map<std::pair<int,int>,std::uint64_t> cells_;
};
} // namespace metroplex::graphics
