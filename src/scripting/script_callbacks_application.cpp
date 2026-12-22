#include "scripting/script_callbacks.h"

#include "engine/localization.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    void RegisterApplicationCallbacks()
    {
        g_SceneCallbacks.pfnApplicationQuit = []()
        {
            CScriptEngine::Get().RequestApplicationQuit();
        };

        g_SceneCallbacks.pfnLocalizationSetLanguage = [](const char* pLanguage) -> bool
        {
            return pLanguage && quark::CLocalization::Get().SetLanguage(pLanguage);
        };

        g_SceneCallbacks.pfnLocalizationGetLanguage = [](char* pOutBuffer, int bufferSize) -> int
        {
            return CopyToBuffer(quark::CLocalization::Get().GetLanguage(), pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnLocalizationGetLanguageCount = []() -> int
        {
            return static_cast<int>(quark::CLocalization::Get().GetLanguages().size());
        };

        g_SceneCallbacks.pfnLocalizationGetLanguageAt = [](int index, bool nativeName, char* pOutBuffer,
                                                           int bufferSize) -> int
        {
            const std::vector<std::string>& vLanguages = quark::CLocalization::Get().GetLanguages();
            if (index < 0 || index >= static_cast<int>(vLanguages.size()))
            {
                return 0;
            }
            const std::string code = vLanguages[static_cast<size_t>(index)];
            const std::string name = nativeName ? quark::CLocalization::GetLanguageName(code) : "";
            return CopyToBuffer(name.empty() ? code : name, pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnLocalizationHasKey = [](const char* pKey) -> bool
        {
            return pKey && quark::CLocalization::Get().HasKey(pKey);
        };

        g_SceneCallbacks.pfnLocalizationGetText = [](const char* pKey, const char* const* apArguments,
                                                     int argumentCount, char* pOutBuffer, int bufferSize) -> int
        {
            const std::string key = pKey ? pKey : "";
            const std::string* pText = quark::CLocalization::Get().Find(key);
            return CopyToBuffer(
                quark::CLocalization::Format(pText ? *pText : key, ReadArguments(apArguments, argumentCount)),
                pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnScreenGetSize = []() -> Vec2
        {
            return CScriptEngine::Get().GetActiveViewportSize();
        };

        g_SceneCallbacks.pfnScreenSetFullscreen = [](bool fullscreen)
        {
            CScriptEngine::Get().SetFullscreen(fullscreen);
        };

        g_SceneCallbacks.pfnScreenIsFullscreen = []() -> bool
        {
            return CScriptEngine::Get().IsFullscreen();
        };

        g_SceneCallbacks.pfnScreenSetResolution = [](int width, int height)
        {
            CScriptEngine::Get().SetResolution(width, height);
        };

        g_SceneCallbacks.pfnScreenSetWindowMode = [](EWindowMode mode)
        {
            CScriptEngine::Get().SetWindowMode(mode);
        };

        g_SceneCallbacks.pfnScreenGetWindowMode = []() -> EWindowMode
        {
            return CScriptEngine::Get().GetWindowMode();
        };

        g_SceneCallbacks.pfnScreenGetDisplay = []() -> Vec3
        {
            return CScriptEngine::Get().GetDisplayInfo();
        };

        g_InputCallbacks.pfnSetCursorShape = [](ECursorShape shape)
        {
            CScriptEngine::Get().SetCursorShape(shape);
        };

        g_SceneCallbacks.pfnApplicationIsEditor = []() -> bool
        {
            return !CScriptEngine::Get().IsStandaloneRuntime();
        };

        g_SceneCallbacks.pfnApplicationSetTargetFrameRate = [](int framesPerSecond)
        {
            CScriptEngine::Get().SetTargetFrameRate(framesPerSecond);
        };

        g_SceneCallbacks.pfnApplicationGetTargetFrameRate = []() -> int
        {
            return CScriptEngine::Get().GetTargetFrameRate();
        };

        g_SceneCallbacks.pfnApplicationSetVSync = [](bool enabled)
        {
            CScriptEngine::Get().SetVSyncEnabled(enabled);
        };

        g_SceneCallbacks.pfnApplicationIsVSyncEnabled = []() -> bool
        {
            return CScriptEngine::Get().IsVSyncEnabled();
        };

        g_SceneCallbacks.pfnApplicationGetPersistentDataPath = [](char* pOutBuffer, int bufferSize) -> int
        {
            const std::string path = CScriptEngine::Get().GetPersistentDataPath();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", path.c_str());
            }
            return static_cast<int>(path.size());
        };

        g_SceneCallbacks.pfnPrefsSetInt = [](const char* pKey, int value)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetInt(pKey, value);
            }
        };

        g_SceneCallbacks.pfnPrefsGetInt = [](const char* pKey, int defaultValue) -> int
        {
            return pKey ? CScriptEngine::Get().GetPlayerPrefs().GetInt(pKey, defaultValue) : defaultValue;
        };

        g_SceneCallbacks.pfnPrefsSetFloat = [](const char* pKey, float value)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetFloat(pKey, value);
            }
        };

        g_SceneCallbacks.pfnPrefsGetFloat = [](const char* pKey, float defaultValue) -> float
        {
            return pKey ? CScriptEngine::Get().GetPlayerPrefs().GetFloat(pKey, defaultValue) : defaultValue;
        };

        g_SceneCallbacks.pfnPrefsSetString = [](const char* pKey, const char* pValue)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetString(pKey, pValue ? pValue : "");
            }
        };

        g_SceneCallbacks.pfnPrefsGetString = [](const char* pKey, const char* pDefaultValue, char* pOutBuffer,
                                                int bufferSize) -> int
        {
            const std::string defaultValue = pDefaultValue ? pDefaultValue : "";
            const std::string value =
                pKey ? CScriptEngine::Get().GetPlayerPrefs().GetString(pKey, defaultValue) : defaultValue;
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", value.c_str());
            }
            return static_cast<int>(value.size());
        };

        g_SceneCallbacks.pfnPrefsHasKey = [](const char* pKey) -> bool
        {
            return pKey && CScriptEngine::Get().GetPlayerPrefs().HasKey(pKey);
        };

        g_SceneCallbacks.pfnPrefsDeleteKey = [](const char* pKey)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().DeleteKey(pKey);
            }
        };

        g_SceneCallbacks.pfnPrefsDeleteAll = []()
        {
            CScriptEngine::Get().GetPlayerPrefs().DeleteAll();
        };

        g_SceneCallbacks.pfnPrefsSave = []() -> bool
        {
            return CScriptEngine::Get().GetPlayerPrefs().Save();
        };

        g_SceneCallbacks.pfnApplicationGetDataPath = [](char* pOutBuffer, int bufferSize) -> int
        {
            const std::string root = CScriptEngine::Get().GetActiveProjectPath();
            const std::string path =
                root.empty() ? std::string() : (fs::path(root) / "resources").lexically_normal().generic_string();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", path.c_str());
            }
            return static_cast<int>(path.size());
        };

        g_SceneCallbacks.pfnApplicationGetSystemLanguage = [](char* pOutBuffer, int bufferSize) -> int
        {
            return CopyToBuffer(quark::CLocalization::GetSystemLanguage().substr(0, 2), pOutBuffer, bufferSize);
        };
    }
} // quark::script
