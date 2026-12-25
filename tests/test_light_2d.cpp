#include "test_harness.h"

#include "component.h"
#include "engine/animation_bindings.h"
#include "engine/animation_clip.h"
#include "engine/light_2d_geometry.h"
#include "engine/physics2d_geometry.h"
#include "engine/tile_edge_cache.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using quark::SEdge2D;
using quark::SLightFrame2D;
using quark::STile;
using quark::TTileCells;

namespace
{
    bool Contains(const std::vector<Vec2>& vPolygon, const Vec2& point)
    {
        bool isLeft = true;
        bool isRight = true;
        for (size_t i = 0; i < vPolygon.size(); ++i)
        {
            const Vec2& start = vPolygon[i];
            const float side = quark::physics2d::Cross(vPolygon[(i + 1) % vPolygon.size()] - start, point - start);
            isLeft = isLeft && side >= 0.0f;
            isRight = isRight && side <= 0.0f;
        }
        return !vPolygon.empty() && (isLeft || isRight);
    }

    bool IsShadowed(const SLightFrame2D& frame, const std::vector<SEdge2D>& vEdges, bool selfShadows, const Vec2& point)
    {
        return std::any_of(
            vEdges.begin(), vEdges.end(),
            [&](const SEdge2D& edge)
            {
                const quark::SShadow2D shadow = quark::lights_2d::BuildEdgeShadow(frame, edge, selfShadows);
                return Contains(shadow.m_vNear, frame.ToLocal(point)) || Contains(shadow.m_vFar, frame.ToLocal(point));
            });
    }

    std::vector<SEdge2D> MakeBoxEdges(const Vec2& center, float half)
    {
        std::vector<SEdge2D> vEdges;
        quark::lights_2d::AppendOutline({ { center.x - half, center.y - half },
                                          { center.x + half, center.y - half },
                                          { center.x + half, center.y + half },
                                          { center.x - half, center.y + half } },
                                        vEdges);
        return vEdges;
    }

    bool HasEdge(const std::vector<SEdge2D>& vEdges, const Vec2& start, const Vec2& end)
    {
        return std::any_of(vEdges.begin(), vEdges.end(),
                           [&](const SEdge2D& edge)
                           {
                               return edge.m_Start.x == start.x && edge.m_Start.y == start.y && edge.m_End.x == end.x &&
                                   edge.m_End.y == end.y;
                           });
    }
} // anonymous

TEST(Light2D, ShadowStartsBehindCaster)
{
    SLightFrame2D frame;
    frame.m_Radius = 10.0f;
    const std::vector<SEdge2D> vEdges = MakeBoxEdges({ 4.0f, 0.0f }, 1.0f);
    CHECK(!IsShadowed(frame, vEdges, false, { 2.0f, 0.0f }));
    CHECK(!IsShadowed(frame, vEdges, false, { 4.0f, 0.0f }));
    CHECK(IsShadowed(frame, vEdges, false, { 6.0f, 0.0f }));
    CHECK(IsShadowed(frame, vEdges, false, { 9.5f, 1.5f }));
    CHECK(!IsShadowed(frame, vEdges, false, { 6.0f, 4.0f }));
    CHECK(!IsShadowed(frame, vEdges, false, { -6.0f, 0.0f }));
}

TEST(Light2D, SelfShadowCoversCaster)
{
    SLightFrame2D frame;
    frame.m_Radius = 10.0f;
    const std::vector<SEdge2D> vEdges = MakeBoxEdges({ 4.0f, 0.0f }, 1.0f);
    CHECK(!IsShadowed(frame, vEdges, true, { 2.5f, 0.0f }));
    CHECK(IsShadowed(frame, vEdges, true, { 4.0f, 0.0f }));
    CHECK(IsShadowed(frame, vEdges, true, { 8.0f, 0.0f }));
}

TEST(Light2D, InsideCasterDarkensOutside)
{
    SLightFrame2D frame;
    frame.m_Radius = 5.0f;
    const std::vector<SEdge2D> vEdges = MakeBoxEdges({ 0.0f, 0.0f }, 1.0f);
    CHECK(!IsShadowed(frame, vEdges, false, { 0.5f, 0.5f }));
    CHECK(IsShadowed(frame, vEdges, false, { 3.0f, 0.2f }));
    CHECK(IsShadowed(frame, vEdges, false, { -0.3f, -3.0f }));
    CHECK(!IsShadowed(frame, vEdges, true, { 3.0f, 0.2f }));
}

