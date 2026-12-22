#ifndef __SCRIPTING_SCRIPT_CAMERA_VIEW_H__
#define __SCRIPTING_SCRIPT_CAMERA_VIEW_H__

#include "QuarkCore/QuarkCore.hpp"

namespace quark::script
{
    struct SScriptCameraView
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Right = { 1.0f, 0.0f, 0.0f };
        Vec3 m_Up = { 0.0f, 1.0f, 0.0f };
        Vec3 m_Forward = { 0.0f, 0.0f, -1.0f };
        Vec2 m_ViewportPos = { 0.0f, 0.0f };
        Vec2 m_ViewportSize = { 1.0f, 1.0f };
        float m_Aspect = 1.0f;
        bool m_Orthographic = false;
        float m_HalfHeight = 1.0f;
    };

    bool ResolveMainCameraView(SScriptCameraView& outView);
} // quark::script

#endif // __SCRIPTING_SCRIPT_CAMERA_VIEW_H__
