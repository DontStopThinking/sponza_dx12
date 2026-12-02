#pragma once

#include <numbers>

/*
* NOTE(sbalse): Coordinate system used:
* - When looking down an axis towards the origin, a positive rotation about that axis is clockwise.
* - Left-handed: +X right, +Y up, +Z forward (into the screen)
* - Row vectors. Transforms chain from left to right. e.g. model * view * projection
* - Row major matrices
* - Projection depth is in [0, 1] range
*/

struct Vec3
{
    float m_x{};
    float m_y{};
    float m_z{};
};

struct Mat4
{
    float m_m[4][4]{};
};

// Component-wise addition of two vectors
constexpr inline Vec3 operator+(Vec3 a, Vec3 b)
{
    return Vec3 { a.m_x + b.m_x, a.m_y + b.m_y, a.m_z + b.m_z };
}

// Component-wise subtraction of two vectors
constexpr inline Vec3 operator-(Vec3 a, Vec3 b)
{
    return Vec3 { a.m_x - b.m_x, a.m_y - b.m_y, a.m_z - b.m_z };
}

// Scales every component of a Vector by `s`
constexpr inline Vec3 operator*(Vec3 v, float s)
{
    return Vec3 { v.m_x * s, v.m_y * s, v.m_z * s };
}

// Converts an angle from degrees to radians
constexpr inline float degToRad(float d)
{
    return d * (std::numbers::pi_v<float> / 180.0f);
}
