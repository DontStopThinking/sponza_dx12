#pragma once

#include <array>

#include "system/mathutils.h"

// TODO(sbalse): Should be in its own file?
struct Input_State
{
    std::array<bool, 256> m_keysDown{};
    bool m_rightMouseDown{false};
    float m_mouseDeltaX{}; // Raw mouse counts accumulated this frame
    float m_mouseDeltaY{};
    float m_mouseWheelNotches{};
};

struct Camera
{
    Vec3 m_position{.m_z = -2.0f}; // Looking down +Z
    Vec3 m_up{.m_y = 1.0f};
    float m_fovYRadians{degToRad(60.0f)}; // How wide the view is vertically. Bigger value = more zoomed out
    float m_nearZ{0.1f};
    float m_farZ{100.0f};
    float m_yawRadians{}; // Rotation around Y (left/right)
    float m_pitchRadians{}; // Rotation around X (up/down)
    float m_moveSpeed{3.0f};
};

void cameraUpdate(Camera& camera, const Input_State& input, float deltaSeconds);
Mat4 cameraViewMat(const Camera& camera);
Mat4 cameraProjectionMat(const Camera& camera, float aspectRatio);
Mat4 cameraViewProjectionMat(const Camera& camera, float aspectRatio);
