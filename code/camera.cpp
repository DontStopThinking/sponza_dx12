#include "camera.h"

Mat4 cameraViewMat(const Camera& camera)
{
    return mat4LookAt(camera.m_position, camera.m_target, camera.m_up);
}

Mat4 cameraProjectionMat(const Camera& camera, float aspectRatio)
{
    return mat4Perspective(camera.m_fovYRadians, aspectRatio, camera.m_nearZ, camera.m_farZ);
}

Mat4 cameraViewProjectionMat(const Camera& camera, float aspectRatio)
{
    return cameraViewMat(camera) * cameraProjectionMat(camera, aspectRatio);
}
