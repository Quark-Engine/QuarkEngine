#include "component.h"
#include "engine/component_factory_registry.h"
#include "engine/scene_document.h"
#include "engine/transform.h"
#include "entity.h"
#include "lighting.h"
#include "scene.h"
#include "test_harness.h"

#include <cmath>
#include <memory>
#include <string>

namespace
{
    nlohmann::json MakeEntity(int parentId, const Vec3& position, const Vec3& rotation, const Vec3& scale)
    {
        nlohmann::json transform;
        transform["type"] = "Transform";
        transform["data"] = { { "position", { position.x, position.y, position.z } },
                              { "rotation", { rotation.x, rotation.y, rotation.z } },
                              { "scale", { scale.x, scale.y, scale.z } } };
        nlohmann::json entity;
        entity["name"] = "Entity";
        entity["parent_id"] = parentId;
        entity["components"] = nlohmann::json::array({ transform });
        return entity;
    }

    void AddLight(nlohmann::json& entity, int type, const Vec3& target)
    {
        nlohmann::json light;
        light["type"] = "Light";
        light["data"] = { { "light_type", type }, { "light_target", { target.x, target.y, target.z } } };
        entity["components"].push_back(light);
    }

    CScene Load(const nlohmann::json& entities)
    {
        nlohmann::json document;
        document["entities"] = entities;
        CScene scene;
        CHECK(quark::CSceneDocument::Deserialize(document.dump(), scene, CComponentFactoryRegistry{}));
        return scene;
    }

    void CheckDirection(const CScene& scene, int entityIndex, const Vec3& expected)
    {
        const Vec3 direction = GetLightDirection(quark::ComposeWorld(scene, entityIndex));
        CHECK_NEAR(direction.dot(expected.normalized()), 1.0f, 1e-4);
    }

    void CheckMatrix(const Mat4& actual, const Mat4& expected)
    {
        for (int i = 0; i < 16; ++i)
        {
            CHECK_NEAR(actual.m[i], expected.m[i], 2e-3);
        }
    }

    Mat4 MakeWorld(const Vec3& position, const Vec3& rotation, const Vec3& scale)
    {
        CTransformComponent transform;
        transform.m_Position = position;
        transform.m_Rotation = rotation;
        transform.m_Scale = scale;
        return quark::ComposeLocal(transform);
    }
} // anonymous

TEST(LightDirection, follows_the_forward_axis)
{
    const Vec3 forward = GetLightDirection(Mat4::identity());
    CHECK_NEAR(forward.z, -1.0f, 1e-6);
    const Vec3 down = GetLightDirection(MakeWorld({ 3.0f, 4.0f, 5.0f }, { -90.0f, 30.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }));
    CHECK_NEAR(down.y, -1.0f, 1e-5);
}

