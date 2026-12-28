#include "editor/editor_light_gizmos.h"

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "engine/transform.h"
#include "entity.h"
#include "lighting.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace
{
    constexpr int CIRCLE_SEGMENTS = 48;
    constexpr int DIRECTIONAL_RAYS = 8;
    constexpr int SPOT_EDGES = 4;
    constexpr float DIRECTIONAL_SCREEN_RADIUS = 0.045f;
    constexpr float DIRECTIONAL_RAY_LENGTH = 4.0f;
    constexpr float MAX_SPOT_ANGLE = 89.0f;
    constexpr Color LIGHT_COLOR = { 255, 235, 140, 255 };

    struct SRing
    {
        Vec3 m_Center;
        Vec3 m_Right;
        Vec3 m_Up;
        float m_Radius = 0.0f;

        Vec3 PointAt(int index, int count) const
        {
            const float angle = static_cast<float>(index) * 2.0f * PI / static_cast<float>(count);
            return m_Center + (m_Right * std::cos(angle) + m_Up * std::sin(angle)) * m_Radius;
        }
    };

    SRing MakeRing(const Vec3& center, const Vec3& normal, float radius)
    {
        const Vec3 reference = std::fabs(normal.y) > 0.98f ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        SRing ring;
        ring.m_Center = center;
        ring.m_Right = reference.cross(normal).normalized();
        ring.m_Up = normal.cross(ring.m_Right);
        ring.m_Radius = radius;
        return ring;
    }

    void DrawRing(const SRing& ring)
    {
        for (int i = 0; i < CIRCLE_SEGMENTS; ++i)
        {
            DrawLine3D(ring.PointAt(i, CIRCLE_SEGMENTS), ring.PointAt(i + 1, CIRCLE_SEGMENTS), LIGHT_COLOR);
        }
    }

    void DrawDirectional(const Vec3& position, const Vec3& direction, const Camera3D& camera)
    {
        const float distance = (position - camera.position).length();
        const SRing ring = MakeRing(position, direction, distance * DIRECTIONAL_SCREEN_RADIUS);
        const Vec3 ray = direction * (ring.m_Radius * DIRECTIONAL_RAY_LENGTH);
        DrawRing(ring);
        DrawLine3D(position, position + ray, LIGHT_COLOR);
        for (int i = 0; i < DIRECTIONAL_RAYS; ++i)
        {
            const Vec3 start = ring.PointAt(i, DIRECTIONAL_RAYS);
            DrawLine3D(start, start + ray, LIGHT_COLOR);
        }
    }

    void DrawPoint(const Vec3& position, float range)
    {
        DrawRing(MakeRing(position, { 1.0f, 0.0f, 0.0f }, range));
        DrawRing(MakeRing(position, { 0.0f, 1.0f, 0.0f }, range));
        DrawRing(MakeRing(position, { 0.0f, 0.0f, 1.0f }, range));
    }

    void DrawSpot(const Vec3& position, const Vec3& direction, float range, float angle)
    {
        const float halfAngle = std::clamp(angle, 0.0f, MAX_SPOT_ANGLE) * DEG2RAD;
        const SRing ring =
            MakeRing(position + direction * (range * std::cos(halfAngle)), direction, range * std::sin(halfAngle));
        DrawRing(ring);
        for (int i = 0; i < SPOT_EDGES; ++i)
        {
            DrawLine3D(position, ring.PointAt(i, SPOT_EDGES), LIGHT_COLOR);
        }
    }
} // anonymous

void CLightGizmos::DrawScene(const CScene& scene, const Camera3D& camera, bool showAll)
{
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
        const CLightComponent* pLight = entity.GetLightComponent();
        if (!pLight || !pLight->m_Enabled || !entity.GetTransformComponent() || (!showAll && !scene.IsSelected(i)))
        {
            continue;
        }
        const Mat4 world = quark::ComposeWorld(scene, i);
        const Vec3 position = { world.m[12], world.m[13], world.m[14] };
        const Vec3 direction = GetLightDirection(world);
        switch (pLight->m_Light.m_Light.type)
        {
            case LIGHT_TYPE_DIRECTIONAL:
                DrawDirectional(position, direction, camera);
                break;
            case LIGHT_TYPE_SPOT:
                DrawSpot(position, direction, pLight->m_Light.m_Range, pLight->m_Light.m_SpotAngle);
                break;
            default:
                DrawPoint(position, pLight->m_Light.m_Range);
                break;
        }
    }
}
