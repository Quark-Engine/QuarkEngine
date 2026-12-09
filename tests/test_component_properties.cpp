#include "test_harness.h"

#include "engine/component_properties.h"
#include "engine/scene_debug_draw.h"

#include <algorithm>

TEST(ComponentProperties, ListsSerializedTransformFields)
{
    CTransformComponent transform;
    const std::vector<std::string> vNames = quark::CComponentProperties::GetNames(transform);
    CHECK(std::find(vNames.begin(), vNames.end(), "position") != vNames.end());
    CHECK(std::find(vNames.begin(), vNames.end(), "rotation") != vNames.end());
    CHECK(std::find(vNames.begin(), vNames.end(), "scale") != vNames.end());
}

TEST(ComponentProperties, SetsVectorProperty)
{
    CTransformComponent transform;
    CHECK(quark::CComponentProperties::Set(transform, "position", nlohmann::json::array({ 1.0, 2.5, -3.0 })));
    CHECK_NEAR(transform.m_Position.x, 1.0f, 1e-6f);
    CHECK_NEAR(transform.m_Position.y, 2.5f, 1e-6f);
    CHECK_NEAR(transform.m_Position.z, -3.0f, 1e-6f);

    nlohmann::json value;
    CHECK(quark::CComponentProperties::Get(transform, "position", value));
    CHECK(value.is_array() && value.size() == 3);
    CHECK_NEAR(value[1].get<float>(), 2.5f, 1e-6f);
}

TEST(ComponentProperties, RejectsUnknownOrMismatchedValues)
{
    CTransformComponent transform;
    transform.m_Position = Vec3(4.0f, 5.0f, 6.0f);
    CHECK(!quark::CComponentProperties::Set(transform, "velocity", nlohmann::json::array({ 1.0, 2.0, 3.0 })));
    CHECK(!quark::CComponentProperties::Set(transform, "position", nlohmann::json::array({ 1.0, 2.0 })));
    CHECK(!quark::CComponentProperties::Set(transform, "position", nlohmann::json("up")));
    CHECK(!quark::CComponentProperties::Set(transform, "position", nlohmann::json::array({ 1.0, "x", 3.0 })));
    CHECK_NEAR(transform.m_Position.x, 4.0f, 1e-6f);
    CHECK_NEAR(transform.m_Position.y, 5.0f, 1e-6f);
    CHECK_NEAR(transform.m_Position.z, 6.0f, 1e-6f);
}

TEST(ComponentProperties, CoercesNumbersToTheStoredKind)
{
    CMaterialComponent material;
    CHECK(quark::CComponentProperties::Set(material, "color", nlohmann::json::array({ 254.6, 0.2, 10.0, 255.0 })));
    CHECK(material.m_Color.r == 255);
    CHECK(material.m_Color.g == 0);
    CHECK(material.m_Color.b == 10);

    CHECK(quark::CComponentProperties::Set(material, "texture_stretch", nlohmann::json(0.0)));
    CHECK(!material.m_TextureStretch);
    CHECK(quark::CComponentProperties::Set(material, "texture_stretch", nlohmann::json(true)));
    CHECK(material.m_TextureStretch);
}

TEST(ComponentProperties, KeepsComponentValidation)
{
    CMaterialComponent material;
    CHECK(quark::CComponentProperties::Set(material, "metallic", nlohmann::json(5.0)));
    CHECK_NEAR(material.m_Metallic, 1.0f, 1e-6f);
    CHECK(!quark::CComponentProperties::Set(material, "metallic", nlohmann::json("shiny")));
}

TEST(SceneDebugDraw, UnrenderedShapeSurvivesUntilGracePeriodEnds)
{
    quark::CSceneDebugDraw draw;
    quark::SSceneDebugShape shape;
    CHECK(draw.Add(shape));
    draw.Tick(0.5f);
    CHECK(draw.GetCount() == 1);
    draw.Tick(0.6f);
    CHECK(draw.GetCount() == 0);
}

TEST(SceneDebugDraw, DurationKeepsShapeAlive)
{
    quark::CSceneDebugDraw draw;
    quark::SSceneDebugShape shape;
    shape.m_RemainingSeconds = 2.0f;
    draw.Add(shape);
    draw.Tick(1.5f);
    CHECK(draw.GetCount() == 1);
    draw.Tick(2.0f);
    CHECK(draw.GetCount() == 0);
}

TEST(SceneDebugDraw, RejectsShapesPastTheLimit)
{
    quark::CSceneDebugDraw draw;
    quark::SSceneDebugShape shape;
    for (size_t shapeIndex = 0; shapeIndex < quark::CSceneDebugDraw::MAX_SHAPES; ++shapeIndex)
    {
        CHECK(draw.Add(shape));
    }
    CHECK(!draw.Add(shape));
    CHECK(draw.GetCount() == quark::CSceneDebugDraw::MAX_SHAPES);
    draw.Clear();
    CHECK(draw.GetCount() == 0);
}
