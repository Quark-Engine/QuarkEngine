#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "component.h"
#include "engine/audio_system.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"

#include <memory>
#include <string>

namespace
{
    CEntity& AddAudioEntity(CScene& scene, const std::string& name)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        scene.m_vEntities.push_back(std::move(entity));
        return scene.m_vEntities.back();
    }

    template <typename TComponent> TComponent& AddAudioComponent(CEntity& entity)
    {
        auto pComponent = std::make_shared<TComponent>();
        entity.GetComponents()->AddComponent(pComponent);
        return *pComponent;
    }
} // anonymous

TEST(Audio, LogarithmicRolloffFollowsInverseDistance)
{
    using quark::audio::ComputeRolloff;
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LOGARITHMIC, 0.5f, 1.0f, 500.0f), 1.0f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LOGARITHMIC, 1.0f, 1.0f, 500.0f), 1.0f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LOGARITHMIC, 4.0f, 1.0f, 500.0f), 0.25f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LOGARITHMIC, 1000.0f, 2.0f, 10.0f), 0.2f, 1e-6f);
}

TEST(Audio, LinearRolloffReachesSilenceAtMaxDistance)
{
    using quark::audio::ComputeRolloff;
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LINEAR, 1.0f, 1.0f, 11.0f), 1.0f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LINEAR, 6.0f, 1.0f, 11.0f), 0.5f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LINEAR, 11.0f, 1.0f, 11.0f), 0.0f, 1e-6f);
    CHECK_NEAR(ComputeRolloff(EAudioRolloffMode::LINEAR, 50.0f, 1.0f, 11.0f), 0.0f, 1e-6f);
}

TEST(Audio, MixBlendsBetween2DAnd3D)
{
    quark::SAudioListenerState listener;
    listener.m_Position = { 0.0f, 0.0f, 0.0f };
    listener.m_Right = { 1.0f, 0.0f, 0.0f };
    listener.m_Valid = true;
    const Vec3 rightSource = { 4.0f, 0.0f, 0.0f };

    quark::SAudioMixSettings settings;
    settings.m_Volume = 0.8f;
    settings.m_StereoPan = -0.5f;
    settings.m_RolloffMode = EAudioRolloffMode::LOGARITHMIC;

    settings.m_SpatialBlend = 0.0f;
    quark::SAudioMix mix = quark::audio::ComputeMix(settings, listener, rightSource);
    CHECK_NEAR(mix.m_Gain, 0.8f, 1e-6f);
    CHECK_NEAR(mix.m_Pan, -0.5f, 1e-6f);

    settings.m_SpatialBlend = 1.0f;
    mix = quark::audio::ComputeMix(settings, listener, rightSource);
    CHECK_NEAR(mix.m_Gain, 0.2f, 1e-6f);
    CHECK_NEAR(mix.m_Pan, 1.0f, 1e-6f);

    settings.m_SpatialBlend = 0.5f;
    mix = quark::audio::ComputeMix(settings, listener, rightSource);
    CHECK_NEAR(mix.m_Gain, 0.8f * 0.625f, 1e-6f);
    CHECK_NEAR(mix.m_Pan, 0.25f, 1e-6f);

    settings.m_Mute = true;
    CHECK_NEAR(quark::audio::ComputeMix(settings, listener, rightSource).m_Gain, 0.0f, 1e-6f);
}

TEST(Audio, MixWithoutListenerStays2D)
{
    quark::SAudioMixSettings settings;
    settings.m_SpatialBlend = 1.0f;
    const quark::SAudioMix mix = quark::audio::ComputeMix(settings, {}, Vec3{ 100.0f, 0.0f, 0.0f });
    CHECK_NEAR(mix.m_Gain, 1.0f, 1e-6f);
    CHECK_NEAR(mix.m_Pan, 0.0f, 1e-6f);
}

TEST(Audio, SupportedClipExtensionsIgnoreCase)
{
    CHECK(quark::audio::IsSupportedClipExtension(".wav"));
    CHECK(quark::audio::IsSupportedClipExtension(".WAV"));
    CHECK(!quark::audio::IsSupportedClipExtension(".png"));
    CHECK(!quark::audio::IsSupportedClipExtension(""));
}