TEST(Light2D, ShadowIgnoresDistantAndFlatEdges)
{
    SLightFrame2D frame;
    frame.m_Radius = 2.0f;
    CHECK(quark::lights_2d::BuildEdgeShadow(frame, { { 5.0f, -1.0f }, { 5.0f, 1.0f } }, false).IsEmpty());
    CHECK(quark::lights_2d::BuildShadow({ 0.2f, 0.0f }, { 0.8f, 0.0f }).IsEmpty());
}

TEST(Light2D, ShadowSpreadGrowsWithDistance)
{
    const quark::SShadow2D shadow = quark::lights_2d::BuildShadow({ 0.1f, -0.2f }, { 0.1f, 0.2f });
    CHECK_NEAR(shadow.GetSpread({ 0.1f, 0.1f }), 0.0f, 0.001f);
    CHECK_NEAR(shadow.GetSpread({ 0.2f, 0.0f }), 0.5f, 0.001f);
    CHECK_NEAR(shadow.GetSpread({ 0.9f, 0.0f }), 1.0f, 0.001f);
    CHECK(shadow.m_vNear.size() >= 3 && shadow.m_vFar.size() >= 3);
    for (const Vec2& point : shadow.m_vNear)
    {
        CHECK(point.x >= 0.0999f && point.x <= 0.3001f);
    }
    for (const Vec2& point : shadow.m_vFar)
    {
        CHECK(point.x >= 0.2999f && point.x <= 1.0001f && std::fabs(point.y) <= 1.0001f);
    }
}

TEST(Light2D, DirectionalShadowIsParallel)
{
    SLightFrame2D frame;
    frame.m_Radius = 10.0f;
    const auto isShadowed = [&frame](const Vec2& point, float length, bool selfShadows)
    {
        const std::vector<SEdge2D> vEdges = MakeBoxEdges({ 2.0f, 0.0f }, 1.0f);
        return std::any_of(vEdges.begin(), vEdges.end(),
                           [&](const SEdge2D& edge)
                           {
                               std::vector<quark::SShadow2D> vShadows;
                               quark::lights_2d::AppendDirectionalEdgeShadow(frame, frame, edge, length, selfShadows,
                                                                             vShadows);
                               return std::any_of(vShadows.begin(), vShadows.end(),
                                                  [&](const quark::SShadow2D& shadow)
                                                  {
                                                      return Contains(shadow.m_vNear, frame.ToLocal(point));
                                                  });
                           });
    };
    CHECK(!isShadowed({ 2.0f, -2.0f }, 4.0f, false));
    CHECK(!isShadowed({ 2.0f, 0.0f }, 4.0f, false));
    CHECK(isShadowed({ 1.1f, 1.5f }, 4.0f, false));
    CHECK(isShadowed({ 2.9f, 4.9f }, 4.0f, false));
    CHECK(!isShadowed({ 3.1f, 4.9f }, 4.0f, false));
    CHECK(!isShadowed({ 2.0f, 5.1f }, 4.0f, false));
    CHECK(isShadowed({ 2.0f, 9.9f }, 1000.0f, false));
    CHECK(!isShadowed({ 2.0f, 1.5f }, 0.0f, false));
    CHECK(isShadowed({ 2.0f, 0.0f }, 4.0f, true));
    CHECK(isShadowed({ 2.0f, 4.9f }, 4.0f, true));
    CHECK(!isShadowed({ 2.0f, -1.1f }, 4.0f, true));
}

TEST(Light2D, DirectionalShadowSpreadFollowsEdge)
{
    const std::vector<Vec2> vView = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
    std::vector<quark::SShadow2D> vShadows;
    quark::lights_2d::AppendDirectionalShadow({ 0.4f, 0.2f }, { -0.4f, -0.2f }, 0.5f, vView, vShadows);
    CHECK(!vShadows.empty());
    const quark::SShadow2D& shadow = vShadows.front();
    CHECK_NEAR(shadow.GetSpread({ 0.0f, 0.0f }), 0.0f, 0.001f);
    CHECK_NEAR(shadow.GetSpread({ 0.2f, 0.35f }), 0.5f, 0.001f);
    CHECK_NEAR(shadow.GetSpread({ -0.2f, 0.4f }), 1.0f, 0.001f);
    CHECK(shadow.m_vNear.size() >= 3);
    vShadows.clear();
    const float upright = 0.3f;
    quark::lights_2d::AppendDirectionalShadow({ upright, 0.0f }, { upright, 0.5f }, 1.0f, vView, vShadows);
    CHECK(vShadows.empty());
}

