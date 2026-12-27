#ifndef __ENGINE_PHYSICS2D_GEOMETRY_H__
#define __ENGINE_PHYSICS2D_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"

#include <array>
#include <cstdint>

class CCollider2DComponent;

namespace quark::physics2d
{
    struct SShape
    {
        std::array<Vec2, 4> m_aPoints = {};
        int m_PointCount = 0;
        float m_Radius = 0.0f;
    };

    struct SBounds
    {
        Vec2 m_Min = { 0.0f, 0.0f };
        Vec2 m_Max = { 0.0f, 0.0f };
    };

    struct SMassData
    {
        float m_Area = 0.0f;
        float m_Inertia = 0.0f;
        Vec2 m_Center = { 0.0f, 0.0f };
    };

    struct SManifoldPoint
    {
        Vec2 m_Point = { 0.0f, 0.0f };
        float m_Separation = 0.0f;
        std::uint32_t m_Id = 0;
    };

    struct SManifold
    {
        Vec2 m_Normal = { 0.0f, 1.0f };
        std::array<SManifoldPoint, 2> m_aPoints = {};
        int m_PointCount = 0;
    };

    struct SShapeCast
    {
        bool m_Hit = false;
        bool m_StartsInside = false;
        float m_Fraction = 1.0f;
        Vec2 m_Normal = { 0.0f, 0.0f };
    };

    inline float Cross(const Vec2& first, const Vec2& second)
    {
        return first.x * second.y - first.y * second.x;
    }
    inline Vec2 Cross(float angular, const Vec2& arm)
    {
        return { -angular * arm.y, angular * arm.x };
    }
    inline float Dot(const Vec2& first, const Vec2& second)
    {
        return first.x * second.x + first.y * second.y;
    }

    Vec2 Rotate(const Vec2& vector, float angle);
    SShape MakeCircle(const Vec2& center, float radius);
    SShape MakeBox(const Vec2& center, const Vec2& size, float angle);
    SShape MakeShape(const CCollider2DComponent& collider, const Mat4& world);
    SShape MakeWorldQuad(const std::array<Vec3, 4>& aCorners);
    SShape MoveShape(const SShape& shape, const Vec2& pivot, const Vec2& translation, float angle);
    SBounds ComputeBounds(const SShape& shape);
    SBounds MergeBounds(const SBounds& first, const SBounds& second);
    SBounds SweepBounds(const SBounds& bounds, const Vec2& translation, float margin);
    bool BoundsOverlap(const SBounds& first, const SBounds& second);
    SMassData ComputeMass(const SShape& shape);
    SManifold Collide(const SShape& first, const SShape& second, float margin);
    bool Overlaps(const SShape& first, const SShape& second);
    SShapeCast CastShape(const SShape& moving, const Vec2& translation, const SShape& target);
} // quark::physics2d

#endif // __ENGINE_PHYSICS2D_GEOMETRY_H__
