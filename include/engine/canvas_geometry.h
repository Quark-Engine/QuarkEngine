#ifndef __CANVAS_GEOMETRY_H__
#define __CANVAS_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/canvas_system.h"

namespace quark::ui
{
    Vec3 WorldToCanvasLocal(const Mat4& canvasWorld, const Vec3& worldPos);
    Ray ScreenToWorldRay(const quark::ui::SUiViewport& viewport, const Vec2& mouse, const Camera3D& camera);
    Rectangle IntersectRectangles(const Rectangle& first, const Rectangle& second);
    bool TransformCanvasPointToLocal(const Mat4& transform, const Vec2& point, Vec2& outLocalPoint);
    Vec2 TransformCanvasPointToScreen(const Mat4& transform, const Vec2& point, float canvasHeight, float originX,
                                      float originY);
    Rectangle TransformCanvasRectToScreenBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight,
                                                float originX, float originY);
    Rectangle TransformCanvasRectToCanvasBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight);
    bool IsCanvasAxisAligned(const Mat4& transform);
} // quark::ui

#endif // __CANVAS_GEOMETRY_H__
