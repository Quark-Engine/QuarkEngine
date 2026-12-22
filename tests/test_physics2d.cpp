#include "test_harness.h"

#include "component.h"
#include "engine/physics2d_geometry.h"
#include "engine/physics2d_world.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

using quark::physics::EPhysicsEventType;
using quark::physics2d::CPhysicsWorld2D;
using quark::physics2d::SPhysicsEvent;
using quark::physics2d::SQueryFilter;
using quark::physics2d::SQueryHit;

namespace
{
    constexpr float STEP = 1.0f / 50.0f;

    int AddEntity(CScene& scene, const Vec3& position, int parentIndex = -1)
    {
        const int index = static_cast<int>(scene.m_vEntities.size());
        CEntity entity(index);
        entity.m_Name = "Body " + std::to_string(index);
        entity.m_ParentId = parentIndex;
        entity.GetTransformComponent()->m_Position = position;
        scene.m_vEntities.push_back(std::move(entity));
        return index;
    }

    CEntity& Entity(CScene& scene, int index)
    {
        return scene.m_vEntities[static_cast<size_t>(index)];
    }

    CBoxCollider2DComponent& AddBox(CScene& scene, int index, const Vec2& size)
    {
        auto pCollider = std::make_shared<CBoxCollider2DComponent>();
        pCollider->m_Size = size;
        Entity(scene, index).GetComponents()->AddComponent(pCollider);
        return *pCollider;
    }

    CCircleCollider2DComponent& AddCircle(CScene& scene, int index, float radius)
    {
        auto pCollider = std::make_shared<CCircleCollider2DComponent>();
        pCollider->m_Radius = radius;
        Entity(scene, index).GetComponents()->AddComponent(pCollider);
        return *pCollider;
    }

    CRigidbody2DComponent& AddBody(CScene& scene, int index, ERigidbody2DType bodyType = ERigidbody2DType::DYNAMIC)
    {
        auto pBody = std::make_shared<CRigidbody2DComponent>();
        pBody->m_BodyType = bodyType;
        Entity(scene, index).GetComponents()->AddComponent(pBody);
        return *pBody;
    }

    int AddGround(CScene& scene)
    {
        const int ground = AddEntity(scene, { 0.0f, -0.5f, 0.0f });
        AddBox(scene, ground, { 40.0f, 1.0f });
        return ground;
    }

    std::vector<SPhysicsEvent> Simulate(CPhysicsWorld2D& world, CScene& scene, float seconds)
    {
        std::vector<SPhysicsEvent> vEvents;
        for (int i = 0; i < static_cast<int>(std::lround(seconds / STEP)); ++i)
        {
            world.SyncBeforeFixedSteps(scene);
            std::vector<SPhysicsEvent> vStepEvents;
            world.Step(scene, STEP, vStepEvents);
            vEvents.insert(vEvents.end(), vStepEvents.begin(), vStepEvents.end());
            world.ApplyInterpolation(scene, 1.0f, 0.0f);
        }
        return vEvents;
    }

    int CountEvents(const std::vector<SPhysicsEvent>& vEvents, EPhysicsEventType type)
    {
        return static_cast<int>(std::count_if(vEvents.begin(), vEvents.end(),
                                              [type](const SPhysicsEvent& event)
                                              {
                                                  return event.m_Type == type;
                                              }));
    }
} // anonymous

TEST(physics2d, free_fall_matches_gravity)
{
    CScene scene;
    CPhysicsWorld2D world;
    world.SetGravity({ 0.0f, -10.0f });
    const int ball = AddEntity(scene, { 1.0f, 100.0f, 3.0f });
    AddCircle(scene, ball, 0.5f);
    CRigidbody2DComponent& body = AddBody(scene, ball);
    Simulate(world, scene, 1.0f);
    const Vec3& position = Entity(scene, ball).GetTransformComponent()->m_Position;
    CHECK_NEAR(position.x, 1.0f, 1e-4f);
    CHECK_NEAR(position.y, 95.0f, 0.15f);
    CHECK_NEAR(position.z, 3.0f, 1e-6f);
    CHECK_NEAR(body.m_Velocity.y, -10.0f, 0.02f);
}

