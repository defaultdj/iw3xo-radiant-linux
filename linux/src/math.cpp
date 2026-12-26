#include "iw3xo/math.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace iw3xo::math {
namespace {

float clamp_unit(float value) {
    return std::clamp(value, 0.0F, 1.0F);
}

float inverse_square_root(float value) {
    if (value <= 0.0F) {
        return 0.0F;
    }
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    bits = 0x5f3759dfU - (bits >> 1U);
    float result = 0.0F;
    std::memcpy(&result, &bits, sizeof(result));
    const float half = value * 0.5F;
    result *= 1.5F - half * result * result;
    return result;
}

} // namespace

float radians(float value) { return value * pi / 180.0F; }
float degrees(float value) { return value * 180.0F / pi; }

float dot(const Vec3& left, const Vec3& right) {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

float length_squared(const Vec3& value) { return dot(value, value); }
float length(const Vec3& value) { return std::sqrt(length_squared(value)); }

float distance_squared(const Vec3& left, const Vec3& right) {
    return length_squared(Vec3{left[0] - right[0], left[1] - right[1],
                               left[2] - right[2]});
}

float distance(const Vec3& left, const Vec3& right) {
    return std::sqrt(distance_squared(left, right));
}

Vec3 cross(const Vec3& left, const Vec3& right) {
    return Vec3{left[1] * right[2] - left[2] * right[1],
                left[2] * right[0] - left[0] * right[2],
                left[0] * right[1] - left[1] * right[0]};
}

float normalize(Vec3& value) {
    const float original_length = length(value);
    if (original_length > 0.0F) {
        const float inverse = 1.0F / original_length;
        for (float& component : value) component *= inverse;
    }
    return original_length;
}

Vec3 normalized(Vec3 value) {
    static_cast<void>(normalize(value));
    return value;
}

void fast_normalize(Vec3& value) {
    const float inverse = inverse_square_root(length_squared(value));
    if (inverse == 0.0F) {
        value = Vec3{};
        return;
    }
    for (float& component : value) component *= inverse;
}

Vec3 rotate(const Vec3& point, const Mat3& matrix) {
    return Vec3{matrix[0] * point[0] + matrix[1] * point[1] + matrix[2] * point[2],
                matrix[3] * point[0] + matrix[4] * point[1] + matrix[5] * point[2],
                matrix[6] * point[0] + matrix[7] * point[1] + matrix[8] * point[2]};
}

Vec3 rotate(const Vec3& point, const Quat& quaternion) {
    const float t2 = quaternion[3] * quaternion[0];
    const float t3 = quaternion[3] * quaternion[1];
    const float t4 = quaternion[3] * quaternion[2];
    const float t5 = -quaternion[0] * quaternion[0];
    const float t6 = quaternion[0] * quaternion[1];
    const float t7 = quaternion[0] * quaternion[2];
    const float t8 = -quaternion[1] * quaternion[1];
    const float t9 = quaternion[1] * quaternion[2];
    const float t10 = -quaternion[2] * quaternion[2];
    return Vec3{((t8 + t10) * point[0] + (t6 - t4) * point[1] +
                 (t3 + t7) * point[2]) * 2.0F + point[0],
                ((t4 + t6) * point[0] + (t5 + t10) * point[1] +
                 (t9 - t2) * point[2]) * 2.0F + point[1],
                ((t7 - t3) * point[0] + (t2 + t9) * point[1] +
                 (t5 + t8) * point[2]) * 2.0F + point[2]};
}

Mat3 multiply(const Mat3& left, const Mat3& right) {
    Mat3 result{};
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t column = 0; column < 3; ++column) {
            for (std::size_t index = 0; index < 3; ++index) {
                result[row * 3 + column] +=
                    left[row * 3 + index] * right[index * 3 + column];
            }
        }
    }
    return result;
}

Quat axis_to_quaternion(const Mat3& axis) {
    Quat result{};
    const float trace = axis[0] + axis[4] + axis[8];
    if (trace > 0.0F) {
        const float scale = std::sqrt(trace + 1.0F) * 2.0F;
        result = Quat{(axis[7] - axis[5]) / scale, (axis[2] - axis[6]) / scale,
                      (axis[3] - axis[1]) / scale, 0.25F * scale};
    } else if (axis[0] > axis[4] && axis[0] > axis[8]) {
        const float scale = std::sqrt(1.0F + axis[0] - axis[4] - axis[8]) * 2.0F;
        result = Quat{0.25F * scale, (axis[1] + axis[3]) / scale,
                      (axis[2] + axis[6]) / scale, (axis[7] - axis[5]) / scale};
    } else if (axis[4] > axis[8]) {
        const float scale = std::sqrt(1.0F + axis[4] - axis[0] - axis[8]) * 2.0F;
        result = Quat{(axis[1] + axis[3]) / scale, 0.25F * scale,
                      (axis[5] + axis[7]) / scale, (axis[2] - axis[6]) / scale};
    } else {
        const float scale = std::sqrt(1.0F + axis[8] - axis[0] - axis[4]) * 2.0F;
        result = Quat{(axis[2] + axis[6]) / scale, (axis[5] + axis[7]) / scale,
                      0.25F * scale, (axis[3] - axis[1]) / scale};
    }
    const float magnitude = std::sqrt(result[0] * result[0] + result[1] * result[1] +
                                      result[2] * result[2] + result[3] * result[3]);
    if (magnitude > 0.0F) {
        for (float& component : result) component /= magnitude;
    }
    return result;
}

