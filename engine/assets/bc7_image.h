#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace metroplex::assets {
// Offline texconv output only: a single 2D BC7 sRGB image with a full mip chain.
// Reject truncated, oversized, array and legacy DDS files before allocation.
inline bool load_bc7_image(const std::filesystem::path& path, std::uint32_t width,
    std::uint32_t height, std::uint32_t mip_count,
    std::vector<std::vector<std::byte>>& output) {
    std::ifstream file(path, std::ios::binary);
    std::uint32_t h[37]{};
    if (!file.read(reinterpret_cast<char*>(h), sizeof(h)) || h[0]!=0x20534444U ||
        h[1]!=124U || h[3]!=height || h[4]!=width || h[7]!=mip_count ||
        h[19]!=32U || h[21]!=0x30315844U || h[32]!=99U || h[33]!=3U ||
        h[34]!=0U || h[35]!=1U || width==0U || height==0U ||
        width>4096U || height>4096U || mip_count>13U) return false;
    std::vector<std::vector<std::byte>> result;
    for (std::uint32_t mip=0; mip<mip_count; ++mip) {
        const auto size=static_cast<std::size_t>((width+3U)/4U)*((height+3U)/4U)*16U;
        auto& bytes=result.emplace_back(size);
        if (!file.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size))) return false;
        width=width>1U ? width/2U : 1U;
        height=height>1U ? height/2U : 1U;
    }
    if (width!=1U || height!=1U || file.peek()!=std::char_traits<char>::eof()) return false;
    output=std::move(result);
    return true;
}
}
