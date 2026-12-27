#ifndef __ENGINE_FRUSTUM_H__
#define __ENGINE_FRUSTUM_H__

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace quark
{
    struct SFrustumPlane
    {
        Vec3 m_Normal = { 0.0f, 1.0f, 0.0f };
        float m_Distance = 0.0f;

        float SignedDistance(const Vec3& point) const
        {
            return m_Normal.dot(point) + m_Distance;
        }
    };

    struct SFrustum
    {
        std::array<SFrustumPlane, 6> m_aPlanes{};
        bool m_Valid = false;
    };

    inline SFrustumPlane MakeFrustumPlane(const Vec3& pointOnPlane, const Vec3& inwardNormal)
    {
        SFrustumPlane plane;
        const float len = inwardNormal.length();
        if (len > 1e-6f)
        {
            plane.m_Normal = inwardNormal * (1.0f / len);
        }
        else
        {
            plane.m_Normal = { 0.0f, 1.0f, 0.0f };
        }
        plane.m_Distance = -plane.m_Normal.dot(pointOnPlane);
        return plane;
    }

    inline SFrustum BuildCameraFrustum(const Camera3D& camera, float aspectRatio, float nearPlane = 0.01f,
                                       float farPlane = 1000.0f)
    {
        SFrustum frustum;

        const Vec3 forwardVec = camera.target - camera.position;
        if (forwardVec.length() <= 1e-6f || camera.up.length() <= 1e-6f)
        {
            return frustum;
        }

        const Vec3 forward = forwardVec.normalized();
        const Vec3 rightVec = forward.cross(camera.up);
        if (rightVec.length() <= 1e-6f)
        {
            return frustum;
        }

        const Vec3 right = rightVec.normalized();
        const Vec3 up = right.cross(forward).normalized();
        const float safeAspect = std::max(aspectRatio, 0.01f);
        const float safeNear = std::max(nearPlane, 0.001f);
        const float safeFar = std::max(farPlane, safeNear + 1.0f);

        const Vec3 nearCenter = camera.position + forward * safeNear;
        const Vec3 farCenter = camera.position + forward * safeFar;

        frustum.m_aPlanes[0] = MakeFrustumPlane(nearCenter, forward);
        frustum.m_aPlanes[1] = MakeFrustumPlane(farCenter, forward * -1.0f);

        if (camera.projection == CAMERA_ORTHOGRAPHIC)
        {
            const float halfH = std::max(camera.fovy * 0.5f, 0.01f);
            const float halfW = halfH * safeAspect;

            frustum.m_aPlanes[2] = MakeFrustumPlane(camera.position - right * halfW, right);
            frustum.m_aPlanes[3] = MakeFrustumPlane(camera.position + right * halfW, right * -1.0f);
            frustum.m_aPlanes[4] = MakeFrustumPlane(camera.position - up * halfH, up);
            frustum.m_aPlanes[5] = MakeFrustumPlane(camera.position + up * halfH, up * -1.0f);
        }
        else
        {
            const float halfFovRad = std::clamp(camera.fovy, 1.0f, 179.0f) * 0.5f * DEG2RAD;
            const float halfFarH = safeFar * std::tan(halfFovRad);
            const float halfFarW = halfFarH * safeAspect;

            const Vec3 farVec = forward * safeFar;

            const Vec3 leftNormal = (farVec - right * halfFarW).cross(up);
            const Vec3 rightNormal = up.cross(farVec + right * halfFarW);
            const Vec3 topNormal = (farVec + up * halfFarH).cross(right);
            const Vec3 bottomNormal = right.cross(farVec - up * halfFarH);

            frustum.m_aPlanes[2] = MakeFrustumPlane(camera.position, leftNormal);
            frustum.m_aPlanes[3] = MakeFrustumPlane(camera.position, rightNormal);
            frustum.m_aPlanes[4] = MakeFrustumPlane(camera.position, bottomNormal);
            frustum.m_aPlanes[5] = MakeFrustumPlane(camera.position, topNormal);
        }

        frustum.m_Valid = true;
        return frustum;
    }

    inline bool IntersectsAabb(const SFrustum& frustum, const BoundingBox& bounds)
    {
        if (!frustum.m_Valid)
        {
            return true;
        }

        for (const SFrustumPlane& plane : frustum.m_aPlanes)
        {
            const Vec3 positiveVertex = { plane.m_Normal.x >= 0.0f ? bounds.max.x : bounds.min.x,
                                          plane.m_Normal.y >= 0.0f ? bounds.max.y : bounds.min.y,
                                          plane.m_Normal.z >= 0.0f ? bounds.max.z : bounds.min.z };
            if (plane.SignedDistance(positiveVertex) < 0.0f)
            {
                return false;
            }
        }
        return true;
    }

    inline BoundingBox BoundsOfCorners(const std::array<Vec3, 4>& aCorners)
    {
        BoundingBox bounds = { aCorners[0], aCorners[0] };
        for (const Vec3& corner : aCorners)
        {
            bounds.min = { std::min(bounds.min.x, corner.x), std::min(bounds.min.y, corner.y),
                           std::min(bounds.min.z, corner.z) };
            bounds.max = { std::max(bounds.max.x, corner.x), std::max(bounds.max.y, corner.y),
                           std::max(bounds.max.z, corner.z) };
        }
        return bounds;
    }
} // quark

#endif // __ENGINE_FRUSTUM_H__
