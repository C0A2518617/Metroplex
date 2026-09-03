#include "engine/audio/train_motor_audio.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace metroplex::audio {

TrainMotorAcousticFrame simulate_train_motor_acoustics(
    const TrainMotorAcousticInput& input,
    const TrainMotorAcousticParameters& parameters) noexcept {
    TrainMotorAcousticFrame result{};
    if (!std::isfinite(input.speed_metres_per_second) ||
        !std::isfinite(input.acceleration_metres_per_second_squared) ||
        !std::isfinite(parameters.wheel_radius_metres) ||
        !std::isfinite(parameters.gear_ratio) ||
        !std::isfinite(parameters.motor_pole_pairs) ||
        !std::isfinite(parameters.reference_tone_hz) ||
        !std::isfinite(parameters.maximum_speed_metres_per_second) ||
        parameters.wheel_radius_metres <= 0.0F || parameters.gear_ratio <= 0.0F ||
        parameters.motor_pole_pairs <= 0.0F || parameters.reference_tone_hz <= 0.0F ||
        parameters.maximum_speed_metres_per_second <= 0.0F) {
        return result;
    }

    const float speed = std::max(0.0F, input.speed_metres_per_second);
    const float speed_ratio = std::clamp(
        speed / parameters.maximum_speed_metres_per_second, 0.0F, 1.5F);
    const float wheel_hz = speed /
        (2.0F * std::numbers::pi_v<float> * parameters.wheel_radius_metres);
    const float electrical_hz = wheel_hz * parameters.gear_ratio *
        parameters.motor_pole_pairs;
    const float audible_tone_hz = parameters.reference_tone_hz + electrical_hz;
    result.motor_frequency_ratio = std::clamp(
        audible_tone_hz / parameters.reference_tone_hz, 0.125F, 8.0F);
    result.rolling_frequency_ratio = std::clamp(0.72F + speed_ratio * 1.18F,
        0.5F, 2.5F);
    result.aerodynamic_frequency_ratio = std::clamp(0.76F + speed_ratio * 0.42F,
        0.65F, 1.45F);
    // The supplied Fujikawa recording contains one complete 420 ms impact
    // texture. Pitch its recurrence from travelled distance (roughly one
    // audible bogie/rail event per 5.4 m) rather than treating it as a fixed
    // background loop.
    result.rail_joint_frequency_ratio = std::clamp(
        speed * 0.420F / 5.4F, 0.125F, 3.0F);
    // The long recording already contains natural cadence and spectral motion.
    // Keep its pitch changes modest while the short joint grain supplies the
    // exact speed-linked repetition.
    result.recorded_bed_frequency_ratio = std::clamp(
        0.88F + speed_ratio * 0.22F, 0.84F, 1.18F);

    if (input.dwelling || input.signal_held || speed < 0.05F) return result;

    const float motor_car_scale = std::clamp(
        std::sqrt(static_cast<float>(std::max(input.motor_cars, 1U)) / 6.0F),
        0.35F, 1.5F);
    const float acceleration = input.acceleration_metres_per_second_squared;
    const float traction_effort = std::clamp(acceleration / 1.2F, 0.0F, 1.0F);
    const float regenerative_effort = std::clamp(-acceleration / 1.4F, 0.0F, 1.0F);
    const float coasting_whine = std::clamp(speed_ratio * 0.15F, 0.0F, 0.18F);

    result.traction_gain = std::clamp(
        (coasting_whine + traction_effort * 0.34F) * motor_car_scale,
        0.0F, 0.56F);
    result.regenerative_gain = std::clamp(
        regenerative_effort * (0.12F + 0.30F * std::min(speed_ratio, 1.0F)) *
            motor_car_scale,
        0.0F, 0.50F);
    result.rolling_gain = std::clamp(
        std::pow(std::clamp(speed_ratio, 0.0F, 1.0F), 0.72F) * 0.14F,
        0.0F, 0.14F);
    result.aerodynamic_gain = std::clamp(
        std::pow(std::clamp(speed_ratio, 0.0F, 1.2F), 2.0F) * 0.065F,
        0.0F, 0.09F);
    result.rail_joint_gain = std::clamp(
        std::pow(std::clamp(speed_ratio, 0.0F, 1.0F), 0.58F) * 0.24F,
        0.0F, 0.24F);
    const float recorded_running = std::clamp(
        std::pow(std::clamp(speed_ratio, 0.0F, 1.0F), 0.52F) * 0.34F,
        0.0F, 0.34F);
    result.recorded_running_gain = recorded_running *
        (input.on_bridge ? 0.42F : 1.0F);
    result.recorded_bridge_gain = input.on_bridge ? std::clamp(
        std::pow(std::clamp(speed_ratio, 0.0F, 1.0F), 0.48F) * 0.40F,
        0.0F, 0.40F) : 0.0F;
    return result;
}

} // namespace metroplex::audio
