#include "engine/water/water_utility.h"
#include <cmath>
#include <iostream>

int main() {
    using namespace metroplex::water;
    WaterNetwork water;
    if (!water.add_node({1, 0, 0, UtilityNodeType::Source}) ||
        !water.add_node({2, 32, 0, UtilityNodeType::Source}) ||
        !water.add_source({10, 1, WaterSourceType::Groundwater, 100, 1, true}) ||
        !water.add_source({20, 2, WaterSourceType::Reservoir, 80, 1, true}) ||
        !water.add_demand({1, 1, 10, 30}) || !water.add_demand({2, 2, 10, 50})) return 1;
    const auto result = water.solve();
    if (result.source_deliveries.size() != 2 ||
        result.source_deliveries[0].source_id != 10 || result.source_deliveries[1].source_id != 20 ||
        std::abs(result.source_deliveries[0].delivered - 30) > 1e-8 ||
        std::abs(result.source_deliveries[1].delivered - 50) > 1e-8 ||
        std::abs(result.delivered - 80) > 1e-8) return 2;
    // Public extraction is reserved before household wells can consume the remainder.
    const double well_available = water.sources()[0].capacity - result.source_deliveries[0].delivered;
    if (std::abs(well_available - 70) > 1e-8) return 3;
    if (!water.set_source_active(10, false)) return 4;
    const auto disabled = water.solve();
    if (disabled.source_deliveries.size() != 1 || disabled.source_deliveries[0].source_id != 20 ||
        std::abs(disabled.delivered - 50) > 1e-8) return 5;
    std::cout << "Water source allocation conserves public extraction and groundwater remainder\n";
}
