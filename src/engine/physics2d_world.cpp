#include "engine/physics2d_world.h"

#include "component.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace quark::physics2d
{
    namespace
    {
        constexpr int SUBSTEP_COUNT = 4;
        constexpr float SLOP = 0.005f;
        constexpr float CONTACT_MARGIN = 4.0f * SLOP;
        constexpr int MAX_SWEEPS = 4;
        constexpr float CONTACT_HERTZ = 30.0f;
        constexpr float CONTACT_DAMPING = 10.0f;
        constexpr float MAX_PUSH_SPEED = 3.0f;
        constexpr float RESTITUTION_THRESHOLD = 1.0f;
        constexpr float SLEEP_SPEED = 0.05f;
        constexpr float TIME_TO_SLEEP = 0.5f;
        constexpr float GROUND_NORMAL = 0.5f;
        constexpr float MOVE_TOLERANCE = 0.0001f;
        constexpr float MAX_SPEED = 100000.0f;
        constexpr int MAX_HIERARCHY_DEPTH = 64;
        constexpr int TILE_PIECES_PER_ENTITY = 8192;

        struct SSoftness
        {
            float m_BiasRate = 0.0f;
            float m_MassScale = 1.0f;
            float m_ImpulseScale = 0.0f;
        };

        SSoftness MakeSoftness(float hertz, float dampingRatio, float deltaTime)
        {
            const float omega = 2.0f * PI * hertz;
            const float damping = 2.0f * dampingRatio + deltaTime * omega;
            const float stiffness = deltaTime * omega * damping;
            const float scale = 1.0f / (1.0f + stiffness);
            return { omega / damping, stiffness * scale, scale };
        }

        std::uint64_t PairKey(int first, int second)
        {
            return static_cast<std::uint64_t>(static_cast<std::uint32_t>(std::min(first, second))) << 32 |
                static_cast<std::uint32_t>(std::max(first, second));
        }

        std::uint64_t EventKey(const SPhysicsEvent& event)
        {
            const bool trigger = event.m_Type >= physics::EPhysicsEventType::TRIGGER_ENTER;
            return PairKey(event.m_EntityA, event.m_EntityB) << 1 | (trigger ? 1u : 0u);
        }

        std::uint64_t HashKey(std::uint64_t key)
        {
            return (key ^ key >> 29) * 0x9E3779B97F4A7C15ull;
        }

        float MatrixAngle(const Mat4& matrix)
        {
            return std::atan2(matrix.m[1], matrix.m[0]);
        }

        float WrapAngle(float angle)
        {
            return std::remainder(angle, 2.0f * PI);
        }

        float Length(const Vec2& vector)
        {
            return std::sqrt(Dot(vector, vector));
        }

        Vec2 Multiply(const Vec2& first, const Vec2& second)
        {
            return { first.x * second.x, first.y * second.y };
        }

        bool IsFinite(const Vec2& vector)
        {
            return std::isfinite(vector.x) && std::isfinite(vector.y);
        }

        Vec2 ClampSpeed(const Vec2& velocity)
        {
            if (!IsFinite(velocity))
            {
                return { 0.0f, 0.0f };
            }
            return { std::clamp(velocity.x, -MAX_SPEED, MAX_SPEED), std::clamp(velocity.y, -MAX_SPEED, MAX_SPEED) };
        }

        bool UsesPhysics2D(const CEntity& entity)
        {
            const CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>();
            const CRigidbodyComponent* pBody3D = entity.GetRigidbodyComponent();
            return pBody && pBody->m_Enabled && entity.GetTransformComponent() && (!pBody3D || !pBody3D->m_Enabled);
        }

        bool IsValidEntity(const CScene& scene, int entityIndex)
        {
            return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size());
        }

        int FindBody(const CScene& scene, int entityIndex, const std::vector<int>& vBodyByEntity)
        {
            if (vBodyByEntity.empty())
            {
                return 0;
            }
            for (int depth = 0; depth < MAX_HIERARCHY_DEPTH && IsValidEntity(scene, entityIndex); ++depth)
            {
                if (vBodyByEntity[static_cast<size_t>(entityIndex)] > 0)
                {
                    return vBodyByEntity[static_cast<size_t>(entityIndex)];
                }
                entityIndex = scene.m_vEntities[static_cast<size_t>(entityIndex)].m_ParentId;
            }
            return 0;
        }

        int HierarchyDepth(const CScene& scene, int entityIndex)
        {
            int depth = 0;
            entityIndex = scene.m_vEntities[static_cast<size_t>(entityIndex)].m_ParentId;
            while (depth < MAX_HIERARCHY_DEPTH && IsValidEntity(scene, entityIndex))
            {
                ++depth;
                entityIndex = scene.m_vEntities[static_cast<size_t>(entityIndex)].m_ParentId;
            }
            return depth;
        }

        void MoveEntityTo(CScene& scene, int entityIndex, const Vec2& position, float angle)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
            const Mat4 world = ComposeWorld(scene, entityIndex);
            const Mat4 parentWorld = ParentWorld(scene, entity);
            const float angleDelta = WrapAngle(angle - MatrixAngle(world)) * RAD2DEG;
            const bool isMirrored = parentWorld.m[0] * parentWorld.m[5] < parentWorld.m[1] * parentWorld.m[4];
            const Vec3 target = { position.x, position.y, world.m[14] };
            CTransformComponent& transform =
                *scene.m_vEntities[static_cast<size_t>(entityIndex)].GetTransformComponent();
            transform.ClearLocalMatrixOverride();
            Mat4 inverseParent;
            transform.m_Position = TryInvertAffine(parentWorld, inverseParent) ? Vec3(inverseParent * target) : target;
            transform.m_Rotation.z += isMirrored ? -angleDelta : angleDelta;
        }

        bool BoundsDiffer(const SBounds& first, const SBounds& second)
        {
            const auto differs = [](const Vec2& left, const Vec2& right)
            {
                return std::fabs(left.x - right.x) > MOVE_TOLERANCE || std::fabs(left.y - right.y) > MOVE_TOLERANCE;
            };
            return differs(first.m_Min, second.m_Min) || differs(first.m_Max, second.m_Max);
        }
    } // anonymous

    void CPhysicsWorld2D::Reset()
    {
        m_vBodies.clear();
        m_vColliders.clear();
        m_vTileLayers.clear();
        m_TileColliders.Clear();
        m_vContacts.clear();
        m_vTriggerOverlaps.clear();
        m_ImpulseCache.clear();
        m_PreviousEvents.clear();
        m_PreviousBounds.clear();
        m_ContactHashes.clear();
    }

    void CPhysicsWorld2D::RemapEntityIds(const std::unordered_map<int, int>& oldIdToNewId)
    {
        const auto remap = [&oldIdToNewId](int& entityId)
        {
            const auto it = oldIdToNewId.find(entityId);
            entityId = it != oldIdToNewId.end() ? it->second : -1;
            return entityId >= 0;
        };
        std::unordered_map<std::uint64_t, SPhysicsEvent> remapped;
        for (const auto& [key, previousEvent] : m_PreviousEvents)
        {
            SPhysicsEvent event = previousEvent;
            if (remap(event.m_EntityA) && remap(event.m_EntityB))
            {
                remap(event.m_BodyA);
                remap(event.m_BodyB);
                remapped.emplace(EventKey(event), event);
            }
        }
        Reset();
        m_PreviousEvents = std::move(remapped);
    }

    void CPhysicsWorld2D::SyncBeforeFixedSteps(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            if (!UsesPhysics2D(entity))
            {
                continue;
            }
            CRigidbody2DComponent& body = *entity.Get<CRigidbody2DComponent>();
            CTransformComponent& transform = *entity.GetTransformComponent();
            const auto sync = [&body](Vec3& value, const Vec3& rendered, Vec3& simulated, Vec3& previous)
            {
                if (body.m_HasInterpolationState && (value - rendered).lengthSquared() <= 1e-10f)
                {
                    value = simulated;
                    return;
                }
                simulated = value;
                previous = value;
            };
            sync(transform.m_Position, body.m_LastRenderedPosition, body.m_PhysicsPosition, body.m_PrevPosition);
            sync(transform.m_Rotation, body.m_LastRenderedRotation, body.m_PhysicsRotation, body.m_PrevRotation);
            body.m_HasInterpolationState = true;
        }
    }

    void CPhysicsWorld2D::ApplyInterpolation(CScene& scene, float alpha, float remainderTime)
    {
        const float factor = std::clamp(alpha, 0.0f, 1.0f);
        bool changed = false;
        for (CEntity& entity : scene.m_vEntities)
        {
            if (!UsesPhysics2D(entity) || !entity.Get<CRigidbody2DComponent>()->m_HasInterpolationState)
            {
                continue;
            }
            CRigidbody2DComponent& body = *entity.Get<CRigidbody2DComponent>();
            CTransformComponent& transform = *entity.GetTransformComponent();
            transform.m_Position = body.m_PhysicsPosition;
            transform.m_Rotation = body.m_PhysicsRotation;
            if (body.m_Interpolate == ERigidbodyInterpolate::INTERPOLATE)
            {
                transform.m_Position = body.m_PrevPosition + (body.m_PhysicsPosition - body.m_PrevPosition) * factor;
                transform.m_Rotation = body.m_PrevRotation + (body.m_PhysicsRotation - body.m_PrevRotation) * factor;
                changed = true;
            }
            else if (body.m_Interpolate == ERigidbodyInterpolate::EXTRAPOLATE && !body.m_IsSleeping &&
                     body.m_BodyType != ERigidbody2DType::STATIC)
            {
                const float deltaTime = std::max(0.0f, remainderTime);
                transform.m_Position.x += body.m_Velocity.x * deltaTime;
                transform.m_Position.y += body.m_Velocity.y * deltaTime;
                transform.m_Rotation.z += body.m_AngularVelocity * deltaTime;
                changed = true;
            }
            body.m_LastRenderedPosition = transform.m_Position;
            body.m_LastRenderedRotation = transform.m_Rotation;
        }
        if (changed)
        {
            scene.BumpTransformRevision();
        }
    }

    void CPhysicsWorld2D::Step(CScene& scene, float fixedDeltaTime, std::vector<SPhysicsEvent>& vOutEvents)
    {
        vOutEvents.clear();
        if (fixedDeltaTime <= 0.0f)
        {
            return;
        }
        const std::vector<int> vBodyByEntity = BuildBodies(scene);
        if (m_vBodies.size() == 1 && m_PreviousEvents.empty())
        {
            return;
        }
        m_vTileLayers.clear();
        const std::vector<SCollider> vColliders = CollectColliders(scene, vBodyByEntity, m_vTileLayers);
        m_vColliders = InsertTiles(vColliders, m_vTileLayers, FindActiveRegions(vColliders));
        ComputeMasses();
        ApplyMoveTargets(fixedDeltaTime);
        BuildContacts(FindPairs());
        WakeMovedColliders();
        BuildIslands();
        PrepareContacts();
        Solve(fixedDeltaTime);
        SweepContinuousBodies();
        StoreImpulses();
        WriteBack(scene, fixedDeltaTime);
        EmitEvents(vOutEvents);
        m_TileColliders.EndStep();
    }

    std::vector<int> CPhysicsWorld2D::BuildBodies(CScene& scene)
    {
        m_vBodies.clear();
        m_vBodies.emplace_back();
        std::vector<int> vBodyByEntity(scene.m_vEntities.size(), 0);
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            if (!UsesPhysics2D(entity))
            {
                continue;
            }
            CRigidbody2DComponent& component = *entity.Get<CRigidbody2DComponent>();
            const Mat4 world = ComposeWorld(scene, i);
            SBody body;
            body.m_pComponent = &component;
            body.m_EntityIndex = i;
            body.m_EntityId = entity.m_Id;
            body.m_Island = static_cast<int>(m_vBodies.size());
            body.m_Origin = { world.m[12], world.m[13] };
            body.m_Center = body.m_Origin;
            body.m_Angle = MatrixAngle(world);
            body.m_IsDynamic = component.IsDynamic();
            body.m_IsAwake = body.m_IsDynamic && !component.m_IsSleeping;
            if (component.m_BodyType != ERigidbody2DType::STATIC)
            {
                body.m_Velocity = ClampSpeed(component.m_Velocity);
                body.m_AngularVelocity =
                    std::isfinite(component.m_AngularVelocity) ? component.m_AngularVelocity * DEG2RAD : 0.0f;
            }
            component.m_IsGrounded = false;
            component.m_PrevPosition = entity.GetTransformComponent()->m_Position;
            component.m_PrevRotation = entity.GetTransformComponent()->m_Rotation;
            vBodyByEntity[static_cast<size_t>(i)] = body.m_Island;
            m_vBodies.push_back(body);
        }
        return vBodyByEntity;
    }

    bool CPhysicsWorld2D::IsStaticBody(int bodyIndex) const
    {
        return bodyIndex == 0 || Body(bodyIndex).m_pComponent->m_BodyType == ERigidbody2DType::STATIC;
    }

    CPhysicsWorld2D::SCollider CPhysicsWorld2D::MakeTileCollider(const STileLayer& layer, int piece)
    {
        const STilePiece& tilePiece = layer.m_pEntry->m_vPieces[static_cast<size_t>(piece)];
        SCollider collider = layer.m_Collider;
        collider.m_Key = -1 - (collider.m_EntityId * TILE_PIECES_PER_ENTITY + piece % TILE_PIECES_PER_ENTITY);
        collider.m_Shape = tilePiece.m_Shape;
        collider.m_Bounds = tilePiece.m_Bounds;
        return collider;
    }

    void CPhysicsWorld2D::AppendTilemapColliders(const CScene& scene, int entityIndex,
                                                 const std::vector<int>& vBodyByEntity,
                                                 std::vector<SCollider>& vOutColliders,
                                                 std::vector<STileLayer>& vOutLayers)
    {
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
        const CTilemapCollider2DComponent* pCollider = entity.Get<CTilemapCollider2DComponent>();
        const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
        if (!pCollider || !pCollider->m_Enabled || !pTilemap || !entity.GetTransformComponent())
        {
            return;
        }
        STileLayer layer;
        layer.m_Collider.m_pComponent = pCollider;
        layer.m_Collider.m_EntityId = entity.m_Id;
        layer.m_Collider.m_Layer = entity.m_Layer;
        layer.m_Collider.m_Body = FindBody(scene, entityIndex, vBodyByEntity);
        layer.m_Collider.m_IsStaticTile = IsStaticBody(layer.m_Collider.m_Body);
        layer.m_pEntry =
            &m_TileColliders.GetEntry(entity.m_Id, *pTilemap, pCollider->m_Offset, ComposeWorld(scene, entityIndex));
        layer.m_Collider.m_HasChanged = m_TileColliders.HasChanged(*layer.m_pEntry);
        layer.m_InsertIndex = vOutColliders.size();
        if (layer.m_Collider.m_IsStaticTile)
        {
            vOutLayers.push_back(layer);
            return;
        }
        for (int piece = 0; piece < static_cast<int>(layer.m_pEntry->m_vPieces.size()); ++piece)
        {
            vOutColliders.push_back(MakeTileCollider(layer, piece));
        }
    }

    std::vector<SBounds> CPhysicsWorld2D::FindActiveRegions(const std::vector<SCollider>& vColliders) const
    {
        std::vector<SBounds> vRegions;
        for (const SCollider& collider : vColliders)
        {
            if (!IsStaticBody(collider.m_Body))
            {
                vRegions.push_back(SweepBounds(collider.m_Bounds, { 0.0f, 0.0f }, 2.0f * CONTACT_MARGIN));
            }
        }
        return vRegions;
    }

    std::vector<CPhysicsWorld2D::SCollider> CPhysicsWorld2D::InsertTiles(const std::vector<SCollider>& vColliders,
                                                                         const std::vector<STileLayer>& vLayers,
                                                                         const std::vector<SBounds>& vRegions)
    {
        std::vector<SCollider> vResult;
        vResult.reserve(vColliders.size());
        size_t copied = 0;
        const auto copyUntil = [&](size_t end)
        {
            for (; copied < end; ++copied)
            {
                vResult.push_back(vColliders[copied]);
            }
        };
        for (const STileLayer& layer : vLayers)
        {
            copyUntil(layer.m_InsertIndex);
            for (const int piece : layer.m_pEntry->FindPieces(vRegions))
            {
                vResult.push_back(MakeTileCollider(layer, piece));
            }
        }
        copyUntil(vColliders.size());
        return vResult;
    }

    std::vector<CPhysicsWorld2D::SCollider> CPhysicsWorld2D::CollectColliders(const CScene& scene,
                                                                              const std::vector<int>& vBodyByEntity,
                                                                              std::vector<STileLayer>& vOutLayers)
    {
        std::vector<SCollider> vColliders;
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const CCollider2DComponent* apComponents[] = { entity.Get<CBoxCollider2DComponent>(),
                                                           entity.Get<CCircleCollider2DComponent>() };
            for (int kind = 0; kind < 2; ++kind)
            {
                const CCollider2DComponent* pComponent = apComponents[kind];
                if (!pComponent || !pComponent->m_Enabled || !entity.GetTransformComponent())
                {
                    continue;
                }
                SCollider collider;
                collider.m_Shape = MakeShape(*pComponent, ComposeWorld(scene, i));
                if (collider.m_Shape.m_PointCount == 0)
                {
                    continue;
                }
                collider.m_pComponent = pComponent;
                collider.m_Key = entity.m_Id * 2 + kind;
                collider.m_EntityId = entity.m_Id;
                collider.m_Layer = entity.m_Layer;
                collider.m_Body = FindBody(scene, i, vBodyByEntity);
                collider.m_Bounds = ComputeBounds(collider.m_Shape);
                vColliders.push_back(collider);
            }
            AppendTilemapColliders(scene, i, vBodyByEntity, vColliders, vOutLayers);
        }
        return vColliders;
    }

    void CPhysicsWorld2D::ComputeMasses()
    {
        std::vector<SMassData> vMasses(m_vBodies.size());
        for (const SCollider& collider : m_vColliders)
        {
            if (collider.m_Body == 0 || collider.m_pComponent->m_IsTrigger)
            {
                continue;
            }
            const SMassData shapeMass = ComputeMass(collider.m_Shape);
            const Vec2 arm = shapeMass.m_Center - Body(collider.m_Body).m_Origin;
            SMassData& total = vMasses[static_cast<size_t>(collider.m_Body)];
            total.m_Area += shapeMass.m_Area;
            total.m_Center = total.m_Center + arm * shapeMass.m_Area;
            total.m_Inertia += shapeMass.m_Inertia + shapeMass.m_Area * Dot(arm, arm);
        }
        for (size_t index = 1; index < m_vBodies.size(); ++index)
        {
            SBody& body = m_vBodies[index];
            if (!body.m_IsDynamic)
            {
                continue;
            }
            const CRigidbody2DComponent& component = *body.m_pComponent;
            const SMassData& total = vMasses[index];
            const float inverseMass = component.GetInverseMass();
            body.m_InverseMass = { component.m_FreezePositionX ? 0.0f : inverseMass,
                                   component.m_FreezePositionY ? 0.0f : inverseMass };
            float inertiaPerMass = 1.0f;
            if (total.m_Area > 0.0f)
            {
                const Vec2 center = total.m_Center * (1.0f / total.m_Area);
                body.m_Center = body.m_Origin + center;
                inertiaPerMass = total.m_Inertia / total.m_Area - Dot(center, center);
            }
            if (!component.m_FreezeRotation && inertiaPerMass > 0.0f)
            {
                body.m_InverseInertia = inverseMass / inertiaPerMass;
            }
        }
        for (const SCollider& collider : m_vColliders)
        {
            SBody& body = Body(collider.m_Body);
            body.m_Extent = std::max({ body.m_Extent, Length(collider.m_Bounds.m_Min - body.m_Center),
                                       Length(collider.m_Bounds.m_Max - body.m_Center) });
        }
    }

    void CPhysicsWorld2D::ApplyMoveTargets(float deltaTime)
    {
        for (size_t index = 1; index < m_vBodies.size(); ++index)
        {
            SBody& body = m_vBodies[index];
            const CRigidbody2DComponent& component = *body.m_pComponent;
            if ((!component.m_HasMoveTarget && !component.m_HasRotationTarget) ||
                component.m_BodyType == ERigidbody2DType::STATIC)
            {
                continue;
            }
            const float angle = component.m_HasRotationTarget
                ? WrapAngle(component.m_RotationTarget * DEG2RAD - body.m_Angle)
                : body.m_AngularVelocity * deltaTime;
            const Vec2 origin =
                component.m_HasMoveTarget ? component.m_MoveTarget : body.m_Origin + body.m_Velocity * deltaTime;
            const Vec2 center = origin + Rotate(body.m_Center - body.m_Origin, angle);
            body.m_Velocity = ClampSpeed((center - body.m_Center) * (1.0f / deltaTime));
            body.m_AngularVelocity = angle / deltaTime;
        }
    }

    bool CPhysicsWorld2D::ShouldCollide(const SCollider& first, const SCollider& second) const
    {
        if (first.m_Body == second.m_Body || !m_LayerSettings.CanCollide(first.m_Layer, second.m_Layer))
        {
            return false;
        }
        const SBody& bodyA = Body(first.m_Body);
        const SBody& bodyB = Body(second.m_Body);
        if (first.m_pComponent->m_IsTrigger || second.m_pComponent->m_IsTrigger)
        {
            const auto isMovable = [](const SBody& body)
            {
                return body.m_pComponent && body.m_pComponent->m_BodyType != ERigidbody2DType::STATIC;
            };
            return isMovable(bodyA) || isMovable(bodyB);
        }
        return bodyA.m_IsDynamic || bodyB.m_IsDynamic;
    }

    std::vector<std::pair<int, int>> CPhysicsWorld2D::FindPairs() const
    {
        std::vector<int> vOrder(m_vColliders.size());
        std::iota(vOrder.begin(), vOrder.end(), 0);
        std::sort(vOrder.begin(), vOrder.end(),
                  [this](int left, int right)
                  {
                      return Collider(left).m_Bounds.m_Min.x < Collider(right).m_Bounds.m_Min.x;
                  });
        std::vector<std::pair<int, int>> vPairs;
        std::vector<int> vActive;
        for (const int current : vOrder)
        {
            const SCollider& collider = Collider(current);
            std::erase_if(vActive,
                          [&](int other)
                          {
                              return Collider(other).m_Bounds.m_Max.x + CONTACT_MARGIN < collider.m_Bounds.m_Min.x;
                          });
            for (const int other : vActive)
            {
                const SCollider& candidate = Collider(other);
                if (candidate.m_Bounds.m_Min.y <= collider.m_Bounds.m_Max.y + CONTACT_MARGIN &&
                    collider.m_Bounds.m_Min.y <= candidate.m_Bounds.m_Max.y + CONTACT_MARGIN &&
                    ShouldCollide(collider, candidate))
                {
                    vPairs.emplace_back(std::min(current, other), std::max(current, other));
                }
            }
            vActive.push_back(current);
        }
        std::sort(vPairs.begin(), vPairs.end());
        return vPairs;
    }

    void CPhysicsWorld2D::BuildContacts(const std::vector<std::pair<int, int>>& vPairs)
    {
        m_vContacts.clear();
        m_vTriggerOverlaps.clear();
        for (const auto& [indexA, indexB] : vPairs)
        {
            const SCollider& colliderA = Collider(indexA);
            const SCollider& colliderB = Collider(indexB);
            if (colliderA.m_pComponent->m_IsTrigger || colliderB.m_pComponent->m_IsTrigger)
            {
                if (Overlaps(colliderA.m_Shape, colliderB.m_Shape))
                {
                    SPhysicsEvent event;
                    event.m_Type = physics::EPhysicsEventType::TRIGGER_ENTER;
                    event.m_EntityA = colliderA.m_EntityId;
                    event.m_EntityB = colliderB.m_EntityId;
                    event.m_BodyA = Body(colliderA.m_Body).m_EntityId;
                    event.m_BodyB = Body(colliderB.m_Body).m_EntityId;
                    m_vTriggerOverlaps.push_back(event);
                }
                continue;
            }
            SContact contact;
            contact.m_Manifold = Collide(colliderA.m_Shape, colliderB.m_Shape, CONTACT_MARGIN);
            if (contact.m_Manifold.m_PointCount == 0)
            {
                continue;
            }
            contact.m_Key = PairKey(colliderA.m_Key, colliderB.m_Key);
            contact.m_ColliderA = indexA;
            contact.m_ColliderB = indexB;
            contact.m_BodyA = colliderA.m_Body;
            contact.m_BodyB = colliderB.m_Body;
            contact.m_Friction = std::sqrt(colliderA.m_pComponent->m_Friction * colliderB.m_pComponent->m_Friction);
            contact.m_Bounciness = std::max(colliderA.m_pComponent->m_Bounciness, colliderB.m_pComponent->m_Bounciness);
            m_vContacts.push_back(contact);
        }
    }

    void CPhysicsWorld2D::WakeMovedColliders()
    {
        std::unordered_map<int, SBounds> currentBounds;
        std::vector<bool> vMoved(m_vColliders.size(), false);
        for (size_t i = 0; i < m_vColliders.size(); ++i)
        {
            const SCollider& collider = m_vColliders[i];
            SBody& body = Body(collider.m_Body);
            const auto it = m_PreviousBounds.find(collider.m_Key);
            const bool hasMoved =
                it != m_PreviousBounds.end() ? BoundsDiffer(it->second, collider.m_Bounds) : collider.m_HasChanged;
            vMoved[i] =
                hasMoved || (!body.m_IsDynamic && (Length(body.m_Velocity) > 0.0f || body.m_AngularVelocity != 0.0f));
            body.m_ShouldWake = body.m_ShouldWake || hasMoved;
            currentBounds.emplace(collider.m_Key, collider.m_Bounds);
        }
        m_PreviousBounds = std::move(currentBounds);

        std::vector<std::uint64_t> vContactHashes(m_vBodies.size(), 0);
        for (const SContact& contact : m_vContacts)
        {
            SBody& bodyA = Body(contact.m_BodyA);
            SBody& bodyB = Body(contact.m_BodyB);
            vContactHashes[static_cast<size_t>(contact.m_BodyA)] += HashKey(contact.m_Key);
            vContactHashes[static_cast<size_t>(contact.m_BodyB)] += HashKey(contact.m_Key);
            bodyA.m_ShouldWake = bodyA.m_ShouldWake || vMoved[static_cast<size_t>(contact.m_ColliderB)];
            bodyB.m_ShouldWake = bodyB.m_ShouldWake || vMoved[static_cast<size_t>(contact.m_ColliderA)];
        }
        std::unordered_map<int, std::uint64_t> contactHashes;
        for (size_t index = 1; index < m_vBodies.size(); ++index)
        {
            SBody& body = m_vBodies[index];
            if (!body.m_IsDynamic)
            {
                continue;
            }
            contactHashes[body.m_EntityId] = vContactHashes[index];
            if (body.m_IsAwake)
            {
                continue;
            }
            const auto it = m_ContactHashes.find(body.m_EntityId);
            if (body.m_ShouldWake || (it != m_ContactHashes.end() && it->second != vContactHashes[index]))
            {
                body.m_pComponent->WakeUp();
                body.m_IsAwake = true;
            }
        }
        m_ContactHashes = std::move(contactHashes);
    }

    void CPhysicsWorld2D::BuildIslands()
    {
        const auto findRoot = [this](int index)
        {
            while (Body(index).m_Island != index)
            {
                Body(index).m_Island = Body(Body(index).m_Island).m_Island;
                index = Body(index).m_Island;
            }
            return index;
        };
        for (const SContact& contact : m_vContacts)
        {
            if (Body(contact.m_BodyA).m_IsDynamic && Body(contact.m_BodyB).m_IsDynamic)
            {
                Body(findRoot(contact.m_BodyA)).m_Island = findRoot(contact.m_BodyB);
            }
        }
        std::vector<bool> vIslandAwake(m_vBodies.size(), false);
        for (int index = 1; index < static_cast<int>(m_vBodies.size()); ++index)
        {
            const int root = findRoot(index);
            vIslandAwake[static_cast<size_t>(root)] = vIslandAwake[static_cast<size_t>(root)] || Body(index).m_IsAwake;
        }
        for (int index = 1; index < static_cast<int>(m_vBodies.size()); ++index)
        {
            SBody& body = Body(index);
            body.m_Island = findRoot(index);
            body.m_IsAwake = body.m_IsDynamic && vIslandAwake[static_cast<size_t>(body.m_Island)];
        }
    }

    Vec2 CPhysicsWorld2D::RelativeVelocity(const SContact& contact, const SContactPoint& point) const
    {
        const SBody& bodyA = Body(contact.m_BodyA);
        const SBody& bodyB = Body(contact.m_BodyB);
        return bodyB.m_Velocity + Cross(bodyB.m_AngularVelocity, point.m_ArmB) - bodyA.m_Velocity -
            Cross(bodyA.m_AngularVelocity, point.m_ArmA);
    }

    void CPhysicsWorld2D::PrepareContacts()
    {
        for (SContact& contact : m_vContacts)
        {
            const SBody& bodyA = Body(contact.m_BodyA);
            const SBody& bodyB = Body(contact.m_BodyB);
            contact.m_IsActive = bodyA.m_IsAwake || bodyB.m_IsAwake;
            const Vec2 normal = contact.m_Manifold.m_Normal;
            const Vec2 tangent = { normal.y, -normal.x };
            const auto cacheIt = m_ImpulseCache.find(contact.m_Key);
            for (size_t i = 0; i < static_cast<size_t>(contact.m_Manifold.m_PointCount); ++i)
            {
                const SManifoldPoint& source = contact.m_Manifold.m_aPoints[i];
                SContactPoint& point = contact.m_aPoints[i];
                point.m_ArmA = source.m_Point - bodyA.m_Center;
                point.m_ArmB = source.m_Point - bodyB.m_Center;
                point.m_Separation = source.m_Separation;
                point.m_Id = source.m_Id;
                const auto effectiveMass = [&](const Vec2& direction)
                {
                    const float armA = Cross(point.m_ArmA, direction);
                    const float armB = Cross(point.m_ArmB, direction);
                    const float inverse =
                        Dot(Multiply(direction, direction), bodyA.m_InverseMass + bodyB.m_InverseMass) +
                        armA * armA * bodyA.m_InverseInertia + armB * armB * bodyB.m_InverseInertia;
                    return inverse > 0.0f ? 1.0f / inverse : 0.0f;
                };
                point.m_NormalMass = effectiveMass(normal);
                point.m_TangentMass = effectiveMass(tangent);
                const Vec2 relativeVelocity = RelativeVelocity(contact, point);
                point.m_ApproachVelocity = Dot(relativeVelocity, normal);
                if (i == 0)
                {
                    contact.m_RelativeVelocity = relativeVelocity;
                }
                if (cacheIt == m_ImpulseCache.end())
                {
                    continue;
                }
                const SImpulseCache& cache = cacheIt->second;
                for (size_t cached = 0; cached < static_cast<size_t>(cache.m_Count); ++cached)
                {
                    if (cache.m_aIds[cached] == point.m_Id)
                    {
                        point.m_NormalImpulse = cache.m_aImpulses[cached].x;
                        point.m_TangentImpulse = cache.m_aImpulses[cached].y;
                    }
                }
            }
        }
    }

    void CPhysicsWorld2D::Solve(float deltaTime)
    {
        const float substep = deltaTime / static_cast<float>(SUBSTEP_COUNT);
        for (int iteration = 0; iteration < SUBSTEP_COUNT; ++iteration)
        {
            IntegrateVelocities(substep, iteration == 0);
            WarmStart();
            SolveContacts(substep, true);
            for (SBody& body : m_vBodies)
            {
                body.m_DeltaPosition = body.m_DeltaPosition + body.m_Velocity * substep;
                body.m_DeltaAngle += body.m_AngularVelocity * substep;
            }
            SolveContacts(substep, false);
        }
        ApplyRestitution();
    }

    void CPhysicsWorld2D::IntegrateVelocities(float substep, bool firstSubstep)
    {
        for (SBody& body : m_vBodies)
        {
            if (!body.m_IsAwake)
            {
                continue;
            }
            const CRigidbody2DComponent& component = *body.m_pComponent;
            const Vec2 freedom = { component.m_FreezePositionX ? 0.0f : 1.0f,
                                   component.m_FreezePositionY ? 0.0f : 1.0f };
            const Vec2 acceleration =
                m_Gravity * component.m_GravityScale + component.m_AccumulatedForce * component.GetInverseMass();
            body.m_Velocity = Multiply(body.m_Velocity + acceleration * substep, freedom) *
                (1.0f / (1.0f + substep * component.m_LinearDrag));
            const float impulse =
                component.m_AccumulatedTorque * substep + (firstSubstep ? component.m_AngularImpulse : 0.0f);
            body.m_AngularVelocity = component.m_FreezeRotation
                ? 0.0f
                : (body.m_AngularVelocity + impulse * body.m_InverseInertia) /
                    (1.0f + substep * component.m_AngularDrag);
        }
    }

    void CPhysicsWorld2D::ApplyImpulse(const SContact& contact, const SContactPoint& point, const Vec2& impulse)
    {
        SBody& bodyA = Body(contact.m_BodyA);
        SBody& bodyB = Body(contact.m_BodyB);
        bodyA.m_Velocity = bodyA.m_Velocity - Multiply(impulse, bodyA.m_InverseMass);
        bodyA.m_AngularVelocity -= bodyA.m_InverseInertia * Cross(point.m_ArmA, impulse);
        bodyB.m_Velocity = bodyB.m_Velocity + Multiply(impulse, bodyB.m_InverseMass);
        bodyB.m_AngularVelocity += bodyB.m_InverseInertia * Cross(point.m_ArmB, impulse);
    }

    void CPhysicsWorld2D::WarmStart()
    {
        for (const SContact& contact : m_vContacts)
        {
            if (!contact.m_IsActive)
            {
                continue;
            }
            const Vec2 normal = contact.m_Manifold.m_Normal;
            const Vec2 tangent = { normal.y, -normal.x };
            for (size_t i = 0; i < static_cast<size_t>(contact.m_Manifold.m_PointCount); ++i)
            {
                const SContactPoint& point = contact.m_aPoints[i];
                ApplyImpulse(contact, point, normal * point.m_NormalImpulse + tangent * point.m_TangentImpulse);
            }
        }
    }

    void CPhysicsWorld2D::SolveContacts(float substep, bool useBias)
    {
        const float inverseSubstep = 1.0f / substep;
        const float hertz = std::min(CONTACT_HERTZ, 0.25f * inverseSubstep);
        const SSoftness dynamicSoftness = MakeSoftness(hertz, CONTACT_DAMPING, substep);
        const SSoftness staticSoftness = MakeSoftness(2.0f * hertz, CONTACT_DAMPING, substep);
        for (SContact& contact : m_vContacts)
        {
            if (!contact.m_IsActive)
            {
                continue;
            }
            const SBody& bodyA = Body(contact.m_BodyA);
            const SBody& bodyB = Body(contact.m_BodyB);
            const SSoftness& softness = bodyA.m_IsDynamic && bodyB.m_IsDynamic ? dynamicSoftness : staticSoftness;
            const Vec2 normal = contact.m_Manifold.m_Normal;
            const Vec2 tangent = { normal.y, -normal.x };
            const size_t pointCount = static_cast<size_t>(contact.m_Manifold.m_PointCount);
            for (size_t i = 0; i < pointCount; ++i)
            {
                SContactPoint& point = contact.m_aPoints[i];
                const Vec2 drift = bodyB.m_DeltaPosition - bodyA.m_DeltaPosition +
                    Rotate(point.m_ArmB, bodyB.m_DeltaAngle) - point.m_ArmB - Rotate(point.m_ArmA, bodyA.m_DeltaAngle) +
                    point.m_ArmA;
                const float separation = point.m_Separation + Dot(drift, normal);
                float bias = 0.0f;
                float massScale = 1.0f;
                float impulseScale = 0.0f;
                if (separation > 0.0f)
                {
                    bias = separation * inverseSubstep;
                }
                else if (useBias)
                {
                    bias = std::max(softness.m_BiasRate * std::min(0.0f, separation + SLOP), -MAX_PUSH_SPEED);
                    massScale = softness.m_MassScale;
                    impulseScale = softness.m_ImpulseScale;
                }
                const float speed = Dot(RelativeVelocity(contact, point), normal);
                const float impulse =
                    -point.m_NormalMass * massScale * (speed + bias) - impulseScale * point.m_NormalImpulse;
                const float total = std::max(point.m_NormalImpulse + impulse, 0.0f);
                ApplyImpulse(contact, point, normal * (total - point.m_NormalImpulse));
                point.m_NormalImpulse = total;
                point.m_MaxNormalImpulse = std::max(point.m_MaxNormalImpulse, total);
            }
            for (size_t i = 0; i < pointCount; ++i)
            {
                SContactPoint& point = contact.m_aPoints[i];
                const float speed = Dot(RelativeVelocity(contact, point), tangent);
                const float limit = contact.m_Friction * point.m_NormalImpulse;
                const float total = std::clamp(point.m_TangentImpulse - point.m_TangentMass * speed, -limit, limit);
                ApplyImpulse(contact, point, tangent * (total - point.m_TangentImpulse));
                point.m_TangentImpulse = total;
            }
        }
    }

    void CPhysicsWorld2D::ApplyRestitution()
    {
        for (SContact& contact : m_vContacts)
        {
            if (!contact.m_IsActive || contact.m_Bounciness <= 0.0f)
            {
                continue;
            }
            const Vec2 normal = contact.m_Manifold.m_Normal;
            for (size_t i = 0; i < static_cast<size_t>(contact.m_Manifold.m_PointCount); ++i)
            {
                SContactPoint& point = contact.m_aPoints[i];
                if (point.m_ApproachVelocity > -RESTITUTION_THRESHOLD || point.m_MaxNormalImpulse <= 0.0f)
                {
                    continue;
                }
                const float speed = Dot(RelativeVelocity(contact, point), normal);
                const float impulse = -point.m_NormalMass * (speed + contact.m_Bounciness * point.m_ApproachVelocity);
                const float total = std::max(point.m_NormalImpulse + impulse, 0.0f);
                ApplyImpulse(contact, point, normal * (total - point.m_NormalImpulse));
                point.m_NormalImpulse = total;
                point.m_MaxNormalImpulse = std::max(point.m_MaxNormalImpulse, total);
            }
        }
    }

    void CPhysicsWorld2D::SweepAgainst(const SShape& shape, const Vec2& movement, const SBounds& sweptBounds,
                                       const SCollider& target, SSweepHit& inOutHit) const
    {
        const SBody& body = Body(target.m_Body);
        const SShape targetShape = MoveShape(target.m_Shape, body.m_Center, body.m_DeltaPosition, body.m_DeltaAngle);
        if (!BoundsOverlap(ComputeBounds(targetShape), sweptBounds))
        {
            return;
        }
        const SShapeCast cast = CastShape(shape, movement, targetShape);
        const float depth = -Dot(movement, cast.m_Normal) * (1.0f - cast.m_Fraction);
        if (cast.m_Hit && !cast.m_StartsInside && depth > SLOP && cast.m_Fraction < inOutHit.m_Fraction)
        {
            inOutHit = { true, cast.m_Fraction, cast.m_Normal };
        }
    }

    CPhysicsWorld2D::SSweepHit CPhysicsWorld2D::SweepBody(int bodyIndex, const Vec2& offset, const Vec2& movement) const
    {
        SSweepHit result;
        const SBody& body = Body(bodyIndex);
        for (const SCollider& collider : m_vColliders)
        {
            if (collider.m_Body != bodyIndex || collider.m_pComponent->m_IsTrigger)
            {
                continue;
            }
            const SShape shape = MoveShape(collider.m_Shape, body.m_Center, offset, body.m_DeltaAngle);
            const SBounds sweptBounds = SweepBounds(ComputeBounds(shape), movement, CONTACT_MARGIN);
            for (const SCollider& target : m_vColliders)
            {
                if (!target.m_IsStaticTile && !target.m_pComponent->m_IsTrigger && ShouldCollide(collider, target))
                {
                    SweepAgainst(shape, movement, sweptBounds, target, result);
                }
            }
            for (const STileLayer& layer : m_vTileLayers)
            {
                if (layer.m_Collider.m_pComponent->m_IsTrigger || !ShouldCollide(collider, layer.m_Collider))
                {
                    continue;
                }
                for (const int piece : layer.m_pEntry->FindPieces({ sweptBounds }))
                {
                    SweepAgainst(shape, movement, sweptBounds, MakeTileCollider(layer, piece), result);
                }
            }
        }
        return result;
    }

    void CPhysicsWorld2D::SweepContinuousBodies()
    {
        for (int bodyIndex = 1; bodyIndex < static_cast<int>(m_vBodies.size()); ++bodyIndex)
        {
            SBody& body = Body(bodyIndex);
            if (!body.m_IsAwake || body.m_pComponent->m_CollisionDetection != ECollisionDetectionMode2D::CONTINUOUS)
            {
                continue;
            }
            Vec2 moved = { 0.0f, 0.0f };
            Vec2 remaining = body.m_DeltaPosition;
            for (int sweep = 0; sweep < MAX_SWEEPS; ++sweep)
            {
                const float distance = Length(remaining);
                const SSweepHit hit = distance > SLOP ? SweepBody(bodyIndex, moved, remaining) : SSweepHit{};
                if (!hit.m_Hit)
                {
                    moved = moved + remaining;
                    break;
                }
                const float fraction = std::max(0.0f, hit.m_Fraction - SLOP / distance);
                moved = moved + remaining * fraction;
                remaining = remaining * (1.0f - fraction);
                remaining = remaining - hit.m_Normal * std::min(0.0f, Dot(remaining, hit.m_Normal));
            }
            body.m_DeltaPosition = moved;
        }
    }

    void CPhysicsWorld2D::StoreImpulses()
    {
        m_ImpulseCache.clear();
        for (const SContact& contact : m_vContacts)
        {
            SImpulseCache& cache = m_ImpulseCache[contact.m_Key];
            cache.m_Count = contact.m_Manifold.m_PointCount;
            for (size_t i = 0; i < static_cast<size_t>(cache.m_Count); ++i)
            {
                cache.m_aIds[i] = contact.m_aPoints[i].m_Id;
                cache.m_aImpulses[i] = { contact.m_aPoints[i].m_NormalImpulse, contact.m_aPoints[i].m_TangentImpulse };
            }
        }
    }

    void CPhysicsWorld2D::WriteBack(CScene& scene, float deltaTime)
    {
        std::vector<std::pair<int, int>> vOrder;
        std::vector<float> vIslandTimers(m_vBodies.size(), TIME_TO_SLEEP);
        for (int index = 1; index < static_cast<int>(m_vBodies.size()); ++index)
        {
            const SBody& body = Body(index);
            CRigidbody2DComponent& component = *body.m_pComponent;
            vOrder.emplace_back(HierarchyDepth(scene, body.m_EntityIndex), index);
            if (component.m_BodyType != ERigidbody2DType::STATIC && !component.m_HasMoveTarget &&
                !component.m_HasRotationTarget)
            {
                component.m_Velocity = ClampSpeed(body.m_Velocity);
                component.m_AngularVelocity = body.m_AngularVelocity * RAD2DEG;
            }
            component.m_AccumulatedForce = { 0.0f, 0.0f };
            component.m_AccumulatedTorque = 0.0f;
            component.m_AngularImpulse = 0.0f;
            component.m_HasMoveTarget = false;
            component.m_HasRotationTarget = false;
            if (body.m_IsAwake)
            {
                const float speed = Length(body.m_Velocity) + std::fabs(body.m_AngularVelocity) * body.m_Extent;
                component.m_SleepTimer = speed < SLEEP_SPEED ? component.m_SleepTimer + deltaTime : 0.0f;
                float& timer = vIslandTimers[static_cast<size_t>(body.m_Island)];
                timer = std::min(timer, component.m_SleepTimer);
            }
        }
        std::sort(vOrder.begin(), vOrder.end());
        bool hasMoved = false;
        for (const auto& [depth, index] : vOrder)
        {
            const SBody& body = Body(index);
            CRigidbody2DComponent& component = *body.m_pComponent;
            const Vec2 origin =
                body.m_Center + body.m_DeltaPosition + Rotate(body.m_Origin - body.m_Center, body.m_DeltaAngle);
            const bool isMoving = Length(body.m_DeltaPosition) > 0.0f || body.m_DeltaAngle != 0.0f;
            if ((isMoving || (depth > 0 && body.m_IsDynamic)) && IsFinite(origin) && std::isfinite(body.m_DeltaAngle))
            {
                MoveEntityTo(scene, body.m_EntityIndex, origin, body.m_Angle + body.m_DeltaAngle);
                hasMoved = true;
            }
            if (body.m_IsDynamic)
            {
                component.m_IsSleeping =
                    !body.m_IsAwake || vIslandTimers[static_cast<size_t>(body.m_Island)] >= TIME_TO_SLEEP;
                if (component.m_IsSleeping)
                {
                    component.m_Velocity = { 0.0f, 0.0f };
                    component.m_AngularVelocity = 0.0f;
                }
            }
            const CTransformComponent& transform =
                *scene.m_vEntities[static_cast<size_t>(body.m_EntityIndex)].GetTransformComponent();
            component.m_PhysicsPosition = transform.m_Position;
            component.m_PhysicsRotation = transform.m_Rotation;
            component.m_LastRenderedPosition = transform.m_Position;
            component.m_LastRenderedRotation = transform.m_Rotation;
            component.m_HasInterpolationState = true;
        }
        for (const SCollider& collider : m_vColliders)
        {
            const SBody& body = Body(collider.m_Body);
            m_PreviousBounds[collider.m_Key] =
                ComputeBounds(MoveShape(collider.m_Shape, body.m_Center, body.m_DeltaPosition, body.m_DeltaAngle));
        }
        if (hasMoved)
        {
            scene.BumpTransformRevision();
        }
    }

    void CPhysicsWorld2D::EmitEvents(std::vector<SPhysicsEvent>& vOutEvents)
    {
        std::unordered_map<std::uint64_t, SPhysicsEvent> currentEvents;
        const auto submit = [&](SPhysicsEvent event, bool reportStay)
        {
            const std::uint64_t key = EventKey(event);
            if (!currentEvents.emplace(key, event).second)
            {
                return;
            }
            if (m_PreviousEvents.contains(key))
            {
                event.m_Type = event.m_Type == physics::EPhysicsEventType::TRIGGER_ENTER
                    ? physics::EPhysicsEventType::TRIGGER_STAY
                    : physics::EPhysicsEventType::COLLISION_STAY;
                if (!reportStay)
                {
                    return;
                }
            }
            vOutEvents.push_back(event);
        };

        const float gravityLength = Length(m_Gravity);
        const Vec2 up = gravityLength > 0.0f ? m_Gravity * (-1.0f / gravityLength) : Vec2{ 0.0f, 1.0f };
        for (const SContact& contact : m_vContacts)
        {
            const SBody& bodyA = Body(contact.m_BodyA);
            const SBody& bodyB = Body(contact.m_BodyB);
            SPhysicsEvent event;
            event.m_EntityA = Collider(contact.m_ColliderA).m_EntityId;
            event.m_EntityB = Collider(contact.m_ColliderB).m_EntityId;
            event.m_BodyA = bodyA.m_EntityId;
            event.m_BodyB = bodyB.m_EntityId;
            event.m_Normal = contact.m_Manifold.m_Normal;
            event.m_RelativeVelocity = contact.m_RelativeVelocity;
            bool isTouching = m_PreviousEvents.contains(EventKey(event));
            const float pointWeight = 1.0f / static_cast<float>(contact.m_Manifold.m_PointCount);
            for (size_t i = 0; i < static_cast<size_t>(contact.m_Manifold.m_PointCount); ++i)
            {
                const SContactPoint& point = contact.m_aPoints[i];
                isTouching = isTouching || point.m_Separation <= SLOP || point.m_MaxNormalImpulse > 0.0f;
                event.m_Impulse += point.m_MaxNormalImpulse;
                event.m_Point = event.m_Point + contact.m_Manifold.m_aPoints[i].m_Point * pointWeight;
            }
            if (!isTouching)
            {
                continue;
            }
            const float support = Dot(event.m_Normal, up);
            if (bodyB.m_IsDynamic && support > GROUND_NORMAL)
            {
                bodyB.m_pComponent->m_IsGrounded = true;
            }
            if (bodyA.m_IsDynamic && support < -GROUND_NORMAL)
            {
                bodyA.m_pComponent->m_IsGrounded = true;
            }
            submit(event, contact.m_IsActive);
        }
        for (const SPhysicsEvent& event : m_vTriggerOverlaps)
        {
            submit(event, true);
        }
        for (const auto& [key, previousEvent] : m_PreviousEvents)
        {
            if (!currentEvents.contains(key))
            {
                SPhysicsEvent event = previousEvent;
                event.m_Type = previousEvent.m_Type == physics::EPhysicsEventType::TRIGGER_ENTER
                    ? physics::EPhysicsEventType::TRIGGER_EXIT
                    : physics::EPhysicsEventType::COLLISION_EXIT;
                vOutEvents.push_back(event);
            }
        }
        m_PreviousEvents = std::move(currentEvents);
    }

    std::vector<SQueryHit> CPhysicsWorld2D::Query(const CScene& scene, const SShape& shape, const Vec2& translation,
                                                  const SQueryFilter& filter)
    {
        std::vector<SQueryHit> vHits;
        const float length = Length(translation);
        if (!std::isfinite(length) || shape.m_PointCount == 0)
        {
            return vHits;
        }
        const SBounds sweptBounds = SweepBounds(ComputeBounds(shape), translation, CONTACT_MARGIN);
        std::vector<STileLayer> vLayers;
        const std::vector<SCollider> vColliders = CollectColliders(scene, {}, vLayers);
        for (const SCollider& collider : InsertTiles(vColliders, vLayers, { sweptBounds }))
        {
            if (!BoundsOverlap(collider.m_Bounds, sweptBounds) || collider.m_EntityId == filter.m_IgnoreEntityId ||
                (collider.m_pComponent->m_IsTrigger && !filter.m_IncludeTriggers) ||
                (physics::SPhysicsLayerSettings::IsValidLayer(collider.m_Layer) &&
                 (filter.m_LayerMask >> collider.m_Layer & 1u) == 0))
            {
                continue;
            }
            const SShapeCast cast = CastShape(shape, translation, collider.m_Shape);
            if (!cast.m_Hit)
            {
                continue;
            }
            const SShape moved = MoveShape(shape, { 0.0f, 0.0f }, translation * cast.m_Fraction, 0.0f);
            SQueryHit hit = { collider.m_EntityId, moved.m_aPoints[0], cast.m_Normal, cast.m_Fraction * length };
            const bool isRay = moved.m_PointCount == 1 && moved.m_Radius <= 0.0f;
            const SManifold manifold = isRay ? SManifold{} : Collide(moved, collider.m_Shape, CONTACT_MARGIN);
            if (manifold.m_PointCount == 1)
            {
                hit.m_Point = manifold.m_aPoints[0].m_Point;
            }
            else if (manifold.m_PointCount == 2)
            {
                hit.m_Point = (manifold.m_aPoints[0].m_Point + manifold.m_aPoints[1].m_Point) * 0.5f;
            }
            vHits.push_back(hit);
        }
        std::stable_sort(vHits.begin(), vHits.end(),
                         [](const SQueryHit& left, const SQueryHit& right)
                         {
                             return left.m_Distance < right.m_Distance;
                         });
        return vHits;
    }
} // quark::physics2d
