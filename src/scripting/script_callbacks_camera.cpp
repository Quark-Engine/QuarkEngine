#include "scripting/script_callbacks.h"

#include "component.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_camera_view.h"
#include "scripting/script_engine.h"

#include <algorithm>

namespace quark::script
{
    namespace
    {
        Vec2 ScreenToNdc(const SScriptCameraView& view, Vec2 screenPoint)
        {
            const float localX = screenPoint.x - view.m_ViewportPos.x;
            const float localY = screenPoint.y - view.m_ViewportPos.y;
            return { (localX / view.m_ViewportSize.x) * 2.0f - 1.0f, 1.0f - (localY / view.m_ViewportSize.y) * 2.0f };
        }

        CCameraComponent* GetScriptCameraComponent(CScriptEntity* pCamera)
        {
            CEntity* pRaw = pCamera ? pCamera->GetRawEntity() : nullptr;
            return pRaw ? pRaw->GetCameraComponent() : nullptr;
        }

        quark::SPostProcessSettings ToEnginePostProcess(const SCameraPostProcess& settings)
        {
            quark::SPostProcessSettings result;
            result.m_ToneMapping = static_cast<quark::EToneMappingMode>(settings.m_ToneMapping);
            result.m_Enabled = settings.m_Enabled;
            result.m_PostExposure = settings.m_PostExposure;
            result.m_Contrast = settings.m_Contrast;
            result.m_ColorFilter = settings.m_ColorFilter;
            result.m_HueShift = settings.m_HueShift;
            result.m_Saturation = settings.m_Saturation;
            result.m_Temperature = settings.m_Temperature;
            result.m_Tint = settings.m_Tint;
            result.m_VignetteColor = settings.m_VignetteColor;
            result.m_VignetteIntensity = settings.m_VignetteIntensity;
            result.m_VignetteSmoothness = settings.m_VignetteSmoothness;
            result.m_ChromaticAberration = settings.m_ChromaticAberration;
            result.Sanitize();
            return result;
        }

        SCameraPostProcess ToScriptPostProcess(const quark::SPostProcessSettings& settings)
        {
            SCameraPostProcess result;
            result.m_ToneMapping = static_cast<EToneMapping>(settings.m_ToneMapping);
            result.m_Enabled = settings.m_Enabled;
            result.m_PostExposure = settings.m_PostExposure;
            result.m_Contrast = settings.m_Contrast;
            result.m_ColorFilter = settings.m_ColorFilter;
            result.m_HueShift = settings.m_HueShift;
            result.m_Saturation = settings.m_Saturation;
            result.m_Temperature = settings.m_Temperature;
            result.m_Tint = settings.m_Tint;
            result.m_VignetteColor = settings.m_VignetteColor;
            result.m_VignetteIntensity = settings.m_VignetteIntensity;
            result.m_VignetteSmoothness = settings.m_VignetteSmoothness;
            result.m_ChromaticAberration = settings.m_ChromaticAberration;
            return result;
        }

        quark::SFogSettings ToEngineFog(const SFog& fog)
        {
            quark::SFogSettings result;
            result.m_Enabled = fog.m_Enabled;
            result.m_Color = fog.m_Color;
            result.m_Type = static_cast<quark::EFogType>(fog.m_Mode);
            result.m_Density = fog.m_Density;
            result.m_Start = fog.m_Start;
            result.m_End = fog.m_End;
            result.Sanitize();
            return result;
        }

        SFog ToScriptFog(const quark::SFogSettings& fog)
        {
            SFog result;
            result.m_Enabled = fog.m_Enabled;
            result.m_Color = fog.m_Color;
            result.m_Mode = static_cast<EFogMode>(fog.m_Type);
            result.m_Density = fog.m_Density;
            result.m_Start = fog.m_Start;
            result.m_End = fog.m_End;
            return result;
        }
    } // anonymous

    void RegisterCameraCallbacks()
    {
        g_SceneCallbacks.pfnGetMainCamera = []() -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (CCameraComponent* pCam = entity.GetCameraComponent())
                {
                    if (pCam->m_Enabled)
                    {
                        return AcquireScriptEntity(entity);
                    }
                }
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnScreenPointToRay = [](Vec2 screenPos) -> SRay
        {
            SRay ray{};
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return ray;
            }
            const Vec2 ndc = ScreenToNdc(view, screenPos);
            const Vec3 offset =
                view.m_Right * (ndc.x * view.m_Aspect * view.m_HalfHeight) + view.m_Up * (ndc.y * view.m_HalfHeight);
            if (view.m_Orthographic)
            {
                ray.m_Origin = view.m_Position + offset;
                ray.m_Direction = view.m_Forward;
                return ray;
            }
            ray.m_Origin = view.m_Position;
            ray.m_Direction = (view.m_Forward + offset).normalized();
            return ray;
        };

