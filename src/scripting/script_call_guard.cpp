#include "scripting/script_call_guard.h"

#include "engine/profiler.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <csetjmp>
#include <csignal>
#include <cstdio>
#include <exception>
#include <iterator>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define CloseWindow WindowsCloseWindow
#define ShowCursor WindowsShowCursor
#define Rectangle WindowsRectangle
#include <malloc.h>
#include <windows.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#else
#include <dlfcn.h>
#include <pthread.h>
#if defined(__ANDROID__)
#include <unwind.h>
#else
#include <execinfo.h>
#endif
#endif

#if !defined(_MSC_VER)
#define QUARK_SCRIPT_FAULT_RECOVERY
#endif

namespace quark::script
{
    namespace
    {
        constexpr int MAX_STACK_FRAMES = 62;
        constexpr int FAULT_TEXT_LENGTH = 160;

#if defined(__ANDROID__)
        struct SUnwindState
        {
            void** m_apFrames = nullptr;
            int m_Count = 0;
            int m_Max = 0;
        };

        _Unwind_Reason_Code AddUnwindFrame(_Unwind_Context* pContext, void* pArg)
        {
            SUnwindState& state = *static_cast<SUnwindState*>(pArg);
            const std::uintptr_t address = _Unwind_GetIP(pContext);
            if (address != 0)
            {
                if (state.m_Count >= state.m_Max)
                {
                    return _URC_END_OF_STACK;
                }
                state.m_apFrames[state.m_Count++] = reinterpret_cast<void*>(address);
            }
            return _URC_NO_REASON;
        }

        int CaptureFrames(void** apFrames, int maxFrames)
        {
            SUnwindState state;
            state.m_apFrames = apFrames;
            state.m_Max = maxFrames;
            _Unwind_Backtrace(&AddUnwindFrame, &state);
            return state.m_Count;
        }
#elif !defined(_WIN32)
        int CaptureFrames(void** apFrames, int maxFrames)
        {
            return backtrace(apFrames, maxFrames);
        }
#endif

        struct SScriptFaultState
        {
#if defined(QUARK_SCRIPT_FAULT_RECOVERY)
#if defined(_WIN32)
            jmp_buf m_aJump;
#else
            sigjmp_buf m_aJump;
#endif
#endif
            SScriptFaultState* m_pPrevious = nullptr;
            std::uintptr_t m_aAddresses[MAX_STACK_FRAMES] = {};
            int m_AddressCount = 0;
            bool m_IsStackOverflow = false;
            char m_aText[FAULT_TEXT_LENGTH] = {};
        };

        class CScriptFaultHandler
        {
        public:
            static CScriptFaultHandler& Get()
            {
                static CScriptFaultHandler s_Handler;
                return s_Handler;
            }

            void Install();
            void Remove();

            bool IsInstalled() const
            {
                return m_Installed;
            }

            void Push(SScriptFaultState& state)
            {
                state.m_pPrevious = m_pActive;
                m_pActive = &state;
            }

            void Pop(const SScriptFaultState& state)
            {
                m_pActive = state.m_pPrevious;
            }

            const SScriptFaultState* GetThrowState() const
            {
                return m_ThrowState.m_AddressCount > 0 ? &m_ThrowState : nullptr;
            }

            void ClearThrowState()
            {
                m_ThrowState.m_AddressCount = 0;
            }

        private:
#if defined(QUARK_SCRIPT_FAULT_RECOVERY)
            bool IsRecoverable() const;
            [[noreturn]] static void Resume();
#if defined(_WIN32)
            static LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pException);
            static LONG WINAPI OnVectoredException(EXCEPTION_POINTERS* pException);
            static void OnAbort(int signal);
            static void CaptureContext(const CONTEXT& context, SScriptFaultState& outState);
            static bool DescribeException(const EXCEPTION_RECORD& record, SScriptFaultState& outState);

            LPTOP_LEVEL_EXCEPTION_FILTER m_pfnPreviousFilter = nullptr;
            void* m_pVectoredHandler = nullptr;
            void (*m_pfnPreviousAbort)(int) = nullptr;
            DWORD m_ThreadId = 0;
#else
            static void OnSignal(int signal, siginfo_t* pInfo, void* pContext);

