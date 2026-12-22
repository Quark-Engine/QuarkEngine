#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "component.h"
#include "engine/particle_emitter.h"
#include "engine/particle_geometry.h"
#include "engine/particle_settings.h"
#include "engine/particle_system.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace
{
    constexpr float STEP = 1.0f / 60.0f;
    const Vec3 GRAVITY = { 0.0f, -10.0f, 0.0f };

    quark::SParticleSettings MakeSettings()
    {
        quark::SParticleSettings settings;
        settings.m_Main.m_AutoRandomSeed = false;
        settings.m_Main.m_RandomSeed = 7;
        settings.m_Main.m_Loop = false;
        settings.m_Main.m_StartSpeed.SetConstant(0.0f);
        settings.m_Emission.m_RateOverTime = 0.0f;
        settings.m_Shape.m_Enabled = false;
        return settings;
    }

    void Advance(quark::CParticleEmitter& emitter, const quark::SParticleSettings& settings, float seconds,
                 const Mat4& world = Mat4::identity())
    {
        const int frames = static_cast<int>(std::lround(seconds / STEP));
        for (int i = 0; i < frames; ++i)
        {
            emitter.Update(settings, world, GRAVITY, STEP);
        }
    }

    CParticleSystemComponent& AddParticles(CScene& scene, const std::string& name, int parentIndex = -1)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        entity.m_ParentId = parentIndex;
        auto pComponent = std::make_shared<CParticleSystemComponent>();
        entity.GetComponents()->AddComponent(pComponent);
        scene.m_vEntities.push_back(std::move(entity));
        return *pComponent;
    }

    Camera3D MakeCamera()
    {
        Camera3D camera = {};
        camera.position = { 0.0f, 0.0f, 10.0f };
        camera.target = { 0.0f, 0.0f, 0.0f };
        camera.up = { 0.0f, 1.0f, 0.0f };
        return camera;
    }
} // anonymous

TEST(Particles, RateOverTimeEmitsTheExpectedCount)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Emission.m_RateOverTime = 30.0f;
    quark::CParticleEmitter emitter;
    emitter.Play(settings);
    Advance(emitter, settings, 2.0f);
    CHECK_NEAR(emitter.GetParticles().size(), 60, 1.0);
    Advance(emitter, settings, 4.0f);
    CHECK(!emitter.IsEmitting());
    CHECK(emitter.IsPlaying());
    Advance(emitter, settings, 5.0f);
    CHECK(emitter.GetParticles().empty());
    CHECK(!emitter.IsAlive());
}

TEST(Particles, MaxParticlesLimitsEmission)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_MaxParticles = 12;
    quark::CParticleEmitter emitter;
    emitter.Emit(settings, Mat4::identity(), 100);
    CHECK(emitter.GetParticles().size() == 12);
}

TEST(Particles, BurstsFireOncePerCycleAndLoop)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_Duration = 1.0f;
    settings.m_Main.m_StartLifetime.SetConstant(100.0f);
    settings.m_Emission.m_vBursts.push_back({ 0.0f, 10, 3, 0.25f, 1.0f });
    quark::CParticleEmitter once;
    once.Play(settings);
    Advance(once, settings, 2.0f);
    CHECK(once.GetParticles().size() == 30);

    settings.m_Main.m_Loop = true;
    quark::CParticleEmitter looping;
    looping.Play(settings);
    Advance(looping, settings, 1.9f);
    CHECK(looping.GetParticles().size() == 60);
    CHECK(looping.IsEmitting());
}

TEST(Particles, StartDelayPostponesEmission)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_StartDelay.SetConstant(1.0f);
    settings.m_Emission.m_vBursts.push_back({});
    quark::CParticleEmitter emitter;
    emitter.Play(settings);
    Advance(emitter, settings, 0.9f);
    CHECK(emitter.GetParticles().empty());
    CHECK(emitter.IsPlaying());
    Advance(emitter, settings, 0.2f);
    CHECK(emitter.GetParticles().size() == 30);
}

TEST(Particles, PrewarmFillsALoopingSystem)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_Loop = true;
    settings.m_Main.m_Prewarm = true;
    settings.m_Emission.m_RateOverTime = 10.0f;
    quark::CParticleEmitter emitter;
    emitter.Play(settings);
    emitter.Update(settings, Mat4::identity(), GRAVITY, STEP);
    CHECK(emitter.GetParticles().size() >= 45);
}