TEST(physics2d, box_stack_settles_and_sleeps)
{
    CScene scene;
    CPhysicsWorld2D world;
    AddGround(scene);
    std::vector<int> vBoxes;
    for (int i = 0; i < 6; ++i)
    {
        const int box = AddEntity(scene, { 0.0f, 0.5f + static_cast<float>(i) * 1.02f, 0.0f });
        AddBox(scene, box, { 1.0f, 1.0f });
        AddBody(scene, box);
        vBoxes.push_back(box);
    }
    Simulate(world, scene, 5.0f);
    for (int i = 0; i < 6; ++i)
    {
        const CEntity& box = Entity(scene, vBoxes[static_cast<size_t>(i)]);
        CHECK_NEAR(box.GetTransformComponent()->m_Position.x, 0.0f, 0.02f);
        CHECK_NEAR(box.GetTransformComponent()->m_Position.y, 0.5f + static_cast<float>(i), 0.06f);
        CHECK_NEAR(box.GetTransformComponent()->m_Rotation.z, 0.0f, 0.5f);
        CHECK(box.Get<CRigidbody2DComponent>()->m_IsSleeping);
    }
}

TEST(physics2d, impulse_wakes_sleeping_body)
{
    CScene scene;
    CPhysicsWorld2D world;
    AddGround(scene);
    const int box = AddEntity(scene, { 0.0f, 0.5f, 0.0f });
    AddBox(scene, box, { 1.0f, 1.0f });
    CRigidbody2DComponent& body = AddBody(scene, box);
    Simulate(world, scene, 2.0f);
    CHECK(body.m_IsSleeping);
    body.AddImpulse({ 0.0f, 5.0f });
    Simulate(world, scene, 0.2f);
    CHECK(!body.m_IsSleeping);
    CHECK(Entity(scene, box).GetTransformComponent()->m_Position.y > 1.0f);
}

TEST(physics2d, collision_events_enter_stay_exit)
{
    CScene scene;
    CPhysicsWorld2D world;
    const int ground = AddGround(scene);
    const int box = AddEntity(scene, { 0.0f, 0.6f, 0.0f });
    AddBox(scene, box, { 1.0f, 1.0f });
    CRigidbody2DComponent& body = AddBody(scene, box);
    const std::vector<SPhysicsEvent> vLanding = Simulate(world, scene, 0.4f);
    CHECK(CountEvents(vLanding, EPhysicsEventType::COLLISION_ENTER) == 1);
    CHECK(CountEvents(vLanding, EPhysicsEventType::COLLISION_STAY) > 3);
    CHECK(CountEvents(vLanding, EPhysicsEventType::COLLISION_EXIT) == 0);
    const auto enter = std::find_if(vLanding.begin(), vLanding.end(),
                                    [](const SPhysicsEvent& event)
                                    {
                                        return event.m_Type == EPhysicsEventType::COLLISION_ENTER;
                                    });
    CHECK(enter != vLanding.end());
    if (enter != vLanding.end())
    {
        CHECK(std::min(enter->m_EntityA, enter->m_EntityB) == ground);
        CHECK(std::max(enter->m_EntityA, enter->m_EntityB) == box);
        CHECK_NEAR(std::fabs(enter->m_Normal.y), 1.0f, 1e-3f);
        CHECK_NEAR(enter->m_Point.y, 0.0f, 0.05f);
    }
    body.SetVelocity({ 0.0f, 10.0f });
    const std::vector<SPhysicsEvent> vJump = Simulate(world, scene, 0.3f);
    CHECK(CountEvents(vJump, EPhysicsEventType::COLLISION_EXIT) == 1);
}

TEST(physics2d, trigger_reports_without_blocking)
{
    CScene scene;
    CPhysicsWorld2D world;
    const int zone = AddEntity(scene, { 0.0f, 0.0f, 0.0f });
    AddBox(scene, zone, { 4.0f, 1.0f }).m_IsTrigger = true;
    const int ball = AddEntity(scene, { 0.0f, 3.0f, 0.0f });
    AddCircle(scene, ball, 0.25f);
    AddBody(scene, ball);
    const std::vector<SPhysicsEvent> vEvents = Simulate(world, scene, 1.5f);
    CHECK(CountEvents(vEvents, EPhysicsEventType::TRIGGER_ENTER) == 1);
    CHECK(CountEvents(vEvents, EPhysicsEventType::TRIGGER_STAY) >= 1);
    CHECK(CountEvents(vEvents, EPhysicsEventType::TRIGGER_EXIT) == 1);
    CHECK(CountEvents(vEvents, EPhysicsEventType::COLLISION_ENTER) == 0);
    CHECK(Entity(scene, ball).GetTransformComponent()->m_Position.y < -2.0f);
}

