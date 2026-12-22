#include "scripting/script_events.h"

#include "QuarkEngine/SDK.h"
#include "scripting/script_call_guard.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace quark::script
{
    std::uint64_t CScriptEvents::Subscribe(IScript* pOwner, const char* pEventName,
                                           void (*pfnInvoke)(const char*, void*), void (*pfnDestroy)(void*),
                                           void* pUserData)
    {
        if (!pEventName || pEventName[0] == '\0' || !pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SSubscription sub{};
        sub.m_Id = m_NextId++;
        sub.m_EventName = pEventName;
        sub.m_pfnInvoke = pfnInvoke;
        sub.m_pfnDestroy = pfnDestroy;
        sub.m_pUserData = pUserData;
        sub.m_pOwner = pOwner;
        m_vSubscriptions.push_back(std::move(sub));
        return m_vSubscriptions.back().m_Id;
    }

    void CScriptEvents::Unsubscribe(std::uint64_t subscriptionId)
    {
        for (SSubscription& sub : m_vSubscriptions)
        {
            if (sub.m_Id == subscriptionId)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    void CScriptEvents::UnsubscribeOwner(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        for (SSubscription& sub : m_vSubscriptions)
        {
            if (sub.m_pOwner == pOwner)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    void CScriptEvents::UnsubscribeName(const char* pEventName)
    {
        for (SSubscription& sub : m_vSubscriptions)
        {
            if (pEventName && sub.m_EventName == pEventName)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    void CScriptEvents::Emit(const char* pEventName, const void* pData, const FOwnerFilter& isOwnerAlive)
    {
        if (!pEventName || pEventName[0] == '\0')
        {
            return;
        }
        std::vector<std::uint64_t> vMatchIds;
        for (const SSubscription& sub : m_vSubscriptions)
        {
            if (!sub.m_Removed && sub.m_EventName == pEventName && sub.m_pfnInvoke)
            {
                vMatchIds.push_back(sub.m_Id);
            }
        }
        ++m_DispatchDepth;
        for (std::uint64_t subscriptionId : vMatchIds)
        {
            void (*pfnInvoke)(const char*, void*) = nullptr;
            void* pUserData = nullptr;
            IScript* pOwner = nullptr;
            for (const SSubscription& sub : m_vSubscriptions)
            {
                if (sub.m_Id == subscriptionId && !sub.m_Removed)
                {
                    pfnInvoke = sub.m_pfnInvoke;
                    pUserData = sub.m_pUserData;
                    pOwner = sub.m_pOwner;
                    break;
                }
            }
            if (pfnInvoke && isOwnerAlive(pOwner))
            {
                CScriptCallGuard::Run(pOwner, "event listener",
                                      [&]()
                                      {
                                          pfnInvoke(static_cast<const char*>(pData), pUserData);
                                      });
            }
        }
        --m_DispatchDepth;
        PurgeRemoved();
    }

    void CScriptEvents::Clear()
    {
        for (SSubscription& sub : m_vSubscriptions)
        {
            sub.m_Removed = true;
        }
        PurgeRemoved();
    }

    void CScriptEvents::Reset()
    {
        m_DispatchDepth = 0;
        Clear();
    }

    size_t CScriptEvents::GetSubscriptionCount() const
    {
        size_t count = 0;
        for (const SSubscription& sub : m_vSubscriptions)
        {
            if (!sub.m_Removed)
            {
                ++count;
            }
        }
        return count;
    }

    int CScriptEvents::GetSubscriberCount(const char* pEventName) const
    {
        return static_cast<int>(std::count_if(m_vSubscriptions.begin(), m_vSubscriptions.end(),
                                              [pEventName](const SSubscription& sub)
                                              {
                                                  return pEventName && !sub.m_Removed && sub.m_EventName == pEventName;
                                              }));
    }

    void CScriptEvents::PurgeRemoved()
    {
        if (m_DispatchDepth > 0)
        {
            return;
        }
        std::vector<SSubscription> vRemoved;
        for (size_t i = 0; i < m_vSubscriptions.size();)
        {
            if (m_vSubscriptions[i].m_Removed)
            {
                vRemoved.push_back(std::move(m_vSubscriptions[i]));
                m_vSubscriptions.erase(m_vSubscriptions.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
        for (SSubscription& sub : vRemoved)
        {
            if (sub.m_pfnDestroy && sub.m_pUserData)
            {
                sub.m_pfnDestroy(sub.m_pUserData);
            }
        }
    }
} // quark::script
