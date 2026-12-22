#ifndef __SCRIPTING_SCRIPT_EVENTS_H__
#define __SCRIPTING_SCRIPT_EVENTS_H__

#include "QuarkEngine/SDK.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace quark::script
{
    class CScriptEvents
    {
    public:
        using FOwnerFilter = std::function<bool(IScript*)>;

        CScriptEvents() = default;

        CScriptEvents(const CScriptEvents&) = delete;
        CScriptEvents& operator=(const CScriptEvents&) = delete;

        std::uint64_t Subscribe(IScript* pOwner, const char* pEventName, void (*pfnInvoke)(const char*, void*),
                                void (*pfnDestroy)(void*), void* pUserData);
        void Unsubscribe(std::uint64_t subscriptionId);
        void UnsubscribeOwner(IScript* pOwner);
        void UnsubscribeName(const char* pEventName);
        void Emit(const char* pEventName, const void* pData, const FOwnerFilter& isOwnerAlive);
        void Clear();
        void Reset();
        size_t GetSubscriptionCount() const;
        int GetSubscriberCount(const char* pEventName) const;

    private:
        struct SSubscription
        {
            std::uint64_t m_Id = 0;
            std::string m_EventName;
            void (*m_pfnInvoke)(const char*, void*) = nullptr;
            void (*m_pfnDestroy)(void*) = nullptr;
            void* m_pUserData = nullptr;
            IScript* m_pOwner = nullptr;
            bool m_Removed = false;
        };

        void PurgeRemoved();

        std::vector<SSubscription> m_vSubscriptions;
        int m_DispatchDepth = 0;
        std::uint64_t m_NextId = 1;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_EVENTS_H__
