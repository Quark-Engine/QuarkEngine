#include "scripting/script_engine.h"

#include "component.h"
#include "dynamic_library.h"
#include "engine/asset_paths.h"
#include "engine/audio_system.h"
#include "engine/console_commands.h"
#include "engine/localization.h"
#include "engine/particle_system.h"
#include "engine/physics2d_world.h"
#include "engine/physics_world.h"
#include "engine/profiler.h"
#include "engine/scene_debug_draw.h"
#include "entity.h"
#include "QuarkCore/QuarkCore.hpp"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_animation.h"
#include "scripting/script_build_diagnostics.h"
#include "scripting/script_builder.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_callbacks.h"
#include "scripting/script_component.h"
#include "scripting/script_header_parser.h"
#include "scripting/script_project_layout.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        const char* PhysicsCallbackName(quark::physics::EPhysicsEventType type, bool is2D)
        {
            using quark::physics::EPhysicsEventType;
            switch (type)
            {
                case EPhysicsEventType::COLLISION_ENTER:
                    return is2D ? "OnCollisionEnter2D" : "OnCollisionEnter";
                case EPhysicsEventType::COLLISION_STAY:
                    return is2D ? "OnCollisionStay2D" : "OnCollisionStay";
                case EPhysicsEventType::COLLISION_EXIT:
                    return is2D ? "OnCollisionExit2D" : "OnCollisionExit";
                case EPhysicsEventType::TRIGGER_ENTER:
                    return is2D ? "OnTriggerEnter2D" : "OnTriggerEnter";
                case EPhysicsEventType::TRIGGER_STAY:
                    return is2D ? "OnTriggerStay2D" : "OnTriggerStay";
                case EPhysicsEventType::TRIGGER_EXIT:
                    return is2D ? "OnTriggerExit2D" : "OnTriggerExit";
            }
            return nullptr;
        }

        bool HasRequiredScriptExports(CDynamicLibrary& library)
        {
            using FGetScriptSdkVersion = int (*)();
            const auto pfnGetVersion = reinterpret_cast<FGetScriptSdkVersion>(library.GetSymbol("GetScriptSdkVersion"));
            return library.GetSymbol("SetScriptInputCallbacks") && library.GetSymbol("SetScriptRenderCallbacks") &&
                pfnGetVersion && pfnGetVersion() == SDK_VERSION;
        }
    } // anonymous

    SInputCallbacks g_InputCallbacks;
    STimeCallbacks g_TimeCallbacks;
    SSceneCallbacks g_SceneCallbacks;
    SPhysicsCallbacks g_PhysicsCallbacks;
    SRenderCallbacks g_RenderCallbacks;
    SDebugCallbacks g_DebugCallbacks;

    CScriptEngine::CScriptEngine()
    {
        m_InputMap.ResetToDefaults();
        m_pActiveDll = &m_Dll;
        RegisterInputCallbacks();
        RegisterSceneCallbacks();
        RegisterPhysicsCallbacks();
        RegisterRenderCallbacks();
        RegisterDebugCallbacks();
        RegisterEventCallbacks();
        RegisterCameraCallbacks();
        RegisterApplicationCallbacks();
        RegisterUiCallbacks();
        RegisterParticleCallbacks();
        RegisterSpriteCallbacks();
        RegisterAnimatorCallbacks();
        RegisterAudioCallbacks();
    }

    CScriptEngine& CScriptEngine::Get()
    {
        static CScriptEngine s_Instance;
        return s_Instance;
    }

    CScriptEngine::~CScriptEngine()
    {
        m_CursorLocked = false;
        UnloadScriptDll();
    }

    void CScriptEngine::SetCursorLocked(bool locked)
    {
        m_CursorLocked = locked;
        try
        {
            SDL_Window* pWin = ::GetNativeWindow();
            if (locked)
            {
                if (pWin)
                {
                    SDL_SetWindowRelativeMouseMode(pWin, true);
                    float dummyX = 0.0f, dummyY = 0.0f;
                    SDL_GetRelativeMouseState(&dummyX, &dummyY);
                }
                ::DisableCursor();
                m_DiscardMouseDeltaFrames = 2;
            }
            else
            {
                if (pWin)
                {
                    SDL_SetWindowRelativeMouseMode(pWin, false);
                }
                ::EnableCursor();
                ::ShowCursor();
            }
        }
        catch (...)
        {
        }
    }

    std::string CScriptEngine::GetInputBindingsFilePath() const
    {
        if (m_StandaloneRuntime)
        {
            return (fs::path(GetPersistentDataPath()) / "input_bindings.json").string();
        }
        if (!m_ActiveProjectPath.empty())
        {
            return (fs::path(m_ActiveProjectPath) / "input_bindings.json").string();
        }
        return (fs::current_path() / "input_bindings.json").string();
    }

    bool CScriptEngine::SaveRuntimeInputBindings() const
    {
        return m_InputMap.SaveToFile(GetInputBindingsFilePath());
    }

    bool CScriptEngine::LoadRuntimeInputBindings()
    {
        return m_InputMap.LoadFromFile(GetInputBindingsFilePath());
    }

    bool CScriptEngine::LoadScriptDll(const std::string& dllPath)
    {
        UnloadScriptDll();

        std::string loadTargetPath = dllPath;
        std::error_code ec;
        const fs::path srcDll(dllPath);
        if (fs::is_regular_file(srcDll, ec) && !ec)
        {
            const fs::path hotDir = srcDll.parent_path() / ".script_build" / "hot_reload";
            fs::create_directories(hotDir, ec);
            if (!ec)
            {
                const std::string shadowName = srcDll.stem().string() + "_hot_" + std::to_string(++m_ShadowDllCounter) +
                    srcDll.extension().string();
                const fs::path shadowPath = hotDir / shadowName;
                if (fs::copy_file(srcDll, shadowPath, fs::copy_options::overwrite_existing, ec) && !ec)
                {
                    loadTargetPath = shadowPath.string();
                    m_ShadowDllPath = loadTargetPath;
                }
            }
        }

        if (!m_Dll.Open(loadTargetPath))
        {
            TraceLog(
                LogLevel::Error, "SCRIPT",
                TextFormat("Failed to load script DLL '%s': %s", loadTargetPath.c_str(), m_Dll.GetError().c_str()));
            return false;
        }

        m_LoadedDllPath = dllPath;
        if (!m_StandaloneRuntime)
        {
            m_pScriptDebugInfo =
                std::make_shared<CScriptDebugInfo>(loadTargetPath, dllPath, srcDll.parent_path().string());
            m_ScriptImageBase = CScriptCallGuard::GetImageBase(m_Dll.GetSymbol("SetScriptInputCallbacks"));
        }

        using FSetScriptInputCallbacks = void (*)(const SInputCallbacks*);
        auto pfnSetInput = reinterpret_cast<FSetScriptInputCallbacks>(m_Dll.GetSymbol("SetScriptInputCallbacks"));
        if (pfnSetInput)
        {
            pfnSetInput(&g_InputCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script input callbacks bridge");
        }
        else
        {
            TraceLog(LogLevel::Warn, "SCRIPT", "Script DLL does not export SetScriptInputCallbacks");
        }

        using FSetScriptTimeCallbacks = void (*)(const STimeCallbacks*);
        auto pfnSetTime = reinterpret_cast<FSetScriptTimeCallbacks>(m_Dll.GetSymbol("SetScriptTimeCallbacks"));
        if (pfnSetTime)
        {
            pfnSetTime(&g_TimeCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script time callbacks bridge");
        }

        using FSetScriptSceneCallbacks = void (*)(const SSceneCallbacks*);
        auto pfnSetScene = reinterpret_cast<FSetScriptSceneCallbacks>(m_Dll.GetSymbol("SetScriptSceneCallbacks"));
        if (pfnSetScene)
        {
            pfnSetScene(&g_SceneCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script scene callbacks bridge");
        }

        using FSetScriptPhysicsCallbacks = void (*)(const SPhysicsCallbacks*);
        auto pfnSetPhysics = reinterpret_cast<FSetScriptPhysicsCallbacks>(m_Dll.GetSymbol("SetScriptPhysicsCallbacks"));
        if (pfnSetPhysics)
        {
            pfnSetPhysics(&g_PhysicsCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script physics callbacks bridge");
        }

        using FSetScriptRenderCallbacks = void (*)(const SRenderCallbacks*);
        auto pfnSetRender = reinterpret_cast<FSetScriptRenderCallbacks>(m_Dll.GetSymbol("SetScriptRenderCallbacks"));
        if (pfnSetRender)
        {
            pfnSetRender(&g_RenderCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script render callbacks bridge");
        }

        using FSetScriptDebugCallbacks = void (*)(const SDebugCallbacks*);
        auto pfnSetDebug = reinterpret_cast<FSetScriptDebugCallbacks>(m_Dll.GetSymbol("SetScriptDebugCallbacks"));
        if (pfnSetDebug)
        {
            pfnSetDebug(&g_DebugCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script debug callbacks bridge");
        }

        TraceLog(LogLevel::Info, "SCRIPT", TextFormat("Loaded script DLL '%s'", dllPath.c_str()));
        return true;
    }

    void CScriptEngine::UnloadScriptDll()
    {
        if (m_pActiveDll == &m_Dll)
        {
            m_ImGuiLayer.Unbind();
        }
        if (m_Dll.IsOpen())
        {
            m_Dll.Close();
            m_LoadedDllPath.clear();
            m_pScriptDebugInfo.reset();
            m_ScriptImageBase = 0;
        }
        if (!m_ShadowDllPath.empty())
        {
            std::error_code ec;
            fs::remove(m_ShadowDllPath, ec);
            m_ShadowDllPath.clear();
        }
    }

    bool CScriptEngine::IsDllLoaded() const
    {
        return m_Dll.IsOpen();
    }

    IScript* CScriptEngine::CreateScript(const std::string& scriptName)
    {
        CDynamicLibrary* pDll = m_pActiveDll ? m_pActiveDll : &m_Dll;
        if (pDll->IsOpen())
        {
            std::string symbol = "Create_" + scriptName;
            auto pfnCreate = reinterpret_cast<FScriptCreator>(pDll->GetSymbol(symbol.c_str()));
            if (pfnCreate)
            {
                IScript* pScript = pfnCreate();
                m_ScriptNames[pScript] = scriptName;
                return pScript;
            }
        }

        IScript* pScript = CScriptRegistry::Get().Create(scriptName);
        if (pScript)
        {
            m_ScriptNames[pScript] = scriptName;
        }
        return pScript;
    }

    const std::string& CScriptEngine::GetScriptName(const IScript* pScript) const
    {
        static const std::string s_Unknown = "Script";
        const auto it = m_ScriptNames.find(pScript);
        return it != m_ScriptNames.end() ? it->second : s_Unknown;
    }

    bool CScriptEngine::CreateEntityScript(CEntity& entity)
    {
        CScriptComponent* pScriptComp = entity.GetScriptComponent();
        if (!pScriptComp || pScriptComp->m_ScriptName.empty())
        {
            return false;
        }
        IScript* pInstance = CreateScript(pScriptComp->m_ScriptName);
        if (!pInstance)
        {
            LogMessage(EScriptLogLevel::WARNING,
                       "Script '" + pScriptComp->m_ScriptName + "' on '" + entity.m_Name + "' could not be created");
            return false;
        }
        pScriptComp->m_pInstance = pInstance;
        CTransformComponent* pTransform = entity.GetTransformComponent();
        Vec3* pPosition = pTransform ? &pTransform->m_Position : nullptr;
        Vec3* pRotation = pTransform ? &pTransform->m_Rotation : nullptr;
        Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
        bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;
        pScriptComp->m_pScriptEntity =
            std::make_unique<CScriptEntity>(&entity, pPosition, pRotation, pScale, pHasOverride);
        pInstance->m_Entity = pScriptComp->m_pScriptEntity.get();
        ApplyScriptFields(*pScriptComp);
        CScriptCallGuard::Run(pInstance, "OnCreate",
                              [&]()
                              {
                                  pInstance->OnCreate();
                              });
        return true;
    }

    void CScriptEngine::StartEntityScript(const CEntity& entity)
    {
        const CScriptComponent* pScriptComp = entity.GetScriptComponent();
        if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
        {
            return;
        }
        IScript* pInstance = pScriptComp->m_pInstance;
        CScriptCallGuard::Run(pInstance, "OnStart",
                              [&]()
                              {
                                  pInstance->OnStart();
                              });
    }

    void CScriptEngine::StartEntityScripts(CScene& scene, size_t firstIndex, size_t lastIndex)
    {
        for (size_t i = firstIndex; i < lastIndex && i < scene.m_vEntities.size(); ++i)
        {
            CTransformComponent* pTransform = scene.m_vEntities[i].GetTransformComponent();
            if (pTransform && scene.m_vEntities[i].GetScriptComponent())
            {
                pTransform->ClearLocalMatrixOverride();
            }
            CreateEntityScript(scene.m_vEntities[i]);
        }
        for (size_t i = firstIndex; i < lastIndex && i < scene.m_vEntities.size(); ++i)
        {
            StartEntityScript(scene.m_vEntities[i]);
        }
    }

    void CScriptEngine::DestroyScript(const std::string& scriptName, IScript* pScript)
    {
        if (!pScript)
        {
            return;
        }
        m_Timers.CancelOwner(pScript);
        m_Timers.ForgetOwner(pScript);
        m_Events.UnsubscribeOwner(pScript);
        m_Tweens.KillOwner(pScript);
        m_UiClicks.RemoveOwner(pScript);
        quark::CConsoleCommands::Get().RemoveOwner(pScript);
        m_PendingDestroyScripts.erase(pScript);
        if (m_pCurrentScript == pScript)
        {
            m_pCurrentScript = nullptr;
        }

        CDynamicLibrary* pDll = m_pActiveDll ? m_pActiveDll : &m_Dll;
        if (pDll->IsOpen())
        {
            std::string symbol = "Destroy_" + scriptName;
            auto pfnDestroy = reinterpret_cast<FScriptDestroyer>(pDll->GetSymbol(symbol.c_str()));
            if (pfnDestroy)
            {
                CScriptCallGuard::Run(pScript, "destructor",
                                      [&]()
                                      {
                                          pfnDestroy(pScript);
                                      });
                m_ScriptNames.erase(pScript);
                return;
            }
        }

        m_ScriptNames.erase(pScript);
        CScriptRegistry::Get().Destroy(scriptName, pScript);
    }

    void CScriptEngine::ApplyScriptFields(CScriptComponent& scriptComponent)
    {
        scriptComponent.ApplyFieldsToInstance();
        IScript* pInstance = scriptComponent.m_pInstance;
        if (!pInstance)
        {
            return;
        }
        for (const SScriptField& field : scriptComponent.m_vFields)
        {
            bool listed = false;
            switch (field.m_Type)
            {
                case EScriptFieldType::FLOAT:
                {
                    float value = 0.0f;
                    listed = pInstance->GetPropertyFloat(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::INT:
                {
                    int value = 0;
                    listed = pInstance->GetPropertyInt(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::BOOL:
                {
                    bool value = false;
                    listed = pInstance->GetPropertyBool(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::VEC3:
                {
                    Vec3 value{};
                    listed = pInstance->GetPropertyVec3(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::STRING:
                {
                    std::string value;
                    listed = pInstance->GetPropertyString(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::COLOR:
                {
                    Color value{};
                    listed = pInstance->GetPropertyColor(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::ENTITY_REF:
                {
                    SEntityRef value{};
                    listed = pInstance->GetPropertyEntityRef(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::ASSET_REF:
                {
                    SAssetRef value{};
                    listed = pInstance->GetPropertyAssetRef(field.m_Name, value);
                    break;
                }
            }
            if (listed)
            {
                continue;
            }
            const std::string key = scriptComponent.m_ScriptName + "::" + field.m_Name;
            if (!m_WarnedUnlistedFields.insert(key).second)
            {
                continue;
            }
            LogMessage(EScriptLogLevel::WARNING,
                       "Field '" + field.m_Name + "' of '" + scriptComponent.m_ScriptName +
                           "' is not listed in QUARK_PROPERTIES; the inspector value is written by a guessed "
                           "memory offset and may not reach the field");
        }
    }

    void CScriptEngine::StartPlay(CScene& scene, const std::string& projectPath, CDynamicLibrary* pExternalDll,
                                  const std::string& activeScenePath, FSceneLoadedCallback onSceneLoaded,
                                  CScriptSceneLoader::FRestoreEntity restoreEntity)
    {
        if (m_IsPlaying)
        {
            return;
        }

        const bool hasPreloadedDll = (pExternalDll && pExternalDll->IsOpen()) || m_Dll.IsOpen();
        if (!hasPreloadedDll)
        {
            RefreshAvailableScripts(projectPath);
        }

        std::string gameName = fs::path(projectPath).filename().string();
        if (gameName.empty())
        {
            gameName = "Game";
        }

        m_Clock.m_TimeScale = 1.0f;
        m_Clock.m_DeltaTime = SScriptClock::DEFAULT_DELTA_TIME;
        m_Clock.m_FixedDeltaTime = m_ConfiguredFixedTimestep;
        m_Clock.m_AccumulatedTime = 0.0;
        m_DiscardMouseDeltaFrames = 2;
        m_WarnedUnlistedFields.clear();
        m_EntityWrappers.Reset();
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
        m_pCurrentScript = nullptr;
        for (CEntity& entity : scene.m_vEntities)
        {
            if (CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>())
            {
                pAnimator->ResetRuntime();
                pAnimator->m_Previewing = false;
            }
        }
        m_Timers.Clear();
        m_Events.Reset();
        m_UiClicks.Reset();
        quark::CConsoleCommands::Get().RemoveScriptEntries();
        m_Tweens.Clear();
        m_ShownWarnings.clear();
        ClearDebugDraw();
        m_QuitRequested = false;
        m_RequestedWindowMode = EWindowMode::WINDOWED;
        m_vPendingSceneRequests.clear();
        m_SceneLoader.Clear();
        m_vAdditiveScenes.clear();
        m_DontDestroyEntityIds.clear();
        m_PersistentData.Clear();
        m_OnSceneLoaded = std::move(onSceneLoaded);
        m_RestoreEntity = std::move(restoreEntity);
        m_PhysicsWorld.Reset();
        m_PhysicsWorld.SetLayerSettings(m_PhysicsLayers);
        m_PhysicsWorld2D.Reset();
        m_PhysicsWorld2D.SetLayerSettings(m_PhysicsLayers);
        quark::CParticleSystem::Get().StopAll(scene);
        for (auto& entity : scene.m_vEntities)
        {
            if (CRigidbodyComponent* pBody = entity.GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }
        m_pActiveScene = &scene;
        m_ActiveProjectPath = projectPath;
        if (!projectPath.empty())
        {
            quark::CAssetPaths::Get().SetProjectRoot(projectPath);
        }
        quark::CLocalization::Get().ReloadIfChanged();
        m_LanguageBeforePlay = quark::CLocalization::Get().GetLanguage();
        if (!activeScenePath.empty())
        {
            UpdateActiveSceneIdentity(activeScenePath);
        }
        else if (!projectPath.empty())
        {
            const std::string defaultScene = ResolveSceneFilePath("scene.json");
            UpdateActiveSceneIdentity(defaultScene.empty() ? "scene.json" : defaultScene);
        }
        else
        {
            m_ActiveScenePath.clear();
            m_ActiveSceneName.clear();
        }
        m_FixedAccumulator = 0.0f;
        m_InUpdatePlay = false;
        if (!m_StandaloneRuntime)
        {
            CScriptCallGuard::InstallFaultHandlers();
        }

        if (pExternalDll && pExternalDll->IsOpen())
        {
            m_pActiveDll = pExternalDll;
            using FSetScriptInputCallbacks = void (*)(const SInputCallbacks*);
            auto pfnSetInput =
                reinterpret_cast<FSetScriptInputCallbacks>(m_pActiveDll->GetSymbol("SetScriptInputCallbacks"));
            if (pfnSetInput)
            {
                pfnSetInput(&g_InputCallbacks);
            }
            using FSetScriptTimeCallbacks = void (*)(const STimeCallbacks*);
            auto pfnSetTime =
                reinterpret_cast<FSetScriptTimeCallbacks>(m_pActiveDll->GetSymbol("SetScriptTimeCallbacks"));
            if (pfnSetTime)
            {
                pfnSetTime(&g_TimeCallbacks);
            }
            using FSetScriptSceneCallbacks = void (*)(const SSceneCallbacks*);
            auto pfnSetScene =
                reinterpret_cast<FSetScriptSceneCallbacks>(m_pActiveDll->GetSymbol("SetScriptSceneCallbacks"));
            if (pfnSetScene)
            {
                pfnSetScene(&g_SceneCallbacks);
            }
            using FSetScriptPhysicsCallbacks = void (*)(const SPhysicsCallbacks*);
            auto pfnSetPhysics =
                reinterpret_cast<FSetScriptPhysicsCallbacks>(m_pActiveDll->GetSymbol("SetScriptPhysicsCallbacks"));
            if (pfnSetPhysics)
            {
                pfnSetPhysics(&g_PhysicsCallbacks);
            }
            using FSetScriptRenderCallbacks = void (*)(const SRenderCallbacks*);
            auto pfnSetRender =
                reinterpret_cast<FSetScriptRenderCallbacks>(m_pActiveDll->GetSymbol("SetScriptRenderCallbacks"));
            if (pfnSetRender)
            {
                pfnSetRender(&g_RenderCallbacks);
            }
            using FSetScriptDebugCallbacks = void (*)(const SDebugCallbacks*);
            auto pfnSetDebug =
                reinterpret_cast<FSetScriptDebugCallbacks>(m_pActiveDll->GetSymbol("SetScriptDebugCallbacks"));
            if (pfnSetDebug)
            {
                pfnSetDebug(&g_DebugCallbacks);
            }
        }
        else if (m_Dll.IsOpen())
        {
            m_pActiveDll = &m_Dll;
        }
        else
        {
            m_pActiveDll = &m_Dll;
            const std::string libExt = CScriptBuilder::GetLibraryExtension();
            const fs::path primaryDllPath = fs::path(projectPath) / ("GameScripts" + libExt);
            const fs::path namedDllPath = fs::path(projectPath) / (gameName + libExt);
            std::error_code ec;

            std::vector<fs::path> vSearchPaths;
            auto addSearchDir = [&](const fs::path& dir)
            {
                for (const auto& name : CScriptBuilder::GetLibraryFileNames("GameScripts"))
                {
                    vSearchPaths.push_back(dir / name);
                }
                for (const auto& name : CScriptBuilder::GetLibraryFileNames(gameName))
                {
                    vSearchPaths.push_back(dir / name);
                }
            };

            addSearchDir(fs::path(projectPath));
            addSearchDir(CScriptBuilder::GetExecutableDirectory());
            addSearchDir(fs::path(projectPath) / "Debug");
            addSearchDir(fs::path(projectPath) / "Release");
            addSearchDir(fs::path(projectPath) / "Build" / gameName);
            addSearchDir(fs::current_path());

            const bool isStandaloneRuntime = fs::exists(fs::path(projectPath) / "__settings") ||
                (fs::path(projectPath).filename().string().rfind("QuarkRuntime-", 0) == 0);

            bool needsBuild = false;
            if (!isStandaloneRuntime &&
                (!CScriptBuilder::HasMatchingCompilerAbi(projectPath) || CScriptBuilder::IsReleaseBuild(projectPath)))
            {
                needsBuild = true;
            }
            fs::path activeDllPath;
            for (const auto& path : vSearchPaths)
            {
                if (fs::is_regular_file(path, ec))
                {
                    activeDllPath = path;
                    break;
                }
            }

            if (activeDllPath.empty())
            {
                if (!isStandaloneRuntime)
                {
                    needsBuild = true;
                }
                else
                {
                    TraceLog(LogLevel::Warn, "SCRIPT", "Standalone runtime: no script DLL found in search paths");
                }
            }
            else if (!isStandaloneRuntime)
            {
                auto dllWriteTime = fs::last_write_time(activeDllPath, ec);
                if (!ec)
                {
                    for (fs::recursive_directory_iterator
                             iterator(fs::path(projectPath), fs::directory_options::skip_permission_denied, ec),
                         end;
                         !ec && iterator != end; iterator.increment(ec))
                    {
                        const fs::directory_entry& entry = *iterator;
                        if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
                        {
                            iterator.disable_recursion_pending();
                            continue;
                        }
                        if (ec || !entry.is_regular_file(ec))
                        {
                            ec.clear();
                            continue;
                        }
                        const std::string ext = entry.path().extension().string();
                        if (ext == ".cpp" || ext == ".hpp" || ext == ".h")
                        {
                            if (fs::last_write_time(entry.path(), ec) > dllWriteTime)
                            {
                                needsBuild = true;
                                break;
                            }
                        }
                    }
                }
            }

            bool loaded = false;
            if (!needsBuild && !activeDllPath.empty())
            {
                if (LoadScriptDll(activeDllPath.string()))
                {
                    if (HasRequiredScriptExports(m_Dll))
                    {
                        loaded = true;
                    }
                    else if (!isStandaloneRuntime)
                    {
                        UnloadScriptDll();
                        needsBuild = true;
                    }
                    else
                    {
                        loaded = true;
                    }
                }
            }

            if (!loaded && needsBuild && !isStandaloneRuntime)
            {
                std::string buildError;
                std::error_code removeEc;
                fs::remove(primaryDllPath, removeEc);
                fs::remove(namedDllPath, removeEc);

                if (CScriptBuilder::Build(projectPath, gameName, buildError))
                {
                    if (!fs::is_regular_file(primaryDllPath, ec))
                    {
                        TraceLog(LogLevel::Error, "SCRIPT",
                                 "Script build succeeded but GameScripts.dll was not installed in the project");
                    }
                    else if (LoadScriptDll(primaryDllPath.string()))
                    {
                        if (HasRequiredScriptExports(m_Dll))
                        {
                            loaded = true;
                        }
                        else
                        {
                            UnloadScriptDll();
                            TraceLog(LogLevel::Error, "SCRIPT",
                                     "Freshly built script DLL is missing required callback exports");
                        }
                    }
                }
                else
                {
                    LogBuildErrors("Failed to build the scripts of '" + gameName + "'", buildError);
                }
            }
        }

        if (m_pActiveDll)
        {
            m_ImGuiLayer.Bind(*m_pActiveDll);
        }

        const size_t sceneEntityCount = scene.m_vEntities.size();
        StartEntityScripts(scene, 0, sceneEntityCount);

        FlushPendingDestroys(scene);
        m_IsPlaying = true;
    }

    void CScriptEngine::BeginImGuiFrame(const SScriptImGuiFrame& frame)
    {
        if (!m_IsPlaying)
        {
            return;
        }
        SScriptImGuiFrame activeFrame = frame;
        activeFrame.m_InputEnabled = frame.m_InputEnabled && m_ImGuiEnabled;
        m_ImGuiLayer.BeginFrame(activeFrame, static_cast<float>(GetFrameTime()));
    }

    void CScriptEngine::RenderImGui()
    {
        if (!m_IsPlaying || !m_ImGuiLayer.IsFrameOpen())
        {
            return;
        }
        if (!m_ImGuiEnabled)
        {
            m_ImGuiLayer.EndFrame();
            return;
        }
        if (m_pActiveScene)
        {
            CScene& scene = *m_pActiveScene;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnImGui",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnImGui();
                                          });
                }
            }
        }
        m_ImGuiLayer.Render();
    }

    void CScriptEngine::UpdatePlay(CScene& scene, float deltaTime)
    {
        if (!m_IsPlaying)
        {
            return;
        }

        const SProfilerScope profilerScope("Game Update", EProfilerCategory::OTHERS);
        m_pActiveScene = &scene;
        m_InUpdatePlay = true;
        m_Timers.BeginFrame();
        deltaTime = std::clamp(std::isfinite(deltaTime) ? deltaTime : 0.0f, 0.0f, 0.1f);
        m_Clock.m_DeltaTime = deltaTime;
        const float scaledDelta = deltaTime * m_Clock.m_TimeScale;
        m_Clock.m_AccumulatedTime += static_cast<double>(scaledDelta);

        const float fixedStep = std::max(0.001f, m_Clock.m_FixedDeltaTime);
        m_PhysicsWorld.SyncBeforeFixedSteps(scene);
        m_PhysicsWorld2D.SyncBeforeFixedSteps(scene);
        int fixedIterations = 0;
        constexpr int MAX_FIXED_STEPS_PER_FRAME = 8;
        m_FixedAccumulator =
            std::min(m_FixedAccumulator + scaledDelta, fixedStep * static_cast<float>(MAX_FIXED_STEPS_PER_FRAME));
        while (m_FixedAccumulator >= fixedStep && fixedIterations < MAX_FIXED_STEPS_PER_FRAME)
        {
            m_FixedAccumulator -= fixedStep;
            ++fixedIterations;
            const SProfilerScope fixedScope("Fixed Update", EProfilerCategory::OTHERS);
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnFixedUpdate",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnFixedUpdate(fixedStep);
                                          });
                }
            }
            UpdateAnimators(scene, fixedStep, EAnimatorUpdateMode::ANIMATE_PHYSICS);

            std::vector<quark::physics::SPhysicsEvent> vPhysicsEvents;
            {
                const SProfilerScope physicsScope("Physics 3D", EProfilerCategory::PHYSICS);
                m_PhysicsWorld.Step(scene, fixedStep, vPhysicsEvents);
            }

            const auto dispatchToEntity =
                [&](int targetId, int otherId, const quark::physics::SPhysicsEvent& ev, const Vec3& normalForTarget)
            {
                const int targetIdx = scene.FindEntityIndexById(targetId);
                const int otherIdx = scene.FindEntityIndexById(otherId);
                if (targetIdx < 0 || otherIdx < 0 || IsEntityPendingDestroy(targetId) ||
                    IsEntityPendingDestroy(otherId))
                {
                    return;
                }
                CEntity& targetEntity = scene.m_vEntities[static_cast<size_t>(targetIdx)];
                CScriptComponent* pScriptComp = targetEntity.GetScriptComponent();
                if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
                {
                    return;
                }
                CScriptEntity* pOtherWrapper =
                    m_EntityWrappers.Acquire(scene.m_vEntities[static_cast<size_t>(otherIdx)]);
                if (!pOtherWrapper)
                {
                    return;
                }

                using quark::physics::EPhysicsEventType;
                CScriptCallGuard::Run(pScriptComp->m_pInstance, PhysicsCallbackName(ev.m_Type, false),
                                      [&]()
                                      {
                                          switch (ev.m_Type)
                                          {
                                              case EPhysicsEventType::COLLISION_ENTER:
                                                  pScriptComp->m_pInstance->OnCollisionEnter(
                                                      { pOtherWrapper, ev.m_Point, normalForTarget, ev.m_Penetration });
                                                  break;
                                              case EPhysicsEventType::COLLISION_STAY:
                                                  pScriptComp->m_pInstance->OnCollisionStay(
                                                      { pOtherWrapper, ev.m_Point, normalForTarget, ev.m_Penetration });
                                                  break;
                                              case EPhysicsEventType::COLLISION_EXIT:
                                                  pScriptComp->m_pInstance->OnCollisionExit(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_ENTER:
                                                  pScriptComp->m_pInstance->OnTriggerEnter(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_STAY:
                                                  pScriptComp->m_pInstance->OnTriggerStay(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_EXIT:
                                                  pScriptComp->m_pInstance->OnTriggerExit(pOtherWrapper);
                                                  break;
                                          }
                                      });
            };

            for (const quark::physics::SPhysicsEvent& ev : vPhysicsEvents)
            {
                dispatchToEntity(ev.m_EntityA, ev.m_EntityB, ev, ev.m_Normal * -1.0f);
                dispatchToEntity(ev.m_EntityB, ev.m_EntityA, ev, ev.m_Normal);
            }

            std::vector<quark::physics2d::SPhysicsEvent> vPhysicsEvents2D;
            {
                const SProfilerScope physicsScope("Physics 2D", EProfilerCategory::PHYSICS);
                m_PhysicsWorld2D.Step(scene, fixedStep, vPhysicsEvents2D);
            }
            DispatchPhysicsEvents2D(scene, vPhysicsEvents2D);
        }

        const float interpAlpha = std::clamp(m_FixedAccumulator / fixedStep, 0.0f, 1.0f);
        m_PhysicsWorld.ApplyInterpolation(scene, interpAlpha, m_FixedAccumulator);
        m_PhysicsWorld2D.ApplyInterpolation(scene, interpAlpha, m_FixedAccumulator);

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnUpdate",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnUpdate(scaledDelta);
                                      });
            }
        }

        UpdateAnimators(scene, scaledDelta, EAnimatorUpdateMode::NORMAL);
        UpdateAnimators(scene, deltaTime, EAnimatorUpdateMode::UNSCALED_TIME);

        {
            const SProfilerScope timersScope("Timers and Tweens", EProfilerCategory::SCRIPTS);
            const auto fnIsAlive = [this](IScript* pOwner)
            {
                return IsScriptAlive(pOwner);
            };
            m_Timers.Update(scaledDelta, deltaTime, fnIsAlive);
            m_Tweens.Update(scaledDelta, deltaTime, fnIsAlive);
        }
        UpdateDebugDraw(deltaTime);

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnLateUpdate",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnLateUpdate(scaledDelta);
                                      });
            }
        }

        m_InUpdatePlay = false;
        if (m_DiscardMouseDeltaFrames > 0)
        {
            --m_DiscardMouseDeltaFrames;
        }
        {
            const SProfilerScope audioScope("Audio", EProfilerCategory::OTHERS);
            quark::CAudioSystem::Get().Update(scene, deltaTime);
        }
        {
            const SProfilerScope particlesScope("Particles", EProfilerCategory::OTHERS);
            quark::CParticleSystem::Get().Update(scene, m_PhysicsWorld.GetGravity(), scaledDelta);
        }
        FlushPendingDestroys(scene);
        FlushPendingSceneLoad(scene);
        scene.BumpTransformRevision();
    }

    void CScriptEngine::DispatchPhysicsEvents2D(CScene& scene,
                                                const std::vector<quark::physics2d::SPhysicsEvent>& vEvents)
    {
        const auto dispatch = [&](int targetId, int otherId, const quark::physics2d::SPhysicsEvent& event, float side)
        {
            const int targetIndex = scene.FindEntityIndexById(targetId);
            const int otherIndex = scene.FindEntityIndexById(otherId);
            if (targetIndex < 0 || otherIndex < 0 || IsEntityPendingDestroy(targetId) ||
                IsEntityPendingDestroy(otherId))
            {
                return;
            }
            const CScriptComponent* pScript = scene.m_vEntities[static_cast<size_t>(targetIndex)].GetScriptComponent();
            if (!pScript || !pScript->m_pInstance || !pScript->m_Enabled)
            {
                return;
            }
            CScriptEntity* pOther = m_EntityWrappers.Acquire(scene.m_vEntities[static_cast<size_t>(otherIndex)]);
            if (!pOther)
            {
                return;
            }
            IScript& script = *pScript->m_pInstance;
            const SCollisionInfo2D collision = { pOther, event.m_Point, event.m_Normal * side,
                                                 event.m_RelativeVelocity * -side, event.m_Impulse };
            CScriptCallGuard::Run(&script, PhysicsCallbackName(event.m_Type, true),
                                  [&]()
                                  {
                                      using quark::physics::EPhysicsEventType;
                                      switch (event.m_Type)
                                      {
                                          case EPhysicsEventType::COLLISION_ENTER:
                                              script.OnCollisionEnter2D(collision);
                                              break;
                                          case EPhysicsEventType::COLLISION_STAY:
                                              script.OnCollisionStay2D(collision);
                                              break;
                                          case EPhysicsEventType::COLLISION_EXIT:
                                              script.OnCollisionExit2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_ENTER:
                                              script.OnTriggerEnter2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_STAY:
                                              script.OnTriggerStay2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_EXIT:
                                              script.OnTriggerExit2D(pOther);
                                              break;
                                      }
                                  });
        };
        for (const quark::physics2d::SPhysicsEvent& event : vEvents)
        {
            dispatch(event.m_EntityA, event.m_EntityB, event, -1.0f);
            if (event.m_BodyA != event.m_EntityA)
            {
                dispatch(event.m_BodyA, event.m_EntityB, event, -1.0f);
            }
            dispatch(event.m_EntityB, event.m_EntityA, event, 1.0f);
            if (event.m_BodyB != event.m_EntityB)
            {
                dispatch(event.m_BodyB, event.m_EntityA, event, 1.0f);
            }
        }
    }

    void CScriptEngine::StopPlay(CScene& scene)
    {
        if (!m_IsPlaying)
        {
            return;
        }

        for (auto& entity : scene.m_vEntities)
        {
            CScriptComponent* pScriptComp = entity.GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnDestroy",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnDestroy();
                                      });
                DestroyScript(pScriptComp->m_ScriptName, pScriptComp->m_pInstance);
                pScriptComp->m_pInstance = nullptr;
                pScriptComp->m_pScriptEntity.reset();
            }
        }

        CScriptCallGuard::RemoveFaultHandlers();
        m_ImGuiLayer.Unbind();
        quark::CLocalization::Get().SetLanguage(m_LanguageBeforePlay);
        SetCursorLocked(false);
        quark::CAudioSystem::Get().StopAll(scene);
        quark::CParticleSystem::Get().StopAll(scene);
        m_PhysicsWorld.Reset();
        m_PhysicsWorld2D.Reset();
        for (auto& entity : scene.m_vEntities)
        {
            if (CRigidbodyComponent* pBody = entity.GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }
        m_Clock.m_TimeScale = 1.0f;
        m_DiscardMouseDeltaFrames = 0;
        m_EntityWrappers.Reset();
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
        m_pCurrentScript = nullptr;
        m_Timers.Clear();
        m_Events.Clear();
        m_UiClicks.Clear();
        quark::CConsoleCommands::Get().RemoveScriptEntries();
        m_Tweens.Clear();
        m_ShownWarnings.clear();
        ClearDebugDraw();
        m_QuitRequested = false;
        m_RequestedWindowMode = EWindowMode::WINDOWED;
        m_PlayerPrefs.Save();
        m_vPendingSceneRequests.clear();
        m_SceneLoader.Clear();
        m_vAdditiveScenes.clear();
        m_DontDestroyEntityIds.clear();
        m_PersistentData.Clear();
        m_OnSceneLoaded = nullptr;
        m_RestoreEntity = nullptr;
        m_InUpdatePlay = false;
        m_pActiveScene = nullptr;
        m_FixedAccumulator = 0.0f;

        UnloadScriptDll();
        m_pActiveDll = &m_Dll;
        m_IsPlaying = false;
    }

    void CScriptEngine::FillLogContext(SScriptLogEntry& entry) const
    {
        if (m_pCurrentCallback)
        {
            entry.m_Callback = m_pCurrentCallback;
        }
        if (!m_pCurrentScript || !m_pCurrentScript->m_Entity)
        {
            return;
        }
        const CEntity* pEntity = m_pCurrentScript->m_Entity->GetRawEntity();
        if (!pEntity)
        {
            return;
        }
        entry.m_EntityId = pEntity->m_Id;
        entry.m_EntityName = pEntity->m_Name;
        if (const CScriptComponent* pScript = pEntity->GetScriptComponent())
        {
            entry.m_ScriptName = pScript->m_ScriptName;
        }
    }

    void CScriptEngine::LogMessage(EScriptLogLevel level, const std::string& message, bool emitToTraceLog)
    {
        SScriptLogEntry entry;
        entry.m_Level = level;
        entry.m_Message = message;
        FillLogContext(entry);
        AddLogEntry(std::move(entry), emitToTraceLog);
    }

    std::shared_ptr<CScriptStackTrace>
    CScriptEngine::MakeStackTrace(const std::vector<std::uintptr_t>& vAddresses) const
    {
        if (!m_pScriptDebugInfo || m_ScriptImageBase == 0)
        {
            return nullptr;
        }
        std::vector<std::uint64_t> vOffsets;
        for (const std::uintptr_t address : vAddresses)
        {
            if (CScriptCallGuard::GetImageBase(reinterpret_cast<const void*>(address)) == m_ScriptImageBase)
            {
                vOffsets.push_back(address - m_ScriptImageBase);
            }
        }
        return vOffsets.empty() ? nullptr
                                : std::make_shared<CScriptStackTrace>(m_pScriptDebugInfo, std::move(vOffsets));
    }

    void CScriptEngine::DisableFailedScript(IScript* pScript)
    {
        if (!pScript)
        {
            return;
        }
        if (m_pActiveScene)
        {
            for (CEntity& entity : m_pActiveScene->m_vEntities)
            {
                CScriptComponent* pScriptComp = entity.GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance == pScript)
                {
                    pScriptComp->m_Enabled = false;
                }
            }
        }
        m_Timers.CancelOwner(pScript);
        m_Timers.StopCoroutines(pScript);
        m_Events.UnsubscribeOwner(pScript);
        m_Tweens.KillOwner(pScript);
        m_UiClicks.RemoveOwner(pScript);
    }

    void CScriptEngine::HandleScriptFailure(IScript* pScript, const SScriptFailure& failure)
    {
        SScriptLogEntry entry;
        entry.m_Level = EScriptLogLevel::ERR;
        entry.m_Message = failure.m_Message;
        if (m_pCurrentCallback)
        {
            entry.m_Message += std::string(" in ") + m_pCurrentCallback;
        }
        if (const std::shared_ptr<CScriptStackTrace> pTrace = MakeStackTrace(failure.m_vAddresses))
        {
            for (const SScriptStackFrame& frame : pTrace->GetFrames())
            {
                if (frame.m_Line > 0)
                {
                    entry.m_SourceFile = frame.m_File;
                    entry.m_SourceLine = frame.m_Line;
                    break;
                }
            }
            const std::string stackText = pTrace->Format();
            if (!stackText.empty())
            {
                entry.m_Message += '\n' + stackText;
            }
        }
        FillLogContext(entry);
        if (failure.m_Kind == EScriptFailureKind::FAULT)
        {
            entry.m_Message += "\nThe script is disabled until Play mode restarts.";
            DisableFailedScript(pScript);
        }
        AddLogEntry(std::move(entry), true);
    }

    void CScriptEngine::LogBuildErrors(const std::string& summary, const std::string& buildOutput)
    {
        const std::vector<SScriptBuildDiagnostic> vDiagnostics = CScriptBuildDiagnostics::Parse(buildOutput);
        if (!CScriptBuildDiagnostics::HasErrors(vDiagnostics))
        {
            LogMessage(EScriptLogLevel::ERR, summary + ": " + buildOutput);
            return;
        }
        LogMessage(EScriptLogLevel::ERR, summary);
        for (const SScriptBuildDiagnostic& diagnostic : vDiagnostics)
        {
            SScriptLogEntry entry;
            entry.m_Level = diagnostic.m_IsError ? EScriptLogLevel::ERR : EScriptLogLevel::WARNING;
            entry.m_SourceFile = diagnostic.m_File;
            entry.m_SourceLine = diagnostic.m_Line;
            if (!diagnostic.m_File.empty() && diagnostic.m_Line > 0)
            {
                entry.m_Message =
                    fs::path(diagnostic.m_File).filename().string() + ":" + std::to_string(diagnostic.m_Line) + ": ";
            }
            entry.m_Message += diagnostic.m_Message;
            AddLogEntry(std::move(entry), true);
        }
    }

    void CScriptEngine::LogMessageAt(EScriptLogLevel level, const std::string& message, const char* pSourceFile,
                                     int sourceLine)
    {
        SScriptLogEntry entry;
        entry.m_Level = level;
        entry.m_Message = message;
        if (pSourceFile)
        {
            entry.m_SourceFile = pSourceFile;
            entry.m_SourceLine = sourceLine;
        }
        if (level == EScriptLogLevel::ERR && m_pScriptDebugInfo)
        {
            entry.m_pStackTrace = MakeStackTrace(CScriptCallGuard::CaptureStack());
            if (entry.m_pStackTrace && pSourceFile)
            {
                entry.m_pStackTrace->SetCallSite(entry.m_SourceFile, sourceLine);
            }
        }
        FillLogContext(entry);
        AddLogEntry(std::move(entry), true);
    }

    void CScriptEngine::RefreshAvailableScripts(const std::string& projectPath)
    {
        m_vAvailableScripts = CScriptHeaderParser::ScanProjectScripts(projectPath);
    }

    std::string CScriptEngine::FindScriptHeaderPath(const std::string& scriptName) const
    {
        for (const auto& info : m_vAvailableScripts)
        {
            if (info.m_ClassName == scriptName)
            {
                return info.m_HeaderPath;
            }
        }
        return "";
    }

    void CScriptEngine::SetPhysicsSettings(const Vec3& gravity, float fixedTimestep)
    {
        m_PhysicsWorld.SetGravity(gravity);
        m_PhysicsWorld2D.SetGravity({ gravity.x, gravity.y });
        m_ConfiguredFixedTimestep = std::clamp(fixedTimestep, 0.002f, 0.1f);
        m_Clock.m_FixedDeltaTime = m_ConfiguredFixedTimestep;
    }

    void CScriptEngine::SetPhysicsLayers(const quark::physics::SPhysicsLayerSettings& layers)
    {
        m_PhysicsLayers = layers;
        m_PhysicsWorld.SetLayerSettings(layers);
        m_PhysicsWorld2D.SetLayerSettings(layers);
    }

    void CScriptEngine::AddDebugDrawShape(const quark::SSceneDebugShape& shape)
    {
        if (!m_DebugDraw.Add(shape))
        {
            WarnOnce("Too many debug shapes; some of them are not drawn");
        }
    }

    void CScriptEngine::AddDebugDrawText(const quark::SSceneDebugText& text)
    {
        m_DebugDraw.AddText(text);
    }

    void CScriptEngine::RenderDebugTexts(const Camera3D& camera, int targetWidth, int targetHeight)
    {
        m_DebugDraw.RenderTexts(camera, targetWidth, targetHeight);
    }

    void CScriptEngine::WarnOnce(const std::string& message)
    {
        constexpr size_t MAX_WARNINGS = 200;
        if (m_ShownWarnings.size() < MAX_WARNINGS && m_ShownWarnings.insert(message).second)
        {
            LogMessage(EScriptLogLevel::WARNING, message);
        }
    }

    void CScriptEngine::ClearDebugDraw()
    {
        m_DebugDraw.Clear();
    }

    void CScriptEngine::UpdateDebugDraw(float deltaTime)
    {
        m_DebugDraw.Tick(deltaTime);
    }

    void CScriptEngine::RenderDebugDraw()
    {
        m_DebugDraw.Render();
    }

    CPlayerPrefs& CScriptEngine::GetPlayerPrefs()
    {
        const std::string locationKey = m_PersistentDataPathOverride + "|" + m_ProductName + "|" + m_ActiveProjectPath;
        if (!m_PlayerPrefs.IsOpen() || locationKey != m_PlayerPrefsLocationKey)
        {
            m_PlayerPrefs.Open((fs::path(GetPersistentDataPath()) / "playerprefs.json").generic_string());
            m_PlayerPrefsLocationKey = locationKey;
        }
        return m_PlayerPrefs;
    }

    void CScriptEngine::SetRuntimeHost(bool standalone, const std::string& productName)
    {
        m_StandaloneRuntime = standalone;
        m_ProductName = productName;
    }

    void CScriptEngine::SetDisplaySettings(int targetFrameRate, bool vsyncEnabled)
    {
        m_TargetFrameRate = std::max(0, targetFrameRate);
        m_VSyncEnabled = vsyncEnabled;
    }

    void CScriptEngine::SetTargetFrameRate(int targetFrameRate)
    {
        m_TargetFrameRate = std::max(0, targetFrameRate);
        if (m_StandaloneRuntime)
        {
            ::SetTargetFPS(m_TargetFrameRate);
        }
    }

    void CScriptEngine::SetVSyncEnabled(bool enabled)
    {
        m_VSyncEnabled = enabled;
        if (m_StandaloneRuntime)
        {
            ::SetVSync(enabled);
        }
    }

    void CScriptEngine::SetFullscreen(bool fullscreen)
    {
        SetWindowMode(fullscreen ? EWindowMode::FULLSCREEN : EWindowMode::WINDOWED);
    }

    bool CScriptEngine::IsFullscreen() const
    {
        return GetWindowMode() == EWindowMode::FULLSCREEN;
    }

    void CScriptEngine::SetWindowMode(EWindowMode mode)
    {
        if (!m_StandaloneRuntime)
        {
            m_RequestedWindowMode = mode;
            return;
        }
        ::SetWindowFullscreen(mode == EWindowMode::FULLSCREEN);
        if (mode == EWindowMode::MAXIMIZED)
        {
            ::MaximizeWindow();
        }
        else if (mode == EWindowMode::WINDOWED && ::IsWindowMaximized())
        {
            ::RestoreWindow();
        }
    }

    EWindowMode CScriptEngine::GetWindowMode() const
    {
        if (!m_StandaloneRuntime)
        {
            return m_RequestedWindowMode;
        }
        if (::IsWindowFullscreen())
        {
            return EWindowMode::FULLSCREEN;
        }
        return ::IsWindowMaximized() ? EWindowMode::MAXIMIZED : EWindowMode::WINDOWED;
    }

    void CScriptEngine::SetResolution(int width, int height)
    {
        constexpr int MIN_WINDOW_SIZE = 64;
        if (width < MIN_WINDOW_SIZE || height < MIN_WINDOW_SIZE)
        {
            WarnOnce("Screen::SetResolution ignored the size " + std::to_string(width) + "x" + std::to_string(height));
            return;
        }
        if (m_StandaloneRuntime)
        {
            ::SetWindowSize(width, height);
        }
    }

    Vec3 CScriptEngine::GetDisplayInfo() const
    {
        const int monitor = ::GetCurrentMonitor();
        return Vec3{ static_cast<float>(::GetMonitorWidth(monitor)), static_cast<float>(::GetMonitorHeight(monitor)),
                     ::GetCurrentMonitorRefreshRate() };
    }

    void CScriptEngine::SetCursorShape(ECursorShape shape)
    {
        static constexpr MouseCursor CURSORS[] = {
            MOUSE_CURSOR_DEFAULT,    MOUSE_CURSOR_IBEAM,     MOUSE_CURSOR_CROSSHAIR, MOUSE_CURSOR_POINTING_HAND,
            MOUSE_CURSOR_RESIZE_ALL, MOUSE_CURSOR_RESIZE_EW, MOUSE_CURSOR_RESIZE_NS, MOUSE_CURSOR_NOT_ALLOWED,
        };
        const size_t index = static_cast<size_t>(shape);
        if (m_StandaloneRuntime && index < std::size(CURSORS))
        {
            m_ImGuiLayer.SetDefaultCursor(CURSORS[index]);
        }
    }

    std::string CScriptEngine::GetPersistentDataPath() const
    {
        if (!m_PersistentDataPathOverride.empty())
        {
            return m_PersistentDataPathOverride;
        }
        std::string productName = m_ProductName;
        if (productName.empty() && !m_ActiveProjectPath.empty())
        {
            fs::path projectPath = fs::path(m_ActiveProjectPath).lexically_normal();
            if (!projectPath.has_filename())
            {
                projectPath = projectPath.parent_path();
            }
            productName = projectPath.filename().string();
        }
        if (productName.empty())
        {
            productName = "QuarkGame";
        }

        char* pPrefPath = SDL_GetPrefPath("QuarkEngine", productName.c_str());
        if (pPrefPath)
        {
            std::string result = fs::path(pPrefPath).lexically_normal().generic_string();
            SDL_free(pPrefPath);
            while (result.size() > 1 && result.back() == '/')
            {
                result.pop_back();
            }
            return result;
        }

        std::error_code error;
        const fs::path fallbackPath = fs::temp_directory_path(error) / "QuarkEngine" / productName;
        fs::create_directories(fallbackPath, error);
        return fallbackPath.generic_string();
    }

    void CScriptEngine::SetEntityComponentsEnabled(CEntity& entity, bool active)
    {
        if (CMeshComponent* pMesh = entity.GetMeshComponent())
        {
            pMesh->m_Enabled = active;
        }
        if (CLightComponent* pLight = entity.GetLightComponent())
        {
            pLight->m_Enabled = active;
        }
        if (CCollisionComponent* pCol = entity.GetCollisionComponent())
        {
            pCol->m_Enabled = active;
        }
        if (CRigidbodyComponent* pRb = entity.GetRigidbodyComponent())
        {
            pRb->m_Enabled = active;
        }
        if (CScriptComponent* pSc = entity.GetScriptComponent())
        {
            pSc->m_Enabled = active;
        }
        if (CCanvasComponent* pCanvas = entity.GetCanvasComponent())
        {
            pCanvas->m_Enabled = active;
        }
        if (CInputFieldComponent* pField = entity.Get<CInputFieldComponent>())
        {
            pField->m_Enabled = active;
        }
        if (CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
        {
            pDropdown->m_Enabled = active;
        }
        if (CTextComponent* pText = entity.GetTextComponent())
        {
            pText->m_Enabled = active;
        }
        if (CImageComponent* pImg = entity.GetImageComponent())
        {
            pImg->m_Enabled = active;
        }
        if (CPanelComponent* pPanel = entity.GetPanelComponent())
        {
            pPanel->m_Enabled = active;
        }
        if (CButtonComponent* pBtn = entity.GetButtonComponent())
        {
            pBtn->m_Enabled = active;
        }
        if (CSliderComponent* pSlider = entity.GetSliderComponent())
        {
            pSlider->m_Enabled = active;
        }
        if (CToggleComponent* pToggle = entity.GetToggleComponent())
        {
            pToggle->m_Enabled = active;
        }
        if (CProgressBarComponent* pProg = entity.GetProgressBarComponent())
        {
            pProg->m_Enabled = active;
        }
    }

    void CScriptEngine::AddLogEntry(SScriptLogEntry entry, bool emitToTraceLog)
    {
        entry.m_Timestamp = m_Clock.m_AccumulatedTime;
        m_Log.Add(std::move(entry), emitToTraceLog);
    }

    void CScriptEngine::EmitEvent(const char* pEventName, const void* pData)
    {
        m_Events.Emit(pEventName, pData,
                      [this](IScript* pOwner)
                      {
                          return IsScriptAlive(pOwner);
                      });
    }

    void CScriptEngine::DispatchUiClick(int entityId)
    {
        m_UiClicks.Dispatch(entityId,
                            [this](IScript* pOwner)
                            {
                                return IsScriptAlive(pOwner);
                            });
    }
} // quark::script
