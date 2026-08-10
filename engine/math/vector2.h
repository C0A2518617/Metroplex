#pragma once

#include <concepts>

namespace metroplex::math {

template <std::floating_point T>
struct Vector2 {
    T x{};
    T y{};

    constexpr Vector2 operator+(const Vector2& other) const noexcept { return {x + other.x, y + other.y}; }
    constexpr Vector2 operator-(const Vector2& other) const noexcept { return {x - other.x, y - other.y}; }
    constexpr Vector2 operator*(T scalar) const noexcept { return {x * scalar, y * scalar}; }
    constexpr T dot(const Vector2& other) const noexcept { return x * other.x + y * other.y; }
};

} // namespace metroplex::math
