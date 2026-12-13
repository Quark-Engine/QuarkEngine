#include "engine/audio_system.h"

#include "component.h"
#include "engine/asset_paths.h"
#include "scene.h"

namespace quark
{
    CAudioSystem& CAudioSystem::Get()
    {
        static CAudioSystem s_Instance;
        return s_Instance;
    }

    bool CAudioSystem::EnsureDevice()
    {
        if (!m_DeviceReady)
        {
            InitAudioDevice();
            m_DeviceReady = IsAudioDeviceReady();
            if (!m_DeviceReady)
            {
                TraceLog(LogLevel::Error, "Audio", "[Audio] Could not open the audio device.");
            }
        }
        return m_DeviceReady;
    }

    bool CAudioSystem::EnsureClip(CAudioSourceComponent& source)
    {
        if (source.m_LoadedClip == source.m_Clip && source.m_RuntimeSound.frameCount > 0)
        {
            return true;
        }
        if (source.m_RuntimeSound.frameCount > 0)
        {
            StopSound(source.m_RuntimeSound);
            UnloadSound(source.m_RuntimeSound);
            source.m_RuntimeSound = {};
        }
        source.m_LoadedClip = source.m_Clip;
        if (source.m_Clip.empty() || !EnsureDevice())
        {
            return false;
        }
        const std::string clipPath = CAssetPaths::Get().Resolve(source.m_Clip);
        source.m_RuntimeSound = LoadSound(clipPath.c_str());
        if (source.m_RuntimeSound.frameCount == 0)
        {
            TraceLog(LogLevel::Error, "Audio", TextFormat("[Audio] Could not load clip %s", clipPath.c_str()));
            return false;
        }
        return true;
    }

    void CAudioSystem::ApplySettings(CAudioSourceComponent& source) const
    {
        SetSoundVolume(source.m_RuntimeSound, source.m_Mute ? 0.0f : source.m_Volume);
        SetSoundPitch(source.m_RuntimeSound, source.m_Pitch);
    }

    void CAudioSystem::Play(CAudioSourceComponent& source)
    {
        if (!EnsureClip(source))
        {
            source.m_Playing = false;
            return;
        }
        ApplySettings(source);
        StopSound(source.m_RuntimeSound);
        PlaySound(source.m_RuntimeSound);
        source.m_Playing = true;
    }

    void CAudioSystem::Stop(CAudioSourceComponent& source)
    {
        if (source.m_RuntimeSound.frameCount > 0)
        {
            StopSound(source.m_RuntimeSound);
        }
        source.m_Playing = false;
    }

    bool CAudioSystem::IsPlaying(const CAudioSourceComponent& source) const
    {
        return source.m_Playing && source.m_RuntimeSound.frameCount > 0 &&
            (source.m_Loop || IsSoundPlaying(source.m_RuntimeSound));
    }

    void CAudioSystem::Update(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            CAudioSourceComponent* pSource = entity.Get<CAudioSourceComponent>();
            if (!pSource)
            {
                continue;
            }
            if (!pSource->m_Enabled)
            {
                if (pSource->m_Playing)
                {
                    Stop(*pSource);
                }
                continue;
            }
            if (!pSource->m_Awake)
            {
                pSource->m_Awake = true;
                if (pSource->m_PlayOnAwake)
                {
                    Play(*pSource);
                }
            }
            if (!pSource->m_Playing || pSource->m_RuntimeSound.frameCount == 0)
            {
                continue;
            }
            ApplySettings(*pSource);
            if (!IsSoundPlaying(pSource->m_RuntimeSound))
            {
                if (pSource->m_Loop)
                {
                    PlaySound(pSource->m_RuntimeSound);
                }
                else
                {
                    pSource->m_Playing = false;
                }
            }
        }
    }

    void CAudioSystem::StopAll(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            if (CAudioSourceComponent* pSource = entity.Get<CAudioSourceComponent>())
            {
                pSource->ReleaseOwnedResources();
            }
        }
    }

    void CAudioSystem::Shutdown()
    {
        if (m_DeviceReady)
        {
            CloseAudioDevice();
            m_DeviceReady = false;
        }
    }
} // quark