TEST(Particles, PauseStopAndClear)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_Loop = true;
    settings.m_Emission.m_RateOverTime = 60.0f;
    quark::CParticleEmitter emitter;
    emitter.Play(settings);
    Advance(emitter, settings, 1.0f);
    const size_t count = emitter.GetParticles().size();
    emitter.Pause();
    Advance(emitter, settings, 1.0f);
    CHECK(emitter.IsPaused() && !emitter.IsPlaying());
    CHECK(emitter.GetParticles().size() == count);
    emitter.Play(settings);
    CHECK(emitter.IsPlaying());
    emitter.Stop(false);
    CHECK(!emitter.IsEmitting() && emitter.IsAlive());
    CHECK(emitter.GetParticles().size() == count);
    emitter.Stop(true);
    CHECK(!emitter.IsAlive() && emitter.GetParticles().empty());
}

TEST(Particles, GravityPullsDownInARotatedLocalSpace)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_GravityModifier = 1.0f;
    const Mat4 world = Mat4::rotationX(-90.0f * DEG2RAD);
    for (const quark::EParticleSimulationSpace space :
         { quark::EParticleSimulationSpace::LOCAL, quark::EParticleSimulationSpace::WORLD })
    {
        settings.m_Main.m_SimulationSpace = space;
        quark::CParticleEmitter emitter;
        emitter.Emit(settings, world, 1);
        Advance(emitter, settings, 1.0f, world);
        const Vec3 position = space == quark::EParticleSimulationSpace::LOCAL
            ? quark::particles::TransformPoint(world, emitter.GetParticles()[0].m_Position)
            : emitter.GetParticles()[0].m_Position;
        CHECK_NEAR(position.y, -5.0f, 0.2f);
        CHECK_NEAR(position.z, 0.0f, 0.01f);
    }
}

TEST(Particles, WorldSpaceParticlesStayBehind)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_SimulationSpace = quark::EParticleSimulationSpace::WORLD;
    settings.m_Emission.m_RateOverDistance = 2.0f;
    quark::CParticleEmitter emitter;
    emitter.Play(settings);
    emitter.Update(settings, Mat4::identity(), GRAVITY, STEP);
    emitter.Update(settings, Mat4::translation(10.0f, 0.0f, 0.0f), GRAVITY, 0.5f);
    CHECK_NEAR(emitter.GetParticles().size(), 20, 1.0);
    const auto [first, last] = std::minmax_element(emitter.GetParticles().begin(), emitter.GetParticles().end(),
                                                   [](const quark::SParticle& left, const quark::SParticle& right)
                                                   {
                                                       return left.m_Position.x < right.m_Position.x;
                                                   });
    CHECK(first->m_Position.x < 2.0f);
    CHECK_NEAR(last->m_Position.x, 10.0f, 0.01f);
}

TEST(Particles, ShapesStayInsideTheirBounds)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_StartSpeed.SetConstant(1.0f);
    settings.m_Shape.m_Enabled = true;
    settings.m_Shape.m_Radius = 2.0f;
    for (int shape = 0; shape <= static_cast<int>(quark::EParticleShape::EDGE); ++shape)
    {
        settings.m_Shape.m_Shape = static_cast<quark::EParticleShape>(shape);
        quark::CParticleEmitter emitter;
        emitter.Emit(settings, Mat4::identity(), 200);
        for (const quark::SParticle& particle : emitter.GetParticles())
        {
            CHECK(particle.m_Position.length() <= 2.001f);
            CHECK_NEAR(particle.m_Velocity.length(), 1.0f, 0.001f);
            if (settings.m_Shape.m_Shape == quark::EParticleShape::CONE)
            {
                CHECK(particle.m_Velocity.z >= std::cos(25.1f * DEG2RAD));
            }
            if (settings.m_Shape.m_Shape == quark::EParticleShape::HEMISPHERE)
            {
                CHECK(particle.m_Position.z >= 0.0f);
            }
        }
    }
}