TEST(Light2D, DirectionalShadowFadesToItsEnd)
{
    const std::vector<Vec2> vView = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
    std::vector<quark::SShadow2D> vShadows;
    quark::lights_2d::AppendDirectionalShadow({ 0.4f, 0.0f }, { -0.4f, 0.0f }, 0.8f, vView, vShadows);
    CHECK(vShadows.size() > 1);
    float depth = -1.0f;
    float covered = 0.0f;
    for (const quark::SShadow2D& shadow : vShadows)
    {
        CHECK(shadow.m_Depth > depth);
        depth = shadow.m_Depth;
        for (const Vec2& point : shadow.m_vNear)
        {
            CHECK_NEAR(shadow.GetOpacity(point), 1.0f - point.y / 0.8f, 0.001f);
            covered = std::max(covered, point.y);
        }
    }
    CHECK_NEAR(covered, 0.8f, 0.001f);
    CHECK_NEAR(vShadows.front().GetOpacity({ 0.0f, 0.0f }), 1.0f, 0.001f);
    CHECK_NEAR(quark::lights_2d::BuildShadow({ 0.2f, -0.1f }, { 0.2f, 0.1f }).GetOpacity({ 0.9f, 0.0f }), 1.0f, 0.001f);
}

TEST(Light2D, DirectionalFrameCoversViewWithoutSwimming)
{
    SLightFrame2D light;
    light.m_Right = { 0.8f, 0.6f };
    light.m_Up = { -0.6f, 0.8f };
    constexpr int TEXELS = 2048;
    float radius = 0.0f;
    for (int step = 0; step < 50; ++step)
    {
        const Vec2 center = { static_cast<float>(step) * 0.0137f + 40.0f, static_cast<float>(step) * -0.0071f };
        std::vector<Vec2> vPoints;
        for (const Vec2& corner :
             { Vec2{ -8.0f, -4.5f }, Vec2{ 8.0f, -4.5f }, Vec2{ 8.0f, 4.5f }, Vec2{ -8.0f, 4.5f } })
        {
            vPoints.push_back(center + corner);
        }
        const SLightFrame2D frame = quark::lights_2d::MakeViewFrame(vPoints, 0.0f, TEXELS);
        const SLightFrame2D shadowFrame = quark::lights_2d::MakeDirectionalFrame(light, frame);
        for (const Vec2& corner :
             { Vec2{ -1.0f, -1.0f }, Vec2{ 1.0f, -1.0f }, Vec2{ 1.0f, 1.0f }, Vec2{ -1.0f, 1.0f } })
        {
            const Vec3 world = frame.ToWorld(corner);
            const Vec2 local = shadowFrame.ToLocal({ world.x, world.y });
            CHECK(std::fabs(local.x) <= 1.0001f && std::fabs(local.y) <= 1.0001f);
        }
        for (const Vec2& point : vPoints)
        {
            const Vec2 local = frame.ToLocal(point);
            CHECK(std::fabs(local.x) <= 1.0f && std::fabs(local.y) <= 1.0f);
        }
        CHECK(step == 0 || frame.m_Radius == radius);
        radius = frame.m_Radius;
        const float texel = frame.ToLocal({ 0.0f, 0.0f }).x * static_cast<float>(TEXELS) * 0.5f;
        CHECK_NEAR(texel, std::round(texel), 0.02f);
    }
}

TEST(Light2D, FrameFollowsRotation)
{
    CLight2DComponent light;
    light.m_OuterRadius = 4.0f;
    const Mat4 world = MatrixTranslate(3.0f, 2.0f, 1.0f) * MatrixRotate({ 0.0f, 0.0f, 1.0f }, 90.0f * DEG2RAD);
    const SLightFrame2D frame = quark::lights_2d::MakeFrame(light, world);
    const Vec3 tip = frame.ToWorld({ 0.0f, 1.0f });
    CHECK_NEAR(std::fabs(tip.x - 3.0f), 4.0f, 0.001f);
    CHECK_NEAR(tip.y, 2.0f, 0.001f);
    CHECK_NEAR(tip.z, 1.0f, 0.001f);
    const Vec2 local = frame.ToLocal({ tip.x, tip.y });
    CHECK_NEAR(local.x, 0.0f, 0.001f);
    CHECK_NEAR(local.y, 1.0f, 0.001f);
}

