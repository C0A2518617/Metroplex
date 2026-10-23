#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace metroplex::graphics {

inline constexpr std::size_t vehicle_headlight_max_vehicles = 16U;
inline constexpr std::size_t vehicle_headlight_max_emitters = 2U * vehicle_headlight_max_vehicles;

// Presentation inputs use the same local +X front and current/previous pose as
// compactActorVertex. Velocity is deliberately absent: reversing a car must
// never swing its headlights around to the rear bumper.
struct VehicleHeadlightPose {
    std::uint64_t stable_id = 0U;
    std::array<double,3> position{}, previous_position{};
    std::array<float,2> yaw_basis{1.F,0.F}, previous_yaw_basis{1.F,0.F};
    float length = 4.3F, width = 1.7F, emitter_height = .58F, opacity = 1.F;
    bool road_vehicle = true;
};

struct VehicleHeadlightEmitter {
    std::array<double,3> position{};
    std::array<float,3> direction{}, color{};
    float range = 32.F, outer_cosine = .9396926F, inner_cosine = .9816272F;
    std::uint64_t stable_id = 0U;
};

struct VehicleHeadlightConfig {
    std::size_t maximum_vehicles = vehicle_headlight_max_vehicles;
    double maximum_distance = 180.0;
};

struct VehicleHeadlightSet {
    std::array<VehicleHeadlightEmitter,vehicle_headlight_max_emitters> emitters{};
    std::size_t count = 0U;
};

// Metre-scale fleet silhouettes from passenger_fleet_profiles,
// commercial_fleet_geometry and liftback_geometry. The third component is the
// headlamp height above the actor's road contact plane, not body height.
[[nodiscard]] inline constexpr std::array<float,3> vehicle_headlight_dimensions_for_style(
    std::uint32_t style) noexcept {
    switch (style) {
    case 0U: return {3.395F,1.475F,.58F};
    case 1U: return {4.600F,1.780F,.58F};
    case 2U: return {3.950F,1.695F,.58F};
    case 3U: return {4.400F,1.695F,.58F};
    case 4U: return {4.695F,1.695F,.78F};
    case 5U: return {5.000F,1.890F,.78F};
    case 6U: return {3.395F,1.475F,.56F};
    default: return {0.F,0.F,0.F};
    }
}

[[nodiscard]] inline constexpr float vehicle_headlight_emitter_height(std::uint8_t style) noexcept {
    return vehicle_headlight_dimensions_for_style(style)[2];
}

[[nodiscard]] inline std::array<float,2> vehicle_headlight_unpack_basis(
    std::uint32_t packed) noexcept {
    return {static_cast<float>(packed & 65535U)*(2.F/65535.F)-1.F,
        static_cast<float>(packed >> 16U)*(2.F/65535.F)-1.F};
}

[[nodiscard]] inline std::array<float,2> vehicle_headlight_interpolate_basis(
    std::array<float,2> previous, std::array<float,2> current, float interpolation) noexcept {
    const float t = std::isfinite(interpolation) ? std::clamp(interpolation,0.F,1.F) : 1.F;
    const float dot = previous[0]*current[0]+previous[1]*current[1];
    std::array<float,2> basis{};
    if (dot < -.95F) {
        const float cross = previous[0]*current[1]-previous[1]*current[0];
        const float sign = cross < 0.F ? -1.F : 1.F;
        const std::array<float,2> midpoint{-previous[1]*sign,previous[0]*sign};
        const auto first = t < .5F ? previous : midpoint;
        const auto second = t < .5F ? midpoint : current;
        const float u = t < .5F ? t*2.F : (t-.5F)*2.F;
        basis = {first[0]+(second[0]-first[0])*u,first[1]+(second[1]-first[1])*u};
    } else {
        basis = {previous[0]+(current[0]-previous[0])*t,
            previous[1]+(current[1]-previous[1])*t};
    }
    const float norm = std::hypot(basis[0],basis[1]);
    return norm > .0001F && std::isfinite(norm) ?
        std::array<float,2>{basis[0]/norm,basis[1]/norm} : std::array<float,2>{1.F,0.F};
}

