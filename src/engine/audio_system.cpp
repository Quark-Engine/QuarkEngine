#include "engine/audio_system.h"

#include "component.h"
#include "engine/asset_paths.h"
#include "engine/loading_progress.h"
#include "engine/scene_camera.h"
#include "engine/transform.h"
#include "scene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>

namespace quark
{
    namespace
    {
        constexpr std::size_t MAX_ONE_SHOTS = 64;
        constexpr float MIN_AUDIBLE_DISTANCE = 0.0001f;

        bool HasSound(const Sound& sound)
        {
            return sound.stream.buffer != nullptr;
        }

        void ReleaseSoundAlias(Sound& sound)
        {
            if (HasSound(sound))
            {
                StopSound(sound);
                UnloadSoundAlias(sound);
            }
            sound = {};
        }

        bool IsFinished(const Sound& sound)
        {
            return !HasSound(sound) || (!IsSoundPlaying(sound) && !IsSoundPaused(sound));
        }

        float ClampPitch(float pitch)
        {
            return std::clamp(pitch, CAudioSourceComponent::MIN_PITCH, CAudioSourceComponent::MAX_PITCH);
        }

        bool NeedsMono(const SAudioMixSettings& settings)
        {
            return settings.m_SpatialBlend > 0.0f || std::fabs(settings.m_StereoPan) > 0.001f;
        }

        Vec3 WorldPosition(const CScene& scene, int entityIndex)
        {
            const Mat4 world = ComposeWorld(scene, entityIndex);
            return { world.m[12], world.m[13], world.m[14] };
        }

        Sound LoadMonoSound(const Wave& wave)
        {
            float* pSamples = LoadWaveSamples(wave);
            if (!pSamples)
            {
                return {};
            }
            auto* pMono =
                static_cast<std::int16_t*>(MemAlloc(static_cast<size_t>(wave.frameCount) * sizeof(std::int16_t)));
            if (!pMono)
            {
                MemFree(pSamples);
                return {};
            }
            for (unsigned int frame = 0; frame < wave.frameCount; ++frame)
            {
                float sum = 0.0f;
                for (unsigned int channel = 0; channel < wave.channels; ++channel)
                {
                    sum += pSamples[static_cast<size_t>(frame) * wave.channels + channel];
                }
                const float average = std::clamp(sum / static_cast<float>(wave.channels), -1.0f, 1.0f);
                pMono[frame] = static_cast<std::int16_t>(average * 32767.0f);
            }
            MemFree(pSamples);
            Wave mono;
            mono.frameCount = wave.frameCount;
            mono.sampleRate = wave.sampleRate;
            mono.sampleSize = 16;
            mono.channels = 1;
            mono.data = pMono;
            const Sound sound = LoadSoundFromWave(mono);
            UnloadWave(mono);
            return sound;
        }
    } // anonymous

    namespace audio
    {
        float ComputeRolloff(EAudioRolloffMode mode, float distance, float minDistance, float maxDistance)
        {
            const float minClamped = std::max(minDistance, 0.01f);
            const float maxClamped = std::max(maxDistance, minClamped);
            if (distance <= minClamped)
            {
                return 1.0f;
            }
            if (mode == EAudioRolloffMode::LINEAR)
            {
                if (maxClamped <= minClamped)
                {
                    return 0.0f;
                }
                return std::clamp(1.0f - (distance - minClamped) / (maxClamped - minClamped), 0.0f, 1.0f);
            }
            return minClamped / std::min(distance, maxClamped);
        }

        SAudioMix ComputeMix(const SAudioMixSettings& settings, const SAudioListenerState& listener,
                             const Vec3& sourcePosition)
        {
            const float spatial = std::clamp(settings.m_SpatialBlend, 0.0f, 1.0f);
            float attenuation = 1.0f;
            float spatialPan = 0.0f;
            if (spatial > 0.0f && listener.m_Valid)
            {
                const Vec3 offset = sourcePosition - listener.m_Position;
                const float distance = offset.length();
                attenuation =
                    ComputeRolloff(settings.m_RolloffMode, distance, settings.m_MinDistance, settings.m_MaxDistance);
                if (distance > MIN_AUDIBLE_DISTANCE)
                {
                    spatialPan = std::clamp((offset * (1.0f / distance)).dot(listener.m_Right), -1.0f, 1.0f);
                }
            }
            SAudioMix mix;
            const float volume = settings.m_Mute ? 0.0f : std::clamp(settings.m_Volume, 0.0f, 1.0f);
            mix.m_Gain = volume * (1.0f + (attenuation - 1.0f) * spatial);
            const float stereoPan = std::clamp(settings.m_StereoPan, -1.0f, 1.0f);
            mix.m_Pan = std::clamp(stereoPan + (spatialPan - stereoPan) * spatial, -1.0f, 1.0f);
            return mix;
        }

