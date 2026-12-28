#include "editor/editor_collider_gizmos.h"

#include "component.h"
#include "engine/physics2d_geometry.h"
#include "engine/tilemap_geometry.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"
#include "tex.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace
{
    constexpr int CIRCLE_SEGMENTS = 48;
    constexpr Color COLLIDER_COLOR = { 110, 230, 110, 255 };
    constexpr Color TRIGGER_COLOR = { 240, 200, 80, 255 };

    Color GetColliderColor(const CCollider2DComponent& collider)
    {
        return collider.m_IsTrigger ? TRIGGER_COLOR : COLLIDER_COLOR;
    }

    bool IsLayerVisible(std::uint32_t visibleLayers, int layer)
    {
        return layer < 0 || layer >= 32 || (visibleLayers >> layer & 1u) != 0;
    }

    void DrawClosedLine(const std::vector<Vec3>& vPoints, Color color)
    {
        for (size_t i = 0; i < vPoints.size(); ++i)
        {
            DrawLine3D(vPoints[i], vPoints[(i + 1) % vPoints.size()], color);
        }
    }

    void DrawShape(const CCollider2DComponent* pCollider, const Mat4& world)
    {
        if (!pCollider || !pCollider->m_Enabled)
        {
            return;
        }
        const quark::physics2d::SShape shape = quark::physics2d::MakeShape(*pCollider, world);
        const bool circle = shape.m_PointCount == 1;
        std::vector<Vec3> vPoints;
        for (int point = 0; point < (circle ? CIRCLE_SEGMENTS : shape.m_PointCount); ++point)
        {
            const float angle = static_cast<float>(point) * 2.0f * PI / static_cast<float>(CIRCLE_SEGMENTS);
            const Vec2 position = circle
                ? shape.m_aPoints[0] + quark::physics2d::Rotate({ shape.m_Radius, 0.0f }, angle)
                : shape.m_aPoints[static_cast<size_t>(point)];
            vPoints.push_back({ position.x, position.y, world.m[14] });
        }
        DrawClosedLine(vPoints, GetColliderColor(*pCollider));
    }

    void DrawTilemap(const CEntity& entity, const Mat4& world)
    {
        const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
        const CTilemapCollider2DComponent* pCollider = entity.Get<CTilemapCollider2DComponent>();
        if (!pTilemap || !pCollider || !pCollider->m_Enabled)
        {
            return;
        }
        for (const quark::tilemaps::SCellRect& rect : quark::tilemaps::MergeCells(pTilemap->m_Tiles))
        {
            const auto aCorners = quark::tilemaps::RectCorners(rect, pTilemap->m_CellSize, pCollider->m_Offset, world);
            DrawClosedLine({ aCorners.begin(), aCorners.end() }, GetColliderColor(*pCollider));
        }
    }
} // anonymous

void CColliderGizmos::DrawEntity2D(const CEntity& entity, const Mat4& world)
{
    DrawTilemap(entity, world);
    DrawShape(entity.Get<CBoxCollider2DComponent>(), world);
    DrawShape(entity.Get<CCircleCollider2DComponent>(), world);
}

void CColliderGizmos::DrawScene2D(const CScene& scene, std::uint32_t visibleLayers, bool skipSelected)
{
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
        const bool hasCollider = entity.Get<CBoxCollider2DComponent>() || entity.Get<CCircleCollider2DComponent>() ||
            entity.Get<CTilemapCollider2DComponent>();
        if (!hasCollider || !IsLayerVisible(visibleLayers, entity.m_Layer) || (skipSelected && scene.IsSelected(i)))
        {
            continue;
        }
        DrawEntity2D(entity, quark::ComposeWorld(scene, i));
    }
}

void CColliderGizmos::DrawScene3D(CScene& scene, const CPreferences& preferences)
{
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
        const CCollisionComponent* pCollision = entity.GetCollisionComponent();
        if (pCollision && pCollision->m_Enabled && pCollision->m_Visualize)
        {
            DrawCollisionDebug(entity, quark::ComposeWorld(scene, i), preferences);
        }
    }
}
