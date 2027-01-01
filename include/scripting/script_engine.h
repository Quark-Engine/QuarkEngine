#ifndef __SCRIPT_ENGINE_H__
#define __SCRIPT_ENGINE_H__

#include "dynamic_library.h"
#include "engine/physics2d_world.h"
#include "engine/physics_world.h"
#include "engine/scene_debug_draw.h"
#include "input_map.h"
#include "nlohmann/json.hpp"
#include "scene.h"
#include "scripting/player_prefs.h"
#include "scripting/save_store.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_clock.h"
#include "scripting/script_component.h"
#include "scripting/script_debug_info.h"
#include "scripting/script_entity_wrappers.h"
#include "scripting/script_events.h"
#include "scripting/script_header_parser.h"
#include "scripting/script_imgui_layer.h"
#include "scripting/script_log.h"
#include "scripting/script_persistent_data.h"
#include "scripting/script_scene_loader.h"
#include "scripting/script_timers.h"
#include "scripting/script_touch_input.h"
#include "scripting/script_tween.h"
#include "scripting/script_ui_clicks.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace quark::script
{
    enum class EScriptLoadMode
    {
        BUILD_IF_NEEDED,
        USE_EXISTING,
        NONE
    };

    class CScriptEngine
    {
    public:
        using FSceneLoadedCallback = std::function<void(CScene&)>;

        static CScriptEngine& Get();

        bool LoadScriptDll(const std::string& dllPath);
        void UnloadScriptDll();
        bool IsDllLoaded() const;

        IScript* CreateScript(const std::string& scriptName);
        void DestroyScript(const std::string& scriptName, IScript* pScript);
        bool CreateEntityScript(CEntity& entity);
        void StartEntityScript(CEntity& entity);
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
        const std::string& GetScriptName(const IScript* pScript) const;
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

        void SetScriptLoadMode(EScriptLoadMode mode)
        {
            m_ScriptLoadMode = mode;
        }
        bool NeedsScriptBuild(const std::string& projectPath) const;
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

        bool RequestSaveGame(const std::string& slot, const std::string& description);
        bool RequestLoadGame(const std::string& slot);
        CSaveStore GetSaveStore() const;

        bool IsLoadingSave() const
        {
            return m_pLoadingGame != nullptr;
        }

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
        CScriptPersistentData& GetPersistentData()
        {
            return m_PersistentData;
        }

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

        void SetTouchSimulation(bool enabled)
        {
            m_TouchSimulation = enabled;
        }

        bool IsTouchSimulated() const
        {
            return m_TouchSimulation;
        }

        const CScriptTouchInput& GetTouchInput() const
        {
            return m_TouchInput;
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

        CScriptLog& GetLog()
        {
            return m_Log;
        }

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

        CScriptTimers& GetTimers()
        {
            return m_Timers;
        }
        CScriptEvents& GetEvents()
        {
            return m_Events;
        }
        void EmitEvent(const char* pEventName, const void* pData);
        CScriptTweenSystem& GetTweens()
        {
            return m_Tweens;
        }

        void WarnOnce(const std::string& message);

        CScriptUiClicks& GetUiClicks()
        {
            return m_UiClicks;
        }
        void DispatchUiClick(int entityId);

        CScriptEntityWrappers& GetEntityWrappers()
        {
            return m_EntityWrappers;
        }
        static void SetEntityComponentsEnabled(CEntity& entity, bool active);

        SScriptClock& GetClock()
        {
            return m_Clock;
        }
        bool IsMouseDeltaDiscarded() const
        {
            return m_DiscardMouseDeltaFrames > 0;
        }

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
        void UpdateDebugDraw(float deltaTime);
        void AddLogEntry(SScriptLogEntry entry, bool emitToTraceLog);
        bool IsScriptAlive(IScript* pScript) const
        {
            return m_PendingDestroyScripts.count(pScript) == 0;
        }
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
            SAVE_GAME,
            LOAD_GAME,
        };

        struct SSceneRequest
        {
            ESceneRequestType m_Type = ESceneRequestType::LOAD_SINGLE;
            std::string m_Path;
            std::string m_Description;
        };

        struct SAdditiveScene
        {
            int m_Id = 0;
            std::string m_Path;
        };

        bool SubmitSceneRequest(SSceneRequest request);
        bool QueueSceneRequest(SSceneRequest request);
        bool SaveGameNow(CScene& scene, const SSceneRequest& request);
        bool LoadGameNow(CScene& scene, const std::string& slot);
        nlohmann::json CaptureGame(CScene& scene);
        const nlohmann::json& FindSavedState(int entityId) const;
        void RestoreGameState(CScene& scene);
        void RestoreGameScripts(CScene& scene);
        void SaveScriptFields(const CScriptComponent& script, CSaveData& data);
        void LoadScriptFields(CEntity& entity);
        void* FindScriptSymbol(const std::string& name);
        bool ExecuteSceneRequest(CScene& scene, const SSceneRequest& request);
        void ReplaceScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath);
        void AppendScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath);
        bool UnloadAdditiveScene(CScene& scene, const std::string& displayPath);
        static void RemapEntityIds(std::vector<CEntity>& vEntities, const std::unordered_map<int, int>& oldIdToNewId);
        std::string MakeSceneDisplayPath(const std::string& resolvedScenePath) const;
        void DispatchPhysicsEvents2D(CScene& scene, const std::vector<quark::physics2d::SPhysicsEvent>& vEvents);
        void DestroyEntitiesNow(CScene& scene, const std::vector<int>& vEntityIds);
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
        bool m_TouchSimulation = false;
        CScriptTouchInput m_TouchInput;
        std::string m_LoadedDllPath;
        std::vector<SParsedScriptInfo> m_vAvailableScripts;
        std::vector<int> m_vPendingDestroyIds;
        std::vector<SSceneRequest> m_vPendingSceneRequests;
        const nlohmann::json* m_pLoadingGame = nullptr;
        std::unordered_set<int> m_DontDestroyEntityIds;
        CScriptPersistentData m_PersistentData;
        CScriptLog m_Log;
        CScriptTimers m_Timers;
        CScriptEvents m_Events;
        CScriptUiClicks m_UiClicks;
        CScriptEntityWrappers m_EntityWrappers;
        SScriptClock m_Clock;
        int m_DiscardMouseDeltaFrames = 0;
        std::unordered_map<const IScript*, std::string> m_ScriptNames;
        CScriptTweenSystem m_Tweens;
        std::unordered_set<std::string> m_ShownWarnings;
        IScript* m_pCurrentScript = nullptr;
        const char* m_pCurrentCallback = nullptr;
        std::unordered_set<IScript*> m_PendingDestroyScripts;
        std::unordered_set<std::string> m_WarnedUnlistedFields;
        quark::CSceneDebugDraw m_DebugDraw;
        Vec2 m_ViewportPos = { 0.0f, 0.0f };
        Vec2 m_ViewportSize = { 1280.0f, 720.0f };
        Vec2 m_ViewportPointerScale = { 1.0f, 1.0f };
        bool m_QuitRequested = false;
        bool m_StandaloneRuntime = false;
        EScriptLoadMode m_ScriptLoadMode = EScriptLoadMode::BUILD_IF_NEEDED;
        std::string m_ProductName;
        int m_TargetFrameRate = 0;
        bool m_VSyncEnabled = false;
        EWindowMode m_RequestedWindowMode = EWindowMode::WINDOWED;
        std::string m_PersistentDataPathOverride;
        CPlayerPrefs m_PlayerPrefs;
        std::string m_PlayerPrefsLocationKey;
        CInputMap m_InputMap;
        void RemoveShadowDll(const std::string& usedPath = "");

        std::string m_ShadowDllPath;
        std::string m_ShadowSourcePath;
        std::filesystem::file_time_type m_ShadowSourceTime{};
        std::shared_ptr<CScriptDebugInfo> m_pScriptDebugInfo;
        std::uintptr_t m_ScriptImageBase = 0;
        std::uint64_t m_ShadowDllCounter = 0;
    };
} // quark::script

#endif // __SCRIPT_ENGINE_H__