TEST(Light2D, TileEdgesAreMerged)
{
    TTileCells tiles;
    tiles[{ 0, 0 }] = STile{};
    tiles[{ 1, 0 }] = STile{};
    tiles[{ 1, 1 }] = STile{};
    const std::vector<SEdge2D> vEdges = quark::lights_2d::BuildTileEdges(tiles);
    CHECK(vEdges.size() == 6);
    CHECK(HasEdge(vEdges, { 0.0f, 0.0f }, { 2.0f, 0.0f }));
    CHECK(HasEdge(vEdges, { 2.0f, 0.0f }, { 2.0f, 2.0f }));
    CHECK(HasEdge(vEdges, { 1.0f, 1.0f }, { 0.0f, 1.0f }));
    CHECK(HasEdge(vEdges, { 1.0f, 2.0f }, { 1.0f, 1.0f }));
    CHECK(quark::lights_2d::BuildTileEdges({}).empty());
}

TEST(Light2D, MirroredEdgesStayOutward)
{
    const std::vector<SEdge2D> vEdges = MakeBoxEdges({ 4.0f, 0.0f }, 1.0f);
    const std::vector<SEdge2D> vMirrored =
        quark::lights_2d::TransformEdges(vEdges, { 1.0f, 1.0f }, { 0.0f, 0.0f }, MatrixScale(-1.0f, 1.0f, 1.0f));
    SLightFrame2D frame;
    frame.m_Radius = 10.0f;
    CHECK(!IsShadowed(frame, vMirrored, false, { -4.0f, 0.0f }));
    CHECK(IsShadowed(frame, vMirrored, false, { -7.0f, 0.0f }));
}

TEST(Light2D, CasterUsesChosenShape)
{
    quark::CTileEdgeCache tileEdges;
    CEntity entity;
    auto pCollider = std::make_shared<CCircleCollider2DComponent>();
    pCollider->m_Radius = 2.0f;
    entity.GetComponents()->AddComponent(pCollider);
    CShadowCaster2DComponent caster;
    CHECK(quark::lights_2d::BuildCasterEdges(entity, caster, MatrixIdentity(), tileEdges).empty());
    caster.m_Source = EShadowCaster2DSource::COLLIDER;
    const std::vector<SEdge2D> vEdges = quark::lights_2d::BuildCasterEdges(entity, caster, MatrixIdentity(), tileEdges);
    CHECK(vEdges.size() == 32);
    CHECK_NEAR(std::hypot(vEdges[5].m_Start.x, vEdges[5].m_Start.y), 2.0f, 0.001f);
    pCollider->m_Enabled = false;
    CHECK(quark::lights_2d::BuildCasterEdges(entity, caster, MatrixIdentity(), tileEdges).empty());
}

TEST(Light2D, TileEdgeCacheFollowsRevision)
{
    quark::CTileEdgeCache tileEdges;
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "Square" };
    STile tile;
    tile.m_Sprite = { 0, 0, 0 };
    CHECK(tilemap.SetTile({ 0, 0 }, tile));
    CHECK(tileEdges.GetEdges(tilemap).size() == 4);
    CHECK(tilemap.SetTile({ 5, 0 }, tile));
    CHECK(tileEdges.GetEdges(tilemap).size() == 8);
    CHECK(tileEdges.GetSize() == 2);
    for (int i = 0; i < 200; ++i)
    {
        tileEdges.GetEdges(tilemap);
        tileEdges.EndFrame();
    }
    CHECK(tileEdges.GetSize() == 1);
}

TEST(Light2D, LayersAndClamping)
{
    CLight2DComponent light;
    CHECK(light.AffectsLayer(0) && light.AffectsLayer(77));
    light.SetLayerAffected(0, false);
    CHECK(!light.m_AffectsAllLayers);
    CHECK(!light.AffectsLayer(0));
    light.SetLayerAffected(3, true);
    light.SetLayerAffected(3, true);
    CHECK(light.AffectsLayer(3));
    CHECK(std::count(light.m_vLayerIds.begin(), light.m_vLayerIds.end(), 3) == 1);
    light.m_OuterRadius = 2.0f;
    light.m_InnerRadius = 9.0f;
    light.m_OuterAngle = 500.0f;
    light.m_Intensity = -1.0f;
    light.m_ShadowStrength = 4.0f;
    light.ClampSettings();
    CHECK(light.m_InnerRadius == 2.0f);
    CHECK(light.m_OuterAngle == 360.0f);
    CHECK(light.m_Intensity == 0.0f);
    CHECK(light.m_ShadowStrength == 1.0f);
}

