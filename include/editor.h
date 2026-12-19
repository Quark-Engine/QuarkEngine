#ifndef __EDITOR_H__
#define __EDITOR_H__

#include "QuarkCore/QuarkCore.hpp"

#include "assets/asset_library.h"
#include "assets/preview_cache.h"
#include "assets/texture_cache.h"
#include "editor/editor_preferences.h"
#include "editor/editor_prefab_stage.h"
#include "editor/editor_state.h"
#include "engine/component_factory_registry.h"
#include "engine/cpu_task_pool.h"
#include "engine/scene_document.h"
#include "lighting.h"
#include "project.h"
#include "scene.h"
#include "text_mesh.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <mutex>
#include <optional>
#include <stack>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class CFlyCamera;
class CPluginManager;
class CUpdateNotice;

struct SPluginContext;

struct SEditorUiTimings
{
    float m_HierarchyMs = 0.0f;
    float m_InspectorMs = 0.0f;
    float m_ScenePanelMs = 0.0f;
    float m_AssetsMs = 0.0f;
    float m_ModelViewerMs = 0.0f;
};

struct SProfilerFrameStats
{
    float m_Fps = 0.0f;
    float m_FrameTimeMs = 0.0f;
    float m_UpdateFrameMs = 0.0f;
    float m_SceneRendererUpdateMs = 0.0f;
    float m_ShadowPassMs = 0.0f;
    float m_Main3dPassMs = 0.0f;
    float m_ImguiEditorMs = 0.0f;
    float m_EndDrawingMs = 0.0f;
    float m_RamUsedMb = 0.0f;
    float m_RamPeakMb = 0.0f;
    float m_RamPrivateMb = 0.0f;
    float m_VramUsedMb = 0.0f;
    float m_VramBudgetMb = 0.0f;
    int m_DrawCalls = 0;
    int m_TriangleCount = 0;
    int m_CulledTriangleCount = 0;
    int m_EntityCount = 0;
    int m_VisibleMeshCount = 0;
    int m_CulledMeshCount = 0;
    int m_ActiveLightCount = 0;
    std::string m_BackendName;
    std::string m_GpuName;
};

struct SBuildTaskResult
{
    bool m_Succeeded = false;
    std::string m_OutputPath;
    std::string m_ErrorMessage;
};

struct SScriptHotReloadResult
{
    bool m_Succeeded = false;
    std::string m_ErrorMessage;
};

class CEditor
{
public:
    CEditor();
    ~CEditor();

    CEditor(const CEditor&) = delete;
    CEditor& operator=(const CEditor&) = delete;

    void DrawUi(Shader shader, CFlyCamera& camera, SPluginContext* pCtx);
    SEditorUiTimings GetUiTimings() const
    {
        return m_UiTimings;
    }
    void RecordProfilerSample(const SProfilerFrameStats& stats);
    void DrawAssetsUi();
    void HandleInput();
    void SaveState();
    void SaveSelectionState();
    void SaveStateFor(const std::vector<int>& vEntityIndices);
    void BeginUndoScope(const std::vector<int>& vEntityIndices);
    void BeginSelectionUndoScope();
    void EndUndoScope();
    void BeginPluginCommand(const char* pDescription);
    void EndPluginCommand();
    void SetStatusMessage(const char* pMessage);
    void OpenSortingLayerSettings();
    void RequestSceneRedraw();
    void PollHistoryRestore();
    void PollScriptHotReload();
    void PollDevkitExtraction();
    void SyncSceneScriptFields();
    bool IsHistoryRestorePending() const;
    bool BeginPlayMode();
    bool StopPlayMode();
    bool OpenScene(const std::filesystem::path& scenePath);
    bool CreateNewScene(const std::filesystem::path& scenePath, bool openAfterCreate = true);
    bool SaveActiveScene();
    void Undo();
    void Redo();
    int GetOrCreateCanvasForUi(int contextParentIndex = -1);
    void DrawCreateUiMenuItems(int canvasParentId, int contextParentIndex);

    void Unload();

    CAssetLibrary m_Assets;
    CPreviewCache m_Previews;

    CTextureCache m_Textures;
    CLightRegistry m_Lights;

    CComponentFactoryRegistry m_ComponentFactories;

    CPreferences m_Preferences;
    SProjectBuildSettings m_BuildSettings;

    CFreetypeTextMesh m_Text;

    CScene m_Scene;
    std::string m_ProjectPath = "projects/TestProject";
    std::filesystem::path m_ActiveScenePath;

    CEditorUiState m_Ui;

    int m_SelectedAssetIndex = -1;
    std::string m_SelectedAssetName;
    bool m_SceneDirty = false;
    bool m_PluginCommandActive = false;
    bool m_SceneRedrawRequested = false;
    bool m_IsPlaying = false;
    bool m_IsPaused = false;
    bool m_StepFrameRequested = false;
    bool m_PendingPlayRestore = false;
    bool m_GameViewActive = false;
    bool m_SelectGameTab = false;
    bool m_ShowGameView = true;
    bool m_GameCameraAvailable = false;
    bool m_Scene2DMode = false;
    float m_Scene2DZoom = 1.0f;
    Vec2 m_Scene2DPan = { 0.0f, 0.0f };
    bool m_Scene2DFramePending = true;
    Vec2 m_Scene2DFramedSize = { 0.0f, 0.0f };
    std::string m_StatusMessage;
    SEditorUiTimings m_UiTimings{};

    std::stack<quark::SSceneSnapshot> m_UndoStack;
    std::stack<quark::SSceneSnapshot> m_RedoStack;
    std::unordered_set<int> m_UndoChangedIds;
    std::uint64_t m_UndoChangedBase = 0;
    std::vector<int> m_vUndoScopeIds;
    bool m_UndoScopeActive = false;