            static constexpr int HANDLED_SIGNALS[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
            struct sigaction m_aPreviousActions[std::size(HANDLED_SIGNALS)] = {};
            stack_t m_PreviousStack = {};
            std::vector<char> m_vSignalStack;
            pthread_t m_Thread = {};
#endif
#endif

            bool m_Installed = false;
            SScriptFaultState* m_pActive = nullptr;
            SScriptFaultState m_ThrowState;
        };

#if defined(QUARK_SCRIPT_FAULT_RECOVERY)
        [[noreturn]] void CScriptFaultHandler::Resume()
        {
#if defined(_WIN32)
            longjmp(Get().m_pActive->m_aJump, 1);
#else
            siglongjmp(Get().m_pActive->m_aJump, 1);
#endif
        }
#endif

#if defined(QUARK_SCRIPT_FAULT_RECOVERY) && defined(_WIN32)
        constexpr DWORD GCC_THROW_CODE = 0x20474343;
        constexpr ULONG FAULT_STACK_RESERVE = 64u * 1024u;
        constexpr DWORD64 RESUME_STACK_GAP = 4096;

        bool CScriptFaultHandler::IsRecoverable() const
        {
            return m_pActive && GetCurrentThreadId() == m_ThreadId;
        }

        void CScriptFaultHandler::CaptureContext(const CONTEXT& context, SScriptFaultState& outState)
        {
            CONTEXT frame = context;
            outState.m_AddressCount = 0;
            const DWORD64 stackEnd = reinterpret_cast<DWORD64>(Get().m_pActive);
            while (frame.Rip != 0 && outState.m_AddressCount < MAX_STACK_FRAMES && frame.Rsp < stackEnd)
            {
                const std::uintptr_t callAdjust = outState.m_AddressCount > 0 ? 1 : 0;
                outState.m_aAddresses[outState.m_AddressCount++] = static_cast<std::uintptr_t>(frame.Rip) - callAdjust;
                DWORD64 imageBase = 0;
                PRUNTIME_FUNCTION pFunction = RtlLookupFunctionEntry(frame.Rip, &imageBase, nullptr);
                if (!pFunction)
                {
                    frame.Rip = *reinterpret_cast<const DWORD64*>(frame.Rsp);
                    frame.Rsp += sizeof(DWORD64);
                    continue;
                }
                void* pHandlerData = nullptr;
                DWORD64 establisherFrame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, frame.Rip, pFunction, &frame, &pHandlerData,
                                 &establisherFrame, nullptr);
            }
        }

        bool CScriptFaultHandler::DescribeException(const EXCEPTION_RECORD& record, SScriptFaultState& outState)
        {
            const char* pText = nullptr;
            outState.m_IsStackOverflow = false;
            switch (record.ExceptionCode)
            {
                case EXCEPTION_ACCESS_VIOLATION:
                case EXCEPTION_IN_PAGE_ERROR:
                {
                    const ULONG_PTR access = record.NumberParameters > 0 ? record.ExceptionInformation[0] : 0;
                    const ULONG_PTR address = record.NumberParameters > 1 ? record.ExceptionInformation[1] : 0;
                    const char* pAccess = access == 0 ? "reading" : (access == 1 ? "writing" : "executing");
                    std::snprintf(outState.m_aText, sizeof(outState.m_aText), "Access violation %s address 0x%llX%s",
                                  pAccess, static_cast<unsigned long long>(address),
                                  address < 0x10000 ? " (null pointer)" : "");
                    return true;
                }
                case EXCEPTION_STACK_OVERFLOW:
                    outState.m_IsStackOverflow = true;
                    pText = "Stack overflow (endless recursion?)";
                    break;
                case EXCEPTION_INT_DIVIDE_BY_ZERO:
                    pText = "Integer division by zero";
                    break;
                case EXCEPTION_INT_OVERFLOW:
                    pText = "Integer overflow";
                    break;
                case EXCEPTION_ILLEGAL_INSTRUCTION:
                case EXCEPTION_PRIV_INSTRUCTION:
                    pText = "Illegal instruction (a function without a return value, or a trap)";
                    break;
                case EXCEPTION_DATATYPE_MISALIGNMENT:
                    pText = "Misaligned memory access";
                    break;
                case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
                    pText = "Array index out of bounds";
                    break;
                case EXCEPTION_FLT_DIVIDE_BY_ZERO:
                case EXCEPTION_FLT_INVALID_OPERATION:
                case EXCEPTION_FLT_OVERFLOW:
                    pText = "Floating point error";
                    break;
                default:
                    return false;
            }
            std::snprintf(outState.m_aText, sizeof(outState.m_aText), "%s", pText);
            return true;
        }

