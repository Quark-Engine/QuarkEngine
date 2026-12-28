#ifndef __ENGINE_AUDIO_SYSTEM_H__
#define __ENGINE_AUDIO_SYSTEM_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class CAudioSourceComponent;
class CScene;
enum class EAudioRolloffMode : int;

namespace quark
{
    struct SAudioListenerState
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Right = { 1.0f, 0.0f, 0.0f };
        bool m_Valid = false;
    };

    struct SAudioMixSettings
    {
        float m_Volume = 1.0f;
        float m_StereoPan = 0.0f;
        float m_SpatialBlend = 0.0f;
        float m_MinDistance = 1.0f;
        float m_MaxDistance = 500.0f;
        EAudioRolloffMode m_RolloffMode{};
        bool m_Mute = false;
    };

    struct SAudioMix
    {
        float m_Gain = 1.0f;
        float m_Pan = 0.0f;
    };

    enum class EAudioVoiceState
    {
        STOPPED,
        DELAYED,
        PLAYING,
        PAUSED
    };

    namespace audio
    {
        float ComputeRolloff(EAudioRolloffMode mode, float distance, float minDistance, float maxDistance);
        SAudioMix ComputeMix(const SAudioMixSettings& settings, const SAudioListenerState& listener,
                             const Vec3& sourcePosition);
        SAudioMixSettings MakeMixSettings(const CAudioSourceComponent& source);
        bool IsSupportedClipExtension(const std::string& extension);
    } // audio

    class CAudioSystem
    {
    public:
        static CAudioSystem& Get();

        void Update(CScene& scene, float unscaledDeltaTime);
        void StopAll(CScene& scene);
        void Shutdown();

        void Play(CAudioSourceComponent& source, const Vec3& position);
        void PlayDelayed(CAudioSourceComponent& source, float delay);
        void PlayOneShot(CAudioSourceComponent& source, const std::string& clip, float volumeScale,
                         const Vec3& position);
        void PlayClipAtPoint(const std::string& clip, const Vec3& position, float volume);
        void Stop(CAudioSourceComponent& source);
        void Pause(CAudioSourceComponent& source);
        void UnPause(CAudioSourceComponent& source);
        bool IsPlaying(const CAudioSourceComponent& source) const;
        EAudioVoiceState GetState(const CAudioSourceComponent& source) const;
        float GetTime(const CAudioSourceComponent& source) const;
        void SetTime(CAudioSourceComponent& source, float seconds);
        float GetClipLength(const std::string& clip);
        void ReleaseVoice(std::uint64_t voiceId);

        void SetEditorPaused(bool paused);
        void SetEditorMuted(bool muted);
        bool IsEditorMuted() const
        {
            return m_EditorMuted;
        }
        void SetListenerVolume(float volume);
        float GetListenerVolume() const
        {
            return m_ListenerVolume;
        }
        void SetListenerPaused(bool paused);
        bool IsListenerPaused() const
        {
            return m_ListenerPaused;
        }
        const SAudioListenerState& GetListener() const
        {
            return m_Listener;
        }
        int GetOneShotCount() const
        {
            return static_cast<int>(m_vOneShots.size());
        }

        void PlayPreview(const std::string& clip);
        void StopPreview();
        bool IsPreviewPlaying(const std::string& clip) const;

    private:
        struct SAudioClip
        {
            Sound m_Stereo = {};
            Sound m_Mono = {};
            unsigned int m_Channels = 0;
            float m_Length = 0.0f;
            bool m_Loaded = false;
        };

        struct SAudioVoice
        {
            Sound m_Sound = {};
            std::string m_Clip;
            EAudioVoiceState m_State = EAudioVoiceState::STOPPED;
            Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
            float m_Delay = 0.0f;
            bool m_WasEnabled = false;
            bool m_Mono = false;
        };

        struct SOneShotVoice
        {
            Sound m_Sound = {};
            std::uint64_t m_OwnerId = 0;
            SAudioMixSettings m_Settings;
            Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
            float m_VolumeScale = 1.0f;
            float m_Pitch = 1.0f;
        };

        bool EnsureDevice();
        SAudioClip* FindClip(const std::string& clip);
        Sound CreateVoiceSound(const std::string& clip, bool mono);
        SAudioVoice& EnsureVoice(CAudioSourceComponent& source, const Vec3& position);
        const SAudioVoice* FindVoice(const CAudioSourceComponent& source) const;
        void StartVoice(CAudioSourceComponent& source, SAudioVoice& voice);
        void StopVoice(SAudioVoice& voice);
        void ApplyVoiceMix(const CAudioSourceComponent& source, SAudioVoice& voice) const;
        void ApplyOneShotMix(SOneShotVoice& oneShot) const;
        void ReleaseOneShots(std::uint64_t ownerId);
        void ReleaseAll();
        void UpdateListener(const CScene& scene);
        void ApplySystemPause();
        void ApplyMasterVolume();
        bool IsSystemPaused() const
        {
            return m_EditorPaused || m_ListenerPaused;
        }

        std::unordered_map<std::string, SAudioClip> m_Clips;
        std::unordered_map<std::uint64_t, SAudioVoice> m_Voices;
        std::vector<SOneShotVoice> m_vOneShots;
        SAudioListenerState m_Listener;
        Sound m_PreviewSound = {};
        std::string m_PreviewClip;
        std::uint64_t m_NextVoiceId = 1;
        float m_ListenerVolume = 1.0f;
        bool m_DeviceReady = false;
        bool m_DeviceFailed = false;
        bool m_EditorPaused = false;
        bool m_EditorMuted = false;
        bool m_ListenerPaused = false;
        bool m_AppliedPause = false;
    };
} // quark

#endif // __ENGINE_AUDIO_SYSTEM_H__
