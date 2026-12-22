#ifndef __SCRIPTING_SCRIPT_TIMERS_H__
#define __SCRIPTING_SCRIPT_TIMERS_H__

#include "QuarkEngine/SDK.h"

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace quark::script
{
    class CScriptTimers
    {
    public:
        using FOwnerFilter = std::function<bool(IScript*)>;

        CScriptTimers() = default;

        CScriptTimers(const CScriptTimers&) = delete;
        CScriptTimers& operator=(const CScriptTimers&) = delete;

        std::uint64_t Add(IScript* pOwner, float delay, float repeatInterval, void (*pfnInvoke)(void*),
                          void (*pfnDestroy)(void*), void* pUserData);
        std::uint64_t AddCoroutine(IScript* pOwner, float delay, bool unscaled, void (*pfnInvoke)(void*),
                                   void (*pfnDestroy)(void*), void* pUserData);
        void Cancel(std::uint64_t timerId);
        void CancelOwner(IScript* pOwner, bool includeCoroutines = true);
        void StopCoroutines(IScript* pOwner);
        std::uint64_t GetCoroutineEpoch(IScript* pOwner) const;
        void ForgetOwner(IScript* pOwner);
        void Clear();
        void BeginFrame();
        void Update(float deltaTime, float unscaledDeltaTime, const FOwnerFilter& isOwnerAlive);

    private:
        struct SEntry
        {
            std::uint64_t m_Id = 0;
            IScript* m_pOwner = nullptr;
            float m_Remaining = 0.0f;
            float m_RepeatInterval = 0.0f;
            void (*m_pfnInvoke)(void*) = nullptr;
            void (*m_pfnDestroy)(void*) = nullptr;
            void* m_pUserData = nullptr;
            bool m_Cancelled = false;
            bool m_Unscaled = false;
            bool m_Coroutine = false;
            std::uint64_t m_Frame = 0;
        };

        std::vector<SEntry> m_vTimers;
        std::unordered_map<IScript*, std::uint64_t> m_CoroutineEpochs;
        std::uint64_t m_Frame = 0;
        std::uint64_t m_NextId = 1;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_TIMERS_H__
