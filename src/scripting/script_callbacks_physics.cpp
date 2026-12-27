#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/physics_world.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace quark::script
{
    namespace
    {
        bool IsScriptLayerInMask(std::uint32_t layerMask, int layer)
        {
            return !quark::physics::SPhysicsLayerSettings::IsValidLayer(layer) || (layerMask >> layer & 1u) != 0;
        }

        int ScriptQuery2D(const SPhysicsQuery2D* pQuery, SRaycastHit2D* pOutHits, int maxHits)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pQuery)
            {
                return 0;
            }
            using namespace quark::physics2d;
            const bool isBox = pQuery->m_Size.x != 0.0f || pQuery->m_Size.y != 0.0f;
            const SShape shape = isBox ? MakeBox(pQuery->m_Origin, pQuery->m_Size, pQuery->m_Angle * DEG2RAD)
                                       : MakeCircle(pQuery->m_Origin, std::max(0.0f, pQuery->m_Radius));
            const float length = std::sqrt(Dot(pQuery->m_Direction, pQuery->m_Direction));
            const bool isCast = length > 0.0f && pQuery->m_Distance > 0.0f;
            if (!isCast && pQuery->m_Distance > 0.0f)
            {
                return 0;
            }
            const Vec2 translation = isCast ? pQuery->m_Direction * (pQuery->m_Distance / length) : Vec2{ 0.0f, 0.0f };
            const std::vector<SQueryHit> vHits = CScriptEngine::Get().GetPhysicsWorld2D().Query(
                *pScene, shape, translation,
                { pQuery->m_IncludeTriggers, pQuery->m_IgnoreEntityId, pQuery->m_LayerMask });
            for (int i = 0; pOutHits && i < std::min(maxHits, static_cast<int>(vHits.size())); ++i)
            {
                const SQueryHit& hit = vHits[static_cast<size_t>(i)];
                const int index = pScene->FindEntityIndexById(hit.m_EntityId);
                CScriptEntity* pEntity =
                    index >= 0 ? AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(index)]) : nullptr;
                pOutHits[i] = { true, pEntity, hit.m_EntityId, hit.m_Point, hit.m_Normal, hit.m_Distance };
            }
            return static_cast<int>(vHits.size());
        }

        void ApplyRigidbody2D(CRigidbody2DComponent& body, ERigidbody2DAction action, const Vec2& value)
        {
            switch (action)
            {
                case ERigidbody2DAction::FORCE:
                    body.AddForce(value);
                    break;
                case ERigidbody2DAction::IMPULSE:
                    body.AddImpulse(value);
                    break;
                case ERigidbody2DAction::TORQUE:
                    body.AddTorque(value.x);
                    break;
                case ERigidbody2DAction::ANGULAR_IMPULSE:
                    body.AddAngularImpulse(value.x);
                    break;
                case ERigidbody2DAction::VELOCITY:
                    body.SetVelocity(value);
                    break;
                case ERigidbody2DAction::ANGULAR_VELOCITY:
                    body.SetAngularVelocity(value.x);
                    break;
                case ERigidbody2DAction::MOVE_POSITION:
                    body.MovePosition(value);
                    break;
                case ERigidbody2DAction::MOVE_ROTATION:
                    body.MoveRotation(value.x);
                    break;
            }
        }

        void SetRigidbody2DProperty(CRigidbody2DComponent& body, ERigidbody2DProperty property, float value)
        {
            switch (property)
            {
                case ERigidbody2DProperty::BODY_TYPE:
                    body.m_BodyType = static_cast<ERigidbody2DType>(std::clamp(static_cast<int>(value), 0, 2));
                    break;
                case ERigidbody2DProperty::MASS:
                    body.m_Mass = std::max(value, 0.0001f);
                    break;
                case ERigidbody2DProperty::LINEAR_DRAG:
                    body.m_LinearDrag = std::max(value, 0.0f);
                    break;
                case ERigidbody2DProperty::ANGULAR_DRAG:
                    body.m_AngularDrag = std::max(value, 0.0f);
                    break;
                case ERigidbody2DProperty::GRAVITY_SCALE:
                    body.m_GravityScale = value;
                    break;
                case ERigidbody2DProperty::FREEZE_ROTATION:
                    body.m_FreezeRotation = value != 0.0f;
                    break;
                default:
                    return;
            }
            body.WakeUp();
        }

        float GetRigidbody2DProperty(const CRigidbody2DComponent& body, ERigidbody2DProperty property)
        {
            switch (property)
            {
                case ERigidbody2DProperty::BODY_TYPE:
                    return static_cast<float>(body.m_BodyType);
                case ERigidbody2DProperty::MASS:
                    return body.m_Mass;
                case ERigidbody2DProperty::LINEAR_DRAG:
                    return body.m_LinearDrag;
                case ERigidbody2DProperty::ANGULAR_DRAG:
                    return body.m_AngularDrag;
                case ERigidbody2DProperty::GRAVITY_SCALE:
                    return body.m_GravityScale;
                case ERigidbody2DProperty::ANGULAR_VELOCITY:
                    return body.m_AngularVelocity;
                case ERigidbody2DProperty::FREEZE_ROTATION:
                    return body.m_FreezeRotation ? 1.0f : 0.0f;
                case ERigidbody2DProperty::IS_GROUNDED:
                    return body.m_IsGrounded ? 1.0f : 0.0f;
                case ERigidbody2DProperty::IS_SLEEPING:
                    return body.m_IsSleeping ? 1.0f : 0.0f;
                default:
                    return 0.0f;
            }
        }

        bool ScriptRaycast(Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers, int ignoreEntityId,
                           std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().Raycast(*pScene, origin, direction, maxDistance, rawHit,
                                                                includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }

            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        bool ScriptSphereCast(Vec3 origin, float radius, Vec3 direction, float maxDistance, bool includeTriggers,
                              int ignoreEntityId, std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().SphereCast(*pScene, origin, radius, direction, maxDistance,
                                                                   rawHit, includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }
            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        bool ScriptBoxCast(Vec3 origin, Vec3 halfExtents, Vec3 direction, float maxDistance, bool includeTriggers,
                           int ignoreEntityId, std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().BoxCast(*pScene, origin, halfExtents, direction, maxDistance,
                                                                rawHit, includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }
            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        int ScriptRaycastAll(Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers, int ignoreEntityId,
                             std::uint32_t layerMask, SRaycastHit* pOutHits, int maxHits)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || maxDistance <= 0.0f || direction.lengthSquared() <= 1e-12f)
            {
                return 0;
            }
            const Vec3 normDir = direction.normalized();
            std::vector<SRaycastHit> vHits;
            float currentDist = 0.0f;
            Vec3 currentOrigin = origin;
            int lastHitId = ignoreEntityId;
            for (int iter = 0; iter < 64 && currentDist < maxDistance; ++iter)
            {
                quark::physics::SPhysicsRaycastHit rawHit;
                if (!CScriptEngine::Get().GetPhysicsWorld().Raycast(*pScene, currentOrigin, normDir,
                                                                    maxDistance - currentDist, rawHit, includeTriggers,
                                                                    lastHitId, layerMask))
                {
                    break;
                }
                SRaycastHit hit{};
                hit.m_Hit = true;
                hit.m_EntityId = rawHit.m_EntityId;
                hit.m_Point = rawHit.m_Point;
                hit.m_Normal = rawHit.m_Normal;
                hit.m_Distance = currentDist + rawHit.m_Distance;
                const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
                if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
                {
                    hit.m_pEntity = AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
                }
                vHits.push_back(hit);
                lastHitId = rawHit.m_EntityId;
                const float advance = std::max(rawHit.m_Distance + 0.005f, 0.005f);
                currentDist += advance;
                currentOrigin = origin + normDir * currentDist;
            }
            if (pOutHits && maxHits > 0)
            {
                const int toWrite = std::min(static_cast<int>(vHits.size()), maxHits);
                for (int i = 0; i < toWrite; ++i)
                {
                    pOutHits[i] = vHits[static_cast<size_t>(i)];
                }
                return toWrite;
            }
            return static_cast<int>(vHits.size());
        }

        int ScriptOverlapSphere(Vec3 center, float radius, bool includeTriggers, int ignoreEntityId,
                                std::uint32_t layerMask, CScriptEntity** ppOutEntities, int maxCount)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || radius < 0.0f)
            {
                return 0;
            }
            int foundCount = 0;
            const int entityCount = static_cast<int>(pScene->m_vEntities.size());
            for (int i = 0; i < entityCount; ++i)
            {
                CEntity& entity = pScene->m_vEntities[static_cast<size_t>(i)];
                if (entity.m_Id == ignoreEntityId || !IsScriptLayerInMask(layerMask, entity.m_Layer))
                {
                    continue;
                }
                const CCollisionComponent* pCol = entity.GetCollisionComponent();
                const CTransformComponent* pTr = entity.GetTransformComponent();
                if (!pCol || !pCol->m_Enabled || !pTr || (!includeTriggers && pCol->m_IsTrigger))
                {
                    continue;
                }
                const Mat4 worldMat = quark::ComposeWorld(*pScene, i);
                const Vec3 colCenter = Vec3(worldMat * pCol->m_Center);
                const Vec3 s = pTr->m_Scale;
                float colRadius = 0.5f;
                if (pCol->m_ColliderType == COLLIDER_SPHERE)
                {
                    colRadius = pCol->m_Radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                }
                else if (pCol->m_ColliderType == COLLIDER_CAPSULE)
                {
                    colRadius = std::max(pCol->m_Radius, pCol->m_Height * 0.5f) *
                        std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                }
                else
                {
                    const Vec3 half = { std::fabs(pCol->m_Size.x * s.x) * 0.5f, std::fabs(pCol->m_Size.y * s.y) * 0.5f,
                                        std::fabs(pCol->m_Size.z * s.z) * 0.5f };
                    const Vec3 clamped = { std::clamp(center.x, colCenter.x - half.x, colCenter.x + half.x),
                                           std::clamp(center.y, colCenter.y - half.y, colCenter.y + half.y),
                                           std::clamp(center.z, colCenter.z - half.z, colCenter.z + half.z) };
                    if ((clamped - center).lengthSquared() <= radius * radius)
                    {
                        if (ppOutEntities && foundCount < maxCount)
                        {
                            ppOutEntities[foundCount] = AcquireScriptEntity(entity);
                        }
                        ++foundCount;
                    }
                    continue;
                }
                const float totalR = radius + colRadius;
                if ((colCenter - center).lengthSquared() <= totalR * totalR)
                {
                    if (ppOutEntities && foundCount < maxCount)
                    {
                        ppOutEntities[foundCount] = AcquireScriptEntity(entity);
                    }
                    ++foundCount;
                }
            }
            return foundCount;
        }

        int ScriptOverlapBox(Vec3 center, Vec3 halfExtents, bool includeTriggers, int ignoreEntityId,
                             std::uint32_t layerMask, CScriptEntity** ppOutEntities, int maxCount)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return 0;
            }
            const Vec3 qHalf = { std::fabs(halfExtents.x), std::fabs(halfExtents.y), std::fabs(halfExtents.z) };
            int foundCount = 0;
            const int entityCount = static_cast<int>(pScene->m_vEntities.size());
            for (int i = 0; i < entityCount; ++i)
            {
                CEntity& entity = pScene->m_vEntities[static_cast<size_t>(i)];
                if (entity.m_Id == ignoreEntityId || !IsScriptLayerInMask(layerMask, entity.m_Layer))
                {
                    continue;
                }
                const CCollisionComponent* pCol = entity.GetCollisionComponent();
                const CTransformComponent* pTr = entity.GetTransformComponent();
                if (!pCol || !pCol->m_Enabled || !pTr || (!includeTriggers && pCol->m_IsTrigger))
                {
                    continue;
                }
                const Mat4 worldMat = quark::ComposeWorld(*pScene, i);
                const Vec3 colCenter = Vec3(worldMat * pCol->m_Center);
                const Vec3 s = pTr->m_Scale;
                Vec3 cHalf = { std::fabs(pCol->m_Size.x * s.x) * 0.5f, std::fabs(pCol->m_Size.y * s.y) * 0.5f,
                               std::fabs(pCol->m_Size.z * s.z) * 0.5f };
                if (pCol->m_ColliderType == COLLIDER_SPHERE)
                {
                    const float r = pCol->m_Radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                    cHalf = { r, r, r };
                }
                else if (pCol->m_ColliderType == COLLIDER_CAPSULE)
                {
                    const float r = pCol->m_Radius * std::max(std::fabs(s.x), std::fabs(s.z));
                    const float h = pCol->m_Height * std::fabs(s.y) * 0.5f;
                    cHalf = { r, std::max(r, h), r };
                }
                if (std::fabs(colCenter.x - center.x) <= (qHalf.x + cHalf.x) &&
                    std::fabs(colCenter.y - center.y) <= (qHalf.y + cHalf.y) &&
                    std::fabs(colCenter.z - center.z) <= (qHalf.z + cHalf.z))
                {
                    if (ppOutEntities && foundCount < maxCount)
                    {
                        ppOutEntities[foundCount] = AcquireScriptEntity(entity);
                    }
                    ++foundCount;
                }
            }
            return foundCount;
        }
    } // anonymous

    void RegisterPhysicsCallbacks()
    {
        g_PhysicsCallbacks.pfnRaycast = [](Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers,
                                           int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptRaycast(origin, direction, maxDistance, includeTriggers, ignoreEntityId,
                                 quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };

        g_PhysicsCallbacks.pfnRaycastMasked = &ScriptRaycast;

        g_PhysicsCallbacks.pfnSphereCast = [](Vec3 origin, float radius, Vec3 direction, float maxDistance,
                                              bool includeTriggers, int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptSphereCast(origin, radius, direction, maxDistance, includeTriggers, ignoreEntityId,
                                    quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };

        g_PhysicsCallbacks.pfnSphereCastMasked = &ScriptSphereCast;

        g_PhysicsCallbacks.pfnBoxCast = [](Vec3 origin, Vec3 halfExtents, Vec3 direction, float maxDistance,
                                           bool includeTriggers, int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptBoxCast(origin, halfExtents, direction, maxDistance, includeTriggers, ignoreEntityId,
                                 quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };

        g_PhysicsCallbacks.pfnBoxCastMasked = &ScriptBoxCast;

        g_PhysicsCallbacks.pfnRaycastAll = [](Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers,
                                              int ignoreEntityId, SRaycastHit* pOutHits, int maxHits) -> int
        {
            return ScriptRaycastAll(origin, direction, maxDistance, includeTriggers, ignoreEntityId,
                                    quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHits, maxHits);
        };

        g_PhysicsCallbacks.pfnRaycastAllMasked = &ScriptRaycastAll;

        g_PhysicsCallbacks.pfnOverlapSphere = [](Vec3 center, float radius, bool includeTriggers, int ignoreEntityId,
                                                 CScriptEntity** ppOutEntities, int maxCount) -> int
        {
            return ScriptOverlapSphere(center, radius, includeTriggers, ignoreEntityId, quark::physics::ALL_LAYERS,
                                       ppOutEntities, maxCount);
        };

        g_PhysicsCallbacks.pfnOverlapSphereMasked = &ScriptOverlapSphere;

        g_PhysicsCallbacks.pfnOverlapBox = [](Vec3 center, Vec3 halfExtents, bool includeTriggers, int ignoreEntityId,
                                              CScriptEntity** ppOutEntities, int maxCount) -> int
        {
            return ScriptOverlapBox(center, halfExtents, includeTriggers, ignoreEntityId, quark::physics::ALL_LAYERS,
                                    ppOutEntities, maxCount);
        };

        g_PhysicsCallbacks.pfnOverlapBoxMasked = &ScriptOverlapBox;

        g_PhysicsCallbacks.pfnAddForce = [](CScriptEntity* pEntity, Vec3 force)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddForce(force);
            }
        };

        g_PhysicsCallbacks.pfnAddImpulse = [](CScriptEntity* pEntity, Vec3 impulse)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddImpulse(impulse);
            }
        };

        g_PhysicsCallbacks.pfnAddTorque = [](CScriptEntity* pEntity, Vec3 torque)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddTorque(torque);
            }
        };

        g_PhysicsCallbacks.pfnSetVelocity = [](CScriptEntity* pEntity, Vec3 velocity)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->SetVelocity(velocity);
            }
        };

        g_PhysicsCallbacks.pfnGetVelocity = [](CScriptEntity* pEntity) -> Vec3
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_Velocity;
            }
            return { 0.0f, 0.0f, 0.0f };
        };

        g_PhysicsCallbacks.pfnSetAngularVelocity = [](CScriptEntity* pEntity, Vec3 angularVelocity)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->SetAngularVelocity(angularVelocity);
            }
        };

        g_PhysicsCallbacks.pfnGetAngularVelocity = [](CScriptEntity* pEntity) -> Vec3
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_AngularVelocity;
            }
            return { 0.0f, 0.0f, 0.0f };
        };

        g_PhysicsCallbacks.pfnIsGrounded = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_IsGrounded;
            }
            return false;
        };

        g_PhysicsCallbacks.pfnSetTrigger = [](CScriptEntity* pEntity, bool isTrigger)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CCollisionComponent* pCol = pEntity->GetRawEntity()->GetCollisionComponent())
            {
                pCol->m_IsTrigger = isTrigger;
            }
        };

        g_PhysicsCallbacks.pfnIsTrigger = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (const CCollisionComponent* pCol = pEntity->GetRawEntity()->GetCollisionComponent())
            {
                return pCol->m_IsTrigger;
            }
            return false;
        };

        g_PhysicsCallbacks.pfnSetGravity = [](Vec3 gravity)
        {
            CScriptEngine::Get().GetPhysicsWorld().SetGravity(gravity);
        };

        g_PhysicsCallbacks.pfnGetGravity = []() -> Vec3
        {
            return CScriptEngine::Get().GetPhysicsWorld().GetGravity();
        };

        g_PhysicsCallbacks.pfnLayerNameToIndex = [](const char* pName) -> int
        {
            return pName ? CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().NameToLayer(pName) : -1;
        };

        g_PhysicsCallbacks.pfnLayerIndexToName = [](int layer, char* pOutBuffer, int bufferSize) -> int
        {
            const std::string name = CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().LayerToName(layer);
            if (pOutBuffer && bufferSize > 0)
            {
                const size_t copyCount = std::min(name.size(), static_cast<size_t>(bufferSize - 1));
                name.copy(pOutBuffer, copyCount);
                pOutBuffer[copyCount] = '\0';
            }
            return static_cast<int>(name.size());
        };

        g_PhysicsCallbacks.pfnIgnoreLayerCollision = [](int layerA, int layerB, bool ignore)
        {
            quark::physics::CPhysicsWorld& world = CScriptEngine::Get().GetPhysicsWorld();
            world.SetLayerCollision(layerA, layerB, !ignore);
            CScriptEngine::Get().GetPhysicsWorld2D().SetLayerSettings(world.GetLayerSettings());
        };

        g_PhysicsCallbacks.pfnQuery2D = &ScriptQuery2D;

        g_PhysicsCallbacks.pfnRigidbody2DApply = [](CScriptEntity* pEntity, int action, Vec2 value)
        {
            CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            if (pBody && std::isfinite(value.x) && std::isfinite(value.y))
            {
                ApplyRigidbody2D(*pBody, static_cast<ERigidbody2DAction>(action), value);
            }
        };

        g_PhysicsCallbacks.pfnRigidbody2DGetVelocity = [](CScriptEntity* pEntity) -> Vec2
        {
            const CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            return pBody ? pBody->m_Velocity : Vec2{ 0.0f, 0.0f };
        };

        g_PhysicsCallbacks.pfnRigidbody2DSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (static_cast<ERigidbody2DProperty>(property) == ERigidbody2DProperty::IS_TRIGGER)
            {
                for (CCollider2DComponent* pCollider :
                     { static_cast<CCollider2DComponent*>(FindOptionalComponent<CBoxCollider2DComponent>(pEntity)),
                       static_cast<CCollider2DComponent*>(FindOptionalComponent<CCircleCollider2DComponent>(pEntity)) })
                {
                    if (pCollider)
                    {
                        pCollider->m_IsTrigger = value != 0.0f;
                    }
                }
                return;
            }
            if (CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
                pBody && std::isfinite(value))
            {
                SetRigidbody2DProperty(*pBody, static_cast<ERigidbody2DProperty>(property), value);
            }
        };

        g_PhysicsCallbacks.pfnRigidbody2DGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            if (static_cast<ERigidbody2DProperty>(property) == ERigidbody2DProperty::IS_TRIGGER)
            {
                const CCollider2DComponent* pCollider = FindOptionalComponent<CBoxCollider2DComponent>(pEntity);
                pCollider = pCollider ? pCollider : FindOptionalComponent<CCircleCollider2DComponent>(pEntity);
                return pCollider && pCollider->m_IsTrigger ? 1.0f : 0.0f;
            }
            const CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            return pBody ? GetRigidbody2DProperty(*pBody, static_cast<ERigidbody2DProperty>(property)) : 0.0f;
        };

        g_PhysicsCallbacks.pfnSetGravity2D = [](Vec2 gravity)
        {
            if (std::isfinite(gravity.x) && std::isfinite(gravity.y))
            {
                CScriptEngine::Get().GetPhysicsWorld2D().SetGravity(gravity);
            }
        };

        g_PhysicsCallbacks.pfnGetGravity2D = []() -> Vec2
        {
            return CScriptEngine::Get().GetPhysicsWorld2D().GetGravity();
        };

        g_PhysicsCallbacks.pfnGetIgnoreLayerCollision = [](int layerA, int layerB) -> bool
        {
            return !CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().CanCollide(layerA, layerB);
        };
    }
} // quark::script
