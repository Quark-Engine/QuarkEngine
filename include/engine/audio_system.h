#ifndef __ENGINE_AUDIO_SYSTEM_H__
#define __ENGINE_AUDIO_SYSTEM_H__

class CAudioSourceComponent;
class CScene;

namespace quark
{
    class CAudioSystem
    {
    public:
        static CAudioSystem& Get();

        void Update(CScene& scene);
        void StopAll(CScene& scene);
        void Shutdown();

        void Play(CAudioSourceComponent& source);
        void Stop(CAudioSourceComponent& source);
        bool IsPlaying(const CAudioSourceComponent& source) const;

    private:
        bool EnsureDevice();
        bool EnsureClip(CAudioSourceComponent& source);
        void ApplySettings(CAudioSourceComponent& source) const;

        bool m_DeviceReady = false;
    };
} // quark

#endif // __ENGINE_AUDIO_SYSTEM_H__
