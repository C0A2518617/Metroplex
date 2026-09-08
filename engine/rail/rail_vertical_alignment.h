#pragma once
#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace metroplex::rail {
// Flat endpoint tangents keep a ramp from hinging at a level platform.
inline double vertical_alignment_height(double start, double end, double fraction) noexcept {
    const double t=std::clamp(fraction,0.0,1.0);
    return start+(end-start)*t*t*(3.0-2.0*t);
}

// Keep each horizontal segment's endpoints and subdivide without a tiny final
// fragment. The placement, preflight and preview consume the same samples.
template<class Point> std::vector<Point> sample_vertical_alignment_path(std::span<const Point> path) {
    std::vector<Point> result;
    if (path.empty()) return result;
    result.push_back(path.front());
    for (std::size_t i=1;i<path.size();++i) {
        const auto& a=path[i-1]; const auto& b=path[i];
        const auto count=std::clamp(static_cast<unsigned>(std::ceil(std::hypot(b.x-a.x,b.y-a.y)/4.0)),1U,256U);
        for (unsigned j=1;j<=count;++j) {
            const double t=static_cast<double>(j)/count;
            result.push_back({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t});
        }
    }
    return result;
}
template<class Point> std::vector<double> vertical_alignment_heights(std::span<const Point> path,double start,double end) {
    std::vector<double> result(path.size(),0);
    for (std::size_t i=1;i<path.size();++i)
        result[i]=result[i-1]+std::hypot(path[i].x-path[i-1].x,path[i].y-path[i-1].y);
    const double total=result.empty()?0:result.back();
    for (auto& distance:result) distance=vertical_alignment_height(start,end,total>0?distance/total:0);
    return result;
}
}
