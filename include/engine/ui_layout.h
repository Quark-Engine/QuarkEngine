#ifndef __UI_LAYOUT_H__
#define __UI_LAYOUT_H__

#include "QuarkCore/QuarkCore.hpp"

class CScene;

namespace quark::ui
{
    struct SLayoutSizes
    {
        float m_Min = 0.0f;
        float m_Preferred = 0.0f;
        float m_Flexible = 0.0f;
    };

    Vec2 GetElementSize(const CScene& scene, int entityIndex, const Vec2& canvasSize);
    SLayoutSizes GetLayoutSizes(const CScene& scene, int entityIndex, int axis, const Vec2& canvasSize);
    void ApplyCanvasLayout(CScene& scene, int canvasEntityIndex, const Vec2& canvasSize);
} // quark::ui

#endif // __UI_LAYOUT_H__
