#ifndef __SCRIPT_ENGINE_H__
#define __SCRIPT_ENGINE_H__

#include "dynamic_library.h"
#include "engine/physics2d_world.h"
#include "engine/physics_world.h"
#include "engine/scene_debug_draw.h"
#include "input_map.h"
#include "scene.h"
#include "scripting/player_prefs.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_component.h"
#include "scripting/script_debug_info.h"
#include "scripting/script_imgui_layer.h"
#include "scripting/script_scene_loader.h"
#include "scripting/script_tween.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace quark::script
{
    enum class EScriptLogLevel
    {
        INFO = 0,
        WARNING = 1,
        ERR = 2
    };

    struct SScriptLogEntry
    {
        EScriptLogLevel m_Level = EScriptLogLevel::INFO;
        std::string m_Message;
        double m_Timestamp = 0.0;
        std::uint64_t m_Id = 0;
        std::string m_SourceFile;
        int m_SourceLine = 0;
        int m_EntityId = -1;
        std::string m_EntityName;
        std::string m_ScriptName;
        std::string m_Callback;
        std::shared_ptr<CScriptStackTrace> m_pStackTrace;
    };

    struct SScriptTimerEntry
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

    struct SScriptEventSubscription
    {
        std::uint64_t m_Id = 0;
        std::string m_EventName;
        void (*m_pfnInvoke)(const char*, void*) = nullptr;
        void (*m_pfnDestroy)(void*) = nullptr;
        void* m_pUserData = nullptr;
        IScript* m_pOwner = nullptr;
        bool m_Removed = false;
    };

    struct SScriptUiClickListener
    {
        std::uint64_t m_Id = 0;
        int m_EntityId = -1;
        void (*m_pfnInvoke)(void*) = nullptr;
        void (*m_pfnDestroy)(void*) = nullptr;
        void* m_pUserData = nullptr;
        IScript* m_pOwner = nullptr;
        bool m_Removed = false;
    };

    struct SParsedScriptInfo
    {
        std::string m_ClassName;
        std::string m_HeaderPath;
        std::vector<SScriptField> m_vFields;
    };

    class CScriptHeaderParser
    {
    public:
        static bool ParseHeader(const std::string& filePath, SParsedScriptInfo& outInfo);
        static std::vector<SParsedScriptInfo> ScanProjectScripts(const std::string& projectPath);
    };

    class CScriptEngine
    {
    public:
        using FProgressCallback = std::function<void(const std::string&)>;
        using FSceneLoadedCallback = std::function<void(CScene&)>;

        static CScriptEngine& Get();

        bool HasScriptSources(const std::string& projectPath) const;
        static void UpdateIdeProject(const std::string& projectPath);
        bool BuildScriptDll(const std::string& projectPath, const std::string& gameName, std::string& errorMessage,
                            const FProgressCallback& progressCallback = nullptr, bool releaseBuild = false);

        bool LoadScriptDll(const std::string& dllPath);
        void UnloadScriptDll();
        bool IsDllLoaded() const;

        IScript* CreateScript(const std::string& scriptName);
        void DestroyScript(const std::string& scriptName, IScript* pScript);
        bool CreateEntityScript(CEntity& entity);
        void StartEntityScript(const CEntity& entity);
        void StartEntityScripts(CScene& scene, size_t firstIndex, size_t lastIndex);
        void ApplyScriptFields(CScriptComponent& scriptComponent);

        IScript* GetCurrentScript() const
        {
            return m_pCurrentScript;
        }
        IScript* SetCurrentScript(IScript* pScript)
        {
            IScript* pPrevious = m_pCurrentScript;
            m_pCurrentScript = pScript;
            return pPrevious;
        }
        const char* GetCurrentCallback() const
        {
            return m_pCurrentCallback;
        }
        const char* SetCurrentCallback(const char* pCallback)
        {
            const char* pPrevious = m_pCurrentCallback;
            m_pCurrentCallback = pCallback;
            return pPrevious;
        }

        void RequestDestroyEntity(int entityId);
        bool IsEntityPendingDestroy(int entityId) const;
        void FlushPendingDestroys(CScene& scene);

        void StartPlay(CScene& scene, const std::string& projectPath, CDynamicLibrary* pExternalDll = nullptr,
                       const std::string& activeScenePath = "", FSceneLoadedCallback onSceneLoaded = nullptr,
                       CScriptSceneLoader::FRestoreEntity restoreEntity = nullptr);
        void UpdatePlay(CScene& scene, float deltaTime);
        void StopPlay(CScene& scene);

        bool RequestLoadScene(const std::string& scenePath);
        bool ReloadActiveScene();
        void FlushPendingSceneLoad(CScene& scene);
        std::uint64_t RequestLoadSceneAsync(const std::string& scenePath, ESceneLoadMode mode);
        bool RequestLoadSceneAdditive(const std::string& scenePath);
        bool RequestUnloadScene(const std::string& scenePath);
        const char* GetLoadedScenePath(int index) const;

        CScriptSceneLoader& GetSceneLoader()
        {
            return m_SceneLoader;
        }

        const std::string& GetActiveScenePath() const
        {
            return m_ActiveScenePath;
        }
        const std::string& GetActiveSceneName() const
        {
            return m_ActiveSceneName;
        }
        const std::string& GetActiveProjectPath() const
        {
            return m_ActiveProjectPath;
        }
        void MarkDontDestroyOnLoad(int entityId);
        void ClearPersistentData();
        void SetPersistentString(const std::string& key, const std::string& value);
        bool GetPersistentString(const std::string& key, std::string& outValue) const;
        void SetPersistentInt(const std::string& key, int value);
        int GetPersistentInt(const std::string& key, int defaultValue) const;
        void SetPersistentFloat(const std::string& key, float value);
        float GetPersistentFloat(const std::string& key, float defaultValue) const;
        void SetPersistentBool(const std::string& key, bool value);
        bool GetPersistentBool(const std::string& key, bool defaultValue) const;
        bool HasPersistentKey(const std::string& key) const;
        void RemovePersistentKey(const std::string& key);

        bool IsPlaying() const
        {
            return m_IsPlaying;
        }

        const std::vector<SParsedScriptInfo>& GetAvailableScripts() const
        {
            return m_vAvailableScripts;
        }

        void RefreshAvailableScripts(const std::string& projectPath);

        std::string FindScriptHeaderPath(const std::string& scriptName) const;

        void SetViewportHovered(bool hovered)
        {
            m_ViewportHovered = hovered;
        }

        bool IsViewportHovered() const
        {
            return m_ViewportHovered;
        }

        void BeginImGuiFrame(const SScriptImGuiFrame& frame);
        void RenderImGui();

        void SetImGuiEnabled(bool enabled)
        {
            m_ImGuiEnabled = enabled;
        }

        bool IsImGuiEnabled() const
        {
            return m_ImGuiEnabled;
        }

        bool HasImGuiFrame() const
        {
            return m_IsPlaying && m_ImGuiLayer.IsFrameOpen();
        }

        bool IsImGuiCapturingMouse() const
        {
            return m_ImGuiLayer.WantsMouse();
        }

        bool IsImGuiCapturingKeyboard() const
        {
            return m_ImGuiLayer.WantsKeyboard();
        }

        void SetCursorLocked(bool locked);

        bool IsCursorLocked() const
        {
            return m_CursorLocked;
        }

        void LogMessage(EScriptLogLevel level, const std::string& message, bool emitToTraceLog = true);
        void LogMessageAt(EScriptLogLevel level, const std::string& message, const char* pSourceFile, int sourceLine);
        void LogBuildErrors(const std::string& summary, const std::string& buildOutput);
        void HandleScriptFailure(IScript* pScript, const SScriptFailure& failure);
        std::vector<SScriptLogEntry> GetLogs() const;
        std::uint64_t CopyLogsAfter(std::uint64_t lastId, std::vector<SScriptLogEntry>& vOut) const;
        void ClearLogs();
        void SetLogLimit(size_t limit);
        size_t GetLogLimit() const;

        CScene* GetActiveScene() const
        {
            return m_pActiveScene;
        }

        quark::physics::CPhysicsWorld& GetPhysicsWorld()
        {
            return m_PhysicsWorld;
        }

        quark::physics2d::CPhysicsWorld2D& GetPhysicsWorld2D()
        {
            return m_PhysicsWorld2D;
        }

        void SetPhysicsSettings(const Vec3& gravity, float fixedTimestep);
        void SetPhysicsLayers(const quark::physics::SPhysicsLayerSettings& layers);

        const quark::physics::SPhysicsLayerSettings& GetPhysicsLayers() const
        {
            return m_PhysicsLayers;
        }

        void SetActiveViewportRect(const Vec2& pos, const Vec2& size, const Vec2& pointerScale = { 1.0f, 1.0f })
        {
            m_ViewportPos = pos;
            m_ViewportSize = size;
            m_ViewportPointerScale = pointerScale;
        }
        Vec2 ToViewportPointer(const Vec2& screenPoint) const
        {
            return { m_ViewportPos.x + (screenPoint.x - m_ViewportPos.x) * m_ViewportPointerScale.x,
                     m_ViewportPos.y + (screenPoint.y - m_ViewportPos.y) * m_ViewportPointerScale.y };
        }
        Vec2 GetViewportPointerScale() const
        {
            return m_ViewportPointerScale;
        }
        Vec2 GetActiveViewportPos() const
        {
            return m_ViewportPos;
        }
        Vec2 GetActiveViewportSize() const
        {
            return m_ViewportSize;
        }

        void SetRuntimeHost(bool standalone, const std::string& productName);
        bool IsStandaloneRuntime() const
        {
            return m_StandaloneRuntime;
        }
        void SetDisplaySettings(int targetFrameRate, bool vsyncEnabled);
        void SetTargetFrameRate(int targetFrameRate);
        int GetTargetFrameRate() const
        {
            return m_TargetFrameRate;
        }
        void SetVSyncEnabled(bool enabled);
        bool IsVSyncEnabled() const
        {
            return m_VSyncEnabled;
        }
        void SetFullscreen(bool fullscreen);
        bool IsFullscreen() const;
        void SetResolution(int width, int height);
        void SetWindowMode(EWindowMode mode);
        EWindowMode GetWindowMode() const;
        Vec3 GetDisplayInfo() const;
        void SetCursorShape(ECursorShape shape);
        std::string GetPersistentDataPath() const;
        void SetPersistentDataPathOverride(const std::string& path)
        {
            m_PersistentDataPathOverride = path;
        }
        CPlayerPrefs& GetPlayerPrefs();

        void RenderDebugDraw();
        void RenderDebugTexts(const Camera3D& camera, int targetWidth, int targetHeight);
        void AddDebugDrawShape(const quark::SSceneDebugShape& shape);
        void AddDebugDrawText(const quark::SSceneDebugText& text);
        void ClearDebugDraw();
        size_t GetDebugDrawCount() const
        {
            return m_DebugDraw.GetCount();
        }

        std::uint64_t AddTimer(IScript* pOwner, float delay, float repeatInterval, void (*pfnInvoke)(void*),
                               void (*pfnDestroy)(void*), void* pUserData);
        std::uint64_t AddCoroutineTimer(IScript* pOwner, float delay, bool unscaled, void (*pfnInvoke)(void*),
                                        void (*pfnDestroy)(void*), void* pUserData);
        void CancelTimer(std::uint64_t timerId);
        void CancelOwnerTimers(IScript* pOwner, bool includeCoroutines = true);
        void StopOwnerCoroutines(IScript* pOwner);
        std::uint64_t GetCoroutineEpoch(IScript* pOwner) const;
        void ClearAllTimers();

        std::uint64_t SubscribeEvent(const char* pEventName, void (*pfnInvoke)(const char*, void*),
                                     void (*pfnDestroy)(void*), void* pUserData);
        void UnsubscribeEvent(std::uint64_t subscriptionId);
        void UnsubscribeOwnerEvents(IScript* pOwner);
        void UnsubscribeEventName(const char* pEventName);
        void EmitEvent(const char* pEventName, const char* pPayload);
        void EmitEventData(const char* pEventName, const void* pData);
        void ClearEvents();
        size_t GetEventSubscriptionCount() const;
        int GetEventSubscriberCount(const char* pEventName) const;

        CScriptTweenSystem& GetTweens()
        {
            return m_Tweens;
        }

        void WarnOnce(const std::string& message);

        std::uint64_t AddUiClickListener(int entityId, void (*pfnInvoke)(void*), void (*pfnDestroy)(void*),
                                         void* pUserData);
        void RemoveUiClickListener(std::uint64_t listenerId);
        void RemoveOwnerUiClickListeners(IScript* pOwner);
        void ClearUiClickListeners();
        void DispatchUiClick(int entityId);
        size_t GetUiClickListenerCount() const;

        void RequestApplicationQuit()
        {
            m_QuitRequested = true;
        }
        bool ConsumeQuitRequested()
        {
            const bool requested = m_QuitRequested;
            m_QuitRequested = false;
            return requested;
        }

        void SetInputActions(const std::vector<SInputAction>& vActions)
        {
            m_InputMap.SetActions(vActions);
        }
        CInputMap& GetInputMap()
        {
            return m_InputMap;
        }
        const CInputMap& GetInputMap() const
        {
            return m_InputMap;
        }
        std::string GetInputBindingsFilePath() const;
        bool SaveRuntimeInputBindings() const;
        bool LoadRuntimeInputBindings();

    private:
        void UpdateTimers(float deltaTime, float unscaledDeltaTime);
        void UpdateDebugDraw(float deltaTime);
        void AddLogEntry(SScriptLogEntry entry, bool emitToTraceLog);
        void FillLogContext(SScriptLogEntry& entry) const;
        std::shared_ptr<CScriptStackTrace> MakeStackTrace(const std::vector<std::uintptr_t>& vAddresses) const;
        void DisableFailedScript(IScript* pScript);
        CScriptEngine();
        ~CScriptEngine();

        CScriptEngine(const CScriptEngine&) = delete;
        CScriptEngine& operator=(const CScriptEngine&) = delete;

        enum class ESceneRequestType
        {
            LOAD_SINGLE,
            LOAD_ADDITIVE,
            UNLOAD,
        };

        struct SSceneRequest
        {
            ESceneRequestType m_Type = ESceneRequestType::LOAD_SINGLE;
            std::string m_Path;
        };

        struct SAdditiveScene
        {
            int m_Id = 0;
            std::string m_Path;
        };

        bool SubmitSceneRequest(SSceneRequest request);
        bool ExecuteSceneRequest(CScene& scene, const SSceneRequest& request);
        void ReplaceScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath);
        void AppendScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath);
        bool UnloadAdditiveScene(CScene& scene, const std::string& displayPath);
        static void RemapEntityIds(std::vector<CEntity>& vEntities, const std::unordered_map<int, int>& oldIdToNewId);
        std::string MakeSceneDisplayPath(const std::string& resolvedScenePath) const;
        void DispatchPhysicsEvents2D(CScene& scene, const std::vector<quark::physics2d::SPhysicsEvent>& vEvents);
        void DestroyEntitiesNow(CScene& scene, const std::vector<int>& vEntityIds);
        void PurgeRemovedEventSubscriptions();
        void PurgeRemovedUiClickListeners();
        void RemapUiClickListeners(const std::unordered_map<int, int>& oldIdToNewId);
        std::string ResolveSceneFilePath(const std::string& scenePath) const;
        void UpdateActiveSceneIdentity(const std::string& resolvedScenePath);

        CDynamicLibrary m_Dll;
        CScriptImGuiLayer m_ImGuiLayer;
        bool m_ImGuiEnabled = true;
        CDynamicLibrary* m_pActiveDll = nullptr;
        CScene* m_pActiveScene = nullptr;
        FSceneLoadedCallback m_OnSceneLoaded;
        CScriptSceneLoader::FRestoreEntity m_RestoreEntity;
        CScriptSceneLoader m_SceneLoader;
        std::vector<SAdditiveScene> m_vAdditiveScenes;
        int m_NextAdditiveSceneId = 1;
        quark::physics::CPhysicsWorld m_PhysicsWorld;
        quark::physics2d::CPhysicsWorld2D m_PhysicsWorld2D;
        std::string m_ActiveProjectPath;
        std::string m_ActiveScenePath;
        std::string m_ActiveSceneName;
        std::string m_LanguageBeforePlay;
        float m_FixedAccumulator = 0.0f;
        float m_ConfiguredFixedTimestep = 0.02f;
        quark::physics::SPhysicsLayerSettings m_PhysicsLayers;
        bool m_IsPlaying = false;
        bool m_InUpdatePlay = false;
        bool m_ViewportHovered = true;
        bool m_CursorLocked = false;
        std::string m_LoadedDllPath;
        std::vector<SParsedScriptInfo> m_vAvailableScripts;
        std::vector<int> m_vPendingDestroyIds;
        std::vector<SSceneRequest> m_vPendingSceneRequests;
        std::unordered_set<int> m_DontDestroyEntityIds;
        std::unordered_map<std::string, std::string> m_PersistentStrings;
        std::unordered_map<std::string, int> m_PersistentInts;
        std::unordered_map<std::string, float> m_PersistentFloats;
        std::unordered_map<std::string, bool> m_PersistentBools;
        std::deque<SScriptLogEntry> m_Logs;
        mutable std::mutex m_LogMutex;
        std::uint64_t m_NextLogId = 1;
        std::uint64_t m_LogEpoch = 0;
        size_t m_LogLimit = 2000;
        std::vector<SScriptTimerEntry> m_vTimers;
        std::unordered_map<IScript*, std::uint64_t> m_CoroutineEpochs;
        std::uint64_t m_TimerFrame = 0;
        std::vector<SScriptEventSubscription> m_vEventSubscriptions;
        int m_EventDispatchDepth = 0;
        CScriptTweenSystem m_Tweens;
        std::unordered_set<std::string> m_ShownWarnings;
        std::vector<SScriptUiClickListener> m_vUiClickListeners;
        int m_UiClickDispatchDepth = 0;
        IScript* m_pCurrentScript = nullptr;
        const char* m_pCurrentCallback = nullptr;
        std::unordered_set<IScript*> m_PendingDestroyScripts;
        std::unordered_set<std::string> m_WarnedUnlistedFields;
        quark::CSceneDebugDraw m_DebugDraw;
        std::uint64_t m_NextTimerId = 1;
        std::uint64_t m_NextEventId = 1;
        std::uint64_t m_NextUiClickListenerId = 1;
        Vec2 m_ViewportPos = { 0.0f, 0.0f };
        Vec2 m_ViewportSize = { 1280.0f, 720.0f };
        Vec2 m_ViewportPointerScale = { 1.0f, 1.0f };
        bool m_QuitRequested = false;
        bool m_StandaloneRuntime = false;
        std::string m_ProductName;
        int m_TargetFrameRate = 0;
        bool m_VSyncEnabled = false;
        EWindowMode m_RequestedWindowMode = EWindowMode::WINDOWED;
        std::string m_PersistentDataPathOverride;
        CPlayerPrefs m_PlayerPrefs;
        std::string m_PlayerPrefsLocationKey;
        CInputMap m_InputMap;
        std::string m_ShadowDllPath;
        std::shared_ptr<CScriptDebugInfo> m_pScriptDebugInfo;
        std::uintptr_t m_ScriptImageBase = 0;
        std::uint64_t m_ShadowDllCounter = 0;
    };
} // quark::script

#endif // __SCRIPT_ENGINE_H__
