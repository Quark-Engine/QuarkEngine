#ifndef __ENGINE_LOADING_PROGRESS_H__
#define __ENGINE_LOADING_PROGRESS_H__

#include <mutex>
#include <string>
#include <thread>

namespace quark
{
    class CLoadingProgress
    {
    public:
        using FDrawFrame = void (*)(void* pUser);

        static CLoadingProgress& Get();

        void Begin(FDrawFrame pfnDrawFrame, void* pUser);
        void End();
        bool IsActive() const;
        void Report(const std::string& asset);
        std::string GetCurrentAsset() const;

    private:
        mutable std::mutex m_Mutex;
        std::string m_CurrentAsset;
        FDrawFrame m_pfnDrawFrame = nullptr;
        void* m_pUser = nullptr;
        std::thread::id m_MainThread;
        bool m_Active = false;
        bool m_Drawing = false;
        double m_LastFrameTime = 0.0;
    };
} // quark

#endif // __ENGINE_LOADING_PROGRESS_H__