TEST(Particles, GradientAndCurveInterpolate)
{
    const std::vector<quark::SParticleColorKey> vColors = { { 0.25f, { 0, 0, 0, 0 } },
                                                            { 0.75f, { 200, 100, 50, 255 } } };
    CHECK(quark::particles::EvaluateGradient(vColors, 0.0f).r == 0);
    CHECK(quark::particles::EvaluateGradient(vColors, 0.5f).r == 100);
    CHECK(quark::particles::EvaluateGradient(vColors, 1.0f).a == 255);
    quark::SParticleCurve curve{ { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.5f } } };
    CHECK_NEAR(curve.Evaluate(0.25f), 0.5f, 1e-5f);
    CHECK_NEAR(curve.Evaluate(0.75f), 0.75f, 1e-5f);
    curve.m_Multiplier = 3.0f;
    CHECK_NEAR(curve.Evaluate(0.25f), 1.5f, 1e-5f);
    CHECK_NEAR(quark::SParticleCurve{}.Evaluate(0.3f), 1.0f, 1e-5f);
}

TEST(Particles, SmoothCurvesPassThroughKeysWithoutOvershoot)
{
    const quark::SParticleCurve curve{ { { 0.0f, 0.0f }, { 0.3f, 0.2f }, { 0.6f, 1.0f }, { 1.0f, 0.0f } }, 1.0f, true };
    for (const quark::SParticleCurveKey& key : curve.m_vKeys)
    {
        CHECK_NEAR(curve.Evaluate(key.m_Time), key.m_Value, 1e-5f);
    }
    float previous = 0.0f;
    for (int i = 1; i <= 60; ++i)
    {
        const float value = curve.Evaluate(static_cast<float>(i) * 0.01f);
        CHECK(value >= previous - 1e-5f && value <= 1.0f + 1e-5f);
        previous = value;
    }
    const quark::SParticleCurve ease{ { { 0.0f, 0.0f }, { 1.0f, 1.0f } }, 1.0f, true };
    CHECK_NEAR(ease.Evaluate(0.5f), 0.5f, 1e-5f);
    CHECK(ease.Evaluate(0.1f) < 0.05f);
}

TEST(Particles, SpeedModifierScalesTheMovement)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_StartSpeed.SetConstant(2.0f);
    settings.m_Main.m_StartLifetime.SetConstant(4.0f);
    settings.m_Velocity.m_Enabled = true;
    settings.m_Velocity.m_SpeedModifier = { { { 0.0f, 1.0f }, { 0.5f, 0.0f }, { 1.0f, 0.0f } } };
    quark::CParticleEmitter emitter;
    emitter.Emit(settings, Mat4::identity(), 1);
    Advance(emitter, settings, 2.0f);
    CHECK_NEAR(emitter.GetParticles()[0].m_Position.z, 2.0f, 0.05f);
    Advance(emitter, settings, 1.0f);
    CHECK_NEAR(emitter.GetParticles()[0].m_Position.z, 2.0f, 0.05f);
    CHECK_NEAR(emitter.GetParticles()[0].m_Velocity.z, 2.0f, 1e-4f);

    settings.m_Velocity.m_Enabled = false;
    CHECK_NEAR(quark::particles::ResolveSpeedModifier(settings, 1.0f), 1.0f, 1e-6f);
}

TEST(Particles, RestartSeeksToTheSameStateForTheSameSeed)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_Main.m_AutoRandomSeed = true;
    settings.m_Main.m_Loop = true;
    settings.m_Main.m_StartSpeed = { 1.0f, 5.0f };
    settings.m_Emission.m_RateOverTime = 20.0f;
    quark::CParticleEmitter first;
    quark::CParticleEmitter second;
    first.Restart(settings, Mat4::identity(), GRAVITY, 3.0f, 42);
    second.Restart(settings, Mat4::identity(), GRAVITY, 9.0f, 42);
    second.Restart(settings, Mat4::identity(), GRAVITY, 3.0f, 42);
    CHECK_NEAR(first.GetParticles().size(), 60, 1.0);
    CHECK(first.GetParticles().size() == second.GetParticles().size());
    CHECK_NEAR(first.GetParticles()[10].m_Position.z, second.GetParticles()[10].m_Position.z, 1e-6f);
    first.Restart(settings, Mat4::identity(), GRAVITY, 3600.0f, 42);
    CHECK_NEAR(first.GetParticles().size(), 100, 2.0);
    first.Restart(settings, Mat4::identity(), GRAVITY, 0.0f, 42);
    CHECK(first.GetParticles().empty() && first.IsPlaying());

    settings.m_Main.m_Loop = false;
    first.Restart(settings, Mat4::identity(), GRAVITY, 3600.0f, 42);
    CHECK(!first.IsAlive());
}

