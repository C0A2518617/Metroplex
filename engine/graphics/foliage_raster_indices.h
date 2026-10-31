#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace metroplex::graphics {
// Only for opaque/cutout foliage drawn with CullNone and depth writes. The
// source keeps both windings for authoring/LOD tools. A single GPU triangle
// already covers both faces; retain the original vertices, attributes and
// first triangle order. Distinct vertex IDs are never welded.
inline std::vector<std::uint32_t> foliage_raster_indices(std::span<const std::uint32_t> source) {
    std::set<std::array<std::uint32_t,3>> seen;
    std::vector<std::uint32_t> result;result.reserve(source.size());
    for(std::size_t i=0;i+2<source.size();i+=3) {
        std::array<std::uint32_t,3> triangle{source[i],source[i+1],source[i+2]};
        auto key=triangle;std::sort(key.begin(),key.end());
        if(seen.insert(key).second)result.insert(result.end(),triangle.begin(),triangle.end());
    }
    return result;
}
}