        g_SceneCallbacks.pfnCameraWorldToScreenPoint = [](Vec3 worldPoint) -> Vec3
        {
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Vec3 relative = worldPoint - view.m_Position;
            const float depth = relative.dot(view.m_Forward);
            float extent = view.m_HalfHeight;
            if (!view.m_Orthographic)
            {
                const float safeDepth = std::fabs(depth) < 1e-6f ? (depth < 0.0f ? -1e-6f : 1e-6f) : depth;
                extent = view.m_HalfHeight * safeDepth;
            }
            const float ndcX = relative.dot(view.m_Right) / (extent * view.m_Aspect);
            const float ndcY = relative.dot(view.m_Up) / extent;
            return Vec3{ view.m_ViewportPos.x + (ndcX + 1.0f) * 0.5f * view.m_ViewportSize.x,
                         view.m_ViewportPos.y + (1.0f - ndcY) * 0.5f * view.m_ViewportSize.y, depth };
        };

        g_SceneCallbacks.pfnCameraScreenToWorldPoint = [](Vec3 screenPoint) -> Vec3
        {
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Vec2 ndc = ScreenToNdc(view, Vec2{ screenPoint.x, screenPoint.y });
            const float extent = view.m_Orthographic ? view.m_HalfHeight : view.m_HalfHeight * screenPoint.z;
            return view.m_Position + view.m_Forward * screenPoint.z + view.m_Right * (ndc.x * view.m_Aspect * extent) +
                view.m_Up * (ndc.y * extent);
        };

        g_SceneCallbacks.pfnSetCameraOrthographic = [](CScriptEntity* pCamera, bool orthographic)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_Projection = orthographic ? ECameraProjection::ORTHOGRAPHIC : ECameraProjection::PERSPECTIVE;
            }
        };

        g_SceneCallbacks.pfnIsCameraOrthographic = [](CScriptEntity* pCamera) -> bool
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam && pCam->IsOrthographic();
        };

        g_SceneCallbacks.pfnSetCameraOrthographicSize = [](CScriptEntity* pCamera, float size)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_OrthographicSize = std::max(size, 0.01f);
            }
        };

        g_SceneCallbacks.pfnGetCameraOrthographicSize = [](CScriptEntity* pCamera) -> float
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam ? pCam->m_OrthographicSize : 5.0f;
        };

        g_SceneCallbacks.pfnSetCameraBackgroundColor = [](CScriptEntity* pCamera, Color color)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_BackgroundColor = color;
            }
        };

        g_SceneCallbacks.pfnGetCameraBackgroundColor = [](CScriptEntity* pCamera) -> Color
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam ? pCam->m_BackgroundColor : Color{ 0, 0, 0, 255 };
        };

        g_SceneCallbacks.pfnSetCameraSolidColor = [](CScriptEntity* pCamera, bool solidColor)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_ClearFlags = solidColor ? ECameraClearFlags::SOLID_COLOR : ECameraClearFlags::SKYBOX;
            }
        };

        g_SceneCallbacks.pfnIsCameraSolidColor = [](CScriptEntity* pCamera) -> bool
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam && pCam->m_ClearFlags == ECameraClearFlags::SOLID_COLOR;
        };

        g_SceneCallbacks.pfnSetCameraPostProcess = [](CScriptEntity* pCamera, const SCameraPostProcess& settings)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_PostProcess = ToEnginePostProcess(settings);
            }
        };

        g_SceneCallbacks.pfnGetCameraPostProcess = [](CScriptEntity* pCamera, SCameraPostProcess& settings)
        {
            if (const CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                settings = ToScriptPostProcess(pCam->m_PostProcess);
            }
        };

        g_SceneCallbacks.pfnSetFog = [](const SFog& fog)
        {
            if (CScene* pScene = CScriptEngine::Get().GetActiveScene())
            {
                pScene->m_Fog = ToEngineFog(fog);
            }
        };

        g_SceneCallbacks.pfnGetFog = [](SFog& fog)
        {
            if (const CScene* pScene = CScriptEngine::Get().GetActiveScene())
            {
                fog = ToScriptFog(pScene->m_Fog);
            }
        };

        g_SceneCallbacks.pfnGetCameraFov = [](CScriptEntity* pCamera) -> float
        {
            if (pCamera && pCamera->GetRawEntity())
            {
                if (CCameraComponent* pCam = pCamera->GetRawEntity()->GetCameraComponent())
                {
                    return pCam->m_FieldOfView;
                }
            }
            return 60.0f;
        };

        g_SceneCallbacks.pfnSetCameraFov = [](CScriptEntity* pCamera, float fov)
        {
            if (pCamera && pCamera->GetRawEntity())
            {
                if (CCameraComponent* pCam = pCamera->GetRawEntity()->GetCameraComponent())
                {
                    pCam->m_FieldOfView = std::clamp(fov, 1.0f, 179.0f);
                }
            }
        };
    }
} // quark::script
