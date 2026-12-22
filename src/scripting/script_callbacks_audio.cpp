#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/audio_system.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace quark::script
{
    namespace
    {
        CAudioSourceComponent* FindAudioSource(CScriptEntity* pEntity)
        {
            return FindScriptComponent<CAudioSourceComponent>(pEntity);
        }

        Vec3 AudioSourcePosition(CScriptEntity* pEntity)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (!pScene || !pRaw)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const int index = quark::IndexOfEntity(*pScene, *pRaw);
            if (index < 0)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const Mat4 world = quark::ComposeWorld(*pScene, index);
            return { world.m[12], world.m[13], world.m[14] };
        }

        void SetAudioProperty(CAudioSourceComponent& source, quark::script::EAudioSourceProperty property, float value)
        {
            using quark::script::EAudioSourceProperty;
            switch (property)
            {
                case EAudioSourceProperty::VOLUME:
                    source.m_Volume = std::clamp(value, 0.0f, 1.0f);
                    break;
                case EAudioSourceProperty::PITCH:
                    source.m_Pitch =
                        std::clamp(value, CAudioSourceComponent::MIN_PITCH, CAudioSourceComponent::MAX_PITCH);
                    break;
                case EAudioSourceProperty::STEREO_PAN:
                    source.m_StereoPan = std::clamp(value, -1.0f, 1.0f);
                    break;
                case EAudioSourceProperty::SPATIAL_BLEND:
                    source.m_SpatialBlend = std::clamp(value, 0.0f, 1.0f);
                    break;
                case EAudioSourceProperty::MIN_DISTANCE:
                    source.m_MinDistance = std::max(value, 0.0f);
                    source.m_MaxDistance = std::max(source.m_MaxDistance, source.m_MinDistance);
                    break;
                case EAudioSourceProperty::MAX_DISTANCE:
                    source.m_MaxDistance = std::max(value, source.m_MinDistance);
                    break;
                case EAudioSourceProperty::ROLLOFF_MODE:
                    source.m_RolloffMode =
                        static_cast<int>(value) == 1 ? ::EAudioRolloffMode::LINEAR : ::EAudioRolloffMode::LOGARITHMIC;
                    break;
                case EAudioSourceProperty::LOOP:
                    source.m_Loop = value != 0.0f;
                    break;
                case EAudioSourceProperty::MUTE:
                    source.m_Mute = value != 0.0f;
                    break;
                case EAudioSourceProperty::PLAY_ON_AWAKE:
                    source.m_PlayOnAwake = value != 0.0f;
                    break;
                case EAudioSourceProperty::TIME:
                    quark::CAudioSystem::Get().SetTime(source, value);
                    break;
            }
        }

        float GetAudioProperty(const CAudioSourceComponent& source, quark::script::EAudioSourceProperty property)
        {
            using quark::script::EAudioSourceProperty;
            switch (property)
            {
                case EAudioSourceProperty::VOLUME:
                    return source.m_Volume;
                case EAudioSourceProperty::PITCH:
                    return source.m_Pitch;
                case EAudioSourceProperty::STEREO_PAN:
                    return source.m_StereoPan;
                case EAudioSourceProperty::SPATIAL_BLEND:
                    return source.m_SpatialBlend;
                case EAudioSourceProperty::MIN_DISTANCE:
                    return source.m_MinDistance;
                case EAudioSourceProperty::MAX_DISTANCE:
                    return source.m_MaxDistance;
                case EAudioSourceProperty::ROLLOFF_MODE:
                    return static_cast<float>(source.m_RolloffMode);
                case EAudioSourceProperty::LOOP:
                    return source.m_Loop ? 1.0f : 0.0f;
                case EAudioSourceProperty::MUTE:
                    return source.m_Mute ? 1.0f : 0.0f;
                case EAudioSourceProperty::PLAY_ON_AWAKE:
                    return source.m_PlayOnAwake ? 1.0f : 0.0f;
                case EAudioSourceProperty::TIME:
                    return quark::CAudioSystem::Get().GetTime(source);
            }
            return 0.0f;
        }
    } // anonymous

    void RegisterAudioCallbacks()
    {
        g_SceneCallbacks.pfnAudioSetClip = [](CScriptEntity* pEntity, const char* pClip)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity); pSource && pClip)
            {
                quark::CAudioSystem::Get().Stop(*pSource);
                pSource->m_Clip = pClip;
            }
        };

        g_SceneCallbacks.pfnAudioPlay = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Play(*pSource, AudioSourcePosition(pEntity));
            }
        };

        g_SceneCallbacks.pfnAudioStop = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Stop(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioIsPlaying = [](CScriptEntity* pEntity) -> bool
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource && quark::CAudioSystem::Get().IsPlaying(*pSource);
        };

        g_SceneCallbacks.pfnAudioSetVolume = [](CScriptEntity* pEntity, float volume)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                pSource->m_Volume = std::clamp(volume, 0.0f, 1.0f);
            }
        };

        g_SceneCallbacks.pfnAudioSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity); pSource && std::isfinite(value))
            {
                SetAudioProperty(*pSource, static_cast<quark::script::EAudioSourceProperty>(property), value);
            }
        };

        g_SceneCallbacks.pfnAudioGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource ? GetAudioProperty(*pSource, static_cast<quark::script::EAudioSourceProperty>(property))
                           : 0.0f;
        };

        g_SceneCallbacks.pfnAudioGetClip = [](CScriptEntity* pEntity, char* pOutBuffer, int bufferSize) -> int
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            const std::string clip = pSource ? pSource->m_Clip : std::string();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", clip.c_str());
            }
            return static_cast<int>(clip.size());
        };

        g_SceneCallbacks.pfnAudioPause = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Pause(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioUnPause = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().UnPause(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioPlayDelayed = [](CScriptEntity* pEntity, float delay)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().PlayDelayed(*pSource, std::isfinite(delay) ? delay : 0.0f);
            }
        };

        g_SceneCallbacks.pfnAudioPlayOneShot = [](CScriptEntity* pEntity, const char* pClip, float volumeScale)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().PlayOneShot(*pSource, pClip ? pClip : "", volumeScale,
                                                       AudioSourcePosition(pEntity));
            }
        };

        g_SceneCallbacks.pfnAudioPlayClipAtPoint = [](const char* pClip, Vec3 position, float volume)
        {
            if (pClip && *pClip)
            {
                quark::CAudioSystem::Get().PlayClipAtPoint(pClip, position, volume);
            }
        };

        g_SceneCallbacks.pfnAudioGetClipLength = [](CScriptEntity* pEntity) -> float
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource ? quark::CAudioSystem::Get().GetClipLength(pSource->m_Clip) : 0.0f;
        };

        g_SceneCallbacks.pfnAudioIsPaused = [](CScriptEntity* pEntity) -> bool
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource && quark::CAudioSystem::Get().GetState(*pSource) == quark::EAudioVoiceState::PAUSED;
        };

        g_SceneCallbacks.pfnAudioListenerSetVolume = [](float volume)
        {
            if (std::isfinite(volume))
            {
                quark::CAudioSystem::Get().SetListenerVolume(volume);
            }
        };

        g_SceneCallbacks.pfnAudioListenerGetVolume = []() -> float
        {
            return quark::CAudioSystem::Get().GetListenerVolume();
        };

        g_SceneCallbacks.pfnAudioListenerSetPause = [](bool paused)
        {
            quark::CAudioSystem::Get().SetListenerPaused(paused);
        };

        g_SceneCallbacks.pfnAudioListenerGetPause = []() -> bool
        {
            return quark::CAudioSystem::Get().IsListenerPaused();
        };
    }
} // quark::script