        SAudioMixSettings MakeMixSettings(const CAudioSourceComponent& source)
        {
            SAudioMixSettings settings;
            settings.m_Volume = source.m_Volume;
            settings.m_StereoPan = source.m_StereoPan;
            settings.m_SpatialBlend = source.m_SpatialBlend;
            settings.m_MinDistance = source.m_MinDistance;
            settings.m_MaxDistance = source.m_MaxDistance;
            settings.m_RolloffMode = source.m_RolloffMode;
            settings.m_Mute = source.m_Mute;
            return settings;
        }

        bool IsSupportedClipExtension(const std::string& extension)
        {
            std::string lower = extension;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            return lower == ".wav";
        }
    } // audio

    CAudioSystem& CAudioSystem::Get()
    {
        static CAudioSystem s_Instance;
        return s_Instance;
    }

    bool CAudioSystem::EnsureDevice()
    {
        if (m_DeviceReady || m_DeviceFailed)
        {
            return m_DeviceReady;
        }
        InitAudioDevice();
        m_DeviceReady = IsAudioDeviceReady();
        if (!m_DeviceReady)
        {
            m_DeviceFailed = true;
            TraceLog(LogLevel::Error, "Audio", "[Audio] Could not open the audio device.");
            return false;
        }
        ApplyMasterVolume();
        return true;
    }

    CAudioSystem::SAudioClip* CAudioSystem::FindClip(const std::string& clip)
    {
        if (clip.empty() || !EnsureDevice())
        {
            return nullptr;
        }
        const std::string path = CAssetPaths::Get().Resolve(clip);
        const auto it = m_Clips.find(path);
        if (it != m_Clips.end())
        {
            return &it->second;
        }
        if (!audio::IsSupportedClipExtension(std::filesystem::path(path).extension().string()))
        {
            TraceLog(LogLevel::Error, "Audio", TextFormat("[Audio] Unsupported clip format: %s", clip.c_str()));
            return nullptr;
        }
        CLoadingProgress::Get().Report(path);
        Wave wave = LoadWave(path.c_str());
        if (wave.frameCount == 0 || wave.sampleRate == 0)
        {
            UnloadWave(wave);
            TraceLog(LogLevel::Error, "Audio", TextFormat("[Audio] Could not load clip %s", path.c_str()));
            return nullptr;
        }
        SAudioClip loaded;
        loaded.m_Stereo = LoadSoundFromWave(wave);
        loaded.m_Channels = wave.channels;
        loaded.m_Length = static_cast<float>(wave.frameCount) / static_cast<float>(wave.sampleRate);
        if (wave.channels > 1)
        {
            loaded.m_Mono = LoadMonoSound(wave);
        }
        UnloadWave(wave);
        if (!HasSound(loaded.m_Stereo))
        {
            if (HasSound(loaded.m_Mono))
            {
                UnloadSound(loaded.m_Mono);
            }
            TraceLog(LogLevel::Error, "Audio", TextFormat("[Audio] Could not create a sound for %s", path.c_str()));
            return nullptr;
        }
        loaded.m_Loaded = true;
        return &m_Clips.emplace(path, loaded).first->second;
    }

    Sound CAudioSystem::CreateVoiceSound(const std::string& clip, bool mono)
    {
        SAudioClip* pClip = FindClip(clip);
        if (!pClip)
        {
            return {};
        }
        const Sound& source = mono && HasSound(pClip->m_Mono) ? pClip->m_Mono : pClip->m_Stereo;
        return LoadSoundAlias(source);
    }