TEST(Audio, SourceSerializationRoundTripsAndClamps)
{
    CAudioSourceComponent source;
    source.m_Clip = "sound/step.wav";
    source.m_Volume = 0.4f;
    source.m_Pitch = 1.5f;
    source.m_StereoPan = -0.25f;
    source.m_SpatialBlend = 0.75f;
    source.m_MinDistance = 2.0f;
    source.m_MaxDistance = 40.0f;
    source.m_RolloffMode = EAudioRolloffMode::LINEAR;
    source.m_Loop = true;
    source.m_Mute = true;
    source.m_PlayOnAwake = false;
    nlohmann::json json;
    source.Serialize(json);

    CAudioSourceComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_Clip == "sound/step.wav");
    CHECK_NEAR(loaded.m_Volume, 0.4f, 1e-6f);
    CHECK_NEAR(loaded.m_Pitch, 1.5f, 1e-6f);
    CHECK_NEAR(loaded.m_StereoPan, -0.25f, 1e-6f);
    CHECK_NEAR(loaded.m_SpatialBlend, 0.75f, 1e-6f);
    CHECK_NEAR(loaded.m_MinDistance, 2.0f, 1e-6f);
    CHECK_NEAR(loaded.m_MaxDistance, 40.0f, 1e-6f);
    CHECK(loaded.m_RolloffMode == EAudioRolloffMode::LINEAR);
    CHECK(loaded.m_Loop && loaded.m_Mute && !loaded.m_PlayOnAwake);

    nlohmann::json invalid = { { "pitch", -2.0f },
                               { "stereo_pan", 5.0f },
                               { "min_distance", 30.0f },
                               { "max_distance", 10.0f },
                               { "rolloff_mode", 7 } };
    CAudioSourceComponent clamped;
    clamped.Deserialize(invalid);
    CHECK_NEAR(clamped.m_Pitch, CAudioSourceComponent::MIN_PITCH, 1e-6f);
    CHECK_NEAR(clamped.m_StereoPan, 1.0f, 1e-6f);
    CHECK_NEAR(clamped.m_MaxDistance, 30.0f, 1e-6f);
    CHECK(clamped.m_RolloffMode == EAudioRolloffMode::LOGARITHMIC);
}

TEST(Audio, CopiedSourceDoesNotShareVoice)
{
    CAudioSourceComponent source;
    source.m_VoiceId = 0;
    source.m_Volume = 0.3f;
    const CAudioSourceComponent copy(source);
    CHECK(copy.m_VoiceId == 0);
    CHECK_NEAR(copy.m_Volume, 0.3f, 1e-6f);
}

TEST(Audio, ListenerPrefersAudioListenerOverCamera)
{
    CScene scene;
    CEntity& camera = AddAudioEntity(scene, "Camera");
    AddAudioComponent<CCameraComponent>(camera);
    camera.GetTransformComponent()->m_Position = { 5.0f, 0.0f, 0.0f };

    quark::CAudioSystem& audio = quark::CAudioSystem::Get();
    audio.Update(scene, 0.016f);
    CHECK(audio.GetListener().m_Valid);
    CHECK_NEAR(audio.GetListener().m_Position.x, 5.0f, 1e-5f);

    CEntity& player = AddAudioEntity(scene, "Player");
    CAudioListenerComponent& listener = AddAudioComponent<CAudioListenerComponent>(player);
    player.GetTransformComponent()->m_Position = { -3.0f, 1.0f, 0.0f };
    audio.Update(scene, 0.016f);
    CHECK_NEAR(audio.GetListener().m_Position.x, -3.0f, 1e-5f);
    CHECK_NEAR(audio.GetListener().m_Position.y, 1.0f, 1e-5f);

    listener.m_Enabled = false;
    audio.Update(scene, 0.016f);
    CHECK_NEAR(audio.GetListener().m_Position.x, 5.0f, 1e-5f);
    audio.StopAll(scene);
    CHECK(!audio.GetListener().m_Valid);
}

