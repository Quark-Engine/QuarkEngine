#include "scripting/script_timers.h"

#include "QuarkEngine/SDK.h"
#include "scripting/script_call_guard.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace quark::script
{
    std::uint64_t CScriptTimers::Add(IScript* pOwner, float delay, float repeatInterval, void (*pfnInvoke)(void*),
                                     void (*pfnDestroy)(void*), void* pUserData)
    {
        if (!pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SEntry entry{};
        entry.m_Id = m_NextId++;
        entry.m_pOwner = pOwner;
        entry.m_Remaining = std::max(0.0f, delay);
        entry.m_RepeatInterval = std::max(0.0f, repeatInterval);
        entry.m_pfnInvoke = pfnInvoke;
        entry.m_pfnDestroy = pfnDestroy;
        entry.m_pUserData = pUserData;
        entry.m_Cancelled = false;
        m_vTimers.push_back(entry);
        return entry.m_Id;
    }

    std::uint64_t CScriptTimers::AddCoroutine(IScript* pOwner, float delay, bool unscaled, void (*pfnInvoke)(void*),
                                              void (*pfnDestroy)(void*), void* pUserData)
    {
        const std::uint64_t timerId = Add(pOwner, delay, 0.0f, pfnInvoke, pfnDestroy, pUserData);
        if (timerId != 0)
        {
            SEntry& entry = m_vTimers.back();
            entry.m_Unscaled = unscaled;
            entry.m_Coroutine = true;
            entry.m_Frame = m_Frame;
        }
        return timerId;
    }

    void CScriptTimers::Cancel(std::uint64_t timerId)
    {
        for (SEntry& entry : m_vTimers)
        {
            if (entry.m_Id == timerId)
            {
                entry.m_Cancelled = true;
            }
        }
    }

    void CScriptTimers::CancelOwner(IScript* pOwner, bool includeCoroutines)
    {
        for (SEntry& entry : m_vTimers)
        {
            if (entry.m_pOwner == pOwner && (includeCoroutines || !entry.m_Coroutine))
            {
                entry.m_Cancelled = true;
            }
        }
    }

    void CScriptTimers::StopCoroutines(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        ++m_CoroutineEpochs[pOwner];
        for (SEntry& entry : m_vTimers)
        {
            if (entry.m_pOwner == pOwner && entry.m_Coroutine)
            {
                entry.m_Cancelled = true;
            }
        }
    }

    std::uint64_t CScriptTimers::GetCoroutineEpoch(IScript* pOwner) const
    {
        const auto it = m_CoroutineEpochs.find(pOwner);
        return it != m_CoroutineEpochs.end() ? it->second : 0;
    }

    void CScriptTimers::ForgetOwner(IScript* pOwner)
    {
        m_CoroutineEpochs.erase(pOwner);
    }

    void CScriptTimers::Clear()
    {
        for (SEntry& entry : m_vTimers)
        {
            if (entry.m_pfnDestroy && entry.m_pUserData)
            {
                entry.m_pfnDestroy(entry.m_pUserData);
                entry.m_pUserData = nullptr;
            }
        }
        m_vTimers.clear();
        m_CoroutineEpochs.clear();
    }

    void CScriptTimers::BeginFrame()
    {
        ++m_Frame;
    }

    void CScriptTimers::Update(float deltaTime, float unscaledDeltaTime, const FOwnerFilter& isOwnerAlive)
    {
        const size_t timerCount = m_vTimers.size();
        for (size_t i = 0; i < timerCount; ++i)
        {
            if (m_vTimers[i].m_Cancelled || (m_vTimers[i].m_Coroutine && m_vTimers[i].m_Frame == m_Frame))
            {
                continue;
            }
            m_vTimers[i].m_Remaining -= m_vTimers[i].m_Unscaled ? unscaledDeltaTime : deltaTime;
            if (m_vTimers[i].m_Remaining <= 0.0f)
            {
                auto pfnInvoke = m_vTimers[i].m_pfnInvoke;
                void* pUserData = m_vTimers[i].m_pUserData;
                IScript* pOwner = m_vTimers[i].m_pOwner;
                if (m_vTimers[i].m_RepeatInterval > 0.0f)
                {
                    m_vTimers[i].m_Remaining += m_vTimers[i].m_RepeatInterval;
                }
                else
                {
                    m_vTimers[i].m_Cancelled = true;
                }
                if (pfnInvoke && isOwnerAlive(pOwner))
                {
                    const char* pCallback = m_vTimers[i].m_Coroutine ? "coroutine" : "Invoke";
                    const bool succeeded = CScriptCallGuard::Run(pOwner, pCallback,
                                                                 [&]()
                                                                 {
                                                                     pfnInvoke(pUserData);
                                                                 });
                    if (!succeeded && i < m_vTimers.size() && m_vTimers[i].m_Cancelled)
                    {
                        m_vTimers[i].m_pUserData = nullptr;
                    }
                }
            }
        }

        for (size_t i = 0; i < m_vTimers.size();)
        {
            if (m_vTimers[i].m_Cancelled)
            {
                if (m_vTimers[i].m_pfnDestroy && m_vTimers[i].m_pUserData)
                {
                    m_vTimers[i].m_pfnDestroy(m_vTimers[i].m_pUserData);
                }
                m_vTimers.erase(m_vTimers.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
    }
} // quark::script