TEST(Light2D, SerializationRoundTrip)
{
    CLight2DComponent light;
    light.m_Type = ELight2DType::SPOT;
    light.m_Color = { 10, 20, 30, 255 };
    light.m_Intensity = 2.5f;
    light.m_InnerRadius = 1.0f;
    light.m_OuterRadius = 7.0f;
    light.m_InnerAngle = 20.0f;
    light.m_OuterAngle = 80.0f;
    light.m_Falloff = 0.2f;
    light.SetLayerAffected(0, true);
    light.m_CastsShadows = false;
    light.m_ShadowStrength = 0.4f;
    light.m_ShadowSoftness = 0.9f;
    light.m_ShadowLength = 12.0f;
    nlohmann::json json;
    light.Serialize(json);
    CLight2DComponent restored;
    restored.Deserialize(json);
    CHECK(restored.m_Type == ELight2DType::SPOT);
    CHECK(restored.m_Color.g == 20);
    CHECK(restored.m_Intensity == 2.5f);
    CHECK(restored.m_OuterRadius == 7.0f && restored.m_InnerRadius == 1.0f);
    CHECK(restored.m_InnerAngle == 20.0f && restored.m_OuterAngle == 80.0f);
    CHECK(!restored.m_AffectsAllLayers && restored.AffectsLayer(0) && !restored.AffectsLayer(1));
    CHECK(!restored.m_CastsShadows);
    CHECK_NEAR(restored.m_ShadowSoftness, 0.9f, 0.0001f);
    CHECK(restored.m_ShadowLength == 12.0f);
    restored.Deserialize({ { "light_type", 99 }, { "outer_radius", -5.0f }, { "layers", "broken" } });
    CHECK(restored.m_Type == ELight2DType::DIRECTIONAL);
    CHECK(restored.m_OuterRadius > 0.0f);

    CShadowCaster2DComponent caster;
    caster.m_Source = EShadowCaster2DSource::COLLIDER;
    caster.m_SelfShadows = true;
    nlohmann::json casterJson;
    caster.Serialize(casterJson);
    CShadowCaster2DComponent restoredCaster;
    restoredCaster.Deserialize(casterJson);
    CHECK(restoredCaster.m_Source == EShadowCaster2DSource::COLLIDER && restoredCaster.m_SelfShadows);
}

TEST(Light2D, OldSpritesReceiveLight)
{
    CSpriteRendererComponent renderer;
    renderer.Deserialize({ { "sprite", "Square" } });
    CHECK(renderer.m_IsLit);
    renderer.m_IsLit = false;
    nlohmann::json json;
    renderer.Serialize(json);
    CSpriteRendererComponent restored;
    restored.Deserialize(json);
    CHECK(!restored.m_IsLit);
}

TEST(Light2D, PropertiesCanBeAnimated)
{
    using quark::EAnimationProperty;
    CScene scene;
    scene.m_vEntities.emplace_back();
    auto pLight = std::make_shared<CLight2DComponent>();
    pLight->m_InnerRadius = 1.0f;
    scene.m_vEntities[0].GetComponents()->AddComponent(pLight);
    CHECK(quark::animation_bindings::Write(scene, 0, EAnimationProperty::LIGHT_2D_INTENSITY, 3.0f));
    CHECK(quark::animation_bindings::Write(scene, 0, EAnimationProperty::LIGHT_2D_OUTER_RADIUS, 0.5f));
    CHECK(quark::animation_bindings::Write(scene, 0, EAnimationProperty::LIGHT_2D_COLOR_G, 0.0f));
    CHECK(quark::animation_bindings::Write(scene, 0, EAnimationProperty::LIGHT_2D_ENABLED, 0.0f));
    CHECK(pLight->m_Intensity == 3.0f && pLight->m_OuterRadius == 0.5f && pLight->m_InnerRadius == 1.0f);
    CHECK(pLight->m_Color.g == 0 && pLight->m_Color.r == 255 && !pLight->m_Enabled);
    float value = 0.0f;
    CHECK(quark::animation_bindings::Read(scene, 0, EAnimationProperty::LIGHT_2D_INTENSITY, value) && value == 3.0f);
    CHECK(quark::animation_bindings::Read(scene, 0, EAnimationProperty::LIGHT_2D_COLOR_R, value) && value == 1.0f);
    CHECK(!quark::animation_bindings::Read(scene, 0, EAnimationProperty::SPRITE_COLOR_R, value));
    CHECK(quark::animation_clip::FindProperty("light_2d.color.b") == EAnimationProperty::LIGHT_2D_COLOR_B);
}
