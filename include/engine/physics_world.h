#ifndef __ENGINE_PHYSICS_WORLD_H__
#define __ENGINE_PHYSICS_WORLD_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/collider_mesh_cache.h"
#include "engine/physics_layers.h"
#include "scene.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace quark::physics
{
    enum class EPhysicsEventType
    {
        COLLISION_ENTER = 0,
        COLLISION_STAY = 1,
        COLLISION_EXIT = 2,
        TRIGGER_ENTER = 3,
        TRIGGER_STAY = 4,
        TRIGGER_EXIT = 5
    };

    struct SPhysicsEvent
    {
        EPhysicsEventType m_Type = EPhysicsEventType::COLLISION_ENTER;
        int m_EntityA = -1;
        int m_EntityB = -1;
        Vec3 m_Point = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Normal = { 0.0f, 1.0f, 0.0f };
        float m_Penetration = 0.0f;
    };

    struct SPhysicsRaycastHit
    {
        bool m_Hit = false;
        int m_EntityId = -1;
        Vec3 m_Point = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Normal = { 0.0f, 1.0f, 0.0f };
        float m_Distance = 0.0f;
    };

    struct SContactManifold
    {
        Vec3 m_Point = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Normal = { 0.0f, 1.0f, 0.0f };
        float m_Penetration = 0.0f;
        bool m_HasContact = false;
    };

    struct SInertiaTensorInfo
    {
        Vec3 m_Diagonal = { 1.0f, 1.0f, 1.0f };
        Vec3 m_RotationDeg = { 0.0f, 0.0f, 0.0f };
    };

    class CPhysicsWorld
    {
    public:
        static SInertiaTensorInfo ComputeInertiaTensor(const CEntity& entity, float mass);

        void Reset();
        void RemapEntityIds(const std::unordered_map<int, int>& oldIdToNewId);
        void SyncBeforeFixedSteps(CScene& scene);
        void Step(CScene& scene, float fixedDeltaTime, std::vector<SPhysicsEvent>& vOutEvents);
        void ApplyInterpolation(CScene& scene, float alpha, float remainderTime);

        bool Raycast(const CScene& scene, const Vec3& origin, const Vec3& direction, float maxDistance,
                     SPhysicsRaycastHit& outHit, bool includeTriggers = false, int ignoreEntityId = -1,
                     std::uint32_t layerMask = DEFAULT_RAYCAST_LAYERS) const;

        bool SphereCast(const CScene& scene, const Vec3& origin, float radius, const Vec3& direction, float maxDistance,
                        SPhysicsRaycastHit& outHit, bool includeTriggers = false, int ignoreEntityId = -1,
                        std::uint32_t layerMask = DEFAULT_RAYCAST_LAYERS) const;

        bool BoxCast(const CScene& scene, const Vec3& origin, const Vec3& halfExtents, const Vec3& direction,
                     float maxDistance, SPhysicsRaycastHit& outHit, bool includeTriggers = false,
                     int ignoreEntityId = -1, std::uint32_t layerMask = DEFAULT_RAYCAST_LAYERS) const;

        void SetLayerSettings(const SPhysicsLayerSettings& settings)
        {
            m_LayerSettings = settings;
        }

        const SPhysicsLayerSettings& GetLayerSettings() const
        {
            return m_LayerSettings;
        }

        void SetLayerCollision(int layerA, int layerB, bool collide)
        {
            m_LayerSettings.SetCollision(layerA, layerB, collide);
        }

        void SetGravity(const Vec3& gravity)
        {
            m_Gravity = gravity;
        }

        Vec3 GetGravity() const
        {
            return m_Gravity;
        }

    private:
        struct SWorldCollider
        {
            int m_EntityIndex = -1;
            int m_EntityId = -1;
            int m_Layer = DEFAULT_LAYER;
            EColliderType m_Type = COLLIDER_BOX;
            bool m_IsTrigger = false;
            bool m_Convex = false;
            bool m_HasBody = false;
            bool m_FollowsBody = false;
            Vec3 m_Center = { 0.0f, 0.0f, 0.0f };
            Vec3 m_BoxMin = { 0.0f, 0.0f, 0.0f };
            Vec3 m_BoxMax = { 0.0f, 0.0f, 0.0f };
            Vec3 m_BoxAxisX = { 0.5f, 0.0f, 0.0f };
            Vec3 m_BoxAxisY = { 0.0f, 0.5f, 0.0f };
            Vec3 m_BoxAxisZ = { 0.0f, 0.0f, 0.5f };
            Vec3 m_SegmentA = { 0.0f, 0.0f, 0.0f };
            Vec3 m_SegmentB = { 0.0f, 0.0f, 0.0f };
            float m_Radius = 0.5f;
            BoundingBox m_BroadphaseBounds{};
            std::shared_ptr<const SColliderMesh> m_pMesh;
        };

        bool RaycastInternal(const CScene& scene, const Vec3& origin, const Vec3& direction, float maxDistance,
                             SPhysicsRaycastHit& outHit, bool includeTriggers, int ignoreEntityId, bool staticOnly,
                             std::uint32_t layerMask) const;

        SWorldCollider BuildWorldCollider(const CScene& scene, int entityIndex,
                                          const CCollisionComponent& collider) const;
        SWorldCollider BuildStepCollider(const CScene& scene, int entityIndex) const;
        void BuildStepColliders(const CScene& scene);
        static bool OverlapsAabb(const BoundingBox& a, const BoundingBox& b);
        std::uint32_t LayerCollisionMask(int layer) const
        {
            return SPhysicsLayerSettings::IsValidLayer(layer)
                ? m_LayerSettings.m_aCollisionMasks[static_cast<size_t>(layer)]
                : ALL_LAYERS;
        }
        static SContactManifold TestColliders(const SWorldCollider& a, const SWorldCollider& b);

        Vec3 m_Gravity = { 0.0f, -9.81f, 0.0f };
        SPhysicsLayerSettings m_LayerSettings;
        std::unordered_set<std::uint64_t> m_PreviousCollisions;
        std::unordered_set<std::uint64_t> m_PreviousTriggers;
        std::vector<SWorldCollider> m_vWorldColliders;
        std::vector<std::size_t> m_vBodyColliders;
        mutable CColliderMeshCache m_ColliderMeshes;
    };
} // quark::physics

#endif // __ENGINE_PHYSICS_WORLD_H__
