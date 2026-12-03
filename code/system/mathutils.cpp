#include "system/mathutils.h"

#include <bit>

#include <DirectXMath.h>

static_assert(sizeof(Mat4) == sizeof(DirectX::XMFLOAT4X4));

static DirectX::XMMATRIX toDXMath(const Mat4& m)
{
    const DirectX::XMFLOAT4X4 f = std::bit_cast<DirectX::XMFLOAT4X4>(m);
    return DirectX::XMLoadFloat4x4(&f);
}

static DirectX::XMVECTOR toDXMath(const Vec3& v)
{
    const DirectX::XMFLOAT3 f{ v.m_x, v.m_y, v.m_z };
    return DirectX::XMLoadFloat3(&f);
}

static Mat4 fromDXMath(DirectX::FXMMATRIX m)
{
    DirectX::XMFLOAT4X4 f;
    DirectX::XMStoreFloat4x4(&f, m);
    return std::bit_cast<Mat4>(f);
}

Mat4 mat4LookAt(Vec3 eye, Vec3 target, Vec3 up)
{
    const auto result = DirectX::XMMatrixLookAtLH(toDXMath(eye), toDXMath(target), toDXMath(up));
    return fromDXMath(result);
}

Mat4 mat4Perspective(float fovYRadians, float aspectRatio, float nearZ, float farZ)
{
    return fromDXMath(DirectX::XMMatrixPerspectiveFovLH(fovYRadians, aspectRatio, nearZ, farZ));
}

Mat4 operator*(const Mat4& a, const Mat4& b)
{
    return fromDXMath(DirectX::XMMatrixMultiply(toDXMath(a), toDXMath(b)));
}

Mat4 mat4RotationZ(float radians)
{
    return fromDXMath(DirectX::XMMatrixRotationZ(radians));
}