TEST(physics2d, continuous_body_does_not_tunnel)
{
    for (const ECollisionDetectionMode2D mode :
         { ECollisionDetectionMode2D::DISCRETE, ECollisionDetectionMode2D::CONTINUOUS })
    {
        CScene scene;
        CPhysicsWorld2D world;
        world.SetGravity({ 0.0f, 0.0f });
        const int wall = AddEntity(scene, { 5.5f, 0.0f, 0.0f });
        AddBox(scene, wall, { 0.1f, 10.0f });
        const int bullet = AddEntity(scene, { 0.0f, 0.0f, 0.0f });
        AddCircle(scene, bullet, 0.1f);
        CRigidbody2DComponent& body = AddBody(scene, bullet);
        body.m_CollisionDetection = mode;
        body.SetVelocity({ 200.0f, 0.0f });
        Simulate(world, scene, 0.2f);
        const bool passed = Entity(scene, bullet).GetTransformComponent()->m_Position.x > 5.5f;
        CHECK(passed == (mode == ECollisionDetectionMode2D::DISCRETE));
    }
}

TEST(physics2d, continuous_body_slides_after_landing)
{
    for (const float height : { 0.5f, 0.52f, 0.75f, 1.3f, 2.0f })
    {
        CScene scene;
        CPhysicsWorld2D world;
        AddGround(scene);
        const int box = AddEntity(scene, { -4.0f, height, 0.0f });
        AddBox(scene, box, { 0.7f, 1.0f }).m_Friction = 0.0f;
        CRigidbody2DComponent& body = AddBody(scene, box);
        body.m_CollisionDetection = ECollisionDetectionMode2D::CONTINUOUS;
        body.m_FreezeRotation = true;
        body.m_GravityScale = 3.5f;
        body.SetVelocity({ 6.0f, 0.0f });
        Simulate(world, scene, 1.0f);
        const Vec3 position = Entity(scene, box).GetTransformComponent()->m_Position;
        CHECK_NEAR(position.x, 2.0f, 0.1f);
        CHECK_NEAR(position.y, 0.5f, 0.02f);
    }
}

TEST(physics2d, continuous_body_slides_into_wall)
{
    CScene scene;
    CPhysicsWorld2D world;
    world.SetGravity({ 0.0f, 0.0f });
    AddGround(scene);
    const int wall = AddEntity(scene, { 3.0f, 5.0f, 0.0f });
    AddBox(scene, wall, { 0.1f, 10.0f }).m_Friction = 0.0f;
    const int bullet = AddEntity(scene, { 0.0f, 1.0f, 0.0f });
    AddCircle(scene, bullet, 0.1f).m_Friction = 0.0f;
    CRigidbody2DComponent& body = AddBody(scene, bullet);
    body.m_CollisionDetection = ECollisionDetectionMode2D::CONTINUOUS;
    body.SetVelocity({ 200.0f, -200.0f });
    Simulate(world, scene, 0.1f);
    const Vec3 position = Entity(scene, bullet).GetTransformComponent()->m_Position;
    CHECK(position.x < 3.0f);
    CHECK(position.y > 0.0f);
}

TEST(physics2d, bounciness_and_friction)
{
    CScene scene;
    CPhysicsWorld2D world;
    AddGround(scene);
    const int ball = AddEntity(scene, { 0.0f, 3.0f, 0.0f });
    AddCircle(scene, ball, 0.5f).m_Bounciness = 1.0f;
    CRigidbody2DComponent& body = AddBody(scene, ball);
    Simulate(world, scene, 0.8f);
    CHECK(body.m_Velocity.y > 4.0f);

    CScene slideScene;
    CPhysicsWorld2D slideWorld;
    AddGround(slideScene);
    const int slippery = AddEntity(slideScene, { -5.0f, 0.5f, 0.0f });
    AddBox(slideScene, slippery, { 1.0f, 1.0f }).m_Friction = 0.0f;
    AddBody(slideScene, slippery).SetVelocity({ 2.0f, 0.0f });
    const int rough = AddEntity(slideScene, { 5.0f, 0.5f, 0.0f });
    AddBox(slideScene, rough, { 1.0f, 1.0f }).m_Friction = 1.0f;
    AddBody(slideScene, rough).SetVelocity({ 2.0f, 0.0f });
    Simulate(slideWorld, slideScene, 2.0f);
    CHECK_NEAR(Entity(slideScene, slippery).GetTransformComponent()->m_Position.x, -1.0f, 0.1f);
    CHECK(Entity(slideScene, rough).GetTransformComponent()->m_Position.x < 6.0f);
}

