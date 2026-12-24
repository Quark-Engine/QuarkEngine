#include "scripting/script_animation.h"

#include "component.h"
#include "engine/animator.h"
#include "engine/profiler.h"
#include "engine/skeletal_animation.h"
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
#include <span>
#include <utility>
#include <vector>

namespace quark::script
{
    namespace
    {
        bool IsRendererInView(const SScriptCameraView& view, std::span<const Vec3> corners)
        {
            float minX = 1e30f;
            float maxX = -1e30f;
            float minY = 1e30f;
            float maxY = -1e30f;
            for (const Vec3& corner : corners)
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

        bool IsSkinnedMeshCulled(const CScene& scene, int entityIndex, const SScriptCameraView& view)
        {
            const int target = quark::skeletal_animation::FindTarget(scene, entityIndex);
            if (target < 0)
            {
                return false;
            }
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(target)];
            const CMeshComponent* pMesh = entity.Get<CMeshComponent>();
            if (!pMesh->m_Enabled)
            {
                return true;
            }
            if (pMesh->m_BoundsDirty)
            {
                return false;
            }
            const Mat4 world = quark::ComposeMeshWorld(scene, entity);
            const BoundingBox& bounds = pMesh->m_CachedLocalBounds;
            std::array<Vec3, 8> aCorners;
            for (size_t i = 0; i < aCorners.size(); ++i)
            {
                const Vec4 corner = world *
                    Vec4{ (i & 1) != 0 ? bounds.max.x : bounds.min.x, (i & 2) != 0 ? bounds.max.y : bounds.min.y,
                          (i & 4) != 0 ? bounds.max.z : bounds.min.z, 1.0f };
                aCorners[i] = Vec3{ corner.x, corner.y, corner.z };
            }
            return !IsRendererInView(view, aCorners);
        }

        bool IsAnimatorCulled(const CScene& scene, int entityIndex, const SScriptCameraView& view)
        {
            const CSpriteRendererComponent* pRenderer =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>();
            if (!pRenderer)
            {
                return IsSkinnedMeshCulled(scene, entityIndex, view);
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

        CScriptComponent* FindRunningScript(CScene& scene, int entityIndex)
        {
            CScriptComponent* pScript = scene.m_vEntities[static_cast<size_t>(entityIndex)].GetScriptComponent();
            return pScript && pScript->m_pInstance && pScript->m_Enabled ? pScript : nullptr;
        }

        void MoveAnimatedEntity(CScene& scene, int entityId)
        {
            const int entityIndex = scene.FindEntityIndexById(entityId);
            const CAnimatorComponent* pAnimator =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>();
            bool isHandled = false;
            if (CScriptComponent* pScript = FindRunningScript(scene, entityIndex))
            {
                const quark::SRootMotion motion = pAnimator->m_WorldRootMotion;
                CScriptCallGuard::Run(pScript->m_pInstance, "OnAnimatorMove",
                                      [&]()
                                      {
                                          isHandled = pScript->m_pInstance->OnAnimatorMove(motion.m_Position,
                                                                                           motion.m_Rotation);
                                      });
            }
            const int movedIndex = scene.FindEntityIndexById(entityId);
            pAnimator = movedIndex >= 0 ? scene.m_vEntities[static_cast<size_t>(movedIndex)].Get<CAnimatorComponent>()
                                        : nullptr;
            if (!isHandled && pAnimator)
            {
                pAnimator->ApplyRootMotion(scene, movedIndex);
            }
        }

        void RunIkPasses(CScene& scene, int entityId, const std::vector<int>& vLayers)
        {
            for (const int layer : vLayers)
            {
                int entityIndex = scene.FindEntityIndexById(entityId);
                CScriptComponent* pScript = entityIndex >= 0 ? FindRunningScript(scene, entityIndex) : nullptr;
                CAnimatorComponent* pAnimator = entityIndex >= 0
                    ? scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>()
                    : nullptr;
                if (!pScript || !pAnimator || !pAnimator->BeginIk(scene, entityIndex))
                {
                    return;
                }
                CScriptCallGuard::Run(pScript->m_pInstance, "OnAnimatorIK",
                                      [&]()
                                      {
                                          pScript->m_pInstance->OnAnimatorIK(layer);
                                      });
                entityIndex = scene.FindEntityIndexById(entityId);
                pAnimator = entityIndex >= 0
                    ? scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>()
                    : nullptr;
                if (pAnimator)
                {
                    pAnimator->FinishIk(scene, entityIndex);
                }
            }
        }

        std::vector<int> FindIkLayers(const CAnimatorComponent& animator)
        {
            std::vector<int> vLayers;
            const quark::SAnimatorController* pController = animator.GetController();
            for (size_t i = 0; pController && i < pController->m_vLayers.size(); ++i)
            {
                if (pController->m_vLayers[i].m_IkPass)
                {
                    vLayers.push_back(static_cast<int>(i));
                }
            }
            return vLayers;
        }

        void FinishAnimator(CScene& scene, int entityId)
        {
            int entityIndex = scene.FindEntityIndexById(entityId);
            const CAnimatorComponent* pAnimator = entityIndex >= 0
                ? scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>()
                : nullptr;
            if (!pAnimator)
            {
                return;
            }
            const std::vector<int> vIkLayers = FindIkLayers(*pAnimator);
            if (pAnimator->m_ApplyRootMotion)
            {
                MoveAnimatedEntity(scene, entityId);
            }
            RunIkPasses(scene, entityId, vIkLayers);
            entityIndex = scene.FindEntityIndexById(entityId);
            if (entityIndex < 0)
            {
                return;
            }
            if (CAnimatorComponent* pFinished =
                    scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>())
            {
                pFinished->UploadPose(scene, entityIndex);
            }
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
        std::vector<int> vAnimated;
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
            pAnimator->Evaluate(scene, static_cast<int>(i));
            vAnimated.push_back(entity.m_Id);
            for (quark::SAnimatorFiredEvent& event : vEvents)
            {
                vPending.push_back({ entity.m_Id, std::move(event) });
            }
        }
        for (const int entityId : vAnimated)
        {
            FinishAnimator(scene, entityId);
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