TEST(Particles, QuadsFaceTheCameraAndSortBackToFront)
{
    quark::SParticleSettings settings = MakeSettings();
    std::vector<quark::SParticle> vParticles(3);
    vParticles[0].m_Position = { 0.0f, 0.0f, 5.0f };
    vParticles[1].m_Position = { 0.0f, 0.0f, -5.0f };
    vParticles[2].m_Position = { 0.0f, 0.0f, 20.0f };
    vParticles[0].m_Size = 2.0f;
    std::vector<ColoredVertex3D> vVertices;
    quark::particles::BuildQuads(settings, vParticles, Mat4::identity(), MakeCamera(), vVertices);
    CHECK(vVertices.size() == 12);
    CHECK_NEAR(vVertices.front().position.z, -5.0f, 1e-4f);
    CHECK_NEAR(vVertices.back().position.z, 5.0f, 1e-4f);
    CHECK_NEAR(vVertices[6].position.x, -1.0f, 1e-4f);
    CHECK_NEAR(vVertices[6].position.y, 1.0f, 1e-4f);
    CHECK_NEAR(vVertices[6].texCoord.y, 0.0f, 1e-4f);
}

TEST(Particles, TextureSheetPicksTheFrameByAge)
{
    quark::SParticleSettings settings = MakeSettings();
    settings.m_TextureSheet.m_Enabled = true;
    settings.m_TextureSheet.m_TilesX = 2;
    settings.m_TextureSheet.m_TilesY = 2;
    std::vector<quark::SParticle> vParticles(1);
    vParticles[0].m_Age = 0.8f;
    std::vector<ColoredVertex3D> vVertices;
    quark::particles::BuildQuads(settings, vParticles, Mat4::identity(), MakeCamera(), vVertices);
    CHECK_NEAR(vVertices[0].texCoord.x, 0.5f, 1e-5f);
    CHECK_NEAR(vVertices[0].texCoord.y, 0.5f, 1e-5f);
    CHECK_NEAR(vVertices[2].texCoord.x, 1.0f, 1e-5f);
}

TEST(Particles, LargeSizeMultiplierKeepsParticlesBehindTheCameraPlane)
{
    quark::SParticleSettings settings = MakeSettings();
    std::vector<quark::SParticle> vParticles(1);
    vParticles[0].m_Position = { 0.0f, 0.0f, 13.0f };
    std::vector<ColoredVertex3D> vVertices;
    quark::particles::BuildQuads(settings, vParticles, Mat4::identity(), MakeCamera(), vVertices);
    CHECK(vVertices.empty());
    settings.m_SizeOverLifetime.m_Enabled = true;
    settings.m_SizeOverLifetime.m_Curve = { { { 0.0f, 1.0f } }, 10.0f };
    quark::particles::BuildQuads(settings, vParticles, Mat4::identity(), MakeCamera(), vVertices);
    CHECK(vVertices.size() == 6);
    CHECK_NEAR(std::abs(vVertices[0].position.x), 5.0f, 1e-4f);
}

