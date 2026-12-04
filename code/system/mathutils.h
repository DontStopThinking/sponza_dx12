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

constexpr Vec3 WORLD_UP{0.0f, 1.0f, 0.0f};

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

// Builds a view matrix for a camera at position `eye` looking towards `target`, with `up` as the up direction.
Mat4 mat4LookAt(Vec3 eye, Vec3 target, Vec3 up);
// Builds a perspective projection from a vertical FOV, width/height aspect ratio and near/far planes.
Mat4 mat4Perspective(float fovYRadians, float aspectRatio, float nearZ, float farZ);
// Combines two transforms such that `a` is applied first, then `b`
Mat4 operator*(const Mat4& a, const Mat4& b);
// Builds a matrix that rotates points about the +Z axis by `radians`
Mat4 mat4RotationZ(float radians);
