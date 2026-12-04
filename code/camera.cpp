#include "camera.h"

#include <algorithm>
#include <cmath>

// Returns the unit vector the camera is looking along.
static Vec3 cameraForward(const Camera& camera)
{
    const float sinPitch = std::sinf(camera.m_pitchRadians);
    const float cosPitch = std::cosf(camera.m_pitchRadians);
    const float sinYaw = std::sinf(camera.m_yawRadians);
    const float cosYaw = std::cosf(camera.m_yawRadians);

    return Vec3
    {
        .m_x = cosPitch * sinYaw,
        .m_y = sinPitch,
        .m_z = cosPitch * cosYaw
    };
}

// Returns the unit vector pointing to the camera's right.
static Vec3 cameraRight(const Camera& camera)
{
    const float sinYaw = std::sinf(camera.m_yawRadians);
    const float cosYaw = std::cosf(camera.m_yawRadians);

    return Vec3
    {
        .m_x = cosYaw,
        .m_y = 0.0f,
        .m_z = -sinYaw
    };
}

constexpr float MOUSE_SENSITIVITY = 0.0025f;
constexpr float PITCH_LIMIT = degToRad(89.0f);

void cameraUpdate(Camera& camera, const Input_State& input, float deltaSeconds)
{
    if (!input.m_rightMouseDown)
    {
        return;
    }

    camera.m_yawRadians += input.m_mouseDeltaX * MOUSE_SENSITIVITY;
    camera.m_pitchRadians -= input.m_mouseDeltaY * MOUSE_SENSITIVITY;
    camera.m_pitchRadians = std::clamp(camera.m_pitchRadians, -PITCH_LIMIT, PITCH_LIMIT);

    if (input.m_mouseWheelNotches != 0.0f)
    {
        camera.m_moveSpeed *= std::pow(1.2f, input.m_mouseWheelNotches);
        camera.m_moveSpeed = std::clamp(camera.m_moveSpeed, 0.1f, 100.0f);
    }

    const Vec3 forward = cameraForward(camera);
    const Vec3 right = cameraRight(camera);

    Vec3 move = {};
    if (input.m_keysDown['W'])
    {
        move = move + forward;
    }
    if (input.m_keysDown['A'])
    {
        move = move - right;
    }
    if (input.m_keysDown['S'])
    {
        move = move - forward;
    }
    if (input.m_keysDown['D'])
    {
        move = move + right;
    }
    if (input.m_keysDown['Q'])
    {
        move = move - WORLD_UP;
    }
    if (input.m_keysDown['E'])
    {
        move = move + WORLD_UP;
    }

    camera.m_position = camera.m_position + move * (camera.m_moveSpeed * deltaSeconds);
}

Mat4 cameraViewMat(const Camera& camera)
{
    const Vec3 target = camera.m_position + cameraForward(camera);
    return mat4LookAt(camera.m_position, target, camera.m_up);
}

Mat4 cameraProjectionMat(const Camera& camera, float aspectRatio)
{
    return mat4Perspective(camera.m_fovYRadians, aspectRatio, camera.m_nearZ, camera.m_farZ);
}

Mat4 cameraViewProjectionMat(const Camera& camera, float aspectRatio)
{
    return cameraViewMat(camera) * cameraProjectionMat(camera, aspectRatio);
}
