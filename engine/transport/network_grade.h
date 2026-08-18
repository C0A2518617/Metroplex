#pragma once

namespace metroplex::transport {

// Cities-style construction rule: the guide and validity check use the
// average grade between the placed endpoints. 19.8% remains valid, matching
// the familiar network-building behaviour across roads and rail.
inline constexpr double network_maximum_average_grade = 0.20;

} // namespace metroplex::transport