Mat3 quaternion_to_axis(const Quat& quaternion) {
    const float x = quaternion[0];
    const float y = quaternion[1];
    const float z = quaternion[2];
    const float w = quaternion[3];
    return Mat3{1.0F - 2.0F * (y * y + z * z), 2.0F * (x * y - z * w),
                2.0F * (x * z + y * w), 2.0F * (x * y + z * w),
                1.0F - 2.0F * (x * x + z * z), 2.0F * (y * z - x * w),
                2.0F * (x * z - y * w), 2.0F * (y * z + x * w),
                1.0F - 2.0F * (x * x + y * y)};
}

Vec3 orientation_direction(const Orientation& orientation, const Vec3& direction) {
    return Vec3{direction[0] * orientation.axis[0] + direction[1] * orientation.axis[3] +
                    direction[2] * orientation.axis[6],
                direction[0] * orientation.axis[1] + direction[1] * orientation.axis[4] +
                    direction[2] * orientation.axis[7],
                direction[0] * orientation.axis[2] + direction[1] * orientation.axis[5] +
                    direction[2] * orientation.axis[8]};
}

Vec3 orientation_position(const Orientation& orientation, const Vec3& position,
                          float scale) {
    const Vec3 transformed = orientation_direction(orientation,
                                                   Vec3{position[0] * scale,
                                                        position[1] * scale,
                                                        position[2] * scale});
    return Vec3{transformed[0] + orientation.origin[0],
                transformed[1] + orientation.origin[1],
                transformed[2] + orientation.origin[2]};
}

Orientation concatenate(const Orientation& first, const Orientation& second) {
    Orientation result;
    result.axis = multiply(first.axis, second.axis);
    result.origin = orientation_position(second, first.origin);
    return result;
}

void angle_vectors(const Vec3& angles, Vec3* forward, Vec3* right, Vec3* up) {
    const float sy = std::sin(radians(angles[1]));
    const float cy = std::cos(radians(angles[1]));
    const float sp = std::sin(radians(angles[0]));
    const float cp = std::cos(radians(angles[0]));
    const float sr = std::sin(radians(angles[2]));
    const float cr = std::cos(radians(angles[2]));

    if (forward != nullptr) {
        *forward = Vec3{cp * cy, cp * sy, -sp};
    }
    if (right != nullptr) {
        *right = Vec3{-sr * sp * cy + cr * sy, -sr * sp * sy - cr * cy,
                      -sr * cp};
    }
    if (up != nullptr) {
        *up = Vec3{cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp};
    }
}

Vec3 vector_to_angles(const Vec3& value) {
    float yaw = 0.0F;
    float pitch = 0.0F;
    if (value[1] == 0.0F && value[0] == 0.0F) {
        pitch = value[2] > 0.0F ? 90.0F : 270.0F;
    } else {
        if (value[0] != 0.0F) {
            yaw = degrees(std::atan2(value[1], value[0]));
        } else {
            yaw = value[1] > 0.0F ? 90.0F : 270.0F;
        }
        if (yaw < 0.0F) yaw += 360.0F;
        const float forward = std::sqrt(value[0] * value[0] + value[1] * value[1]);
        pitch = degrees(std::atan2(value[2], forward));
        if (pitch < 0.0F) pitch += 360.0F;
    }
    return Vec3{-pitch, yaw, 0.0F};
}

std::uint8_t pack_float(float value) {
    if (std::isnan(value) || value <= 0.0F) {
        return 0;
    }
    if (value >= 1.0F) {
        return 255;
    }
    const int packed = static_cast<int>(static_cast<double>(value) * 255.0 +
                                        9.313225746154785e-10);
    return static_cast<std::uint8_t>(std::clamp(packed, 0, 255));
}

float unpack_float(std::uint8_t value) {
    return static_cast<float>(value) / 255.0F;
}

std::array<std::uint8_t, 4> pack_vertex_color(const Vec4& color) {
    return std::array<std::uint8_t, 4>{pack_float(clamp_unit(color[2])),
                                       pack_float(clamp_unit(color[1])),
                                       pack_float(clamp_unit(color[0])),
                                       pack_float(clamp_unit(color[3]))};
}

} // namespace iw3xo::math
