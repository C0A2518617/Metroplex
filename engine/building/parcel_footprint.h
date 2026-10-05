#pragma once

namespace metroplex::building {

// Lightweight geometry shared by infrastructure and parcel systems without
// importing building simulation, which itself depends on rail service state.
struct ParcelFootprint {
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double rotation = 0.0;
};

} // namespace metroplex::building
