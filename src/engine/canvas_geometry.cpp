#include "engine/canvas_geometry.h"

#include "engine/canvas_system.h"

#include <algorithm>

namespace quark::ui
{
    Vec3 WorldToCanvasLocal(const Mat4& canvasWorld, const Vec3& worldPos)
    {
        const Vec3 canvasPos = { canvasWorld.m[12], canvasWorld.m[13], canvasWorld.m[14] };
        const Vec3 diff = worldPos - canvasPos;

        const Vec3 col0 = { canvasWorld.m[0], canvasWorld.m[1], canvasWorld.m[2] };
        const Vec3 col1 = { canvasWorld.m[4], canvasWorld.m[5], canvasWorld.m[6] };
        const Vec3 col2 = { canvasWorld.m[8], canvasWorld.m[9], canvasWorld.m[10] };

        const float scaleX2 = col0.dot(col0);
        const float scaleY2 = col1.dot(col1);
        const float scaleZ2 = col2.dot(col2);

        if (scaleX2 < 1e-12f || scaleY2 < 1e-12f || scaleZ2 < 1e-12f)
        {
            return { 0.0f, 0.0f, 0.0f };
        }

        return Vec3{ diff.dot(col0) / scaleX2, diff.dot(col1) / scaleY2, diff.dot(col2) / scaleZ2 };
    }

    Ray ScreenToWorldRay(const quark::ui::SUiViewport& viewport, const Vec2& mouse, const Camera3D& camera)
    {
        if (viewport.m_WindowSize.x <= 0.0f || viewport.m_WindowSize.y <= 0.0f)
        {
            return Ray{ camera.position, { 0.0f, 0.0f, 1.0f } };
        }

        const Vec2 localPos = { mouse.x - viewport.m_WindowPos.x, mouse.y - viewport.m_WindowPos.y };
        return GetScreenToWorldRayEx(localPos, camera, static_cast<int>(viewport.m_WindowSize.x),
                                     static_cast<int>(viewport.m_WindowSize.y));
    }

    Rectangle IntersectRectangles(const Rectangle& first, const Rectangle& second)
    {
        const float minX = std::max(first.x, second.x);
        const float minY = std::max(first.y, second.y);
        const float maxX = std::min(first.x + first.width, second.x + second.width);
        const float maxY = std::min(first.y + first.height, second.y + second.height);
        return { minX, minY, std::max(0.0f, maxX - minX), std::max(0.0f, maxY - minY) };
    }

    bool TransformCanvasPointToLocal(const Mat4& transform, const Vec2& point, Vec2& outLocalPoint)
    {
        const float matrixA = transform.m[0];
        const float matrixB = transform.m[4];
        const float matrixC = transform.m[1];
        const float matrixD = transform.m[5];
        const float determinant = matrixA * matrixD - matrixB * matrixC;
        if (std::fabs(determinant) <= 1e-8f)
        {
            return false;
        }

        const float deltaX = point.x - transform.m[12];
        const float deltaY = point.y - transform.m[13];
        const float inverseDeterminant = 1.0f / determinant;
        outLocalPoint = { (matrixD * deltaX - matrixB * deltaY) * inverseDeterminant,
                          (matrixA * deltaY - matrixC * deltaX) * inverseDeterminant };
        return true;
    }

    Vec2 TransformCanvasPointToScreen(const Mat4& transform, const Vec2& point, float canvasHeight, float originX,
                                      float originY)
    {
        const Vec3 transformed = transform * Vec3{ point.x, point.y, 0.0f };
        return { originX + transformed.x, originY + canvasHeight - transformed.y };
    }

    Rectangle TransformCanvasRectToScreenBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight,
                                                float originX, float originY)
    {
        const Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        float minX = aCorners[0].x;
        float minY = aCorners[0].y;
        float maxX = aCorners[0].x;
        float maxY = aCorners[0].y;
        for (int cornerIndex = 1; cornerIndex < 4; ++cornerIndex)
        {
            minX = std::min(minX, aCorners[cornerIndex].x);
            minY = std::min(minY, aCorners[cornerIndex].y);
            maxX = std::max(maxX, aCorners[cornerIndex].x);
            maxY = std::max(maxY, aCorners[cornerIndex].y);
        }

        return { minX, minY, maxX - minX, maxY - minY };
    }

    Rectangle TransformCanvasRectToCanvasBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight)
    {
        Rectangle bounds = TransformCanvasRectToScreenBounds(transform, rect, canvasHeight, 0.0f, 0.0f);
        bounds.y = canvasHeight - bounds.y - bounds.height;
        return bounds;
    }

    bool IsCanvasAxisAligned(const Mat4& transform)
    {
        return std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f && transform.m[0] > 0.0f &&
            transform.m[5] > 0.0f;
    }
} // quark::ui