    CAudioSystem::SAudioVoice& CAudioSystem::EnsureVoice(CAudioSourceComponent& source, const Vec3& position)
    {
        const auto it = source.m_VoiceId != 0 ? m_Voices.find(source.m_VoiceId) : m_Voices.end();
        if (it != m_Voices.end())
        {
            return it->second;
        }
        source.m_VoiceId = m_NextVoiceId++;
        SAudioVoice& voice = m_Voices[source.m_VoiceId];
        voice.m_Position = position;
        voice.m_WasEnabled = source.m_Enabled;
        if (source.m_Enabled && source.m_PlayOnAwake)
        {
            StartVoice(source, voice);
        }
        return voice;
    }

    const CAudioSystem::SAudioVoice* CAudioSystem::FindVoice(const CAudioSourceComponent& source) const
    {
        if (source.m_VoiceId == 0)
        {
            return nullptr;
        }
        const auto it = m_Voices.find(source.m_VoiceId);
        return it != m_Voices.end() ? &it->second : nullptr;
    }

    void CAudioSystem::StartVoice(CAudioSourceComponent& source, SAudioVoice& voice)
    {
        const bool mono = NeedsMono(audio::MakeMixSettings(source));
        if (HasSound(voice.m_Sound) && (voice.m_Clip != source.m_Clip || voice.m_Mono != mono))
        {
            ReleaseSoundAlias(voice.m_Sound);
        }
        voice.m_Delay = 0.0f;
        if (!HasSound(voice.m_Sound))
        {
            voice.m_Sound = CreateVoiceSound(source.m_Clip, mono);
            voice.m_Clip = source.m_Clip;
            voice.m_Mono = mono;
        }
        if (!HasSound(voice.m_Sound))
        {
            voice.m_State = EAudioVoiceState::STOPPED;
            return;
        }
        ApplyVoiceMix(source, voice);
        StopSound(voice.m_Sound);
        PlaySound(voice.m_Sound);
        voice.m_State = EAudioVoiceState::PLAYING;
        if (IsSystemPaused())
        {
            PauseSound(voice.m_Sound);
        }
    }

    void CAudioSystem::StopVoice(SAudioVoice& voice)
    {
        if (HasSound(voice.m_Sound))
        {
            StopSound(voice.m_Sound);
        }
        voice.m_State = EAudioVoiceState::STOPPED;
        voice.m_Delay = 0.0f;
    }

    void CAudioSystem::ApplyVoiceMix(const CAudioSourceComponent& source, SAudioVoice& voice) const
    {
        if (!HasSound(voice.m_Sound))
        {
            return;
        }
        const SAudioMix mix = audio::ComputeMix(audio::MakeMixSettings(source), m_Listener, voice.m_Position);
        SetSoundVolume(voice.m_Sound, mix.m_Gain);
        SetSoundPitch(voice.m_Sound, ClampPitch(source.m_Pitch));
        SetSoundLooping(voice.m_Sound, source.m_Loop);
        if (voice.m_Mono)
        {
            SetSoundPan(voice.m_Sound, mix.m_Pan);
        }
    }

    void CAudioSystem::ApplyOneShotMix(SOneShotVoice& oneShot) const
    {
        const SAudioMix mix = audio::ComputeMix(oneShot.m_Settings, m_Listener, oneShot.m_Position);
        SetSoundVolume(oneShot.m_Sound, mix.m_Gain * std::max(oneShot.m_VolumeScale, 0.0f));
        SetSoundPitch(oneShot.m_Sound, ClampPitch(oneShot.m_Pitch));
        SetSoundPan(oneShot.m_Sound, mix.m_Pan);
    }

