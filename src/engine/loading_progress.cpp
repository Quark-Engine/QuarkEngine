#include "engine/loading_progress.h"

#include <chrono>

namespace quark
{
    namespace
    {
        constexpr double FRAME_INTERVAL = 1.0 / 30.0;

        double NowSeconds()
        {
            const auto now = std::chrono::steady_clock::now().time_since_epoch();
            return std::chrono::duration<double>(now).count();
        }
    } // anonymous

    CLoadingProgress& CLoadingProgress::Get()
    {
        static CLoadingProgress s_Instance;
        return s_Instance;
    }

    void CLoadingProgress::Begin(FDrawFrame pfnDrawFrame, void* pUser)
    {
        std::lock_guard lock(m_Mutex);
        m_pfnDrawFrame = pfnDrawFrame;
        m_pUser = pUser;
        m_MainThread = std::this_thread::get_id();
        m_CurrentAsset.clear();
        m_Active = true;
        m_LastFrameTime = 0.0;
    }

    void CLoadingProgress::End()
    {
        std::lock_guard lock(m_Mutex);
        m_Active = false;
        m_pfnDrawFrame = nullptr;
        m_pUser = nullptr;
        m_CurrentAsset.clear();
    }

    bool CLoadingProgress::IsActive() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Active;
    }

    void CLoadingProgress::Report(const std::string& asset)
    {
        FDrawFrame pfnDrawFrame = nullptr;
        void* pUser = nullptr;
        {
            std::lock_guard lock(m_Mutex);
            if (!m_Active)
            {
                return;
            }
            m_CurrentAsset = asset;
            const double now = NowSeconds();
            if (m_Drawing || std::this_thread::get_id() != m_MainThread || now - m_LastFrameTime < FRAME_INTERVAL)
            {
                return;
            }
            m_Drawing = true;
            m_LastFrameTime = now;
            pfnDrawFrame = m_pfnDrawFrame;
            pUser = m_pUser;
        }
        if (pfnDrawFrame)
        {
            pfnDrawFrame(pUser);
        }
        std::lock_guard lock(m_Mutex);
        m_Drawing = false;
    }

    std::string CLoadingProgress::GetCurrentAsset() const
    {
        std::lock_guard lock(m_Mutex);
        return m_CurrentAsset;
    }
} // quark
