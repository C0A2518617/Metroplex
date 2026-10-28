#pragma once
#include "engine/graphics/virtual_material_cache.h"
#include <cstdint>
#include <limits>
#include <vector>
#include <memory>

namespace metroplex::graphics::virtual_material_cache {
struct TerrainRange {
    std::uint32_t first=0, count=0;
    BoundsXZ bounds{};
    bool may_water=false;
    double min_y=std::numeric_limits<double>::infinity();
    double max_y=-std::numeric_limits<double>::infinity();
    double max_abs_slope_x=0, max_abs_slope_z=0;
    bool material_safe=true;
    double slope_x_min=std::numeric_limits<double>::infinity(),slope_x_max=-std::numeric_limits<double>::infinity();
    double slope_z_min=std::numeric_limits<double>::infinity(),slope_z_max=-std::numeric_limits<double>::infinity();
    double plane_d_min=std::numeric_limits<double>::infinity(),plane_d_max=-std::numeric_limits<double>::infinity();
    bool mesh_dry=false;
};
struct Coverage;
struct TerrainRanges {
    std::shared_ptr<const Coverage> coverage;
    bool valid=false;
    std::vector<TerrainRange> ranges;
    bool field_dry=false;
    std::uint64_t field_hash=0;
};

}