TEST(physics2d, constraints_and_body_types)
{
    CScene scene;
    CPhysicsWorld2D world;
    const int frozen = AddEntity(scene, { 0.0f, 5.0f, 0.0f });
    AddBox(scene, frozen, { 1.0f, 1.0f });
    CRigidbody2DComponent& frozenBody = AddBody(scene, frozen);
    frozenBody.m_FreezePositionY = true;
    frozenBody.m_FreezeRotation = true;
    frozenBody.AddTorque(50.0f);
    const int platform = AddEntity(scene, { 10.0f, 0.0f, 0.0f });
    AddBox(scene, platform, { 1.0f, 1.0f });
    AddBody(scene, platform, ERigidbody2DType::KINEMATIC).SetVelocity({ 1.0f, 0.0f });
    const int fixed = AddEntity(scene, { 20.0f, 0.0f, 0.0f });
    AddBox(scene, fixed, { 1.0f, 1.0f });
    AddBody(scene, fixed, ERigidbody2DType::STATIC).SetVelocity({ 1.0f, 0.0f });
    Simulate(world, scene, 1.0f);
    CHECK_NEAR(Entity(scene, frozen).GetTransformComponent()->m_Position.y, 5.0f, 1e-4f);
    CHECK_NEAR(Entity(scene, frozen).GetTransformComponent()->m_Rotation.z, 0.0f, 1e-4f);
    CHECK_NEAR(Entity(scene, platform).GetTransformComponent()->m_Position.x, 11.0f, 0.01f);
    CHECK_NEAR(Entity(scene, platform).GetTransformComponent()->m_Position.y, 0.0f, 1e-4f);
    CHECK_NEAR(Entity(scene, fixed).GetTransformComponent()->m_Position.x, 20.0f, 1e-4f);
}

TEST(physics2d, disabled_layer_pair_does_not_collide)
{
    CScene scene;
    CPhysicsWorld2D world;
    quark::physics::SPhysicsLayerSettings layers;
    layers.SetCollision(0, 8, false);
    world.SetLayerSettings(layers);
    AddGround(scene);
    const int box = AddEntity(scene, { 0.0f, 1.0f, 0.0f });
    AddBox(scene, box, { 1.0f, 1.0f });
    AddBody(scene, box);
    Entity(scene, box).m_Layer = 8;
    const std::vector<SPhysicsEvent> vEvents = Simulate(world, scene, 1.0f);
    CHECK(vEvents.empty());
    CHECK(Entity(scene, box).GetTransformComponent()->m_Position.y < -2.0f);
}

TEST(physics2d, body_under_transformed_parent)
{
    CScene scene;
    CPhysicsWorld2D world;
    AddGround(scene);
    const int parent = AddEntity(scene, { 3.0f, 2.0f, 0.0f });
    Entity(scene, parent).GetTransformComponent()->m_Rotation = { 0.0f, 0.0f, 90.0f };
    const int child = AddEntity(scene, { 1.0f, 0.0f, 0.0f }, parent);
    AddBox(scene, child, { 1.0f, 1.0f });
    AddBody(scene, child);
    Simulate(world, scene, 2.0f);
    const Vec3& local = Entity(scene, child).GetTransformComponent()->m_Position;
    CHECK_NEAR(local.x, -1.5f, 0.05f);
    CHECK_NEAR(local.y, 0.0f, 0.05f);
}

TEST(physics2d, compound_collider_belongs_to_parent_body)
{
    CScene scene;
    CPhysicsWorld2D world;
    AddGround(scene);
    const int root = AddEntity(scene, { 0.0f, 2.0f, 0.0f });
    AddBox(scene, root, { 1.0f, 1.0f });
    AddBody(scene, root);
    const int feet = AddEntity(scene, { 0.0f, -1.0f, 0.0f }, root);
    AddBox(scene, feet, { 1.0f, 1.0f });
    Simulate(world, scene, 2.0f);
    CHECK_NEAR(Entity(scene, root).GetTransformComponent()->m_Position.y, 1.5f, 0.05f);
    CHECK_NEAR(Entity(scene, feet).GetTransformComponent()->m_Position.y, -1.0f, 1e-4f);
}

