#include "scripting/script_ui_clicks.h"

#include "QuarkEngine/SDK.h"
#include "scripting/script_call_guard.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace quark::script
{
    std::uint64_t CScriptUiClicks::AddListener(IScript* pOwner, int entityId, void (*pfnInvoke)(void*),
                                               void (*pfnDestroy)(void*), void* pUserData)
    {
        if (entityId < 0 || !pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SListener listener{};
        listener.m_Id = m_NextId++;
        listener.m_EntityId = entityId;
        listener.m_pfnInvoke = pfnInvoke;
        listener.m_pfnDestroy = pfnDestroy;
        listener.m_pUserData = pUserData;
        listener.m_pOwner = pOwner;
        m_vListeners.push_back(listener);
        return listener.m_Id;
    }

    void CScriptUiClicks::RemoveListener(std::uint64_t listenerId)
    {
        for (SListener& listener : m_vListeners)
        {
            if (listener.m_Id == listenerId)
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    void CScriptUiClicks::RemoveOwner(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        for (SListener& listener : m_vListeners)
        {
            if (listener.m_pOwner == pOwner)
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    void CScriptUiClicks::Clear()
    {
        for (SListener& listener : m_vListeners)
        {
            listener.m_Removed = true;
        }
        PurgeRemoved();
    }

    void CScriptUiClicks::Reset()
    {
        m_DispatchDepth = 0;
        Clear();
    }

    void CScriptUiClicks::Dispatch(int entityId, const FOwnerFilter& isOwnerAlive)
    {
        std::vector<std::uint64_t> vMatchIds;
        for (const SListener& listener : m_vListeners)
        {
            if (!listener.m_Removed && listener.m_EntityId == entityId)
            {
                vMatchIds.push_back(listener.m_Id);
            }
        }
        ++m_DispatchDepth;
        for (std::uint64_t listenerId : vMatchIds)
        {
            const SListener* pListener = nullptr;
            for (const SListener& listener : m_vListeners)
            {
                if (listener.m_Id == listenerId && !listener.m_Removed)
                {
                    pListener = &listener;
                    break;
                }
            }
            if (!pListener || !isOwnerAlive(pListener->m_pOwner))
            {
                continue;
            }
            void (*pfnInvoke)(void*) = pListener->m_pfnInvoke;
            void* pUserData = pListener->m_pUserData;
            CScriptCallGuard::Run(pListener->m_pOwner, "UI::AddClickListener",
                                  [&]()
                                  {
                                      pfnInvoke(pUserData);
                                  });
        }
        --m_DispatchDepth;
        PurgeRemoved();
    }

    void CScriptUiClicks::RemapEntities(const std::unordered_map<int, int>& oldIdToNewId)
    {
        for (SListener& listener : m_vListeners)
        {
            const auto it = oldIdToNewId.find(listener.m_EntityId);
            if (it != oldIdToNewId.end())
            {
                listener.m_EntityId = it->second;
            }
            else
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemoved();
    }

    size_t CScriptUiClicks::GetListenerCount() const
    {
        size_t count = 0;
        for (const SListener& listener : m_vListeners)
        {
            if (!listener.m_Removed)
            {
                ++count;
            }
        }
        return count;
    }

    void CScriptUiClicks::PurgeRemoved()
    {
        if (m_DispatchDepth > 0)
        {
            return;
        }
        std::vector<SListener> vRemoved;
        for (size_t i = 0; i < m_vListeners.size();)
        {
            if (m_vListeners[i].m_Removed)
            {
                vRemoved.push_back(m_vListeners[i]);
                m_vListeners.erase(m_vListeners.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
        for (const SListener& listener : vRemoved)
        {
            if (listener.m_pfnDestroy && listener.m_pUserData)
            {
                listener.m_pfnDestroy(listener.m_pUserData);
            }
        }
    }
} // quark::script
