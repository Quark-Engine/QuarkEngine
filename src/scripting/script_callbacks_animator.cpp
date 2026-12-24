#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/animation_assets.h"
#include "engine/animator.h"
#include "engine/skeletal_animation.h"
#include "engine/transform.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace quark::script
{
    void RegisterAnimatorCallbacks()
    {
        g_SceneCallbacks.pfnAnimatorPlay = [](CScriptEntity* pEntity, const char* pClip)
        {
            return g_SceneCallbacks.pfnAnimatorPlayState(pEntity, pClip, -1, 0.0f);
        };

        g_SceneCallbacks.pfnAnimatorPlayState =
            [](CScriptEntity* pEntity, const char* pState, int layer, float normalizedTime)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pState &&
                quark::animator::Play(*pController, pAnimator->m_Runtime, pState, layer, normalizedTime,
                                      CAnimatorComponent::GetResolver());
        };

        g_SceneCallbacks.pfnAnimatorCrossFade =
            [](CScriptEntity* pEntity, const char* pState, float duration, int layer, bool fixedDuration)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pState &&
                quark::animator::CrossFade(*pController, pAnimator->m_Runtime, pState, duration, layer, fixedDuration,
                                           CAnimatorComponent::GetResolver());
        };

        g_SceneCallbacks.pfnAnimatorSetParameter = [](CScriptEntity* pEntity, const char* pName, float value)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pName &&
                quark::animator::SetParameter(*pController, pAnimator->m_Runtime,
                                              quark::animator::FindParameter(*pController, pName), value);
        };

        g_SceneCallbacks.pfnAnimatorGetParameter = [](CScriptEntity* pEntity, const char* pName) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pName
                ? quark::animator::GetParameter(*pController, pAnimator->m_Runtime,
                                                quark::animator::FindParameter(*pController, pName))
                : 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetClip = [](CScriptEntity* pEntity) -> const char*
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            const quark::SAnimationClip* pClip = pController
                ? quark::animator::GetCurrentClip(*pController, pAnimator->m_Runtime, 0,
                                                  CAnimatorComponent::GetResolver())
                : nullptr;
            return pClip ? pClip->m_Name.c_str() : "";
        };

        g_SceneCallbacks.pfnAnimatorGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator)
            {
                return 0.0f;
            }
            switch (static_cast<EAnimatorProperty>(property))
            {
                case EAnimatorProperty::SPEED:
                    return pAnimator->m_Speed;
                case EAnimatorProperty::NORMALIZED_TIME:
                    return g_SceneCallbacks.pfnAnimatorGetLayerProperty(
                        pEntity, 0, static_cast<int>(EAnimatorLayerProperty::NORMALIZED_TIME));
                case EAnimatorProperty::FINISHED:
                    return g_SceneCallbacks.pfnAnimatorGetLayerProperty(
                        pEntity, 0, static_cast<int>(EAnimatorLayerProperty::FINISHED));
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetLayerProperty = [](CScriptEntity* pEntity, int layer, int property) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            if (!pController)
            {
                return 0.0f;
            }
            const quark::SAnimatorRuntime& runtime = pAnimator->m_Runtime;
            const quark::FAnimationClipResolver& fnResolve = CAnimatorComponent::GetResolver();
            switch (static_cast<EAnimatorLayerProperty>(property))
            {
                case EAnimatorLayerProperty::NORMALIZED_TIME:
                    return quark::animator::GetStateNormalizedTime(*pController, runtime, layer, fnResolve);
                case EAnimatorLayerProperty::LENGTH:
                {
                    const quark::SAnimatorState* pState =
                        quark::animator::GetCurrentState(*pController, runtime, layer);
                    return pState ? quark::animator::GetStateLength(*pController, runtime, *pState, fnResolve) : 0.0f;
                }
                case EAnimatorLayerProperty::FINISHED:
                    return quark::animator::IsStateFinished(*pController, runtime, layer, fnResolve) ? 1.0f : 0.0f;
                case EAnimatorLayerProperty::IN_TRANSITION:
                    return quark::animator::IsInTransition(runtime, layer) ? 1.0f : 0.0f;
                case EAnimatorLayerProperty::TRANSITION_PROGRESS:
                    return quark::animator::GetTransitionProgress(runtime, layer);
                case EAnimatorLayerProperty::WEIGHT:
                    return quark::animator::GetLayerWeight(*pController, runtime, layer);
                case EAnimatorLayerProperty::COUNT:
                    break;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetState = [](CScriptEntity* pEntity, int layer, int which) -> const char*
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            if (!pController)
            {
                return "";
            }
            const quark::SAnimatorState* pState = which == 1
                ? quark::animator::GetNextState(*pController, pAnimator->m_Runtime, layer)
                : quark::animator::GetCurrentState(*pController, pAnimator->m_Runtime, layer);
            if (!pState)
            {
                return "";
            }
            return which == 2 ? pState->m_Tag.c_str() : pState->m_Name.c_str();
        };

        g_SceneCallbacks.pfnAnimatorSetLayerWeight = [](CScriptEntity* pEntity, int layer, float weight)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr)
            {
                quark::animator::SetLayerWeight(*pController, pAnimator->m_Runtime, layer, weight);
            }
        };

        g_SceneCallbacks.pfnAnimatorGetLayerIndex = [](CScriptEntity* pEntity, const char* pLayer)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pLayer ? quark::animator::FindLayer(*pController, pLayer) : -1;
        };

        g_SceneCallbacks.pfnAnimatorSetController = [](CScriptEntity* pEntity, const char* pPath)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator || !pPath)
            {
                return false;
            }
            const std::string path = pPath;
            if (!path.empty() && !quark::CAnimationAssets::Get().GetController(path))
            {
                return false;
            }
            pAnimator->m_ControllerPath = path;
            pAnimator->m_Runtime = {};
            return true;
        };

        g_SceneCallbacks.pfnAnimatorGetBoneTransform =
            [](CScriptEntity* pEntity, const char* pBone, Vec3* pOutPosition, Vec3* pOutRotation)
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int entityIndex = pScene && pRaw ? quark::IndexOfEntity(*pScene, *pRaw) : -1;
            Mat4 world;
            if (!pBone || entityIndex < 0 ||
                !quark::skeletal_animation::GetBoneWorld(*pScene, entityIndex, pBone, world))
            {
                return false;
            }
            CTransformComponent transform;
            quark::DecomposeWorld(world, transform);
            *pOutPosition = transform.m_Position;
            *pOutRotation = transform.m_Rotation;
            return true;
        };

        g_SceneCallbacks.pfnAnimatorSetSpeed = [](CScriptEntity* pEntity, float speed)
        {
            if (CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity))
            {
                pAnimator->m_Speed =
                    std::isfinite(speed) ? std::clamp(speed, 0.0f, quark::animator::MAX_SPEED) : pAnimator->m_Speed;
            }
        };
    }
} // quark::script