TEST(LightDirection, old_target_becomes_a_rotation)
{
    for (const int type : { LIGHT_TYPE_DIRECTIONAL, LIGHT_TYPE_SPOT })
    {
        nlohmann::json light = MakeEntity(-1, { 5.0f, 10.0f, -5.0f }, { 45.0f, -30.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
        AddLight(light, type, { 1.0f, 0.0f, 2.0f });
        const CScene scene = Load(nlohmann::json::array({ light }));

        CheckDirection(scene, 0, { -4.0f, -10.0f, 7.0f });
        const CTransformComponent* pTransform = scene.m_vEntities[0].GetTransformComponent();
        CHECK_NEAR(pTransform->m_Position.x, 5.0f, 1e-5);
        CHECK_NEAR(pTransform->m_Position.y, 10.0f, 1e-5);
        CHECK_NEAR(pTransform->m_Rotation.z, 0.0f, 1e-5);

        const std::string saved = quark::CSceneDocument::Serialize(scene);
        CHECK(saved.find("light_target") == std::string::npos);
        CScene reloaded;
        CHECK(quark::CSceneDocument::Deserialize(saved, reloaded, CComponentFactoryRegistry{}));
        CheckDirection(reloaded, 0, { -4.0f, -10.0f, 7.0f });
    }
}

TEST(LightDirection, old_target_of_a_point_light_is_dropped)
{
    nlohmann::json light = MakeEntity(-1, { 5.0f, 10.0f, -5.0f }, { 45.0f, -30.0f, 7.0f }, { 1.0f, 1.0f, 1.0f });
    AddLight(light, LIGHT_TYPE_POINT, { 0.0f, 0.0f, 0.0f });
    const CScene scene = Load(nlohmann::json::array({ light }));
    CHECK_NEAR(scene.m_vEntities[0].GetTransformComponent()->m_Rotation.x, 45.0f, 1e-5);
    CHECK_NEAR(scene.m_vEntities[0].GetTransformComponent()->m_Rotation.z, 7.0f, 1e-5);
}

TEST(LightDirection, old_target_at_the_light_points_down)
{
    nlohmann::json light = MakeEntity(-1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
    AddLight(light, LIGHT_TYPE_DIRECTIONAL, { 0.0f, 0.0f, 0.0f });
    CheckDirection(Load(nlohmann::json::array({ light })), 0, { 0.0f, -1.0f, 0.0f });
}

TEST(LightDirection, old_target_respects_parents_and_keeps_children)
{
    const Vec3 one = { 1.0f, 1.0f, 1.0f };
    for (const Vec3& target : { Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, -50.0f, 2.0f }, Vec3{ 9.0f, 3.0f, -4.0f } })
    {
        for (const Vec3& parentScale : { one, Vec3{ 2.0f, 2.0f, 2.0f }, Vec3{ 1.0f, 3.0f, 0.5f } })
        {
            nlohmann::json child = MakeEntity(1, { 0.5f, 1.0f, -2.0f }, { 10.0f, 20.0f, 30.0f }, { 1.0f, 2.0f, 1.0f });
            nlohmann::json light = MakeEntity(2, { 1.0f, 4.0f, 0.0f }, { 15.0f, 0.0f, 0.0f }, one);
            nlohmann::json parent = MakeEntity(-1, { -3.0f, 2.0f, 6.0f }, { 25.0f, 70.0f, -10.0f }, parentScale);
            AddLight(light, LIGHT_TYPE_DIRECTIONAL, target);

            const Mat4 parentWorld = MakeWorld({ -3.0f, 2.0f, 6.0f }, { 25.0f, 70.0f, -10.0f }, parentScale);
            const Mat4 lightWorld = parentWorld * MakeWorld({ 1.0f, 4.0f, 0.0f }, { 15.0f, 0.0f, 0.0f }, one);
            const Mat4 childWorld =
                lightWorld * MakeWorld({ 0.5f, 1.0f, -2.0f }, { 10.0f, 20.0f, 30.0f }, { 1.0f, 2.0f, 1.0f });
            const Vec3 lightPosition = { lightWorld.m[12], lightWorld.m[13], lightWorld.m[14] };

            const CScene scene = Load(nlohmann::json::array({ child, light, parent }));
            CheckDirection(scene, 1, target - lightPosition);
            const Mat4 newLightWorld = quark::ComposeWorld(scene, 1);
            CHECK_NEAR(newLightWorld.m[12], lightPosition.x, 1e-3);
            CHECK_NEAR(newLightWorld.m[13], lightPosition.y, 1e-3);
            CHECK_NEAR(newLightWorld.m[14], lightPosition.z, 1e-3);
            CheckMatrix(quark::ComposeWorld(scene, 0), childWorld);
            CheckMatrix(quark::ComposeWorld(scene, 2), parentWorld);
        }
    }
}

TEST(LightDirection, old_prefab_is_converted)
{
    nlohmann::json light = MakeEntity(-1, { 0.0f, 4.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
    AddLight(light, LIGHT_TYPE_SPOT, { 0.0f, 0.0f, 0.0f });
    light.erase("parent_id");
    CScene scene;
    CHECK(quark::CSceneDocument::InstantiatePrefab(light.dump(), scene, CComponentFactoryRegistry{}, -1));
    CheckDirection(scene, 0, { 0.0f, -1.0f, 0.0f });
}