        LONG WINAPI CScriptFaultHandler::OnUnhandledException(EXCEPTION_POINTERS* pException)
        {
            CScriptFaultHandler& handler = Get();
            if (!handler.IsRecoverable() || !DescribeException(*pException->ExceptionRecord, *handler.m_pActive))
            {
                return handler.m_pfnPreviousFilter ? handler.m_pfnPreviousFilter(pException)
                                                   : EXCEPTION_CONTINUE_SEARCH;
            }
            CONTEXT& context = *pException->ContextRecord;
            CaptureContext(context, *handler.m_pActive);
            const DWORD64 guardAddress = reinterpret_cast<DWORD64>(handler.m_pActive);
            context.Rsp = ((guardAddress - RESUME_STACK_GAP) & ~DWORD64{ 15 }) - sizeof(DWORD64);
            context.Rip = reinterpret_cast<DWORD64>(&CScriptFaultHandler::Resume);
            context.EFlags &= ~DWORD{ 0x500 };
            return EXCEPTION_CONTINUE_EXECUTION;
        }

        LONG WINAPI CScriptFaultHandler::OnVectoredException(EXCEPTION_POINTERS* pException)
        {
            CScriptFaultHandler& handler = Get();
            if (pException->ExceptionRecord->ExceptionCode == GCC_THROW_CODE && handler.IsRecoverable())
            {
                CaptureContext(*pException->ContextRecord, handler.m_ThrowState);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }

        void CScriptFaultHandler::OnAbort(int signal)
        {
            CScriptFaultHandler& handler = Get();
            std::signal(signal, &CScriptFaultHandler::OnAbort);
            if (!handler.IsRecoverable())
            {
                std::signal(signal, SIG_DFL);
                return;
            }
            CONTEXT context;
            RtlCaptureContext(&context);
            CaptureContext(context, *handler.m_pActive);
            handler.m_pActive->m_IsStackOverflow = false;
            std::snprintf(handler.m_pActive->m_aText, sizeof(handler.m_pActive->m_aText),
                          "abort() was called (failed assertion or std::terminate)");
            Resume();
        }

        void CScriptFaultHandler::Install()
        {
            if (m_Installed)
            {
                return;
            }
            m_ThreadId = GetCurrentThreadId();
            ULONG stackReserve = FAULT_STACK_RESERVE;
            SetThreadStackGuarantee(&stackReserve);
            m_pfnPreviousFilter = SetUnhandledExceptionFilter(&CScriptFaultHandler::OnUnhandledException);
            m_pVectoredHandler = AddVectoredExceptionHandler(0, &CScriptFaultHandler::OnVectoredException);
            m_pfnPreviousAbort = std::signal(SIGABRT, &CScriptFaultHandler::OnAbort);
            m_Installed = true;
        }

        void CScriptFaultHandler::Remove()
        {
            if (!m_Installed)
            {
                return;
            }
            std::signal(SIGABRT, m_pfnPreviousAbort == SIG_ERR ? SIG_DFL : m_pfnPreviousAbort);
            RemoveVectoredExceptionHandler(m_pVectoredHandler);
            SetUnhandledExceptionFilter(m_pfnPreviousFilter);
            m_pVectoredHandler = nullptr;
            m_pfnPreviousFilter = nullptr;
            m_Installed = false;
        }
#elif defined(QUARK_SCRIPT_FAULT_RECOVERY)
        constexpr size_t SIGNAL_STACK_SIZE = 256u * 1024u;

        bool CScriptFaultHandler::IsRecoverable() const
        {
            return m_pActive && pthread_equal(pthread_self(), m_Thread) != 0;
        }

        void CScriptFaultHandler::OnSignal(int signal, siginfo_t* pInfo, void*)
        {
            CScriptFaultHandler& handler = Get();
            if (!handler.IsRecoverable())
            {
                for (size_t i = 0; i < std::size(HANDLED_SIGNALS); ++i)
                {
                    if (HANDLED_SIGNALS[i] == signal)
                    {
                        sigaction(signal, &handler.m_aPreviousActions[i], nullptr);
                    }
                }
                raise(signal);
                return;
            }
            SScriptFaultState& state = *handler.m_pActive;
            void* apFrames[MAX_STACK_FRAMES] = {};
            const int frameCount = CaptureFrames(apFrames, MAX_STACK_FRAMES);
            state.m_AddressCount = 0;
            for (int i = 0; i < frameCount; ++i)
            {
                state.m_aAddresses[state.m_AddressCount++] = reinterpret_cast<std::uintptr_t>(apFrames[i]) - 1;
            }
            const char* pText = "Illegal instruction (a function without a return value, or a trap)";
            if (signal == SIGABRT)
            {
                pText = "abort() was called (failed assertion or std::terminate)";
            }
            else if (signal == SIGFPE)
            {
                pText = "Arithmetic error (integer division by zero?)";
            }
            if (signal == SIGSEGV || signal == SIGBUS)
            {
                const unsigned long long address = reinterpret_cast<std::uintptr_t>(pInfo->si_addr);
                std::snprintf(state.m_aText, sizeof(state.m_aText), "Invalid memory access at address 0x%llX%s",
                              address, address < 0x10000 ? " (null pointer)" : "");
            }
            else
            {
                std::snprintf(state.m_aText, sizeof(state.m_aText), "%s", pText);
            }
            Resume();
        }

        void CScriptFaultHandler::Install()
        {
            if (m_Installed)
            {
                return;
            }
            m_Thread = pthread_self();
            void* pWarmUp = nullptr;
            CaptureFrames(&pWarmUp, 1);
            m_vSignalStack.resize(SIGNAL_STACK_SIZE);
            stack_t signalStack = {};
            signalStack.ss_sp = m_vSignalStack.data();
            signalStack.ss_size = m_vSignalStack.size();
            sigaltstack(&signalStack, &m_PreviousStack);
            struct sigaction action = {};
            action.sa_sigaction = &CScriptFaultHandler::OnSignal;
            action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
            sigemptyset(&action.sa_mask);
            for (size_t i = 0; i < std::size(HANDLED_SIGNALS); ++i)
            {
                sigaction(HANDLED_SIGNALS[i], &action, &m_aPreviousActions[i]);
            }
            m_Installed = true;
        }

        void CScriptFaultHandler::Remove()
        {
            if (!m_Installed)
            {
                return;
            }
            for (size_t i = 0; i < std::size(HANDLED_SIGNALS); ++i)
            {
                sigaction(HANDLED_SIGNALS[i], &m_aPreviousActions[i], nullptr);
            }
            sigaltstack(&m_PreviousStack, nullptr);
            m_Installed = false;
        }
#else
        void CScriptFaultHandler::Install()
        {
            m_Installed = true;
        }

        void CScriptFaultHandler::Remove()
        {
            m_Installed = false;
        }
#endif
    } // anonymous

