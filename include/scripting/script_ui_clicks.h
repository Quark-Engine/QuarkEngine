#ifndef __SCRIPTING_SCRIPT_UI_CLICKS_H__
#define __SCRIPTING_SCRIPT_UI_CLICKS_H__

#include "QuarkEngine/SDK.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace quark::script
{
    class CScriptUiClicks
    {
    public:
        using FOwnerFilter = std::function<bool(IScript*)>;

        CScriptUiClicks() = default;

        CScriptUiClicks(const CScriptUiClicks&) = delete;
        CScriptUiClicks& operator=(const CScriptUiClicks&) = delete;

        std::uint64_t AddListener(IScript* pOwner, int entityId, void (*pfnInvoke)(void*), void (*pfnDestroy)(void*),
                                  void* pUserData);
        void RemoveListener(std::uint64_t listenerId);
        void RemoveOwner(IScript* pOwner);
        void Clear();
        void Reset();
        void Dispatch(int entityId, const FOwnerFilter& isOwnerAlive);
        void RemapEntities(const std::unordered_map<int, int>& oldIdToNewId);
        size_t GetListenerCount() const;

    private:
        struct SListener
        {
            std::uint64_t m_Id = 0;
            int m_EntityId = -1;
            void (*m_pfnInvoke)(void*) = nullptr;
            void (*m_pfnDestroy)(void*) = nullptr;
            void* m_pUserData = nullptr;
            IScript* m_pOwner = nullptr;
            bool m_Removed = false;
        };

        void PurgeRemoved();

        std::vector<SListener> m_vListeners;
        int m_DispatchDepth = 0;
        std::uint64_t m_NextId = 1;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_UI_CLICKS_H__