TEST(Particles, SettingsSurviveSerialization)
{
    CParticleSystemComponent source;
    quark::SParticleSettings& settings = source.m_Settings;
    settings.m_Main.m_StartSpeed = { 2.0f, 6.0f };
    settings.m_Main.m_StartColor = { { 1, 2, 3, 4 }, { 5, 6, 7, 8 }, true };
    settings.m_Main.m_SimulationSpace = quark::EParticleSimulationSpace::WORLD;
    settings.m_Emission.m_vBursts.push_back({ 0.5f, 12, 2, 0.2f, 0.75f });
    settings.m_Shape.m_Shape = quark::EParticleShape::BOX;
    settings.m_Shape.m_Scale = { 1.0f, 2.0f, 3.0f };
    settings.m_Velocity.m_Enabled = true;
    settings.m_ColorOverLifetime.m_vKeys = { { 0.0f, { 9, 8, 7, 6 } } };
    settings.m_SizeOverLifetime.m_Curve = { { { 0.0f, 0.2f }, { 0.6f, 0.9f }, { 1.0f, 0.1f } }, 2.5f, true };
    settings.m_Velocity.m_SpeedModifier = { { { 0.0f, 1.0f }, { 1.0f, 0.0f } }, 4.0f, true };
    settings.m_TextureSheet.m_TilesX = 4;
    settings.m_Renderer.m_Texture = "fx/smoke.png";
    settings.m_Renderer.m_BlendMode = quark::EParticleBlendMode::ADDITIVE;

    nlohmann::json json;
    source.Serialize(json);
    CParticleSystemComponent loaded;
    loaded.Deserialize(nlohmann::json::parse(json.dump()));
    nlohmann::json restored;
    loaded.Serialize(restored);
    CHECK(json == restored);
    CHECK(loaded.m_Settings.m_SizeOverLifetime.m_Curve.m_Smooth);
    CHECK_NEAR(loaded.m_Settings.m_Velocity.m_SpeedModifier.Evaluate(0.0f), 4.0f, 1e-5f);

    CParticleSystemComponent legacy;
    legacy.Deserialize(
        nlohmann::json::parse(R"({"velocity_over_lifetime":{"enabled":true},"size_over_lifetime":{"enabled":true,)"
                              R"("keys":[{"time":0,"value":1},{"time":1,"value":0}]}})"));
    CHECK(legacy.m_Settings.m_SizeOverLifetime.m_Enabled);
    CHECK_NEAR(legacy.m_Settings.m_SizeOverLifetime.m_Curve.Evaluate(0.25f), 0.75f, 1e-5f);
    CHECK_NEAR(legacy.m_Settings.m_Velocity.m_SpeedModifier.Evaluate(0.5f), 1.0f, 1e-5f);

    CParticleSystemComponent broken;
    broken.Deserialize(nlohmann::json::parse(
        R"({"main":{"duration":-4,"max_particles":999999999,"start_size":{"min":-1},"simulation_space":9},)"
        R"("size_over_lifetime":{"keys":[]},"emission":"oops","shape":{"position":[1,"x",2]}})"));
    CHECK_NEAR(broken.m_Settings.m_Main.m_Duration, quark::particles::MIN_DURATION, 1e-6f);
    CHECK(broken.m_Settings.m_Main.m_MaxParticles == quark::particles::MAX_PARTICLE_LIMIT);
    CHECK(broken.m_Settings.m_Main.m_SimulationSpace == quark::EParticleSimulationSpace::LOCAL);
    CHECK(broken.m_Settings.m_SizeOverLifetime.m_Curve.m_vKeys.size() == 1);
    CHECK_NEAR(broken.m_Settings.m_Shape.m_Position.x, 0.0f, 1e-6f);
}

TEST(Particles, CopiesDoNotShareTheEmitter)
{
    CScene scene;
    CParticleSystemComponent& particles = AddParticles(scene, "Fire");
    particles.EnsureEmitter().Emit(particles.m_Settings, Mat4::identity(), 5);
    const CEntity copy = scene.m_vEntities[0];
    const CParticleSystemComponent* pCopy = copy.Get<CParticleSystemComponent>();
    CHECK(pCopy && !pCopy->GetEmitter());
    CHECK(particles.GetEmitter()->GetParticles().size() == 5);
}

TEST(Particles, DisabledSystemsResetAndPlayAgain)
{
    CScene scene;
    CParticleSystemComponent& particles = AddParticles(scene, "Fire");
    quark::CParticleSystem& system = quark::CParticleSystem::Get();
    system.Update(scene, GRAVITY, 0.5f);
    CHECK(particles.GetEmitter() && !particles.GetEmitter()->GetParticles().empty());
    particles.m_Enabled = false;
    system.Update(scene, GRAVITY, 0.5f);
    CHECK(!particles.GetEmitter());
    particles.m_Enabled = true;
    particles.m_Settings.m_Main.m_PlayOnAwake = false;
    system.Update(scene, GRAVITY, 0.5f);
    CHECK(particles.GetEmitter() && !particles.GetEmitter()->IsAlive());
}

