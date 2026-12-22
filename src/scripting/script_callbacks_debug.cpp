#include "scripting/script_callbacks.h"

#include "engine/console_commands.h"
#include "engine/profiler.h"
#include "engine/scene_debug_draw.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace quark::script
{
    namespace
    {
        std::string ShortFunctionName(const char* pSignature)
        {
            const std::string signature = pSignature ? pSignature : "";
            std::string name = signature.substr(0, signature.find('('));
            const size_t space = name.find_last_of(" *&");
            if (space != std::string::npos)
            {
                name.erase(0, space + 1);
            }
            constexpr std::string_view NAMESPACE = "quark::script::";
            if (name.compare(0, NAMESPACE.size(), NAMESPACE) == 0)
            {
                name.erase(0, NAMESPACE.size());
            }
            return name.empty() ? "SDK" : name;
        }
    } // anonymous

    void RegisterDebugCallbacks()
    {
        g_DebugCallbacks.pfnLog = [](int level, const char* pMessage, const char* pFile, int line)
        {
            if (!pMessage)
            {
                return;
            }
            EScriptLogLevel logLevel = EScriptLogLevel::INFO;
            if (level == 1)
            {
                logLevel = EScriptLogLevel::WARNING;
            }
            else if (level >= 2)
            {
                logLevel = EScriptLogLevel::ERR;
            }
            CScriptEngine::Get().LogMessageAt(logLevel, pMessage, pFile, line);
        };

        g_DebugCallbacks.pfnDrawLine = [](Vec3 start, Vec3 end, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::LINE;
            shape.m_A = start;
            shape.m_B = end;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };

        g_DebugCallbacks.pfnDrawRay = [](Vec3 origin, Vec3 direction, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::LINE;
            shape.m_A = origin;
            shape.m_B = origin + direction;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };

        g_DebugCallbacks.pfnDrawWireBox = [](Vec3 center, Vec3 size, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::WIRE_BOX;
            shape.m_A = center;
            shape.m_B = size;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };

        g_DebugCallbacks.pfnDrawWireSphere = [](Vec3 center, float radius, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::WIRE_SPHERE;
            shape.m_A = center;
            shape.m_Radius = std::max(0.01f, radius);
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };

        g_DebugCallbacks.pfnDrawText = [](Vec3 position, const char* pText, Color color, int fontSize, float duration)
        {
            quark::SSceneDebugText text;
            text.m_Position = position;
            text.m_Text = pText ? pText : "";
            text.m_Color = color;
            text.m_FontSize = fontSize;
            text.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawText(text);
        };

        g_DebugCallbacks.pfnBeginSample = [](const char* pName)
        {
            if (pName)
            {
                CProfiler::Get().BeginScriptSample(pName);
            }
        };

        g_DebugCallbacks.pfnEndSample = []()
        {
            CProfiler::Get().EndScriptSample();
        };

        g_DebugCallbacks.pfnReportMisuse = [](const char* pFunction, const char* pProblem)
        {
            CScriptEngine::Get().WarnOnce(ShortFunctionName(pFunction) + ": " + (pProblem ? pProblem : "") +
                                          "; the call was ignored");
        };

        g_DebugCallbacks.pfnReportException = [](void (*pfnDescribe)(std::string&))
        {
            CScriptEngine& engine = CScriptEngine::Get();
            SScriptFailure failure;
            failure.m_vAddresses = CScriptCallGuard::GetThrowStack();
            pfnDescribe(failure.m_Message);
            engine.HandleScriptFailure(engine.GetCurrentScript(), failure);
        };

        g_SceneCallbacks.pfnConsoleRegisterCommand = [](const char* pName, const char* pHelp,
                                                        void (*pfnInvoke)(const char* const*, int, void*),
                                                        void (*pfnDestroy)(void*), void* pUserData) -> bool
        {
            std::shared_ptr<void> pData(pUserData,
                                        [pfnDestroy](void* pValue)
                                        {
                                            if (pfnDestroy && pValue)
                                            {
                                                pfnDestroy(pValue);
                                            }
                                        });
            if (!pName || !pfnInvoke)
            {
                return false;
            }
            IScript* pOwner = CScriptEngine::Get().GetCurrentScript();
            const std::string commandName = pName;
            quark::FConsoleHandler handler = [pfnInvoke, pData, pOwner, commandName](const quark::TConsoleArgs& vArgs)
            {
                std::vector<const char*> vRawArgs;
                vRawArgs.reserve(vArgs.size());
                for (const std::string& arg : vArgs)
                {
                    vRawArgs.push_back(arg.c_str());
                }
                CScriptCallGuard::Run(pOwner, "Console command",
                                      [&]()
                                      {
                                          pfnInvoke(vRawArgs.data(), static_cast<int>(vRawArgs.size()), pData.get());
                                      });
            };
            return quark::CConsoleCommands::Get().RegisterCommand(pName, pHelp ? pHelp : "", std::move(handler), pOwner,
                                                                  true);
        };

        g_SceneCallbacks.pfnConsoleUnregisterCommand = [](const char* pName)
        {
            if (pName)
            {
                quark::CConsoleCommands::Get().UnregisterCommand(pName);
            }
        };

        g_SceneCallbacks.pfnConsoleExecute = [](const char* pCommandLine) -> bool
        {
            return pCommandLine && quark::CConsoleCommands::Get().Execute(pCommandLine);
        };

        g_SceneCallbacks.pfnConsolePrint = [](const char* pText)
        {
            if (pText)
            {
                quark::CConsoleCommands::Get().Print(pText);
            }
        };

        g_SceneCallbacks.pfnConsoleRegisterVariable = [](const char* pName, const char* pDefaultValue,
                                                         const char* pHelp) -> bool
        {
            return pName &&
                quark::CConsoleCommands::Get().RegisterVariable(pName, pDefaultValue ? pDefaultValue : "",
                                                                pHelp ? pHelp : "", true);
        };

        g_SceneCallbacks.pfnConsoleSetVariable = [](const char* pName, const char* pValue) -> bool
        {
            return pName && quark::CConsoleCommands::Get().SetVariable(pName, pValue ? pValue : "");
        };

        g_SceneCallbacks.pfnConsoleGetVariable = [](const char* pName) -> const char*
        {
            const quark::SConsoleVariable* pVariable =
                pName ? quark::CConsoleCommands::Get().FindVariable(pName) : nullptr;
            return pVariable ? pVariable->m_Value.c_str() : nullptr;
        };

        g_SceneCallbacks.pfnConsoleIsOpen = []() -> bool
        {
            return quark::CConsoleCommands::Get().IsOpen();
        };
    }
} // quark::script
