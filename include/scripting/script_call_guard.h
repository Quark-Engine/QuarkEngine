#ifndef __SCRIPTING_SCRIPT_CALL_GUARD_H__
#define __SCRIPTING_SCRIPT_CALL_GUARD_H__

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace quark::script
{
    class IScript;

    enum class EScriptFailureKind
    {
        EXCEPTION,
        FAULT
    };

    struct SScriptFailure
    {
        EScriptFailureKind m_Kind = EScriptFailureKind::EXCEPTION;
        std::string m_Message;
        std::vector<std::uintptr_t> m_vAddresses;
    };

    class CScriptCallGuard
    {
    public:
        template <typename TCall> static bool Run(IScript* pScript, const char* pCallback, TCall&& call)
        {
            using TBody = std::remove_reference_t<TCall>;
            return Invoke(
                pScript, pCallback,
                [](void* pBody)
                {
                    (*static_cast<TBody*>(pBody))();
                },
                std::addressof(call));
        }

        static void InstallFaultHandlers();
        static void RemoveFaultHandlers();

        static std::vector<std::uintptr_t> CaptureStack();
        static std::vector<std::uintptr_t> GetThrowStack();
        static std::uintptr_t GetImageBase(const void* pAddress);

    private:
        using FBody = void (*)(void*);

        static bool Invoke(IScript* pScript, const char* pCallback, FBody pfnBody, void* pBody);
        static bool RunCatching(FBody pfnBody, void* pBody, SScriptFailure& outFailure);
        static bool RunProtected(FBody pfnBody, void* pBody, SScriptFailure& outFailure);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_CALL_GUARD_H__