TEST(physics2d, queries)
{
    using namespace quark::physics2d;
    CScene scene;
    const int nearBox = AddEntity(scene, { 3.0f, 0.0f, 0.0f });
    AddBox(scene, nearBox, { 1.0f, 1.0f });
    const int farCircle = AddEntity(scene, { 6.0f, 0.0f, 0.0f });
    AddCircle(scene, farCircle, 0.5f);
    const int trigger = AddEntity(scene, { 1.0f, 0.0f, 0.0f });
    AddBox(scene, trigger, { 0.5f, 0.5f }).m_IsTrigger = true;
    const SShape point = MakeCircle({ 0.0f, 0.0f }, 0.0f);
    const std::vector<SQueryHit> vHits = CPhysicsWorld2D::Query(scene, point, { 10.0f, 0.0f }, {});
    CHECK(vHits.size() == 2);
    if (vHits.size() == 2)
    {
        CHECK(vHits[0].m_EntityId == nearBox);
        CHECK_NEAR(vHits[0].m_Distance, 2.5f, 0.01f);
        CHECK_NEAR(vHits[0].m_Normal.x, -1.0f, 1e-3f);
        CHECK(vHits[1].m_EntityId == farCircle);
        CHECK_NEAR(vHits[1].m_Distance, 5.5f, 0.01f);
    }
    SQueryFilter withTriggers;
    withTriggers.m_IncludeTriggers = true;
    CHECK(CPhysicsWorld2D::Query(scene, point, { 10.0f, 0.0f }, withTriggers).size() == 3);
    SQueryFilter ignoring;
    ignoring.m_IgnoreEntityId = nearBox;
    CHECK(CPhysicsWorld2D::Query(scene, point, { 10.0f, 0.0f }, ignoring).size() == 1);
    CHECK(CPhysicsWorld2D::Query(scene, MakeCircle({ 3.2f, 0.0f }, 0.1f), { 0.0f, 0.0f }, {}).size() == 1);
}

TEST(physics2d, components_round_trip)
{
    CRigidbody2DComponent body;
    body.m_BodyType = ERigidbody2DType::KINEMATIC;
    body.m_Mass = 4.0f;
    body.m_GravityScale = -0.5f;
    body.m_CollisionDetection = ECollisionDetectionMode2D::CONTINUOUS;
    body.m_Interpolate = ERigidbodyInterpolate::INTERPOLATE;
    body.m_FreezeRotation = true;
    nlohmann::json json = nlohmann::json::object();
    body.Serialize(json);
    CRigidbody2DComponent loadedBody;
    loadedBody.Deserialize(json);
    CHECK(loadedBody.m_BodyType == ERigidbody2DType::KINEMATIC);
    CHECK_NEAR(loadedBody.m_Mass, 4.0f, 1e-6f);
    CHECK_NEAR(loadedBody.m_GravityScale, -0.5f, 1e-6f);
    CHECK(loadedBody.m_CollisionDetection == ECollisionDetectionMode2D::CONTINUOUS);
    CHECK(loadedBody.m_Interpolate == ERigidbodyInterpolate::INTERPOLATE);
    CHECK(loadedBody.m_FreezeRotation);

    CBoxCollider2DComponent box;
    box.m_Size = { 2.0f, 3.0f };
    box.m_Offset = { 0.5f, -0.5f };
    box.m_IsTrigger = true;
    box.m_Bounciness = 0.7f;
    json = nlohmann::json::object();
    box.Serialize(json);
    CBoxCollider2DComponent loadedBox;
    loadedBox.Deserialize(json);
    CHECK_NEAR(loadedBox.m_Size.y, 3.0f, 1e-6f);
    CHECK_NEAR(loadedBox.m_Offset.x, 0.5f, 1e-6f);
    CHECK(loadedBox.m_IsTrigger);
    CHECK_NEAR(loadedBox.m_Bounciness, 0.7f, 1e-6f);

    CCircleCollider2DComponent circle;
    circle.Deserialize({ { "radius", "wrong" }, { "offset", 5 } });
    CHECK_NEAR(circle.m_Radius, 0.5f, 1e-6f);
}
