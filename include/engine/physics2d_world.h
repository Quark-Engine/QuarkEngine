#ifndef __ENGINE_PHYSICS2D_WORLD_H__
#define __ENGINE_PHYSICS2D_WORLD_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/physics2d_geometry.h"
#include "engine/physics_layers.h"
#include "engine/physics_world.h"
#include "engine/tile_collider_cache.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

class CCollider2DComponent;
class CRigidbody2DComponent;
class CScene;

namespace quark::physics2d
{
    struct SPhysicsEvent
    {
        physics::EPhysicsEventType m_Type = physics::EPhysicsEventType::COLLISION_ENTER;
        int m_EntityA = -1;
        int m_EntityB = -1;
        int m_BodyA = -1;
        int m_BodyB = -1;
        Vec2 m_Point = { 0.0f, 0.0f };
        Vec2 m_Normal = { 0.0f, 1.0f };
        Vec2 m_RelativeVelocity = { 0.0f, 0.0f };
        float m_Impulse = 0.0f;
    };

    struct SQueryFilter
    {
        bool m_IncludeTriggers = false;
        int m_IgnoreEntityId = -1;
        std::uint32_t m_LayerMask = physics::DEFAULT_RAYCAST_LAYERS;
    };

    struct SQueryHit
    {
        int m_EntityId = -1;
        Vec2 m_Point = { 0.0f, 0.0f };
        Vec2 m_Normal = { 0.0f, 0.0f };
        float m_Distance = 0.0f;
    };

    class CPhysicsWorld2D
    {
    public:
        void Reset();
        void RemapEntityIds(const std::unordered_map<int, int>& oldIdToNewId);
        void SyncBeforeFixedSteps(CScene& scene);
        void Step(CScene& scene, float fixedDeltaTime, std::vector<SPhysicsEvent>& vOutEvents);
        void ApplyInterpolation(CScene& scene, float alpha, float remainderTime);
        std::vector<SQueryHit> Query(const CScene& scene, const SShape& shape, const Vec2& translation,
                                     const SQueryFilter& filter);

        void SetGravity(const Vec2& gravity)
        {
            m_Gravity = gravity;
        }
        const Vec2& GetGravity() const
        {
            return m_Gravity;
        }
        void SetLayerSettings(const physics::SPhysicsLayerSettings& settings)
        {
            m_LayerSettings = settings;
        }

    private:
        struct SBody
        {
            CRigidbody2DComponent* m_pComponent = nullptr;
            int m_EntityIndex = -1;
            int m_EntityId = -1;
            int m_Island = 0;
            Vec2 m_Origin = { 0.0f, 0.0f };
            Vec2 m_Center = { 0.0f, 0.0f };
            float m_Angle = 0.0f;
            Vec2 m_DeltaPosition = { 0.0f, 0.0f };
            float m_DeltaAngle = 0.0f;
            Vec2 m_Velocity = { 0.0f, 0.0f };
            float m_AngularVelocity = 0.0f;
            Vec2 m_InverseMass = { 0.0f, 0.0f };
            float m_InverseInertia = 0.0f;
            float m_Extent = 0.0f;
            bool m_IsDynamic = false;
            bool m_IsAwake = false;
            bool m_ShouldWake = false;
        };

        struct SSweepHit
        {
            bool m_Hit = false;
            float m_Fraction = 1.0f;
            Vec2 m_Normal = { 0.0f, 0.0f };
        };

        struct SCollider
        {
            const CCollider2DComponent* m_pComponent = nullptr;
            int m_Key = -1;
            int m_EntityId = -1;
            int m_Layer = 0;
            int m_Body = 0;
            SShape m_Shape;
            SBounds m_Bounds;
            bool m_IsStaticTile = false;
            bool m_HasChanged = false;
        };

        struct STileLayer
        {
            SCollider m_Collider;
            const CTileColliderCache::SEntry* m_pEntry = nullptr;
            std::size_t m_InsertIndex = 0;
        };

        struct SContactPoint
        {
            Vec2 m_ArmA = { 0.0f, 0.0f };
            Vec2 m_ArmB = { 0.0f, 0.0f };
            float m_Separation = 0.0f;
            float m_NormalMass = 0.0f;
            float m_TangentMass = 0.0f;
            float m_NormalImpulse = 0.0f;
            float m_TangentImpulse = 0.0f;
            float m_MaxNormalImpulse = 0.0f;
            float m_ApproachVelocity = 0.0f;
            std::uint32_t m_Id = 0;
        };