TEST(Particles, SdkControlsTheSystem)
{
    CScene scene;
    AddParticles(scene, "Parent").m_Settings.m_Main.m_PlayOnAwake = false;
    AddParticles(scene, "Child", 0).m_Settings.m_Main.m_PlayOnAwake = false;
    AddParticles(scene, "Other").m_Settings.m_Main.m_PlayOnAwake = false;
    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pParent = Scene::FindEntityByName("Parent");
    CScriptEntity* pChild = Scene::FindEntityByName("Child");
    CScriptEntity* pOther = Scene::FindEntityByName("Other");

    CHECK(!ParticleSystem::IsPlaying(pParent));
    ParticleSystem::Play(pParent);
    CHECK(ParticleSystem::IsPlaying(pParent) && ParticleSystem::IsEmitting(pChild));
    CHECK(!ParticleSystem::IsPlaying(pOther));
    ParticleSystem::Pause(pParent, false);
    CHECK(ParticleSystem::IsPaused(pParent) && !ParticleSystem::IsPaused(pChild));
    ParticleSystem::Stop(pParent, true, true);
    CHECK(!ParticleSystem::IsAlive(pParent) && !ParticleSystem::IsAlive(pChild));

    ParticleSystem::Emit(pOther, 7);
    CHECK(ParticleSystem::GetParticleCount(pOther) == 7);
    ParticleSystem::Clear(pOther);
    CHECK(ParticleSystem::GetParticleCount(pOther) == 0);

    ParticleSystem::SetStartSpeed(pOther, 3.0f);
    CHECK_NEAR(ParticleSystem::GetStartSpeed(pOther), 3.0f, 1e-6f);
    ParticleSystem::SetDuration(pOther, -1.0f);
    CHECK_NEAR(ParticleSystem::GetDuration(pOther), quark::particles::MIN_DURATION, 1e-6f);
    ParticleSystem::SetMaxParticles(pOther, 50);
    CHECK(ParticleSystem::GetMaxParticles(pOther) == 50);
    ParticleSystem::SetLoop(pOther, false);
    CHECK(!ParticleSystem::IsLooping(pOther));
    ParticleSystem::SetStartColor(pOther, { 10, 20, 30, 40 });
    CHECK(ParticleSystem::GetStartColor(pOther).b == 30);
    const quark::SParticleSettings& settings = scene.m_vEntities[2].Get<CParticleSystemComponent>()->m_Settings;
    ParticleSystem::SetSizeOverLifetime(pOther, { { 0.0f, 0.0f }, { 0.5f, 4.0f }, { 1.0f, 0.0f } }, true);
    CHECK(settings.m_SizeOverLifetime.m_Enabled && settings.m_SizeOverLifetime.m_Curve.m_Smooth);
    CHECK_NEAR(settings.m_SizeOverLifetime.m_Curve.Evaluate(0.5f), 4.0f, 1e-5f);
    ParticleSystem::SetSizeOverLifetime(pOther, {});
    CHECK(!settings.m_SizeOverLifetime.m_Enabled);
    ParticleSystem::SetSpeedOverLifetime(pOther, { { 0.0f, 2.0f }, { 1.0f, 0.0f } });
    CHECK_NEAR(quark::particles::ResolveSpeedModifier(settings, 0.25f), 1.5f, 1e-5f);
    ParticleSystem::SetSpeedOverLifetime(pOther, {});
    CHECK_NEAR(quark::particles::ResolveSpeedModifier(settings, 0.25f), 1.0f, 1e-5f);
    ParticleSystem::SetColorOverLifetime(pOther, { { 0.0f, { 200, 0, 0, 255 } }, { 1.0f, { 0, 0, 0, 255 } } });
    CHECK(settings.m_ColorOverLifetime.m_Enabled);
    CHECK(quark::particles::EvaluateGradient(settings.m_ColorOverLifetime.m_vKeys, 0.5f).r == 100);
    ParticleSystem::SetColorOverLifetime(nullptr, {});
    CHECK(ParticleSystem::GetMaxParticles(nullptr) == 1000);
    CHECK(!ParticleSystem::IsAlive(nullptr));
    engine.StopPlay(scene);
    CHECK(!scene.m_vEntities[2].Get<CParticleSystemComponent>()->GetEmitter());
}
