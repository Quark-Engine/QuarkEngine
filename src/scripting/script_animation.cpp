#include "scripting/script_animation.h"

#include "component.h"
#include "engine/animator.h"
#include "engine/profiler.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_camera_view.h"
#include "scripting/script_component.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace quark::script
{
    namespace
    {
        bool IsRendererInView(const SScriptCameraView& view, const std::array<Vec3, 4>& aCorners)
        {
            float minX = 1e30f;
            float maxX = -1e30f;
            float minY = 1e30f;
            float maxY = -1e30f;
            for (const Vec3& corner : aCorners)
            {
                const Vec3 relative = corner - view.m_Position;
                const float depth = relative.dot(view.m_Forward);
                if (!view.m_Orthographic && depth <= 1e-4f)
                {
                    return true;
                }
                const float extent = view.m_Orthographic ? view.m_HalfHeight : view.m_HalfHeight * depth;
                const float x = relative.dot(view.m_Right) / (extent * view.m_Aspect);
                const float y = relative.dot(view.m_Up) / extent;
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
            return maxX >= -1.0f && minX <= 1.0f && maxY >= -1.0f && minY <= 1.0f;
        }

        bool IsAnimatorCulled(const CScene& scene, int entityIndex, const SScriptCameraView& view)
        {
            const CSpriteRendererComponent* pRenderer =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>();
            if (!pRenderer)
            {
                return false;
            }
            if (!pRenderer->m_Enabled)
            {
                return true;
            }
            if (pRenderer->m_Sprite.empty())
            {
                return false;
            }
            const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(*pRenderer);
            if (!sprite.m_IsValid)
            {
                return false;
            }
            return !IsRendererInView(view,
                                     quark::sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY,
                                                                  quark::ComposeWorld(scene, entityIndex)));
        }
    } // anonymous

    void UpdateAnimators(CScene& scene, float deltaTime, EAnimatorUpdateMode mode)
    {
        const SProfilerScope profilerScope("Animators", EProfilerCategory::ANIMATION);
        struct SPendingEvent
        {
            int m_EntityId = 0;
            quark::SAnimatorFiredEvent m_Event;
        };
        std::vector<SPendingEvent> vPending;
        std::vector<quark::SAnimatorFiredEvent> vEvents;
        SScriptCameraView view;
        int viewState = 0;
        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            CEntity& entity = scene.m_vEntities[i];
            CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>();
            if (!pAnimator || !pAnimator->m_Enabled || pAnimator->m_UpdateMode != mode)
            {
                continue;
            }
            if (pAnimator->m_CullingMode == EAnimatorCullingMode::CULL_COMPLETELY)
            {
                if (viewState == 0)
                {
                    viewState = ResolveMainCameraView(view) ? 1 : -1;
                }
                if (viewState > 0 && IsAnimatorCulled(scene, static_cast<int>(i), view))
                {
                    continue;
                }
            }
            vEvents.clear();
            pAnimator->Update(deltaTime, &vEvents);
            pAnimator->Apply(scene, static_cast<int>(i));
            for (quark::SAnimatorFiredEvent& event : vEvents)
            {
                vPending.push_back({ entity.m_Id, std::move(event) });
            }
        }
        for (const SPendingEvent& pending : vPending)
        {
            const int entityIndex = scene.FindEntityIndexById(pending.m_EntityId);
            if (entityIndex < 0)
            {
                continue;
            }
            CScriptComponent* pScriptComp = scene.m_vEntities[static_cast<size_t>(entityIndex)].GetScriptComponent();
            if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
            {
                continue;
            }
            SAnimationEventInfo info;
            info.m_Function = pending.m_Event.m_Event.m_Function;
            info.m_Float = pending.m_Event.m_Event.m_Float;
            info.m_Int = pending.m_Event.m_Event.m_Int;
            info.m_String = pending.m_Event.m_Event.m_String;
            info.m_Clip = pending.m_Event.m_Clip;
            info.m_Time = pending.m_Event.m_Event.m_Time;
            info.m_Layer = pending.m_Event.m_Layer;
            CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnAnimationEvent",
                                  [&]()
                                  {
                                      pScriptComp->m_pInstance->OnAnimationEvent(info);
                                  });
        }
    }
} // quark::script
