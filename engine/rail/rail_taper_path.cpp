#include "engine/rail/rail_taper_path.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::rail {

std::vector<RailAlignmentPoint> tapered_offset_path(std::span<const RailAlignmentPoint> centre,
    double offset, double taper_start_metres, double taper_end_metres) {
    if (centre.size() < 2U || !std::isfinite(offset) || !std::isfinite(taper_start_metres) ||
        !std::isfinite(taper_end_metres) || taper_start_metres < 0.0 || taper_end_metres < 0.0) return {};
    std::vector<double> distances(centre.size(), 0.0);
    for (std::size_t i = 0; i < centre.size(); ++i) {
        if (!std::isfinite(centre[i].x) || !std::isfinite(centre[i].z)) return {};
        if (i > 0U) {
            const double length = std::hypot(centre[i].x - centre[i-1U].x, centre[i].z - centre[i-1U].z);
            if (!std::isfinite(length) || length <= 1.0e-8) return {};
            distances[i] = distances[i-1U] + length;
            if (!std::isfinite(distances[i])) return {};
        }
    }
    const double total = distances.back();
    if (taper_start_metres > total || taper_end_metres > total - taper_start_metres) return {};

    // Preserve original vertices, insert taper boundaries, and subdivide only
    // spans inside a taper. 2.9m leaves room for lateral movement on a straight.
    std::vector<double> samples = distances;
    if (taper_start_metres > 0.0) samples.push_back(taper_start_metres);
    if (taper_end_metres > 0.0) samples.push_back(total - taper_end_metres);
    std::sort(samples.begin(), samples.end());
    samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
    std::vector<double> dense{samples.front()};
    for (std::size_t i = 1U; i < samples.size(); ++i) {
        const double a = samples[i-1U], b = samples[i];
        const bool taper = (taper_start_metres > 0.0 && b <= taper_start_metres) ||
            (taper_end_metres > 0.0 && a >= total - taper_end_metres);
        const auto count = taper ? static_cast<std::size_t>(std::ceil((b-a)/2.9)) : 1U;
        for (std::size_t j = 1U; j <= count; ++j)
            dense.push_back(j == count ? b : std::lerp(a, b, static_cast<double>(j)/count));
    }
    std::vector<RailAlignmentPoint> points;
    points.reserve(dense.size());
    std::size_t segment = 1U;
    for (const double s : dense) {
        while (segment + 1U < distances.size() && s > distances[segment]) ++segment;
        const double t = (s-distances[segment-1U])/(distances[segment]-distances[segment-1U]);
        points.push_back({std::lerp(centre[segment-1U].x, centre[segment].x, t),
            std::lerp(centre[segment-1U].z, centre[segment].z, t)});
    }
    const auto direction = [&](std::size_t a, std::size_t b) {
        const double dx = points[b].x-points[a].x, dz = points[b].z-points[a].z;
        const double length = std::hypot(dx, dz);
        return std::array<double, 2U>{length > 1.0e-8 ? dx/length : 0.0,
            length > 1.0e-8 ? dz/length : 0.0};
    };
    const auto smooth = [](double t) { t = std::clamp(t, 0.0, 1.0); return t*t*(3.0-2.0*t); };
    std::vector<RailAlignmentPoint> result;
    result.reserve(points.size());
    for (std::size_t i = 0U; i < points.size(); ++i) {
        const auto prev = i == 0U ? direction(0U, 1U) : direction(i-1U, i);
        const auto next = i+1U == points.size() ? prev : direction(i, i+1U);
        double tx = prev[0]+next[0], tz = prev[1]+next[1];
        const double length = std::hypot(tx, tz);
        if (length <= 1.0e-8) { tx = next[0]; tz = next[1]; }
        else { tx /= length; tz /= length; }
        const double nx = -tz, nz = tx;
        const double denominator = nx * -prev[1] + nz * prev[0];
        double factor = 1.0;
        if (taper_start_metres > 0.0) factor *= smooth(dense[i]/taper_start_metres);
        if (taper_end_metres > 0.0) factor *= smooth((total-dense[i])/taper_end_metres);
        const double local_offset = offset * factor;
        const double miter = std::clamp(local_offset / (std::abs(denominator) > 0.45 ? denominator :
            (denominator < 0.0 ? -0.45 : 0.45)), -std::abs(local_offset)*2.2, std::abs(local_offset)*2.2);
        result.push_back({points[i].x + nx*miter, points[i].z + nz*miter});
    }
    return result;
}

} // namespace metroplex::rail
