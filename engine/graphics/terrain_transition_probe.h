#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace metroplex::graphics {

// A deterministic camera-only diagnostic for terrain residency transitions.
// The probe starts when the first valid ground frame is observed. It never
// changes simulation or save state and requests no more than 23 readbacks.
struct TerrainTransitionPose {
    double center_x = 0.0;
    double center_z = 0.0;
    double world_height = 0.0;
    std::string_view phase = "near";
};

class TerrainTransitionProbe {
public:
    static constexpr std::uint64_t duration_frames = 780U;
    static constexpr std::array<std::uint64_t,23U> capture_frames{{
        0U,1U,2U,4U,8U,16U,32U,64U,96U,120U,150U,180U,
        210U,240U,300U,360U,420U,480U,540U,600U,660U,720U,780U}};

    TerrainTransitionProbe(double shore_x, double shore_z, double near_height,
        double edge_x = 66559.0, double edge_z = -6184.0) noexcept
        : shore_x_(shore_x), shore_z_(shore_z),
          near_height_(std::max(near_height, 2.0)), edge_x_(edge_x), edge_z_(edge_z) {}

    [[nodiscard]] TerrainTransitionPose pose(std::uint64_t frame) const noexcept {
        frame = std::min(frame,duration_frames);
        if(frame<=120U) return {shore_x_,shore_z_,
            lerp(near_height_,far_height(),smooth(frame/120.0)),"shore-zoom-out"};
        if(frame<=240U) return {shore_x_,shore_z_,
            lerp(far_height(),near_height_,smooth((frame-120U)/120.0)),"shore-zoom-in"};
        if(frame<=420U) {
            const auto t=smooth((frame-240U)/180.0);
            return {lerp(shore_x_,edge_x_,t),lerp(shore_z_,edge_z_,t),
                lerp(near_height_,far_height(),std::sin(t*3.14159265358979323846)*.35),
                "travel-to-edge"};
        }
        if(frame<=540U) return {edge_x_,edge_z_,near_height_,"edge"};
        const auto t=smooth((frame-540U)/240.0);
        return {lerp(edge_x_,shore_x_,t),lerp(edge_z_,shore_z_,t),near_height_,
            "return-to-shore"};
    }

    [[nodiscard]] bool capture_due(std::uint64_t frame,
        std::size_t next_capture) const noexcept {
        return next_capture<capture_frames.size() && frame>=capture_frames[next_capture];
    }

    [[nodiscard]] static constexpr std::size_t capture_count() noexcept {
        return capture_frames.size();
    }

private:
    [[nodiscard]] double far_height() const noexcept {
        return std::clamp(near_height_*6.0,600.0,6000.0);
    }
    [[nodiscard]] static double lerp(double a,double b,double t) noexcept {
        return a+(b-a)*std::clamp(t,0.0,1.0);
    }
    [[nodiscard]] static double smooth(double t) noexcept {
        t=std::clamp(t,0.0,1.0);return t*t*(3.0-2.0*t);
    }

    double shore_x_=0.0,shore_z_=0.0,near_height_=150.0;
    double edge_x_=66559.0,edge_z_=-6184.0;
};

static_assert(TerrainTransitionProbe::capture_frames.size()<=24U);

} // namespace metroplex::graphics