        struct SContact
        {
            std::uint64_t m_Key = 0;
            int m_ColliderA = 0;
            int m_ColliderB = 0;
            int m_BodyA = 0;
            int m_BodyB = 0;
            float m_Friction = 0.0f;
            float m_Bounciness = 0.0f;
            SManifold m_Manifold;
            Vec2 m_RelativeVelocity = { 0.0f, 0.0f };
            std::array<SContactPoint, 2> m_aPoints = {};
            bool m_IsActive = false;
        };

        struct SImpulseCache
        {
            std::array<std::uint32_t, 2> m_aIds = {};
            std::array<Vec2, 2> m_aImpulses = {};
            int m_Count = 0;
        };

        static SCollider MakeTileCollider(const STileLayer& layer, int piece);
        static std::vector<SCollider> InsertTiles(const std::vector<SCollider>& vColliders,
                                                  const std::vector<STileLayer>& vLayers,
                                                  const std::vector<SBounds>& vRegions);

        std::vector<SCollider> CollectColliders(const CScene& scene, const std::vector<int>& vBodyByEntity,
                                                std::vector<STileLayer>& vOutLayers);
        void AppendTilemapColliders(const CScene& scene, int entityIndex, const std::vector<int>& vBodyByEntity,
                                    std::vector<SCollider>& vOutColliders, std::vector<STileLayer>& vOutLayers);
        bool IsStaticBody(int bodyIndex) const;
        std::vector<SBounds> FindActiveRegions(const std::vector<SCollider>& vColliders) const;

        std::vector<int> BuildBodies(CScene& scene);
        void ComputeMasses();
        void ApplyMoveTargets(float deltaTime);
        std::vector<std::pair<int, int>> FindPairs() const;
        void BuildContacts(const std::vector<std::pair<int, int>>& vPairs);
        void WakeMovedColliders();
        void BuildIslands();
        void PrepareContacts();
        void Solve(float deltaTime);
        void IntegrateVelocities(float substep, bool firstSubstep);
        void WarmStart();
        void SolveContacts(float substep, bool useBias);
        void ApplyRestitution();
        void SweepAgainst(const SShape& shape, const Vec2& movement, const SBounds& sweptBounds,
                          const SCollider& target, SSweepHit& inOutHit) const;
        SSweepHit SweepBody(int bodyIndex, const Vec2& offset, const Vec2& movement) const;
        void SweepContinuousBodies();
        void StoreImpulses();
        void WriteBack(CScene& scene, float deltaTime);
        void EmitEvents(std::vector<SPhysicsEvent>& vOutEvents);
        Vec2 RelativeVelocity(const SContact& contact, const SContactPoint& point) const;
        void ApplyImpulse(const SContact& contact, const SContactPoint& point, const Vec2& impulse);
        bool ShouldCollide(const SCollider& first, const SCollider& second) const;

        SBody& Body(int index)
        {
            return m_vBodies[static_cast<size_t>(index)];
        }
        const SBody& Body(int index) const
        {
            return m_vBodies[static_cast<size_t>(index)];
        }
        const SCollider& Collider(int index) const
        {
            return m_vColliders[static_cast<size_t>(index)];
        }

        Vec2 m_Gravity = { 0.0f, -9.81f };
        physics::SPhysicsLayerSettings m_LayerSettings;
        std::vector<SBody> m_vBodies;
        std::vector<SCollider> m_vColliders;
        std::vector<STileLayer> m_vTileLayers;
        CTileColliderCache m_TileColliders;
        std::vector<SContact> m_vContacts;
        std::vector<SPhysicsEvent> m_vTriggerOverlaps;
        std::unordered_map<std::uint64_t, SImpulseCache> m_ImpulseCache;
        std::unordered_map<std::uint64_t, SPhysicsEvent> m_PreviousEvents;
        std::unordered_map<int, SBounds> m_PreviousBounds;
        std::unordered_map<int, std::uint64_t> m_ContactHashes;
    };
} // quark::physics2d

#endif // __ENGINE_PHYSICS2D_WORLD_H__