TEST(Audio, SdkPropertiesChangeTheSource)
{
    CScene scene;
    CEntity& speaker = AddAudioEntity(scene, "Speaker");
    CAudioSourceComponent& source = AddAudioComponent<CAudioSourceComponent>(speaker);
    source.m_PlayOnAwake = false;
    source.m_Clip = "sound/a.wav";

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pSpeaker = Scene::FindEntityByName("Speaker");
    const CAudioSourceComponent* pSource = engine.GetActiveScene()->m_vEntities[0].Get<CAudioSourceComponent>();

    CHECK(AudioSource::GetClip(pSpeaker) == "sound/a.wav");
    AudioSource::SetClip(pSpeaker, "sound/b.wav");
    CHECK(AudioSource::GetClip(pSpeaker) == "sound/b.wav");
    AudioSource::SetVolume(pSpeaker, 2.0f);
    CHECK_NEAR(AudioSource::GetVolume(pSpeaker), 1.0f, 1e-6f);
    AudioSource::SetPitch(pSpeaker, -1.0f);
    CHECK_NEAR(AudioSource::GetPitch(pSpeaker), CAudioSourceComponent::MIN_PITCH, 1e-6f);
    AudioSource::SetPanStereo(pSpeaker, 0.5f);
    CHECK_NEAR(pSource->m_StereoPan, 0.5f, 1e-6f);
    AudioSource::SetSpatialBlend(pSpeaker, 1.0f);
    CHECK_NEAR(AudioSource::GetSpatialBlend(pSpeaker), 1.0f, 1e-6f);
    AudioSource::SetMaxDistance(pSpeaker, 20.0f);
    AudioSource::SetMinDistance(pSpeaker, 30.0f);
    CHECK_NEAR(AudioSource::GetMinDistance(pSpeaker), 30.0f, 1e-6f);
    CHECK_NEAR(AudioSource::GetMaxDistance(pSpeaker), 30.0f, 1e-6f);
    AudioSource::SetRolloffMode(pSpeaker, quark::script::EAudioRolloffMode::LINEAR);
    CHECK(AudioSource::GetRolloffMode(pSpeaker) == quark::script::EAudioRolloffMode::LINEAR);
    AudioSource::SetLoop(pSpeaker, true);
    AudioSource::SetMuted(pSpeaker, true);
    AudioSource::SetPlayOnAwake(pSpeaker, true);
    CHECK(AudioSource::IsLooping(pSpeaker) && AudioSource::IsMuted(pSpeaker) && AudioSource::IsPlayOnAwake(pSpeaker));
    CHECK(!AudioSource::IsPlaying(pSpeaker));
    CHECK(!AudioSource::IsPaused(pSpeaker));
    CHECK(AudioSource::GetTime(pSpeaker) == 0.0f);

    AudioListener::SetVolume(0.5f);
    CHECK_NEAR(AudioListener::GetVolume(), 0.5f, 1e-6f);
    AudioListener::SetPaused(true);
    CHECK(AudioListener::IsPaused());
    engine.StopPlay(scene);
    CHECK(!AudioListener::IsPaused());
    CHECK_NEAR(AudioListener::GetVolume(), 1.0f, 1e-6f);
    CHECK(AudioSource::GetClip(nullptr).empty());
}

TEST(Audio, editor_mute_keeps_listener_volume)
{
    quark::CAudioSystem& audio = quark::CAudioSystem::Get();
    const float previousVolume = audio.GetListenerVolume();
    audio.SetListenerVolume(0.4f);
    audio.SetEditorMuted(true);
    CHECK(audio.IsEditorMuted());
    CHECK_NEAR(audio.GetListenerVolume(), 0.4f, 0.0001);
    audio.SetListenerVolume(0.7f);
    audio.SetEditorMuted(false);
    CHECK(!audio.IsEditorMuted());
    CHECK_NEAR(audio.GetListenerVolume(), 0.7f, 0.0001);
    audio.SetListenerVolume(previousVolume);
}
