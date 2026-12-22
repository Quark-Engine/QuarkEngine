#include "scripting/script_camera_view.h"

#include "component.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace quark::script
{
    namespace
    {
        void ApplyPixelPerfectView(const CPixelPerfectCameraComponent& pixelPerfect, SScriptCameraView& view)
        {
            const SPixelPerfectFrame frame =
                pixelPerfect.ComputeFrame(static_cast<int>(std::round(view.m_ViewportSize.x)),
                                          static_cast<int>(std::round(view.m_ViewportSize.y)));
            view.m_ViewportPos.x += frame.m_Destination.x;
            view.m_ViewportPos.y += frame.m_Destination.y;
            view.m_ViewportSize = { frame.m_Destination.width, frame.m_Destination.height };
            if (view.m_Orthographic)
            {
                view.m_HalfHeight *= pixelPerfect.GetSizeScale(frame);
            }
        }
    } // anonymous

    bool ResolveMainCameraView(SScriptCameraView& outView)
    {
        CScene* pScene = CScriptEngine::Get().GetActiveScene();
        if (!pScene)
        {
            return false;
        }
        for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
        {
            const CEntity& entity = pScene->m_vEntities[static_cast<size_t>(i)];
            const CCameraComponent* pCamera = entity.GetCameraComponent();
            if (!pCamera || !pCamera->m_Enabled)
            {
                continue;
            }
            const Mat4 world = quark::ComposeWorld(*pScene, i);
            outView.m_Position = { world.m[12], world.m[13], world.m[14] };
            outView.m_Right = Vec3{ world.m[0], world.m[1], world.m[2] }.normalized();
            outView.m_Up = Vec3{ world.m[4], world.m[5], world.m[6] }.normalized();
            outView.m_Forward = Vec3{ -world.m[8], -world.m[9], -world.m[10] }.normalized();
            outView.m_ViewportPos = CScriptEngine::Get().GetActiveViewportPos();
            const Vec2 viewportSize = CScriptEngine::Get().GetActiveViewportSize();
            outView.m_ViewportSize = { std::max(1.0f, viewportSize.x), std::max(1.0f, viewportSize.y) };
            outView.m_Orthographic = pCamera->IsOrthographic();
            outView.m_HalfHeight = outView.m_Orthographic
                ? std::max(pCamera->m_OrthographicSize, 0.01f)
                : std::tan(std::clamp(pCamera->m_FieldOfView, 1.0f, 179.0f) * DEG2RAD * 0.5f);
            const CPixelPerfectCameraComponent* pPixelPerfect = entity.Get<CPixelPerfectCameraComponent>();
            if (pPixelPerfect && pPixelPerfect->m_Enabled)
            {
                ApplyPixelPerfectView(*pPixelPerfect, outView);
            }
            outView.m_Aspect = outView.m_ViewportSize.x / outView.m_ViewportSize.y;
            return true;
        }
        return false;
    }
} // quark::script