    void CScriptCallGuard::InstallFaultHandlers()
    {
        CScriptFaultHandler::Get().Install();
    }

    void CScriptCallGuard::RemoveFaultHandlers()
    {
        CScriptFaultHandler::Get().Remove();
    }

    std::vector<std::uintptr_t> CScriptCallGuard::CaptureStack()
    {
        void* apFrames[MAX_STACK_FRAMES] = {};
#if defined(_WIN32)
        const int frameCount = RtlCaptureStackBackTrace(1, MAX_STACK_FRAMES, apFrames, nullptr);
#else
        const int frameCount = CaptureFrames(apFrames, MAX_STACK_FRAMES);
#endif
        std::vector<std::uintptr_t> vAddresses;
        vAddresses.reserve(static_cast<size_t>(std::max(0, frameCount)));
        for (int i = 0; i < frameCount; ++i)
        {
            vAddresses.push_back(reinterpret_cast<std::uintptr_t>(apFrames[i]) - 1);
        }
        return vAddresses;
    }

    std::vector<std::uintptr_t> CScriptCallGuard::GetThrowStack()
    {
        const SScriptFaultState* pState = CScriptFaultHandler::Get().GetThrowState();
        return pState ? std::vector<std::uintptr_t>(pState->m_aAddresses, pState->m_aAddresses + pState->m_AddressCount)
                      : std::vector<std::uintptr_t>();
    }

