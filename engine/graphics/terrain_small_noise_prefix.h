#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
struct TerrainSmallNoisePrefixPolicy {
    static constexpr unsigned extent=1024;
    static constexpr float spacing=1.F;
    static constexpr std::uint64_t allocation_bytes=std::uint64_t(extent)*extent*16U;
    std::array<float,2> origin{};
    std::uint64_t seed=0;
    bool ready=false;
    bool filling=false;
    unsigned next_row=0;
    static constexpr unsigned rows_per_frame=128;
    bool needs_fill(double x,double z,std::uint64_t next_seed) const {
        if(!std::isfinite(x)||!std::isfinite(z))return false;
        // Keep the in-flight origin stable even as the camera moves. A seed
        // change invalidates already generated rows and starts a new build.
        if (filling) return seed != next_seed;
        return !ready || seed!=next_seed || std::abs(x-(origin[0]+extent*.5))>256. ||
            std::abs(z-(origin[1]+extent*.5))>256.;
    }
    void begin_fill(double x,double z,std::uint64_t next_seed) {
        ready=false;filling=true;next_row=0;seed=next_seed;
        origin={float(std::floor(x/128.)*128.-extent*.5),float(std::floor(z/128.)*128.-extent*.5)};
    }
    [[nodiscard]] unsigned fill_end() const noexcept {
        return filling ? std::min(extent, next_row+rows_per_frame) : next_row;
    }
    void complete_rows(unsigned end) noexcept {
        if (!filling || end != fill_end() || end <= next_row) return;
        next_row=end;
        if (next_row==extent) { filling=false; ready=true; }
    }
};
}
