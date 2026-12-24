#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/animator_ik.h"
#include "engine/humanoid.h"
#include "engine/physics_world.h"
#include "engine/skeleton_pose.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace quark::script
{
    static_assert(static_cast<int>(EHumanBodyBone::COUNT) == static_cast<int>(quark::EHumanBone::COUNT));
    static_assert(static_cast<int>(EAvatarIkGoal::COUNT) == static_cast<int>(quark::EIkGoal::COUNT));

    namespace
    {
        struct SAnimatedEntity
        {
            CScene* m_pScene = nullptr;
            int m_Entity = -1;
            CAnimatorComponent* m_pAnimator = nullptr;
        };

        SAnimatedEntity FindAnimated(CScriptEntity* pEntity)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const int entityIndex = pScene && pRaw && pAnimator ? quark::IndexOfEntity(*pScene, *pRaw) : -1;
            return entityIndex >= 0 ? SAnimatedEntity{ pScene, entityIndex, pAnimator } : SAnimatedEntity{};
        }

        bool IsGoal(int goal)
        {
            return goal >= 0 && goal < static_cast<int>(quark::EIkGoal::COUNT);
        }

        bool IsFinite(const Vec3& vector)
        {
            return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
        }

        bool IsRotation(const Quaternion& rotation)
        {
            const float length =
                rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z + rotation.w * rotation.w;
            return std::isfinite(length) && length > 1e-6f;
        }

        float ClampWeight(float weight)
        {
            return std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
        }

        void Smooth(float& value, float target, float deltaTime)
        {
            constexpr float RATE = 12.0f;
            value += (target - value) * (1.0f - std::exp(-RATE * std::max(deltaTime, 0.0f)));
        }

        bool PlaceFeet(const SAnimatedEntity& animated, const SFootPlacement& settings)
        {
            const Vec3 UP = { 0.0f, 1.0f, 0.0f };
            constexpr size_t FOOT_COUNT = 2;
            CAnimatorComponent& animator = *animated.m_pAnimator;
            const CScene& scene = *animated.m_pScene;
            const Mat4 world = quark::ComposeWorld(scene, animated.m_Entity);
            const float rootHeight = world.m[13];
            const float maxStep = std::isfinite(settings.m_MaxStep) ? std::max(settings.m_MaxStep, 0.01f) : 0.5f;
            const float weight = ClampWeight(settings.m_Weight);
            const int entityId = scene.m_vEntities[static_cast<size_t>(animated.m_Entity)].m_Id;
            std::array<Quaternion, FOOT_COUNT> aSlopes = {};
            bool hasHit = false;
            float lowest = 0.0f;
            for (size_t foot = 0; foot < FOOT_COUNT; ++foot)
            {
                const Vec3 position = animator.m_Ik.m_aGoals[foot].m_Position;
                quark::physics::SPhysicsRaycastHit hit;
                float target = 0.0f;
                if (CScriptEngine::Get().GetPhysicsWorld().Raycast(
                        scene, Vec3{ position.x, rootHeight + maxStep, position.z }, UP * -1.0f, maxStep * 2.0f, hit,
                        false, entityId, static_cast<std::uint32_t>(settings.m_LayerMask)))
                {
                    target = hit.m_Point.y - rootHeight;
                    aSlopes[foot] = quark::skeleton_pose::RotationBetween(UP, hit.m_Normal);
                    hasHit = true;
                }
                Smooth(animator.m_aFootOffsets[foot], target, animator.m_LastDeltaTime);
                lowest = std::min(lowest, animator.m_aFootOffsets[foot]);
            }
            Smooth(animator.m_BodyDrop, lowest, animator.m_LastDeltaTime);
            animator.m_Ik.m_BodyOffset.y += animator.m_BodyDrop * weight;
            for (size_t foot = 0; foot < FOOT_COUNT; ++foot)
            {
                quark::SIkGoal& goal = animator.m_Ik.m_aGoals[foot];
                goal.m_Position.y += animator.m_aFootOffsets[foot];
                goal.m_Rotation = QuaternionMultiply(aSlopes[foot], goal.m_Rotation);
                goal.m_PositionWeight = weight;
                goal.m_RotationWeight = weight;
            }
            return hasHit;
        }
    } // anonymous

    void RegisterAnimatorIkCallbacks()
    {
        g_SceneCallbacks.pfnAnimatorSetRootMotion = [](CScriptEntity* pEntity, bool enabled)
        {
            if (CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity))
            {
                pAnimator->m_ApplyRootMotion = enabled;
            }
        };

        g_SceneCallbacks.pfnAnimatorGetRootMotion =
            [](CScriptEntity* pEntity, Vec3* pOutPosition, Quaternion* pOutRotation)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator)
            {
                return false;
            }
            *pOutPosition = pAnimator->m_WorldRootMotion.m_Position;
            *pOutRotation = pAnimator->m_WorldRootMotion.m_Rotation;
            return pAnimator->m_ApplyRootMotion;
        };

        g_SceneCallbacks.pfnAnimatorGetHumanBone = [](CScriptEntity* pEntity, int bone) -> const char*
        {
            const SAnimatedEntity animated = FindAnimated(pEntity);
            const quark::SAvatar* pAvatar = animated.m_pAnimator
                ? animated.m_pAnimator->FindAvatar(*animated.m_pScene, animated.m_Entity)
                : nullptr;
            const bool isBone = bone >= 0 && bone < static_cast<int>(quark::EHumanBone::COUNT);
            const int index = pAvatar && isBone ? pAvatar->GetBone(static_cast<quark::EHumanBone>(bone)) : -1;
            return index >= 0 ? pAvatar->m_Rig.m_vBones[static_cast<size_t>(index)].c_str() : "";
        };

        g_SceneCallbacks.pfnAnimatorGetIkGoal = [](CScriptEntity* pEntity, int goal, SAvatarIkGoal* pOutGoal)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator || !IsGoal(goal))
            {
                return false;
            }
            const quark::SIkGoal& source = pAnimator->m_Ik.m_aGoals[static_cast<size_t>(goal)];
            const quark::SIkHint& hint = pAnimator->m_Ik.m_aHints[static_cast<size_t>(goal)];
            *pOutGoal = { source.m_Position,       source.m_Rotation, source.m_PositionWeight,
                          source.m_RotationWeight, hint.m_Position,   hint.m_Weight };
            return true;
        };

        g_SceneCallbacks.pfnAnimatorSetIkGoal = [](CScriptEntity* pEntity, int goal, const SAvatarIkGoal* pGoal)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator || !IsGoal(goal) || !IsFinite(pGoal->m_Position) || !IsFinite(pGoal->m_HintPosition) ||
                !IsRotation(pGoal->m_Rotation))
            {
                return;
            }
            pAnimator->m_Ik.m_aGoals[static_cast<size_t>(goal)] = { pGoal->m_Position,
                                                                    QuaternionNormalize(pGoal->m_Rotation),
                                                                    ClampWeight(pGoal->m_PositionWeight),
                                                                    ClampWeight(pGoal->m_RotationWeight) };
            pAnimator->m_Ik.m_aHints[static_cast<size_t>(goal)] = { pGoal->m_HintPosition,
                                                                    ClampWeight(pGoal->m_HintWeight) };
        };

        g_SceneCallbacks.pfnAnimatorSetLookAt = [](CScriptEntity* pEntity, const SAvatarLookAt* pLookAt)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (pAnimator && IsFinite(pLookAt->m_Position))
            {
                pAnimator->m_Ik.m_LookAt = { pLookAt->m_Position,
                                             ClampWeight(pLookAt->m_Weight),
                                             ClampWeight(pLookAt->m_BodyWeight),
                                             ClampWeight(pLookAt->m_HeadWeight),
                                             ClampWeight(pLookAt->m_EyesWeight),
                                             ClampWeight(pLookAt->m_ClampWeight) };
            }
        };

        g_SceneCallbacks.pfnAnimatorGetLookAt = [](CScriptEntity* pEntity, SAvatarLookAt* pOutLookAt)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator)
            {
                return false;
            }
            const quark::SIkLookAt& lookAt = pAnimator->m_Ik.m_LookAt;
            *pOutLookAt = { lookAt.m_Position,   lookAt.m_Weight,     lookAt.m_BodyWeight,
                            lookAt.m_HeadWeight, lookAt.m_EyesWeight, lookAt.m_ClampWeight };
            return true;
        };

        g_SceneCallbacks.pfnAnimatorGetBodyPosition = [](CScriptEntity* pEntity, Vec3* pOutPosition)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator)
            {
                return false;
            }
            *pOutPosition = pAnimator->m_AnimatedBodyPosition + pAnimator->m_Ik.m_BodyOffset;
            return true;
        };

        g_SceneCallbacks.pfnAnimatorSetBodyPosition = [](CScriptEntity* pEntity, const Vec3* pPosition)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (pAnimator && IsFinite(*pPosition))
            {
                pAnimator->m_Ik.m_BodyOffset = *pPosition - pAnimator->m_AnimatedBodyPosition;
            }
        };

        g_SceneCallbacks.pfnAnimatorPlaceFeet = [](CScriptEntity* pEntity, const SFootPlacement* pSettings)
        {
            const SAnimatedEntity animated = FindAnimated(pEntity);
            return animated.m_pAnimator && animated.m_pAnimator->m_IsIkPass && PlaceFeet(animated, *pSettings);
        };
    }
} // quark::script