    std::uintptr_t CScriptCallGuard::GetImageBase(const void* pAddress)
    {
        if (!pAddress)
        {
            return 0;
        }
#if defined(_WIN32)
        HMODULE pModule = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCSTR>(pAddress), &pModule))
        {
            return 0;
        }
        return reinterpret_cast<std::uintptr_t>(pModule);
#else
        Dl_info info = {};
        return dladdr(pAddress, &info) != 0 ? reinterpret_cast<std::uintptr_t>(info.dli_fbase) : 0;
#endif
    }

    bool CScriptCallGuard::RunCatching(FBody pfnBody, void* pBody, SScriptFailure& outFailure)
    {
        CScriptFaultHandler& handler = CScriptFaultHandler::Get();
        handler.ClearThrowState();
        try
        {
            pfnBody(pBody);
            return true;
        }
        catch (const std::exception& exception)
        {
            outFailure.m_Message = std::string("Unhandled exception: ") + exception.what();
        }
        catch (...)
        {
            outFailure.m_Message = "Unhandled exception of an unknown type";
        }
        outFailure.m_Kind = EScriptFailureKind::EXCEPTION;
        outFailure.m_vAddresses = GetThrowStack();
        return false;
    }

    bool CScriptCallGuard::RunProtected(FBody pfnBody, void* pBody, SScriptFailure& outFailure)
    {
#if defined(QUARK_SCRIPT_FAULT_RECOVERY)
        CScriptFaultHandler& handler = CScriptFaultHandler::Get();
        SScriptFaultState state;
        handler.Push(state);
#if defined(_WIN32)
        const bool hasFaulted = _setjmp(state.m_aJump, nullptr) != 0;
#else
        const bool hasFaulted = sigsetjmp(state.m_aJump, 1) != 0;
#endif
        if (!hasFaulted)
        {
            const bool succeeded = RunCatching(pfnBody, pBody, outFailure);
            CScriptFaultHandler::Get().Pop(state);
            return succeeded;
        }
        CScriptFaultHandler::Get().Pop(state);
#if defined(_WIN32)
        if (state.m_IsStackOverflow)
        {
            _resetstkoflw();
        }
#endif
        outFailure.m_Kind = EScriptFailureKind::FAULT;
        outFailure.m_Message = state.m_aText;
        outFailure.m_vAddresses.assign(state.m_aAddresses, state.m_aAddresses + state.m_AddressCount);
        return false;
#else
        return RunCatching(pfnBody, pBody, outFailure);
#endif
    }

    bool CScriptCallGuard::Invoke(IScript* pScript, const char* pCallback, FBody pfnBody, void* pBody)
    {
        CScriptEngine& engine = CScriptEngine::Get();
        quark::CProfiler& profiler = quark::CProfiler::Get();
        const int profilerSample = profiler.IsCapturing()
            ? profiler.BeginSample(engine.GetScriptName(pScript) + ": " + pCallback, quark::EProfilerCategory::SCRIPTS)
            : -1;
        IScript* pPreviousScript = engine.SetCurrentScript(pScript);
        const char* pPreviousCallback = engine.SetCurrentCallback(pCallback);
        SScriptFailure failure;
        const bool succeeded = CScriptFaultHandler::Get().IsInstalled() ? RunProtected(pfnBody, pBody, failure)
                                                                        : RunCatching(pfnBody, pBody, failure);
        if (!succeeded)
        {
            engine.SetCurrentScript(pScript);
            engine.SetCurrentCallback(pCallback);
            engine.HandleScriptFailure(pScript, failure);
        }
        profiler.EndSample(profilerSample);
        engine.SetCurrentCallback(pPreviousCallback);
        engine.SetCurrentScript(pPreviousScript);
        return succeeded;
    }
} // quark::script