    void CAudioSystem::ReleaseOneShots(std::uint64_t ownerId)
    {
        for (auto it = m_vOneShots.begin(); it != m_vOneShots.end();)
        {
            if (it->m_OwnerId == ownerId)
            {
                ReleaseSoundAlias(it->m_Sound);
                it = m_vOneShots.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void CAudioSystem::UpdateListener(const CScene& scene)
    {
        int listenerIndex = -1;
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const CAudioListenerComponent* pListener = entity.Get<CAudioListenerComponent>();
            if (pListener && pListener->m_Enabled)
            {
                listenerIndex = i;
                break;
            }
        }
        const int index = listenerIndex >= 0 ? listenerIndex : CSceneCamera::FindMain(scene);
        if (index < 0)
        {
            m_Listener = {};
            return;
        }
        const Mat4 world = ComposeWorld(scene, index);
        m_Listener.m_Position = { world.m[12], world.m[13], world.m[14] };
        const Vec3 right = { world.m[0], world.m[1], world.m[2] };
        m_Listener.m_Right = right.length() > MIN_AUDIBLE_DISTANCE ? right.normalized() : Vec3{ 1.0f, 0.0f, 0.0f };
        m_Listener.m_Valid = true;
    }

    void CAudioSystem::ApplySystemPause()
    {
        const bool paused = IsSystemPaused();
        if (paused == m_AppliedPause)
        {
            return;
        }
        m_AppliedPause = paused;
        for (auto& [voiceId, voice] : m_Voices)
        {
            if (voice.m_State != EAudioVoiceState::PLAYING || !HasSound(voice.m_Sound))
            {
                continue;
            }
            if (paused)
            {
                PauseSound(voice.m_Sound);
            }
            else if (IsSoundPaused(voice.m_Sound))
            {
                ResumeSound(voice.m_Sound);
            }
        }
        for (SOneShotVoice& oneShot : m_vOneShots)
        {
            if (paused)
            {
                PauseSound(oneShot.m_Sound);
            }
            else if (IsSoundPaused(oneShot.m_Sound))
            {
                ResumeSound(oneShot.m_Sound);
            }
        }
    }

    void CAudioSystem::Update(CScene& scene, float unscaledDeltaTime)
    {
        UpdateListener(scene);
        ApplySystemPause();
        const bool paused = IsSystemPaused();
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            CAudioSourceComponent* pSource = scene.m_vEntities[static_cast<size_t>(i)].Get<CAudioSourceComponent>();
            if (!pSource)
            {
                continue;
            }
            if (!pSource->m_Enabled)
            {
                if (const auto it = m_Voices.find(pSource->m_VoiceId); it != m_Voices.end())
                {
                    if (it->second.m_WasEnabled)
                    {
                        StopVoice(it->second);
                        ReleaseOneShots(pSource->m_VoiceId);
                    }
                    it->second.m_WasEnabled = false;
                }
                continue;
            }
            const Vec3 position = WorldPosition(scene, i);
            SAudioVoice& voice = EnsureVoice(*pSource, position);
            voice.m_Position = position;
            if (!voice.m_WasEnabled)
            {
                voice.m_WasEnabled = true;
                if (pSource->m_PlayOnAwake)
                {
                    StartVoice(*pSource, voice);
                }
            }
            if (voice.m_State == EAudioVoiceState::DELAYED && !paused)
            {
                voice.m_Delay -= unscaledDeltaTime;
                if (voice.m_Delay <= 0.0f)
                {
                    StartVoice(*pSource, voice);
                }
            }
            if (voice.m_State != EAudioVoiceState::PLAYING)
            {
                continue;
            }
            ApplyVoiceMix(*pSource, voice);
            if (!paused && !pSource->m_Loop && IsFinished(voice.m_Sound))
            {
                voice.m_State = EAudioVoiceState::STOPPED;
            }
        }

        for (auto it = m_vOneShots.begin(); it != m_vOneShots.end();)
        {
            if (it->m_OwnerId != 0)
            {
                if (const auto owner = m_Voices.find(it->m_OwnerId); owner != m_Voices.end())
                {
                    it->m_Position = owner->second.m_Position;
                }
            }
            if (!paused && IsFinished(it->m_Sound))
            {
                ReleaseSoundAlias(it->m_Sound);
                it = m_vOneShots.erase(it);
                continue;
            }
            ApplyOneShotMix(*it);
            ++it;
        }
    }

    void CAudioSystem::ReleaseAll()
    {
        for (auto& [voiceId, voice] : m_Voices)
        {
            ReleaseSoundAlias(voice.m_Sound);
        }
        m_Voices.clear();
        for (SOneShotVoice& oneShot : m_vOneShots)
        {
            ReleaseSoundAlias(oneShot.m_Sound);
        }
        m_vOneShots.clear();
        StopPreview();
        for (auto& [path, clip] : m_Clips)
        {
            UnloadSound(clip.m_Stereo);
            if (HasSound(clip.m_Mono))
            {
                UnloadSound(clip.m_Mono);
            }
        }
        m_Clips.clear();
    }

    void CAudioSystem::StopAll(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            if (CAudioSourceComponent* pSource = entity.Get<CAudioSourceComponent>())
            {
                pSource->ReleaseVoice();
            }
        }
        ReleaseAll();
        m_Listener = {};
        m_ListenerPaused = false;
        SetListenerVolume(1.0f);
        ApplySystemPause();
    }

