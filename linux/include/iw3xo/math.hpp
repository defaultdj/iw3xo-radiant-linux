#pragma once

#include <array>
#include <cstdint>

namespace iw3xo::math {

using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;
using Mat3 = std::array<float, 9>; // row-major 3x3
using Quat = Vec4;                 // x, y, z, w

struct Orientation {
    Mat3 axis{};
    Vec3 origin{};
};

constexpr float pi = 3.14159265358979323846F;

[[nodiscard]] float radians(float degrees);
[[nodiscard]] float degrees(float radians);
[[nodiscard]] float dot(const Vec3& left, const Vec3& right);
[[nodiscard]] float length_squared(const Vec3& value);
[[nodiscard]] float length(const Vec3& value);
[[nodiscard]] float distance_squared(const Vec3& left, const Vec3& right);
[[nodiscard]] float distance(const Vec3& left, const Vec3& right);
[[nodiscard]] Vec3 cross(const Vec3& left, const Vec3& right);
float normalize(Vec3& value); // returns the original length; zero stays zero
[[nodiscard]] Vec3 normalized(Vec3 value);
void fast_normalize(Vec3& value);

[[nodiscard]] Vec3 rotate(const Vec3& point, const Mat3& matrix);
[[nodiscard]] Vec3 rotate(const Vec3& point, const Quat& quaternion);
[[nodiscard]] Mat3 multiply(const Mat3& left, const Mat3& right);
[[nodiscard]] Quat axis_to_quaternion(const Mat3& axis);
[[nodiscard]] Mat3 quaternion_to_axis(const Quat& quaternion);

Vec3 orientation_direction(const Orientation& orientation, const Vec3& direction);
Vec3 orientation_position(const Orientation& orientation, const Vec3& position,
                          float scale = 1.0F);
[[nodiscard]] Orientation concatenate(const Orientation& first,
                                      const Orientation& second);

void angle_vectors(const Vec3& angles, Vec3* forward = nullptr, Vec3* right = nullptr,
                   Vec3* up = nullptr);
[[nodiscard]] Vec3 vector_to_angles(const Vec3& value);

[[nodiscard]] std::uint8_t pack_float(float value);
[[nodiscard]] float unpack_float(std::uint8_t value);
[[nodiscard]] std::array<std::uint8_t, 4> pack_vertex_color(const Vec4& color);

} // namespace iw3xo::math