    CPluginManager* m_pPluginManager = nullptr;
    CUpdateNotice* m_pUpdateNotice = nullptr;

    std::filesystem::path m_CurrentAssetPath;

    CTaskPool m_CpuTaskPool;
    std::future<quark::SParsedSceneDocument> m_HistoryRestoreFuture;
    std::optional<quark::SParsedSceneDocument> m_PendingParsedSceneDocument;
    std::vector<std::pair<size_t, std::future<SEditableMeshBuildData>>> m_vPendingGeometryFutures;
    std::vector<std::optional<SEditableMeshBuildData>> m_vPendingGeometryResults;
    std::optional<quark::SSceneSnapshot> m_PendingHistorySnapshot;
    std::optional<quark::SSceneSnapshot> m_PendingCurrentSnapshot;
    std::optional<quark::SSceneSnapshot> m_PlayModeSnapshot;
    SPrefabStageState m_PrefabStage;
    bool m_PendingHistoryIsUndo = false;
    bool m_ShowBuildSettings = false;
    bool m_BuildSettingsModalOpen = false;
    std::string m_BuildSettingsError;
    std::vector<std::string> m_vBuildSettingsSceneFiles;
    bool m_ShowProjectSettings = false;
    bool m_ForceExit = false;
    int m_ProjectSettingsTab = 0;
    std::string m_ProjectSettingsError;
    bool m_ShowBuildConsole = false;
    bool m_BuildInProgress = false;
    std::mutex m_BuildConsoleMutex;
    std::vector<std::string> m_vBuildConsoleLines;
    std::future<SBuildTaskResult> m_BuildFuture;

    std::string m_ScriptWatchProjectPath;
    std::unordered_map<std::string, std::filesystem::file_time_type> m_ScriptFileTimes;
    double m_LastScriptWatchTime = 0.0;
    bool m_ScriptHotReloadInProgress = false;
    bool m_ScriptHotReloadPending = false;
    bool m_DevkitStatusShown = false;
    bool m_PendingPlayStart = false;
    std::future<SScriptHotReloadResult> m_ScriptHotReloadFuture;

    bool m_ShowConsole = true;
    bool m_ShowProfiler = false;
    bool m_ConsoleShowInfo = true;
    bool m_ConsoleShowWarn = true;
    bool m_ConsoleShowError = true;
    bool m_ConsoleAutoScroll = true;
    bool m_ConsoleCollapse = false;
    bool m_ConsoleClearOnPlay = true;
    char m_aConsoleSearch[128] = {};
    std::string m_LastBuildOutputPath;
    SProfilerFrameStats m_LastProfilerStats{};
    std::array<float, 120> m_aProfilerFpsHistory{};
    std::array<float, 120> m_aProfilerFrameTimeHistory{};
    std::array<float, 120> m_aProfilerDrawCallHistory{};
    std::array<float, 120> m_aProfilerRamHistory{};
    std::array<float, 120> m_aProfilerVramHistory{};
    int m_ProfilerHistoryCursor = 0;

    void SetScene2DMode(CFlyCamera& camera, bool enabled);

private:
    void StartSnapshotRestore(const quark::SSceneSnapshot& snapshot, bool playRestore);
    void StartHistoryRestore(bool undo);
    void DrawMainMenuBar(SPluginContext* pCtx, ImGuiID dockspaceId, CFlyCamera& camera);
    void DrawUpdateMenu();
    void DrawTopToolbar(CFlyCamera& camera);
    void DrawHierarchyPanel(SPluginContext* pCtx);
    void DrawInspectorPanel(Shader shader, SPluginContext* pCtx);
    void DrawScenePanel(CFlyCamera& camera, SPluginContext* pCtx);
    void DrawGamePanel(CFlyCamera& camera);
    void DrawSceneViewport(CViewportState& viewport, CFlyCamera& camera, bool sceneView);
    void BeginEntityRename(int entityIndex);
    void HierarchyDrawRenameField(int entityIndex);
    void DrawAboutModal();
    void DrawPreferencesUi(CFlyCamera& camera, SPluginContext* pPluginCtx);
    void DrawConfirmationModals();
    void DrawBuildSettingsModal();
    void DrawProjectSettingsModal();
    void DrawPhysicsLayerSettings();
    void DrawSortingLayerSettings();
    void DrawCreate2DObjectMenu(int parentIndex);
    void AddCreatedCamera(int parentIndex);
    void DrawBuildConsole();
    void DrawConsoleWindow();
    void DrawProfilerWindow();
    void StartBuild(bool runAfterBuild);
    void PollBuild();

    void HierarchyAcceptEntityDrop(int targetIndex);
    void HierarchyDrawCreateMenu(int parentIndex);
    void CreateEmptyEntity(int parentIndex);
    void HierarchyDrawEntityItem(int entityIndex, bool dimText);
    void HierarchyDrawEntityTree(int parentId);
    const std::vector<int>& HierarchyChildren(int parentId) const;
    void HierarchySelectRange(int targetIndex, bool additive);
    void HierarchyHandleItemClick(int entityIndex);
    bool HierarchyEntityMatchesFilter(int entityIndex) const;
    bool HierarchySubtreeMatchesFilter(int entityIndex) const;
    void HierarchyReparentPayload(int droppedIndex, int targetParentIndex);

    bool DrawPreferencesGeneralTab();
    bool DrawPreferencesRenderingTab(CFlyCamera& camera);
    bool DrawPreferencesInterfaceTab();
    bool DrawPreferencesPluginsTab(SPluginContext* pPluginCtx);

    Camera3D m_CameraBefore2D = {};
    float m_CameraPitchBefore2D = 0.0f;
    float m_CameraYawBefore2D = 0.0f;
};

#endif // __EDITOR_H__
