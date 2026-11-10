#pragma once
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <ostream>

namespace metroplex::app {
// Width and depth describe the oriented physical rectangle, in long/short order.
inline void write_building_stats_line(std::ostream& out, unsigned long long id,
    const char* use, const char* density, unsigned floors, double width, double depth, double height) {
    const double w = std::max(width, depth), d = std::min(width, depth);
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << "{\"building_id\":" << id
        << ",\"kind\":\"parcel_building\",\"use\":\"" << use
        << "\",\"density\":\"" << density << "\",\"floors\":" << floors
        << ",\"width_m\":" << w << ",\"depth_m\":" << d
        << ",\"w\":" << w << ",\"d\":" << d << ",\"area_m2\":" << w*d
        << ",\"height_incl_attachments_m\":" << height
        << ",\"footprint\":{\"width_m\":" << w << ",\"depth_m\":" << d
        << ",\"area_m2\":" << w*d << "},\"roof\":null,\"facade\":null}\n";
}
}
