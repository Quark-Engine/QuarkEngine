#include "engine/component_factory_registry.h"
#include "engine/fog_settings.h"
#include "engine/scene_document.h"
#include "scene.h"
#include "test_harness.h"

#include <cmath>
#include <limits>
#include <string>

namespace
{
    bool Near(float left, float right)
    {
        return std::fabs(left - right) < 0.001f;
    }

    quark::SFogSettings MakeFog()
    {
        quark::SFogSettings fog;
        fog.m_Enabled = true;
        fog.m_Color = { 10, 20, 30, 255 };
        fog.m_Type = quark::EFogType::LINEAR;
        fog.m_Density = 0.25f;
        fog.m_Start = 5.0f;
        fog.m_End = 45.0f;
        return fog;
    }
} // anonymous

TEST(Fog, DisabledFogHasNoRendererMode)
{
    quark::SFogSettings fog;
    CHECK(fog.GetRendererFog().m_Mode == EFogMode3D::NONE);
    fog.m_Enabled = true;
    CHECK(fog.GetRendererFog().m_Mode == EFogMode3D::EXPONENTIAL_SQUARED);
    fog.m_Type = quark::EFogType::EXPONENTIAL;
    CHECK(fog.GetRendererFog().m_Mode == EFogMode3D::EXPONENTIAL);
    fog.m_Type = quark::EFogType::LINEAR;
    CHECK(fog.GetRendererFog().m_Mode == EFogMode3D::LINEAR);
}

TEST(Fog, UniformsMeasureTheDistanceAlongTheView)
{
    const Mat4 view = Mat4::lookAt({ 0.0f, 0.0f, 10.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f });
    const SFogUniforms3D uniforms = BuildFogUniforms3D(MakeFog().GetRendererFog(), view);
    const auto distance = [&uniforms](const Vec3& point)
    {
        return uniforms.m_Plane.x * point.x + uniforms.m_Plane.y * point.y + uniforms.m_Plane.z * point.z +
            uniforms.m_Plane.w;
    };
    CHECK(Near(distance({ 0.0f, 0.0f, 0.0f }), 10.0f));
    CHECK(Near(distance({ 50.0f, -8.0f, -15.0f }), 25.0f));
    CHECK(Near(uniforms.m_Params.y - 5.0f * uniforms.m_Params.x, 1.0f));
    CHECK(Near(uniforms.m_Params.y - 25.0f * uniforms.m_Params.x, 0.5f));
    CHECK(Near(uniforms.m_Params.y - 45.0f * uniforms.m_Params.x, 0.0f));
    CHECK(BuildFogUniforms3D(SFog3D{}, view).m_Params.z == 0.0f);
}

TEST(Fog, SceneDocumentKeepsFog)
{
    CScene scene;
    scene.m_Fog = MakeFog();
    const CComponentFactoryRegistry factories;
    CScene loaded;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(scene), loaded, factories));
    CHECK(loaded.m_Fog.IsSame(scene.m_Fog));

    CHECK(quark::CSceneDocument::Deserialize(std::string("{\"entities\":[]}"), loaded, factories));
    CHECK(loaded.m_Fog.IsSame(quark::SFogSettings{}));
}

TEST(Fog, SnapshotRestoresAndComparesFog)
{
    CScene scene;
    const quark::SSceneSnapshot before = quark::CSceneDocument::CaptureSnapshot(scene);
    scene.m_Fog = MakeFog();
    const quark::SSceneSnapshot after = quark::CSceneDocument::CaptureSnapshot(scene, &before);
    CHECK(!before.HasSameContent(after));
    CHECK(after.HasSameContent(quark::CSceneDocument::CaptureSnapshot(scene, &after)));

    const CComponentFactoryRegistry factories;
    CHECK(quark::CSceneDocument::Deserialize(before.Document(), scene, factories));
    CHECK(!scene.m_Fog.m_Enabled);
    CHECK(quark::CSceneDocument::Deserialize(after.Document(), scene, factories));
    CHECK(scene.m_Fog.IsSame(MakeFog()));
}

TEST(Fog, SanitizeClampsBrokenValues)
{
    quark::SFogSettings fog;
    fog.m_Type = static_cast<quark::EFogType>(9);
    fog.m_Density = std::numeric_limits<float>::quiet_NaN();
    fog.m_Start = -std::numeric_limits<float>::infinity();
    fog.m_End = 1.0e9f;
    fog.Sanitize();
    CHECK(fog.m_Type == quark::EFogType::EXPONENTIAL_SQUARED);
    CHECK(Near(fog.m_Density, 0.01f));
    CHECK(fog.m_Start == 0.0f);
    CHECK(fog.m_End == quark::fog::MAX_DISTANCE);
}