    void CAudioSystem::Shutdown()
    {
        ReleaseAll();
        if (m_DeviceReady)
        {
            CloseAudioDevice();
        }
        m_DeviceReady = false;
        m_DeviceFailed = false;
        m_AppliedPause = false;
    }

    void CAudioSystem::Play(CAudioSourceComponent& source, const Vec3& position)
    {
        SAudioVoice& voice = EnsureVoice(source, position);
        voice.m_Position = position;
        StartVoice(source, voice);
    }

    void CAudioSystem::PlayDelayed(CAudioSourceComponent& source, float delay)
    {
        SAudioVoice& voice = EnsureVoice(source, {});
        StopVoice(voice);
        voice.m_Delay = std::max(delay, 0.0f);
        voice.m_State = EAudioVoiceState::DELAYED;
    }

    void CAudioSystem::PlayOneShot(CAudioSourceComponent& source, const std::string& clip, float volumeScale,
                                   const Vec3& position)
    {
        SAudioVoice& voice = EnsureVoice(source, position);
        voice.m_Position = position;
        SOneShotVoice oneShot;
        oneShot.m_Settings = audio::MakeMixSettings(source);
        oneShot.m_Sound = CreateVoiceSound(clip.empty() ? source.m_Clip : clip, true);
        if (!HasSound(oneShot.m_Sound))
        {
            return;
        }
        oneShot.m_OwnerId = source.m_VoiceId;
        oneShot.m_Position = position;
        oneShot.m_VolumeScale = volumeScale;
        oneShot.m_Pitch = source.m_Pitch;
        if (m_vOneShots.size() >= MAX_ONE_SHOTS)
        {
            ReleaseSoundAlias(m_vOneShots.front().m_Sound);
            m_vOneShots.erase(m_vOneShots.begin());
        }
        ApplyOneShotMix(oneShot);
        PlaySound(oneShot.m_Sound);
        if (IsSystemPaused())
        {
            PauseSound(oneShot.m_Sound);
        }
        m_vOneShots.push_back(oneShot);
    }

    void CAudioSystem::PlayClipAtPoint(const std::string& clip, const Vec3& position, float volume)
    {
        SOneShotVoice oneShot;
        oneShot.m_Sound = CreateVoiceSound(clip, true);
        if (!HasSound(oneShot.m_Sound))
        {
            return;
        }
        oneShot.m_Settings.m_SpatialBlend = 1.0f;
        oneShot.m_Position = position;
        oneShot.m_VolumeScale = volume;
        if (m_vOneShots.size() >= MAX_ONE_SHOTS)
        {
            ReleaseSoundAlias(m_vOneShots.front().m_Sound);
            m_vOneShots.erase(m_vOneShots.begin());
        }
        ApplyOneShotMix(oneShot);
        PlaySound(oneShot.m_Sound);
        if (IsSystemPaused())
        {
            PauseSound(oneShot.m_Sound);
        }
        m_vOneShots.push_back(oneShot);
    }

    void CAudioSystem::Stop(CAudioSourceComponent& source)
    {
        SAudioVoice& voice = EnsureVoice(source, {});
        StopVoice(voice);
        ReleaseOneShots(source.m_VoiceId);
    }

    void CAudioSystem::Pause(CAudioSourceComponent& source)
    {
        SAudioVoice& voice = EnsureVoice(source, {});
        if (voice.m_State == EAudioVoiceState::PLAYING)
        {
            if (HasSound(voice.m_Sound))
            {
                PauseSound(voice.m_Sound);
            }
            voice.m_State = EAudioVoiceState::PAUSED;
        }
        else if (voice.m_State == EAudioVoiceState::DELAYED)
        {
            voice.m_State = EAudioVoiceState::PAUSED;
        }
    }

