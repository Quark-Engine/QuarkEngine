#include "engine/directional_shadow.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace quark
{
    namespace
    {
        constexpr float SHADOW_DISTANCE = 50.0f;
        constexpr float MAX_CASTER_DISTANCE = 500.0f;
        constexpr float MIN_SHADOW_SPAN = 2.0f;
        constexpr float SPAN_STEP = 1.25f;
        constexpr float USED_MAP_PART = 0.9f;
        constexpr float GROUND_MIN_SPAN = 12.0f;
        constexpr float GROUND_MAX_HEIGHT = 2.5f;

        struct SRange
        {
            float m_Min = FLT_MAX;
            float m_Max = -FLT_MAX;

            void Add(const SRange& other)
            {
                m_Min = std::min(m_Min, other.m_Min);
                m_Max = std::max(m_Max, other.m_Max);
            }
            float GetSpan() const
            {
                return m_Max - m_Min;
            }
            float GetCenter() const
            {
                return (m_Min + m_Max) * 0.5f;
            }
        };

        struct SSphere
        {
            Vec3 m_Center = { 0.0f, 0.0f, 0.0f };
            float m_Radius = 0.0f;
        };

        bool IsLargeGround(const BoundingBox& bounds)
        {
            const Vec3 size = bounds.max - bounds.min;
            return std::max(size.x, size.z) > GROUND_MIN_SPAN && size.y < GROUND_MAX_HEIGHT;
        }

        SRange ProjectBounds(const BoundingBox& bounds, const Vec3& axis)
        {
            const Vec3 center = (bounds.min + bounds.max) * 0.5f;
            const Vec3 half = (bounds.max - bounds.min) * 0.5f;
            const float middle = center.dot(axis);
            const float extent = std::fabs(axis.x) * half.x + std::fabs(axis.y) * half.y + std::fabs(axis.z) * half.z;
            return { middle - extent, middle + extent };
        }

        float DistanceToCasters(const Vec3& point, const std::vector<BoundingBox>& vCasters)
        {
            BoundingBox all = vCasters.front();
            for (const BoundingBox& bounds : vCasters)
            {
                all.min = { std::min(all.min.x, bounds.min.x), std::min(all.min.y, bounds.min.y),
                            std::min(all.min.z, bounds.min.z) };
                all.max = { std::max(all.max.x, bounds.max.x), std::max(all.max.y, bounds.max.y),
                            std::max(all.max.z, bounds.max.z) };
            }
            const Vec3 closest = { std::clamp(point.x, all.min.x, all.max.x), std::clamp(point.y, all.min.y, all.max.y),
                                   std::clamp(point.z, all.min.z, all.max.z) };
            return (closest - point).length();
        }

        SSphere BuildViewSphere(const Camera3D& viewer, float aspectRatio, float nearDistance)
        {
            const float farDistance = nearDistance + SHADOW_DISTANCE;
            const float diagonal = std::sqrt(1.0f + aspectRatio * aspectRatio);
            const Vec3 offset = viewer.target - viewer.position;
            const Vec3 forward = offset.length() > 0.000001f ? offset.normalized() : Vec3{ 0.0f, 0.0f, -1.0f };
            SSphere sphere;
            float centerDistance = (nearDistance + farDistance) * 0.5f;
            if (viewer.projection == CAMERA_ORTHOGRAPHIC)
            {
                sphere.m_Radius = std::hypot(viewer.fovy * 0.5f * diagonal, SHADOW_DISTANCE * 0.5f);
            }
            else
            {
                const float slope = diagonal * std::tan(std::clamp(viewer.fovy, 1.0f, 170.0f) * 0.5f * DEG2RAD);
                centerDistance = std::min(centerDistance * (1.0f + slope * slope), farDistance);
                sphere.m_Radius = std::hypot(farDistance - centerDistance, farDistance * slope);
            }
            sphere.m_Center = viewer.position + forward * centerDistance;
            return sphere;
        }

        float RoundSpanUp(float span)
        {
            const float steps = std::ceil(std::log(std::max(span, MIN_SHADOW_SPAN)) / std::log(SPAN_STEP) - 0.001f);
            return std::pow(SPAN_STEP, steps);
        }

        float PlaceCenter(const SRange& casters, float wanted, float usedSpan, float texelSize)
        {
            const float center = casters.GetSpan() <= usedSpan
                ? casters.GetCenter()
                : std::clamp(wanted, casters.m_Min + usedSpan * 0.5f, casters.m_Max - usedSpan * 0.5f);
            return std::floor(center / texelSize + 0.5f) * texelSize;
        }
    } // anonymous

    std::vector<BoundingBox> SelectShadowCasters(const std::vector<BoundingBox>& vBounds)
    {
        float lowestGroundTop = FLT_MAX;
        for (const BoundingBox& bounds : vBounds)
        {
            if (IsLargeGround(bounds))
            {
                lowestGroundTop = std::min(lowestGroundTop, bounds.max.y);
            }
        }

        std::vector<BoundingBox> vCasters;
        vCasters.reserve(vBounds.size());
        for (const BoundingBox& bounds : vBounds)
        {
            if (!IsLargeGround(bounds) || bounds.min.y > lowestGroundTop)
            {
                vCasters.push_back(bounds);
            }
        }
        return vCasters;
    }

    Camera3D FitDirectionalShadowCamera(const Vec3& direction, const Camera3D& viewer, float aspectRatio,
                                        const std::vector<BoundingBox>& vCasters, int mapSize)
    {
        const Vec3 forward = direction.length() > 0.000001f ? direction.normalized() : Vec3{ 0.0f, -1.0f, 0.0f };
        Camera3D camera = {};
        camera.projection = CAMERA_ORTHOGRAPHIC;
        camera.up = std::fabs(forward.y) > 0.98f ? Vec3{ 0.0f, 0.0f, -1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        camera.fovy = MIN_SHADOW_SPAN;
        camera.target = forward;
        if (vCasters.empty())
        {
            return camera;
        }

        const Vec3 right = forward.cross(camera.up).normalized();
        const Vec3 up = right.cross(forward).normalized();
        const SSphere view = BuildViewSphere(viewer, aspectRatio, DistanceToCasters(viewer.position, vCasters));

        SRange horizontal;
        SRange vertical;
        for (const BoundingBox& bounds : vCasters)
        {
            horizontal.Add(ProjectBounds(bounds, right));
            vertical.Add(ProjectBounds(bounds, up));
        }

        const float usedSpan =
            std::min(RoundSpanUp(std::max(horizontal.GetSpan(), vertical.GetSpan())), view.m_Radius * 2.0f);
        const float span = usedSpan / USED_MAP_PART;
        const float texelSize = span / static_cast<float>(std::max(mapSize, 1));
        const float centerX = PlaceCenter(horizontal, view.m_Center.dot(right), usedSpan, texelSize);
        const float centerY = PlaceCenter(vertical, view.m_Center.dot(up), usedSpan, texelSize);

        float nearestCaster = FLT_MAX;
        for (const BoundingBox& bounds : vCasters)
        {
            const SRange x = ProjectBounds(bounds, right);
            const SRange y = ProjectBounds(bounds, up);
            if (x.m_Max >= centerX - span * 0.5f && x.m_Min <= centerX + span * 0.5f &&
                y.m_Max >= centerY - span * 0.5f && y.m_Min <= centerY + span * 0.5f)
            {
                nearestCaster = std::min(nearestCaster, ProjectBounds(bounds, forward).m_Min);
            }
        }
        const float viewDepth = view.m_Center.dot(forward);
        const float depth = nearestCaster == FLT_MAX ? viewDepth - view.m_Radius
                                                     : std::max(nearestCaster - 1.0f, viewDepth - MAX_CASTER_DISTANCE);

        camera.position = right * centerX + up * centerY + forward * depth;
        camera.target = camera.position + forward;
        camera.fovy = span;
        return camera;
    }
} // quark
