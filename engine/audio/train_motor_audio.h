#pragma once

#include <cstdint>

namespace metroplex::audio {

struct TrainMotorAcousticParameters {
    float wheel_radius_metres = 0.43F;
    float gear_ratio = 6.31F;
    float motor_pole_pairs = 2.0F;
    float reference_tone_hz = 55.0F;
    float maximum_speed_metres_per_second = 33.3333F;
};

struct TrainMotorAcousticInput {
    float speed_metres_per_second = 0.0F;
    float acceleration_metres_per_second_squared = 0.0F;
    std::uint32_t motor_cars = 1U;
    bool dwelling = false;
    bool signal_held = false;
    bool on_bridge = false;
};

struct TrainMotorAcousticFrame {
    float motor_frequency_ratio = 1.0F;
    float rolling_frequency_ratio = 1.0F;
    float aerodynamic_frequency_ratio = 1.0F;
    float rail_joint_frequency_ratio = 1.0F;
    float recorded_bed_frequency_ratio = 1.0F;
    float traction_gain = 0.0F;
    float regenerative_gain = 0.0F;
    float rolling_gain = 0.0F;
    float aerodynamic_gain = 0.0F;
    float rail_joint_gain = 0.0F;
    float recorded_running_gain = 0.0F;
    float recorded_bridge_gain = 0.0F;
};

[[nodiscard]] TrainMotorAcousticFrame simulate_train_motor_acoustics(
    const TrainMotorAcousticInput& input,
    const TrainMotorAcousticParameters& parameters = {}) noexcept;

} // namespace metroplex::audio