    void CAudioSystem::UnPause(CAudioSourceComponent& source)
    {
        SAudioVoice& voice = EnsureVoice(source, {});
        if (voice.m_State != EAudioVoiceState::PAUSED)
        {
            return;
        }
        if (HasSound(voice.m_Sound) && IsSoundPaused(voice.m_Sound))
        {
            voice.m_State = EAudioVoiceState::PLAYING;
            if (!IsSystemPaused())
            {
                ResumeSound(voice.m_Sound);
            }
            return;
        }
        voice.m_State = voice.m_Delay > 0.0f ? EAudioVoiceState::DELAYED : EAudioVoiceState::STOPPED;
    }

    bool CAudioSystem::IsPlaying(const CAudioSourceComponent& source) const
    {
        const EAudioVoiceState state = GetState(source);
        return state == EAudioVoiceState::PLAYING || state == EAudioVoiceState::DELAYED;
    }

    EAudioVoiceState CAudioSystem::GetState(const CAudioSourceComponent& source) const
    {
        const SAudioVoice* pVoice = FindVoice(source);
        return pVoice ? pVoice->m_State : EAudioVoiceState::STOPPED;
    }

    float CAudioSystem::GetTime(const CAudioSourceComponent& source) const
    {
        const SAudioVoice* pVoice = FindVoice(source);
        if (!pVoice || !HasSound(pVoice->m_Sound) || pVoice->m_State == EAudioVoiceState::STOPPED)
        {
            return 0.0f;
        }
        return GetSoundTimePlayed(pVoice->m_Sound);
    }

    void CAudioSystem::SetTime(CAudioSourceComponent& source, float seconds)
    {
        SAudioVoice& voice = EnsureVoice(source, {});
        if (HasSound(voice.m_Sound))
        {
            SeekSound(voice.m_Sound, seconds);
        }
    }

    float CAudioSystem::GetClipLength(const std::string& clip)
    {
        const SAudioClip* pClip = FindClip(clip);
        return pClip ? pClip->m_Length : 0.0f;
    }

    void CAudioSystem::ReleaseVoice(std::uint64_t voiceId)
    {
        const auto it = m_Voices.find(voiceId);
        if (it == m_Voices.end())
        {
            return;
        }
        ReleaseSoundAlias(it->second.m_Sound);
        m_Voices.erase(it);
        ReleaseOneShots(voiceId);
    }

    void CAudioSystem::SetEditorPaused(bool paused)
    {
        m_EditorPaused = paused;
        ApplySystemPause();
    }

    void CAudioSystem::SetEditorMuted(bool muted)
    {
        if (m_EditorMuted == muted)
        {
            return;
        }
        m_EditorMuted = muted;
        ApplyMasterVolume();
    }

    void CAudioSystem::SetListenerVolume(float volume)
    {
        m_ListenerVolume = std::clamp(volume, 0.0f, 1.0f);
        ApplyMasterVolume();
    }

    void CAudioSystem::ApplyMasterVolume()
    {
        if (m_DeviceReady)
        {
            SetMasterVolume(m_EditorMuted ? 0.0f : m_ListenerVolume);
        }
    }

    void CAudioSystem::SetListenerPaused(bool paused)
    {
        m_ListenerPaused = paused;
        ApplySystemPause();
    }

    void CAudioSystem::PlayPreview(const std::string& clip)
    {
        StopPreview();
        SAudioClip* pClip = FindClip(clip);
        if (!pClip)
        {
            return;
        }
        m_PreviewSound = LoadSoundAlias(pClip->m_Stereo);
        if (!HasSound(m_PreviewSound))
        {
            return;
        }
        m_PreviewClip = clip;
        PlaySound(m_PreviewSound);
    }

    void CAudioSystem::StopPreview()
    {
        ReleaseSoundAlias(m_PreviewSound);
        m_PreviewClip.clear();
    }

    bool CAudioSystem::IsPreviewPlaying(const std::string& clip) const
    {
        return !clip.empty() && m_PreviewClip == clip && HasSound(m_PreviewSound) && IsSoundPlaying(m_PreviewSound);
    }
} // quark
