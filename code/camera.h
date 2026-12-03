#pragma once

#include "system/mathutils.h"

struct Camera
{
    Vec3 m_position{.m_z = -2.0f}; // Looking down +Z
    Vec3 m_target{};
    Vec3 m_up{0.0f, 1.0f, 0.0f};
    float m_fovYRadians{degToRad(60.0f)}; // How wide the view is vertically. Bigger = more zoomed out
    float m_nearZ{0.1f};
    float m_farZ{100.0f};
};

Mat4 cameraViewMat(const Camera& camera);
Mat4 cameraProjectionMat(const Camera& camera, float aspectRatio);
Mat4 cameraViewProjectionMat(const Camera& camera, float aspectRatio);