// Bounded nearest selection uses no heap allocation and does not depend on
// template/group publication order. Each accepted car always keeps both lamps.
[[nodiscard]] inline VehicleHeadlightSet select_vehicle_headlights(
    std::span<const VehicleHeadlightPose> poses, const std::array<double,3>& eye,
    float interpolation, float night_factor, VehicleHeadlightConfig config = {}) noexcept {
    VehicleHeadlightSet result{};
    if (!std::isfinite(night_factor) || night_factor <= .001F ||
        !std::isfinite(config.maximum_distance) || config.maximum_distance <= 0.0 ||
        !std::all_of(eye.begin(),eye.end(),[](double v) { return std::isfinite(v); }))
        return result;
    const auto budget = std::min(config.maximum_vehicles,vehicle_headlight_max_vehicles);
    if (budget == 0U) return result;
    const double t = std::isfinite(interpolation) ? std::clamp(interpolation,0.F,1.F) : 1.F;
    struct Candidate { std::size_t index; double distance_squared; std::array<double,3> position; };
    std::array<Candidate,vehicle_headlight_max_vehicles> nearest{};
    std::size_t count = 0U;
    const double maximum_squared = config.maximum_distance*config.maximum_distance;
    for (std::size_t i=0U; i<poses.size(); ++i) {
        const auto& pose = poses[i];
        if (!pose.road_vehicle || !std::isfinite(pose.opacity) || pose.opacity <= .02F ||
            !std::isfinite(pose.length) || !std::isfinite(pose.width) ||
            !std::isfinite(pose.emitter_height) || pose.length <= 0.F || pose.width <= 0.F ||
            !std::all_of(pose.position.begin(),pose.position.end(),[](double v) { return std::isfinite(v); }) ||
            !std::all_of(pose.previous_position.begin(),pose.previous_position.end(),[](double v) { return std::isfinite(v); }) ||
            !std::all_of(pose.yaw_basis.begin(),pose.yaw_basis.end(),[](float v) { return std::isfinite(v); }) ||
            !std::all_of(pose.previous_yaw_basis.begin(),pose.previous_yaw_basis.end(),[](float v) { return std::isfinite(v); }))
            continue;
        Candidate candidate{i,0.0,{}};
        for (std::size_t axis=0U; axis<3U; ++axis) {
            candidate.position[axis] = pose.previous_position[axis]+
                (pose.position[axis]-pose.previous_position[axis])*t;
            const auto delta = candidate.position[axis]-eye[axis];
            candidate.distance_squared += delta*delta;
        }
        if (!std::isfinite(candidate.distance_squared) || candidate.distance_squared > maximum_squared) continue;
        std::size_t slot = 0U;
        while (slot < count && (nearest[slot].distance_squared < candidate.distance_squared ||
            (nearest[slot].distance_squared == candidate.distance_squared &&
                poses[nearest[slot].index].stable_id <= pose.stable_id))) ++slot;
        if (slot >= budget) continue;
        const auto last = std::min(count,budget-1U);
        for (auto j=last; j>slot; --j) nearest[j] = nearest[j-1U];
        nearest[slot] = candidate;
        count = std::min(count+1U,budget);
    }
    for (std::size_t i=0U; i<count; ++i) {
        const auto& candidate = nearest[i];
        const auto& pose = poses[candidate.index];
        const auto basis = vehicle_headlight_interpolate_basis(
            pose.previous_yaw_basis,pose.yaw_basis,static_cast<float>(t));
        const float front = std::clamp(pose.length,.8F,20.F)*.5F+.12F;
        const float side = std::clamp(pose.width,.5F,4.F)*.33F;
        const float height = std::clamp(pose.emitter_height,.25F,1.5F);
        const float intensity = std::clamp(pose.opacity,0.F,1.F);
        // A modest downward aim and a twenty-degree outer cone form a low
        // beam on the road instead of a luminous volume or full white disk.
        constexpr float pitch = -.075F;
        constexpr float normalizer = 1.F / 1.00280856F;
        for (float sign : {-1.F,1.F}) {
            auto& emitter = result.emitters[result.count++];
            emitter.position = {candidate.position[0]+front*basis[0]-sign*side*basis[1],
                candidate.position[1]+height,
                candidate.position[2]+front*basis[1]+sign*side*basis[0]};
            emitter.direction = {basis[0]*normalizer,pitch*normalizer,basis[1]*normalizer};
            // Stable warm/neutral lamp families stay attached to the vehicle.
            emitter.color = (pose.stable_id & 1U) != 0U ?
                std::array<float,3>{intensity,.91F*intensity,.76F*intensity} :
                std::array<float,3>{.91F*intensity,.95F*intensity,intensity};
            emitter.range = pose.length > 6.F ? 36.F : 32.F;
            emitter.stable_id = pose.stable_id;
        }
    }
    return result;
}

} // namespace metroplex::graphics
